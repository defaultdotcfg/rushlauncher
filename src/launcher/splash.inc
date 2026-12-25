// While the game loads (device, pipelines, data: several seconds) the launcher shows a small splash window with the
// game's own SplashScreen.png (the player's copy, next to the launcher), centred on the monitor the game will use. It
// stays up until the game says it is done booting (event set by d3d12_x/splash.inc), the game ends, or 3 minutes pass.
// A thin bar sweeps along the bottom and a ring turns in the corner so it is clear that the game is still loading.
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
static HWND g_hSplash = nullptr;
static Gdiplus::Bitmap *g_splashImg = nullptr;     // already scaled to the window
static HANDLE g_splashEvent = nullptr;
static ULONGLONG g_splashTick = 0;

// For the game process (inherits it): the event it sets when it has finished booting.
static void SplashSetGameEnv()
{
    wchar_t name[64];
    swprintf_s(name, L"Local\\RushLauncherSplash-%lu", GetCurrentProcessId());
    if (!g_splashEvent) g_splashEvent = CreateEventW(nullptr, TRUE, FALSE, name);
    SetEnvironmentVariableW(L"ONRUSH_SPLASH_EVENT", name);
    SetEnvironmentVariableW(L"ONRUSH_SPLASH", nullptr);
}

static void SplashClose()
{
    if (g_hSplash) DestroyWindow(g_hSplash);
}

static LRESULT CALLBACK SplashWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc; GetClientRect(hwnd, &rc);
        const int w = rc.right, h = rc.bottom;
        Gdiplus::Bitmap frame(w, h, PixelFormat32bppPARGB);
        {
            Gdiplus::Graphics g(&frame);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.Clear(Gdiplus::Color(255, 0, 0, 0));
            if (g_splashImg) g.DrawImage(g_splashImg, 0, 0, w, h);
            const double t = (double)(GetTickCount64() - g_splashTick);
            // sweeping bar along the bottom
            const int barH = max(3, h / 150), barW = w / 4;
            const double ph = fmod(t / 1400.0, 1.0);
            const int x0 = (int)(-barW + ph * (w + barW));
            Gdiplus::SolidBrush track(Gdiplus::Color(70, 255, 255, 255)), bar(Gdiplus::Color(235, 255, 255, 255));
            g.FillRectangle(&track, 0, h - barH, w, barH);
            g.SetClip(Gdiplus::Rect(0, h - barH, w, barH));
            g.FillRectangle(&bar, x0, h - barH, barW, barH);
            g.ResetClip();
            // turning ring, bottom right
            const int r = max(14, h / 22), cx = w - r - h / 28, cy = h - r - h / 28 - barH;
            Gdiplus::Pen back(Gdiplus::Color(90, 255, 255, 255), 2.5f), arc(Gdiplus::Color(255, 255, 255, 255), 2.5f);
            g.DrawEllipse(&back, cx - r, cy - r, 2 * r, 2 * r);
            g.DrawArc(&arc, cx - r, cy - r, 2 * r, 2 * r, (Gdiplus::REAL)fmod(t * 0.28, 360.0), 90.0f);
        }
        Gdiplus::Graphics out(dc);
        out.DrawImage(&frame, 0, 0, w, h);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_NCHITTEST:
        return HTCAPTION;   // draggable, in case it sits where the player does not want it
    case WM_TIMER:
        if ((g_splashEvent && WaitForSingleObject(g_splashEvent, 0) == WAIT_OBJECT_0) || GetTickCount64() - g_splashTick > 180000)
            DestroyWindow(hwnd);
        else
            InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_DESTROY:
        g_hSplash = nullptr;
        delete g_splashImg; g_splashImg = nullptr;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// The monitor the game opens on: onrush.ini [Display] Monitor (video device row in the game), else the primary one.
static HMONITOR SplashMonitor()
{
    wchar_t ini[MAX_PATH], dev[CCHDEVICENAME] = {};
    swprintf_s(ini, L"%ls\\onrush.ini", g_exeDir);
    GetPrivateProfileStringW(L"Display", L"Monitor", L"", dev, CCHDEVICENAME, ini);
    HMONITOR found = nullptr;
    if (dev[0])
    {
        struct Ctx { const wchar_t *dev; HMONITOR found; } ctx = { dev, nullptr };
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM lp) -> BOOL {
            MONITORINFOEXW mi = {}; mi.cbSize = sizeof(mi);
            Ctx *c = (Ctx *)lp;
            if (GetMonitorInfoW(m, &mi) && _wcsicmp(mi.szDevice, c->dev) == 0) { c->found = m; return FALSE; }
            return TRUE;
        }, (LPARAM)&ctx);
        found = ctx.found;
    }
    return found ? found : MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
}

// The window arguments are kept for the callers' sake (the splash no longer follows the game window's mode or size).
static void SplashShow(const wchar_t *, int, int)
{
    if (g_hSplash) return;
    wchar_t path[MAX_PATH];
    swprintf_s(path, L"%ls\\SplashScreen.png", g_exeDir);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return;   // no picture: nothing is shown
    Gdiplus::Bitmap src(path);
    if (src.GetLastStatus() != Gdiplus::Ok || src.GetWidth() == 0) return;
    static bool s_registered = false;
    if (!s_registered)
    {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = SplashWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"RushLauncherSplash";
        wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        RegisterClassW(&wc);
        s_registered = true;
    }
    SplashSetGameEnv();
    ResetEvent(g_splashEvent);
    // physical pixels (the game is per-monitor aware); about a third of the monitor's width, in the picture's proportions
    const DPI_AWARENESS_CONTEXT dpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(SplashMonitor(), &mi);
    int w = (mi.rcMonitor.right - mi.rcMonitor.left) * 38 / 100;
    w = w < 560 ? 560 : w > 960 ? 960 : w;
    int h = (int)((double)w * src.GetHeight() / src.GetWidth() + 0.5);
    const int x = mi.rcMonitor.left + (mi.rcMonitor.right - mi.rcMonitor.left - w) / 2;
    const int y = mi.rcMonitor.top + (mi.rcMonitor.bottom - mi.rcMonitor.top - h) / 2;
    g_splashImg = new Gdiplus::Bitmap(w, h, PixelFormat32bppPARGB);
    {
        Gdiplus::Graphics g(g_splashImg);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.DrawImage(&src, 0, 0, w, h);
    }
    g_hSplash = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"RushLauncherSplash", L"ONRUSH\x2122",
                                WS_POPUP, x, y, w, h, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (g_hSplash)
    {
        g_splashTick = GetTickCount64();
        SetTimer(g_hSplash, 1, 33, nullptr);
        ShowWindow(g_hSplash, SW_SHOWNOACTIVATE);
        UpdateWindow(g_hSplash);
    }
    else { delete g_splashImg; g_splashImg = nullptr; }
    SetThreadDpiAwarenessContext(dpi);
}
