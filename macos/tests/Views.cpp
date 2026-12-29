#include "../../shared/tests/Fixture.hpp"
#include <cassert>
#include <cstdio>
#include <thread>

using namespace orbit;
namespace orbit {
// No dependency on an actual disk, desktop or graphical session.
std::vector<Volume> volumes() { return {}; }
bool unchanged(const Tree&,const Entry* e) { return e->name()!="Обмен"; }
bool unicodeMatch(View name,View query) { return name.find(query)!=View::npos; }
std::shared_ptr<Tree> scan(const Text& path,Progress& p,ScanOptions) {
    if (path=="/bad") throw std::runtime_error("Доступ запрещён");
    while (!p.stopped.load()) std::this_thread::yield();
    throw Cancelled{};
}
}
namespace {
constexpr Bytes GB=1ull<<30;
struct Host : Platform {
    int picks=0;
    bool focused=false,isDirectory=false,openFolder=false;
    Text copied,revealed,download;
    ReleaseRequest request=nullptr;
    ReleaseRequest updateRequest() const override { return request; }
    bool openDownload(const Text& address) override { download=address; return true; }
    void choose() override { ++picks; }
    void copy(const Text& path) override { copied=path; }
    void reveal(const FinderItem& item) override {
        revealed=item.path; isDirectory=item.directory; openFolder=item.openFolder;
    }
    void focusSearch(bool on) override { focused=on; }
};
// Optional portable drawing stream. This exercises the very same calls as
// the Cocoa renderer and permits offline visual regression on another OS.
struct Capture final : Paint {
    FILE* out=nullptr;
    unsigned depth=0,labels=0,pointers=0;
    std::vector<Text> strings;
    void open(const Text& path) {
        out=std::fopen(path.c_str(),"wb");
        assert(out);
    }
    void close() {
        assert(!depth);
        if (out) std::fclose(out);
        out=nullptr;
    }
    ~Capture() { close(); }
    void cmd(char tag,std::initializer_list<double> data={}) {
        for (auto v:data) assert(std::isfinite(v));
        if (!out) return;
        std::fputc(tag,out);
        std::fputc(int(data.size()),out);
        std::fwrite(data.begin(),sizeof(double),data.size(),out);
    }
    void fill(Rect r,Color c,double rad,double op) override { cmd('F',{r.x,r.y,r.w,r.h,double(c),rad,op}); }
    void frame(Rect r,Color c,double rad,double w) override { cmd('R',{r.x,r.y,r.w,r.h,double(c),rad,w}); }
    void line(Point a,Point b,Color c,double w) override { cmd('L',{a.x,a.y,b.x,b.y,double(c),w}); }
    void path(const Point* pts,size_t n,Color c,double w,bool fill) override {
        cmd('P',{double(n),double(c),w,double(fill)});
        if (out) std::fwrite(pts,sizeof(Point),n,out);
    }
    void contour(const Point* pts,size_t n,Color a,Color b,Color c,double w) override {
        cmd('G',{double(n),double(a),double(b),double(c),w});
        if (out) std::fwrite(pts,sizeof(Point),n,out);
    }
    void arc(Point a,double r,double start,double span,Color c,double w) override {
        if (w==2.4 && c==accent) ++pointers;
        cmd('A',{a.x,a.y,r,start,span,double(c),w});
    }
    void circle(Point a,double r,Color c,double w) override { cmd('O',{a.x,a.y,r,double(c),w}); }
    void wedge(Point a,double inner,double outer,double start,double span,Color c,bool hatch) override {
        assert(inner>=0 && outer>inner && span>0 && span<=tau+1.e-7);
        cmd('W',{a.x,a.y,inner,outer,start,span,double(c),double(hatch)});
    }
    void label(View s,Rect r,double size,Color c,Face face,Align align,bool middle) override {
        assert(r.w>0 && r.h>0 && size>0);
        strings.emplace_back(s);
        ++labels;
        cmd('T',{r.x,r.y,r.w,r.h,size,double(c),double(face),double(align),double(middle),double(s.size())});
        if (out) std::fwrite(s.data(),1,s.size(),out);
    }
    void save() override { ++depth; cmd('S'); }
    void restore() override { assert(depth); --depth; cmd('E'); }
    void clip(Rect r) override { cmd('C',{r.x,r.y,r.w,r.h}); }
    void clipWedge(Point c,double r,double start,double span) override { cmd('D',{c.x,c.y,r,start,span}); }
    void alpha(double x) override { assert(x>=0 && x<=1); cmd('B',{x}); }
    double front=0;
    void reveal(Point,double inner,double outer,double opacity) override {
        assert(inner>0 && outer>inner && opacity>=0 && opacity<=1);
        front=outer;
    }
    void scaleAround(Point,double factor) override { assert(factor>.95 && factor<=1); }
};
void wait(Interface& ui) {
    auto start=now();
    while (ui.filtering || ui.scanning || ui.queryAt || ui.revealing || ui.checking) {
        ui.tick(); assert(now()-start<5);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}
}
int main(int argc,char** argv) {
    static_assert(sizeof(Point)==16);
    Host host;
    {
        Interface motion(host);
        Capture screen;
        motion.intro=now();
        motion.drives={{"/Data","Данные","APFS",100*GB,22*GB}};
        assert(motion.animating() && motion.nextTick()>0);
        motion.draw(screen,1150,754);
        assert(screen.front>0);
        // Verify a complete breath at 120 Hz, including the seam between
        // cycles. All radii are fractions of the stationary outer dial.
        auto start=ScanWave::at(0);
        auto full=ScanWave::at(ScanWave::period/2);
        assert(start.edge*start.scale<.64 && full.edge*full.scale*ScanWave::softStart>.9);
        auto past=start;
        for (int i=1;i<=696;++i) {
            double elapsed=i/120.;
            auto wave=ScanWave::at(elapsed);
            assert((i<=348?wave.edge>=past.edge:wave.edge<=past.edge));
            assert(std::abs(wave.edge-past.edge)<.003 && wave.scale>.96 && wave.scale<=1);
            assert(std::abs(ScanWave::at(elapsed+ScanWave::period).edge-wave.edge)<1e-10);
            past=wave;
        }
        assert(std::abs(past.edge-start.edge)<1e-10);
        motion.intro=0;
        motion.page=Page::Scanning;
        screen.pointers=0;
        motion.scanning=std::make_shared<Job<std::shared_ptr<Tree>>>();
        double previous=0;
        for (double t:{.01,.22,.46,.72,.95}) {
            motion.scanOrigin=now()-t;
            motion.draw(screen,1150,754);
            assert(screen.front>previous && screen.depth==0);
            previous=screen.front;
        }
        assert(screen.pointers==0);
        motion.scanComposited=true;
        motion.scanPaintAt=now()+10;
        assert(!motion.tick() && motion.animating());
        // Complete while the wave is still at the inner edge and the
        // next text refresh is not due yet.
        motion.scanOrigin=now();
        motion.scanning->result=example();
        motion.scanning->done=true;
        assert(motion.tick() && motion.page==Page::Map && motion.current==motion.data->root);
        assert(motion.scanFinished && motion.animating());
        motion.draw(screen,1150,754);
        assert(!motion.targets.empty() && !screen.depth);
        motion.changed=now()-1;
        assert(motion.tick() && !motion.animating() && !motion.nextTick());
        motion.page=Page::Scanning; motion.scanVisible=false;
        motion.scanning=std::make_shared<Job<std::shared_ptr<Tree>>>();
        motion.scanning->result=example(); motion.scanning->done=true;
        assert(motion.tick() && motion.page==Page::Map && !motion.scanFinished);
        motion.reduceMotion=true;
        assert(motion.tick() && !motion.animating() && !motion.nextTick());
        screen.front=0;
        motion.page=Page::Home;
        motion.draw(screen,1150,754);
        assert(!screen.front);
        puts("PASS  breathing cycle, no pointer, immediate map, reduced motion and idle redraw");
    }
    Interface ui(host);
    ui.reduceMotion=true;
    Capture paint;
    auto frame=[&](View name="",int w=1150,int h=754) {
        if (!name.empty() && argc>1) {
            paint.open(Text(argv[1])+"/"+Text(name)+".orb");
            paint.cmd('V',{double(w),double(h)});
        }
        paint.labels=0;
        paint.strings.clear();
        ui.draw(paint,w,h);
        assert(paint.labels>2 && paint.labels<400);
        for (auto& t:ui.targets) {
            assert(t.rect.x>=0 && t.rect.y>=0 && t.rect.x+t.rect.w<=w+1 && t.rect.y+t.rect.h<=h+1);
        }
        paint.close();
    };
    auto button=[&](Op op,size_t index=0) -> Point {
        for (auto it=ui.targets.rbegin();it!=ui.targets.rend();++it)
            if (it->action.op==op && it->action.index==index) return it->rect.center();
        std::fprintf(stderr,"Missing op %d index %zu\n",int(op),index); std::abort();
    };
    auto click=[&](Op op,size_t index=0){ui.clicked(button(op,index),false,false,1);};
    ui.drives={{"/System/Volumes/Data","Данные Mac","APFS",953*GB,256*GB},
               {"/Volumes/Archive","Архив","APFS",1863*GB,1126*GB,true}};
    ui.quick={{"Загрузки","/Downloads"},{"Рабочий стол","/Desktop"},{"Документы","/Documents"}};
    frame("home");
    assert(parseVersion("1.10.0")>parseVersion("1.9.9"));
    assert(parseVersion(version));
    for (auto tag:{"1.9","v1","v1.09.1","v1.8.0-rc","v1.2.3/../../","v1.2.3.4","v1..3","v9999999.1.1"}) {
        try { Release::fromTag(tag); assert(false); } catch (const std::runtime_error&) {}
    }
    host.request=[] { return Release::fromTag("v"+Text(version)); };
    click(Op::CheckUpdate); wait(ui);
    assert(ui.notice=="У вас последняя версия OrbitDisk" && host.download.empty());
    host.request=[]() -> Release { throw std::runtime_error(offline); };
    click(Op::CheckUpdate); wait(ui);
    assert(ui.notice==offline && !ui.update.available);
    host.request=[] {
        auto release=Release::fromTag("v22.1.0");
        release.asset(installer,"uploaded","https://example.org/");
        release.asset("other","uploaded",release.url());
        release.asset(installer,"new",release.url());
        return release;
    };
    click(Op::CheckUpdate); wait(ui);
    assert(!ui.update.available && ui.sheet==Sheet::None);
    host.request=[] {
        auto release=Release::fromTag("v22.1.0");
        release.asset(installer,"uploaded",release.url());
        return release;
    };
    click(Op::CheckUpdate); wait(ui);
    assert(ui.sheet==Sheet::Update && host.download.empty());
    frame("update",896,588); ui.escape(); frame();
    click(Op::CheckUpdate); frame(); click(Op::Download);
    assert(host.download==Text(releaseBase)+"v22.1.0/"+Text(installer));
    assert(ui.sheet==Sheet::None);
    ui.update={}; ui.notice.clear(); frame();
    puts("PASS  update checking, numeric versions, trusted platform assets and user confirmation");
    click(Op::Drive,1);
    frame("small",896,588);
    assert(ui.selected==1 && ui.homeMax==0);
    click(Op::Choose); assert(host.picks==1);
    click(Op::Help); frame("help");
    ui.escape();
    auto data=example();
    ui.display(data);
    frame("map");
    frame("map-small",896,588);
    assert(ui.hit(button(Op::CheckUpdate)).op==Op::CheckUpdate);
    assert(ui.hit(button(Op::Report)).op==Op::Report);
    for (unsigned level=0;level<5;++level) {
        for (unsigned i=0;i<2000;++i) {
            double a=tau*i/2000;
            const Sector* expected=nullptr;
            for (auto& part:ui.chart.rings[level])
                if (a>=part.start && a<part.start+part.span) {expected=&part; break;}
            assert(ui.chart.hit(a,level)==expected);
        }
        for (auto& part:ui.chart.rings[level]) {
            auto core=ui.chart.centerRadius(ui.radius);
            auto v=polar(ui.center,core+(ui.radius-core)*(level+.5)/ui.chart.depth,part.start+part.span/2);
            auto h=ui.hit(v);
            assert(h.op==Op::Sector && h.level==level && h.entry==part.entry);
        }
    }
    frame();
    auto row=button(Op::Go);
    ui.point(row); ui.preview=true;
    frame("hover");
    ui.clicked(row,false,true,1);
    frame("details");
    assert(ui.inspected==data->locate("Проекты"));
    click(Op::Copy);
    assert(host.copied=="/System/Volumes/Data/Проекты");
    ui.activate({Op::Reveal,data->locate("Проекты")}); wait(ui);
    assert(host.isDirectory && !host.openFolder && host.revealed==host.copied);
    // The row and its Finder button must remain separate at all window sizes.
    for (int w:{896,1056,1150,1440}) {
        frame("",w,588);
        auto jump=button(Op::OpenInFinder);
        assert(ui.hit(jump).entry==ui.rows().front() && ui.hit(button(Op::Go)).op==Op::Go);
        ui.point(jump);
        assert(ui.focused()==ui.rows().front());
        ui.clicked(jump,false,false,1); wait(ui);
        assert(host.openFolder && host.revealed==host.copied && ui.current==data->root && ui.back.empty());
        ui.clicked(jump,true,false,1); wait(ui);
        assert(host.openFolder && host.revealed==host.copied);
        ui.clicked(button(Op::Go),true,false,1); wait(ui);
        assert(!host.openFolder && host.revealed==host.copied);
    }
    ui.activate({Op::OpenInFinder,data->locate("Обмен")}); wait(ui);
    assert(host.revealed==host.copied && !ui.notice.empty());
    frame(); click(Op::Go); assert(ui.current->name()=="Проекты"); frame("folder");
    click(Op::OpenInFinder); wait(ui);
    assert(host.openFolder && host.revealed=="/System/Volumes/Data/Проекты/Отель");
    assert(ui.current->name()=="Проекты" && ui.back.size()==1);
    ui.clicked(ui.center,false,false,1);
    assert(ui.current==data->root);
    frame(); click(Op::Back); assert(ui.current->name()=="Проекты");
    frame(); click(Op::Forward); assert(ui.current==data->root);
    frame(); click(Op::Logical); assert(!ui.disk);
    frame(); click(Op::Largest); wait(ui);
    assert(ui.rows().size()==500 && !ui.rows().front()->directory);
    frame("largest");
    click(Op::OpenInFinder,1); wait(ui);
    assert(!host.openFolder && !host.isDirectory && host.revealed==data->full(ui.rows()[1]));
    ui.clicked(button(Op::Go),false,false,1); wait(ui);
    assert(!host.isDirectory && host.revealed==data->full(ui.rows()[0]));
    frame(); click(Op::Search); ui.setQuery("проект"); wait(ui);
    frame("search");
    assert(ui.rows().size()==1 && host.focused);
    click(Op::OpenInFinder); wait(ui);
    assert(host.openFolder && host.revealed==host.copied && ui.searching && ui.current==data->root);
    ui.escape(); assert(!host.focused && ui.rows().size()==500);
    frame(); click(Op::Report); frame("report"); ui.escape();
    ui.begin("/bad"); wait(ui); assert(ui.page==Page::Map && ui.data==data && ui.notice=="Доступ запрещён");
    ui.begin("/Examples/Documents");
    ui.scanPaintAt=now()+10;
    assert(!ui.tick());
    ui.scanPaintAt=0;
    assert(ui.tick() && ui.nextTick()>0);
    ui.scanning->progress.files=254940;
    ui.scanning->progress.folders=22560;
    ui.scanning->progress.bytes=540*GB;
    ui.scanning->progress.update("Проекты/Отель/Документация/2026");
    frame("scan");
    ui.escape(); wait(ui); assert(ui.page==Page::Map && ui.data==data);
    auto restricted=example();
    auto parent=restricted->locate("Проекты");
    auto blocked=restricted->locate("Проекты/Отель");
    blocked->error=13;
    blocked->children.clear(); blocked->alternate.clear();
    ui.page=Page::Scanning;
    ui.display(restricted,"Проекты/Отель");
    assert(ui.page==Page::Map && ui.current==parent && ui.sheet==Sheet::None && !ui.notice.empty());
    frame();
    ui.activate({Op::Go,blocked});
    assert(ui.sheet==Sheet::Details && ui.inspected==blocked); ui.escape();
    ui.display(restricted,"Проекты/Удалено");
    assert(ui.page==Page::Map && ui.current==parent); frame();
    auto details=[&](Bytes length,Bytes allocation,View a,View b,View name) {
        auto t=std::make_shared<Tree>("/Examples/Downloads","Загрузки",1);
        auto f=t->shards[0]->file(t->root,"Материалы проекта.zip",length,allocation,2);
        Stop stop{false};
        t->finish(stop);
        ui.display(t);
        ui.showSheet(Sheet::Details,f);
        frame(name);
        auto field=[&](View label,View expected) {
            auto it=std::find(paint.strings.rbegin(),paint.strings.rend(),label);
            assert(it!=paint.strings.rend() && it!=paint.strings.rbegin() && *(it-1)==expected);
        };
        field("Размер файлов",a);
        field("На диске",b);
        ui.escape();
    };
    details(1371951271,1371955200,"1,28 ГБ","1,28 ГБ","file-gb");
    details(1572864,2097152,"1,5 МБ","2 МБ","file-mb");
    details(1,0,"<0,01 МБ","0 МБ","file-tiny");
    puts("PASS  details use GB and MB for both size fields");
    auto dense=std::make_shared<Tree>("/Projects","Большая папка с материалами проекта концертного зала",1);
    auto& store=*dense->shards[0];
    for (int i=0;i<100000;++i) store.file(dense->root,"Музей архитектуры — поперечный разрез "+
            std::to_string(100000+i)+".pdf",i,4096,2+i);
    Stop done{false}; dense->finish(done);
    ui.disk=true; ui.display(dense); frame("dense",896,588);
    assert(ui.chart.rings[0].size()==1 && ui.chart.rings[0][0].grouped() && paint.labels<75);
    assert(ui.wheel(ui.listBox.center(),1e9)); frame("",896,588);
    assert(ui.scroll==ui.scrollMax);
    click(Op::OpenInFinder,99999); wait(ui);
    assert(host.revealed==dense->full(ui.rows().back()) && !host.openFolder && ui.scroll==ui.scrollMax);
    assert(ui.hit({button(Op::OpenInFinder,99999).x,ui.listBox.y+ui.listBox.h+1}).op!=Op::OpenInFinder);
    ui.keyMove(1); frame(); assert(ui.keyboard==0 && ui.scroll==0);
    click(Op::Search); ui.setQuery("музей"); wait(ui);
    assert(ui.rows().size()==500 && ui.shown->matches==100000);
    ui.setQuery("музей архитектуры — поперечный разрез 199999.pdf"); wait(ui);
    assert(ui.rows().size()==1 && ui.rows().front()==dense->root->children.back());
    ui.setQuery("музей"); ui.setQuery("99999"); ui.setQuery("перечный");
    ui.activate({Op::Logical}); wait(ui);
    assert(ui.shown->matches==100000 && ui.rows().front()->logical==99999);
    for (int w:{896,940,1150,1440,1920}) for (int h:{588,670,895,1120}) frame("",w,h);
    ui.escape();
    ui.activate({Op::Disks}); ui.listing.reset();
    frame("resume",896,588);
    click(Op::Resume); assert(ui.current==dense->root && ui.page==Page::Map);
    puts("PASS  map, 10000 polar tests, messages, history, Finder, cancel, search races and 100000 virtual rows");
}
