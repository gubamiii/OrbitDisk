#include "Paint.hpp"
#include "Resources.h"

namespace orbit {
Fonts::Fonts() {
    require(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED,__uuidof(IDWriteFactory5),
                                reinterpret_cast<IUnknown**>(factory.GetAddressOf())));
    require(factory->CreateInMemoryFontFileLoader(&loader));
    require(factory->RegisterFontFileLoader(loader.Get()));
    ComPtr<IDWriteFontSetBuilder1> builder;
    require(factory->CreateFontSetBuilder(&builder));
    for (int id:{ID_PLAY,ID_PLAY_BOLD,ID_TEKTUR}) {
        auto bytes=resource(id);
        ComPtr<IDWriteFontFile> font;
        require(loader->CreateInMemoryFontFileReference(factory.Get(),bytes.data(),UINT32(bytes.size()),nullptr,&font));
        require(builder->AddFontFile(font.Get()));
    }
    ComPtr<IDWriteFontSet> set;
    require(builder->CreateFontSet(&set));
    require(factory->CreateFontCollectionFromFontSet(set.Get(),&collection));
    for (auto name:{L"Play",L"Tektur"}) {
        UINT32 index=0;
        BOOL found=FALSE;
        require(collection->FindFamilyName(name,&index,&found));
        if (!found) throw std::runtime_error("Не удалось загрузить шрифт.");
    }
}
Fonts::~Fonts() {
    for (auto& label:labels) label.layout.Reset();
    collection.Reset();
    factory->UnregisterFontFileLoader(loader.Get());
}

const Fonts::Label& Fonts::layout(View value,double width,double size,Face face,Align align,bool middle) {
    auto key=std::hash<View>{}(value)^(unsigned(face)<<6)^unsigned(size*16)^unsigned(width*4);
    auto& label=labels[key%labels.size()];
    if (label.layout && label.value==value && label.width==width && label.size==size &&
        label.face==face && label.align==align && label.middle==middle) return label;
    ComPtr<IDWriteTextFormat> format;
    require(factory->CreateTextFormat(face==Face::Display?L"Tektur":L"Play",collection.Get(),
        face==Face::Bold?DWRITE_FONT_WEIGHT_BOLD:DWRITE_FONT_WEIGHT_REGULAR,
        DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,float(size),L"ru-RU",&format));
    require(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP));
    require(format->SetTextAlignment(align==Align::Center?DWRITE_TEXT_ALIGNMENT_CENTER:
        align==Align::Right?DWRITE_TEXT_ALIGNMENT_TRAILING:DWRITE_TEXT_ALIGNMENT_LEADING));
    auto make=[&](WideView text) {
        ComPtr<IDWriteTextLayout> result;
        require(factory->CreateTextLayout(text.data(),UINT32(text.size()),format.Get(),float(width),4096,&result));
        return result;
    };
    auto text=wide(value);
    auto measured=make(text);
    DWRITE_TEXT_METRICS metrics{};
    require(measured->GetMetrics(&metrics));
    if (metrics.width>width) {
        if (middle) {
            // Keep the extension or the last path components. Work in glyph
            // clusters so an ellipsis never splits a surrogate or an accent.
            auto dots=make(L"…");
            DWRITE_TEXT_METRICS dotMetrics{};
            require(dots->GetMetrics(&dotMetrics));
            std::vector<DWRITE_CLUSTER_METRICS> runs(text.size()+1);
            UINT32 count=0;
            require(measured->GetClusterMetrics(runs.data(),UINT32(runs.size()),&count));
            double space=width-dotMetrics.width-1;
            size_t i=0,j=count,left=0,right=text.size();
            while (i<j) {
                bool front=i<=count-j;
                auto& glyph=runs[front?i++:--j];
                if ((space-=glyph.width)<0) break;
                if (front) left+=glyph.length;
                else right-=glyph.length;
            }
            measured=make(text.substr(0,left)+L"…"+text.substr(right));
            require(measured->GetMetrics(&metrics));
        } else {
            DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
            ComPtr<IDWriteInlineObject> dots;
            require(factory->CreateEllipsisTrimmingSign(format.Get(),&dots));
            require(measured->SetTrimming(&trimming,dots.Get()));
        }
    }
    label={Text(value),width,size,face,align,middle,std::move(measured),metrics.height};
    return label;
}

Canvas::Canvas(ID2D1Factory* f,ID2D1RenderTarget* rt,Fonts& typography,Images& images,double dpiScale,bool live)
    :factory(f),screen(rt),dest(rt),fonts(typography),cache(images),scale(dpiScale),resizing(live) {
    require(dest->CreateSolidColorBrush(rgba(ink),&brush));
    auto style=D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND,D2D1_CAP_STYLE_ROUND,
                                          D2D1_CAP_STYLE_ROUND,D2D1_LINE_JOIN_ROUND);
    require(factory->CreateStrokeStyle(style,nullptr,0,&round));
    levels.reserve(6);
    dest->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
}
ID2D1SolidColorBrush* Canvas::color(Color c,double a) {
    brush->SetColor(rgba(c,opacity*a));
    return brush.Get();
}
void Canvas::save() {
    Level s{};
    dest->GetTransform(&s.transform);
    s.opacity=opacity;
    levels.push_back(s);
}
void Canvas::restore() {
    auto s=levels.back();
    levels.pop_back();
    while (s.mask--) dest->PopLayer();
    while (s.rectangle--) dest->PopAxisAlignedClip();
    dest->SetTransform(s.transform);
    opacity=s.opacity;
}
void Canvas::scaleAround(Point p,double factor) {
    D2D1::Matrix3x2F m;
    dest->GetTransform(&m);
    dest->SetTransform(D2D1::Matrix3x2F::Scale(float(factor),float(factor),xy(p))*m);
}
void Canvas::clip(Rect r) {
    dest->PushAxisAlignedClip(box(r),D2D1_ANTIALIAS_MODE_ALIASED);
    ++levels.back().rectangle;
}
void Canvas::mask(ID2D1Geometry* shape) {
    dest->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(),shape),nullptr);
    ++levels.back().mask;
}
void Canvas::clipWedge(Point c,double r,double start,double span) {
    auto shape=ring(c,0,r,start,span,true);
    mask(shape.Get());
}
void Canvas::fill(Rect r,Color c,double radius,double a) {
    if (radius) dest->FillRoundedRectangle(D2D1::RoundedRect(box(r),float(radius),float(radius)),color(c,a));
    else dest->FillRectangle(box(r),color(c,a));
}
void Canvas::frame(Rect r,Color c,double radius,double w) {
    dest->DrawRoundedRectangle(D2D1::RoundedRect(box(r),float(radius),float(radius)),color(c),float(w));
}
void Canvas::line(Point a,Point b,Color c,double w) {
    dest->DrawLine(xy(a),xy(b),color(c),float(w),round.Get());
}
ComPtr<ID2D1PathGeometry> Canvas::poly(const Point* v,size_t n,bool solid) {
    ComPtr<ID2D1PathGeometry> geom;
    ComPtr<ID2D1GeometrySink> sink;
    require(factory->CreatePathGeometry(&geom));
    require(geom->Open(&sink));
    sink->BeginFigure(xy(v[0]),solid?D2D1_FIGURE_BEGIN_FILLED:D2D1_FIGURE_BEGIN_HOLLOW);
    for (size_t i=1;i<n;++i) sink->AddLine(xy(v[i]));
    sink->EndFigure(solid?D2D1_FIGURE_END_CLOSED:D2D1_FIGURE_END_OPEN);
    require(sink->Close());
    return geom;
}
void Canvas::path(const Point* v,size_t n,Color c,double w,bool solid) {
    if (n<2) return;
    auto shape=poly(v,n,solid);
    if (solid) dest->FillGeometry(shape.Get(),color(c));
    else dest->DrawGeometry(shape.Get(),color(c),float(w),round.Get());
}
void Canvas::contour(const Point* v,size_t n,Color a,Color b,Color c,double w) {
    if (n<2) return;
    auto shape=poly(v,n,false);
    auto lo=*v,hi=lo;
    for (size_t i=1;i<n;++i) {
        lo.x=std::min(lo.x,v[i].x); lo.y=std::min(lo.y,v[i].y);
        hi.x=std::max(hi.x,v[i].x); hi.y=std::max(hi.y,v[i].y);
    }
    hi={lo.x+.98*(hi.x-lo.x),lo.y+.83*(hi.y-lo.y)};
    D2D1_GRADIENT_STOP stops[]={{0,rgba(a)},{.54f,rgba(b)},{1,rgba(c)}};
    ComPtr<ID2D1GradientStopCollection> palette;
    ComPtr<ID2D1LinearGradientBrush> paint;
    require(dest->CreateGradientStopCollection(stops,3,&palette));
    require(dest->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(xy(lo),xy(hi)),palette.Get(),&paint));
    paint->SetOpacity(float(opacity));
    dest->DrawGeometry(shape.Get(),paint.Get(),float(w),round.Get());
}
ComPtr<ID2D1PathGeometry> Canvas::ring(Point c,double inner,double outer,double start,double span,bool solid) {
    ComPtr<ID2D1PathGeometry> geom;
    ComPtr<ID2D1GeometrySink> sink;
    require(factory->CreatePathGeometry(&geom));
    require(geom->Open(&sink));
    span=std::min(span,tau);
    sink->BeginFigure(xy(polar(c,outer,start)),solid?D2D1_FIGURE_BEGIN_FILLED:D2D1_FIGURE_BEGIN_HOLLOW);
    auto sweep=[&](double r,double angle,bool reverse) {
        int count=span>=tau*.5?2:1;
        for (int i=1;i<=count;++i) {
            double at=angle+(reverse?-span:span)*i/count;
            sink->AddArc(D2D1::ArcSegment(xy(polar(c,r,at)),D2D1::SizeF(float(r),float(r)),0,
                reverse?D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE:D2D1_SWEEP_DIRECTION_CLOCKWISE,
                D2D1_ARC_SIZE_SMALL));
        }
    };
    sweep(outer,start,false);
    if (solid) {
        sink->AddLine(xy(polar(c,inner,start+span)));
        if (inner>0) sweep(inner,start+span,true);
    }
    sink->EndFigure(solid?D2D1_FIGURE_END_CLOSED:D2D1_FIGURE_END_OPEN);
    require(sink->Close());
    return geom;
}
void Canvas::arc(Point c,double r,double start,double span,Color tint,double width) {
    if (span>=tau-.000001) { circle(c,r,tint,width); return; }
    auto curve=ring(c,0,r,start,span,false);
    dest->DrawGeometry(curve.Get(),color(tint),float(width),round.Get());
}
void Canvas::circle(Point c,double r,Color tint,double w) {
    auto shape=D2D1::Ellipse(xy(c),float(r),float(r));
    if (w>0) dest->DrawEllipse(shape,color(tint),float(w));
    else dest->FillEllipse(shape,color(tint));
}
void Canvas::wedge(Point c,double inner,double outer,double start,double span,Color tint,bool hatch) {
    auto shape=ring(c,inner,outer,start,span,true);
    dest->FillGeometry(shape.Get(),color(tint));
    if (hatch) {
        save(); mask(shape.Get());
        for (double i=-2*outer;i<=2*outer;i+=6)
            line({c.x+i-outer,c.y+outer},{c.x+i+outer,c.y-outer},mix(tint,ink,.31),.9);
        restore();
    }
}
void Canvas::label(View value,Rect r,double size,Color tint,Face face,Align align,bool middle) {
    if (value.empty() || r.w<1 || r.h<1) return;
    auto& text=fonts.layout(value,r.w,size,face,align,middle);
    double top=std::round((r.y+(r.h-text.height)*.5)*scale)/scale;
    dest->DrawTextLayout(xy({r.x,top}),text.layout.Get(),color(tint),D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}
void Canvas::reveal(Point p,double inner,double outer,double a) {
    D2D1_GRADIENT_STOP stops[13];
    for (int i=0;i<=12;++i) {
        double u=i/12.;
        stops[i]={float((inner+(outer-inner)*u)/outer),rgba(dark,a*opacity*u*u*(3-2*u))};
    }
    ComPtr<ID2D1GradientStopCollection> palette;
    ComPtr<ID2D1RadialGradientBrush> paint;
    require(dest->CreateGradientStopCollection(stops,13,&palette));
    require(dest->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(
        xy(p),D2D1::Point2F(),float(outer),float(outer)),palette.Get(),&paint));
    double r=2*outer;
    dest->FillRectangle(box({p.x-r,p.y-r,2*r,2*r}),paint.Get());
}
void Canvas::drawBitmap(const Image& image,Rect r) {
    dest->DrawBitmap(image.bitmap.Get(),box(r),float(opacity),D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}
bool Canvas::beginLayer(unsigned index,uint64_t key,Rect rect,bool show) {
    auto& image=cache[index];
    if (image.bitmap && image.key==key && (resizing || (image.width==rect.w && image.scale==scale))) {
        if (show) drawBitmap(image,rect);
        return false;
    }
    double pixels=std::min(2048.,std::ceil(rect.w*scale*(index==3?1.:1.2)));
    auto size=D2D1::SizeF(float(rect.w),float(rect.h));
    auto dims=D2D1::SizeU(UINT32(pixels),UINT32(pixels));
    auto format=D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED);
    require(screen->CreateCompatibleRenderTarget(&size,&dims,&format,D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE,&layer));
    image={nullptr,key,rect.w,scale};
    pending=&image; destination=rect; present=show;
    savedBrush=std::move(brush); savedOpacity=opacity;
    dest=layer.Get(); opacity=1;
    require(dest->CreateSolidColorBrush(rgba(ink),&brush));
    dest->BeginDraw();
    dest->Clear(rgba(0,0));
    dest->SetTransform(D2D1::Matrix3x2F::Translation(float(-rect.x),float(-rect.y)));
    return true;
}
void Canvas::endLayer() {
    require(layer->EndDraw());
    require(layer->GetBitmap(&pending->bitmap));
    dest=screen;
    brush=std::move(savedBrush);
    opacity=savedOpacity;
    if (present) drawBitmap(*pending,destination);
    layer.Reset(); pending=nullptr;
}
} // namespace orbit
