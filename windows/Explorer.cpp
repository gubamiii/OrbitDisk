#include "Windows.hpp"
#include <exdisp.h>
#include <shldisp.h>
#include <shobjidl.h>

namespace orbit {
namespace {
struct ShellString {
    BSTR text=nullptr;
    ~ShellString() { SysFreeString(text); }
};

bool matches(FolderItem* item,WideView expected) {
    ShellString path;
    return item && SUCCEEDED(item->get_Path(&path.text)) && path.text &&
        CompareStringOrdinal(path.text,SysStringLen(path.text),expected.data(),int(expected.size()),TRUE)==CSTR_EQUAL;
}

// With a folder already open, /select can just focus its window and leave
// the previous selection unchanged. Select the item in the matching view.
// Only the background worker touches Explorer, and no shell handles persist.
bool selectExisting(const Wide& path) {
    auto split=path.rfind(L'\\');
    if (split==Wide::npos || split+1==path.size() || !GetShellWindow()) return false;
    auto directory=WideView(path).substr(0,std::max<size_t>(3,split));
    if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE))) return false;
    struct Com { ~Com() { CoUninitialize(); } } com;
    ComPtr<IShellWindows> windows;
    LONG count=0;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows,nullptr,CLSCTX_LOCAL_SERVER,IID_PPV_ARGS(&windows))) ||
        FAILED(windows->get_Count(&count))) return false;
    for (LONG i=0;i<count;++i) {
        VARIANT index{};
        index.vt=VT_I4; index.lVal=i;
        ComPtr<IDispatch> dispatch,document;
        ComPtr<IWebBrowserApp> browser;
        ComPtr<IShellFolderViewDual> view;
        ComPtr<::Folder> folder;
        ComPtr<Folder2> folder2;
        ComPtr<FolderItem> root,child;
        SHANDLE_PTR handle=0;
        if (FAILED(windows->Item(index,&dispatch)) || !dispatch || FAILED(dispatch.As(&browser)) ||
            FAILED(browser->get_HWND(&handle)) || !handle ||
            FAILED(browser->get_Document(&document)) || !document || FAILED(document.As(&view)) ||
            FAILED(view->get_Folder(&folder)) || !folder || FAILED(folder.As(&folder2)) ||
            FAILED(folder2->get_Self(&root)) || !matches(root.Get(),directory)) continue;
        ShellString name{SysAllocString(path.c_str()+split+1)};
        if (!name.text || FAILED(folder->ParseName(name.text,&child)) || !matches(child.Get(),path)) continue;
        // The VARIANT borrows the reference held by child for this call.
        VARIANT target{};
        target.vt=VT_DISPATCH; target.pdispVal=child.Get();
        if (view->SelectItem(&target,SVSI_SELECT|SVSI_DESELECTOTHERS|SVSI_ENSUREVISIBLE|SVSI_FOCUSED)!=S_OK)
            continue;
        auto hwnd=reinterpret_cast<HWND>(handle);
        if (IsIconic(hwnd)) ShowWindowAsync(hwnd,SW_RESTORE);
        SetForegroundWindow(hwnd);
#ifdef ORBIT_TEST
        std::puts("Selected in an existing Explorer view");
#endif
        return true;
    }
    return false;
}
} // namespace

void showInExplorer(const FinderItem& item) {
    // Use the system Explorer directly. A file is always an argument to
    // /select, never the executable or the target of an Open verb.
    constexpr auto failed="Проводник не смог показать объект. Скопируйте путь из сведений.";
    if (!absoluteLocalForm(item.path)) throw std::runtime_error(failed);
    auto path=wide(item.path);
    if (path.empty() || path.find(L'"')!=Wide::npos) throw std::runtime_error(failed);
    bool select=!item.directory || !item.openFolder;
    if (select && selectExisting(path)) return;
    wchar_t system[MAX_PATH+1]{};
    auto n=GetSystemWindowsDirectoryW(system,MAX_PATH+1);
    if (!n || n>MAX_PATH) throw std::runtime_error(failed);
    Wide explorer=Wide(system)+L"\\explorer.exe";
    Wide command=L"\""+explorer+L"\" ";
    if (select) command+=L"/select,";
    command+=path.size()==3?path:L"\""+path+L"\"";
    STARTUPINFOW startup{};
    startup.cb=sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(explorer.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,
                        system,&startup,&process)) throw std::runtime_error(failed);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}
} // namespace orbit
