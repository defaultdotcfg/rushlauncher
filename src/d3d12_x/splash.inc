// The launcher shows a small splash window the moment JOGAR is clicked (launcher splash.inc). This side tells it when
// the game has finished loading: ONRUSH_SPLASH_EVENT = event set when the boot is done.

// Called at the top of every Present. The launcher's small splash window (launcher splash.inc) stays up until the
// game has finished booting: the boot thread is done (g_bootThreadDone) and the legal screen has started to draw.
static void Splash_OnPresent(ID3D12Resource *, UINT frame) {
  static UINT s_doneFrame = 0;
  static ULONGLONG s_doneTick = 0;
  static bool s_sent = false;
  if (s_sent) return;
  if (!s_doneFrame && g_bootThreadDone) { s_doneFrame = frame; s_doneTick = GetTickCount64(); }
  // The legal screen is the first thing the game draws once the boot thread is done. Frames are slow while the game is
  // still loading, so waiting a fixed number of frames kept the splash over the legal screen for seconds: let it go after
  // a handful of frames, at most 400 ms after the boot finished.
  if ((s_doneFrame && (frame >= s_doneFrame + 6 || GetTickCount64() - s_doneTick >= 400)) || frame >= 1800) {
    s_sent = true;
    wchar_t name[128] = {};
    if (GetEnvironmentVariableW(L"ONRUSH_SPLASH_EVENT", name, 128) == 0) return;
    if (HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, name)) { SetEvent(ev); CloseHandle(ev); }
    log_line("[splash] boot done: the launcher's splash can go (frame %u)\r\n", frame);
  }
}
