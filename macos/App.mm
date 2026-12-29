#include "Cocoa.hpp"
#include "Updates.hpp"
#include <cstdio>
#include <cstring>

using namespace orbit;

@interface OrbitView : NSView <NSTextFieldDelegate>
- (void)start;
- (BOOL)verifyScreens:(const std::shared_ptr<Tree>&)snapshot;
- (void)pause:(BOOL)pause;
- (void)shutdown;
- (void)chooseFolder;
- (void)focusInput:(BOOL)show;
- (void)copyPath:(const Text&)value;
- (void)actionFromMenu:(NSMenuItem*)item;
- (BOOL)accessPress:(NSUInteger)index label:(NSString*)label;
@end

@interface OrbitControl : NSAccessibilityElement
@property(nonatomic,weak) OrbitView* owner;
@property(nonatomic,copy) NSString* title;
@property(nonatomic) NSUInteger index;
@end
@implementation OrbitControl
- (BOOL)accessibilityPerformPress {
    return [self.owner accessPress:self.index label:self.title];
}
@end

namespace {
struct Host final : Platform {
    __unsafe_unretained OrbitView* view;
    explicit Host(OrbitView* v):view(v) {}
#ifndef ORBIT_CROSS_MAC
    ReleaseRequest updateRequest() const override { return latestRelease; }
    bool openDownload(const Text& address) override {
        return !address.empty() && [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:string(address)]];
    }
#endif
    void choose() override { [view chooseFolder]; }
    void copy(const Text& path) override { [view copyPath:path]; }
    void reveal(const FinderItem& item) override {
        // Use Finder's directory viewer only. A generic open request would
        // launch applications and documents that look like directories.
        NSURL* url=[NSURL fileURLWithFileSystemRepresentation:item.path.c_str()
                                                  isDirectory:item.directory relativeToURL:nil];
        if (!url) return;
        auto workspace=[NSWorkspace sharedWorkspace];
        if (item.openFolder && item.directory) {
            NSString* path=[url path];
            if (path && ![workspace isFilePackageAtPath:path] &&
                [workspace selectFile:nil inFileViewerRootedAtPath:path]) return;
        }
        [workspace activateFileViewerSelectingURLs:@[url]];
    }
    void focusSearch(bool on) override { [view focusInput:on]; }
};
Text utf8(NSString* s) {
    auto p=[s UTF8String];
    return p?Text(p):Text();
}
Text readLicenses() {
    Text result;
    for (auto label:{"OFL-Play","OFL-Tektur"}) {
        auto path=[[NSBundle mainBundle] pathForResource:string(label) ofType:@"txt" inDirectory:@"Fonts"];
        if (path) {
            result+=utf8([NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nullptr]);
            result+="\n\n";
        }
    }
    return result;
}
bool fileURL(NSURL* url) {
    if (!url || ![url isFileURL]) return false;
    auto host=[url host];
    if ([host length] && ![host isEqualToString:@"localhost"]) return false;
    auto path=[url fileSystemRepresentation];
    return path && absoluteLocalForm(path);
}
NSURL* dropped(id<NSDraggingInfo> sender) {
    auto urls=[[sender draggingPasteboard] readObjectsForClasses:@[[NSURL class]]
            options:@{NSPasteboardURLReadingFileURLsOnlyKey:@YES}];
    if ([urls count]!=1) return nil;
    NSURL* url=[urls firstObject];
    return fileURL(url)?url:nil;
}
}

@implementation OrbitView {
    std::unique_ptr<Host> _host;
    std::unique_ptr<Interface> _model;
    std::unique_ptr<Layers> _cache;
    NSTextField* _input;
    orbit::Rect _inputBox;
    NSTimer* _timer;
#ifndef ORBIT_CROSS_MAC
    id _displayLink;
#endif
    double _interval;
    BOOL _paused,_closed,_opening;
}
- (instancetype)initWithFrame:(NSRect)frame {
    self=[super initWithFrame:frame];
    if (!self) return nil;
    _host=std::make_unique<Host>(self);
    _model=std::make_unique<Interface>(*_host);
    _cache=std::make_unique<Layers>();
    [self setWantsLayer:YES];
    [self setAccessibilityElement:YES];
    [self setAccessibilityRole:NSAccessibilityGroupRole];
    [self setAccessibilityLabel:@"OrbitDisk"];
    auto tracking=[[NSTrackingArea alloc] initWithRect:NSZeroRect
           options:NSTrackingMouseEnteredAndExited|NSTrackingMouseMoved|NSTrackingActiveInKeyWindow|
                   NSTrackingInVisibleRect owner:self userInfo:nil];
    [self addTrackingArea:tracking];
    [self registerForDraggedTypes:@[NSPasteboardTypeFileURL]];
    return self;
}
- (BOOL)isFlipped { return YES; }
- (BOOL)verifyScreens:(const std::shared_ptr<Tree>&)snapshot {
    _model->reduceMotion=true;
    _model->drives={snapshot->volume};
    auto b=[self bounds];
    auto bitmap=[self bitmapImageRepForCachingDisplayInRect:b];
    if (!bitmap) return NO;
    [self cacheDisplayInRect:b toBitmapImageRep:bitmap];
    if (_model->targets.empty()) return NO;
    _model->display(snapshot);
    [self cacheDisplayInRect:b toBitmapImageRep:bitmap];
    if (_model->targets.empty() || _model->current!=snapshot->root) return NO;
    _model->activate({Op::Report});
    [self cacheDisplayInRect:b toBitmapImageRep:bitmap];
    _model->escape();
    [self shutdown];
    return YES;
}
- (BOOL)isOpaque { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (void)start {
    auto& ui=*_model;
    ui.reduceMotion=[[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion];
    const char* home=[NSHomeDirectory() fileSystemRepresentation];
    if (home && absoluteLocalForm(home)) {
        ui.quick={{"Загрузки",join(home,"Downloads")},{"Рабочий стол",join(home,"Desktop")},
                  {"Документы",join(home,"Documents")}};
    }
#ifndef ORBIT_CROSS_MAC
    [[[NSWorkspace sharedWorkspace] notificationCenter] addObserver:self
        selector:@selector(motionChanged:) name:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification object:nil];
#endif
    _opening=!ui.reduceMotion;
    if (_opening) ui.intro=now();
    ui.refresh();
    [self refreshView];
}
- (void)motionChanged:(NSNotification*)note {
    [self pause:_paused];
}
- (void)updateTimer {
#ifndef ORBIT_CROSS_MAC
    if (@available(macOS 14.0,*)) {
        if (!_paused && !_closed && _model->animating()) {
            if (_displayLink) return;
            CADisplayLink* link=[self displayLinkWithTarget:self selector:@selector(frame:)];
            if (link) {
                [_timer invalidate]; _timer=nil; _interval=0;
                _displayLink=link;
                [self syncFrameRate];
                [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
                return;
            }
        }
        [_displayLink invalidate]; _displayLink=nil;
    }
#endif
    double delay=(_paused || _closed)?0:_model->nextTick();
    if (delay==_interval && (_timer || !delay)) return;
    [_timer invalidate];
    _timer=nil;
    _interval=delay;
    if (delay>0)
        _timer=[NSTimer scheduledTimerWithTimeInterval:delay target:self selector:@selector(pulse:)
                                              userInfo:nil repeats:YES];
}
#ifndef ORBIT_CROSS_MAC
- (void)syncFrameRate {
    if (@available(macOS 14.0,*)) {
        CADisplayLink* link=_displayLink;
        float hz=self.window.screen.maximumFramesPerSecond;
        if (link && hz>0) link.preferredFrameRateRange=CAFrameRateRangeMake(std::min(60.f,hz),hz,hz);
    }
}
- (void)frame:(id)link {
    if (link==_displayLink) [self pulse:nil];
}
#endif
- (void)anchorEntrance {
    if (_opening) {
        // AppKit may spend several frames ordering a new window. Anchor the
        // entrance to its first refresh instead of skipping part of the wave.
        _opening=NO;
        if (_model->page==Page::Home && !_model->reduceMotion) {
            _model->intro=now();
            if (_model->changed) _model->changed=_model->intro;
        }
    }
}
- (void)pulse:(NSTimer*)timer {
    if (timer!=_timer || _closed) return;
    [self anchorEntrance];
    if (_model->tick()) [self setNeedsDisplay:YES];
    [self updateTimer];
}
- (void)pause:(BOOL)pause {
    _paused=pause;
#ifndef ORBIT_CROSS_MAC
    if (pause) _cache->removeWave();
#endif
    if (!_paused && !_closed) {
        _model->reduceMotion=[[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion];
        [self anchorEntrance];
        _model->tick();
        [self setNeedsDisplay:YES];
    }
    [self updateTimer];
}
- (void)shutdown {
    _closed=YES;
    [self updateTimer];
#ifndef ORBIT_CROSS_MAC
    _cache->removeWave();
    [[[NSWorkspace sharedWorkspace] notificationCenter] removeObserver:self];
#endif
    if (_model->checking) _model->checking->stop();
    if (_model->scanning) _model->scanning->stop();
    if (_model->filtering) _model->filtering->stop();
    if (_model->revealing) _model->revealing->stop();
}
- (void)refreshView {
    if (_closed) return;
    if (_model->sheet==Sheet::Fonts && _model->licenses.empty()) _model->licenses=readLicenses();
    [self setNeedsDisplay:YES];
    [self updateTimer];
}
- (void)drawRect:(NSRect)dirty {
    if (!_model || _closed) return;
    paintView(*_model,*_cache,self);
    if (_input && _model->isSearching()) {
        auto box=_model->searchBox;
        if (_inputBox.x!=box.x || _inputBox.y!=box.y || _inputBox.w!=box.w) {
            _inputBox=box;
            [_input setFrame:NSMakeRect(box.x-2,box.y+7,box.w,24)];
        }
    }
}
- (void)viewDidEndLiveResize {
    [super viewDidEndLiveResize];
    [self setNeedsDisplay:YES];
}
- (void)chooseFolder {
    auto& ui=*_model;
    if (ui.scanning || ui.sheet!=Sheet::None) return;
    auto picker=[NSOpenPanel openPanel];
    [picker setTitle:@"Какую папку проанализировать?"];
    [picker setPrompt:@"Сканировать"];
    [picker setCanChooseFiles:NO];
    [picker setCanChooseDirectories:YES];
    [picker setCanCreateDirectories:NO];
    [picker setAllowsMultipleSelection:NO];
    [picker setResolvesAliases:NO];
    if ([picker runModal]==NSModalResponseOK) {
        auto url=[picker URL];
        if (fileURL(url)) ui.begin([url fileSystemRepresentation]);
        else ui.alert("Выберите локальную папку.");
    }
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
    return !_model->scanning && _model->sheet==Sheet::None && dropped(sender)?NSDragOperationCopy:NSDragOperationNone;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
    auto url=dropped(sender);
    if (_model->scanning || _model->sheet!=Sheet::None || !url) return NO;
    _model->begin([url fileSystemRepresentation]);
    [self refreshView];
    return YES;
}
- (void)copyPath:(const Text&)path {
    auto board=[NSPasteboard generalPasteboard];
    [board clearContents];
    _model->alert([board setString:string(path) forType:NSPasteboardTypeString]?
                  "Путь скопирован":"Не удалось скопировать путь.");
}
- (void)copy:(id)sender {
    if (_model->page==Page::Map && (_model->sheet==Sheet::None || _model->sheet==Sheet::Details))
        _model->activate({Op::Copy});
    [self refreshView];
}
- (void)focusInput:(BOOL)show {
    if (!show) {
        [_input setHidden:YES];
        [[self window] makeFirstResponder:self];
        return;
    }
    if (!_input) {
        _input=[[NSTextField alloc] initWithFrame:NSMakeRect(0,0,180,24)];
        [_input setDelegate:self];
        [_input setBordered:NO];
        [_input setDrawsBackground:NO];
        [_input setEditable:YES];
        [_input setSelectable:YES];
        [[_input cell] setUsesSingleLineMode:YES];
        [_input setFocusRingType:NSFocusRingTypeNone];
        [_input setTextColor:rgb(ink)];
        [_input setFont:font(Face::Body,16)];
        [_input setPlaceholderString:@"Поиск по имени"];
        [_input setAccessibilityLabel:@"Поиск по имени"];
        [self addSubview:_input];
    }
    [_input setStringValue:string(_model->query)];
    [_input setHidden:NO];
    [[self window] makeFirstResponder:_input];
    [_input selectText:nil];
}
- (void)controlTextDidChange:(NSNotification*)note {
    if (!_model->isSearching()) return;
    _model->setQuery(utf8([_input stringValue]));
    [self refreshView];
}
- (BOOL)control:(NSControl*)control textView:(NSTextView*)view doCommandBySelector:(SEL)action {
    if (action==@selector(cancelOperation:)) _model->escape();
    else if (action==@selector(insertNewline:)) _model->keyEnter();
    else if (action==@selector(moveUp:)) _model->keyMove(-1);
    else if (action==@selector(moveDown:)) _model->keyMove(1);
    else return NO;
    [self refreshView];
    return YES;
}
- (orbit::Point)position:(NSEvent*)e {
    auto p=[self convertPoint:[e locationInWindow] fromView:nil];
    return {p.x,p.y};
}
- (BOOL)acceptsFirstMouse:(NSEvent*)event {
    // Let a Finder button work in one click even after Finder took focus.
    return event && _model && !_closed && _model->hit([self position:event]).op==Op::OpenInFinder;
}
- (void)mouseMoved:(NSEvent*)e {
    if (_model->point([self position:e])) {
        auto cursor=_model->hover.clickable()?[NSCursor pointingHandCursor]:[NSCursor arrowCursor];
        [cursor set];
        auto item=_model->hover.entry;
        if (_model->hover.op==Op::CheckUpdate)
            [self setToolTip:@"Проверить обновления на GitHub"];
        else if (_model->hover.op==Op::OpenInFinder && item)
            [self setToolTip:item->directory?@"Перейти в Finder":@"Показать файл в Finder"];
        else [self setToolTip:item && _model->data?string(visible(_model->data->full(item))):nil];
        [self refreshView];
    }
}
- (void)mouseExited:(NSEvent*)e {
    [[NSCursor arrowCursor] set];
    [self setToolTip:nil];
    if (_model->point({-1,-1})) [self refreshView];
}
- (void)mouseEntered:(NSEvent*)e { [self mouseMoved:e]; }
- (void)mouseDown:(NSEvent*)e {
    auto p=[self position:e];
    auto flags=[e modifierFlags];
    if (p.y<62 && _model->hit(p).op==Op::None) {
        [[self window] performWindowDragWithEvent:e];
        return;
    }
    if (!_model->isSearching()) [[self window] makeFirstResponder:self];
    _model->clicked(p,(flags & NSEventModifierFlagCommand)!=0,(flags & NSEventModifierFlagControl)!=0,
                    int([e clickCount]));
    [self refreshView];
}
- (void)rightMouseDown:(NSEvent*)e {
    _model->clicked([self position:e],false,true,1);
    [self refreshView];
}
- (void)mouseDragged:(NSEvent*)e {
    if (_model->dragging) { _model->drag([self position:e]); [self refreshView]; }
}
- (void)mouseUp:(NSEvent*)e { _model->dragging=false; }
- (void)scrollWheel:(NSEvent*)e {
    double delta=-[e scrollingDeltaY]*([e hasPreciseScrollingDeltas]?1.:25.);
    if (_model->wheel([self position:e],delta)) [self refreshView];
}
- (void)keyDown:(NSEvent*)e {
    bool cmd=([e modifierFlags]&NSEventModifierFlagCommand)!=0;
    auto& ui=*_model;
    switch ([e keyCode]) {
        case 53: ui.escape(); break;
        case 36: case 76: ui.keyEnter(cmd); break;
        case 49: if (ui.page==Page::Map) ui.activate({Op::Details}); break;
        case 51: if (ui.page==Page::Map) ui.activate({Op::Up}); break;
        case 123: if (ui.page==Page::Map) ui.activate({cmd?Op::Back:Op::Up}); break;
        case 124: if (ui.page==Page::Map) { if (cmd) ui.activate({Op::Forward}); else ui.keyEnter(); } break;
        case 125: ui.keyMove(1); break;
        case 126: if (cmd && ui.page==Page::Map) ui.activate({Op::Up}); else ui.keyMove(-1); break;
        case 116: ui.keyMove(-8); break;
        case 121: ui.keyMove(8); break;
        case 122: ui.activate({Op::Help}); break;
        default: [super keyDown:e]; return;
    }
    [self refreshView];
}
- (void)actionFromMenu:(NSMenuItem*)item {
    auto op=Op([item tag]);
    if (op==Op::Search && _model->isSearching()) [_input selectText:nil];
    else if (_model->page==Page::Map || op==Op::Help || op==Op::Choose || op==Op::Refresh ||
             op==Op::Stop || op==Op::Start || op==Op::CheckUpdate) _model->activate({op});
    [self refreshView];
}
- (NSArray*)accessibilityChildren {
    auto children=[NSMutableArray array];
    if (!_model) return children;
    if (_model->isSearching() && _input) [children addObject:_input];
    NSUInteger i=0;
    for (auto& t:_model->targets) {
        ++i;
        if (t.title.empty() || !t.action.clickable() || t.action.op==Op::Scroll) continue;
        OrbitControl* button=[OrbitControl new];
        button.owner=self; button.index=i-1; button.title=string(t.title);
        [button setAccessibilityRole:NSAccessibilityButtonRole];
        [button setAccessibilityParent:self];
        [button setAccessibilityLabel:button.title];
        auto bounds=[self convertRect:rect(t.rect) toView:nil];
        [button setAccessibilityFrame:[[self window] convertRectToScreen:bounds]];
        [children addObject:button];
    }
    return children;
}
- (BOOL)accessPress:(NSUInteger)index label:(NSString*)label {
    if (!_model || index>=_model->targets.size()) return NO;
    auto t=_model->targets[index];
    if (![label isEqualToString:string(t.title)]) return NO;
    _model->activate(t.action); [self refreshView]; return YES;
}
@end

namespace {
NSMenu* menu(NSMenu* bar,NSString* title) {
    auto root=[[NSMenuItem alloc] initWithTitle:title action:nullptr keyEquivalent:@""];
    auto list=[[NSMenu alloc] initWithTitle:title];
    [bar addItem:root];
    [root setSubmenu:list];
    return list;
}
NSMenuItem* item(NSMenu* list,NSString* title,id target,SEL action,NSString* key) {
    auto option=[[NSMenuItem alloc] initWithTitle:title action:action keyEquivalent:key];
    if (target) [option setTarget:target];
    [list addItem:option];
    return option;
}
void installMenu(NSApplication* app,OrbitView* view) {
    auto bar=[[NSMenu alloc] initWithTitle:@""];
    auto command=[&](NSMenu* list,NSString* title,Op op,NSString* key) {
        auto m=item(list,title,view,@selector(actionFromMenu:),key);
        [m setTag:NSInteger(op)];
        return m;
    };
    auto main=menu(bar,@"OrbitDisk");
    item(main,@"Об OrbitDisk",app,@selector(orderFrontStandardAboutPanel:),@"");
    command(main,@"Проверить обновления…",Op::CheckUpdate,@"");
    [main addItem:[NSMenuItem separatorItem]];
    item(main,@"Скрыть OrbitDisk",app,@selector(hide:),@"h");
    item(main,@"Завершить OrbitDisk",app,@selector(terminate:),@"q");
    auto file=menu(bar,@"Файл");
    command(file,@"Выбрать папку…",Op::Choose,@"o");
    command(file,@"Обновить",Op::Refresh,@"r");
    [file addItem:[NSMenuItem separatorItem]];
    command(file,@"Показать в Finder",Op::Reveal,@"");
    command(file,@"Сведения об объекте",Op::Details,@"i");
    [file addItem:[NSMenuItem separatorItem]];
    item(file,@"Закрыть окно",nil,@selector(performClose:),@"w");
    auto edit=menu(bar,@"Правка");
    item(edit,@"Вырезать",nil,@selector(cut:),@"x");
    item(edit,@"Копировать",nil,@selector(copy:),@"c");
    item(edit,@"Вставить",nil,@selector(paste:),@"v");
    item(edit,@"Выбрать всё",nil,@selector(selectAll:),@"a");
    [edit addItem:[NSMenuItem separatorItem]];
    command(edit,@"Найти по имени",Op::Search,@"f");
    auto go=menu(bar,@"Переход");
    command(go,@"Диски",Op::Disks,@"d");
    command(go,@"Назад",Op::Back,@"[");
    command(go,@"Вперёд",Op::Forward,@"]");
    command(go,@"На уровень выше",Op::Up,@"");
    [go addItem:[NSMenuItem separatorItem]];
    command(go,@"Содержимое",Op::Contents,@"1");
    command(go,@"Крупные файлы",Op::Largest,@"2");
    command(go,@"Результат сканирования",Op::Report,@"");
    auto window=menu(bar,@"Окно");
    item(window,@"Свернуть",nil,@selector(performMiniaturize:),@"m");
    auto full=item(window,@"Полноэкранный режим",nil,@selector(toggleFullScreen:),@"f");
    [full setKeyEquivalentModifierMask:NSEventModifierFlagCommand|NSEventModifierFlagControl];
    auto help=menu(bar,@"Справка");
    command(help,@"Как пользоваться OrbitDisk",Op::Help,@"?");
    [app setMainMenu:bar];
}
NSWindow* makeWindow() {
    NSRect available=[[NSScreen mainScreen] visibleFrame];
    double width=std::clamp(available.size.width-32.,896.,1150.);
    double height=std::clamp(available.size.height-28.,588.,754.);
    auto mask=NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable|
              NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskFullSizeContentView;
    auto window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,width,height)
                         styleMask:mask backing:NSBackingStoreBuffered defer:NO];
    [window setReleasedWhenClosed:NO];
    [window setRestorable:NO];
    [window setTitle:@"OrbitDisk"];
    [window setTitleVisibility:NSWindowTitleHidden];
    [window setTitlebarAppearsTransparent:YES];
    [window setAcceptsMouseMovedEvents:YES];
    [window setBackgroundColor:rgb(dark)];
    [window setContentMinSize:NSMakeSize(896,588)];
    [window center];
    return window;
}
} // namespace

@interface OrbitApp : NSObject <NSApplicationDelegate,NSWindowDelegate>
@end
@implementation OrbitApp {
    NSWindow* _window;
    OrbitView* _view;
}
- (void)applicationDidFinishLaunching:(NSNotification*)notification {
    auto app=[NSApplication sharedApplication];
    _window=makeWindow();
    _view=[[OrbitView alloc] initWithFrame:NSMakeRect(0,0,1150,754)];
    [_window setDelegate:self];
    [_window setContentView:_view];
    installMenu(app,_view);
    [_view start];
    [_window makeKeyAndOrderFront:nil];
    [_window makeFirstResponder:_view];
    [app activateIgnoringOtherApps:YES];
}
#ifndef ORBIT_CROSS_MAC
- (void)windowDidChangeScreen:(NSNotification*)notification {
    [_view syncFrameRate];
    [_view setNeedsDisplay:YES];
}
#endif
- (void)windowDidChangeOcclusionState:(NSNotification*)notification {
    [_view pause:!([_window occlusionState] & NSWindowOcclusionStateVisible)];
}
- (void)windowWillClose:(NSNotification*)notification { [_view shutdown]; }
- (void)applicationWillTerminate:(NSNotification*)notification { [_view shutdown]; }
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)app { return YES; }
@end

// Read-only integration entry point. The separate macOS test script prepares
// and cleans its own temporary directory. No test creates files in the app.
static int checkMac(const char* root) {
    try {
        Progress first,second;
        auto t=scan(root,first);
        auto reference=scan(root,second,ScanOptions{true,1});
        auto a=t->root,b=reference->root;
        if (a->files!=b->files || a->folders!=b->folders || a->repeated!=b->repeated ||
            a->allocated!=b->allocated || a->logical!=b->logical || t->errors!=reference->errors ||
            t->skipped!=reference->skipped) {
            std::fprintf(stderr,"Bulk and POSIX totals differ\n"); return 3;
        }
        auto window=makeWindow();
        auto view=[[OrbitView alloc] initWithFrame:NSMakeRect(0,0,1150,754)];
        [window setContentView:view];
        double start=now();
        if (![view verifyScreens:t] || ![NSFont fontWithName:@"Play-Regular" size:14] ||
            ![NSFont fontWithName:@"Tektur-Regular" size:24] || ![NSFont fontWithName:@"Play-Bold" size:14] ||
            readLicenses().empty()) {
            std::fprintf(stderr,"View rendering or font check failed\n"); return 4;
        }
        std::printf("files=%llu folders=%llu logical=%llu repeated=%llu skipped=%llu errors=%llu "
                    "bulkPages=%llu fallbackDirs=%llu scan=%.2fms reference=%.2fms render=%.2fms\n",
                    (unsigned long long)a->files,(unsigned long long)a->folders,(unsigned long long)a->logical,
                    (unsigned long long)a->repeated,(unsigned long long)t->skipped,(unsigned long long)t->errors,
                    (unsigned long long)t->bulkPages,(unsigned long long)t->fallbacks,
                    t->seconds*1000,reference->seconds*1000,(now()-start)*1000);
        return 0;
    } catch (const std::exception& e) { std::fprintf(stderr,"%s\n",e.what()); return 2; }
    catch (...) { return 1; }
}

int main(int argc,char** argv) {
    @autoreleasepool {
#ifndef ORBIT_CROSS_MAC
        if (argc==2 && !std::strcmp(argv[1],"--check-update")) {
            try {
                auto release=latestRelease();
                std::printf("latest=%s available=%d\n",release.number.c_str(),release.available);
                return release.available?0:1;
            } catch (const std::exception& e) { std::fprintf(stderr,"%s\n",e.what()); return 2; }
        }
#endif
        auto app=[NSApplication sharedApplication];
        [app setAppearance:[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua]];
        if (argc==3 && !std::strcmp(argv[1],"--self-test")) return checkMac(argv[2]);
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        __attribute__((objc_precise_lifetime)) OrbitApp* delegate=[OrbitApp new];
        [app setDelegate:delegate];
        [app run];
    }
    return 0;
}
