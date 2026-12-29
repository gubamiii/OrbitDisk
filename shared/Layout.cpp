#include "Interface.hpp"
#include <cstring>

namespace orbit {
namespace {
constexpr Color panel=0x22231f,hoverBg=0x2b2c26,quiet=0x77786e;
constexpr double header=62,footer=43;
#ifdef _WIN32
constexpr double logoX=36,caption=143;
constexpr auto viewer="в Проводнике";
#else
constexpr double logoX=108,caption=0;
constexpr auto viewer="в Finder";
#endif
Text ordinal(size_t i) { return (i<9?"0":"")+std::to_string(i+1); }
Rect clipRect(Rect a,Rect b) {
    double x=std::max(a.x,b.x),y=std::max(a.y,b.y);
    return {x,y,std::max(0.,std::min(a.x+a.w,b.x+b.w)-x),std::max(0.,std::min(a.y+a.h,b.y+b.h)-y)};
}
void icon(Paint& p,Point c,View name,Color color=soft,double s=1) {
    auto point=[&](double x,double y)->Point{return {c.x+x*s,c.y+y*s};};
    auto line=[&](double x1,double y1,double x2,double y2) {
        p.line(point(x1,y1),point(x2,y2),color,1.45*s);
    };
    auto stroke=[&](std::initializer_list<Point> a) {
        std::array<Point,16> b{};
        size_t n=0;
        for (auto v:a) b[n++]=point(v.x,v.y);
        p.path(b.data(),n,color,1.45*s);
    };
    if (name=="folder") {
        stroke({{-9,6},{-9,-7},{-3,-7},{0,-4},{7,-4},{7,-1}});
        stroke({{-9,6},{-6,-1},{10,-1},{7,6},{-9,6}});
    } else if (name=="finder") {
        stroke({{8,1},{8,6},{7,7},{-8,7},{-9,6},{-9,-6},{-8,-7},{-3,-7},{0,-4},{2,-4}});
        line(1,1,9,-7);
        stroke({{4,-7},{9,-7},{9,-2}});
    } else if (name=="update") {
        p.arc(c,8*s,.65,tau-1.3,color,1.35*s);
        line(0,-7,0,2.6);
        stroke({{-3.2,-.6},{0,2.6},{3.2,-.6}});
    } else if (name=="refresh") {
        p.arc(c,7*s,1.94,5.3,color,1.5*s);
        stroke({{6,-8},{6,-3},{1,-3}});
    } else if (name=="help") {
        p.circle(c,7.6*s,color,1.4*s);
        p.label("?",{c.x-7*s,c.y-8*s,14*s,16*s},13*s,color,Face::Bold,Align::Center);
    } else if (name=="info") {
        p.circle(c,7.4*s,color,1.4*s);
        p.circle(point(0,-3.3),.95*s,color);
        line(0,0,0,4);
    } else if (name=="disk") {
        stroke({{-8,2},{-6,-5},{6,-5},{8,2},{8,6},{-8,6},{-8,2},{8,2}});
        line(-5,4,-3,4); line(4,4,4.5,4);
    } else if (name=="desktop") {
        p.frame({c.x-8*s,c.y-6*s,16*s,11*s},color,1.5*s,1.3*s);
        line(0,5,0,8); line(-4,8,4,8);
    } else if (name=="download") {
        line(0,-8,0,2); stroke({{-4,-1},{0,3},{4,-1}});
        stroke({{-7,3},{-7,7},{7,7},{7,3}});
    } else if (name=="file") {
        stroke({{-6,-8},{2,-8},{6,-4},{6,8},{-6,8},{-6,-8}});
        stroke({{2,-8},{2,-4},{6,-4}});
        line(-3,0,3,0); line(-3,3,1,3);
    } else if (name=="close") {
        line(-5,-5,5,5); line(5,-5,-5,5);
    } else if (name=="next") stroke({{-2,-5},{3,0},{-2,5}});
    else if (name=="back") stroke({{2,-5},{-3,0},{2,5}});
    else if (name=="diagonal") { line(-5,5,5,-5); stroke({{-3,-5},{5,-5},{5,3}}); }
    else if (name=="search") {
        p.circle(point(-2,-2),5.8*s,color,1.55*s); line(2.5,2.5,7.5,7.5);
    } else if (name=="arrow") { line(-10,0,10,0); stroke({{3,-7},{10,0},{3,7}}); }
    else if (name=="shield") {
        stroke({{0,-8},{7,-5},{6,3},{0,8},{-6,3},{-7,-5},{0,-8}});
        stroke({{-3,0},{-1,2},{3,-2}});
    } else if (name=="logo") {
        for (int i=0;i<10;++i) {
            double a=tau*i/10;
            std::array<Point,10> blade{};
            blade[0]=polar(c,6*s,a-.62);
            for (int j=0;j<8;++j) blade[j+1]=polar(c,16.7*s,a+.52*j/7.);
            blade[9]=polar(c,6*s,a-.18);
            p.path(blade.data(),blade.size(),color,0,true);
        }
    }
}
void scrollbar(Paint& p,Rect view,double amount,double max) {
    if (max<=0) return;
    double h=std::max(28.,view.h*view.h/(view.h+max));
    p.fill({view.x+view.w+7,view.y+(view.h-h)*amount/max,3,h},0x64645b,1.5);
}
}
void Interface::target(Rect rect,Action action,Text title) {
    if (rect.w>0 && rect.h>0) targets.push_back({rect,action,std::move(title)});
}

void Interface::draw(Paint& p,double w,double h) {
    targets.clear();
    if (w<500 || h<300) { p.fill({0,0,w,h},dark); return; }
    double split=std::round(w*.57),bottom=h-footer;
    bool map=page==Page::Map,busy=page==Page::Scanning;
    p.fill({0,0,w,h},dark);
    p.line({0,header-.5},{w,header-.5},0x2c2d28);
    p.line({0,bottom+.5},{w,bottom+.5},rule);
    // Reserve room for the system window controls on their native side.
    icon(p,{logoX,31},"logo",accent,.94);
    p.label("OrbitDisk",{logoX+24,9,129,43},23.5,ink,Face::Display);
    auto topButton=[&](double x,double width,Op op,View name,Text title,bool showText) {
        Rect rect{x,13,width,36};
        Color c=hover.op==op?ink:soft;
        if (hover.op==op) p.fill(rect,hoverBg,7);
        icon(p,{x+18,31},name,c,name=="folder"?.83:1);
        if (showText) p.label(title,{x+34,12,width-38,38},14,c);
        target(rect,{op},std::move(title));
    };
    if (map) {
        p.line({logoX+162,19},{logoX+162,43},rule);
        topButton(logoX+174,94,Op::Disks,"disk","Диски",true);
    }
    if (!busy) {
        topButton(w-caption-256,153,Op::Choose,"folder","Выбрать папку",true);
        topButton(w-caption-98,36,Op::Refresh,"refresh","Обновить",false);
        topButton(w-caption-59,36,Op::Help,"help","Справка",false);
    }
    double left=32;
    center={split*.5,(header+50+bottom-59)/2};
    radius=std::min(split-20,bottom-header-109)/2-(map?17:5);
    for (double x:{left+2,split-left-2}) for (double y:{header+63,bottom-72}) {
        p.line({x-4.5,y},{x+4.5,y},0x616258,.85);
        p.line({x,y-4.5},{x,y+4.5},0x616258,.85);
    }
    Rect side{split+29,header,w-split-64,bottom-header};
    if (map) {
        drawChart(p);
        drawMap(p,side);
    } else {
        drawMeter(p);
        if (busy) drawScan(p,side);
        else drawHome(p,side);
    }
    double footerY=bottom+1;
    const Rect updateBox{w-118,footerY+5,98,32};
    const bool hot=hover.op==Op::CheckUpdate;
    const Color tone=update.available || hot?accent:checking?soft:muted;
    const Text hint=checking?"Проверяем обновления на GitHub…":
        update.available?"Доступна версия "+update.number:"Проверить обновления на GitHub";
    if (hot) p.fill(updateBox,hoverBg,6);
    p.label("v"+Text(version),{updateBox.x,updateBox.y,62,32},13,hot?ink:soft,Face::Body,Align::Right);
    icon(p,{updateBox.x+80,updateBox.y+16},update.available?"download":"update",tone,.96);
    target(updateBox,{Op::CheckUpdate},hint);
    double available=updateBox.x-56;
    Text status="Для анализа можно перетащить папку в окно";
    if (map && data) {
        auto n=data->skipped+data->errors;
        double bw=n?202:166;
        Rect report{updateBox.x-9-bw,footerY+5,bw,32};
        p.line({updateBox.x-3,footerY+13},{updateBox.x-3,footerY+29},rule);
        auto title=n?"Пропущено  "+number(n):"О сканировании";
        Color c=n?0xf6ad89:soft;
        if (hover.op==Op::Report) p.fill(report,hoverBg,6);
        icon(p,{report.x+17,report.y+16},"info",c,.92);
        p.label(title,{report.x+34,report.y,bw-38,32},13,c);
        target(report,{Op::Report},title);
        available=report.x-56;
        if (hover.op==Op::OpenInFinder && hover.entry)
            status=Text("Открыть ")+viewer+"    ·    "+visible(data->full(hover.entry));
        else if (focused() && (focused()!=current || keyboard>=0))
            status=visible(data->full(focused()));
        else status="Файлов  "+number(data->root->files)+"     ·     Папок  "+number(data->root->folders)+
                    "     ·     "+duration(data->seconds);
    } else if (busy) status=scanning && scanning->progress.stopped.load()?
        "Ожидание завершения текущего чтения":"Esc    Остановить сканирование";
    if (hot || checking) status=hint;
    icon(p,{35,footerY+20},hot || checking?"update":"shield",0xb5b3a9,.84);
    p.label(status,{51,footerY,available,footer-2},12.5,soft,Face::Body,Align::Left,true);
    if (sheet!=Sheet::None) drawSheet(p,w,h);
    if (!notice.empty()) {
        double width=std::min(w-56.,std::max(280.,double(notice.size())*4.25+42.));
        Rect r{(w-width)/2,bottom-58,width,45};
        p.fill(r,0x35362e,9);
        p.frame(r,0x515247,9,1);
        p.label(notice,{r.x+14,r.y,r.w-28,r.h},14,ink,Face::Body,Align::Center);
        target(r,{Op::Background},{});
    }
}

void Interface::drawHome(Paint& p,Rect area) {
    double split=center.x*2;
    bool compact=area.h<565;
    double x=area.x+6,w=area.w-6;
    if (selected<drives.size()) {
        auto& d=drives[selected];
        p.circle({34,header+31},3.5,accent);
        p.label(visible(d.name),{49,header+15,split-225,32},14,ink,Face::Bold);
        p.label(d.format+"    "+sizeText(d.capacity),{split-194,header+15,163,32},12.5,muted,Face::Body,Align::Right);
        double y=area.y+area.h-35;
        p.circle({center.x-154,y},3.6,accent);
        p.label("Занято",{center.x-143,y-14,57,28},13,muted);
        p.label(sizeText(d.used()),{center.x-85,y-14,76,28},13,ink);
        p.line({center.x-4,y-5},{center.x-4,y+5},0x51534a);
        p.circle({center.x+19,y},3.3,muted,.9);
        p.label("Свободно",{center.x+30,y-14,73,28},13,muted);
        p.label(sizeText(d.free),{center.x+104,y-14,85,28},13,ink);
    }
    const double row=compact?66:79,shortcut=compact?38:44;
    double content=(compact?65:80)+std::max(1.,double(drives.size()))*row+
        (drives.empty()?0:(compact?60:70))+(quick.empty()?0:(compact?41:64)+quick.size()*shortcut)+(current?46:0);
    homeBox={x-9,area.y+9,w+18,area.h-18};
    homeMax=std::max(0.,content-homeBox.h);
    homeScroll=std::clamp(homeScroll,0.,homeMax);
    double y=homeBox.y+std::max(0.,(homeBox.h-content)/2)-homeScroll;
    p.save(); p.clip(homeBox);
    p.label("Мои диски",{x-1,y,w-64,compact?50.:56.},compact?35:42,ink,Face::Display);
    if (!drives.empty())
        p.label(ordinal(selected)+" / "+ordinal(drives.size()-1),{x+w-90,y+7,90,50},13,muted,Face::Body,Align::Right);
    y+=compact?65:80;
    p.line({x,y},{x+w,y},rule,1.3);
    if (drives.empty()) {
        p.label(listing?"Загрузка дисков…":"Нет доступных локальных дисков",{x,y,w,row},15,muted);
        y+=row;
    }
    for (size_t i=0;i<drives.size();++i) {
        auto& d=drives[i];
        Rect r{x-6,y+1,w+12,row-2};
        double cy=y+row/2;
        if (clipRect(homeBox,r).h>0) {
            if (hover==Action{Op::Drive,nullptr,i}) p.fill(r,hoverBg,6);
            bool active=i==selected;
            icon(p,{x+18,cy},"disk",active?accent:soft,1.62);
            p.label(visible(d.name),{x+55,cy-23,w-88,24},16,ink,Face::Bold);
            p.label(sizeText(d.free)+" свободно из "+sizeText(d.capacity),{x+55,cy-1,w-80,23},13,muted);
            p.circle({x+w-13,cy},active?6:8,active?accent:muted,active?5:1);
            target(clipRect(homeBox,r),{Op::Drive,nullptr,i},visible(d.name));
            p.line({x,y+row},{x+w,y+row},rule);
        }
        y+=row;
    }
    if (!drives.empty()) {
        y+=compact?12:20;
        Rect scanButton{x,y,w,compact?47.:50.};
        p.fill(scanButton,hover.op==Op::Start?0xff7857:accent,5);
        p.label("Сканировать диск",{x+18,y,w-66,scanButton.h},16,0x1b1a16,Face::Bold);
        icon(p,{x+w-27,y+scanButton.h*.5},"arrow",0x1b1a16);
        target(clipRect(homeBox,scanButton),{Op::Start},"Сканировать «"+visible(drives[selected].name)+"»");
        y+=scanButton.h;
    }
    if (!quick.empty()) {
        y+=compact?14:35;
        p.label("Б Ы С Т Р Ы Й   Д О С Т У П",{x,y,w,18},11,muted);
        y+=compact?27:29;
        for (size_t i=0;i<quick.size();++i) {
            Rect r{x-5,y,w+10,shortcut};
            if (hover==Action{Op::Quick,nullptr,i}) p.fill(r,hoverBg,6);
            icon(p,{x+10,y+shortcut*.5},i==0?"download":i==1?"desktop":"file",soft,.94);
            p.label(quick[i].first,{x+31,y,w-60,shortcut},15,ink);
            icon(p,{x+w-13,y+shortcut*.5},"diagonal",soft,.9);
            target(clipRect(homeBox,r),{Op::Quick,nullptr,i},quick[i].first);
            y+=shortcut;
        }
    }
    if (current) {
        y+=6;
        Rect resume{x-5,y,w+10,40};
        if (hover.op==Op::Resume) p.fill(resume,hoverBg,6);
        p.arc({x+10,y+20},7,-.5,5,accent,2);
        p.label("Вернуться к карте",{x+31,y,w-40,40},14,accent);
        target(clipRect(homeBox,resume),{Op::Resume},"Вернуться к карте");
    }
    p.restore();
    scrollbar(p,homeBox,homeScroll,homeMax);
}

void Interface::drawScan(Paint& p,Rect area) {
    if (!scanning) return;
    auto& progress=scanning->progress;
    double x=area.x+6,w=area.w-6,cy=area.center().y;
    bool stopping=progress.stopped.load();
    Text title=stopping?"Остановка…":progress.computing?"Подготовка карты":"Сканирование";
    p.label(title,{x,cy-137,w,55},w<375?31:37,ink,Face::Display);
    p.label(visible(scanPath),{x,cy-77,w,26},15,accent,Face::Body,Align::Left,true);
    p.line({x,cy-27},{x+w,cy-27},rule);
    Text count="Папок проверено  "+number(progress.folders.load());
    p.label(count,{x,cy-14,w-96,30},14,soft);
    p.label(duration(progress.seconds()),{x+w-95,cy-14,95,30},14,soft,Face::Body,Align::Right);
    p.label(visible(progress.read()),{x,cy+21,w,25},13,muted,Face::Body,Align::Left,true);
    Rect stop{x,cy+79,170,44};
    p.fill(stop,hover.op==Op::Stop?hoverBg:panel,6);
    p.frame(stop,0x4c4d45,6,1);
    p.fill({x+18,cy+96,10,10},stopping?muted:accent,1.5);
    p.label(stopping?"Остановка…":"Остановить",{x+41,stop.y,120,stop.h},15,stopping?muted:ink);
    if (!stopping) target(stop,{Op::Stop},"Остановить сканирование");
}

void Interface::drawMap(Paint& p,Rect area) {
    double split=center.x*2;
    double nav=header+29;
    for (auto op:{Op::Back,Op::Forward}) {
        bool prev=op==Op::Back,enabled=prev?!back.empty():!forward.empty();
        Point at{prev?38.:73.,nav};
        Rect r{at.x-15,nav-15,30,30};
        if (hover.op==op) p.fill(r,hoverBg,6);
        icon(p,at,prev?"back":"next",enabled?ink:quiet);
        if (enabled) target(r,{op},prev?"Назад":"Вперёд");
    }
    // Keep the immediate parent and root reachable even on very deep paths.
    std::array<Folder*,4> parts{};
    int count=0;
    for (auto f=current;f && count<4;f=f->parent) parts[count++]=f;
    if (count==4 && parts[3]!=data->root) parts[3]=data->root;
    double bx=100,remaining=split-bx-31;
    for (int j=count-1;j>=0;--j) {
        auto f=parts[j];
        bool ellipsis=j==3 && f!=parts[2]->parent;
        double cell=std::min(remaining/(j+1),std::max(54.,double(f->length)*5.5+30));
        if (!j) cell=remaining;
        Rect r{bx,nav-15,std::max(12.,cell-(j?21:0)),30};
        if (j && hover==Action{Op::Go,f}) p.fill(r,hoverBg,5);
        p.label(visible(f->name()),r,13.7,j?soft:ink,j?Face::Body:Face::Bold,Align::Left,true);
        if (j) {
            target(r,{Op::Go,f},visible(f->name()));
            p.label(ellipsis?"…":"/",{bx+cell-22,nav-14,21,28},13,quiet,Face::Body,Align::Center);
        }
        remaining-=cell;
        bx+=cell;
    }
    double cy=area.y+area.h-35;
    Rect onDisk{center.x-119,cy-16,95,32},logical{center.x-13,cy-16,125,32};
    if (hover.op==Op::Disk || hover.op==Op::Logical)
        p.fill(hover.op==Op::Disk?onDisk:logical,hoverBg,6);
    p.label("На диске",onDisk,13.5,disk?ink:muted,Face::Body,Align::Center);
    p.label("/",{center.x-22,cy-16,10,32},13,quiet,Face::Body,Align::Center);
    p.label("Размер файлов",logical,13.5,disk?muted:ink,Face::Body,Align::Center);
    target(onDisk,{Op::Disk},"На диске");
    target(logical,{Op::Logical},"Размер файлов");
    double x=area.x,w=area.w;
    bool compact=area.h<540;
    double y=area.y+(compact?18:32);
    double titleSize=current->length>42?24:current->length>24?29:compact?31:36;
    p.label(visible(current->name()),{x-1,y,w-47,48},titleSize,ink,Face::Display,Align::Left,true);
    Rect open{x+w-37,y+5,37,37};
    const Action openCurrent{Op::OpenInFinder,current};
    if (hover==openCurrent) p.fill(open,hoverBg,7);
    icon(p,open.center(),"finder",hover==openCurrent?accent:ink);
    target(open,openCurrent,Text("Текущая папка ")+viewer);
    Text summary=sizeText(current->size(disk))+"    ·    Файлов  "+number(current->files)+
                 "    ·    Папок  "+number(current->folders);
    if ((largest || searching) && shown) summary=(shown->matches>limit?
        "Показано 500 из "+number(shown->matches):"Найдено  "+number(shown->matches))+
        "    ·    Включая вложенные папки";
    p.label(summary,{x,y+51,w,25},w<365?12:13,muted);
    double tabs=y+(compact?78:85);
    if (!searching) {
        Rect first{x-4,tabs,96,42},second{x+102,tabs,122,42};
        p.label("Содержимое",{x,tabs,99,42},14,largest?muted:ink);
        p.label("Крупные файлы",{x+108,tabs,125,42},14,largest?ink:muted);
        target(first,{Op::Contents},"Содержимое");
        target(second,{Op::Largest},"Крупные файлы");
    }
    searchBox={x,tabs+3,w-42,36};
    Rect find{x+w-34,tabs+3,34,36};
    if (hover.op==Op::Search) p.fill(find,hoverBg,6);
    icon(p,find.center(),searching?"close":"search",ink);
    target(find,{Op::Search},searching?"Закрыть поиск":"Поиск по имени");
    y=tabs+43;
    p.line({x,y},{x+w,y},rule);
    double u=x+(largest && !searching?108:0);
    p.line({u,y},{u+(searching?searchBox.w:largest?110:85),y},accent,1.8);
    y+=6;
    listBox={x-8,y,w+16,area.y+area.h-y-20};
    const double newHeight=compact?47:51;
    if (rowHeight>0 && rowHeight!=newHeight) scroll*=newHeight/rowHeight;
    rowHeight=newHeight;
    const auto& entries=rows();
    scrollMax=std::max(0.,rowHeight*entries.size()-listBox.h);
    scroll=std::clamp(scroll,0.,scrollMax);
    if (keyboard>=0 && size_t(keyboard)<entries.size()) {
        double selectedY=double(keyboard)*rowHeight;
        if (selectedY<scroll) scroll=selectedY;
        if (selectedY+rowHeight>scroll+listBox.h) scroll=std::max(0.,selectedY+rowHeight-listBox.h);
    }
    track=thumb={};
    if (entries.empty()) {
        Text empty=busyQuery()?"Поиск…":searching?(query.empty()?"Введите часть имени файла или папки":"Совпадений нет"):
            largest?"Нет файлов":current->error?"Папка недоступна":current->excluded?"Все объекты пропущены":"Папка пуста";
        p.label(empty,{x,y+21,w,32},15,muted);
        return;
    }
    const auto* focus=selectedSector();
    auto active=focused();
    p.save();
    p.clip(listBox);
    size_t i=size_t(scroll/rowHeight);
    double rowTop=y+i*rowHeight-scroll;
    for (;i<entries.size() && rowTop<y+listBox.h;++i,rowTop+=rowHeight) {
        auto e=entries[i];
        const auto* branch=chart.branch(e);
        bool recursive=largest || searching;
        bool linked=active==e || (!recursive && hover.op==Op::Sector && focus &&
                (focus->entry?chart.branch(focus->entry)==branch:chart.branch(focus->owner)==branch) &&
                branch && !branch->grouped());
        Color base=branch?branch->color:dim;
        Rect row{listBox.x+1,rowTop+1,listBox.w-2,rowHeight-2};
        double mid=rowTop+rowHeight*.5;
        if (linked) p.fill(row,mix(dark,base,.12),7);
        Point badge{x+18,mid};
        p.circle(badge,13.6,0x44453e,1.2);
        if (branch && !branch->grouped()) {
            p.arc(badge,13.6,branch->start,std::max(.19,branch->span),base,linked?3.5:2.9);
        }
        size_t index=recursive?(branch && !branch->grouped()?branch->index:1000):i;
        p.label(index<999?ordinal(index):"·",{x,mid-10,36,20},10.8,mix(base,ink,.23),Face::Body,Align::Center);
        const double valueW=w<361?82:89;
        const bool showPercent=w>=390;
        const double right=x+w-37;
        const double end=right-23-valueW-(showPercent?59:0);
        bool explain=linked && preview && e->directory && !recursive;
        const auto label=visible(e->name());
        p.label(label,{x+45,mid-(recursive || explain?22:14),end-x-49,28},
                w<370?14:15,ink,Face::Body,Align::Left,true);
        if (recursive || explain) {
            Text hint;
            if (explain) {
                for (auto child:e->folder()->order(disk)) {
                    if (hint.size()>82) { hint+=" …"; break; }
                    if (!hint.empty()) hint+="   ·   ";
                    hint+=visible(child->name());
                }
            } else if (e->parent) hint=visible(data->full(e->parent));
            p.label(hint,{x+45,mid+3,end-x-49,19},11.5,linked?soft:muted,Face::Body,Align::Left,recursive);
        }
        if (showPercent) p.label(percent(e->size(disk),current->size(disk)),{end,mid-14,59,28},
                                 12.5,muted,Face::Body,Align::Right);
        bool denied=e->directory && e->folder()->error && e->folder()->children.empty();
        auto value=denied?Text("Нет доступа"):e->duplicate?Text("Учтено"):sizeText(e->size(disk));
        p.label(value,{right-valueW-20,mid-14,valueW,28},denied?12.5:14,
                denied?0xf6ad89:ink,linked?Face::Bold:Face::Body,Align::Right);
        icon(p,{right-7,mid},e->directory?"next":"file",linked?soft:dim,e->directory?.82:.63);
        // Keep the map and Finder targets disjoint, including clipped rows.
        const Action finder{Op::OpenInFinder,e,i};
        const bool hot=hover==finder;
        Rect key{right+5,mid-15,30,30};
        p.fill(key,hot?0x4a2d23:linked?0x393a32:panel,7);
        icon(p,key.center(),"finder",hot?0xff956a:linked?ink:soft,.88);
        Rect jump{right+2,row.y,row.x+row.w-right-2,row.h};
        row.w=jump.x-row.x;
        target(clipRect(row,listBox),{Op::Go,e,i},label+", "+value);
        target(clipRect(jump,listBox),finder,Text("Открыть ")+viewer+" — "+label);
    }
    p.restore();
    if (scrollMax>0) {
        track={listBox.x+listBox.w+1,listBox.y,14,listBox.h};
        double len=std::max(28.,track.h*track.h/(scrollMax+track.h));
        thumb={track.x,track.y+(track.h-len)*scroll/scrollMax,track.w,len};
        p.fill({thumb.x+5,thumb.y,hover.op==Op::Scroll || dragging?5.:3.,thumb.h},
               hover.op==Op::Scroll || dragging?muted:0x626357,2);
        target(track,{Op::Scroll},"Прокрутить список");
    }
}

void Interface::drawSheet(Paint& p,double w,double h) {
    // Drop the underlying hit regions so a sheet never passes clicks through.
    targets.clear();
    target({0,0,w,h},{Op::Close},"Закрыть");
    p.fill({0,0,w,h},0x090a08,0,.68);
    struct Row { Text key,value; Color color; };
    std::vector<Row> lines;
    auto row=[&](Text key,Text value={},Color color=soft) {
        lines.push_back({std::move(key),std::move(value),color});
    };
    Text title;
    if (sheet==Sheet::Help) {
        title="Как пользоваться OrbitDisk";
        row("Каждое кольцо показывает следующий уровень папок.");
        row("Размер сектора соответствует доле файла или папки.");
        row("Войти в папку","Щелчок по строке или сектору");
        row(Text("Открыть папку ")+viewer,"Значок папки со стрелкой справа");
#ifdef _WIN32
        row("На уровень выше","Центр карты или Backspace");
        row("Назад и вперёд","Alt + ←   /   Alt + →");
        row("Найти по имени","Ctrl + F");
        row("Подробности","Правая кнопка или пробел");
        row("Выделить объект в Проводнике","Ctrl и щелчок");
        row("Скопировать путь","Ctrl + C");
        row("Выбрать папку или обновить","Ctrl + O   /   Ctrl + R");
#else
        row("На уровень выше","Центр карты или ⌫");
        row("Назад и вперёд","⌘ [   /   ⌘ ]");
        row("Найти по имени","⌘ F");
        row("Подробности","Правая кнопка или пробел");
        row("Выделить объект в Finder","⌘ и щелчок");
        row("Скопировать путь","⌘ C");
        row("Выбрать папку или обновить","⌘ O   /   ⌘ R");
#endif
        row("Проверить обновления","Номер версии внизу справа");
        row("Остановить или закрыть","Esc");
        row("Файлы остаются на месте. Карта хранится в памяти.",{},muted);
    } else if (sheet==Sheet::Update) {
        title="Доступно обновление";
        row("Установлено","OrbitDisk "+Text(version));
        row("Последняя версия","OrbitDisk "+update.number,accent);
        row("Файл на GitHub",Text(installer));
        row("Браузер скачает файл. Установите обновление вручную.",{},muted);
    } else if (sheet==Sheet::Fonts) {
        title="Лицензии шрифтов";
        size_t start=0;
        while (start<licenses.size()) {
            auto pos=licenses.find('\n',start);
            Text line=licenses.substr(start,pos-start);
            if (!line.empty() && line.back()=='\r') line.pop_back();
            while (line.size()>79) {
                size_t at=line.rfind(' ',79);
                if (at==Text::npos || at==0) break;
                row(line.substr(0,at)); line.erase(0,at+1);
            }
            row(line);
            if (pos==Text::npos) break;
            start=pos+1;
        }
    } else if (sheet==Sheet::Report && data) {
        const auto& d=*data;
        title="Результат сканирования";
        row(visible(d.path),{},accent);
        row("Размер файлов",sizeText(d.root->logical));
        row("На диске",sizeText(d.root->allocated));
        row("Файлов / вложенных папок",number(d.root->files)+" / "+number(d.root->folders));
        row("Время сканирования",duration(d.seconds));
        row("Повторных жёстких ссылок",number(d.root->repeated));
        row("Пропущено ссылок и других объектов",number(d.skipped));
        row("Ошибок доступа или чтения",number(d.errors),d.errors?0xf6ad89:soft);
#ifdef _WIN32
        row("Пропускаются точки повторной обработки и сетевые диски.",{},muted);
        row("Сжатие, системные данные и закрытые папки влияют на размеры.",{},muted);
#else
        if (d.volume.path=="/System/Volumes/Data" && d.path==d.volume.path)
            row("Карта охватывает том данных Mac без системного тома.",{},muted);
        row("Клоны APFS могут делить блоки. Снимки, служебные данные",{},muted);
        row("и закрытые папки влияют на расхождение со свободным местом.",{},muted);
#endif
        row("Размеры указаны в ГБ и МБ. Один ГБ равен 1 024 МБ.",{},muted);
        if (!d.problems.empty()) row("Первые ошибки",{},ink);
        for (auto& problem:d.problems)
            row(visible(problem.path)+"   ·   "+visible(std::strerror(problem.error)),{},muted);
    } else if (sheet==Sheet::Details && data && inspected) {
        title=visible(inspected->name());
        row(visible(data->full(inspected)),{},accent);
        row("Размер файлов",sizeText(inspected->logical));
        row("На диске",sizeText(inspected->allocated));
        if (auto d=inspected->folder()) {
            row("Файлов",number(d->files));
            row("Вложенных папок",number(d->folders));
            if (d->repeated) row("Повторных ссылок",number(d->repeated));
            if (d->excluded) row("Пропущено в этой папке",number(d->excluded));
            if (d->error) row("Папка прочитана не полностью. Код ошибки "+std::to_string(d->error),{},0xf6ad89);
        }
        if (inspected->duplicate) {
            row("Жёсткая ссылка. Размер уже учтён по другому пути.",{},0xf6ad89);
        }
    }
    bool license=sheet==Sheet::Fonts,details=sheet==Sheet::Details;
    double lineH=license?20:28;
    double full=lines.size()*lineH;
    double bw=std::min(w-100.,license?680.:details?558.:610.);
    double bh=std::min(h-94.,full+164.);
    double left=std::floor((w-bw)/2),top=std::floor((h-bh)/2);
    Rect box{left,top,bw,bh};
    p.fill(box,panel,12);
    p.frame(box,0x44453c,12,1);
    target(box,{Op::Background},{});
    p.label(title,{left+27,top+23,bw-96,42},24,ink,Face::Display,Align::Left,true);
    Rect close{left+bw-57,top+25,34,34};
    if (hover.op==Op::Close) p.fill(close,hoverBg,7);
    icon(p,close.center(),"close",soft);
    target(close,{Op::Close},"Закрыть");
    modalBox={left+28,top+79,bw-61,bh-164};
    modalMax=std::max(0.,full-modalBox.h);
    modalScroll=std::clamp(modalScroll,0.,modalMax);
    p.save(); p.clip(modalBox);
    double y=modalBox.y-modalScroll;
    for (auto& item:lines) {
        if (y+lineH>modalBox.y && y<modalBox.y+modalBox.h) {
            bool single=item.value.empty();
            p.label(item.key,{modalBox.x,y,single?modalBox.w:modalBox.w*.57,lineH},license?12.5:14,
                    single?item.color:muted,Face::Body,Align::Left,single && !license);
            if (!single)
                p.label(item.value,{modalBox.x+modalBox.w*.44,y,modalBox.w*.56,lineH},14,
                        item.color==soft?ink:item.color,Face::Body,Align::Right);
        }
        y+=lineH;
    }
    p.restore();
    scrollbar(p,modalBox,modalScroll,modalMax);
    double right=left+bw-26;
    auto button=[&](Text label,Action act,double width,bool primary=false) {
        Rect r{right-width,top+bh-60,width,36};
        bool hot=hover==act;
        p.fill(r,primary?(hot?0xff7c60:accent):hot?0x373831:0x282924,5);
        if (!primary) p.frame(r,0x42443b,5,.9);
        p.label(label,r,13.5,primary?dark:ink,primary?Face::Bold:Face::Body,Align::Center);
        target(r,act,label);
        right-=width+10;
    };
    if (details) {
#ifdef _WIN32
        button("В Проводнике",{Op::Reveal,inspected},124,true);
#else
        button("В Finder",{Op::Reveal,inspected},99,true);
#endif
        button("Копировать путь",{Op::Copy,inspected},143);
        if (inspected && inspected->parent && inspected->parent!=current)
            button("К папке",{Op::Parent,inspected},100);
    } else if (sheet==Sheet::Update) {
        button("Скачать с GitHub",{Op::Download},157,true);
        button("Позже",{Op::Close},90);
    } else {
        button("Готово",{Op::Close},91,true);
        if (sheet==Sheet::Help) button("Лицензии шрифтов",{Op::Fonts},157);
        if (license) button("К справке",{Op::Help},113);
    }
}
} // namespace orbit
