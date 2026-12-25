// ============================================================================
// ONRUSH (Xbox One ERA) - PC Native Launcher & Monitor
//
// Title ID: 071190C6 | Version: 1.0.64980.34 | Arch: AMD64 (x64)
//
// Modern native Win32 Graphical User Interface (GUI) with dark theme,
// configuration editor (onrush.ini), hardware telemetry, prerequisite auditing,
// and real-time multi-threaded engine supervision with integrated terminal log.
// ============================================================================

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <intrin.h>
#include <vector>
#include <string>
#include <algorithm>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")

// Window IDs
#define ID_RES_COMBO        1001
#define ID_MODE_COMBO       1002
#define ID_VSYNC_CHK        1003
#define ID_D3DDEBUG_CHK     1004
#define ID_VERBOSE_CHK      1005
#define ID_SAVE_EDIT        1006
#define ID_SAVE_BROWSE      1007
#define ID_BTN_LAUNCH       1008
#define ID_BTN_KILL         1009
#define ID_BTN_OPEN_GAME    1010
#define ID_BTN_OPEN_SAVE    1011
#define ID_BTN_CLEAR_LOG    1012
#define ID_BTN_COPY_LOG     1013
#define ID_LOG_EDIT         1014
#define ID_GAME_PATH_EDIT   1015
#define ID_GAME_PATH_BROWSE 1016
#define ID_ASPECT_COMBO     1017

#define WM_APPEND_LOG       (WM_USER + 101)
#define WM_GAME_STARTED     (WM_USER + 102)
#define WM_GAME_EXITED      (WM_USER + 103)

// Launcher colours: a graphite dark theme (default) and a light one ("Tema" in the settings, onrush.ini [Launcher] Theme).
struct Palette
{
    bool dark;
    COLORREF bgMain, bgCard, bgInput, bgLog, border, accentOrange, accentGreen, accentRed, textPrimary, textMuted, logText;
    COLORREF heroDim;      // full-cover background of the tabs that hide the art (Fotos, Controles)
    COLORREF homeCard, navActive, toggleOff, knob, btnFill, btnPressed, launchPressed, closePressed, disabledFill;
    COLORREF comboSel, accentText, onAccent, track;
};
static const Palette kPaletteDark = {
    true,
    RGB(13, 14, 17), RGB(22, 23, 28), RGB(30, 32, 38), RGB(11, 12, 14), RGB(46, 48, 56),
    RGB(240, 128, 52), RGB(120, 200, 140), RGB(232, 84, 72), RGB(238, 239, 243), RGB(146, 151, 163), RGB(150, 210, 160),
    RGB(18, 19, 23),
    RGB(28, 30, 36), RGB(34, 36, 44), RGB(62, 65, 76), RGB(250, 250, 252), RGB(34, 36, 43), RGB(46, 49, 58), RGB(206, 104, 36),
    RGB(196, 64, 54), RGB(44, 46, 54),
    RGB(64, 44, 30), RGB(255, 160, 100), RGB(255, 255, 255), RGB(48, 51, 60),
};
static const Palette kPaletteLight = {
    false,
    RGB(240, 241, 245), RGB(255, 255, 255), RGB(240, 242, 246), RGB(250, 250, 252), RGB(216, 219, 227),
    RGB(226, 110, 34), RGB(40, 140, 80), RGB(206, 58, 46), RGB(24, 26, 32), RGB(104, 110, 124), RGB(32, 116, 64),
    RGB(247, 248, 250),
    RGB(250, 251, 253), RGB(229, 232, 239), RGB(196, 200, 210), RGB(255, 255, 255), RGB(242, 243, 247), RGB(226, 229, 236), RGB(196, 90, 24),
    RGB(184, 50, 40), RGB(230, 232, 237),
    RGB(253, 232, 214), RGB(190, 84, 20), RGB(255, 255, 255), RGB(226, 229, 235),
};
static Palette g_pal = kPaletteDark;
#define COLOR_BG_MAIN       g_pal.bgMain
#define COLOR_BG_CARD       g_pal.bgCard
#define COLOR_BG_INPUT      g_pal.bgInput
#define COLOR_BG_LOG        g_pal.bgLog
#define COLOR_BORDER        g_pal.border
#define COLOR_ACCENT_ORANGE g_pal.accentOrange
#define COLOR_ACCENT_GREEN  g_pal.accentGreen
#define COLOR_ACCENT_RED    g_pal.accentRed
#define COLOR_TEXT_PRIMARY  g_pal.textPrimary
#define COLOR_TEXT_MUTED    g_pal.textMuted
#define COLOR_LOG_TEXT      g_pal.logText
// GDI+ colour from a palette entry
#define GPC(c)        Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c))
#define GPCA(a, c)    Gdiplus::Color((BYTE)(a), GetRValue(c), GetGValue(c), GetBValue(c))

// Configuration structure
struct LauncherConfig
{
    int width;
    int height;
    wchar_t windowMode[32]; // Windowed, Borderless, Fullscreen
    int vsync;
    int gfxPreset;          // in-game "Graphics quality": 0 Xbox One, 1..5 PC very low .. ultra, 6 Xbox One X, 7 PS4, 8 PS4 Pro
    int fpsLimit;           // in-game "Frame rate limit" (fps, 0 = unlimited)
    int upscaler;           // in-game "Upscaler": 0 TAA, 1 AMD FSR (3.1 / 4), 2 NVIDIA DLSS
    int upscalerMode;       // in-game "Upscaler mode": 0 custom, 1 ultra performance .. 4 quality, 5 native (bridge kUpsModeIni)
    int fsrSharpness;       // in-game "FSR sharpness": percent, steps of 10
    int gfxDetail[8];       // in-game detail rows (bridge gfx_options.inc kDetail order): level index, moved by the preset
    wchar_t gamePath[MAX_PATH];
    wchar_t savePath[MAX_PATH];
    int diagnostics;
    int verboseLog;
    int d3d12Debug;
    int gfxDiag;         // graphics diagnostic: per-pass NaN/brightness measurements in the bridge log (ini [Graphics] GfxDiag)
    int autoRestart;
    int skipIntro;       // skip the legal-screen minimum time and the Codemasters/intro video (boots to the title)
    wchar_t uiLang[8];     // launcher language: pt, en, es
    wchar_t textLang[16];  // game text language (locale, e.g. pt-BR); empty = system
    wchar_t voiceLang[16]; // game voice language (locale); empty = same as text
    wchar_t playerName[32]; // in-game name (gamertag); also the save sub-folder
    wchar_t photoFormat[8]; // photo mode export (F12): png or jpg
    int musicEnabled;       // play the player's own playlist in game instead of the game music
    int musicShuffle;
    int musicSpotify;       // the Spotify desktop app in place of the game music ([Music] Spotify, spotify.inc)
    int overlayCards;   // [Overlay] Music: the now-playing balloon
    int overlayNotices; // [Overlay] Notices: achievements and online room notices
    wchar_t cardCorner[16];   // [Overlay] Corner: where those cards appear
    int cardOpacity;          // [Overlay] Opacity: 100 solid, lower lets the game show through
    wchar_t musicPlaylist[64]; // playlist name (file <launcher dir>\playlists\<name>.m3u8)
    int minimizeOnPlay;     // minimize the launcher when the game starts (restored when it closes)
    wchar_t theme[8];       // launcher colours: dark or light
    int onlineOn;           // Online tab: the game starts in its online mode (-langame)
    int onlineUpnp;         // creating a room: open its port on the router (upnp.inc)
};

static LauncherConfig g_config;
static wchar_t g_exeDir[MAX_PATH] = {};
static HWND g_hMainWnd = nullptr;
static HWND g_hLogEdit = nullptr;
static HWND g_hBtnLaunch = nullptr;
static HWND g_hBtnKill = nullptr;
static HWND g_hResCombo = nullptr;
static HWND g_hModeCombo = nullptr;
static HWND g_hAspectCombo = nullptr;
static HWND g_hVsyncChk = nullptr;
static HWND g_hD3DDebugChk = nullptr;
static HWND g_hVerboseChk = nullptr;
static HWND g_hGamePathEdit = nullptr;
static HWND g_hSaveEdit = nullptr;

static HBRUSH g_hBrushMain = nullptr;
static HBRUSH g_hBrushCard = nullptr;
static HBRUSH g_hBrushInput = nullptr;
static HBRUSH g_hBrushLog = nullptr;

static HFONT g_hFontUI = nullptr;
static HFONT g_hFontUIBold = nullptr;
static HFONT g_hFontLog = nullptr;

static HANDLE g_hGameProcess = nullptr;
static DWORD g_gamePid = 0;
static bool g_gameRunning = false;
static bool g_debugMode = false;      // launcher debug option: full logs + frame captures (set per game launch)
static int g_firstChanceLogged = 0;   // first-chance exceptions logged in this game session
static HANDLE g_hWorkerThread = nullptr;

// ============================================================================
// INI Config Management
// ============================================================================

// onrush.ini [Graphics] keys of the in-game detail rows (same order and levels as the bridge's gfx_options.inc)
static const wchar_t *const kGfxDetailKeys[8] = { L"RenderScale", L"Shadows", L"WorldDetail", L"VehicleDetail",
                                                  L"Tessellation", L"Fog", L"LightEffects", L"Debris" };
static const int kGfxDetailCount[8] = { 8, 4, 4, 4, 2, 3, 2, 3 };
// Level of each row that matches each quality preset (bridge kPresetLevel; Xbox One, Very low .. Ultra, Xbox One X,
// PS4, PS4 Pro).
static const int kGfxPresetCount = 9;
static const int kGfxPresetLevel[8][kGfxPresetCount] = {
    { 3, 0, 1, 4, 4, 6, 6, 4, 6 }, { 1, 1, 1, 1, 1, 1, 1, 1, 1 }, { 0, 0, 0, 1, 2, 2, 1, 1, 1 }, { 0, 0, 0, 1, 2, 2, 1, 1, 1 },
    { 0, 0, 0, 1, 1, 1, 1, 1, 1 }, { 1, 1, 1, 1, 1, 1, 1, 1, 1 }, { 1, 1, 1, 1, 1, 1, 1, 1, 1 }, { 1, 1, 1, 1, 1, 1, 1, 1, 1 } };
// The Xbox One X and the PS4 Pro render 2880x1620 and the PS4 1920x1080 whatever the screen is: their render scale
// is the one nearest to that many lines (bridge ConsoleScale).
static int GfxPresetLevel(int d, int preset, int outputH)
{
    if (d == 0 && (preset == 6 || preset == 7 || preset == 8))
    {
        const float lines = preset == 7 ? 1080.0f : 1620.0f;
        static const float scale[8] = { 0.5f, 0.6667f, 0.75f, 0.8333f, 1.0f, 1.25f, 1.5f, 2.0f };   // bridge kPctScale
        int best = 0;
        float bestDiff = 1e9f;
        for (int i = 0; i < 8; ++i)
        {
            float diff = scale[i] * outputH - lines;
            if (diff < 0) diff = -diff;
            if (diff < bestDiff) { bestDiff = diff; best = i; }
        }
        return best;
    }
    return kGfxPresetLevel[d][preset >= 0 && preset < kGfxPresetCount ? preset : 0];
}
static void GfxDetailsFromPreset(LauncherConfig *cfg)
{
    for (int d = 0; d < 8; ++d) cfg->gfxDetail[d] = GfxPresetLevel(d, cfg->gfxPreset, cfg->height);
}

static void SetDefaultConfig(LauncherConfig *cfg)
{
    cfg->width = 1920;
    cfg->height = 1080;
    wcscpy_s(cfg->windowMode, 32, L"Borderless");
    cfg->vsync = 1;
    cfg->gfxPreset = 0;
    cfg->fpsLimit = 60;
    cfg->upscaler = 0;
    cfg->upscalerMode = 0;
    cfg->fsrSharpness = 30;
    GfxDetailsFromPreset(cfg);
    cfg->gamePath[0] = L'\0';
    wcscpy_s(cfg->savePath, MAX_PATH, L".\\save");
    cfg->diagnostics = 1;
    cfg->verboseLog = 0;  // debug mode: full logs + frame captures (ini key DebugMode)
    cfg->d3d12Debug = 0;
    cfg->gfxDiag = 0;
    cfg->autoRestart = 0;
    cfg->skipIntro = 0;
    wcscpy_s(cfg->uiLang, 8, L"pt");
    cfg->textLang[0] = L'\0';
    cfg->voiceLang[0] = L'\0';
    wcscpy_s(cfg->playerName, 32, L"Player 1");
    wcscpy_s(cfg->photoFormat, 8, L"png");
    cfg->musicEnabled = 0;
    cfg->musicShuffle = 0;
    cfg->musicSpotify = 0;
    cfg->overlayCards = 1;
    cfg->overlayNotices = 1;
    wcscpy_s(cfg->cardCorner, 16, L"BottomLeft");
    cfg->cardOpacity = 100;
    cfg->musicPlaylist[0] = L'\0';
    cfg->minimizeOnPlay = 1;
    cfg->onlineOn = 0;
    cfg->onlineUpnp = 0;
    wcscpy_s(cfg->theme, 8, L"dark");
}

// onrush.ini [Graphics] Upscaler values, by LauncherConfig::upscaler
static const wchar_t *const kUpscalerIni[] = { L"TAA", L"FSR", L"DLSS" };
static const wchar_t *const kUpsModeIni[] = { L"Custom", L"UltraPerformance", L"Performance", L"Balanced", L"Quality", L"Native" };

// Upscaler and detail rows: also written by the game's GRAPHICS page, so read again when the game closes.
// [Graphics] DetailLevels=1 marks the current format (level indexes); older inis had 0 = AUTO and the
// levels shifted by one (debris: 1 few, 2 many).
static void LoadGfxDetails(const wchar_t *iniPath, LauncherConfig *cfg)
{
    wchar_t u[16] = {};
    GetPrivateProfileStringW(L"Graphics", L"Upscaler", kUpscalerIni[cfg->upscaler >= 0 && cfg->upscaler < 3 ? cfg->upscaler : 0], u, 16, iniPath);
    // "FSR2" from older versions = FSR
    cfg->upscaler = (_wcsicmp(u, L"FSR") == 0 || _wcsicmp(u, L"FSR2") == 0) ? 1 : _wcsicmp(u, L"DLSS") == 0 ? 2 : 0;
    wchar_t m[24] = {};
    GetPrivateProfileStringW(L"Graphics", L"UpscalerMode", kUpsModeIni[0], m, 24, iniPath);
    cfg->upscalerMode = 0;
    for (int i = 0; i < (int)_countof(kUpsModeIni); ++i) if (_wcsicmp(m, kUpsModeIni[i]) == 0) cfg->upscalerMode = i;
    int sharp = (int)GetPrivateProfileIntW(L"Graphics", L"FsrSharpness", 30, iniPath);
    cfg->fsrSharpness = sharp < 0 || sharp > 100 ? 30 : (sharp + 5) / 10 * 10;
    bool levels = GetPrivateProfileIntW(L"Graphics", L"DetailLevels", 0, iniPath) >= 1;
    for (int d = 0; d < 8; ++d)
    {
        int v = (int)GetPrivateProfileIntW(L"Graphics", kGfxDetailKeys[d], -1, iniPath);
        if (!levels && v >= 1) v = (d == 7 && v == 2) ? 2 : v - 1;
        else if (!levels) v = -1;
        cfg->gfxDetail[d] = v >= 0 && v < kGfxDetailCount[d] ? v : GfxPresetLevel(d, cfg->gfxPreset, cfg->height);
    }
}

// The music balloon and the notices have their own switches; an older ini has one, Enabled, for both.
static void ReadOverlaySwitches(LauncherConfig* cfg, const wchar_t* iniPath)
{
    const int both = GetPrivateProfileIntW(L"Overlay", L"Enabled", -1, iniPath);
    cfg->overlayCards = GetPrivateProfileIntW(L"Overlay", L"Music", both >= 0 ? both : cfg->overlayCards, iniPath);
    cfg->overlayNotices = GetPrivateProfileIntW(L"Overlay", L"Notices", both >= 0 ? both : cfg->overlayNotices, iniPath);
}

static void LoadConfigFile(const wchar_t *iniPath, LauncherConfig *cfg)
{
    DWORD attr = GetFileAttributesW(iniPath);
    if (attr == INVALID_FILE_ATTRIBUTES)
    {
        SetDefaultConfig(cfg);
        return;
    }

    cfg->width = GetPrivateProfileIntW(L"Display", L"Width", cfg->width, iniPath);
    cfg->height = GetPrivateProfileIntW(L"Display", L"Height", cfg->height, iniPath);
    GetPrivateProfileStringW(L"Display", L"WindowMode", cfg->windowMode, cfg->windowMode, 32, iniPath);
    cfg->vsync = GetPrivateProfileIntW(L"Display", L"VSync", cfg->vsync, iniPath);
    cfg->gfxPreset = GetPrivateProfileIntW(L"Graphics", L"Preset", cfg->gfxPreset, iniPath);
    cfg->fpsLimit = GetPrivateProfileIntW(L"Graphics", L"FpsLimit", cfg->fpsLimit, iniPath);
    LoadGfxDetails(iniPath, cfg);
    GetPrivateProfileStringW(L"System", L"GamePath", cfg->gamePath, cfg->gamePath, MAX_PATH, iniPath);
    GetPrivateProfileStringW(L"System", L"SavePath", cfg->savePath, cfg->savePath, MAX_PATH, iniPath);
    cfg->diagnostics = GetPrivateProfileIntW(L"System", L"Diagnostics", cfg->diagnostics, iniPath);
    cfg->verboseLog = GetPrivateProfileIntW(L"System", L"DebugMode", cfg->verboseLog, iniPath);
    cfg->d3d12Debug = GetPrivateProfileIntW(L"Graphics", L"D3D12Debug", cfg->d3d12Debug, iniPath);
    cfg->gfxDiag = GetPrivateProfileIntW(L"Graphics", L"GfxDiag", cfg->gfxDiag, iniPath);
    cfg->skipIntro = GetPrivateProfileIntW(L"System", L"SkipIntro", cfg->skipIntro, iniPath);
    cfg->autoRestart = GetPrivateProfileIntW(L"System", L"AutoRestart", cfg->autoRestart, iniPath);
    GetPrivateProfileStringW(L"Language", L"Launcher", cfg->uiLang, cfg->uiLang, 8, iniPath);
    GetPrivateProfileStringW(L"Language", L"Text", cfg->textLang, cfg->textLang, 16, iniPath);
    GetPrivateProfileStringW(L"Language", L"Voice", cfg->voiceLang, cfg->voiceLang, 16, iniPath);
    GetPrivateProfileStringW(L"Player", L"Name", cfg->playerName, cfg->playerName, 32, iniPath);
    if (!cfg->playerName[0]) wcscpy_s(cfg->playerName, 32, L"Player 1");
    GetPrivateProfileStringW(L"Photo", L"Format", cfg->photoFormat, cfg->photoFormat, 8, iniPath);
    if (_wcsicmp(cfg->photoFormat, L"jpg") != 0) wcscpy_s(cfg->photoFormat, 8, L"png");
    cfg->musicEnabled = GetPrivateProfileIntW(L"Music", L"Enabled", cfg->musicEnabled, iniPath);
    cfg->musicShuffle = GetPrivateProfileIntW(L"Music", L"Shuffle", cfg->musicShuffle, iniPath);
    cfg->musicSpotify = GetPrivateProfileIntW(L"Music", L"Spotify", cfg->musicSpotify, iniPath);
    ReadOverlaySwitches(cfg, iniPath);
    GetPrivateProfileStringW(L"Overlay", L"Corner", cfg->cardCorner, cfg->cardCorner, 16, iniPath);
    cfg->cardOpacity = GetPrivateProfileIntW(L"Overlay", L"Opacity", cfg->cardOpacity, iniPath);
    GetPrivateProfileStringW(L"Music", L"Playlist", cfg->musicPlaylist, cfg->musicPlaylist, 64, iniPath);
    const int oldMode = GetPrivateProfileIntW(L"Online", L"Mode", 0, iniPath);   // 0.4.2: 0 off, 1 create, 2 join
    const int on = GetPrivateProfileIntW(L"Online", L"Enabled", -1, iniPath);
    cfg->onlineOn = on >= 0 ? on != 0 : oldMode == 1 || oldMode == 2;
    cfg->onlineUpnp = GetPrivateProfileIntW(L"Online", L"OpenPort", cfg->onlineUpnp, iniPath) != 0;
    cfg->minimizeOnPlay = GetPrivateProfileIntW(L"Launcher", L"MinimizeOnPlay", cfg->minimizeOnPlay, iniPath);
    // ini written before "Minimizar o launcher ao jogar" became on by default (v0.2.0): turn it on once
    if (GetPrivateProfileIntW(L"Launcher", L"ConfigVersion", 0, iniPath) < 2) cfg->minimizeOnPlay = 1;
    GetPrivateProfileStringW(L"Launcher", L"Theme", cfg->theme, cfg->theme, 8, iniPath);
    if (_wcsicmp(cfg->theme, L"light") != 0) wcscpy_s(cfg->theme, 8, L"dark");
}

static void SaveConfigFile(const wchar_t *iniPath, const LauncherConfig *cfg)
{
    wchar_t buf[64];
    swprintf_s(buf, 64, L"%d", cfg->width);
    WritePrivateProfileStringW(L"Display", L"Width", buf, iniPath);

    swprintf_s(buf, 64, L"%d", cfg->height);
    WritePrivateProfileStringW(L"Display", L"Height", buf, iniPath);

    WritePrivateProfileStringW(L"Display", L"WindowMode", cfg->windowMode, iniPath);

    swprintf_s(buf, 64, L"%d", cfg->vsync);
    WritePrivateProfileStringW(L"Display", L"VSync", buf, iniPath);
    swprintf_s(buf, 64, L"%d", cfg->gfxPreset);
    WritePrivateProfileStringW(L"Graphics", L"Preset", buf, iniPath);
    swprintf_s(buf, 64, L"%d", cfg->fpsLimit);
    WritePrivateProfileStringW(L"Graphics", L"FpsLimit", buf, iniPath);
    WritePrivateProfileStringW(L"Graphics", L"Upscaler", kUpscalerIni[cfg->upscaler >= 0 && cfg->upscaler < 3 ? cfg->upscaler : 0], iniPath);
    WritePrivateProfileStringW(L"Graphics", L"UpscalerMode", kUpsModeIni[cfg->upscalerMode >= 0 && cfg->upscalerMode < (int)_countof(kUpsModeIni) ? cfg->upscalerMode : 0], iniPath);
    swprintf_s(buf, 64, L"%d", cfg->fsrSharpness);
    WritePrivateProfileStringW(L"Graphics", L"FsrSharpness", buf, iniPath);
    for (int d = 0; d < 8; ++d)
    {
        swprintf_s(buf, 64, L"%d", cfg->gfxDetail[d]);
        WritePrivateProfileStringW(L"Graphics", kGfxDetailKeys[d], buf, iniPath);
    }
    WritePrivateProfileStringW(L"Graphics", L"DetailLevels", L"1", iniPath);

    WritePrivateProfileStringW(L"System", L"GamePath", cfg->gamePath, iniPath);
    WritePrivateProfileStringW(L"System", L"SavePath", cfg->savePath, iniPath);

    swprintf_s(buf, 64, L"%d", cfg->diagnostics);
    WritePrivateProfileStringW(L"System", L"Diagnostics", buf, iniPath);

    swprintf_s(buf, 64, L"%d", cfg->verboseLog);
    WritePrivateProfileStringW(L"System", L"DebugMode", buf, iniPath);
    WritePrivateProfileStringW(L"System", L"FrameDumps", nullptr, iniPath);  // v0.1.1 key
    WritePrivateProfileStringW(L"System", L"VerboseLog", nullptr, iniPath);  // old key (was always 1, unused)

    swprintf_s(buf, 64, L"%d", cfg->d3d12Debug);
    WritePrivateProfileStringW(L"Graphics", L"D3D12Debug", buf, iniPath);
    swprintf_s(buf, 64, L"%d", cfg->gfxDiag);
    WritePrivateProfileStringW(L"Graphics", L"GfxDiag", buf, iniPath);
    WritePrivateProfileStringW(L"System", L"QuickGameplay", nullptr, iniPath);  // option removed: drop the old key
    swprintf_s(buf, 64, L"%d", cfg->skipIntro);
    WritePrivateProfileStringW(L"System", L"SkipIntro", buf, iniPath);
    WritePrivateProfileStringW(L"Language", L"Launcher", cfg->uiLang, iniPath);
    WritePrivateProfileStringW(L"Language", L"Text", cfg->textLang, iniPath);
    WritePrivateProfileStringW(L"Language", L"Voice", cfg->voiceLang, iniPath);
    WritePrivateProfileStringW(L"Player", L"Name", cfg->playerName, iniPath);
    WritePrivateProfileStringW(L"Photo", L"Format", cfg->photoFormat, iniPath);
    swprintf_s(buf, 64, L"%d", cfg->musicEnabled);
    WritePrivateProfileStringW(L"Music", L"Enabled", buf, iniPath);
    swprintf_s(buf, 64, L"%d", cfg->musicShuffle);
    WritePrivateProfileStringW(L"Music", L"Shuffle", buf, iniPath);
    swprintf_s(buf, 64, L"%d", cfg->musicSpotify);
    WritePrivateProfileStringW(L"Music", L"Spotify", buf, iniPath);
    swprintf_s(buf, 64, L"%d", cfg->overlayCards);
    WritePrivateProfileStringW(L"Overlay", L"Music", buf, iniPath);
    swprintf_s(buf, 64, L"%d", cfg->overlayNotices);
    WritePrivateProfileStringW(L"Overlay", L"Notices", buf, iniPath);
    swprintf_s(buf, 64, L"%d", cfg->overlayCards || cfg->overlayNotices);
    WritePrivateProfileStringW(L"Overlay", L"Enabled", buf, iniPath);
    WritePrivateProfileStringW(L"Overlay", L"Corner", cfg->cardCorner, iniPath);
    swprintf_s(buf, 64, L"%d", cfg->cardOpacity);
    WritePrivateProfileStringW(L"Overlay", L"Opacity", buf, iniPath);
    WritePrivateProfileStringW(L"Music", L"Volume", nullptr, iniPath);   // gone: the playlist follows the game music volume
    WritePrivateProfileStringW(L"Music", L"Playlist", cfg->musicPlaylist, iniPath);
    WritePrivateProfileStringW(L"Online", L"Enabled", cfg->onlineOn ? L"1" : L"0", iniPath);
    WritePrivateProfileStringW(L"Online", L"Mode", nullptr, iniPath);
    WritePrivateProfileStringW(L"Online", L"Address", nullptr, iniPath);
    WritePrivateProfileStringW(L"Online", L"OpenPort", cfg->onlineUpnp ? L"1" : L"0", iniPath);
    swprintf_s(buf, 64, L"%d", cfg->minimizeOnPlay);
    WritePrivateProfileStringW(L"Launcher", L"MinimizeOnPlay", buf, iniPath);
    WritePrivateProfileStringW(L"Launcher", L"Theme", cfg->theme, iniPath);
    WritePrivateProfileStringW(L"Launcher", L"ConfigVersion", L"2", iniPath);
}

static void GetEffectiveGameDir(const LauncherConfig *cfg, wchar_t *outPath, size_t maxLen)
{
    if (cfg && cfg->gamePath[0] != L'\0')
    {
        if (PathIsRelativeW(cfg->gamePath))
        {
            wchar_t combined[MAX_PATH];
            swprintf_s(combined, MAX_PATH, L"%ls\\%ls", g_exeDir, cfg->gamePath);
            wchar_t normalized[MAX_PATH];
            if (GetFullPathNameW(combined, MAX_PATH, normalized, nullptr) > 0)
            {
                wcscpy_s(outPath, maxLen, normalized);
                return;
            }
        }
        else
        {
            wcscpy_s(outPath, maxLen, cfg->gamePath);
            return;
        }
    }

    // 1. Check local directory where RushLauncher is located
    wchar_t localExe[MAX_PATH];
    swprintf_s(localExe, MAX_PATH, L"%ls\\game_release_xbox.exe", g_exeDir);
    if (GetFileAttributesW(localExe) != INVALID_FILE_ATTRIBUTES)
    {
        wcscpy_s(outPath, maxLen, g_exeDir);
        return;
    }

    // 2. Check candidate directories
    const wchar_t *candidates[] = {
        L"..\\onrush\\stage\\Mount",
        L"..\\..\\onrush\\stage\\Mount",
        L"stage\\Mount",
        L"..\\stage\\Mount",
        L"..\\..\\analysis\\onrush\\stage\\Mount",
        L"..\\onrush"
    };

    for (const wchar_t *cand : candidates)
    {
        wchar_t candidateFull[MAX_PATH];
        swprintf_s(candidateFull, MAX_PATH, L"%ls\\%ls", g_exeDir, cand);
        wchar_t normalized[MAX_PATH];
        if (GetFullPathNameW(candidateFull, MAX_PATH, normalized, nullptr) > 0)
        {
            wchar_t testExe[MAX_PATH];
            swprintf_s(testExe, MAX_PATH, L"%ls\\game_release_xbox.exe", normalized);
            if (GetFileAttributesW(testExe) != INVALID_FILE_ATTRIBUTES)
            {
                wcscpy_s(outPath, maxLen, normalized);
                return;
            }
        }
    }

    // Fallback to g_exeDir
    wcscpy_s(outPath, maxLen, g_exeDir);
}

// ============================================================================
// UI Log Appender
// ============================================================================

// Every line is kept with the views it belongs to; the edit control shows the ones the chosen tab and the filter
// text let through. Views: 1 game, 2 shaders, 4 launcher, 8 problems (a line can be in several).
struct LogLine { std::wstring text; int views; };
static std::vector<LogLine> g_logLines;
static int g_logTab = 0;   // 0 all, 1 game, 2 shaders, 3 launcher, 4 problems
static std::wstring g_logFilter;
static bool g_logAuto = true;
static int g_logCount[5] = {};
static HWND g_hLogTab[5] = {}, g_hLogFilter = nullptr, g_hLogAuto = nullptr, g_hLogDirBtn = nullptr;
static void LogRefreshTabs();   // launcher_ui.inc

static std::wstring LowerW(const std::wstring &s)
{
    std::wstring o = s;
    for (wchar_t &c : o) c = (wchar_t)towlower(c);
    return o;
}

static int ClassifyLogLine(const std::wstring &t)
{
    static const wchar_t *kLauncherTags[] = { L"[LAUNCHER", L"[Setup", L"[Controles", L"[Online", L"[Shaders", L"[Perfil", L"[Update",
                                              L"[Fotos", L"[Playlist", L"[Conquistas", L"[Relatório", L"[Report" };
    int v = 0;
    bool launcher = false;
    for (const wchar_t *tag : kLauncherTags) if (t.compare(0, wcslen(tag), tag) == 0) launcher = true;
    v |= launcher ? 4 : 1;
    const std::wstring l = LowerW(t);
    if (l.find(L"shader") != std::wstring::npos) v |= 2;
    static const wchar_t *kBad[] = { L"error", L"erro", L"falh", L"fail", L"exce", L"critical", L"não foi possível", L"crash", L"0xc0000", L"denied" };
    for (const wchar_t *b : kBad) if (l.find(b) != std::wstring::npos) { v |= 8; break; }
    return v;
}

static bool LogLineShown(const LogLine &ln)
{
    if (g_logTab != 0 && !(ln.views & (1 << (g_logTab - 1)))) return false;
    return g_logFilter.empty() || LowerW(ln.text).find(g_logFilter) != std::wstring::npos;
}

static void LogRebuildView()
{
    for (int &c : g_logCount) c = 0;
    std::wstring all;
    for (const LogLine &ln : g_logLines)
    {
        ++g_logCount[0];
        for (int k = 1; k < 5; ++k) if (ln.views & (1 << (k - 1))) ++g_logCount[k];
        if (LogLineShown(ln)) { all += ln.text; all += L"\r\n"; }
    }
    if (g_hLogEdit && IsWindow(g_hLogEdit))
    {
        SetWindowTextW(g_hLogEdit, all.c_str());
        if (g_logAuto) SendMessageW(g_hLogEdit, EM_LINESCROLL, 0, 0x7FFFFFF);
    }
    LogRefreshTabs();
}

static void AppendLogText(const wchar_t *text)
{
    if (!text) return;
    bool rebuild = false;
    std::wstring shown;
    const wchar_t *p = text;
    while (*p)
    {
        const wchar_t *e = wcschr(p, L'\n');
        std::wstring line(p, e ? e : p + wcslen(p));
        p = e ? e + 1 : p + line.size();
        while (!line.empty() && line.back() == L'\r') line.pop_back();
        if (line.empty()) continue;
        LogLine ln = { line, ClassifyLogLine(line) };
        ++g_logCount[0];
        for (int k = 1; k < 5; ++k) if (ln.views & (1 << (k - 1))) ++g_logCount[k];
        if (LogLineShown(ln)) { shown += ln.text; shown += L"\r\n"; }
        g_logLines.push_back(std::move(ln));
    }
    if (g_logLines.size() > 20000) { g_logLines.erase(g_logLines.begin(), g_logLines.begin() + 5000); rebuild = true; }
    if (rebuild) { LogRebuildView(); return; }
    if (!shown.empty() && g_hLogEdit && IsWindow(g_hLogEdit))
    {
        const int first = (int)SendMessageW(g_hLogEdit, EM_GETFIRSTVISIBLELINE, 0, 0);
        const int len = GetWindowTextLengthW(g_hLogEdit);
        SendMessageW(g_hLogEdit, EM_SETSEL, (WPARAM)len, (LPARAM)len);
        SendMessageW(g_hLogEdit, EM_REPLACESEL, FALSE, (LPARAM)shown.c_str());
        if (g_logAuto) SendMessageW(g_hLogEdit, EM_SCROLLCARET, 0, 0);
        else SendMessageW(g_hLogEdit, EM_LINESCROLL, 0, first - (int)SendMessageW(g_hLogEdit, EM_GETFIRSTVISIBLELINE, 0, 0));
    }
    LogRefreshTabs();
}

static void LogPrintf(const wchar_t *fmt, ...)
{
    wchar_t buf[2048];
    va_list args;
    va_start(args, fmt);
    _vsnwprintf_s(buf, 2048, _TRUNCATE, fmt, args);
    va_end(args);

    if (g_hMainWnd && IsWindow(g_hMainWnd))
    {
        wchar_t *heapMsg = _wcsdup(buf);
        PostMessageW(g_hMainWnd, WM_APPEND_LOG, 0, (LPARAM)heapMsg);
    }

    if (g_exeDir[0] != L'\0')
    {
        wchar_t logPath[MAX_PATH];
        swprintf_s(logPath, MAX_PATH, L"%ls\\onrush_launcher.log", g_exeDir);
        // one log per launcher run; the previous one is kept as onrush_launcher.prev.log
        static volatile LONG s_rotated = 0;
        if (!s_rotated && InterlockedExchange(&s_rotated, 1) == 0)
        {
            wchar_t prevPath[MAX_PATH];
            swprintf_s(prevPath, MAX_PATH, L"%ls\\onrush_launcher.prev.log", g_exeDir);
            MoveFileExW(logPath, prevPath, MOVEFILE_REPLACE_EXISTING);
        }
        HANDLE hFile = CreateFileW(logPath, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
                                   FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hFile != INVALID_HANDLE_VALUE)
        {
            int utf8Len = WideCharToMultiByte(CP_UTF8, 0, buf, -1, nullptr, 0, nullptr, nullptr);
            if (utf8Len > 1)
            {
                std::vector<char> utf8Buf(utf8Len);
                WideCharToMultiByte(CP_UTF8, 0, buf, -1, utf8Buf.data(), utf8Len, nullptr, nullptr);
                DWORD written = 0;
                WriteFile(hFile, utf8Buf.data(), utf8Len - 1, &written, nullptr);
            }
            FlushFileBuffers(hFile);
            CloseHandle(hFile);
        }
    }
}

// ============================================================================
// System Telemetry Helper
// ============================================================================

struct SysSpecs
{
    DWORD cores;
    DWORDLONG ramTotalMB;
    DWORDLONG ramAvailMB;
    bool hasSSE42;
    bool hasAVX;
    bool hasAVX2;
};

static SysSpecs GetHostSpecs()
{
    SysSpecs specs = {};
    SYSTEM_INFO sysInfo = {};
    GetSystemInfo(&sysInfo);
    specs.cores = sysInfo.dwNumberOfProcessors;

    MEMORYSTATUSEX mem = { sizeof(mem) };
    GlobalMemoryStatusEx(&mem);
    specs.ramTotalMB = mem.ullTotalPhys / (1024 * 1024);
    specs.ramAvailMB = mem.ullAvailPhys / (1024 * 1024);

    int cpuInfo[4] = {};
    __cpuid(cpuInfo, 1);
    specs.hasSSE42 = (cpuInfo[2] & (1 << 20)) != 0;
    specs.hasAVX   = (cpuInfo[2] & (1 << 28)) != 0;

    __cpuid(cpuInfo, 7);
    specs.hasAVX2  = (cpuInfo[1] & (1 << 5)) != 0;
    return specs;
}

// ============================================================================
// Game Supervisor Worker Thread
// ============================================================================

struct ModuleRecord
{
    ULONG_PTR base;
    ULONG_PTR size;
    wchar_t name[MAX_PATH];
    wchar_t path[MAX_PATH];
};

// The playlist feature is parked until it is better integrated in the game: no tab, no drag-and-drop and
// nothing is passed to the game. Set to 0 to bring it back (all the code is still in playlist_ui.inc).
#define PLAYLIST_HIDDEN   0
static bool ProfUnlocked(const std::wstring &name);  // profiles_ui.inc
static bool ProfAllUnlocked(const std::wstring &name);
static bool ProfConsoleLiveries(const std::wstring &name);
static bool ProfOfflineEconomy(const std::wstring &name);
static bool ProfShortChallenges(const std::wstring &name);
static void KbSetGameEnv();                          // controls_ui.inc
// The game's Options > CHANGE USER (bridge profile_switch.inc) writes the chosen profile to onrush.ini
// [Player] SwitchTo and ends with this exit code; the launcher then starts it again with that profile.
static const DWORD kExitProfileSwitch = 0x52530050;
static volatile bool g_profileSwitchLaunch = false;  // this start follows a switch: skip the intro, show the notice

// Launchers up to v0.3.0 copied the console's D3DCompiler_47.dll next to the game. Nothing uses it (the
// bridge loads the Windows one), but being in the game folder it wins the DLL search for anything loading
// it by name: RenderDoc then fails to build its shaders and the game crashes under capture. Removed only
// when it is byte-for-byte the console file from <game>\EmbeddedXvd, so a DLL the user put there stays.
static void RemoveConsoleD3DCompiler(const wchar_t *gameDir)
{
    wchar_t here[MAX_PATH], console[MAX_PATH];
    swprintf_s(here, MAX_PATH, L"%ls\\D3DCompiler_47.dll", gameDir);
    swprintf_s(console, MAX_PATH, L"%ls\\EmbeddedXvd\\Windows\\System32\\D3DCompiler_47.dll", gameDir);
    auto readAll = [](const wchar_t *p, std::vector<BYTE> &out) {
        HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER sz = {}; DWORD got = 0;
        bool ok = GetFileSizeEx(h, &sz) && sz.QuadPart > 0 && sz.QuadPart < (64ll << 20);
        if (ok) { out.resize((size_t)sz.QuadPart); ok = ReadFile(h, out.data(), (DWORD)out.size(), &got, nullptr) && got == out.size(); }
        CloseHandle(h);
        return ok;
    };
    std::vector<BYTE> a, b;
    if (!readAll(here, a) || !readAll(console, b) || a != b) return;
    if (DeleteFileW(here)) LogPrintf(L"[LAUNCHER] Removida a cópia antiga do D3DCompiler_47.dll do console da pasta do jogo\r\n");
    else LogPrintf(L"[LAUNCHER] Não foi possível remover D3DCompiler_47.dll do console (erro %lu)\r\n", GetLastError());
}

#include "mods_build.inc"
#include "splash.inc"

static DWORD WINAPI GameSupervisorThread(LPVOID lpParam)
{
    LauncherConfig *cfg = (LauncherConfig *)lpParam;

    wchar_t gameDir[MAX_PATH] = {};
    GetEffectiveGameDir(cfg, gameDir, MAX_PATH);

    wchar_t iniPath[MAX_PATH];
    swprintf_s(iniPath, MAX_PATH, L"%ls\\onrush.ini", g_exeDir);
    SaveConfigFile(iniPath, cfg);

    if (_wcsicmp(gameDir, g_exeDir) != 0)
    {
        wchar_t gameIniPath[MAX_PATH];
        swprintf_s(gameIniPath, MAX_PATH, L"%ls\\onrush.ini", gameDir);
        SaveConfigFile(gameIniPath, cfg);
    }

    wchar_t envBuf[64];
    swprintf_s(envBuf, 64, L"%d", cfg->width);
    SetEnvironmentVariableW(L"ONRUSH_RES_WIDTH", envBuf);

    swprintf_s(envBuf, 64, L"%d", cfg->height);
    SetEnvironmentVariableW(L"ONRUSH_RES_HEIGHT", envBuf);

    SetEnvironmentVariableW(L"ONRUSH_WINDOW_MODE", cfg->windowMode);

    swprintf_s(envBuf, 64, L"%d", cfg->vsync);
    SetEnvironmentVariableW(L"ONRUSH_VSYNC", envBuf);
    // In-game GRAPHICS rows (bridge gfx_options.inc): start values, and the ini the game writes changes to.
    swprintf_s(envBuf, 64, L"%d", cfg->gfxPreset);
    SetEnvironmentVariableW(L"ONRUSH_GFX_PRESET", envBuf);
    swprintf_s(envBuf, 64, L"%d", cfg->fpsLimit);
    SetEnvironmentVariableW(L"ONRUSH_FPS_LIMIT", envBuf);
    SetEnvironmentVariableW(L"ONRUSH_INI", iniPath);
    SplashSetGameEnv();
    {   // what the player is doing, written by the bridge for Discord (presence.inc)
        std::wstring presence = iniPath;
        presence = presence.substr(0, presence.find_last_of(L"\\/") + 1) + L"presence.txt";
        DeleteFileW(presence.c_str());
        SetEnvironmentVariableW(L"ONRUSH_PRESENCE", presence.c_str());
    }
    SetEnvironmentVariableW(L"ONRUSH_LAUNCHER", L"1");   // the game was started by RushLauncher (profile switch)

    swprintf_s(envBuf, 64, L"%d", cfg->d3d12Debug);
    SetEnvironmentVariableW(L"ONRUSH_D3D12_DEBUG", envBuf);
    SetEnvironmentVariableW(L"ONRUSH_GFX_DIAG", cfg->gfxDiag ? L"1" : nullptr);
    // the diagnostic option also traces GPU work, so a hang or removed device names the shader in the log
    SetEnvironmentVariableW(L"ONRUSH_BREADCRUMBS", cfg->gfxDiag ? L"1" : nullptr);
    // 2 = page faults only; cheap, so always on: a removed device then says whether a bad GPU address caused it
    SetEnvironmentVariableW(L"ONRUSH_DRED", L"2");
    // debug mode: full bridge log + periodic frame_*.bmp captures in the game folder
    g_debugMode = cfg->verboseLog != 0;
    g_firstChanceLogged = 0;
    SetEnvironmentVariableW(L"ONRUSH_FRAME_DUMPS", g_debugMode ? L"1" : nullptr);
    SetEnvironmentVariableW(L"ONRUSH_VERBOSE_LOG", g_debugMode ? L"1" : nullptr);

    // Quick test mode ("RushLauncher.exe -gameplay", developer tests only): the bridge skips the boot screens.
    {
        const wchar_t *cl = GetCommandLineW();
        bool qg = cl && wcsstr(cl, L"-gameplay");
        SetEnvironmentVariableW(L"ONRUSH_GAMEPLAY", qg ? L"1" : nullptr);
        bool switched = g_profileSwitchLaunch;
        g_profileSwitchLaunch = false;
        SetEnvironmentVariableW(L"ONRUSH_SKIP_INTRO", cfg->skipIntro || switched ? L"1" : nullptr);
        SetEnvironmentVariableW(L"ONRUSH_PROFILE_SWITCHED", switched ? L"1" : nullptr);
    }
    // Game languages: text via kernelx GetUserDefaultLocaleName, voice via the bridge's audio-table patch.
    SetEnvironmentVariableW(L"ONRUSH_TEXT_LANG", cfg->textLang[0] ? cfg->textLang : nullptr);
    SetEnvironmentVariableW(L"ONRUSH_VOICE_LANG", cfg->voiceLang[0] ? cfg->voiceLang : nullptr);
    // Player name (gamertag in game) and where Connected Storage saves go: <save folder>\<name>\...
    SetEnvironmentVariableW(L"ONRUSH_PLAYER_NAME", cfg->playerName[0] ? cfg->playerName : nullptr);
    // Photo export (F12): saved to <game folder>\\Fotos at the output resolution, without the HUD.
    // Keyboard as a controller ("Controles" tab): onrush.ini [Keyboard] -> ONRUSH_KEYMAP for the bridge.
    KbSetGameEnv();
    SetEnvironmentVariableW(L"ONRUSH_PHOTO_FORMAT", _wcsicmp(cfg->photoFormat, L"jpg") == 0 ? L"jpg" : L"png");
    // Own playlist (launcher "Playlist" tab): the bridge plays it in place of the game music. It gets the
    // chosen playlist even when "own music" is off: the game's PLAYLIST options can switch it on.
    {
        wchar_t pl[MAX_PATH] = {};
        if (!PLAYLIST_HIDDEN && cfg->musicPlaylist[0])
        {
            swprintf_s(pl, MAX_PATH, L"%ls\\playlists\\%ls.m3u8", g_exeDir, cfg->musicPlaylist);
            if (GetFileAttributesW(pl) == INVALID_FILE_ATTRIBUTES) pl[0] = 0;
        }
        SetEnvironmentVariableW(L"ONRUSH_MUSIC_PLAYLIST", pl[0] ? pl : nullptr);
        SetEnvironmentVariableW(L"ONRUSH_MUSIC_ENABLED", pl[0] ? (cfg->musicEnabled ? L"1" : L"0") : nullptr);
        SetEnvironmentVariableW(L"ONRUSH_MUSIC_SHUFFLE", pl[0] && cfg->musicShuffle ? L"1" : nullptr);
    }
    {
        wchar_t gameDir[MAX_PATH], saveDir[MAX_PATH];
        GetEffectiveGameDir(cfg, gameDir, MAX_PATH);
        if (!cfg->savePath[0]) wcscpy_s(saveDir, MAX_PATH, L"");
        else if (PathIsRelativeW(cfg->savePath)) PathCombineW(saveDir, gameDir, cfg->savePath);
        else wcscpy_s(saveDir, MAX_PATH, cfg->savePath);
        SetEnvironmentVariableW(L"ONRUSH_SAVE_DIR", saveDir[0] ? saveDir : nullptr);
    }

    // Prefer the branded copy (scripts/brand_exe.py): shows "ONRUSH(TM)" / onrush-pc.exe in Task Manager.
    wchar_t targetExe[MAX_PATH];
    swprintf_s(targetExe, MAX_PATH, L"%ls\\onrush-pc.exe", gameDir);
    if (GetFileAttributesW(targetExe) == INVALID_FILE_ATTRIBUTES)
        swprintf_s(targetExe, MAX_PATH, L"%ls\\game_release_xbox.exe", gameDir);

    DWORD exeAttr = GetFileAttributesW(targetExe);
    if (exeAttr == INVALID_FILE_ATTRIBUTES || (exeAttr & FILE_ATTRIBUTE_DIRECTORY))
    {
        LogPrintf(L"\r\n======================================================================\r\n");
        LogPrintf(L"[LAUNCHER ERROR] Executável do jogo não encontrado:\r\n  -> %ls\r\n", targetExe);
        LogPrintf(L"[LAUNCHER ERRO] Utilize a opção 'Pasta da Data do Jogo' (Browse...) para selecionar a pasta onde está game_release_xbox.exe.\r\n");
        LogPrintf(L"======================================================================\r\n\r\n");
        PostMessageW(g_hMainWnd, WM_GAME_EXITED, 0, (LPARAM)ERROR_FILE_NOT_FOUND);
        return 1;
    }

    RemoveConsoleD3DCompiler(gameDir);
    PrepareModsPack(gameDir);  // <game>\mods -> <game>\mods_build (src/launcher/mods_build.inc)

    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = {};

    LogPrintf(L"\r\n======================================================================\r\n");
    LogPrintf(L"[LAUNCHER] Disparando ONRUSH (Xbox One ERA) em ambiente supervisionado...\r\n");
    LogPrintf(L"[LAUNCHER] Pasta do Jogo: %ls\r\n", gameDir);
    LogPrintf(L"[LAUNCHER] Executável: %ls\r\n", targetExe);
    LogPrintf(L"[LAUNCHER] Resolução: %dx%d (%ls) | VSync: %ls\r\n",
              cfg->width, cfg->height, cfg->windowMode, cfg->vsync ? L"Ativo" : L"Desativado");
    LogPrintf(L"======================================================================\r\n\r\n");

    // Perfis tab, per profile (runtime switches, the bridge forwards them as launch args; save untouched):
    //  "Desbloquear tudo": the game's own -giveentitlements (beta / deluxe / pre-order) + -unlockall
    //      (item, crashtag, class-video and career-event checks answer "unlocked").
    //  "Desbloquear cosméticos": -giveentitlements + -unlockcosmetics (bridge forces only the item and
    //      crashtag checks exe+0x3D7180 / 0x3D7360; events stay as saved).
    //  "Pinturas exclusivas de console": -consoleliveries (bridge console_liveries.inc: the PS4 Blue and Xbox Green
    //      liveries are owned).
    //  "Economia offline": ONRUSH_GS_LOCAL=1 (bridge gs_local.inc answers the GameSparks economy on this PC).
    wchar_t cmdLine[MAX_PATH + 128];
    // The offline economy replaces the unlocks: with it on, "Desbloquear tudo" and "Desbloquear cosméticos" are ignored.
    // The console exclusive liveries (Xbox, PlayStation) are always on.
    bool economy = ProfOfflineEconomy(cfg->playerName);
    bool unlockAll = !economy && ProfAllUnlocked(cfg->playerName);
    bool unlockCosmetics = !economy && !unlockAll && ProfUnlocked(cfg->playerName);
    bool liveries = true;
    SetEnvironmentVariableW(L"ONRUSH_GS_LOCAL", economy ? L"1" : nullptr);
    SetEnvironmentVariableW(L"ONRUSH_SHORT_CHALLENGES", ProfShortChallenges(cfg->playerName) ? L"1" : nullptr);
    // Online tab: the bridge's LAN mode (src/d3d12_x/lan.inc)
    const bool online = cfg->onlineOn != 0;
    swprintf_s(cmdLine, L"\"%ls\"%ls%ls%ls", targetExe,
               unlockAll ? L" -giveentitlements -unlockall" : unlockCosmetics ? L" -giveentitlements -unlockcosmetics" : L"",
               liveries ? L" -consoleliveries" : L"", online ? L" -langame" : L"");
    if (online) LogPrintf(L"[Online] ligado\r\n");
    LogPrintf(L"[LAUNCHER] Perfil: %ls | desbloqueio: %ls%ls%ls\r\n", cfg->playerName,
              unlockAll ? L"tudo" : unlockCosmetics ? L"cosméticos" : L"nenhum", liveries ? L" + pinturas de console" : L"",
              economy ? L" | economia offline" : L"");

    // Only the debug option follows the game as a debugger (first-chance exceptions, debug output in this log):
    // NVIDIA DLSS does not start in a process that has a debugger. Crashes are logged by the bridge either way.
    const bool debugGame = g_debugMode;
    BOOL created = CreateProcessW(
        targetExe,
        cmdLine,
        nullptr,
        nullptr,
        FALSE,
        (debugGame ? DEBUG_ONLY_THIS_PROCESS : 0) | CREATE_SUSPENDED | CREATE_NO_WINDOW,  // game exe is console-subsystem: no CMD window
        nullptr,
        gameDir,
        &si,
        &pi
    );

    if (!created)
    {
        DWORD err = GetLastError();
        LogPrintf(L"[LAUNCHER ERROR] Falha ao criar processo do jogo (Erro Win32: %lu)\r\n", err);
        if (err == ERROR_FILE_NOT_FOUND)
        {
            LogPrintf(L"[LAUNCHER AJUDA] Erro Win32: 2 (ERROR_FILE_NOT_FOUND).\r\nVerifique se o caminho da pasta do jogo contém game_release_xbox.exe e todas as suas dependências.\r\n");
        }
        PostMessageW(g_hMainWnd, WM_GAME_EXITED, 0, (LPARAM)err);
        return 1;
    }

    g_hGameProcess = pi.hProcess;
    g_gamePid = pi.dwProcessId;
    PostMessageW(g_hMainWnd, WM_GAME_STARTED, 0, (LPARAM)pi.dwProcessId);

    LogPrintf(L"[LAUNCHER] Processo criado com sucesso! PID: %lu\r\n", pi.dwProcessId);

    ResumeThread(pi.hThread);

    std::vector<ModuleRecord> modules;
    DEBUG_EVENT evt = {};
    DWORD continueStatus = DBG_CONTINUE;

    while (debugGame && WaitForDebugEvent(&evt, INFINITE))
    {
        continueStatus = DBG_CONTINUE;

        switch (evt.dwDebugEventCode)
        {
        case CREATE_PROCESS_DEBUG_EVENT:
        {
            ModuleRecord mod = {};
            mod.base = (ULONG_PTR)evt.u.CreateProcessInfo.lpBaseOfImage;
            wcscpy_s(mod.name, MAX_PATH, L"game_release_xbox.exe");
            modules.push_back(mod);
            if (evt.u.CreateProcessInfo.hFile)
                CloseHandle(evt.u.CreateProcessInfo.hFile);
            break;
        }

        case LOAD_DLL_DEBUG_EVENT:
        {
            ModuleRecord mod = {};
            mod.base = (ULONG_PTR)evt.u.LoadDll.lpBaseOfDll;
            if (evt.u.LoadDll.hFile)
            {
                GetFinalPathNameByHandleW(evt.u.LoadDll.hFile, mod.path, MAX_PATH, FILE_NAME_NORMALIZED);
                const wchar_t *slash = wcsrchr(mod.path, L'\\');
                if (slash) wcscpy_s(mod.name, MAX_PATH, slash + 1);
                CloseHandle(evt.u.LoadDll.hFile);
            }
            modules.push_back(mod);
            break;
        }

        case OUTPUT_DEBUG_STRING_EVENT:
        {
            OUTPUT_DEBUG_STRING_INFO *pStr = &evt.u.DebugString;
            if (pStr->fUnicode)
            {
                size_t wchars = pStr->nDebugStringLength;
                wchar_t *wbuf = (wchar_t *)malloc((wchars + 2) * sizeof(wchar_t));
                if (wbuf)
                {
                    SIZE_T read = 0;
                    ReadProcessMemory(pi.hProcess, pStr->lpDebugStringData, wbuf, wchars * sizeof(wchar_t), &read);
                    wbuf[read / sizeof(wchar_t)] = L'\0';
                    LogPrintf(L"%ls", wbuf);
                    free(wbuf);
                }
            }
            else
            {
                char *buf = (char *)malloc(pStr->nDebugStringLength + 2);
                if (buf)
                {
                    SIZE_T read = 0;
                    ReadProcessMemory(pi.hProcess, pStr->lpDebugStringData, buf, pStr->nDebugStringLength, &read);
                    buf[read] = '\0';
                    wchar_t wmsg[2048] = {};
                    MultiByteToWideChar(CP_UTF8, 0, buf, -1, wmsg, 2048);
                    LogPrintf(L"%ls", wmsg);
                    free(buf);
                }
            }
            break;
        }

        case EXCEPTION_DEBUG_EVENT:
        {
            EXCEPTION_RECORD *pRec = &evt.u.Exception.ExceptionRecord;
            DWORD firstChance = evt.u.Exception.dwFirstChance;

            if (pRec->ExceptionCode == 0x80000003 || pRec->ExceptionCode == 0x40080201)
            {
                continueStatus = DBG_CONTINUE;
                break;
            }

            if (pRec->ExceptionCode == 0xE06D7363) // MSVC C++ Exception
            {
                if (firstChance)
                {
                    continueStatus = DBG_EXCEPTION_NOT_HANDLED;
                    break;
                }
            }

            wchar_t modName[MAX_PATH] = L"unknown";
            ULONG_PTR modOffset = 0;
            ULONG_PTR faultAddr = (ULONG_PTR)pRec->ExceptionAddress;
            ULONG_PTR bestBase = 0;
            for (const auto &m : modules)
            {
                if (faultAddr >= m.base && m.base > bestBase)
                {
                    bestBase = m.base;
                    wcscpy_s(modName, MAX_PATH, m.name);
                    modOffset = faultAddr - m.base;
                }
            }

            // first-chance exceptions are often handled by the game or the bridge and repeat a lot:
            // the first 30 per game session go to the log (all of them in debug mode)
            if (firstChance)
            {
                if (g_debugMode || ++g_firstChanceLogged <= 30)
                    LogPrintf(L"[LAUNCHER] Exceção First-Chance: 0x%08X no Endereço: %p (%ls + 0x%llX)\r\n",
                              pRec->ExceptionCode, pRec->ExceptionAddress, modName, (unsigned long long)modOffset);
                if (!g_debugMode && g_firstChanceLogged == 30)
                    LogPrintf(L"[LAUNCHER] (próximas exceções First-Chance omitidas; log completo: modo de depuração)\r\n");
            }
            else
            {
                LogPrintf(L"\r\n======================================================================\r\n");
                LogPrintf(L"[LAUNCHER CRITICAL EXCEPTION] Processo não tratou a exceção!\r\n");
                LogPrintf(L"  Código: 0x%08X\r\n", pRec->ExceptionCode);
                LogPrintf(L"  Endereço de Falha: %p (%ls + 0x%llX)\r\n",
                          pRec->ExceptionAddress, modName, (unsigned long long)modOffset);
                if (pRec->ExceptionCode == 0xC0000005 && pRec->NumberParameters >= 2)
                {
                    LogPrintf(L"  Violação de Acesso (%ls) no endereço %p\r\n",
                              pRec->ExceptionInformation[0] == 0 ? L"Leitura (Read)" :
                              pRec->ExceptionInformation[0] == 1 ? L"Escrita (Write)" : L"Execução (DEP)",
                              (void*)pRec->ExceptionInformation[1]);
                }
                LogPrintf(L"======================================================================\r\n\r\n");
            }
            continueStatus = DBG_EXCEPTION_NOT_HANDLED;
            break;
        }

        case EXIT_PROCESS_DEBUG_EVENT:
        {
            DWORD exitCode = evt.u.ExitProcess.dwExitCode;
            LogPrintf(L"\r\n[LAUNCHER] Evento EXIT_PROCESS_DEBUG_EVENT recebido. dwExitCode: 0x%08X (%lu)\r\n", exitCode, exitCode);
            ContinueDebugEvent(evt.dwProcessId, evt.dwThreadId, continueStatus);

            // Wait for child process to terminate with WaitForSingleObject and query GetExitCodeProcess
            DWORD waitRes = WaitForSingleObject(pi.hProcess, 10000);
            if (waitRes == WAIT_OBJECT_0)
            {
                LogPrintf(L"[LAUNCHER] WaitForSingleObject: processo filho finalizado com sucesso (PID: %lu)\r\n",
                          pi.dwProcessId);
            }
            else if (waitRes == WAIT_TIMEOUT)
            {
                LogPrintf(L"[LAUNCHER] WaitForSingleObject: timeout atingido (10000 ms, PID: %lu)\r\n",
                          pi.dwProcessId);
            }
            else if (waitRes == WAIT_FAILED)
            {
                DWORD err = GetLastError();
                LogPrintf(L"[LAUNCHER] WaitForSingleObject falhou (PID: %lu, Erro Win32: %lu)\r\n",
                          pi.dwProcessId, err);
            }
            else
            {
                LogPrintf(L"[LAUNCHER] WaitForSingleObject retornou status 0x%08X (PID: %lu)\r\n",
                          waitRes, pi.dwProcessId);
            }

            DWORD procExitCode = 0;
            if (GetExitCodeProcess(pi.hProcess, &procExitCode))
            {
                LogPrintf(L"[LAUNCHER] GetExitCodeProcess confirmado (PID: %lu): Código de saída 0x%08X (%lu)\r\n",
                          pi.dwProcessId, procExitCode, procExitCode);
                exitCode = procExitCode;
            }
            else
            {
                DWORD err = GetLastError();
                LogPrintf(L"[LAUNCHER] GetExitCodeProcess falhou (PID: %lu, Erro Win32: %lu)\r\n",
                          pi.dwProcessId, err);
            }

            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            g_hGameProcess = nullptr;
            g_gamePid = 0;
            PostMessageW(g_hMainWnd, WM_GAME_EXITED, 0, (LPARAM)exitCode);
            return (DWORD)exitCode;
        }

        default:
            break;
        }

        ContinueDebugEvent(evt.dwProcessId, evt.dwThreadId, continueStatus);
    }

    // without the debug loop (normal launches) the launcher just waits for the game to close
    DWORD waitRes = WaitForSingleObject(pi.hProcess, debugGame ? 10000 : INFINITE);
    if (waitRes == WAIT_OBJECT_0)
    {
        LogPrintf(L"[LAUNCHER] WaitForSingleObject: processo filho finalizado com sucesso (PID: %lu)\r\n",
                  pi.dwProcessId);
    }
    else if (waitRes == WAIT_TIMEOUT)
    {
        LogPrintf(L"[LAUNCHER] WaitForSingleObject: timeout atingido (10000 ms, PID: %lu)\r\n",
                  pi.dwProcessId);
    }
    else if (waitRes == WAIT_FAILED)
    {
        DWORD err = GetLastError();
        LogPrintf(L"[LAUNCHER] WaitForSingleObject falhou (PID: %lu, Erro Win32: %lu)\r\n",
                  pi.dwProcessId, err);
    }
    else
    {
        LogPrintf(L"[LAUNCHER] WaitForSingleObject retornou status 0x%08X (PID: %lu)\r\n",
                  waitRes, pi.dwProcessId);
    }

    DWORD finalExitCode = 0;
    if (GetExitCodeProcess(pi.hProcess, &finalExitCode))
    {
        LogPrintf(L"[LAUNCHER] GetExitCodeProcess confirmado (PID: %lu): Código de saída 0x%08X (%lu)\r\n",
                  pi.dwProcessId, finalExitCode, finalExitCode);
    }
    else
    {
        DWORD err = GetLastError();
        LogPrintf(L"[LAUNCHER] GetExitCodeProcess falhou (PID: %lu, Erro Win32: %lu)\r\n",
                  pi.dwProcessId, err);
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    g_hGameProcess = nullptr;
    g_gamePid = 0;
    PostMessageW(g_hMainWnd, WM_GAME_EXITED, 0, (LPARAM)finalExitCode);
    return (DWORD)finalExitCode;
}

// ============================================================================
// Prerequisite Check
// ============================================================================

struct PrereqItem
{
    const wchar_t *name;
    const wchar_t *file;
    bool critical;
    bool found;
};

static std::vector<PrereqItem> CheckPrerequisites(const wchar_t *gameDir = nullptr)
{
    std::vector<PrereqItem> items = {
        { L"Executável do Jogo", L"game_release_xbox.exe", true, false },
        { L"Bridge Direct3D 12", L"d3d12_x.dll", true, false },
        { L"Kernel Durango (SlimEra)", L"kernelx.dll", true, false },
        { L"Audio Endpoint (MMDevAPI)", L"MMDevAPI.dll", true, false },
        { L"Audio Coprocessor (AcpHal)", L"AcpHal.dll", true, false },
        { L"Console GFX Driver (xg_x)", L"xg_x.dll", true, false },
        { L"Video Decoder (Bink2)", L"Bink2XboxOne.dll", true, false },
        { L"Junction de Assets (dat/)", L"dat\\index\\dat.ndx", true, false },
    };

    const wchar_t *targetDir = (gameDir && gameDir[0] != L'\0') ? gameDir : g_exeDir;

    for (auto &item : items)
    {
        wchar_t path[MAX_PATH];
        swprintf_s(path, MAX_PATH, L"%ls\\%ls", targetDir, item.file);
        DWORD attr = GetFileAttributesW(path);
        item.found = (attr != INVALID_FILE_ATTRIBUTES);
    }
    return items;
}

#include "launcher_ui.inc"
