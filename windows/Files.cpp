#include "Windows.hpp"
#include "../shared/Scan.hpp"
#include <cerrno>
#include <thread>

namespace orbit {
namespace {
constexpr DWORD excluded=FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE|
                         FILE_ATTRIBUTE_RECALL_ON_OPEN|FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS|
                         FILE_ATTRIBUTE_DEVICE;
struct Handle {
    HANDLE value;
    explicit Handle(HANDLE h):value(h) {}
    Handle(const Handle&)=delete;
    ~Handle() { if (value!=INVALID_HANDLE_VALUE) CloseHandle(value); }
    explicit operator bool() const { return value!=INVALID_HANDLE_VALUE; }
};
struct Listing {
    HANDLE value;
    ~Listing() { if (value!=INVALID_HANDLE_VALUE) FindClose(value); }
};
Bytes fileId(const BY_HANDLE_FILE_INFORMATION& info) {
    return Bytes(info.nFileIndexHigh)<<32 | info.nFileIndexLow;
}
Handle openItem(const Wide& path,bool enumerate=false) {
    return Handle(CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES|(enumerate?FILE_LIST_DIRECTORY:0),
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
}
bool accessible(const BY_HANDLE_FILE_INFORMATION& info,bool directory) {
    return !(info.dwFileAttributes&excluded) &&
        bool(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)==directory;
}
bool local(const wchar_t* root) {
    auto kind=GetDriveTypeW(root);
    return kind==DRIVE_FIXED || kind==DRIVE_REMOVABLE || kind==DRIVE_RAMDISK;
}
Volume describe(const Wide& root,DWORD* features=nullptr) {
    DWORD flags=0;
    wchar_t name[261]{},format[261]{};
    ULARGE_INTEGER total{},free{};
    if (!local(root.c_str()) ||
        !GetDiskFreeSpaceExW(root.c_str(),nullptr,&total,&free) ||
        !GetVolumeInformationW(root.c_str(),name,261,nullptr,nullptr,&flags,format,261)) return {};
    if (features) *features=flags;
    auto label=utf8(root.substr(0,2));
    if (*name) label=utf8(name)+" ("+label+")";
    return {utf8(root),label,utf8(format),total.QuadPart,free.QuadPart,
            GetDriveTypeW(root.c_str())==DRIVE_REMOVABLE};
}
int fileError(DWORD error=GetLastError()) {
    switch (error) {
        case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: return ENOENT;
        case ERROR_ACCESS_DENIED: case ERROR_SHARING_VIOLATION: return EACCES;
        case ERROR_FILENAME_EXCED_RANGE: return ENAMETOOLONG;
        default: return EIO;
    }
}
// Check each component of the selected root, including the last one. The
// extended-length prefix is added internally only after local path checks.
bool inspectPath(const Wide& path,bool directory,BY_HANDLE_FILE_INFORMATION& info) {
    if (path.size()<3 || !local(path.substr(0,3).c_str())) return false;
    size_t i=3;
    for (;;) {
        bool last=i==path.size();
        auto h=openItem(L"\\\\?\\"+path.substr(0,i));
        if (!h || !GetFileInformationByHandle(h.value,&info) || !accessible(info,!last || directory))
            return false;
        if (last) return true;
        i=std::min(path.find(L'\\',i+1),path.size());
    }
}

class WindowsReader final : public Reader {
    const Tree& tree;
    Progress& progress;
    const Wide base;
    const bool hardLinks,portable;

    // Filesystems without a bulk ID listing need a metadata handle for
    // identity and allocation. Also use one for sparse and compressed data.
    void one(const Wide& folder,WideView name,Visitor& sink) const {
        auto label=utf8(name);
        if (!component(label)) { sink.skip(); return; }
        auto h=openItem(folder+L"\\"+Wide(name));
        BY_HANDLE_FILE_INFORMATION info{};
        if (!h || !GetFileInformationByHandle(h.value,&info)) { sink.issue(label,fileError()); return; }
        auto attr=info.dwFileAttributes;
        if (attr&excluded || info.dwVolumeSerialNumber!=tree.device) { sink.skip(); return; }
        if (attr&FILE_ATTRIBUTE_DIRECTORY) { sink.directory(label,fileId(info)); return; }
        FILE_STANDARD_INFO stat{};
        if (!GetFileInformationByHandleEx(h.value,FileStandardInfo,&stat,sizeof(stat)) ||
            stat.EndOfFile.QuadPart<0 || stat.AllocationSize.QuadPart<0) {
            sink.issue(label,fileError()); return;
        }
        Bytes allocated=stat.AllocationSize.QuadPart;
        if (attr&(FILE_ATTRIBUTE_SPARSE_FILE|FILE_ATTRIBUTE_COMPRESSED)) {
            FILE_COMPRESSION_INFO compressed{};
            if (GetFileInformationByHandleEx(h.value,FileCompressionInfo,&compressed,sizeof(compressed)) &&
                compressed.CompressedFileSize.QuadPart>=0)
                allocated=compressed.CompressedFileSize.QuadPart;
        }
        sink.file(label,fileId(info),stat.EndOfFile.QuadPart,allocated,hardLinks && stat.NumberOfLinks>1);
    }
    int fallback(const Wide& folder,Visitor& sink) const {
        progress.fallbacks.fetch_add(1,std::memory_order_relaxed);
        WIN32_FIND_DATAW data{};
        Listing listing{FindFirstFileExW((folder+L"\\*").c_str(),FindExInfoBasic,&data,
                                        FindExSearchNameMatch,nullptr,FIND_FIRST_EX_LARGE_FETCH)};
        if (listing.value==INVALID_HANDLE_VALUE) {
            auto error=GetLastError();
            return error==ERROR_FILE_NOT_FOUND?0:fileError(error);
        }
        do {
            sink.checkStop();
            WideView name=data.cFileName;
            if (name==L"." || name==L"..") continue;
            if (data.dwFileAttributes&excluded) sink.skip();
            else one(folder,name,sink);
        } while (FindNextFileW(listing.value,&data));
        auto error=GetLastError();
        return error==ERROR_NO_MORE_FILES?0:fileError(error);
    }
public:
    WindowsReader(const Tree& t,Progress& p,bool links,bool slow):
        tree(t),progress(p),base(L"\\\\?\\"+wide(t.path)),hardLinks(links),portable(slow) {}
    int read(const Folder& directory,const Text& relative,Visitor& sink,Scratch& scratch) const override {
        Wide path=base;
        if (!relative.empty()) {
            if (path.back()!=L'\\') path+=L'\\';
            path+=wide(relative);
        }
        auto h=openItem(path,true);
        BY_HANDLE_FILE_INFORMATION info{};
        if (!h || !GetFileInformationByHandle(h.value,&info)) return fileError();
        if (!accessible(info,true) || info.dwVolumeSerialNumber!=tree.device || fileId(info)!=directory.id)
            return ENOENT;
        // A root already ends in a backslash. Keep exactly one for children.
        if (path.back()==L'\\') path.pop_back();
        if (portable) return fallback(path,sink);
        constexpr size_t header=offsetof(FILE_ID_BOTH_DIR_INFO,FileName);
        bool first=true;
        for (;;) {
            sink.checkStop();
            if (!GetFileInformationByHandleEx(h.value,FileIdBothDirectoryInfo,
                    scratch.page.get(),DWORD(Scratch::bytes))) {
                auto error=GetLastError();
                if (error==ERROR_NO_MORE_FILES || error==ERROR_FILE_NOT_FOUND) return 0;
                if (first && (error==ERROR_NOT_SUPPORTED || error==ERROR_INVALID_FUNCTION ||
                    error==ERROR_INVALID_PARAMETER || error==ERROR_CALL_NOT_IMPLEMENTED))
                    return fallback(path,sink);
                return fileError(error);
            }
            first=false;
            progress.bulkPages.fetch_add(1,std::memory_order_relaxed);
            size_t pos=0;
            for (;;) {
                if (pos>Scratch::bytes-header || pos%8) return EIO;
                auto& item=*reinterpret_cast<const FILE_ID_BOTH_DIR_INFO*>(scratch.page.get()+pos);
                auto next=item.NextEntryOffset;
                auto extent=next?size_t(next):Scratch::bytes-pos;
                if (extent>Scratch::bytes-pos || extent<header || item.FileNameLength%2 ||
                    item.FileNameLength>extent-header) return EIO;
                WideView name(item.FileName,item.FileNameLength/sizeof(wchar_t));
                auto attr=item.FileAttributes;
                if (name!=L"." && name!=L"..") {
                    if (attr&excluded) sink.skip();
                    else if (!item.FileId.QuadPart || attr&(FILE_ATTRIBUTE_SPARSE_FILE|FILE_ATTRIBUTE_COMPRESSED))
                        one(path,name,sink);
                    else if (attr&FILE_ATTRIBUTE_DIRECTORY) sink.directory(utf8(name),Bytes(item.FileId.QuadPart));
                    else if (item.EndOfFile.QuadPart<0 || item.AllocationSize.QuadPart<0) sink.issue(utf8(name),EIO);
                    else sink.file(utf8(name),Bytes(item.FileId.QuadPart),item.EndOfFile.QuadPart,
                                   item.AllocationSize.QuadPart,hardLinks);
                }
                if (!next) break;
                pos+=next;
            }
        }
    }
};
} // namespace

std::vector<Volume> volumes() {
    auto previous=DWORD(0);
    SetThreadErrorMode(SEM_FAILCRITICALERRORS,&previous);
    auto mask=GetLogicalDrives();
    std::vector<Volume> result;
    wchar_t system[MAX_PATH]{};
    GetWindowsDirectoryW(system,MAX_PATH);
    for (unsigned i=0;i<26;++i) {
        if (!(mask&(1u<<i))) continue;
        Wide root=L"A:\\";
        root[0]+=wchar_t(i);
        auto v=describe(root);
        if (!v.capacity) continue;
        if (root.front()==system[0]) result.insert(result.begin(),std::move(v));
        else result.push_back(std::move(v));
    }
    SetThreadErrorMode(previous,nullptr);
    return result;
}

std::shared_ptr<Tree> scan(const Text& requested,Progress& progress,ScanOptions options) {
    check(progress.stopped);
    if (!absoluteLocalForm(requested)) throw std::runtime_error("Выберите локальную папку.");
    Text path=requested;
    if (path.size()>3 && path.back()=='\\') path.pop_back();
    auto native=wide(path);
    BY_HANDLE_FILE_INFORMATION info{};
    if (!inspectPath(native,true,info))
        throw std::runtime_error("Выберите доступную локальную папку без ссылок в пути.");
    DWORD features=0;
    auto volume=describe(native.substr(0,3),&features);
    if (volume.path.empty()) throw std::runtime_error("Диск недоступен.");
    auto label=path.size()==3?volume.name:path.substr(path.rfind('\\')+1);
    auto workers=options.workers?std::clamp(options.workers,1u,8u):
        (volume.removable?2u:std::clamp(std::thread::hardware_concurrency()/2+2,2u,8u));
    auto tree=std::make_shared<Tree>(path,label,fileId(info),workers);
    tree->volume=std::move(volume);
    tree->device=info.dwVolumeSerialNumber;
    MEMORYSTATUSEX memory{};
    memory.dwLength=sizeof(memory);
    auto ram=GlobalMemoryStatusEx(&memory)?memory.ullTotalPhys:8ull<<30;
    WindowsReader reader(*tree,progress,(features&FILE_SUPPORTS_HARD_LINKS)!=0,options.portable);
    ScanPool(*tree,progress,reader,ram/3).run();
    return tree;
}

bool unchanged(const Tree& tree,const Entry* item) {
    if (!item || !item->id || !item->within(tree.root)) return false;
    BY_HANDLE_FILE_INFORMATION info{};
    return inspectPath(wide(tree.full(item)),item->directory,info) &&
           info.dwVolumeSerialNumber==tree.device && fileId(info)==item->id;
}

bool unicodeMatch(View name,View query) {
    auto normalized=[](View text) {
        auto input=wide(text);
        if (input.empty()) return Wide{};
        int n=NormalizeString(NormalizationC,input.data(),int(input.size()),nullptr,0);
        if (n<=0) return input;
        Wide out(n,0);
        n=NormalizeString(NormalizationC,input.data(),int(input.size()),out.data(),n);
        if (n<=0) return input;
        out.resize(n);
        return out;
    };
    auto a=normalized(name),b=normalized(query);
    return !b.empty() && FindStringOrdinal(FIND_FROMSTART,a.data(),int(a.size()),b.data(),int(b.size()),TRUE)>=0;
}
} // namespace orbit
