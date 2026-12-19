#include "Cocoa.hpp"

namespace orbit {
bool unicodeMatch(View name,View query) {
    @autoreleasepool {
        // Foundation compares canonically equivalent strings by default,
        // important for decomposed names on Apple filesystems.
        NSString* value=string(name);
        return [value rangeOfString:string(query) options:NSCaseInsensitiveSearch].location!=NSNotFound;
    }
}

namespace {
class Quartz final : public Paint {
    Layers& cache;
    CGContextRef ctx,canvas;
    double scale;
    bool resizing;
    Layers::Layer* pending=nullptr;
    Rect destination;
    void brush(Color c,double a=1) {
        CGContextSetRGBFillColor(ctx,red(c),green(c),blue(c),a);
    }
    void pen(Color c,double w) {
        CGContextSetRGBStrokeColor(ctx,red(c),green(c),blue(c),1);
        CGContextSetLineWidth(ctx,w);
        CGContextSetLineJoin(ctx,kCGLineJoinRound);
        CGContextSetLineCap(ctx,kCGLineCapRound);
    }
    void rounded(Rect r,double rad) {
        auto path=CGPathCreateWithRoundedRect(rect(r),rad,rad,nullptr);
        CGContextBeginPath(ctx);
        CGContextAddPath(ctx,path);
        CGPathRelease(path);
    }
    void poly(const Point* pts,size_t count) {
        CGContextBeginPath(ctx);
        std::array<CGPoint,256> buffer;
        for (size_t i=0;i<count;) {
            size_t n=std::min(count-i,buffer.size());
            for (size_t j=0;j<n;++j) buffer[j]={pts[i+j].x,pts[i+j].y};
            CGContextAddLines(ctx,buffer.data(),n);
            i+=n;
        }
    }
    void ring(Point c,double a,double b,double start,double span) {
        double s=std::fmod(start,tau)-tau/4,e=s+std::min(span,tau);
        CGContextBeginPath(ctx);
        CGContextAddArc(ctx,c.x,c.y,b,s,e,0);
        if (a>0) CGContextAddArc(ctx,c.x,c.y,a,e,s,1);
        else CGContextAddLineToPoint(ctx,c.x,c.y);
        CGContextClosePath(ctx);
    }
    void drawImage(CGImageRef image,Rect r) {
        CGContextSaveGState(ctx);
        CGContextTranslateCTM(ctx,r.x,r.y+r.h);
        CGContextScaleCTM(ctx,1,-1);
        CGContextDrawImage(ctx,NSMakeRect(0,0,r.w,r.h),image);
        CGContextRestoreGState(ctx);
    }
public:
    Quartz(Layers& layers,CGContextRef dest,double pixels,bool live)
        :cache(layers),ctx(dest),canvas(dest),scale(pixels),resizing(live) {}
    ~Quartz() override { if (ctx!=canvas) CGContextRelease(ctx); }
    void save() override { CGContextSaveGState(ctx); }
    void restore() override { CGContextRestoreGState(ctx); }
    void alpha(double a) override { CGContextSetAlpha(ctx,a); }
    void clip(Rect r) override { CGContextClipToRect(ctx,rect(r)); }
    void clipWedge(Point c,double r,double start,double span) override {
        ring(c,0,r,start,span); CGContextClip(ctx);
    }
    void rotate(Point c,double a) override {
        CGContextTranslateCTM(ctx,c.x,c.y);
        CGContextRotateCTM(ctx,a);
        CGContextTranslateCTM(ctx,-c.x,-c.y);
    }
    void fill(Rect r,Color color,double rad,double opacity) override {
        brush(color,opacity);
        if (rad<=0) CGContextFillRect(ctx,rect(r));
        else { rounded(r,rad); CGContextFillPath(ctx); }
    }
    void frame(Rect r,Color c,double rad,double w) override {
        pen(c,w);
        if (rad<=0) CGContextStrokeRect(ctx,rect(r));
        else { rounded(r,rad); CGContextStrokePath(ctx); }
    }
    void line(Point a,Point b,Color color,double w) override {
        pen(color,w);
        CGContextBeginPath(ctx);
        CGContextMoveToPoint(ctx,a.x,a.y);
        CGContextAddLineToPoint(ctx,b.x,b.y);
        CGContextStrokePath(ctx);
    }
    void arc(Point c,double r,double start,double span,Color color,double w) override {
        pen(color,w);
        double s=std::fmod(start,tau)-tau/4;
        CGContextBeginPath(ctx);
        CGContextAddArc(ctx,c.x,c.y,r,s,s+std::min(span,tau),0);
        CGContextStrokePath(ctx);
    }
    void circle(Point c,double radius,Color color,double w) override {
        auto box=NSMakeRect(c.x-radius,c.y-radius,radius*2,radius*2);
        if (w>0) { pen(color,w); CGContextStrokeEllipseInRect(ctx,box); }
        else { brush(color); CGContextFillEllipseInRect(ctx,box); }
    }
    void wedge(Point c,double a,double b,double start,double span,Color color,bool hatch) override {
        brush(color);
        ring(c,a,b,start,span);
        CGContextFillPath(ctx);
        if (hatch) {
            save();
            ring(c,a,b,start,span);
            CGContextClip(ctx);
            pen(mix(color,ink,.31),.9);
            CGContextBeginPath(ctx);
            for (double i=-b*2;i<=b*2;i+=6) {
                CGContextMoveToPoint(ctx,c.x+i-b,c.y+b);
                CGContextAddLineToPoint(ctx,c.x+i+b,c.y-b);
            }
            CGContextStrokePath(ctx);
            restore();
        }
    }
    void path(const Point* pts,size_t count,Color color,double w,bool solid) override {
        poly(pts,count);
        if (solid) { brush(color); CGContextClosePath(ctx); CGContextFillPath(ctx); }
        else { pen(color,w); CGContextStrokePath(ctx); }
    }
    void contour(const Point* pts,size_t count,Color a,Color b,Color c,double w) override {
        // A stroked-path clip per line rasterized the entire bounding
        // square dozens of times. Project short, round-joined runs onto
        // the same gradient axis instead. Cost scales with arc length.
        if (count<2) return;
        Point lo=pts[0],hi=lo;
        for (size_t i=1;i<count;++i) {
            lo.x=std::min(lo.x,pts[i].x); lo.y=std::min(lo.y,pts[i].y);
            hi.x=std::max(hi.x,pts[i].x); hi.y=std::max(hi.y,pts[i].y);
        }
        double x=.98*(hi.x-lo.x),y=.83*(hi.y-lo.y);
        double inv=1/std::max(1.,x*x+y*y);
        pen(b,w);
        for (size_t i=0;i+1<count;i+=5) {
            size_t end=std::min(count-1,i+5);
            auto pt=pts[(i+end)/2];
            double t=std::clamp(((pt.x-lo.x)*x+(pt.y-lo.y)*y)*inv,0.,1.);
            Color color=t<.54?mix(a,b,t/.54):mix(b,c,(t-.54)/.46);
            CGContextSetRGBStrokeColor(ctx,red(color),green(color),blue(color),1);
            poly(pts+i,end-i+1);
            CGContextStrokePath(ctx);
        }
    }
    void scaleAround(Point p,double factor) override {
        CGContextTranslateCTM(ctx,p.x,p.y);
        CGContextScaleCTM(ctx,factor,factor);
        CGContextTranslateCTM(ctx,-p.x,-p.y);
    }
    void reveal(Point p,double inner,double outer,double opacity) override {
        if (opacity<=0) return;
        const CGFloat stops[]={0,.25,.5,.75,1};
        CGFloat rgba[20];
        for (int i=0;i<5;++i) {
            const double t=stops[i];
            rgba[i*4]=red(dark); rgba[i*4+1]=green(dark); rgba[i*4+2]=blue(dark);
            rgba[i*4+3]=opacity*t*t*(3-2*t);
        }
        auto gradient=CGGradientCreateWithColorComponents(cache.space,rgba,stops,5);
        if (!gradient) return;
        const CGPoint origin{p.x,p.y};
        CGContextDrawRadialGradient(ctx,gradient,origin,inner,origin,outer,kCGGradientDrawsAfterEndLocation);
        CGGradientRelease(gradient);
    }
    void label(View s,Rect box,double size,Color color,Face face,Align align,bool middle) override {
        if (s.empty() || box.w<1 || box.h<1) return;
        uint64_t key=uint64_t(color) | (uint64_t(std::lround(size*16))<<24) |
            (uint64_t(face)<<40) | (uint64_t(align)<<42) | (uint64_t(middle)<<44);
        auto& entry=cache.styles[((key*11400714819323198485ull)>>56)&255];
        if (!entry.attributes || entry.key!=key) {
            auto style=[[NSMutableParagraphStyle alloc] init];
            [style setAlignment:align==Align::Center?NSTextAlignmentCenter:
                                  align==Align::Right?NSTextAlignmentRight:NSTextAlignmentLeft];
            [style setLineBreakMode:middle?NSLineBreakByTruncatingMiddle:NSLineBreakByTruncatingTail];
            entry.attributes=@{NSFontAttributeName:font(face,size),NSForegroundColorAttributeName:rgb(color),
                               NSParagraphStyleAttributeName:style};
            entry.key=key;
        }
        auto value=string(s);
        auto textSize=[value sizeWithAttributes:entry.attributes];
        box.y+=std::round((box.h-textSize.height)*.5*scale)/scale;
        box.h=std::ceil(textSize.height)+2;
        [value drawInRect:rect(box) withAttributes:entry.attributes];
    }
    bool beginLayer(unsigned index,uint64_t key,Rect box) override {
        auto& data=cache.images[index];
        if (data.image && data.key==key &&
            (resizing || (data.scale==scale && data.w==box.w && data.h==box.h))) {
            drawImage(data.image,box);
            return false;
        }
        data.reset();
        const double factor=std::min(2048./std::max(box.w,box.h),scale*(index==3?1.:1.2));
        auto w=size_t(std::ceil(box.w*factor)),h=size_t(std::ceil(box.h*factor));
        auto bitmap=CGBitmapContextCreate(nullptr,w,h,8,w*4,cache.space,
                        uint32_t(kCGImageAlphaPremultipliedLast)|uint32_t(kCGBitmapByteOrder32Big));
        if (!bitmap) return true;
        pending=&data; destination=box;
        data.w=box.w; data.h=box.h; data.scale=scale; data.key=key;
        ctx=bitmap;
        CGContextClearRect(ctx,NSMakeRect(0,0,w,h));
        CGContextTranslateCTM(ctx,0,h);
        CGContextScaleCTM(ctx,w/box.w,-double(h)/box.h);
        CGContextTranslateCTM(ctx,-box.x,-box.y);
        return true;
    }
    void endLayer() override {
        if (!pending) return;
        pending->image=CGBitmapContextCreateImage(ctx);
        CGContextRelease(ctx); ctx=canvas;
        if (pending->image) drawImage(pending->image,destination);
        pending=nullptr;
    }
};
}
void paintView(Interface& ui,Layers& cache,NSView* view) {
    auto bounds=[view bounds];
    auto ctx=[[NSGraphicsContext currentContext] CGContext];
    if (!ctx) return;
    if (!ui.scanFinished) cache.discard(ui.page==Page::Map);
    Quartz p(cache,ctx,std::max(1.,[[view window] backingScaleFactor]),[view inLiveResize]);
    ui.draw(p,bounds.size.width,bounds.size.height);
}
} // namespace orbit
