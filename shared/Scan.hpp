#pragma once
#include "Engine.hpp"
#ifndef _WIN32
#include "../macos/Bulk.hpp"
#endif
#include <condition_variable>
#include <exception>

namespace orbit {
// DirectoryReader is the single platform boundary in traversal. In tests it
// also supports deterministic simulations of blocked and changing folders.
struct Scratch {
    static constexpr size_t bytes=96*1024;
    std::unique_ptr<unsigned char[]> page{new unsigned char[bytes]{}};
#ifndef _WIN32
    std::vector<bulk::Record> entries;
#endif
    Text path;
};
class ScanPool;
class Visitor {
    friend class ScanPool;
    ScanPool& pool;
    Shard& shard;
    Folder* parent;
    Bytes files=0,bytes=0,cost=0;
    std::vector<Folder*> children;
    void flush();
public:
    Visitor(ScanPool&,Shard&,Folder*);
    void reserve(size_t count) { parent->children.reserve(count); }
    void issue(View name,int error);
    void skip();
    void directory(View name,Bytes id);
    void file(View name,Bytes id,Bytes logical,Bytes allocated,bool linked);
    void checkStop() const;
};
struct Reader {
    virtual ~Reader()=default;
    virtual void prepareThread() const {}
    virtual int read(const Folder&,const Text& relative,Visitor&,Scratch&) const=0;
};
class ScanPool {
    friend class Visitor;
    Tree& tree;
    Progress& progress;
    const Reader& reader;
    std::mutex guard;
    std::condition_variable ready;
    std::deque<Folder*> jobs;
    struct alignas(64) Seen {
        std::mutex guard;
        std::vector<Bytes> ids;
        size_t used=0;
        bool insert(Bytes id,Bytes hash);
    };
    std::array<Seen,32> visited;
    bool mark(Bytes id);
    bool concurrent=false;
    std::exception_ptr failure;
    size_t active=0,waiting=0;
    const Bytes budget;
    std::atomic<Bytes> cost{0};
    void report(Folder*,View,int);
    void runOne(Folder*,unsigned,Scratch&);
    void worker(unsigned);
public:
    ScanPool(Tree&,Progress&,const Reader&,Bytes budget=UINT64_MAX);
    void run();
};
} // namespace orbit
