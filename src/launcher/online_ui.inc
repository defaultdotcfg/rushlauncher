// ============================================================================
// "Online" tab: player-to-player rooms (the bridge's LAN mode, src/d3d12_x/lan.inc). Off, create a room or
// join one by address; on the left, the rooms open on this network (found by a UDP broadcast the host answers).
// onrush.ini [Online] Mode / Address / OpenPort; the game gets -langame and ONRUSH_LAN_JOIN (OnRushLauncher.cpp).
// OpenPort: while the launcher is open in "create a room", the room's port is open on the router (upnp.inc).
// ============================================================================
#define ID_TAB_ONLINE    1160
#define ID_ON_LIST       1161
#define ID_ON_MODE       1162
#define ID_ON_ADDR       1163
#define ID_ON_COPY       1164
#define WM_LAN_ROOMS     (WM_USER + 140)   // lParam = std::vector<LanRoom>*
#define ID_ON_UPNP       1165
#define WM_UPNP_STATE    (WM_USER + 141)
#include "upnp.inc"

static HWND g_hTabOnline = nullptr, g_hOnList = nullptr, g_hOnMode = nullptr, g_hOnAddr = nullptr, g_hOnCopy = nullptr, g_hOnUpnp = nullptr;

enum OnlineStr { N_TAB, N_TITLE, N_HINT, N_MODE, N_OFF, N_CREATE, N_JOIN, N_ADDR, N_MINE, N_COPY, N_NOTE_CREATE, N_NOTE_JOIN, N_ROOMS,
                 N_EMPTY, N_PLAYERS, N_RACING, N_BAD_ADDR, N_NO_NET, N_HOME_CREATE, N_HOME_JOIN, N_UPNP, N_UP_SEARCH, N_UP_OPEN,
                 N_UP_NOROUTER, N_UP_REFUSED, N_UP_CGNAT, N_COPY_NET, N_STR_COUNT };
static const wchar_t *kOnlineStr[N_STR_COUNT][3] = {
    { L"Online", L"Online", L"Online" },
    { L"ONLINE", L"ONLINE", L"ONLINE" },
    { L"Jogue com amigos, de um PC para o outro. No jogo, o anfitrião abre o cartão Online na tela Jogar, espera os amigos e começa: todos vão junto.",
      L"Play with friends, PC to PC. In the game, the host opens the Online card on the Play screen, waits for the friends and starts: everyone goes along.",
      L"Juega con amigos, de un PC a otro. En el juego, el anfitrión abre la tarjeta Online en la pantalla Jugar, espera a los amigos y empieza: todos van con él." },
    { L"Modo", L"Mode", L"Modo" },
    { L"Desligado", L"Off", L"Desactivado" },
    { L"Criar sala", L"Create a room", L"Crear sala" },
    { L"Entrar em uma sala", L"Join a room", L"Entrar en una sala" },
    { L"Endereço da sala", L"Room address", L"Dirección de la sala" },
    { L"Seu endereço (passe para os amigos)", L"Your address (give it to your friends)", L"Tu dirección (dásela a tus amigos)" },
    { L"Copiar endereço", L"Copy address", L"Copiar dirección" },
    { L"Se o Windows perguntar, permita o acesso à rede. Pela internet, o roteador precisa liberar a porta UDP 1337 para este PC; "
      L"outra opção é uma rede virtual, como Radmin VPN ou ZeroTier.",
      L"If Windows asks, allow network access. Over the internet, the router must forward UDP port 1337 to this PC; "
      L"another option is a virtual network, such as Radmin VPN or ZeroTier.",
      L"Si Windows pregunta, permite el acceso a la red. Por internet, el router debe abrir el puerto UDP 1337 hacia este PC; "
      L"otra opción es una red virtual, como Radmin VPN o ZeroTier." },
    { L"Digite o endereço que o anfitrião passou ou escolha uma sala da lista. O jogo entra nela sozinho ao abrir.",
      L"Type the address the host gave you or pick a room from the list. The game joins it by itself when it opens.",
      L"Escribe la dirección que te dio el anfitrión o elige una sala de la lista. El juego entra solo al abrirse." },
    { L"SALAS NA SUA REDE", L"ROOMS ON YOUR NETWORK", L"SALAS EN TU RED" },
    { L"Nenhuma sala encontrada ainda. A lista se atualiza sozinha.", L"No rooms found yet. The list updates by itself.",
      L"Todavía no se encontró ninguna sala. La lista se actualiza sola." },
    { L"%d/12", L"%d/12", L"%d/12" },
    { L"corrida %d/12", L"race %d/12", L"carrera %d/12" },
    { L"O endereço da sala não foi encontrado:\n\n%ls\n\nConfira na aba Online.", L"The room address was not found:\n\n%ls\n\nCheck it in the Online tab.",
      L"No se encontró la dirección de la sala:\n\n%ls\n\nCompruébala en la pestaña Online." },
    { L"Sem conexão de rede", L"No network connection", L"Sin conexión de red" },
    { L"Online: criar sala", L"Online: create a room", L"Online: crear sala" },
    { L"Online: entrar em %ls", L"Online: join %ls", L"Online: entrar en %ls" },
    { L"Abrir a porta no roteador", L"Open the port on the router", L"Abrir el puerto en el router" },
    { L"Procurando o roteador...", L"Looking for the router...", L"Buscando el router..." },
    { L"Porta aberta. Pela internet, o endereço é %ls", L"Port open. Over the internet, the address is %ls",
      L"Puerto abierto. Por internet, la dirección es %ls" },
    { L"O roteador não respondeu. Ligue o UPnP nas configurações dele ou libere a porta UDP 1337 por lá.",
      L"The router did not answer. Turn UPnP on in its settings, or forward UDP port 1337 there.",
      L"El router no respondió. Activa UPnP en su configuración o abre allí el puerto UDP 1337." },
    { L"O roteador recusou abrir a porta (erro %ls). Talvez outro PC já a esteja usando.",
      L"The router refused to open the port (error %ls). Another PC may be using it.",
      L"El router se negó a abrir el puerto (error %ls). Puede que otro PC lo esté usando." },
    { L"A porta abriu, mas seu provedor não dá um endereço próprio (CGNAT). Use uma rede virtual, como Radmin VPN ou ZeroTier.",
      L"The port opened, but your provider gives you no address of your own (CGNAT). Use a virtual network, such as Radmin VPN or ZeroTier.",
      L"El puerto se abrió, pero tu proveedor no te da una dirección propia (CGNAT). Usa una red virtual, como Radmin VPN o ZeroTier." },
    { L"Copiar endereço da internet", L"Copy internet address", L"Copiar dirección de internet" },
};
static const wchar_t *NT(OnlineStr s) { return kOnlineStr[s][g_uiLang]; }

struct LanAddr { DWORD ip, broadcast; std::wstring name; };   // network byte order
struct LanRoom { DWORD ip; WORD port; std::wstring name; int players; bool racing; int ping; std::wstring members; };
static std::vector<LanRoom> g_onRooms;
static std::vector<LanAddr> g_onAddrs;
static volatile LONG g_onScan = 0, g_onScanRunning = 0;

static std::wstring OnIpText(DWORD ip)
{
    wchar_t t[32];
    swprintf_s(t, L"%u.%u.%u.%u", ip & 255, (ip >> 8) & 255, (ip >> 16) & 255, ip >> 24);
    return t;
}

static bool OnStartSockets()
{
    static bool s_ok = [] { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d) == 0; }();
    return s_ok;
}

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

// "1.2.3.4", "1.2.3.4:1338" or "name[:port]" -> "ip:port"; empty when it is not found.
static std::wstring OnResolve(const wchar_t *text)
{
    std::wstring host = text;
    while (!host.empty() && iswspace(host.back())) host.pop_back();
    while (!host.empty() && iswspace(host.front())) host.erase(0, 1);
    int port = 1337;
    size_t colon = host.find(L':');
    if (colon != std::wstring::npos) { port = _wtoi(host.c_str() + colon + 1); host.resize(colon); }
    if (host.empty() || port < 1 || port > 65535 || !OnStartSockets()) return L"";
    ADDRINFOW hints = {}, *res = nullptr;
    hints.ai_family = AF_INET;
    if (GetAddrInfoW(host.c_str(), nullptr, &hints, &res) != 0 || !res) return L"";
    DWORD ip = ((sockaddr_in *)res->ai_addr)->sin_addr.s_addr;
    FreeAddrInfoW(res);
    return OnIpText(ip) + L":" + std::to_wstring(port);
}

// ---- rooms on the network ------------------------------------------------------------------------------------
#pragma pack(push, 1)
struct LanWho { char name[64]; DWORD ip; WORD port; };
struct LanPacket { DWORD magic; BYTE type, count; char name[64]; LanWho who[12]; };   // src/d3d12_x/lan.inc
#pragma pack(pop)

static DWORD WINAPI OnScanThread(LPVOID param)
{
    HWND hwnd = (HWND)param;
    SOCKET s = OnStartSockets() ? socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP) : INVALID_SOCKET;
    if (s != INVALID_SOCKET)
    {
        BOOL on = TRUE;
        setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char *)&on, sizeof(on));
        BOOL reset = FALSE; DWORD ret = 0;   // SIO_UDP_CONNRESET off: an unreachable port must not break the next recv
        WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12), &reset, sizeof(reset), nullptr, 0, &ret, nullptr, nullptr);
        while (g_onScan)
        {
            LanPacket hello = {};
            hello.magic = 0x4E414C52; hello.type = 1;   // HELLO without a name: "who hosts a room here?"
            std::vector<DWORD> targets = { htonl(INADDR_LOOPBACK), INADDR_BROADCAST };
            for (auto &a : OnLocalAddresses()) targets.push_back(a.broadcast);
            for (DWORD ip : targets)
                for (WORD port = 1337; port < 1340; ++port)
                {
                    sockaddr_in to = {};
                    to.sin_family = AF_INET; to.sin_port = htons(port); to.sin_addr.s_addr = ip;
                    sendto(s, (const char *)&hello, (int)offsetof(LanPacket, who), 0, (sockaddr *)&to, sizeof(to));
                }
            auto *rooms = new std::vector<LanRoom>();
            LARGE_INTEGER q0, qf; QueryPerformanceCounter(&q0); QueryPerformanceFrequency(&qf);
            for (DWORD t0 = GetTickCount(); g_onScan && GetTickCount() - t0 < 1500;)
            {
                fd_set rd; FD_ZERO(&rd); FD_SET(s, &rd);
                timeval tv = { 0, 200000 };
                if (select(0, &rd, nullptr, nullptr, &tv) <= 0) continue;
                LanPacket p = {};
                sockaddr_in from = {}; int fromLen = sizeof(from);
                int n = recvfrom(s, (char *)&p, sizeof(p), 0, (sockaddr *)&from, &fromLen);
                if (n < (int)offsetof(LanPacket, who) || p.magic != 0x4E414C52 || (p.type != 2 && p.type != 4) || p.count > 12) continue;
                p.name[63] = 0;
                wchar_t name[64] = {};
                MultiByteToWideChar(CP_UTF8, 0, p.name, -1, name, 63);
                LARGE_INTEGER q1; QueryPerformanceCounter(&q1);
                LanRoom r = { from.sin_addr.s_addr, ntohs(from.sin_port), name, p.count + 1, p.type == 4,
                              (int)((q1.QuadPart - q0.QuadPart) * 1000 / qf.QuadPart), L"" };
                for (int w = 0; w < p.count; ++w)
                {
                    p.who[w].name[63] = 0;
                    wchar_t gn[64] = {};
                    MultiByteToWideChar(CP_UTF8, 0, p.who[w].name, -1, gn, 63);
                    r.members += (w ? L", " : L"") + std::wstring(gn);
                }
                bool known = false;
                for (auto &k : *rooms)
                    if (k.name == r.name && k.port == r.port)
                    {   // the same room through another adapter: the loopback address only when there is no other
                        known = true;
                        if ((k.ip & 255) == 127) k = r;
                    }
                if (!known && rooms->size() < 64) rooms->push_back(r);
            }
            std::sort(rooms->begin(), rooms->end(), [](const LanRoom &a, const LanRoom &b) { return a.name < b.name; });
            if (!g_onScan || !PostMessageW(hwnd, WM_LAN_ROOMS, 0, (LPARAM)rooms)) delete rooms;
            for (int i = 0; i < 10 && g_onScan; ++i) Sleep(100);
        }
        closesocket(s);
    }
    InterlockedExchange(&g_onScanRunning, 0);
    return 0;
}

static void OnScan(HWND hwnd, bool on)
{
    InterlockedExchange(&g_onScan, on ? 1 : 0);
    if (on && InterlockedCompareExchange(&g_onScanRunning, 1, 0) == 0)
        if (HANDLE t = CreateThread(nullptr, 0, OnScanThread, hwnd, 0, nullptr)) CloseHandle(t);
}

static std::wstring OnRoomAddress(const LanRoom &r) { return OnIpText(r.ip) + (r.port == 1337 ? std::wstring() : L":" + std::to_wstring(r.port)); }

static void OnFillList()
{
    int sel = ListView_GetNextItem(g_hOnList, -1, LVNI_SELECTED);
    SendMessageW(g_hOnList, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(g_hOnList);
    for (int i = 0; i < (int)g_onRooms.size(); ++i)
    {
        const LanRoom &r = g_onRooms[i];
        wchar_t players[64]; swprintf_s(players, NT(r.racing ? N_RACING : N_PLAYERS), r.players);
        wchar_t ping[24]; swprintf_s(ping, L"%d ms", r.ping);
        std::wstring who = r.name + (r.members.empty() ? L"" : L"  \u2022  " + r.members);   // host, then the guests
        LVITEMW it = {};
        it.mask = LVIF_TEXT; it.iItem = i; it.pszText = (LPWSTR)who.c_str();
        SendMessageW(g_hOnList, LVM_INSERTITEMW, 0, (LPARAM)&it);
        it.iSubItem = 1; it.pszText = players; SendMessageW(g_hOnList, LVM_SETITEMTEXTW, i, (LPARAM)&it);
        it.iSubItem = 2; it.pszText = ping; SendMessageW(g_hOnList, LVM_SETITEMTEXTW, i, (LPARAM)&it);
    }
    if (sel >= 0 && sel < (int)g_onRooms.size()) ListView_SetItemState(g_hOnList, sel, LVIS_SELECTED, LVIS_SELECTED);
    SendMessageW(g_hOnList, WM_SETREDRAW, TRUE, 0);
    ShowWindow(g_hOnList, g_tab == 6 && !g_onRooms.empty() ? SW_SHOW : SW_HIDE);
}

static void OnRoomsFound(HWND hwnd, std::vector<LanRoom> *rooms)
{
    bool same = rooms->size() == g_onRooms.size();
    for (size_t i = 0; same && i < rooms->size(); ++i)
        same = (*rooms)[i].name == g_onRooms[i].name && (*rooms)[i].ip == g_onRooms[i].ip && (*rooms)[i].port == g_onRooms[i].port &&
               (*rooms)[i].players == g_onRooms[i].players && (*rooms)[i].racing == g_onRooms[i].racing &&
               (*rooms)[i].members == g_onRooms[i].members && (*rooms)[i].ping / 5 == g_onRooms[i].ping / 5;
    if (!same) { g_onRooms = *rooms; OnFillList(); InvalidateRect(hwnd, nullptr, FALSE); }
    delete rooms;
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
        if (!UpnpFind(mine.empty() ? INADDR_ANY : mine[0].ip, router)) { UpShow(hwnd, UP_NOROUTER, ""); continue; }
        const int code = UpnpOpenPort(router, 1337);
        if (code != 0) { UpShow(hwnd, code < 0 ? UP_NOROUTER : UP_REFUSED, std::to_string(code)); continue; }
        g_upRouter = router;
        g_upMapped = true;
        const std::string ip = UpnpExternalIp(router);
        UpShow(hwnd, ip.empty() || UpnpPrivateAddress(ip) ? UP_CGNAT : UP_OPEN, ip);
    }
}

// Follows the mode and the switch. `again`: try once more after a failure (JOGAR).
static void UpSync(HWND hwnd, bool again = false)
{
    const bool want = g_config.onlineMode == 1 && g_config.onlineUpnp;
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
static void OnApplyThemeColors()
{
    if (!g_hOnList) return;
    SetWindowTheme(g_hOnList, g_pal.dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    SetWindowTheme(g_hOnMode, g_pal.dark ? L"DarkMode_CFD" : L"CFD", nullptr);
    ListView_SetBkColor(g_hOnList, g_pal.heroDim);
    ListView_SetTextBkColor(g_hOnList, g_pal.heroDim);
    ListView_SetTextColor(g_hOnList, COLOR_TEXT_PRIMARY);
}

static void OnCreateControls(HWND hwnd)
{
    const int X = UI_PANEL_X, W = UI_PANEL_W, listW = UI_HERO_W - 248;
    DWORD od = WS_CHILD | WS_TABSTOP | BS_OWNERDRAW;
    g_hTabOnline = CreateWindowW(L"BUTTON", L"", od | WS_VISIBLE, 16, PLAYLIST_HIDDEN ? 372 : 420, 184, 42, hwnd, (HMENU)ID_TAB_ONLINE, nullptr, nullptr);
    g_hOnList = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOCOLUMNHEADER,
                                232, 64, listW, UI_H - 84, hwnd, (HMENU)ID_ON_LIST, nullptr, nullptr);
    ListView_SetExtendedListViewStyle(g_hOnList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    LVCOLUMNW c = {};
    c.mask = LVCF_WIDTH | LVCF_SUBITEM;
    const int widths[] = { listW - 90 - 56 - 4, 90, 56 };
    for (int i = 0; i < 3; ++i) { c.cx = widths[i]; c.iSubItem = i; SendMessageW(g_hOnList, LVM_INSERTCOLUMNW, i, (LPARAM)&c); }
    g_hOnMode = CreateWindowW(WC_COMBOBOXW, L"", WS_CHILD | WS_TABSTOP | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS,
                              X, 168, W, 200, hwnd, (HMENU)ID_ON_MODE, nullptr, nullptr);
    g_hOnAddr = CreateWindowW(L"EDIT", g_config.onlineAddr, WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, X + 10, 243, W - 20, 20, hwnd, (HMENU)ID_ON_ADDR, nullptr, nullptr);
    SendMessageW(g_hOnAddr, EM_LIMITTEXT, 90, 0);
    g_hOnCopy = CreateWindowW(L"BUTTON", L"", od, X, 316, W, 32, hwnd, (HMENU)ID_ON_COPY, nullptr, nullptr);
    g_hOnUpnp = CreateWindowW(L"BUTTON", L"", od, X, 360, W, 24, hwnd, (HMENU)ID_ON_UPNP, nullptr, nullptr);
    OnApplyThemeColors();
    UpSync(hwnd);
}

static void OnApplyLanguage()
{
    SetWindowTextW(g_hTabOnline, NT(N_TAB));
    SetWindowTextW(g_hOnCopy, NT(g_upState == UP_OPEN ? N_COPY_NET : N_COPY));
    SetWindowTextW(g_hOnUpnp, NT(N_UPNP));
    SendMessageW(g_hOnMode, CB_RESETCONTENT, 0, 0);
    const OnlineStr modes[] = { N_OFF, N_CREATE, N_JOIN };
    for (auto m : modes) SendMessageW(g_hOnMode, CB_ADDSTRING, 0, (LPARAM)NT(m));
    SendMessageW(g_hOnMode, CB_SETCURSEL, g_config.onlineMode, 0);
    SendMessageW(g_hOnMode, CB_SETITEMHEIGHT, (WPARAM)-1, 24);
    OnFillList();
}

static void OnUpdateVisibility(HWND hwnd)
{
    if (!g_hOnList) return;
    bool on = g_tab == 6;
    if (on) g_onAddrs = OnLocalAddresses();
    ShowWindow(g_hOnMode, on ? SW_SHOW : SW_HIDE);
    ShowWindow(g_hOnAddr, on && g_config.onlineMode == 2 ? SW_SHOW : SW_HIDE);
    ShowWindow(g_hOnCopy, on && g_config.onlineMode == 1 && !g_onAddrs.empty() ? SW_SHOW : SW_HIDE);
    ShowWindow(g_hOnList, on && !g_onRooms.empty() ? SW_SHOW : SW_HIDE);
    ShowWindow(g_hOnUpnp, on && g_config.onlineMode == 1 ? SW_SHOW : SW_HIDE);
    OnScan(hwnd, on);
    InvalidateRect(g_hTabOnline, nullptr, TRUE);
}

static void OnSetMode(HWND hwnd, int mode)
{
    g_config.onlineMode = mode;
    SendMessageW(g_hOnMode, CB_SETCURSEL, mode, 0);
    SaveIni();
    UpSync(hwnd);
    OnUpdateVisibility(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

static void OnUpnpState(HWND hwnd)
{
    SetWindowTextW(g_hOnCopy, NT(g_upState == UP_OPEN ? N_COPY_NET : N_COPY));
    InvalidateRect(g_hOnCopy, nullptr, TRUE);
    InvalidateRect(hwnd, nullptr, FALSE);
}

static void OnPickRoom(HWND hwnd, int row)
{
    if (row < 0 || row >= (int)g_onRooms.size()) return;
    SetWindowTextW(g_hOnAddr, OnRoomAddress(g_onRooms[row]).c_str());   // EN_CHANGE keeps it in g_config
    OnSetMode(hwnd, 2);
}

static void OnDrawHero(Gdiplus::Graphics &g)
{
    Gdiplus::SolidBrush dim(GPC(g_pal.heroDim));
    g.FillRectangle(&dim, 216, 0, UI_HERO_W - 216, UI_H);
    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fTitle(&ff, 22, Gdiplus::FontStyleBold, Gdiplus::UnitPixel), fSmall(&ff, 13, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush text(GPC(COLOR_TEXT_PRIMARY)), muted(GPC(COLOR_TEXT_MUTED));
    g.DrawString(NT(N_ROOMS), -1, &fTitle, Gdiplus::PointF(232, 18), &text);
    if (g_onRooms.empty())
    {
        Gdiplus::StringFormat center; center.SetAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(NT(N_EMPTY), -1, &fSmall, Gdiplus::RectF(250, 280, UI_HERO_W - 284.f, 80), &center, &muted);
    }
}

static void OnDrawPanel(HDC hdc)
{
    const int X = UI_PANEL_X, W = UI_PANEL_W;
    SelectObject(hdc, g_hFontPlay); SetTextColor(hdc, COLOR_TEXT_PRIMARY);
    TextOutW(hdc, X, 20, NT(N_TITLE), (int)wcslen(NT(N_TITLE)));
    SelectObject(hdc, g_hFontUI); SetTextColor(hdc, COLOR_TEXT_MUTED);
    RECT hint = { X, 54, X + W, 140 };
    DrawTextW(hdc, NT(N_HINT), -1, &hint, DT_LEFT | DT_WORDBREAK);
    SetTextColor(hdc, COLOR_TEXT_PRIMARY);
    TextOutW(hdc, X, 146, NT(N_MODE), (int)wcslen(NT(N_MODE)));
    if (g_config.onlineMode == 0) return;
    const OnlineStr label = g_config.onlineMode == 1 ? N_MINE : N_ADDR;
    TextOutW(hdc, X, 214, NT(label), (int)wcslen(NT(label)));
    RECT note = { X, g_config.onlineMode == 1 ? 394 : 284, X + W, UI_H - 120 };
    if (g_config.onlineMode == 2)
    {
        RECT box = { X, 236, X + W, 268 };
        FillRound(hdc, box, 8, COLOR_BG_INPUT, COLOR_BORDER);
    }
    else
    {
        if (g_onAddrs.empty()) TextOutW(hdc, X, 240, NT(N_NO_NET), (int)wcslen(NT(N_NO_NET)));
        for (size_t i = 0; i < g_onAddrs.size() && i < 3; ++i)
        {
            std::wstring line = OnIpText(g_onAddrs[i].ip) + L"  ·  " + g_onAddrs[i].name;
            RECT r = { X, 238 + (int)i * 24, X + W, 260 + (int)i * 24 };
            DrawTextW(hdc, line.c_str(), -1, &r, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
    }
    if (g_config.onlineMode == 1)
    {
        AcquireSRWLockShared(&g_upLock);
        const UpState state = g_upState;
        const std::wstring detail = g_upText;
        ReleaseSRWLockShared(&g_upLock);
        if (state != UP_OFF)
        {
            const OnlineStr s = state == UP_SEARCH ? N_UP_SEARCH : state == UP_OPEN ? N_UP_OPEN : state == UP_NOROUTER ? N_UP_NOROUTER :
                                state == UP_REFUSED ? N_UP_REFUSED : N_UP_CGNAT;
            wchar_t line[320];
            swprintf_s(line, NT(s), detail.c_str());
            SetTextColor(hdc, state == UP_NOROUTER || state == UP_REFUSED || state == UP_CGNAT ? COLOR_ACCENT_ORANGE : COLOR_TEXT_PRIMARY);
            RECT r = note;
            DrawTextW(hdc, line, -1, &r, DT_LEFT | DT_WORDBREAK | DT_CALCRECT);
            r.right = note.right;
            DrawTextW(hdc, line, -1, &r, DT_LEFT | DT_WORDBREAK);
            note.top = r.bottom + 10;
        }
    }
    SetTextColor(hdc, COLOR_TEXT_MUTED);
    DrawTextW(hdc, NT(g_config.onlineMode == 1 ? N_NOTE_CREATE : N_NOTE_JOIN), -1, &note, DT_LEFT | DT_WORDBREAK);
}

// Line for the card of the Jogar tab; empty when the mode is off.
static std::wstring OnHomeLine()
{
    wchar_t t[160] = {};
    if (g_config.onlineMode == 1) wcscpy_s(t, NT(N_HOME_CREATE));
    else if (g_config.onlineMode == 2) swprintf_s(t, NT(N_HOME_JOIN), g_config.onlineAddr);
    return t;
}

// JOGAR with "join" chosen: the address has to exist.
static bool OnReadyToPlay(HWND hwnd)
{
    UpSync(hwnd, true);
    if (g_config.onlineMode != 2 || !OnResolve(g_config.onlineAddr).empty()) return true;
    wchar_t t[320];
    swprintf_s(t, NT(N_BAD_ADDR), g_config.onlineAddr);
    MessageBoxW(hwnd, t, L"RushLauncher", MB_ICONWARNING);
    return false;
}

static bool OnHandleCommand(HWND hwnd, int id, int code)
{
    switch (id)
    {
    case ID_TAB_ONLINE: PlSetTab(hwnd, 6); return true;
    case ID_ON_MODE:
        if (code == CBN_SELCHANGE) OnSetMode(hwnd, max(0, (int)SendMessageW(g_hOnMode, CB_GETCURSEL, 0, 0)));
        return true;
    case ID_ON_UPNP:
        g_config.onlineUpnp = !g_config.onlineUpnp;
        SaveIni();
        UpSync(hwnd);
        InvalidateRect(g_hOnUpnp, nullptr, TRUE);
        return true;
    case ID_ON_ADDR:
        if (code == EN_CHANGE && g_hOnAddr) GetWindowTextW(g_hOnAddr, g_config.onlineAddr, _countof(g_config.onlineAddr));
        else if (code == EN_KILLFOCUS) SaveIni();
        return true;
    case ID_ON_COPY:
        if (!g_onAddrs.empty() && OpenClipboard(hwnd))
        {
            AcquireSRWLockShared(&g_upLock);
            const std::wstring t = g_upState == UP_OPEN ? g_upText : OnIpText(g_onAddrs[0].ip);
            ReleaseSRWLockShared(&g_upLock);
            EmptyClipboard();
            if (HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, (t.size() + 1) * sizeof(wchar_t)))
            {
                memcpy(GlobalLock(m), t.c_str(), (t.size() + 1) * sizeof(wchar_t));
                GlobalUnlock(m);
                if (!SetClipboardData(CF_UNICODETEXT, m)) GlobalFree(m);
            }
            CloseClipboard();
        }
        return true;
    }
    return false;
}

static bool OnHandleNotify(HWND hwnd, NMHDR *nh)
{
    if (!g_hOnList || nh->hwndFrom != g_hOnList) return false;
    if (nh->code == NM_CLICK || nh->code == NM_DBLCLK) OnPickRoom(hwnd, ((NMITEMACTIVATE *)nh)->iItem);
    else if (nh->code == LVN_KEYDOWN && ((NMLVKEYDOWN *)nh)->wVKey == VK_RETURN) OnPickRoom(hwnd, ListView_GetNextItem(g_hOnList, -1, LVNI_SELECTED));
    return true;
}
