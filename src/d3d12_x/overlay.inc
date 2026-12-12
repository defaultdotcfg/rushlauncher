// Small in-game overlay: cards that slide in over the game ("now playing", later achievements).
//
// A separate click-through, always-on-top layered window that follows the game window's client area, drawn with
// GDI+ (per-pixel alpha). It shows only while a card is up and the game window is in front, so the renderer is
// not touched (no extra D3D12 work, no risk for the frame path). Exclusive full screen would hide it; the port
// uses a borderless/flip window, where it composites normally.
//
// onrush.ini [Overlay]:
//   Enabled = 1/0              (env ONRUSH_OVERLAY=0 also turns it off)
//   Corner  = BottomLeft (default) | TopLeft | TopRight | BottomRight
//   Scale   = 50..200 (%)      size of the cards
//   Seconds = 2..30            time a card stays (default 6)
#include <gdiplus.h>
#include <shobjidl.h>
#include <propkey.h>
#include <propvarutil.h>
#include <shlobj.h>
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "propsys.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "ole32.lib")

namespace overlay {

struct Card {
  std::wstring head, line1, line2, line3;   // small label, title, artist, album
  std::wstring artPath;                      // file whose cover art is shown (empty: a note glyph)
  std::wstring hint;                         // right-aligned small hint on the last row (e.g. which button skips)
  bool tags = false;                         // read title/artist/album from the file's tags (music cards)
  bool person = false;                       // without art: a person glyph (room notices), not the note
  DWORD accent = 0xFFFF7A1A;                 // ARGB bar colour
  std::shared_ptr<std::vector<uint8_t>> artMem;   // encoded image (PNG/JPG) shown instead of the file's cover
};

static bool g_hintSkip = false;   // playlist cards show how to skip (set by music.inc)
static HWND g_wnd = nullptr;
static HANDLE g_wake = nullptr;
static SRWLOCK g_lock = SRWLOCK_INIT;
static std::vector<Card> g_queue;
static bool g_enabled = true;
static int g_corner = 2;       // 0 TL, 1 TR, 2 BL, 3 BR
static float g_scale = 1.0f;
static DWORD g_holdMs = 6000;
// In-game mode (default): the card is drawn into the game's own back buffer right before Present
// (overlay_gpu.inc); this thread only renders it into a bitmap and animates position/alpha.
// InGame=0 keeps the old click-through window on top of the game.
static bool g_inGame = true;
static volatile LONG g_bbW = 0, g_bbH = 0;      // back buffer size (set by the Present path)
static SRWLOCK g_fLock = SRWLOCK_INIT;
// What the Present path draws: 0 the card, 1 the room panel. Premultiplied BGRA, placed in back buffer pixels.
struct Frame { std::vector<uint32_t> px; int w = 0, h = 0, x = 0, y = 0; LONG gen = 0; volatile LONG alpha = 255, vis = 0; };
enum { kFrames = 2 };
static Frame g_frames[kFrames];

// The player-to-player room (lan.inc): a strip at the top of the menus. Empty head = no strip.
struct Room {
  std::wstring head, note;           // "Players (2/12)"; note: this player's team, or that the room is being looked for
  bool pill = false;                 // in a race: only the signal, in a corner
  int pillPing = -1;
  std::wstring pingText;
  bool operator==(const Room &o) const {
    return head == o.head && note == o.note && pill == o.pill && pillPing == o.pillPing && pingText == o.pingText;
  }
};
static Room g_room;
static volatile LONG g_roomGen = 0;

static void SetRoom(const Room &r) {   // any thread; cheap when nothing changed
  if (!g_enabled || !g_wake) return;
  AcquireSRWLockExclusive(&g_lock);
  const bool changed = !(g_room == r);
  if (changed) { g_room = r; InterlockedIncrement(&g_roomGen); }
  ReleaseSRWLockExclusive(&g_lock);
  if (changed) SetEvent(g_wake);
}

static const wchar_t *Ptbr() {   // label language: Portuguese when the user's UI language is Portuguese
  return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_PORTUGUESE ? L"TOCANDO AGORA" : L"NOW PLAYING";
}

// Public: queue a card (any thread).
static void Push(const Card &c) {
  if (!g_enabled || !g_wake) return;
  AcquireSRWLockExclusive(&g_lock);
  if (g_queue.size() < 8) g_queue.push_back(c);
  ReleaseSRWLockExclusive(&g_lock);
  SetEvent(g_wake);
}

static void NowPlaying(const std::wstring &path, const std::wstring &title, const std::wstring &artist) {
  Card c;
  c.head = Ptbr();
  c.line1 = title;
  c.line2 = artist;
  c.artPath = path;
  c.tags = true;
  if (g_hintSkip) c.hint = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_PORTUGUESE ? L"L3 / F8  \u2022  pr\u00F3xima" : L"L3 / F8  \u2022  next";
  { wchar_t t[MAX_PATH]; if (GetEnvironmentVariableW(L"ONRUSH_OVERLAY_TESTART", t, MAX_PATH)) c.artPath = t; }   // dev: an image stands in for the cover
  Push(c);
}

// ---- tags and cover art --------------------------------------------------------------------------
static std::wstring PropString(IPropertyStore *ps, const PROPERTYKEY &key) {
  std::wstring out;
  PROPVARIANT pv;
  PropVariantInit(&pv);
  if (SUCCEEDED(ps->GetValue(key, &pv))) {
    if (pv.vt == VT_LPWSTR && pv.pwszVal) out = pv.pwszVal;
    else if (pv.vt == VT_BSTR && pv.bstrVal) out = pv.bstrVal;
    else if (pv.vt == (VT_VECTOR | VT_LPWSTR) && pv.calpwstr.cElems > 0) {
      for (ULONG i = 0; i < pv.calpwstr.cElems; ++i) {
        if (i) out += L", ";
        out += pv.calpwstr.pElems[i];
      }
    }
  }
  PropVariantClear(&pv);
  return out;
}

static void ReadTags(Card &c) {
  IPropertyStore *ps = nullptr;
  if (FAILED(SHGetPropertyStoreFromParsingName(c.artPath.c_str(), nullptr, GPS_DEFAULT, IID_PPV_ARGS(&ps))) || !ps) return;
  std::wstring t = PropString(ps, PKEY_Title), a = PropString(ps, PKEY_Music_Artist), al = PropString(ps, PKEY_Music_AlbumTitle);
  ps->Release();
  if (!t.empty()) c.line1 = t;
  if (!a.empty()) c.line2 = a;
  if (!al.empty()) c.line3 = al;
}

static Gdiplus::Bitmap *LoadArtMem(const std::vector<uint8_t> &png) {
  IStream *st = SHCreateMemStream(png.data(), (UINT)png.size());
  if (!st) return nullptr;
  Gdiplus::Bitmap *src = Gdiplus::Bitmap::FromStream(st);
  Gdiplus::Bitmap *out = nullptr;
  if (src && src->GetLastStatus() == Gdiplus::Ok) out = src->Clone(0, 0, src->GetWidth(), src->GetHeight(), PixelFormat32bppARGB);   // own pixels: the stream can go
  delete src;
  st->Release();
  if (out && out->GetLastStatus() != Gdiplus::Ok) { delete out; out = nullptr; }
  return out;
}

static Gdiplus::Bitmap *LoadArt(const std::wstring &path) {
  if (path.empty()) return nullptr;
  IShellItemImageFactory *f = nullptr;
  if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&f))) || !f) return nullptr;
  HBITMAP hb = nullptr;
  SIZE sz = {160, 160};
  HRESULT hr = f->GetImage(sz, SIIGBF_THUMBNAILONLY | SIIGBF_BIGGERSIZEOK, &hb);   // thumbnail = the embedded cover
  f->Release();
  if (FAILED(hr) || !hb) return nullptr;
  BITMAP bm = {};
  GetObjectW(hb, sizeof(bm), &bm);
  Gdiplus::Bitmap *out = nullptr;
  if (bm.bmBitsPixel == 32 && bm.bmWidth > 0 && bm.bmHeight > 0) {
    // copy with its alpha, asking GDI for top-down rows: GetObject reports a positive height for either
    // orientation, so the DIB's own layout cannot be told from it (covers came out upside down)
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = bm.bmWidth;
    bi.bmiHeader.biHeight = -bm.bmHeight;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    std::vector<uint8_t> px((size_t)bm.bmWidth * bm.bmHeight * 4);
    HDC dc = GetDC(nullptr);
    const int rows = dc ? GetDIBits(dc, hb, 0, bm.bmHeight, px.data(), &bi, DIB_RGB_COLORS) : 0;
    if (dc) ReleaseDC(nullptr, dc);
    if (rows == bm.bmHeight) {
      Gdiplus::Bitmap tmp(bm.bmWidth, bm.bmHeight, bm.bmWidth * 4, PixelFormat32bppARGB, px.data());
      out = tmp.Clone(0, 0, bm.bmWidth, bm.bmHeight, PixelFormat32bppARGB);
    }
  } else {
    out = Gdiplus::Bitmap::FromHBITMAP(hb, nullptr);
  }
  DeleteObject(hb);
  if (out && out->GetLastStatus() != Gdiplus::Ok) { delete out; out = nullptr; }
  return out;
}

// ---- drawing -------------------------------------------------------------------------------------
static void RoundRect(Gdiplus::GraphicsPath &p, float x, float y, float w, float h, float r) {
  p.AddArc(x, y, r * 2, r * 2, 180, 90);
  p.AddArc(x + w - r * 2, y, r * 2, r * 2, 270, 90);
  p.AddArc(x + w - r * 2, y + h - r * 2, r * 2, r * 2, 0, 90);
  p.AddArc(x, y + h - r * 2, r * 2, r * 2, 90, 90);
  p.CloseFigure();
}

// Draws the card into a w x h PARGB bitmap (cleared first).
static void DrawCard(Gdiplus::Graphics &g, const Card &c, Gdiplus::Bitmap *art, float s, int w, int h) {
  using namespace Gdiplus;
  g.Clear(Color(0, 0, 0, 0));
  g.SetSmoothingMode(SmoothingModeAntiAlias);
  g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
  g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
  const float pad = 8.0f * s, rad = 10.0f * s;
  GraphicsPath bg;
  RoundRect(bg, 0.5f, 0.5f, (float)w - 1.0f, (float)h - 1.0f, rad);
  SolidBrush fill(Color(244, 14, 16, 22));
  g.FillPath(&fill, &bg);
  Pen edge(Color(70, 255, 255, 255), 1.0f);
  g.DrawPath(&edge, &bg);
  // accent bar
  GraphicsPath bar;
  RoundRect(bar, 0.5f, 0.5f, 5.0f * s, (float)h - 1.0f, 2.5f * s);
  SolidBrush acc(Color(c.accent));
  g.FillPath(&acc, &bar);

  const float artSz = (float)h - pad * 2;
  const float ax = pad + 6.0f * s, ay = pad;
  if (art) {
    GraphicsPath cl;
    RoundRect(cl, ax, ay, artSz, artSz, 6.0f * s);
    g.SetClip(&cl);
    g.DrawImage(art, Gdiplus::RectF(ax, ay, artSz, artSz));
    g.ResetClip();
  } else if (c.person) {
    SolidBrush ph(Color(255, 40, 44, 56)), body(Color(255, 61, 220, 132));
    GraphicsPath cl;
    RoundRect(cl, ax, ay, artSz, artSz, 6.0f * s);
    g.FillPath(&ph, &cl);
    const float u = artSz / 100.0f;
    g.FillEllipse(&body, ax + 35 * u, ay + 18 * u, 30 * u, 30 * u);
    g.FillPie(&body, ax + 22 * u, ay + 54 * u, 56 * u, 56 * u, 180.0f, 180.0f);
  } else {
    SolidBrush ph(Color(255, 40, 44, 56));
    GraphicsPath cl;
    RoundRect(cl, ax, ay, artSz, artSz, 6.0f * s);
    g.FillPath(&ph, &cl);
    // an eighth note drawn with shapes (no font dependency)
    SolidBrush nb(Color(255, 150, 156, 176));
    const float u = artSz / 100.0f, hx = ax + 36 * u, hy = ay + 68 * u;
    g.FillEllipse(&nb, hx - 14 * u, hy - 10 * u, 28 * u, 20 * u);
    g.FillRectangle(&nb, hx + 9 * u, ay + 22 * u, 5 * u, 50 * u);
    Gdiplus::PointF fl[4] = {Gdiplus::PointF(hx + 14 * u, ay + 22 * u), Gdiplus::PointF(hx + 34 * u, ay + 38 * u), Gdiplus::PointF(hx + 30 * u, ay + 56 * u), Gdiplus::PointF(hx + 14 * u, ay + 42 * u)};
    g.FillPolygon(&nb, fl, 4);
  }

  const float tx = ax + artSz + 12.0f * s, tw = (float)w - tx - pad;
  FontFamily fam(L"Segoe UI");
  Font fHead(&fam, 10.5f * s, FontStyleBold, UnitPixel), fTitle(&fam, 17.0f * s, FontStyleBold, UnitPixel),
       fSub(&fam, 13.0f * s, FontStyleRegular, UnitPixel), fAlb(&fam, 12.0f * s, FontStyleItalic, UnitPixel);
  SolidBrush bHead(Color(255, 255, 255, 255));   // label in white; the accent colour stays on the side bar
  SolidBrush bTitle(Color(255, 255, 255, 255)), bSub(Color(255, 214, 218, 230)), bAlb(Color(255, 150, 156, 176));
  StringFormat sf;
  sf.SetTrimming(StringTrimmingEllipsisCharacter);
  sf.SetFormatFlags(StringFormatFlagsNoWrap);
  float y = ay - 2.0f * s;
  g.DrawString(c.head.c_str(), -1, &fHead, Gdiplus::RectF(tx, y, tw, 14.0f * s), &sf, &bHead);
  y += 15.0f * s;
  g.DrawString(c.line1.c_str(), -1, &fTitle, Gdiplus::RectF(tx, y, tw, 24.0f * s), &sf, &bTitle);
  y += 24.0f * s;
  if (!c.line2.empty()) { g.DrawString(c.line2.c_str(), -1, &fSub, Gdiplus::RectF(tx, y, tw, 18.0f * s), &sf, &bSub); y += 17.0f * s; }
  float hw = 0;
  if (!c.hint.empty()) {   // fills the empty bottom-right space: which buttons skip to the next song
    StringFormat hf;
    hf.SetAlignment(StringAlignmentFar);
    hf.SetFormatFlags(StringFormatFlagsNoWrap);
    Font fHint(&fam, 11.0f * s, FontStyleBold, UnitPixel);
    SolidBrush bHint(Color(255, 200, 204, 216));
    Gdiplus::RectF bound;
    g.MeasureString(c.hint.c_str(), -1, &fHint, Gdiplus::RectF(0, 0, 1000.0f, 20.0f), &hf, &bound);
    hw = bound.Width + 6.0f * s;
    const float hy = (float)h - pad - 16.0f * s;
    g.DrawString(c.hint.c_str(), -1, &fHint, Gdiplus::RectF((float)w - pad - hw, hy, hw, 16.0f * s), &hf, &bHint);
  }
  if (!c.line3.empty()) g.DrawString(c.line3.c_str(), -1, &fAlb, Gdiplus::RectF(tx, y, tw - hw - 8.0f * s, 16.0f * s), &sf, &bAlb);
}

// ---- the room strip ------------------------------------------------------------------------------
// Signal bars for a round trip in ms (-1: not measured yet): 4 good ... 1 poor.
static int SignalLevel(int ms) { return ms < 0 ? 0 : ms < 45 ? 4 : ms < 90 ? 3 : ms < 150 ? 2 : 1; }

static void DrawSignal(Gdiplus::Graphics &g, float x, float y, float h, float s, int ms) {
  using namespace Gdiplus;
  const int level = SignalLevel(ms);
  const Color on = level >= 4 ? Color(255, 61, 220, 132) : level == 3 ? Color(255, 190, 220, 60) : level == 2 ? Color(255, 255, 176, 32) : Color(255, 240, 70, 60);
  SolidBrush lit(on), off(Color(255, 84, 90, 108));
  const float bw = 4.0f * s, gap = 2.0f * s;
  for (int i = 0; i < 4; ++i) {
    const float bh = h * (0.35f + 0.65f * i / 3.0f);
    g.FillRectangle(i < level ? (Brush *)&lit : (Brush *)&off, x + i * (bw + gap), y + h - bh, bw, bh);
  }
}

// Renders it again when the room or the screen size changes (in-game drawing only).
static void UpdateRoom() {
  using namespace Gdiplus;
  static LONG drawnGen = -1;
  static int drawnH = 0;
  const int bw = (int)g_bbW, bh = (int)g_bbH;
  if (!g_inGame || bw < 200 || bh < 120) return;
  const LONG gen = g_roomGen;
  if (gen == drawnGen && bh == drawnH) return;
  drawnGen = gen;
  drawnH = bh;
  AcquireSRWLockShared(&g_lock);
  const Room room = g_room;
  ReleaseSRWLockShared(&g_lock);
  Frame &f = g_frames[1];
  if (room.head.empty() && !room.pill) { f.vis = 0; return; }

  const float s = (float)bh / 1080.0f * g_scale * 1.15f;
  const float pad = 8.0f * s, chipH = 36.0f * s;
  FontFamily fam(L"Segoe UI");
  Font fHead(&fam, 15.0f * s, FontStyleBold, UnitPixel), fName(&fam, 16.0f * s, FontStyleBold, UnitPixel),
       fMs(&fam, 13.0f * s, FontStyleBold, UnitPixel);
  SolidBrush white(Color(255, 255, 255, 255)), grey(Color(255, 196, 202, 218));
  StringFormat sf;
  sf.SetTrimming(StringTrimmingEllipsisCharacter);
  sf.SetFormatFlags(StringFormatFlagsNoWrap);
  sf.SetLineAlignment(StringAlignmentCenter);

  int w, h;
  float headW = 0, noteW = 0;
  std::wstring pillText;
  if (room.pill) {   // a race: just the signal, in a corner
    pillText = room.pingText;
    w = (int)(pad * 2 + 26.0f * s + 54.0f * s);
    h = (int)(pad * 2 + 18.0f * s);
  } else {   // the head and the note take what their text needs
    Bitmap probe(1, 1);
    Graphics g(&probe);
    Gdiplus::RectF box;
    g.MeasureString(room.head.c_str(), -1, &fHead, PointF(0, 0), &box);
    headW = box.Width + 12.0f * s;
    if (!room.note.empty()) { g.MeasureString(room.note.c_str(), -1, &fName, PointF(0, 0), &box); noteW = box.Width + 12.0f * s; }
    w = (int)(pad * 2 + headW + noteW);
    h = (int)(pad * 2 + chipH);
  }
  if (w <= 0 || h <= 0) return;
  std::vector<uint32_t> px((size_t)w * h);
  {
    Bitmap bmp(w, h, w * 4, PixelFormat32bppPARGB, (BYTE *)px.data());
    Graphics g(&bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    GraphicsPath bg;
    RoundRect(bg, 0.5f, 0.5f, (float)w - 1.0f, (float)h - 1.0f, room.pill ? (float)h / 2 : 10.0f * s);
    SolidBrush fill(Color(room.pill ? 200 : 225, 14, 16, 22));
    g.FillPath(&fill, &bg);
    if (room.pill) {
      DrawSignal(g, pad + 4 * s, pad, 18.0f * s, s, room.pillPing);
      g.DrawString(pillText.c_str(), -1, &fMs, Gdiplus::RectF(pad + 28 * s, pad, 54.0f * s, 18.0f * s), &sf, &white);
    } else {
      g.DrawString(room.head.c_str(), -1, &fHead, Gdiplus::RectF(pad + 4 * s, pad, headW - 4 * s, chipH), &sf, &white);
      if (!room.note.empty()) g.DrawString(room.note.c_str(), -1, &fName, Gdiplus::RectF(pad + headW, pad, noteW, chipH), &sf, &grey);
    }
  }
  // the strip: top of the screen, between the page title and the profile card; the signal: bottom right corner
  int x = room.pill ? bw - w - (int)(bw * 0.025f) : (int)(bw * 0.47f) - w / 2;
  if (x < 0) x = 0;
  const int y = room.pill ? bh - h - (int)(bh * 0.05f) : (int)(bh * 0.022f);
  AcquireSRWLockExclusive(&g_fLock);
  f.px.swap(px);
  f.w = w; f.h = h; f.x = x; f.y = y;
  ++f.gen;
  ReleaseSRWLockExclusive(&g_fLock);
  f.alpha = 255;
  f.vis = 1;
}

// ---- window thread -------------------------------------------------------------------------------
static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_NCHITTEST) return HTTRANSPARENT;
  if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
  return DefWindowProcW(h, m, w, l);
}

static bool GameFront(RECT *client) {
  if (g_inGame) {   // the game draws the card itself: it only needs the back buffer size
    const int bw = (int)g_bbW, bh = (int)g_bbH;
    if (bw < 200 || bh < 120) return false;
    client->left = 0; client->top = 0; client->right = bw; client->bottom = bh;
    return true;
  }
  HWND gw = g_desktopHwnd;
  if (!gw || !IsWindow(gw) || IsIconic(gw) || !IsWindowVisible(gw)) return false;
  HWND fg = GetForegroundWindow();
  if (!fg) return false;
  DWORD pid = 0;
  GetWindowThreadProcessId(fg, &pid);
  if (pid != GetCurrentProcessId()) return false;
  RECT rc;
  if (!GetClientRect(gw, &rc)) return false;
  POINT p0 = {rc.left, rc.top}, p1 = {rc.right, rc.bottom};
  ClientToScreen(gw, &p0);
  ClientToScreen(gw, &p1);
  client->left = p0.x; client->top = p0.y; client->right = p1.x; client->bottom = p1.y;
  return client->right - client->left > 200 && client->bottom - client->top > 120;
}

static DWORD WINAPI Thread(void *) {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  Gdiplus::GdiplusStartupInput gi;
  ULONG_PTR token = 0;
  if (Gdiplus::GdiplusStartup(&token, &gi, nullptr) != Gdiplus::Ok) { log_line("[overlay] GDI+ failed\r\n"); return 0; }
  WNDCLASSW wc = {};
  wc.lpfnWndProc = WndProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"OnRushOverlay";
  RegisterClassW(&wc);
  if (!g_inGame) g_wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                          wc.lpszClassName, L"", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, wc.hInstance, nullptr);
  if (!g_inGame && !g_wnd) { log_line("[overlay] window failed (%lu)\r\n", GetLastError()); return 0; }

  struct Active { Card c; Gdiplus::Bitmap *art = nullptr; ULONGLONG t0 = 0; } cur;
  bool have = false;
  bool shown = false;
  int lastW = 0, lastH = 0, lastX = INT_MIN, lastY = INT_MIN;
  BYTE lastAlpha = 255;
  HDC screen = GetDC(nullptr), mem = CreateCompatibleDC(screen);
  HBITMAP dib = nullptr;
  void *bits = nullptr;
  int dibW = 0, dibH = 0;
  float drawnScale = 0;
  bool dirty = true;

  for (;;) {
    WaitForSingleObject(g_wake, have ? 16 : 250);
    UpdateRoom();
    if (!have) {
      Card next;
      bool got = false;
      AcquireSRWLockExclusive(&g_lock);
      if (!g_queue.empty()) { next = g_queue.front(); g_queue.erase(g_queue.begin()); got = true; }
      ReleaseSRWLockExclusive(&g_lock);
      if (!got) continue;
      if (next.tags) ReadTags(next);
      delete cur.art;
      cur.art = next.artMem ? LoadArtMem(*next.artMem) : LoadArt(next.artPath);
      cur.c = next;
      cur.t0 = GetTickCount64();
      have = true;
      dirty = true;
      log_line("[overlay] card '%ls' / '%ls' / '%ls' (art %s)\r\n", cur.c.line1.c_str(), cur.c.line2.c_str(), cur.c.line3.c_str(),
               cur.art ? "yes" : "no");
    }
    // a newer card replaces the one on screen after its slide-in (skips in a row stay readable)
    const ULONGLONG now = GetTickCount64();
    ULONGLONG age = now - cur.t0;
    {
      bool pending = false;
      AcquireSRWLockShared(&g_lock);
      pending = !g_queue.empty();
      ReleaseSRWLockShared(&g_lock);
      if (pending && age > 700) { have = false; continue; }
    }
    const ULONGLONG kIn = 260, kOut = 420;
    if (age >= g_holdMs + kOut) {
      g_frames[0].vis = 0;
      if (g_wnd) ShowWindow(g_wnd, SW_HIDE);
      shown = false;
      have = false;
      continue;
    }
    RECT cr;
    if (!GameFront(&cr)) { g_frames[0].vis = 0; if (shown) { ShowWindow(g_wnd, SW_HIDE); shown = false; } continue; }

    const int cw = cr.right - cr.left, ch = cr.bottom - cr.top;
    const float s = (float)ch / 1080.0f * g_scale * 1.15f;
    const int w = (int)(430 * s), h = (int)(86 * s);
    if (!dib || dibW != w || dibH != h) {
      if (dib) DeleteObject(dib);
      BITMAPINFO bi = {};
      bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
      bi.bmiHeader.biWidth = w;
      bi.bmiHeader.biHeight = -h;
      bi.bmiHeader.biPlanes = 1;
      bi.bmiHeader.biBitCount = 32;
      bi.bmiHeader.biCompression = BI_RGB;
      dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
      dibW = w; dibH = h; dirty = true;
    }
    if (!dib) continue;
    if (dirty || drawnScale != s) {
      SelectObject(mem, dib);
      Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppPARGB, (BYTE *)bits);
      Gdiplus::Graphics g(&bmp);
      DrawCard(g, cur.c, cur.art, s, w, h);
      drawnScale = s;
      dirty = false;
      if (g_inGame) {
        AcquireSRWLockExclusive(&g_fLock);
        g_frames[0].px.assign((const uint32_t *)bits, (const uint32_t *)bits + (size_t)w * h);
        g_frames[0].w = w; g_frames[0].h = h;
        ++g_frames[0].gen;
        ReleaseSRWLockExclusive(&g_fLock);
      }
    }
    // animation: slide in from the screen edge, hold, fade out
    const float margin = 24.0f * s;
    float slide = 1.0f;
    BYTE alpha = 255;
    if (age < kIn) { float t = (float)age / kIn; slide = 1.0f - (1.0f - t) * (1.0f - t); alpha = (BYTE)(255 * t); }
    else if (age > g_holdMs) { float t = (float)(age - g_holdMs) / kOut; alpha = (BYTE)(255 * (1.0f - t)); }
    const bool right = g_corner == 1 || g_corner == 3, bottom = g_corner >= 2;
    const int off = (int)((1.0f - slide) * (w * 0.35f));
    int x = right ? cr.right - w - (int)margin + off : cr.left + (int)((cr.right - cr.left) * 0.06f) - off;   // aligned with the menu button prompts
    const int bmargin = (int)((cr.bottom - cr.top) * 0.115f);   // a bit above the menu button prompts
    int y = bottom ? cr.bottom - h - (bmargin > (int)margin ? bmargin : (int)margin) : cr.top + (int)margin;
    if (g_inGame) {
      AcquireSRWLockExclusive(&g_fLock);
      g_frames[0].x = x; g_frames[0].y = y;
      ReleaseSRWLockExclusive(&g_fLock);
      g_frames[0].alpha = alpha;
      g_frames[0].vis = 1;
      continue;
    }
    POINT pos = {x, y}, src = {0, 0};
    SIZE sz = {w, h};
    BLENDFUNCTION bf = {AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA};
    if (!shown) { ShowWindow(g_wnd, SW_SHOWNOACTIVATE); shown = true; }
    SetWindowPos(g_wnd, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    UpdateLayeredWindow(g_wnd, screen, &pos, &sz, mem, &src, 0, &bf, ULW_ALPHA);
    (void)cw; (void)lastW; (void)lastH; (void)lastX; (void)lastY; (void)lastAlpha;
  }
}

static void Install() {
  wchar_t ini[MAX_PATH] = {};
  bool haveIni = GetEnvironmentVariableW(L"ONRUSH_INI", ini, MAX_PATH) > 0;
  if (haveIni) {
    g_enabled = GetPrivateProfileIntW(L"Overlay", L"Enabled", 1, ini) != 0;
    wchar_t cn[16] = {};
    GetPrivateProfileStringW(L"Overlay", L"Corner", L"BottomLeft", cn, 16, ini);
    g_corner = !_wcsicmp(cn, L"TopLeft") ? 0 : !_wcsicmp(cn, L"BottomLeft") ? 2 : !_wcsicmp(cn, L"BottomRight") ? 3 : !_wcsicmp(cn, L"TopRight") ? 1 : 2;
    int sc = (int)GetPrivateProfileIntW(L"Overlay", L"Scale", 100, ini);
    g_scale = (sc < 50 ? 50 : sc > 200 ? 200 : sc) / 100.0f;
    int sec = (int)GetPrivateProfileIntW(L"Overlay", L"Seconds", 6, ini);
    g_holdMs = (DWORD)(sec < 2 ? 2 : sec > 30 ? 30 : sec) * 1000;
    g_inGame = GetPrivateProfileIntW(L"Overlay", L"InGame", 1, ini) != 0;
  }
  wchar_t e[8] = {};
  if (GetEnvironmentVariableW(L"ONRUSH_OVERLAY", e, 8) && e[0] == L'0') g_enabled = false;
  if (!g_enabled) { log_line("[overlay] off\r\n"); return; }
  g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  HANDLE h = CreateThread(nullptr, 0, Thread, nullptr, 0, nullptr);
  if (h) CloseHandle(h);
  log_line("[overlay] installed (corner %d, scale %.2f, %lu ms)\r\n", g_corner, g_scale, (unsigned long)g_holdMs);
}

}  // namespace overlay
