// The two lines of Discord's Rich Presence, from what the bridge writes to presence.txt (d3d12_x/presence.inc),
// in the launcher's language.
//   in a race : "Overdrive · Big Dune Beach" / "Interceptor · 3140 x 4420 · rodadas 1-0" (points: Overdrive only)
//   elsewhere : "Nos menus", "Carregando", ... / "RushLauncher vX"
#include <map>

static void DiscordPresenceText(std::string &details, std::string &state)
{
    auto utf8 = [](const wchar_t *w) {
        char b[256] = {};
        WideCharToMultiByte(CP_UTF8, 0, w, -1, b, sizeof(b) - 1, nullptr, nullptr);
        return std::string(b);
    };
    auto tr = [&](const wchar_t *pt, const wchar_t *en, const wchar_t *es) { return utf8(g_uiLang == 0 ? pt : g_uiLang == 1 ? en : es); };

    std::map<std::string, std::string> v;
    wchar_t path[MAX_PATH];
    swprintf_s(path, L"%ls\\presence.txt", g_exeDir);
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE)
    {
        char b[1024] = {};
        DWORD got = 0;
        ReadFile(f, b, sizeof(b) - 1, &got, nullptr);
        CloseHandle(f);
        std::string all(b, got);
        for (size_t pos = 0; pos < all.size();)
        {
            size_t end = all.find('\n', pos);
            if (end == std::string::npos) break;
            std::string line = all.substr(pos, end - pos);
            pos = end + 1;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            size_t eq = line.find('=');
            if (eq != std::string::npos) v[line.substr(0, eq)] = line.substr(eq + 1);
        }
    }

    const std::string screen = v["screen"], mode = v["mode"], version = "RushLauncher v" + utf8(OLAUNCHER_VERSION);
    details = tr(L"Jogando ONRUSH", L"Playing ONRUSH", L"Jugando a ONRUSH");
    state = version;
    if (screen == "title") details = tr(L"Na tela inicial", L"On the title screen", L"En la pantalla de inicio");
    else if (screen == "menu") details = tr(L"Nos menus", L"In the menus", L"En los menús");
    else if (screen == "replay") details = tr(L"Vendo um replay", L"Watching a replay", L"Viendo una repetición");
    else if (screen == "credits") details = tr(L"Vendo os créditos", L"Watching the credits", L"Viendo los créditos");
    else if (screen == "loading" || screen == "race")
    {
        std::string name = mode == "overdrive" ? "Overdrive" : mode == "countdown" ? "Countdown" : mode == "lockdown" ? "Lockdown" :
                           mode == "switch" ? "Switch" : mode == "practice" ? tr(L"Treinamento", L"Training", L"Entrenamiento") : "";
        if (!v["track"].empty())
        {   // the game writes track names in capitals: "BIG DUNE BEACH" -> "Big Dune Beach"
            wchar_t w[128] = {};
            MultiByteToWideChar(CP_UTF8, 0, v["track"].c_str(), -1, w, 127);
            for (int i = 1; w[i]; ++i)
                if (w[i - 1] != L' ' && w[i - 1] != L'-') CharLowerBuffW(&w[i], 1);
            name += (name.empty() ? "" : " · ") + utf8(w);
        }
        if (!name.empty()) details = name;
        if (screen == "loading") state = tr(L"Carregando", L"Loading", L"Cargando");
        else
        {
            std::string line = v["vehicle"];
            if (!v["score"].empty())
            {
                line += (line.empty() ? "" : " · ") + v["score"] + " x " + v["rival"];
                if (!v["rounds"].empty())
                    line +=" · " + tr(L"rodadas ", L"rounds ", L"rondas ") + v["rounds"] + "-" + v["rivalRounds"];
            }
            state = !line.empty() ? line : tr(L"Em corrida", L"Racing", L"En carrera");
        }
    }
}
