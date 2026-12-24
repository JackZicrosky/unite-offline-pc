// unite_lan.h: playing together. The host's game server stays private (it only answers its own PC); this tunnel is the one door into it.
//   host: one TCP + UDP port. A friend proves the password, then only the game's own ports are reachable: never the save database, never the admin pages.
//   join: the same ports appear on this PC at 127.0.0.2, and the game talks to them as if the server were here.
// Nothing is open unless the player turned hosting on. The password is never sent (HMAC-SHA256 over fresh random numbers), but the match traffic itself is
// not encrypted: fine in a home network; across the internet use a private network (Tailscale and the like) or forward the port yourself.
#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#include <bcrypt.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#pragma comment(lib, "ws2_32")
#pragma comment(lib, "bcrypt")
#pragma comment(lib, "iphlpapi")
namespace lan {
constexpr uint16_t PORT = 33170, VERSION = 2;                       // VERSION: everyone in a match simulates it, so AI and engine must agree: raise it when a bot decision changes
#ifndef LAN_SHIFT
#define LAN_SHIFT 0                                                  // (the self-test uses other ports)
#endif
constexpr uint16_t WEB = 10081 + LAN_SHIFT, TCP_PORTS[] = {10001 + LAN_SHIFT, 10002 + LAN_SHIFT, WEB, 8085 + LAN_SHIFT}, UDP_PORTS[] = {10003 + LAN_SHIFT, 8700 + LAN_SHIFT};
constexpr int MAX_GUESTS = 9;
enum Result : uint8_t { OK = 0, BAD_PASSWORD = 1, OTHER_VERSION = 2, FULL = 3, REFUSED = 4, NO_HOST = 250 };
inline const char* text(int r) { switch (r) { case OK: return "connected"; case BAD_PASSWORD: return "the password is wrong"; case OTHER_VERSION: return "the host uses another version of this build"; case FULL: return "the game is full";
    case REFUSED: return "the host refused the connection"; default: return "no host answered at this address"; } }
using Key = std::vector<uint8_t>;
inline void random(void* p, size_t n) { BCryptGenRandom(nullptr, (PUCHAR)p, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG); }
inline void hmac(const std::string& pw, const void* d, size_t n, uint8_t out[32]) {
    BCRYPT_ALG_HANDLE a; BCRYPT_HASH_HANDLE h; memset(out, 0, 32); if (BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG)) return;
    if (!BCryptCreateHash(a, &h, nullptr, 0, (PUCHAR)pw.data(), (ULONG)pw.size(), 0)) { BCryptHashData(h, (PUCHAR)d, (ULONG)n, 0); BCryptFinishHash(h, out, 32, 0); BCryptDestroyHash(h); } BCryptCloseAlgorithmProvider(a, 0);
}
inline bool same(const uint8_t* a, const uint8_t* b, size_t n) { uint8_t d = 0; for (size_t i = 0; i < n; i++) d |= a[i] ^ b[i]; return !d; }
inline void start() { static bool b = [] { WSADATA w; WSAStartup(0x202, &w); return true; }(); (void)b; }
inline sockaddr_in addr(uint32_t ip_be, uint16_t port) { sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = ip_be; return a; }
inline void no_reset(SOCKET s) { BOOL f = FALSE; DWORD n; WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12), &f, sizeof f, nullptr, 0, &n, nullptr, nullptr); }   // (a closed peer must not stop the socket)
inline bool send_all(SOCKET s, const void* p, size_t n) { auto q = (const char*)p; while (n) { int r = ::send(s, q, (int)n, 0); if (r <= 0) return false; q += r; n -= r; } return true; }
inline bool recv_all(SOCKET s, void* p, size_t n) { auto q = (char*)p; while (n) { int r = ::recv(s, q, (int)n, 0); if (r <= 0) return false; q += r; n -= r; } return true; }
inline void timeout(SOCKET s, DWORD ms) { setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&ms, sizeof ms); setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (char*)&ms, sizeof ms); }
inline void nodelay(SOCKET s) { BOOL t = TRUE; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (char*)&t, sizeof t); setsockopt(s, SOL_SOCKET, SO_KEEPALIVE, (char*)&t, sizeof t); }
inline SOCKET dial(uint32_t ip_be, uint16_t port, int ms) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0); u_long nb = 1; ioctlsocket(s, FIONBIO, &nb); auto a = addr(ip_be, port); connect(s, (sockaddr*)&a, sizeof a);
    fd_set w, x; FD_ZERO(&w); FD_ZERO(&x); FD_SET(s, &w); FD_SET(s, &x); timeval t{ms / 1000, ms % 1000 * 1000}; if (select(0, nullptr, &w, &x, &t) <= 0 || FD_ISSET(s, &x)) { closesocket(s); return INVALID_SOCKET; }
    nb = 0; ioctlsocket(s, FIONBIO, &nb); nodelay(s); return s;
}
// this network only: home addresses, this PC, and private networks such as Tailscale (100.64/10)
inline bool is_private(uint32_t ip_be) { uint32_t a = ntohl(ip_be); return a >> 24 == 127 || a >> 24 == 10 || a >> 20 == 0xAC1 || a >> 16 == 0xC0A8 || a >> 16 == 0xA9FE || a >> 22 == 0x191; }
inline uint32_t lookup(const std::string& host) { in_addr a; if (inet_pton(AF_INET, host.c_str(), &a) == 1) return a.s_addr; addrinfo h{}, *r = nullptr; h.ai_family = AF_INET; if (getaddrinfo(host.c_str(), nullptr, &h, &r) || !r) return 0; uint32_t ip = ((sockaddr_in*)r->ai_addr)->sin_addr.s_addr; freeaddrinfo(r); return ip; }
inline void split(const std::string& text, std::string& host, uint16_t& port) { host = text; port = PORT; auto c = text.rfind(':'); if (c != std::string::npos) { int p = atoi(text.c_str() + c + 1); host = text.substr(0, c); if (p > 0 && p < 65536) port = (uint16_t)p; } }
inline void pump(SOCKET a, SOCKET b, const std::function<bool(const char*, int)>& look = {}) {   // until either side closes
    std::vector<char> v(65536); timeout(a, 0); timeout(b, 0);
    for (;;) { WSAPOLLFD p[2] = {{a, POLLRDNORM, 0}, {b, POLLRDNORM, 0}}; if (WSAPoll(p, 2, -1) <= 0) break; bool end = false;
        for (int i = 0; i < 2; i++) if (p[i].revents) { int n = ::recv(p[i].fd, v.data(), (int)v.size(), 0); if (n <= 0 || (!i && look && !look(v.data(), n)) || !send_all(p[!i].fd, v.data(), n)) { end = true; break; } } if (end) break; }
    shutdown(a, SD_BOTH); shutdown(b, SD_BOTH);
}
#pragma pack(push, 1)
struct Hello { char magic[6]; uint16_t version, port; uint8_t nonce[16]; };
struct Proof { uint8_t mac[32]; char name[32]; };
struct Welcome { uint8_t result; uint64_t token; uint32_t extra; };  // extra: bytes that follow (control connection: host name, then the AI knowledge file)
struct UdpHead { char magic[2]; uint16_t stream, port; uint64_t token; };
struct Found { char magic[8]; uint16_t version, port; uint8_t locked, players; char name[40]; };
#pragma pack(pop)
inline void proof(const std::string& pw, const uint8_t* host, const Hello& h, uint8_t out[32]) { uint8_t b[16 + sizeof(Hello)]; memcpy(b, host, 16); memcpy(b + 16, &h, sizeof h); hmac("UNITE-LAN:" + pw, b, sizeof b, out); }

// ------------------------------------------------------------------ host
struct Host {
    std::string name, password, knowledge; uint16_t port = PORT; bool internet = false; std::function<void(const std::string&)> log = [](const std::string&) {};
    struct Guest { std::string name; sockaddr_in at{}; std::map<uint32_t, SOCKET> streams; uint64_t seen = 0; };
    std::mutex m; std::map<uint64_t, Guest> guests; std::map<uint32_t, std::pair<int, uint64_t>> wrong; SOCKET tcp = INVALID_SOCKET, udp = INVALID_SOCKET; std::atomic<bool> stop{false};
    bool open(uint32_t bind_ip = INADDR_ANY) {
        start(); auto a = addr(bind_ip, port); BOOL ex = TRUE, br = TRUE; tcp = socket(AF_INET, SOCK_STREAM, 0); setsockopt(tcp, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (char*)&ex, sizeof ex);
        udp = socket(AF_INET, SOCK_DGRAM, 0); setsockopt(udp, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (char*)&ex, sizeof ex); setsockopt(udp, SOL_SOCKET, SO_BROADCAST, (char*)&br, sizeof br); no_reset(udp);
        if (bind(tcp, (sockaddr*)&a, sizeof a) || listen(tcp, 32) || bind(udp, (sockaddr*)&a, sizeof a)) { closesocket(tcp); closesocket(udp); return false; }
        std::thread([this] { accepts(); }).detach(); std::thread([this] { packets(); }).detach(); return true;
    }
    std::vector<std::string> players() { std::lock_guard<std::mutex> l(m); std::vector<std::string> v; for (auto& g : guests) v.push_back(g.second.name); return v; }
    void accepts() { for (;;) { sockaddr_in a; int n = sizeof a; SOCKET s = accept(tcp, (sockaddr*)&a, &n); if (s == INVALID_SOCKET) { if (stop) return; Sleep(50); continue; } if (!internet && !is_private(a.sin_addr.s_addr)) { closesocket(s); continue; } std::thread([this, s, a] { guest(s, a); closesocket(s); }).detach(); } }
    void guest(SOCKET s, sockaddr_in a) {
        nodelay(s); timeout(s, 5000); uint32_t ip = a.sin_addr.s_addr; { std::lock_guard<std::mutex> l(m); auto& w = wrong[ip]; if (w.first >= 8 && GetTickCount64() - w.second < 60000) return; if (GetTickCount64() - w.second >= 60000) w.first = 0; }
        Hello h; uint8_t nonce[16], want[32]; Proof p; if (!recv_all(s, &h, sizeof h) || memcmp(h.magic, "UNLAN1", 6)) return; random(nonce, 16); if (!send_all(s, nonce, 16) || !recv_all(s, &p, sizeof p)) return;
        proof(password, nonce, h, want); Welcome w{}; bool known = h.port == 0; for (uint16_t q : TCP_PORTS) known |= q == h.port;
        if (!same(want, p.mac, 32)) { { std::lock_guard<std::mutex> l(m); auto& q = wrong[ip]; q.first++; q.second = GetTickCount64(); } Sleep(700); w.result = BAD_PASSWORD; } else if (h.version != VERSION) w.result = OTHER_VERSION; else if (!known) w.result = REFUSED;
        std::string who(p.name, strnlen(p.name, 32)); for (char& c : who) if ((unsigned char)c < 32) c = ' '; if (who.empty()) who = "Guest";
        if (!w.result && !h.port) {                                                            // the control connection: open as long as the guest plays
            { std::lock_guard<std::mutex> l(m); if ((int)guests.size() >= MAX_GUESTS) w.result = FULL; else { random(&w.token, 8); guests[w.token].name = who; } }
            std::string extra = name + '\0' + knowledge; w.extra = w.result ? 0 : (uint32_t)extra.size(); if (!send_all(s, &w, sizeof w) || w.result) return; send_all(s, extra.data(), extra.size()); log(who + " joined"); timeout(s, 20000);
            for (char c; recv_all(s, &c, 1);) if (!send_all(s, &c, 1)) break;                  // (a beat every 5 seconds, sent back)
            std::lock_guard<std::mutex> l(m); for (auto& q : guests[w.token].streams) closesocket(q.second); guests.erase(w.token); log(who + " left"); return; }
        SOCKET t = w.result ? INVALID_SOCKET : dial(htonl(INADDR_LOOPBACK), h.port, 3000); if (!w.result && t == INVALID_SOCKET) w.result = REFUSED; if (!send_all(s, &w, sizeof w) || w.result) return;
        std::function<bool(const char*, int)> look; if (h.port == WEB) look = [](const char* d, int n) { std::string q(d, (size_t)(n < 4096 ? n : 4096)); for (char& c : q) c = (char)tolower((unsigned char)c); return q.find("/admin") == std::string::npos && q.find("%2fadmin") == std::string::npos && q.find("/%61dmin") == std::string::npos; };   // (the server's own admin pages are for the host alone)
        pump(s, t, look); closesocket(t);
    }
    void packets() {
        std::vector<char> b(65536);
        while (!stop) {
            sockaddr_in a; int n = sizeof a; int r = recvfrom(udp, b.data(), (int)b.size(), 0, (sockaddr*)&a, &n); if (r < 0) { if (stop) return; if (WSAGetLastError() != WSAEMSGSIZE) Sleep(5); continue; } if (!internet && !is_private(a.sin_addr.s_addr)) continue;
            if (r == 8 && !memcmp(b.data(), "UNDISC1", 8)) { Found f{}; memcpy(f.magic, "UNHERE1", 8); f.version = VERSION; f.port = port; f.locked = !password.empty(); { std::lock_guard<std::mutex> l(m); f.players = (uint8_t)(guests.size() + 1); } strncpy_s(f.name, name.c_str(), _TRUNCATE); sendto(udp, (char*)&f, sizeof f, 0, (sockaddr*)&a, n); continue; }
            UdpHead h; if (r < (int)sizeof h) continue; memcpy(&h, b.data(), sizeof h); if (h.magic[0] != 'U' || h.magic[1] != 'D') continue; bool known = false; for (uint16_t q : UDP_PORTS) known |= q == h.port; if (!known) continue;
            SOCKET t; { std::lock_guard<std::mutex> l(m); auto it = guests.find(h.token); if (it == guests.end()) continue; it->second.at = a; uint32_t k = (uint32_t)h.port << 16 | h.stream; auto q = it->second.streams.find(k);
                if (q == it->second.streams.end()) { if (it->second.streams.size() >= 64) { closesocket(it->second.streams.begin()->second); it->second.streams.erase(it->second.streams.begin()); } t = socket(AF_INET, SOCK_DGRAM, 0); no_reset(t); auto l0 = addr(htonl(INADDR_LOOPBACK), 0), to = addr(htonl(INADDR_LOOPBACK), h.port); bind(t, (sockaddr*)&l0, sizeof l0); connect(t, (sockaddr*)&to, sizeof to); it->second.streams[k] = t; std::thread([this, t, h] { back(t, h); }).detach(); } else t = q->second; }
            ::send(t, b.data() + sizeof h, r - (int)sizeof h, 0);
        }
    }
    void back(SOCKET t, UdpHead h) { std::vector<char> b(65536); memcpy(b.data(), &h, sizeof h); for (;;) { int r = ::recv(t, b.data() + sizeof h, (int)(b.size() - sizeof h), 0); if (r < 0) { if (WSAGetLastError() == WSAECONNRESET) continue; return; } sockaddr_in a; { std::lock_guard<std::mutex> l(m); auto it = guests.find(h.token); if (it == guests.end()) return; a = it->second.at; } sendto(udp, b.data(), r + (int)sizeof h, 0, (sockaddr*)&a, sizeof a); } }
};

// ------------------------------------------------------------------ join
struct Guest {
    std::string host, password, name, host_name, knowledge; uint16_t port = PORT; uint32_t ip = 0, local = htonl(0x7F000002); std::atomic<uint64_t> token{0}; std::atomic<bool> online{false}; std::function<void(const std::string&)> log = [](const std::string&) {};
    SOCKET control = INVALID_SOCKET, udp = INVALID_SOCKET; std::mutex m; std::map<uint32_t, std::pair<sockaddr_in, SOCKET>> streams;
    SOCKET knock(uint16_t to, Welcome& w) {
        w = {}; w.result = NO_HOST; SOCKET s = dial(ip, port, 4000); if (s == INVALID_SOCKET) return s; timeout(s, 6000); Hello h; memcpy(h.magic, "UNLAN1", 6); h.version = VERSION; h.port = to; random(h.nonce, 16); uint8_t nonce[16]; Proof p{};
        if (!send_all(s, &h, sizeof h) || !recv_all(s, nonce, 16)) { closesocket(s); return INVALID_SOCKET; } proof(password, nonce, h, p.mac); strncpy_s(p.name, name.c_str(), _TRUNCATE);
        if (!send_all(s, &p, sizeof p) || !recv_all(s, &w, sizeof w)) w = {}, w.result = NO_HOST; if (w.result) { closesocket(s); return INVALID_SOCKET; } return s;
    }
    int join() {                                                                                // a Result; OK: the game's ports are ready at 127.0.0.2
        start(); ip = lookup(host); if (!ip) return NO_HOST; int r = enter(); if (r) return r; for (uint16_t q : TCP_PORTS) if (!serve(q)) return REFUSED; udp = socket(AF_INET, SOCK_DGRAM, 0); no_reset(udp); auto any = addr(INADDR_ANY, 0); bind(udp, (sockaddr*)&any, sizeof any);
        for (uint16_t q : UDP_PORTS) if (!listen_udp(q)) return REFUSED; std::thread([this] { answers(); }).detach(); std::thread([this] { keep(); }).detach(); return OK;
    }
    int enter() { Welcome w; SOCKET s = knock(0, w); if (w.result) return w.result; std::string e(w.extra < (1u << 20) ? w.extra : 0, 0); if (!e.empty() && !recv_all(s, e.data(), e.size())) { closesocket(s); return NO_HOST; } auto z = e.find('\0'); host_name = e.substr(0, z); knowledge = z == std::string::npos ? "" : e.substr(z + 1); control = s; token = w.token; online = true; return OK; }
    void keep() { for (;;) { char c = 1; timeout(control, 8000); while (send_all(control, &c, 1) && recv_all(control, &c, 1)) Sleep(5000); closesocket(control); online = false; log("the connection to the host was lost; trying again"); while (enter() != OK) Sleep(2000); log("connected again"); } }
    bool serve(uint16_t q) { SOCKET l = socket(AF_INET, SOCK_STREAM, 0); auto a = addr(local, q); if (bind(l, (sockaddr*)&a, sizeof a) || listen(l, 32)) { closesocket(l); return false; } std::thread([this, l, q] { for (;;) { SOCKET c = accept(l, nullptr, nullptr); if (c == INVALID_SOCKET) { Sleep(50); continue; } nodelay(c); std::thread([this, c, q] { Welcome w; SOCKET s = knock(q, w); if (s != INVALID_SOCKET) pump(c, s), closesocket(s); closesocket(c); }).detach(); } }).detach(); return true; }
    bool listen_udp(uint16_t q) { SOCKET l = socket(AF_INET, SOCK_DGRAM, 0); no_reset(l); auto a = addr(local, q); if (bind(l, (sockaddr*)&a, sizeof a)) { closesocket(l); return false; }
        std::thread([this, l, q] { std::vector<char> b(65536); for (;;) { sockaddr_in f; int n = sizeof f; int r = recvfrom(l, b.data() + sizeof(UdpHead), (int)(b.size() - sizeof(UdpHead)), 0, (sockaddr*)&f, &n); if (r < 0) { Sleep(2); continue; } uint16_t from = ntohs(f.sin_port); { std::lock_guard<std::mutex> g(m); streams[(uint32_t)q << 16 | from] = {f, l}; } UdpHead h{{'U', 'D'}, from, q, token}; memcpy(b.data(), &h, sizeof h); auto to = addr(ip, port); sendto(udp, b.data(), r + (int)sizeof h, 0, (sockaddr*)&to, sizeof to); } }).detach(); return true; }
    void answers() { std::vector<char> b(65536); for (;;) { sockaddr_in f; int n = sizeof f; int r = recvfrom(udp, b.data(), (int)b.size(), 0, (sockaddr*)&f, &n); UdpHead h; if (r < (int)sizeof h) { if (r < 0) Sleep(2); continue; } if (f.sin_addr.s_addr != ip) continue; memcpy(&h, b.data(), sizeof h); if (h.magic[0] != 'U' || h.magic[1] != 'D' || h.token != token) continue; std::pair<sockaddr_in, SOCKET> to; { std::lock_guard<std::mutex> g(m); auto it = streams.find((uint32_t)h.port << 16 | h.stream); if (it == streams.end()) continue; to = it->second; } sendto(to.second, b.data() + sizeof h, r - (int)sizeof h, 0, (sockaddr*)&to.first, sizeof to.first); } }
};

// ------------------------------------------------------------------ looking for hosts in the home network
struct Seen { std::string name, address; bool locked; int players; bool same_version; };
inline std::vector<Seen> discover(int ms = 900, uint16_t port = PORT) {
    start(); std::vector<Seen> v; SOCKET s = socket(AF_INET, SOCK_DGRAM, 0); BOOL t = TRUE; setsockopt(s, SOL_SOCKET, SO_BROADCAST, (char*)&t, sizeof t); no_reset(s); auto any = addr(INADDR_ANY, 0); bind(s, (sockaddr*)&any, sizeof any);
    std::vector<uint32_t> to = {INADDR_BROADCAST, htonl(INADDR_LOOPBACK)}; ULONG n = 0; GetIpAddrTable(nullptr, &n, FALSE); std::vector<char> b(n + 64); n = (ULONG)b.size(); auto* q = (MIB_IPADDRTABLE*)b.data(); if (!GetIpAddrTable(q, &n, FALSE)) for (DWORD i = 0; i < q->dwNumEntries; i++) if (is_private(q->table[i].dwAddr)) to.push_back(q->table[i].dwAddr | ~q->table[i].dwMask);   // (every network card's own broadcast)
    for (uint32_t ip : to) { auto a = addr(ip, port); sendto(s, "UNDISC1", 8, 0, (sockaddr*)&a, sizeof a); }
    for (ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end;) { WSAPOLLFD p{s, POLLRDNORM, 0}; if (WSAPoll(&p, 1, (int)(end - GetTickCount64())) <= 0) break; sockaddr_in f; int l = sizeof f; Found h{}; if (recvfrom(s, (char*)&h, sizeof h, 0, (sockaddr*)&f, &l) != sizeof h || memcmp(h.magic, "UNHERE1", 8)) continue;
        char ip[32]; inet_ntop(AF_INET, &f.sin_addr, ip, sizeof ip); Seen e{std::string(h.name, strnlen(h.name, sizeof h.name)), h.port == PORT ? std::string(ip) : std::string(ip) + ":" + std::to_string(h.port), h.locked != 0, h.players, h.version == VERSION}; bool have = false; for (auto& x : v) have |= x.name == e.name && x.players == e.players; if (!have) v.push_back(e); }
    closesocket(s); return v;
}
// this PC's addresses, to tell a friend
inline std::vector<std::string> addresses() { start(); std::vector<std::string> v; ULONG n = 0; GetIpAddrTable(nullptr, &n, FALSE); std::vector<char> b(n + 64); n = (ULONG)b.size(); auto* q = (MIB_IPADDRTABLE*)b.data(); if (!GetIpAddrTable(q, &n, FALSE)) for (DWORD i = 0; i < q->dwNumEntries; i++) { uint32_t a = q->table[i].dwAddr; if (is_private(a) && ntohl(a) >> 24 != 127 && ntohl(a) >> 16 != 0xA9FE) { char s[32]; inet_ntop(AF_INET, &a, s, sizeof s); v.push_back(s); } } return v; }
}  // namespace lan
