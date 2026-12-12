// ============================================================================
// Extra controller support (included by onrush_d3d12_x.cpp, after the XINPUT_* structs):
//   1. DualSense (PS5) and DualShock 4 (PS4) read directly over USB HID, for when they do not show up as an XInput pad.
//      The DualShock 4 has other report offsets and no trigger effects; its settings are the DualSense ones.
//   2. Haptic feedback, kept apart per controller family:
//        - DualSense: rumble motors + trigger effects, written as HID output reports (USB only).
//        - Xbox pads with trigger motors (Xbox One / Series, GameSir G7 Pro in Xbox mode...): the game's
//          LeftTriggerLevel / RightTriggerLevel go out through Windows.Gaming.Input, which XInput cannot do.
//   3. The pad family in use drives the in-game button icons (Xbox / PlayStation) while playing.
// Settings (onrush.ini [Input], path in ONRUSH_INI, written by the launcher's "Controles" tab):
//   PadMode            = Auto | XInput | HID     (Auto: XInput first, then the DualSense over HID)
//   DualSenseHaptics   = 1/0   motors of the DualSense
//   TriggerHaptics     = 1/0   (default 0) enables the three trigger effects below; experimental
//   DualSenseTriggerFx = 1/0   trigger vibration on the DualSense, from the game's trigger levels
//   DualSenseResistance= 1/0   light resistance on the DualSense right trigger (throttle feel)
//   XboxTriggerRumble  = 1/0   trigger motors of Xbox pads (Windows.Gaming.Input)
//   TriggerRumbleScale = 0..100  strength of the trigger effects (both families)
// ============================================================================
#include <setupapi.h>
#pragma comment(lib, "setupapi.lib")

static bool ReadXInput(XINPUT_STATE_RAW *out);        // defined further down
static bool GameWindowFocused();                       // defined further down
static void RuntimeButtonIcons(bool ps);               // defined next to PatchButtonIcons

struct PadCfg {
  int mode = 0;                 // 0 auto, 1 XInput only, 2 HID only
  bool dsHaptics = true, dsTriggerFx = false, dsResist = false, xboxTrig = false;
  int trigScale = 100;
};
static const PadCfg &PadCfgGet() {
  static PadCfg c;
  static volatile LONG s_init = 0;
  if (InterlockedCompareExchange(&s_init, 1, 0) == 0) {
    wchar_t ini[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"ONRUSH_INI", ini, MAX_PATH)) {
      wchar_t m[16] = {};
      GetPrivateProfileStringW(L"Input", L"PadMode", L"Auto", m, 16, ini);
      c.mode = !_wcsicmp(m, L"XInput") ? 1 : (!_wcsicmp(m, L"HID") || !_wcsicmp(m, L"DirectInput")) ? 2 : 0;
      c.dsHaptics   = GetPrivateProfileIntW(L"Input", L"DualSenseHaptics", 1, ini) != 0;
      // Trigger effects (DualSense trigger vibration / resistance, Xbox trigger motors) are still being refined:
      // off unless [Input] TriggerHaptics=1 is set by hand. Plain rumble (motors) stays on.
      if (GetPrivateProfileIntW(L"Input", L"TriggerHaptics", 0, ini) != 0) {
        c.dsTriggerFx = GetPrivateProfileIntW(L"Input", L"DualSenseTriggerFx", 1, ini) != 0;
        c.dsResist    = GetPrivateProfileIntW(L"Input", L"DualSenseResistance", 0, ini) != 0;
        c.xboxTrig    = GetPrivateProfileIntW(L"Input", L"XboxTriggerRumble", 1, ini) != 0;
      } else {
        c.dsTriggerFx = c.dsResist = c.xboxTrig = false;
      }
      c.trigScale   = (int)GetPrivateProfileIntW(L"Input", L"TriggerRumbleScale", 100, ini);
      if (c.trigScale < 0) c.trigScale = 0;
      if (c.trigScale > 100) c.trigScale = 100;
    }
    char b[16] = {};
    if (GetEnvironmentVariableA("ONRUSH_PAD_MODE", b, sizeof(b))) {
      c.mode = !_stricmp(b, "XInput") ? 1 : !_stricmp(b, "HID") ? 2 : 0;
    }
    log_line("[pad] mode=%s dsHaptics=%d dsTriggerFx=%d dsResist=%d xboxTrig=%d scale=%d\r\n",
             c.mode == 1 ? "XInput" : c.mode == 2 ? "HID" : "Auto", c.dsHaptics, c.dsTriggerFx, c.dsResist,
             c.xboxTrig, c.trigScale);
    InterlockedExchange(&s_init, 2);
  }
  while (s_init != 2) YieldProcessor();
  return c;
}

// 0 none, 1 XInput pad, 2 Sony pad over HID (read by ReadPad on every poll)
static volatile LONG g_padKind = 0;

// ---------------------------------------------------------------------------------------------------------------
// DualSense / DualShock 4 over USB HID
// ---------------------------------------------------------------------------------------------------------------
struct HIDD_ATTR_ { ULONG Size; USHORT VendorID; USHORT ProductID; USHORT VersionNumber; };
typedef void (__stdcall *PFN_HidD_GetHidGuid)(GUID *);
typedef BOOLEAN (__stdcall *PFN_HidD_GetAttributes)(HANDLE, HIDD_ATTR_ *);

static HANDLE g_dsH = INVALID_HANDLE_VALUE;
static volatile LONG g_dsConnected = 0;
static volatile LONG g_dsIsDs4 = 0;           // the open pad is a DualShock 4
static BYTE g_dsRep[64] = {};
static SRWLOCK g_dsLock = SRWLOCK_INIT;     // protects g_dsRep
static SRWLOCK g_dsWriteLock = SRWLOCK_INIT; // serialises the output reports

static HANDLE DsOpen() {
  static PFN_HidD_GetHidGuid pGuid = nullptr;
  static PFN_HidD_GetAttributes pAttr = nullptr;
  if (!pGuid) {
    HMODULE hid = LoadLibraryW(L"hid.dll");
    if (!hid) return INVALID_HANDLE_VALUE;
    pGuid = (PFN_HidD_GetHidGuid)GetProcAddress(hid, "HidD_GetHidGuid");
    pAttr = (PFN_HidD_GetAttributes)GetProcAddress(hid, "HidD_GetAttributes");
    if (!pGuid || !pAttr) { pGuid = nullptr; return INVALID_HANDLE_VALUE; }
  }
  GUID g = {};
  pGuid(&g);
  HDEVINFO di = SetupDiGetClassDevsW(&g, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
  if (di == INVALID_HANDLE_VALUE) return INVALID_HANDLE_VALUE;
  HANDLE found = INVALID_HANDLE_VALUE;
  for (DWORD i = 0; found == INVALID_HANDLE_VALUE; ++i) {
    SP_DEVICE_INTERFACE_DATA ifd = {}; ifd.cbSize = sizeof(ifd);
    if (!SetupDiEnumDeviceInterfaces(di, nullptr, &g, i, &ifd)) break;
    DWORD need = 0;
    SetupDiGetDeviceInterfaceDetailW(di, &ifd, nullptr, 0, &need, nullptr);
    if (!need) continue;
    std::vector<BYTE> buf(need);
    auto *det = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)buf.data();
    det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
    if (!SetupDiGetDeviceInterfaceDetailW(di, &ifd, det, need, nullptr, nullptr)) continue;
    // the VID/PID is part of the path: skip everything that is not a Sony pad without opening it
    if (!wcsstr(det->DevicePath, L"vid_054c")) continue;
    HANDLE h = CreateFileW(det->DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
      static bool s_warned = false;
      if (!s_warned) { s_warned = true; log_line("[pad] Sony HID device found but not openable (error %lu) - another app may hold it\r\n", GetLastError()); }
      continue;
    }
    HIDD_ATTR_ a = {}; a.Size = sizeof(a);
    const bool gotAttr = pAttr(h, &a) && a.VendorID == 0x054C;
    const bool ds5 = gotAttr && (a.ProductID == 0x0CE6 || a.ProductID == 0x0DF2);
    // DualShock 4: first model, second model, Sony's USB wireless adapter (same reports as the cable)
    const bool ds4 = gotAttr && (a.ProductID == 0x05C4 || a.ProductID == 0x09CC || a.ProductID == 0x0BA0);
    if (ds5 || ds4) {
      log_line("[pad] %s opened over HID (pid 0x%04X)\r\n", ds4 ? "DualShock 4" : a.ProductID == 0x0DF2 ? "DualSense Edge" : "DualSense", a.ProductID);
      InterlockedExchange(&g_dsIsDs4, ds4 ? 1 : 0);
      found = h;
    } else {
      CloseHandle(h);
    }
  }
  SetupDiDestroyDeviceInfoList(di);
  return found;
}

static DWORD WINAPI DsThread(void *) {
  OVERLAPPED ov = {};
  ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  BYTE buf[128];
  for (;;) {
    HANDLE h = g_dsH;
    if (h == INVALID_HANDLE_VALUE) {
      Sleep(1000);
      h = DsOpen();
      if (h != INVALID_HANDLE_VALUE) { g_dsH = h; InterlockedExchange(&g_dsConnected, 1); }
      continue;
    }
    ResetEvent(ov.hEvent);
    DWORD got = 0;
    bool ok = true;
    if (!ReadFile(h, buf, sizeof(buf), nullptr, &ov)) {
      if (GetLastError() != ERROR_IO_PENDING) ok = false;
      else {
        while (WaitForSingleObject(ov.hEvent, 1000) == WAIT_TIMEOUT) {}  // the pad sends ~250 reports/s
        if (!GetOverlappedResult(h, &ov, &got, FALSE)) ok = false;
      }
    } else if (!GetOverlappedResult(h, &ov, &got, FALSE)) ok = false;
    if (!ok) {
      log_line("[pad] PlayStation pad disconnected (error %lu)\r\n", GetLastError());
      InterlockedExchange(&g_dsConnected, 0);
      AcquireSRWLockExclusive(&g_dsLock); memset(g_dsRep, 0, sizeof(g_dsRep)); ReleaseSRWLockExclusive(&g_dsLock);   // the other model reads it differently
      AcquireSRWLockExclusive(&g_dsWriteLock);
      g_dsH = INVALID_HANDLE_VALUE;
      CloseHandle(h);
      ReleaseSRWLockExclusive(&g_dsWriteLock);
      continue;
    }
    // USB input report: id 0x01, 64 bytes (Bluetooth sends other ids/lengths; not handled)
    if (got >= 64 && buf[0] == 0x01) {
      AcquireSRWLockExclusive(&g_dsLock);
      memcpy(g_dsRep, buf, 64);
      ReleaseSRWLockExclusive(&g_dsLock);
    }
  }
  return 0;
}

static void DsStart() {
  static volatile LONG s_started = 0;
  if (InterlockedCompareExchange(&s_started, 1, 0) != 0) return;
  HANDLE t = CreateThread(nullptr, 0, DsThread, nullptr, 0, nullptr);
  if (t) CloseHandle(t);
}

// DualSense / DualShock 4 report -> the same XINPUT_STATE_RAW the XInput path fills, so PollInput does not care where it came from.
static bool DsRead(XINPUT_STATE_RAW *out) {
  DsStart();
  if (!g_dsConnected) return false;
  BYTE r[64];
  AcquireSRWLockShared(&g_dsLock);
  memcpy(r, g_dsRep, 64);
  ReleaseSRWLockShared(&g_dsLock);
  if (r[0] != 0x01) return false;  // no report yet
  auto axis = [](BYTE v) -> SHORT { int x = ((int)v - 128) * 257; return (SHORT)(x > 32767 ? 32767 : x < -32767 ? -32767 : x); };
  WORD w = 0;
  // same bits in both pads; the DualShock 4 has the buttons before the triggers, and a counter in place of Create's byte
  const bool ds4 = g_dsIsDs4 != 0;
  const BYTE b0 = r[ds4 ? 5 : 8], b1 = r[ds4 ? 6 : 9];
  switch (b0 & 0x0F) {  // hat: 0 N, 1 NE, 2 E, 3 SE, 4 S, 5 SW, 6 W, 7 NW, 8 none
    case 0: w |= 0x0001; break;
    case 1: w |= 0x0001 | 0x0008; break;
    case 2: w |= 0x0008; break;
    case 3: w |= 0x0002 | 0x0008; break;
    case 4: w |= 0x0002; break;
    case 5: w |= 0x0002 | 0x0004; break;
    case 6: w |= 0x0004; break;
    case 7: w |= 0x0001 | 0x0004; break;
  }
  if (b0 & 0x10) w |= 0x4000;  // square   -> X
  if (b0 & 0x20) w |= 0x1000;  // cross    -> A
  if (b0 & 0x40) w |= 0x2000;  // circle   -> B
  if (b0 & 0x80) w |= 0x8000;  // triangle -> Y
  if (b1 & 0x01) w |= 0x0100;  // L1 -> LB
  if (b1 & 0x02) w |= 0x0200;  // R1 -> RB
  if (b1 & 0x10) w |= 0x0020;  // Create  -> View (Back)
  if (b1 & 0x20) w |= 0x0010;  // Options -> Menu (Start)
  if (b1 & 0x40) w |= 0x0040;  // L3
  if (b1 & 0x80) w |= 0x0080;  // R3
  out->dwPacketNumber = ds4 ? (DWORD)(r[7] >> 2) : r[7];
  out->Gamepad.wButtons = w;
  out->Gamepad.bLeftTrigger = r[ds4 ? 8 : 5];
  out->Gamepad.bRightTrigger = r[ds4 ? 9 : 6];
  out->Gamepad.sThumbLX = axis(r[1]);
  out->Gamepad.sThumbLY = (SHORT)-axis(r[2]);  // HID: 0 = up
  out->Gamepad.sThumbRX = axis(r[3]);
  out->Gamepad.sThumbRY = (SHORT)-axis(r[4]);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Pad family (icons)
// ---------------------------------------------------------------------------------------------------------------
// Looks at the raw-input device list: is there a Sony pad, and is there a Microsoft one?
static void RawPadBrands(bool *sony, bool *ms) {
  *sony = *ms = false;
  UINT n = 0;
  if (GetRawInputDeviceList(nullptr, &n, sizeof(RAWINPUTDEVICELIST)) != 0 || !n) return;
  std::vector<RAWINPUTDEVICELIST> list(n);
  n = GetRawInputDeviceList(list.data(), &n, sizeof(RAWINPUTDEVICELIST));
  if (n == (UINT)-1) return;
  for (UINT i = 0; i < n; ++i) {
    if (list[i].dwType != RIM_TYPEHID) continue;
    RID_DEVICE_INFO info = {}; info.cbSize = sizeof(info); UINT sz = sizeof(info);
    if (GetRawInputDeviceInfoW(list[i].hDevice, RIDI_DEVICEINFO, &info, &sz) == (UINT)-1) continue;
    if (info.hid.usUsagePage != 1 || (info.hid.usUsage != 4 && info.hid.usUsage != 5)) continue;
    if (info.hid.dwVendorId == 0x054C) *sony = true;
    if (info.hid.dwVendorId == 0x045E) *ms = true;
  }
}

// Called by ReadPad with the source that answered. Switches the button icons when the family changes
// (and re-checks every few seconds while an XInput pad is in use, to notice a swap of pads).
static void PadNoteSource(int kind) {
  static int s_last = -1;
  static ULONGLONG s_nextCheck = 0;
  if (kind == 0) return;
  const ULONGLONG now = GetTickCount64();
  if (kind == s_last && now < s_nextCheck) return;
  s_last = kind;
  s_nextCheck = now + 3000;
  bool ps;
  if (kind == 2) ps = true;
  else { bool sony, ms; RawPadBrands(&sony, &ms); ps = sony && !ms; }
  RuntimeButtonIcons(ps);
}

// Reads the pad in use. Auto: XInput first (it also covers Steam Input / DS4Windows, which present the DualSense as
// XInput), then the DualSense over HID.
static bool ReadPad(XINPUT_STATE_RAW *out) {
  const PadCfg &cfg = PadCfgGet();
  int kind = 0;
  bool ok = false;
  if (cfg.mode != 2 && ReadXInput(out)) { ok = true; kind = 1; }
  else if (cfg.mode != 1 && DsRead(out)) { ok = true; kind = 2; }
  if (g_padKind != kind) {
    log_line("[pad] input source: %s\r\n", kind == 1 ? "XInput" : kind != 2 ? "none" : g_dsIsDs4 ? "DualShock 4 (HID)" : "DualSense (HID)");
    InterlockedExchange(&g_padKind, kind);
  }
  PadNoteSource(kind);
  return ok;
}

// ---------------------------------------------------------------------------------------------------------------
// Haptics
// ---------------------------------------------------------------------------------------------------------------
// The game calls SetVibration from its own threads, often every frame. The values are only stored here; a small worker
// thread does the (possibly slow) device writes, only when something changed, and repeats them every 250 ms.
struct PadVib { float lm, rm, lt, rt; };
static PadVib g_padVibTarget = {};
static SRWLOCK g_padVibLock = SRWLOCK_INIT;
static HANDLE g_padVibEvent = nullptr;

static BYTE ToByte(float v) { v = v < 0 ? 0 : v > 1 ? 1 : v; return (BYTE)(v * 255.0f + 0.5f); }

// DualSense trigger effect block: [0] mode, [1..10] parameters. Layouts as reverse-engineered by the community
// (mode 0x26 "vibration" and 0x21 "feedback" with a 16-bit zone mask + 3 bits of strength per zone). They are the
// least certain part of this file: tune them by feel.
static void DsTriggerVibration(BYTE *e, float amp) {
  int a = (int)(amp * 7.0f + 0.5f);              // 0..7 (stored as strength-1)
  if (a < 0) a = 0; if (a > 7) a = 7;
  const unsigned mask = 0x03FF;                   // zones 0..9
  unsigned strength = 0;
  for (int z = 0; z < 10; ++z) strength |= (unsigned)a << (3 * z);
  memset(e, 0, 11);
  e[0] = 0x26;
  e[1] = (BYTE)(mask & 0xFF); e[2] = (BYTE)(mask >> 8);
  e[3] = (BYTE)strength; e[4] = (BYTE)(strength >> 8); e[5] = (BYTE)(strength >> 16); e[6] = (BYTE)(strength >> 24);
  e[10] = 40;                                     // frequency in Hz
}
static void DsTriggerResistance(BYTE *e, float k /*0..1*/) {
  // mode 0x21 "feedback": 16-bit zone mask + 3 bits of strength per zone. Zones 3..9 = the last two thirds of the travel.
  // Confirmed by feel on a DualSense (clear pressure on R2).
  const int level = (int)(2 + 3 * (k < 0 ? 0 : k > 1 ? 1 : k));   // 2..5
  memset(e, 0, 11);
  const unsigned mask = 0x03F8;
  unsigned strength = 0;
  for (int z = 3; z < 10; ++z) strength |= (unsigned)level << (3 * z);
  e[0] = 0x21;
  e[1] = (BYTE)(mask & 0xFF); e[2] = (BYTE)(mask >> 8);
  e[3] = (BYTE)strength; e[4] = (BYTE)(strength >> 8); e[5] = (BYTE)(strength >> 16); e[6] = (BYTE)(strength >> 24);
}

static bool DsWriteReport(const BYTE *rep, DWORD len) {
  bool ok = false;
  AcquireSRWLockExclusive(&g_dsWriteLock);
  HANDLE h = g_dsH;
  if (h != INVALID_HANDLE_VALUE) {
    OVERLAPPED ov = {};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (WriteFile(h, rep, len, nullptr, &ov) || GetLastError() == ERROR_IO_PENDING) {
      if (WaitForSingleObject(ov.hEvent, 100) == WAIT_OBJECT_0) {
        DWORD n = 0; ok = GetOverlappedResult(h, &ov, &n, FALSE) != 0;
      } else CancelIoEx(h, &ov);
    }
    CloseHandle(ov.hEvent);
  }
  ReleaseSRWLockExclusive(&g_dsWriteLock);
  return ok;
}

static void DsApplyVibration(const PadVib &v, const PadCfg &cfg) {
  if (g_dsIsDs4) {   // DualShock 4: two motors, nothing in the triggers; flag 0x01 leaves the light bar alone
    BYTE out[32] = {0x05, 0x01};
    out[4] = ToByte(v.rm); out[5] = ToByte(v.lm);
    DsWriteReport(out, sizeof(out));
    return;
  }
  BYTE rep[63] = {};
  rep[0] = 0x02;                                   // USB output report id
  rep[1] = 0x01 | 0x02;                            // flag0: compatible vibration + haptics select
  rep[39] = 0x04;                                  // flag2: improved rumble emulation
  // The motors always work (plain rumble, the game's own values); the trigger effects are the extra the switch controls.
  rep[3] = ToByte(v.rm); rep[4] = ToByte(v.lm);    // right = weak motor, left = strong
  const float k = cfg.trigScale / 100.0f;
  // right trigger (rep[11..21]) and left trigger (rep[22..32])
  if (cfg.dsHaptics && cfg.dsTriggerFx && v.rt * k > 0.02f) DsTriggerVibration(rep + 11, v.rt * k);
  else if (cfg.dsHaptics && cfg.dsResist) DsTriggerResistance(rep + 11, k);
  if (cfg.dsHaptics && cfg.dsTriggerFx && v.lt * k > 0.02f) DsTriggerVibration(rep + 22, v.lt * k);
  rep[1] |= 0x04 | 0x08;                           // flag0: update both trigger effects (an all-zero block = off)
  static volatile LONG s_logN = 0;
  if ((rep[11] || rep[22] || rep[3] || rep[4]) && s_logN < 60) {
    InterlockedIncrement(&s_logN);
    log_line("[pad] DualSense output: motors R=%u L=%u, trigger effect RT=0x%02X LT=0x%02X\r\n", rep[3], rep[4], rep[11], rep[22]);
  }
  DsWriteReport(rep, sizeof(rep));
}

// --- Windows.Gaming.Input (Xbox pads with trigger motors) -------------------------------------------------------
struct WgiVib { double left, right, lt, rt; };
typedef HRESULT (STDMETHODCALLTYPE *PFN_RoGetActivationFactory)(HSTRING, REFIID, void **);
typedef HRESULT (WINAPI *PFN_RoInitialize)(int);
typedef HRESULT (STDMETHODCALLTYPE *PFN_Stat_GetGamepads)(void *, void **);
typedef HRESULT (STDMETHODCALLTYPE *PFN_View_GetAt)(void *, UINT, void **);
typedef HRESULT (STDMETHODCALLTYPE *PFN_View_Size)(void *, UINT *);
typedef HRESULT (STDMETHODCALLTYPE *PFN_Gp_PutVib)(void *, WgiVib);

static void *WgiFindGamepad() {
  static PFN_RoGetActivationFactory pGet = nullptr;
  static HSTRING hs = nullptr;
  if (!pGet) {
    HMODULE cb = GetModuleHandleW(L"combase.dll");
    if (!cb) cb = LoadLibraryW(L"combase.dll");
    if (!cb) return nullptr;
    auto pInit = (PFN_RoInitialize)GetProcAddress(cb, "RoInitialize");
    if (pInit) pInit(1 /*RO_INIT_MULTITHREADED*/);   // fails harmlessly if the thread is already initialised
    pGet = (PFN_RoGetActivationFactory)GetProcAddress(cb, "RoGetActivationFactory");
    if (!pGet) return nullptr;
    CreateHString(L"Windows.Gaming.Input.Gamepad", &hs);
  }
  if (!hs) return nullptr;
  static const GUID kIID_IGamepadStatics = {0x8BBCE529, 0xD49C, 0x39E9, {0x95, 0x60, 0xE4, 0x7D, 0xDE, 0x96, 0xB7, 0xC8}};
  void *stat = nullptr;
  if (FAILED(pGet(hs, kIID_IGamepadStatics, &stat)) || !stat) return nullptr;
  void **sv = *(void ***)stat;
  void *view = nullptr;
  void *gp = nullptr;
  if (SUCCEEDED(((PFN_Stat_GetGamepads)sv[10])(stat, &view)) && view) {
    void **vv = *(void ***)view;
    UINT n = 0;
    if (SUCCEEDED(((PFN_View_Size)vv[7])(view, &n)) && n > 0) ((PFN_View_GetAt)vv[6])(view, 0, &gp);
    ((ULONG(STDMETHODCALLTYPE *)(void *))vv[2])(view);   // Release
  }
  ((ULONG(STDMETHODCALLTYPE *)(void *))sv[2])(stat);
  return gp;
}

// Motors and trigger motors of an Xbox pad. Returns false when Windows.Gaming.Input has no pad (caller uses XInput).
static bool WgiApplyVibration(const PadVib &v, const PadCfg &cfg) {
  static void *s_gp = nullptr;
  static ULONGLONG s_nextFind = 0;
  const ULONGLONG now = GetTickCount64();
  if (!s_gp && now >= s_nextFind) {
    s_nextFind = now + 2000;
    s_gp = WgiFindGamepad();
    if (s_gp) log_line("[pad] Windows.Gaming.Input gamepad found: trigger rumble available\r\n");
  }
  if (!s_gp) return false;
  const double k = cfg.trigScale / 100.0;
  WgiVib wv = {v.lm, v.rm, v.lt * k, v.rt * k};
  void **gv = *(void ***)s_gp;
  HRESULT hr = ((PFN_Gp_PutVib)gv[7])(s_gp, wv);
  if (FAILED(hr)) {   // pad gone: forget it and look again later
    ((ULONG(STDMETHODCALLTYPE *)(void *))gv[2])(s_gp);
    s_gp = nullptr;
    return false;
  }
  return true;
}

static void XInputMotors(const PadVib &v) {
  LONG active = s_activePad;
  if (active < 0 || !s_pfnXInputSetState) return;
  auto to16 = [](float x) -> WORD { x = x < 0 ? 0 : x > 1 ? 1 : x; return (WORD)(x * 65535.0f); };
  XINPUT_VIBRATION_RAW xv = {to16(v.lm), to16(v.rm)};
  s_pfnXInputSetState((DWORD)active, &xv);
}

static DWORD WINAPI PadVibThread(void *) {
  PadVib last = {-1, -1, -1, -1};
  LONG lastKind = -1;
  ULONGLONG lastSend = 0;
  for (;;) {
    WaitForSingleObject(g_padVibEvent, 250);
    const PadCfg &cfg = PadCfgGet();
    PadVib v;
    AcquireSRWLockShared(&g_padVibLock);
    v = g_padVibTarget;
    ReleaseSRWLockShared(&g_padVibLock);
    if (!GameWindowFocused()) v = PadVib{0, 0, 0, 0};   // no rumble while the game is in the background
    const LONG kind = g_padKind;
    const ULONGLONG now = GetTickCount64();
    const bool changed = memcmp(&v, &last, sizeof(v)) != 0 || kind != lastKind;
    const bool active = v.lm > 0 || v.rm > 0 || v.lt > 0 || v.rt > 0 || (kind == 2 && cfg.dsHaptics && cfg.dsResist);  // resistance is re-sent too
    if (!changed && !(active && now - lastSend >= 250)) continue;
    last = v; lastKind = kind; lastSend = now;
    if (kind == 2) {
      DsApplyVibration(v, cfg);
    } else {
      // Xbox family: Windows.Gaming.Input also drives the trigger motors; plain XInput otherwise
      if (!(cfg.xboxTrig && WgiApplyVibration(v, cfg))) XInputMotors(v);
    }
  }
  return 0;
}

// Entry point from IGamepad::SetVibration.
static void PadApplyVibration(const GamepadVibration &vib) {
  static volatile LONG s_started = 0;
  if (InterlockedCompareExchange(&s_started, 1, 0) == 0) {
    g_padVibEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE t = CreateThread(nullptr, 0, PadVibThread, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
    InterlockedExchange(&s_started, 2);
  }
  while (s_started != 2) YieldProcessor();
  {  // what the game asks for, logged on changes (first 400 lines): tells whether it ever drives the trigger motors
    static PadVib s_prev = {};
    static volatile LONG s_n = 0, s_calls = 0;
    InterlockedIncrement(&s_calls);
    const bool nz = vib.LeftMotorLevel > 0 || vib.RightMotorLevel > 0 || vib.LeftTriggerLevel > 0 || vib.RightTriggerLevel > 0;
    const bool pnz = s_prev.lm > 0 || s_prev.rm > 0 || s_prev.lt > 0 || s_prev.rt > 0;
    if ((nz || pnz) && s_n < 400 &&
        (fabsf(vib.LeftMotorLevel - s_prev.lm) > 0.05f || fabsf(vib.RightMotorLevel - s_prev.rm) > 0.05f ||
         fabsf(vib.LeftTriggerLevel - s_prev.lt) > 0.05f || fabsf(vib.RightTriggerLevel - s_prev.rt) > 0.05f)) {
      InterlockedIncrement(&s_n);
      log_line("[pad] SetVibration #%ld: motors L=%.2f R=%.2f triggers L=%.2f R=%.2f (calls so far %ld)\r\n", (long)s_n,
               vib.LeftMotorLevel, vib.RightMotorLevel, vib.LeftTriggerLevel, vib.RightTriggerLevel, (long)s_calls);
      s_prev = PadVib{vib.LeftMotorLevel, vib.RightMotorLevel, vib.LeftTriggerLevel, vib.RightTriggerLevel};
    }
  }
  AcquireSRWLockExclusive(&g_padVibLock);
  g_padVibTarget = PadVib{vib.LeftMotorLevel, vib.RightMotorLevel, vib.LeftTriggerLevel, vib.RightTriggerLevel};
  ReleaseSRWLockExclusive(&g_padVibLock);
  SetEvent(g_padVibEvent);
}
