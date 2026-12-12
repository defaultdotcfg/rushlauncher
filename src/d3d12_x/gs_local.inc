// DEV ONLY (ONRUSH_GS_LOCAL=1): a local GameSparks backend.
//
// The GameSparks C++ SDK in the game talks to its backend over its own websocket: easywsclient
// (patched by GameSparks, TLS through mbedtls on Winsock). GSConnection (exe+0xC55FF0) creates it with
// easywsclient::WebSocket::from_url(url, useMask, origin) at exe+0xC771A0 and then drives it on the game
// thread through the virtual interface of _RealWebSocket (vtable exe+0x111F160):
//   [0] destructor            [1] poll(timeout, errorCb, user)   [2] send(const std::string&)
//   [3] sendPing()            [4] close()                        [5] getReadyState() (0 closing,
//   1 closed, 2 connecting, 3 open)                              [6] _dispatch(messageCb, errorCb, user)
//   messageCb(const std::string &json, void *user); a pong arrives as { "@class" : ".pong" }.
// from_url is replaced: the SDK gets an object with that interface whose other end is the server below.
// Every message both ways goes to gslocal.log next to the game.
#include <algorithm>
#include <deque>
#include <map>
#include <vector>
#include <mutex>

namespace gsl {

static bool Enabled() {
  static const bool s_on = [] {
    char v[8] = {};
    return GetEnvironmentVariableA("ONRUSH_GS_LOCAL", v, sizeof(v)) && v[0] == '1';
  }();
  return s_on;
}

// ---------------------------------------------------------------------------- log
static void Log(const char *fmt, ...) {
  static std::mutex s_m;
  static FILE *s_f = nullptr;
  std::lock_guard<std::mutex> lk(s_m);
  if (!s_f) {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    wchar_t *s = wcsrchr(p, L'\\');
    if (s) wcscpy_s(s + 1, MAX_PATH - (s + 1 - p), L"gslocal.log");
    s_f = _wfsopen(p, L"w", _SH_DENYNO);
    if (!s_f) return;
  }
  SYSTEMTIME t;
  GetLocalTime(&t);
  fprintf(s_f, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
  va_list a;
  va_start(a, fmt);
  vfprintf(s_f, fmt, a);
  va_end(a);
  fputc('\n', s_f);
  fflush(s_f);
}

// ---------------------------------------------------------------------------- tiny JSON helpers
static std::string JStr(const std::string &j, const char *key) {  // first "key":"value" (unescaped copy)
  std::string k = std::string("\"") + key + "\"";
  size_t p = j.find(k);
  while (p != std::string::npos) {
    size_t q = p + k.size();
    while (q < j.size() && (isspace((unsigned char)j[q]) || j[q] == ':')) ++q;
    if (q < j.size() && j[q] == '"') {
      std::string v;
      for (++q; q < j.size() && j[q] != '"'; ++q) {
        if (j[q] == '\\' && q + 1 < j.size()) ++q;
        v.push_back(j[q]);
      }
      return v;
    }
    p = j.find(k, p + 1);
  }
  return std::string();
}
static std::string JEsc(const std::string &s) {
  std::string o;
  for (char c : s) {
    if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back(c); }
    else if ((unsigned char)c < 0x20) { char b[8]; sprintf_s(b, "\\u%04x", c); o += b; }
    else o.push_back(c);
  }
  return o;
}

static bool JInt(const std::string &j, const char *key, long long *out) {  // first "key": number
  std::string k = std::string("\"") + key + "\"";
  for (size_t p = j.find(k); p != std::string::npos; p = j.find(k, p + 1)) {
    size_t q = p + k.size();
    while (q < j.size() && (isspace((unsigned char)j[q]) || j[q] == ':')) ++q;
    if (q < j.size() && (j[q] == '-' || isdigit((unsigned char)j[q]))) { *out = _strtoi64(j.c_str() + q, nullptr, 10); return true; }
  }
  return false;
}

// ---------------------------------------------------------------------------- the socket
typedef void(__fastcall *PFN_MessageCb)(const std::string &msg, void *user);

class Socket;
static void ServerOnOpen(Socket *s);
static void ServerOnMessage(Socket *s, const std::string &msg);

// Same virtual layout as easywsclient::WebSocket in the game (see the top of this file).
class Socket {
public:
  int m_id;
  int m_state = 3;  // open
  std::string m_url;
  std::deque<std::string> m_in;  // server -> client, handed over by _dispatch
  std::mutex m_m;

  Socket(int id, const std::string &url) : m_id(id), m_url(url) {}
  virtual ~Socket() { Log("[#%d] socket deleted", m_id); }
  virtual void poll(int /*timeout*/, void * /*errorCb*/, void * /*user*/) {}
  virtual void send(const std::string &m) {
    if (m_state != 3) return;
    Log("[#%d] -> %s", m_id, m.c_str());
    ServerOnMessage(this, m);
  }
  virtual void sendPing() { Push("{ \"@class\" : \".pong\" }", false); }
  virtual void close() {
    if (m_state == 3) Log("[#%d] closed by the game", m_id);
    m_state = 1;
  }
  virtual int getReadyState() const { return m_state; }
  virtual void _dispatch(PFN_MessageCb cb, void * /*errorCb*/, void *user) {
    for (;;) {
      std::string m;
      {
        std::lock_guard<std::mutex> lk(m_m);
        if (m_in.empty()) return;
        m = std::move(m_in.front());
        m_in.pop_front();
      }
      if (cb) cb(m, user);
    }
  }

  void Push(const std::string &json, bool log = true) {  // server -> client
    if (log) Log("[#%d] <- %s", m_id, json.c_str());
    std::lock_guard<std::mutex> lk(m_m);
    m_in.push_back(json);
  }
};

// ---------------------------------------------------------------------------- the local server
static const char *kUserId = "5f0000000000000000000001";

static std::string PlayerName() {
  wchar_t w[64] = {};
  if (!GetEnvironmentVariableW(L"ONRUSH_PLAYER_NAME", w, 64)) wcscpy_s(w, L"Player");
  char u[192] = {};
  WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof(u), nullptr, nullptr);
  return u;
}

// ---------------------------------------------------------------------------- economy (Scrap, crates, vendor)
// The player's balance and crates live in gslocal_state.txt in the profile's save folder (the real backend kept them on
// its server). Owned items stay where the game keeps them: the owned bitset of the local save
// (exe+0x3CD100() + 8, bit = item id); the replies below only tell the game what it got.
// Item defs come from the game's own tables (code:metagame/lootItems.json as loaded): exe+0x183B170 count,
// exe+0x183B178 def pointers by id; def +0x90 id, +0x94 type (0 shell, 1 outfit, 2 victory anim, 4 trick,
// 5 tombstone), +0x98 rarity (0 default, 1 rare, 2 epic, 3 legendary), +0x9C requirement (0xF none).
struct State {
  long long scrap = 1000, crates = 3, opened = 0;
  // level: taken from the game's profile the first time (hasLevel 0), then kept here
  long long hasLevel = 0, level = 0, tier = 0, levelInTier = 0, xpInLevel = 0;
  // daily challenge: the local day it belongs to, progress per objective, reward paid
  long long dailyDay = -1, dailyDone = 0, dailyProgress[4] = {};
  // owned items (bit = item id), as the backend kept them: sent at sign-in as owneditems
  uint32_t owned[64] = {};
  // the other challenges (see "challenges" below): race counters by objective, and the tiers already paid per tag
  std::map<std::string, long long> ct;
  std::map<int, int> ctDone;
};
static State g_state;
static bool g_signedIn = false;  // the sign-in reply went out (it carries the balance and crate count)
static bool g_stateLoaded = false;

// One state per profile: the file sits in the profile's save folder (<save dir>\<player>, see CsRoot in
// connected_storage.inc), next to the game save that holds the owned items. Renaming or deleting a profile in the
// launcher moves or deletes that folder, so the balance follows; the in-game profile switch restarts the game
// with the other player's name.
static std::wstring StatePath() { return CsRoot(false) + L"\\gslocal_state.txt"; }
static void LoadState() {
  if (g_stateLoaded) return;
  g_stateLoaded = true;
  FILE *f = nullptr;
  Log("economy: state file %ls", StatePath().c_str());
  if (_wfopen_s(&f, StatePath().c_str(), L"r") || !f) { Log("economy: new state (Scrap %lld, crates %lld)", g_state.scrap, g_state.crates); return; }
  char line[1024];
  while (fgets(line, sizeof(line), f)) {
    long long v = 0;
    if (!strncmp(line, "owned=", 6)) {
      for (int i = 0; i < 64 && isxdigit((unsigned char)line[6 + i * 8]); ++i) {
        char w[9] = {};
        memcpy(w, line + 6 + i * 8, 8);
        g_state.owned[i] = (uint32_t)strtoul(w, nullptr, 16);
      }
    } else if (!strncmp(line, "ct=", 3)) {
      char *sp = strrchr(line, ' ');
      if (sp) g_state.ct[std::string(line + 3, sp)] = _strtoi64(sp + 1, nullptr, 10);
    } else if (!strncmp(line, "ctdone=", 7)) {
      char *sp = strrchr(line, ' ');
      if (sp) g_state.ctDone[atoi(line + 7)] = atoi(sp + 1);
    } else if (sscanf_s(line, "scrap=%lld", &v) == 1) g_state.scrap = v;
    else if (sscanf_s(line, "crates=%lld", &v) == 1) g_state.crates = v;
    else if (sscanf_s(line, "opened=%lld", &v) == 1) g_state.opened = v;
    else if (sscanf_s(line, "hasLevel=%lld", &v) == 1) g_state.hasLevel = v;
    else if (sscanf_s(line, "level=%lld", &v) == 1) g_state.level = v;
    else if (sscanf_s(line, "tier=%lld", &v) == 1) g_state.tier = v;
    else if (sscanf_s(line, "levelInTier=%lld", &v) == 1) g_state.levelInTier = v;
    else if (sscanf_s(line, "xpInLevel=%lld", &v) == 1) g_state.xpInLevel = v;
    else if (sscanf_s(line, "dailyDay=%lld", &v) == 1) g_state.dailyDay = v;
    else if (sscanf_s(line, "dailyDone=%lld", &v) == 1) g_state.dailyDone = v;
    else if (sscanf_s(line, "dailyProgress=%lld %lld %lld %lld", &g_state.dailyProgress[0], &g_state.dailyProgress[1],
                      &g_state.dailyProgress[2], &g_state.dailyProgress[3]) >= 1) {}
  }
  fclose(f);
  Log("economy: state loaded (Scrap %lld, crates %lld, opened %lld)", g_state.scrap, g_state.crates, g_state.opened);
}
static void SaveState() {
  // written to a .tmp and swapped in, so a crash while writing never loses the balance
  const std::wstring path = StatePath(), tmp = path + L".tmp";
  FILE *f = nullptr;
  if (_wfopen_s(&f, tmp.c_str(), L"w") || !f) { Log("economy: could not write the state file"); return; }
  fprintf(f, "scrap=%lld\ncrates=%lld\nopened=%lld\n", g_state.scrap, g_state.crates, g_state.opened);
  if (g_state.hasLevel)
    fprintf(f, "hasLevel=1\nlevel=%lld\ntier=%lld\nlevelInTier=%lld\nxpInLevel=%lld\n", g_state.level, g_state.tier,
            g_state.levelInTier, g_state.xpInLevel);
  if (g_state.dailyDay >= 0)
    fprintf(f, "dailyDay=%lld\ndailyDone=%lld\ndailyProgress=%lld %lld %lld %lld\n", g_state.dailyDay, g_state.dailyDone,
            g_state.dailyProgress[0], g_state.dailyProgress[1], g_state.dailyProgress[2], g_state.dailyProgress[3]);
  for (const auto &c : g_state.ct) fprintf(f, "ct=%s %lld\n", c.first.c_str(), c.second);
  for (const auto &c : g_state.ctDone) fprintf(f, "ctdone=%d %d\n", c.first, c.second);
  fprintf(f, "owned=");
  for (uint32_t w : g_state.owned) fprintf(f, "%08x", w);
  fprintf(f, "\n");
  const bool ok = fflush(f) == 0;
  fclose(f);
  if (!ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    Log("economy: could not write the state file");
}

static uint8_t *g_exe = nullptr;
struct Item { int id, type, rarity; };
static std::vector<Item> Items() {  // every item a crate or the vendor can hand out
  std::vector<Item> v;
  uint32_t n = *(const uint32_t *)(g_exe + 0x183B170);
  uint8_t *const *defs = (uint8_t *const *)(g_exe + 0x183B178);
  for (uint32_t i = 0; i < n && i < 4096; ++i) {
    const uint8_t *d = defs[i];
    if (!d) continue;
    Item it{*(const int *)(d + 0x90), *(const int *)(d + 0x94), *(const int *)(d + 0x98)};
    if (it.rarity < 1 || it.rarity > 3 || *(const int *)(d + 0x9C) != 0xF) continue;
    v.push_back(it);
  }
  return v;
}
static bool Owned(int id) {
  uint8_t *save = ((uint8_t *(__fastcall *)())(g_exe + 0x3CD100))();
  if ((uintptr_t)save < 0x10000 || id < 0 || id >= 0x104 * 8) return false;
  return (((const uint32_t *)(save + 8))[id >> 5] >> (id & 31)) & 1;
}
// The owned bitset the game uses is the one the sign-in reply's owneditems rebuilds (exe+0x3D9530 clears
// [exe+0x1829E60]+0x78, 2048 bits, and sets one bit per listed id); the save load fills the same bits. The backend's
// list is kept in the state file, so an item from a crate or the vendor survives a game that never got to save.
static const int kOwnedBits = 64 * 32;
static uint32_t *OwnedBits() {
  uint8_t *save = ((uint8_t *(__fastcall *)())(g_exe + 0x3CD100))();
  return (uintptr_t)save < 0x10000 ? nullptr : (uint32_t *)(save + 8);
}
static void GrantOwned(int id) {
  if (id >= 0 && id < kOwnedBits) g_state.owned[id >> 5] |= 1u << (id & 31);
}
static bool g_saveLoaded = false;  // the save profile finished loading (its owned bits are the player's)
static bool MergeOwnedFromSave() {  // items the game gave by itself (level rewards, older play) join the list
  uint32_t *bits = OwnedBits();
  if (!bits || !g_saveLoaded) return false;
  bool changed = false;
  for (int i = 0; i < 64; ++i)
    if (bits[i] & ~g_state.owned[i]) { g_state.owned[i] |= bits[i]; changed = true; }
  return changed;
}
// [id,...] for owneditems: the list plus whatever the game holds right now. The reply clears the game's bits before
// setting the listed ones, and the save may already be in memory without its load having completed (so not merged
// yet): nothing the game has is dropped, whatever the order.
static std::string OwnedJson() {
  const uint32_t *bits = OwnedBits();
  std::string s = "[";
  for (int id = 0; id < kOwnedBits; ++id)
    if (((g_state.owned[id >> 5] | (bits ? bits[id >> 5] : 0)) >> (id & 31)) & 1) {
      if (s.size() > 1) s += ",";
      s += std::to_string(id);
    }
  return s + "]";
}
static int CountOwned() {
  int n = 0;
  for (uint32_t w : g_state.owned) n += (int)__popcnt(w);
  return n;
}

static int Price(int rarity) { return rarity >= 3 ? 10000 : rarity == 2 ? 5000 : 3000; }      // lootItems item_price
static int DuplicateScrap(int rarity) { return rarity >= 3 ? 1000 : rarity == 2 ? 500 : 300; }  // a tenth of the price

static unsigned Rand() {
  static unsigned s = (unsigned)GetTickCount64() * 2654435761u;
  s ^= s << 13; s ^= s >> 17; s ^= s << 5;
  return s;
}

// OPEN_LOOT_BOX -> scriptData.loot { items[3], total_num_lootboxes, total_currency } (exe+0x35A510).
// An item is { "id", "new_item", "duplicate_value" } (the game marks it owned) or a Scrap pile
// { "table_name":"currency", "value", "rarity" }.
static std::string OpenCrate() {
  if (g_state.crates <= 0) return "{\"loot_error\":{\"loc_id\":\"ID_FAILED_VENDOR_DOESNT_HAVE_ITEM\"}}";
  std::vector<Item> all = Items();
  std::string items;
  std::vector<int> picked;
  for (int slot = 0; slot < 3; ++slot) {
    if (!items.empty()) items += ",";
    unsigned r = Rand() % 100;
    if (all.empty() || r < 15) {  // a Scrap pile
      int value = 100 + (int)(Rand() % 5) * 50;
      g_state.scrap += value;
      char b[128];
      sprintf_s(b, "{\"table_name\":\"currency\",\"value\":%d,\"rarity\":1}", value);
      items += b;
      continue;
    }
    int rarity = r < 75 ? 1 : r < 95 ? 2 : 3;
    std::vector<const Item *> pool, fresh;
    for (const Item &it : all)
      if (it.rarity == rarity && std::find(picked.begin(), picked.end(), it.id) == picked.end()) {
        pool.push_back(&it);
        if (!Owned(it.id)) fresh.push_back(&it);
      }
    if (pool.empty()) { --slot; if (!items.empty() && items.back() == ',') items.pop_back(); continue; }
    // mostly new items; a duplicate now and then (always once everything of that rarity is owned)
    // ONRUSH_GS_DUP=1 (testing): every item slot is a duplicate when the player owns one of that rarity
    static const bool forceDup = [] { char v[8] = {}; return GetEnvironmentVariableA("ONRUSH_GS_DUP", v, 8) && v[0] == '1'; }();
    std::vector<const Item *> owned;
    if (forceDup)
      for (const Item *p : pool) if (Owned(p->id)) owned.push_back(p);
    const bool dup = fresh.empty() || Rand() % 100 < 20;
    const Item *it = !owned.empty() ? owned[Rand() % owned.size()]
                   : dup ? pool[Rand() % pool.size()] : fresh[Rand() % fresh.size()];
    const bool isNew = !Owned(it->id);
    GrantOwned(it->id);
    const int dupValue = isNew ? 0 : DuplicateScrap(it->rarity);
    g_state.scrap += dupValue;
    picked.push_back(it->id);
    char b[160];
    sprintf_s(b, "{\"id\":%d,\"new_item\":%s,\"duplicate_value\":%d}", it->id, isNew ? "true" : "false", dupValue);
    items += b;
    Log("economy: crate item %d (type %d, rarity %d) %s", it->id, it->type, it->rarity, isNew ? "new" : "duplicate");
  }
  --g_state.crates;
  ++g_state.opened;
  SaveState();
  char tail[160];
  sprintf_s(tail, "],\"total_num_lootboxes\":%lld,\"total_currency\":%lld}}", g_state.crates, g_state.scrap);
  Log("economy: crate opened -> Scrap %lld, crates left %lld", g_state.scrap, g_state.crates);
  return "{\"loot\":{\"items\":[" + items + tail;
}

// GET_LOOT_VENDOR_STOCK -> scriptData.vendor (exe+0x2E76D0): a weekly sale of 3 { id, cost } (the parser
// keeps up to 16, but the vendor screen exe+0x37CED0 has 3 slots and reads past them with more).
// The theme changes every week (Monday 00:00 UTC); its items are picked from the week number, so the
// stock stays the same all week.
struct Vendor { long long week, secondsLeft; const char *theme; std::vector<Item> items; };
static Vendor WeeklyVendor() {
  static const struct { const char *loc; int type1, type2; } kThemes[] = {
      {"ID_VENDOR_SHELL_SALE", 0, 0}, {"ID_VENDOR_OUTFIT_SALE", 1, 1},
      {"ID_VENDOR_ANIMATION_SALE", 2, 4}, {"ID_VENDOR_TOMBSTONE_SALE", 5, 5}};
  Vendor v{};
  FILETIME ft;
  GetSystemTimeAsFileTime(&ft);
  long long unixs = (long long)((((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 10000000ULL) - 11644473600LL;
  const long long kWeek = 7 * 86400, kMonday = 4 * 86400;  // 1970-01-01 was a Thursday
  v.week = (unixs - kMonday) / kWeek;
  v.secondsLeft = kWeek - (unixs - kMonday) % kWeek;
  const auto &t = kThemes[v.week % 4];
  v.theme = t.loc;
  std::vector<Item> pool;
  for (const Item &it : Items())
    if (it.type == t.type1 || it.type == t.type2) pool.push_back(it);
  unsigned s = (unsigned)v.week * 2654435761u + 12345;
  for (int i = 0; i < 3 && !pool.empty(); ++i) {  // the vendor screen (exe+0x37CED0) has 3 slots
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    size_t k = s % pool.size();
    v.items.push_back(pool[k]);
    pool.erase(pool.begin() + k);
  }
  return v;
}
static std::string VendorStock() {
  Vendor v = WeeklyVendor();
  std::string items;
  for (const Item &it : v.items) {
    char b[64];
    sprintf_s(b, "%s{\"id\":%d,\"cost\":%d}", items.empty() ? "" : ",", it.id, Price(it.rarity));
    items += b;
  }
  char head[256];
  sprintf_s(head, "{\"vendor\":{\"weekly_id\":%lld,\"name_loc_id\":\"ID_SPECIAL_OFFERS\",\"theme_loc_id\":\"%s\","
            "\"seconds_left\":%lld,\"seconds_reset_interval\":%lld,\"items\":[", v.week, v.theme, v.secondsLeft, 7LL * 86400);
  return head + items + "]}}";
}

// BUY_LOOT_ITEM (attributes ITEM_ID, PRICE, LOCATION, IS_TRIAL) -> scriptData.bought { id, total_currency,
// total_premium_currency } (exe+0x3EBF40; the game marks the item owned) or loot_error { loc_id }.
static std::string BuyItem(const std::string &m) {
  long long id = -1, price = -1;
  JInt(m, "ITEM_ID", &id);
  JInt(m, "PRICE", &price);
  const char *err = nullptr;
  Vendor v = WeeklyVendor();
  const Item *it = nullptr;
  for (const Item &x : v.items) if (x.id == id) it = &x;
  if (!it) err = "ID_FAILED_VENDOR_DOESNT_HAVE_ITEM";
  else if (price != Price(it->rarity)) err = "ID_FAILED_TO_BUY_INVALID_PRICE";
  else if (Owned((int)id)) err = "ID_FAILED_ALREADY_OWN_ITEM";
  else if (g_state.scrap < price) err = "ID_FAILED_NOT_ENOUGH_FUNDS";
  if (err) {
    Log("economy: buy %lld for %lld refused (%s)", id, price, err);
    return std::string("{\"loot_error\":{\"loc_id\":\"") + err + "\"}}";
  }
  g_state.scrap -= price;
  GrantOwned((int)id);
  SaveState();
  Log("economy: bought %lld for %lld -> Scrap %lld", id, price, g_state.scrap);
  char b[160];
  sprintf_s(b, "{\"bought\":{\"id\":%lld,\"total_currency\":%lld,\"total_premium_currency\":0}}", id, g_state.scrap);
  return b;
}

// END_EVENT (attributes BADGES_AWARDED { NAME: { tier } }, EVENT_STATS) -> scriptData.data (exe+0x3CC110):
//   level { current_total_level, current_level_in_tier, current_tier, xp_to_next, tier_xp_target, levels_gained,
//   xp_gained } (exe+0x3ED680 writes the profile at [[exe+0x1829E60]] +0xA4..+0xB4), total_num_lootboxes,
//   total_currency. XP = the badges' tier XP from the game's own badge table (code:metagame/badges.json as
//   loaded: exe+0x17F1390, 0x48 records of 0xFC bytes, char name[32] at +0, int xp[3] at +0xF0). Levels follow
//   the game's level ladder (code:metagame/levelLadder.json: exe+0x16EC5BC count, exe+0x16EC5C0 { tier, max, xp,
//   colour } x count). Every level gained gives a crate.
static int BadgeXp(const std::string &name, int tier) {
  if (tier < 0 || tier > 2) return 0;
  const uint8_t *t = g_exe + 0x17F1390;
  for (int i = 0; i < 0x48; ++i, t += 0xFC)
    if (strncmp((const char *)t, name.c_str(), 32) == 0) return ((const int *)(t + 0xF0))[tier];
  return 0;
}
struct Rung { int tier, max, xp, colour; };
static const Rung *Ladder(int *n) {
  *n = *(const int *)(g_exe + 0x16EC5BC);
  return (const Rung *)(g_exe + 0x16EC5C0);
}
static int LevelXp(long long tier) {  // XP needed for one level of this tier
  int n;
  const Rung *r = Ladder(&n);
  for (int i = 0; i < n; ++i) if (r[i].tier == tier) return r[i].xp;
  return n ? r[n - 1].xp : 0;
}
static int TierLevels(long long tier) {
  int n;
  const Rung *r = Ladder(&n);
  for (int i = 0; i < n; ++i) if (r[i].tier == tier) return r[i].max;
  return 0;  // past the top of the ladder
}
static void TakeLevelFromProfile() {
  if (g_state.hasLevel) return;
  uint8_t *mgr = *(uint8_t **)(g_exe + 0x1829E60);
  const uint8_t *p = mgr ? *(const uint8_t *const *)mgr : nullptr;
  if (!p) return;
  g_state.level = *(const int *)(p + 0xA4);
  g_state.levelInTier = *(const int *)(p + 0xA8);
  g_state.tier = *(const int *)(p + 0xAC);
  const int toNext = *(const int *)(p + 0xB0), target = *(const int *)(p + 0xB4);
  g_state.xpInLevel = target > toNext && toNext >= 0 ? target - toNext : 0;
  g_state.hasLevel = 1;
  Log("economy: level from the profile: total %lld, tier %lld, in tier %lld, xp to next %d of %d", g_state.level,
      g_state.tier, g_state.levelInTier, toNext, target);
}
// ---------------------------------------------------------------------------- daily challenge
// The daily challenges are the crashtags of category "daily" in code:metagame/crashTags.json, read from the
// game's own table (loader exe+0x2DDBD0): entries of 0x608 bytes at exe+0x16EDE48 indexed by _id, count at
// exe+0x16EDE44; entry +0x84 category (index into the name table at exe+0x1421030, "daily"), +0x600 daily_index,
// +0x5E8 tier count, tiers at +0x88 (0x2B0 each: objectives at +0, 0x114 each, count +0x2A8, reward_val +0x2AC).
// Objective: +0 target, +8 major_unlock (index into the name table at exe+0x1421900: "badges", "stat", "wins",
// "participate"...), +0xC minor_unlock char[64], +0x50 unlock_tier.
// The game takes the day's challenge from crashtags.daily_reward { id, current_tier, complete, objectives[progress],
// current_daily_index, reset_interval_seconds, time_until_next_seconds } (exe+0x3DB100, in the sign-in reply and in
// END_EVENT data) and shows the reward from data.crashtags.daily_awarded { complete, reward } (exe+0x3CC604).
// A new challenge every local day; progress and "done" live in the state file.
struct DailyObj { int target, major, unlockTier; char minor[64]; };
struct DailyDef { int id, index, reward, nobj; DailyObj obj[4]; };
static const char *MajorName(int m) {
  if (m < 0 || m >= 8) return "";
  const char *s = ((const char *const *)(g_exe + 0x1421900))[m];
  return s ? s : "";
}
static std::vector<DailyDef> Dailies() {  // sorted by daily_index
  std::vector<DailyDef> v;
  const uint8_t *t = g_exe + 0x16EDE48;
  const int n = *(const int *)(g_exe + 0x16EDE44);  // entries loaded
  const char *const *categories = (const char *const *)(g_exe + 0x1421030);  // 12 names
  for (int id = 0; id < n && id < 1024; ++id) {
    const uint8_t *e = t + (size_t)id * 0x608;
    const int cat = *(const int *)(e + 0x84);
    if (cat < 0 || cat >= 12 || !categories[cat] || strcmp(categories[cat], "daily") || *(const int *)(e + 0x5E8) < 1)
      continue;
    const uint8_t *tier = e + 0x88;
    DailyDef d = {};
    d.id = id;
    d.index = *(const int *)(e + 0x600);
    d.reward = *(const int *)(tier + 0x2AC);
    d.nobj = (std::min)((std::max)(*(const int *)(tier + 0x2A8), 0), 4);
    for (int i = 0; i < d.nobj; ++i) {
      const uint8_t *o = tier + (size_t)i * 0x114;
      d.obj[i].target = *(const int *)o;
      d.obj[i].major = *(const int *)(o + 8);
      memcpy(d.obj[i].minor, o + 0xC, 64);
      d.obj[i].minor[63] = 0;
      d.obj[i].unlockTier = *(const int *)(o + 0x50);
    }
    v.push_back(d);
  }
  std::sort(v.begin(), v.end(), [](const DailyDef &a, const DailyDef &b) { return a.index < b.index; });
  return v;
}
static long long LocalDay(long long *secondsLeft) {  // days since 1970-01-01 of the local date
  SYSTEMTIME t;
  GetLocalTime(&t);
  *secondsLeft = 86400 - (t.wHour * 3600 + t.wMinute * 60 + t.wSecond);
  const long long y = t.wMonth <= 2 ? t.wYear - 1 : t.wYear, era = y / 400, yoe = y - era * 400;
  const long long doy = (153 * (t.wMonth + (t.wMonth > 2 ? -3 : 9)) + 2) / 5 + t.wDay - 1;
  return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}
static bool TodaysDaily(DailyDef *out, long long *secondsLeft) {
  const std::vector<DailyDef> v = Dailies();
  const long long day = LocalDay(secondsLeft);
  if (v.empty()) {
    Log("economy: no daily challenges in the game's table (%d crashtags)", *(const int *)(g_exe + 0x16EDE44));
    return false;
  }
  if (g_state.dailyDay != day) {
    g_state.dailyDay = day;
    g_state.dailyDone = 0;
    for (long long &p : g_state.dailyProgress) p = 0;
    SaveState();
  }
  // ONRUSH_GS_DAILY=<daily_index> (testing): that challenge instead of the day's
  char forced[8] = {};
  const int pick = GetEnvironmentVariableA("ONRUSH_GS_DAILY", forced, 8) ? atoi(forced) : -1;
  *out = v[(size_t)(pick >= 0 ? pick % (int)v.size() : day % (long long)v.size())];
  return true;
}
static std::string DailyJson(const DailyDef &d, long long secondsLeft) {
  std::string o;
  char b[96];
  sprintf_s(b, "{\"id\":%d,\"current_tier\":%d,\"complete\":%s,\"objectives\":[", d.id, g_state.dailyDone ? 1 : 0,
            g_state.dailyDone ? "true" : "false");
  o = b;
  for (int i = 0; i < d.nobj; ++i) {
    sprintf_s(b, "%s%lld", i ? "," : "", (std::min<long long>)(g_state.dailyProgress[i], d.obj[i].target));
    o += b;
  }
  sprintf_s(b, "],\"current_daily_index\":%d,\"reset_interval_seconds\":86400,\"time_until_next_seconds\":%lld}", d.index,
            secondsLeft);
  return o + b;
}
// sign-in reply, inside "crashtags": "daily_reward":{...}
static std::string DailySignIn() {
  DailyDef d;
  long long left;
  if (!TodaysDaily(&d, &left)) return std::string();
  Log("economy: daily challenge %d (index %d): %s %s x%d, %s, reward %d", d.id, d.index, MajorName(d.obj[0].major),
      d.obj[0].minor, d.obj[0].target, g_state.dailyDone ? "done" : "open", d.reward);
  return "\"daily_reward\":" + DailyJson(d, left);
}
static bool JBool(const std::string &j, const char *key) {  // "key": true / non-zero number
  std::string k = std::string("\"") + key + "\"";
  size_t p = j.find(k);
  if (p == std::string::npos) return false;
  size_t q = p + k.size();
  while (q < j.size() && (isspace((unsigned char)j[q]) || j[q] == ':')) ++q;
  return j.compare(q, 4, "true") == 0 || (q < j.size() && j[q] >= '1' && j[q] <= '9');
}
// EVENT_STATS sends the callouts as two parallel arrays: "calloutStrings":["distancecovered",...] and
// "callouts":[0,...]; the challenges name them "callout_<name>"
static std::vector<std::string> JArray(const std::string &j, const char *key) {  // raw items of "key":[...]
  std::vector<std::string> v;
  const std::string k = std::string("\"") + key + "\"";
  size_t p = j.find(k);
  if (p == std::string::npos || (p = j.find('[', p)) == std::string::npos) return v;
  const size_t end = j.find(']', p);
  if (end == std::string::npos) return v;
  std::string item;
  for (size_t q = p + 1; q <= end; ++q) {
    const char c = j[q];
    if (c == ',' || c == ']') {
      if (!item.empty()) v.push_back(item);
      item.clear();
    } else if (!isspace((unsigned char)c) && c != '"') {
      item.push_back(c);
    }
  }
  return v;
}
static bool Callout(const std::string &stats, const char *minor, long long *out) {
  if (strncmp(minor, "callout_", 8)) return false;
  const std::vector<std::string> names = JArray(stats, "calloutStrings"), counts = JArray(stats, "callouts");
  for (size_t i = 0; i < names.size() && i < counts.size(); ++i)
    if (names[i] == minor + 8) { *out = _strtoi64(counts[i].c_str(), nullptr, 10); return true; }
  return false;
}
static bool ModeMatches(const char *minor, const std::string &mode) {  // mode_any, mode_any_sessionmember, mode_<Mode>
  if (!strcmp(minor, "mode_any") || !strcmp(minor, "mode_any_sessionmember")) return true;  // no parties offline
  return !strncmp(minor, "mode_", 5) && !mode.empty() && !_stricmp(minor + 5, mode.c_str());
}
// END_EVENT: advance today's challenge; returns the daily part of "crashtags" and pays the reward once
static std::string DailyAfterRace(const std::string &stats, const std::vector<std::pair<std::string, long long>> &badges) {
  DailyDef d;
  long long left;
  if (!TodaysDaily(&d, &left)) return std::string();
  std::string mode = JStr(stats, "mode_type");
  long long modeNum;
  if (mode.empty() && JInt(stats, "mode_type", &modeNum)) mode = std::to_string(modeNum);
  const bool win = JBool(stats, "win");
  bool awarded = false;
  if (!g_state.dailyDone) {
    bool all = d.nobj > 0;
    for (int i = 0; i < d.nobj; ++i) {
      const DailyObj &o = d.obj[i];
      const std::string major = MajorName(o.major);
      long long add = 0;
      if (major == "badges") {
        for (const auto &b : badges) if (b.first == o.minor && b.second >= o.unlockTier) ++add;
      } else if (major == "stat") {
        if (!JInt(stats, o.minor, &add) && !Callout(stats, o.minor, &add)) add = 0;
        if (add < 0) add = 0;
      } else if (major == "wins") {
        add = win && ModeMatches(o.minor, mode) ? 1 : 0;
      } else if (major == "participate") {
        add = ModeMatches(o.minor, mode) ? 1 : 0;
      } else {
        Log("economy: daily objective type '%s' not handled", major.c_str());
      }
      g_state.dailyProgress[i] = (std::min<long long>)(g_state.dailyProgress[i] + add, o.target);
      Log("economy: daily %s %s +%lld -> %lld of %d (mode '%s', win %d)", major.c_str(), o.minor, add,
          g_state.dailyProgress[i], o.target, mode.c_str(), win);
      if (g_state.dailyProgress[i] < o.target) all = false;
    }
    if (all) {
      g_state.dailyDone = 1;
      g_state.scrap += d.reward;
      awarded = true;
      Log("economy: daily challenge %d complete -> +%d Scrap (%lld)", d.id, d.reward, g_state.scrap);
    }
    SaveState();
  }
  std::string o = "\"daily_reward\":" + DailyJson(d, left);
  if (awarded) {
    char b[80];
    sprintf_s(b, ",\"daily_awarded\":{\"complete\":true,\"reward\":%d}", d.reward);
    o += b;
  }
  return o;
}

// ---------------------------------------------------------------------------- challenges
// Every other category of crashtags (level, medals, wins, vehicles, characters, modes, social, career, uber): the
// backend decided when they were done. The client shows a tag's tiers as unlocked from
// crashtags.crashtag_progress [{id, current_tier, complete, objectives[progress]}] (exe+0x3DAD60: the tiers below
// current_tier are unlocked) and announces the new ones from crashtags_unlocked [{id, reward_val, tier}]
// (exe+0x3DB100). Here they are counted from what END_EVENT sends; level and "number of tags" count what is already
// there, medals and wins only races run since. Ranked and seasonal ones need the old servers and are left alone.
struct CtObj { int target, major, unlockTier; char minor[64]; };
struct CtTier { int reward, nobj; CtObj obj[4]; };
struct CtDef { int id, category, ntiers; CtTier tier[2]; };
static const char *CategoryName(int c) {
  if (c < 0 || c >= 12) return "";
  const char *s = ((const char *const *)(g_exe + 0x1421030))[c];
  return s ? s : "";
}
// Profile option "Desafios reduzidos (experimental)" (ONRUSH_SHORT_CHALLENGES=1): the targets of the game's own table
// are cut to a tenth in memory, so the Challenges screen and the counting here agree, and the Ranked challenges count
// ordinary races, one division at a time.
static bool ShortChallenges() {
  char v[4];
  return GetEnvironmentVariableA("ONRUSH_SHORT_CHALLENGES", v, sizeof(v)) && v[0] == '1';
}
static void ShortenTargets() {
  static bool done = false;
  const int n = *(const int *)(g_exe + 0x16EDE44);
  if (done || !ShortChallenges() || n <= 0) return;
  done = true;
  uint8_t *t = g_exe + 0x16EDE48;
  for (int id = 0; id < n && id < 512; ++id) {
    uint8_t *e = t + (size_t)id * 0x608;
    const std::string cat = CategoryName(*(const int *)(e + 0x84));
    if (cat.empty() || cat == "starter" || cat == "season" || cat == "daily") continue;
    const int ntiers = (std::min)(*(const int *)(e + 0x5E8), 2);
    std::map<std::string, std::pair<int, int>> prev;   // objective -> the lower tier's target, before and after
    for (int k = 0; k < ntiers; ++k) {
      uint8_t *tier = e + 0x88 + (size_t)k * 0x2B0;
      const int nobj = (std::min)((std::max)(*(const int *)(tier + 0x2A8), 0), 4);
      for (int i = 0; i < nobj; ++i) {
        uint8_t *o = tier + (size_t)i * 0x114;
        const int target = *(const int *)o;
        // "complete N challenges" keeps N: those challenges are already ten times easier
        if (target <= 1 || !strcmp(MajorName(*(const int *)(o + 8)), "crashtags")) continue;
        std::string key = std::to_string(*(const int *)(o + 8)) + "|" + std::string((const char *)o + 0xC, strnlen((const char *)o + 0xC, 63));
        int less = (target + 9) / 10;
        const auto p = prev.find(key);
        if (p != prev.end() && target > p->second.first && less <= p->second.second) less = p->second.second + 1;
        prev[key] = { target, less };
        *(int *)o = less;
      }
    }
  }
  Log("economy: challenge targets cut to a tenth (experimental)");
}
static std::vector<CtDef> Crashtags() {
  ShortenTargets();
  const bool ranked = ShortChallenges();
  std::vector<CtDef> v;
  const uint8_t *t = g_exe + 0x16EDE48;
  const int n = *(const int *)(g_exe + 0x16EDE44);
  for (int id = 0; id < n && id < 512; ++id) {
    const uint8_t *e = t + (size_t)id * 0x608;
    CtDef d = {};
    d.id = id;
    d.category = *(const int *)(e + 0x84);
    d.ntiers = (std::min)(*(const int *)(e + 0x5E8), 2);
    const std::string cat = CategoryName(d.category);
    if (cat.empty() || cat == "starter" || (!ranked && cat == "ranked") || cat == "season" || cat == "daily" || d.ntiers < 1) continue;
    bool supported = true;
    for (int k = 0; k < d.ntiers; ++k) {
      const uint8_t *tier = e + 0x88 + (size_t)k * 0x2B0;
      CtTier &out = d.tier[k];
      out.reward = *(const int *)(tier + 0x2AC);
      out.nobj = (std::min)((std::max)(*(const int *)(tier + 0x2A8), 0), 4);
      if (!out.nobj) supported = false;
      for (int i = 0; i < out.nobj; ++i) {
        const uint8_t *o = tier + (size_t)i * 0x114;
        CtObj &ob = out.obj[i];
        ob.target = *(const int *)o;
        ob.major = *(const int *)(o + 8);
        memcpy(ob.minor, o + 0xC, 64);
        ob.minor[63] = 0;
        ob.unlockTier = *(const int *)(o + 0x50);
        if (!*MajorName(ob.major) || (!ranked && !strncmp(ob.minor, "ranked", 6)) || !strncmp(ob.minor, "season", 6)) supported = false;
      }
    }
    if (supported) v.push_back(d);
  }
  return v;
}
static std::string CtKey(const CtObj &o) {
  std::string k = std::string(MajorName(o.major)) + "|" + o.minor;
  if (!strcmp(MajorName(o.major), "badges")) k += "|" + std::to_string((std::max)(o.unlockTier, 0));
  return k;
}
static long long CtProgress(const std::vector<CtDef> &defs, const CtObj &o) {
  const std::string major = MajorName(o.major);
  if (major == "playerlevel") return g_state.level;
  if (major == "crashtags") {   // "tier_0"/"tier_1": tags with that tier done; a category name: tags of it
    long long n = 0;
    for (const CtDef &d : defs) {
      const int done = g_state.ctDone[d.id];
      if (!strncmp(o.minor, "tier_", 5)) n += done > atoi(o.minor + 5);
      else n += done > 0 && !strcmp(CategoryName(d.category), o.minor);
    }
    return n;
  }
  const auto it = g_state.ct.find(CtKey(o));
  return it == g_state.ct.end() ? 0 : it->second;
}
static bool RaceMatches(const std::string &minor, const std::string &mode, const std::string &character,
                        const std::string &archetype) {
  if (minor == "mode_any" || minor == "mode_any_sessionmember" || !minor.compare(0, 14, "rankedmode_any")) return true;
  if (!minor.compare(0, 5, "mode_")) return !_stricmp(minor.c_str() + 5, mode.c_str());
  if (!minor.compare(0, 10, "character_")) return !_stricmp(minor.c_str() + 10, character.c_str());
  if (!minor.compare(0, 10, "archetype_")) return !_stricmp(minor.c_str() + 10, archetype.c_str());
  return false;
}
// A race statistic by the challenge's name for it; "takedowns_truck_Switch" is takedowns_truck of a Switch race, and
// the same with a character's name.
static long long RaceStat(const std::string &stats, const std::string &name, const std::string &mode,
                          const std::string &character) {
  long long v = 0;
  if (JInt(stats, name.c_str(), &v) || Callout(stats, name.c_str(), &v)) return v;
  const size_t u = name.rfind('_');
  if (u == std::string::npos) return 0;
  const std::string who = name.substr(u + 1), base = name.substr(0, u);
  if (_stricmp(who.c_str(), mode.c_str()) && _stricmp(who.c_str(), character.c_str())) return 0;
  return JInt(stats, base.c_str(), &v) || Callout(stats, base.c_str(), &v) ? v : 0;
}
// The Superstar progress the game sends with every race: totals, not this race's part.
static long long CareerValue(const std::string &stats, const std::string &name) {
  long long v = 0;
  if (name == "challenges") return JInt(stats, "objectivesCompleted", &v) ? v : 0;
  if (name == "win_finale" || name == "participate_finale") return JBool(stats, "hasWonFinale");
  if (name == "participate_tournament_all") return JBool(stats, "hasPlayedAllTournaments");
  if (name == "win_tournament_all") return JBool(stats, "hasWonAllTournaments");
  const bool rep = !name.compare(0, 12, "allrep_tier_"), played = !name.compare(0, 17, "participate_tier_");
  if (!rep && !played) return 0;
  const int want = atoi(name.c_str() + (rep ? 12 : 17));
  size_t p = stats.find("\"tierData\"");
  if (p == std::string::npos) return 0;
  const size_t end = stats.find(']', p);
  for (int i = 0; (p = stats.find('{', p + 1)) != std::string::npos && p < end; ++i) {
    if (i != want) continue;
    const std::string item = stats.substr(p, stats.find('}', p) - p);
    if (played) return JBool(item, "hasPlayed");
    return JInt(item, "earnedRep", &v) ? v : 0;
  }
  return 0;
}
static void CountRace(const std::string &stats, const std::vector<std::pair<std::string, long long>> &badges) {
  const std::string mode = JStr(stats, "mode_type"), character = JStr(stats, "selected_character"),
                    archetype = JStr(stats, "archetype_used");
  const bool win = JBool(stats, "win");
  const std::vector<CtDef> defs = Crashtags();
  // the division being played for: the lowest "ranked_<tier>_<rank>" tag not done yet
  std::string rung;
  int best = 1 << 30;
  for (const CtDef &d : defs) {
    int t = 0, r = 0;
    if (sscanf_s(d.tier[0].obj[0].minor, "ranked_%d_%d", &t, &r) == 2 && g_state.ctDone[d.id] < d.ntiers && t * 100 + r < best) {
      best = t * 100 + r;
      rung = d.tier[0].obj[0].minor;
    }
  }
  std::map<std::string, CtObj> keys;   // each counter once, however many tags use it
  for (const CtDef &d : defs)
    for (int k = 0; k < d.ntiers; ++k)
      for (int i = 0; i < d.tier[k].nobj; ++i) keys.emplace(CtKey(d.tier[k].obj[i]), d.tier[k].obj[i]);
  for (const auto &kv : keys) {
    const CtObj &o = kv.second;
    const std::string major = MajorName(o.major);
    long long add = 0;
    if (major == "badges") {
      for (const auto &b : badges) if (b.first == o.minor && b.second >= o.unlockTier) ++add;
    } else if (major == "stat" || major == "persistentstat") {
      add = RaceStat(stats, o.minor, mode, character);
    } else if (major == "wins" || major == "participate") {
      add = (major == "participate" || win) && (rung == o.minor || RaceMatches(o.minor, mode, character, archetype)) ? 1 : 0;
    } else if (major == "career") {
      const long long v = CareerValue(stats, o.minor);
      if (v > g_state.ct[kv.first]) g_state.ct[kv.first] = v;
    }
    if (add > 0) g_state.ct[kv.first] += add;
  }
  SaveState();
}
// The inside of "crashtags": pays what is met now, then every tag's state. `daily` is the daily part.
static std::string CrashtagsJson(const std::string &daily) {
  const std::vector<CtDef> defs = Crashtags();
  std::string unlocked;
  int count = 0;
  for (bool again = true; again;) {   // again: "number of tags" tags count the ones just done
    again = false;
    for (const CtDef &d : defs) {
      int &done = g_state.ctDone[d.id];
      while (done < d.ntiers) {
        const CtTier &t = d.tier[done];
        bool met = true;
        for (int i = 0; i < t.nobj; ++i) met = met && CtProgress(defs, t.obj[i]) >= t.obj[i].target;
        if (!met) break;
        char b[96];
        sprintf_s(b, "%s{\"id\":%d,\"reward_val\":%d,\"tier\":%d}", unlocked.empty() ? "" : ",", d.id, t.reward, done);
        unlocked += b;
        g_state.scrap += t.reward;
        Log("economy: challenge %d (%s) tier %d done -> +%d Scrap", d.id, CategoryName(d.category), done + 1, t.reward);
        ++done;
        ++count;
        again = true;
      }
    }
  }
  if (count) SaveState();
  std::string o = "\"crashtag_progress\":[";
  bool first = true;
  for (const CtDef &d : defs) {
    const int done = g_state.ctDone[d.id];
    const CtTier &t = d.tier[(std::min)(done, d.ntiers - 1)];
    char b[96];
    sprintf_s(b, "%s{\"id\":%d,\"current_tier\":%d,\"complete\":%s,\"objectives\":[", first ? "" : ",", d.id, done,
              done >= d.ntiers ? "true" : "false");
    o += b;
    for (int i = 0; i < t.nobj; ++i) {
      sprintf_s(b, "%s%lld", i ? "," : "", (std::min<long long>)(CtProgress(defs, t.obj[i]), t.obj[i].target));
      o += b;
    }
    o += "]}";
    first = false;
  }
  o += "]";
  if (!unlocked.empty()) o += ",\"crashtags_unlocked\":[" + unlocked + "]";
  if (!daily.empty()) o += "," + daily;
  Log("economy: %d challenges tracked, %d tier(s) unlocked now", (int)defs.size(), count);
  return o;
}

static std::string EndEvent(const std::string &m) {
  TakeLevelFromProfile();
  long long xp = 0;
  std::vector<std::pair<std::string, long long>> badges;
  size_t b = m.find("\"BADGES_AWARDED\""), e = m.find("\"EVENT_STATS\"");
  if (b != std::string::npos) {
    std::string block = m.substr(b, e == std::string::npos || e < b ? std::string::npos : e - b);
    for (size_t q = block.find('"', 16); q != std::string::npos; ) {
      size_t q2 = block.find('"', q + 1);
      if (q2 == std::string::npos) break;
      std::string name = block.substr(q + 1, q2 - q - 1);
      long long tier = -1;
      if (name != "tier") {
        JInt(block.substr(q2), "tier", &tier);
        int add = BadgeXp(name, (int)tier);
        if (add) Log("economy: badge %s tier %lld -> %d XP", name.c_str(), tier, add);
        xp += add;
        badges.emplace_back(name, tier);
      }
      q = block.find('"', q2 + 1);
    }
  }
  long long gained = 0;
  g_state.xpInLevel += xp;
  for (int guard = 0; guard < 1000; ++guard) {
    const int need = LevelXp(g_state.tier), levels = TierLevels(g_state.tier);
    if (!need || !levels || g_state.xpInLevel < need) break;
    g_state.xpInLevel -= need;
    ++g_state.level;
    ++gained;
    if (++g_state.levelInTier > levels) { g_state.levelInTier = 1; ++g_state.tier; }  // 1-based, as in the profile
  }
  g_state.crates += gained;
  SaveState();
  const std::string stats = e == std::string::npos ? std::string() : m.substr(e);
  const std::string daily = DailyAfterRace(stats, badges);
  CountRace(stats, badges);
  const std::string tags = ",\"crashtags\":{" + CrashtagsJson(daily) + "}";
  const int need = LevelXp(g_state.tier);
  Log("economy: race -> %lld XP, %lld levels (level %lld, tier %lld/%lld, %lld of %d XP), crates %lld", xp, gained,
      g_state.level, g_state.tier, g_state.levelInTier, g_state.xpInLevel, need, g_state.crates);
  char out[512];
  sprintf_s(out, "\"level\":{\"current_total_level\":%lld,\"current_level_in_tier\":%lld,\"current_tier\":%lld,"
            "\"xp_to_next\":%lld,\"tier_xp_target\":%d,\"levels_gained\":%lld,\"xp_gained\":%lld},"
            "\"total_num_lootboxes\":%lld,\"total_currency\":%lld",
            g_state.level, g_state.levelInTier, g_state.tier, need - g_state.xpInLevel, need, gained, xp, g_state.crates,
            g_state.scrap);
  return std::string("{\"data\":{") + out + tags + "}}";
}

static void ServerOnOpen(Socket *s) {
  char nonce[64];
  sprintf_s(nonce, "local-%d-%llu", s->m_id, (unsigned long long)GetTickCount64());
  s->Push(std::string("{\"@class\":\".AuthenticatedConnectResponse\",\"nonce\":\"") + nonce + "\"}");
}

static void ServerOnMessage(Socket *s, const std::string &m) {
  const std::string cls = JStr(m, "@class");
  const std::string rid = JStr(m, "requestId");
  if (cls == ".AuthenticatedConnectRequest") {
    char sid[64];
    sprintf_s(sid, "local-session-%d", s->m_id);
    s->Push(std::string("{\"@class\":\".AuthenticatedConnectResponse\",\"sessionId\":\"") + sid + "\"}");
    return;
  }
  if (cls.empty() || rid.empty()) { Log("[#%d] (no reply: class '%s')", s->m_id, cls.c_str()); return; }

  const bool auth = cls == ".XboxOneConnectRequest" || cls == ".AuthenticationRequest" ||
                    cls == ".DeviceAuthenticationRequest";
  std::string resp = cls;
  size_t r = resp.rfind("Request");
  if (r != std::string::npos) resp.replace(r, 7, "Response");
  if (auth) resp = ".AuthenticationResponse";  // every GameSparks sign-in request answers with this class
  std::string out = "{\"@class\":\"" + JEsc(resp) + "\",\"requestId\":\"" + JEsc(rid) + "\"";
  const std::string name = JEsc(PlayerName());
  if (cls == ".XboxOneConnectRequest" || cls == ".AuthenticationRequest" || cls == ".DeviceAuthenticationRequest" ||
      cls == ".RegistrationRequest") {
    out += ",\"authToken\":\"local-token\",\"displayName\":\"" + name + "\",\"newPlayer\":false,\"userId\":\"" + kUserId + "\"";
    // the balance and crates (exe+0x3CBA10 -> 0x3D79B0 -> 0x3D8BB0)
    LoadState();
    // before the balance is written below: a challenge met by now pays here
    const std::string tags = ",\"crashtags\":{" + CrashtagsJson(DailySignIn()) + "}";
    char sd[128];
    sprintf_s(sd, ",\"scriptData\":{\"total_currency\":%lld,\"total_num_lootboxes\":%lld", g_state.scrap, g_state.crates);
    if (MergeOwnedFromSave()) SaveState();
    const std::string owned = OwnedJson();
    out += sd + tags + ",\"owneditems\":" + owned + "}";
    Log("economy: sign-in sends %d owned items", owned.size() > 2 ? (int)std::count(owned.begin(), owned.end(), ',') + 1 : 0);
    g_signedIn = true;
  } else if (cls == ".AccountDetailsRequest") {
    out += ",\"displayName\":\"" + name + "\",\"userId\":\"" + kUserId +
           "\",\"currencies\":{},\"virtualGoods\":{},\"achievements\":[],\"externalIds\":{},\"location\":{}";
  } else if (cls == ".LogEventRequest") {
    LoadState();
    const std::string ev = JStr(m, "eventKey");
    std::string sd = "{}";
    if (ev == "OPEN_LOOT_BOX") sd = OpenCrate();
    else if (ev == "GET_LOOT_VENDOR_STOCK") sd = VendorStock();
    else if (ev == "BUY_LOOT_ITEM") sd = BuyItem(m);
    else if (ev == "END_EVENT") sd = EndEvent(m);
    out += ",\"scriptData\":" + sd;
  }
  out += "}";
  s->Push(out);
}

// ---------------------------------------------------------------------------- hook
typedef void *(__fastcall *PFN_FromUrl)(const std::string &url, bool useMask, const std::string &origin);
static PFN_FromUrl g_trueFromUrl = nullptr;
static volatile LONG g_nextId = 0;

static void *__fastcall HookFromUrl(const std::string &url, bool useMask, const std::string &origin) {
  int id = InterlockedIncrement(&g_nextId);
  Log("[#%d] connect %s", id, url.c_str());
  Socket *s = new Socket(id, url);
  ServerOnOpen(s);
  return s;
}

// ---------------------------------------------------------------------------- Xbox Store (unavailable)
// Once online, loUserDurango (exe+0xCB510) asks Windows.Xbox.ApplicationModel.Store.Product
// (IProductStatics {76EFB705-BDD4-4F6A-8D89-A9511D40AFE7}, slot 11) for store products and waits on the
// returned async operation; the universal mock returned nothing (null deref at exe+0xC8DE7). The store
// answers like an unreachable service: the operation completes with a network error.
class FailedOp : public IInspectable {
  LONG m_ref = 1;
  void *m_handler = nullptr;
public:
  MockAsyncInfoImpl m_info;
  FailedOp() { m_info.m_parent = this; m_info.m_status = 3; m_info.m_error = (HRESULT)0x8007274C; }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override {
    if (!ppv) return E_POINTER;
    if (memcmp(&riid, &IID_IAsyncInfo, sizeof(GUID)) == 0) { *ppv = &m_info; AddRef(); return S_OK; }
    *ppv = this; AddRef(); return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&m_ref); }
  ULONG STDMETHODCALLTYPE Release() override { LONG r = InterlockedDecrement(&m_ref); if (r == 0) delete this; return r; }
  HRESULT STDMETHODCALLTYPE GetIids(ULONG *c, IID **i) override { if (c) *c = 0; if (i) *i = nullptr; return S_OK; }
  HRESULT STDMETHODCALLTYPE GetRuntimeClassName(HSTRING *n) override { return CreateHString(L"Windows.Foundation.IAsyncOperation`1", n); }
  HRESULT STDMETHODCALLTYPE GetTrustLevel(TrustLevel *l) override { if (l) *l = BaseTrust; return S_OK; }
  virtual HRESULT STDMETHODCALLTYPE put_Completed(void *h) {  // 6
    if (!h) return S_OK;
    m_handler = h;
    ((IUnknown *)h)->AddRef();
    AddRef();
    struct Ctx { FailedOp *op; void *h; };
    QueueUserWorkItem([](void *p) -> DWORD {
      Ctx *c = (Ctx *)p;
      typedef HRESULT(STDMETHODCALLTYPE * PFN)(void *, void *, int);
      ((PFN)(*(void ***)c->h)[3])(c->h, c->op, 3 /* Error */);
      ((IUnknown *)c->h)->Release();
      c->op->Release();
      delete c;
      return 0;
    }, new Ctx{this, h}, WT_EXECUTEDEFAULT);
    return S_OK;
  }
  virtual HRESULT STDMETHODCALLTYPE get_Completed(void **h) { if (h) { *h = m_handler; if (m_handler) ((IUnknown *)m_handler)->AddRef(); } return S_OK; }  // 7
  virtual HRESULT STDMETHODCALLTYPE GetResults(void **r) { if (r) *r = nullptr; return m_info.m_error; }  // 8
};

class ProductStatics : public IInspectable {
public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **ppv) override { if (!ppv) return E_POINTER; *ppv = this; return S_OK; }
  ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
  ULONG STDMETHODCALLTYPE Release() override { return 1; }
  HRESULT STDMETHODCALLTYPE GetIids(ULONG *c, IID **i) override { if (c) *c = 0; if (i) *i = nullptr; return S_OK; }
  HRESULT STDMETHODCALLTYPE GetRuntimeClassName(HSTRING *n) override { return CreateHString(L"Windows.Xbox.ApplicationModel.Store.Product", n); }
  HRESULT STDMETHODCALLTYPE GetTrustLevel(TrustLevel *l) override { if (l) *l = BaseTrust; return S_OK; }
  // other slots: S_OK and nothing written, as the universal mock did before (slot 13 is called at start)
#define GSL_PS_SLOT(n) virtual HRESULT STDMETHODCALLTYPE s##n() { Log("store: IProductStatics slot " #n); return S_OK; }
  GSL_PS_SLOT(6) GSL_PS_SLOT(7) GSL_PS_SLOT(8) GSL_PS_SLOT(9) GSL_PS_SLOT(10)
  // 11: (user, uint, bool, ptr, IAsyncOperation** out) - the store-products query
  virtual HRESULT STDMETHODCALLTYPE s11(void *, UINT32 kind, boolean flag, void *, void **op) {
    Log("store: products query (kind %u, flag %d) -> store unavailable", kind, (int)flag);
    if (!op) return E_POINTER;
    *op = new FailedOp();
    return S_OK;
  }
  GSL_PS_SLOT(12) GSL_PS_SLOT(13) GSL_PS_SLOT(14) GSL_PS_SLOT(15) GSL_PS_SLOT(16)
#undef GSL_PS_SLOT
};
static ProductStatics g_productStatics;
// only IProductStatics is answered here; the other statics interface the game asks for at start
// (IID at exe+0xEA9258, event registration on slot 13) keeps the universal mock it had before
static HRESULT GetProductStatics(REFIID iid, void **f) {
  static const GUID kProductStatics = {0x76efb705, 0xbdd4, 0x4f6a, {0x8d, 0x89, 0xa9, 0x51, 0x1d, 0x40, 0xaf, 0xe7}};
  if (!f) return E_POINTER;
  if (memcmp(&iid, &kProductStatics, sizeof(GUID)) == 0) return g_productStatics.QueryInterface(iid, f);
  *f = &g_mockUniversalObject;
  return S_OK;
}

// ---------------------------------------------------------------------------- friends (Xbox Live social)
// loFriendSystemDurango (vtable exe+0x13EE700) update exe+0xD0660 walks social_manager::do_work() events
// (exe+0x4E40C0); on social_user_group_loaded (type 7) it reads the group (exe+0xD0CF0, nothing when
// [this+0x20] is null), sets [this+8] = 3 and runs its "friends ready" listeners (exe+0xD0270) -> the
// GameSparks GET_FAKE_FRIENDS request (exe+0x3F6440) -> friends-list-ready flag the title screen waits for.
// Xbox Live social never answers here, so once GameSparks is signed in that event is delivered with no
// Xbox Live friends.
typedef void(__fastcall *PFN_Obj)(void *self);
static PFN_Obj g_trueFriendsUpdate = nullptr;
static void __fastcall HookFriendsUpdate(void *self) {
  g_trueFriendsUpdate(self);
  uint8_t *fs = (uint8_t *)self;
  if (*(int *)(fs + 8) == 3 || *(int *)(g_exe + 0x1418240) != 1) return;  // loaded / not signed in yet
  Log("friends: Xbox Live social group loaded (no Xbox Live friends)");
  ((PFN_Obj)(g_exe + 0xD0CF0))(self);
  *(int *)(fs + 8) = 3;
  ((void(__fastcall *)())(g_exe + 0xD0270))();
}

// The crate count lives in the player profile ([exe+0x1829E60] + 0x178, written by the sign-in reply at
// exe+0x3D7DB4 and by END_EVENT at exe+0x3CC500). The title screen loads the save profile once GameSparks is
// signed in (LoadPlayerProfileAsyncTask, exe+0x3D7900) and that load fills the profile again, crate count
// included, from the save: when it finishes after the sign-in reply the server's count was lost (0 crates
// shown). The backend owns that number, so it is put back when the load completes (exe+0x3D8A70).
typedef uint64_t(__fastcall *PFN_Done)(void *, void *, void *, void *);
static PFN_Done g_trueProfileLoaded = nullptr;
static uint64_t __fastcall HookProfileLoaded(void *a, void *b, void *c, void *d) {
  const uint64_t r = g_trueProfileLoaded(a, b, c, d);
  uint8_t *mgr = *(uint8_t **)(g_exe + 0x1829E60);
  g_saveLoaded = true;
  if (g_signedIn && mgr) {
    Log("economy: profile loaded (crates in profile %d) -> %lld from the backend", *(int *)(mgr + 0x178), g_state.crates);
    *(int *)(mgr + 0x178) = (int)g_state.crates;
    // the load replaced the owned bits the sign-in reply set: the backend's items go back in, the save's join the list
    if (MergeOwnedFromSave()) SaveState();
    if (uint32_t *bits = OwnedBits())
      for (int i = 0; i < 64; ++i) bits[i] |= g_state.owned[i];
    Log("economy: owned items after load: %d", CountOwned());
  } else {
    Log("economy: profile loaded before sign-in (the sign-in reply sets the crates)");
  }
  return r;
}

// Main menu notices ("live tiles", code:metagame/targetedannouncements.json + the backend's messages): up to 5
// slots of 0x464 bytes in the menu page, count at page+0x15F8, selected slot at page+0x15F4 (filled by
// exe+0x37F2C0). X (gui_action1, exe+0x3AB218) opens the selected slot with exe+0x39A9F0 without looking at the
// count, so with no notice at all it opened an empty slot ("@" title and text). The real servers always sent
// messages; offline the list can be empty (the daily notice goes away once the challenge is done). The call at
// exe+0x3AB23E (rdi = menu page) now goes through a stub that opens the slot only when there is one.
static void PatchEmptyNoticeOpen() {
  uint8_t *call = g_exe + 0x3AB23E;
  uint8_t *open = g_exe + 0x39A9F0;
  // movsxd rax,[rdi+15F4h]; xor edx,edx; imul rcx,rax,464h; add rcx,rdi; call exe+0x39A9F0
  static const uint8_t kSite[] = {0x48, 0x63, 0x87, 0xF4, 0x15, 0x00, 0x00, 0x33, 0xD2, 0x48, 0x69, 0xC8,
                                  0x64, 0x04, 0x00, 0x00, 0x48, 0x03, 0xCF, 0xE8};
  if (memcmp(call - 19, kSite, sizeof(kSite)) != 0 || call + 5 + *(int32_t *)(call + 1) != open) {
    Log("empty notice fix: unexpected code, not applied");
    return;
  }
  uint8_t *stub = (uint8_t *)AllocateNearAddress(call, 0x40);
  if (!stub) { Log("empty notice fix: no memory near the game"); return; }
  DWORD old = 0;
  VirtualProtect(stub, 0x40, PAGE_EXECUTE_READWRITE, &old);
  uint8_t *q = stub;
  static const uint8_t kCheck[] = {0x83, 0xBF, 0xF8, 0x15, 0x00, 0x00, 0x00,  // cmp dword [rdi+15F8h],0
                                   0x75, 0x01,                                // jne open
                                   0xC3,                                      // ret (nothing to open)
                                   0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};       // open: jmp [rip+0]
  memcpy(q, kCheck, sizeof(kCheck)); q += sizeof(kCheck);
  memcpy(q, &open, 8);
  FlushInstructionCache(GetCurrentProcess(), stub, 0x40);
  const int32_t rel = (int32_t)(stub - (call + 5));
  const bool ok = gfxopt::WriteCode(call + 1, &rel, 4);
  Log("empty notice fix %s", ok ? "applied" : "FAILED");
}

static void Install(HMODULE hExe) {
  if (!Enabled()) return;
  g_exe = (uint8_t *)hExe;
  PatchEmptyNoticeOpen();
  // mov rax,rsp; push rbp; push r12; push r13; push r14; push r15
  static const uint8_t kFr[] = {0x48, 0x8B, 0xC4, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57};
  bool fr = mouse::HookAt(g_exe + 0xD0660, kFr, sizeof(kFr), (void *)&HookFriendsUpdate, (void **)&g_trueFriendsUpdate);
  Log("friends hook %s", fr ? "installed" : "NOT installed");
  static const uint8_t kPl[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x30};  // push rbx; sub rsp,30h
  bool pl = mouse::HookAt(g_exe + 0x3D8A70, kPl, sizeof(kPl), (void *)&HookProfileLoaded, (void **)&g_trueProfileLoaded);
  Log("profile-loaded hook %s", pl ? "installed" : "NOT installed");
  // mov [rsp+10h],dl; push rbp; push rsi; push rdi; lea rbp,[rsp-160h]
  static const uint8_t kHead[] = {0x88, 0x54, 0x24, 0x10, 0x55, 0x56, 0x57, 0x48, 0x8D, 0xAC, 0x24, 0xA0, 0xFE, 0xFF, 0xFF};
  bool ok = mouse::HookAt((uint8_t *)hExe + 0xC771A0, kHead, sizeof(kHead), (void *)&HookFromUrl, (void **)&g_trueFromUrl);
  log_line("[gslocal] local GameSparks backend %s\r\n", ok ? "installed" : "NOT installed (unexpected code)");
  // probe: the title screen's sign-in test (exe+0x238490 and the flags next to it at exe+0x3B4EEF)
  static uint8_t *s_exe = (uint8_t *)hExe;
  CreateThread(nullptr, 0, [](void *) -> DWORD {
    char last[512] = {};
    for (int i = 0; i < 120; ++i) {
      Sleep(500);
      uint8_t *e = s_exe;
      void *gsobj = *(void **)(e + 0x1683F28);
      uint8_t *mgr = *(uint8_t **)(e + 0x1829E60);
      char a[64] = {}, b[64] = {};
      memcpy(a, e + 0x1684658, 63);
      memcpy(b, e + 0x16854A0, 63);
      for (char *c = a; *c; ++c) if ((unsigned char)*c < 32 || (unsigned char)*c > 126) *c = '?';
      for (char *c = b; *c; ++c) if ((unsigned char)*c < 32 || (unsigned char)*c > 126) *c = '?';
      char line[512];
      sprintf_s(line, "probe: bit2=%d n=%lld gsobj=%p a='%s' b='%s' profile=%d f1567791=%d f18564ca=%d f15383f8=%d connected=%d crates=%d",
                (*(uint32_t *)(e + 0x1538940) >> 2) & 1, *(long long *)(e + 0x1521DE8), gsobj, a, b,
                mgr ? mgr[0xA205] : -1, e[0x1567791], e[0x18564CA], e[0x15383F8], *(int *)(e + 0x1418240), mgr ? *(int *)(mgr + 0x178) : -1);
      if (strcmp(line, last)) { strcpy_s(last, line); Log("%s", line); }
      // the title screen also waits for the friends list (exe+0x18564CA, set at exe+0x3F5076 once the list is
      // read); forcing that flag crashed the friends code (exe+0x3F5AE2) -> the list itself has to arrive
    }
    return 0;
  }, nullptr, 0, nullptr);
  Log("local backend %s", ok ? "installed" : "NOT installed");
}

}  // namespace gsl
