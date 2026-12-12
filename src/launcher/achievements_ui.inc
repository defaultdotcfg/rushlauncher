// ============================================================================
// "Achievements" tab: overall progress, one bar per achievement and a filter. Reads what the game keeps for the
// active profile (src/d3d12_x/achievements.inc): <save>\<profile>\achievements.tsv (id, percent, kind, name,
// description) and the icons in <save>\_machine\ach.
// ============================================================================
#include <map>

#define ID_TAB_ACH   1180
#define ID_AC_LIST   1181
#define ID_AC_ALL    1182
#define ID_AC_DONE   1183
#define ID_AC_OPEN   1184   // not done

struct AcItem { int id = 0, percent = 0; std::wstring type, name, desc; };
static std::vector<AcItem> g_acItems;
static std::map<int, Gdiplus::Bitmap *> g_acIcons;
static HWND g_hTabAch = nullptr, g_hAcList = nullptr, g_hAcFilter[3] = {};
static int g_acFilter = 0;

enum AcStr { A_TAB, A_TITLE, A_ALL, A_DONE, A_OPEN, A_SUMMARY, A_EMPTY, A_NOTHING, A_COMPLETE, A_STR_COUNT };
static const wchar_t *kAcStr[A_STR_COUNT][3] = {
    { L"Conquistas", L"Achievements", L"Logros" },
    { L"CONQUISTAS", L"ACHIEVEMENTS", L"LOGROS" },
    { L"Todas", L"All", L"Todos" },
    { L"Concluídas", L"Done", L"Completados" },
    { L"Não finalizadas", L"Not done", L"Sin completar" },
    { L"%d de %d concluídas", L"%d of %d done", L"%d de %d completados" },
    { L"Abra o jogo uma vez com este perfil para carregar a lista de conquistas.",
      L"Start the game once with this profile to load the achievement list.",
      L"Abre el juego una vez con este perfil para cargar la lista de logros." },
    { L"Nada aqui ainda.", L"Nothing here yet.", L"Aún no hay nada." },
    { L"Concluída", L"Done", L"Completado" },
};
static const wchar_t *AT(AcStr s) { return kAcStr[s][g_uiLang]; }

static COLORREF AcTypeColor(const std::wstring &t)
{
    return t == L"gold" ? RGB(255, 200, 50) : t == L"silver" ? RGB(200, 208, 220) : t == L"platinum" ? RGB(143, 227, 255) : RGB(217, 137, 60);
}

static std::wstring AcWide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    std::wstring w(n > 1 ? n - 1 : 0, L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s, -1, &w[0], n);
    return w;
}

static void AcFill()
{
    SendMessageW(g_hAcList, LB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < g_acItems.size(); ++i)
        if (g_acFilter == 0 || (g_acFilter == 1) == (g_acItems[i].percent >= 100))
            SendMessageW(g_hAcList, LB_ADDSTRING, 0, (LPARAM)i);
}

static void AcLoad()
{
    g_acItems.clear();
    const std::wstring root = ProfSaveRoot();
    FILE *f = nullptr;
    if (_wfopen_s(&f, (root + L"\\" + ProfEncode(g_config.playerName) + L"\\achievements.tsv").c_str(), L"rb") == 0 && f)
    {
        char line[2048];
        while (fgets(line, sizeof(line), f))
        {
            line[strcspn(line, "\r\n")] = 0;
            char *field[5] = { line, nullptr, nullptr, nullptr, nullptr };
            for (int i = 1; i < 5 && field[i - 1]; ++i)
                if ((field[i] = strchr(field[i - 1], '\t')) != nullptr) *field[i]++ = 0;
            if (!field[4]) continue;
            AcItem it;
            it.id = atoi(field[0]);
            it.percent = atoi(field[1]);
            if (it.percent < 0) it.percent = 0;
            if (it.percent > 100) it.percent = 100;
            it.type = AcWide(field[2]);
            it.name = AcWide(field[3]);
            it.desc = AcWide(field[4]);
            g_acItems.push_back(it);
            if (!g_acIcons.count(it.id))
            {
                const std::wstring png = root + L"\\_machine\\ach\\" + std::to_wstring(it.id) + L".png";
                if (GetFileAttributesW(png.c_str()) != INVALID_FILE_ATTRIBUTES)
                {   // a copy, so the file is not kept open (the game may be writing next to it)
                    Gdiplus::Bitmap file(png.c_str());
                    Gdiplus::Bitmap *copy = new Gdiplus::Bitmap(64, 64, PixelFormat32bppPARGB);
                    Gdiplus::Graphics g(copy);
                    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                    g.DrawImage(&file, 0, 0, 64, 64);
                    g_acIcons[it.id] = copy;
                }
            }
        }
        fclose(f);
    }
    AcFill();
}

static void AcCreateControls(HWND hwnd)
{
    const int X = UI_PANEL_X, W = UI_PANEL_W;
    DWORD od = WS_CHILD | WS_TABSTOP | BS_OWNERDRAW;
    g_hTabAch = CreateWindowW(L"BUTTON", L"", od | WS_VISIBLE, 16, PLAYLIST_HIDDEN ? 420 : 468, 184, 42, hwnd, (HMENU)ID_TAB_ACH, nullptr, nullptr);
    g_hAcList = CreateWindowW(L"LISTBOX", L"", WS_CHILD | WS_TABSTOP | WS_VSCROLL | LBS_OWNERDRAWFIXED | LBS_NOINTEGRALHEIGHT,
                              220, 16, UI_HERO_W - 226, UI_H - 32, hwnd, (HMENU)ID_AC_LIST, nullptr, nullptr);
    SetWindowTheme(g_hAcList, g_pal.dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    for (int i = 0; i < 3; ++i)
        g_hAcFilter[i] = CreateWindowW(L"BUTTON", L"", od, X, 170 + i * 40, W, 32, hwnd, (HMENU)(INT_PTR)(ID_AC_ALL + i), nullptr, nullptr);
    // eight entries in the rail now: a little closer together, so the game folder status below stays clear
    HWND rail[] = { g_hTabHome, g_hTabPlaylist, g_hTabSettings, g_hTabSetup, g_hTabPhotos, g_hTabControls, g_hTabOnline, g_hTabAch };
    int y = 130;
    for (HWND h : rail)
        if (h && !(PLAYLIST_HIDDEN && h == g_hTabPlaylist)) { SetWindowPos(h, nullptr, 16, y, 184, 40, SWP_NOZORDER | SWP_NOACTIVATE); y += 43; }
}

static void AcApplyLanguage()
{
    SetWindowTextW(g_hTabAch, AT(A_TAB));
    for (int i = 0; i < 3; ++i) SetWindowTextW(g_hAcFilter[i], AT((AcStr)(A_ALL + i)));
}

static void AcUpdateVisibility(HWND hwnd)
{
    if (!g_hTabAch) return;
    const bool on = g_tab == 7;
    if (on) { AcApplyLanguage(); AcLoad(); }
    for (HWND h : g_hAcFilter) ShowWindow(h, on ? SW_SHOW : SW_HIDE);
    ShowWindow(g_hAcList, on && !g_acItems.empty() ? SW_SHOW : SW_HIDE);
    InvalidateRect(g_hTabAch, nullptr, TRUE);
}

static void AcDrawHero(Gdiplus::Graphics &g)
{
    Gdiplus::SolidBrush dim(GPC(g_pal.heroDim));
    g.FillRectangle(&dim, 216, 0, UI_HERO_W - 216, UI_H);
    if (!g_acItems.empty()) return;
    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font f(&ff, 13, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush muted(GPC(COLOR_TEXT_MUTED));
    Gdiplus::StringFormat center; center.SetAlignment(Gdiplus::StringAlignmentCenter);
    g.DrawString(AT(A_EMPTY), -1, &f, Gdiplus::RectF(250, 280, UI_HERO_W - 284.f, 80), &center, &muted);
}

static void AcBar(HDC hdc, int x, int y, int w, int h, int percent, COLORREF color)
{
    RECT back = { x, y, x + w, y + h };
    FillRound(hdc, back, h, g_pal.toggleOff, g_pal.toggleOff);
    if (percent <= 0) return;
    RECT fill = { x, y, x + (w * percent / 100 > h ? w * percent / 100 : h), y + h };
    FillRound(hdc, fill, h, color, color);
}

static void AcDrawPanel(HDC hdc)
{
    const int X = UI_PANEL_X, W = UI_PANEL_W;
    SelectObject(hdc, g_hFontPlay); SetTextColor(hdc, COLOR_TEXT_PRIMARY);
    TextOutW(hdc, X, 58, AT(A_TITLE), (int)wcslen(AT(A_TITLE)));
    if (g_acItems.empty()) return;
    int done = 0, sum = 0;
    for (const AcItem &it : g_acItems) { done += it.percent >= 100; sum += it.percent; }
    const int pct = sum / (int)g_acItems.size();
    wchar_t t[96]; swprintf_s(t, AT(A_SUMMARY), done, (int)g_acItems.size());
    SelectObject(hdc, g_hFontUI); SetTextColor(hdc, COLOR_TEXT_MUTED);
    TextOutW(hdc, X, 100, t, (int)wcslen(t));
    swprintf_s(t, L"%d%%", pct);
    SetTextColor(hdc, COLOR_TEXT_PRIMARY);
    RECT r = { X, 100, X + W, 120 };
    DrawTextW(hdc, t, -1, &r, DT_RIGHT | DT_SINGLELINE);
    AcBar(hdc, X, 128, W, 10, pct, COLOR_ACCENT_ORANGE);
    // the chosen filter
    RECT mark = { X - 10, 170 + g_acFilter * 40 + 6, X - 7, 170 + g_acFilter * 40 + 26 };
    HBRUSH b = CreateSolidBrush(COLOR_ACCENT_ORANGE); FillRect(hdc, &mark, b); DeleteObject(b);
}

static void AcDrawListItem(const DRAWITEMSTRUCT *di)
{
    HDC hdc = di->hDC;
    RECT r = di->rcItem;
    HBRUSH bg = CreateSolidBrush(COLOR_BG_INPUT);
    FillRect(hdc, &r, bg); DeleteObject(bg);
    if (di->itemID == (UINT)-1 || di->itemData >= g_acItems.size()) return;
    const AcItem &it = g_acItems[di->itemData];
    const bool full = it.percent >= 100;
    RECT type = { r.left + 2, r.top + 8, r.left + 5, r.bottom - 8 };
    HBRUSH tb = CreateSolidBrush(AcTypeColor(it.type)); FillRect(hdc, &type, tb); DeleteObject(tb);
    const auto icon = g_acIcons.find(it.id);
    if (icon != g_acIcons.end())
    {
        Gdiplus::Graphics g(hdc);
        Gdiplus::ImageAttributes dim;
        Gdiplus::ColorMatrix m = {{{0.35f, 0, 0, 0, 0}, {0, 0.35f, 0, 0, 0}, {0, 0, 0.35f, 0, 0}, {0, 0, 0, 1, 0}, {0, 0, 0, 0, 1}}};
        if (!full) dim.SetColorMatrix(&m);
        g.DrawImage(icon->second, Gdiplus::Rect(r.left + 12, r.top + 12, 48, 48), 0, 0, 64, 64, Gdiplus::UnitPixel, &dim);
    }
    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, g_hFontUIBold); SetTextColor(hdc, COLOR_TEXT_PRIMARY);
    RECT rn = { r.left + 70, r.top + 7, r.right - 8, r.top + 26 };
    DrawTextW(hdc, it.name.c_str(), -1, &rn, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(hdc, g_hFontUI); SetTextColor(hdc, COLOR_TEXT_MUTED);
    RECT rd = { r.left + 70, r.top + 26, r.right - 8, r.top + 62 };
    DrawTextW(hdc, it.desc.c_str(), -1, &rd, DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS | DT_EDITCONTROL);
    const COLORREF green = RGB(61, 220, 132);
    AcBar(hdc, r.left + 70, r.top + 68, r.right - r.left - 70 - 80, 6, it.percent, full ? green : COLOR_ACCENT_ORANGE);
    wchar_t p[32];
    if (full) wcscpy_s(p, AT(A_COMPLETE)); else swprintf_s(p, L"%d%%", it.percent);
    SetTextColor(hdc, full ? green : COLOR_TEXT_PRIMARY);
    RECT rp = { r.right - 76, r.top + 62, r.right - 8, r.top + 80 };
    DrawTextW(hdc, p, -1, &rp, DT_RIGHT | DT_SINGLELINE);
    RECT sep = { r.left + 8, r.bottom - 1, r.right - 8, r.bottom };
    HBRUSH sb = CreateSolidBrush(COLOR_BORDER); FillRect(hdc, &sep, sb); DeleteObject(sb);
}

static bool AcHandleCommand(HWND hwnd, int id)
{
    if (id == ID_TAB_ACH) { PlSetTab(hwnd, 7); return true; }
    if (id < ID_AC_ALL || id > ID_AC_OPEN) return false;
    g_acFilter = id - ID_AC_ALL;
    AcFill();
    InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}
