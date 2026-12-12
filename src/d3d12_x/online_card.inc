// The Play screen's "Quick play" card (its matchmaking servers are gone) opens the player-to-player rooms while
// that mode is on (lan.inc): create one, join one found on the local network, or join by an IP copied
// from a friend's message. The host sets the event up on the
// Custom game page and starts it; a guest waits in the menus.
//
//   PlayPage vtable (exe+0x1435D00): +0x18 update, +0x20 open, +0x30 event. Only those three pointers are replaced.
//   page+0x320 Quick play card, +0x328 Custom card; element flags at +0xE8, bit 4 = the pad can focus it
//   (the game sets it at exe+0x3B57A0). page+0x348 = the description text under the cards.
//   event handler: [info+0x60] names the card; 3 = confirm, 7 = the card's information screen.
//   The card ids are the globals exe+0x1817A88 (Quick play) and exe+0x18163F8 (Custom).
namespace onlinecard {

static uint8_t *g_exe = nullptr;
typedef uint64_t (*PFN_Update)(uint8_t *, void *, void *, void *);
typedef uint64_t (*PFN_Open)(uint8_t *, uint64_t, void *, void *);
typedef uint64_t (*PFN_Event)(uint8_t *, uint8_t *, int, int);
static PFN_Update g_update = nullptr;
static PFN_Open g_open = nullptr;
static PFN_Event g_event = nullptr;

static uint8_t *Child(uint8_t *parent, const char *name) {
  return parent ? ((uint8_t * (*)(uint8_t *, const char *, uint8_t, uint8_t))(g_exe + 0x1DBC50))(parent, name, 1, 1) : nullptr;
}
static void Hide(uint8_t *el) {
  if (el) ((void (*)(uint8_t *, uint8_t))(g_exe + 0x1EF270))(el, 0);
}
static void ConfirmSound() { ((void (*)())(g_exe + 0x1D7340))(); }

// The game redoes the card's state when the page opens and when the connection changes: ours goes on top, every frame.
static void Dress(uint8_t *page) {
  uint8_t *card = *(uint8_t **)(page + 0x320), *custom = *(uint8_t **)(page + 0x328);
  if (!card || !custom) return;
  uint32_t &flags = *(uint32_t *)(card + 0xE8);
  flags = (flags & ~0x10u) | (*(uint32_t *)(custom + 0xE8) & 0x10u);   // focusable whenever Custom game is
  Hide(Child(card, "OfflineDetailsPanel"));   // "unavailable offline", without "Economia offline"
}

// ---- the menu: the game's dialog box -------------------------------------------------------------------------
enum Action { kNone, kShow, kCreate, kCopy, kPaste, kClose, kLeave, kSetUp, kJoin };
static const int kShown = 3;   // rooms with a button
// The dialog draws from these pointers until its closing animation ends, after the button was already answered:
// a menu opened right then must not touch them. Fixed buffers, a different set each time.
static const int kSets = 4;
static char g_text[kSets][256], g_btn[kSets][kShown + 4][160];
static const char *g_keys[kSets][kShown + 4];
static int g_set = 0;
static Action g_actions[kShown + 4];
static lan::RoomInfo g_targets[kShown];
static int g_count = 0;
static Action g_next = kNone;   // what was picked; done on the next frame of the page
static lan::RoomInfo g_picked = {};
static uint32_t g_pasteIp = 0;   // the address found on the clipboard when the menu opened
static uint16_t g_pastePort = 0;
static bool g_follow = false;   // joining: once inside, go on to the host's event screen

static bool InRoom() { return lan::g_joinIp && lan::g_joinDone && lan::g_hostName[0] && lan::InLobby(lan::g_hostName); }

static std::string Format(const char *key, const char *arg) {
  const char *fmt = gfxopt::HookLocalise(key);
  char s[200] = {};
  _snprintf_s(s, _TRUNCATE, fmt ? fmt : "%s", arg);
  return s;
}
static void Add(Action what, const std::string &key) {
  g_actions[g_count] = what;
  _snprintf_s(g_btn[g_set][g_count], _TRUNCATE, "%s", key.c_str());
  g_keys[g_set][g_count] = g_btn[g_set][g_count];
  ++g_count;
}

static void __cdecl Picked(void *, void *, int button) {
  if (button < 0 || button >= g_count) return;
  g_next = g_actions[button];
  if (g_next == kJoin) g_picked = g_targets[button];
}

static void ShowMenu() {
  g_count = 0;
  g_set = (g_set + 1) % kSets;
  std::string text;
  if (lan::g_joinIp) {
    text = lan::g_joinDone && lan::g_hostName[0] ? Format("ID_RL_QUICK_IN", lan::g_hostName)
                                                 : Format("ID_RL_ROOM_SEARCH", "");
    Add(kLeave, "ID_RL_QUICK_LEAVE");
  } else if (lan::g_open) {
    text = Format("ID_RL_QUICK_HOSTING", "");
    Add(kSetUp, "ID_RL_QUICK_SETUP");
    Add(kCopy, "ID_RL_QUICK_COPY");
    Add(kClose, "ID_RL_QUICK_CLOSE");
  } else {
    const std::vector<lan::RoomInfo> rooms = lan::Rooms();
    for (const lan::RoomInfo &r : rooms) {
      if (g_count == kShown) break;
      char extra[64];
      if (r.busy) _snprintf_s(extra, _TRUNCATE, " (%d/12, %s)", r.players, Format("ID_RL_QUICK_RACING", "").c_str());
      else if (r.ms >= 0) _snprintf_s(extra, _TRUNCATE, " (%d/12, %d ms)", r.players, r.ms);
      else _snprintf_s(extra, _TRUNCATE, " (%d/12)", r.players);
      g_targets[g_count] = r;
      Add(kJoin, "ID_RL_PN_" + Format("ID_RL_QUICK_JOIN", r.name) + extra);
    }
    char n[16];
    _snprintf_s(n, _TRUNCATE, "%d", (int)rooms.size());
    text = rooms.empty() ? Format("ID_RL_QUICK_NONE", "") : Format("ID_RL_QUICK_FOUND", n);
    if (lan::CopiedAddress(&g_pasteIp, &g_pastePort)) Add(kPaste, "ID_RL_QUICK_PASTE");
    Add(kCreate, "ID_RL_QUICK_CREATE");
    Add(kShow, "ID_RL_QUICK_REFRESH");
  }
  Add(kNone, "ID_CANCEL");   // B / back answers with this one
  _snprintf_s(g_text[g_set], _TRUNCATE, "ID_RL_TX_%s", text.c_str());
  if (!lang::ShowGameDialog("ID_RL_ONLINE_TITLE", g_text[g_set], g_keys[g_set], g_count, &Picked, 0))
    log_line("[online] WARNING: no free dialog request; the rooms menu is not shown\r\n");
}

// As confirming the Custom card: its page, titled "Online".
static void SetUpPage(uint8_t *page) {
  gfxopt::g_onlineEntry = true;
  page[0x368] = 0;
  ((void (*)(int, void *, void *))(g_exe + 0x1E5660))(1, g_exe + 0xF106D0, nullptr);   // "CustomGamePage"
  ConfirmSound();
}

static void Do(uint8_t *page, Action what) {
  switch (what) {
    case kShow: ShowMenu(); break;
    case kCreate: lan::OpenRoom(); ShowMenu(); break;   // now as its host: set up, copy the IP, close
    case kCopy: lan::CopyPublicAddress(); ShowMenu(); break;
    case kSetUp: SetUpPage(page); break;
    case kPaste: lan::JoinRoom(g_pasteIp, g_pastePort); g_follow = true; break;
    case kClose: lan::CloseRoom(); break;
    case kLeave: lan::LeaveRoom(); break;
    case kJoin: lan::JoinRoom(g_picked.ip, g_picked.port); g_follow = true; break;
    default: break;
  }
}

static uint64_t Update(uint8_t *page, void *a, void *b, void *c) {
  const uint64_t r = g_update(page, a, b, c);
  Dress(page);
  lan::g_browseAt = GetTickCount();
  if (g_next != kNone) {
    const Action what = g_next;
    g_next = kNone;
    Do(page, what);
  }
  if (g_follow && InRoom()) {
    g_follow = false;
    SetUpPage(page);
  }
  return r;
}

static uint64_t Open(uint8_t *page, uint64_t a, void *b, void *c) {
  gfxopt::g_onlineEntry = false;
  g_next = kNone;
  g_follow = false;   // the Play screen was left and opened again: not dragged anywhere
  const uint64_t r = g_open(page, a, b, c);
  Dress(page);
  return r;
}

static uint64_t Event(uint8_t *page, uint8_t *info, int event, int index) {
  const uint64_t widget = *(uint64_t *)(info + 0x60);
  if (widget != *(uint64_t *)(g_exe + 0x1817A88)) {
    if (event == 3) {
      gfxopt::g_onlineEntry = false;
      // Superstar, Custom game and Training are for one player: nobody is taken along
      if (widget == *(uint64_t *)(g_exe + 0x18172B0) || widget == *(uint64_t *)(g_exe + 0x18163F8) ||
          widget == *(uint64_t *)(g_exe + 0x1816310)) {
        lan::CloseRoom();
        lan::LeaveRoom();
      }
    }
    return g_event(page, info, event, index);
  }
  if (event == 3) {
    ConfirmSound();
    if (InRoom()) g_next = kSetUp;   // already in: the card is the way back to the room
    else ShowMenu();
    return 0;
  }
  const uint64_t r = g_event(page, info, event, index);
  if (void *desc = *(void **)(page + 0x348))
    ((void (*)(void *, const char *))(g_exe + 0x1EFE90))(desc, "ID_RL_QUICK_DESC");
  return r;
}

// The event screen, seen by a guest: it shows the room, but only the host starts (a guest confirming would load a
// match of its own that never begins).
static PFN_Event g_setupEvent = nullptr;
static uint64_t SetupEvent(uint8_t *page, uint8_t *info, int event, int index) {
  if (event == 3 && InRoom()) {
    lan::Notice("ID_RL_QUICK_IN", lan::g_hostName, true);
    return 0;
  }
  return g_setupEvent(page, info, event, index);
}

static void Install(uint8_t *exe) {
  g_exe = exe;
  uint8_t **vtable = (uint8_t **)(exe + 0x1435D00);
  if (vtable[3] != exe + 0x3A3120 || vtable[4] != exe + 0x3671A0 || vtable[6] != exe + 0x3716B0) {
    log_line("[online] WARNING: unexpected Play screen code; the rooms menu is not added\r\n");
    return;
  }
  g_update = (PFN_Update)vtable[3];
  g_open = (PFN_Open)vtable[4];
  g_event = (PFN_Event)vtable[6];
  void *update = (void *)&Update, *open = (void *)&Open, *event = (void *)&Event;
  const bool ok = gfxopt::WriteCode((uint8_t *)&vtable[3], &update, 8) && gfxopt::WriteCode((uint8_t *)&vtable[4], &open, 8) &&
                  gfxopt::WriteCode((uint8_t *)&vtable[6], &event, 8);
  gfxopt::g_onlineCard = ok;
  if (ok) lan::g_open = false;
  uint8_t **setup = (uint8_t **)(exe + 0x1436CF0);   // CustomGamePage
  if (ok && setup[6] == exe + 0x36EE60) {
    g_setupEvent = (PFN_Event)setup[6];
    void *guarded = (void *)&SetupEvent;
    if (!gfxopt::WriteCode((uint8_t *)&setup[6], &guarded, 8)) log_line("[online] WARNING: the event screen is not guarded for guests\r\n");
  } else if (ok) log_line("[online] WARNING: unexpected event screen code; a guest can press Play on it\r\n");
  log_line("[online] Play screen: Quick play %s\r\n", ok ? "opens the rooms menu" : "UNCHANGED (patch failed)");
}

}  // namespace onlinecard
