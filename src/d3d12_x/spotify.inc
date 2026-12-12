// Spotify in place of the game's music, through Windows' own media controls: the desktop app that is already open
// (no sign-in, no Spotify Web API, no audio goes through the game).
//  * play / pause follow the game like the playlist does, the pad's skip goes to the next track
//  * a card shows each new track with its cover
//  * the app's volume in the Windows mixer is held at the level of the game's own music and given back on pause
//    and on quit (kept in spotify_volume.txt until then, for the next start if the game did not quit normally)
// Included by music.inc, before namespace music.
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#pragma comment(lib, "runtimeobject.lib")

namespace spotify {

// set by music.inc
static volatile LONG g_selected = 0;     // Spotify is the music source
static volatile LONG g_want = 0;         // the game would play music now
static volatile LONG g_skip = 0;
static volatile float g_slider = 1.0f;   // the game's music volume
// set here
static volatile LONG g_present = 0;      // the app is open and has something to play

static HANDLE g_wake = nullptr, g_quit = nullptr, g_done = nullptr;
static wchar_t g_saved[MAX_PATH] = {};   // spotify_volume.txt
static void (*g_changed)() = nullptr;    // g_present changed

// Spotify evens out its tracks at -14 LUFS; the game's music is -24 LUFS at slider 0.70, so -21 before the slider.
static const float kRatio = 0.4467f;     // -7 dB

// ---- Windows mixer ------------------------------------------------------------------------------
// Calls fn for every audio session of Spotify.exe on every output device.
template <class F> static int ForEachSession(F fn) {
  int count = 0;
  winrt::com_ptr<IMMDeviceEnumerator> en;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), en.put_void()))) return 0;
  winrt::com_ptr<IMMDeviceCollection> devs;
  UINT n = 0;
  if (FAILED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, devs.put())) || FAILED(devs->GetCount(&n))) return 0;
  for (UINT d = 0; d < n; ++d) {
    winrt::com_ptr<IMMDevice> dev;
    winrt::com_ptr<IAudioSessionManager2> mgr;
    winrt::com_ptr<IAudioSessionEnumerator> list;
    int m = 0;
    if (FAILED(devs->Item(d, dev.put())) || FAILED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, mgr.put_void())) ||
        FAILED(mgr->GetSessionEnumerator(list.put())) || FAILED(list->GetCount(&m))) continue;
    for (int i = 0; i < m; ++i) {
      winrt::com_ptr<IAudioSessionControl> c;
      if (FAILED(list->GetSession(i, c.put()))) continue;
      auto c2 = c.try_as<IAudioSessionControl2>();
      auto vol = c.try_as<ISimpleAudioVolume>();
      DWORD pid = 0;
      if (!c2 || !vol || FAILED(c2->GetProcessId(&pid)) || !pid) continue;
      HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
      if (!p) continue;
      wchar_t path[MAX_PATH] = {};
      DWORD len = MAX_PATH;
      const bool ok = QueryFullProcessImageNameW(p, 0, path, &len) != 0;
      CloseHandle(p);
      const wchar_t *name = ok ? wcsrchr(path, L'\\') : nullptr;
      if (name && _wcsicmp(name + 1, L"Spotify.exe") == 0) { fn(vol.get()); ++count; }
    }
  }
  return count;
}

static float g_original = -1.0f;   // the mixer volume before we touched it (-1: untouched)

static int SetMixer(float v) {   // how many sessions took it
  return ForEachSession([v](ISimpleAudioVolume *s) { s->SetMasterVolume(v, nullptr); });
}
static void Hold(float slider) {
  if (g_original < 0) {
    float cur = -1.0f;
    ForEachSession([&cur](ISimpleAudioVolume *s) { if (cur < 0) s->GetMasterVolume(&cur); });
    if (cur < 0) return;   // no audio session yet
    g_original = cur;
    char text[32];
    const int n = sprintf_s(text, "%.4f", cur);
    HANDLE f = CreateFileW(g_saved, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD wr = 0;
    if (f != INVALID_HANDLE_VALUE) { WriteFile(f, text, (DWORD)n, &wr, nullptr); CloseHandle(f); }
    log_line("[spotify] mixer volume was %.2f, now %.2f (game music %.2f)\r\n", cur, kRatio * slider, slider);
  }
  SetMixer(kRatio * slider);
}
// Without an audio session (the app closed it, or plays on another device) Windows keeps the lowered volume for
// the app, so it stays owed: tried again until a session takes it, and at the next start.
static void GiveBack() {
  if (g_original < 0 || SetMixer(g_original) == 0) return;
  log_line("[spotify] mixer volume back to %.2f\r\n", g_original);
  g_original = -1.0f;
  DeleteFileW(g_saved);
}
static void Recover() {   // the last run ended without giving the volume back
  HANDLE f = CreateFileW(g_saved, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return;
  char text[32] = {};
  DWORD got = 0;
  ReadFile(f, text, sizeof(text) - 1, &got, nullptr);
  CloseHandle(f);
  const float v = (float)atof(text);
  if (v <= 0.0f || v > 1.0f) { DeleteFileW(g_saved); return; }
  g_original = v;   // given back as soon as the app has an audio session
}

// ---- media controls -----------------------------------------------------------------------------
using namespace winrt::Windows::Media::Control;
using winrt::Windows::Storage::Streams::DataReader;
typedef GlobalSystemMediaTransportControlsSession Session;
typedef GlobalSystemMediaTransportControlsSessionPlaybackStatus Status;

static void Card(const Session &s, const std::wstring &title, const std::wstring &artist, const std::wstring &album,
                 const winrt::Windows::Storage::Streams::IRandomAccessStreamReference &thumb) {
  const bool pt = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_PORTUGUESE;
  overlay::Card c;
  c.head = pt ? L"SPOTIFY  \u2022  TOCANDO AGORA" : L"SPOTIFY  \u2022  NOW PLAYING";
  c.line1 = title;
  c.line2 = artist;
  c.line3 = album;
  c.music = true;
  c.accent = 0xFF1DB954;
  if (overlay::g_hintSkip) c.hint = pt ? L"L3 / F8  \u2022  pr\u00F3xima" : L"L3 / F8  \u2022  next";
  try {
    if (thumb) {
      auto st = thumb.OpenReadAsync().get();
      const uint32_t size = (uint32_t)st.Size();
      if (size > 0 && size < (8u << 20)) {
        DataReader r(st.GetInputStreamAt(0));
        r.LoadAsync(size).get();
        auto bytes = std::make_shared<std::vector<uint8_t>>(size);
        r.ReadBytes(*bytes);
        c.artMem = bytes;
      }
    }
  } catch (...) {
  }
  log_line("[spotify] card: %ls - %ls (cover %zu bytes)\r\n", artist.c_str(), title.c_str(), c.artMem ? c.artMem->size() : 0);
  overlay::Push(c);
}

static DWORD WINAPI Thread(void *) {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  Recover();
  GlobalSystemMediaTransportControlsSessionManager mgr{nullptr};
  try {
    mgr = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
  } catch (winrt::hresult_error const &e) {
    log_line("[spotify] Windows media controls not available (0x%08X)\r\n", (unsigned)e.code());
    SetEvent(g_done);
    return 0;
  }
  log_line("[spotify] media controls ready\r\n");
  bool wanted = false;          // what we last asked for
  bool cardDue = true;          // show the track even if it did not change
  float slider = -1.0f;
  std::wstring last;            // title + artist on the last card
  HANDLE events[2] = {g_quit, g_wake};
  for (;;) {
    const bool quit = WaitForMultipleObjects(2, events, FALSE, 250) == WAIT_OBJECT_0;
    try {
      Session s{nullptr};
      if (g_selected || wanted)
        for (auto const &x : mgr.GetSessions())
          if (std::wstring(x.SourceAppUserModelId()).find(L"Spotify") != std::wstring::npos) { s = x; break; }
      if (g_selected && (LONG)(s != nullptr) != g_present) {
        g_present = s != nullptr;
        log_line("[spotify] %s\r\n", s ? "app found" : "app not open: the game's music stays");
        if (g_changed) g_changed();
      }
      const bool want = !quit && s && g_selected && g_want;
      if (!s) wanted = false;
      else if (want != wanted) {
        if (want) {
          Hold(g_slider);
          slider = g_slider;
          if (s.GetPlaybackInfo().PlaybackStatus() != Status::Playing) s.TryPlayAsync().get();
          // after a long pause the app has no audio session until it plays: catch it as soon as it appears
          for (int i = 0; i < 40 && g_original < 0; ++i) { Sleep(25); Hold(slider); }
          cardDue = true;
        } else {
          s.TryPauseAsync().get();
          Sleep(150);          // let the sound stop before the volume comes back
          GiveBack();
        }
        log_line("[spotify] %s\r\n", want ? "play" : "pause");
        wanted = want;
      }
      if (!wanted) GiveBack();
      if (quit) break;
      if (!wanted) { InterlockedExchange(&g_skip, 0); continue; }
      if (g_original < 0 || slider != g_slider) { slider = g_slider; Hold(slider); }
      if (InterlockedExchange(&g_skip, 0)) s.TrySkipNextAsync().get();
      auto p = s.TryGetMediaPropertiesAsync().get();
      const std::wstring title(p.Title()), artist(p.Artist());
      const std::wstring key = title + L'\t' + artist;
      if (!title.empty() && (key != last || cardDue)) {
        const bool changed = key != last;
        last = key;
        cardDue = false;
        // the cover can arrive a moment after the names
        if (changed) { Sleep(400); p = s.TryGetMediaPropertiesAsync().get(); }
        Card(s, title, artist, std::wstring(p.AlbumTitle()), p.Thumbnail());
      }
    } catch (winrt::hresult_error const &e) {
      log_line("[spotify] media control error 0x%08X\r\n", (unsigned)e.code());
      Sleep(2000);
      if (quit) break;
    }
  }
  SetEvent(g_done);
  return 0;
}

static void Wake() { if (g_wake) SetEvent(g_wake); }

static void Start(void (*changed)()) {
  g_changed = changed;
  GetModuleFileNameW(nullptr, g_saved, MAX_PATH);
  if (wchar_t *sl = wcsrchr(g_saved, L'\\')) wcscpy_s(sl + 1, MAX_PATH - (sl + 1 - g_saved), L"spotify_volume.txt");
  g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  g_quit = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  g_done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (HANDLE h = CreateThread(nullptr, 0, Thread, nullptr, 0, nullptr)) CloseHandle(h);
}

// The game is closing: pause and give the volume back first.
static void Stop() {
  if (!g_quit) return;
  SetEvent(g_quit);
  WaitForSingleObject(g_done, 1500);
}

}
