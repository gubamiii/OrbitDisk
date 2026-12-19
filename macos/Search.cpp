#include "Engine.hpp"
#include <exception>
#include <thread>

namespace orbit {
namespace {
struct Top {
    Bigger before;
    Result result;
    explicit Top(bool disk):before{disk} { result.items.reserve(limit); }
    bool full() const { return result.items.size()==limit; }
    Bytes minimum() const { return result.items.front()->size(before.disk); }
    void push(Entry* e) {
        auto& v=result.items;
        if (full()) {
            if (!before(e,v.front())) return;
            std::pop_heap(v.begin(),v.end(),before);
            v.back()=e;
        } else v.push_back(e);
        std::push_heap(v.begin(),v.end(),before);
    }
    Result take() {
        auto& v=result.items;
        std::sort_heap(v.begin(),v.end(),before);
        return std::move(result);
    }
};
Result largest(const Folder* folder,bool disk,const Stop& stop) {
    Top top(disk);
    top.result.matches=folder->files-folder->repeated;
    if (!folder->folders) {
        // Already sorted for the active metric. In a flat folder even a
        // million equal-size files only require the first 500 unique ones.
        size_t count=0;
        for (auto e:folder->order(disk)) {
            if (!(++count & 1023)) check(stop);
            if (e->duplicate) continue;
            top.result.items.push_back(e);
            if (top.full()) break;
        }
        return std::move(top.result);
    }
    std::vector<const Folder*> todo{folder};
    while (!todo.empty()) {
        check(stop);
        auto dir=todo.back();
        todo.pop_back();
        if (top.full() && dir->size(disk)<top.minimum()) continue;
        auto at=todo.size();
        size_t count=0;
        for (auto e:dir->order(disk)) {
            if (!(++count & 1023)) check(stop);
            // The folder total is an upper bound for every descendant.
            // Keep ties eligible so names on the boundary are sorted too.
            if (top.full() && e->size(disk)<top.minimum()) break;
            if (auto child=e->folder()) todo.push_back(child);
            else if (!e->duplicate) top.push(e);
        }
        // Visit the heaviest newly discovered branch first.
        std::reverse(todo.begin()+at,todo.end());
    }
    return top.take();
}

// ASCII and the Russian alphabet have a fast, length-preserving path.
// Other scripts and decomposed filenames use native Unicode comparison.
bool fold(View s,Text& out) {
    out.resize(s.size());
    for (size_t i=0;i<s.size();++i) {
        auto c=static_cast<unsigned char>(s[i]);
        if (c<128) { out[i]=char(c>='A' && c<='Z'?c+32:c); continue; }
        if (i+1>=s.size()) return false;
        auto tail=static_cast<unsigned char>(s[i+1]);
        if (c==0xd0 && tail==0x81) { c=0xd1; tail=0x91; }
        else if (c==0xd0 && tail>=0x90 && tail<=0xaf) {
            if (tail>=0xa0) { c=0xd1; tail-=32; }
            else tail+=32;
        } else if (c==0xe2 && i+2<s.size() &&
                   ((tail==0x84 && uint8_t(s[i+2])==0x96) || tail==0x80 || tail==0x81)) {
            out[i]=s[i]; out[i+1]=s[i+1]; out[i+2]=s[i+2]; i+=2;
            continue;
        } else if (!(c==0xd0 && tail>=0xb0 && tail<=0xbf) &&
                   !(c==0xd1 && ((tail>=0x80 && tail<=0x8f) || tail==0x91))) return false;
        out[i]=char(c);
        out[++i]=char(tail);
    }
    return true;
}
class Matcher {
    View query,literal;
    Text key,buffer;
    bool simple,tryFolded,cyrillic;
public:
    explicit Matcher(View q):query(q),simple(fold(q,key)),tryFolded(simple && key!=query),
        cyrillic(simple && !q.empty() && (uint8_t(q.front())==0xd0 || uint8_t(q.front())==0xd1)) {
        // Numeric portions in revision numbers are selective and cheap.
        size_t start=0;
        for (size_t i=0;i<q.size();++i) {
            if (q[i]<'0' || q[i]>'9') start=i+1;
            else if (i+1-start>literal.size()) literal=q.substr(start,i+1-start);
        }
        buffer.reserve(256);
    }
    bool matches(View name) {
        if (literal.size()==query.size()) return name.find(query)!=View::npos;
        if (!literal.empty() && name.find(literal)==View::npos) return false;
        // For Cyrillic prefixes, fold just the potential match before
        // scanning a long filename. A partial UTF-8 sequence simply falls
        // through to the regular search and Foundation normalization.
        if (cyrillic && name.size()>=key.size() && uint8_t(name.front())>=0xd0 &&
            fold(name.substr(0,key.size()),buffer) && buffer==key) return true;
        if (tryFolded && name.find(key)!=View::npos) return true;
        if (name.find(query)!=View::npos) return true;
        if (!simple || !fold(name,buffer)) return unicodeMatch(name,query);
        return buffer.find(key)!=Text::npos;
    }
};
} // namespace

Result Tree::find(const Folder* scope,bool disk,View query,const Stop& stop,unsigned workers) const {
    check(stop);
    if (query.empty()) return largest(scope,disk,stop);
    unsigned n=scope->files+scope->folders>=75000 ? std::clamp(workers,1u,4u) : 1;
    std::array<Result,4> partial;
    std::array<std::exception_ptr,4> errors{};
    auto collect=[&](unsigned index) {
        try {
            Matcher match(query);
            Top top(disk);
            size_t visited=0;
            for (size_t d=scope->first;d<scope->end;++d) {
                if (!(d & 1023)) check(stop);
                const auto& v=dirs[d]->children;
                size_t start=0,end=v.size();
                if (n>1 && end>=8192) {
                    start=end*index/n;
                    end=end*(index+1)/n;
                } else if (n>1 && (d-scope->first)%n!=index) continue;
                for (size_t i=start;i<end;++i) {
                    if (!(++visited & 1023)) check(stop);
                    auto e=v[i];
                    if (!match.matches(e->name())) continue;
                    ++top.result.matches;
                    top.push(e);
                }
            }
            partial[index]=top.take();
        } catch (...) { errors[index]=std::current_exception(); }
    };
    std::array<std::thread,3> pool;
    for (unsigned i=1;i<n;++i) {
        try { pool[i-1]=std::thread(collect,i); }
        catch (...) { collect(i); }
    }
    collect(0);
    for (auto& worker:pool) if (worker.joinable()) worker.join();
    for (auto& error:errors) if (error) std::rethrow_exception(error);
    check(stop);
    if (n==1) return std::move(partial[0]);
    Top merged(disk);
    for (auto& part:partial) {
        merged.result.matches+=part.matches;
        for (auto e:part.items) merged.push(e);
    }
    return merged.take();
}
} // namespace orbit
