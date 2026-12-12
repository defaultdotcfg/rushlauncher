// What the player is doing, for RushLauncher's Discord Rich Presence.
//
// RushLauncher passes ONRUSH_PRESENCE = full path of a small UTF-8 file; a thread rewrites it (key=value lines)
// when something changes. Nothing is patched here: the values are read from the game with ReadProcessMemory on
// ourselves, so a pointer that is not valid at that moment only leaves a line out.
//   screen  : the music manager's state (music.inc): title, menu, loading, race, replay, credits.
//   event   : [[exe+0x17F8FB0]+0x40], the event's phase config. Its vtable names the mode, +0x10 is the track.
//   racers  : list at [[exe+0x1550E60]+0x328], 0x20 per entry, +0x18 the racer's block (+0 name, +0xF8 vehicle
//             class 1..8). The first half of the list is the blue team, the second half the orange one.
//   score   : floats per round, blue at exe+0x16954A0, orange at exe+0x16954BC; round index at exe+0x16954D8.
//             These are the points of Overdrive; the other modes show no score (the Countdown clock on screen is
//             not this block).
namespace presence {

static uint8_t *g_exe = nullptr;
static wchar_t g_path[MAX_PATH] = {};

static bool Read(const void *from, void *to, size_t n) {
  SIZE_T got = 0;
  return from && ReadProcessMemory(GetCurrentProcess(), from, to, n, &got) && got == n;
}
template <class T> static T At(const void *p) {
  T v = {};
  Read(p, &v, sizeof(v));
  return v;
}
// A printable zero-terminated string of at most 63 bytes, or "".
static std::string Text(const void *p) {
  char b[64] = {};
  if (!Read(p, b, sizeof(b) - 1)) return "";
  for (const char *c = b; *c; ++c)
    if ((unsigned char)*c < 0x20) return "";
  return b;
}

static const struct { uint32_t vtable; const char *name; } kModes[] = {
    {0x141BC38, "overdrive"}, {0x141BD58, "countdown"}, {0x141BDB8, "lockdown"}, {0x141BCF8, "switch"},
    {0x141BE18, "practice"}, {0x141BBD8, "cruise"}, {0x141BC98, "intro"}};
static const char *const kVehicles[8] = {"Blade", "Outlaw", "Vortex", "Charger", "Interceptor", "Dynamo", "Titan", "Enforcer"};

static std::string TrackName(const std::string &id) {
  std::string key = "ID_TRACKNAME_" + id;
  for (char &c : key) c = (char)toupper((unsigned char)c);
  if (gfxopt::g_trueLocalise) {
    const char *s = gfxopt::g_trueLocalise(key.c_str());
    const std::string name = s ? Text(s) : std::string();
    if (!name.empty() && name.compare(0, 3, "ID_") != 0) return name;
  }
  return "";
}

static void AddVehicleAndScore(std::string &out, const char *mode) {
  uint8_t *root = At<uint8_t *>(g_exe + 0x01550E60);
  uint8_t *list = root ? At<uint8_t *>(root + 0x328) : nullptr;
  if (!list) return;
  const std::string me = Text(g_exe + 0x015362E0);
  int count = 0, local = 0, vehicle[12] = {};
  for (; count < 12; ++count) {
    uint8_t *racer = At<uint8_t *>(list + 0x18 + 0x20 * count);
    const std::string name = racer ? Text(racer) : std::string();
    if (name.empty()) break;
    vehicle[count] = (int)At<uint32_t>(racer + 0xF8);
    if (name == me) local = count;
  }
  if (count == 0) return;
  if (vehicle[local] >= 1 && vehicle[local] <= 8) out += std::string("vehicle=") + kVehicles[vehicle[local] - 1] + "\n";

  const int round = (int)At<uint32_t>(g_exe + 0x016954D8);
  if (strcmp(mode, "overdrive") != 0 || count < 2 || round < 0 || round > 6) return;
  float team[2][7] = {};
  if (!Read(g_exe + 0x016954A0, team[0], sizeof(team[0])) || !Read(g_exe + 0x016954BC, team[1], sizeof(team[1]))) return;
  const int mine = local < count / 2 ? 0 : 1;
  int wins[2] = {0, 0};
  for (int r = 0; r < round; ++r)
    if (team[0][r] != team[1][r]) ++wins[team[0][r] > team[1][r] ? 0 : 1];
  for (int t = 0; t < 2; ++t)
    if (!(team[t][round] >= 0.0f && team[t][round] < 1000000.0f)) return;
  char b[128];
  _snprintf_s(b, _TRUNCATE, "score=%d\nrival=%d\nrounds=%d\nrivalRounds=%d\n", (int)team[mine][round], (int)team[1 - mine][round],
              wins[mine], wins[1 - mine]);
  out += b;
}

static std::string Describe(const char *screen) {
  std::string out = std::string("screen=") + screen + "\n";
  if (strcmp(screen, "race") != 0 && strcmp(screen, "loading") != 0) return out;
  uint8_t *session = At<uint8_t *>(g_exe + 0x017F8FB0);
  uint8_t *event = session ? At<uint8_t *>(session + 0x40) : nullptr;
  if (!event) return out;
  const uint8_t *vtable = At<const uint8_t *>(event);
  const char *mode = "";
  for (const auto &m : kModes)
    if (vtable == g_exe + m.vtable) mode = m.name;
  if (!mode[0]) return out;
  out += std::string("mode=") + mode + "\n";
  const std::string track = TrackName(Text(event + 0x10));
  if (!track.empty()) out += "track=" + track + "\n";
  if (strcmp(screen, "race") == 0) AddVehicleAndScore(out, mode);
  return out;
}

static void Write(const std::string &text) {
  const std::wstring tmp = std::wstring(g_path) + L".tmp";
  HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return;
  DWORD wr = 0;
  WriteFile(f, text.data(), (DWORD)text.size(), &wr, nullptr);
  CloseHandle(f);
  MoveFileExW(tmp.c_str(), g_path, MOVEFILE_REPLACE_EXISTING);
}

static DWORD WINAPI Thread(LPVOID) {
  std::string last, loggedKey;
  const char *screen = nullptr;
  for (;;) {
    Sleep(2000);
    const LONG s = music::g_state;
    if (s == 1) screen = "title";
    else if (s == 2) screen = "menu";
    else if (s == 3 || s == 6) screen = "loading";
    else if (s == 4 || s == 5 || (s >= 7 && s <= 13)) screen = "race";
    else if (s == 14) screen = "replay";
    else if (s == 15) screen = "credits";   // 0 (logo) and 16 (no music): the last screen stays
    if (!screen) continue;
    const std::string now = Describe(screen);
    if (now == last) continue;
    last = now;
    Write(now);
    const std::string key = now.substr(0, now.find("score="));   // the log gets screen changes, not every point
    if (key != loggedKey) {
      loggedKey = key;
      std::string line = now;
      for (char &c : line) if (c == '\n') c = ' ';
      log_line("[presence] %s\r\n", line.c_str());
    }
  }
}

static void Install(HMODULE hExe) {
  g_exe = (uint8_t *)hExe;
  const DWORD n = GetEnvironmentVariableW(L"ONRUSH_PRESENCE", g_path, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) return;
  HANDLE h = CreateThread(nullptr, 0, Thread, nullptr, 0, nullptr);
  if (h) CloseHandle(h);
}

}  // namespace presence
