// Draws the overlay's card and room strip (overlay.inc) into the game's back buffer, right before Present, so it is part of
// the game's picture (captures, recordings, any window mode) and not a window over it.
//
// Each is a premultiplied BGRA bitmap the overlay thread renders with GDI+ (overlay::g_frames). Here it is
// uploaded to a small texture of its own when it changes (rarely) and drawn as one alpha-blended quad,
// with its own root signature / pipeline on the direct queue. Own command lists and allocators: nothing of
// the game's state is touched. The back buffer goes to RENDER_TARGET for the draw and ends in PRESENT.
namespace ovg {
static bool g_failed = false;
static ID3D12RootSignature *g_rs = nullptr;
static ID3D12PipelineState *g_pso = nullptr;
static DXGI_FORMAT g_psoFmt = DXGI_FORMAT_UNKNOWN;
static ID3D12DescriptorHeap *g_srvHeap = nullptr, *g_rtvHeap = nullptr;
struct Tex {
  ID3D12Resource *tex = nullptr, *up = nullptr;
  int w = 0, h = 0;
  D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COPY_DEST;
  LONG uploadedGen = -1;
};
static Tex g_tx[overlay::kFrames];
static UINT g_srvInc = 0;
static ID3D12CommandAllocator *g_alloc[4] = {};
static ID3D12GraphicsCommandList *g_cl = nullptr;
static ID3D12Fence *g_fence = nullptr;
static HANDLE g_ev = nullptr;
static UINT64 g_fv = 0, g_allocFv[4] = {};
static UINT g_ring = 0;
static UINT g_rtvInc = 0;

static const char kHlsl[] = R"HLSL(
cbuffer C : register(b0) { float4 rect; float alpha; };
Texture2D T : register(t0);
SamplerState S : register(s0);
struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; };
V VS(uint id : SV_VertexID) {
  float2 u = float2(id & 1, id >> 1);
  V o; o.uv = u;
  float2 p = lerp(rect.xy, rect.zw, u);
  o.p = float4(p.x, p.y, 0, 1);
  return o;
}
float4 PS(V i) : SV_Target { return T.Sample(S, i.uv) * alpha; }
)HLSL";

// The bridge patches descriptor-heap vtables to the Durango ABI (handle returned in RAX, no hidden struct pointer).
static D3D12_CPU_DESCRIPTOR_HANDLE HeapCpu(ID3D12DescriptorHeap *h) {
  typedef UINT64 (STDMETHODCALLTYPE *F)(void *);
  D3D12_CPU_DESCRIPTOR_HANDLE r; r.ptr = (SIZE_T)((F)(*(void ***)h)[9])(h); return r;
}
static D3D12_GPU_DESCRIPTOR_HANDLE HeapGpu(ID3D12DescriptorHeap *h) {
  typedef UINT64 (STDMETHODCALLTYPE *F)(void *);
  D3D12_GPU_DESCRIPTOR_HANDLE r; r.ptr = ((F)(*(void ***)h)[10])(h); return r;
}

static void WaitFence(UINT64 v) {
  if (!g_fence || g_fence->GetCompletedValue() >= v) return;
  g_fence->SetEventOnCompletion(v, g_ev);
  WaitForSingleObject(g_ev, 2000);
}

static bool Init(DXGI_FORMAT fmt) {
  ID3D12Device *dev = g_pMainDevice;
  if (!dev) return false;
  if (!g_cl) {
    for (int i = 0; i < 4; ++i)
      if (FAILED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), (void **)&g_alloc[i]))) return false;
    if (FAILED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_alloc[0], nullptr, __uuidof(ID3D12GraphicsCommandList), (void **)&g_cl))) return false;
    g_cl->Close();
    if (FAILED(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), (void **)&g_fence))) return false;
    g_ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    D3D12_DESCRIPTOR_HEAP_DESC hd = {};
    hd.NumDescriptors = overlay::kFrames;
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(dev->CreateDescriptorHeap(&hd, __uuidof(ID3D12DescriptorHeap), (void **)&g_srvHeap))) return false;
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    if (FAILED(dev->CreateDescriptorHeap(&hd, __uuidof(ID3D12DescriptorHeap), (void **)&g_rtvHeap))) return false;
    g_srvInc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    D3D12_DESCRIPTOR_RANGE range = {};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 1;
    D3D12_ROOT_PARAMETER rp[2] = {};
    rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rp[0].Constants.Num32BitValues = 5;
    rp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rp[1].DescriptorTable.NumDescriptorRanges = 1;
    rp[1].DescriptorTable.pDescriptorRanges = &range;
    rp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC ss = {};
    ss.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    ss.AddressU = ss.AddressV = ss.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    ss.MaxLOD = D3D12_FLOAT32_MAX;
    ss.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC rd = {};
    rd.NumParameters = 2;
    rd.pParameters = rp;
    rd.NumStaticSamplers = 1;
    rd.pStaticSamplers = &ss;
    ID3DBlob *sig = nullptr, *err = nullptr;
    HRESULT hr = D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err);
    if (SUCCEEDED(hr)) hr = dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&g_rs);
    if (sig) sig->Release();
    if (err) err->Release();
    if (FAILED(hr)) { log_line("[ovg] root signature failed 0x%08lX\r\n", (unsigned long)hr); return false; }
    g_rtvInc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
  }
  if (!g_pso || g_psoFmt != fmt) {
    if (g_pso) { g_pso->Release(); g_pso = nullptr; }
    ID3DBlob *vs = nullptr, *ps = nullptr;
    ID3DBlob *e1 = nullptr;
    EnsureD3DCompilerLoaded();
    if (!g_pfnD3DCompile) { log_line("[ovg] no shader compiler\r\n"); return false; }
    HRESULT h1 = g_pfnD3DCompile(kHlsl, sizeof(kHlsl) - 1, "ovg", nullptr, nullptr, "VS", "vs_5_0", 0, 0, &vs, &e1);
    if (e1) { e1->Release(); e1 = nullptr; }
    HRESULT h2 = g_pfnD3DCompile(kHlsl, sizeof(kHlsl) - 1, "ovg", nullptr, nullptr, "PS", "ps_5_0", 0, 0, &ps, &e1);
    if (e1) e1->Release();
    if (FAILED(h1) || FAILED(h2)) { log_line("[ovg] shader compile failed\r\n"); if (vs) vs->Release(); if (ps) ps->Release(); return false; }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd = {};
    pd.pRootSignature = g_rs;
    pd.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    pd.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    pd.BlendState.RenderTarget[0].BlendEnable = TRUE;
    pd.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_ONE;
    pd.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    pd.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
    pd.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
    pd.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    pd.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
    pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pd.SampleMask = UINT_MAX;
    pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pd.RasterizerState.DepthClipEnable = TRUE;
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1;
    pd.RTVFormats[0] = fmt;
    pd.SampleDesc.Count = 1;
    HRESULT hr = dev->CreateGraphicsPipelineState(&pd, __uuidof(ID3D12PipelineState), (void **)&g_pso);
    vs->Release();
    ps->Release();
    if (FAILED(hr)) { log_line("[ovg] pipeline failed 0x%08lX\r\n", (unsigned long)hr); return false; }
    g_psoFmt = fmt;
    log_line("[ovg] ready (format %d)\r\n", (int)fmt);
  }
  return true;
}

// Texture + upload buffer for a w x h frame (GPU idle first: the old ones may still be in use).
static bool EnsureTexture(int i, int w, int h) {
  Tex &x = g_tx[i];
  if (x.tex && x.w == w && x.h == h) return true;
  WaitFence(g_fv);
  if (x.tex) { x.tex->Release(); x.tex = nullptr; }
  if (x.up) { x.up->Release(); x.up = nullptr; }
  ID3D12Device *dev = g_pMainDevice;
  D3D12_HEAP_PROPERTIES hp = {};
  hp.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC rd = {};
  rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  rd.Width = w; rd.Height = h; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
  rd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  rd.SampleDesc.Count = 1;
  rd.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
  if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, __uuidof(ID3D12Resource), (void **)&x.tex))) return false;
  x.state = D3D12_RESOURCE_STATE_COPY_DEST;
  UINT64 total = 0;
  dev->GetCopyableFootprints(&rd, 0, 1, 0, nullptr, nullptr, nullptr, &total);
  hp.Type = D3D12_HEAP_TYPE_UPLOAD;
  D3D12_RESOURCE_DESC bd = {};
  bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  bd.Width = total; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1;
  bd.SampleDesc.Count = 1;
  bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, __uuidof(ID3D12Resource), (void **)&x.up))) return false;
  D3D12_SHADER_RESOURCE_VIEW_DESC sv = {};
  sv.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  sv.Texture2D.MipLevels = 1;
  D3D12_CPU_DESCRIPTOR_HANDLE sc = HeapCpu(g_srvHeap);
  sc.ptr += (SIZE_T)i * g_srvInc;
  dev->CreateShaderResourceView(x.tex, &sv, sc);
  x.w = w; x.h = h;
  x.uploadedGen = -1;
  return true;
}

static D3D12_RESOURCE_BARRIER Trans(ID3D12Resource *r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
  D3D12_RESOURCE_BARRIER x = {};
  x.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  x.Transition.pResource = r;
  x.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  x.Transition.StateBefore = a;
  x.Transition.StateAfter = b;
  return x;
}

// Called every frame right before Present. Draws what is up; the back buffer is then left in PRESENT state (and
// tracked as such).
static void Draw(ID3D12Resource *bb) {
  if (!bb || !g_pMainDevice || !g_pDirectCommandQueue) return;
  D3D12_RESOURCE_DESC bdsc = {};
  if (!SafeGetResourceDesc(bb, &bdsc)) return;
  overlay::g_bbW = (LONG)bdsc.Width;
  overlay::g_bbH = (LONG)bdsc.Height;
  if ((!overlay::g_frames[0].vis && !overlay::g_frames[1].vis && !overlay::g_frames[2].vis && !overlay::g_frames[3].vis) || g_failed) return;

  DXGI_FORMAT fmt = bdsc.Format;
  if (fmt == DXGI_FORMAT_R8G8B8A8_TYPELESS) fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
  else if (fmt == DXGI_FORMAT_B8G8R8A8_TYPELESS) fmt = DXGI_FORMAT_B8G8R8A8_UNORM;
  else if (fmt == DXGI_FORMAT_R10G10B10A2_TYPELESS) fmt = DXGI_FORMAT_R10G10B10A2_UNORM;
  if (!Init(fmt)) { g_failed = true; log_line("[ovg] init failed; the card will not be drawn in the game\r\n"); return; }

  // current pixels
  struct Now { bool on = false, fresh = false; int x = 0, y = 0, w = 0, h = 0; LONG gen = 0, alpha = 0; std::vector<uint32_t> px; };
  Now now[overlay::kFrames];
  AcquireSRWLockShared(&overlay::g_fLock);
  for (int i = 0; i < overlay::kFrames; ++i) {
    const overlay::Frame &f = overlay::g_frames[i];
    Now &n = now[i];
    n.x = f.x; n.y = f.y; n.w = f.w; n.h = f.h; n.gen = f.gen; n.alpha = f.alpha;
    n.on = f.vis && n.w > 0 && n.h > 0;
    n.fresh = n.on && (n.gen != g_tx[i].uploadedGen || !g_tx[i].tex || g_tx[i].w != n.w || g_tx[i].h != n.h);
    if (n.fresh) n.px = f.px;
  }
  ReleaseSRWLockShared(&overlay::g_fLock);
  bool any = false, upload = false;
  for (int i = 0; i < overlay::kFrames; ++i) {
    Now &n = now[i];
    if (n.fresh && n.px.size() < (size_t)n.w * n.h) n.on = n.fresh = false;
    if (n.fresh && !EnsureTexture(i, n.w, n.h)) { g_failed = true; return; }
    any |= n.on;
    upload |= n.fresh;
  }
  if (!any) return;

  const UINT slot = g_ring++ & 3;
  WaitFence(g_allocFv[slot]);
  if (FAILED(g_alloc[slot]->Reset()) || FAILED(g_cl->Reset(g_alloc[slot], nullptr))) { g_failed = true; return; }

  if (upload) WaitFence(g_fv);   // nothing of the GPU may still read the upload buffers
  for (int i = 0; i < overlay::kFrames; ++i) {
    const Now &n = now[i];
    Tex &x = g_tx[i];
    if (!n.fresh) continue;
    D3D12_RESOURCE_DESC td = {};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = n.w; td.Height = n.h; td.DepthOrArraySize = 1; td.MipLevels = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp = {};
    UINT rows = 0;
    UINT64 rowSize = 0, total = 0;
    g_pMainDevice->GetCopyableFootprints(&td, 0, 1, 0, &fp, &rows, &rowSize, &total);
    uint8_t *mapped = nullptr;
    D3D12_RANGE none = {0, 0};
    if (FAILED(x.up->Map(0, &none, (void **)&mapped)) || !mapped) { g_cl->Close(); return; }
    for (int y = 0; y < n.h; ++y) memcpy(mapped + fp.Footprint.RowPitch * (size_t)y, n.px.data() + (size_t)n.w * y, (size_t)n.w * 4);
    D3D12_RANGE wr = {0, (SIZE_T)total};
    x.up->Unmap(0, &wr);
    if (x.state != D3D12_RESOURCE_STATE_COPY_DEST) { D3D12_RESOURCE_BARRIER b = Trans(x.tex, x.state, D3D12_RESOURCE_STATE_COPY_DEST); g_cl->ResourceBarrier(1, &b); }
    D3D12_TEXTURE_COPY_LOCATION dst = {}, src = {};
    dst.pResource = x.tex; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; dst.SubresourceIndex = 0;
    src.pResource = x.up; src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; src.PlacedFootprint = fp;
    g_cl->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    D3D12_RESOURCE_BARRIER b = Trans(x.tex, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    g_cl->ResourceBarrier(1, &b);
    x.state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    x.uploadedGen = n.gen;
  }

  const D3D12_RESOURCE_STATES st = GetTrackedResourceState(bb, D3D12_RESOURCE_STATE_PRESENT);
  if (st != D3D12_RESOURCE_STATE_RENDER_TARGET) { D3D12_RESOURCE_BARRIER b = Trans(bb, st, D3D12_RESOURCE_STATE_RENDER_TARGET); g_cl->ResourceBarrier(1, &b); }
  D3D12_RENDER_TARGET_VIEW_DESC rv = {};
  rv.Format = fmt;
  rv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
  D3D12_CPU_DESCRIPTOR_HANDLE rtv = HeapCpu(g_rtvHeap);
  g_pMainDevice->CreateRenderTargetView(bb, &rv, rtv);
  const float W = (float)bdsc.Width, H = (float)bdsc.Height;
  D3D12_VIEWPORT vp = {0, 0, W, H, 0, 1};
  D3D12_RECT sc = {0, 0, (LONG)bdsc.Width, (LONG)bdsc.Height};
  g_cl->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
  g_cl->RSSetViewports(1, &vp);
  g_cl->RSSetScissorRects(1, &sc);
  g_cl->SetGraphicsRootSignature(g_rs);
  g_cl->SetPipelineState(g_pso);
  ID3D12DescriptorHeap *heaps[] = {g_srvHeap};
  g_cl->SetDescriptorHeaps(1, heaps);
  g_cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
  for (int i = overlay::kFrames - 1; i >= 0; --i) {   // the card last: it goes over the strip
    const Now &n = now[i];
    if (!n.on) continue;
    float c[5] = {(float)n.x / W * 2.0f - 1.0f, 1.0f - (float)n.y / H * 2.0f, (float)(n.x + n.w) / W * 2.0f - 1.0f,
                  1.0f - (float)(n.y + n.h) / H * 2.0f, (float)n.alpha / 255.0f};
    D3D12_GPU_DESCRIPTOR_HANDLE gh = HeapGpu(g_srvHeap);
    gh.ptr += (UINT64)i * g_srvInc;
    g_cl->SetGraphicsRoot32BitConstants(0, 5, c, 0);
    g_cl->SetGraphicsRootDescriptorTable(1, gh);
    g_cl->DrawInstanced(4, 1, 0, 0);
  }
  { D3D12_RESOURCE_BARRIER b = Trans(bb, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT); g_cl->ResourceBarrier(1, &b); }
  if (FAILED(g_cl->Close())) { g_failed = true; return; }
  ID3D12CommandList *lists[] = {g_cl};
  g_pDirectCommandQueue->ExecuteCommandLists(1, lists);
  g_pDirectCommandQueue->Signal(g_fence, ++g_fv);
  g_allocFv[slot] = g_fv;
  TrackResourceState(bb, D3D12_RESOURCE_STATE_PRESENT);
}

}  // namespace ovg
