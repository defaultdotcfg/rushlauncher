// The game takes a few seconds to draw its first frame (device, pipelines, data). Until then the launcher shows the
// legal screen where the game's window is about to appear: the picture the bridge saved on the previous start
// (d3d12_x/splash.inc), from the player's own copy of the game. Without that file (first start) nothing changes.
// It goes away when the game says its own legal screen is up, when the game ends, on a click, or after 30 s.
static HWND g_hSplash = nullptr;
static HBITMAP g_splashBmp = nullptr;
static HANDLE g_splashEvent = nullptr;
static ULONGLONG g_splashTick = 0;

static void SplashPath(wchar_t *out) { swprintf_s(out, MAX_PATH, L"%ls\\splash.bmp", g_exeDir); }

// For the game process (inherits them): where to save the picture and which event to set.
static void SplashSetGameEnv()
{
    wchar_t path[MAX_PATH], name[64];
    SplashPath(path);
    swprintf_s(name, L"Local\\RushLauncherSplash-%lu", GetCurrentProcessId());
    if (!g_splashEvent) g_splashEvent = CreateEventW(nullptr, TRUE, FALSE, name);
    SetEnvironmentVariableW(L"ONRUSH_SPLASH", path);
    SetEnvironmentVariableW(L"ONRUSH_SPLASH_EVENT", name);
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
        FillRect(dc, &rc, (HBRUSH)GetStockObject(BLACK_BRUSH));
        BITMAP bm = {};
        if (g_splashBmp && GetObjectW(g_splashBmp, sizeof(bm), &bm) && bm.bmWidth > 0 && bm.bmHeight > 0)
        {
            double s = (double)rc.right / bm.bmWidth;
            if ((double)rc.bottom / bm.bmHeight < s) s = (double)rc.bottom / bm.bmHeight;
            const int w = (int)(bm.bmWidth * s + 0.5), h = (int)(bm.bmHeight * s + 0.5);
            HDC mem = CreateCompatibleDC(dc);
            HGDIOBJ old = SelectObject(mem, g_splashBmp);
            SetStretchBltMode(dc, HALFTONE);
            SetBrushOrgEx(dc, 0, 0, nullptr);
            StretchBlt(dc, (rc.right - w) / 2, (rc.bottom - h) / 2, w, h, mem, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
            SelectObject(mem, old);
            DeleteDC(mem);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_LBUTTONDOWN:
        DestroyWindow(hwnd);
        return 0;
    case WM_TIMER:
        if ((g_splashEvent && WaitForSingleObject(g_splashEvent, 0) == WAIT_OBJECT_0) || GetTickCount64() - g_splashTick > 30000)
            DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        g_hSplash = nullptr;
        if (g_splashBmp) { DeleteObject(g_splashBmp); g_splashBmp = nullptr; }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// windowMode, width, height: the launcher's display settings, which the game window follows.
static void SplashShow(const wchar_t *windowMode, int width, int height)
{
    if (g_hSplash) return;
    wchar_t path[MAX_PATH];
    SplashPath(path);
    g_splashBmp = (HBITMAP)LoadImageW(nullptr, path, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION);
    if (!g_splashBmp) return;
    static bool s_registered = false;
    if (!s_registered)
    {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = SplashWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"RushLauncherSplash";
        wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
        RegisterClassW(&wc);
        s_registered = true;
    }
    SplashSetGameEnv();
    ResetEvent(g_splashEvent);
    // the game is per-monitor aware: place in physical pixels, on the primary monitor, as it does
    const DPI_AWARENESS_CONTEXT dpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY), &mi);
    DWORD style = WS_POPUP;
    RECT r = mi.rcMonitor;
    if (_wcsicmp(windowMode, L"Windowed") == 0)   // the same place as display::DefaultWindowedRect in the bridge
    {
        style = WS_OVERLAPPEDWINDOW;
        RECT fr = { 0, 0, 100, 100 };
        AdjustWindowRectEx(&fr, style, FALSE, WS_EX_APPWINDOW);
        const int fw = fr.right - fr.left - 100, fh = fr.bottom - fr.top - 100;
        const RECT &work = mi.rcWork;
        const int aw = work.right - work.left - fw, ah = work.bottom - work.top - fh;
        int cw = width, ch = height;
        if (cw > aw || ch > ah)
        {
            double s = (double)aw / cw;
            if ((double)ah / ch < s) s = (double)ah / ch;
            cw = (int)(cw * 0.9 * s); ch = (int)(ch * 0.9 * s);
        }
        r.left = work.left + (work.right - work.left - (cw + fw)) / 2;
        r.top = work.top + (work.bottom - work.top - (ch + fh)) / 2;
        r.right = r.left + cw + fw; r.bottom = r.top + ch + fh;
    }
    g_hSplash = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"RushLauncherSplash", L"ONRUSH\x2122",
                                style, r.left, r.top, r.right - r.left, r.bottom - r.top, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (g_hSplash)
    {
        g_splashTick = GetTickCount64();
        SetTimer(g_hSplash, 1, 30, nullptr);
        ShowWindow(g_hSplash, SW_SHOWNOACTIVATE);
        UpdateWindow(g_hSplash);
    }
    else { DeleteObject(g_splashBmp); g_splashBmp = nullptr; }
    SetThreadDpiAwarenessContext(dpi);
}
