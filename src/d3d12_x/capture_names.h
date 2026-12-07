// ---------------------------------------------------------------------------
// Names for frame captures (RenderDoc, PIX). On only when one of them is attached to the process, or with
// ONRUSH_CAPTURE_NAMES=1 (any other tool); nothing is recorded otherwise.
//  - pipelines: "VS <hash> PS <hash>" / "CS <hash>"; the hash is the file name in shaders\translated\<hash>.hlsl
//  - resources: size, format, usage and creation order
//  - event list: one group per render target change or run of dispatches, a marker when the pipeline changes
// Included by bridge_cmdlist.h right after BridgeCommandList.
// ---------------------------------------------------------------------------
#pragma once
#include <string>

namespace capn {

static inline bool On() {
    static const bool s_on = GetModuleHandleW(L"renderdoc.dll") || GetModuleHandleW(L"WinPixGpuCapturer.dll") || GetEnvironmentVariableA("ONRUSH_CAPTURE_NAMES", nullptr, 0) > 0;
    return s_on;
}

// Queue order. The game submits compute work whose Wait is only satisfied by a Signal submitted later on another
// queue (valid in D3D12). A capture stores the submissions in call order and the replay runs them in that order, so
// the waiting work would read the constants of the previous frame. While a capture tool is attached, a queue that
// meets such a Wait keeps its submissions here, in order, and sends them once the matching Signal was submitted.
// Safety: they go out anyway after 300 ms, before a present, and when one of their lists is about to be reset.
typedef void(STDMETHODCALLTYPE *PFN_QExec)(ID3D12CommandQueue *, UINT, ID3D12CommandList *const *);
typedef HRESULT(STDMETHODCALLTYPE *PFN_QFence)(ID3D12CommandQueue *, ID3D12Fence *, UINT64);
struct QOp { char op; ID3D12Fence* f; UINT64 v; std::vector<ID3D12CommandList*> lists; ULONGLONG t; };
struct QCtx { PFN_QExec exec; PFN_QFence sig, wait; };
static QCtx g_q = {};
static std::unordered_map<ID3D12CommandQueue*, std::vector<QOp>> g_pend; static std::unordered_map<ID3D12Fence*, UINT64> g_sent;
static SRWLOCK g_qLock = SRWLOCK_INIT; static volatile LONG g_qPending = 0, g_qHeld = 0, g_qForcedTime = 0, g_qForcedReset = 0, g_qForcedPresent = 0;
static bool QRun(ID3D12CommandQueue* q, QOp& o, bool force) {
    if (o.op == 'W') {
        auto it = g_sent.find(o.f);
        if (!force && !(it != g_sent.end() && it->second >= o.v) && o.f->GetCompletedValue() < o.v) return false;
        g_q.wait(q, o.f, o.v);
    } else if (o.op == 'S') { g_q.sig(q, o.f, o.v); g_sent[o.f] = o.v; }
    else g_q.exec(q, (UINT)o.lists.size(), o.lists.data());
    return true;
}
static void QDrain() {
    for (bool any = true; any;) {
        any = false;
        for (auto& p : g_pend) {
            size_t n = 0;
            while (n < p.second.size() && QRun(p.first, p.second[n], false)) ++n;
            if (n) { p.second.erase(p.second.begin(), p.second.begin() + n); InterlockedAdd(&g_qPending, -(LONG)n); any = true; }
        }
    }
}
static void QForce(volatile LONG* counter) {
    QDrain();
    for (auto& p : g_pend) {
        if (p.second.empty()) continue;
        InterlockedIncrement(counter);
        for (auto& o : p.second) QRun(p.first, o, true);
        InterlockedAdd(&g_qPending, -(LONG)p.second.size()); p.second.clear();
    }
}
static DWORD WINAPI QThread(void*) {
    for (ULONGLONG lastLog = 0;;) {
        Sleep(1);
        if (g_qPending) {
            AcquireSRWLockExclusive(&g_qLock);
            QDrain();
            ULONGLONG now = GetTickCount64(); bool old = false;
            for (auto& p : g_pend) if (!p.second.empty() && now - p.second[0].t > 300) old = true;
            if (old) QForce(&g_qForcedTime);
            ReleaseSRWLockExclusive(&g_qLock);
        }
        ULONGLONG now = GetTickCount64();
        if (now - lastLog > 10000) { lastLog = now; log_line("[capture] queue order: held %ld, forced by time %ld, by list reset %ld, by present %ld\r\n", g_qHeld, g_qForcedTime, g_qForcedReset, g_qForcedPresent); }
    }
}
static HRESULT QSubmit(ID3D12CommandQueue* q, char op, ID3D12Fence* f, UINT64 v, UINT n, ID3D12CommandList* const* lists) {
    AcquireSRWLockExclusive(&g_qLock);
    static bool s_thread = false; if (!s_thread) { s_thread = true; CloseHandle(CreateThread(nullptr, 0, QThread, nullptr, 0, nullptr)); }
    QOp o{ op, f, v, std::vector<ID3D12CommandList*>(lists, lists + n), GetTickCount64() };
    auto& pend = g_pend[q]; HRESULT hr = S_OK;
    if (!pend.empty() || !QRun(q, o, false)) {
        if (pend.empty()) InterlockedIncrement(&g_qHeld);
        pend.push_back(std::move(o)); InterlockedIncrement(&g_qPending);
    }
    if (g_qPending) QDrain();
    ReleaseSRWLockExclusive(&g_qLock);
    return hr;
}
static void QBeforeReset(ID3D12CommandList* l) {
    if (!g_qPending) return;
    AcquireSRWLockExclusive(&g_qLock);
    bool hit = false;
    for (auto& p : g_pend) for (auto& o : p.second) for (auto* x : o.lists) if (x == l) hit = true;
    if (hit) QForce(&g_qForcedReset);
    ReleaseSRWLockExclusive(&g_qLock);
}
static void QBeforePresent() {
    for (int i = 0; i < 200 && g_qPending; ++i) Sleep(1);
    if (!g_qPending) return;
    AcquireSRWLockExclusive(&g_qLock); QForce(&g_qForcedPresent); ReleaseSRWLockExclusive(&g_qLock);
}

static std::unordered_map<void*, std::string> g_pso; static SRWLOCK g_psoLock = SRWLOCK_INIT;

static void SetObjName(ID3D12Object* o, const char* s) {
    wchar_t w[256]; size_t n = 0;
    for (; s[n] && n < 255; ++n) w[n] = (unsigned char)s[n];
    w[n] = 0;
    o->SetName(w);
}

static void NamePso(void* pso, const char* name) {
    if (!On() || !pso) return;
    SetObjName((ID3D12Object*)pso, name);
    AcquireSRWLockExclusive(&g_psoLock); g_pso[pso] = name; ReleaseSRWLockExclusive(&g_psoLock);
}

static std::string PsoName(void* pso) {
    std::string s;
    AcquireSRWLockShared(&g_psoLock);
    auto it = g_pso.find(pso); if (it != g_pso.end()) s = it->second;
    ReleaseSRWLockShared(&g_psoLock);
    return s;
}

static const char* Fmt(DXGI_FORMAT f, char* buf, size_t n) {
    switch (f) {
        case DXGI_FORMAT_R32G32B32A32_FLOAT: return "RGBA32F";
        case DXGI_FORMAT_R16G16B16A16_TYPELESS: return "RGBA16";
        case DXGI_FORMAT_R16G16B16A16_FLOAT: return "RGBA16F";
        case DXGI_FORMAT_R16G16B16A16_UNORM: return "RGBA16_UNORM";
        case DXGI_FORMAT_R32G32_FLOAT: return "RG32F";
        case DXGI_FORMAT_R32G8X24_TYPELESS: case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: return "D32S8";
        case DXGI_FORMAT_R10G10B10A2_TYPELESS: case DXGI_FORMAT_R10G10B10A2_UNORM: return "RGB10A2";
        case DXGI_FORMAT_R11G11B10_FLOAT: return "R11G11B10F";
        case DXGI_FORMAT_R8G8B8A8_TYPELESS: case DXGI_FORMAT_R8G8B8A8_UNORM: return "RGBA8";
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return "RGBA8_SRGB";
        case DXGI_FORMAT_R16G16_FLOAT: return "RG16F";
        case DXGI_FORMAT_R16G16_UNORM: return "RG16_UNORM";
        case DXGI_FORMAT_R32_TYPELESS: return "R32";
        case DXGI_FORMAT_D32_FLOAT: return "D32";
        case DXGI_FORMAT_R32_FLOAT: return "R32F";
        case DXGI_FORMAT_R32_UINT: return "R32UI";
        case DXGI_FORMAT_R24G8_TYPELESS: case DXGI_FORMAT_D24_UNORM_S8_UINT: return "D24S8";
        case DXGI_FORMAT_R8G8_UNORM: return "RG8";
        case DXGI_FORMAT_R16_TYPELESS: return "R16";
        case DXGI_FORMAT_R16_FLOAT: return "R16F";
        case DXGI_FORMAT_D16_UNORM: return "D16";
        case DXGI_FORMAT_R16_UNORM: return "R16_UNORM";
        case DXGI_FORMAT_R8_TYPELESS: case DXGI_FORMAT_R8_UNORM: return "R8";
        case DXGI_FORMAT_BC1_UNORM: case DXGI_FORMAT_BC1_UNORM_SRGB: case DXGI_FORMAT_BC1_TYPELESS: return "BC1";
        case DXGI_FORMAT_BC2_UNORM: case DXGI_FORMAT_BC2_UNORM_SRGB: case DXGI_FORMAT_BC2_TYPELESS: return "BC2";
        case DXGI_FORMAT_BC3_UNORM: case DXGI_FORMAT_BC3_UNORM_SRGB: case DXGI_FORMAT_BC3_TYPELESS: return "BC3";
        case DXGI_FORMAT_BC4_UNORM: case DXGI_FORMAT_BC4_SNORM: case DXGI_FORMAT_BC4_TYPELESS: return "BC4";
        case DXGI_FORMAT_BC5_UNORM: case DXGI_FORMAT_BC5_SNORM: case DXGI_FORMAT_BC5_TYPELESS: return "BC5";
        case DXGI_FORMAT_BC6H_UF16: case DXGI_FORMAT_BC6H_SF16: case DXGI_FORMAT_BC6H_TYPELESS: return "BC6H";
        case DXGI_FORMAT_BC7_UNORM: case DXGI_FORMAT_BC7_UNORM_SRGB: case DXGI_FORMAT_BC7_TYPELESS: return "BC7";
        default: sprintf_s(buf, n, "fmt%d", (int)f); return buf;
    }
}

// Call before WrapResource; a name the game sets later replaces this one.
static void NameResource(void* res, const D3D12_RESOURCE_DESC& d, D3D12_HEAP_TYPE heap) {
    if (!On() || !res) return;
    static volatile LONG s_n = 0;
    const LONG id = InterlockedIncrement(&s_n);
    char b[200], fb[16];
    const char* hp = heap == D3D12_HEAP_TYPE_UPLOAD ? " upload" : (heap == D3D12_HEAP_TYPE_READBACK ? " readback" : "");
    const char* uav = (d.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) ? " UAV" : "";
    if (d.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) {
        sprintf_s(b, "Buf %llu bytes%s%s #%ld", (unsigned long long)d.Width, uav, hp, (long)id);
    } else {
        char dim[48];
        const char* rt = (d.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) ? " RT" : ((d.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) ? " DS" : "");
        if (d.DepthOrArraySize > 1) sprintf_s(dim, "%llux%ux%u", (unsigned long long)d.Width, d.Height, (unsigned)d.DepthOrArraySize);
        else sprintf_s(dim, "%llux%u", (unsigned long long)d.Width, d.Height);
        sprintf_s(b, "%s %s %s%s%s #%ld", d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? "Tex3D" : "Tex", dim, Fmt(d.Format, fb, sizeof(fb)), rt, uav, (long)id);
    }
    SetObjName((ID3D12Object*)res, b);
}

// Metadata 1 = plain 8-bit string (PIX_EVENT_ANSI_VERSION), size with the terminator
static void Begin(ID3D12GraphicsCommandList* cl, const char* s) { cl->BeginEvent(1, s, (UINT)strlen(s) + 1); }
static void Marker(ID3D12GraphicsCommandList* cl, const char* s) { cl->SetMarker(1, s, (UINT)strlen(s) + 1); }

enum { kNone = 0, kTargets = 1, kCompute = 2 };

static void CloseRegion(BridgeCommandList* l) {
    if (l->m_capRegion != kNone && l->m_pRealCmdList) l->m_pRealCmdList->EndEvent();
    l->m_capRegion = kNone; l->m_capPso = nullptr;
}

static void OnReset(BridgeCommandList* l) { l->m_capRegion = kNone; l->m_capPso = nullptr; l->m_capRt = nullptr; l->m_capRtN = 0; l->m_capDepth = false; }

static void OnTargets(BridgeCommandList* l, ID3D12Resource* rt0, UINT n, bool depth) {
    if (!On()) return;
    if (l->m_capRegion == kTargets) CloseRegion(l);
    l->m_capRt = rt0; l->m_capRtN = n; l->m_capDepth = depth;
}

static void PsoMarker(BridgeCommandList* l, void* pso) {
    if (pso == l->m_capPso) return;
    l->m_capPso = pso;
    const std::string s = PsoName(pso);
    if (!s.empty()) Marker(l->m_pRealCmdList, s.c_str());
}

// Before a draw / dispatch that will be recorded
static void OnDraw(BridgeCommandList* l, void* pso, const D3D12_VIEWPORT& vp) {
    if (!On()) return;
    if (l->m_capRegion != kTargets) {
        CloseRegion(l);
        char b[160], fb[16]; D3D12_RESOURCE_DESC d = {};
        if (l->m_capRtN && l->m_capRt && SafeGetResourceDesc(l->m_capRt, &d))
            sprintf_s(b, "Draw: %llux%u %s%s%s", (unsigned long long)d.Width, d.Height, Fmt(d.Format, fb, sizeof(fb)), l->m_capRtN > 1 ? " + more targets" : "", l->m_capDepth ? " + depth" : "");
        else if (l->m_capRtN) sprintf_s(b, "Draw: unknown target%s", l->m_capDepth ? " + depth" : "");
        else sprintf_s(b, "Draw: %s, viewport %.0fx%.0f", l->m_capDepth ? "depth only" : "no target", vp.Width, vp.Height);
        Begin(l->m_pRealCmdList, b);
        l->m_capRegion = kTargets;
    }
    PsoMarker(l, pso);
}

static void OnDispatch(BridgeCommandList* l, void* pso) {
    if (!On()) return;
    if (l->m_capRegion != kCompute) { CloseRegion(l); Begin(l->m_pRealCmdList, l->m_type == D3D12_COMMAND_LIST_TYPE_COMPUTE ? "Async compute" : "Compute"); l->m_capRegion = kCompute; }
    PsoMarker(l, pso);
}

}  // namespace capn
