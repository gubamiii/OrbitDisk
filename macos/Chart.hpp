#pragma once
#include "Engine.hpp"
#include <cmath>
#include <unordered_map>

namespace orbit {
constexpr double tau=6.283185307179586;
using Color=uint32_t;
constexpr Color dark=0x191a18,ink=0xf4eedd,soft=0xd1cec4,muted=0xa6a39a,rule=0x393a34,
                accent=0xff633f,marker=0x25251f,dim=0x858277;
constexpr Color palette[]={0xfa6846,0xe0c499,0x83aba8,0xcd8e99,0xdda448,0xa9b581,
                           0xb69bc3,0xa97c63,0x82a1bd,0xcf755d,0xb6b19d,0x86a08a};
inline Color mix(Color a,Color b,double t) {
    auto channel=[&](unsigned shift) {
        double x=(a>>shift)&255,y=(b>>shift)&255;
        return uint32_t(x+(y-x)*t)<<shift;
    };
    return channel(16)|channel(8)|channel(0);
}
struct Point { double x=0,y=0; };
struct Rect {
    double x=0,y=0,w=0,h=0;
    bool contains(Point p) const { return p.x>=x && p.x<x+w && p.y>=y && p.y<y+h; }
    Point center() const { return {x+w/2,y+h/2}; }
};
inline Point polar(Point center,double radius,double angle) {
    return {center.x+radius*std::sin(angle),center.y-radius*std::cos(angle)};
}
struct Sector {
    Entry* entry;
    Folder* owner;
    size_t index;
    unsigned level;
    double start,span;
    Bytes bytes;
    Color color;
    bool grouped() const { return !entry; }
    Text label() const { return entry?visible(entry->name()):"Мелкие объекты"; }
};
struct Chart {
    Folder* root=nullptr;
    bool disk=true;
    unsigned depth=0;
    std::array<std::vector<Sector>,5> rings;
    std::unordered_map<const Entry*,size_t> branches;
    static constexpr double minimum=.016;
    Chart()=default;
    Chart(Folder* folder,bool onDisk):root(folder),disk(onDisk) {
        build(root,0,tau,0,0);
    }
    const Sector* hit(double angle,unsigned level) const {
        if (level>=depth || angle<0 || angle>=tau) return nullptr;
        const auto& ring=rings[level];
        auto it=std::upper_bound(ring.begin(),ring.end(),angle,[](double a,const Sector& b){
            return a<b.start;
        });
        if (it==ring.begin()) return nullptr;
        --it;
        return angle<it->start+it->span?&*it:nullptr;
    }
    const Sector* branch(const Entry* e) const {
        if (!e || !root || e==root || rings[0].empty()) return nullptr;
        while (e->parent && e->parent!=root) e=e->parent;
        if (e->parent!=root || !e->size(disk)) return nullptr;
        auto found=branches.find(e);
        if (found!=branches.end()) return &rings[0][found->second];
        auto& last=rings[0].back();
        return last.grouped()?&last:nullptr;
    }
    double centerRadius(double radius) const {
        return radius*(depth<=1?.555:depth==2?.445:.354);
    }
private:
    void build(Folder* dir,double start,double span,unsigned level,Color base) {
        if (level>=rings.size() || span<minimum || !dir->size(disk)) return;
        const auto& v=dir->order(disk);
        auto& ring=rings[level];
        depth=std::max(depth,level+1);
        auto total=dir->size(disk);
        Bytes used=0;
        for (size_t i=0;i<v.size();++i) {
            auto e=v[i];
            auto bytes=e->size(disk);
            if (!bytes) break;
            bool group=span*double(bytes)/double(total)<minimum && i+1<v.size();
            if (group) bytes=total-used;
            double pos=start+span*double(used)/double(total);
            double end=start+span*double(used+bytes)/double(total);
            used+=bytes;
            if (end<=pos) continue;
            Color color=palette[i%12];
            if (level) {
                color=mix(base,i%3==1?dark:ink,std::min(.42,level*.057+double(i%3)*.063));
                if (!e->directory) color=mix(color,ink,.115);
            } else if (!e->directory) color=mix(color,0xb6b19d,.28);
            if (group) color=mix(level?base:(i==0?accent:muted),dark,.44);
            if (!level && !group) branches[e]=ring.size();
            ring.push_back({group?nullptr:e,dir,i,level,pos,end-pos,bytes,color});
            if (group) break;
            if (auto child=e->folder()) build(child,pos,end-pos,level+1,level?base:color);
        }
    }
};
} // namespace orbit
