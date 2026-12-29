#pragma once
#include "Windows.hpp"

namespace orbit {
class Renderer {
    struct State;
    std::unique_ptr<State> state;
public:
    explicit Renderer(HWND window);
    ~Renderer();
    void paint(Interface& ui,double scale,int captionHover,bool resizing=false);
    void pause();
#ifdef ORBIT_TEST
    void capture(Interface& ui,int w,int h,const wchar_t* name);
#endif
};
} // namespace orbit
