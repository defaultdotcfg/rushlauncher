// ============================================================================
// "Online" tab: the switch for the bridge's LAN mode (src/d3d12_x/lan.inc) and the port on the router. Rooms, the
// host's IP and joining by it are all in the game (Quick play card, src/d3d12_x/online_card.inc).
// onrush.ini [Online] Enabled / OpenPort; the game gets -langame (OnRushLauncher.cpp).
// OpenPort: while the launcher is open and online, port 1337 is open on the router (upnp.inc).
// ============================================================================
#define ID_TAB_ONLINE    1160
#define ID_ON_ENABLE     1162
#define ID_ON_UPNP       1165
#define WM_UPNP_STATE    (WM_USER + 141)
#include "upnp.inc"

static HWND g_hTabOnline = nullptr, g_hOnEnable = nullptr, g_hOnUpnp = nullptr;

enum OnlineStr { N_TAB, N_TITLE, N_HINT, N_ENABLE, N_NOTE, N_HOME_ON, N_UPNP, N_UP_SEARCH, N_UP_OPEN, N_UP_NOROUTER, N_UP_REFUSED,
                 N_UP_CGNAT, N_STR_COUNT };
static const wchar_t *kOnlineStr[N_STR_COUNT][3] = {
    { L"Online", L"Online", L"Online" },
    { L"ONLINE", L"ONLINE", L"ONLINE" },
    { L"Jogue com amigos, de um PC para o outro. No jogo, abra Jogo rápido na tela Jogar para criar uma sala ou entrar em uma.",
      L"Play with friends, PC to PC. In the game, open Quick play on the Play screen to create a room or join one.",
      L"Juega con amigos, de un PC a otro. En el juego, abre la partida rápida en la pantalla Jugar para crear una sala o entrar en una." },
    { L"Jogar online", L"Play online", L"Jugar online" },
    { L"Se o Windows perguntar, permita o acesso à rede. Pela internet, o anfitrião abre a porta UDP 1337, escolhe Copiar meu IP no jogo e envia aos amigos, que o copiam e escolhem Entrar pelo IP copiado.",
      L"If Windows asks, allow network access. Over the internet, the host opens UDP port 1337, picks Copy my IP in the game and sends it to friends, who copy it and pick Join by the copied IP.",
      L"Si Windows pregunta, permite el acceso a la red. Por internet, el anfitrión abre el puerto UDP 1337, elige Copiar mi IP en el juego y la envía; los amigos la copian y eligen Entrar con la IP copiada." },
    { L"Online ligado", L"Online is on", L"Online activado" },
    { L"Abrir a porta no roteador", L"Open the port on the router", L"Abrir el puerto en el router" },
    { L"Procurando o roteador...", L"Looking for the router...", L"Buscando el router..." },
    { L"Porta aberta.", L"Port open.", L"Puerto abierto." },
    { L"O roteador não respondeu. Ligue o UPnP nas configurações dele ou libere a porta UDP 1337 por lá.",
      L"The router did not answer. Turn UPnP on in its settings, or forward UDP port 1337 there.",
      L"El router no respondió. Activa UPnP en su configuración o abre allí el puerto UDP 1337." },
    { L"O roteador recusou abrir a porta (erro %ls). Talvez outro PC já a esteja usando.",
      L"The router refused to open the port (error %ls). Another PC may be using it.",
      L"El router se negó a abrir el puerto (error %ls). Puede que otro PC lo esté usando." },
    { L"A porta abriu, mas seu provedor não dá um endereço próprio (CGNAT). Use uma rede virtual, como Radmin VPN ou ZeroTier.",
      L"The port opened, but your provider gives you no address of your own (CGNAT). Use a virtual network, such as Radmin VPN or ZeroTier.",
      L"El puerto se abrió, pero tu proveedor no te da una dirección propia (CGNAT). Usa una red virtual, como Radmin VPN o ZeroTier." },
};
static const wchar_t *NT(OnlineStr s) { return kOnlineStr[s][g_uiLang]; }

struct LanAddr { DWORD ip, broadcast; std::wstring name; };   // network byte order

// The IPv4 addresses of this PC, the ones with a gateway (the real network) first.
static std::vector<LanAddr> OnLocalAddresses()
{
    std::vector<LanAddr> out, rest;
    ULONG size = 32768;
    std::vector<BYTE> buf(size);
    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_INCLUDE_GATEWAYS;
    ULONG r = GetAdaptersAddresses(AF_INET, flags, nullptr, (IP_ADAPTER_ADDRESSES *)buf.data(), &size);
    if (r == ERROR_BUFFER_OVERFLOW) { buf.resize(size); r = GetAdaptersAddresses(AF_INET, flags, nullptr, (IP_ADAPTER_ADDRESSES *)buf.data(), &size); }
    if (r != NO_ERROR) return out;
    for (IP_ADAPTER_ADDRESSES *a = (IP_ADAPTER_ADDRESSES *)buf.data(); a; a = a->Next)
    {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        for (IP_ADAPTER_UNICAST_ADDRESS *u = a->FirstUnicastAddress; u; u = u->Next)
        {
            DWORD ip = ((sockaddr_in *)u->Address.lpSockaddr)->sin_addr.s_addr;
            if ((ip & 0xFFFF) == 0xFEA9) continue;   // 169.254.x.x: no network
            DWORD bits = u->OnLinkPrefixLength, mask = bits ? htonl(0xFFFFFFFFu << (32 - min(bits, 32ul))) : 0;
            (a->FirstGatewayAddress ? out : rest).push_back(LanAddr{ ip, ip | ~mask, a->FriendlyName });
        }
    }
    out.insert(out.end(), rest.begin(), rest.end());
    return out;
}

// ---- the port on the router ----------------------------------------------------------------------------------
// One worker at a time brings the router to what is wanted; the calls can take seconds.
enum UpState { UP_OFF, UP_SEARCH, UP_OPEN, UP_NOROUTER, UP_REFUSED, UP_CGNAT };
static SRWLOCK g_upLock = SRWLOCK_INIT;
static UpState g_upState = UP_OFF;
static std::wstring g_upText;      // the internet address, or the router's error code
static UpnpRouter g_upRouter;
static bool g_upWant = false, g_upDone = false, g_upRunning = false, g_upMapped = false;

static void UpShow(HWND hwnd, UpState state, const std::string &text)
{
    AcquireSRWLockExclusive(&g_upLock);
    g_upState = state;
    g_upText.assign(text.begin(), text.end());
    ReleaseSRWLockExclusive(&g_upLock);
    PostMessageW(hwnd, WM_UPNP_STATE, 0, 0);
}

static DWORD WINAPI UpThread(LPVOID param)
{
    HWND hwnd = (HWND)param;
    for (;;)
    {
        AcquireSRWLockExclusive(&g_upLock);
        const bool want = g_upWant, done = g_upDone == want;
        if (done) g_upRunning = false;
        g_upDone = want;
        ReleaseSRWLockExclusive(&g_upLock);
        if (done) return 0;
        if (!want)
        {
            if (g_upMapped) UpnpClosePort(g_upRouter, 1337);
            g_upMapped = false;
            UpShow(hwnd, UP_OFF, "");
            continue;
        }
        UpShow(hwnd, UP_SEARCH, "");
        const std::vector<LanAddr> mine = OnLocalAddresses();
        UpnpRouter router;
        // A virtual network (Radmin VPN) has a gateway too and may be listed first, with no router behind it: ask on
        // each address until one answers.
        bool found = false;
        if (mine.empty()) found = UpnpFind(INADDR_ANY, router);
        for (size_t i = 0; i < mine.size() && !found; ++i) { router = UpnpRouter(); found = UpnpFind(mine[i].ip, router); }
        if (!found) { UpShow(hwnd, UP_NOROUTER, ""); continue; }
        const int code = UpnpOpenPort(router, 1337);
        if (code != 0) { UpShow(hwnd, code < 0 ? UP_NOROUTER : UP_REFUSED, std::to_string(code)); continue; }
        g_upRouter = router;
        g_upMapped = true;
        const std::string ip = UpnpExternalIp(router);
        UpShow(hwnd, ip.empty() || UpnpPrivateAddress(ip) ? UP_CGNAT : UP_OPEN, ip);
    }
}

// Follows the two switches. `again`: try once more after a failure (JOGAR).
static void UpSync(HWND hwnd, bool again = false)
{
    const bool want = g_config.onlineOn && g_config.onlineUpnp;
    AcquireSRWLockExclusive(&g_upLock);
    g_upWant = want;
    if (again && want && !g_upRunning) g_upDone = false;
    const bool start = !g_upRunning && g_upDone != want;
    if (start) g_upRunning = true;
    ReleaseSRWLockExclusive(&g_upLock);
    if (start)
    {
        if (HANDLE t = CreateThread(nullptr, 0, UpThread, hwnd, 0, nullptr)) CloseHandle(t);
        else g_upRunning = false;
    }
}

// The launcher is closing. With the game still running the port stays (the room is in use); it expires by itself.
static void UpShutdown(bool gameRunning)
{
    if (g_upMapped && !g_upRunning && !gameRunning) UpnpClosePort(g_upRouter, 1337);
}

// ---- controls -------------------------------------------------------------------------------------------------
static void OnCreateControls(HWND hwnd)
{
    const int X = UI_PANEL_X, W = UI_PANEL_W;
    DWORD od = WS_CHILD | WS_TABSTOP | BS_OWNERDRAW;
    g_hTabOnline = CreateWindowW(L"BUTTON", L"", od | WS_VISIBLE, 16, PLAYLIST_HIDDEN ? 372 : 420, 184, 42, hwnd, (HMENU)ID_TAB_ONLINE, nullptr, nullptr);
    g_hOnEnable = CreateWindowW(L"BUTTON", L"", od, X, 148, W, 24, hwnd, (HMENU)ID_ON_ENABLE, nullptr, nullptr);
    g_hOnUpnp = CreateWindowW(L"BUTTON", L"", od, X, 188, W, 24, hwnd, (HMENU)ID_ON_UPNP, nullptr, nullptr);
    UpSync(hwnd);
}

static void OnApplyLanguage()
{
    SetWindowTextW(g_hTabOnline, NT(N_TAB));
    SetWindowTextW(g_hOnEnable, NT(N_ENABLE));
    SetWindowTextW(g_hOnUpnp, NT(N_UPNP));
}

static void OnUpdateVisibility(HWND hwnd)
{
    if (!g_hOnEnable) return;
    ShowWindow(g_hOnEnable, g_tab == 6 ? SW_SHOW : SW_HIDE);
    ShowWindow(g_hOnUpnp, g_tab == 6 && g_config.onlineOn ? SW_SHOW : SW_HIDE);
    InvalidateRect(g_hTabOnline, nullptr, TRUE);
}

static void OnUpnpState(HWND hwnd) { InvalidateRect(hwnd, nullptr, FALSE); }

static void OnDrawPanel(HDC hdc)
{
    const int X = UI_PANEL_X, W = UI_PANEL_W;
    SelectObject(hdc, g_hFontPlay); SetTextColor(hdc, COLOR_TEXT_PRIMARY);
    TextOutW(hdc, X, 20, NT(N_TITLE), (int)wcslen(NT(N_TITLE)));
    SelectObject(hdc, g_hFontUI); SetTextColor(hdc, COLOR_TEXT_MUTED);
    RECT hint = { X, 54, X + W, 144 };
    DrawTextW(hdc, NT(N_HINT), -1, &hint, DT_LEFT | DT_WORDBREAK);
    if (!g_config.onlineOn) return;

    AcquireSRWLockShared(&g_upLock);
    const UpState state = g_upState;
    const std::wstring detail = g_upText;
    ReleaseSRWLockShared(&g_upLock);
    int top = 232;
    if (state != UP_OFF)
    {
        const OnlineStr s = state == UP_SEARCH ? N_UP_SEARCH : state == UP_OPEN ? N_UP_OPEN : state == UP_NOROUTER ? N_UP_NOROUTER :
                            state == UP_REFUSED ? N_UP_REFUSED : N_UP_CGNAT;
        wchar_t line[320];
        swprintf_s(line, NT(s), detail.c_str());
        SetTextColor(hdc, state == UP_NOROUTER || state == UP_REFUSED || state == UP_CGNAT ? COLOR_ACCENT_ORANGE : COLOR_TEXT_PRIMARY);
        RECT r = { X, top, X + W, top + 120 };
        top += DrawTextW(hdc, line, -1, &r, DT_LEFT | DT_WORDBREAK) + 14;
    }
    SetTextColor(hdc, COLOR_TEXT_MUTED);
    RECT note = { X, top, X + W, UI_H - 100 };
    DrawTextW(hdc, NT(N_NOTE), -1, &note, DT_LEFT | DT_WORDBREAK);
}

// Line for the card of the Jogar tab; empty when online is off.
static std::wstring OnHomeLine() { return g_config.onlineOn ? NT(N_HOME_ON) : L""; }

// JOGAR: one more try at the router, after a failure.
static bool OnReadyToPlay(HWND hwnd)
{
    UpSync(hwnd, true);
    return true;
}

static bool OnHandleCommand(HWND hwnd, int id, int code)
{
    switch (id)
    {
    case ID_TAB_ONLINE: PlSetTab(hwnd, 6); return true;
    case ID_ON_ENABLE:
        g_config.onlineOn = !g_config.onlineOn;
        SaveIni();
        UpSync(hwnd);
        OnUpdateVisibility(hwnd);
        InvalidateRect(g_hOnEnable, nullptr, TRUE);
        InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    case ID_ON_UPNP:
        g_config.onlineUpnp = !g_config.onlineUpnp;
        SaveIni();
        UpSync(hwnd);
        InvalidateRect(g_hOnUpnp, nullptr, TRUE);
        return true;
    }
    return false;
}
