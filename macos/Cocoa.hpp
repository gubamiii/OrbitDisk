#pragma once
#ifdef ORBIT_CROSS_MAC
#import "cross/CocoaDeclarations.h"
#else
#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>
#import <QuartzCore/QuartzCore.h>
#endif
#include "../shared/Interface.hpp"

namespace orbit {
inline NSString* string(View s) {
    if (s.empty()) return @"";
    auto value=[[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding];
    return value?value:@"�";
}
inline NSRect rect(Rect r) { return NSMakeRect(r.x,r.y,r.w,r.h); }
inline double red(Color c) { return ((c>>16)&255)/255.; }
inline double green(Color c) { return ((c>>8)&255)/255.; }
inline double blue(Color c) { return (c&255)/255.; }
inline NSColor* rgb(Color c) { return [NSColor colorWithSRGBRed:red(c) green:green(c) blue:blue(c) alpha:1]; }
inline NSFont* font(Face face,double size) {
    NSString* name=face==Face::Display?@"Tektur-Regular":face==Face::Bold?@"Play-Bold":@"Play-Regular";
    auto f=[NSFont fontWithName:name size:size];
    if (f) return f;
    return face==Face::Bold?[NSFont boldSystemFontOfSize:size]:[NSFont systemFontOfSize:size];
}

struct Layers {
    struct Layer {
        CGImageRef image=nullptr;
        uint64_t key=0;
        double scale=0,w=0,h=0;
        void reset() { if (image) CGImageRelease(image); image=nullptr; }
        ~Layer() { reset(); }
    };
    struct Format { uint64_t key=0; NSDictionary* __strong attributes=nil; };
#ifndef ORBIT_CROSS_MAC
    CALayer* wave=nil;
    double origin=0,hz=0;
    void removeWave() {
        [wave removeFromSuperlayer];
        wave=nil;
    }
#endif
    std::array<Layer,4> images;
    std::array<Format,256> styles;
    CGColorSpaceRef space=CGColorSpaceCreateDeviceRGB();
    ~Layers() { if (space) CGColorSpaceRelease(space); }
    void discard(bool map) {
        if (map) { for (unsigned i=0;i<3;i++) images[i].reset(); }
        else images[3].reset();
    }
};
void paintView(Interface& ui,Layers& cache,NSView* view);
} // namespace orbit
