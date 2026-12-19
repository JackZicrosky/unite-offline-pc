// UNITE: BSD sockets, name lookup and TLS for a game that may only ever talk to this PC.
// Whatever host or address the game asks for, the connection goes to 127.0.0.1; nothing can leave the machine.
// TLS is passed through as plain text, because both ends are on the same PC.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#include "hle.h"
#include <atomic>
#include <chrono>
#include <mutex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#pragma comment(lib, "ws2_32.lib")
int* guest_errno();              // the C errno of this thread; the game reads either one
#define t_err (*guest_errno())
enum { gEBADF = 9, gEAGAIN = 11, gEINVAL = 22, gEADDRINUSE = 98, gECONNRESET = 104, gEISCONN = 106, gENOTCONN = 107, gETIMEDOUT = 110, gECONNREFUSED = 111, gEALREADY = 114, gEINPROGRESS = 115 };
static int g_errno(int w) {
    switch (w) {
    case 0: return 0; case WSAEWOULDBLOCK: return gEAGAIN; case WSAEINPROGRESS: return gEINPROGRESS; case WSAEALREADY: return gEALREADY; case WSAEISCONN: return gEISCONN;
    case WSAENOTCONN: return gENOTCONN; case WSAECONNREFUSED: return gECONNREFUSED; case WSAECONNRESET: case WSAECONNABORTED: return gECONNRESET; case WSAETIMEDOUT: return gETIMEDOUT;
    case WSAEADDRINUSE: return gEADDRINUSE; case WSAENOTSOCK: case WSAEBADF: return gEBADF; default: return gEINVAL;
    }
}
struct GAddr { u8 len, fam; u16 port; u32 ip; u8 z[8]; };            // both sockaddr_in and nn::socket::SockAddrIn (port and address big-endian)
struct Sock { SOCKET s = INVALID_SOCKET; bool used = false, nb = false, udp = false, ev = false, connected = false; u32 rto = 0, sto = 0; GAddr peer{}; std::map<u16, GAddr> from; std::atomic<u64> count{0}; };
static Sock g_s[512]; static std::mutex g_m;
static std::map<std::string, u32> g_ip; static std::map<u32, std::string> g_name;      // each name gets its own 10.77.x.y so the log can tell them apart
static bool netlog() { static bool b = getenv("UN_NETLOG") != nullptr; return b; }
static void once() { static bool b = [] { WSADATA w; WSAStartup(0x202, &w); return true; }(); (void)b; }
static u32 ip_of(const char* n) {
    in_addr a; if (inet_pton(AF_INET, n, &a) == 1) return a.s_addr;
    std::lock_guard<std::mutex> l(g_m); auto it = g_ip.find(n); if (it != g_ip.end()) return it->second;
    u32 k = (u32)g_ip.size() + 1, ip = 10 | 77 << 8 | (k >> 8) << 16 | (k & 255) << 24; g_ip[n] = ip; g_name[ip] = n; printf("[net] name %s\n", n); fflush(stdout); return ip;
}
static std::string show(const GAddr& a) {
    std::lock_guard<std::mutex> l(g_m); char b[300]; auto it = g_name.find(a.ip); const u8* p = (const u8*)&a.ip;
    if (it != g_name.end()) snprintf(b, sizeof b, "%s:%u", it->second.c_str(), ntohs(a.port)); else snprintf(b, sizeof b, "%u.%u.%u.%u:%u", p[0], p[1], p[2], p[3], ntohs(a.port)); return b;
}
static u16 host_port(u16 p) { return p == 80 || p == 443 ? 10081 : p == 8080 ? 8085 : p; }    // the local web server
// where the server is: this PC (127.0.0.1), or the LAN tunnel to a friend's PC (127.0.0.2, engine/lan). Never anything but 127.x.
static u32 server_ip() { static u32 ip = [] { const char* e = getenv("UN_SERVER_IP"); in_addr a; return e && inet_pton(AF_INET, e, &a) == 1 && (a.s_addr & 255) == 127 ? (u32)a.s_addr : (u32)htonl(INADDR_LOOPBACK); }(); return ip; }
static sockaddr_in to_host(const GAddr& a) { sockaddr_in h{}; h.sin_family = AF_INET; h.sin_port = htons(host_port(ntohs(a.port))); h.sin_addr.s_addr = server_ip(); return h; }
static int fail(int w) { t_err = g_errno(w); return -1; }
static Sock* get(int fd) { if (fd < 16 || fd >= 512 || !g_s[fd].used) { t_err = gEBADF; return nullptr; } return &g_s[fd]; }
static int make(int type) {
    once(); SOCKET s = socket(AF_INET, type == 2 ? SOCK_DGRAM : SOCK_STREAM, 0); if (s == INVALID_SOCKET) return fail(WSAGetLastError());
    u_long one = 1; ioctlsocket(s, FIONBIO, &one);
    if (type == 2) { BOOL f = FALSE; DWORD n; WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12), &f, sizeof f, nullptr, 0, &n, nullptr, nullptr);
        sockaddr_in h{}; h.sin_family = AF_INET; h.sin_addr.s_addr = htonl(INADDR_LOOPBACK); (void)h; }
    std::lock_guard<std::mutex> l(g_m);
    for (int i = 16; i < 512; i++) if (!g_s[i].used) { Sock& k = g_s[i]; k.s = s; k.used = true; k.nb = k.ev = k.connected = false; k.udp = type == 2; k.rto = k.sto = 0; k.peer = {}; k.from.clear(); k.count = 0; return i; }
    closesocket(s); t_err = 24; return -1;
}
static bool wait(Sock* k, short what, u32 ms) { WSAPOLLFD p{k->s, what, 0}; int r = WSAPoll(&p, 1, ms ? (int)ms : -1); return r > 0; }
static void so_socket(Ctx* c) { c->x[0] = (u64)(s64)make((int)c->x[1] & 15); }
static void so_connect(Ctx* c) {
    Sock* k = get((int)c->x[0]); if (!k) { c->x[0] = (u64)-1; return; }
    GAddr a = *(GAddr*)c->x[1]; k->peer = a; sockaddr_in h = to_host(a); if (!k->udp) printf("[net] connect %s -> 127.0.0.1:%u\n", show(a).c_str(), ntohs(h.sin_port)), fflush(stdout);
    k->from[ntohs(h.sin_port)] = a;
    int r = connect(k->s, (sockaddr*)&h, sizeof h), w = r ? WSAGetLastError() : 0;
    if (w == WSAEWOULDBLOCK) {
        if (k->nb && wait(k, POLLWRNORM, 60)) { int n = sizeof w; w = 0; getsockopt(k->s, SOL_SOCKET, SO_ERROR, (char*)&w, &n); if (!w) { k->connected = true; c->x[0] = 0; return; } }   // on this PC it is done at once
        else if (k->nb) { t_err = gEINPROGRESS; c->x[0] = (u64)-1; return; }
        else { fd_set wr, ex; FD_ZERO(&wr); FD_ZERO(&ex); FD_SET(k->s, &wr); FD_SET(k->s, &ex); timeval tv{10, 0}; r = select(0, nullptr, &wr, &ex, &tv);
        if (r <= 0) w = WSAETIMEDOUT; else { int n = sizeof w; w = 0; getsockopt(k->s, SOL_SOCKET, SO_ERROR, (char*)&w, &n); if (!w && !FD_ISSET(k->s, &wr)) w = WSAECONNREFUSED; } }
    }
    if (w) { printf("[net] connect failed %d\n", w); c->x[0] = (u64)(s64)fail(w); } else { k->connected = true; c->x[0] = 0; }
}
static void so_bind(Ctx* c) {
    Sock* k = get((int)c->x[0]); if (!k) { c->x[0] = (u64)-1; return; } GAddr a = *(GAddr*)c->x[1]; sockaddr_in h{}; h.sin_family = AF_INET; h.sin_port = a.port; h.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    c->x[0] = bind(k->s, (sockaddr*)&h, sizeof h) ? (u64)(s64)fail(WSAGetLastError()) : 0;
}
static void so_listen(Ctx* c) { Sock* k = get((int)c->x[0]); c->x[0] = !k || listen(k->s, 8) ? (u64)-1 : 0; }
static void so_accept(Ctx* c) {
    Sock* k = get((int)c->x[0]); if (!k) { c->x[0] = (u64)-1; return; } if (!k->nb) wait(k, POLLRDNORM, 0);
    SOCKET n = accept(k->s, nullptr, nullptr); if (n == INVALID_SOCKET) { c->x[0] = (u64)(s64)fail(WSAGetLastError()); return; }
    int fd = make(1); if (fd >= 0) { closesocket(g_s[fd].s); g_s[fd].s = n; u_long one = 1; ioctlsocket(n, FIONBIO, &one); g_s[fd].connected = true; } c->x[0] = (u64)(s64)fd;
}
// Match traffic with the relay (UDP port 10003), for the lag reports: per 10 s of a match, the packets each way and the
// longest silence each way (a relay that stalls shows as a long "in" gap; a game that stops sending, as a long "out" gap).
static void relay_track(bool in) {
    using clk = std::chrono::steady_clock;
    static std::mutex m; static clk::time_point t0, last_in, last_out; static u64 n_in, n_out; static double gap_in, gap_out;
    std::lock_guard<std::mutex> l(m);
    const auto now = clk::now();
    if (t0.time_since_epoch().count() == 0) t0 = now;
    auto& last = in ? last_in : last_out;
    if (last.time_since_epoch().count()) { const double g = std::chrono::duration<double, std::milli>(now - last).count(); double& mx = in ? gap_in : gap_out; if (g > mx) mx = g; }
    last = now; (in ? n_in : n_out)++;
    if (now - t0 >= std::chrono::seconds(10)) {
        printf("[relay] 10 s: %llu packets in (longest gap %.0f ms), %llu out (longest gap %.0f ms)\n", (unsigned long long)n_in, gap_in, (unsigned long long)n_out, gap_out);
        fflush(stdout);
        t0 = now; n_in = n_out = 0; gap_in = gap_out = 0;
    }
}
// Every flow's traffic for the lag reports: per 10 s, packets and bytes each way and the longest silence each way, per
// (TCP/UDP, local server port). A match's frames and the player's commands show here, whichever way they go.
static void flow_track(bool udp, int port, bool in, size_t bytes) {
    using clk = std::chrono::steady_clock;
    struct F { u64 n[2] = {}, b[2] = {}; double gap[2] = {}; clk::time_point last[2]; };
    static std::mutex m; static std::map<int, F> fl; static clk::time_point t0;
    std::lock_guard<std::mutex> l(m);
    const auto now = clk::now();
    if (t0.time_since_epoch().count() == 0) t0 = now;
    F& f = fl[(udp ? 100000 : 0) + port]; const int d = in ? 0 : 1;
    if (f.last[d].time_since_epoch().count()) { const double g = std::chrono::duration<double, std::milli>(now - f.last[d]).count(); if (g > f.gap[d]) f.gap[d] = g; }
    f.last[d] = now; f.n[d]++; f.b[d] += bytes;
    if (now - t0 >= std::chrono::seconds(10)) {
        for (auto& [k, v] : fl) if (v.n[0] + v.n[1] >= 20)
            printf("[flow] 10 s %s %d: in %llu (%llu B, gap %.0f ms), out %llu (%llu B, gap %.0f ms)\n", k >= 100000 ? "udp" : "tcp", k % 100000,
                   (unsigned long long)v.n[0], (unsigned long long)v.b[0], v.gap[0], (unsigned long long)v.n[1], (unsigned long long)v.b[1], v.gap[1]);
        fflush(stdout);
        for (auto& [k, v] : fl) { v.n[0] = v.n[1] = v.b[0] = v.b[1] = 0; v.gap[0] = v.gap[1] = 0; }
        t0 = now;
    }
}
static s64 do_recv(Sock* k, void* b, size_t n, int fl, GAddr* from) {
    int wf = fl & (MSG_PEEK | MSG_OOB); bool nb = k->nb || fl & 0x80; size_t got = 0;
    for (;;) {
        sockaddr_in h{}; int hl = sizeof h; int r = recvfrom(k->s, (char*)b + got, (int)(n - got > 1 << 20 ? 1 << 20 : n - got), wf, (sockaddr*)&h, &hl), w = r < 0 ? WSAGetLastError() : 0;
        if (w == WSAEMSGSIZE) { r = (int)n; w = 0; }
        if (!w) { if (r > 0 && !(wf & MSG_PEEK)) flow_track(k->udp, k->udp ? ntohs(h.sin_port) : ntohs(to_host(k->peer).sin_port), true, (size_t)r);
            if (k->udp && r > 0 && ntohs(h.sin_port) == 10003 && !(wf & MSG_PEEK)) relay_track(true); got += r; if (from) { *from = k->peer; if (k->udp) { std::lock_guard<std::mutex> l(g_m); auto it = k->from.find(ntohs(h.sin_port)); if (it != k->from.end()) *from = it->second; else { *from = {16, 2, h.sin_port, h.sin_addr.s_addr, {}}; } } from->len = 16; from->fam = 2; }
            if (fl & 0x40 && r > 0 && got < n && !k->udp) continue; return (s64)got; }
        if (w != WSAEWOULDBLOCK || nb) { if (got) return (s64)got; return fail(w); }
        if (!wait(k, POLLRDNORM, k->rto)) { t_err = gEAGAIN; return -1; }
    }
}
static s64 do_send(Sock* k, const void* b, size_t n, int fl, const GAddr* to) {
    sockaddr_in h{}; if (to) { h = to_host(*to); std::lock_guard<std::mutex> l(g_m); if (netlog() || !k->from.count(ntohs(h.sin_port))) { if (k->udp) { const u8* p = (const u8*)&to->ip; auto it = g_name.find(to->ip); printf("[net] udp to %s (%u.%u.%u.%u):%u\n", it != g_name.end() ? it->second.c_str() : "", p[0], p[1], p[2], p[3], ntohs(to->port)); fflush(stdout); } } k->from[ntohs(h.sin_port)] = *to; }
    size_t done = 0;
    for (;;) {
        if (k->udp && ntohs(to ? h.sin_port : to_host(k->peer).sin_port) == 10003) relay_track(false);
        int r = to && !k->connected ? sendto(k->s, (const char*)b, (int)n, 0, (sockaddr*)&h, sizeof h) : send(k->s, (const char*)b + done, (int)(n - done), 0), w = r < 0 ? WSAGetLastError() : 0;
        if (!w) { if (r > 0) flow_track(k->udp, ntohs(to ? h.sin_port : to_host(k->peer).sin_port), false, (size_t)r); done += r; if (done >= n || k->udp || k->nb) return (s64)done; continue; }
        if (w != WSAEWOULDBLOCK || k->nb || fl & 0x80) { if (done) return (s64)done; return fail(w); }
        if (!wait(k, POLLWRNORM, k->sto)) { t_err = gEAGAIN; return -1; }
    }
}
static void so_recv(Ctx* c) { Sock* k = get((int)c->x[0]); c->x[0] = k ? (u64)do_recv(k, (void*)c->x[1], c->x[2], (int)c->x[3], nullptr) : (u64)-1; }
static void so_recvfrom(Ctx* c) { Sock* k = get((int)c->x[0]); GAddr a{}; if (!k) { c->x[0] = (u64)-1; return; } s64 r = do_recv(k, (void*)c->x[1], c->x[2], (int)c->x[3], &a);
    if (r >= 0 && c->x[4]) { u32 m = c->x[5] ? *(u32*)c->x[5] : 16; memcpy((void*)c->x[4], &a, m < 16 ? m : 16); if (c->x[5]) *(u32*)c->x[5] = 16; } c->x[0] = (u64)r; }
static void so_send(Ctx* c) { Sock* k = get((int)c->x[0]); c->x[0] = k ? (u64)do_send(k, (void*)c->x[1], c->x[2], (int)c->x[3], nullptr) : (u64)-1; }
static void so_sendto(Ctx* c) { Sock* k = get((int)c->x[0]); GAddr a; if (c->x[4]) a = *(GAddr*)c->x[4]; c->x[0] = k ? (u64)do_send(k, (void*)c->x[1], c->x[2], (int)c->x[3], c->x[4] ? &a : nullptr) : (u64)-1; }
static void so_name(Ctx* c) { Sock* k = get((int)c->x[0]); if (!k) { c->x[0] = (u64)-1; return; } sockaddr_in h{}; int n = sizeof h; getsockname(k->s, (sockaddr*)&h, &n); GAddr a{16, 2, h.sin_port, h.sin_addr.s_addr, {}}; u32 m = *(u32*)c->x[2]; memcpy((void*)c->x[1], &a, m < 16 ? m : 16); *(u32*)c->x[2] = 16; c->x[0] = 0; }
static void so_peer(Ctx* c) { Sock* k = get((int)c->x[0]); if (!k) { c->x[0] = (u64)-1; return; } if (!k->peer.port) { t_err = gENOTCONN; c->x[0] = (u64)-1; return; } u32 m = *(u32*)c->x[2]; GAddr a = k->peer; a.len = 16; a.fam = 2; memcpy((void*)c->x[1], &a, m < 16 ? m : 16); *(u32*)c->x[2] = 16; c->x[0] = 0; }
static void so_getopt(Ctx* c) {
    Sock* k = get((int)c->x[0]); int lv = (int)c->x[1], op = (int)c->x[2]; u32* n = (u32*)c->x[4]; if (!k) { c->x[0] = (u64)-1; return; }
    int v = 0, l = 4; if (lv == 0xffff && op == 0x1007) { getsockopt(k->s, SOL_SOCKET, SO_ERROR, (char*)&v, &l); v = g_errno(v); if (!v && !k->udp) k->connected = true; }
    else if (lv == 0xffff && op == 0x1008) v = k->udp ? 2 : 1; else getsockopt(k->s, lv == 0xffff ? SOL_SOCKET : lv, op, (char*)&v, &l);
    if (c->x[3] && n && *n >= 4) { *(int*)c->x[3] = v; *n = 4; } c->x[0] = 0;
}
static void so_setopt(Ctx* c) {
    Sock* k = get((int)c->x[0]); int lv = (int)c->x[1], op = (int)c->x[2]; if (!k) { c->x[0] = (u64)-1; return; }
    if (lv == 0xffff && (op == 0x1005 || op == 0x1006) && (u32)c->x[4] >= 16) { s64* t = (s64*)c->x[3]; u32 ms = (u32)(t[0] * 1000 + t[1] / 1000); (op == 0x1006 ? k->rto : k->sto) = ms; }
    else if (lv == 0xffff && (op == 0x1001 || op == 0x1002)) { int v = *(int*)c->x[3]; if (v < 1 << 18) v = 1 << 18; setsockopt(k->s, SOL_SOCKET, op, (char*)&v, 4); }
    else if (lv == 6 && op == 1) setsockopt(k->s, IPPROTO_TCP, TCP_NODELAY, (char*)c->x[3], 4);
    c->x[0] = 0;
}
static void so_shutdown(Ctx* c) { Sock* k = get((int)c->x[0]); if (k) shutdown(k->s, (int)c->x[1]); c->x[0] = k ? 0 : (u64)-1; }
static void so_close(Ctx* c) { Sock* k = get((int)c->x[0]); if (!k) { c->x[0] = (u64)-1; return; } closesocket(k->s); std::lock_guard<std::mutex> l(g_m); k->used = false; c->x[0] = 0; }
static void so_fcntl(Ctx* c) { Sock* k = get((int)c->x[0]); if (!k) { c->x[0] = (u64)-1; return; } if ((int)c->x[1] == 3) c->x[0] = k->nb ? 0x800 : 0; else { if ((int)c->x[1] == 4) k->nb = (c->x[2] & 0x804) != 0; c->x[0] = 0; } }
static void so_ioctl(Ctx* c) { Sock* k = get((int)c->x[0]); if (!k) { c->x[0] = (u64)-1; return; } u32 rq = (u32)c->x[1]; if (rq == 0x4004667f && c->x[2]) { u_long n = 0; ioctlsocket(k->s, FIONREAD, &n); *(int*)c->x[2] = (int)n; } else if (rq == 0x8004667e && c->x[2]) k->nb = *(int*)c->x[2] != 0; c->x[0] = 0; }
struct GPoll { int fd; short ev, rev; };
static int do_poll(GPoll* g, int n, int ms) {
    std::vector<WSAPOLLFD> p; std::vector<int> ix; int bad = 0;
    for (int i = 0; i < n; i++) { g[i].rev = 0; if (g[i].fd < 0) continue; Sock* k = g[i].fd >= 16 && g[i].fd < 512 && g_s[g[i].fd].used ? &g_s[g[i].fd] : nullptr; if (!k) { g[i].rev = 0x20; bad++; continue; }
        p.push_back({k->s, (short)((g[i].ev & 0x41 ? POLLRDNORM : 0) | (g[i].ev & 0x104 ? POLLWRNORM : 0)), 0}); ix.push_back(i); }
    if (bad) ms = 0; if (p.empty()) { if (!bad) Sleep(ms < 0 ? 100 : ms); return bad; }
    int r = WSAPoll(p.data(), (ULONG)p.size(), ms); int out = bad; if (r <= 0) return out;
    for (size_t j = 0; j < p.size(); j++) { short v = 0, e = g[ix[j]].ev; if (p[j].revents & POLLRDNORM) v |= e & 0x41; if (p[j].revents & POLLWRNORM) v |= e & 0x104; if (p[j].revents & POLLERR) v |= 8 | (e & 0x45); if (p[j].revents & POLLHUP) v |= 0x10 | (e & 0x41); g[ix[j]].rev = v; out += v != 0; }
    return out;
}
static void so_poll(Ctx* c) { c->x[0] = (u64)(s64)do_poll((GPoll*)c->x[0], (int)c->x[1], (int)c->x[2]); }
static void so_select(Ctx* c) {
    int n = (int)c->x[0]; if (n > 1024) n = 1024; u64* s[3] = {(u64*)c->x[1], (u64*)c->x[2], (u64*)c->x[3]}; s64* t = (s64*)c->x[4]; int ms = t ? (int)(t[0] * 1000 + (t[1] + 999) / 1000) : -1; std::vector<GPoll> p;
    for (int i = 0; i < n; i++) { short e = 0; if (s[0] && s[0][i >> 6] >> (i & 63) & 1) e |= 1; if (s[1] && s[1][i >> 6] >> (i & 63) & 1) e |= 4; bool x = s[2] && s[2][i >> 6] >> (i & 63) & 1; if (e || x) p.push_back({i, e, 0}); }
    u64 want[3][16] = {}; for (int k = 0; k < 3; k++) if (s[k]) { memcpy(want[k], s[k], 128); memset(s[k], 0, (n + 63) / 64 * 8); }
    do_poll(p.data(), (int)p.size(), ms); int r = 0;
    for (auto& q : p) { int i = q.fd; u64 b = 1ull << (i & 63); if (q.rev & 0x20) { t_err = gEBADF; c->x[0] = (u64)-1; return; }
        if (s[0] && want[0][i >> 6] & b && q.rev & 0x19) s[0][i >> 6] |= b, r++; if (s[1] && want[1][i >> 6] & b && q.rev & 0xc) s[1][i >> 6] |= b, r++; if (s[2] && want[2][i >> 6] & b && q.rev & 8) s[2][i >> 6] |= b, r++; }
    c->x[0] = (u64)r;
}
static void so_eventfd(Ctx* c) { u64 v = c->x[0]; int fd = make(2); if (fd >= 0) { Sock& k = g_s[fd]; sockaddr_in h{}; h.sin_family = AF_INET; h.sin_addr.s_addr = htonl(INADDR_LOOPBACK); bind(k.s, (sockaddr*)&h, sizeof h); int n = sizeof h; getsockname(k.s, (sockaddr*)&h, &n); connect(k.s, (sockaddr*)&h, sizeof h); k.ev = k.connected = true; k.nb = c->x[1] != 0; k.count = v; if (v) send(k.s, "x", 1, 0); } c->x[0] = (u64)(s64)fd; }
static void so_evread(Ctx* c) { Sock* k = get((int)c->x[0]); if (!k) { c->x[0] = (u64)-1; return; } char b[8]; for (;;) { while (recv(k->s, b, 8, 0) > 0) {} u64 v = k->count.exchange(0); if (v) { *(u64*)c->x[1] = v; c->x[0] = 0; return; } if (k->nb) { t_err = gEAGAIN; c->x[0] = (u64)-1; return; } wait(k, POLLRDNORM, 0); } }
static void so_evwrite(Ctx* c) { Sock* k = get((int)c->x[0]); if (!k) { c->x[0] = (u64)-1; return; } k->count += c->x[1]; send(k->s, "x", 1, 0); c->x[0] = 0; }
static void getlast(Ctx* c) { c->x[0] = (u64)t_err; }
static void setlast(Ctx* c) { t_err = (int)c->x[0]; }
static void swap32(Ctx* c) { c->x[0] = __builtin_bswap32((u32)c->x[0]); }
static void swap16(Ctx* c) { c->x[0] = __builtin_bswap16((u16)c->x[0]); }
struct GHost { char* name; char** al; int type, len; char** addr; u32 ip; char* a0[2]; char* n0[1]; char nm[256]; };
static void so_byname(Ctx* c) { static thread_local GHost h; h.ip = ip_of((const char*)c->x[0]); snprintf(h.nm, sizeof h.nm, "%s", (const char*)c->x[0]); h.name = h.nm; h.n0[0] = nullptr; h.al = h.n0; h.type = 2; h.len = 4; h.a0[0] = (char*)&h.ip; h.a0[1] = nullptr; h.addr = h.a0; c->x[0] = (u64)&h; }
struct GAI { int flags, fam, type, proto; u32 alen, pad; char* canon; GAddr* addr; GAI* next; GAddr a; };
static void so_ainfo(Ctx* c, bool cpp) {
    const char* n = (const char*)c->x[0]; const char* sv = (const char*)c->x[1]; int* h = (int*)c->x[2]; int t = h ? h[2] : 0; GAI* first = nullptr; GAI** q = &first;
    if (h && (h[1] & 255) && (h[1] & 255) != 2) { *(u64*)c->x[3] = 0; c->x[0] = 8; return; }
    for (int k = 1; k <= 2; k++) if (!t || t == k) { GAI* a = (GAI*)calloc(1, sizeof(GAI)); a->fam = 2; a->type = k; a->proto = k == 1 ? 6 : 17; a->alen = 16; if (cpp) a->canon = (char*)&a->a; else a->addr = &a->a; a->a = {16, 2, htons((u16)(sv ? atoi(sv) : 0)), n ? ip_of(n) : (h && h[0] & 1 ? 0 : htonl(INADDR_LOOPBACK)), {}}; *q = a; q = &a->next; }
    *(GAI**)c->x[3] = first; c->x[0] = 0;
}
static void so_addrinfo(Ctx* c) { so_ainfo(c, false); }
static void so_addrinfo2(Ctx* c) { so_ainfo(c, true); }
static void so_freeai(Ctx* c) { for (GAI* a = (GAI*)c->x[0]; a;) { GAI* n = a->next; free(a); a = n; } }
static void so_nameinfo(Ctx* c) { GAddr* a = (GAddr*)c->x[0]; const u8* p = (const u8*)&a->ip; if (c->x[2] && c->x[3]) snprintf((char*)c->x[2], (u32)c->x[3], "%u.%u.%u.%u", p[0], p[1], p[2], p[3]); if (c->x[4] && c->x[5]) snprintf((char*)c->x[4], (u32)c->x[5], "%u", ntohs(a->port)); c->x[0] = 0; }
static void zero(Ctx* c) { c->x[0] = 0; }
#define NS "_ZN2nn6socket"
static HleReg k_net[] = {
    {NS "6SocketEiii", so_socket}, {NS "6SocketENS0_6FamilyENS0_4TypeENS0_8ProtocolE", so_socket}, {"nnsocketSocket", so_socket}, {NS "7ConnectEiPK8sockaddrj", so_connect}, {NS "7ConnectEiPKNS0_8SockAddrEj", so_connect}, {"nnsocketConnect", so_connect},
    {NS "4BindEiPK8sockaddrj", so_bind}, {NS "4BindEiPKNS0_8SockAddrEj", so_bind}, {"nnsocketBind", so_bind}, {NS "6ListenEii", so_listen}, {NS "6AcceptEiP8sockaddrPj", so_accept},
    {NS "4RecvEiPvmi", so_recv}, {"nnsocketRecv", so_recv}, {NS "4SendEiPKvmi", so_send}, {NS "4SendEiPKvmNS0_7MsgFlagE", so_send}, {"nnsocketSend", so_send},
    {NS "8RecvFromEiPvmiP8sockaddrPj", so_recvfrom}, {NS "8RecvFromEiPvmNS0_7MsgFlagEPNS0_8SockAddrEPj", so_recvfrom}, {NS "6SendToEiPKvmiPK8sockaddrj", so_sendto}, {NS "6SendToEiPKvmNS0_7MsgFlagEPKNS0_8SockAddrEj", so_sendto},
    {NS "11GetSockNameEiP8sockaddrPj", so_name}, {NS "11GetSockNameEiPNS0_8SockAddrEPj", so_name}, {"nnsocketGetSockName", so_name}, {NS "11GetPeerNameEiP8sockaddrPj", so_peer}, {"nnsocketGetPeerName", so_peer},
    {NS "10GetSockOptEiiiPvPj", so_getopt}, {"nnsocketGetSockOpt", so_getopt}, {NS "10SetSockOptEiiiPKvj", so_setopt}, {NS "10SetSockOptEiNS0_5LevelENS0_6OptionEPKvj", so_setopt}, {"nnsocketSetSockOpt", so_setopt},
    {NS "8ShutdownEii", so_shutdown}, {NS "5CloseEi", so_close}, {"nnsocketClose", so_close}, {NS "5FcntlEiiz", so_fcntl}, {NS "5FcntlEiNS0_12FcntlCommandEz", so_fcntl}, {"nnsocketFcntl", so_fcntl}, {NS "5IoctlEijPvm", so_ioctl},
    {NS "7EventFdEmNS0_12EventFdFlagsE", so_eventfd}, {NS "11EventFdReadEiPm", so_evread}, {NS "12EventFdWriteEim", so_evwrite}, {"nnsocketPoll", so_poll}, {NS "4PollEP6pollfdmi", so_poll}, {NS "6SelectEiP6fd_setS2_S2_P7timeval", so_select},
    {NS "12GetLastErrnoEv", getlast}, {NS "12GetLastErrorEv", getlast}, {"nnsocketGetLastErrno", getlast}, {NS "12SetLastErrnoEi", setlast}, {"nnsocketSetLastErrno", setlast},
    {NS "9InetNtohlEj", swap32}, {NS "9InetHtonlEj", swap32}, {"nnsocketInetNtohl", swap32}, {"nnsocketInetHtonl", swap32}, {NS "9InetNtohsEt", swap16}, {NS "9InetHtonsEt", swap16}, {"nnsocketInetNtohs", swap16}, {"nnsocketInetHtons", swap16},
    {"nnsocketGetHostByNameWithOptions", so_byname}, {NS "13GetHostByNameEPKc", so_byname}, {NS "11GetAddrInfoEPKcS2_PK8addrinfoPPS3_", so_addrinfo}, {NS "11GetAddrInfoEPKcS2_PKNS0_8AddrInfoEPPS3_", so_addrinfo2},
    {NS "12FreeAddrInfoEP8addrinfo", so_freeai}, {NS "12FreeAddrInfoEPNS0_8AddrInfoE", so_freeai}, {NS "11GetNameInfoEPK8sockaddrjPcjS4_ji", so_nameinfo}, {"nnsocketResolverGetOption", zero}, {"nnsocketResolverSetOption", zero},
};
// ---- TLS, passed through as plain text to this PC
struct Tls { int fd = -1; bool block = true; std::string host; };
static std::mutex g_tm; static std::map<u64, Tls> g_tls; static const u32 kWouldBlock = 123 | 204 << 9, kSslFail = 123 | 106 << 9;
static Tls tls(u64 p) { std::lock_guard<std::mutex> l(g_tm); auto i = g_tls.find(p); return i == g_tls.end() ? Tls{} : i->second; }
static void one64(Ctx* c) { *(u64*)c->x[1] = 1; c->x[0] = 0; }
static void tl_create(Ctx* c) { std::lock_guard<std::mutex> l(g_tm); g_tls[c->x[0]] = Tls{}; c->x[0] = 0; }
static void tl_destroy(Ctx* c) { std::lock_guard<std::mutex> l(g_tm); g_tls.erase(c->x[0]); c->x[0] = 0; }
static void tl_id(Ctx* c) { std::lock_guard<std::mutex> l(g_tm); *(u64*)c->x[1] = g_tls.count(c->x[0]) ? 1 : 0; c->x[0] = 0; }
static void tl_fd(Ctx* c) { std::lock_guard<std::mutex> l(g_tm); g_tls[c->x[0]].fd = (int)c->x[1]; c->x[0] = 0; }
static void tl_mode(Ctx* c) { std::lock_guard<std::mutex> l(g_tm); g_tls[c->x[0]].block = (int)c->x[1] == 1; c->x[0] = 0; }
static void tl_hello(Ctx* c) { if (c->x[1]) *(u32*)c->x[1] = 0; if (c->x[2]) *(u32*)c->x[2] = 0; c->x[0] = 0; }
static void tl_io(Ctx* c, bool rd, int fl) {
    Tls t = tls(c->x[0]); Sock* k = get(t.fd); int* out = (int*)c->x[2]; *out = 0; if (!k) { c->x[0] = kSslFail; return; } bool nb = k->nb; k->nb = !t.block;
    s64 r = rd ? do_recv(k, (void*)c->x[1], (u32)c->x[3], fl, nullptr) : do_send(k, (void*)c->x[1], (u32)c->x[3], 0, nullptr); k->nb = nb;
    if (r < 0) { c->x[0] = t_err == gEAGAIN ? kWouldBlock : kSslFail; return; } *out = (int)r; c->x[0] = 0;
}
static void tl_read(Ctx* c) { tl_io(c, true, 0); }
static void tl_peek(Ctx* c) { tl_io(c, true, MSG_PEEK); }
static void tl_write(Ctx* c) { tl_io(c, false, 0); }
static void tl_pending(Ctx* c) { Tls t = tls(c->x[0]); u_long n = 0; if (Sock* k = get(t.fd)) ioctlsocket(k->s, FIONREAD, &n); *(int*)c->x[1] = (int)n; c->x[0] = 0; }
static void tl_alpn(Ctx* c) { *(u32*)c->x[1] = 4; if (c->x[3]) *(u32*)c->x[3] = 0; c->x[0] = 0; }
static HleReg k_tls[] = {
    {"nnsslInitialize", zero}, {"nnsslFinalize", zero}, {"nnsslContextGetContextId", one64}, {"nnsslContextDestroy", zero}, {"nnsslConnectionCreate", tl_create}, {"nnsslConnectionDestroy", tl_destroy}, {"nnsslConnectionGetConnectionId", tl_id},
    {"nnsslConnectionSetSocketDescriptor", tl_fd}, {"nnsslConnectionSetIoMode", tl_mode}, {"nnsslConnectionSetHostName", zero}, {"nnsslConnectionSetOption", zero}, {"nnsslConnectionSetVerifyOption", zero}, {"nnsslConnectionSetSessionCacheMode", zero}, {"nnsslConnectionSetNextAlpnProto", zero},
    {"nnsslConnectionGetNextAlpnProto", tl_alpn}, {"nnsslConnectionGetVerifyCertError", zero}, {"nnsslConnectionDoHandshakeWithCertBuffer", tl_hello}, {"nnsslConnectionRead", tl_read}, {"nnsslConnectionPeek", tl_peek}, {"nnsslConnectionWrite", tl_write}, {"nnsslConnectionPending", tl_pending},
};
