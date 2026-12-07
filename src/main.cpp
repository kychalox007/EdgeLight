#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <uxtheme.h>
#include <algorithm>
#include <string>
#include <vector>
#include "light_math.h"
#include "laptop_brightness.h"

namespace {
constexpr wchar_t OwnerClass[] = L"EdgeLight.Owner.1";
constexpr wchar_t SettingsClass[] = L"EdgeLight.Settings.1";
constexpr wchar_t OverlayClass[] = L"EdgeLight.Overlay.1";
constexpr UINT TrayMessage = WM_APP + 1, ShowSettingsMessage = WM_APP + 2, RebuildMessage = WM_APP + 3;
constexpr UINT CursorTimer = 1, SaveTimer = 2, TrayClickTimer = 3;
enum ControlId { ToggleId=100, BrightnessId, WidthId, WarmId, NeutralId, CoolId,
    HoverId, AllId, StartupId, HideId, ExitId, LaptopId };
constexpr COLORREF Background=RGB(22,24,29), Foreground=RGB(240,239,235), Muted=RGB(164,168,178);
HINSTANCE instance;
HWND owner=nullptr, panel=nullptr;
light::Settings settings;
bool active=false, trayAdded=false, startup=false, hotkeyToggle=false, hotkeySettings=false;
bool saveErrorShown=false;
ULONGLONG ignoreTrayReleaseUntil=0;
UINT taskbarCreated=0;
HICON appIcon=nullptr;
HBRUSH backgroundBrush=nullptr;
HFONT normalFont=nullptr, titleFont=nullptr, smallFont=nullptr;
double uiScale=1.0;
std::wstring configPath, exePath;
struct Overlay { HWND hwnd=nullptr; RECT bounds{}; HRGN base=nullptr; int border=0; int dpi=96; bool cut=false; POINT cursor{}; };
std::vector<Overlay> overlays;

int U(int n) { return static_cast<int>(n*uiScale+0.5); }
COLORREF LightColor() { auto c=light::LightColor(settings); return RGB(c.r,c.g,c.b); }
void Notice(const wchar_t* message) { MessageBoxW(panel?panel:owner,message,L"EdgeLight",MB_OK|MB_ICONINFORMATION); }
void Text(HDC dc, const wchar_t* text, RECT r, HFONT font, COLORREF color, UINT flags=DT_LEFT|DT_VCENTER|DT_SINGLELINE) {
    auto old=SelectObject(dc,font); SetBkMode(dc,TRANSPARENT); SetTextColor(dc,color);
    DrawTextW(dc,text,-1,&r,flags); SelectObject(dc,old);
}
RECT Box(int x,int y,int w,int h) { return RECT{U(x),U(y),U(x+w),U(y+h)}; }
void Rounded(HDC dc, RECT r, COLORREF color, int radius=12) {
    auto brush=CreateSolidBrush(color); auto oldBrush=SelectObject(dc,brush); auto oldPen=SelectObject(dc,GetStockObject(NULL_PEN));
    RoundRect(dc,r.left,r.top,r.right,r.bottom,U(radius),U(radius));
    SelectObject(dc,oldPen); SelectObject(dc,oldBrush); DeleteObject(brush);
}

std::wstring StartupCommand() { return L"\""+exePath+L"\" --background"; }
bool ReadStartup() {
    wchar_t value[32768]{}; DWORD size=sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",L"EdgeLight",RRF_RT_REG_SZ,nullptr,value,&size)==ERROR_SUCCESS
        && std::wstring(value)==StartupCommand();
}
bool WriteStartup(bool enabled) {
    HKEY key=nullptr;
    if(RegCreateKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS) return false;
    auto cmd=StartupCommand();
    LSTATUS result=enabled?RegSetValueExW(key,L"EdgeLight",0,REG_SZ,reinterpret_cast<const BYTE*>(cmd.c_str()),static_cast<DWORD>((cmd.size()+1)*sizeof(wchar_t))):RegDeleteValueW(key,L"EdgeLight");
    RegCloseKey(key); return result==ERROR_SUCCESS || (!enabled && result==ERROR_FILE_NOT_FOUND);
}
void LoadConfig() {
    PWSTR local=nullptr;
    if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData,KF_FLAG_CREATE,nullptr,&local))) {
        auto dir=std::wstring(local)+L"\\EdgeLight"; CoTaskMemFree(local);
        if(CreateDirectoryW(dir.c_str(),nullptr) || GetLastError()==ERROR_ALREADY_EXISTS) configPath=dir+L"\\settings.ini";
    }
    if(configPath.empty()) return;
    auto read=[](const wchar_t* name,int fallback) { return static_cast<int>(GetPrivateProfileIntW(L"Light",name,fallback,configPath.c_str())); };
    settings.brightness=read(L"Brightness",80); settings.widthPercent=read(L"Width",8); settings.tone=read(L"Tone",1);
    settings.allMonitors=read(L"AllMonitors",0)==1; settings.hideUnderCursor=read(L"HideUnderCursor",1)==1;
    settings.laptopBoost=read(L"LaptopBoost",0)==1;
    settings=light::Normalize(settings);
}
bool SaveConfig() {
    if(configPath.empty()) return false;
    std::string value="[Light]\r\nBrightness="+std::to_string(settings.brightness)+"\r\nWidth="+std::to_string(settings.widthPercent)+
        "\r\nTone="+std::to_string(settings.tone)+"\r\nAllMonitors="+(settings.allMonitors?"1":"0")+
        "\r\nHideUnderCursor="+(settings.hideUnderCursor?"1":"0")+
        "\r\nLaptopBoost="+(settings.laptopBoost?"1":"0")+"\r\n";
    auto temp=configPath+L".tmp"; HANDLE file=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE) return false;
    DWORD written=0; bool ok=WriteFile(file,value.data(),static_cast<DWORD>(value.size()),&written,nullptr) && written==value.size();
    if(ok) ok=FlushFileBuffers(file)!=FALSE; CloseHandle(file);
    if(ok) ok=MoveFileExW(temp.c_str(),configPath.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=FALSE;
    if(!ok) DeleteFileW(temp.c_str()); return ok;
}
void SaveChecked() {
    KillTimer(owner,SaveTimer);
    if(!SaveConfig() && !saveErrorShown) { saveErrorShown=true; Notice(L"Не удалось сохранить настройки в профиле Windows. Подсветка продолжит работать; настройки этого сеанса могут не сохраниться."); }
}

HICON MakeIcon() {
    constexpr int size=32;
    BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth=size; info.bmiHeader.biHeight=-size;
    info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32; info.bmiHeader.biCompression=BI_RGB;
    void* pixels=nullptr; HBITMAP color=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(!color || !pixels) return LoadIconW(nullptr,IDI_APPLICATION);
    auto p=static_cast<DWORD*>(pixels);
    for(int y=0;y<size;++y) for(int x=0;x<size;++x) {
        bool edge=x>=3&&x<29&&y>=3&&y<29&&(x<8||x>=24||y<8||y>=24);
        p[y*size+x]=edge?0xffffdfa0:0;
    }
    HBITMAP mask=CreateBitmap(size,size,1,1,nullptr); ICONINFO ii{}; ii.fIcon=TRUE; ii.hbmColor=color; ii.hbmMask=mask;
    HICON result=CreateIconIndirect(&ii); DeleteObject(color); DeleteObject(mask);
    return result?result:LoadIconW(nullptr,IDI_APPLICATION);
}
bool AddTray() {
    NOTIFYICONDATAW n{}; n.cbSize=sizeof(n); n.hWnd=owner; n.uID=1; n.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;
    n.uCallbackMessage=TrayMessage; n.hIcon=appIcon; lstrcpynW(n.szTip,L"EdgeLight — подсветка экрана",128);
    trayAdded=Shell_NotifyIconW(NIM_ADD,&n)!=FALSE;
    if(trayAdded) { n.uVersion=NOTIFYICON_VERSION_4; Shell_NotifyIconW(NIM_SETVERSION,&n); }
    return trayAdded;
}
void UpdateTray() {
    if(!trayAdded) return;
    NOTIFYICONDATAW n{}; n.cbSize=sizeof(n); n.hWnd=owner; n.uID=1; n.uFlags=NIF_TIP;
    lstrcpynW(n.szTip,active?L"EdgeLight — свет включён · Ctrl+Alt+L":L"EdgeLight — свет выключен · Ctrl+Alt+L",128);
    Shell_NotifyIconW(NIM_MODIFY,&n);
}

LRESULT CALLBACK OverlayProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_DPICHANGED) { PostMessageW(owner,RebuildMessage,0,0); return 0; }
    if(msg==WM_NCHITTEST) return HTTRANSPARENT;
    if(msg==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if(msg==WM_ERASEBKGND) return 1;
    if(msg==WM_PAINT) { PAINTSTRUCT ps{}; HDC dc=BeginPaint(hwnd,&ps); RECT r{}; GetClientRect(hwnd,&r); auto brush=CreateSolidBrush(LightColor()); FillRect(dc,&r,brush); DeleteObject(brush); EndPaint(hwnd,&ps); return 0; }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
void ClearOverlays() {
    for(auto& o:overlays) { if(o.hwnd) DestroyWindow(o.hwnd); if(o.base) DeleteObject(o.base); }
    overlays.clear();
}
void UpdateHover() {
    POINT screen{}; bool haveCursor=GetCursorPos(&screen)!=FALSE;
    for(auto& o:overlays) {
        POINT local{screen.x-o.bounds.left,screen.y-o.bounds.top};
        bool cut=settings.hideUnderCursor && haveCursor && PtInRegion(o.base,local.x,local.y);
        if(cut==o.cut && (!cut || (local.x==o.cursor.x && local.y==o.cursor.y))) continue;
        HRGN region=CreateRectRgn(0,0,0,0); if(!region) continue;
        CombineRgn(region,o.base,nullptr,RGN_COPY);
        if(cut) {
            int radius=light::HoverRadius(o.border,o.dpi);
            HRGN hole=CreateEllipticRgn(local.x-radius,local.y-radius,local.x+radius+1,local.y+radius+1);
            if(hole) { CombineRgn(region,region,hole,RGN_DIFF); DeleteObject(hole); }
        }
        if(!SetWindowRgn(o.hwnd,region,TRUE)) DeleteObject(region);
        o.cut=cut; o.cursor=local;
    }
}
void SetBaseRegion(Overlay& o) {
    int w=o.bounds.right-o.bounds.left,h=o.bounds.bottom-o.bounds.top;
    o.border=light::BorderPixels(w,h,settings.widthPercent);
    if(o.base) DeleteObject(o.base);
    o.base=CreateRectRgn(0,0,w,h);
    const int b=o.border, radius=std::max(2,MulDiv(36,o.dpi,96));
    HRGN hole=CreateRoundRectRgn(b,b,w-b,h-b,radius,radius);
    CombineRgn(o.base,o.base,hole,RGN_DIFF); DeleteObject(hole);
    HRGN copy=CreateRectRgn(0,0,0,0); CombineRgn(copy,o.base,nullptr,RGN_COPY);
    if(!SetWindowRgn(o.hwnd,copy,TRUE)) DeleteObject(copy);
    o.cut=false;
}
BOOL CALLBACK AddMonitor(HMONITOR monitor,HDC,LPRECT,LPARAM) {
    MONITORINFO info{}; info.cbSize=sizeof(info); if(!GetMonitorInfoW(monitor,&info)) return TRUE;
    if(!settings.allMonitors && !(info.dwFlags&MONITORINFOF_PRIMARY)) return TRUE;
    Overlay o; o.bounds=info.rcMonitor;
    o.hwnd=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST,
        OverlayClass,L"EdgeLight illumination",WS_POPUP,o.bounds.left,o.bounds.top,o.bounds.right-o.bounds.left,o.bounds.bottom-o.bounds.top,owner,nullptr,instance,nullptr);
    if(!o.hwnd) return TRUE;
    o.dpi=static_cast<int>(GetDpiForWindow(o.hwnd));
    SetLayeredWindowAttributes(o.hwnd,0,255,LWA_ALPHA); SetBaseRegion(o);
    overlays.push_back(o); return TRUE;
}
void RebuildOverlays() {
    ClearOverlays(); if(!active) return;
    EnumDisplayMonitors(nullptr,nullptr,AddMonitor,0);
    UpdateHover();
    for(auto& o:overlays) SetWindowPos(o.hwnd,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
    if(overlays.empty()) {
        active=false; KillTimer(owner,CursorTimer); std::wstring error; laptop::Restore(error);
        Notice(L"Не удалось создать подсветку экрана. Попробуйте запустить программу заново.");
    }
}
void RefreshPanel() {
    if(!panel) return;
    SetWindowTextW(GetDlgItem(panel,ToggleId),active?L"Выключить свет":L"Включить свет");
    CheckDlgButton(panel,HoverId,settings.hideUnderCursor?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(panel,AllId,settings.allMonitors?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(panel,StartupId,startup?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(panel,LaptopId,settings.laptopBoost?BST_CHECKED:BST_UNCHECKED);
    InvalidateRect(panel,nullptr,FALSE);
    for(int id:{ToggleId,WarmId,NeutralId,CoolId}) InvalidateRect(GetDlgItem(panel,id),nullptr,TRUE);
}
void ToggleLight() {
    active=!active;
    if(active) {
        RebuildOverlays();
        if(active && settings.hideUnderCursor) SetTimer(owner,CursorTimer,30,nullptr);
        if(active && settings.laptopBoost) { std::wstring error; bool ok=laptop::EnableBoost(error); if(!ok || !error.empty()) Notice(error.c_str()); }
    } else {
        KillTimer(owner,CursorTimer); ClearOverlays();
        std::wstring error; if(!laptop::Restore(error)) Notice(error.c_str());
    }
    UpdateTray(); RefreshPanel();
}
void Changed(bool geometry=false) {
    if(active && settings.hideUnderCursor) SetTimer(owner,CursorTimer,30,nullptr);
    else KillTimer(owner,CursorTimer);
    if(geometry) for(auto& o:overlays) SetBaseRegion(o);
    UpdateHover();
    for(auto& o:overlays) InvalidateRect(o.hwnd,nullptr,TRUE);
    RefreshPanel(); SetTimer(owner,SaveTimer,350,nullptr);
}

void CreateFonts() {
    for(auto f:{normalFont,titleFont,smallFont}) if(f) DeleteObject(f);
    normalFont=CreateFontW(-U(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    titleFont=CreateFontW(-U(29),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    smallFont=CreateFontW(-U(12),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
}
void Place(int id,int x,int y,int w,int h) {
    HWND child=GetDlgItem(panel,id); MoveWindow(child,U(x),U(y),U(w),U(h),TRUE);
    SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(normalFont),TRUE);
}
void LayoutPanel() {
    CreateFonts();
    Place(ToggleId,24,195,452,40); Place(BrightnessId,20,282,460,28); Place(WidthId,20,350,460,28);
    Place(WarmId,24,420,144,36); Place(NeutralId,178,420,144,36); Place(CoolId,332,420,144,36);
    Place(HoverId,24,468,452,25); Place(AllId,24,498,452,25);
    Place(LaptopId,24,528,452,25); Place(StartupId,24,558,452,25);
    Place(HideId,24,638,322,34); Place(ExitId,358,638,118,34);
}
void ResizePanel(UINT dpi,const RECT* position=nullptr) {
    MONITORINFO mi{}; mi.cbSize=sizeof(mi); GetMonitorInfoW(MonitorFromWindow(panel,MONITOR_DEFAULTTOPRIMARY),&mi);
    uiScale=std::min(dpi/96.0,std::min((mi.rcWork.bottom-mi.rcWork.top-70)/670.0,(mi.rcWork.right-mi.rcWork.left-20)/500.0));
    uiScale=std::max(0.5,uiScale);
    RECT r{0,0,U(500),U(680)}; AdjustWindowRectExForDpi(&r,WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,FALSE,WS_EX_APPWINDOW,dpi);
    int w=r.right-r.left,h=r.bottom-r.top;
    int x=position?position->left:mi.rcWork.left+(mi.rcWork.right-mi.rcWork.left-w)/2;
    int y=position?position->top:mi.rcWork.top+(mi.rcWork.bottom-mi.rcWork.top-h)/2;
    x=static_cast<int>(std::clamp<LONG>(x,mi.rcWork.left,std::max(mi.rcWork.left,mi.rcWork.right-w)));
    y=static_cast<int>(std::clamp<LONG>(y,mi.rcWork.top,std::max(mi.rcWork.top,mi.rcWork.bottom-h)));
    SetWindowPos(panel,nullptr,x,y,w,h,SWP_NOZORDER|SWP_NOACTIVATE); LayoutPanel(); InvalidateRect(panel,nullptr,TRUE);
}
void Child(int id,const wchar_t* cls,const wchar_t* text,DWORD style) {
    HWND child=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|WS_TABSTOP|style,0,0,0,0,panel,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),instance,nullptr);
    SetWindowTheme(child,L"",L"");
}
void PaintPanel(HDC dc) {
    RECT client{}; GetClientRect(panel,&client); FillRect(dc,&client,backgroundBrush);
    Text(dc,L"EdgeLight",Box(24,18,452,38),titleFont,Foreground);
    Text(dc,L"Мягкий свет для вечерних звонков",Box(24,59,452,22),normalFont,Muted);
    Rounded(dc,Box(24,94,452,84),active?LightColor():RGB(65,68,76),18);
    Rounded(dc,Box(34,104,432,64),RGB(31,34,41),12);
    Text(dc,active?L"Свет включён":L"Готов к включению",Box(44,112,412,24),normalFont,Foreground,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    Text(dc,L"Рамка подсвечивает лицо светом экрана",Box(44,139,412,20),smallFont,Muted,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    Text(dc,L"Яркость",Box(24,254,300,24),normalFont,Foreground);
    auto brightness=std::to_wstring(settings.brightness)+L" %";
    Text(dc,brightness.c_str(),Box(400,254,76,24),normalFont,Muted,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
    Text(dc,L"Толщина рамки",Box(24,322,300,24),normalFont,Foreground);
    auto width=std::to_wstring(settings.widthPercent)+L" %";
    Text(dc,width.c_str(),Box(400,322,76,24),normalFont,Muted,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
    Text(dc,L"Оттенок света",Box(24,390,452,24),normalFont,Foreground);
    Text(dc,hotkeyToggle?L"Ctrl + Alt + L — включить / выключить":L"Ctrl + Alt + L занято другой программой",Box(24,592,452,18),smallFont,hotkeyToggle?Muted:RGB(255,192,138));
    Text(dc,hotkeySettings?L"Ctrl + Alt + Shift + L — настройки":L"Клавиши настроек заняты; используйте трей",Box(24,610,452,18),smallFont,hotkeySettings?Muted:RGB(255,192,138));
}
void DrawButton(const DRAWITEMSTRUCT* d) {
    int id=static_cast<int>(d->CtlID); bool pressed=(d->itemState&ODS_SELECTED)!=0;
    bool selected=id>=WarmId&&id<=CoolId&&id-WarmId==settings.tone;
    COLORREF bg=id==ToggleId?RGB(255,222,164):selected?RGB(79,68,51):RGB(44,47,55);
    if(pressed) bg=id==ToggleId?RGB(224,192,138):RGB(68,71,80);
    Rounded(d->hDC,d->rcItem,bg,10); wchar_t label[128]{}; GetWindowTextW(d->hwndItem,label,128);
    Text(d->hDC,label,d->rcItem,normalFont,id==ToggleId?RGB(33,30,25):Foreground,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    if(d->itemState&ODS_FOCUS) { RECT r=d->rcItem; InflateRect(&r,-U(4),-U(4)); DrawFocusRect(d->hDC,&r); }
}
LRESULT CALLBACK PanelProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    switch(msg) {
    case WM_CREATE:
        panel=hwnd;
        Child(ToggleId,L"BUTTON",L"Включить свет",BS_OWNERDRAW);
        Child(BrightnessId,TRACKBAR_CLASSW,L"Яркость",TBS_NOTICKS|TBS_HORZ);
        Child(WidthId,TRACKBAR_CLASSW,L"Толщина рамки",TBS_NOTICKS|TBS_HORZ);
        SendDlgItemMessageW(hwnd,BrightnessId,TBM_SETRANGE,TRUE,MAKELPARAM(10,100));
        SendDlgItemMessageW(hwnd,WidthId,TBM_SETRANGE,TRUE,MAKELPARAM(3,20));
        SendDlgItemMessageW(hwnd,BrightnessId,TBM_SETPOS,TRUE,settings.brightness);
        SendDlgItemMessageW(hwnd,WidthId,TBM_SETPOS,TRUE,settings.widthPercent);
        Child(WarmId,L"BUTTON",L"Тёплый",BS_OWNERDRAW); Child(NeutralId,L"BUTTON",L"Нейтральный",BS_OWNERDRAW); Child(CoolId,L"BUTTON",L"Холодный",BS_OWNERDRAW);
        Child(HoverId,L"BUTTON",L"Прятать участок под курсором",BS_AUTOCHECKBOX);
        Child(AllId,L"BUTTON",L"Подсветка на всех мониторах",BS_AUTOCHECKBOX);
        Child(StartupId,L"BUTTON",L"Запускать вместе с Windows",BS_AUTOCHECKBOX);
        Child(LaptopId,L"BUTTON",L"Режим ноутбука: яркость экрана +20 п. п.",BS_AUTOCHECKBOX);
        Child(HideId,L"BUTTON",L"Свернуть в трей",BS_OWNERDRAW); Child(ExitId,L"BUTTON",L"Выход",BS_OWNERDRAW);
        RefreshPanel(); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{}; auto dc=BeginPaint(hwnd,&ps); RECT r{}; GetClientRect(hwnd,&r);
        auto buffer=CreateCompatibleDC(dc); auto bitmap=CreateCompatibleBitmap(dc,std::max(1L,r.right),std::max(1L,r.bottom));
        auto old=SelectObject(buffer,bitmap); PaintPanel(buffer); BitBlt(dc,0,0,r.right,r.bottom,buffer,0,0,SRCCOPY);
        SelectObject(buffer,old); DeleteObject(bitmap); DeleteDC(buffer); EndPaint(hwnd,&ps); return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: {
        HDC dc=reinterpret_cast<HDC>(wp); SetTextColor(dc,Foreground); SetBkColor(dc,Background); return reinterpret_cast<LRESULT>(backgroundBrush);
    }
    case WM_DRAWITEM: DrawButton(reinterpret_cast<DRAWITEMSTRUCT*>(lp)); return TRUE;
    case WM_NOTIFY: {
        auto cd=reinterpret_cast<NMCUSTOMDRAW*>(lp);
        if(cd->hdr.code==NM_CUSTOMDRAW) {
            if(cd->dwDrawStage==CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if(cd->dwDrawStage==CDDS_ITEMPREPAINT) {
                if(cd->dwItemSpec==TBCD_CHANNEL) { RECT r=cd->rc; r.top=(r.top+r.bottom)/2-U(2); r.bottom=r.top+U(4); Rounded(cd->hdc,r,RGB(74,78,88),4); return CDRF_SKIPDEFAULT; }
                if(cd->dwItemSpec==TBCD_THUMB) { Rounded(cd->hdc,cd->rc,RGB(255,222,164),12); return CDRF_SKIPDEFAULT; }
            }
        }
        break;
    }
    case WM_HSCROLL: {
        int id=GetDlgCtrlID(reinterpret_cast<HWND>(lp));
        if(id==BrightnessId) settings.brightness=static_cast<int>(SendDlgItemMessageW(hwnd,id,TBM_GETPOS,0,0));
        if(id==WidthId) settings.widthPercent=static_cast<int>(SendDlgItemMessageW(hwnd,id,TBM_GETPOS,0,0));
        Changed(id==WidthId); return 0;
    }
    case WM_COMMAND: {
        int id=LOWORD(wp);
        if(id==ToggleId) ToggleLight();
        else if(id>=WarmId&&id<=CoolId) { settings.tone=id-WarmId; Changed(); }
        else if(id==HoverId) { settings.hideUnderCursor=IsDlgButtonChecked(hwnd,id)==BST_CHECKED; Changed(); }
        else if(id==AllId) { settings.allMonitors=IsDlgButtonChecked(hwnd,id)==BST_CHECKED; RebuildOverlays(); Changed(); }
        else if(id==LaptopId) {
            settings.laptopBoost=IsDlgButtonChecked(hwnd,id)==BST_CHECKED;
            std::wstring error;
            bool ok=settings.laptopBoost?(active?laptop::EnableBoost(error):true):laptop::Restore(error);
            if(!ok || !error.empty()) Notice(error.c_str());
            Changed();
        }
        else if(id==StartupId) {
            bool enabled=IsDlgButtonChecked(hwnd,id)==BST_CHECKED;
            if(!WriteStartup(enabled)) Notice(L"Windows не разрешила изменить автозапуск. Настройка не изменена.");
            startup=ReadStartup(); RefreshPanel();
        }
        else if(id==HideId) SendMessageW(hwnd,WM_CLOSE,0,0);
        else if(id==ExitId) PostMessageW(owner,WM_CLOSE,0,0);
        return 0;
    }
    case WM_DPICHANGED: ResizePanel(HIWORD(wp),reinterpret_cast<RECT*>(lp)); return 0;
    case WM_SYSCOMMAND:
        if((wp&0xfff0)==SC_MINIMIZE) { SendMessageW(hwnd,WM_CLOSE,0,0); return 0; }
        break;
    case WM_CLOSE:
        SaveChecked();
        if(!trayAdded && !AddTray()) { Notice(L"Значок в трее недоступен. Оставьте настройки открытыми или нажмите «Выход»."); return 0; }
        ShowWindow(hwnd,SW_HIDE); return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
void ShowSettings() {
    if(!panel) {
        panel=CreateWindowExW(WS_EX_APPWINDOW,SettingsClass,L"EdgeLight — подсветка экрана",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN,
            CW_USEDEFAULT,CW_USEDEFAULT,500,720,nullptr,nullptr,instance,nullptr);
        if(!panel) { MessageBoxW(nullptr,L"Не удалось открыть настройки EdgeLight.",L"EdgeLight",MB_OK|MB_ICONERROR); PostMessageW(owner,WM_CLOSE,0,0); return; }
        SendMessageW(panel,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(appIcon)); SendMessageW(panel,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(appIcon));
    }
    ResizePanel(GetDpiForWindow(panel)); ShowWindow(panel,SW_RESTORE); SetForegroundWindow(panel);
}
void TrayMenu() {
    HMENU menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING,ToggleId,active?L"Выключить свет\tCtrl+Alt+L":L"Включить свет\tCtrl+Alt+L");
    AppendMenuW(menu,MF_STRING,HideId,L"Настройки…"); AppendMenuW(menu,MF_SEPARATOR,0,nullptr); AppendMenuW(menu,MF_STRING,ExitId,L"Выход");
    POINT pt{}; GetCursorPos(&pt); SetForegroundWindow(owner);
    UINT id=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,owner,nullptr); DestroyMenu(menu); PostMessageW(owner,WM_NULL,0,0);
    if(id==ToggleId) ToggleLight(); else if(id==HideId) ShowSettings(); else if(id==ExitId) PostMessageW(owner,WM_CLOSE,0,0);
}
LRESULT CALLBACK OwnerProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(taskbarCreated && msg==taskbarCreated) { trayAdded=false; if(!AddTray()) ShowSettings(); UpdateTray(); return 0; }
    switch(msg) {
    case ShowSettingsMessage: ShowSettings(); return 0;
    case RebuildMessage: if(active) RebuildOverlays(); return 0;
    case WM_DISPLAYCHANGE: if(active) RebuildOverlays(); if(panel) ResizePanel(GetDpiForWindow(panel)); return 0;
    case WM_HOTKEY: if(wp==1) ToggleLight(); else if(wp==2) ShowSettings(); return 0;
    case TrayMessage: {
        UINT event=LOWORD(lp);
        if(event==WM_CONTEXTMENU || event==WM_RBUTTONUP) { KillTimer(hwnd,TrayClickTimer); TrayMenu(); }
        else if(event==WM_LBUTTONDBLCLK) { KillTimer(hwnd,TrayClickTimer); ignoreTrayReleaseUntil=GetTickCount64()+GetDoubleClickTime(); ShowSettings(); }
        else if(event==NIN_KEYSELECT) ShowSettings();
        else if(event==NIN_SELECT) {
            if(ignoreTrayReleaseUntil && GetTickCount64()<=ignoreTrayReleaseUntil) ignoreTrayReleaseUntil=0;
            else { ignoreTrayReleaseUntil=0; SetTimer(hwnd,TrayClickTimer,GetDoubleClickTime(),nullptr); }
        }
        return 0;
    }
    case WM_TIMER:
        if(wp==CursorTimer) UpdateHover();
        else if(wp==SaveTimer) SaveChecked();
        else if(wp==TrayClickTimer) { KillTimer(hwnd,TrayClickTimer); ToggleLight(); }
        return 0;
    case WM_QUERYENDSESSION: { SaveConfig(); std::wstring error; laptop::Restore(error); return TRUE; }
    case WM_ENDSESSION: {
        if(wp) laptop::Shutdown();
        else if(active && settings.laptopBoost) { std::wstring error; laptop::EnableBoost(error); }
        return 0;
    }
    case WM_CLOSE: {
        std::wstring error; if(!laptop::Restore(error)) Notice(error.c_str());
        DestroyWindow(hwnd); return 0;
    }
    case WM_DESTROY: {
        laptop::Shutdown();
        SaveConfig(); KillTimer(hwnd,CursorTimer); KillTimer(hwnd,SaveTimer); KillTimer(hwnd,TrayClickTimer); ClearOverlays();
        NOTIFYICONDATAW n{}; n.cbSize=sizeof(n); n.hWnd=hwnd; n.uID=1; Shell_NotifyIconW(NIM_DELETE,&n);
        UnregisterHotKey(hwnd,1); UnregisterHotKey(hwnd,2); if(panel) DestroyWindow(panel); PostQuitMessage(0); return 0;
    }
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
}

int WINAPI wWinMain(HINSTANCE hInstance,HINSTANCE,PWSTR,int) {
    instance=hInstance; SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HANDLE mutex=CreateMutexW(nullptr,FALSE,L"Local\\EdgeLight.SingleInstance.1");
    if(!mutex) return 1;
    if(GetLastError()==ERROR_ALREADY_EXISTS) {
        HWND existing=nullptr;
        for(int attempt=0;attempt<20&&!existing;++attempt) { existing=FindWindowW(OwnerClass,nullptr); if(!existing) Sleep(50); }
        if(existing) { DWORD pid=0; GetWindowThreadProcessId(existing,&pid); AllowSetForegroundWindow(pid); PostMessageW(existing,ShowSettingsMessage,0,0); }
        CloseHandle(mutex); return 0;
    }
    wchar_t path[32768]{}; DWORD pathLength=GetModuleFileNameW(nullptr,path,32768);
    if(!pathLength || pathLength>=32768) { CloseHandle(mutex); return 1; } exePath=path;
    LoadConfig(); startup=ReadStartup();
    appIcon=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(101),IMAGE_ICON,32,32,LR_DEFAULTCOLOR));
    if(!appIcon) appIcon=MakeIcon();
    backgroundBrush=CreateSolidBrush(Background);
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_BAR_CLASSES}; InitCommonControlsEx(&controls);
    WNDCLASSEXW wc{}; wc.cbSize=sizeof(wc); wc.hInstance=instance; wc.hCursor=LoadCursorW(nullptr,IDC_ARROW); wc.hIcon=appIcon; wc.hIconSm=appIcon;
    wc.lpszClassName=OwnerClass; wc.lpfnWndProc=OwnerProc; RegisterClassExW(&wc);
    wc.lpszClassName=SettingsClass; wc.lpfnWndProc=PanelProc; wc.hbrBackground=backgroundBrush; RegisterClassExW(&wc);
    wc.lpszClassName=OverlayClass; wc.lpfnWndProc=OverlayProc; wc.hbrBackground=nullptr; RegisterClassExW(&wc);
    owner=CreateWindowExW(WS_EX_TOOLWINDOW,OwnerClass,L"EdgeLight background",WS_POPUP,0,0,0,0,nullptr,nullptr,instance,nullptr);
    if(!owner) { CloseHandle(mutex); return 1; }
    taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated"); AddTray();
    hotkeyToggle=RegisterHotKey(owner,1,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,'L')!=FALSE;
    hotkeySettings=RegisterHotKey(owner,2,MOD_CONTROL|MOD_ALT|MOD_SHIFT|MOD_NOREPEAT,'L')!=FALSE;
    bool background=false; int argc=0; auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(argv) { for(int i=1;i<argc;++i) if(lstrcmpiW(argv[i],L"--background")==0) background=true; LocalFree(argv); }
    if(!background || !trayAdded) ShowSettings();
    MSG msg{}; int status=0;
    while((status=GetMessageW(&msg,nullptr,0,0))>0) {
        if(panel && IsWindowVisible(panel) && IsDialogMessageW(panel,&msg)) continue;
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    laptop::Shutdown();
    for(auto f:{normalFont,titleFont,smallFont}) if(f) DeleteObject(f);
    DeleteObject(backgroundBrush); DestroyIcon(appIcon); CloseHandle(mutex); return status<0?1:0;
}
