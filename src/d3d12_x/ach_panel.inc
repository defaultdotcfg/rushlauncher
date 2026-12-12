// The achievements screen inside the game (main menu entry, main_menu.inc): the overall progress, one bar per
// achievement and a filter (all / done / not done). Drawn by the overlay's thread into its own frame and composed
// over the game like the cards (overlay_gpu.inc). While it is open the game gets no input (PollInput).
namespace achpanel {

static volatile LONG g_open = 0, g_gen = 0;
static int g_filter = 0, g_top = 0, g_rows = 6, g_count = 0;   // g_rows / g_count: from the last drawing
static bool g_swallow = false;        // the closing press must not reach the menu behind
static DWORD g_prev = 0xFFFFFFFF;
static ULONGLONG g_repeat = 0;

static void Changed() {
  InterlockedIncrement(&g_gen);
  if (overlay::g_wake) SetEvent(overlay::g_wake);
}

static bool IsOpen() { return g_open != 0; }

static void Open() {
  g_filter = g_top = 0;
  g_prev = 0xFFFFFFFF;   // what is held right now does not count
  InterlockedExchange(&g_open, 1);
  log_line("[ach] screen opened\r\n");
  Changed();
}

static void Move(int by) {
  const int max = g_count > g_rows ? g_count - g_rows : 0;
  const int to = g_top + by < 0 ? 0 : g_top + by > max ? max : g_top + by;
  if (to != g_top) { g_top = to; Changed(); }
}

// The game's poll: true when the screen took the input.
static bool Input(DWORD buttons, float stickY) {
  if (!g_open) {
    if (!g_swallow) return false;
    if (!buttons) g_swallow = false;
    return true;
  }
  if (stickY > 0.6f) buttons |= 0x100;
  if (stickY < -0.6f) buttons |= 0x200;
  const DWORD pressed = buttons & ~g_prev;
  g_prev = buttons;
  const ULONGLONG now = GetTickCount64();
  if (pressed & (PAD_B | PAD_VIEW | PAD_MENU)) {
    InterlockedExchange(&g_open, 0);
    g_swallow = true;
    Changed();
    return true;
  }
  if (pressed & (0x1000 | 0x400)) { g_filter = (g_filter + 2) % 3; g_top = 0; Changed(); }
  if (pressed & (0x2000 | 0x800 | PAD_A)) { g_filter = (g_filter + 1) % 3; g_top = 0; Changed(); }   // A too: the mouse click
  if (pressed & (0x100 | 0x200)) { Move(pressed & 0x100 ? -1 : 1); g_repeat = now + 400; }
  else if ((buttons & (0x100 | 0x200)) && now >= g_repeat) { Move(buttons & 0x100 ? -1 : 1); g_repeat = now + 90; }
  return true;
}

// ---- drawing (overlay thread) -----------------------------------------------------------------------
static std::map<int, Gdiplus::Bitmap *> g_icons;

static const wchar_t *Tr(const wchar_t *pt, const wchar_t *en, const wchar_t *es) {
  const WORD l = PRIMARYLANGID(GetUserDefaultUILanguage());
  return l == LANG_PORTUGUESE ? pt : l == LANG_SPANISH ? es : en;
}

static void Text(Gdiplus::Graphics &g, const wchar_t *t, float size, bool bold, DWORD argb, float x, float y, float w, float h,
                 Gdiplus::StringAlignment align = Gdiplus::StringAlignmentNear) {
  Gdiplus::FontFamily ff(L"Segoe UI");
  Gdiplus::Font f(&ff, size, bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
  Gdiplus::SolidBrush b{Gdiplus::Color(argb)};
  Gdiplus::StringFormat sf;
  sf.SetAlignment(align);
  sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
  sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
  g.DrawString(t, -1, &f, Gdiplus::RectF(x, y, w, h), &sf, &b);
}

static void Bar(Gdiplus::Graphics &g, float x, float y, float w, float h, int percent, DWORD argb) {
  Gdiplus::SolidBrush back(Gdiplus::Color(255, 45, 50, 62)), fill{Gdiplus::Color(argb)};
  g.FillRectangle(&back, x, y, w, h);
  if (percent > 0) g.FillRectangle(&fill, x, y, w * (percent > 100 ? 100 : percent) / 100.0f, h);
}

static void Draw() {
  static LONG drawn = -1;
  static int drawnH = 0;
  overlay::Frame &frame = overlay::g_frames[2];
  if (!g_open) { frame.vis = 0; return; }
  const int bw = (int)overlay::g_bbW, bh = (int)overlay::g_bbH;
  if (bw < 200 || bh < 120) return;
  const LONG gen = g_gen;
  if (gen == drawn && bh == drawnH) { frame.vis = 1; return; }
  drawn = gen;
  drawnH = bh;

  const std::vector<ach::Item> all = ach::Items();
  std::vector<const ach::Item *> view;
  int done = 0, sum = 0;
  for (const ach::Item &it : all) {
    const bool full = it.percent >= 100;
    done += full;
    sum += it.percent > 100 ? 100 : it.percent;
    if (g_filter == 0 || (g_filter == 1) == full) view.push_back(&it);
  }

  const float s = (float)bh / 1080.0f;
  const int w = (int)(1180 * s), h = (int)(900 * s);
  std::vector<uint32_t> px((size_t)w * h);
  {
    using namespace Gdiplus;
    Bitmap bmp(w, h, w * 4, PixelFormat32bppPARGB, (BYTE *)px.data());
    Graphics g(&bmp);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    SolidBrush bg(Color(248, 14, 16, 22)), accent(Color(255, 255, 122, 26));
    g.FillRectangle(&bg, 0, 0, w, h);
    g.FillRectangle(&accent, 0.0f, 0.0f, (float)w, 6 * s);
    Text(g, Tr(L"CONQUISTAS", L"ACHIEVEMENTS", L"LOGROS"), 44 * s, true, 0xFFF0F3F6, 40 * s, 26 * s, 600 * s, 60 * s);
    wchar_t line[96];
    const int total = (int)all.size(), pct = total ? sum / total : 0;
    swprintf_s(line, Tr(L"%d de %d concluídas  •  %d%%", L"%d of %d done  •  %d%%", L"%d de %d completados  •  %d%%"), done, total, pct);
    Text(g, line, 24 * s, false, 0xFF969EAA, 560 * s, 44 * s, 580 * s, 34 * s, StringAlignmentFar);
    Bar(g, 40 * s, 96 * s, w - 80 * s, 14 * s, pct, 0xFFFF7A1A);
    const wchar_t *names[3] = {Tr(L"Todas", L"All", L"Todos"), Tr(L"Concluídas", L"Done", L"Completados"),
                               Tr(L"Não finalizadas", L"Not done", L"Sin completar")};
    for (int i = 0; i < 3; ++i) {
      const float x = 40 * s + i * 256 * s, y = 132 * s;
      SolidBrush tab(i == g_filter ? Color(255, 255, 122, 26) : Color(255, 32, 36, 46));
      g.FillRectangle(&tab, x, y, 240 * s, 44 * s);
      Text(g, names[i], 22 * s, i == g_filter, i == g_filter ? 0xFF14161C : 0xFFF0F3F6, x, y + 7 * s, 240 * s, 32 * s, StringAlignmentCenter);
    }
    const float top = 196 * s, rowH = 104 * s;
    g_rows = 6;
    g_count = (int)view.size();
    if (g_top > (g_count > g_rows ? g_count - g_rows : 0)) g_top = g_count > g_rows ? g_count - g_rows : 0;
    if (view.empty())
      Text(g, all.empty() ? Tr(L"As conquistas ainda estão carregando.", L"Achievements are still loading.", L"Los logros aún se están cargando.")
                          : Tr(L"Nada aqui ainda.", L"Nothing here yet.", L"Aún no hay nada."),
           26 * s, false, 0xFF969EAA, 0, top + 200 * s, (float)w, 40 * s, StringAlignmentCenter);
    for (int i = 0; i < g_rows && g_top + i < g_count; ++i) {
      const ach::Item &it = *view[g_top + i];
      const float y = top + i * rowH;
      SolidBrush row(Color(255, 24, 27, 35)), type{Color(ach::TypeColor(it.type))};
      g.FillRectangle(&row, 40 * s, y, w - 80 * s, rowH - 10 * s);
      g.FillRectangle(&type, 40 * s, y, 6 * s, rowH - 10 * s);
      Bitmap *&icon = g_icons[it.xb];
      if (!icon) { const std::vector<uint8_t> png = ach::Icon(it.xb); if (!png.empty()) icon = overlay::LoadArtMem(png); }
      if (icon) {
        ImageAttributes dim;
        ColorMatrix m = {{{0.35f, 0, 0, 0, 0}, {0, 0.35f, 0, 0, 0}, {0, 0, 0.35f, 0, 0}, {0, 0, 0, 1, 0}, {0, 0, 0, 0, 1}}};
        if (it.percent < 100) dim.SetColorMatrix(&m);
        g.DrawImage(icon, Gdiplus::RectF(60 * s, y + 10 * s, 74 * s, 74 * s), 0, 0, (REAL)icon->GetWidth(), (REAL)icon->GetHeight(), UnitPixel, &dim);
      }
      Text(g, it.name.c_str(), 26 * s, true, 0xFFF0F3F6, 152 * s, y + 8 * s, 720 * s, 36 * s);
      Text(g, it.desc.c_str(), 19 * s, false, 0xFF969EAA, 152 * s, y + 44 * s, 720 * s, 30 * s);
      const int p = it.percent > 100 ? 100 : it.percent;
      Bar(g, 900 * s, y + 52 * s, 220 * s, 10 * s, p, p >= 100 ? 0xFF3DDC84 : 0xFFFF7A1A);
      swprintf_s(line, L"%d%%", p);
      Text(g, p >= 100 ? Tr(L"Concluída", L"Done", L"Completado") : line, 22 * s, true, p >= 100 ? 0xFF3DDC84 : 0xFFF0F3F6,
           900 * s, y + 14 * s, 220 * s, 32 * s, StringAlignmentFar);
    }
    if (g_count > g_rows) {
      SolidBrush track(Color(255, 32, 36, 46));
      const float th = g_rows * rowH - 10 * s;
      g.FillRectangle(&track, w - 24 * s, top, 6 * s, th);
      g.FillRectangle(&accent, w - 24 * s, top + th * g_top / g_count, 6 * s, th * g_rows / g_count);
    }
    Text(g, Tr(L"LB / RB: filtrar     ▲ ▼: rolar     B: voltar", L"LB / RB: filter     ▲ ▼: scroll     B: back",
               L"LB / RB: filtrar     ▲ ▼: desplazar     B: volver"), 20 * s, false, 0xFF969EAA, 0, h - 48 * s, (float)w, 30 * s,
         StringAlignmentCenter);
  }
  AcquireSRWLockExclusive(&overlay::g_fLock);
  frame.px.swap(px);
  frame.w = w; frame.h = h;
  frame.x = (bw - w) / 2; frame.y = (bh - h) / 2;
  ++frame.gen;
  ReleaseSRWLockExclusive(&overlay::g_fLock);
  frame.alpha = 255;
  frame.vis = 1;
}

static void Install() { overlay::g_panelDraw = &Draw; }

}  // namespace achpanel
