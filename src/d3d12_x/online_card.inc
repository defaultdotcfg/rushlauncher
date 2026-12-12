// The Play screen's "Ranked" card (its servers are gone) becomes "Online" while the player-to-player mode is on
// (lan.inc). It opens the Custom game page, where the room's event is set up; a guest is told that the host starts.
//
//   PlayPage vtable (exe+0x1435D00): +0x18 update, +0x20 open, +0x30 event. Only those three pointers are replaced.
//   page+0x318 Ranked card, +0x328 Custom card; element flags at +0xE8, bit 4 = the pad can focus it
//   (the game sets it at exe+0x3B57A0). page+0x348 = the description text under the cards.
//   event handler: [info+0x60] names the card; 3 = confirm, 7 = the card's information screen.
//   The card ids are the globals exe+0x1816EA0 (Ranked) and exe+0x18163F8 (Custom).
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

// The game redoes the card's state when the page opens and when the connection changes: ours goes on top, every frame.
static void Dress(uint8_t *page) {
  uint8_t *card = *(uint8_t **)(page + 0x318), *custom = *(uint8_t **)(page + 0x328);
  if (!card || !custom) return;
  uint32_t &flags = *(uint32_t *)(card + 0xE8);
  flags = (flags & ~0x10u) | (*(uint32_t *)(custom + 0xE8) & 0x10u);   // focusable whenever Custom game is
  uint8_t *root = (*(uint8_t * (**)(uint8_t *))(*(uint8_t **)page + 8))(page);
  Hide(Child(root, "ComingSoon"));
  Hide(Child(root, "NoRankImage"));
  Hide(Child(card, "OfflineDetailsPanel"));   // "unavailable offline", without "Economia offline"
}

static uint64_t Update(uint8_t *page, void *a, void *b, void *c) {
  const uint64_t r = g_update(page, a, b, c);
  Dress(page);
  return r;
}

static uint64_t Open(uint8_t *page, uint64_t a, void *b, void *c) {
  gfxopt::g_onlineEntry = false;
  const uint64_t r = g_open(page, a, b, c);
  Dress(page);
  return r;
}

static void __cdecl GuestClosed(void *, void *, int) {}

static uint64_t Event(uint8_t *page, uint8_t *info, int event, int index) {
  uint64_t &widget = *(uint64_t *)(info + 0x60);
  const uint64_t ranked = *(uint64_t *)(g_exe + 0x1816EA0);
  if (widget != ranked) {
    if (event == 3) {
      gfxopt::g_onlineEntry = false;
      // Superstar, Custom game and Training are for one player: nobody is taken along
      if (widget == *(uint64_t *)(g_exe + 0x18172B0) || widget == *(uint64_t *)(g_exe + 0x18163F8) ||
          widget == *(uint64_t *)(g_exe + 0x1816310))
        lan::CloseRoom();
    }
    return g_event(page, info, event, index);
  }
  if (event == 3 && lan::g_joinIp) {   // a guest: the host sets the event up and starts it
    ((void (*)())(g_exe + 0x1D7340))();   // the confirm sound
    lang::ShowGameDialog("ID_RL_ONLINE_TITLE", "ID_RL_ONLINE_GUEST", lang::kOkButton, 1, &GuestClosed);
    return 0;
  }
  if (event == 3 || event == 7) {   // as the Custom card: its page, or its information screen
    if (event == 3) {
      gfxopt::g_onlineEntry = true;
      lan::OpenRoom();
    }
    widget = *(uint64_t *)(g_exe + 0x18163F8);
    const uint64_t r = g_event(page, info, event, index);
    widget = ranked;
    return r;
  }
  const uint64_t r = g_event(page, info, event, index);
  if (void *desc = *(void **)(page + 0x348))
    ((void (*)(void *, const char *))(g_exe + 0x1EFE90))(desc, "ID_RL_ONLINE_DESC");
  return r;
}

static void Install(uint8_t *exe) {
  g_exe = exe;
  uint8_t **vtable = (uint8_t **)(exe + 0x1435D00);
  if (vtable[3] != exe + 0x3A3120 || vtable[4] != exe + 0x3671A0 || vtable[6] != exe + 0x3716B0) {
    log_line("[online] WARNING: unexpected Play screen code; the Online card is not added\r\n");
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
  log_line("[online] Play screen: the Ranked card is %s\r\n", ok ? "Online" : "UNCHANGED (patch failed)");
}

}  // namespace onlinecard
