#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace orbit {
using Bytes = std::uint64_t;
using Text = std::string;
using View = std::string_view;
using Clock = std::chrono::steady_clock;
using Stop = std::atomic<bool>;
// Sequential file numbers may also share a long prefix. Spread them across
// the whole table before assigning a shard or a slot.
inline Bytes mixed(Bytes id) {
    id=(id^(id>>30))*0xbf58476d1ce4e5b9ull;
    id=(id^(id>>27))*0x94d049bb133111ebull;
    return id^(id>>31);
}
constexpr size_t limit = 500;
struct Cancelled {};
inline void check(const Stop& stop) {
    if (stop.load(std::memory_order_relaxed)) throw Cancelled{};
}
inline Bytes sum(Bytes a, Bytes b) {
    if (b > UINT64_MAX - a) throw std::overflow_error("Сумма размеров превышает допустимую.");
    return a+b;
}
#ifdef _WIN32
inline constexpr char separator='\\';
#else
inline constexpr char separator='/';
#endif
inline bool component(View name) {
#ifdef _WIN32
    if (name.find_first_of("\\:\"<>|?*")!=View::npos) return false;
#endif
    return !name.empty() && name!="." && name!=".." &&
           name.find('/')==View::npos && name.find('\0')==View::npos;
}
bool absoluteLocalForm(View path);
Text join(View directory,View name);
Text visible(View text);           // For display only. Never used as a path.
Text number(Bytes n);
Text sizeText(Bytes n);
Text percent(Bytes part,Bytes total);
Text duration(double seconds);
struct Volume {
    Text path, name, format;
    Bytes capacity=0, free=0;
    bool removable=false;
    Bytes used() const { return capacity>free?capacity-free:0; }
    double fraction() const { return capacity ? double(used())/double(capacity) : 0; }
};
struct Problem { Text path; int error; };

struct Progress {
    Stop stopped{false};
    std::atomic<bool> computing{false};
    std::atomic<Bytes> files{0},folders{0},bytes{0},errors{0},skipped{0},bulkPages{0},fallbacks{0};
    std::atomic<int64_t> nextUpdate{0};
    std::mutex guard;
    Text current;
    Clock::time_point start=Clock::now();
    void update(View path);
    Text read();
    double seconds() const { return std::chrono::duration<double>(Clock::now()-start).count(); }
};

struct Folder;
struct Entry {
    Folder* parent=nullptr;
    const char* text=nullptr;
    Bytes logical=0, allocated=0, id=0;
    uint32_t length=0;
    bool directory=false, duplicate=false;
    View name() const { return {text,length}; }
    Bytes size(bool disk) const { return duplicate?0:(disk?allocated:logical); }
    Folder* folder();
    const Folder* folder() const;
    bool within(const Folder* dir) const;
    void relative(Text& out) const;
    Text relative() const;
};
struct Folder : Entry {
    std::vector<Entry*> children, alternate;
    Bytes files=0, folders=0, repeated=0;
    uint32_t excluded=0, first=0, end=0;
    int error=0;
    bool prepared=false;
    void prepareLeaf(const Stop&);
    const std::vector<Entry*>& order(bool disk) const {
        return !disk && !alternate.empty() ? alternate : children;
    }
};
inline Folder* Entry::folder() { return directory ? static_cast<Folder*>(this) : nullptr; }
inline const Folder* Entry::folder() const { return directory ? static_cast<const Folder*>(this) : nullptr; }
struct Bigger {
    bool disk;
    bool operator()(const Entry* a, const Entry* b) const {
        const auto x=a->size(disk), y=b->size(disk);
        if (x!=y) return x>y;
        return a->name()<b->name();
    }
};

// One writer per shard. Names and file records live in stable pages. Destruction
// releases whole pages and never walks down a potentially very deep folder tree.
class Shard {
    std::vector<std::unique_ptr<unsigned char[]>> pages;
    size_t left=0;
    unsigned char* cursor=nullptr;
    std::deque<Folder> folders;
    unsigned char* alloc(size_t);
public:
    std::vector<Entry*> links;
    size_t capacity=0;
    Folder* directory(Folder* parent,View name,Bytes id);
    Entry* file(Folder* parent,View name,Bytes logical,Bytes allocated,Bytes id,bool multiple=false);
};
struct Result {
    std::vector<Entry*> items;
    Bytes matches=0;
};
struct Tree {
    Text path;
    Volume volume;
    std::int64_t device=0;
    Folder* root=nullptr;
    std::vector<std::unique_ptr<Shard>> shards;
    std::vector<Folder*> dirs;
    std::vector<Problem> problems;
    Bytes skipped=0,errors=0,bulkPages=0,fallbacks=0;
    double seconds=0;
    Tree(Text path,Text label,Bytes id,unsigned workers=1);
    Text full(const Entry* item) const { return join(path,item->relative()); }
    Folder* locate(View relative) const;
    // Called exactly once after all writers have joined. The UI only receives
    // a finished immutable snapshot. The previous map survives failure/cancel.
    void finish(const Stop& stop);
    Result find(const Folder*,bool disk,View query,const Stop& stop,unsigned workers=4) const;
};

struct ScanOptions {
    bool portable=false; // use POSIX stat for the compatibility/self-test pass
    unsigned workers=0;
};
std::vector<Volume> volumes();
std::shared_ptr<Tree> scan(const Text& path, Progress&,ScanOptions options={});
bool unchanged(const Tree&,const Entry*);
bool unicodeMatch(View name,View query); // platform canonical-equivalence fallback
} // namespace orbit
