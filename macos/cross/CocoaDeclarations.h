// Import-only declarations for the arm64 cross build. There is no emulation,
// replacement runtime or third-party UI framework in the app. A build on
// macOS uses the platform headers directly. Keep types in sync with them.
#pragma once
#if !defined(__arm64__) || !defined(__APPLE__)
#error These import declarations require the Apple silicon ABI.
#endif
#import <objc/NSObject.h>
#include <stdint.h>
#include <stddef.h>

using CGFloat=double;
struct CGPoint { CGFloat x,y; };
struct CGSize { CGFloat width,height; };
struct CGRect { CGPoint origin; CGSize size; };
using NSRect=CGRect;
using NSPoint=CGPoint;
using NSSize=CGSize;
struct NSRange { NSUInteger location,length; };
inline NSRect NSMakeRect(CGFloat x,CGFloat y,CGFloat w,CGFloat h) { return {{x,y},{w,h}}; }
inline NSSize NSMakeSize(CGFloat w,CGFloat h) { return {w,h}; }
inline NSPoint NSMakePoint(CGFloat x,CGFloat y) { return {x,y}; }
constexpr NSRect NSZeroRect={{0,0},{0,0}};
constexpr NSUInteger NSNotFound=NSIntegerMax, NSCaseInsensitiveSearch=1, NSUTF8StringEncoding=4;
using CGContextRef=struct CGContext*;
using CGColorSpaceRef=struct CGColorSpace*;
using CGImageRef=struct CGImage*;
using CGGradientRef=struct CGGradient*;
constexpr uint32_t kCGGradientDrawsAfterEndLocation=2;
using CGPathRef=const struct CGPath*;
struct CGAffineTransform;
constexpr uint32_t kCGImageAlphaPremultipliedLast=1,kCGBitmapByteOrder32Big=4u<<12;
constexpr int kCGLineCapRound=1,kCGLineJoinRound=1;
extern "C" {
void CGContextSaveGState(CGContextRef);
void CGContextRestoreGState(CGContextRef);
void CGContextSetAlpha(CGContextRef,CGFloat);
void CGContextSetLineWidth(CGContextRef,CGFloat);
void CGContextSetLineCap(CGContextRef,int);
void CGContextSetLineJoin(CGContextRef,int);
void CGContextSetRGBFillColor(CGContextRef,CGFloat,CGFloat,CGFloat,CGFloat);
void CGContextSetRGBStrokeColor(CGContextRef,CGFloat,CGFloat,CGFloat,CGFloat);
void CGContextFillRect(CGContextRef,CGRect);
void CGContextClearRect(CGContextRef,CGRect);
void CGContextStrokeRect(CGContextRef,CGRect);
void CGContextFillEllipseInRect(CGContextRef,CGRect);
void CGContextStrokeEllipseInRect(CGContextRef,CGRect);
void CGContextBeginPath(CGContextRef);
void CGContextMoveToPoint(CGContextRef,CGFloat,CGFloat);
void CGContextAddLineToPoint(CGContextRef,CGFloat,CGFloat);
void CGContextAddLines(CGContextRef,const CGPoint*,size_t);
void CGContextAddArc(CGContextRef,CGFloat,CGFloat,CGFloat,CGFloat,CGFloat,int);
void CGContextClosePath(CGContextRef);
void CGContextFillPath(CGContextRef);
void CGContextStrokePath(CGContextRef);
void CGContextAddPath(CGContextRef,CGPathRef);
CGPathRef CGPathCreateWithRoundedRect(CGRect,CGFloat,CGFloat,const CGAffineTransform*);
void CGPathRelease(CGPathRef);
void CGContextClipToRect(CGContextRef,CGRect);
void CGContextClip(CGContextRef);
void CGContextTranslateCTM(CGContextRef,CGFloat,CGFloat);
void CGContextScaleCTM(CGContextRef,CGFloat,CGFloat);
void CGContextRotateCTM(CGContextRef,CGFloat);
void CGContextReplacePathWithStrokedPath(CGContextRef);
CGRect CGContextGetPathBoundingBox(CGContextRef);
CGColorSpaceRef CGColorSpaceCreateDeviceRGB(void);
void CGColorSpaceRelease(CGColorSpaceRef);
CGGradientRef CGGradientCreateWithColorComponents(CGColorSpaceRef,const CGFloat*,const CGFloat*,size_t);
void CGContextDrawRadialGradient(CGContextRef,CGGradientRef,CGPoint,double,CGPoint,double,uint32_t);
void CGGradientRelease(CGGradientRef);
CGContextRef CGBitmapContextCreate(void*,size_t,size_t,size_t,size_t,CGColorSpaceRef,uint32_t);
CGImageRef CGBitmapContextCreateImage(CGContextRef);
void CGContextDrawImage(CGContextRef,CGRect,CGImageRef);
void CGImageRelease(CGImageRef);
void CGContextRelease(CGContextRef);
}

@class NSString, NSData, NSDictionary, NSArray, NSNumber, NSError, NSColor, NSFont, NSWindow,
       NSView, NSApplication, NSNotification, NSMenu, NSMenuItem, NSText, NSTextView, NSEvent,
       NSTrackingArea, NSPasteboard, NSURL, NSAppearance, NSScreen, NSTimer, NSCursor, NSBitmapImageRep;
@protocol NSApplicationDelegate @end
@protocol NSWindowDelegate @end
@protocol NSTextFieldDelegate @end
@protocol NSDraggingInfo
- (NSPasteboard*)draggingPasteboard;
@end
typedef NSUInteger NSEventModifierFlags,NSWindowStyleMask,NSDragOperation;
typedef NSInteger NSTextAlignment;
typedef NSUInteger NSLineBreakMode;
constexpr NSUInteger NSWindowStyleMaskTitled=1, NSWindowStyleMaskClosable=2,
    NSWindowStyleMaskMiniaturizable=4, NSWindowStyleMaskResizable=8,
    NSWindowStyleMaskFullSizeContentView=1ul<<15, NSWindowOcclusionStateVisible=2;
constexpr NSInteger NSApplicationActivationPolicyRegular=0, NSWindowTitleHidden=1, NSBackingStoreBuffered=2,
    NSModalResponseOK=1, NSFocusRingTypeNone=1, NSTextAlignmentLeft=0, NSTextAlignmentRight=2,
    NSTextAlignmentCenter=1, NSLineBreakByTruncatingTail=4, NSLineBreakByTruncatingMiddle=5;
constexpr NSUInteger NSTrackingMouseEnteredAndExited=1,NSTrackingMouseMoved=2,
    NSTrackingActiveInKeyWindow=0x20,NSTrackingInVisibleRect=0x200,
    NSEventModifierFlagCommand=1ul<<20,NSEventModifierFlagControl=1ul<<18,
    NSEventModifierFlagShift=1ul<<17,NSEventModifierFlagOption=1ul<<19,
    NSDragOperationNone=0,NSDragOperationCopy=1;
extern "C" {
extern NSString * const NSFontAttributeName;
extern NSString * const NSForegroundColorAttributeName;
extern NSString * const NSParagraphStyleAttributeName;
extern NSString * const NSPasteboardTypeFileURL;
extern NSString * const NSPasteboardURLReadingFileURLsOnlyKey;
extern NSString * const NSPasteboardTypeString;
extern NSString * const NSAppearanceNameDarkAqua;
extern NSString * const NSAccessibilityGroupRole;
extern NSString * const NSAccessibilityButtonRole;
extern NSString *NSHomeDirectory(void);
}
@interface NSString : NSObject
+ (instancetype)stringWithUTF8String:(const char*)s;
+ (instancetype)stringWithContentsOfFile:(NSString*)path encoding:(NSUInteger)encoding error:(NSError**)error;
- (instancetype)initWithBytes:(const void*)bytes length:(NSUInteger)length encoding:(NSUInteger)encoding;
- (const char*)UTF8String;
- (const char*)fileSystemRepresentation;
- (NSUInteger)length;
- (BOOL)isEqualToString:(NSString*)s;
- (NSRange)rangeOfString:(NSString*)s options:(NSUInteger)options;
- (NSSize)sizeWithAttributes:(NSDictionary*)attributes;
- (void)drawInRect:(NSRect)rect withAttributes:(NSDictionary*)attributes;
@end
@interface NSNumber : NSObject
+ (NSNumber*)numberWithBool:(BOOL)x;
@end
@interface NSArray : NSObject
+ (instancetype)arrayWithObjects:(const id[])objects count:(NSUInteger)count;
- (NSUInteger)count;
- (id)firstObject;
@end
@interface NSMutableArray : NSArray
+ (instancetype)array;
- (void)addObject:(id)object;
@end
@interface NSDictionary : NSObject
+ (instancetype)dictionaryWithObjects:(const id[])objects forKeys:(const id[])keys count:(NSUInteger)count;
@end
@interface NSBundle : NSObject
+ (NSBundle*)mainBundle;
- (NSString*)pathForResource:(NSString*)name ofType:(NSString*)type inDirectory:(NSString*)path;
@end
@interface NSURL : NSObject
+ (instancetype)fileURLWithPath:(NSString*)path isDirectory:(BOOL)isDirectory;
+ (instancetype)fileURLWithFileSystemRepresentation:(const char*)path isDirectory:(BOOL)directory relativeToURL:(NSURL*)url;
- (BOOL)isFileURL;
- (NSString*)host;
- (NSString*)path;
- (const char*)fileSystemRepresentation;
@end
@interface NSTimer : NSObject
+ (NSTimer*)scheduledTimerWithTimeInterval:(double)seconds target:(id)target selector:(SEL)selector
                                 userInfo:(id)info repeats:(BOOL)repeat;
- (void)invalidate;
@end
@interface NSAppearance : NSObject
+ (instancetype)appearanceNamed:(NSString*)name;
@end
@interface NSColor : NSObject
+ (NSColor*)colorWithSRGBRed:(CGFloat)r green:(CGFloat)g blue:(CGFloat)b alpha:(CGFloat)a;
@end
@interface NSFont : NSObject
+ (NSFont*)fontWithName:(NSString*)name size:(CGFloat)size;
+ (NSFont*)systemFontOfSize:(CGFloat)size;
+ (NSFont*)boldSystemFontOfSize:(CGFloat)size;
@end
@interface NSMutableParagraphStyle : NSObject
- (void)setAlignment:(NSTextAlignment)value;
- (void)setLineBreakMode:(NSLineBreakMode)value;
@end
@interface NSGraphicsContext : NSObject
+ (NSGraphicsContext*)currentContext;
- (CGContextRef)CGContext;
@end
@interface NSCursor : NSObject
+ (NSCursor*)pointingHandCursor;
+ (NSCursor*)arrowCursor;
- (void)set;
@end
@interface NSEvent : NSObject
- (NSEventModifierFlags)modifierFlags;
- (NSPoint)locationInWindow;
- (NSInteger)clickCount;
- (unsigned short)keyCode;
- (BOOL)hasPreciseScrollingDeltas;
- (CGFloat)scrollingDeltaY;
@end
@interface NSTrackingArea : NSObject
- (instancetype)initWithRect:(NSRect)r options:(NSUInteger)o owner:(id)owner userInfo:(NSDictionary*)data;
@end
@interface NSResponder : NSObject
- (BOOL)acceptsFirstResponder;
- (void)keyDown:(NSEvent*)e;
- (void)selectAll:(id)sender;
- (void)cancelOperation:(id)sender;
- (void)insertNewline:(id)sender;
- (void)moveDown:(id)sender;
- (void)moveUp:(id)sender;
@end
@interface NSView : NSResponder
- (instancetype)initWithFrame:(NSRect)r;
- (void)addSubview:(NSView*)child;
- (void)setFrame:(NSRect)frame;
- (BOOL)inLiveResize;
- (void)viewDidEndLiveResize;
- (void)setWantsLayer:(BOOL)flag;
- (void)setHidden:(BOOL)flag;
- (BOOL)isHidden;
- (NSRect)bounds;
- (void)setNeedsDisplay:(BOOL)flag;
- (void)displayIfNeeded;
- (NSBitmapImageRep*)bitmapImageRepForCachingDisplayInRect:(NSRect)rect;
- (void)cacheDisplayInRect:(NSRect)rect toBitmapImageRep:(NSBitmapImageRep*)rep;
- (NSWindow*)window;
- (NSPoint)convertPoint:(NSPoint)point fromView:(NSView*)parent;
- (NSRect)convertRect:(NSRect)rect toView:(NSView*)parent;
- (void)addTrackingArea:(NSTrackingArea*)area;
- (void)registerForDraggedTypes:(NSArray*)types;
- (void)setAccessibilityElement:(BOOL)v;
- (void)setAccessibilityRole:(NSString*)s;
- (void)setAccessibilityLabel:(NSString*)s;
- (void)setToolTip:(NSString*)s;
@end
@interface NSText : NSView
- (void)copy:(id)sender;
- (void)paste:(id)sender;
- (void)cut:(id)sender;
@end
@interface NSAccessibilityElement : NSObject
- (void)setAccessibilityRole:(NSString*)role;
- (void)setAccessibilityLabel:(NSString*)label;
- (void)setAccessibilityFrame:(NSRect)frame;
- (void)setAccessibilityParent:(id)parent;
@end
@interface NSCell : NSObject
- (void)setUsesSingleLineMode:(BOOL)value;
@end
@interface NSControl : NSView
- (NSCell*)cell;
@end
@interface NSTextField : NSControl
- (void)setDelegate:(id<NSTextFieldDelegate>)delegate;
- (void)setBordered:(BOOL)flag;
- (void)setDrawsBackground:(BOOL)flag;
- (void)setFocusRingType:(NSUInteger)type;
- (void)setTextColor:(NSColor*)color;
- (void)setFont:(NSFont*)font;
- (void)setEditable:(BOOL)value;
- (void)setSelectable:(BOOL)value;
- (void)setPlaceholderString:(NSString*)s;
- (void)setStringValue:(NSString*)s;
- (NSString*)stringValue;
- (void)selectText:(id)sender;
@end
@interface NSWindow : NSResponder
- (instancetype)initWithContentRect:(NSRect)frame styleMask:(NSWindowStyleMask)mask
                            backing:(NSUInteger)backing defer:(BOOL)defer;
- (void)setTitle:(NSString*)s;
- (void)setTitleVisibility:(NSInteger)v;
- (void)setTitlebarAppearsTransparent:(BOOL)value;
- (void)setContentView:(NSView*)view;
- (void)setContentMinSize:(NSSize)size;
- (void)setDelegate:(id<NSWindowDelegate>)delegate;
- (void)setBackgroundColor:(NSColor*)c;
- (void)setAcceptsMouseMovedEvents:(BOOL)value;
- (void)setReleasedWhenClosed:(BOOL)value;
- (void)setRestorable:(BOOL)value;
- (void)center;
- (void)makeKeyAndOrderFront:(id)sender;
- (BOOL)makeFirstResponder:(NSResponder*)view;
- (void)performWindowDragWithEvent:(NSEvent*)event;
- (NSRect)convertRectToScreen:(NSRect)rect;
- (CGFloat)backingScaleFactor;
- (NSUInteger)occlusionState;
- (void)performClose:(id)sender;
- (void)performMiniaturize:(id)sender;
- (void)toggleFullScreen:(id)sender;
@end
@interface NSScreen : NSObject
+ (NSScreen*)mainScreen;
- (NSRect)visibleFrame;
@end
@interface NSMenu : NSObject
- (instancetype)initWithTitle:(NSString*)title;
- (void)addItem:(NSMenuItem*)item;
@end
@interface NSMenuItem : NSObject
+ (NSMenuItem*)separatorItem;
- (instancetype)initWithTitle:(NSString*)title action:(SEL)action keyEquivalent:(NSString*)key;
- (void)setTarget:(id)target;
- (void)setSubmenu:(NSMenu*)submenu;
- (void)setKeyEquivalentModifierMask:(NSEventModifierFlags)flags;
- (void)setTag:(NSInteger)n;
- (NSInteger)tag;
@end
@interface NSApplication : NSResponder
+ (NSApplication*)sharedApplication;
- (void)setDelegate:(id<NSApplicationDelegate>)delegate;
- (void)setMainMenu:(NSMenu*)menu;
- (void)setAppearance:(NSAppearance*)appearance;
- (BOOL)setActivationPolicy:(NSInteger)policy;
- (void)activateIgnoringOtherApps:(BOOL)flag;
- (void)run;
- (void)terminate:(id)sender;
- (void)hide:(id)sender;
- (void)orderFrontStandardAboutPanel:(id)sender;
@end
@interface NSOpenPanel : NSWindow
+ (NSOpenPanel*)openPanel;
- (void)setCanChooseFiles:(BOOL)flag;
- (void)setCanChooseDirectories:(BOOL)flag;
- (void)setCanCreateDirectories:(BOOL)flag;
- (void)setAllowsMultipleSelection:(BOOL)flag;
- (void)setResolvesAliases:(BOOL)flag;
- (void)setPrompt:(NSString*)s;
- (NSInteger)runModal;
- (NSURL*)URL;
@end
@interface NSPasteboard : NSObject
+ (NSPasteboard*)generalPasteboard;
- (NSInteger)clearContents;
- (BOOL)setString:(NSString*)text forType:(NSString*)type;
- (NSArray*)readObjectsForClasses:(NSArray*)types options:(NSDictionary*)options;
@end
@interface NSWorkspace : NSObject
+ (NSWorkspace*)sharedWorkspace;
- (BOOL)isFilePackageAtPath:(NSString*)path;
- (BOOL)selectFile:(NSString*)file inFileViewerRootedAtPath:(NSString*)root;
- (void)activateFileViewerSelectingURLs:(NSArray*)urls;
- (BOOL)accessibilityDisplayShouldReduceMotion;
@end
