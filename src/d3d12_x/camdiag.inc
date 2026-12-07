// DEV ONLY (ONRUSH_CAMDIAG=1): logs the race director's view of the local player and the vehicle camera mode.
//   director exe+0x276EA0(director): local competitor state = [exe+0x297B70([exe+0x17F8FA8])]+0x324 (3/5 racing),
//   director +0x1108, +0x4AA88 (race state), +0x4B308 (spectated vehicle).
//   camera mode exe+0x4039F0(mode): +0x4C50 (0 ..., 2 spectator +0xF90, 3 +0x60, 4 vehicle cams +0x28).
namespace camdiag {
typedef void(__fastcall *PFN_Obj)(void *self);
typedef uint8_t *(__fastcall *PFN_Player)(void *session);
static PFN_Obj g_trueDir = nullptr, g_trueCam = nullptr;
static uint8_t *g_exe = nullptr;

static void __fastcall HookDir(void *self) {
  uint8_t *d = (uint8_t *)self;
  static int s_last[4] = {-99, -99, -99, -99};
  void *session = *(void **)(g_exe + 0x17F8FA8);
  int st = -1;
  if (session) {
    uint8_t *pl = ((PFN_Player)(g_exe + 0x297B70))(session);
    if (pl) st = *(int *)(pl + 0x324);
  }
  int v[4] = {st, *(int *)(d + 0x1108), *(int *)(d + 0x4AA88), (int)*(uint8_t *)(d + 0x4AAA9)};
  if (memcmp(v, s_last, sizeof(v)) != 0) {
    memcpy(s_last, v, sizeof(v));
    log_line("[camdiag] player state %d | dir+0x1108 %d | race state %d | +0x4AAA9 %d | spect veh %p (t=%llu)\r\n", v[0], v[1], v[2], v[3],
             *(void **)(d + 0x4B308), (unsigned long long)GetTickCount64());
  }
  g_trueDir(self);
}

static void __fastcall HookCam(void *self) {
  static int s_last = -99;
  int m = *(int *)((uint8_t *)self + 0x4C50);
  if (m != s_last) {
    s_last = m;
    log_line("[camdiag] camera mode %d (t=%llu)\r\n", m, (unsigned long long)GetTickCount64());
  }
  g_trueCam(self);
}

static void Install(HMODULE hExe) {
  char b[8];
  if (!GetEnvironmentVariableA("ONRUSH_CAMDIAG", b, sizeof(b)) || b[0] != '1') return;
  g_exe = (uint8_t *)hExe;
  static const uint8_t kDir[] = {0x40, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xF9};
  static const uint8_t kCam[] = {0x40, 0x57, 0x48, 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00};
  bool a = mouse::HookAt(g_exe + 0x276EA0, kDir, sizeof(kDir), (void *)&HookDir, (void **)&g_trueDir);
  bool c = mouse::HookAt(g_exe + 0x4039F0, kCam, sizeof(kCam), (void *)&HookCam, (void **)&g_trueCam);
  log_line("[camdiag] installed dir=%d cam=%d\r\n", a, c);
}
}  // namespace camdiag
