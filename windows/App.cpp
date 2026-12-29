#include "Renderer.hpp"
#include "Resources.h"
#include <windowsx.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <cstdio>

namespace orbit {
namespace {
struct ShellMemory {
    PWSTR data=nullptr;
    ~ShellMemory() { CoTaskMemFree(data); }
};

struct Window final : Platform {
    HWND window=nullptr,input=nullptr;
    Interface ui{*this};
    std::unique_ptr<Renderer> renderer;
    HBRUSH background=CreateSolidBrush(RGB(25,26,24));
    HFONT font=nullptr;
    HANDLE privateFont=nullptr;
    double scale=1;
    int hover=-1,pressed=-1;
    bool resizing=false,active=true,editing=false,tracking=false;

    ~Window() {
        if (font) DeleteObject(font);
        if (privateFont) RemoveFontMemResourceEx(privateFont);
        DeleteObject(background);
    }
    void redraw() { if (window) InvalidateRect(window,nullptr,FALSE); }
    void choose() override {
        ComPtr<IFileOpenDialog> picker;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&picker)))) {
            ui.alert("Не удалось открыть окно выбора папки."); return;
        }
        DWORD options=0;
        picker->GetOptions(&options);
        picker->SetOptions(options|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|
                           FOS_DONTADDTORECENT|FOS_NODEREFERENCELINKS);
        picker->SetTitle(L"Какую папку проанализировать?");
        picker->SetOkButtonLabel(L"Сканировать");
        if (FAILED(picker->Show(window))) return;
        ComPtr<IShellItem> dir;
        ShellMemory path;
        if (SUCCEEDED(picker->GetResult(&dir)) && SUCCEEDED(dir->GetDisplayName(SIGDN_FILESYSPATH,&path.data)))
            ui.begin(utf8(path.data));
        else ui.alert("Выберите локальную папку.");
    }
    void copy(const Text& path) override {
        auto value=wide(path);
        auto bytes=(value.size()+1)*sizeof(wchar_t);
        bool success=false;
        if (auto memory=GlobalAlloc(GMEM_MOVEABLE,bytes)) {
            if (auto buffer=GlobalLock(memory)) {
                std::memcpy(buffer,value.c_str(),bytes);
                GlobalUnlock(memory);
                if (OpenClipboard(window)) {
                    success=EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,memory);
                    CloseClipboard();
                }
            }
            if (!success) GlobalFree(memory);
        }
        ui.alert(success?"Путь скопирован":"Не удалось скопировать путь.");
    }
    RevealRequest backgroundReveal() const override { return showInExplorer; }
    static void showInExplorer(const FinderItem& item) {
        // Use the system Explorer directly. A file is always an argument to
        // /select, never the executable or the target of an Open verb.
        constexpr auto failed="Проводник не смог показать объект. Скопируйте путь из сведений.";
        if (!absoluteLocalForm(item.path)) throw std::runtime_error(failed);
        auto path=wide(item.path);
        if (path.empty() || path.find(L'"')!=Wide::npos) throw std::runtime_error(failed);
        wchar_t system[MAX_PATH+1]{};
        auto n=GetSystemWindowsDirectoryW(system,MAX_PATH+1);
        if (!n || n>MAX_PATH) throw std::runtime_error(failed);
        Wide explorer=Wide(system)+L"\\explorer.exe";
        Wide command=L"\""+explorer+L"\" ";
        if (!item.directory || !item.openFolder) command+=L"/select,";
        command+=path.size()==3?path:L"\""+path+L"\"";
        STARTUPINFOW startup{};
        startup.cb=sizeof(startup);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(explorer.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,
                            system,&startup,&process)) throw std::runtime_error(failed);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    ReleaseRequest updateRequest() const override { return latestRelease; }
    bool openDownload(const Text& url) override {
        if (url.empty()) return false;
        return INT_PTR(ShellExecuteW(window,L"open",wide(url).c_str(),nullptr,nullptr,SW_SHOWNORMAL))>32;
    }
    void placeInput() {
        auto r=ui.searchBox;
        auto px=[&](double v){return int(std::round(v*scale));};
        SetWindowPos(input,HWND_TOP,px(r.x),px(r.y+8),px(r.w),px(24),SWP_NOACTIVATE);
    }
    void focusSearch(bool on) override {
        if (!input) return;
        if (!on) { ShowWindow(input,SW_HIDE); SetFocus(window); return; }
        editing=true;
        SetWindowTextW(input,wide(ui.query).c_str());
        editing=false;
        placeInput();
        ShowWindow(input,SW_SHOW);
        SetFocus(input);
        SendMessageW(input,EM_SETSEL,0,-1);
    }
    void metrics() {
        RECT r{};
        GetClientRect(window,&r);
        if (!r.right || !r.bottom) return;
        double next=std::min({GetDpiForWindow(window)/96.,r.right/896.,r.bottom/588.});
        if (next==scale && font) return;
        scale=next;
        auto old=font;
        font=CreateFontW(-int(std::lround(16*scale)),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Play");
        SendMessageW(input,WM_SETFONT,WPARAM(font),TRUE);
        if (old) DeleteObject(old);
        if (renderer) renderer->pause();
    }
    void motion() {
        BOOL enabled=TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0);
        ui.reduceMotion=!enabled;
    }
    void start() {
        DWORD total=0;
        auto bytes=resource(ID_PLAY);
        privateFont=AddFontMemResourceEx(const_cast<char*>(bytes.data()),DWORD(bytes.size()),nullptr,&total);
        input=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|ES_AUTOHSCROLL,0,0,1,1,window,nullptr,
                              GetModuleHandleW(nullptr),nullptr);
        if (!input) throw std::runtime_error("Не удалось создать поле поиска.");
        SendMessageW(input,EM_SETLIMITTEXT,1024,0);
        SendMessageW(input,EM_SETCUEBANNER,TRUE,LPARAM(L"Поиск по имени"));
        metrics();
        motion();
        for (auto [id,label]:std::initializer_list<std::pair<const KNOWNFOLDERID*,const char*>>{
                {&FOLDERID_Downloads,"Загрузки"},{&FOLDERID_Desktop,"Рабочий стол"},{&FOLDERID_Documents,"Документы"}}) {
            ShellMemory path;
            if (SUCCEEDED(SHGetKnownFolderPath(*id,KF_FLAG_DONT_VERIFY,nullptr,&path.data)))
                ui.quick.emplace_back(label,utf8(path.data));
        }
        ui.licenses=Text(resource(ID_OFL_PLAY))+"\n\n"+Text(resource(ID_OFL_TEKTUR));
        ui.refresh();
        renderer=std::make_unique<Renderer>(window);
        DragAcceptFiles(window,TRUE);
        if (!ui.reduceMotion) ui.intro=now();
    }
    bool key(WPARAM code,bool fromInput) {
        bool ctrl=GetKeyState(VK_CONTROL)<0,alt=GetKeyState(VK_MENU)<0;
        auto use=[&](Op op) { ui.activate({op}); };
        if (ctrl && !alt) {
            switch (code) {
                case 'O': use(Op::Choose); return true;
                case 'R': use(Op::Refresh); return true;
                case 'F':
                    if (ui.isSearching()) { SetFocus(input); SendMessageW(input,EM_SETSEL,0,-1); }
                    else use(Op::Search);
                    return true;
                case 'D': use(Op::Disks); return true;
                case 'I': if (ui.page==Page::Map) use(Op::Details); return true;
                case '1': use(Op::Contents); return true;
                case '2': use(Op::Largest); return true;
                case 'C':
                    if (fromInput) return false;
                    if (ui.page==Page::Map) use(Op::Copy);
                    return true;
            }
        }
        if (alt) {
            if (ui.page!=Page::Map) return false;
            if (code==VK_LEFT) use(Op::Back);
            else if (code==VK_RIGHT) use(Op::Forward);
            else if (code==VK_UP) use(Op::Up);
            else return false;
            return true;
        }
        switch (code) {
            case VK_ESCAPE: ui.escape(); return true;
            case VK_F1: use(Op::Help); return true;
            case VK_F5: use(Op::Refresh); return true;
            case VK_F6: use(Op::CheckUpdate); return true;
            case VK_RETURN: ui.keyEnter(ctrl); return true;
            case VK_UP: ui.keyMove(-1); return true;
            case VK_DOWN: ui.keyMove(1); return true;
            case VK_PRIOR: ui.keyMove(-8); return true;
            case VK_NEXT: ui.keyMove(8); return true;
        }
        if (fromInput || ui.page!=Page::Map) return false;
        switch (code) {
            case VK_SPACE: use(Op::Details); break;
            case VK_BACK: case VK_LEFT: use(Op::Up); break;
            case VK_RIGHT: ui.keyEnter(); break;
            default: return false;
        }
        return true;
    }
    Point point(LPARAM l,bool screen=false) const {
        POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        if (screen) ScreenToClient(window,&p);
        return {p.x/scale,p.y/scale};
    }
    int captionAt(Point p) const {
        RECT r{};
        GetClientRect(window,&r);
        double x=p.x-r.right/scale+143;
        return p.y<62 && x>=0?std::min(2,int(x/46)):-1;
    }
    LRESULT hitTest(LPARAM l) const {
        auto p=point(l,true);
        RECT r{}; GetClientRect(window,&r);
        if (!IsZoomed(window)) {
            bool top=p.y<6,left=p.x<6,right=p.x>=r.right/scale-6,bottom=p.y>=r.bottom/scale-6;
            if (top) return left?HTTOPLEFT:right?HTTOPRIGHT:HTTOP;
            if (bottom) return left?HTBOTTOMLEFT:right?HTBOTTOMRIGHT:HTBOTTOM;
            if (left || right) return left?HTLEFT:HTRIGHT;
        }
        if (p.y<62 && captionAt(p)<0 && ui.hit(p).op==Op::None) return HTCAPTION;
        return HTCLIENT;
    }
    void render() {
        if (!renderer || IsIconic(window)) return;
        renderer->paint(ui,scale,hover,resizing);
        if (ui.isSearching()) placeInput();
    }
    LRESULT message(UINT event,WPARAM w,LPARAM l) {
        switch (event) {
            case WM_NCCALCSIZE:
                if (w && IsZoomed(window)) {
                    MONITORINFO m{}; m.cbSize=sizeof(m);
                    if (GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&m))
                        reinterpret_cast<NCCALCSIZE_PARAMS*>(l)->rgrc[0]=m.rcWork;
                }
                return 0;
            case WM_GETMINMAXINFO: {
                auto p=reinterpret_cast<MINMAXINFO*>(l);
                auto dpi=GetDpiForWindow(window)/96.;
                MONITORINFO m{}; m.cbSize=sizeof(m);
                if (GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&m)) {
                    p->ptMinTrackSize={std::min(LONG(896*dpi),m.rcWork.right-m.rcWork.left),
                                       std::min(LONG(588*dpi),m.rcWork.bottom-m.rcWork.top)};
                }
                return 0;
            }
            case WM_NCHITTEST: return hitTest(l);
            case WM_ERASEBKGND: return 1;
            case WM_SETTINGCHANGE: motion(); redraw(); return 0;
            case WM_DPICHANGED: {
                auto r=reinterpret_cast<RECT*>(l);
                SetWindowPos(window,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
                metrics(); redraw(); return 0;
            }
            case WM_SIZE:
                if (input) metrics();
                if (w==SIZE_MINIMIZED && renderer) renderer->pause();
                else redraw();
                return 0;
            case WM_ENTERSIZEMOVE: resizing=true; return 0;
            case WM_EXITSIZEMOVE: resizing=false; redraw(); return 0;
            case WM_PAINT: {
                PAINTSTRUCT paint{};
                BeginPaint(window,&paint);
                try { render(); }
                catch (...) { EndPaint(window,&paint); throw; }
                EndPaint(window,&paint);
                return 0;
            }
            case WM_CTLCOLOREDIT: {
                auto dc=reinterpret_cast<HDC>(w);
                SetBkColor(dc,RGB(25,26,24)); SetTextColor(dc,RGB(244,238,221));
                return LRESULT(background);
            }
            case WM_COMMAND:
                if (HWND(l)==input && HIWORD(w)==EN_CHANGE && !editing && ui.isSearching()) {
                    wchar_t text[1025]{};
                    GetWindowTextW(input,text,1025);
                    ui.setQuery(utf8(text)); redraw();
                }
                return 0;
            case WM_DROPFILES: {
                auto drop=HDROP(w);
                if (!ui.scanning && ui.sheet==Sheet::None) {
                    if (DragQueryFileW(drop,0xffffffff,nullptr,0)==1) {
                        auto length=DragQueryFileW(drop,0,nullptr,0);
                        Wide path(length+1,0);
                        path.resize(DragQueryFileW(drop,0,path.data(),UINT(path.size())));
                        ui.begin(utf8(path));
                    } else ui.alert("Перетащите одну локальную папку.");
                }
                DragFinish(drop); redraw(); return 0;
            }
            case WM_MOUSEMOVE: {
                if (!tracking) {
                    TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,window,0};
                    tracking=TrackMouseEvent(&t);
                }
                auto p=point(l);
                if (ui.dragging) { ui.drag(p); redraw(); return 0; }
                auto next=captionAt(p);
                if (ui.point(p) || next!=hover) { hover=next; redraw(); }
                SetCursor(LoadCursorW(nullptr,ui.hover.clickable()?IDC_HAND:IDC_ARROW));
                return 0;
            }
            case WM_MOUSELEAVE:
                tracking=false; hover=-1; ui.point({-1,-1}); redraw(); return 0;
            case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_RBUTTONDOWN: {
                Point p=point(l);
                pressed=event==WM_RBUTTONDOWN?-1:captionAt(p);
                if (pressed<0) ui.clicked(p,(w&MK_CONTROL)!=0,event==WM_RBUTTONDOWN,event==WM_LBUTTONDBLCLK?2:1);
                if (pressed>=0 || ui.dragging) SetCapture(window);
                redraw(); return 0;
            }
            case WM_LBUTTONUP: {
                auto action=pressed;
                pressed=-1; ui.dragging=false;
                if (GetCapture()==window) ReleaseCapture();
                if (action>=0 && action==captionAt(point(l))) {
                    if (action==2) PostMessageW(window,WM_CLOSE,0,0);
                    else ShowWindow(window,action==0?SW_MINIMIZE:IsZoomed(window)?SW_RESTORE:SW_MAXIMIZE);
                }
                redraw(); return 0;
            }
            case WM_CAPTURECHANGED: pressed=-1; ui.dragging=false; return 0;
            case WM_MOUSEWHEEL:
                if (ui.wheel(point(l,true),-GET_WHEEL_DELTA_WPARAM(w)*58./WHEEL_DELTA)) redraw();
                return 0;
            case WM_XBUTTONDOWN:
                if (ui.page==Page::Map) ui.activate({GET_XBUTTON_WPARAM(w)==XBUTTON1?Op::Back:Op::Forward});
                redraw(); return TRUE;
            case WM_DESTROY:
                active=false;
                renderer.reset();
                PostQuitMessage(0);
                return 0;
        }
        return DefWindowProcW(window,event,w,l);
    }
    static LRESULT CALLBACK proc(HWND window,UINT event,WPARAM w,LPARAM l) {
        auto self=reinterpret_cast<Window*>(GetWindowLongPtrW(window,GWLP_USERDATA));
        if (event==WM_NCCREATE) {
            self=static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            self->window=window;
            SetWindowLongPtrW(window,GWLP_USERDATA,LONG_PTR(self));
        }
        if (self) {
            try { return self->message(event,w,l); }
            catch (const std::exception& e) {
                self->active=false;
                self->renderer.reset();
                MessageBoxW(window,wide(e.what()).c_str(),L"OrbitDisk",MB_OK|MB_ICONERROR);
                PostQuitMessage(1);
                return 0;
            }
        }
        return DefWindowProcW(window,event,w,l);
    }
    void create() {
        WNDCLASSEXW wc{};
        wc.cbSize=sizeof(wc); wc.style=CS_DBLCLKS|CS_HREDRAW|CS_VREDRAW;
        wc.lpfnWndProc=proc; wc.hInstance=GetModuleHandleW(nullptr);
        wc.hIcon=LoadIconW(wc.hInstance,MAKEINTRESOURCEW(ID_ICON));
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        wc.lpszClassName=L"OrbitDisk";
        if (!RegisterClassExW(&wc)) throw std::runtime_error("Ошибка регистрации окна.");
        RECT screen{};
        SystemParametersInfoW(SPI_GETWORKAREA,0,&screen,0);
        auto dpi=GetDpiForSystem()/96.;
        int w=std::min(LONG(1150*dpi),screen.right-screen.left);
        int h=std::min(LONG(754*dpi),screen.bottom-screen.top);
        if (!CreateWindowExW(WS_EX_APPWINDOW,wc.lpszClassName,L"OrbitDisk",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
                (screen.left+screen.right-w)/2,(screen.top+screen.bottom-h)/2,w,h,nullptr,nullptr,wc.hInstance,this))
            throw std::runtime_error("Не удалось открыть окно.");
        BOOL darkMode=TRUE;
        DwmSetWindowAttribute(window,20,&darkMode,sizeof(darkMode));
        SetWindowPos(window,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);
    }
    int run(int show) {
        start();
        ShowWindow(window,show);
        UpdateWindow(window);
        while (active) {
            MSG msg{};
            for (int i=0;i<64 && PeekMessageW(&msg,nullptr,0,0,PM_REMOVE);++i) {
                if (msg.message==WM_QUIT) return int(msg.wParam);
                if ((msg.message==WM_KEYDOWN || msg.message==WM_SYSKEYDOWN) && key(msg.wParam,msg.hwnd==input)) {
                    redraw(); continue;
                }
                TranslateMessage(&msg); DispatchMessageW(&msg);
            }
            if (!active) break;
            bool minimized=IsIconic(window);
            bool frame=!minimized && ui.animating() && !ui.scanComposited;
            if (frame) {
                if (FAILED(DwmFlush())) Sleep(8);
            } else {
                auto delay=minimized?0.:ui.nextTick();
                auto timeout=delay?DWORD(std::ceil(delay*1000)):INFINITE;
                MsgWaitForMultipleObjectsEx(0,nullptr,timeout,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            }
            if (!minimized && ui.tick()) redraw();
        }
        return 0;
    }
};
} // namespace
} // namespace orbit

namespace orbit {
#ifndef ORBIT_TEST
static int selfTest(Window& app,const Text& path) {
    Progress fast,slow;
    auto tree=scan(path,fast);
    auto check=scan(path,slow,{true,1});
    auto a=tree->root,b=check->root;
    std::printf("files=%llu folders=%llu logical=%llu repeated=%llu skipped=%llu errors=%llu "
                "bulkPages=%llu fallbackDirs=%llu scan=%.2fms reference=%.2fms\n",
                a->files,a->folders,a->logical,a->repeated,tree->skipped,tree->errors,tree->bulkPages,
                tree->fallbacks,tree->seconds*1000,check->seconds*1000);
    if (a->files!=b->files || a->folders!=b->folders || a->logical!=b->logical ||
        a->allocated!=b->allocated || a->repeated!=b->repeated ||
        tree->skipped!=check->skipped || tree->errors!=check->errors) return 3;
    auto& ui=app.ui;
    app.renderer=std::make_unique<Renderer>(app.window);
    ui.reduceMotion=true; ui.drives={tree->volume};
    app.render();
    if (ui.targets.empty()) return 4;
    ui.reduceMotion=false;
    ui.page=Page::Scanning; ui.scanOrigin=now();
    ui.scanning=std::make_shared<Job<std::shared_ptr<Tree>>>();
    app.render();
    std::printf("composited=%d\n",ui.scanComposited);
    ui.scanning->result=tree; ui.scanning->done=true;
    if (!ui.tick() || ui.page!=Page::Map) return 5;
    app.render();
    ui.activate({Op::Report}); app.render();
    if (ui.targets.empty() || !unchanged(*tree,a)) return 6;
    return 0;
}
#else
int tests(Window&,const Text&);
#endif
} // namespace orbit

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int show) {
    using namespace orbit;
    int count=0;
    auto args=CommandLineToArgvW(GetCommandLineW(),&count);
    bool checking=count==2 && WideView(args[1])==L"--check-update";
    bool testing=count==3 && WideView(args[1])==L"--self-test";
    auto path=testing?utf8(args[2]):Text{};
    LocalFree(args);
    int status=1;
    try {
        if (checking) {
            auto release=latestRelease();
            std::printf("latest=%s available=%d\n",release.number.c_str(),release.available);
            return release.available?0:3;
        }
        require(OleInitialize(nullptr));
        INITCOMMONCONTROLSEX init{sizeof(init),ICC_STANDARD_CLASSES};
        InitCommonControlsEx(&init);
        {
            Window app;
            app.create();
#ifdef ORBIT_TEST
            (void)show;
            status=tests(app,path);
#else
            status=testing?selfTest(app,path):app.run(show);
#endif
            if (IsWindow(app.window)) DestroyWindow(app.window);
        }
        OleUninitialize();
    } catch (const std::exception& e) {
        std::fprintf(stderr,"%s\n",e.what());
#ifdef ORBIT_TEST
        return 2;
#else
        if (!checking && !testing) MessageBoxW(nullptr,wide(e.what()).c_str(),L"OrbitDisk",MB_OK|MB_ICONERROR);
        return 2;
#endif
    }
    return status;
}
#ifdef ORBIT_TEST
#include "tests/Native.hpp"
#endif
