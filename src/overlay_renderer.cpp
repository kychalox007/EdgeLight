#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellscalingapi.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>
#include "overlay_renderer.h"
#include "overlay_math.h"

namespace screenlight {
namespace {
constexpr wchar_t ClassName[]=L"EdgeLight.Overlay.1";
HINSTANCE app=nullptr;
HWND ownerWindow=nullptr;
UINT rebuildEvent=0;
light::Settings options;
double opacity=0, targetOpacity=0;
ULONGLONG lastTick=0;
bool classRegistered=false;

struct Display {
    RECT work{};
    int border=0, corner=0, extent=0, dpi=96, radius=0, feather=0;
    double hover=0;
    POINT cursor{};
};
struct Strip {
    HWND window=nullptr;
    HDC dc=nullptr;
    HBITMAP bitmap=nullptr;
    HGDIOBJ previousBitmap=nullptr;
    std::uint32_t* pixels=nullptr;
    std::vector<std::uint32_t> base;
    light::RectI tile{};
    std::size_t display=0;
    int width=0, height=0, lastAlpha=-1;
    bool dirty=true, hadHole=false;
    light::RectI lastHole{};
    POINT lastCursor{};
    double lastHover=-1;
    ~Strip() {
        if(window) DestroyWindow(window);
        if(dc && previousBitmap) SelectObject(dc,previousBitmap);
        if(bitmap) DeleteObject(bitmap);
        if(dc) DeleteDC(dc);
    }
};
std::vector<Display> displays;
std::vector<std::unique_ptr<Strip>> strips;

double Approach(double value,double target,double step) {
    if(value<target) return std::min(target,value+step);
    return std::max(target,value-step);
}
int Dip(int value,int dpi) { return MulDiv(value,dpi,96); }
bool Empty(light::RectI r) { return r.left>=r.right || r.top>=r.bottom; }
light::RectI Intersect(light::RectI a,light::RectI b) {
    return {std::max(a.left,b.left),std::max(a.top,b.top),std::min(a.right,b.right),std::min(a.bottom,b.bottom)};
}
LRESULT CALLBACK WindowProc(HWND window,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_NCHITTEST) return HTTRANSPARENT;
    if(msg==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if(msg==WM_DPICHANGED) { if(ownerWindow) PostMessageW(ownerWindow,rebuildEvent,0,0); return 0; }
    if(msg==WM_ERASEBKGND) return 1;
    if(msg==WM_PAINT) { ValidateRect(window,nullptr); return 0; }
    return DefWindowProcW(window,msg,wp,lp);
}
void Clear() {
    strips.clear(); displays.clear();
}
void BasePixels(Strip& strip) {
    const auto& display=displays[strip.display];
    auto tint=options; tint.brightness=100;
    auto color=light::LightColor(tint);
    int width=display.work.right-display.work.left;
    int height=display.work.bottom-display.work.top;
    for(int y=0;y<strip.height;++y) for(int x=0;x<strip.width;++x) {
        auto alpha=light::FrameAlpha(x+strip.tile.left,y+strip.tile.top,width,height,
            display.border,display.corner,options.brightness);
        strip.base[static_cast<std::size_t>(y)*strip.width+x]=light::PremultipliedPixel(color.r,color.g,color.b,alpha);
    }
    strip.dirty=true;
}
void RestoreRectangle(Strip& strip,light::RectI r) {
    r=Intersect(r,{0,0,strip.width,strip.height});
    if(Empty(r)) return;
    for(int y=r.top;y<r.bottom;++y) {
        auto offset=static_cast<std::size_t>(y)*strip.width+r.left;
        std::memcpy(strip.pixels+offset,strip.base.data()+offset,static_cast<std::size_t>(r.right-r.left)*sizeof(std::uint32_t));
    }
}
std::uint32_t ScalePixel(std::uint32_t pixel,unsigned factor) {
    if(factor==255) return pixel;
    if(factor==0) return 0;
    std::uint32_t result=0;
    for(unsigned shift:{0u,8u,16u,24u}) result|=((((pixel>>shift)&255u)*factor+127u)/255u)<<shift;
    return result;
}
bool Render(Strip& strip,bool force=false) {
    const auto& display=displays[strip.display];
    light::RectI hole{};
    if(display.hover>0) {
        int radius=display.radius+display.feather;
        hole=Intersect({display.cursor.x-radius-strip.tile.left,display.cursor.y-radius-strip.tile.top,
            display.cursor.x+radius+1-strip.tile.left,display.cursor.y+radius+1-strip.tile.top},
            {0,0,strip.width,strip.height});
    }
    bool hasHole=display.hover>0 && !Empty(hole);
    bool holeChanged=hasHole!=strip.hadHole || (hasHole &&
        (display.cursor.x!=strip.lastCursor.x || display.cursor.y!=strip.lastCursor.y || display.hover!=strip.lastHover));
    bool pixelsChanged=strip.dirty || holeChanged;
    if(pixelsChanged) {
        if(strip.dirty) std::memcpy(strip.pixels,strip.base.data(),strip.base.size()*sizeof(std::uint32_t));
        else if(strip.hadHole) RestoreRectangle(strip,strip.lastHole);
        if(hasHole) for(int y=hole.top;y<hole.bottom;++y) for(int x=hole.left;x<hole.right;++x) {
            auto index=static_cast<std::size_t>(y)*strip.width+x;
            auto factor=light::HoverAlpha(x+strip.tile.left,y+strip.tile.top,display.cursor.x,display.cursor.y,
                display.radius,display.feather,display.hover);
            strip.pixels[index]=ScalePixel(strip.base[index],factor);
        }
        strip.lastHole=hole; strip.hadHole=hasHole;
        strip.lastCursor=display.cursor; strip.lastHover=display.hover; strip.dirty=false;
    }
    int alpha=std::clamp(static_cast<int>(opacity*255+0.5),0,255);
    if(!force && !pixelsChanged && alpha==strip.lastAlpha) return true;
    POINT destination{display.work.left+strip.tile.left,display.work.top+strip.tile.top}, source{0,0};
    SIZE size{strip.width,strip.height};
    BLENDFUNCTION blend{AC_SRC_OVER,0,static_cast<BYTE>(alpha),AC_SRC_ALPHA};
    bool ok=UpdateLayeredWindow(strip.window,nullptr,&destination,&size,strip.dc,&source,0,&blend,ULW_ALPHA)!=FALSE;
    if(ok) strip.lastAlpha=alpha;
    else strip.dirty=true;
    return ok;
}
bool MakeStrip(std::size_t displayIndex,light::RectI tile) {
    if(Empty(tile)) return true;
    auto strip=std::make_unique<Strip>();
    strip->tile=tile; strip->display=displayIndex;
    strip->width=tile.right-tile.left; strip->height=tile.bottom-tile.top;
    const auto& display=displays[displayIndex];
    strip->window=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST,
        ClassName,L"EdgeLight soft light",WS_POPUP,display.work.left+tile.left,display.work.top+tile.top,
        strip->width,strip->height,ownerWindow,nullptr,app,nullptr);
    if(!strip->window) return false;
    BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=strip->width; info.bmiHeader.biHeight=-strip->height;
    info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32; info.bmiHeader.biCompression=BI_RGB;
    strip->dc=CreateCompatibleDC(nullptr);
    if(!strip->dc) return false;
    void* pixels=nullptr;
    strip->bitmap=CreateDIBSection(strip->dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(!strip->bitmap || !pixels) return false;
    strip->pixels=static_cast<std::uint32_t*>(pixels);
    strip->previousBitmap=SelectObject(strip->dc,strip->bitmap);
    strip->base.resize(static_cast<std::size_t>(strip->width)*strip->height);
    BasePixels(*strip);
    if(!Render(*strip,true)) return false;
    strips.push_back(std::move(strip)); return true;
}
BOOL CALLBACK AddDisplay(HMONITOR monitor,HDC,LPRECT,LPARAM argument) {
    auto success=reinterpret_cast<bool*>(argument);
    MONITORINFO info{}; info.cbSize=sizeof(info);
    if(!GetMonitorInfoW(monitor,&info)) { *success=false; return FALSE; }
    if(!options.allMonitors && !(info.dwFlags&MONITORINFOF_PRIMARY)) return TRUE;
    Display display; display.work=info.rcWork;
    int width=info.rcWork.right-info.rcWork.left, height=info.rcWork.bottom-info.rcWork.top;
    if(width<4 || height<4) return TRUE;
    UINT x=96,y=96;
    if(SUCCEEDED(GetDpiForMonitor(monitor,MDT_EFFECTIVE_DPI,&x,&y))) display.dpi=static_cast<int>(x);
    display.border=light::BorderPixels(width,height,options.widthPercent);
    display.corner=std::min(Dip(24,display.dpi),std::max(1,std::min(width,height)/8));
    display.extent=std::min(display.border+display.corner,(std::min(width,height)-1)/2);
    display.radius=std::max(Dip(96,display.dpi),display.border+Dip(64,display.dpi));
    display.feather=Dip(40,display.dpi);
    displays.push_back(display);
    auto index=displays.size()-1;
    for(auto tile:light::OverlayTiles(width,height,display.extent)) {
        if(!MakeStrip(index,tile)) { *success=false; return FALSE; }
    }
    return TRUE;
}
bool Rebuild() {
    auto previous=displays;
    Clear();
    bool success=true;
    EnumDisplayMonitors(nullptr,nullptr,AddDisplay,reinterpret_cast<LPARAM>(&success));
    if(!success || strips.empty()) { Clear(); opacity=targetOpacity=0; return false; }
    for(auto& display:displays) {
        auto old=std::find_if(previous.begin(),previous.end(),[&](const Display& candidate) { return EqualRect(&display.work,&candidate.work)!=FALSE; });
        if(old!=previous.end()) { display.hover=old->hover; display.cursor=old->cursor; }
    }
    lastTick=GetTickCount64();
    Tick();
    for(auto& strip:strips) SetWindowPos(strip->window,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
    return true;
}
}

bool Begin(HINSTANCE instance,HWND owner,UINT rebuildMessage,const light::Settings& settings) {
    app=instance; ownerWindow=owner; rebuildEvent=rebuildMessage; options=light::Normalize(settings);
    if(!classRegistered) {
        WNDCLASSEXW cls{}; cls.cbSize=sizeof(cls); cls.hInstance=app;
        cls.lpszClassName=ClassName; cls.lpfnWndProc=WindowProc;
        classRegistered=RegisterClassExW(&cls)!=0;
        if(!classRegistered) return false;
    }
    bool existing=!strips.empty();
    if(!existing) opacity=0;
    targetOpacity=1;
    if(!Rebuild()) return false;
    Tick(); return true;
}
void Update(const light::Settings& settings) {
    auto normalized=light::Normalize(settings);
    bool geometry=normalized.widthPercent!=options.widthPercent || normalized.allMonitors!=options.allMonitors;
    bool color=normalized.brightness!=options.brightness || normalized.tone!=options.tone;
    options=normalized;
    if(strips.empty()) return;
    if(geometry) Rebuild();
    else if(color) for(auto& strip:strips) BasePixels(*strip);
    Tick();
}
void Stop() { targetOpacity=0; }
bool Exists() { return !strips.empty(); }
void Tick() {
    if(strips.empty()) return;
    ULONGLONG now=GetTickCount64();
    double seconds=lastTick?std::clamp((now-lastTick)/1000.0,0.001,0.05):0.016;
    lastTick=now;
    opacity=Approach(opacity,targetOpacity,seconds/0.16);
    if(opacity==0 && targetOpacity==0) { Clear(); return; }
    POINT cursor{}; bool valid=GetCursorPos(&cursor)!=FALSE;
    for(auto& display:displays) {
        POINT local{cursor.x-display.work.left,cursor.y-display.work.top};
        int width=display.work.right-display.work.left,height=display.work.bottom-display.work.top;
        bool pointerNear=valid && options.hideUnderCursor && light::NearFrame(local.x,local.y,width,height,display.extent,Dip(56,display.dpi));
        if(pointerNear) display.cursor=local;
        bool onLight=pointerNear && light::FrameAlpha(local.x,local.y,width,height,display.border,display.corner,100)>0;
        display.hover=onLight?1:Approach(display.hover,pointerNear?1:0,seconds/(pointerNear?0.06:0.22));
    }
    for(auto& strip:strips) Render(*strip);
}
void Shutdown() {
    Clear(); opacity=targetOpacity=0; lastTick=0;
}
}
