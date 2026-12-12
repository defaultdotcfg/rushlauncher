// The launcher shows the legal screen the moment JOGAR is clicked, while the game is still loading (launcher
// splash.inc). This side gives it the picture and says when to step aside:
//   ONRUSH_SPLASH        = BMP to (over)write with the legal screen as this run draws it, for the next start. It comes
//                          from the player's own copy of the game; nothing of it ships with the port.
//   ONRUSH_SPLASH_EVENT  = event set once the game's own legal screen is on screen.
// Both are read at fixed frames: the legal screen is up from about frame 15 until the boot is done (about frame 130).

static DWORD WINAPI SplashWriteThread(void *p) {
  PhotoJob *job = (PhotoJob *)p;
  wchar_t path[MAX_PATH] = {}, tmp[MAX_PATH + 8] = {};
  GetEnvironmentVariableW(L"ONRUSH_SPLASH", path, MAX_PATH);
  swprintf_s(tmp, L"%ls.tmp", path);
  const int stride = (job->w * 3 + 3) & ~3;
  BITMAPFILEHEADER fh = {};
  BITMAPINFOHEADER ih = {};
  ih.biSize = sizeof(ih); ih.biWidth = job->w; ih.biHeight = job->h; ih.biPlanes = 1; ih.biBitCount = 24;
  fh.bfType = 0x4D42; fh.bfOffBits = sizeof(fh) + sizeof(ih); fh.bfSize = fh.bfOffBits + (DWORD)stride * job->h;
  std::vector<uint8_t> bits((size_t)stride * job->h);
  for (int y = 0; y < job->h; ++y) {   // bottom-up, BGR
    const uint8_t *s = job->rgb.data() + (size_t)(job->h - 1 - y) * job->w * 3;
    uint8_t *d = bits.data() + (size_t)y * stride;
    for (int x = 0; x < job->w; ++x) { d[x * 3] = s[x * 3 + 2]; d[x * 3 + 1] = s[x * 3 + 1]; d[x * 3 + 2] = s[x * 3]; }
  }
  HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  bool ok = f != INVALID_HANDLE_VALUE;
  if (ok) {
    DWORD n = 0;
    ok = WriteFile(f, &fh, sizeof(fh), &n, nullptr) && WriteFile(f, &ih, sizeof(ih), &n, nullptr) &&
         WriteFile(f, bits.data(), (DWORD)bits.size(), &n, nullptr) && n == bits.size();
    CloseHandle(f);
  }
  if (ok) ok = MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING) != 0;
  log_line("[splash] legal screen %s for the next start (%dx%d)\r\n", ok ? "saved" : "NOT saved", job->w, job->h);
  delete job;
  return 0;
}

static void Splash_Capture(ID3D12Resource *backBuffer) {
  D3D12_RESOURCE_DESC bd = {};
  if (!backBuffer || !SafeGetResourceDesc(backBuffer, &bd)) return;
  const int w = (int)bd.Width, h = (int)bd.Height, f = (int)bd.Format;
  const bool rgba = f >= DXGI_FORMAT_R8G8B8A8_TYPELESS && f <= DXGI_FORMAT_R8G8B8A8_SINT;
  const bool bgra = f >= DXGI_FORMAT_B8G8R8A8_UNORM && f <= DXGI_FORMAT_B8G8R8X8_UNORM_SRGB;
  if (!rgba && !bgra) { log_line("[splash] backbuffer format %d not supported\r\n", f); return; }
  D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp = {};
  fp.Footprint.Format = rgba ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
  if (f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) fp.Footprint.Format = (DXGI_FORMAT)f;
  fp.Footprint.Width = w; fp.Footprint.Height = h; fp.Footprint.Depth = 1; fp.Footprint.RowPitch = (w * 4 + 255) & ~255;
  std::vector<uint8_t> px;
  if (!PhotoReadback(backBuffer, true, 0, (UINT64)fp.Footprint.RowPitch * h, &fp, GetTrackedResourceState(backBuffer, D3D12_RESOURCE_STATE_COMMON), px)) return;
  PhotoJob *job = new PhotoJob();
  job->w = w; job->h = h; job->rgb.resize((size_t)w * h * 3);
  size_t lit = 0;
  for (int y = 0; y < h; ++y) {
    const uint8_t *s = px.data() + (size_t)y * fp.Footprint.RowPitch;
    uint8_t *d = job->rgb.data() + (size_t)y * w * 3;
    for (int x = 0; x < w; ++x) {
      d[x * 3] = s[x * 4 + (rgba ? 0 : 2)]; d[x * 3 + 1] = s[x * 4 + 1]; d[x * 3 + 2] = s[x * 4 + (rgba ? 2 : 0)];
      lit += d[x * 3 + 1] > 128;
    }
  }
  // white logo and text on black: anything else (a black frame, another screen) is not kept
  const size_t all = (size_t)w * h;
  if (lit < all / 200 || lit > all / 3) { log_line("[splash] frame is not the legal screen (%zu of %zu lit)\r\n", lit, all); delete job; return; }
  HANDLE th = CreateThread(nullptr, 0, SplashWriteThread, job, 0, nullptr);
  if (th) CloseHandle(th); else delete job;
}

// Called at the top of every Present.
static void Splash_OnPresent(ID3D12Resource *backBuffer, UINT frame) {
  if (frame == 30) {
    wchar_t name[128] = {};
    if (GetEnvironmentVariableW(L"ONRUSH_SPLASH_EVENT", name, 128) == 0) return;
    if (HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, name)) { SetEvent(ev); CloseHandle(ev); }
  } else if (frame == 45 && GetEnvironmentVariableA("ONRUSH_SPLASH", nullptr, 0) != 0) {
    Splash_Capture(backBuffer);
  }
}
