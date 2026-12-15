// ---------------------------------------------------------------------------
// Upscaler: AMD FidelityFX Super Resolution (3.1, or 4 on GPUs that run it) or NVIDIA DLSS Super Resolution in
// place of the game's temporal pass.
//
// The game's TAA is the compute shader 83717de270dda518 ("history:UpdateHistoryBuffer"), one dispatch per
// frame at output resolution that resolves the render-resolution scene into AccumHistoryA/B (ping-pong). It also
// writes a display-resolution depth and a history weight that later passes read, so it keeps running; after it:
//   1. a small compute pass that turns the game's depth + per-object world-space motion into the screen-space
//      motion vectors the upscalers need (same reconstruction as the game's shader, from its camera constants);
//   2. the upscaler (scene colour, depth, motion vectors, the game's own jitter for this frame);
//   3. a copy of the result into both history buffers (the passes after the TAA read one of them).
// Everything is recorded on the game's command list, then the game's compute state is put back.
//
// FSR: AMD's signed amd_fidelityfx_loader_dx12.dll + amd_fidelityfx_upscaler_dx12.dll (FidelityFX SDK 2.4),
// loaded at run time; the upscaler DLL picks FSR 4 on the GPUs that support it and FSR 3.1 elsewhere.
// DLSS: rl_dlss.dll (src/rl_dlss, the NVIDIA NGX SDK lives there) + NVIDIA's nvngx_dlss.dll; without them, or
// without an RTX GPU, the DLSS choice runs FSR and the menu says DLSS is not supported.
//
// Bindings of the TAA dispatch (game root signature): table param 1 = [CB camera][t0 depth][..][t6 colour]
// [t7 world motion][t8/t9 history]; the TAA's jitter index is (TAA object +0x60) & 7 into the game's 8-entry table
// (the camera's is a few entries away: see JitterIndex).
// Included by onrush_d3d12_x.cpp after bridge_cmdlist.h.
// ---------------------------------------------------------------------------
#include <tlhelp32.h>
#include "ffx_api.h"
#include "dx12/ffx_api_dx12.h"
#include "ffx_upscale.h"
#include "../rl_dlss/rl_dlss.h"

namespace ups {

static const unsigned long long kTaaCsHash = 0x83717de270dda518ull;
static const UINT kTabParam = 1;   // root table: slot 0 = camera CBV, slot 1 + n = shader t<n>
static const UINT kSlotDepth = 1, kSlotColour = 7, kSlotMotion = 8, kSlotHistA = 9, kSlotHistB = 10;

static uintptr_t g_exe = 0;
static volatile LONG g_jitterCtr = -1;   // written by the hook in the game's TAA setup (exe+0x155FC8)

static bool IsTaa() {
  static thread_local void* s_pso = nullptr; static thread_local bool s_is = false;
  if (t_lastPso != s_pso) { s_pso = t_lastPso; s_is = t_lastPso && (unsigned long long)BcPsoHash(t_lastPso) == kTaaCsHash; }
  return s_is;
}

// ---- A device that calls the real D3D12 functions directly. The bridge gives the game's device an Xbox-layout
// vtable (different slots from slot 44 on); FSR, DLSS and our own pass must see the desktop interface. Every slot
// forwards to the driver's function with the real device; QueryInterface hands out this proxy again whenever
// the driver would return the device itself (ID3D12Device1..N), so later calls stay on desktop slots too.
struct ProxyDevice { void** vtbl; ID3D12Device* real; };
static ProxyDevice g_proxy = {};
typedef HRESULT(STDMETHODCALLTYPE* PFN_QI)(void*, REFIID, void**);
static HRESULT STDMETHODCALLTYPE ProxyQueryInterface(ProxyDevice* self, REFIID riid, void** ppv) {
  HRESULT hr = ((PFN_QI)psodc::g_origDevVtbl[0])(self->real, riid, ppv);
  if (SUCCEEDED(hr) && ppv && *ppv == (void*)self->real) *ppv = self;
  return hr;
}
static ID3D12Device* Dev() {
  if (g_proxy.vtbl) return (ID3D12Device*)&g_proxy;
  void** orig = psodc::g_origDevVtbl;
  if (!orig || !g_pMainDevice) return nullptr;
  const int kSlots = 160;
  uint8_t* code = (uint8_t*)AllocateNearAddress((void*)&Dev, kSlots * 16 + kSlots * sizeof(void*));
  DWORD old = 0;
  if (!code || !VirtualProtect(code, kSlots * 16 + kSlots * sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return nullptr;
  void** vt = (void**)(code + kSlots * 16);
  bool end = false;
  for (int i = 0; i < kSlots; ++i) {
    uint8_t* q = code + i * 16;
    MEMORY_BASIC_INFORMATION mbi = {};
    const bool valid = !end && VirtualQuery(orig[i], &mbi, sizeof(mbi)) && (mbi.Protect == PAGE_EXECUTE_READ || mbi.Protect == PAGE_EXECUTE_READWRITE);
    if (!valid) end = true;   // the vtable ends at the first entry that is not code
    // mov rcx, [rcx+8] ; mov rax, imm64 ; jmp rax  (this -> real device, then the driver's function)
    q[0] = 0x48; q[1] = 0x8B; q[2] = 0x49; q[3] = 0x08; q[4] = 0x48; q[5] = 0xB8;
    void* f = valid ? orig[i] : nullptr; memcpy(q + 6, &f, 8); q[14] = 0xFF; q[15] = 0xE0;
    vt[i] = valid ? (void*)q : nullptr;
  }
  vt[0] = (void*)&ProxyQueryInterface;
  FlushInstructionCache(GetCurrentProcess(), code, kSlots * 16);
  g_proxy.real = g_pMainDevice; g_proxy.vtbl = vt;
  return (ID3D12Device*)&g_proxy;
}

static const wchar_t* ModuleDir() {
  static wchar_t s_dir[MAX_PATH] = {};
  if (!s_dir[0]) {
    HMODULE m = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&ModuleDir, &m);
    DWORD n = GetModuleFileNameW(m, s_dir, MAX_PATH);
    while (n && s_dir[n - 1] != L'\\' && s_dir[n - 1] != L'/') --n;
    s_dir[n ? n - 1 : 0] = 0;
  }
  return s_dir;
}
static HMODULE LoadBeside(const wchar_t* name) {
  wchar_t p[MAX_PATH]; swprintf_s(p, L"%s\\%s", ModuleDir(), name);
  return LoadLibraryExW(p, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
}

// ---- The game's device keeps the bridge's Xbox-layout vtable, and D3D12 hands that same object back to anyone
// who asks a resource, queue or command list for its device: the upscaler libraries, and overlays that draw
// through D3D11On12 (a player's game crashed in d3d11on12.dll on reaching the main menu: its descriptor heaps
// got the Xbox handle ABI). Their desktop calls must not land in the Xbox translations (from slot 44 on the
// layouts even differ). So every translated slot gets a small router, installed as soon as the device is
// wrapped: a caller inside the game's own modules (the exe and the DLLs in its folder: the Xbox code and this
// bridge) reaches the translation, any other caller (system, driver, overlays, AMD and NVIDIA libraries) the
// real D3D12 function.
struct Range { uintptr_t lo, hi; };
static Range g_xboxCallers[64] = {};   // ends at lo == 0; only appended to
static volatile LONG g_xboxCallerN = 0;
static SRWLOCK g_scanLock = SRWLOCK_INIT;

static bool IsVendorDll(const wchar_t* name) {
  return _wcsnicmp(name, L"amd_fidelityfx", 14) == 0 || _wcsnicmp(name, L"nvngx", 5) == 0 || _wcsicmp(name, L"rl_dlss.dll") == 0;
}

// Adds the game-folder modules loaded since the last scan (the table is read lock-free by the routers: an entry
// becomes visible when its lo is written, after its hi).
static void ScanGameModules() {
  AcquireSRWLockExclusive(&g_scanLock);
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
  if (snap != INVALID_HANDLE_VALUE) {
    const wchar_t* dir = ModuleDir(); const size_t dirLen = wcslen(dir);
    MODULEENTRY32W me = {}; me.dwSize = sizeof(me);
    for (BOOL ok = Module32FirstW(snap, &me); ok; ok = Module32NextW(snap, &me)) {
      if (_wcsnicmp(me.szExePath, dir, dirLen) != 0 || (me.szExePath[dirLen] != L'\\' && me.szExePath[dirLen] != L'/')) continue;
      if (IsVendorDll(me.szModule)) continue;
      const uintptr_t lo = (uintptr_t)me.modBaseAddr, hi = lo + me.modBaseSize;
      bool known = false;
      for (LONG k = 0; k < g_xboxCallerN; ++k) if (g_xboxCallers[k].lo == lo) known = true;
      if (known || g_xboxCallerN >= (LONG)_countof(g_xboxCallers) - 1) continue;
      Range& r = g_xboxCallers[g_xboxCallerN];
      r.hi = hi; MemoryBarrier(); *(volatile uintptr_t*)&r.lo = lo;
      ++g_xboxCallerN;
      log_line("[route] game module %ls\r\n", me.szModule);
    }
    CloseHandle(snap);
  }
  ReleaseSRWLockExclusive(&g_scanLock);
}

static void RouteForeignDeviceCalls() {
  static volatile LONG s_done = 0;
  if (InterlockedExchange(&s_done, 1)) { ScanGameModules(); return; }   // later calls: pick up new game modules
  void** orig = psodc::g_origDevVtbl;
  if (!orig) return;
  ScanGameModules();
  if (g_xboxCallerN == 0) { log_line("[route] no game modules found: device calls not routed\r\n"); return; }
  // only the slots the desktop device has (past its end the wrapped table holds Xbox-only entries)
  int valid = 0;
  for (; valid < 256; ++valid) {
    MEMORY_BASIC_INFORMATION mbi = {};
    if (!VirtualQuery(orig[valid], &mbi, sizeof(mbi)) || (mbi.Protect != PAGE_EXECUTE_READ && mbi.Protect != PAGE_EXECUTE_READWRITE)) break;
  }
  int slots = 0;
  for (int i = 0; i < valid; ++i) if (g_WrappedDeviceVtable[i] != orig[i]) ++slots;
  uint8_t* code = (uint8_t*)AllocateNearAddress((void*)&RouteForeignDeviceCalls, (size_t)slots * 64);
  DWORD old = 0;
  if (!code || !VirtualProtect(code, (size_t)slots * 64, PAGE_EXECUTE_READWRITE, &old)) { log_line("[route] router memory failed\r\n"); return; }
  uint8_t* q = code;
  for (int i = 0; i < valid; ++i) {
    void* hook = g_WrappedDeviceVtable[i];
    if (hook == orig[i]) continue;
    // mov rax,[rsp] ; mov r10,&g_xboxCallers
    // loop: mov r11,[r10] ; test r11,r11 ; jz desktop ; cmp rax,r11 ; jb next ; cmp rax,[r10+8] ; jb xbox
    // next: add r10,16 ; jmp loop
    // xbox: mov rax,hook ; jmp rax      desktop: mov rax,orig ; jmp rax
    static const uint8_t k1[] = { 0x48, 0x8B, 0x04, 0x24, 0x49, 0xBA };
    static const uint8_t k2[] = { 0x4D, 0x8B, 0x1A, 0x4D, 0x85, 0xDB, 0x74, 0x1D, 0x4C, 0x39, 0xD8, 0x72, 0x06, 0x49, 0x3B, 0x42, 0x08,
                                  0x72, 0x06, 0x49, 0x83, 0xC2, 0x10, 0xEB, 0xE7 };
    uint8_t* t = q;
    memcpy(t, k1, sizeof(k1)); t += sizeof(k1);
    void* tbl = (void*)g_xboxCallers; memcpy(t, &tbl, 8); t += 8;
    memcpy(t, k2, sizeof(k2)); t += sizeof(k2);
    *t++ = 0x48; *t++ = 0xB8; memcpy(t, &hook, 8); t += 8; *t++ = 0xFF; *t++ = 0xE0;
    void* real = orig[i];
    *t++ = 0x48; *t++ = 0xB8; memcpy(t, &real, 8); t += 8; *t++ = 0xFF; *t++ = 0xE0;
    q += 64;
  }
  FlushInstructionCache(GetCurrentProcess(), code, (size_t)slots * 64);
  q = code;
  for (int i = 0; i < valid; ++i) {
    if (g_WrappedDeviceVtable[i] == orig[i]) continue;
    InterlockedExchangePointer(&g_WrappedDeviceVtable[i], q);
    q += 64;
  }
  log_line("[route] %d of %d device slots routed by caller (%ld game modules)\r\n", slots, valid, (long)g_xboxCallerN);
}

// ---- What this machine can run (checked once, the first time the menu or a frame needs it).
struct Caps {
  volatile LONG state = 0;   // 0 not checked, 1 checking, 2 done
  // FSR
  HMODULE ffxMod = nullptr;
  struct { PfnFfxCreateContext CreateContext; PfnFfxDestroyContext DestroyContext; PfnFfxQuery Query; PfnFfxDispatch Dispatch; } ffx = {};
  bool fsr = false; char fsrName[32] = "FSR 3.1";
  // DLSS
  HMODULE dlssMod = nullptr; PFN_RlDlssCreate dlssCreate = nullptr; PFN_RlDlssEvaluate dlssEval = nullptr; int dlss = 0;   // 1 available, -1 needs a newer driver
};
static Caps c;

static void FfxMessage(uint32_t type, const wchar_t* msg) {
  static volatile LONG s_n = 0; if (InterlockedIncrement(&s_n) <= 20) log_line("[ups] FSR %s: %ls\r\n", type == FFX_API_MESSAGE_TYPE_ERROR ? "error" : "warning", msg);
}

static void ProbeFsr(ID3D12Device* dev) {
  c.ffxMod = LoadBeside(L"amd_fidelityfx_loader_dx12.dll");
  if (!c.ffxMod) { log_line("[ups] amd_fidelityfx_loader_dx12.dll not found: FSR unavailable\r\n"); return; }
  c.ffx.CreateContext = (PfnFfxCreateContext)GetProcAddress(c.ffxMod, "ffxCreateContext");
  c.ffx.DestroyContext = (PfnFfxDestroyContext)GetProcAddress(c.ffxMod, "ffxDestroyContext");
  c.ffx.Query = (PfnFfxQuery)GetProcAddress(c.ffxMod, "ffxQuery");
  c.ffx.Dispatch = (PfnFfxDispatch)GetProcAddress(c.ffxMod, "ffxDispatch");
  if (!c.ffx.CreateContext || !c.ffx.Dispatch || !c.ffx.Query || !c.ffx.DestroyContext) { log_line("[ups] FidelityFX loader without its functions\r\n"); return; }
  // the versions the upscaler DLL offers on this GPU, newest (= the one used) first
  uint64_t n = 8; uint64_t ids[8] = {}; const char* names[8] = {};
  ffxQueryDescGetVersions q = {};
  q.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS; q.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
  q.device = dev; q.outputCount = &n; q.versionIds = ids; q.versionNames = names;
  ffxReturnCode_t r = c.ffx.Query(nullptr, &q.header);
  if (r != FFX_API_RETURN_OK || n == 0) { log_line("[ups] FSR: no upscaler version on this device (%u)\r\n", (unsigned)r); return; }
  for (uint64_t i = 0; i < n && i < 8; ++i) log_line("[ups] FSR version %llu: %s\r\n", (unsigned long long)i, names[i] ? names[i] : "?");
  // "4.0.2" -> "FSR 4", "3.1.5" -> "FSR 3.1"
  const char* v = names[0] ? names[0] : "";
  while (*v && (*v < '0' || *v > '9')) ++v;
  if (*v == '4' || (*v >= '5' && *v <= '9')) sprintf_s(c.fsrName, "FSR %c", *v);
  else if (*v) sprintf_s(c.fsrName, "FSR %c.%c", v[0], v[1] == '.' ? v[2] : '1');
  c.fsr = true;
}

static void ProbeDlss(ID3D12Device* dev) {
  c.dlssMod = LoadBeside(L"rl_dlss.dll");
  if (!c.dlssMod) { log_line("[ups] rl_dlss.dll not found: DLSS unavailable\r\n"); return; }
  auto ver = (PFN_RlDlssApiVersion)GetProcAddress(c.dlssMod, "RlDlssApiVersion");
  auto init = (PFN_RlDlssInit)GetProcAddress(c.dlssMod, "RlDlssInit");
  c.dlssCreate = (PFN_RlDlssCreate)GetProcAddress(c.dlssMod, "RlDlssCreate");
  c.dlssEval = (PFN_RlDlssEvaluate)GetProcAddress(c.dlssMod, "RlDlssEvaluate");
  if (!ver || ver() != RL_DLSS_API_VERSION || !init || !c.dlssCreate || !c.dlssEval) { log_line("[ups] rl_dlss.dll does not match this build\r\n"); return; }
  // NVIDIA's NGX does not start in a process with a debugger attached (it waits forever): the launcher's debug
  // option runs the game that way, so DLSS is off there instead of freezing the game
  if (IsDebuggerPresent()) { log_line("[ups] DLSS unavailable while a debugger is attached (launcher debug mode)\r\n"); return; }
  c.dlss = init(dev, ModuleDir(), ModuleDir());
  log_line("[ups] DLSS %s\r\n", c.dlss == 1 ? "available" : c.dlss < 0 ? "needs a newer NVIDIA driver" : "not supported on this GPU");
}

static bool Probe() {
  if (c.state == 2) return true;
  ID3D12Device* dev = Dev();
  if (!dev) return false;   // no device yet: ask again later
  if (InterlockedCompareExchange(&c.state, 1, 0) != 0) {
    while (c.state != 2) Sleep(1);   // another thread is checking
    return true;
  }
  RouteForeignDeviceCalls();   // (installed when the device was wrapped) game modules loaded since then
  ProbeFsr(dev);
  ProbeDlss(dev);
  InterlockedExchange(&c.state, 2);
  return true;
}

// Names for the GRAPHICS > UPSCALER row (gfx_options.inc).
static const char* FsrName() { Probe(); return c.fsrName; }
static bool DlssAvailable() { return !Probe() || c.dlss == 1; }   // before the device exists, show plain "DLSS"

// 0 = the game's TAA, 1 = FSR, 2 = DLSS: the GRAPHICS > UPSCALER row (onrush.ini [Graphics] Upscaler, ONRUSH_UPSCALER).
// DLSS falls back to FSR where it cannot run.
static int Mode() {
  const LONG want = gfxopt::g_upscaler;
  if (want == 0 || !Probe()) return 0;
  if (want == 2 && c.dlss == 1) return 2;
  if (want == 2) { static volatile LONG s_w = 0; if (!InterlockedExchange(&s_w, 1)) log_line("[ups] DLSS chosen but not available: using FSR\r\n"); }
  return c.fsr ? 1 : 0;
}

// ---- Motion vectors from depth + world-space object motion (the game's reconstruction).
static const char kMvHlsl[] = R"HLSL(
#define RS "CBV(b0), RootConstants(num32BitConstants=6, b1), DescriptorTable(SRV(t0, numDescriptors=2), UAV(u0))"
cbuffer Cam : register(b0) { float4 C[80]; }
cbuffer P : register(b1) { uint2 Size; float2 InvSize; float2 Jit; }
Texture2D<float> Depth : register(t0);
Texture2D<float4> WorldMotion : register(t1);
RWTexture2D<float2> Mv : register(u0);
[RootSignature(RS)]
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= Size.x || id.y >= Size.y) return;
  float d = Depth[id.xy];
  float2 uv = (id.xy + 0.5) * InvSize;
  // camera-relative position: ray through the pixel scaled by the view distance of the reversed depth
  float3 ray = C[77].xyz + C[78].xyz * uv.x + C[79].xyz * uv.y;
  float k = 1.0 / (C[75].y + C[75].x * d);
  float3 pos = (ray - C[35].xyz) * (-k) + C[35].xyz;
  pos -= WorldMotion[id.xy].xyz;   // where this point was one frame ago
  float4 clip = pos.x * C[40] + pos.y * C[41] + pos.z * C[42] + C[43];
  float2 prevNdc = clip.xy / clip.w;
  float2 prevUv = float2(prevNdc.x * 0.5 + 0.5, 0.5 - prevNdc.y * 0.5);
  // the rays are jittered and the previous view-projection is not: measure from the unjittered position
  Mv[id.xy] = (clip.w > 0) ? prevUv - (uv - Jit) : float2(0, 0);
}
)HLSL";

struct Gpu {
  bool tried = false, ok = false;
  ID3D12RootSignature* mvRs = nullptr; ID3D12PipelineState* mvPso = nullptr;
  ID3D12DescriptorHeap* heap = nullptr; UINT inc = 0; UINT ring = 0;
  ID3D12Resource* mv = nullptr; UINT mvW = 0, mvH = 0;
  ID3D12Resource* out = nullptr; UINT outW = 0, outH = 0;
  ffxContext fsr = nullptr; UINT fsrW = 0, fsrH = 0;                  // FSR context (display size)
  bool dlssOk = false; UINT dlssRw = 0, dlssRh = 0, dlssW = 0, dlssH = 0;   // DLSS feature (render + display size)
  LARGE_INTEGER last = {};
  UINT frames = 0;
  int lastMode = 0;
  LONG lastFrame = -100;   // render frame of the previous upscaler dispatch
  struct Old { ID3D12Resource* res; ffxContext fsr; LONG frame; } old[16] = {};   // replaced, released once the GPU is past them
};
static Gpu g;

static void Retire(ID3D12Resource* res, ffxContext fsr) {
  for (Gpu::Old& o : g.old)
    if (!o.res && !o.fsr) { o.res = res; o.fsr = fsr; o.frame = (LONG)g_rtLogFrame; return; }
}
static void ReleaseRetired() {
  for (Gpu::Old& o : g.old) {
    if ((!o.res && !o.fsr) || (LONG)g_rtLogFrame - o.frame < 10) continue;
    if (o.res) o.res->Release();
    if (o.fsr) c.ffx.DestroyContext(&o.fsr, nullptr);
    o = {};
  }
}

static bool InitStatic() {
  if (g.tried) return g.ok;
  g.tried = true;
  ID3D12Device* dev = Dev();
  if (!dev) { log_line("[ups] no device (vtable %p device %p)\r\n", (void*)psodc::g_origDevVtbl, (void*)g_pMainDevice); return false; }
  EnsureD3DCompilerLoaded();
  if (!g_pfnD3DCompile) { log_line("[ups] D3DCompile unavailable\r\n"); return false; }
  ID3DBlob* cs = nullptr; ID3DBlob* err = nullptr;
  HRESULT hr = g_pfnD3DCompile(kMvHlsl, sizeof(kMvHlsl) - 1, "ups_mv", nullptr, nullptr, "main", "cs_5_1", 0, 0, &cs, &err);
  if (FAILED(hr) || !cs) { log_line("[ups] motion vector shader failed: %s\r\n", err ? (const char*)err->GetBufferPointer() : "?"); if (err) err->Release(); return false; }
  hr = dev->CreateRootSignature(0, cs->GetBufferPointer(), cs->GetBufferSize(), IID_PPV_ARGS(&g.mvRs));
  if (SUCCEEDED(hr)) {
    D3D12_COMPUTE_PIPELINE_STATE_DESC pd = {}; pd.pRootSignature = g.mvRs; pd.CS = { cs->GetBufferPointer(), cs->GetBufferSize() };
    hr = dev->CreateComputePipelineState(&pd, IID_PPV_ARGS(&g.mvPso));
  }
  cs->Release();
  if (FAILED(hr)) { log_line("[ups] motion vector pipeline failed hr=0x%08lX\r\n", (unsigned long)hr); return false; }
  D3D12_DESCRIPTOR_HEAP_DESC hd = {}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = 3 * 16; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
  if (FAILED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g.heap)))) { log_line("[ups] descriptor heap failed\r\n"); return false; }
  g.inc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  QueryPerformanceCounter(&g.last);
  g.ok = true;
  log_line("[ups] upscaler pass ready\r\n");
  return true;
}

static ID3D12Resource* MakeTex(UINT w, UINT h, DXGI_FORMAT f, D3D12_RESOURCE_STATES st) {
  D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = w; d.Height = h; d.DepthOrArraySize = 1; d.MipLevels = 1;
  d.Format = f; d.SampleDesc.Count = 1; d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
  ID3D12Resource* r = nullptr;
  if (FAILED(Dev()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, st, nullptr, IID_PPV_ARGS(&r)))) return nullptr;
  return r;
}

static bool EnsureTextures(UINT rw, UINT rh, UINT dw, UINT dh) {
  if (g.mv && (g.mvW != rw || g.mvH != rh)) { Retire(g.mv, nullptr); g.mv = nullptr; }
  if (!g.mv) { g.mv = MakeTex(rw, rh, DXGI_FORMAT_R16G16_FLOAT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS); g.mvW = rw; g.mvH = rh; }
  if (g.out && (g.outW != dw || g.outH != dh)) { Retire(g.out, nullptr); g.out = nullptr; }
  if (!g.out) { g.out = MakeTex(dw, dh, DXGI_FORMAT_R11G11B10_FLOAT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS); g.outW = dw; g.outH = dh; }
  return g.mv && g.out;
}

static bool EnsureFsr(UINT dw, UINT dh) {
  if (g.fsr && (g.fsrW != dw || g.fsrH != dh)) { Retire(nullptr, g.fsr); g.fsr = nullptr; }
  if (g.fsr) return true;
  ffxCreateBackendDX12Desc be = {};
  be.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12; be.device = Dev();
  ffxCreateContextDescUpscaleVersion ver = {};
  ver.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION; ver.header.pNext = &be.header; ver.version = FFX_UPSCALER_VERSION;
  ffxCreateContextDescUpscale cd = {};
  cd.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE; cd.header.pNext = &ver.header;
  cd.maxRenderSize = { dw, dh };   // any render scale up to native without re-creating
  cd.maxUpscaleSize = { dw, dh };
  cd.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_DEPTH_INVERTED | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE | FFX_UPSCALE_ENABLE_DYNAMIC_RESOLUTION;
  cd.fpMessage = &FfxMessage;
  ffxReturnCode_t r = c.ffx.CreateContext(&g.fsr, &cd.header, nullptr);
  if (r != FFX_API_RETURN_OK) { log_line("[ups] FSR context failed (%u)\r\n", (unsigned)r); g.fsr = nullptr; return false; }
  g.fsrW = dw; g.fsrH = dh;
  ffxQueryGetProviderVersion pv = {}; pv.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
  c.ffx.Query(&g.fsr, &pv.header);
  log_line("[ups] FSR context %ux%u (%s)\r\n", dw, dh, pv.versionName ? pv.versionName : "?");
  return true;
}

static bool EnsureDlss(ID3D12GraphicsCommandList* cl, UINT rw, UINT rh, UINT dw, UINT dh) {
  if (g.dlssOk && g.dlssRw == rw && g.dlssRh == rh && g.dlssW == dw && g.dlssH == dh) return true;
  g.dlssOk = c.dlssCreate(cl, rw, rh, dw, dh) == 1;
  g.dlssRw = rw; g.dlssRh = rh; g.dlssW = dw; g.dlssH = dh;
  log_line("[ups] DLSS feature %ux%u -> %ux%u %s\r\n", rw, rh, dw, dh, g.dlssOk ? "created" : "FAILED");
  return g.dlssOk;
}

// Put the game's compute state back after our passes (they changed heaps, root signature, PSO, arguments).
static void RestoreGameState(BridgeCommandList* self) {
  ID3D12GraphicsCommandList* cl = self->m_pRealCmdList;
  UINT8 kind[16]; memcpy(kind, t_cKind, sizeof(kind)); UINT nConst[16]; memcpy(nConst, t_cConstN, sizeof(nConst));
  if (t_nHeaps) cl->SetDescriptorHeaps(t_nHeaps, t_heaps);
  if (t_csRs) BridgeCmdList_SetComputeRootSignature(self, (ID3D12RootSignature*)t_csRs);   // (clears t_cKind)
  memcpy(t_cKind, kind, sizeof(kind)); memcpy(t_cConstN, nConst, sizeof(nConst));
  for (UINT p = 0; p < 16; ++p) {
    switch (kind[p]) {
      case 1: { D3D12_GPU_DESCRIPTOR_HANDLE h = { t_ctab[p] }; cl->SetComputeRootDescriptorTable(p, h); break; }
      case 2: cl->SetComputeRootConstantBufferView(p, t_ccbv[p]); break;
      case 3: cl->SetComputeRootShaderResourceView(p, t_cVa[p]); break;
      case 4: cl->SetComputeRootUnorderedAccessView(p, t_cVa[p]); break;
      case 5: if (t_cConstN[p]) cl->SetComputeRoot32BitConstants(p, t_cConstN[p], t_cConst[p], 0); break;
    }
  }
  if (t_lastPso) cl->SetPipelineState((ID3D12PipelineState*)t_lastPso);
}

static bool FindBuf(D3D12_GPU_VIRTUAL_ADDRESS va, ID3D12Resource** res, UINT64* off, UINT64* avail) {
  LONG n = g_placedBufCount; if (n > 20000) n = 20000;
  for (LONG k = 0; k < n; ++k) {
    const PlacedBufInfo& q = g_placedBufs[k];
    if (va >= q.va && va < q.va + q.size) { *res = q.res; *off = va - q.va; *avail = q.size - (va - q.va); return true; }
  }
  return false;
}

// Which entry of the game's jitter table moved the camera this frame. The counter the TAA setup reads is not the one
// behind the camera: the two stay a fixed number of entries apart, and that number differs from run to run (and can
// change within one). The camera constants are written after the command list is recorded, so the upscaler cannot
// read them on the CPU; the GPU copies row 6 (the projection jitter) out instead and the distance is measured a few
// frames later. Wrong entry = the whole picture trembles with FSR / DLSS.
struct JitterProbe { LONG frame, ctr; UINT rw, rh; bool used; };
static const int kProbes = 8;
static JitterProbe g_probe[kProbes] = {};
static ID3D12Resource* g_probeBuf = nullptr; static const float* g_probeMem = nullptr;
static UINT JitterIndex(BridgeCommandList* self, D3D12_GPU_VIRTUAL_ADDRESS camVa, LONG ctr, UINT rw, UINT rh, const float* tbl) {
  static UINT s_off = 0, s_seen = 0, s_next = 0;
  if (!g_probeBuf) {
    D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_CUSTOM; hp.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_BACK; hp.MemoryPoolPreference = D3D12_MEMORY_POOL_L0;
    D3D12_RESOURCE_DESC bd = {}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = kProbes * 8; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource* r = nullptr; void* m = nullptr;
    if (FAILED(g_TrueCreateCommittedResource(g_pMainDevice, &hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, __uuidof(ID3D12Resource), (void**)&r)) || !r || FAILED(r->Map(0, nullptr, &m)) || !m) return (UINT)(ctr + s_off) & 7;
    g_probeBuf = r; g_probeMem = (const float*)m;
  }
  const LONG frame = g_rtLogFrame;
  // results the GPU has had time to write, oldest first
  for (int k = 0; k < kProbes; ++k) {
    const UINT s = (s_next + k) % kProbes;
    JitterProbe& pr = g_probe[s];
    if (!pr.used || frame - pr.frame < 4) continue;
    pr.used = false;
    const float px = g_probeMem[2 * s] * pr.rw * 0.5f, py = g_probeMem[2 * s + 1] * pr.rh * 0.5f;
    for (UINT i = 0; i < 8; ++i)
      if (fabsf(px - tbl[2 * i]) < 0.02f && fabsf(py + tbl[2 * i + 1]) < 0.02f) {
        const UINT off = (i - (UINT)pr.ctr) & 7;
        const bool twice = off == s_seen;   // one odd frame is not a new distance
        s_seen = off;
        if (off != s_off && twice) { static volatile LONG s_l = 0; if (InterlockedIncrement(&s_l) <= 20) log_line("[ups] camera jitter is %u entries ahead of the TAA counter (was %u)\r\n", off, s_off); s_off = off; }
        break;
      }
  }
  ID3D12Resource* res; UINT64 off, avail;
  if (FindBuf(camVa, &res, &off, &avail) && avail >= 6 * 16 + 8) {
    const D3D12_RESOURCE_STATES was = ListCurrentState(self, res);
    ListEnsureState(self, res, D3D12_RESOURCE_STATE_COPY_SOURCE);
    self->m_pRealCmdList->CopyBufferRegion(g_probeBuf, (UINT64)s_next * 8, res, off + 6 * 16, 8);
    ListEnsureState(self, res, was);
    g_probe[s_next] = { frame, ctr, rw, rh, true };
    s_next = (s_next + 1) % kProbes;
  }
  return (UINT)(ctr + s_off) & 7;
}

static bool Run(BridgeCommandList* self, int mode) {
  if (!InitStatic()) return false;
  ReleaseRetired();
  const UINT64 tab = t_ctab[kTabParam];
  if (!tab || t_cKind[kTabParam] != 1) return false;
  DescInfo dDepth = {}, dColour = {}, dMotion = {};
  ID3D12Resource* depth = DescTrack_TableRes(tab, kSlotDepth, 1, &dDepth);
  ID3D12Resource* colour = DescTrack_TableRes(tab, kSlotColour, 1, &dColour);
  ID3D12Resource* motion = DescTrack_TableRes(tab, kSlotMotion, 1, &dMotion);
  ID3D12Resource* histA = DescTrack_TableRes(tab, kSlotHistA, 1, nullptr);
  ID3D12Resource* histB = DescTrack_TableRes(tab, kSlotHistB, 1, nullptr);
  const UINT64 camVa = DescTrack_TableCbv(tab, 0);
  const LONG ctr = g_jitterCtr;
  if (!depth || !colour || !motion || !histA || !histB || !camVa || ctr < 0) {
    static volatile LONG s_w = 0; if (InterlockedIncrement(&s_w) <= 5) log_line("[ups] TAA inputs not found (depth %p colour %p motion %p hist %p/%p cam %llX ctr %ld)\r\n", (void*)depth, (void*)colour, (void*)motion, (void*)histA, (void*)histB, (unsigned long long)camVa, (long)ctr);
    return false;
  }
  const D3D12_RESOURCE_DESC rc = colour->GetDesc(), rh = histA->GetDesc();
  const UINT rw = (UINT)rc.Width, rhh = rc.Height, dw = (UINT)rh.Width, dh = rh.Height;
  if (!EnsureTextures(rw, rhh, dw, dh)) return false;
  ID3D12GraphicsCommandList* cl = self->m_pRealCmdList;
  if (mode == 1 ? !EnsureFsr(dw, dh) : !EnsureDlss(cl, rw, rhh, dw, dh)) return false;
  ID3D12Device* dev = Dev();

  // inputs readable by compute (pixel|non-pixel = FFX's COMPUTE_READ; what DLSS expects too)
  const D3D12_RESOURCE_STATES kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
  ListEnsureState(self, depth, kRead);
  ListEnsureState(self, colour, kRead);
  ListEnsureState(self, motion, kRead);

  // 1. motion vectors
  const UINT base = (g.ring++ % 16) * 3;
  D3D12_CPU_DESCRIPTOR_HANDLE c0 = g.heap->GetCPUDescriptorHandleForHeapStart(); c0.ptr += (SIZE_T)base * g.inc;
  D3D12_GPU_DESCRIPTOR_HANDLE g0 = g.heap->GetGPUDescriptorHandleForHeapStart(); g0.ptr += (UINT64)base * g.inc;
  D3D12_SHADER_RESOURCE_VIEW_DESC sv = {}; sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; sv.Texture2D.MipLevels = 1;
  sv.Format = DXGI_FORMAT_R32_FLOAT; dev->CreateShaderResourceView(depth, &sv, c0);
  D3D12_CPU_DESCRIPTOR_HANDLE c1 = c0; c1.ptr += g.inc; sv.Format = dMotion.fmt ? dMotion.fmt : DXGI_FORMAT_R16G16B16A16_FLOAT; dev->CreateShaderResourceView(motion, &sv, c1);
  D3D12_CPU_DESCRIPTOR_HANDLE c2 = c1; c2.ptr += g.inc;
  D3D12_UNORDERED_ACCESS_VIEW_DESC uv = {}; uv.Format = DXGI_FORMAT_R16G16_FLOAT; uv.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D; dev->CreateUnorderedAccessView(g.mv, nullptr, &uv, c2);
  cl->SetDescriptorHeaps(1, &g.heap);
  cl->SetComputeRootSignature(g.mvRs);
  cl->SetPipelineState(g.mvPso);
  cl->SetComputeRootConstantBufferView(0, camVa);
  // the game's jitter in the upscalers' convention (render pixels; the projection moves by (+2x/w, -2y/h) in
  // NDC): minus the table entry, as measured from the camera constants (row 6). FSR and DLSS share it.
  const float* tbl = *(const float* const*)(g_exe + 0x013F4EE8);   // the game's 8-entry jitter table
  const UINT ji = JitterIndex(self, camVa, ctr, rw, rhh, tbl);
  const float jx = -tbl[2 * ji], jy = -tbl[2 * ji + 1];
  struct { UINT w, h; float iw, ih, jx, jy; } pc = { rw, rhh, 1.0f / rw, 1.0f / rhh, jx / rw, jy / rhh };
  cl->SetComputeRoot32BitConstants(1, 6, &pc, 0);
  cl->SetComputeRootDescriptorTable(2, g0);
  cl->Dispatch((rw + 7) / 8, (rhh + 7) / 8, 1);
  D3D12_RESOURCE_BARRIER b = {}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition.pResource = g.mv; b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  b.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS; b.Transition.StateAfter = kRead;
  cl->ResourceBarrier(1, &b);

  // 2. the upscaler
  LARGE_INTEGER now, fq; QueryPerformanceCounter(&now); QueryPerformanceFrequency(&fq);
  float dt = (float)((now.QuadPart - g.last.QuadPart) * 1000.0 / fq.QuadPart); g.last = now;
  if (dt <= 0.0f || dt > 200.0f) dt = 16.6f;
  // new history after a pause (option switched, loading, menus without the 3D view)
  const LONG frame = g_rtLogFrame;
  const bool reset = g.frames == 0 || mode != g.lastMode || frame - g.lastFrame > 2;
  g.lastFrame = frame; g.lastMode = mode;
  int res = 0;
  if (mode == 1) {
    ffxDispatchDescUpscale dd = {};
    dd.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
    dd.commandList = cl;
    dd.color = ffxApiGetResourceDX12(colour, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    dd.depth = ffxApiGetResourceDX12(depth, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    dd.motionVectors = ffxApiGetResourceDX12(g.mv, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    dd.output = ffxApiGetResourceDX12(g.out, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
    dd.jitterOffset = { jx, jy };
    dd.motionVectorScale = { (float)rw, (float)rhh };
    dd.renderSize = { rw, rhh };
    dd.upscaleSize = { dw, dh };
    const LONG sharp = gfxopt::g_fsrSharp;   // GRAPHICS > FSR SHARPNESS, percent
    dd.enableSharpening = sharp > 0; dd.sharpness = sharp / 100.0f;
    dd.frameTimeDelta = dt;
    dd.preExposure = 1.0f;
    dd.reset = reset;
    dd.cameraNear = 0.1f; dd.cameraFar = 55000.0f;
    dd.cameraFovAngleVertical = 1.1f;
    dd.viewSpaceToMetersFactor = 1.0f;
    const ffxReturnCode_t r = c.ffx.Dispatch(&g.fsr, &dd.header);
    res = r == FFX_API_RETURN_OK ? 1 : -(int)r;
  } else {
    RlDlssEval e = {};
    e.color = colour; e.depth = depth; e.motion = g.mv; e.output = g.out;
    e.jitterX = jx; e.jitterY = jy;
    e.mvScaleX = (float)rw; e.mvScaleY = (float)rhh;
    e.renderW = rw; e.renderH = rhh;
    e.reset = reset ? 1 : 0;
    e.frameTimeMs = dt;
    res = c.dlssEval(cl, &e);
  }
  b.Transition.StateBefore = kRead; b.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  cl->ResourceBarrier(1, &b);
  if (res != 1) { static volatile LONG s_e = 0; if (InterlockedIncrement(&s_e) <= 5) log_line("[ups] %s dispatch failed (%d)\r\n", mode == 1 ? "FSR" : "DLSS", res); }
  ++g.frames;

  // 3. result -> both history buffers
  D3D12_RESOURCE_BARRIER ob = b; ob.Transition.pResource = g.out; ob.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS; ob.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
  cl->ResourceBarrier(1, &ob);
  for (ID3D12Resource* h : { histA, histB }) {
    const D3D12_RESOURCE_STATES was = ListCurrentState(self, h);
    ListEnsureState(self, h, D3D12_RESOURCE_STATE_COPY_DEST);
    cl->CopyResource(h, g.out);
    ListEnsureState(self, h, was);
  }
  ob.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE; ob.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  cl->ResourceBarrier(1, &ob);

  RestoreGameState(self);
  { static volatile LONG s_l = 0; if (InterlockedIncrement(&s_l) <= 3) log_line("[ups] %s %ux%u -> %ux%u jitter[%u] %.4f %.4f\r\n", mode == 1 ? c.fsrName : "DLSS", rw, rhh, dw, dh, ji, jx, jy); }
  return true;
}

// Hook in the game's TAA constant setup: remember the frame counter it takes the jitter index from.
static void Install(HMODULE hExe) {
  g_exe = (uintptr_t)hExe;
  uint8_t* site = (uint8_t*)hExe + 0x00155FC8;   // mov ecx,[rbx+60h] ; vxorps xmm0,xmm0,xmm0
  static const uint8_t kSite[] = { 0x8B, 0x4B, 0x60, 0xC5, 0xF8, 0x57, 0xC0 };
  const uint8_t* tblPtr = (const uint8_t*)hExe + 0x013F4EE8;
  if (memcmp(site, kSite, sizeof(kSite)) != 0 || site[7] != 0x89 || *(const uintptr_t*)tblPtr == 0) {
    log_line("[ups] WARNING: unexpected TAA setup code; upscalers unavailable\r\n");
    return;
  }
  uint8_t* mem = (uint8_t*)AllocateNearAddress(site, 0x40);
  if (!mem) return;
  DWORD old = 0; VirtualProtect(mem, 0x40, PAGE_EXECUTE_READWRITE, &old);
  uint8_t* q = mem;
  *q++ = 0x8B; *q++ = 0x4B; *q++ = 0x60;                       // mov ecx, [rbx+60h]
  *q++ = 0x50;                                                  // push rax
  *q++ = 0x48; *q++ = 0xB8; { void* p = (void*)&g_jitterCtr; memcpy(q, &p, 8); q += 8; }   // mov rax, &g_jitterCtr
  *q++ = 0x89; *q++ = 0x08;                                     // mov [rax], ecx
  *q++ = 0x58;                                                  // pop rax
  *q++ = 0xC5; *q++ = 0xF8; *q++ = 0x57; *q++ = 0xC0;           // vxorps xmm0, xmm0, xmm0
  q = gfxopt::EmitJmpAbs(q, site + sizeof(kSite));
  FlushInstructionCache(GetCurrentProcess(), mem, 0x40);
  if (gfxopt::WriteJmpRel(site, mem, sizeof(kSite))) log_line("[ups] TAA jitter hook installed\r\n");
}

// ONRUSH_TAA_DUMP=1 (diagnostic): the constants of a few TAA dispatches are copied on the GPU, right before the
// dispatch, into a readback buffer and printed a few frames later (the game fills them after recording).
static const UINT kRbChunk = 80 * 16;   // rows 0..79 of one constant buffer
struct Pending { LONG n; LONG frame; LONG ctr; int count; char tag[8][16]; };
static Pending g_pend = {};
static volatile LONG g_pendReady = 0;
static ID3D12Resource* g_rb = nullptr; static const uint8_t* g_rbMem = nullptr;
static void Dump(BridgeCommandList* self) {
  static const bool s_on = GetEnvironmentVariableA("ONRUSH_TAA_DUMP", nullptr, 0) > 0;
  if (!s_on || g_pendReady) return;
  static volatile LONG s_n = 0; LONG n = InterlockedIncrement(&s_n);
  if (!((n >= 1100 && n < 1104) || (n > 1104 && n % 600 == 0))) return;
  if (!g_rb) {
    D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_CUSTOM; hp.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_BACK; hp.MemoryPoolPreference = D3D12_MEMORY_POOL_L0;
    D3D12_RESOURCE_DESC bd = {}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = 8 * kRbChunk; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource* r = nullptr; void* m = nullptr;
    if (FAILED(g_TrueCreateCommittedResource(g_pMainDevice, &hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, __uuidof(ID3D12Resource), (void**)&r)) || !r || FAILED(r->Map(0, nullptr, &m)) || !m) return;
    g_rb = r; g_rbMem = (const uint8_t*)m;
  }
  Pending pd = {}; pd.n = n; pd.frame = (LONG)g_rtLogFrame; pd.ctr = g_jitterCtr;
  auto grab = [&](D3D12_GPU_VIRTUAL_ADDRESS va, const char* tag) {
    if (!va || pd.count >= 8) return;
    ID3D12Resource* res; UINT64 off, av;
    if (!FindBuf(va, &res, &off, &av)) return;
    UINT64 len = av < kRbChunk ? av : kRbChunk;
    D3D12_RESOURCE_STATES was = ListCurrentState(self, res);
    ListEnsureState(self, res, D3D12_RESOURCE_STATE_COPY_SOURCE);
    self->m_pRealCmdList->CopyBufferRegion(g_rb, (UINT64)pd.count * kRbChunk, res, off, len);
    ListEnsureState(self, res, was);
    strcpy_s(pd.tag[pd.count], tag); ++pd.count;
  };
  for (UINT p = 0; p < 16; ++p) {
    char t[16]; sprintf_s(t, "root%u", p); grab(t_ccbv[p], t);
    if (t_ctab[p]) for (UINT k = 0; k < 4; ++k) { sprintf_s(t, "tab%u.cb%u", p, k); grab(DescTrack_TableCbv(t_ctab[p], k), t); }
    if (t_ctab[p]) DescTrack_LogTable("taa", p, t_ctab[p], 24);
  }
  g_pend = pd; InterlockedExchange(&g_pendReady, 1);
}

}  // namespace ups

static void Ups_OnExecute() {
  using namespace ups;
  if (!g_pendReady || g_rtLogFrame < g_pend.frame + 6) return;
  const Pending& pd = g_pend;
  char b[200]; sprintf_s(b, "[taa] ---- dispatch #%ld frame %ld jitter counter %ld\r\n", (long)pd.n, (long)pd.frame, (long)pd.ctr); log_line("%s", b);
  static const int kRows[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 35, 40, 41, 42, 43, 61, 65, 68, 75, 76, 77, 78, 79 };
  for (int i = 0; i < pd.count; ++i)
    for (int r : kRows) {
      const float* f = (const float*)(g_rbMem + (size_t)i * kRbChunk + r * 16); const UINT* u = (const UINT*)f;
      sprintf_s(b, "[taa] %s row%d %g %g %g %g | %08X %08X %08X %08X\r\n", pd.tag[i], r, f[0], f[1], f[2], f[3], u[0], u[1], u[2], u[3]); log_line("%s", b);
    }
  InterlockedExchange(&g_pendReady, 0);
}

static bool Upscaler_OnDispatch(BridgeCommandList* self, UINT gx, UINT gy, UINT gz) {
  if (!ups::IsTaa()) return false;
  ups::Dump(self);
  if (self->m_type != D3D12_COMMAND_LIST_TYPE_DIRECT) return false;
  const int mode = ups::Mode();
  if (mode == 0) return false;
  // The game's pass still runs: besides the colour history it writes the display-resolution depth and the
  // history weight that depth of field / motion blur read later. FSR or DLSS then replaces the colour.
  LONG bc = BcBegin(self, 'D', gx, gy, gz);
  self->m_pRealCmdList->Dispatch(gx, gy, gz);
  BcEnd(self, bc);
  if (capn::On()) capn::Begin(self->m_pRealCmdList, "Port: upscaler (DLSS/FSR)");
  ups::Run(self, mode);
  if (capn::On()) self->m_pRealCmdList->EndEvent();
  return true;
}
