// "Now playing" for the game's own soundtrack (the licensed songs of the reactive music).
//
// The music is Wwise interactive music; the songs are streamed files <id>.wem that the game opens by id
// (exe+0x1F4D70, the stream opener that formats "%u.wem", id in the second argument). The bank info
// audio:Ruyi/SoundbanksInfo.xml (in dat\*.dat) maps each id to its source name ("Artist - Title ...wav",
// stems and variants of the same song share the base name). When a stream of a new song opens, a card is
// queued. While the player's own playlist replaces the game music (music.inc) nothing is shown here.
//
// onrush.ini [Overlay] GameMusic = 1/0 turns these cards off (default 1).
#include <unordered_map>

namespace trax {

struct Song { std::wstring artist, title; };
static std::unordered_map<uint32_t, std::string> g_ids;   // stream id -> song key (read-only once g_ready)
static std::unordered_map<std::string, Song> g_songs;
static volatile LONG g_ready = 0;
static std::string g_cur;
static ULONGLONG g_lastShown = 0;
static bool g_enabled = true;

static bool Skip(const std::string &l) {
  static const char *const kSkip[] = {"rms_", "landing_stinger", "build_to", "accept", "vo_", "ui_", "mus_ui"};
  for (const char *s : kSkip) if (l.rfind(s, 0) == 0) return true;
  return false;
}

// Base name of a stream's source ("Artist_-_Title (Remix)"), variant markers cut off; empty if not a song.
static std::string BaseName(const std::string &name) {
  std::string n = name;
  size_t dot = n.rfind('.');
  if (dot != std::string::npos) n.resize(dot);
  std::string l = n;
  for (char &c : l) c = (char)tolower((unsigned char)c);
  if (Skip(l)) return "";
  static const char *const kCut[] = {" brute", "_brute", " tkdwn", "_tkdwn", " takedown", " airtime", "_loading", " loading", " lodaing",
                                     " ui", "_ui", " ending", "_ending", "_eor", " eor", " hq", "_end stingers", " end stingers",
                                     "_master", " master", "_stinger", " stinger", "_intro", " intro", " st", "_st"};
  size_t cut = n.size();
  for (const char *k : kCut) { size_t p = l.find(k); if (p != std::string::npos && p > 3 && p < cut) cut = p; }
  n.resize(cut);
  while (!n.empty() && (n.back() == ' ' || n.back() == '_' || n.back() == '-')) n.pop_back();
  return n;
}

static std::string KeyOf(const std::string &base) {
  std::string k;
  for (char c : base) {
    if (c == '(') break;
    if (isalnum((unsigned char)c)) k += (char)tolower((unsigned char)c);
  }
  return k;
}

static bool Split(const std::string &base, Song &out) {
  size_t p = base.find(" - ");
  size_t len = 3;
  if (p == std::string::npos) { p = base.find("_-_"); len = 3; }
  if (p == std::string::npos) { p = base.find("_- "); len = 3; }
  if (p == std::string::npos) { p = base.find(" -_"); len = 3; }
  if (p == std::string::npos) return false;
  std::string a = base.substr(0, p), t = base.substr(p + len);
  for (char &c : a) if (c == '_') c = ' ';
  for (char &c : t) if (c == '_') c = ' ';
  auto trim = [](std::string &s) { while (!s.empty() && s.back() == ' ') s.pop_back(); size_t i = 0; while (i < s.size() && s[i] == ' ') ++i; s.erase(0, i); };
  trim(a); trim(t);
  if (a.empty() || t.empty()) return false;
  out.artist = ach::Utf8W(a);
  out.title = ach::Utf8W(t);
  return true;
}

static bool Load() {
  wchar_t exe[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  std::wstring dir = exe;
  dir.resize(dir.find_last_of(L"\\/"));
  ach::Dat dat;
  if (!ach::DatOpen(dat, dir + L"\\dat")) return false;
  std::vector<uint32_t> nodes;
  ach::DatFind(dat, "audio:Ruyi/SoundbanksInfo.xml", false, nodes);
  std::vector<uint8_t> buf;
  if (nodes.empty() || !ach::DatRead(dat, nodes.back(), buf)) { log_line("[trax] SoundbanksInfo.xml not found\r\n"); ach::DatClose(dat); return false; }
  ach::DatClose(dat);
  const std::string x((const char *)buf.data(), buf.size());
  size_t s0 = x.find("<StreamedFiles>"), s1 = x.find("</StreamedFiles>");
  if (s0 == std::string::npos || s1 == std::string::npos) return false;
  struct E { uint32_t id; std::string base; };
  std::vector<E> all;
  size_t p = s0;
  while ((p = x.find("<File Id=\"", p)) != std::string::npos && p < s1) {
    uint32_t id = (uint32_t)strtoul(x.c_str() + p + 10, nullptr, 10);
    size_t e = x.find("</File>", p);
    if (e == std::string::npos) break;
    size_t a = x.find("<ShortName>", p);
    if (a != std::string::npos && a < e) {
      a += 11;
      size_t b = x.find("</ShortName>", a);
      std::string base = BaseName(x.substr(a, b - a));
      if (!base.empty()) all.push_back({id, base});
    }
    p = e;
  }
  for (const E &e : all) {
    Song s;
    std::string k = KeyOf(e.base);
    if (k.size() >= 6 && !g_songs.count(k) && Split(e.base, s)) g_songs[k] = s;
  }
  for (const E &e : all) {
    std::string k = KeyOf(e.base);
    if (g_songs.count(k)) g_ids[e.id] = k;
  }
  log_line("[trax] %zu songs, %zu streams\r\n", g_songs.size(), g_ids.size());
  return !g_songs.empty();
}

typedef uint64_t (*PFN_Open)(void *, uint32_t, void *, void *, void *, void *);
static PFN_Open g_trueOpen = nullptr;

static uint64_t HookOpen(void *a, uint32_t id, void *c, void *d, void *e, void *f) {
  { static LONG s_all = 0; if (InterlockedIncrement(&s_all) <= 150) log_line("[trax] open %u (%s)\r\n", id, g_ready == 1 && g_ids.count(id) ? "song" : "other"); }
  if (g_ready == 1 && g_enabled) {
    auto it = g_ids.find(id);
    if (it != g_ids.end() && it->second != g_cur) {
      const ULONGLONG now = GetTickCount64();
      const Song &s = g_songs[it->second];
      static LONG s_n = 0;
      if (InterlockedIncrement(&s_n) <= 60) log_line("[trax] stream %u -> %ls - %ls\r\n", id, s.artist.c_str(), s.title.c_str());
      if (now - g_lastShown > 12000) {
        g_cur = it->second;
        g_lastShown = now;
        if (!music::Active()) {
          overlay::Card card;
          card.head = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_PORTUGUESE ? L"TOCANDO AGORA" : L"NOW PLAYING";
          card.line1 = s.title;
          card.line2 = s.artist;
          card.music = true;
          overlay::Push(card);
        }
      }
    }
  }
  return g_trueOpen(a, id, c, d, e, f);
}

static DWORD WINAPI LoadThread(void *) {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
  Sleep(4000);
  InterlockedExchange(&g_ready, Load() ? 1 : 2);
  if (g_ready == 1 && GetEnvironmentVariableW(L"ONRUSH_TRAX_TEST", nullptr, 0)) {   // dev: show a card for the first song
    Sleep(40000);
    const Song &s = g_songs.begin()->second;
    overlay::Card card;
    card.head = L"TOCANDO AGORA"; card.line1 = s.title; card.line2 = s.artist; card.music = true;
    overlay::g_hintSkip = true; overlay::NowPlaying(L"", s.title, s.artist);   // dev: also preview the playlist card with the skip hint
  }
  return 0;
}

static void Install(HMODULE hExe) {
  wchar_t ini[MAX_PATH] = {};
  if (GetEnvironmentVariableW(L"ONRUSH_INI", ini, MAX_PATH) && GetPrivateProfileIntW(L"Overlay", L"GameMusic", 1, ini) == 0) g_enabled = false;
  if (!g_enabled) return;
  static const uint8_t kHead[] = {0x40, 0x55, 0x48, 0x81, 0xEC, 0x20, 0x02, 0x00, 0x00, 0x48, 0x8D, 0x6C, 0x24, 0x20};
  if (!mouse::HookAt((uint8_t *)hExe + 0x001F4D70, kHead, sizeof(kHead), (void *)&HookOpen, (void **)&g_trueOpen)) {
    log_line("[trax] unexpected stream opener code; game soundtrack cards off\r\n");
    return;
  }
  HANDLE h = CreateThread(nullptr, 0, LoadThread, nullptr, 0, nullptr);
  if (h) CloseHandle(h);
  log_line("[trax] installed\r\n");
}

}  // namespace trax
