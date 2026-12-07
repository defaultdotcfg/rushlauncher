// LAN games: the player-to-player transport of the game's own "-langame" mode.
//
// The game ships two lobbies: matchLobby (GameSparks matchmaking and relay, servers gone) and lanLobby (ENet,
// UDP, player to player), picked by the -langame argument at exe+0x3E7914. Everything of the LAN one is in the
// executable except the function that starts a connection (enet_host_connect): nothing called it in the release
// build, so the linker dropped it. This file brings it back and exchanges, over the same UDP socket, what the
// developers got from their machine names: who a machine is and where the other players are.
//
//   loNet connection slots : exe+0x1531270, 15 of 0x490  (+8 name, +0x48 ENetPeer, +0x50 address, +0x58 time,
//                            +0x488 closing); exe+0x88860 finds or creates one by name, exe+0x8B230 pumps ENet.
//   ENet                   : 1.3, two channels stored inside the peer, sender name inside the connect command.
//   lanLobby               : object at [exe+0x1562A28], vtable +0x20 = join the lobby of the named player.
namespace lan {
static uint8_t *g_exe = nullptr;
static char g_name[48] = {};
static void (*g_truePump)(void *) = nullptr;
typedef int(__stdcall *SendToFn)(uintptr_t, const char *, int, int, const void *, int);
typedef int(__stdcall *BindFn)(uintptr_t, const void *, int);
static SendToFn g_sendto = nullptr;
static BindFn g_trueBind = nullptr;
static uint32_t g_joinIp = 0, g_bindIp = 0;   // network byte order
static uint16_t g_joinPort = 1337;
static bool g_joinDone = false;
static char g_joinName[64] = {};   // the host answered: its name, joined at the next pump

struct Addr { uint32_t ip; uint16_t port; uint16_t pad; };   // ENetAddress: ip in network order, port in host order
struct Known { char name[64]; Addr a; DWORD seen; bool hasRecord; uint8_t record[0x17C]; };
static Known g_known[16] = {};

enum { kSlots = 15, kSlotSize = 0x490, kPeerSize = 0x2F8 };
static const DWORD kMagic = 0x4E414C52;   // "RLAN"
enum { kHello = 1, kInfo = 2, kRecord = 3, kBusy = 4 };   // kBusy: kInfo from a room that is racing
enum { kRecordSize = 0x17C };

template <class T> static T &At(void *p, size_t off) { return *(T *)((uint8_t *)p + off); }
static uint8_t *Slot(int i) { return g_exe + 0x1531270 + (size_t)i * kSlotSize; }
static char *SlotName(int i) { return (char *)Slot(i) + 8; }
static uint8_t *Host() { return At<uint8_t *>(g_exe, 0x1536228); }
static uint8_t *Lobby() { return At<uint8_t *>(g_exe, 0x1562A28); }
static int SlotState(int i) { return (*(int(**)(void *))(At<uint8_t *>(Slot(i), 0) + 0x18))(Slot(i)); }   // 4 = connected

static Known *FindKnown(const char *name) {
  for (auto &k : g_known) if (k.name[0] && strcmp(k.name, name) == 0) return &k;
  return nullptr;
}
static void Learn(const char *name, const Addr &a) {
  if (!name[0] || !a.ip || !a.port || strcmp(name, g_name) == 0) return;
  Known *k = FindKnown(name);
  if (!k) {
    k = &g_known[0];
    for (auto &c : g_known) { if (!c.name[0]) { k = &c; break; } if (c.seen < k->seen) k = &c; }
    k->hasRecord = false;
    strncpy_s(k->name, name, _TRUNCATE);
    log_line("[lan] player '%s' at %u.%u.%u.%u:%u\r\n", name, a.ip & 255, (a.ip >> 8) & 255, (a.ip >> 16) & 255, a.ip >> 24, a.port);
  }
  k->a = a;
  k->seen = GetTickCount();
}

static bool g_rename = false;
static bool g_busy = false;        // the room to join is racing

// A player who arrives once an event is being set up waits on its loading screen for ever: the room is closed
// to new players until it ends. The session keeps the event at +0x40.
static bool Racing() {
  uint8_t *session = At<uint8_t *>(g_exe, 0x17F8FB0);
  return session && At<void *>(session, 0x40);
}

// ---- datagrams of our own on the game's socket (ENet hands every packet to host->intercept first) -------------
#pragma pack(push, 1)
struct Who { char name[64]; uint32_t ip; uint16_t port; };
struct Packet { DWORD magic; uint8_t type, count; char name[64]; Who who[12]; };
// A player's record (exe+0x3EDBD0 filled it from the GameSparks profile): +0 name, +0x40 id, +0xA4 level,
// +0xB8 the customisation of every vehicle. Plain data, so it travels as it is.
struct RecordPacket { DWORD magic; uint8_t type, count; char name[64]; uint8_t record[kRecordSize]; };
#pragma pack(pop)

static void SendBytes(const void *data, size_t len, const Addr &to) {
  struct { uint16_t family, port; uint32_t ip; uint64_t zero; } sa = {2, _byteswap_ushort(to.port), to.ip, 0};
  int r = g_sendto(At<uintptr_t>(Host(), 0), (const char *)data, (int)len, 0, &sa, sizeof(sa));
  static int shown = 0;
  if (r < 0 && shown++ < 5) log_line("[lan] send failed (%d, error %lu)\r\n", r, GetLastError());
}

static uint8_t *LocalRecord() {   // exe+0x3CCA20
  uint8_t **profile = At<uint8_t **>(g_exe, 0x1829E60);
  return profile ? *profile : nullptr;
}

static void SendRecord(const Addr &to) {
  uint8_t *rec = LocalRecord();
  if (!rec) return;
  RecordPacket p = {};
  p.magic = kMagic; p.type = kRecord;
  strncpy_s(p.name, g_name, _TRUNCATE);
  memcpy(p.record, rec, kRecordSize);
  strncpy_s((char *)p.record, 64, g_name, _TRUNCATE);
  SendBytes(&p, sizeof(p), to);
}

// As the game does with a profile it downloaded: takes the indices, replaces the invalid ones (exe+0x2EB7E0) and
// works the character out of them (exe+0x2E7660; it holds a pointer of this process).
static void StoreRecord(Known &k, const uint8_t *data) {
  memcpy(k.record, data, kRecordSize);
  uint8_t *loadout = k.record + 0xB8;
  memset(loadout + 0x28, 0, 0x18);
  ((bool (*)(void *))(g_exe + 0x2EB7E0))(loadout);
  ((void (*)(void *))(g_exe + 0x2E7660))(loadout);
  k.hasRecord = true;
}

// Writes the records received into the lobby members the session keeps (member +0x638).
static void ApplyRecords() {
  uint8_t *lobby = Lobby();
  const uint32_t count = At<uint32_t>(lobby, 0x5C28);
  for (uint32_t i = 0; i < count && i < 12; ++i) {
    uint8_t *m = At<uint8_t *>(lobby, 0x5BC0 + i * 8);
    Known *k = FindKnown((char *)m + 0x5F0);
    if (!k || !k->hasRecord || memcmp(m + 0x638, k->record, kRecordSize) == 0) continue;
    memcpy(m + 0x638, k->record, kRecordSize);
    log_line("[lan] record of '%s' (level %d, vehicles %d %d %d %d)\r\n", k->name, At<int>(k->record, 0xA4),
             At<int>(k->record, 0xB8), At<int>(k->record, 0xBC), At<int>(k->record, 0xC0), At<int>(k->record, 0xC4));
  }
}

static void Send(uint8_t type, const Addr &to) {
  Packet p = {};
  p.magic = kMagic; p.type = type;
  strncpy_s(p.name, g_name, _TRUNCATE);
  for (int i = 0; type != kHello && i < kSlots && p.count < 12; ++i) {
    uint8_t *peer = At<uint8_t *>(Slot(i), 0x48);
    if (!peer || SlotState(i) != 4) continue;
    Who &w = p.who[p.count++];
    strncpy_s(w.name, SlotName(i), _TRUNCATE);
    w.ip = At<uint32_t>(peer, 0x24);
    w.port = At<uint16_t>(peer, 0x28);
  }
  SendBytes(&p, offsetof(Packet, who) + p.count * sizeof(Who), to);
}

static int __fastcall Intercept(uint8_t *host, void *) {
  const uint8_t *data = At<uint8_t *>(host, 0x3A40);
  const size_t len = At<size_t>(host, 0x3A48);
  if (len < offsetof(Packet, who) || *(const DWORD *)data != kMagic) return 0;   // an ENet packet
  if (data[4] == kRecord) {
    RecordPacket rp;
    if (len != sizeof(rp)) return 1;
    memcpy(&rp, data, len);
    rp.name[63] = 0; rp.record[63] = 0;
    if (Known *k = FindKnown(rp.name)) StoreRecord(*k, rp.record);
    return 1;
  }
  Packet p = {};
  if (len > sizeof(p)) return 1;
  memcpy(&p, data, len);
  const Addr from = At<Addr>(host, 0x3A38);
  p.name[63] = 0;
  if (offsetof(Packet, who) + (size_t)p.count * sizeof(Who) != len) return 1;
  Learn(p.name, from);
  // a HELLO without a name is the launcher looking for rooms: only the host answers it
  if (p.type == kHello && (p.name[0] || ((bool (*)())(g_exe + 0xDCEF0))())) Send(Racing() ? kBusy : kInfo, from);
  for (int i = 0; (p.type == kInfo || p.type == kBusy) && i < p.count; ++i) {
    p.who[i].name[63] = 0;
    if (p.who[i].ip != from.ip || p.who[i].port != from.port) Learn(p.who[i].name, Addr{p.who[i].ip, p.who[i].port, 0});
  }
  if (p.type == kBusy && g_joinIp && from.ip == g_joinIp && from.port == g_joinPort) g_busy = true;
  if (p.type == kInfo && g_joinIp && !g_joinDone && from.ip == g_joinIp && from.port == g_joinPort) {
    g_joinDone = true;
    // players are told apart by name: two profiles with the same one get a number
    char base[sizeof(g_name)];
    strcpy_s(base, g_name);
    for (int n = 2; n < 32; ++n) {
      bool taken = strcmp(g_name, p.name) == 0;
      for (int i = 0; i < p.count; ++i) taken |= strcmp(g_name, p.who[i].name) == 0;
      if (!taken) break;
      _snprintf_s(g_name, _TRUNCATE, "%.40s (%d)", base, n);
      g_rename = true;
    }
    Learn(p.name, from);   // not learned above when it had our name
    strcpy_s(g_joinName, p.name);
  }
  return 1;
}

// ---- enet_host_connect, as in ENet 1.3 with this game's peer layout ------------------------------------------
static uint8_t *Connect(uint8_t *host, const Addr &to) {
  uint8_t *peer = nullptr, *peers = At<uint8_t *>(host, 0x28);
  for (size_t i = 0, n = At<size_t>(host, 0x30); i < n; ++i)
    if (At<int>(peers + i * kPeerSize, 0x38) == 0) { peer = peers + i * kPeerSize; break; }
  if (!peer) return nullptr;
  const uint32_t channels = 2;
  for (uint32_t c = 0; c < channels; ++c) {
    uint8_t *ch = peer + 0x40 + c * 0x50;
    memset(ch, 0, 0x30);
    for (int l = 0x30; l <= 0x40; l += 0x10) At<void *>(ch, l) = At<void *>(ch, l + 8) = ch + l;
  }
  At<size_t>(peer, 0xE0) = channels;
  At<int>(peer, 0x38) = 1;   // connecting
  At<uint32_t>(peer, 0x24) = to.ip;
  At<uint16_t>(peer, 0x28) = to.port;
  const uint32_t id = ++At<uint32_t>(host, 0x20);
  At<uint32_t>(peer, 0x1C) = id;
  const uint32_t up = At<uint32_t>(host, 0x14);
  uint32_t window = up ? (up / 65536) * 4096 : 65536;
  window = window < 4096 ? 4096 : window > 65536 ? 65536 : window;
  At<uint32_t>(peer, 0x168) = window;

  uint8_t *cmd = (*(uint8_t * (**)(size_t))(g_exe + 0x1537358))(0xE0);   // ENetOutgoingCommand
  if (!cmd) { At<int>(peer, 0x38) = 0; return nullptr; }
  memset(cmd, 0, 0xE0);
  uint8_t *c = cmd + 0x28;   // the CONNECT command, 172 bytes
  c[0] = 0x82; c[1] = 0xFF;
  At<uint16_t>(c, 4) = _byteswap_ushort(At<uint16_t>(peer, 0x1A));
  c[6] = peer[0x21]; c[7] = peer[0x20];
  At<uint32_t>(c, 0x08) = _byteswap_ulong(At<uint32_t>(peer, 0x164));
  At<uint32_t>(c, 0x0C) = _byteswap_ulong(window);
  At<uint32_t>(c, 0x10) = _byteswap_ulong(channels);
  At<uint32_t>(c, 0x14) = _byteswap_ulong(At<uint32_t>(host, 0x10));
  At<uint32_t>(c, 0x18) = _byteswap_ulong(up);
  At<uint32_t>(c, 0x1C) = _byteswap_ulong(At<uint32_t>(peer, 0x138));
  At<uint32_t>(c, 0x20) = _byteswap_ulong(At<uint32_t>(peer, 0x130));
  At<uint32_t>(c, 0x24) = _byteswap_ulong(At<uint32_t>(peer, 0x134));
  At<uint32_t>(c, 0x28) = id;
  strncpy_s((char *)c + 0x2C, 128, g_name, _TRUNCATE);
  ((void (*)(void *, void *))(g_exe + 0x981E0))(peer, cmd);   // enet_peer_setup_outgoing_command
  At<int>(peer, 0x140) = 10; At<int>(peer, 0x144) = 5000; At<int>(peer, 0x148) = 7000;   // as the game does on accept
  return peer;
}

// Opens the player's own lobby under g_name.
static void OpenLobby() {
  ((void (*)(const char *))(g_exe + 0x8A9D0))(g_name);   // local player name of the network session
  (*(void (**)(void *))(At<uint8_t *>(Lobby(), 0) + 0x28))(Lobby());
  for (int i = 0; i < kSlots; ++i)   // the slot made for the old name ("OfflineUser" at start)
    if (SlotName(i)[0] && !At<void *>(Slot(i), 0x48)) { SlotName(i)[0] = 0; --At<int>(g_exe, 0x153595C); }
}

// Notices: the game's own dialog, one at a time, in the menus (those of a race wait until it ends; the game's
// chat feed, exe+0x3E91F0, is drawn neither in the menus nor in the race).
static std::vector<std::string> g_notices;
static std::string g_noticeKey;
static bool g_noticeOpen = false;
static void __cdecl NoticeClosed(void *, void *, int) { g_noticeOpen = false; }

static void Notice(const char *key, const char *arg) {
  const char *fmt = gfxopt::HookLocalise(key);
  if (!fmt) return;
  char text[160];
  _snprintf_s(text, _TRUNCATE, fmt, arg);
  log_line("[lan] notice: %s\r\n", text);
  g_notices.push_back(text);
}

static void ShowNotices() {
  if (Racing()) { g_noticeOpen = false; return; }
  if (g_notices.empty() || g_noticeOpen || !mainmenu::g_seen) return;
  g_noticeKey = "ID_RL_TX_" + g_notices.front();
  if (!lang::ShowGameDialog("ID_RL_TX_ONLINE", g_noticeKey.c_str(), lang::kOkButton, 1, &NoticeClosed)) return;
  g_noticeOpen = true;
  g_notices.erase(g_notices.begin());
}

// Tells who joined and who left.
static void NoticeMembers() {
  static char was[12][64] = {};
  static bool entered = false;
  uint8_t *lobby = Lobby();
  char now[12][64] = {};
  const uint32_t count = min(At<uint32_t>(lobby, 0x5C28), 12u);
  for (uint32_t i = 0; i < count; ++i) strncpy_s(now[i], (char *)At<uint8_t *>(lobby, 0x5BC0 + i * 8) + 0x5F0, _TRUNCATE);
  auto has = [](char (&list)[12][64], const char *n) { for (auto &l : list) if (strcmp(l, n) == 0) return true; return false; };
  if (!count || !has(now, g_name)) return;   // between two lobbies
  if (g_joinIp && !entered && strcmp(now[0], g_name)) {   // our own arrival: the others were already there
    entered = true;
    Notice("ID_RL_LAN_ENTERED", now[0]);
    memcpy(was, now, sizeof(was));
  }
  for (auto &n : now) if (n[0] && strcmp(n, g_name) && !has(was, n)) Notice("ID_RL_LAN_JOINED", n);
  for (auto &n : was) if (n[0] && strcmp(n, g_name) && !has(now, n)) Notice("ID_RL_LAN_LEFT", n);
  memcpy(was, now, sizeof(was));
}

static void LogState() {
  static char last[1024] = {};
  char s[1024] = {};
  uint8_t *lobby = Lobby();
  const uint32_t count = At<uint32_t>(lobby, 0x5C28);
  _snprintf_s(s, _TRUNCATE, "racing %d, lobby members=%u:", Racing(), count);
  for (uint32_t i = 0; i < count && i < 12; ++i) {
    uint8_t *m = At<uint8_t *>(lobby, 0x5BC0 + i * 8);
    const size_t n = strlen(s);
    _snprintf_s(s + n, sizeof(s) - n, _TRUNCATE, " %s(%d)", (char *)m + 0x5F0, At<int>(m, 0x630));
  }
  for (int i = 0; i < kSlots; ++i) {
    const size_t n = strlen(s);
    if (SlotName(i)[0]) _snprintf_s(s + n, sizeof(s) - n, _TRUNCATE, " | conn '%s' state %d", SlotName(i), SlotState(i));
  }
  if (strcmp(s, last)) { strcpy_s(last, s); log_line("[lan] %s\r\n", s); }
}

// Runs where the lobby pumps the network, once per frame, before the game's own code.
static void HookPump(void *handler) {
  uint8_t *host = Host();
  const DWORD now = GetTickCount();
  if (!host || !Lobby()) { g_truePump(handler); return; }
  static bool started = false;
  if (!started) {
    started = true;
    OpenLobby();
    At<void *>(host, 0x3A60) = (void *)&Intercept;
    log_line("[lan] on as '%s', port %u\r\n", g_name, At<uint32_t>(g_exe, 0x1536300));
  }
  if (g_joinName[0]) {
    if (g_rename) { g_rename = false; OpenLobby(); log_line("[lan] name in use: playing as '%s'\r\n", g_name); }
    log_line("[lan] joining the lobby of '%s'\r\n", g_joinName);
    (*(void (**)(void *, const char *))(At<uint8_t *>(Lobby(), 0) + 0x20))(Lobby(), g_joinName);
    g_joinName[0] = 0;
  }
  static DWORD searchFrom = now, searchWait = 30000;
  static bool told = false;
  if (g_busy && !g_joinDone) {
    g_busy = false;
    searchFrom = now;
    if (!told) Notice("ID_RL_LAN_BUSY", "");
    told = true;
  }
  if (g_joinIp && !g_joinDone && now - searchFrom > searchWait) {
    searchFrom = now;
    searchWait = 300000;   // a dialog: not over and over
    char at[32];
    _snprintf_s(at, _TRUNCATE, "%u.%u.%u.%u", g_joinIp & 255, (g_joinIp >> 8) & 255, (g_joinIp >> 16) & 255, g_joinIp >> 24);
    Notice("ID_RL_LAN_SEARCH", at);
  }
  static DWORD lastHello = 0;
  if (now - lastHello > 1000) {
    lastHello = now;
    if (g_joinIp && !g_joinDone) Send(kHello, Addr{g_joinIp, g_joinPort, 0});
    for (int i = 0; i < kSlots; ++i)   // keeps every player told about the others (and any NAT mapping open)
      if (uint8_t *peer = At<uint8_t *>(Slot(i), 0x48)) if (SlotState(i) == 4) {
        Send(kInfo, At<Addr>(peer, 0x24));
        SendRecord(At<Addr>(peer, 0x24));
      }
  }
  static DWORD tried[kSlots] = {};
  for (int i = 0; i < kSlots; ++i) {
    uint8_t *s = Slot(i);
    if (!SlotName(i)[0] || At<void *>(s, 0x48) || At<uint8_t>(s, 0x488)) continue;
    bool twin = false;   // the other side connected first: the game gave it a slot of its own
    for (int j = 0; j < kSlots; ++j)
      if (j != i && At<void *>(Slot(j), 0x48) && strcmp(SlotName(i), SlotName(j)) == 0) twin = true;
    if (twin) { SlotName(i)[0] = 0; --At<int>(g_exe, 0x153595C); continue; }
    Known *k = FindKnown(SlotName(i));
    if (!k || now - tried[i] < 1000) continue;
    tried[i] = now;
    uint8_t *lobby = Lobby();
    const bool toHost = At<uint32_t>(lobby, 0x5C28) && strcmp((char *)At<uint8_t *>(lobby, 0x5BC0) + 0x5F0, SlotName(i)) == 0;
    if (!toHost && strcmp(g_name, SlotName(i)) > 0) { Send(kHello, k->a); continue; }   // the other side connects
    if (uint8_t *peer = Connect(host, k->a)) {
      At<void *>(peer, 0x30) = s;
      strncpy_s((char *)peer + 0x264, 64, SlotName(i), _TRUNCATE);
      At<void *>(s, 0x48) = peer;
      At<Addr>(s, 0x50) = k->a;
      At<uint64_t>(s, 0x58) = At<uint64_t>(g_exe, 0x1535CD8);
      log_line("[lan] connecting to '%s'\r\n", SlotName(i));
    }
  }
  ApplyRecords();
  NoticeMembers();
  ShowNotices();
  LogState();
  g_truePump(handler);
}

static int __stdcall HookBind(uintptr_t s, const void *addr, int len) {
  struct SA { uint16_t family, port; uint32_t ip; uint64_t zero; } sa;
  if (g_bindIp && len >= (int)sizeof(sa)) {
    memcpy(&sa, addr, sizeof(sa));
    if (sa.family == 2 && sa.ip == 0) { sa.ip = g_bindIp; return g_trueBind(s, &sa, len); }
  }
  return g_trueBind(s, addr, len);
}

static uint32_t ParseIp(const char *s, uint16_t *port) {
  unsigned a, b, c, d, p = *port;
  if (sscanf_s(s, "%u.%u.%u.%u:%u", &a, &b, &c, &d, &p) < 4 || a > 255 || b > 255 || c > 255 || d > 255 || p > 65535) return 0;
  *port = (uint16_t)p;
  return a | b << 8 | c << 16 | d << 24;
}

// ONRUSH_LAN_JOIN=ip[:port] joins that machine's lobby; ONRUSH_LAN_BIND=ip listens on one address only.
static void Install(uint8_t *exe) {
  g_exe = exe;
  if (!strstr(GetCommandLineA(), "-langame")) return;
  char v[128] = {};
  if (GetEnvironmentVariableA("ONRUSH_LAN_JOIN", v, sizeof(v))) g_joinIp = ParseIp(v, &g_joinPort);
  uint16_t ignored = 0;
  if (GetEnvironmentVariableA("ONRUSH_LAN_BIND", v, sizeof(v))) g_bindIp = ParseIp(v, &ignored);
  WideCharToMultiByte(CP_UTF8, 0, OrPlayerName().c_str(), -1, g_name, sizeof(g_name) - 1, nullptr, nullptr);
  static const uint8_t kPump[] = {0x40, 0x53, 0x56, 0x57, 0x41, 0x55, 0x41, 0x57, 0x48, 0x81, 0xEC, 0xC0, 0x00, 0x00, 0x00};
  HMODULE ws = GetModuleHandleA("ws2_32.dll");
  g_sendto = ws ? (SendToFn)GetProcAddress(ws, "sendto") : nullptr;
  if (!g_sendto || !mouse::HookAt(exe + 0x8B230, kPump, sizeof(kPump), (void *)&HookPump, (void **)&g_truePump)) {
    log_line("[lan] WARNING: unexpected network code; LAN mode not installed\r\n");
    return;
  }
  // the game updates the lobby only while it is signed in online (exe+0x2FA50F): always in LAN mode
  static const uint8_t kGate[] = {0x83, 0xF8, 0x01, 0x75, 0x1E, 0x41, 0x80, 0xBE, 0x80, 0x20, 0x00, 0x00, 0x00, 0x74, 0x14};
  static const uint8_t kNop2[] = {0x90, 0x90};
  uint8_t *gate = exe + 0x2FA51D;
  if (memcmp(gate, kGate, sizeof(kGate)) == 0 && gfxopt::WriteCode(gate + 3, kNop2, 2) && gfxopt::WriteCode(gate + 13, kNop2, 2))
    log_line("[lan] lobby runs without the online service\r\n");
  else log_line("[lan] WARNING: unexpected lobby update code\r\n");
  if (g_bindIp) {
    void **iat = (void **)(exe + 0xE8FA60);
    DWORD old = 0;
    if (VirtualProtect(iat, 8, PAGE_READWRITE, &old)) {
      g_trueBind = (BindFn)*iat;
      *iat = (void *)&HookBind;
      VirtualProtect(iat, 8, old, &old);
    }
  }
}
}  // namespace lan
