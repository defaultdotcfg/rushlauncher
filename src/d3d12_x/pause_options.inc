// Pause menu > SETTINGS with categories, like the main menu's options.
//
// Both option screens are the same class (SettingsPage): the main menu's, and the pause menu's
// "InGameSettingsPage" (ctor call exe+0x380F28). In a race the game hides the category list and shows one page,
// category 7, with the options that may change there; the graphics and playlist rows were at its end. Here the
// pause screen keeps its category list: the game's own in-race list (7), GRAPHICS (4) and, with a playlist
// loaded, PLAYLIST (9). How the game's code gets there:
//   - after the options are built (OnInit, vtable exe+0x1436250 slot 2) these categories move to the front of the
//     vector at page+0x2D8, and the count callback (exe+0x38CEA0; 1 entry in a race) returns how many they are;
//   - OnEnter (exe+0x369C00) focuses the category list (page+0x308) instead of the rows (page+0x310) and shows it;
//   - B on the rows (exe+0x3619E5) goes back to the category list, as in the main menu; B there closes the screen.
// Included by onrush_d3d12_x.cpp after music.inc.

namespace pauseopt {

static uint8_t *g_exe = nullptr;
static uint8_t *volatile g_page = nullptr;   // the pause menu's screen
static volatile LONG g_shown = 1;            // categories it lists
static const char *const kPageName = "ID_RL_PAUSE_GENERAL";

typedef uint8_t *(*PFN_Ctor)(void *self, void *a, const char *name, const char *panel);
static uint8_t *HookCtor(void *self, void *a, const char *name, const char *panel) {
  uint8_t *page = ((PFN_Ctor)(g_exe + 0x00348120))(self, a, name, (const char *)(g_exe + 0x00F1CED0));
  g_page = page;
  return page;
}

static void Arrange(uint8_t *page) {
  static const int32_t kOrder[] = {music::kCatPause, 4, music::kCatPlaylist};
  uint8_t *data = *(uint8_t **)(page + 0x2E0);
  const size_t n = *(size_t *)(page + 0x2E8) / 0x38;
  size_t at = 0;
  for (int32_t id : kOrder) {
    uint8_t *c = music::FindCategory(page, id);
    if (!c) continue;
    uint8_t tmp[0x38];
    memcpy(tmp, c, 0x38);
    memmove(data + (at + 1) * 0x38, data + at * 0x38, (size_t)(c - (data + at * 0x38)));
    memcpy(data + at * 0x38, tmp, 0x38);
    ++at;
  }
  g_shown = at ? (LONG)at : 1;
  // the entries moved: the rows are rewritten through their address
  for (size_t i = 0; i < n; ++i) {
    const int32_t id = *(int32_t *)(data + i * 0x38 + 0x30);
    if (id == 4) gfxopt::RememberPage(data + i * 0x38);
    if (id == music::kCatPlaylist) music::RememberPage(data + i * 0x38);
  }
  log_line("[pause] settings page with %ld categories\r\n", (long)g_shown);
}

typedef void (*PFN_OnInit)(uint8_t *page);
static PFN_OnInit g_trueInit = nullptr;
static void HookInit(uint8_t *page) {
  g_trueInit(page);
  if (page == g_page) Arrange(page);
}

// Count callback of the category list (the game's: every category but the last one, 1 in a race).
static void HookCount(uint8_t *page, int32_t *count) {
  *count = page[0x348] ? (page == g_page ? (int32_t)g_shown : 1) : (int32_t)(*(size_t *)(page + 0x2E8) / 0x38) - 1;
}

static void Install(HMODULE hExe) {
  g_exe = (uint8_t *)hExe;
  uint8_t *ctor = g_exe + 0x00380F28, *count = g_exe + 0x0038CEA0, *name = g_exe + 0x0038CA2D;
  uint8_t **init = (uint8_t **)(g_exe + 0x01436250) + 2;
  uint8_t *focus = g_exe + 0x00369C87, *show = g_exe + 0x00369CFF, *back = g_exe + 0x003619E5;
  static const uint8_t kFocus[] = {0x48, 0x8B, 0x97, 0x10, 0x03, 0x00, 0x00};   // mov rdx, [rdi+310h]
  static const uint8_t kBack[] = {0x80, 0xBB, 0x48, 0x03, 0x00, 0x00, 0x00, 0x74};   // cmp byte [rbx+348h], 0 ; je
  static const uint8_t kCount[] = {0x80, 0xB9, 0x48, 0x03, 0x00, 0x00, 0x00, 0x4C, 0x8B, 0xC2};
  uint8_t *names = name + 7 + *(int32_t *)(name + 3);
  const bool ok = ctor[0] == 0xE8 && ctor + 5 + *(int32_t *)(ctor + 1) == g_exe + 0x00348120 &&
                  *init == g_exe + 0x003945E0 && memcmp(focus, kFocus, sizeof(kFocus)) == 0 &&
                  show[0] == 0x33 && show[1] == 0xD2 && memcmp(back, kBack, sizeof(kBack)) == 0 &&
                  memcmp(count, kCount, sizeof(kCount)) == 0 && name[0] == 0x48 && name[1] == 0x8D && name[2] == 0x0D &&
                  names != g_exe + 0x01433008;   // the name table must be language.inc's copy (the game's ends at 6)
  if (!ok) {
    log_line("[pause] WARNING: unexpected settings page code; the pause menu keeps its single list\r\n");
    return;
  }
  uint8_t *mem = (uint8_t *)AllocateNearAddress(ctor, 0x80);
  DWORD old = 0;
  if (!mem || !VirtualProtect(mem, 0x80, PAGE_EXECUTE_READWRITE, &old)) return;
  gfxopt::EmitJmpAbs(mem, (void *)&HookCtor);
  gfxopt::EmitJmpAbs(mem + 0x20, (void *)&HookCount);
  FlushInstructionCache(GetCurrentProcess(), mem, 0x80);
  const int32_t call = (int32_t)(mem - (ctor + 5));
  const uint8_t list = 0x08, shown[] = {0xB2, 0x01}, jmp = 0xEB;   // [rdi+308h] ; mov dl, 1 ; jmp
  const char *key = kPageName;
  void *hook = (void *)&HookInit;
  g_trueInit = (PFN_OnInit)*init;
  if (gfxopt::WriteCode(names + music::kCatPause * 8, &key, 8) && gfxopt::WriteCode(ctor + 1, &call, 4) &&
      gfxopt::WriteJmpRel(count, mem + 0x20, 10) && gfxopt::WriteCode((uint8_t *)init, &hook, 8) &&
      gfxopt::WriteCode(focus + 3, &list, 1) && gfxopt::WriteCode(show, shown, 2) && gfxopt::WriteCode(back + 7, &jmp, 1)) {
    gfxopt::g_pauseCategories = true;
    log_line("[pause] settings categories installed\r\n");
  }
}

}  // namespace pauseopt
