// Loudness matching for the player's own songs (music.inc): each file is decoded once, its integrated loudness
// is measured (ITU-R BS.1770: K-weighting, 400 ms blocks, gating) and it is played back that much quieter, so it
// sits where the game's licensed music does. Results are cached next to the playlist (loudness.cache).
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <mftransform.h>
#include <mfreadwrite.h>
#include <cmath>
#include <string>
#include <vector>
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

namespace loudness {

// The game's own menu music comes out at -24 LUFS with the music slider at 0.70 (recorded from the game's audio).
// The slider is applied to the playlist after this gain (engine volume, linear: -3 dB at 0.70).
static const double kTargetLufs = -21.0;

struct Biquad {
  double b0, b1, b2, a1, a2, z1 = 0, z2 = 0;
  double Run(double x) {
    double y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
  }
};

// The two K-weighting stages of BS.1770 for any sample rate (high shelf, then high pass).
static Biquad Shelf(double fs) {
  const double f0 = 1681.974450955533, g = 3.999843853973347, q = 0.7071752369554196;
  const double k = tan(3.14159265358979323846 * f0 / fs), vh = pow(10.0, g / 20.0), vb = pow(vh, 0.4996667741545416);
  const double a0 = 1.0 + k / q + k * k;
  return {(vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
          2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
}
static Biquad HighPass(double fs) {
  const double f0 = 38.13547087602444, q = 0.5003270373238773;
  const double k = tan(3.14159265358979323846 * f0 / fs), a0 = 1.0 + k / q + k * k;
  return {1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
}

struct Meter {
  std::vector<Biquad> shelf, hp;
  std::vector<double> hops;   // weighted energy of each 100 ms, all channels summed
  double sum = 0;
  UINT ch = 0, hopLen = 0, inHop = 0;
  void Start(double fs, UINT channels) {
    ch = channels;
    hopLen = (UINT)(fs / 10.0 + 0.5);
    for (UINT c = 0; c < ch; ++c) { shelf.push_back(Shelf(fs)); hp.push_back(HighPass(fs)); }
  }
  void Add(const float *p, size_t frames) {
    for (size_t i = 0; i < frames; ++i, p += ch) {
      for (UINT c = 0; c < ch && c < 2; ++c) { const double v = hp[c].Run(shelf[c].Run(p[c])); sum += v * v; }
      if (++inHop == hopLen) { hops.push_back(sum / hopLen); sum = 0; inHop = 0; }
    }
  }
  // Integrated loudness in LUFS; false when the file is shorter than a block or silent.
  bool Result(double &lufs) const {
    std::vector<double> blocks;
    for (size_t i = 0; i + 4 <= hops.size(); ++i) {
      double p = (hops[i] + hops[i + 1] + hops[i + 2] + hops[i + 3]) / 4.0;
      if (ch == 1) p *= 2.0;   // a mono file plays on both speakers
      if (p > 0 && -0.691 + 10.0 * log10(p) > -70.0) blocks.push_back(p);
    }
    if (blocks.empty()) return false;
    double mean = 0;
    for (double p : blocks) mean += p;
    const double gate = mean / blocks.size() * 0.1;   // -10 LU
    double s = 0;
    size_t n = 0;
    for (double p : blocks) if (p > gate) { s += p; ++n; }
    if (!n) return false;
    lufs = -0.691 + 10.0 * log10(s / n);
    return true;
  }
};

// Decodes the file with Media Foundation (MFStartup done by the caller) and measures it.
static bool Measure(const wchar_t *path, double &lufs) {
  IMFSourceReader *rd = nullptr;
  if (FAILED(MFCreateSourceReaderFromURL(path, nullptr, &rd)) || !rd) return false;
  IMFMediaType *want = nullptr, *got = nullptr;
  rd->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
  rd->SetStreamSelection((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);
  HRESULT hr = MFCreateMediaType(&want);
  if (SUCCEEDED(hr)) hr = want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
  if (SUCCEEDED(hr)) hr = want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
  if (SUCCEEDED(hr)) hr = rd->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, want);
  if (SUCCEEDED(hr)) hr = rd->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, &got);
  UINT32 rate = 0, ch = 0;
  if (SUCCEEDED(hr)) { got->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate); got->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch); }
  if (want) want->Release();
  if (got) got->Release();
  bool ok = SUCCEEDED(hr) && rate >= 8000 && ch >= 1 && ch <= 8;
  Meter m;
  if (ok) m.Start(rate, ch);
  while (ok) {
    DWORD flags = 0;
    IMFSample *s = nullptr;
    if (FAILED(rd->ReadSample((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, nullptr, &s))) { ok = false; break; }
    if (s) {
      IMFMediaBuffer *b = nullptr;
      if (SUCCEEDED(s->ConvertToContiguousBuffer(&b)) && b) {
        BYTE *p = nullptr;
        DWORD len = 0;
        if (SUCCEEDED(b->Lock(&p, nullptr, &len))) { m.Add((const float *)p, len / (sizeof(float) * ch)); b->Unlock(); }
        b->Release();
      }
      s->Release();
    }
    if (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR)) break;
  }
  rd->Release();
  return ok && m.Result(lufs);
}

// Linear playback gain (<= 1: the player can only turn a song down).
static float GainFromLufs(double lufs) {
  double db = kTargetLufs - lufs;
  if (db > 0) db = 0;
  if (db < -30) db = -30;
  return (float)pow(10.0, db / 20.0);
}

// ---- cache: one line per file, "<size>:<write time> <LUFS> <path>" (UTF-8) ------------------------
static std::wstring Stamp(const std::wstring &path) {
  WIN32_FILE_ATTRIBUTE_DATA a = {};
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return L"";
  wchar_t b[64];
  swprintf_s(b, L"%lu:%lu:%08lX%08lX", a.nFileSizeHigh, a.nFileSizeLow, a.ftLastWriteTime.dwHighDateTime, a.ftLastWriteTime.dwLowDateTime);
  return b;
}

static bool CacheGet(const std::wstring &cacheFile, const std::wstring &path, double &lufs) {
  const std::wstring stamp = Stamp(path);
  FILE *f = nullptr;
  if (stamp.empty() || _wfopen_s(&f, cacheFile.c_str(), L"r, ccs=UTF-8") != 0 || !f) return false;
  wchar_t line[1200];
  bool found = false;
  while (!found && fgetws(line, 1200, f)) {
    wchar_t st[64] = {};
    double l = 0;
    int at = 0;
    if (swscanf_s(line, L"%63ls %lf %n", st, 64u, &l, &at) < 2 || !at || stamp != st) continue;
    std::wstring p = line + at;
    while (!p.empty() && (p.back() == L'\n' || p.back() == L'\r')) p.pop_back();
    if (p == path && l < 0) { lufs = l; found = true; }
  }
  fclose(f);
  return found;
}

static void CachePut(const std::wstring &cacheFile, const std::wstring &path, double lufs) {
  const std::wstring stamp = Stamp(path);
  FILE *f = nullptr;
  if (stamp.empty() || !(lufs < 0) || _wfopen_s(&f, cacheFile.c_str(), L"a, ccs=UTF-8") != 0 || !f) return;
  fwprintf(f, L"%ls %.2f %ls\n", stamp.c_str(), lufs, path.c_str());
  fclose(f);
}

// ---- the player's audio effect --------------------------------------------------------------------
// Windows plays OGG / Opus through the media engine but will not hand their samples to a source reader, so the
// effect sits in the engine's own chain: it applies the song's gain and, for a song not measured yet, meters it
// as it plays and adjusts on the way (the result is cached for the next time).
class Effect : public IMFTransform {
 public:
  // A new song: `lufs` < 0 when already known, 0 to measure while playing.
  void Begin(double lufs) {
    AcquireSRWLockExclusive(&lock_);
    meter_ = Meter();
    if (rate_) meter_.Start(rate_, ch_);
    live_ = !(lufs < 0);
    target_ = GainFromLufs(live_ ? kAssumedLufs : lufs);
    gain_ = target_;
    frames_ = 0;
    ReleaseSRWLockExclusive(&lock_);
  }
  // The song is over or skipped: its loudness, if it was being measured and enough of it played (else 0).
  double End() {
    double l = 0;
    AcquireSRWLockExclusive(&lock_);
    if (live_ && rate_ && frames_ >= 60ull * rate_ && !meter_.Result(l)) l = 0;
    live_ = false;
    ReleaseSRWLockExclusive(&lock_);
    return l;
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **pp) override {
    if (id == __uuidof(IUnknown) || id == __uuidof(IMFTransform)) { *pp = static_cast<IMFTransform *>(this); AddRef(); return S_OK; }
    *pp = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs_); }
  ULONG STDMETHODCALLTYPE Release() override { return InterlockedDecrement(&refs_); }   // lives as long as the process

  HRESULT STDMETHODCALLTYPE GetStreamLimits(DWORD *a, DWORD *b, DWORD *c, DWORD *d) override { *a = *b = *c = *d = 1; return S_OK; }
  HRESULT STDMETHODCALLTYPE GetStreamCount(DWORD *in, DWORD *out) override { *in = *out = 1; return S_OK; }
  HRESULT STDMETHODCALLTYPE GetStreamIDs(DWORD, DWORD *, DWORD, DWORD *) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE GetInputStreamInfo(DWORD, MFT_INPUT_STREAM_INFO *i) override {
    *i = {};
    i->dwFlags = MFT_INPUT_STREAM_WHOLE_SAMPLES | MFT_INPUT_STREAM_PROCESSES_IN_PLACE;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetOutputStreamInfo(DWORD, MFT_OUTPUT_STREAM_INFO *i) override {
    *i = {};
    i->dwFlags = MFT_OUTPUT_STREAM_WHOLE_SAMPLES | MFT_OUTPUT_STREAM_PROVIDES_SAMPLES;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAttributes(IMFAttributes **) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE GetInputStreamAttributes(DWORD, IMFAttributes **) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE GetOutputStreamAttributes(DWORD, IMFAttributes **) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE DeleteInputStream(DWORD) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE AddInputStreams(DWORD, DWORD *) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE GetInputAvailableType(DWORD, DWORD index, IMFMediaType **pp) override {
    if (index) return MF_E_NO_MORE_TYPES;
    IMFMediaType *t = nullptr;
    HRESULT hr = MFCreateMediaType(&t);
    if (SUCCEEDED(hr)) hr = t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    if (SUCCEEDED(hr)) hr = t->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    *pp = t;
    return hr;
  }
  HRESULT STDMETHODCALLTYPE GetOutputAvailableType(DWORD, DWORD index, IMFMediaType **pp) override {
    if (!type_) return MF_E_TRANSFORM_TYPE_NOT_SET;
    if (index) return MF_E_NO_MORE_TYPES;
    type_->AddRef();
    *pp = type_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetInputType(DWORD, IMFMediaType *t, DWORD flags) override {
    UINT32 rate = 0, ch = 0;
    if (t) {
      GUID major = {}, sub = {};
      t->GetGUID(MF_MT_MAJOR_TYPE, &major);
      t->GetGUID(MF_MT_SUBTYPE, &sub);
      t->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
      t->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
      if (major != MFMediaType_Audio || sub != MFAudioFormat_Float || rate < 8000 || !ch || ch > 8) return MF_E_INVALIDMEDIATYPE;
    }
    if (flags & MFT_SET_TYPE_TEST_ONLY) return S_OK;
    AcquireSRWLockExclusive(&lock_);
    if (type_) type_->Release();
    type_ = t;
    if (t) t->AddRef();
    rate_ = rate;
    ch_ = ch;
    meter_ = Meter();
    if (rate_) meter_.Start(rate_, ch_);
    frames_ = 0;
    ReleaseSRWLockExclusive(&lock_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetOutputType(DWORD, IMFMediaType *t, DWORD) override {
    if (!t) return S_OK;
    DWORD same = 0;
    if (!type_) return MF_E_TRANSFORM_TYPE_NOT_SET;
    return type_->IsEqual(t, &same) == S_OK ? S_OK : MF_E_INVALIDMEDIATYPE;
  }
  HRESULT STDMETHODCALLTYPE GetInputCurrentType(DWORD, IMFMediaType **pp) override { return GetOutputAvailableType(0, 0, pp); }
  HRESULT STDMETHODCALLTYPE GetOutputCurrentType(DWORD, IMFMediaType **pp) override { return GetOutputAvailableType(0, 0, pp); }
  HRESULT STDMETHODCALLTYPE GetInputStatus(DWORD, DWORD *f) override { *f = held_ ? 0 : MFT_INPUT_STATUS_ACCEPT_DATA; return S_OK; }
  HRESULT STDMETHODCALLTYPE GetOutputStatus(DWORD *f) override { *f = held_ ? MFT_OUTPUT_STATUS_SAMPLE_READY : 0; return S_OK; }
  HRESULT STDMETHODCALLTYPE SetOutputBounds(LONGLONG, LONGLONG) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE ProcessEvent(DWORD, IMFMediaEvent *) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE ProcessMessage(MFT_MESSAGE_TYPE msg, ULONG_PTR) override {
    if (msg == MFT_MESSAGE_COMMAND_FLUSH && held_) { held_->Release(); held_ = nullptr; }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ProcessInput(DWORD, IMFSample *s, DWORD) override {
    if (held_) return MF_E_NOTACCEPTING;
    held_ = s;
    s->AddRef();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ProcessOutput(DWORD, DWORD, MFT_OUTPUT_DATA_BUFFER *out, DWORD *status) override {
    *status = 0;
    if (!held_) return MF_E_TRANSFORM_NEED_MORE_INPUT;
    IMFMediaBuffer *b = nullptr;
    if (SUCCEEDED(held_->ConvertToContiguousBuffer(&b)) && b) {
      BYTE *p = nullptr;
      DWORD len = 0;
      if (SUCCEEDED(b->Lock(&p, nullptr, &len))) {
        Process((float *)p, len);
        b->Unlock();
      }
      b->Release();
    }
    out->pSample = held_;   // handed on, changed in place
    held_ = nullptr;
    return S_OK;
  }

 private:
  static constexpr double kAssumedLufs = -10.0;   // a typical modern master
  void Process(float *p, DWORD bytes) {
    AcquireSRWLockExclusive(&lock_);
    const size_t frames = ch_ ? bytes / (sizeof(float) * ch_) : 0;
    if (frames) {
      if (live_) {
        meter_.Add(p, frames);
        const unsigned long long before = frames_ / rate_;
        frames_ += frames;
        double l = 0;
        // once a second; a quiet intro must not turn the song up before the loud part is heard
        if (frames_ / rate_ != before && frames_ >= 5ull * rate_ && meter_.Result(l))
          target_ = GainFromLufs(frames_ < 45ull * rate_ && l < kAssumedLufs - 2.0 ? kAssumedLufs - 2.0 : l);
      }
      // glide to the target: about 3 dB per second
      const float up = powf(1.4125f, 1.0f / rate_), down = 1.0f / up;
      for (size_t i = 0; i < frames; ++i) {
        if (gain_ < target_) gain_ = gain_ * up < target_ ? gain_ * up : target_;
        else if (gain_ > target_) gain_ = gain_ * down > target_ ? gain_ * down : target_;
        for (UINT c = 0; c < ch_; ++c) p[i * ch_ + c] *= gain_;
      }
    }
    ReleaseSRWLockExclusive(&lock_);
  }

  volatile LONG refs_ = 1;
  SRWLOCK lock_ = SRWLOCK_INIT;
  IMFMediaType *type_ = nullptr;
  IMFSample *held_ = nullptr;
  Meter meter_;
  UINT32 rate_ = 0, ch_ = 0;
  unsigned long long frames_ = 0;
  bool live_ = false;
  float gain_ = 1.0f, target_ = 1.0f;
};

}  // namespace loudness
