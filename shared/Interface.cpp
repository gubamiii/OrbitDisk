#include "Interface.hpp"
#include <thread>

namespace orbit {
double now() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }
namespace {
template<class T,class F> std::shared_ptr<Job<T>> launch(F operation) {
    auto task=std::make_shared<Job<T>>();
    // The thread owns its inputs and its result. It never references the
    // window or UI state. Dropping a superseded job makes late replies inert.
    try {
        std::thread([task,work=std::move(operation)]() mutable {
            try { task->result=work(task->progress); }
            catch (Cancelled&) { task->cancelled=true; }
            catch (const std::bad_alloc&) { task->failure="Недостаточно памяти. Выберите папку поменьше."; }
            catch (const std::exception& e) { task->failure=visible(e.what()); }
            catch (...) { task->failure="Не удалось выполнить операцию."; }
            task->done.store(true,std::memory_order_release);
        }).detach();
    } catch (const std::exception&) {
        task->failure="Не удалось запустить фоновую задачу.";
        task->done.store(true);
    }
    return task;
}
template<class T> void cancel(std::shared_ptr<Job<T>>& job) {
    if (job) job->stop();
    job.reset();
}
template<class T> std::shared_ptr<Job<T>> complete(std::shared_ptr<Job<T>>& job) {
    if (!job || !job->done.load(std::memory_order_acquire)) return {};
    return std::move(job);
}
void push(std::vector<Folder*>& v,Folder* folder) {
    if (v.size()>=256) v.erase(v.begin());
    v.push_back(folder);
}
Text trimmed(Text s) {
    auto i=s.find_first_not_of(" \t\r\n");
    if (i==Text::npos) return {};
    s.erase(s.find_last_not_of(" \t\r\n")+1);
    s.erase(0,i);
    return s;
}
}
Interface::~Interface() {
    cancel(listing); cancel(scanning); cancel(filtering); cancel(revealing); cancel(checking);
}
void Interface::alert(Text text) {
    notice=std::move(text);
    noticeUntil=now()+4.5;
}
void Interface::resetHit() {
    targets.clear();
    hover={};
    radius=0;
    preview=dragging=false;
    hoverAt=0;
}
void Interface::refresh() {
    if (page==Page::Scanning || sheet!=Sheet::None) return;
    if (page==Page::Map && data) { begin(data->path); return; }
    if (listing) return;
    listing=launch<std::vector<Volume>>([](Progress&){ return volumes(); });
}
void Interface::begin(Text path) {
    if (scanning || sheet!=Sheet::None) return;
    if (!absoluteLocalForm(path)) { alert("Выберите папку на локальном диске."); return; }
    cancel(revealing);
    cancelSearch();
    resetHit();
    scanOrigin=now();
    scanFinished=intro=0;
    scanVisible=scanComposited=false;
    returnPage=page;
    page=Page::Scanning;
    changed=0;
    scanPaintAt=reduceMotion?scanOrigin+.095:0;
    notice.clear();
    scanPath=std::move(path);
    scanning=launch<std::shared_ptr<Tree>>([path=scanPath](Progress& p){return scan(path,p);});
}
void Interface::display(std::shared_ptr<Tree> t,View restore) {
    cancel(revealing);
    cancelSearch();
    resetHit();
    back.clear(); forward.clear();
    inspected=nullptr;
    current=nullptr;
    sheet=Sheet::None;
    chart=Chart{};
    auto destination=t->locate(restore);
    bool inaccessible=destination->parent && destination->error && destination->children.empty();
    if (inaccessible) destination=destination->parent;
    auto previous=std::move(data);
    data=std::move(t);
    if (!data->root->allocated && data->root->logical) disk=false;
    folder(destination,false);
    if (inaccessible) alert("Нет доступа к прежней папке. Открыта папка уровнем выше.");
    // Freeing the vectors of a large old snapshot can take several frames.
    // No controls point at it now. Other readers keep their own shared_ptr.
    if (previous && previous.use_count()==1 && previous->root->folders>=50000) {
        try {
            std::thread([old=std::move(previous)]() mutable { old.reset(); }).detach();
        } catch (const std::exception&) { /* normal local cleanup if thread creation fails */ }
    }
}
void Interface::folder(Folder* f,bool remember) {
    if (!f || !data || !f->within(data->root)) return;
    if (f->parent && f->error && f->children.empty()) { showSheet(Sheet::Details,f); return; }
    if (remember && current && current!=f) { push(back,current); forward.clear(); }
    cancel(revealing);
    cancelSearch();
    resetHit();
    intro=scanFinished=0;
    page=Page::Map;
    sheet=Sheet::None;
    inspected=nullptr;
    current=f;
    largest=false;
    largestCache[0].reset();
    largestCache[1].reset();
    searchCache.reset();
    cachedQuery.clear();
    chart=Chart(f,disk);
    ++revision;
    changed=now();
    notice.clear();
    resetList();
}
void Interface::cancelSearch() {
    cancel(filtering);
    shown.reset();
    queryAt=0;
    query.clear();
    if (searching) {
        searching=false;
        host.focusSearch(false);
    }
}
void Interface::resetList() {
    scroll=scrollMax=0;
    keyboard=-1;
    resetHit();
}
void Interface::setQuery(Text value) {
    if (!isSearching()) return;
    query=trimmed(std::move(value));
    updateList(true);
}
void Interface::updateList(bool debounce) {
    cancel(filtering);
    queryAt=0;
    shown.reset();
    resetList();
    if (page!=Page::Map || (!searching && !largest) || (searching && query.empty())) return;
    if (searching && query==cachedQuery && cacheDisk==disk && searchCache) {
        shown=searchCache; return;
    }
    if (!searching && largestCache[disk]) { shown=largestCache[disk]; return; }
    if (debounce && current->files+current->folders>=75000) { queryAt=now()+.028; return; }
    filtering=launch<Result>([tree=data,f=current,metric=disk,q=searching?query:Text()](Progress& p) {
        return tree->find(f,metric,q,p.stopped);
    });
}
bool Interface::tick() {
    bool dirty=false;
    double t=now();
    if (auto job=complete(checking)) {
        if (!job->failure.empty()) alert(job->failure);
        else if (!job->result.newer()) alert("У вас последняя версия OrbitDisk");
        else if (!job->result.available) alert("Сборка для вашей системы ещё не опубликована.");
        else {
            update=std::move(job->result);
            if (page!=Page::Scanning && sheet==Sheet::None) showSheet(Sheet::Update);
            else alert("Доступна версия "+update.number+". Нажмите на версию внизу окна.");
        }
        dirty=true;
    }
    if (auto job=complete(listing)) {
        if (!job->failure.empty()) {
            if (page==Page::Home) alert(job->failure);
        } else {
            auto old=selected<drives.size()?drives[selected].path:Text();
            meterStart=meter();
            drives=std::move(job->result);
            selected=0;
            for (size_t i=0;i<drives.size();++i) if (drives[i].path==old) selected=i;
            if (page==Page::Home) { changed=t; resetHit(); }
        }
        dirty=true;
    }
    if (auto job=complete(scanning)) {
        if (job->failure.empty() && job->result && !job->progress.stopped.load() && !job->cancelled) {
            Text old=(returnPage==Page::Map && current && data->path==job->result->path)?current->relative():Text();
            display(std::move(job->result),old);
            // Never delay the first interactive map for an unfinished wave.
            if (scanVisible && !reduceMotion) scanFinished=changed;
        } else {
            page=returnPage;
            if (page==Page::Map) updateList();
            resetHit();
            alert(job->failure.empty()?"Сканирование остановлено":job->failure);
        }
        dirty=true;
    }
    if (auto job=complete(revealing)) {
        if (!job->failure.empty()) alert(job->failure);
        else if (!job->cancelled && job->result.path.empty())
            alert("Объект изменился или недоступен. Обновите карту.");
        else if (!job->cancelled && !host.backgroundReveal()) host.reveal(job->result);
        dirty=true;
    }
    if (queryAt && t>=queryAt) { updateList(); dirty=true; }
    if (auto job=complete(filtering)) {
        if (!job->failure.empty()) alert(job->failure);
        else if (!job->cancelled) {
            shown=std::make_shared<Result>(std::move(job->result));
            if (searching) { searchCache=shown; cachedQuery=query; cacheDisk=disk; }
            else largestCache[disk]=shown;
        }
        resetList();
        dirty=true;
    }
    if (hoverAt && t>=hoverAt) { hoverAt=0; preview=true; dirty=true; }
    if (!notice.empty() && t>=noticeUntil) { notice.clear(); dirty=true; }
    if (intro && (reduceMotion || t-intro>=introDuration)) { intro=0; dirty=true; }
    if (changed && (reduceMotion || t-changed>=(page==Page::Map?mapDuration:.54))) {
        changed=scanFinished=0;
        dirty=true;
    }
    // Completion is checked on every tick above. While the compositor
    // moves the lines, only redraw the counters and path at reading speed.
    if (page==Page::Scanning && (reduceMotion || scanComposited)) {
        if (t+.001<scanPaintAt) return dirty;
        scanPaintAt=t+(reduceMotion?.095:.08);
        return true;
    }
    return dirty || animating();
}

bool Interface::animating() const {
    return !reduceMotion && sheet==Sheet::None && (intro || changed || page==Page::Scanning);
}

double Interface::nextTick() const {
    // A display link drives animation where available. This is the fallback
    // for older systems and the independent schedule for background work.
    if (page==Page::Scanning) {
        if (scanning && scanning->progress.seconds()<.064) return .008;
        return reduceMotion?.095:1./60;
    }
    if (animating()) return 1./60;
    if (listing || filtering || revealing || queryAt) return .008;
    if (hoverAt) return .055;
    if (checking) return .1;
    if (!notice.empty()) return .2;
    return 0;
}
void Interface::selectDrive(size_t index) {
    if (index>=drives.size() || selected==index) return;
    meterStart=meter(); selected=index; changed=now();
}
double Interface::meter() const {
    double v=selected<drives.size()?drives[selected].fraction():0;
    if (!changed || reduceMotion) return v;
    double t=std::clamp((now()-changed)/.54,0.,1.);
    return meterStart+(v-meterStart)*t*t*(3-2*t);
}
const std::vector<Entry*>& Interface::rows() const {
    static const std::vector<Entry*> empty;
    if (!current) return empty;
    if (largest || searching) return shown?shown->items:empty;
    return current->order(disk);
}
Entry* Interface::focused() const {
    if (sheet==Sheet::Details && inspected) return inspected;
    if (hover.entry && (hover.op==Op::Go || hover.op==Op::Sector || hover.op==Op::OpenInFinder))
        return hover.entry;
    if (keyboard>=0 && size_t(keyboard)<rows().size()) return rows()[size_t(keyboard)];
    return current;
}
const Sector* Interface::selectedSector() const {
    if (hover.op==Op::Sector && hover.level<chart.depth && hover.index<chart.rings[hover.level].size())
        return &chart.rings[hover.level][hover.index];
    return chart.branch(focused());
}
void Interface::showSheet(Sheet value,Entry* e) {
    if (value==Sheet::Details && !e) return;
    sheet=value; inspected=e;
    if (sheet!=Sheet::None) intro=changed=scanFinished=0;
    modalScroll=modalMax=0;
    resetHit();
    if (searching) host.focusSearch(value==Sheet::None);
}
void Interface::activate(Action a,bool command,bool inspect,int clicks) {
    if (a.op==Op::CheckUpdate && !inspect && sheet==Sheet::None) {
        if (checking) return;
        if (update.available) {
            if (page==Page::Scanning) alert("Обновление можно скачать после сканирования.");
            else showSheet(Sheet::Update);
        } else if (auto request=host.updateRequest()) {
            notice.clear();
            checking=launch<Release>([request](Progress&){ return request(); });
        }
        return;
    }
    if (a.op==Op::Download && sheet==Sheet::Update && update.available && !inspect) {
        if (!host.openDownload(update.url())) alert("Не удалось открыть браузер.");
        else { showSheet(Sheet::None); alert("Загрузка открыта в браузере."); }
        return;
    }
    if (page==Page::Scanning) {
        if (a.op==Op::Stop && scanning) scanning->stop();
        return;
    }
    if (sheet!=Sheet::None && a.op!=Op::Close && a.op!=Op::Help && a.op!=Op::Fonts &&
        a.op!=Op::Copy && a.op!=Op::Reveal && a.op!=Op::Parent && a.op!=Op::Go) return;
    if (inspect) {
        if (a.entry) showSheet(Sheet::Details,a.entry);
        return;
    }
    if (a.op==Op::Sector) {
        if (a.level>=chart.depth || a.index>=chart.rings[a.level].size()) return;
        auto part=chart.rings[a.level][a.index];
        if (part.grouped()) {
            if (part.owner!=current) folder(part.owner);
            else { cancelSearch(); largest=false; resetList(); }
            ensureRow(part.index);
            alert("Мелкие объекты собраны вместе. Первый из них выделен в списке.");
            return;
        }
        a={Op::Go,part.entry};
    }
    if (a.op==Op::Go && a.entry && (command || !a.entry->directory)) a.op=Op::Reveal;
    switch (a.op) {
        case Op::Choose: host.choose(); break;
        case Op::Disks:
            if (page!=Page::Map) break;
            cancel(revealing);
            cancelSearch(); resetHit();
            page=Page::Home; homeScroll=0; intro=changed=now(); meterStart=0;
            refresh();
            break;
        case Op::Refresh: refresh(); break;
        case Op::Help: showSheet(Sheet::Help); break;
        case Op::Fonts: showSheet(Sheet::Fonts); break;
        case Op::Close: showSheet(Sheet::None); break;
        case Op::Drive:
            if (a.index<drives.size()) {
                selectDrive(a.index);
                if (clicks>=2) begin(drives[selected].path);
            }
            break;
        case Op::Start: if (selected<drives.size()) begin(drives[selected].path); break;
        case Op::Quick: if (a.index<quick.size()) begin(quick[a.index].second); break;
        case Op::Resume: if (current) folder(current,false); break;
        case Op::Report: if (data) showSheet(Sheet::Report); break;
        case Op::Details: showSheet(Sheet::Details,a.entry?a.entry:focused()); break;
        case Op::Copy:
        case Op::OpenInFinder:
        case Op::Reveal: {
            Entry* item=a.entry?a.entry:focused();
            if (!data || !item) break;
            if (sheet==Sheet::Details) showSheet(Sheet::None);
            if (a.op==Op::Copy) host.copy(data->full(item));
            else {
                cancel(revealing);
                const bool openFolder=a.op==Op::OpenInFinder && item->directory;
                revealing=launch<FinderItem>([tree=data,item,openFolder,request=host.backgroundReveal()](Progress& p) {
                    check(p.stopped);
                    if (!unchanged(*tree,item)) return FinderItem{};
                    FinderItem found{tree->full(item),item->directory,openFolder};
                    check(p.stopped);
                    if (request) request(found);
                    return found;
                });
            }
            break;
        }
        case Op::Parent: if (a.entry && a.entry->parent) folder(a.entry->parent); break;
        case Op::Go: if (a.entry && a.entry->directory) folder(a.entry->folder()); break;
        case Op::Back:
        case Op::Forward: {
            auto& src=a.op==Op::Back?back:forward;
            auto& dst=a.op==Op::Back?forward:back;
            if (current && !src.empty()) {
                push(dst,current);
                Folder* to=src.back(); src.pop_back(); folder(to,false);
            }
            break;
        }
        case Op::Up: if (current && current->parent) folder(current->parent); break;
        case Op::Disk:
        case Op::Logical: {
            bool metric=a.op==Op::Disk;
            if (!current || disk==metric) break;
            disk=metric;
            chart=Chart(current,disk);
            ++revision; changed=now(); scanFinished=0;
            updateList();
            break;
        }
        case Op::Contents:
        case Op::Largest:
            if (current && (largest!=(a.op==Op::Largest) || searching)) {
                cancelSearch(); largest=a.op==Op::Largest; updateList();
            }
            break;
        case Op::Search:
            if (page!=Page::Map) break;
            if (searching) cancelSearch();
            else { searching=true; query.clear(); host.focusSearch(true); }
            updateList();
            break;
        default: break;
    }
}
void Interface::escape() {
    if (sheet!=Sheet::None) showSheet(Sheet::None);
    else if (page==Page::Scanning) activate({Op::Stop});
    else if (searching) activate({Op::Search});
    else if (page==Page::Map) activate({Op::Disks});
}
void Interface::ensureRow(size_t i) {
    if (i>=rows().size()) return;
    keyboard=int64_t(i);
    double top=i*rowHeight;
    if (top<scroll) scroll=top;
    else if (top+rowHeight>scroll+listBox.h) scroll=std::max(0.,top+rowHeight-listBox.h);
    resetHit();
}
void Interface::keyMove(int amount) {
    if (sheet!=Sheet::None) { modalScroll=std::clamp(modalScroll+amount*36.,0.,modalMax); return; }
    if (page==Page::Home && !drives.empty()) {
        selectDrive(size_t(std::clamp<int64_t>(int64_t(selected)+amount,0,int64_t(drives.size())-1)));
        return;
    }
    if (page!=Page::Map || rows().empty()) return;
    auto i=std::clamp<int64_t>(keyboard<0?0:keyboard+amount,0,int64_t(rows().size())-1);
    ensureRow(size_t(i));
}
void Interface::keyEnter(bool command) {
    if (sheet!=Sheet::None || page==Page::Scanning) return;
    if (page==Page::Home) { activate({Op::Start}); return; }
    if (!rows().empty() && (keyboard>=0 || searching)) {
        auto i=keyboard>=0?size_t(keyboard):0;
        if (i<rows().size()) activate({Op::Go,rows()[i]},command);
    }
}
Action Interface::hit(Point pos) const {
    for (auto it=targets.rbegin();it!=targets.rend();++it) if (it->rect.contains(pos)) return it->action;
    if (page!=Page::Map || sheet!=Sheet::None || radius<=0) return {};
    const double x=pos.x-center.x,y=pos.y-center.y;
    double r=std::hypot(x,y);
    if (r>=radius) return {};
    double inner=chart.centerRadius(radius);
    if (r<inner) return {current->parent?Op::Up:Op::Details,current};
    auto level=unsigned((r-inner)*std::max(chart.depth,1u)/(radius-inner));
    auto p=chart.hit(std::fmod(std::atan2(x,-y)+tau,tau),level);
    if (!p) return {};
    return {Op::Sector,p->entry,size_t(p-chart.rings[level].data()),level};
}
bool Interface::point(Point p) {
    auto item=hit(p);
    if (item==hover) return false;
    hover=item;
    preview=false;
    hoverAt=(item.op==Op::Sector || item.op==Op::Go) && item.entry && item.entry->directory &&
        !item.entry->folder()->children.empty() && sheet==Sheet::None && !largest && !searching ? now()+.34 : 0;
    return true;
}
void Interface::clicked(Point p,bool command,bool right,int clicks) {
    auto a=hit(p);
    if (a.op==Op::Scroll) {
        if (thumb.contains(p)) {
            dragging=true;
            scrollStart=scroll; scrollPointer=p.y;
        } else wheel(p,p.y<thumb.y?-listBox.h:listBox.h);
        return;
    }
    activate(a,command,right,clicks);
}
bool Interface::wheel(Point p,double dy) {
    if (dy==0 || !std::isfinite(dy)) return false;
    auto adjust=[&](double& value,double max) {
        double old=value;
        value=std::clamp(old+dy,0.,max);
        if (old==value) return false;
        resetHit(); keyboard=-1; return true;
    };
    if (sheet!=Sheet::None) return adjust(modalScroll,modalMax);
    if (page==Page::Home) return adjust(homeScroll,homeMax);
    if (page==Page::Map && (listBox.contains(p) || track.contains(p))) return adjust(scroll,scrollMax);
    return false;
}
void Interface::drag(Point p) {
    if (!dragging || track.h<=thumb.h) return;
    scroll=std::clamp(scrollStart+(p.y-scrollPointer)*scrollMax/(track.h-thumb.h),0.,scrollMax);
    targets.clear();
    keyboard=-1; hover={}; preview=false; hoverAt=0;
}
} // namespace orbit
