// ============================================================================
// Opens the room's UDP port on the home router (UPnP Internet Gateway Device), for friends coming over the internet.
// Plain Winsock + WinHTTP: SSDP finds the router, its description gives the WAN connection service, and three SOAP
// calls do the work (AddPortMapping, GetExternalIPAddress, DeletePortMapping). No UI here (online_ui.inc).
// ONRUSH_UPNP_LOCATION=<description url> skips the search (tests against a stand-in router).
// ============================================================================
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "ws2_32.lib")

struct UpnpRouter
{
    std::string host, control, service, localIp;   // router address, control path, service type, this PC as it sees it
    int port = 0;
};

// "http://10.0.0.1:5000/desc.xml" -> host, port, path
static bool UpnpSplitUrl(const std::string &url, std::string &host, int &port, std::string &path)
{
    if (_strnicmp(url.c_str(), "http://", 7) != 0) return false;
    const size_t slash = url.find('/', 7);
    std::string at = url.substr(7, slash == std::string::npos ? std::string::npos : slash - 7);
    path = slash == std::string::npos ? "/" : url.substr(slash);
    const size_t colon = at.find(':');
    port = colon == std::string::npos ? 80 : atoi(at.c_str() + colon + 1);
    host = at.substr(0, colon);
    return !host.empty() && port > 0 && port < 65536;
}

// GET (soapAction empty) or POST. Returns the HTTP status, 0 when the router did not answer.
static int UpnpHttp(const std::string &host, int port, const std::string &path, const std::string &soapAction,
                    const std::string &body, std::string &answer)
{
    int status = 0;
    answer.clear();
    const std::wstring whost(host.begin(), host.end()), wpath(path.begin(), path.end());
    HINTERNET s = WinHttpOpen(L"RushLauncher", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
    if (!s) return 0;
    WinHttpSetTimeouts(s, 3000, 3000, 3000, 3000);
    HINTERNET c = WinHttpConnect(s, whost.c_str(), (INTERNET_PORT)port, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, soapAction.empty() ? L"GET" : L"POST", wpath.c_str(), nullptr, nullptr, nullptr, 0) : nullptr;
    if (r)
    {
        std::wstring headers;
        if (!soapAction.empty())
            headers = L"Content-Type: text/xml; charset=\"utf-8\"\r\nSOAPAction: \"" + std::wstring(soapAction.begin(), soapAction.end()) + L"\"\r\n";
        if (WinHttpSendRequest(r, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(), headers.empty() ? 0 : (DWORD)-1,
                               (LPVOID)body.data(), (DWORD)body.size(), (DWORD)body.size(), 0) &&
            WinHttpReceiveResponse(r, nullptr))
        {
            DWORD code = 0, size = sizeof(code);
            WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &size, nullptr);
            status = (int)code;
            char buf[2048];
            DWORD got = 0;
            while (answer.size() < 256 * 1024 && WinHttpReadData(r, buf, sizeof(buf), &got) && got) answer.append(buf, got);
        }
        WinHttpCloseHandle(r);
    }
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return status;
}

static std::string UpnpTag(const std::string &xml, const char *tag, size_t from = 0)
{
    const std::string open = std::string("<") + tag + ">";
    const size_t a = xml.find(open, from);
    if (a == std::string::npos) return "";
    const size_t b = xml.find("</", a + open.size());
    return b == std::string::npos ? "" : xml.substr(a + open.size(), b - a - open.size());
}

// Reads the description at `location` and fills in the WAN connection service.
static bool UpnpDescribe(const std::string &location, UpnpRouter &router)
{
    std::string path, xml;
    if (!UpnpSplitUrl(location, router.host, router.port, path)) return false;
    if (UpnpHttp(router.host, router.port, path, "", "", xml) != 200) return false;
    for (const char *type : {"urn:schemas-upnp-org:service:WANIPConnection:", "urn:schemas-upnp-org:service:WANPPPConnection:"})
    {
        const size_t at = xml.find(type);
        if (at == std::string::npos) continue;
        router.service = xml.substr(at, xml.find('<', at) - at);
        std::string control = UpnpTag(xml, "controlURL", at);
        if (control.empty()) continue;
        std::string host, p;
        int port = 0;
        if (UpnpSplitUrl(control, host, port, p))
        {
            if (host != router.host) continue;   // never somewhere else than the router that answered
            router.port = port;
            control = p;
        }
        else if (control[0] != '/') control = "/" + control;
        router.control = control;
        return true;
    }
    return false;
}

// The address of this PC on the way to `to` (no packet is sent).
static std::string UpnpLocalIp(const std::string &to)
{
    std::string out;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return out;
    sockaddr_in a = {}, mine = {};
    a.sin_family = AF_INET;
    a.sin_port = htons(1900);
    int len = sizeof(mine);
    char text[32] = {};
    if (inet_pton(AF_INET, to.c_str(), &a.sin_addr) == 1 && connect(s, (sockaddr *)&a, sizeof(a)) == 0 &&
        getsockname(s, (sockaddr *)&mine, &len) == 0 && inet_ntop(AF_INET, &mine.sin_addr, text, sizeof(text)))
        out = text;
    closesocket(s);
    return out;
}

// Searches the network (from the adapter with `fromIp`, network byte order) for a router.
static bool UpnpFind(DWORD fromIp, UpnpRouter &router)
{
    WSADATA d;
    if (WSAStartup(MAKEWORD(2, 2), &d) != 0) return false;
    std::vector<std::string> locations;
    wchar_t forced[256] = {};
    if (GetEnvironmentVariableW(L"ONRUSH_UPNP_LOCATION", forced, 256))
    {
        char url[256] = {};
        WideCharToMultiByte(CP_UTF8, 0, forced, -1, url, 255, nullptr, nullptr);
        locations.push_back(url);
    }
    else
    {
        SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s != INVALID_SOCKET)
        {
            sockaddr_in from = {};
            from.sin_family = AF_INET;
            from.sin_addr.s_addr = fromIp;
            bind(s, (sockaddr *)&from, sizeof(from));
            sockaddr_in to = {};
            to.sin_family = AF_INET;
            to.sin_port = htons(1900);
            inet_pton(AF_INET, "239.255.255.250", &to.sin_addr);
            for (const char *target : {"urn:schemas-upnp-org:device:InternetGatewayDevice:1", "urn:schemas-upnp-org:device:InternetGatewayDevice:2",
                                       "urn:schemas-upnp-org:service:WANIPConnection:1"})
            {
                const std::string m = std::string("M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: ") +
                                      target + "\r\n\r\n";
                sendto(s, m.c_str(), (int)m.size(), 0, (sockaddr *)&to, sizeof(to));
            }
            for (DWORD t0 = GetTickCount(); GetTickCount() - t0 < 2500 && locations.size() < 8;)
            {
                fd_set rd;
                FD_ZERO(&rd);
                FD_SET(s, &rd);
                timeval tv = {0, 200000};
                if (select(0, &rd, nullptr, nullptr, &tv) <= 0) continue;
                char buf[2048] = {}, sender[32] = {};
                sockaddr_in who = {};
                int len = sizeof(who);
                const int n = recvfrom(s, buf, sizeof(buf) - 1, 0, (sockaddr *)&who, &len);
                if (n <= 0) continue;
                inet_ntop(AF_INET, &who.sin_addr, sender, sizeof(sender));
                std::string answer(buf, n), low = answer;
                for (char &c : low) c = (char)tolower((unsigned char)c);
                size_t a = low.find("\nlocation:");
                if (a == std::string::npos) continue;
                a += 10;
                while (a < answer.size() && answer[a] == ' ') ++a;
                const std::string url = answer.substr(a, answer.find_first_of("\r\n", a) - a);
                std::string host, path;
                int port = 0;
                if (UpnpSplitUrl(url, host, port, path) && host == sender &&   // only a device that points at itself
                    std::find(locations.begin(), locations.end(), url) == locations.end())
                    locations.push_back(url);
            }
            closesocket(s);
        }
    }
    for (const std::string &url : locations)
        if (UpnpDescribe(url, router))
        {
            router.localIp = UpnpLocalIp(router.host);
            if (!router.localIp.empty()) return true;
        }
    return false;
}

// One SOAP action. Returns 0 on success, the router's UPnP error code, or -1 without an answer.
static int UpnpCall(const UpnpRouter &r, const char *action, const std::string &args, std::string &answer)
{
    const std::string body = "<?xml version=\"1.0\"?>\r\n<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
                             "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:" +
                             std::string(action) + " xmlns:u=\"" + r.service + "\">" + args + "</u:" + action + "></s:Body></s:Envelope>\r\n";
    const int status = UpnpHttp(r.host, r.port, r.control, r.service + "#" + action, body, answer);
    if (status == 200) return 0;
    const int code = atoi(UpnpTag(answer, "errorCode").c_str());
    return code ? code : status ? status : -1;
}

static std::string UpnpArg(const char *name, const std::string &value) { return std::string("<") + name + ">" + value + "</" + name + ">"; }

static int UpnpOpenPort(const UpnpRouter &r, int port)
{
    std::string answer;
    int code = 0;
    // twelve hours, so a forgotten mapping goes away by itself; some routers only do permanent ones (error 725, or
    // a plain 501 "action failed")
    for (const char *lease : {"43200", "0"})
    {
        const std::string args = UpnpArg("NewRemoteHost", "") + UpnpArg("NewExternalPort", std::to_string(port)) + UpnpArg("NewProtocol", "UDP") +
                                 UpnpArg("NewInternalPort", std::to_string(port)) + UpnpArg("NewInternalClient", r.localIp) +
                                 UpnpArg("NewEnabled", "1") + UpnpArg("NewPortMappingDescription", "RushLauncher") +
                                 UpnpArg("NewLeaseDuration", lease);
        code = UpnpCall(r, "AddPortMapping", args, answer);
        // 718 "conflict": some routers refuse to write over a rule that already exists, even this PC's own.
        // If the rule on the port points here, remove it and add it again (another PC's rule is left alone).
        std::string entry;
        const std::string which = UpnpArg("NewRemoteHost", "") + UpnpArg("NewExternalPort", std::to_string(port)) + UpnpArg("NewProtocol", "UDP");
        if (code == 718 && UpnpCall(r, "GetSpecificPortMappingEntry", which, entry) == 0 && UpnpTag(entry, "NewInternalClient") == r.localIp)
        {
            UpnpCall(r, "DeletePortMapping", which, entry);
            code = UpnpCall(r, "AddPortMapping", args, answer);
            if (code == 718 && UpnpCall(r, "GetSpecificPortMappingEntry", which, entry) == 0 && UpnpTag(entry, "NewInternalClient") == r.localIp)
                code = 0;   // it would not let go of the rule, and the rule is the one wanted
        }
        if (code != 725 && code != 501) break;
    }
    return code;
}

static void UpnpClosePort(const UpnpRouter &r, int port)
{
    std::string answer;
    UpnpCall(r, "DeletePortMapping", UpnpArg("NewRemoteHost", "") + UpnpArg("NewExternalPort", std::to_string(port)) + UpnpArg("NewProtocol", "UDP"), answer);
}

static std::string UpnpExternalIp(const UpnpRouter &r)
{
    std::string answer;
    if (UpnpCall(r, "GetExternalIPAddress", "", answer) != 0) return "";
    const std::string ip = UpnpTag(answer, "NewExternalIPAddress");
    in_addr a;
    return inet_pton(AF_INET, ip.c_str(), &a) == 1 && a.s_addr ? ip : "";
}

// A router whose "external" address is itself private: the provider shares one address among customers (CGNAT)
// or there is a second router in front, and an open port here is not enough.
static bool UpnpPrivateAddress(const std::string &ip)
{
    unsigned a = 0, b = 0;
    if (sscanf_s(ip.c_str(), "%u.%u", &a, &b) != 2) return false;
    return a == 10 || a == 127 || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168) || (a == 100 && b >= 64 && b < 128) || (a == 169 && b == 254);
}
