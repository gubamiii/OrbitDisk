#include "Interface.hpp"

namespace orbit {
namespace {
Color shade(Color a,Color b,Color c,double t) {
    return t<.56?mix(a,b,t/.56):mix(b,c,(t-.56)/.44);
}
void engraving(Paint& p,Point center,double radius,bool lit) {
    // The two engravings share their angular samples. Compute each harmonic
    // once, then apply the phase offset of a contour by angle addition.
    struct Wave { double x,y,c2,s2,c3,s3,c5,s5; };
    static const auto waves=[] {
        std::array<Wave,240> samples;
        for (size_t i=0;i<samples.size();++i) {
            double a=tau*i/samples.size();
            samples[i]={std::sin(a),-std::cos(a),std::cos(2*a),std::sin(2*a),
                        std::cos(3*a),std::sin(3*a),std::cos(5*a),std::sin(5*a)};
        }
        return samples;
    }();
    int count=std::clamp(int(radius*.206),38,85);
    double width=std::clamp(radius/268.,.77,1.3);
    std::array<Point,241> points;
    for (int k=0;k<count;++k) {
        double u=double(k)/(count-1), w=std::sin(u*tau/2);
        const double a=3.8*u-.75,b=.28-u*2.7,c=1.6*u+.15,d=u*2-1.6;
        const double c2=.04*w*std::sin(b),s2=.04*w*std::cos(b);
        const double c3=.095*w*std::cos(a)+.017*std::sin(d),s3=.017*std::cos(d)-.095*w*std::sin(a);
        const double c5=.017*w*std::sin(c),s5=.017*w*std::cos(c);
        for (size_t i=0;i<waves.size();++i) {
            const auto& v=waves[i];
            double distance=radius*(.493+.392*u+v.c2*c2+v.s2*s2+v.c3*c3+v.s3*s3+v.c5*c5+v.s5*s5);
            points[i]={center.x+distance*v.x,center.y+distance*v.y};
        }
        points[240]=points[0];
        if (lit) p.contour(points.data(),points.size(),
            shade(0xfe9553,0xff7547,0xbd351f,u),shade(0xbd351f,0xfc5731,0xffbe8c,u),
            shade(0xffbe8c,0xfe9553,0xfc5731,u),width);
        else p.path(points.data(),points.size(),mix(0x464841,0x66665e,.5+.48*std::sin(8*u)),width*.9);
    }
}
Text code(size_t n) { return (n<9?"0":"")+std::to_string(n+1); }
Rect bounds(Point c,double r) { return {c.x-r,c.y-r,2*r,2*r}; }
void ticks(Paint& p,Point center,double r,bool map) {
    for (int i=0;i<200;++i) {
        double a=tau*i/200.;
        double length=i%10==0?(map?7:9):map?3:(i%2==0?5:2.7);
        p.line(polar(center,r,a),polar(center,r+length,a),
               i%10==0?(map?0x807d70:muted):(map?0x484940:0x5b5b4f),i%10==0?1:.85);
    }
}
double unit(double t) { return std::clamp(t,0.,1.); }
double smooth(double t) { t=unit(t); return t*t*(3-2*t); }

void dialFrame(Paint& p,Point center,double r,Rect box) {
    if (p.beginLayer(2,1,box)) {
        ticks(p,center,r-10,false);
        p.circle(center,r-17,0x40413b,.8);
        p.circle(center,r*.454,0x40413b,.8);
        p.endLayer();
    }
}

void lines(Paint& p,Point center,double r,Rect box,bool lit,bool present=true) {
    if (p.beginLayer(lit?1:0,1,box,present)) { engraving(p,center,r,lit); p.endLayer(); }
}

void uncover(Paint& p,Point center,double r,double inner,double outer) {
    p.save();
    p.clipWedge(center,std::min(r*.92,r-18.5),0,tau);
    p.alpha(1);
    p.reveal(center,r*inner,r*outer,1);
    p.restore();
}

// Only the home screen shows occupied space with an arc and a pointer.
void homeDial(Paint& p,Point center,double r,double value,double progress) {
    const double span=value*tau;
    const Rect box=bounds(center,r+2);
    p.save();
    p.alpha(smooth(progress*4));
    dialFrame(p,center,r,box);
    lines(p,center,r,box,false);
    if (span>0) {
        p.save();
        if (span<tau) p.clipWedge(center,r,0,span);
        lines(p,center,r,box,true);
        p.restore();
    }
    if (progress<1) {
        const double edge=.418+.564*(.42*progress+.58*smooth(progress));
        uncover(p,center,r,edge-.056,edge+.056);
    }
    if (span>0) {
        p.arc(center,r-17,0,span,accent,2.4);
        p.line(polar(center,r*.464,span),polar(center,r-16,span),0xe2d9be);
        auto dot=polar(center,r-17,span);
        p.circle(dot,6.1,dark); p.circle(dot,4.6,ink);
    }
    p.restore();
}

// Core Animation composites the cached engraving independently of text.
// The same radial profile also draws the fallback and the handoff to the map.
void scanDial(Paint& p,Point center,double r,double elapsed,bool hosted,bool reduced,double opacity) {
    const Rect box=bounds(center,r+2);
    p.save();
    p.alpha(opacity);
    dialFrame(p,center,r,box);
    if (hosted) {
        lines(p,center,r,box,true,false);
    } else {
        const auto wave=ScanWave::at(reduced?ScanWave::period*.5:elapsed);
        p.save();
        p.scaleAround(center,wave.scale);
        p.alpha(opacity*wave.light);
        lines(p,center,r,box,true);
        p.restore();
        if (!reduced) {
            double outer=wave.edge*wave.scale;
            uncover(p,center,r,ScanWave::softStart*outer,outer);
        }
    }
    p.restore();
}
}
void Interface::drawMeter(Paint& p) {
    const bool busy=page==Page::Scanning;
    const double value=meter(), r=radius;
    if (r<40) return;
    const double progress=intro && !reduceMotion?unit((now()-intro)/introDuration):1;
    if (busy) {
        scanVisible=true;
        scanDial(p,center,r,now()-scanOrigin,scanComposited,reduceMotion,1);
    } else homeDial(p,center,r,value,progress);
    p.save();
    if (!busy && progress<1) p.alpha(smooth(progress*3.5));
    double s=std::clamp(r/257.,.6,1.48);
    auto label=[&](View text,double y,double size,Color color,Face face=Face::Body) {
        p.label(text,{center.x-110*s,center.y+(y-size*.77)*s,220*s,size*1.54*s},
                size*s,color,face,Align::Center);
    };
    if (busy && scanning) {
        auto& status=scanning->progress;
        label(status.computing?"ПОДСЧЁТ":"Ф А Й Л О В",-42,12,muted);
        auto count=number(status.files.load(std::memory_order_relaxed));
        label(count,0,count.size()>15?26:count.size()>10?30:35,ink,Face::Display);
        label(sizeText(status.bytes.load(std::memory_order_relaxed)),43,15,accent);
    } else if (drives.empty()) {
        label(listing?"Диски…":"Выберите папку",0,20,soft,Face::Display);
    } else {
        auto n=std::lround(100*value);
        label(std::to_string(n)+"%",-9,n==100?61:76,ink,Face::Display);
        label("З А Н Я Т О",48,12,soft);
    }
    p.restore();
}

void Interface::drawChart(Paint& p) {
    const auto& map=chart;
    double r=radius;
    if (r<40 || !map.root) return;
    double inner=map.centerRadius(r),step=(r-inner)/std::max(1u,map.depth);
    const Sector* selectedPart=selectedSector();
    auto paintPart=[&](const Sector& part) {
        double a=inner+part.level*step,b=a+step-2.3;
        double gap=part.span>=tau-.00001?0:std::min(1.86/((a+b)*.5),part.span*.36);
        if (b<=a || part.span<=gap) return;
        Color face=mix(part.color,ink,.035);
        p.wedge(center,a,b,part.start+gap/2,part.span-gap,face,part.grouped() && part.span>.04);
    };
    if (selectedPart) changed=scanFinished=0;
    const double t=changed && !reduceMotion?unit((now()-changed)/mapDuration):1;
    const double remaining=(1-t)*(1-t)*(1-t);
    if (scanFinished && t<1) {
        double elapsed=std::max(0.,scanFinished-scanOrigin);
        scanDial(p,center,r+12,elapsed,false,false,remaining);
    }
    p.save();
    const double alpha=1-(scanFinished?.88:.55)*remaining;
    if (t<1) p.scaleAround(center,1-.045*remaining);
    if (t<1) p.alpha(alpha);
    if (selectedPart) { p.save(); p.alpha(.52*alpha); }
    if (p.beginLayer(3,revision,bounds(center,r+15))) {
        ticks(p,center,r+5,true);
        for (unsigned i=0;i<std::max(1u,map.depth);++i)
            p.circle(center,inner+step*(i+1)-1.6,0x34362f,.8);
        for (const auto& ring:map.rings) for (const auto& part:ring) paintPart(part);
        p.endLayer();
    }
    if (selectedPart) {
        const auto& focus=*selectedPart;
        // Keep the cached map dimmed. Only the focused angular interval
        // and its ancestor wedges need full-opacity drawing on hover.
        p.restore();
        for (unsigned i=0;i<focus.level;++i) {
            if (auto part=map.hit(focus.start+.5*focus.span,i)) paintPart(*part);
        }
        paintPart(focus);
        for (unsigned i=focus.level+1;i<map.depth;++i) {
            const auto& ring=map.rings[i];
            auto it=std::lower_bound(ring.begin(),ring.end(),focus.start-1e-8,
                [](const Sector& s,double angle){return s.start<angle;});
            for (;it!=ring.end() && it->start+it->span<=focus.start+focus.span+1e-8;++it)
                paintPart(*it);
        }
        double a=inner+focus.level*step,b=a+step-2.3;
        p.arc(center,a,focus.start,focus.span,ink,1.1);
        p.arc(center,b,focus.start,focus.span,ink,1.1);
        if (focus.span<tau-.001) for (double angle:{focus.start,focus.start+focus.span})
            p.line(polar(center,a,angle),polar(center,b,angle),ink,1.1);
    }
    for (auto& part:map.rings[0]) {
        double distance=inner+step*.5-1;
        if (part.grouped() || part.span*distance<35 || step<19) continue;
        auto at=polar(center,distance,part.start+part.span*.5);
        p.label(code(part.index),{at.x-16,at.y-10,32,20},std::clamp(step*.345,10.,13.),marker,
                Face::Body,Align::Center);
    }
    p.restore();
    p.circle(center,inner-4,hover.op==Op::Up?0x33332d:dark);
    p.circle(center,inner-4,0x34362f,.8);
    double s=std::clamp(inner/92.,.62,1.28);
    auto shownBytes=selectedPart?selectedPart->bytes:current->size(disk);
    auto name=selectedPart?selectedPart->label():visible(current->name());
    auto size=sizeText(shownBytes);
    auto sub=selectedPart?percent(shownBytes,current->size(disk))+" от папки":
             Text(current->parent?"↑  Наверх":disk?"На диске":"Размер файлов");
    p.label(name,{center.x-inner*.78,center.y-44*s,inner*1.56,24*s},13*s,
            selectedPart?selectedPart->color:soft,Face::Body,Align::Center,true);
    p.label(size,{center.x-inner*.91,center.y-21*s,inner*1.82,40*s},(size.size()>10?23:27)*s,
            ink,Face::Display,Align::Center);
    p.label(sub,{center.x-inner*.83,center.y+17*s,inner*1.66,24*s},12.5*s,muted,Face::Body,Align::Center);
}
} // namespace orbit
