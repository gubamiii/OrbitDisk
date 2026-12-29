#include "../../shared/Scan.hpp"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <thread>

using namespace orbit;
#ifndef __APPLE__
namespace orbit {
bool unicodeMatch(View name,View query) {
    // Decomposition example, other integration tests use Apple Foundation.
    return (query=="ёлка" && name=="ёлка") || name.find(query)!=View::npos;
}
}
#endif

namespace {
template<class T> void put(std::vector<unsigned char>& page,T value) {
    auto p=reinterpret_cast<unsigned char*>(&value);
    page.insert(page.end(),p,p+sizeof(value));
}
void add(std::vector<unsigned char>& page,View name,uint32_t kind,uint32_t err,bool withID=true) {
    size_t start=page.size();
    put(page,uint32_t(0));
    put(page,err?bulk::returned|bulk::name|bulk::error:withID?bulk::common:bulk::common & ~bulk::fileID);
    put(page,0u);
    put(page,kind==2&&!err?bulk::mount:0u);
    put(page,kind==1&&!err?bulk::file:0u);
    put(page,0u);
    put(page,err);
    size_t ref=page.size();
    put(page,0u);
    put(page,uint32_t(name.size()+1));
    if (!err) {
        put(page,int32_t(42)); put(page,kind); put(page,uint32_t(0));
        if (withID) put(page,uint64_t(0x1020304050607080));
        if (kind==2) put(page,1u);
        if (kind==1) {
            put(page,3u); put(page,int64_t(8192)); put(page,int64_t(71000000009LL));
        }
    }
    int32_t offset=int32_t(page.size()-ref);
    std::memcpy(page.data()+ref,&offset,4);
    page.insert(page.end(),name.begin(),name.end());
    page.push_back(0);
    while (page.size()%8) page.push_back(0);
    uint32_t length=uint32_t(page.size()-start);
    std::memcpy(page.data()+start,&length,4);
}
void pages() {
    std::vector<unsigned char> data;
    add(data,"Ёж 🙂.dat",1,0); add(data,"Disk",2,0); add(data,"locked",0,13); add(data,"fallback",1,0,false);
    std::vector<bulk::Record> r;
    assert(bulk::decode(data.data(),data.size(),4,r));
    assert(r.size()==4 && r[0].complete && r[0].label=="Ёж 🙂.dat" && r[0].nlink==3 &&
        r[0].id==0x1020304050607080 && r[0].length==71000000009LL && r[0].allocation==8192);
    assert(r[1].kind==2 && r[1].mountStatus==1 && r[1].complete);
    assert(r[2].err==13 && r[2].label=="locked");
    assert(!r[3].complete);
    for (size_t i=0;i<data.size();++i) assert(!bulk::decode(data.data(),i,4,r));
    for (View name:{"","/root","..",".","a/b"}) {
        std::vector<unsigned char> p;
        add(p,name,1,0);
        assert(!bulk::decode(p.data(),p.size(),1,r));
    }
    std::mt19937 rnd(11);
    for (int i=0;i<50000;++i) {
        auto copy=data;
        for (int j=0;j<i%7+1;++j) copy[rnd()%copy.size()]=uint8_t(rnd());
        if (bulk::decode(copy.data(),copy.size(),4,r)) {
            for (auto& v:r) {
                if (v.label.empty()) { assert(v.err); continue; }
                assert(component(v.label) && v.label.data()[v.label.size()]==0 &&
                    reinterpret_cast<const unsigned char*>(v.label.data())>=copy.data() &&
                    reinterpret_cast<const unsigned char*>(v.label.data()+v.label.size())<copy.data()+copy.size());
            }
        }
    }
    puts("OK   bulk records, missing attributes, all truncations and 50000 mutations");
}

struct Fixture final : Reader {
    bool rootFail=false,deep=false;
    mutable std::atomic<int> visits{0};
    int read(const Folder& d,const Text& path,Visitor& sink,Scratch&) const override {
        ++visits;
        if (deep) {
            if (d.id<3000) sink.directory("x",d.id+1);
            else { assert(path.size()==5997); sink.file("end",4,12,4096,false); }
            return 0;
        }
        if (!d.parent) {
            if (rootFail) return EACCES;
            assert(path.empty());
            sink.directory("β",12); sink.directory("A",13);
            sink.directory("locked",14); sink.directory("partial",15);
            sink.directory("cycle",d.id); sink.directory("../bad",7);
            sink.skip(); // symlink
            sink.file("plain",900,4096,4096,false);
            return 0;
        }
        if (path=="locked") return EPERM;
        if (path=="partial") { sink.file("small",777,2,512,false); return EIO; }
        if (path=="β" || path=="A") {
            sink.file("link",10,72,512,true);
            sink.file("blank",d.id+100,0,0,false);
            if (path=="A") sink.directory("nested",19);
            return 0;
        }
        if (path=="A/nested") {
            sink.file("sparse.zip",99,405000000001LL,1024,false);
            sink.file("ёлка",212,22,512,false);
            return 0;
        }
        assert(false);
        return EINVAL;
    }
};
struct SharedDirectories final : Reader {
    int read(const Folder& d,const Text&,Visitor& sink,Scratch&) const override {
        if (!d.parent) {
            for (int i=0;i<64;i++) sink.directory(std::to_string(i),i+2);
        } else if (d.parent->id==1) {
            for (Bytes i=0;i<257;++i) {
                Bytes key=(i+1)<<48 | (d.id<<32) | 33;
                sink.directory(std::to_string(i),key);
                sink.directory("duplicate",key);
            }
            sink.directory("parent",1);
            sink.directory("zero",0);
            sink.directory("overlap",UINT64_MAX);
        } else sink.file("file",104,1,1,false);
        return 0;
    }
};
void recycledIds() {
    SharedDirectories reader;
    for (unsigned workers:{1u,2u,4u,8u}) {
        Tree t("/test","test",1,workers);
        Progress p;
        ScanPool(t,p,reader).run();
        assert(t.root->folders==64+64*257+1 && t.root->files==64*257+1);
        assert(t.skipped==64*(257+2)+63 && !t.errors && p.folders==t.root->folders+1);
    }
    puts("OK   concurrent directory ID table, growth, cycles, concurrent aliases and 64-bit IDs");
}
void traversal() {
    Fixture source;
    for (int i=0;i<28;i++) {
        Tree tree("/tmp/fixture","fixture",1,1+i%8);
        Progress p;
        ScanPool(tree,p,source).run();
        auto root=tree.root;
        assert(root->files==8 && root->folders==5 && root->repeated==1 && p.files==8);
        assert(root->logical==405000004193LL && root->allocated==6656);
        assert(tree.errors==2 && tree.problems.size()==2 && tree.skipped==3);
        assert(tree.locate("A/nested")->logical==405000000023LL);
        assert(tree.locate("A/nested")->prepared && !tree.locate("β")->prepared);
        assert(tree.locate("A/gone")->name()=="A");
        assert(tree.locate("β")->repeated==1 && tree.locate("A")->repeated==0);
        assert(tree.full(tree.locate("A/nested"))=="/tmp/fixture/A/nested");
        assert(tree.find(root,false,"",p.stopped).matches==7);
        assert(tree.find(root,false,"ёлка",p.stopped).matches==1);
        assert(tree.find(tree.locate("β"),true,"sparse",p.stopped).matches==0);
        assert(tree.find(root,true,"sparse",p.stopped).matches==1);
        assert(tree.find(tree.locate("A"),false,"",p.stopped).items.front()->name()=="sparse.zip");
        assert(tree.find(root,true,"",p.stopped).items.front()->name()=="plain");
    }
    {
        Progress p;
        Tree t("/","root",1);
        p.stopped=true;
        try { ScanPool(t,p,source).run(); assert(false); } catch (Cancelled&) {}
        try { t.find(t.root,true,"",p.stopped); assert(false); } catch (Cancelled&) {}
    }
    {
        Progress p;
        Tree t("/","root",1);
        try { ScanPool(t,p,source,32).run(); assert(false); } catch (const std::runtime_error&) {}
    }
    {
        Progress p;
        Tree t("/","root",1);
        source.deep=true;
        ScanPool(t,p,source).run();
        assert(t.root->folders==2999 && t.root->files==1 && t.dirs.size()==3000);
        assert(t.full(t.find(t.root,true,"end",p.stopped).items.at(0)).size()==6002);
    }
    {
        source.deep=false;
        source.rootFail=true;
        Progress p;
        Tree t("/","root",1);
        try { ScanPool(t,p,source).run(); assert(false); } catch (const std::runtime_error&) {}
    }
    puts("OK   1-8 workers, unreadable/partial directories, cycles, hard links, Unicode, sparse files, 3000 levels");
}

struct Generated final : Reader {
    int dirs=2500,files=100;
    bool flat=false;
    int read(const Folder& d,const Text&,Visitor& sink,Scratch&) const override {
        if (!d.parent && !flat) {
            for (int i=0;i<dirs;++i) sink.directory("Folder "+std::to_string(i),i+2);
        } else {
            for (int i=0;i<(flat?dirs*files:files);++i) {
                Bytes id=(d.id-1)*files+i+20000;
                Bytes n=((id*2654435761ULL)^1777777)%10000001;
                Bytes a=(id%13==0)?0:((n+4095)&~4095ULL);
                sink.file("Объект №"+std::to_string(id)+".bin",id,n,a,false);
            }
        }
        return 0;
    }
};
double ms(Clock::time_point start) { return std::chrono::duration<double,std::milli>(Clock::now()-start).count(); }
void ordering() {
    std::mt19937_64 random(141);
    Stop running{false};
    for (unsigned count:{0u,1u,2u,499u,500u,501u,4095u,4096u,4097u,32769u}) {
        for (unsigned pattern=0;pattern<7;++pattern) {
            Tree t("/test","test",1,4);
            auto& shard=*t.shards[0];
            std::vector<Entry*> entries;
            Bytes logical=0,allocated=0,links=0;
            for (unsigned i=0;i<count;++i) {
                Bytes x=random()%1000000,y=random()%1000000,id=i+20;
                bool linked=false;
                switch (pattern) {
                    case 0: x=(i==0?UINT64_MAX/2:0); y=(i==1?UINT64_MAX:0); break;
                    case 1: x=y=4096; break;
                    case 2: x=(Bytes(i)<<32)+i; y=(count-i)*4096ull; break;
                    case 3: x=y=(count-i)*4096ull; break;
                    case 4: x=i%7; y=i%3; break;
                    case 5: linked=(i%3!=2); id=20+i/3*3+(linked?0:2); x=y=1; break;
                    default: break;
                }
                auto name="объект-"+std::to_string(i+9000);
                entries.push_back(shard.file(t.root,name,x,y,id,linked));
                if (linked && i%3==1) ++links;
                else { logical=sum(logical,x); allocated=sum(allocated,y); }
            }
            t.finish(running);
            assert(t.root->logical==logical && t.root->allocated==allocated && t.root->repeated==links);
            for (bool disk:{false,true}) {
                auto expected=entries;
                std::sort(expected.begin(),expected.end(),Bigger{disk});
                assert(expected==t.root->order(disk));
                expected.erase(std::remove_if(expected.begin(),expected.end(),[](auto p){return p->duplicate;}),expected.end());
                auto top=t.find(t.root,disk,"",running);
                assert(top.matches==expected.size());
                if (expected.size()>limit) expected.resize(limit);
                assert(expected==top.items);
            }
        }
    }
    puts("OK   70 sort cases, 64-bit sizes, ties, logical and allocated order, links and flat top 500");
}
void stress() {
    Generated source;
    // Both sides of the leaf sort threshold must produce the same totals
    // and both display orders without a second pass over prepared files.
    for (int count:{4095,4096}) {
        Generated leaf;
        leaf.flat=true;
        leaf.dirs=1;
        leaf.files=count;
        Tree t("/test","test",1,1);
        Progress p;
        ScanPool(t,p,leaf).run();
        auto d=t.root;
        assert(d->prepared==(count<4096) && d->files==Bytes(count));
        for (bool disk:{false,true}) {
            const auto& order=d->order(disk);
            assert(order.size()==size_t(count));
            assert(std::is_sorted(order.begin(),order.end(),Bigger{disk}));
            Bytes total=0;
            for (auto e:order) total=sum(total,e->size(disk));
            assert(d->size(disk)==total);
        }
    }
    for (bool flat:{false,true}) {
        Tree t("/test","test",1,6);
        Progress p;
        source.flat=flat;
        ScanPool(t,p,source).run();
        assert(t.root->files==250000 && t.root->folders==(flat?0:2500));
        std::printf("250k %s generation, totals, both sorts %.2f ms\n",flat?"flat":"tree",1000*t.seconds);
        for (bool disk:{true,false}) for (View q:{"","№103",".BIN","обЪеКт","710","Folder","absent"}) {
            std::vector<Entry*> exact;
            for (auto d:t.dirs) for (auto e:d->children) {
                if (q.empty()? !e->directory : q==".BIN" || q=="обЪеКт" ? !e->directory :
                    e->name().find(q)!=View::npos) exact.push_back(e);
            }
            std::sort(exact.begin(),exact.end(),Bigger{disk});
            auto start=Clock::now();
            auto r=t.find(t.root,disk,q,p.stopped);
            auto elapsed=ms(start);
            assert(r.matches==exact.size() && r.items.size()==std::min(limit,exact.size()));
            assert(std::equal(r.items.begin(),r.items.end(),exact.begin()));
            if (!flat && disk) std::printf("  '%s' -> %llu   %.3f ms\n",Text(q).c_str(),(unsigned long long)r.matches,elapsed);
        }
    }
    source.flat=false;
    source.files=900;
    Progress p;
    Tree t("/test","test",1,6);
    bool interrupted=false;
    std::thread run([&]{
        try { ScanPool(t,p,source).run(); }
        catch (Cancelled&) { interrupted=true; }
    });
    while (!p.files && !p.computing) std::this_thread::yield();
    auto start=Clock::now();
    p.stopped.store(true);
    run.join();
    assert(interrupted);
    std::printf("OK   in-flight cancellation %.3f ms, exact top 500 and match counts\n",ms(start));
}
}
int main() {
    assert(!absoluteLocalForm("..") && !absoluteLocalForm("/folder/../etc") &&
        !absoluteLocalForm("//host/share") && !absoluteLocalForm("/user//name") &&
        !absoluteLocalForm(View("/folder\0bad",11)) && absoluteLocalForm("/usr/local") && absoluteLocalForm("/"));
    assert(visible("Книга 📁")=="Книга 📁" && visible("\nA\u202eB")=="�A�B" && visible("\xff")=="�");
    assert(sizeText(1371951271)=="1,28 ГБ" && sizeText(1371955200)=="1,28 ГБ");
    assert(sizeText(0)=="0 МБ" && sizeText(1)=="<0,01 МБ" && sizeText(10485)=="<0,01 МБ");
    assert(sizeText(10486)=="0,01 МБ" && sizeText(1572864)=="1,5 МБ");
    assert(sizeText(512ull<<20)=="512 МБ" && sizeText(1ull<<30)=="1 ГБ");
    assert(sizeText(1ull<<40)=="1 024 ГБ" && sizeText(UINT64_MAX)=="17 179 869 184 ГБ");
    assert(percent(1,10000)=="<0,1%" && duration(125)=="2:05 мин");
    try { sum(UINT64_MAX,1); assert(false); } catch (const std::overflow_error&) {}
    pages();
    traversal();
    recycledIds();
    ordering();
    stress();
    puts("PASS engine");
}
