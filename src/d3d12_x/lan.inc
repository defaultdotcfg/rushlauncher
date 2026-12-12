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
static bool g_active = false;   // the player-to-player mode is installed
// The host's room takes players only while it is open. With the Online card (online_card.inc) it opens when that
// card is picked and closes when a single-player one is; without the card it is always open.
static bool g_open = true;
static bool g_hostClosed = false;   // guest: the host closed the room
static char g_joinName[64] = {};   // the host answered: its name, joined at the next pump
static char g_hostName[64] = {};   // the host of the room joined

struct Addr { uint32_t ip; uint16_t port; uint16_t pad; };   // ENetAddress: ip in network order, port in host order
struct Known { char name[64]; Addr a; DWORD seen; bool hasRecord; uint8_t record[0x17C]; };
static Known g_known[16] = {};

enum { kSlots = 15, kSlotSize = 0x490, kPeerSize = 0x2F8 };
static const DWORD kMagic = 0x4E414C52;   // "RLAN"
enum { kHello = 1, kInfo = 2, kRecord = 3, kBusy = 4, kClose = 5, kPing = 6, kPong = 7, kTeam = 8, kTeams = 9 };   // kBusy: kInfo from a room that is racing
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
static uint32_t g_leftIp = 0;      // the room left last (LeaveRoom)
static uint16_t g_leftPort = 0;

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
struct PingPacket { DWORD magic; uint8_t type, count; char name[64]; DWORD stamp; };   // stamp: the sender's clock, 0.1 ms
struct TeamPacket { DWORD magic; uint8_t type, count; char name[64]; struct { char name[64]; uint8_t slot; } who[12]; };
#pragma pack(pop)

// ---- rooms on the network, for the Quick play menu (online_card.inc) ------------------------------------------
struct RoomInfo { char name[64]; uint32_t ip; uint16_t port; int players, ms; bool busy; DWORD seen, scan; };
static RoomInfo g_rooms[8] = {};
static DWORD g_browseAt = 0;   // last frame the Play screen was up: rooms are only looked for there
static DWORD g_scanAt = 0;

static void NoteRoom(const char *name, const Addr &from, int players, bool busy) {
  const DWORD now = GetTickCount();
  RoomInfo *r = nullptr, *spare = &g_rooms[0];
  for (auto &c : g_rooms) {
    if (c.name[0] && c.port == from.port && strcmp(c.name, name) == 0) { r = &c; break; }
    if (!c.name[0] || c.seen < spare->seen) spare = &c;
  }
  const bool loop = (from.ip & 255) == 127;
  if (!r) { r = spare; memset(r, 0, sizeof(*r)); strncpy_s(r->name, name, _TRUNCATE); r->ms = -1; }
  if (!r->ip || !loop) { r->ip = from.ip; r->port = from.port; }   // loopback only when there is no other way
  r->players = players;
  r->busy = busy;
  // only the first answer to a search counts: a room we left still sends its news, at any time
  if (r->scan != g_scanAt && now - g_scanAt < 500) { r->ms = (int)(now - g_scanAt); r->scan = g_scanAt; }
  r->seen = now;
}

// The rooms heard from lately, in name order.
static std::vector<RoomInfo> Rooms() {
  std::vector<RoomInfo> out;
  for (auto &c : g_rooms) if (c.name[0] && GetTickCount() - c.seen < 5000) out.push_back(c);
  std::sort(out.begin(), out.end(), [](const RoomInfo &a, const RoomInfo &b) { return strcmp(a.name, b.name) < 0; });
  return out;
}

// ---- round trip to every player (PING out, PONG back with the same stamp) --------------------------------------
static DWORD Stamp() {
  static LARGE_INTEGER freq = {};
  if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
  LARGE_INTEGER n;
  QueryPerformanceCounter(&n);
  return (DWORD)(n.QuadPart * 10000 / freq.QuadPart);
}
struct Rtt { char name[64]; float ms; DWORD seen; };
static Rtt g_rtt[16] = {};

static void NoteRtt(const char *name, float ms) {
  if (!name[0] || ms < 0 || ms > 5000) return;
  Rtt *r = &g_rtt[0];
  for (auto &c : g_rtt) {
    if (strcmp(c.name, name) == 0) { r = &c; break; }
    if (!c.name[0] || c.seen < r->seen) r = &c;
  }
  const bool fresh = strcmp(r->name, name) != 0 || GetTickCount() - r->seen > 5000;
  if (fresh) strncpy_s(r->name, name, _TRUNCATE);
  r->ms = fresh ? ms : r->ms * 0.7f + ms * 0.3f;
  r->seen = GetTickCount();
}

// -1 when nothing came back lately. ONRUSH_FAKE_PING=<ms> (dev) stands in for every player.
static int PingOf(const char *name) {
  static int fake = -2;
  if (fake == -2) { char v[16] = {}; fake = GetEnvironmentVariableA("ONRUSH_FAKE_PING", v, sizeof(v)) ? atoi(v) : -1; }
  if (fake >= 0) return fake;
  for (auto &c : g_rtt)
    if (c.name[0] && strcmp(c.name, name) == 0 && GetTickCount() - c.seen < 5000) return (int)(c.ms + 0.5f);
  return -1;
}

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

static uint32_t ParseIp(const char *s, uint16_t *port);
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

// ---- teams: a member's competitor slot (+0x630, 0..11) is its place in the race, 0..5 one team, 6..11 the other ----
// The host hands the slots out and tells everyone; each player picks its side with R3 / F7 in the menus.
struct Side { char name[64]; int side; };
static Side g_sides[16] = {};
static volatile LONG g_toggle = 0;

static uint8_t *Member(uint32_t i) { return At<uint8_t *>(Lobby(), 0x5BC0 + i * 8); }
static uint32_t Members() { return min(At<uint32_t>(Lobby(), 0x5C28), 12u); }
static uint8_t *MemberNamed(const char *name) {
  for (uint32_t i = 0, n = Members(); i < n; ++i)
    if (strcmp((char *)Member(i) + 0x5F0, name) == 0) return Member(i);
  return nullptr;
}
static int &SlotOf(uint8_t *member) { return At<int>(member, 0x630); }

static int &WantedSide(const char *name) {
  Side *free_ = &g_sides[0];
  for (auto &e : g_sides) {
    if (strcmp(e.name, name) == 0) return e.side;
    if (!e.name[0]) free_ = &e;
    else if (!MemberNamed(e.name)) free_ = &e;   // gone: its place can be used again
  }
  strncpy_s(free_->name, name, _TRUNCATE);
  free_->side = 0;
  return free_->side;
}

static void SendTeams() {
  TeamPacket p = {};
  p.magic = kMagic; p.type = kTeams;
  strncpy_s(p.name, g_name, _TRUNCATE);
  for (uint32_t i = 0, n = Members(); i < n; ++i) {
    strncpy_s(p.who[p.count].name, (char *)Member(i) + 0x5F0, _TRUNCATE);
    p.who[p.count++].slot = (uint8_t)SlotOf(Member(i));
  }
  for (int i = 0; i < kSlots; ++i)
    if (uint8_t *peer = At<uint8_t *>(Slot(i), 0x48)) if (SlotState(i) == 4)
      SendBytes(&p, offsetof(TeamPacket, who) + p.count * sizeof(p.who[0]), At<Addr>(peer, 0x24));
}

static void Teams() {
  const bool toggle = InterlockedExchange(&g_toggle, 0) != 0;
  if (Racing()) return;
  uint8_t *self = MemberNamed(g_name);
  if (!self || SlotOf(self) < 0 || SlotOf(self) >= 12) return;
  if (g_joinIp) {   // a guest only asks
    if (toggle && g_joinDone) {
      TeamPacket p = {};
      p.magic = kMagic; p.type = kTeam;
      p.count = SlotOf(self) < 6 ? 1 : 0;   // the side wanted
      strncpy_s(p.name, g_name, _TRUNCATE);
      SendBytes(&p, offsetof(TeamPacket, who), Addr{g_joinIp, g_joinPort, 0});
    }
    return;
  }
  if (!g_open) return;
  if (toggle) WantedSide(g_name) ^= 1;
  bool changed = false;
  for (uint32_t i = 0, n = Members(); i < n; ++i) {
    int &slot = SlotOf(Member(i));
    const int side = WantedSide((char *)Member(i) + 0x5F0);
    if (slot < 0 || slot >= 12 || slot / 6 == side) continue;
    bool used[12] = {};
    for (uint32_t j = 0; j < n; ++j) { const int o = SlotOf(Member(j)); if (j != i && o >= 0 && o < 12) used[o] = true; }
    for (int k = side * 6; k < side * 6 + 6; ++k)
      if (!used[k]) { slot = k; changed = true; break; }
  }
  if (changed) SendTeams();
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
  if (data[4] == kPing || data[4] == kPong) {
    PingPacket pp;
    if (len != sizeof(pp)) return 1;
    memcpy(&pp, data, len);
    pp.name[63] = 0;
    if (pp.type == kPing) {
      pp.type = kPong;
      strncpy_s(pp.name, g_name, _TRUNCATE);
      SendBytes(&pp, sizeof(pp), At<Addr>(host, 0x3A38));
    } else {
      NoteRtt(pp.name, (float)(int)(Stamp() - pp.stamp) / 10.0f);
    }
    return 1;
  }
  if (data[4] == kTeam || data[4] == kTeams) {
    TeamPacket tp = {};
    if (len < offsetof(TeamPacket, who) || len > sizeof(tp)) return 1;
    memcpy(&tp, data, len);
    tp.name[63] = 0;
    const Addr from = At<Addr>(host, 0x3A38);
    if (!Lobby()) return 1;
    if (tp.type == kTeam) {   // a guest asks for a side
      Known *k = FindKnown(tp.name);
      if (!g_joinIp && k && k->a.ip == from.ip && k->a.port == from.port && MemberNamed(tp.name)) WantedSide(tp.name) = tp.count & 1;
    } else if (g_joinIp && from.ip == g_joinIp && from.port == g_joinPort && tp.count <= 12 &&
               len == offsetof(TeamPacket, who) + tp.count * sizeof(tp.who[0])) {
      for (int i = 0; i < tp.count; ++i) {
        tp.who[i].name[63] = 0;
        if (uint8_t *m = MemberNamed(tp.who[i].name)) if (tp.who[i].slot < 12) SlotOf(m) = tp.who[i].slot;
      }
    }
    return 1;
  }
  Packet p = {};
  if (len > sizeof(p)) return 1;
  memcpy(&p, data, len);
  const Addr from = At<Addr>(host, 0x3A38);
  p.name[63] = 0;
  if (offsetof(Packet, who) + (size_t)p.count * sizeof(Who) != len) return 1;
  Learn(p.name, from);
  // a HELLO without a name is someone looking for rooms (the launcher, another game): only the host answers it
  if (p.type == kHello && (p.name[0] ? (g_joinIp || g_open) : (!g_joinIp && g_open && ((bool (*)())(g_exe + 0xDCEF0))())))
    Send(Racing() ? kBusy : kInfo, from);
  if ((p.type == kInfo || p.type == kBusy) && !g_joinIp && !g_open && p.name[0]) NoteRoom(p.name, from, p.count + 1, p.type == kBusy);
  for (int i = 0; (p.type == kInfo || p.type == kBusy) && i < p.count; ++i) {
    p.who[i].name[63] = 0;
    if (p.who[i].ip != from.ip || p.who[i].port != from.port) Learn(p.who[i].name, Addr{p.who[i].ip, p.who[i].port, 0});
  }
  if (p.type == kBusy && g_joinIp && from.ip == g_joinIp && from.port == g_joinPort) g_busy = true;
  if (p.type == kClose && g_joinIp && g_joinDone && from.ip == g_joinIp && from.port == g_joinPort) g_hostClosed = true;
  if (p.type == kInfo && g_joinIp && !g_joinDone && from.ip == g_joinIp && from.port == g_joinPort) {
    g_joinDone = true;
    // players are told apart by name: two profiles with the same one get a number
    char base[sizeof(g_name)];
    strcpy_s(base, g_name);
    // going back to the room just left, its list may still have our own old connection under our name
    const bool back = g_joinIp == g_leftIp && g_joinPort == g_leftPort;
    for (int n = 2; n < 32; ++n) {
      bool taken = strcmp(g_name, p.name) == 0;
      for (int i = 0; !back && i < p.count; ++i) taken |= strcmp(g_name, p.who[i].name) == 0;
      if (!taken) break;
      _snprintf_s(g_name, _TRUNCATE, "%.40s (%d)", base, n);
      g_rename = true;
    }
    Learn(p.name, from);   // not learned above when it had our name
    strcpy_s(g_joinName, p.name);
    strcpy_s(g_hostName, p.name);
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

// Host: sends the players away (each one goes back to a lobby of its own and keeps looking for this room).
static void CloseRoom() {
  if (g_joinIp || !g_open) return;
  g_open = false;
  log_line("[lan] room closed\r\n");
  if (!Host()) return;
  for (int i = 0; i < kSlots; ++i)
    if (uint8_t *peer = At<uint8_t *>(Slot(i), 0x48)) if (SlotState(i) == 4) Send(kClose, At<Addr>(peer, 0x24));
}

static void OpenRoom() {
  if (g_joinIp || g_open) return;
  g_open = true;
  log_line("[lan] room open\r\n");
}

// Guest state that belongs to one room: cleared when joining or leaving (both can happen with the game running).
static DWORD g_searchFrom = 0, g_searchWait = 30000;
static bool g_busyTold = false, g_entered = false;
static void ResetGuest() {
  g_joinDone = g_busy = g_busyTold = g_hostClosed = g_entered = false;
  g_joinName[0] = g_hostName[0] = 0;
  g_searchFrom = GetTickCount();
  g_searchWait = 30000;
}

// Guest: back to a lobby of its own.
static void LeaveRoom() {
  if (!g_joinIp) return;
  g_leftIp = g_joinIp;
  g_leftPort = g_joinPort;
  g_joinIp = 0;
  ResetGuest();
  log_line("[lan] left the room\r\n");
  if (Host() && Lobby()) OpenLobby();
}

// Becomes a guest of the room at that address: the pump asks it for its name and joins its lobby.
static void JoinRoom(uint32_t ip, uint16_t port) {
  CloseRoom();
  LeaveRoom();
  ResetGuest();
  g_joinIp = ip;
  g_joinPort = port;
  log_line("[lan] joining the room at %u.%u.%u.%u:%u\r\n", ip & 255, (ip >> 8) & 255, (ip >> 16) & 255, ip >> 24, port);
}

// "Who hosts a room here?": a HELLO without a name to this PC and to every network it is on.
static void ScanRooms() {
  static std::vector<uint32_t> targets;
  static DWORD listed = 0;
  if (!listed || GetTickCount() - listed > 30000) {
    listed = GetTickCount();
    targets = {0x0100007F, 0xFFFFFFFF};
    static IP_ADAPTER_INFO a[32];
    ULONG size = sizeof(a);
    static const HMODULE ip = LoadLibraryW(L"iphlpapi.dll");
    typedef ULONG(WINAPI * AdaptersFn)(IP_ADAPTER_INFO *, ULONG *);
    static const AdaptersFn adapters = ip ? (AdaptersFn)GetProcAddress(ip, "GetAdaptersInfo") : nullptr;
    if (adapters && adapters(a, &size) == NO_ERROR)
      for (IP_ADAPTER_INFO *p = a; p; p = p->Next) {
        uint16_t ignored = 0;
        const uint32_t ip = ParseIp(p->IpAddressList.IpAddress.String, &ignored);
        const uint32_t mask = ParseIp(p->IpAddressList.IpMask.String, &ignored);
        if (ip && mask) targets.push_back(ip | ~mask);
      }
  }
  Packet p = {};
  p.magic = kMagic; p.type = kHello;
  g_scanAt = GetTickCount();
  for (uint32_t ip : targets)
    for (uint16_t port = 1337; port < 1340; ++port) SendBytes(&p, offsetof(Packet, who), Addr{ip, port, 0});
}

static bool InLobby(const char *name) {
  uint8_t *lobby = Lobby();
  const uint32_t count = At<uint32_t>(lobby, 0x5C28);
  for (uint32_t i = 0; i < count && i < 12; ++i)
    if (strcmp((char *)At<uint8_t *>(lobby, 0x5BC0 + i * 8) + 0x5F0, name) == 0) return true;
  return false;
}

// Notices: a card in the corner (overlay.inc). With the cards turned off, the game's own dialog, one at a time, in
// the menus (those of a race wait until it ends; the game's chat feed, exe+0x3E91F0, is drawn in neither).
static std::vector<std::string> g_notices;
static bool g_noticeOpen = false;
static void __cdecl NoticeClosed(void *, void *, int) { g_noticeOpen = false; }

static std::wstring Wide(const char *s) {
  wchar_t w[160] = {};
  if (s) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, 159);
  return w;
}
// "always": the answer to something this player just asked for, shown even with the notices turned off.
static void Notice(const char *key, const char *arg, bool always = false) {
  const char *fmt = gfxopt::HookLocalise(key);
  if (!fmt) return;
  char text[160];
  _snprintf_s(text, _TRUNCATE, fmt, arg);
  log_line("[lan] notice: %s\r\n", text);
  if (overlay::Toast(Wide(text), always)) return;   // a small pill in the corner; nothing to confirm
  g_notices.push_back(text);   // no overlay drawing: the game's dialog
}

static void ShowNotices() {
  if (Racing()) { g_noticeOpen = false; return; }
  if (g_notices.empty() || g_noticeOpen || !mainmenu::g_seen) return;
  static char keys[4][192];   // the dialog before may still be drawing its text while it closes
  static int set = 0;
  set = (set + 1) % 4;
  _snprintf_s(keys[set], _TRUNCATE, "ID_RL_TX_%s", g_notices.front().c_str());
  if (!lang::ShowGameDialog("ID_RL_TX_ONLINE", keys[set], lang::kOkButton, 1, &NoticeClosed)) return;
  g_noticeOpen = true;
  g_notices.erase(g_notices.begin());
}

// ---- "Copy my IP" (online_card.inc) ----------------------------------------------------------------------------
// The host's address as the internet sees it, for a friend to type in the launcher. Asked of a public STUN server,
// and only when the player picks the button. It goes to the clipboard and nowhere else: not on screen (streams)
// and not in the log (logs get attached to bug reports).
static volatile LONG g_copyState = 0;   // 0 idle, 1 asking, 2 copied, 3 failed
static char g_copied[32] = {};          // what we put on the clipboard: not a room to join

static bool PublicIp(uint8_t ip[4]) {
  // Winsock is the game's (loaded and started); declared here, as for sendto: the bridge does not include its headers
  typedef uintptr_t (__stdcall *SocketFn)(int, int, int);
  typedef int (__stdcall *CloseFn)(uintptr_t);
  typedef int (__stdcall *OptionFn)(uintptr_t, int, int, const char *, int);
  typedef int (__stdcall *RecvFn)(uintptr_t, char *, int, int, void *, int *);
  struct HostEnt { char *name, **aliases; short family, length; char **addresses; };
  typedef const HostEnt *(__stdcall *LookupFn)(const char *);
  HMODULE ws = GetModuleHandleA("ws2_32.dll");
  if (!ws) return false;
  const auto open = (SocketFn)GetProcAddress(ws, "socket");
  const auto close = (CloseFn)GetProcAddress(ws, "closesocket");
  const auto option = (OptionFn)GetProcAddress(ws, "setsockopt");
  const auto send = (SendToFn)GetProcAddress(ws, "sendto");
  const auto receive = (RecvFn)GetProcAddress(ws, "recvfrom");
  const auto lookup = (LookupFn)GetProcAddress(ws, "gethostbyname");
  if (!open || !close || !option || !send || !receive || !lookup) return false;
  const uintptr_t s = open(2 /* AF_INET */, 2 /* SOCK_DGRAM */, 17 /* UDP */);
  if (s == ~(uintptr_t)0) return false;
  const DWORD wait = 1500;
  option(s, 0xFFFF /* SOL_SOCKET */, 0x1006 /* SO_RCVTIMEO */, (const char *)&wait, sizeof(wait));
  static const struct { const char *name; uint16_t port; } kServers[] = {{"stun.l.google.com", 19302}, {"stun.cloudflare.com", 3478}};
  static const uint8_t kCookie[4] = {0x21, 0x12, 0xA4, 0x42};
  bool found = false;
  for (int k = 0; k < 4 && !found; ++k) {
    const HostEnt *host = lookup(kServers[k % 2].name);
    if (!host || host->family != 2 || !host->addresses[0]) continue;
    struct { uint16_t family, port; uint32_t ip; uint64_t zero; } to = {2, _byteswap_ushort(kServers[k % 2].port), 0, 0};
    memcpy(&to.ip, host->addresses[0], 4);
    uint8_t ask[20] = {0, 1};   // binding request, no attributes
    memcpy(ask + 4, kCookie, 4);
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    memcpy(ask + 8, &q.QuadPart, 8);
    const DWORD pid = GetCurrentProcessId();
    memcpy(ask + 16, &pid, 4);
    send(s, (const char *)ask, sizeof(ask), 0, &to, sizeof(to));
    uint8_t r[512];
    const int n = receive(s, (char *)r, sizeof(r), 0, nullptr, nullptr);
    if (n < 20 || r[0] != 1 || r[1] != 1 || memcmp(r + 4, ask + 4, 16)) continue;
    for (int at = 20; at + 4 <= n && !found;) {
      const int type = r[at] << 8 | r[at + 1], len = r[at + 2] << 8 | r[at + 3];
      const uint8_t *v = r + at + 4;
      if (at + 4 + len > n) break;
      if ((type == 0x0020 || type == 0x0001) && len >= 8 && v[1] == 1) {   // (XOR-)MAPPED-ADDRESS, IPv4
        for (int i = 0; i < 4; ++i) ip[i] = v[4 + i] ^ (type == 0x0020 ? kCookie[i] : 0);
        found = true;
      }
      at += 4 + (len + 3) / 4 * 4;
    }
  }
  close(s);
  return found;
}

static bool ToClipboard(const wchar_t *text) {
  // SetClipboardData needs an owner window: one of our own, for this thread, never shown
  HWND owner = CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
  if (!owner) return false;
  bool done = false;
  for (int i = 0; i < 10 && !done; ++i, Sleep(30)) {
    if (!OpenClipboard(owner)) continue;
    const size_t bytes = (wcslen(text) + 1) * sizeof(wchar_t);
    if (HGLOBAL m = EmptyClipboard() ? GlobalAlloc(GMEM_MOVEABLE, bytes) : nullptr) {
      memcpy(GlobalLock(m), text, bytes);
      GlobalUnlock(m);
      done = SetClipboardData(CF_UNICODETEXT, m) != nullptr;
      if (!done) GlobalFree(m);
    }
    CloseClipboard();
  }
  DestroyWindow(owner);
  return done;
}

static DWORD WINAPI CopyThread(LPVOID param) {
  const uint32_t port = (uint32_t)(uintptr_t)param;
  uint8_t ip[4] = {};
  wchar_t text[32] = {};
  bool ok = PublicIp(ip);
  if (ok) {
    _snwprintf_s(text, _TRUNCATE, port == 1337 ? L"%u.%u.%u.%u" : L"%u.%u.%u.%u:%u", ip[0], ip[1], ip[2], ip[3], port);
    _snprintf_s(g_copied, _TRUNCATE, "%ls", text);
    ok = ToClipboard(text);
  }
  InterlockedExchange(&g_copyState, ok ? 2 : 3);
  return 0;
}

static void CopyPublicAddress() {
  if (InterlockedCompareExchange(&g_copyState, 1, 0) != 0) return;
  const uint32_t port = At<uint32_t>(g_exe, 0x1536300);
  if (HANDLE t = CreateThread(nullptr, 0, CopyThread, (LPVOID)(uintptr_t)port, 0, nullptr)) CloseHandle(t);
  else InterlockedExchange(&g_copyState, 3);
}

static void CopyDone() {   // on the game's thread, where the notices live
  const LONG state = g_copyState;
  if (state < 2) return;
  InterlockedExchange(&g_copyState, 0);
  Notice(state == 2 ? "ID_RL_LAN_COPIED" : "ID_RL_LAN_NOIP", "", true);
}

// The other side, for "Join by the copied IP": the clipboard counts only when it holds a bare ip[:port].
static bool CopiedAddress(uint32_t *ip, uint16_t *port) {
  char s[32] = {};
  if (!OpenClipboard(nullptr)) return false;
  if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
    const size_t n = GlobalSize(h) / sizeof(wchar_t);
    if (const wchar_t *w = (const wchar_t *)GlobalLock(h)) {
      size_t i = 0, k = 0;
      while (i < n && (w[i] == ' ' || w[i] == '\t' || w[i] == '\r' || w[i] == '\n')) ++i;
      for (; i < n && k < sizeof(s) - 1 && ((w[i] >= '0' && w[i] <= '9') || w[i] == '.' || w[i] == ':'); ++i) s[k++] = (char)w[i];
      while (i < n && (w[i] == ' ' || w[i] == '\t' || w[i] == '\r' || w[i] == '\n')) ++i;
      if (i < n && w[i]) s[0] = 0;   // something else around it
      GlobalUnlock(h);
    }
  }
  CloseClipboard();
  if (!s[0] || strcmp(s, g_copied) == 0) return false;
  *port = 1337;
  *ip = ParseIp(s, port);
  return *ip != 0 && *port != 0;
}

// Tells who joined and who left.
static void NoticeMembers() {
  static char was[12][64] = {};
  static char sided[12][64] = {};
  static int sides[12] = {};
  uint8_t *lobby = Lobby();
  char now[12][64] = {};
  const uint32_t count = min(At<uint32_t>(lobby, 0x5C28), 12u);
  for (uint32_t i = 0; i < count; ++i) strncpy_s(now[i], (char *)At<uint8_t *>(lobby, 0x5BC0 + i * 8) + 0x5F0, _TRUNCATE);
  auto has = [](char (&list)[12][64], const char *n) { for (auto &l : list) if (strcmp(l, n) == 0) return true; return false; };
  if (!count || !has(now, g_name)) return;   // between two lobbies
  if (g_joinIp && !g_entered && strcmp(now[0], g_name)) {   // our own arrival: the others were already there
    g_entered = true;
    Notice("ID_RL_LAN_ENTERED", now[0]);
    memcpy(was, now, sizeof(was));
  }
  for (auto &n : now) if (n[0] && strcmp(n, g_name) && !has(was, n)) Notice("ID_RL_LAN_JOINED", n);
  for (auto &n : was) if (n[0] && strcmp(n, g_name) && !has(now, n)) Notice("ID_RL_LAN_LEFT", n);
  memcpy(was, now, sizeof(was));
  int side[12] = {};
  for (uint32_t i = 0; i < count; ++i) {
    side[i] = SlotOf(Member(i)) >= 6;
    for (int j = 0; j < 12; ++j)
      if (now[i][0] && strcmp(sided[j], now[i]) == 0 && sides[j] != side[i])
        Notice(side[i] ? "ID_RL_LAN_TEAM2" : "ID_RL_LAN_TEAM1", now[i]);
  }
  memcpy(sided, now, sizeof(sided));
  memcpy(sides, side, sizeof(sides));
}

// The strip at the top of the menus (overlay.inc): who is in the room. Not in an event.
static int Band(int ms) { return ms < 0 ? ms : ms / 4 * 4 + (ms % 4 > 1 ? 2 : 0); }   // steady numbers: no redraw for a jitter of 1 ms

static void ShowRoom() {
  overlay::Room room;
  uint8_t *lobby = Lobby();
  const uint32_t count = min(At<uint32_t>(lobby, 0x5C28), 12u);
  if (Racing()) {   // in an event: the worst signal to the others, in a corner
    int worst = -1;
    for (uint32_t i = 0; i < count; ++i) {
      const char *n = (char *)At<uint8_t *>(lobby, 0x5BC0 + i * 8) + 0x5F0;
      if (strcmp(n, g_name)) worst = max(worst, PingOf(n));
    }
    if (count > 1 && worst >= 0) {
      room.pill = true;
      room.pillPing = Band(worst);
      room.pingText = std::to_wstring(Band(worst)) + L" ms";
    }
  } else if (g_joinIp || g_open) {
    const bool in = !g_joinIp || (g_joinDone && count > 1 && InLobby(g_hostName));
    wchar_t head[64] = {};
    if (in) _snwprintf_s(head, _TRUNCATE, L"%ls (%u/12)", Wide(gfxopt::HookLocalise("ID_RL_ROOM_PLAYERS")).c_str(), max(count, 1u));
    else {
      _snwprintf_s(head, _TRUNCATE, L"%ls", Wide(gfxopt::HookLocalise("ID_RL_ROOM_TITLE")).c_str());
      room.note = Wide(gfxopt::HookLocalise("ID_RL_ROOM_SEARCH"));
    }
    room.head = head;
    if (in) if (uint8_t *self = MemberNamed(g_name))
      room.note = Wide(gfxopt::HookLocalise(SlotOf(self) >= 6 ? "ID_RL_ROOM_TEAM2" : "ID_RL_ROOM_TEAM1"));
  }
  // The strip is a notice, not a fixture: shown for a while after it changes, and all the time on the Play screen.
  static std::wstring told;
  static DWORD toldAt = 0;
  const DWORD now = GetTickCount();
  const std::wstring says = room.head + L"|" + room.note;
  if (says != told) { told = says; toldAt = now; }
  if (now - toldAt > 8000 && now - g_browseAt > 500) { room.head.clear(); room.note.clear(); }
  overlay::SetRoom(room);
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
  // The room opens at the main menu: the sign-in of the title screen ("Economia offline") drops whoever was in a
  // room opened before it.
  if (!host || !Lobby() || !mainmenu::g_seen) { g_truePump(handler); return; }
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
  if (!g_searchFrom) g_searchFrom = now;
  if (!g_joinIp && !g_open && now - g_browseAt < 500 && now - g_scanAt > 1500) ScanRooms();
  if (g_busy && !g_joinDone) {
    g_busy = false;
    g_searchFrom = now;
    if (!g_busyTold) Notice("ID_RL_LAN_BUSY", "", true);
    g_busyTold = true;
  }
  if (g_joinIp && !g_joinDone && now - g_searchFrom > g_searchWait) {
    g_searchFrom = now;
    g_searchWait = 300000;   // a dialog: not over and over
    char at[32];
    _snprintf_s(at, _TRUNCATE, "%u.%u.%u.%u", g_joinIp & 255, (g_joinIp >> 8) & 255, (g_joinIp >> 16) & 255, g_joinIp >> 24);
    Notice("ID_RL_LAN_SEARCH", at, true);
  }
  // Guest: when the host is gone (it closed the room, or the game left it: backing out of the Custom game page
  // does that) it goes back to a lobby of its own and looks for the room again.
  static DWORD alone = 0;
  const bool gone = g_joinIp && g_joinDone && !g_joinName[0] && !Racing() && !InLobby(g_hostName);
  if (!gone) alone = 0;
  else if (!alone) alone = now;
  if (g_hostClosed || (gone && now - alone > 8000)) {
    log_line("[lan] %s: looking for the room again\r\n", g_hostClosed ? "the host closed the room" : "the host is gone");
    g_hostClosed = false;
    g_joinDone = false;
    alone = 0;
    g_searchFrom = now;
    g_searchWait = 300000;
    OpenLobby();
  }
  static DWORD lastHello = 0;
  if (now - lastHello > 1000) {
    lastHello = now;
    if (g_joinIp && !g_joinDone) Send(kHello, Addr{g_joinIp, g_joinPort, 0});
    for (int i = 0; i < kSlots; ++i)   // keeps every player told about the others (and any NAT mapping open)
      if (uint8_t *peer = At<uint8_t *>(Slot(i), 0x48)) if (SlotState(i) == 4) {
        if (!g_joinIp && !g_open) { Send(kClose, At<Addr>(peer, 0x24)); continue; }   // or the guest comes back
        Send(kInfo, At<Addr>(peer, 0x24));
        SendRecord(At<Addr>(peer, 0x24));
        PingPacket pp = {};
        pp.magic = kMagic; pp.type = kPing; pp.stamp = Stamp();
        strncpy_s(pp.name, g_name, _TRUNCATE);
        SendBytes(&pp, sizeof(pp), At<Addr>(peer, 0x24));
      }
    if (!g_joinIp && g_open && !Racing()) SendTeams();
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
  Teams();
  ApplyRecords();
  NoticeMembers();
  CopyDone();
  ShowNotices();
  ShowRoom();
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
// ---- the setup page's two team lists ------------------------------------------------------------------------
// exe+0x360F30 fills one row (row 0..5 of the left or right list, so slot = row, +6 on the right). It knows real
// players only from an online-service session: here it shows the local profile and bots. While the room is ours the
// members are written over it by slot and the other places are hidden.
typedef void *(*PFN_Row)(uint8_t *, uint8_t *, int);
static PFN_Row g_trueRow = nullptr;

static void *HookRow(uint8_t *page, uint8_t *row, int index) {
  void *result = g_trueRow(page, row, index);
  if (index < 0 || index > 5) return result;
  const bool right = At<void *>(row, 0x20) != At<void *>(page, 0x338);
  const int slot = index + (right ? 6 : 0);
  static uint8_t *written[12] = {};   // rows whose level badge we set: cleared when the place empties
  static uint8_t *hidden[12] = {};    // rows of empty places we hid: shown again once the room is not ours
  auto child = [row](const char *n) { return ((uint8_t * (*)(uint8_t *, const char *, uint8_t, uint8_t))(g_exe + 0x1DBC50))(row, n, 1, 1); };
  auto show = [](uint8_t *el, bool on) { if (el) ((void (*)(uint8_t *, uint8_t))(g_exe + 0x1EF270))(el, on); };
  // the host's room, or the one a guest is inside of (it sees the same page)
  const bool ours = g_joinIp ? g_joinDone && InLobby(g_hostName) : g_open;
  uint8_t *self = ours && Lobby() ? MemberNamed(g_name) : nullptr;
  if (!self) {
    if (hidden[slot] == row) { show(row, true); hidden[slot] = nullptr; }
    return result;
  }
  uint8_t *member = nullptr;
  for (uint32_t i = 0, n = Members(); i < n; ++i)
    if (SlotOf(Member(i)) == slot) member = Member(i);
  const bool first = !right && !index;   // where the game always draws the local player
  if (member) hidden[slot] = nullptr;
  if (member == self && first) { show(row, true); return result; }
  auto level = [&](const uint8_t *record) {
    if (uint8_t *panel = child("PlayerLevelPanel"))
      ((void (*)(uint8_t *, const uint8_t *, uint8_t, uint8_t))(g_exe + 0x37AEF0))(panel, record, 0, 1);
  };
  static const uint8_t blank[kRecordSize] = {};
  uint8_t *name = child("txt_playerName"), *icon = child("shader_nameplate");
  if (!member) {
    if (written[slot] == row) { level(blank); written[slot] = nullptr; }
    show(row, false);
    hidden[slot] = row;
    return result;
  }
  const uint8_t *record = member == self && LocalRecord() ? LocalRecord() : member + 0x638;   // our own member has no copy
  const uint32_t character = *(const uint32_t *)(record + 0x100);
  if (name) ((void (*)(uint8_t *, const char *))(g_exe + 0x1EFEF0))(name, (const char *)member + 0x5F0);
  if (character != 0xFFFFFFFF && icon) {
    void *entry = ((void *(*)(uint32_t))(g_exe + 0x2DA3E0))(character);
    uint8_t image[0x800];
    ((void (*)(void *))(g_exe + 0x2D4EA0))(image);
    ((void (*)(void *, void *))(g_exe + 0x34CB20))(image, entry);
    ((void (*)(uint8_t *, void *))(g_exe + 0x376DB0))(icon, image);
    ((void (*)(void *))(g_exe + 0x2D5BC0))(image);
  }
  level(record);
  written[slot] = row;
  show(child("PanelBlackAi"), false);
  show(row, true);
  return result;
}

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
  g_active = true;
  static const uint8_t kRow[] = {0x40, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81, 0xEC, 0x90, 0x06, 0x00, 0x00};
  if (!mouse::HookAt(exe + 0x360F30, kRow, sizeof(kRow), (void *)&HookRow, (void **)&g_trueRow))
    log_line("[lan] WARNING: unexpected team list code; it shows bots only\r\n");
  // the game updates the lobby only while it is signed in online (exe+0x2FA50F): always in LAN mode
  static const uint8_t kGate[] = {0x83, 0xF8, 0x01, 0x75, 0x1E, 0x41, 0x80, 0xBE, 0x80, 0x20, 0x00, 0x00, 0x00, 0x74, 0x14};
  static const uint8_t kNop2[] = {0x90, 0x90};
  uint8_t *gate = exe + 0x2FA51D;
  if (memcmp(gate, kGate, sizeof(kGate)) == 0 && gfxopt::WriteCode(gate + 3, kNop2, 2) && gfxopt::WriteCode(gate + 13, kNop2, 2))
    log_line("[lan] lobby runs without the online service\r\n");
  else log_line("[lan] WARNING: unexpected lobby update code\r\n");
  // The sign-in (with "Economia offline" on, gs_local.inc) renames the network player to the account id
  // (exe+0x236236, the only caller of exe+0x8A9D0). Players are told apart by name here, so that dropped
  // everyone from the room: the profile name set by OpenLobby stays.
  uint8_t *rename = exe + 0x236236;
  static const uint8_t kNop5[] = {0x90, 0x90, 0x90, 0x90, 0x90};
  if (rename[0] == 0xE8 && rename + 5 + *(int32_t *)(rename + 1) == exe + 0x8A9D0 && gfxopt::WriteCode(rename, kNop5, 5))
    log_line("[lan] the sign-in keeps the player name\r\n");
  else log_line("[lan] WARNING: unexpected sign-in code; the room may drop with the offline economy\r\n");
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

// R3 or F7: the other team (called by PollInput on the press).
static void LanTeamToggle() { InterlockedExchange(&lan::g_toggle, 1); }
