#include "Scan.hpp"
#include <cerrno>
#include <thread>

namespace orbit {
Visitor::Visitor(ScanPool& p,Shard& s,Folder* d):pool(p),shard(s),parent(d) {}
void Visitor::issue(View name,int error) { pool.report(parent,name,error); }
void Visitor::checkStop() const { check(pool.progress.stopped); }
void Visitor::skip() {
    ++parent->excluded;
    pool.progress.skipped.fetch_add(1,std::memory_order_relaxed);
}
void Visitor::directory(View name,Bytes id) {
    checkStop();
    if (!component(name) || !id) { skip(); return; }
    if (!pool.mark(id)) { skip(); return; }
    children.push_back(shard.directory(parent,name,id));
    cost+=sizeof(Folder)+name.size()+80;
    if (cost>=256*1024) flush();
}
void Visitor::file(View name,Bytes id,Bytes logical,Bytes allocated,bool linked) {
    if (!component(name)) { skip(); return; }
    shard.file(parent,name,logical,allocated,id,linked);
    ++files;
    bytes=sum(bytes,allocated);
    cost+=sizeof(Entry)+name.size()+32+(linked?56:0);
    if (files>=1024 || cost>=256*1024) flush();
}
void Visitor::flush() {
    checkStop();
    if (cost && pool.cost.fetch_add(cost,std::memory_order_relaxed)+cost>pool.budget)
        throw std::runtime_error("Дерево слишком велико для доступной памяти. Выберите папку поменьше.");
    if (files) {
        pool.progress.files.fetch_add(files,std::memory_order_relaxed);
        pool.progress.bytes.fetch_add(bytes,std::memory_order_relaxed);
    }
    cost=files=bytes=0;
}

ScanPool::ScanPool(Tree& t,Progress& p,const Reader& r,Bytes b)
    :tree(t),progress(p),reader(r),budget(b) {}
namespace {
// Mix the file number before using the high bits for a shard and the low
// bits for its table. File numbers may be sequential or share a long prefix.
Bytes mixed(Bytes id) {
    id=(id^(id>>30))*0xbf58476d1ce4e5b9ull;
    id=(id^(id>>27))*0x94d049bb133111ebull;
    return id^(id>>31);
}
bool place(std::vector<Bytes>& slots,Bytes id,Bytes hash) {
    const size_t mask=slots.size()-1;
    auto i=size_t(hash)&mask;
    while (slots[i]) {
        if (slots[i]==id) return false;
        i=(i+1)&mask;
    }
    slots[i]=id;
    return true;
}
}
bool ScanPool::Seen::insert(Bytes id,Bytes hash) {
    // This table only grows and is discarded as a whole after traversal.
    // Zero is never a traversable child inode, so no tombstones are needed.
    if (used*4>=ids.size()*3) {
        std::vector<Bytes> grown(std::max<size_t>(64,ids.size()*2));
        for (auto entry:ids) if (entry) place(grown,entry,mixed(entry));
        ids.swap(grown);
    }
    if (!place(ids,id,hash)) return false;
    ++used;
    return true;
}
bool ScanPool::mark(Bytes id) {
    // Independent directory IDs must not serialize behind the work queue.
    if (!id) return false;
    auto hash=mixed(id);
    auto& set=visited[hash>>59];
    if (!concurrent) return set.insert(id,hash);
    std::lock_guard<std::mutex> lock(set.guard);
    return set.insert(id,hash);
}
void ScanPool::report(Folder* dir,View name,int error) {
    if (progress.errors.fetch_add(1,std::memory_order_relaxed)>=16) return;
    auto path=tree.full(dir);
    if (!name.empty()) path=join(path,name);
    std::lock_guard<std::mutex> lock(guard);
    tree.problems.push_back({std::move(path),error});
}
void ScanPool::runOne(Folder* d,unsigned index,Scratch& scratch) {
    check(progress.stopped);
    auto& relative=scratch.path;
    d->relative(relative);
    progress.update(relative.empty()?View(tree.path):View(relative));
    auto& shard=*tree.shards[index];
    const auto links=shard.links.size();
    Visitor sink(*this,shard,d);
    int err=reader.read(*d,relative,sink,scratch);
    if (err) {
        d->error=err;
        report(d,{},err);
        if (d==tree.root && d->children.empty())
            throw std::runtime_error(err==EACCES || err==EPERM ?
                "Нет доступа к папке. Проверьте разрешения в настройках macOS." :
                "Не удалось прочитать папку. Проверьте, что диск подключён.");
    }
    sink.flush();
    if (sink.children.empty() && links==shard.links.size() && d->children.size()<4096)
        d->prepareLeaf(progress.stopped);
    progress.folders.fetch_add(1,std::memory_order_relaxed);
    if (!sink.children.empty()) {
        // Queue only complete directory batches. No worker holds the scheduler
        // lock while touching the filesystem or parsing a page.
        bool wake;
        {
            std::lock_guard<std::mutex> lock(guard);
            jobs.insert(jobs.end(),sink.children.begin(),sink.children.end());
            wake=waiting!=0;
        }
        if (wake) ready.notify_all();
    }
}

void ScanPool::worker(unsigned index) {
    try {
        reader.prepareThread();
        Scratch scratch;
        std::array<Folder*,8> batch;
        for (;;) {
            size_t count;
            {
                std::unique_lock<std::mutex> lock(guard);
                if (jobs.empty() && active) {
                    ++waiting;
                    ready.wait(lock,[&]{return progress.stopped.load() || !jobs.empty() || !active;});
                    --waiting;
                }
                if (progress.stopped.load() || jobs.empty()) return;
                // Take a small batch only when enough work remains for all
                // other workers. Short queues stay responsive to imbalance.
                count=std::clamp<size_t>(jobs.size()/(tree.shards.size()*4),1,batch.size());
                for (size_t i=0;i<count;++i) {
                    batch[i]=jobs.front();
                    jobs.pop_front();
                }
                ++active;
            }
            for (size_t i=0;i<count;++i) runOne(batch[i],index,scratch);
            bool wake;
            {
                std::lock_guard<std::mutex> lock(guard);
                --active;
                wake=!active && waiting;
            }
            if (wake) ready.notify_all();
        }
    } catch (...) {
        {
            std::lock_guard<std::mutex> lock(guard);
            if (!failure) failure=std::current_exception();
            progress.stopped.store(true);
        }
        ready.notify_all();
    }
}

void ScanPool::run() {
    check(progress.stopped);
    mark(tree.root->id);
    reader.prepareThread();
    {
        // Flat or single-branch trees don't need any auxiliary threads.
        Scratch scratch;
        jobs.push_back(tree.root);
        while (jobs.size()==1) {
            Folder* dir=jobs.front();
            jobs.pop_front();
            runOne(dir,0,scratch);
        }
    }
    if (!jobs.empty()) {
        std::vector<std::thread> group;
        group.reserve(tree.shards.size()-1);
        concurrent=tree.shards.size()>1;
        for (unsigned i=1;i<tree.shards.size();++i) {
            try { group.emplace_back(&ScanPool::worker,this,i); }
            catch (...) { break; } // continue with the available workers
        }
        worker(0);
        for (auto& t:group) t.join();
        if (failure) std::rethrow_exception(failure);
    }
    check(progress.stopped);
    for (auto& set:visited) std::vector<Bytes>().swap(set.ids);
    progress.computing.store(true);
    tree.finish(progress.stopped);
    tree.skipped=progress.skipped.load();
    tree.errors=progress.errors.load();
    tree.bulkPages=progress.bulkPages.load();
    tree.fallbacks=progress.fallbacks.load();
    tree.seconds=progress.seconds();
}
} // namespace orbit
