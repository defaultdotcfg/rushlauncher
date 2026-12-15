// The game's own achievements, shown as a notification card (overlay.inc) when one unlocks.
//
// The game's AchievementSystem hands every update to its platform object, loAchievementDurango
// (vtable exe+0x13EE7A0): slot 2 (exe+0xD1530) is Update(id, percent), and Unlock(id) is Update(id, 100).
// The id is the Xbox One achievement id ("xb1-id" in code:achievements/achievementdefinitions.json). The
// hook calls the original and, on 100 %, queues a card with the achievement's icon, name and description.
//
// Texts and icons come from the player's own game files (dat\*.dat, read here with a small reader of the
// index format; see scripts/dat_tool.py): the definitions json (ids, kinds, icons), and the Xbox string
// table Onrush_CMSW.5_LocalizedStrings.xml (names and descriptions in many languages, in id order).
//
// Calls in the first seconds after start are ignored (the game may replay what it already knows), and an
// achievement is announced once: ach_seen.txt next to the game keeps the ids already shown.
// Progress: the game reports a percentage whenever one changes. The highest seen of each is kept in the profile's
// save folder (achievements.tsv: id, percent, kind, name, description) and the icons in <save>\_machine\ach, for
// the in-game screen (ach_panel.inc) and the launcher's Achievements tab.
//
// Dev: ONRUSH_ACH_TEST="7,11" shows those achievements ~15 s after start (no game call needed).
#include <set>
#include <map>

namespace ach {

// ---- dat reader ------------------------------------------------------------------------------------
struct Dat {
  std::vector<uint8_t> ndx;
  uint32_t nn = 0, nb = 0, bs = 0, np = 0;
  size_t nodeOff = 0, blkOff = 0, packOff = 0, strOff = 0;
  std::wstring dir;
  std::vector<HANDLE> packs;
};

static bool Lz4Block(const uint8_t *src, size_t n, std::vector<uint8_t> &out) {
  out.clear();
  size_t i = 0;
  while (i < n) {
    const uint8_t tok = src[i++];
    size_t lit = tok >> 4;
    if (lit == 15) { uint8_t b; do { if (i >= n) return false; b = src[i++]; lit += b; } while (b == 255); }
    if (i + lit > n) return false;
    out.insert(out.end(), src + i, src + i + lit);
    i += lit;
    if (i >= n) break;
    if (i + 2 > n) return false;
    const size_t off = src[i] | (src[i + 1] << 8);
    i += 2;
    if (!off || off > out.size()) return false;
    size_t ml = tok & 15;
    if (ml == 15) { uint8_t b; do { if (i >= n) return false; b = src[i++]; ml += b; } while (b == 255); }
    ml += 4;
    size_t st = out.size() - off;
    for (size_t k = 0; k < ml; ++k) { uint8_t c = out[st + k]; out.push_back(c); }
  }
  return true;
}

static bool ReadWhole(const std::wstring &path, std::vector<uint8_t> &data) {
  HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  LARGE_INTEGER sz = {};
  GetFileSizeEx(f, &sz);
  data.resize((size_t)sz.QuadPart);
  DWORD got = 0;
  bool ok = ReadFile(f, data.data(), (DWORD)data.size(), &got, nullptr) && got == data.size();
  CloseHandle(f);
  return ok;
}

static bool DatOpen(Dat &d, const std::wstring &datDir) {
  d.dir = datDir;
  if (!ReadWhole(datDir + L"\\index\\dat.ndx", d.ndx) && !ReadWhole(datDir + L"\\dat.ndx", d.ndx)) return false;
  if (d.ndx.size() < 0x30) return false;
  const uint32_t *h = (const uint32_t *)d.ndx.data();
  d.nn = h[3]; d.nb = h[4]; d.bs = h[5]; d.np = h[8];
  d.nodeOff = 0x30;
  d.blkOff = d.nodeOff + 56ull * d.nn;
  d.packOff = d.blkOff + 12ull * d.nb;
  d.strOff = d.packOff + 8ull * d.np;
  if (d.strOff > d.ndx.size() || d.bs == 0 || d.bs > (1u << 24)) return false;
  d.packs.assign(d.np, INVALID_HANDLE_VALUE);
  return true;
}

static void DatClose(Dat &d) {
  for (HANDLE h : d.packs) if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
  d.packs.clear();
}

static const char *NodePath(const Dat &d, uint32_t i) {
  uint64_t po = *(const uint64_t *)(d.ndx.data() + d.nodeOff + 56ull * i);
  return (const char *)d.ndx.data() + d.strOff + po;
}

// Last node (files only) whose path equals `path`, or whose path starts with `path` when prefix is set.
static void DatFind(const Dat &d, const char *path, bool prefix, std::vector<uint32_t> &out) {
  const size_t n = strlen(path);
  for (uint32_t i = 0; i < d.nn; ++i) {
    const uint8_t *nd = d.ndx.data() + d.nodeOff + 56ull * i;
    if (*(const uint32_t *)(nd + 28) == 0xFFFFFFFFu) continue;   // directory
    const char *p = NodePath(d, i);
    if (_strnicmp(p, path, n) != 0) continue;
    if (!prefix && p[n] != 0) continue;
    out.push_back(i);
  }
}

static bool DatRead(Dat &d, uint32_t node, std::vector<uint8_t> &out) {
  const uint8_t *nd = d.ndx.data() + d.nodeOff + 56ull * node;
  uint32_t size = *(const uint32_t *)(nd + 24), block = *(const uint32_t *)(nd + 28), offset = *(const uint32_t *)(nd + 32);
  out.clear();
  out.reserve(size);
  std::vector<uint8_t> raw, blk;
  uint32_t pos = offset, left = size;
  while (left > 0) {
    if (block >= d.nb) return false;
    const uint32_t *b = (const uint32_t *)(d.ndx.data() + d.blkOff + 12ull * block);
    const uint32_t pack = b[0], poff = b[1], csz = b[2];
    if (pack >= d.np) return false;
    if (d.packs[pack] == INVALID_HANDLE_VALUE) {
      uint64_t no = *(const uint64_t *)(d.ndx.data() + d.packOff + 8ull * pack);
      std::string nm = (const char *)d.ndx.data() + d.strOff + no;
      std::wstring w(nm.begin(), nm.end());
      d.packs[pack] = CreateFileW((d.dir + L"\\" + w + L".dat").c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                  OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, nullptr);
      if (d.packs[pack] == INVALID_HANDLE_VALUE) return false;
    }
    raw.resize(csz);
    LARGE_INTEGER li; li.QuadPart = poff;
    DWORD got = 0;
    if (!SetFilePointerEx(d.packs[pack], li, nullptr, FILE_BEGIN) || !ReadFile(d.packs[pack], raw.data(), csz, &got, nullptr) || got != csz) return false;
    if (!Lz4Block(raw.data(), raw.size(), blk)) { if (csz == d.bs) blk = raw; else return false; }
    if (pos >= blk.size()) return false;
    size_t take = std::min<size_t>(left, blk.size() - pos);
    out.insert(out.end(), blk.begin() + pos, blk.begin() + pos + take);
    left -= (uint32_t)take;
    pos = 0;
    ++block;
  }
  return true;
}

// ---- definitions and texts --------------------------------------------------------------------------
struct Def {
  int xb = 0;
  std::string type, image;
  std::wstring name, desc, descEn;   // descEn: the game's own (English) text; desc: in the chosen language when ach_lang.tsv has it
};
static std::vector<Def> g_defs;                 // sorted by xb1-id
// Optional local file ach_lang.tsv next to the game: row "head" and rows "d0".."d31" (the k-th description in id
// order), one column per language (header row: key, pt-BR, es-ES, ...). Kept by the player, never shipped.
static std::map<std::string, std::vector<std::wstring>> g_trans;
static std::vector<std::wstring> g_transCols;
static std::wstring g_head;                     // "unlocked" card header in the chosen language ("" = built-in)
static Dat g_dat;
static SRWLOCK g_dlock = SRWLOCK_INIT;
static volatile LONG g_ready = 0;               // 1 = defs loaded, 2 = failed
static std::set<int> g_seen;
static std::wstring g_seenPath;
static ULONGLONG g_t0 = 0;
static std::map<int, int> g_pct;                // guarded by g_dlock
static std::wstring g_progressPath, g_iconDir;

static std::string JStr(const std::string &o, const char *key) {
  std::string k = std::string("\"") + key + "\"";
  size_t p = o.find(k);
  if (p == std::string::npos) return "";
  p = o.find(':', p);
  if (p == std::string::npos) return "";
  p = o.find('"', p);
  if (p == std::string::npos) return "";
  size_t e = o.find('"', p + 1);
  return e == std::string::npos ? "" : o.substr(p + 1, e - p - 1);
}
static int JInt(const std::string &o, const char *key, int def = -1) {
  std::string k = std::string("\"") + key + "\"";
  size_t p = o.find(k);
  if (p == std::string::npos) return def;
  p = o.find(':', p);
  if (p == std::string::npos) return def;
  return atoi(o.c_str() + p + 1);
}

static std::wstring Utf8W(const std::string &s) {
  int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
  std::wstring w(n > 0 ? n : 0, L'\0');
  if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
  return w;
}
static std::string XmlDecode(std::string s) {
  struct R { const char *a, *b; } rep[] = {{"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}, {"&#10;", " "}, {"&#13;", ""}, {"&amp;", "&"}};
  for (const R &r : rep) {
    size_t p = 0;
    while ((p = s.find(r.a, p)) != std::string::npos) { s.replace(p, strlen(r.a), r.b); p += strlen(r.b); }
  }
  return s;
}

// Rows of the spreadsheet-xml: each row a list of cell strings (ss:Index gaps are filled with empty cells).
static void XmlRows(const std::string &x, std::vector<std::vector<std::string>> &rows) {
  size_t p = 0;
  for (;;) {
    size_t r0 = x.find("<ss:Row", p);
    if (r0 == std::string::npos) break;
    size_t r1 = x.find("</ss:Row>", r0);
    if (r1 == std::string::npos) break;
    std::vector<std::string> cells;
    size_t q = r0;
    for (;;) {
      size_t c0 = x.find("<ss:Cell", q);
      if (c0 == std::string::npos || c0 > r1) break;
      size_t ce = x.find('>', c0);
      size_t c1 = x.find("</ss:Cell>", ce);
      bool selfClose = ce != std::string::npos && x[ce - 1] == '/';
      size_t ix = x.find("ss:Index=\"", c0);
      if (ix != std::string::npos && ix < ce) { size_t want = (size_t)atoi(x.c_str() + ix + 10); while (cells.size() + 1 < want) cells.push_back(""); }
      std::string text;
      if (!selfClose && c1 != std::string::npos && c1 < r1 + 1) {
        size_t d0 = x.find("<ss:Data", ce);
        if (d0 != std::string::npos && d0 < c1) { size_t d1 = x.find('>', d0); size_t d2 = x.find("</ss:Data>", d1); if (d2 != std::string::npos && d2 <= c1) text = XmlDecode(x.substr(d1 + 1, d2 - d1 - 1)); }
      }
      cells.push_back(text);
      q = selfClose ? ce + 1 : (c1 == std::string::npos ? ce + 1 : c1 + 10);
    }
    rows.push_back(cells);
    p = r1 + 9;
  }
}

static std::wstring Utf8W(const std::string &s);

// ach_lang.tsv (UTF-8, tab separated) from the game's folder, once.
static void LoadTrans(const std::wstring &dir) {
  FILE *f = nullptr;
  if (_wfopen_s(&f, (dir + L"\\ach_lang.tsv").c_str(), L"rb") != 0 || !f) return;
  std::string all;
  char buf[4096];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) all.append(buf, n);
  fclose(f);
  if (all.size() >= 3 && (uint8_t)all[0] == 0xEF && (uint8_t)all[1] == 0xBB && (uint8_t)all[2] == 0xBF) all.erase(0, 3);
  size_t p = 0;
  bool first = true;
  while (p < all.size()) {
    size_t e = all.find('\n', p);
    if (e == std::string::npos) e = all.size();
    std::string line = all.substr(p, e - p);
    p = e + 1;
    while (!line.empty() && (line.back() == '\r')) line.pop_back();
    if (line.empty()) continue;
    std::vector<std::wstring> cells;
    size_t q = 0;
    for (;;) {
      size_t t = line.find('\t', q);
      cells.push_back(Utf8W(line.substr(q, t == std::string::npos ? std::string::npos : t - q)));
      if (t == std::string::npos) break;
      q = t + 1;
    }
    if (first) { first = false; g_transCols = cells; continue; }
    if (cells.size() > 1) { std::string key(cells[0].begin(), cells[0].end()); g_trans[key] = cells; }
  }
  log_line("[ach] ach_lang.tsv: %zu languages, %zu rows\r\n", g_transCols.size() ? g_transCols.size() - 1 : 0, g_trans.size());
}

// The text language the player chose (the options page keeps ONRUSH_TEXT_LANG; else the Windows language).
static std::wstring CurLang() {
  wchar_t loc[LOCALE_NAME_MAX_LENGTH] = {};
  DWORD n = GetEnvironmentVariableW(L"ONRUSH_TEXT_LANG", loc, LOCALE_NAME_MAX_LENGTH);
  if (n == 0 || n >= LOCALE_NAME_MAX_LENGTH) GetUserDefaultLocaleName(loc, LOCALE_NAME_MAX_LENGTH);
  return loc;
}

// Descriptions and header in the current language (English = the game's own text). Safe to call any time.
static void ApplyLang() {
  if (g_ready != 1) return;
  const std::wstring want = CurLang();
  int col = -1;
  for (size_t c = 1; c < g_transCols.size(); ++c) if (_wcsnicmp(g_transCols[c].c_str(), want.c_str(), 2) == 0) { col = (int)c; break; }
  AcquireSRWLockExclusive(&g_dlock);
  for (size_t k = 0; k < g_defs.size(); ++k) {
    g_defs[k].desc = g_defs[k].descEn;
    if (col < 0) continue;
    auto it = g_trans.find("d" + std::to_string(k));
    if (it != g_trans.end() && (size_t)col < it->second.size() && !it->second[col].empty()) g_defs[k].desc = it->second[col];
  }
  g_head.clear();
  if (col >= 0) { auto it = g_trans.find("head"); if (it != g_trans.end() && (size_t)col < it->second.size()) g_head = it->second[col]; }
  ReleaseSRWLockExclusive(&g_dlock);
  log_line("[ach] texts in %ls (%ls)\r\n", want.c_str(), col >= 0 ? g_transCols[col].c_str() : L"game's own");
}

static bool LoadDefs() {
  wchar_t exe[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  std::wstring dir = exe;
  dir.resize(dir.find_last_of(L"\\/"));
  if (!DatOpen(g_dat, dir + L"\\dat")) { log_line("[ach] no dat index in %ls\r\n", dir.c_str()); return false; }
  std::vector<uint32_t> nodes;
  std::vector<uint8_t> buf;
  DatFind(g_dat, "code:achievements/achievementdefinitions.json", false, nodes);
  if (nodes.empty() || !DatRead(g_dat, nodes.back(), buf)) { log_line("[ach] definitions not found\r\n"); return false; }
  std::string js((const char *)buf.data(), buf.size());
  std::vector<Def> defs;
  size_t p = js.find('[');
  while ((p = js.find('{', p)) != std::string::npos) {
    size_t e = js.find('}', p);
    if (e == std::string::npos) break;
    std::string o = js.substr(p, e - p + 1);
    p = e + 1;
    int xb = JInt(o, "xb1-id");
    if (xb < 0) continue;
    Def d;
    d.xb = xb;
    d.type = JStr(o, "type");
    d.image = JStr(o, "image");
    defs.push_back(d);
  }
  std::sort(defs.begin(), defs.end(), [](const Def &a, const Def &b) { return a.xb < b.xb; });

  // texts: the k-th "Achievement Name" row belongs to the k-th id
  nodes.clear();
  DatFind(g_dat, "code:achievements/Onrush_CMSW.5_LocalizedStrings.xml", false, nodes);
  if (!nodes.empty() && DatRead(g_dat, nodes.back(), buf)) {
    std::string xml((const char *)buf.data(), buf.size());
    std::vector<std::vector<std::string>> rows;
    XmlRows(xml, rows);
    if (!rows.empty()) {
      wchar_t loc[LOCALE_NAME_MAX_LENGTH] = {};
      GetUserDefaultLocaleName(loc, LOCALE_NAME_MAX_LENGTH);
      auto col = [&](const std::wstring &want) { for (size_t c = 0; c < rows[0].size(); ++c) if (_wcsicmp(Utf8W(rows[0][c]).c_str(), want.c_str()) == 0) return (int)c; return -1; };
      int c = col(loc);
      if (c < 0) { std::wstring pre = loc; size_t dash = pre.find(L'-'); if (dash != std::wstring::npos) pre.resize(dash); c = col(pre); }
      if (c < 0) c = col(L"default");
      if (c < 0) c = 2;
      size_t kn = 0, kd = 0;
      for (size_t i = 1; i < rows.size(); ++i) {
        if (rows[i].size() < 3 || (size_t)c >= rows[i].size()) continue;
        const std::string &cat = rows[i][1];
        std::string t = rows[i][c].empty() ? rows[i][2] : rows[i][c];
        if (cat == "Achievement Name") { if (kn < defs.size()) defs[kn].name = Utf8W(t); ++kn; }
        else if (cat == "Achievement Description") { if (kd < defs.size()) defs[kd].desc = Utf8W(t); ++kd; }
      }
      log_line("[ach] %zu achievements, %zu names, %zu descriptions (column '%ls')\r\n", defs.size(), kn, kd, Utf8W(rows[0][c]).c_str());
    }
  }
  for (Def &d : defs) d.descEn = d.desc;
  LoadTrans(dir);
  AcquireSRWLockExclusive(&g_dlock);
  g_defs = defs;
  ReleaseSRWLockExclusive(&g_dlock);
  return !defs.empty();
}

static DWORD TypeColor(const std::string &t) {
  if (t == "gold") return 0xFFFFC832;
  if (t == "silver") return 0xFFC8D0DC;
  if (t == "platinum") return 0xFF8FE3FF;
  return 0xFFD9893C;   // bronze
}

// ---- progress -----------------------------------------------------------------------------------------
struct Item { int xb, percent; std::string type; std::wstring name, desc; };

static std::vector<Item> Items() {
  std::vector<Item> out;
  AcquireSRWLockShared(&g_dlock);
  for (const Def &d : g_defs) {
    const auto p = g_pct.find(d.xb);
    out.push_back({d.xb, p == g_pct.end() ? 0 : p->second, d.type, d.name, d.desc});
  }
  ReleaseSRWLockShared(&g_dlock);
  return out;
}

static std::vector<uint8_t> Icon(int xb) {
  std::vector<uint8_t> png;
  AcquireSRWLockExclusive(&g_dlock);   // the pack handles are shared
  for (const Def &d : g_defs)
    if (d.xb == xb && !d.image.empty()) {
      std::vector<uint32_t> nodes;
      DatFind(g_dat, ("code:achievements/" + d.image).c_str(), false, nodes);
      if (!nodes.empty()) DatRead(g_dat, nodes.back(), png);
    }
  ReleaseSRWLockExclusive(&g_dlock);
  return png;
}

static std::string Narrow(const std::wstring &w) {
  int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(n > 0 ? n : 0, '\0');
  if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
  for (char &ch : s) if (ch == '\t' || ch == '\r' || ch == '\n') ch = ' ';
  return s;
}

static void SaveProgress() {
  if (g_ready != 1) return;
  const std::vector<Item> items = Items();
  static SRWLOCK file = SRWLOCK_INIT;
  AcquireSRWLockExclusive(&file);
  const std::wstring tmp = g_progressPath + L".tmp";
  FILE *f = nullptr;
  if (_wfopen_s(&f, tmp.c_str(), L"wb") == 0 && f) {
    for (const Item &it : items)
      fprintf(f, "%d\t%d\t%s\t%s\t%s\n", it.xb, it.percent, it.type.c_str(), Narrow(it.name).c_str(), Narrow(it.desc).c_str());
    fclose(f);
    MoveFileExW(tmp.c_str(), g_progressPath.c_str(), MOVEFILE_REPLACE_EXISTING);
  }
  ReleaseSRWLockExclusive(&file);
}

static int ProfileCount(const std::wstring &root) {
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((root + L"\\*").c_str(), &fd);
  int n = 0;
  if (h == INVALID_HANDLE_VALUE) return 0;
  do {
    if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != L'.' && wcscmp(fd.cFileName, L"_machine") != 0) ++n;
  } while (FindNextFileW(h, &fd));
  FindClose(h);
  return n;
}

// The kept percentages, the profile's first file and the icons on disk (once the definitions are in).
static void LoadProgress() {
  const std::wstring profile = CsRoot(false), machine = CsRoot(true);
  g_progressPath = profile + L"\\achievements.tsv";
  g_iconDir = machine + L"\\ach";
  CreateDirectoryW(g_iconDir.c_str(), nullptr);
  FILE *f = nullptr;
  const bool had = _wfopen_s(&f, g_progressPath.c_str(), L"rb") == 0 && f;
  AcquireSRWLockExclusive(&g_dlock);
  if (had) {
    char line[1024];
    int id, pct;
    while (fgets(line, sizeof(line), f))
      if (sscanf_s(line, "%d\t%d", &id, &pct) == 2 && pct > g_pct[id]) g_pct[id] = pct;
  } else if (ProfileCount(profile.substr(0, profile.find_last_of(L'\\'))) <= 1) {
    for (int id : g_seen) g_pct[id] = 100;   // unlocked before this file existed (one profile: they are its own)
  }
  ReleaseSRWLockExclusive(&g_dlock);
  if (f) fclose(f);
}

static void ExportIcons() {
  for (const Item &it : Items()) {
    const std::wstring path = g_iconDir + L"\\" + std::to_wstring(it.xb) + L".png";
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) continue;
    const std::vector<uint8_t> png = Icon(it.xb);
    FILE *f = nullptr;
    if (!png.empty() && _wfopen_s(&f, path.c_str(), L"wb") == 0 && f) { fwrite(png.data(), 1, png.size(), f); fclose(f); }
  }
}

static DWORD WINAPI SaveThread(void *) { SaveProgress(); return 0; }

// The player changed the text language in the options: the descriptions and the card header follow, and the
// launcher's copy (achievements.tsv) is rewritten.
static void LangChanged() {
  if (g_ready != 1) return;
  ApplyLang();
  HANDLE h = CreateThread(nullptr, 0, SaveThread, nullptr, 0, nullptr);
  if (h) CloseHandle(h);
}

static void Record(int xb, int percent) {
  bool more = false;
  AcquireSRWLockExclusive(&g_dlock);
  int &have = g_pct[xb];
  if (percent > have) { have = percent > 100 ? 100 : percent; more = true; }
  ReleaseSRWLockExclusive(&g_dlock);
  if (!more || g_ready != 1) return;
  HANDLE h = CreateThread(nullptr, 0, SaveThread, nullptr, 0, nullptr);
  if (h) CloseHandle(h);
}

// Builds and queues the card of achievement `xb` (worker thread: it may have to wait for the definitions).
static void Announce(int xb, bool force) {
  for (int i = 0; i < 100 && g_ready == 0; ++i) Sleep(100);
  if (g_ready != 1) return;
  if (!force) {
    AcquireSRWLockExclusive(&g_dlock);
    bool fresh = g_seen.insert(xb).second;
    if (fresh && !g_seenPath.empty()) {
      FILE *f = nullptr;
      if (_wfopen_s(&f, g_seenPath.c_str(), L"ab") == 0 && f) { fprintf(f, "%d\n", xb); fclose(f); }
    }
    ReleaseSRWLockExclusive(&g_dlock);
    if (!fresh) return;
  }
  Def d;
  bool have = false;
  AcquireSRWLockShared(&g_dlock);
  for (const Def &x : g_defs) if (x.xb == xb) { d = x; have = true; }
  ReleaseSRWLockShared(&g_dlock);
  if (!have) { log_line("[ach] unknown id %d\r\n", xb); return; }
  overlay::Card c;
  AcquireSRWLockShared(&g_dlock);
  const std::wstring head = g_head;
  ReleaseSRWLockShared(&g_dlock);
  c.head = !head.empty() ? head : PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_PORTUGUESE ? L"CONQUISTA DESBLOQUEADA" : L"ACHIEVEMENT UNLOCKED";
  c.line1 = d.name.empty() ? L"Achievement" : d.name;
  c.line2 = d.desc;
  c.accent = TypeColor(d.type);
  if (!d.image.empty()) {
    std::vector<uint32_t> nodes;
    std::vector<uint8_t> png;
    AcquireSRWLockExclusive(&g_dlock);   // the pack handles are shared
    DatFind(g_dat, ("code:achievements/" + d.image).c_str(), false, nodes);
    bool ok = !nodes.empty() && DatRead(g_dat, nodes.back(), png);
    ReleaseSRWLockExclusive(&g_dlock);
    if (ok) c.artMem = std::make_shared<std::vector<uint8_t>>(std::move(png));
  }
  log_line("[ach] unlocked #%d '%ls' (%s)\r\n", xb, c.line1.c_str(), d.type.c_str());
  overlay::Push(c);
}

struct Job { int xb; bool force; };
static DWORD WINAPI AnnounceThread(void *p) {
  Job j = *(Job *)p;
  delete (Job *)p;
  Announce(j.xb, j.force);
  return 0;
}
static void Spawn(int xb, bool force) {
  Job *j = new Job{xb, force};
  HANDLE h = CreateThread(nullptr, 0, AnnounceThread, j, 0, nullptr);
  if (h) CloseHandle(h); else delete j;
}

// ---- the hook ----------------------------------------------------------------------------------------
typedef uint64_t (*PFN_Update)(void *self, int id, int percent, int extra);
static PFN_Update g_trueUpdate = nullptr;

static uint64_t HookUpdate(void *self, int id, int percent, int extra) {
  static LONG s_n = 0;
  if (InterlockedIncrement(&s_n) <= 200) log_line("[ach] Update(id=%d, percent=%d, extra=%d)\r\n", id, percent, extra);
  uint64_t r = g_trueUpdate(self, id, percent, extra);
  Record(id, percent);
  if (percent >= 100 && GetTickCount64() - g_t0 > 45000) Spawn(id, false);
  return r;
}

static DWORD WINAPI PrepThread(void *) {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
  Sleep(2000);
  const bool ok = LoadDefs();
  if (ok) LoadProgress();
  InterlockedExchange(&g_ready, ok ? 1 : 2);
  if (ok) ApplyLang();
  if (ok) { SaveProgress(); ExportIcons(); }
  char t[128] = {};
  if (GetEnvironmentVariableA("ONRUSH_ACH_TEST", t, sizeof(t))) {
    Sleep(13000);
    for (char *tok = strtok(t, ","); tok; tok = strtok(nullptr, ",")) { Spawn(atoi(tok), true); Sleep(7000); }
  }
  return 0;
}

static void Install(HMODULE hExe) {
  g_t0 = GetTickCount64();
  wchar_t exe[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  std::wstring dir = exe;
  dir.resize(dir.find_last_of(L"\\/"));
  g_seenPath = dir + L"\\ach_seen.txt";
  { FILE *f = nullptr; if (_wfopen_s(&f, g_seenPath.c_str(), L"rb") == 0 && f) { int v; while (fscanf_s(f, "%d", &v) == 1) g_seen.insert(v); fclose(f); } }
  uint8_t *vt = (uint8_t *)hExe + 0x013EE7A0;
  void **slot = (void **)(vt + 0x10);
  if ((uint8_t *)*slot != (uint8_t *)hExe + 0x000D1530) { log_line("[ach] unexpected achievement code; notifications off\r\n"); return; }
  DWORD old = 0;
  if (!VirtualProtect(slot, sizeof(void *), PAGE_READWRITE, &old)) return;
  g_trueUpdate = (PFN_Update)*slot;
  *slot = (void *)&HookUpdate;
  VirtualProtect(slot, sizeof(void *), old, &old);
  HANDLE h = CreateThread(nullptr, 0, PrepThread, nullptr, 0, nullptr);
  if (h) CloseHandle(h);
  log_line("[ach] installed (%zu already shown)\r\n", g_seen.size());
}

}  // namespace ach
