#include "Renderer.hpp"
#include "Paint.hpp"
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#ifdef ORBIT_TEST
#include <wincodec.h>
#endif

namespace orbit {
namespace {
constexpr auto pixelFormat=DXGI_FORMAT_B8G8R8A8_UNORM;
auto properties(D2D1_ALPHA_MODE alpha) {
    return D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET|D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                  D2D1::PixelFormat(pixelFormat,alpha));
}
void caption(Canvas& p,double w,int hot,bool zoomed) {
    for (int i=0;i<3;++i) {
        double x=w-143+i*46;
        Color tint=hot==i?ink:soft;
        if (hot==i) p.fill({x,10,46,42},i==2?0xb5332c:0x30312b,6);
        Point c{x+23,31};
        if (i==0) p.line({c.x-5,c.y},{c.x+5,c.y},tint,1.15);
        else if (i==1) {
            if (zoomed) {
                p.frame({c.x-2,c.y-6,8,8},tint,.5,1.1);
                p.fill({c.x-5,c.y-3,8,8},hot==i?0x30312b:dark);
                p.frame({c.x-5,c.y-3,8,8},tint,.5,1.1);
            } else p.frame({c.x-5,c.y-5,10,10},tint,.75,1.1);
        } else {
            p.line({c.x-5,c.y-5},{c.x+5,c.y+5},tint,1.15);
            p.line({c.x+5,c.y-5},{c.x-5,c.y+5},tint,1.15);
        }
    }
}
} // namespace

struct Renderer::State {
    HWND window;
    Fonts fonts;
    ComPtr<ID3D11Device> d3d;
    ComPtr<IDXGIFactory2> dxgi;
    ComPtr<ID2D1Factory1> factory;
    ComPtr<ID2D1Device> device;
    ComPtr<ID2D1DeviceContext> context;
    ComPtr<IDXGISwapChain1> swap;
    ComPtr<ID2D1Bitmap1> buffer;
    Images cache;
    ComPtr<IDCompositionDevice> compositor;
    ComPtr<IDCompositionTarget> target;
    double waveStart=0;
    int width=0,height=0;

    explicit State(HWND hwnd):window(hwnd) {
        auto create=[&](D3D_DRIVER_TYPE driver) {
            return D3D11CreateDevice(nullptr,driver,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                     nullptr,0,D3D11_SDK_VERSION,&d3d,nullptr,nullptr);
        };
        if (FAILED(create(D3D_DRIVER_TYPE_HARDWARE))) require(create(D3D_DRIVER_TYPE_WARP));
        ComPtr<IDXGIDevice> graphics;
        ComPtr<IDXGIAdapter> adapter;
        require(d3d.As(&graphics));
        require(graphics->GetAdapter(&adapter));
        require(adapter->GetParent(IID_PPV_ARGS(&dxgi)));
        require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,factory.GetAddressOf()));
        require(factory->CreateDevice(graphics.Get(),&device));
        require(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,&context));
        if (SUCCEEDED(DCompositionCreateDevice(graphics.Get(),IID_PPV_ARGS(&compositor))))
            compositor->CreateTargetForHwnd(window,FALSE,&target);
    }
    void removeWave() {
        if (target && waveStart) {
            target->SetRoot(nullptr);
            compositor->Commit();
        }
        waveStart=0;
    }
    void resize(int w,int h) {
        removeWave();
        context->SetTarget(nullptr);
        buffer.Reset();
        if (!swap) {
            // The search field is a native child HWND. Use a windowed blit
            // swap chain so text editing and IMEs can draw over the map.
            DXGI_SWAP_CHAIN_DESC1 desc{};
            desc.Width=w; desc.Height=h;
            desc.Format=pixelFormat;
            desc.SampleDesc.Count=1;
            desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
            desc.BufferCount=2;
            desc.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
            desc.AlphaMode=DXGI_ALPHA_MODE_IGNORE;
            require(dxgi->CreateSwapChainForHwnd(d3d.Get(),window,&desc,nullptr,nullptr,&swap));
            dxgi->MakeWindowAssociation(window,DXGI_MWA_NO_ALT_ENTER);
        } else require(swap->ResizeBuffers(0,w,h,DXGI_FORMAT_UNKNOWN,0));
        ComPtr<IDXGISurface> surface;
        require(swap->GetBuffer(0,IID_PPV_ARGS(&surface)));
        require(context->CreateBitmapFromDxgiSurface(surface.Get(),properties(D2D1_ALPHA_MODE_IGNORE),&buffer));
        context->SetTarget(buffer.Get());
        width=w; height=h;
    }

    // One static glow texture and one soft radial shutter. DirectComposition
    // runs the whole breath at display cadence, independent of scan counters.
    ComPtr<IDCompositionSurface> texture(UINT size,bool mask) {
        ComPtr<IDCompositionSurface> result;
        ComPtr<IDXGISurface> surface;
        ComPtr<ID2D1Bitmap1> targetBitmap;
        require(compositor->CreateSurface(size,size,pixelFormat,DXGI_ALPHA_MODE_PREMULTIPLIED,&result));
        POINT origin{};
        require(result->BeginDraw(nullptr,IID_PPV_ARGS(&surface),&origin));
        try {
            require(context->CreateBitmapFromDxgiSurface(surface.Get(),
                    properties(D2D1_ALPHA_MODE_PREMULTIPLIED),&targetBitmap));
            context->SetTarget(targetBitmap.Get());
            context->SetDpi(96,96);
            context->SetTransform(D2D1::Matrix3x2F::Translation(float(origin.x),float(origin.y)));
            Canvas canvas(factory.Get(),context.Get(),fonts,cache,1,false);
            context->BeginDraw();
            canvas.save();
            canvas.clip({0,0,double(size),double(size)});
            context->Clear(rgba(0,0));
            if (mask) {
                double r=size/3.2;
                canvas.reveal({size*.5,size*.5},r*ScanWave::softStart,r,1);
            } else {
                context->DrawBitmap(cache[1].bitmap.Get(),D2D1::RectF(0,0,float(size),float(size)),
                                    1,D2D1_INTERPOLATION_MODE_LINEAR);
            }
            canvas.restore();
            require(context->EndDraw());
            context->SetTarget(buffer.Get());
        } catch (...) {
            context->SetTarget(buffer.Get());
            result->EndDraw();
            throw;
        }
        require(result->EndDraw());
        return result;
    }
    void installWave(const Interface& ui,double scale) {
        double r=ui.radius*scale;
        double phase=std::max(0.,now()-ui.scanOrigin);
        ComPtr<IDCompositionVisual> root;
        require(compositor->CreateVisual(&root));
        require(root->SetOffsetX(float(ui.center.x*scale-r)));
        require(root->SetOffsetY(float(ui.center.y*scale-r)));
        ComPtr<IDCompositionRectangleClip> disk;
        require(compositor->CreateRectangleClip(&disk));
        float a=float(std::min(r*.92,r-18.5*scale));
        require(disk->SetLeft(float(r)-a)); require(disk->SetTop(float(r)-a));
        require(disk->SetRight(float(r)+a)); require(disk->SetBottom(float(r)+a));
        require(disk->SetTopLeftRadiusX(a)); require(disk->SetTopLeftRadiusY(a));
        require(disk->SetTopRightRadiusX(a)); require(disk->SetTopRightRadiusY(a));
        require(disk->SetBottomLeftRadiusX(a)); require(disk->SetBottomLeftRadiusY(a));
        require(disk->SetBottomRightRadiusX(a)); require(disk->SetBottomRightRadiusY(a));
        require(root->SetClip(disk.Get()));
        auto cycle=[&](auto value) {
            ComPtr<IDCompositionAnimation> animation;
            require(compositor->CreateAnimation(&animation));
            constexpr double dt=ScanWave::period/96;
            double prior=value(ScanWave::at(phase));
            for (int i=0;i<96;++i) {
                double next=value(ScanWave::at(phase+(i+1)*dt));
                require(animation->AddCubic(i*dt,float(prior),float((next-prior)/dt),0,0));
                prior=next;
            }
            require(animation->AddRepeat(ScanWave::period,ScanWave::period));
            return animation;
        };
        for (bool mask:{false,true}) {
            double extent=mask?3.2*r:2*r+4*scale;
            UINT size=UINT(std::min(2048.,std::ceil(extent)));
            auto pixels=texture(size,mask);
            ComPtr<IDCompositionVisual> visual;
            require(compositor->CreateVisual(&visual));
            require(visual->SetContent(pixels.Get()));
            require(visual->SetOffsetX(float(r-size*.5)));
            require(visual->SetOffsetY(float(r-size*.5)));
            ComPtr<IDCompositionScaleTransform> transform;
            require(compositor->CreateScaleTransform(&transform));
            require(transform->SetCenterX(size*.5f)); require(transform->SetCenterY(size*.5f));
            auto motion=cycle([&](ScanWave v){return v.scale*(mask?v.edge:1)*extent/size;});
            require(transform->SetScaleX(motion.Get())); require(transform->SetScaleY(motion.Get()));
            require(visual->SetTransform(transform.Get()));
            if (!mask) {
                ComPtr<IDCompositionEffectGroup> effect;
                require(compositor->CreateEffectGroup(&effect));
                auto light=cycle([](ScanWave v){return v.light;});
                require(effect->SetOpacity(light.Get()));
                require(visual->SetEffect(effect.Get()));
            }
            require(root->AddVisual(visual.Get(),FALSE,nullptr));
        }
        require(target->SetRoot(root.Get()));
        require(compositor->Commit());
        waveStart=ui.scanOrigin;
    }
    void draw(Interface& ui,double scale,int hot,bool resizing) {
        RECT client{};
        GetClientRect(window,&client);
        if (!client.right || !client.bottom) return;
        if (client.right!=width || client.bottom!=height) resize(client.right,client.bottom);
        if (!ui.scanFinished && !resizing) {
            if (ui.page==Page::Map) { for (int i=0;i<3;++i) cache[i].bitmap.Reset(); }
            else cache[3].bitmap.Reset();
        }
        ui.scanComposited=target && ui.page==Page::Scanning && !ui.reduceMotion && !resizing;
        if (!ui.scanComposited) removeWave();
        context->SetTransform(D2D1::Matrix3x2F::Identity());
        context->SetDpi(float(96*scale),float(96*scale));
        context->BeginDraw();
        Canvas canvas(factory.Get(),context.Get(),fonts,cache,scale,resizing);
        ui.draw(canvas,width/scale,height/scale);
        caption(canvas,width/scale,hot,IsZoomed(window));
        require(context->EndDraw());
        if (ui.scanComposited && waveStart!=ui.scanOrigin && cache[1].bitmap) {
            try { installWave(ui,scale); }
            catch (const std::exception&) {
                // Older drivers may not expose composition surfaces. Draw
                // the same wave with the cached Direct2D bitmap instead.
                target.Reset();
                ui.scanComposited=false;
                draw(ui,scale,hot,resizing);
                return;
            }
        }
        require(swap->Present(0,0));
    }
};

Renderer::Renderer(HWND window):state(std::make_unique<State>(window)) {}
Renderer::~Renderer()=default;
void Renderer::pause() { state->removeWave(); }
void Renderer::paint(Interface& ui,double scale,int hot,bool resizing) {
    try { state->draw(ui,scale,hot,resizing); }
    catch (const std::exception&) {
        // Recreate all device-dependent caches after GPU reset or removal.
        auto window=state->window;
        state.reset();
        state=std::make_unique<State>(window);
        state->draw(ui,scale,hot,resizing);
    }
}
} // namespace orbit

#ifdef ORBIT_TEST
namespace orbit {
// Exercise the real GPU renderer with a synthetic tree, without grabbing
// anything from the desktop or writing any paths from a user's scan.
void Renderer::capture(Interface& ui,int w,int h,const wchar_t* name) {
    auto& s=*state;
    auto dc=s.context.Get();
    auto size=D2D1::SizeU(w,h);
    auto format=D2D1::PixelFormat(pixelFormat,D2D1_ALPHA_MODE_PREMULTIPLIED);
    auto target=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET,format);
    auto readable=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ|D2D1_BITMAP_OPTIONS_CANNOT_DRAW,format);
    ComPtr<ID2D1Bitmap1> frame,cpu;
    require(dc->CreateBitmap(size,nullptr,0,target,&frame));
    require(dc->CreateBitmap(size,nullptr,0,readable,&cpu));
    dc->SetTarget(frame.Get());
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    dc->SetDpi(96,96);
    dc->BeginDraw();
    Canvas canvas(s.factory.Get(),dc,s.fonts,s.cache,1,false);
    ui.scanComposited=false;
    ui.draw(canvas,w,h);
    caption(canvas,w,-1,false);
    require(dc->EndDraw());
    dc->SetTarget(s.buffer.Get());
    require(cpu->CopyFromBitmap(nullptr,frame.Get(),nullptr));

    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> png;
    require(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic)));
    require(wic->CreateStream(&stream));
    require(stream->InitializeFromFilename(name,GENERIC_WRITE));
    require(wic->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder));
    require(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache));
    require(encoder->CreateNewFrame(&png,nullptr));
    require(png->Initialize(nullptr));
    require(png->SetSize(w,h));
    auto pixel=GUID_WICPixelFormat32bppBGRA;
    require(png->SetPixelFormat(&pixel));
    if (pixel!=GUID_WICPixelFormat32bppBGRA) throw std::runtime_error("Unsupported screenshot format");
    D2D1_MAPPED_RECT data{};
    require(cpu->Map(D2D1_MAP_OPTIONS_READ,&data));
    require(png->WritePixels(h,data.pitch,data.pitch*h,data.bits));
    require(cpu->Unmap());
    require(png->Commit()); require(encoder->Commit());
}
} // namespace orbit
#endif
