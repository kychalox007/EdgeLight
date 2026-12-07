#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {
constexpr wchar_t OwnerClass[]=L"EdgeLight.Owner.1";
constexpr wchar_t OverlayClass[]=L"EdgeLight.Overlay.1";
constexpr COLORREF TargetColor=RGB(18,50,80);
int mouseDownCount=0;

void Pump() { MSG msg{}; while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); } }
template<typename Predicate> bool Until(Predicate predicate,DWORD timeout=5000) {
    ULONGLONG start=GetTickCount64();
    do { Pump(); if(predicate()) return true; Sleep(15); } while(GetTickCount64()-start<timeout);
    return false;
}
void Pause(DWORD ms) { ULONGLONG start=GetTickCount64(); Until([&]{ return GetTickCount64()-start>=ms; },ms+100); }
bool Check(bool condition,const char* description) { std::printf("%s: %s\n",condition?"PASS":"FAIL",description); std::fflush(stdout); return condition; }
struct Windows { DWORD pid; const wchar_t* name; std::vector<HWND> handles; };
BOOL CALLBACK Collect(HWND hwnd,LPARAM data) {
    auto& result=*reinterpret_cast<Windows*>(data); DWORD pid=0; GetWindowThreadProcessId(hwnd,&pid);
    wchar_t name[128]{}; GetClassNameW(hwnd,name,128);
    if((!result.pid||pid==result.pid)&&lstrcmpW(name,result.name)==0) result.handles.push_back(hwnd);
    return TRUE;
}
std::vector<HWND> Find(const wchar_t* name,DWORD pid=0) { Windows value{pid,name,{}}; EnumWindows(Collect,reinterpret_cast<LPARAM>(&value)); return value.handles; }
struct Child {
    PROCESS_INFORMATION process{}; HWND owner=nullptr;
    bool Launch(const std::wstring& executable) {
        std::wstring command=L"\""+executable+L"\" --background"; STARTUPINFOW startup{}; startup.cb=sizeof(startup);
        return CreateProcessW(executable.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&process)!=FALSE;
    }
    ~Child() {
        if(!process.hProcess) return;
        if(WaitForSingleObject(process.hProcess,0)==WAIT_TIMEOUT) {
            if(owner&&IsWindow(owner)) PostMessageW(owner,WM_CLOSE,0,0);
            if(!Until([&]{ return WaitForSingleObject(process.hProcess,0)==WAIT_OBJECT_0; })) { TerminateProcess(process.hProcess,2); WaitForSingleObject(process.hProcess,5000); }
        }
        CloseHandle(process.hThread); CloseHandle(process.hProcess);
    }
};
struct CursorRestore { POINT old{}; bool saved=GetCursorPos(&old)!=FALSE; ~CursorRestore(){if(saved) SetCursorPos(old.x,old.y);} };
struct WorkRestore { RECT old{}; bool changed=false; ~WorkRestore(){if(changed) SystemParametersInfoW(SPI_SETWORKAREA,0,&old,SPIF_SENDCHANGE);} };
struct WindowRestore { HWND hwnd=nullptr; ~WindowRestore(){if(hwnd) DestroyWindow(hwnd);} };

LRESULT CALLBACK TargetProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_LBUTTONDOWN) { ++mouseDownCount; return 0; }
    if(msg==WM_PAINT) {
        PAINTSTRUCT ps{}; HDC dc=BeginPaint(hwnd,&ps); RECT r{}; GetClientRect(hwnd,&r); HBRUSH b=CreateSolidBrush(TargetColor);
        FillRect(dc,&r,b); DeleteObject(b); EndPaint(hwnd,&ps); return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
COLORREF Pixel(POINT p) { HDC dc=GetDC(nullptr); COLORREF c=GetPixel(dc,p.x,p.y); ReleaseDC(nullptr,dc); return c; }
int Distance(COLORREF a,COLORREF b) { return std::abs(int(GetRValue(a))-int(GetRValue(b)))+std::abs(int(GetGValue(a))-int(GetGValue(b)))+std::abs(int(GetBValue(a))-int(GetBValue(b))); }
bool Contains(const RECT& r,POINT p) { return p.x>=r.left&&p.x<r.right&&p.y>=r.top&&p.y<r.bottom; }
bool SameRect(const RECT& a,const RECT& b) { return EqualRect(&a,&b)!=FALSE; }

bool Screenshot(const wchar_t* file,const RECT& area) {
    const int width=area.right-area.left,height=area.bottom-area.top;
    HDC screen=GetDC(nullptr),memory=CreateCompatibleDC(screen); BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth=width; info.bmiHeader.biHeight=-height;
    info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32; info.bmiHeader.biCompression=BI_RGB;
    void* pixels=nullptr; HBITMAP bitmap=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(!bitmap) { DeleteDC(memory); ReleaseDC(nullptr,screen); return false; }
    HGDIOBJ previous=SelectObject(memory,bitmap); bool ok=BitBlt(memory,0,0,width,height,screen,area.left,area.top,SRCCOPY|CAPTUREBLT)!=FALSE;
    GdiFlush();
    if(ok) {
        BITMAPFILEHEADER header{}; header.bfType=0x4d42; header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER);
        DWORD size=static_cast<DWORD>(width*height*4); header.bfSize=header.bfOffBits+size;
        HANDLE output=CreateFileW(file,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(output==INVALID_HANDLE_VALUE) ok=false;
        else { DWORD written=0; ok=WriteFile(output,&header,sizeof(header),&written,nullptr)&&WriteFile(output,&info.bmiHeader,sizeof(BITMAPINFOHEADER),&written,nullptr)&&WriteFile(output,pixels,size,&written,nullptr); CloseHandle(output); }
    }
    SelectObject(memory,previous); DeleteObject(bitmap); DeleteDC(memory); ReleaseDC(nullptr,screen); return ok;
}

bool Click(POINT p) {
    const int left=GetSystemMetrics(SM_XVIRTUALSCREEN),top=GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int width=GetSystemMetrics(SM_CXVIRTUALSCREEN),height=GetSystemMetrics(SM_CYVIRTUALSCREEN);
    INPUT input[3]{}; for(auto& item:input) item.type=INPUT_MOUSE;
    input[0].mi.dx=MulDiv(p.x-left,65535,std::max(1,width-1)); input[0].mi.dy=MulDiv(p.y-top,65535,std::max(1,height-1));
    input[0].mi.dwFlags=MOUSEEVENTF_MOVE|MOUSEEVENTF_ABSOLUTE|MOUSEEVENTF_VIRTUALDESK;
    input[1].mi.dwFlags=MOUSEEVENTF_LEFTDOWN; input[2].mi.dwFlags=MOUSEEVENTF_LEFTUP;
    return SendInput(3,input,sizeof(INPUT))==3;
}
}

int wmain(int argc,wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(!Check(Find(OwnerClass).empty(),"no pre-existing EdgeLight instance")) return 1;
    CursorRestore restoreCursor;
    HMONITOR monitor=MonitorFromPoint(POINT{0,0},MONITOR_DEFAULTTOPRIMARY); MONITORINFO primary{}; primary.cbSize=sizeof(primary);
    if(!Check(GetMonitorInfoW(monitor,&primary)!=FALSE,"primary monitor and work area available")) return 1;
    WorkRestore restoreWork; restoreWork.old=primary.rcWork;
    // Reserve a taskbar-sized band on headless desktops that have no taskbar.
    if(SameRect(primary.rcWork,primary.rcMonitor)) {
        RECT work=primary.rcWork; work.bottom-=48;
        restoreWork.changed=SystemParametersInfoW(SPI_SETWORKAREA,0,&work,SPIF_SENDCHANGE)!=FALSE;
        GetMonitorInfoW(monitor,&primary);
        std::printf("INFO: taskbar band emulation %s\n",primary.rcWork.bottom<primary.rcMonitor.bottom?"available":"unavailable");
    }
    const RECT work=primary.rcWork; POINT center{(work.left+work.right)/2,(work.top+work.bottom)/2}; SetCursorPos(center.x,center.y);
    WNDCLASSEXW cls{}; cls.cbSize=sizeof(cls); cls.hInstance=GetModuleHandleW(nullptr); cls.lpfnWndProc=TargetProc; cls.lpszClassName=L"EdgeLight.Test.Underlying.1";
    RegisterClassExW(&cls); WindowRestore target;
    target.hwnd=CreateWindowExW(0,cls.lpszClassName,L"Underlying click target",WS_POPUP|WS_VISIBLE,work.left,work.top,work.right-work.left,work.bottom-work.top,nullptr,nullptr,cls.hInstance,nullptr);
    if(!Check(target.hwnd!=nullptr,"create instrumented underlying window")) return 1;
    SetForegroundWindow(target.hwnd); UpdateWindow(target.hwnd);
    if(!Check(Until([&]{return GetForegroundWindow()==target.hwnd;}),"underlying window takes foreground")) return 1;
    if(!Check(Until([&]{return Distance(Pixel(center),TargetColor)<8;}),"underlying window is painted")) return 1;

    wchar_t path[32768]{}; DWORD length=GetFullPathNameW(argc>1?argv[1]:L"dist\\EdgeLight.exe",32768,path,nullptr);
    if(!Check(length>0&&length<32768,"resolve executable path")) return 1;
    Child app;
    if(!Check(app.Launch(path),"launch background app")) return 1;
    if(!Check(Until([&]{auto windows=Find(OwnerClass,app.process.dwProcessId);if(windows.size()!=1)return false;app.owner=windows.front();return true;}),"one owner created")) return 1;
    if(!Check(Find(OverlayClass,app.process.dwProcessId).empty(),"background startup creates no overlays")) return 1;
    PostMessageW(app.owner,WM_HOTKEY,1,0);
    std::vector<HWND> overlays;
    if(!Check(Until([&]{overlays=Find(OverlayClass,app.process.dwProcessId);return overlays.size()==4;}),"toggle creates four edge strips")) return 1;
    Pause(350);
    constexpr LONG_PTR required=WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST;
    HWND leftStrip=nullptr;
    for(HWND window:overlays) {
        if(!Check((GetWindowLongPtrW(window,GWL_EXSTYLE)&required)==required,"strip has passthrough and nonactivation styles")) return 1;
        RECT bounds{}; GetWindowRect(window,&bounds);
        if(!Check(bounds.left>=work.left&&bounds.top>=work.top&&bounds.right<=work.right&&bounds.bottom<=work.bottom,"strip stays inside monitor work area")) return 1;
        if(!Check(!Contains(bounds,center),"screen center has no overlay window bounds")) return 1;
        const int width=bounds.right-bounds.left,height=bounds.bottom-bounds.top;
        if(!Check(width>0&&height>0&&(width<=(work.right-work.left)/3||height<=(work.bottom-work.top)/3),"overlay occupies only an edge strip")) return 1;
        if(bounds.left==work.left&&bounds.right<work.right&&Contains(bounds,POINT{bounds.left,(work.top+work.bottom)/2})) leftStrip=window;
    }
    if(!Check(leftStrip!=nullptr,"left strip is identifiable")) return 1;
    RECT leftBounds{}; GetWindowRect(leftStrip,&leftBounds);
    POINT edge{work.left+std::min(10,std::max(1,static_cast<int>((leftBounds.right-leftBounds.left)/2))),center.y};
    POINT opposite{work.right-1-(edge.x-work.left),center.y};
    if(!Check(Distance(Pixel(center),TargetColor)<8,"illumination never covers center pixels")) return 1;
    COLORREF illuminated=Pixel(edge),farEdge=Pixel(opposite);
    std::printf("INFO: edge RGB %u,%u,%u; target RGB %u,%u,%u\n",GetRValue(illuminated),GetGValue(illuminated),GetBValue(illuminated),GetRValue(TargetColor),GetGValue(TargetColor),GetBValue(TargetColor));
    if(!Check(Distance(illuminated,TargetColor)>30,"visible frame changes edge pixels")) return 1;
    Check(Screenshot(L"build\\wine-overlay-before.bmp",primary.rcMonitor),"capture illuminated frame screenshot");
    SetForegroundWindow(target.hwnd); Pause(50);
    int before=mouseDownCount;
    if(!Check(Click(edge),"SendInput injects actual mouse click on frame")) return 1;
    if(!Check(Until([&]{return mouseDownCount==before+1;}),"underlying window receives actual edge click")) return 1;
    if(!Check(GetForegroundWindow()==target.hwnd,"edge click leaves underlying foreground unchanged")) return 1;
    if(!Check(Until([&]{return Distance(Pixel(edge),TargetColor)<8;}),"hover makes local edge pixels transparent")) return 1;
    if(!Check(Distance(Pixel(opposite),farEdge)<15,"opposite edge stays illuminated during hover")) return 1;
    Check(Screenshot(L"build\\wine-overlay-hover.bmp",primary.rcMonitor),"capture local cursor gap screenshot");
    SetCursorPos(center.x,center.y);
    if(!Check(Until([&]{return Distance(Pixel(edge),illuminated)<15;}),"edge pixels return after cursor leaves")) return 1;
    if(primary.rcWork.bottom<primary.rcMonitor.bottom) {
        POINT taskbar{center.x,primary.rcMonitor.bottom-1};
        for(HWND window:overlays) { RECT bounds{}; GetWindowRect(window,&bounds); if(!Check(!Contains(bounds,taskbar),"taskbar band has no overlay bounds"))return 1; }
    } else std::printf("SKIP: taskbar exclusion needs a desktop with reserved work area\n");

    PostMessageW(app.owner,WM_HOTKEY,1,0);
    if(!Check(Until([&]{return Find(OverlayClass,app.process.dwProcessId).empty();}),"off fade completes and destroys all strips")) return 1;
    if(!Check(Distance(Pixel(edge),TargetColor)<8,"turning off restores edge pixels")) return 1;
    PostMessageW(app.owner,WM_HOTKEY,1,0);
    if(!Check(Until([&]{return Find(OverlayClass,app.process.dwProcessId).size()==4;}),"can reactivate after fade out")) return 1;
    Pause(350);
    if(!Check(Distance(Pixel(edge),TargetColor)>30,"reactivated edge visibly illuminates")) return 1;
    const DWORD gdiBefore=GetGuiResources(app.process.hProcess,GR_GDIOBJECTS);
    for(int iteration=0;iteration<20;++iteration) {
        PostMessageW(app.owner,WM_HOTKEY,1,0); Pause(20);
        if(!Check(Distance(Pixel(center),TargetColor)<8,"rapid toggle never covers center pixels")) return 1;
    }
    Pause(350);
    if(!Check(Find(OverlayClass,app.process.dwProcessId).size()==4&&Distance(Pixel(edge),TargetColor)>30,"rapid fade reversal settles into four visible strips")) return 1;
    for(int cycle=0;cycle<5;++cycle) {
        PostMessageW(app.owner,WM_HOTKEY,1,0);
        if(!Until([&]{return Find(OverlayClass,app.process.dwProcessId).empty();})) return 1;
        PostMessageW(app.owner,WM_HOTKEY,1,0);
        if(!Until([&]{return Find(OverlayClass,app.process.dwProcessId).size()==4;})) return 1;
        Pause(220);
    }
    const DWORD gdiAfter=GetGuiResources(app.process.hProcess,GR_GDIOBJECTS);
    std::printf("INFO: GDI objects before/after rapid and repeated fade cycles: %lu/%lu\n",gdiBefore,gdiAfter);
    if(gdiBefore&&gdiAfter) {
        if(!Check(gdiAfter<=gdiBefore+4,"repeated overlay lifecycles do not accumulate GDI objects")) return 1;
    } else std::printf("SKIP: runtime does not report GDI object count\n");
    Child second;
    if(!Check(second.Launch(path),"launch second instance")) return 1;
    if(!Check(Until([&]{return WaitForSingleObject(second.process.hProcess,0)==WAIT_OBJECT_0;}),"second instance hands off and exits")) return 1;
    if(!Check(Find(OwnerClass).size()==1,"only one application instance remains")) return 1;
    PostMessageW(app.owner,WM_CLOSE,0,0);
    if(!Check(Until([&]{return WaitForSingleObject(app.process.hProcess,0)==WAIT_OBJECT_0;}),"explicit exit terminates app")) return 1;
    if(!Check(Find(OverlayClass).empty()&&Find(OwnerClass).empty(),"exit removes all edge strips and owner")) return 1;
    std::puts("PASS: all per-pixel overlay interaction checks passed"); return 0;
}
