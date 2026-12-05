// Launcher "Pinturas exclusivas de console" (-consoleliveries or ONRUSH_CONSOLE_LIVERIES=1): the console
// exclusive vehicle liveries join the garage, owned.
//  * code:metagame/lootItems.json has 8 "Blue" liveries with "special_requirement": "ps4_exclusive" (_id 762-769)
//    and 8 "Green" ones with "xbox_exclusive" (_id 770-785). Their files are all in the Xbox packs.
//  * exe+0x2D3090 turns the requirement name into an index of the table at exe+0x1420EE0 (17 { name, entitlement }
//    entries; 4 = xbox_exclusive, entitlement 4). The Xbox table has no ps4_exclusive, so those items get 0x10
//    ("restricted"). The hook gives them 4, the same category as the Green ones.
//  * The item lists (exe+0x3E0AB0) drop every item whose requirement has an entitlement the player lacks, and the
//    garage check exe+0x3D7180 asks the entitlement for such items. The Green ones need entitlement 4, a DLC licence
//    the PC store does not have. With the category's entitlement set to -1 they are plain items: listed, and owned
//    when their bit is set in the inventory's owned bitset (inventory = exe+0x3CD100() + 8, bit = item id).
//  * HookStep sets those bits. It wraps the entitlement step exe+0x39C330, which the hub runs every frame once the
//    save is loaded (the save load replaces the bitset, so the bits are set again on every call). The bits go into
//    the save; with the option off the category needs the entitlement again and the lists drop the items.
namespace liveries {

static const int kXboxExclusive = 4;
static const uint32_t kReqTable = 0x01420EE0;   // { const char *name; int64 entitlement } x 17
static const uint32_t kItemCount = 0x0183B170;  // uint32
static const uint32_t kItemDefs = 0x0183B178;   // item def pointers by id: +0x90 id, +0x9C requirement index
typedef int(__fastcall *PFN_ParseRequirement)(const char *name);
typedef bool(__fastcall *PFN_EntitlementStep)(void *self);
typedef uint8_t *(__fastcall *PFN_Save)();
static PFN_ParseRequirement g_trueParse = nullptr;
static PFN_EntitlementStep g_trueStep = nullptr;
static PFN_Save g_save = nullptr;   // exe+0x3CD100
static uint8_t *g_exe = nullptr;
static int g_ids[32];
static volatile LONG g_idCount = -1;   // -1: not collected yet

static int __fastcall HookParse(const char *name) {
  int r = g_trueParse(name);   // -giveentitlements makes every requirement 0xF ("normal"): left as it is
  if (r == 0x10 && name && strcmp(name, "ps4_exclusive") == 0) return kXboxExclusive;
  return r;
}

static void CollectIds() {
  uint32_t count = *(const uint32_t *)(g_exe + kItemCount);
  uint8_t *const *defs = (uint8_t *const *)(g_exe + kItemDefs);
  int n = 0;
  for (uint32_t i = 0; i < count && i < 4096 && n < (int)_countof(g_ids); ++i)
    if (defs[i] && *(const int32_t *)(defs[i] + 0x9C) == kXboxExclusive) g_ids[n++] = *(const int32_t *)(defs[i] + 0x90);
  InterlockedExchange(&g_idCount, n);
  log_line("[unlock] console liveries: %d items (of %u)\r\n", n, count);
}

static bool __fastcall HookStep(void *self) {
  if (g_idCount < 0) CollectIds();
  uint8_t *save = g_save();   // the game's own step calls it right after; 0x70 if no save object yet
  if ((uintptr_t)save > 0x10000) {
    uint32_t *owned = (uint32_t *)(save + 8);
    for (int i = 0; i < g_idCount; ++i)
      if (g_ids[i] >= 0 && g_ids[i] < 0x104 * 8) owned[g_ids[i] >> 5] |= 1u << (g_ids[i] & 31);
  }
  return g_trueStep(self);
}

static void Install(HMODULE hExe) {
  const wchar_t *cl = GetCommandLineW();
  if (!InputEnvFlag("ONRUSH_CONSOLE_LIVERIES") && !(cl && wcsstr(cl, L"-consoleliveries"))) return;
  uint8_t *exe = (uint8_t *)hExe;
  // push rsi; sub rsp,20h; mov rsi,rcx
  static const uint8_t kParse[] = {0x40, 0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xF1};
  // mov [rsp+10h],rbx; push rsi; sub rsp,20h; mov rsi,rcx
  static const uint8_t kStep[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xF1};
  int64_t *ent = (int64_t *)(exe + kReqTable + kXboxExclusive * 16 + 8);
  const char *name = *(const char *const *)(exe + kReqTable + kXboxExclusive * 16);
  if (*ent != 4 || (uintptr_t)name - (uintptr_t)exe > 0x2000000 || strcmp(name, "xbox_exclusive") != 0) {
    log_line("[unlock] WARNING: unexpected requirement table; console liveries not unlocked\r\n");
    return;
  }
  g_exe = exe;
  g_save = (PFN_Save)(exe + 0x003CD100);
  if (!mouse::HookAt(exe + 0x002D3090, kParse, sizeof(kParse), (void *)&HookParse, (void **)&g_trueParse) ||
      !mouse::HookAt(exe + 0x0039C330, kStep, sizeof(kStep), (void *)&HookStep, (void **)&g_trueStep)) {
    log_line("[unlock] WARNING: unexpected item code; console liveries not unlocked\r\n");
    return;
  }
  *ent = -1;   // .data, writable
  log_line("[unlock] console liveries: ps4_exclusive -> xbox_exclusive, no entitlement needed\r\n");
}

}  // namespace liveries
