#pragma once
#include "Chart.hpp"
#include "Release.hpp"
#include <functional>
#include <optional>

namespace orbit {
enum class Face { Body, Bold, Display };
enum class Align { Left, Center, Right };

// Logical coordinates are in points with a top-left origin. Both the Cocoa
// view and the offline renderer consume this same drawing and hit layout.
struct Paint {
    virtual ~Paint()=default;
    virtual void fill(Rect,Color,double radius=0,double opacity=1)=0;
    virtual void frame(Rect,Color,double radius,double line)=0;
    virtual void line(Point,Point,Color,double width=1)=0;
    virtual void path(const Point*,size_t count,Color,double width,bool fill=false)=0;
    virtual void contour(const Point*,size_t count,Color first,Color mid,Color last,double width)=0;
    virtual void arc(Point,double r,double start,double span,Color,double width)=0;
    virtual void circle(Point,double r,Color,double width=0)=0;
    virtual void wedge(Point,double inner,double outer,double start,double span,Color,bool hatch=false)=0;
    virtual void label(View,Rect,double size,Color,Face face=Face::Body,Align align=Align::Left,
                       bool middle=false)=0;
    virtual void save()=0;
    virtual void restore()=0;
    virtual void clip(Rect)=0;
    virtual void clipWedge(Point,double r,double start,double span)=0;
    virtual void alpha(double)=0;
    virtual void scaleAround(Point,double) {}
    virtual void reveal(Point,double inner,double outer,double opacity) = 0;
    // Return false if the renderer has already painted a matching cached layer.
    // These layers contain vector geometry only. All text is drawn at native DPI.
    virtual bool beginLayer(unsigned,uint64_t,Rect,bool=true) { return true; }
    virtual void endLayer() {}
};

// One slow outward reveal and a gentle return, with zero velocity at both
// ends. Keep the inner strands visible throughout the cycle.
struct ScanWave {
    static constexpr double period=5.8, softStart=.82;
    double edge,scale,light;
    static ScanWave at(double seconds) {
        const double phase=std::fmod(std::max(0.,seconds),period)/period;
        const double t=.5-.5*std::cos(tau*phase);
        return {.619+.485*t,.976+.024*t,.69+.31*t};
    }
};

enum class Page { Home, Scanning, Map };
enum class Sheet { None, Help, Details, Report, Fonts, Update };
enum class Op {
    None, Choose, Refresh, Help, Disks, Drive, Start, Quick, Resume, Stop,
    Back, Forward, Up, Go, Sector, Details, Reveal, OpenInFinder, Copy, Parent, Disk, Logical,
    Contents, Largest, Search, Report, Close, Fonts, Scroll, CheckUpdate, Download, Background
};
struct Action {
    Op op=Op::None;
    Entry* entry=nullptr;
    size_t index=0;
    unsigned level=0;
    bool operator==(const Action& b) const {
        return op==b.op && entry==b.entry && index==b.index && level==b.level;
    }
    bool operator!=(const Action& b) const { return !(*this==b); }
    bool clickable() const { return op!=Op::None && op!=Op::Background; }
};
struct Target { Rect rect; Action action; Text title; };
struct FinderItem { Text path; bool directory=false,openFolder=false; };
using RevealRequest=void (*)(const FinderItem&);
struct Platform {
    virtual ~Platform()=default;
    virtual void choose()=0;
    virtual void copy(const Text& path)=0;
    // AppKit runs on the main thread. Explorer can wait for a shell process
    // and must run on a worker that owns no pointers to the window.
    virtual RevealRequest backgroundReveal() const { return nullptr; }
    virtual void reveal(const FinderItem&) {}
    virtual void focusSearch(bool on)=0;
    // The background job must never retain the window or its Platform.
    virtual ReleaseRequest updateRequest() const { return nullptr; }
    virtual bool openDownload(const Text&) { return false; }
};

template<class T> struct Job {
    Progress progress;
    T result{};
    Text failure;
    std::atomic<bool> done{false};
    bool cancelled=false;
    void stop() { progress.stopped.store(true); }
};
double now();
struct Interface {
    Platform& host;
    Page page=Page::Home,returnPage=Page::Home;
    Sheet sheet=Sheet::None;
    bool reduceMotion=false,largest=false,searching=false,preview=false;
    std::vector<Volume> drives;
    std::vector<std::pair<Text,Text>> quick;
    size_t selected=0;
    std::shared_ptr<Tree> data;
    Folder* current=nullptr;
    Entry* inspected=nullptr;
    std::vector<Folder*> back,forward;
    Chart chart;
    uint64_t revision=1;
    std::shared_ptr<Job<std::vector<Volume>>> listing;
    std::shared_ptr<Job<std::shared_ptr<Tree>>> scanning;
    std::shared_ptr<Job<Result>> filtering;
    std::shared_ptr<Job<FinderItem>> revealing;
    std::shared_ptr<Job<Release>> checking;
    Release update;
    std::shared_ptr<Result> shown,largestCache[2],searchCache;
    bool cacheDisk=true;
    Text cachedQuery,query,scanPath,notice,licenses;
    bool disk=true;
    double queryAt=0,changed=0,meterStart=0,hoverAt=0,noticeUntil=0;
    // Separate clocks keep a late volume listing from restarting the entrance.
    static constexpr double introDuration=.88, mapDuration=.24;
    double intro=0,scanOrigin=0,scanFinished=0,scanPaintAt=0;
    bool scanVisible=false,scanComposited=false;
    double scroll=0,scrollMax=0,rowHeight=0,scrollStart=0,scrollPointer=0;
    double homeScroll=0,modalScroll=0,homeMax=0,modalMax=0;
    Rect listBox,homeBox,modalBox,track,thumb,searchBox;
    int64_t keyboard=-1;
    Action hover{};
    std::vector<Target> targets;
    Point center;
    double radius=0;
    bool dragging=false;
    explicit Interface(Platform& p):host(p) {}
    ~Interface();
    Interface(const Interface&)=delete;
    Interface& operator=(const Interface&)=delete;

    void refresh();
    void begin(Text path);
    void display(std::shared_ptr<Tree>,View restore={});
    void folder(Folder*,bool remember=true);
    void setQuery(Text);
    void resetList();
    void updateList(bool debounce=false);
    void cancelSearch();
    bool tick();
    bool animating() const;
    double nextTick() const;
    void alert(Text);
    void resetHit();
    void showSheet(Sheet,Entry* e=nullptr);
    void selectDrive(size_t);
    double meter() const;
    void activate(Action,bool command=false,bool inspect=false,int clicks=1);
    void clicked(Point,bool command,bool right,int clicks);
    bool point(Point);
    bool wheel(Point,double dy);
    void drag(Point);
    void keyMove(int amount);
    void keyEnter(bool command=false);
    void escape();
    Entry* focused() const;
    const Sector* selectedSector() const;
    const std::vector<Entry*>& rows() const;
    void ensureRow(size_t index);
    Action hit(Point) const;
    bool busyQuery() const { return filtering || queryAt>0; }
    bool isSearching() const { return page==Page::Map && searching && sheet==Sheet::None; }
    void draw(Paint&,double w,double h);
    void drawMeter(Paint&);
    void drawChart(Paint&);
    void drawHome(Paint&,Rect);
    void drawScan(Paint&,Rect);
    void drawMap(Paint&,Rect);
    void drawSheet(Paint&,double w,double h);
    void target(Rect,Action,Text title);
};
} // namespace orbit
