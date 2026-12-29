#include "Engine.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <new>
#include <thread>

namespace orbit {
bool absoluteLocalForm(View path) {
    if (path.find('\0')!=View::npos) return false;
#ifdef _WIN32
    if (path.size()<3 || !((path[0]>='A' && path[0]<='Z') || (path[0]>='a' && path[0]<='z')) ||
        path[1]!=':' || path[2]!=separator) return false;
    size_t i=3;
#else
    if (path.empty() || path.front()!='/') return false;
    size_t i=1;
#endif
    while (i<path.size()) {
        auto end=path.find(separator,i);
        if (!component(path.substr(i,end-i))) return false;
        if (end==View::npos) break;
        i=end+1;
    }
    return true;
}
Text join(View directory,View name) {
    if (name.empty()) return Text(directory);
    Text path;
    path.reserve(directory.size()+name.size()+1);
    path+=directory;
    if (path.empty() || path.back()!=separator) path+=separator;
    path+=name;
    return path;
}

// Strip controls, line separators and bidi overrides from labels. Keep the
// original bytes for file operations and explicit clipboard requests.
Text visible(View text) {
    Text out;
    out.reserve(text.size());
    auto b=[&](size_t i) { return static_cast<unsigned char>(text[i]); };
    for (size_t i=0;i<text.size();) {
        unsigned c=b(i);
        if (c<32 || c==127) { out+="�"; ++i; continue; }
        if (c<128) { out+=char(c); ++i; continue; }
        size_t n=c>=0xc2 && c<=0xdf?2:c>=0xe0 && c<=0xef?3:c>=0xf0 && c<=0xf4?4:0;
        bool valid=n && i+n<=text.size();
        for (size_t j=1;valid && j<n;++j) valid=(b(i+j)&0xc0)==0x80;
        if (!valid || (c==0xe0 && b(i+1)<0xa0) || (c==0xed && b(i+1)>0x9f) ||
            (c==0xf0 && b(i+1)<0x90) || (c==0xf4 && b(i+1)>0x8f)) {
            out+="�"; ++i; continue;
        }
        if ((c==0xc2 && b(i+1)<0xa0) || (c==0xd8 && b(i+1)==0x9c) ||
            (c==0xe2 && ((b(i+1)==0x80 && ((b(i+2)>=0xa8 && b(i+2)<=0xae) ||
                           b(i+2)==0x8e || b(i+2)==0x8f)) ||
                         (b(i+1)==0x81 && b(i+2)>=0xa6 && b(i+2)<=0xa9))))
            out+="�";
        else out.append(text.data()+i,n);
        i+=n;
    }
    return out;
}
Text number(Bytes n) {
    Text out=std::to_string(n);
    for (size_t pos=out.size();pos>3;pos-=3) out.insert(pos-3," ");
    return out;
}
static Text tenths(double n) {
    auto t=Bytes(std::llround(n*10));
    auto out=std::to_string(t/10);
    if (t%10) { out+=','; out+=char('0'+t%10); }
    return out;
}
Text sizeText(Bytes n) {
    constexpr Bytes mb=1ull<<20,gb=1ull<<30;
    if (!n) return "0 МБ";
    if (n<=mb/100) return "<0,01 МБ";
    const Bytes unit=n>=gb?gb:mb;
    const Bytes scaled=n/unit*100+(n%unit*100+unit/2)/unit;
    auto out=number(scaled/100);
    if (scaled%100) {
        out+=',';
        out+=char('0'+scaled/10%10);
        if (scaled%10) out+=char('0'+scaled%10);
    }
    out+=unit==gb?" ГБ":" МБ";
    return out;
}
Text percent(Bytes part,Bytes total) {
    if (!total) return "—";
    double f=100.*double(part)/double(total);
    return f>0 && f<.1?"<0,1%":tenths(f)+"%";
}
Text duration(double seconds) {
    if (seconds<.1) return "<0,1 с";
    if (seconds<60) return tenths(seconds)+" с";
    int sec=int(seconds)%60;
    return std::to_string(int(seconds)/60)+":"+(sec<10?"0":"")+std::to_string(sec)+" мин";
}
void Progress::update(View path) {
    auto now=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-start).count();
    auto until=nextUpdate.load(std::memory_order_relaxed);
    if (now>=until && nextUpdate.compare_exchange_strong(until,now+70,std::memory_order_relaxed)) {
        std::lock_guard<std::mutex> lock(guard);
        current=path;
    }
}
Text Progress::read() {
    std::lock_guard<std::mutex> lock(guard);
    return current;
}

bool Entry::within(const Folder* dir) const {
    for (auto e=this;e;e=e->parent) if (e==dir) return true;
    return false;
}
Text Entry::relative() const {
    Text out;
    relative(out);
    return out;
}
void Entry::relative(Text& out) const {
    if (!parent) { out.clear(); return; }
    if (!parent->parent) { out=name(); return; }
    size_t n=0;
    for (auto e=this;e->parent;e=e->parent) n+=e->length+1;
    out.resize(n-1);
    size_t pos=out.size();
    for (auto e=this;e->parent;e=e->parent) {
        pos-=e->length;
        std::memcpy(out.data()+pos,e->text,e->length);
        if (pos) out[--pos]=separator;
    }
}
unsigned char* Shard::alloc(size_t n) {
    constexpr size_t alignment=alignof(Entry);
    size_t bytes=(n+alignment-1)&~(alignment-1);
    if (bytes>left) {
        left=std::max<size_t>(128*1024,bytes);
        pages.emplace_back(new unsigned char[left]);
        cursor=pages.back().get();
        capacity+=left;
    }
    auto p=cursor;
    cursor+=bytes;
    left-=bytes;
    return p;
}
static void init(Entry& e,Folder* parent,View name,Bytes id,char* copy) {
    if (name.empty() || name.size()>UINT32_MAX) throw std::invalid_argument("Недопустимое имя.");
    std::memcpy(copy,name.data(),name.size());
    copy[name.size()]='\0';
    e.parent=parent;
    e.text=copy;
    e.length=uint32_t(name.size());
    e.id=id;
    if (parent) parent->children.push_back(&e);
}
Folder* Shard::directory(Folder* parent,View name,Bytes id) {
    Folder& d=folders.emplace_back();
    init(d,parent,name,id,reinterpret_cast<char*>(alloc(name.size()+1)));
    d.directory=true;
    return &d;
}
Entry* Shard::file(Folder* parent,View name,Bytes logical,Bytes allocated,Bytes id,bool multiple) {
    auto mem=alloc(sizeof(Entry)+name.size()+1);
    auto e=new(mem) Entry();
    init(*e,parent,name,id,reinterpret_cast<char*>(mem+sizeof(Entry)));
    e->logical=logical;
    e->allocated=allocated;
    if (multiple && id) links.push_back(e);
    return e;
}
Tree::Tree(Text base,Text label,Bytes id,unsigned workers):path(std::move(base)) {
    for (unsigned i=0;i<std::max(1u,workers);++i) shards.push_back(std::make_unique<Shard>());
    root=shards[0]->directory(nullptr,label,id);
}
Folder* Tree::locate(View relative) const {
    auto d=root;
    while (!relative.empty()) {
        auto slash=relative.find(separator);
        auto part=relative.substr(0,slash);
        auto it=std::find_if(d->children.begin(),d->children.end(),[&](Entry* e){
            return e->directory && e->name()==part;
        });
        if (it==d->children.end()) break;
        d=(*it)->folder();
        if (slash==View::npos) break;
        relative.remove_prefix(slash+1);
    }
    return d;
}

namespace {
// Large directories are sorted by the varying bytes of each 64-bit size.
// The stable passes preserve the filesystem's order for equal sizes, so a
// name comparison is only necessary inside a tie. Small directories stay
// on std::sort and do not allocate scratch storage.
struct DirectorySort {
    const Stop& stop;
    std::vector<Entry*> temp;
    size_t steps=0;
    void poll() {
        if (!(++steps & 16383)) check(stop);
    }
    void sort(std::vector<Entry*>& v,bool disk) {
        const auto n=v.size();
        auto before=[&](const Entry* a,const Entry* b) {
            poll();
            return Bigger{disk}(a,b);
        };
        if (n<4096) {
            std::sort(v.begin(),v.end(),before);
            return;
        }
        Bytes mask=0,base=v.front()->size(disk);
        for (auto e:v) { poll(); mask|=base^e->size(disk); }
        if (mask && temp.size()<n) temp.resize(n);
        auto src=v.data(),dst=temp.data();
        for (unsigned shift=0;mask;shift+=8,mask>>=8) {
            if (!(mask & 255)) continue;
            size_t offsets[256]={};
            auto bucket=[&](Entry* e) { return uint8_t(~(e->size(disk)>>shift)); };
            for (size_t i=0;i<n;++i) { poll(); ++offsets[bucket(src[i])]; }
            size_t sum=0;
            for (auto& pos:offsets) {
                auto count=pos;
                pos=sum;
                sum+=count;
            }
            for (size_t i=0;i<n;++i) {
                poll();
                auto item=src[i];
                dst[offsets[bucket(item)]++]=item;
            }
            std::swap(src,dst);
        }
        if (src!=v.data()) std::copy_n(src,n,v.data());
        auto byName=[&](const Entry* a,const Entry* b) {
            poll();
            return a->name()<b->name();
        };
        for (auto first=v.begin();first!=v.end();) {
            const auto bytes=(*first)->size(disk);
            auto end=first+1;
            while (end!=v.end() && (*end)->size(disk)==bytes) { poll(); ++end; }
            if (end-first>1) {
                auto mid=std::is_sorted_until(first,end,byName);
                if (mid!=end) {
                    if (end-first>=256 && std::is_sorted(mid,end,byName)) {
                        // Two individually ordered runs are common for a
                        // numeric suffix growing from 5 to 6 digits.
                        auto count=size_t(end-first);
                        if (temp.size()<count) temp.resize(count);
                        std::merge(first,mid,mid,end,temp.begin(),byName);
                        std::copy_n(temp.begin(),count,first);
                    } else std::sort(first,end,byName);
                }
            }
            first=end;
            poll();
        }
    }
    void run(Folder* d) {
        if (d->prepared) return;
        auto& v=d->children;
        if (v.size()<2) return;
        auto sorted=[&](bool disk) {
            return std::is_sorted(v.begin(),v.end(),[&](const Entry* a,const Entry* b) {
                poll(); return Bigger{disk}(a,b);
            });
        };
        if (!sorted(true)) sort(v,true);
        if (!sorted(false)) {
            d->alternate=v;
            sort(d->alternate,false);
        }
    }
};
}

// Finalize leaves while their entries are hot. Deduplication invalidates
// only leaves whose totals actually change.
void Folder::prepareLeaf(const Stop& stop) {
    for (auto e:children) {
        logical=sum(logical,e->logical);
        allocated=sum(allocated,e->allocated);
    }
    files=children.size();
    DirectorySort{stop,{}}.run(this);
    prepared=true;
}

void Tree::finish(const Stop& stop) {
    check(stop);
    // macOS reports link counts. Windows directory pages give us the file
    // ID without a count, so every NTFS file can be a candidate. A single
    // pointer array avoids allocating a hash node per file.
    size_t links=0,iter=0;
    for (auto& s:shards) links+=s->links.size();
    if (links) {
        std::vector<Entry*> seen(links+links/2+1);
        for (auto& s:shards) {
            for (auto e:s->links) {
                if (!(++iter & 1023)) check(stop);
                auto slot=mixed(e->id)%seen.size();
                while (seen[slot] && seen[slot]->id!=e->id)
                    if (++slot==seen.size()) slot=0;
                auto& prior=seen[slot];
                if (!prior) { prior=e; continue; }
                if (e->relative()<prior->relative()) std::swap(e,prior);
                e->duplicate=true;
                if (auto d=e->parent; d->prepared) {
                    d->prepared=false;
                    d->logical=d->allocated=d->files=0;
                    d->alternate.clear();
                }
            }
            std::vector<Entry*>().swap(s->links);
        }
    }
    // A compact preorder range per directory lets recursive queries visit
    // contiguous spans in parallel without indexing every filename twice.
    size_t pending=0;
    std::vector<Folder*> stack{root};
    while (!stack.empty()) {
        check(stop);
        Folder* d=stack.back();
        stack.pop_back();
        if (dirs.size()>=UINT32_MAX-1) throw std::length_error("Слишком много папок.");
        d->first=uint32_t(dirs.size());
        dirs.push_back(d);
        if (d->prepared) continue;
        pending+=d->children.size();
        for (auto e:d->children) {
            if (!(++iter & 2047)) check(stop);
            if (auto child=e->folder()) { stack.push_back(child); continue; }
            ++d->files;
            if (e->duplicate) { ++d->repeated; continue; }
            d->logical=sum(d->logical,e->logical);
            d->allocated=sum(d->allocated,e->allocated);
        }
    }
    // Finish all totals first. Sorting independent child vectors then
    // touches only immutable names and sizes, never another writer's vector.
    for (auto it=dirs.rbegin();it!=dirs.rend();++it) {
        check(stop);
        auto d=*it;
        d->end=uint32_t(d->first+1+d->folders);
        if (d->parent) {
            auto p=d->parent;
            p->files+=d->files;
            p->folders+=1+d->folders;
            p->repeated+=d->repeated;
            p->logical=sum(p->logical,d->logical);
            p->allocated=sum(p->allocated,d->allocated);
        }
    }
    const unsigned workers=pending>=50000 && dirs.size()>=16
        ? unsigned(std::min<size_t>({shards.size(),dirs.size()/8,6})) : 1;
    if (workers==1) {
        DirectorySort sorter{stop,{}};
        for (auto d:dirs) { check(stop); sorter.run(d); }
    } else {
        std::atomic<size_t> next{0};
        std::array<std::exception_ptr,6> errors{};
        std::array<std::thread,5> threads;
        auto sortBatch=[&](unsigned index) {
            try {
                DirectorySort sorter{stop,{}};
                for (;;) {
                    check(stop);
                    auto start=next.fetch_add(8,std::memory_order_relaxed);
                    if (start>=dirs.size()) break;
                    auto end=std::min(start+8,dirs.size());
                    for (size_t i=start;i<end;++i) sorter.run(dirs[i]);
                }
            } catch (...) {
                errors[index]=std::current_exception();
                next.store(dirs.size(),std::memory_order_relaxed);
            }
        };
        for (unsigned i=1;i<workers;++i) {
            try { threads[i-1]=std::thread(sortBatch,i); }
            catch (...) { break; }
        }
        sortBatch(0);
        for (auto& thread:threads) if (thread.joinable()) thread.join();
        for (auto& error:errors) if (error) std::rethrow_exception(error);
    }
    check(stop);
}
} // namespace orbit
