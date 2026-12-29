#if !defined(__APPLE__)
#error This translation unit targets macOS.
#endif
#include "../shared/Scan.hpp"
#include <cerrno>
#include <cctype>
#include <dirent.h>
#include <fcntl.h>
#include <sys/attr.h>
#include <sys/mount.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <thread>
#include <unistd.h>

namespace orbit {
namespace {
static_assert(sizeof(dev_t)==4 && sizeof(off_t)==8 && sizeof(fsobj_type_t)==4);
static_assert(sizeof(attribute_set_t)==20 && sizeof(attrreference_t)==8);
static_assert(bulk::common==(ATTR_CMN_NAME|ATTR_CMN_DEVID|ATTR_CMN_OBJTYPE|ATTR_CMN_FLAGS|
                              ATTR_CMN_FILEID|ATTR_CMN_ERROR|ATTR_CMN_RETURNED_ATTRS));
static_assert(bulk::file==(ATTR_FILE_LINKCOUNT|ATTR_FILE_ALLOCSIZE|ATTR_FILE_DATALENGTH));
static_assert(bulk::mount==ATTR_DIR_MOUNTSTATUS);
constexpr View dataPath="/System/Volumes/Data";
constexpr int dirFlags=O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW_ANY;
constexpr uint32_t excludedFlags=SF_DATALESS|SF_FIRMLINK;
constexpr uint32_t exclusionMount=DIR_MNTSTATUS_MNTPOINT|DIR_MNTSTATUS_TRIGGER;

struct FD {
    int value=-1;
    explicit FD(int fd=-1):value(fd) {}
    FD(const FD&)=delete;
    FD& operator=(const FD&)=delete;
    FD(FD&& other) noexcept:value(other.value) { other.value=-1; }
    ~FD() {
        if (value>=0) { const int saved=errno; close(value); errno=saved; }
    }
    int release() { int fd=value; value=-1; return fd; }
    void replace(int fd) { if (value>=0) close(value); value=fd; }
};

// Each scanner uses its own short-lived thread. Neither the system nor
// other applications have their IO policies changed.
void noDownloads() {
    (void)setiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES,IOPOL_SCOPE_THREAD,
                         IOPOL_MATERIALIZE_DATALESS_FILES_OFF);
    (void)setiopolicy_np(IOPOL_TYPE_VFS_TRIGGER_RESOLVE,IOPOL_SCOPE_THREAD,IOPOL_VFS_TRIGGER_RESOLVE_OFF);
    (void)setiopolicy_np(IOPOL_TYPE_VFS_ATIME_UPDATES,IOPOL_SCOPE_THREAD,IOPOL_ATIME_UPDATES_OFF);
}

Bytes product(Bytes blocks,Bytes unit) {
    return unit && blocks<=UINT64_MAX/unit ? blocks*unit : 0;
}
Volume describe(const struct statfs& fs) {
    Text mount=fs.f_mntonname;
    bool system=mount=="/" || mount==dataPath;
    Text label=system?(mount=="/"?"Системный диск":"Данные Mac"):mount.substr(mount.rfind('/')+1);
    Text type=fs.f_fstypename;
    for (auto& ch:type) ch=char(std::toupper(static_cast<unsigned char>(ch)));
    const auto capacity=product(fs.f_blocks,fs.f_bsize);
    return {mount,label,type,capacity,std::min(capacity,product(fs.f_bavail,fs.f_bsize)),
            (fs.f_flags & MNT_REMOVABLE)!=0};
}
bool local(const struct statfs& fs) {
    return (fs.f_flags & MNT_LOCAL) && !(fs.f_flags & MNT_AUTOMOUNTED);
}
std::vector<struct statfs> mounts() {
    int n=getfsstat(nullptr,0,MNT_NOWAIT);
    if (n<0 || n>100000) throw std::runtime_error("Не удалось получить список томов.");
    std::vector<struct statfs> all(size_t(n)+16);
    n=getfsstat(all.data(),int(all.size()*sizeof(struct statfs)),MNT_NOWAIT);
    if (n<0 || size_t(n)>=all.size()) throw std::runtime_error("Список дисков изменился. Обновите его.");
    all.resize(size_t(n));
    // A non-browsable APFS volume can be absent from the returned list.
    // Only accept the exact local Data mount, never the containing volume.
    bool apfsRoot=false,hasData=false;
    for (const auto& fs:all) {
        const View p=fs.f_mntonname;
        if (p==dataPath) hasData=true;
        if (p=="/" && local(fs) && View(fs.f_fstypename)=="apfs") apfsRoot=true;
    }
    if (apfsRoot && !hasData) {
        struct statfs data{};
        if (statfs(dataPath.data(),&data)==0 && local(data) && View(data.f_mntonname)==dataPath &&
            View(data.f_fstypename)=="apfs") all.push_back(data);
    }
    return all;
}
bool under(View path,View prefix) {
    return path==prefix || (path.size()>prefix.size() && path[prefix.size()]=='/' &&
                            path.substr(0,prefix.size())==prefix);
}
bool permitted(View path,const std::vector<struct statfs>& all) {
    if (!absoluteLocalForm(path) || under(path,"/net") || under(path,"/Network")) return false;
    size_t max=0;
    bool result=false;
    for (const auto& fs:all) {
        View p=fs.f_mntonname;
        if ((p=="/" || under(path,p)) && p.size()>=max) {
            result=local(fs);
            max=p.size();
        }
    }
    return result;
}

// Open a directory relative to an already verified root. No symbolic links in
// any component. For paths over PATH_MAX walk components with at most two
// transient descriptors and keep the same checks.
FD openDir(int base,const Text& path) {
    int fd=openat(base,path.empty()?".":path.c_str(),dirFlags);
    if (fd>=0 || errno!=ENAMETOOLONG) return FD(fd);
    bool absolute=path.front()=='/';
    FD current(openat(base,absolute?"/":".",dirFlags));
    if (current.value<0) return current;
    for (size_t i=absolute?1:0;i<path.size();) {
        auto sep=path.find('/',i);
        Text part=path.substr(i,sep-i);
        if (!component(part)) { errno=EINVAL; return FD(); }
        int next=openat(current.value,part.c_str(),dirFlags);
        if (next<0) return FD();
        current.replace(next);
        if (sep==Text::npos) break;
        i=sep+1;
    }
    return current;
}

bool identity(const struct stat& st,const Tree& tree,const Entry& entry) {
    return st.st_dev==tree.device && (!entry.id || Bytes(st.st_ino)==entry.id) &&
           !(st.st_flags & excludedFlags) && (entry.directory?S_ISDIR(st.st_mode):S_ISREG(st.st_mode));
}

class DarwinReader final : public Reader {
    const Tree& tree;
    int base;
    Progress& progress;
    bool fallback;

    // fstatat on a single validated component never opens the file and never
    // follows the final symlink. st_blocks is expressed in 512-byte units.
    void one(int fd,View name,Visitor& sink) const {
        if (!component(name)) { sink.skip(); return; }
        struct stat st{};
        if (fstatat(fd,name.data(),&st,AT_SYMLINK_NOFOLLOW)<0) {
            sink.issue(name,errno); return;
        }
        if (st.st_dev!=tree.device || (st.st_flags & excludedFlags)) { sink.skip(); return; }
        if (S_ISDIR(st.st_mode)) sink.directory(name,st.st_ino);
        else if (S_ISREG(st.st_mode)) {
            if (st.st_size<0 || st.st_blocks<0) { sink.issue(name,EIO); return; }
            sink.file(name,st.st_ino,Bytes(st.st_size),product(st.st_blocks,512),st.st_nlink>1);
        } else sink.skip();
    }

    int posix(int fd,Visitor& sink) const {
        // Never mix readdir and getattrlistbulk on one open file description.
        FD fresh(openat(fd,".",dirFlags));
        if (fresh.value<0) return errno;
        std::unique_ptr<DIR,decltype(&closedir)> dir(fdopendir(fresh.value),closedir);
        if (!dir) return errno;
        fresh.release();
        progress.fallbacks.fetch_add(1,std::memory_order_relaxed);
        for (;;) {
            sink.checkStop();
            errno=0;
            auto* item=readdir(dir.get());
            if (!item) return errno;
            View name(item->d_name,item->d_namlen);
            if (name=="." || name=="..") continue;
            one(fd,name,sink);
        }
    }
public:
    DarwinReader(const Tree& t,int root,Progress& p,bool portable)
        :tree(t),base(root),progress(p),fallback(portable) {}
    void prepareThread() const override { noDownloads(); }
    int read(const Folder& d,const Text& relative,Visitor& sink,Scratch& scratch) const override {
        FD opened;
        if (d.parent) opened.replace(openDir(base,relative).release());
        const int fd=d.parent?opened.value:base;
        if (fd<0) return errno;
        struct stat st{};
        if (fstat(fd,&st)<0) return errno;
        if (!identity(st,tree,d)) return ESTALE;
        if (fallback) return posix(fd,sink);
        struct attrlist attrs{};
        attrs.bitmapcount=ATTR_BIT_MAP_COUNT;
        attrs.commonattr=bulk::common;
        attrs.dirattr=bulk::mount;
        attrs.fileattr=bulk::file;
        bool first=true;
        for (;;) {
            sink.checkStop();
            int n=getattrlistbulk(fd,&attrs,scratch.page.get(),Scratch::bytes,0);
            if (n==0) return 0;
            if (n<0) {
                int err=errno;
                if (err==EINTR) continue;
                if (first && (err==ENOTSUP || err==EINVAL || err==ENOSYS || err==ERANGE || err==ENOTTY))
                    return posix(fd,sink);
                return err;
            }
            if (!bulk::decode(scratch.page.get(),Scratch::bytes,n,scratch.entries)) {
                // Restart only before committing any rows. A later bad page
                // is reported as an incomplete directory, never counted twice.
                return first?posix(fd,sink):EIO;
            }
            // Reserve only after validating the complete first page. Avoid
            // repeated pointer-vector allocations for ordinary directories.
            if (first && n>=4) sink.reserve(size_t(n));
            first=false;
            progress.bulkPages.fetch_add(1,std::memory_order_relaxed);
            for (const auto& item:scratch.entries) {
                if (item.err) { sink.issue(item.label,int(item.err)); continue; }
                if ((item.bits & excludedFlags) || (item.mountStatus & exclusionMount)) {
                    sink.skip(); continue;
                }
                if (!item.complete) { one(fd,item.label,sink); continue; }
                if (item.dev!=tree.device) { sink.skip(); continue; }
                if (item.kind==bulk::directory) sink.directory(item.label,item.id);
                else if (item.kind==bulk::regular)
                    sink.file(item.label,item.id,Bytes(item.length),(Bytes(item.allocation)+511)&~Bytes(511),item.nlink>1);
                else sink.skip();
            }
        }
    }
};
} // namespace

std::vector<Volume> volumes() {
    std::vector<Volume> result;
    auto all=mounts();
    // On modern macOS the writable Data volume contains the user files.
    // Avoid visiting both the firmlink view and its backing directories.
    auto data=std::find_if(all.begin(),all.end(),[](auto& fs){
        return local(fs) && View(fs.f_mntonname)==dataPath;
    });
    for (const auto& fs:all) {
        if (!local(fs)) continue;
        View p=fs.f_mntonname;
        if (p==dataPath || (p=="/" && data==all.end()))
            result.insert(result.begin(),describe(fs));
        else if (p.size()>9 && p.substr(0,9)=="/Volumes/" && !(fs.f_flags&MNT_DONTBROWSE) &&
                 p.find('/',9)==View::npos) result.push_back(describe(fs));
    }
    return result;
}

std::shared_ptr<Tree> scan(const Text& requested,Progress& progress,ScanOptions options) {
    check(progress.stopped);
    noDownloads();
    Text path=requested;
    if (!absoluteLocalForm(path)) throw std::runtime_error("Выберите папку на локальном диске.");
    if (path.size()>1 && path.back()=='/') path.pop_back();
    auto all=mounts();
    if (!permitted(path,all))
        throw std::runtime_error("Выберите папку на локальном диске.");
    if (path=="/") for (const auto& fs:all)
        if (local(fs) && View(fs.f_mntonname)==dataPath) { path=Text(dataPath); break; }
    FD base=openDir(AT_FDCWD,path);
    if (base.value<0) {
        if (errno==EACCES || errno==EPERM)
            throw std::runtime_error("Нет доступа к папке. Проверьте разрешения в настройках macOS.");
        if (errno==ELOOP || errno==ENOTDIR)
            throw std::runtime_error("Выберите саму папку, без символических ссылок в пути.");
        throw std::runtime_error("Папка недоступна. Проверьте подключение диска и повторите попытку.");
    }
    struct stat root{};
    struct statfs fs{};
    if (fstat(base.value,&root)<0 || fstatfs(base.value,&fs)<0 || !local(fs) ||
        !S_ISDIR(root.st_mode) || (root.st_flags & excludedFlags))
        throw std::runtime_error("Выберите локальную папку, содержимое которой доступно на этом Mac.");
    Volume volume=describe(fs);
    unsigned workers=options.workers?std::clamp(options.workers,1u,8u):
        (volume.removable?2u:std::clamp(std::thread::hardware_concurrency()/2+2,2u,8u));
    Text label=volume.path==path?volume.name:path.substr(path.rfind('/')+1);
    auto tree=std::make_shared<Tree>(path,label,root.st_ino,workers);
    tree->device=root.st_dev;
    tree->volume=std::move(volume);
    uint64_t ram=0;
    size_t len=sizeof(ram);
    if (sysctlbyname("hw.memsize",&ram,&len,nullptr,0)<0 || ram==0) ram=8ull<<30;
    DarwinReader reader(*tree,base.value,progress,options.portable);
    ScanPool(*tree,progress,reader,ram/3).run();
    return tree;
}

// Finder requests are revalidated against the original directory and inode.
// Do not select an object that has since been replaced by a link or moved.
bool unchanged(const Tree& tree,const Entry* e) {
    if (!e || !e->id || !e->within(tree.root)) return false;
    noDownloads();
    if (!permitted(tree.path,mounts())) return false;
    auto base=openDir(AT_FDCWD,tree.path);
    struct stat st{};
    if (base.value<0 || fstat(base.value,&st)<0 || !identity(st,tree,*tree.root)) return false;
    if (!e->parent) return true;
    auto parent=openDir(base.value,e->parent->relative());
    if (parent.value<0 || fstat(parent.value,&st)<0 || !identity(st,tree,*e->parent)) return false;
    return fstatat(parent.value,e->text,&st,AT_SYMLINK_NOFOLLOW)==0 && identity(st,tree,*e);
}
} // namespace orbit
