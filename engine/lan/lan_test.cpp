// Checks the tunnel on this PC only (everything is bound to 127.x): password, forwarding, refusals, discovery packets, reconnect.
#define LAN_SHIFT 20000
#include "unite_lan.h"
#include <cstdio>
using namespace lan; static int bad; static void is(const char* t, bool b) { printf("%s  %s\n", b ? "ok  " : "FAIL", t); bad += !b; }
int main() {
    start(); auto echo_tcp = [](uint16_t p) { SOCKET l = socket(AF_INET, SOCK_STREAM, 0); auto a = addr(htonl(INADDR_LOOPBACK), p); if (bind(l, (sockaddr*)&a, sizeof a)) return false; listen(l, 8); std::thread([l] { for (;;) { SOCKET c = accept(l, 0, 0); std::thread([c] { char b[4096]; int n; while ((n = recv(c, b, sizeof b, 0)) > 0) send(c, b, n, 0); closesocket(c); }).detach(); } }).detach(); return true; };
    if (!echo_tcp(10002 + LAN_SHIFT) || !echo_tcp(10081 + LAN_SHIFT)) return printf("the game server is running: close the game first\n"), 2;
    SOCKET u = socket(AF_INET, SOCK_DGRAM, 0); auto ua = addr(htonl(INADDR_LOOPBACK), 10003 + LAN_SHIFT); bind(u, (sockaddr*)&ua, sizeof ua); std::thread([u] { char b[4096]; sockaddr_in f; for (;;) { int n = sizeof f, r = recvfrom(u, b, sizeof b, 0, (sockaddr*)&f, &n); if (r > 0) sendto(u, b, r, 0, (sockaddr*)&f, n); } }).detach();
    Host h; h.name = "Test"; h.password = "right"; h.knowledge = "Master.think = 500\n"; h.port = 33999; is("host opens", h.open(htonl(INADDR_LOOPBACK)));
    Guest w; w.host = "127.0.0.1"; w.port = 33999; w.password = "wrong"; w.name = "X"; is("a wrong password is refused", w.join() == BAD_PASSWORD);
    static Guest g; g.host = "127.0.0.1"; g.port = 33999; g.password = "right"; g.name = "Friend"; int r = g.join(); printf("      join: %s\n", text(r)); is("the right password gets in", r == OK); is("host name and AI knowledge arrive", g.host_name == "Test" && g.knowledge == h.knowledge); is("the host sees the player", h.players().size() == 1 && h.players()[0] == "Friend");
    uint32_t L = htonl(0x7F000002); SOCKET s = dial(L, 10002 + LAN_SHIFT, 1000); timeout(s, 4000); std::string big(3000000, 'q'); for (size_t i = 0; i < big.size(); i++) big[i] = (char)(i * 31 >> 3); std::thread snd([&] { send_all(s, big.data(), big.size()); }); std::string got(big.size(), 0); bool ok = recv_all(s, got.data(), got.size()); snd.join(); is("3 MB through and back, unchanged", ok && got == big); closesocket(s);
    s = dial(L, 10081 + LAN_SHIFT, 1000); timeout(s, 3000); char b[256] = {}; send_all(s, "GET /ok HTTP/1.1\r\n\r\n", 20); is("a normal web request passes", recv(s, b, sizeof b, 0) > 0); closesocket(s);
    s = dial(L, 10081 + LAN_SHIFT, 1000); timeout(s, 3000); send_all(s, "GET /Admin/players HTTP/1.1\r\n\r\n", 31); is("an admin page is refused", recv(s, b, sizeof b, 0) <= 0); closesocket(s);
    Welcome wl; SOCKET t = g.knock(33071, wl); is("the save database is out of reach", t == INVALID_SOCKET && wl.result == REFUSED);
    SOCKET c = socket(AF_INET, SOCK_DGRAM, 0); DWORD ms = 3000; setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, (char*)&ms, 4); auto to = addr(L, 10003 + LAN_SHIFT); int good = 0; for (int i = 0; i < 200; i++) { std::string m = "frame " + std::to_string(i) + std::string(i * 6, 'z'); sendto(c, m.data(), (int)m.size(), 0, (sockaddr*)&to, sizeof to); char q[2048]; sockaddr_in f; int n = sizeof f, k = recvfrom(c, q, sizeof q, 0, (sockaddr*)&f, &n); good += k == (int)m.size() && !memcmp(q, m.data(), k) && f.sin_port == to.sin_port; } printf("      %d of 200 match packets\n", good); is("match packets go through and back", good == 200);
    auto d = discover(500, 33999); is("the host is found by searching", !d.empty() && d[0].name == "Test" && d[0].locked);
    closesocket(g.control); Sleep(9000); is("a dropped connection comes back by itself", g.online && h.players().size() == 1); s = dial(L, 10002 + LAN_SHIFT, 1000); timeout(s, 3000); send_all(s, "hi", 2); is("and works again", recv(s, b, sizeof b, 0) == 2);
    is("internet addresses are refused by default", !is_private(inet_addr("8.8.8.8")) && is_private(inet_addr("192.168.1.5")) && is_private(inet_addr("100.100.1.1")) && !is_private(inet_addr("172.32.0.1")) && is_private(inet_addr("172.20.0.1")));
    printf("%s\n", bad ? "FAILED" : "all good"); return bad != 0;
}
