#pragma once
#include "Windows.hpp"
#include <d2d1_1.h>
#include <dwrite_3.h>

namespace orbit {
inline D2D1_POINT_2F xy(Point p) { return D2D1::Point2F(float(p.x),float(p.y)); }
inline D2D1_RECT_F box(Rect r) { return D2D1::RectF(float(r.x),float(r.y),float(r.x+r.w),float(r.y+r.h)); }
inline D2D1_COLOR_F rgba(Color c,double a=1) { return D2D1::ColorF(c,float(a)); }

struct Fonts {
    ComPtr<IDWriteFactory5> factory;
    ComPtr<IDWriteInMemoryFontFileLoader> loader;
    ComPtr<IDWriteFontCollection1> collection;
    struct Label {
        Text value;
        double width=0,size=0;
        Face face{};
        Align align{};
        bool middle=false;
        ComPtr<IDWriteTextLayout> layout;
        FLOAT height=0;
    };
    std::array<Label,256> labels;
    Fonts();
    ~Fonts();
    const Label& layout(View text,double width,double size,Face face,Align align,bool middle);
};

struct Image {
    ComPtr<ID2D1Bitmap> bitmap;
    uint64_t key=0;
    double width=0,scale=0;
};
using Images=std::array<Image,4>;

class Canvas final : public Paint {
    ID2D1Factory* factory;
    ID2D1RenderTarget *screen,*dest;
    Fonts& fonts;
    Images& cache;
    double scale;
    bool resizing;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<ID2D1StrokeStyle> round;
    struct Level {
        D2D1_MATRIX_3X2_F transform;
        double opacity;
        unsigned rectangle=0,mask=0;
    };
    std::vector<Level> levels;
    double opacity=1;
    Image* pending=nullptr;
    Rect destination;
    bool present=true;
    ComPtr<ID2D1BitmapRenderTarget> layer;
    ComPtr<ID2D1SolidColorBrush> savedBrush;
    double savedOpacity=1;
    ID2D1SolidColorBrush* color(Color c,double alpha=1);
    ComPtr<ID2D1PathGeometry> ring(Point,double,double,double,double,bool);
    ComPtr<ID2D1PathGeometry> poly(const Point*,size_t,bool);
    void mask(ID2D1Geometry*);
    void drawBitmap(const Image&,Rect);
public:
    Canvas(ID2D1Factory*,ID2D1RenderTarget*,Fonts&,Images&,double,bool);
    void save() override;
    void restore() override;
    void alpha(double a) override { opacity=a; }
    void scaleAround(Point p,double factor) override;
    void clip(Rect r) override;
    void clipWedge(Point c,double r,double start,double span) override;
    void fill(Rect r,Color c,double radius=0,double opacity=1) override;
    void frame(Rect r,Color c,double radius,double line) override;
    void line(Point a,Point b,Color c,double width=1) override;
    void path(const Point* v,size_t n,Color c,double width,bool solid) override;
    void contour(const Point* v,size_t n,Color a,Color b,Color c,double width) override;
    void arc(Point c,double radius,double start,double span,Color color,double width) override;
    void circle(Point c,double radius,Color color,double width) override;
    void wedge(Point c,double inner,double outer,double start,double span,Color color,bool hatch) override;
    void label(View text,Rect r,double size,Color color,Face face,Align align,bool middle) override;
    void reveal(Point p,double inner,double outer,double opacity) override;
    bool beginLayer(unsigned index,uint64_t key,Rect rect,bool show) override;
    void endLayer() override;
};
} // namespace orbit
