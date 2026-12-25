// Audio devices: play the game's sound on every output device at once.
//
// The game's Options > AUDIO page has a "SPEAKER TYPE" row (ID_AUDIO_SPEAKER_TYPE: TV speakers, small, large,
// headphones, unchanged). A row "AUDIO DEVICES" (default / all) follows it, then the Bluetooth latency row. With "all" the game keeps playing through its own
// output (Wwise's WASAPI sink, the device it always used) and the same mix is copied to every other active
// render endpoint of the PC (headphones, speakers, HDMI, ...):
//
//  * Wwise's sink wraps its IAudioRenderClient (see RenderClientWrap in onrush_d3d12_x.cpp); each ReleaseBuffer of the
//    first (main) sink hands the finished buffer (float32, the main device's mix format) to OnMix, which copies it
//    into one ring buffer per extra device. The game's own output is never touched, so the default is unchanged and the
//    main device keeps its exact timing.
//  * One worker thread per extra device opens a shared-mode, event-driven WASAPI client on it (the device's own mix
//    format) and pulls from its ring: linear resampling to the device's rate, channel mapping (stereo, 5.1, 7.1 ...),
//    and a slow rate trim that keeps the ring at a small fill level (the clocks of two devices always drift apart).
//    The ring is as short as the game's burst size allows.
//  * Sync: every path (the game's own output and each extra device) is timed: the game's output by what its WASAPI
//    buffer still holds after each write, an extra device by its ring plus its own buffer. The faster paths are
//    delayed to the slowest one (the extra devices by a longer ring, the game's own output through a small delay
//    line in the sink wrapper), so wired devices come out together within a few milliseconds. Bluetooth cannot be
//    measured (Windows does not report the headset's latency): a Bluetooth path counts as "measured + BLUETOOTH
//    LATENCY", a setting in the same menu page ([Audio] SyncMs, -250..500 ms, set it by ear; negative = the headset is faster than the rest) that delays everything
//    else by that much.
//  * A manager thread looks at the endpoint list every 1.5 s: devices that appear get a worker, devices that disappear
//    (or whose stream failed, e.g. a Bluetooth headset that went to sleep) lose it and are retried later. The device
//    the game itself plays on is left out.
//
// Settings: onrush.ini [Audio] AllDevices=1 and SyncMs=-250..500 (both written by the menu rows);
// ONRUSH_AUDIO_ALL_DEVICES=0/1 and ONRUSH_AUDIO_SYNC_MS override them.
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <avrt.h>
#include <devicetopology.h>
#pragma comment(lib, "avrt.lib")

namespace multiaudio {

static volatile LONG g_all = 0;            // the row's "all devices" value is chosen
static volatile LONG g_onlyOn = 0;         // a single chosen device ([Audio] Device=<endpoint id>) instead of the game's own
static volatile LONG g_muteMain = 0;       // the game's own output is silenced (the chosen device is playing)
static std::wstring g_onlyId;
static SRWLOCK g_selLock = SRWLOCK_INIT;   // guards g_onlyId
static bool Active() { return g_all || g_onlyOn; }
static std::wstring OnlyId() { AcquireSRWLockShared(&g_selLock); std::wstring r = g_onlyId; ReleaseSRWLockShared(&g_selLock); return r; }
static volatile LONG g_syncMs = 0;         // [Audio] SyncMs: latency of a Bluetooth path, ms
static volatile LONG g_anyBt = 0;
static IAudioClient *g_mainClient = nullptr;
static bool g_primaryBt = false;
static wchar_t g_ini[MAX_PATH] = {};
enum { kMaxOuts = 8, kSyncStep = 25, kSyncCount = 31, kSyncMin = -250 };

// ---- the main output's format (set when the game's sink starts) ----------------------------------
static volatile LONG g_srcReady = 0;
static UINT32 g_srcRate = 48000, g_srcCh = 2;
static std::wstring g_primaryId;
static volatile LONG g_mainSink = 0;       // the sink that feeds the copies (the first one the game opens)

struct Out {
  std::wstring id, name;
  HANDLE thread = nullptr, stopEv = nullptr;
  volatile LONG stop = 0, dead = 0;
  std::vector<float> ring;                 // kRing frames of g_srcCh samples
  volatile LONGLONG w = 0, r = 0;          // frames written / read (the producer moves w, the worker r)
  volatile LONG chunkMax = 0;              // largest buffer the game handed over, frames
  volatile LONG overruns = 0, underruns = 0;
  bool bt = false;                         // Bluetooth endpoint
  volatile LONG latUs = 0;                 // measured: ring + device buffer, microseconds (includes padUs)
  volatile LONG padUs = 0;                 // delay added to line this path up with the slowest one
};
static const UINT32 kRing = 1u << 17;     // frames, about 2.7 s at 48 kHz
static volatile LONG g_mainLatUs = 0;      // what the game's own output still holds after a write
static volatile LONG g_mainDelayUs = 0;    // delay line in front of the game's own output
static SRWLOCK g_lock = SRWLOCK_INIT;      // guards g_outs for the producer (shared) and the manager (exclusive)
static Out *g_outs[kMaxOuts] = {};
static volatile LONG g_nOuts = 0;
static HANDLE g_wake = nullptr;
static volatile LONG g_managerOn = 0;

// ---- producer: the game's audio thread ----------------------------------------------------------
static void OnMix(const float *data, UINT32 n, bool silent) {
  if (!g_nOuts || !n) return;
  if (!TryAcquireSRWLockShared(&g_lock)) return;   // never wait on the game's audio thread
  const UINT32 ch = g_srcCh;
  for (Out *o : g_outs) {
    if (!o || o->stop) continue;
    LONGLONG w = o->w, r = o->r;
    if ((LONGLONG)kRing - (w - r) < (LONGLONG)n) { InterlockedIncrement(&o->overruns); continue; }
    float *ring = o->ring.data();
    for (UINT32 i = 0; i < n; ++i) {
      float *dst = ring + (size_t)((w + i) & (kRing - 1)) * ch;
      if (silent) memset(dst, 0, ch * sizeof(float));
      else memcpy(dst, data + (size_t)i * ch, ch * sizeof(float));
    }
    if ((LONG)n > o->chunkMax) InterlockedExchange(&o->chunkMax, (LONG)n);
    MemoryBarrier();
    InterlockedExchange64(&o->w, w + n);
  }
  ReleaseSRWLockShared(&g_lock);
}

static UINT32 SrcRate() { return g_srcRate; }
static UINT32 SrcCh() { return g_srcCh; }

// ---- the game's own output: a small delay line, only while it is needed -----------------------------
struct MainDelay {
  std::vector<float> ring;      // kDelayRing frames
  LONGLONG w = 0;               // frames written
  double rpos = 0.0;            // read position (frames), trails w by the current delay
  bool active = false;
};
static const UINT32 kDelayRing = 1u << 17;
static MainDelay g_md;
static double g_mainTimeAvg = 0.0;

static bool DelayOn() {
  return Active() && g_srcReady && g_nOuts && (g_muteMain || g_mainDelayUs > 0 || g_md.active);
}

// Replaces `out` (n frames) with the input `in` (null = silence) delayed by g_mainDelayUs; the delay follows its target
// by reading a little slower or faster (a few percent) so there is no click, only a short pitch bend.
static void DelayProcess(const float *in, float *out, UINT32 n, UINT32 ch, UINT32 rate) {
  MainDelay &m = g_md;
  if (g_muteMain) { memset(out, 0, (size_t)n * ch * sizeof(float)); return; }   // the chosen device plays, the game's own stays quiet
  if (m.ring.empty()) m.ring.assign((size_t)kDelayRing * ch, 0.0f);
  const double want = (double)g_mainDelayUs * 1e-6 * rate;
  if (!m.active) { m.active = true; m.w = kDelayRing / 2; m.rpos = (double)m.w; }
  for (UINT32 i = 0; i < n; ++i) {
    float *dst = m.ring.data() + (size_t)((m.w + i) & (kDelayRing - 1)) * ch;
    if (in) memcpy(dst, in + (size_t)i * ch, ch * sizeof(float)); else memset(dst, 0, ch * sizeof(float));
  }
  m.w += n;
  double step = 1.0;
  double cur = (double)m.w - m.rpos;
  if (cur < want - 1.0) step = want - cur > 0.02 * rate ? 1.0 - 1.0 / 16 : 1.0 - 1.0 / 64;
  else if (cur > want + 1.0) step = cur - want > 0.02 * rate ? 1.0 + 1.0 / 16 : 1.0 + 1.0 / 64;
  for (UINT32 i = 0; i < n; ++i) {
    LONGLONG i0 = (LONGLONG)m.rpos;
    if (i0 + 1 >= m.w) i0 = m.w - 2;   // never read past what was written
    float f = (float)(m.rpos - (double)i0);
    const float *a = m.ring.data() + (size_t)(i0 & (kDelayRing - 1)) * ch, *b = m.ring.data() + (size_t)((i0 + 1) & (kDelayRing - 1)) * ch;
    for (UINT32 c = 0; c < ch; ++c) out[(size_t)i * ch + c] = a[c] + (b[c] - a[c]) * f;
    m.rpos += step;
  }
  if (want <= 0.0 && (double)m.w - m.rpos < 4.0) m.active = false;   // drained: back to the plain path
}

// After the game's own buffer is written: what the output still holds is how long a sample written now waits.
static void AfterMain(UINT32 rate) {
  if (!g_mainClient || !rate) return;
  UINT32 pad = 0;
  if (FAILED(g_mainClient->GetCurrentPadding(&pad))) return;
  double us = (double)pad * 1e6 / rate;
  g_mainTimeAvg = g_mainTimeAvg == 0.0 ? us : g_mainTimeAvg + (us - g_mainTimeAvg) * 0.02;
  InterlockedExchange(&g_mainLatUs, (LONG)g_mainTimeAvg);
}

// ---- consumer: one worker per extra device ------------------------------------------------------
// One source frame (sc channels) to one device frame (dc channels). Layouts follow WASAPI's channel order
// (L R C LFE Ls Rs [Lb Rb]).
static void MapFrame(const float *s, UINT32 sc, float *d, UINT32 dc) {
  if (sc == dc) { memcpy(d, s, dc * sizeof(float)); return; }
  for (UINT32 i = 0; i < dc; ++i) d[i] = 0.0f;
  if (dc == 1) {
    float a = 0; for (UINT32 i = 0; i < sc && i < 2; ++i) a += s[i];
    d[0] = sc >= 2 ? a * 0.5f : a;
  } else if (sc == 1) {
    d[0] = d[1] = s[0];
  } else if (dc == 2) {                       // fold a surround mix down
    float l = s[0], r = s[1];
    if (sc >= 3) { l += 0.707f * s[2]; r += 0.707f * s[2]; }
    if (sc >= 6) { l += 0.707f * s[4]; r += 0.707f * s[5]; }
    if (sc >= 8) { l += 0.707f * s[6]; r += 0.707f * s[7]; }
    float g = sc >= 6 ? 0.6f : sc >= 3 ? 0.7f : 1.0f;
    d[0] = l * g; d[1] = r * g;
  } else {
    memcpy(d, s, (sc < dc ? sc : dc) * sizeof(float));   // stereo into 5.1 etc.: the front pair; surround into surround
  }
}

static bool IsFloatFormat(const WAVEFORMATEX *f) {
  if (f->wBitsPerSample != 32) return false;
  if (f->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
  if (f->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
    const WAVEFORMATEXTENSIBLE *x = (const WAVEFORMATEXTENSIBLE *)f;
    return IsEqualGUID(x->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) != 0;
  }
  return false;
}

static DWORD WINAPI WorkerMain(void *param) {
  Out *o = (Out *)param;
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  DWORD task = 0;
  HANDLE mm = AvSetMmThreadCharacteristicsW(L"Audio", &task);
  IMMDeviceEnumerator *en = nullptr;
  IMMDevice *dev = nullptr;
  IAudioClient *ac = nullptr;
  IAudioRenderClient *rc = nullptr;
  WAVEFORMATEX *mix = nullptr;
  HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bool started = false;
  do {
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void **)&en))) break;
    if (FAILED(en->GetDevice(o->id.c_str(), &dev))) break;
    if (FAILED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void **)&ac))) break;
    if (FAILED(ac->GetMixFormat(&mix)) || !mix) break;
    WAVEFORMATEXTENSIBLE want = {};
    const WAVEFORMATEX *fmt = mix;
    DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
    if (!IsFloatFormat(mix)) {   // shared mode normally hands out float; if not, ask for float and let Windows convert
      want.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
      want.Format.nChannels = mix->nChannels;
      want.Format.nSamplesPerSec = mix->nSamplesPerSec;
      want.Format.wBitsPerSample = 32;
      want.Format.nBlockAlign = (WORD)(mix->nChannels * 4);
      want.Format.nAvgBytesPerSec = want.Format.nSamplesPerSec * want.Format.nBlockAlign;
      want.Format.cbSize = 22;
      want.Samples.wValidBitsPerSample = 32;
      want.dwChannelMask = mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? ((WAVEFORMATEXTENSIBLE *)mix)->dwChannelMask
                                                                      : (mix->nChannels == 1 ? 4 : 3);
      want.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
      fmt = &want.Format;
      flags |= AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    }
    if (FAILED(ac->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, fmt, nullptr))) break;
    if (FAILED(ac->SetEventHandle(ev))) break;
    UINT32 bufFrames = 0;
    if (FAILED(ac->GetBufferSize(&bufFrames)) || !bufFrames) break;
    if (FAILED(ac->GetService(__uuidof(IAudioRenderClient), (void **)&rc))) break;
    BYTE *p = nullptr;
    if (SUCCEEDED(rc->GetBuffer(bufFrames, &p))) rc->ReleaseBuffer(bufFrames, AUDCLNT_BUFFERFLAGS_SILENT);
    if (FAILED(ac->Start())) break;
    started = true;

    const UINT32 dc = fmt->nChannels, sc = g_srcCh;
    const UINT32 devRate = fmt->nSamplesPerSec, srcRate = g_srcRate;
    const double baseRatio = (double)srcRate / (double)devRate;
    log_line("[audio-all] '%ls' playing: %u Hz, %u ch (game %u Hz, %u ch)\r\n", o->name.c_str(), devRate, dc, srcRate, sc);
    REFERENCE_TIME defPeriod = 0, minPeriod = 0;
    ac->GetDevicePeriod(&defPeriod, &minPeriod);
    const double devPeriodS = defPeriod > 0 ? defPeriod / 1e7 : 0.010;
    double phase = 0.0, avg = 0.0, latAvg = 0.0;
    bool primed = false;
    std::vector<float> tmp(sc ? sc : 1);
    HANDLE waits[2] = {ev, o->stopEv};
    while (!o->stop) {
      DWORD wr = WaitForMultipleObjects(2, waits, FALSE, 100);
      if (wr == WAIT_OBJECT_0 + 1 || o->stop) break;
      UINT32 pad = 0;
      HRESULT hr = ac->GetCurrentPadding(&pad);
      if (FAILED(hr)) { log_line("[audio-all] '%ls': padding 0x%08X, dropped\r\n", o->name.c_str(), (unsigned)hr); break; }
      UINT32 n = bufFrames > pad ? bufFrames - pad : 0;
      if (!n) continue;
      BYTE *out = nullptr;
      if (FAILED(rc->GetBuffer(n, &out))) continue;
      float *d = (float *)out;
      LONGLONG w = o->w, r = o->r;
      // Fill level the ring holds: one burst of the game (it hands its buffers over in bursts) plus the time to the
      // next wake-up of this device, plus the delay that lines this path up with the slowest one.
      double base = (double)o->chunkMax + (devPeriodS + 0.002) * srcRate;
      double target = base + (double)o->padUs * 1e-6 * srcRate;
      double fill = (double)(w - r) - phase;
      if (primed && avg < target - 0.03 * srcRate) primed = false;   // the delay grew a lot: refill to the new level
      if (fill > target + 1.5 * o->chunkMax + 0.03 * srcRate) { r = w - (LONGLONG)target; fill = target; avg = target; }   // far behind (stalled, or the delay was shortened): jump ahead
      if (!primed && fill >= target) {
        primed = true;
        if (fill > target) { r += (LONGLONG)(fill - target); fill = target; }   // start exactly at the target: no pitch glide
        avg = fill;
      }
      UINT32 done = 0;
      if (primed) {
        // The game hands over its buffers in bursts, so the instantaneous fill is a sawtooth: the trim follows a
        // slow average of it (about 1 s), gently (1 % per whole target of error, capped at 0.3 %), so the pitch stays put.
        avg += (fill - avg) * 0.01;
        double trim = (avg - target) / (target * 100.0);
        trim = trim > 0.003 ? 0.003 : trim < -0.003 ? -0.003 : trim;
        const double ratio = baseRatio * (1.0 + trim);
        const float *ring = o->ring.data();
        for (; done < n; ++done) {
          if (r + 1 >= w) { primed = false; InterlockedIncrement(&o->underruns); break; }
          const float *a = ring + (size_t)(r & (kRing - 1)) * sc, *b = ring + (size_t)((r + 1) & (kRing - 1)) * sc;
          const float f = (float)phase;
          for (UINT32 c = 0; c < sc; ++c) tmp[c] = a[c] + (b[c] - a[c]) * f;
          MapFrame(tmp.data(), sc, d + (size_t)done * dc, dc);
          phase += ratio;
          while (phase >= 1.0) { phase -= 1.0; ++r; }
        }
        InterlockedExchange64(&o->r, r);
      }
      if (done < n) memset(d + (size_t)done * dc, 0, (size_t)(n - done) * dc * sizeof(float));
      rc->ReleaseBuffer(n, done == 0 ? AUDCLNT_BUFFERFLAGS_SILENT : 0);
      if (primed) {   // what a sample written now waits: the ring plus the device's buffer, microseconds (smoothed)
        double lat = (avg / srcRate + (double)(pad + n) / devRate) * 1e6;
        latAvg = latAvg == 0.0 ? lat : latAvg + (lat - latAvg) * 0.02;
        InterlockedExchange(&o->latUs, (LONG)latAvg);
      }
    }
  } while (false);
  if (started) ac->Stop();
  if (rc) rc->Release();
  if (ac) ac->Release();
  if (mix) CoTaskMemFree(mix);
  if (dev) dev->Release();
  if (en) en->Release();
  if (ev) CloseHandle(ev);
  if (mm) AvRevertMmThreadCharacteristics(mm);
  if (!started) log_line("[audio-all] '%ls': could not open the device\r\n", o->name.c_str());
  InterlockedExchange(&o->dead, 1);
  CoUninitialize();
  return 0;
}

// ---- manager: follows the endpoint list ---------------------------------------------------------
static void StopOut(Out *o) {
  InterlockedExchange(&o->stop, 1);
  SetEvent(o->stopEv);
  if (o->thread) { WaitForSingleObject(o->thread, 3000); CloseHandle(o->thread); }
  CloseHandle(o->stopEv);
  log_line("[audio-all] '%ls' removed (overruns %ld, underruns %ld)\r\n", o->name.c_str(), (long)o->overruns, (long)o->underruns);
  delete o;
}

// An endpoint behind a Bluetooth adapter: the connector of its topology is wired to a "BTHENUM\..." / "BTHHFENUM" /
// "BTHLEAUDIO" device.
static bool IsBluetooth(IMMDevice *d) {
  bool bt = false;
  IDeviceTopology *top = nullptr;
  if (SUCCEEDED(d->Activate(__uuidof(IDeviceTopology), CLSCTX_ALL, nullptr, (void **)&top)) && top) {
    IConnector *c = nullptr;
    if (SUCCEEDED(top->GetConnector(0, &c)) && c) {
      LPWSTR id = nullptr;
      if (SUCCEEDED(c->GetDeviceIdConnectedTo(&id)) && id) {
        std::wstring w = id;
        for (auto &ch : w) ch = (wchar_t)towlower(ch);
        bt = w.find(L"bth") != std::wstring::npos;
        CoTaskMemFree(id);
      }
      c->Release();
    }
    top->Release();
  }
  return bt;
}

struct Dev { std::wstring id, name; bool bt = false; };
static std::vector<Dev> ListDevices(IMMDeviceEnumerator *en) {
  std::vector<Dev> v;
  IMMDeviceCollection *col = nullptr;
  if (FAILED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col)) || !col) return v;
  UINT n = 0;
  col->GetCount(&n);
  for (UINT i = 0; i < n; ++i) {
    IMMDevice *d = nullptr;
    if (FAILED(col->Item(i, &d)) || !d) continue;
    LPWSTR id = nullptr;
    if (SUCCEEDED(d->GetId(&id)) && id) {
      Dev e; e.id = id; CoTaskMemFree(id);
      e.bt = IsBluetooth(d);
      IPropertyStore *ps = nullptr;
      if (SUCCEEDED(d->OpenPropertyStore(STGM_READ, &ps)) && ps) {
        PROPVARIANT pv; PropVariantInit(&pv);
        static const PROPERTYKEY kFriendly = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};  // PKEY_Device_FriendlyName
        if (SUCCEEDED(ps->GetValue(kFriendly, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal) e.name = pv.pwszVal;
        PropVariantClear(&pv);
        ps->Release();
      }
      v.push_back(e);
    }
    d->Release();
  }
  col->Release();
  return v;
}

// Lines every path up with the slowest one (see the header): the extra devices get a longer ring, the game's own output
// a delay line. A Bluetooth path counts as measured + SyncMs. Changes are damped: the measurements follow a change slowly.
static void Align() {
  static int s_cool = 0;
  if (s_cool > 0) { --s_cool; return; }
  const double bt = (double)g_syncMs * 1000.0;
  double fMain = (double)g_mainLatUs;
  if (g_mainLatUs <= 0) return;
  if (g_primaryBt) fMain += bt;
  double tStar = fMain;
  double f[kMaxOuts] = {};
  bool ready = true;
  AcquireSRWLockShared(&g_lock);
  for (int i = 0; i < kMaxOuts; ++i) {
    Out *o = g_outs[i];
    if (!o) continue;
    if (o->latUs <= 0) { ready = false; continue; }
    f[i] = (double)(o->latUs - o->padUs) + (o->bt ? bt : 0.0);
    if (f[i] > tStar) tStar = f[i];
  }
  bool changed = false;
  if (ready) {
    for (int i = 0; i < kMaxOuts; ++i) {
      Out *o = g_outs[i];
      if (!o) continue;
      LONG pad = (LONG)((tStar - f[i]) / 1000.0 + 0.5) * 1000;
      if (pad > 700000) pad = 700000;
      if (labs(pad - o->padUs) > 3000) { InterlockedExchange(&o->padUs, pad); changed = true; }
    }
    LONG md = (LONG)((tStar - fMain) / 1000.0 + 0.5) * 1000;
    if (md > 700000) md = 700000;
    if (labs(md - g_mainDelayUs) > 3000) { InterlockedExchange(&g_mainDelayUs, md); changed = true; }
  }
  ReleaseSRWLockShared(&g_lock);
  if (changed) {
    s_cool = 3;
    log_line("[audio-all] aligned: slowest path %.0f ms, game output +%ld ms\r\n", tStar / 1000.0, g_mainDelayUs / 1000);
  }
}

static DWORD WINAPI ManagerMain(void *) {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  IMMDeviceEnumerator *en = nullptr;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void **)&en))) {
    log_line("[audio-all] no device enumerator\r\n");
    return 0;
  }
  std::vector<std::pair<std::wstring, ULONGLONG>> retryAt;   // devices that failed: not before this tick
  for (;;) {
    WaitForSingleObject(g_wake, 1500);
    std::vector<Dev> want;
    if (Active() && g_srcReady) {
      const std::wstring only = OnlyId();
      for (Dev &d : ListDevices(en)) {
        if (d.id == g_primaryId) continue;
        if (!g_all && d.id != only) continue;
        want.push_back(d);
      }
    }
    ULONGLONG now = GetTickCount64();
    {
      LONG anyBt = g_primaryBt ? 1 : 0;
      for (Dev &d : want) if (d.bt) anyBt = 1;
      g_anyBt = anyBt;
    }
    // drop what is gone, dead or no longer wanted
    std::vector<Out *> gone;
    AcquireSRWLockExclusive(&g_lock);
    for (Out *&o : g_outs) {
      if (!o) continue;
      bool keep = !o->dead;
      if (keep) { keep = false; for (Dev &d : want) if (d.id == o->id) keep = true; }
      if (!keep) {
        if (o->dead) retryAt.push_back({o->id, now + 10000});
        gone.push_back(o); o = nullptr; InterlockedDecrement(&g_nOuts);
      }
    }
    ReleaseSRWLockExclusive(&g_lock);
    for (Out *o : gone) StopOut(o);
    // add what is new
    for (Dev &d : want) {
      bool have = false;
      for (Out *o : g_outs) if (o && o->id == d.id) have = true;
      if (have) continue;
      bool wait = false;
      for (auto &rt : retryAt) if (rt.first == d.id && rt.second > now) wait = true;
      if (wait) continue;
      int slot = -1;
      for (int i = 0; i < kMaxOuts; ++i) if (!g_outs[i]) { slot = i; break; }
      if (slot < 0) break;
      Out *o = new Out();
      o->id = d.id; o->name = d.name; o->bt = d.bt;
      o->ring.assign((size_t)kRing * g_srcCh, 0.0f);
      o->stopEv = CreateEventW(nullptr, TRUE, FALSE, nullptr);
      o->thread = CreateThread(nullptr, 0, WorkerMain, o, 0, nullptr);
      AcquireSRWLockExclusive(&g_lock);
      g_outs[slot] = o; InterlockedIncrement(&g_nOuts);
      ReleaseSRWLockExclusive(&g_lock);
      log_line("[audio-all] + '%ls'%s\r\n", d.name.c_str(), d.bt ? " (Bluetooth)" : "");
    }
    if (g_all && g_nOuts) Align();
    else {
      g_mainDelayUs = 0;
      for (Out *o : g_outs) if (o) InterlockedExchange(&o->padUs, 0);
    }
    {   // a single chosen device other than the game's own: silence the game's output, but only while that device really plays
      bool playing = false;
      if (!g_all && g_onlyOn) for (Out *o : g_outs) if (o && !o->dead && o->latUs > 0) playing = true;
      InterlockedExchange(&g_muteMain, playing ? 1 : 0);
    }
  }
}

static void StartManager() {
  if (InterlockedCompareExchange(&g_managerOn, 1, 0) != 0) { if (g_wake) SetEvent(g_wake); return; }
  g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  HANDLE h = CreateThread(nullptr, 0, ManagerMain, nullptr, 0, nullptr);
  if (h) CloseHandle(h);
}

// Called by the Wwise sink hook once the main output is open: `ac` is the sink's IAudioClient, `device` its IMMDevice.
static void OnSinkInit(void *sink, IAudioClient *ac, void *device, UINT32 sinkChannels) {
  if (InterlockedCompareExchange(&g_mainSink, 1, 0) != 0) return;   // only the first output is copied
  WAVEFORMATEX *wf = nullptr;
  if (ac && SUCCEEDED(ac->GetMixFormat(&wf)) && wf) {
    if (IsFloatFormat(wf) && wf->nChannels >= 1 && wf->nChannels <= 8) {
      g_srcRate = wf->nSamplesPerSec; g_srcCh = wf->nChannels;
      if (sinkChannels != wf->nChannels) log_line("[audio-all] sink reports %u channels, mix format %u\r\n", sinkChannels, wf->nChannels);
      g_srcReady = 1;
    } else {
      log_line("[audio-all] main output is not float32 (%u bit, tag %u): not copied\r\n", wf->wBitsPerSample, wf->wFormatTag);
    }
    CoTaskMemFree(wf);
  }
  g_mainClient = ac;
  if (device) {
    g_primaryBt = IsBluetooth((IMMDevice *)device);
    LPWSTR id = nullptr;
    if (SUCCEEDED(((IMMDevice *)device)->GetId(&id)) && id) { g_primaryId = id; CoTaskMemFree(id); }
  }
  log_line("[audio-all] main output %u Hz, %u ch%s, copies %s\r\n", g_srcRate, g_srcCh, g_primaryBt ? " (Bluetooth)" : "", g_all ? "on" : g_onlyOn ? "single device" : "off");
  if (Active()) StartManager();
}

// ---- the menu row ----------------------------------------------------------------------------------
static const char *const kSyncKeys[kSyncCount] = {
  "ID_RL_TV_-250 MS", "ID_RL_TV_-225 MS", "ID_RL_TV_-200 MS", "ID_RL_TV_-175 MS", "ID_RL_TV_-150 MS", "ID_RL_TV_-125 MS",
  "ID_RL_TV_-100 MS", "ID_RL_TV_-75 MS", "ID_RL_TV_-50 MS", "ID_RL_TV_-25 MS",
  "ID_RL_TV_0 MS", "ID_RL_TV_25 MS", "ID_RL_TV_50 MS", "ID_RL_TV_75 MS", "ID_RL_TV_100 MS", "ID_RL_TV_125 MS", "ID_RL_TV_150 MS",
  "ID_RL_TV_175 MS", "ID_RL_TV_200 MS", "ID_RL_TV_225 MS", "ID_RL_TV_250 MS", "ID_RL_TV_275 MS", "ID_RL_TV_300 MS", "ID_RL_TV_325 MS",
  "ID_RL_TV_350 MS", "ID_RL_TV_375 MS", "ID_RL_TV_400 MS", "ID_RL_TV_425 MS", "ID_RL_TV_450 MS", "ID_RL_TV_475 MS", "ID_RL_TV_500 MS"};
static void OnSyncRow(float v, int) {
  int i = (int)(v + 0.5f);
  i = i < 0 ? 0 : i >= kSyncCount ? kSyncCount - 1 : i;
  InterlockedExchange(&g_syncMs, i * kSyncStep + kSyncMin);
  if (g_ini[0]) { wchar_t b[16]; swprintf_s(b, L"%ld", (long)g_syncMs); WritePrivateProfileStringW(L"Audio", L"SyncMs", b, g_ini); }
  log_line("[audio-all] Bluetooth latency %ld ms\r\n", (long)g_syncMs);
  if (g_wake) SetEvent(g_wake);
}
static void SaveIni() {
  if (!g_ini[0]) return;
  WritePrivateProfileStringW(L"Audio", L"AllDevices", nullptr, g_ini);   // the old "all devices" value is gone
  WritePrivateProfileStringW(L"Audio", L"Device", g_onlyOn ? OnlyId().c_str() : L"", g_ini);
}
// The row: 0 the game's own device, 1 every device, 2.. one device each (the ones the system lists when the page is built)
static std::vector<Dev> g_menuDevs;
static void OnDevicesRow(float v, int) {
  int i = (int)(v + 0.5f);
  LONG only = 0;
  std::wstring id;
  if (i >= 1 && (size_t)(i - 1) < g_menuDevs.size()) { only = 1; id = g_menuDevs[i - 1].id; }
  AcquireSRWLockExclusive(&g_selLock); g_onlyId = id; ReleaseSRWLockExclusive(&g_selLock);
  InterlockedExchange(&g_onlyOn, only);
  SaveIni();
  log_line("[audio-all] output: %s\r\n", only ? "one chosen device" : "the system default");
  if (Active()) StartManager(); else { InterlockedExchange(&g_muteMain, 0); if (g_wake) SetEvent(g_wake); }
}
// The system's default output is Bluetooth (the pages are built before the game's sink opens, so ask Windows directly)
static bool DefaultIsBt() {
  if (g_srcReady) return g_primaryBt;
  bool bt = false;
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  IMMDeviceEnumerator *en = nullptr;
  if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void **)&en)) && en) {
    IMMDevice *d = nullptr;
    if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &d)) && d) { bt = IsBluetooth(d); d->Release(); }
    en->Release();
  }
  return bt;
}
static const char *Leak(const std::string &k) {
  char *keep = new char[k.size() + 1];
  memcpy(keep, k.c_str(), k.size() + 1);
  return keep;
}
static std::string U8Upper(const std::wstring &w) {
  wchar_t lab[200]; wcsncpy_s(lab, w.c_str(), _TRUNCATE);
  _wcsupr_s(lab);
  char u8[400] = {};
  WideCharToMultiByte(CP_UTF8, 0, lab, -1, u8, sizeof(u8) - 1, nullptr, nullptr);
  return u8;
}
// Row values: "Default (<the system's default output>)", then one per active output
static const char *const *BuildDeviceKeys(int *count, int *current) {
  g_menuDevs.clear();
  std::wstring defId;
  {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);   // harmless if the thread already has COM
    IMMDeviceEnumerator *en = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void **)&en)) && en) {
      g_menuDevs = ListDevices(en);
      IMMDevice *d = nullptr;
      if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &d)) && d) {
        LPWSTR id = nullptr;
        if (SUCCEEDED(d->GetId(&id)) && id) { defId = id; CoTaskMemFree(id); }
        d->Release();
      }
      en->Release();
    }
  }
  if (g_menuDevs.size() > 10) g_menuDevs.resize(10);
  std::string defLabel = "DEFAULT";
  for (const gfxopt::Text &t : gfxopt::kTexts)
    if (strcmp(t.key, "ID_RL_AUDIO_DEV_DEFAULT") == 0) defLabel = t.t[gfxopt::TextLang()];
  std::string defName;
  for (Dev &d : g_menuDevs) if (d.id == defId) {
    std::wstring n = d.name;   // the value column is narrow: "Speakers (Realtek Audio)" long forms keep only the part in parentheses
    size_t o = n.find(L'('), c = n.rfind(L')');
    if (n.size() > 24 && o != std::wstring::npos && c != std::wstring::npos && c > o + 1) n = n.substr(o + 1, c - o - 1);
    defName = U8Upper(n);
  }
  const char **keys = new const char *[1 + g_menuDevs.size()];
  keys[0] = Leak("ID_RL_TV_" + defLabel + (defName.empty() ? "" : " (" + defName + ")"));
  const std::wstring only = OnlyId();
  *current = 0;
  for (size_t i = 0; i < g_menuDevs.size(); ++i) {
    keys[1 + i] = Leak("ID_RL_TV_" + U8Upper(g_menuDevs[i].name));
    if (g_onlyOn && g_menuDevs[i].id == only) *current = (int)(1 + i);
  }
  *count = (int)(1 + g_menuDevs.size());
  return keys;
}

static void (*g_trueAddItem)(void *page, gfxopt::MenuItem *item) = nullptr;
static void HookAddItem(void *page, gfxopt::MenuItem *item) {
  bool speaker = item && item->type == 6 && item->name && strcmp(item->name, "ID_AUDIO_SPEAKER_TYPE") == 0;
  gfxopt::MenuItem dev, sync;
  if (speaker) {   // two rows right after the speaker type: AUDIO DEVICES (default / all) and the Bluetooth latency
    dev = *item;
    dev.name = "ID_RL_AUDIO_DEVICES"; dev.callback = (void *)&OnDevicesRow; dev.id = 0x6F;
    int cnt = 2, cur = 0;
    dev.values = BuildDeviceKeys(&cnt, &cur); dev.count = (uint32_t)cnt; dev.value = (float)cur;
    sync = *item;
    sync.name = "ID_RL_AUDIO_SYNC"; sync.callback = (void *)&OnSyncRow; sync.id = 0x70;
    sync.values = kSyncKeys; sync.count = kSyncCount; sync.value = (float)((g_syncMs - kSyncMin) / kSyncStep);
  }
  g_trueAddItem(page, item);
  if (speaker) {
    g_trueAddItem(page, &dev);
    // the Bluetooth latency row only matters when a Bluetooth device is in use (checked when the page is built)
    bool bt = DefaultIsBt();
    if (g_onlyOn) { bt = false; const std::wstring only = OnlyId(); for (Dev &d : g_menuDevs) if (d.id == only && d.bt) bt = true; }
    if (bt) g_trueAddItem(page, &sync);
  }
}

static void Install(HMODULE hExe) {
  uint8_t *exe = (uint8_t *)hExe;
  wcscpy_s(g_ini, gfxopt::g_ini);
  {
    char v[8] = {};
    if (GetEnvironmentVariableA("ONRUSH_AUDIO_ALL_DEVICES", v, sizeof(v))) g_all = v[0] == '1';
    wchar_t id[256] = {};
    if (!g_all && g_ini[0]) GetPrivateProfileStringW(L"Audio", L"Device", L"", id, 256, g_ini);
    if (id[0]) { g_onlyId = id; g_onlyOn = 1; }
  }
  {
    char v[16] = {};
    if (GetEnvironmentVariableA("ONRUSH_AUDIO_SYNC_MS", v, sizeof(v))) g_syncMs = atoi(v);
    else if (g_ini[0]) g_syncMs = (LONG)GetPrivateProfileIntW(L"Audio", L"SyncMs", 0, g_ini);
    g_syncMs = g_syncMs < kSyncMin ? kSyncMin : g_syncMs > 500 ? 500 : (g_syncMs - kSyncMin) / kSyncStep * kSyncStep + kSyncMin;
  }
  uint8_t *add = exe + 0x00340DB0;
  static const uint8_t kHead[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20};
  if (memcmp(add, kHead, sizeof(kHead)) != 0 || memcmp(exe + 0x003554D7, "\x48\x8D\x0D", 3) != 0) {
    log_line("[audio-all] WARNING: unexpected code at exe+0x340DB0; speaker row not extended\r\n");
    return;
  }
  uint8_t *mem = (uint8_t *)AllocateNearAddress(add, 0x100);
  if (!mem) { log_line("[audio-all] WARNING: no memory near the exe; speaker row not extended\r\n"); return; }
  DWORD old = 0;
  VirtualProtect(mem, 0x100, PAGE_EXECUTE_READWRITE, &old);
  uint8_t *q = mem;
  g_trueAddItem = (decltype(g_trueAddItem))q;       // trampoline: the first 5 bytes, then on at +5
  memcpy(q, add, 5); q += 5;
  q = gfxopt::EmitJmpAbs(q, add + 5);
  uint8_t *stub = q;
  q = gfxopt::EmitJmpAbs(q, (void *)&HookAddItem);
  FlushInstructionCache(GetCurrentProcess(), mem, 0x100);
  bool ok = gfxopt::WriteJmpRel(add, stub, 5);
  log_line("[audio-all] speaker type row %s; all devices %s\r\n", ok ? "extended" : "NOT extended", g_all ? "on" : g_onlyOn ? "one device" : "off");
}

}  // namespace multiaudio
