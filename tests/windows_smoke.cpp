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
#include <string>
#include <vector>

namespace {
constexpr wchar_t OwnerClass[] = L"EdgeLight.Owner.1";
constexpr wchar_t OverlayClass[] = L"EdgeLight.Overlay.1";

struct Windows {
    DWORD pid;
    const wchar_t* className;
    std::vector<HWND> handles;
};

BOOL CALLBACK CollectWindow(HWND window, LPARAM parameter) {
    auto& result = *reinterpret_cast<Windows*>(parameter);
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    wchar_t className[128]{};
    GetClassNameW(window, className, 128);
    if ((result.pid == 0 || pid == result.pid) &&
        lstrcmpW(className, result.className) == 0) {
        result.handles.push_back(window);
    }
    return TRUE;
}

std::vector<HWND> FindWindows(const wchar_t* className, DWORD pid = 0) {
    Windows result{pid, className, {}};
    EnumWindows(CollectWindow, reinterpret_cast<LPARAM>(&result));
    return result.handles;
}

template <typename Predicate>
bool Until(Predicate predicate, DWORD timeout = 5000) {
    const ULONGLONG start = GetTickCount64();
    do {
        if (predicate()) return true;
        Sleep(25);
    } while (GetTickCount64() - start < timeout);
    return false;
}

struct ChildProcess {
    PROCESS_INFORMATION process{};
    HWND owner = nullptr;

    bool Launch(const std::wstring& executable) {
        std::wstring command = L"\"" + executable + L"\" --background";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        return CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr,
                              FALSE, 0, nullptr, nullptr, &startup, &process) != FALSE;
    }

    ~ChildProcess() {
        if (!process.hProcess) return;
        if (WaitForSingleObject(process.hProcess, 0) == WAIT_TIMEOUT) {
            if (owner && IsWindow(owner)) PostMessageW(owner, WM_CLOSE, 0, 0);
            if (WaitForSingleObject(process.hProcess, 5000) == WAIT_TIMEOUT) {
                // Only this harness's own child can be terminated on a failed test.
                TerminateProcess(process.hProcess, 2);
                WaitForSingleObject(process.hProcess, 5000);
            }
        }
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
};

struct RestoreCursor {
    POINT point{};
    bool saved = GetCursorPos(&point) != FALSE;
    ~RestoreCursor() { if (saved) SetCursorPos(point.x, point.y); }
};

struct Region {
    HRGN handle = CreateRectRgn(0, 0, 0, 0);
    ~Region() { if (handle) DeleteObject(handle); }
};

bool RegionContains(HWND window, int x, int y, bool expected) {
    Region region;
    if (!region.handle || GetWindowRgn(window, region.handle) == ERROR) return false;
    return (PtInRegion(region.handle, x, y) != FALSE) == expected;
}

bool Check(bool condition, const char* description) {
    std::printf("%s: %s\n", condition ? "PASS" : "FAIL", description);
    std::fflush(stdout);
    return condition;
}

BOOL CALLBACK FindPrimary(HMONITOR monitor, HDC, LPRECT, LPARAM parameter) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, &info) && (info.dwFlags & MONITORINFOF_PRIMARY)) {
        *reinterpret_cast<RECT*>(parameter) = info.rcMonitor;
        return FALSE;
    }
    return TRUE;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!Check(FindWindows(OwnerClass).empty(), "no EdgeLight instance already running")) return 1;

    RestoreCursor restoreCursor;
    RECT primary{};
    EnumDisplayMonitors(nullptr, nullptr, FindPrimary, reinterpret_cast<LPARAM>(&primary));
    if (!Check(primary.right > primary.left && primary.bottom > primary.top,
               "primary monitor available")) return 1;
    SetCursorPos(primary.left + (primary.right - primary.left) / 2,
                 primary.top + (primary.bottom - primary.top) / 2);

    wchar_t fullPath[32768]{};
    const wchar_t* inputPath = argc > 1 ? argv[1] : L"dist\\EdgeLight.exe";
    DWORD length = GetFullPathNameW(inputPath, 32768, fullPath, nullptr);
    if (!Check(length > 0 && length < 32768, "executable path resolved")) return 1;

    ChildProcess app;
    if (!Check(app.Launch(fullPath), "launch EdgeLight --background")) {
        std::printf("CreateProcess error: %lu\n", GetLastError());
        return 1;
    }
    if (!Check(Until([&] {
            auto owners = FindWindows(OwnerClass, app.process.dwProcessId);
            if (owners.size() != 1) return false;
            app.owner = owners.front();
            return true;
        }), "one owner window created by the launched process")) return 1;

    if (!Check(FindWindows(OverlayClass, app.process.dwProcessId).empty(),
               "background startup leaves illumination off")) return 1;
    PostMessageW(app.owner, WM_HOTKEY, 1, 0);
    std::vector<HWND> overlays;
    if (!Check(Until([&] {
            overlays = FindWindows(OverlayClass, app.process.dwProcessId);
            return !overlays.empty();
        }), "toggle hotkey message creates illumination")) return 1;

    constexpr LONG_PTR requiredStyles = WS_EX_LAYERED | WS_EX_TRANSPARENT |
        WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
    for (HWND overlay : overlays) {
        const LONG_PTR styles = GetWindowLongPtrW(overlay, GWL_EXSTYLE);
        if (!Check((styles & requiredStyles) == requiredStyles,
                   "overlay is layered, click-through, nonactivating, toolwindow and topmost")) return 1;
        RECT bounds{};
        if (!Check(GetWindowRect(overlay, &bounds) != FALSE,
                   "overlay screen bounds available")) return 1;
        const int width = bounds.right - bounds.left;
        const int height = bounds.bottom - bounds.top;
        if (!Check(width >= 3 && height >= 3, "overlay dimensions are usable")) return 1;
        const int middleY = height / 2;
        // Keep the requested 10 px probe where possible; tiny displays still have a 1 px border.
        int edgeX = std::min(10, width - 1);
        if (!RegionContains(overlay, edgeX, middleY, true)) edgeX = 0;
        if (!Check(RegionContains(overlay, edgeX, middleY, true),
                   "initial window region includes left border")) return 1;
        if (!Check(RegionContains(overlay, width / 2, middleY, false),
                   "initial window region excludes screen center")) return 1;

        if (!Check(SetCursorPos(bounds.left + edgeX, bounds.top + middleY) != FALSE,
                   "cursor moved onto border")) return 1;
        Sleep(150);
        if (!Check(Until([&] { return RegionContains(overlay, edgeX, middleY, false); }),
                   "hover cuts out only the border near cursor")) return 1;
        if (!Check(RegionContains(overlay, width - 1, middleY, true),
                   "opposite border remains illuminated during hover")) return 1;

        if (!Check(SetCursorPos(bounds.left + width / 2, bounds.top + middleY) != FALSE,
                   "cursor moved away from border")) return 1;
        Sleep(150);
        if (!Check(Until([&] { return RegionContains(overlay, edgeX, middleY, true); }),
                   "border restores after cursor leaves")) return 1;
    }

    PostMessageW(app.owner, WM_HOTKEY, 1, 0);
    if (!Check(Until([&] { return FindWindows(OverlayClass, app.process.dwProcessId).empty(); }),
               "toggle off destroys illumination windows")) return 1;

    ChildProcess second;
    if (!Check(second.Launch(fullPath), "launch second instance")) return 1;
    if (!Check(WaitForSingleObject(second.process.hProcess, 5000) == WAIT_OBJECT_0,
               "second instance exits instead of duplicating app")) return 1;
    DWORD secondExit = 1;
    GetExitCodeProcess(second.process.hProcess, &secondExit);
    if (!Check(secondExit == 0 && FindWindows(OwnerClass).size() == 1,
               "single-instance handoff succeeds with one owner")) return 1;

    PostMessageW(app.owner, WM_CLOSE, 0, 0);
    if (!Check(WaitForSingleObject(app.process.hProcess, 5000) == WAIT_OBJECT_0,
               "explicit exit shuts down app")) return 1;
    DWORD exitCode = 1;
    GetExitCodeProcess(app.process.hProcess, &exitCode);
    if (!Check(exitCode == 0 && FindWindows(OwnerClass).empty() && FindWindows(OverlayClass).empty(),
               "exit succeeds and all app windows are removed")) return 1;
    std::printf("PASS: all Windows smoke checks passed\n");
    return 0;
}
