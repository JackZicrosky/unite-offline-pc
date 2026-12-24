// UNITE: the strategy layer above the game's own bots. The game's behaviour trees still aim, combo and dodge; this file decides WHERE a
// bot should be and WHAT it should go for, for both teams alike, and answers the players' callouts.
// A match is a frame-sync simulation: every player's PC must take the same decisions on the same frame. So: the match clock only (clk),
// no PC time, no random numbers of our own (chance() is a hash of the match clock and the bot).
// No rank gets better statistics here. Ranks differ in how often they think, how far they look, which plays they know and how often they miss one.
#include "hle.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#define HOOK(x) void o_##x(Ctx* __restrict); void f_##x(Ctx* __restrict c)
#define G(x) void f_##x(Ctx* __restrict);
G(2ae30f0) G(2afa140) G(2e77930) G(2e779d0) G(2e76d10) G(2966ee0) G(2968f40) G(2967290) G(296af70) G(296a710) G(296a820) G(2969190) G(2982240) G(2966750) G(2980960) G(2967a90) G(2968b00) G(296b3c0)
G(295d1c0) G(295d560) G(2975ba0) G(2951500) G(2951640) G(2952940) G(2983e30) G(2953150) G(2982360) G(297a9b0) G(2ae3a20) G(2959570)
template <class... A> static u64 call(Ctx* c, void (*f)(Ctx* __restrict), A... a) { u64 v[] = {(u64)a..., 0}; for (size_t i = 0; i <= sizeof...(a); i++) c->x[i] = v[i]; f(c); return c->x[0]; }
#define I(...) ((int)call(c, __VA_ARGS__))
static bool ailog() { static bool b = getenv("UN_AILOG") && *getenv("UN_AILOG") == '1'; return b; }
#define LOG(...) do { if (ailog()) { printf(__VA_ARGS__); fflush(stdout); } } while (0)

enum Job { J_NONE, J_GATHER, J_ATTACK, J_PUSH, J_GUARD, J_FARM, J_FLEE, J_SCORE, J_FIGHT };
static const char* const JOBS[] = {"none", "gather", "attack", "push", "guard", "farm", "retreat", "score", "fight"};
static const char* const RANKS[] = {"Beginner", "Great", "Expert", "Veteran", "Ultra", "Master"};
struct Pos { int x = 0, y = 0, z = 0; bool ok = false; };
static int dist(const Pos& a, const Pos& b) { if (!a.ok || !b.ok) return 1 << 28; long long x = (long long)a.x - b.x, z = (long long)a.z - b.z; return (int)sqrt((double)(x * x + z * z)); }

// What each rank knows (UNITE's six ranks). Editable without a rebuild: UN_AI_KNOWLEDGE names a text file "Rank.key = value".
struct Skill { int think, sight, miss, slow, odds, defend, objective, early, trade, rotate, finale, predict, obey; };
//                               think sight  miss flee  odds def obj early  trade rot fin pred obey
static const Skill BUILT_IN[6] = {{4000, 14000, 55, 50,   0,   0, 0, 0,     0, 0, 0, 0,    60},
                         {2800, 20000, 40, 35,   0,   1, 0, 0,     0, 0, 0, 0,    75},
                         {1800, 28000, 28, 22,   220, 1, 1, 0,     0, 0, 0, 0,    85},
                         {1200, 38000, 16, 12,   190, 1, 1, 8000,  0, 1, 1, 0,    92},
                         {800,  50000, 8,  5,    170, 1, 1, 14000, 1, 1, 1, 700,  96},
                         {500,  70000, 2,  0,    155, 1, 1, 20000, 1, 1, 1, 1200, 100}};
static Skill SKILL[6], g_file[6];   // (the file counts when playing alone; with friends every PC uses the built-in values)
static void knowledge() {
    static bool done; if (done) return; done = true; memcpy(SKILL, BUILT_IN, sizeof SKILL); memcpy(g_file, BUILT_IN, sizeof g_file); const char* f = getenv("UN_AI_KNOWLEDGE"); FILE* i = f ? fopen(f, "r") : nullptr; if (!i) return; char l[200], r[32], k[32]; int v, n = 0;
    static const char* const K[] = {"think", "sight", "miss", "slow", "odds", "defend", "objective", "early", "trade", "rotate", "finale", "predict", "obey"};
    while (fgets(l, sizeof l, i)) if (l[0] != '#' && sscanf(l, "%31[A-Za-z].%31[a-z_] = %d", r, k, &v) == 3) for (int a = 0; a < 6; a++) if (!_stricmp(r, RANKS[a])) for (int b = 0; b < 13; b++) if (!strcmp(k, K[b])) ((int*)&g_file[a])[b] = v, n++;
    fclose(i); printf("[ai] knowledge file: %d values\n", n); fflush(stdout);
}

struct Unit { int moved_t = 0; Pos anchor; int id = 0, camp = 0, hp = 0, lvl = 1, energy = 0, rank = 2, vx = 0, vz = 0, deaths = 0, caught = 0, near_foe = 0, samples = 0, hero = 0; bool alive = false, human = false, real = false, seen[2] = {}; Pos p, last[2]; int last_t[2] = {-1 << 28, -1 << 28};
              Job job = J_NONE; int target = 0, until = 0, next = 0, beat = 0, why = 0; Pos at; u64 ag = 0; bool pro = false; };
struct Goal { int id = 0, camp = 0; bool alive = true, base = false; Pos p; };
struct Boss { int id = 0, hp = 0, kind = 0, first = 0; bool alive = false; Pos p; };
struct Order { Job job = J_NONE; int target = 0, from = 0, want = 0, start = 0, until = 0, secs = 0; Pos at; bool picked = false; };
static int g_cap = -1, g_cap_t = 0, g_bag[2];   // the team that took the final objective, and when
static std::recursive_mutex g_m; static bool g_self; static bool g_human; static int g_t = -1, g_sense = 0, g_start = 0, g_camp2 = 0; static std::map<int, Unit> U; static Goal GO[10]; static int g_goals = 0; static std::map<int, Boss> B; static Order g_ord[2]; static int g_say[2], g_said[2]; static int g_elapsed, g_score[2], g_mark = -1;
static const int ASK[] = {18000001, 18000002, 18000003, 4000026, 4000001, 4000002};
static int man_camp() { for (auto& q : U) if (q.second.real) return q.second.camp; return 0; }
static int side(int camp) { return camp == g_camp2; }
static int chance(int id, int salt) { u32 h = (u32)(g_t / 250) * 2654435761u ^ (u32)id * 40503u ^ (u32)salt * 2246822519u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; return (int)(h % 100); }
static Pos where(Ctx* c, int id) {
    u64 m = id > 0 ? call(c, f_2e77930, 0) : 0, e = m ? call(c, f_2e779d0, m, id, 1) : 0, l = e ? *(u64*)(e + 0x30) : 0; if (!l) return {};
    call(c, f_2e76d10, l); Pos p; p.x = (int)c->x[0]; p.y = (int)(c->x[0] >> 32); p.z = (int)c->x[1]; p.ok = true; return p;
}
// the Pokemon of the ten seats: LGameModeSysComp.allEntityObjDict (entity -> seat object)
template <class F> static void seats(Ctx* c, F f) {
    u64 m = call(c, f_2ae30f0, 0), g = m ? *(u64*)(m + 0xd0) : 0, d = g ? *(u64*)(g + 0x70) : 0, e = d ? *(u64*)(d + 0x18) : 0; int n = e ? *(int*)(d + 0x20) : 0;
    std::vector<std::pair<int, int>> v; for (int i = 0; i < n && i < *(int*)(e + 0x18); i++) { const int* q = (const int*)(e + 0x20 + i * 16); if (q[0] >= 0) v.push_back({q[2], q[3]}); } std::sort(v.begin(), v.end()); for (auto& q : v) f(q.first, q.second);
}
static bool afk(const Unit& u) { return u.alive && u.moved_t && g_t - u.moved_t > 15000; }   // standing still for 15 s (a player away, a test's idle bot): no help in a fight
static int power(const Unit& u) { if (afk(u)) return 0; return (100 + 14 * u.lvl) * (30 + 70 * u.hp / 10000) / 100; }
static void sense(Ctx* c, u64 ag) {          // the state of the match, four times a second
    if (!g_camp2) g_camp2 = I(f_2969190, ag); g_elapsed = I(f_2982240, ag);
    seats(c, [&](int id, int) {
        Unit& u = U[id]; bool isnew = !u.id; u.id = id; Pos p = where(c, id); bool was = u.alive; if (isnew) { u.camp = I(f_2968f40, ag, id); u.hero = I(f_296b3c0, ag, id); static thread_local u64 out[2]; out[0] = 0; u.human = true;
            if (call(c, f_2ae3a20, id, (u64)&out[0]) & 1) if (u64 pi = out[0]) if (u64 de = *(u64*)(pi + 0x38)) if (u64 npc = *(u64*)(de + 0x28)) { int r = *(int*)(npc + 0x28) - 7700; if (r >= 0 && r < 6) u.human = false, u.rank = r; } u.real = u.human;
            LOG("[ai] %d camp %d hero %d %s\n", id, u.camp, u.hero, u.human ? "player" : RANKS[u.rank]); }
        u.alive = I(f_2966ee0, ag, id) == 1; if (was && !u.alive && !isnew) { u.deaths++; int na = 0, nf = 0; for (auto& q : U) if (q.second.alive && q.first != id && dist(q.second.p, u.p) < 9000) (q.second.camp == u.camp ? na : nf)++; if (nf >= na + 2) u.caught++; LOG("[ko] %d:%02d %d %s lvl %d doing %s (reason %d) near %d:%d energy %d\n", g_elapsed / 60000, g_elapsed / 1000 % 60, id, u.human ? "player" : RANKS[u.rank], u.lvl, u.until > g_t ? JOBS[u.job] : "own brain", u.why, na + 1, nf, u.energy); } if (p.ok && u.p.ok) u.vx = (p.x - u.p.x) * 4, u.vz = (p.z - u.p.z) * 4; u.p = p; if (p.ok && (!u.anchor.ok || dist(p, u.anchor) > 400 || !u.alive)) u.anchor = p, u.moved_t = g_t; u.hp = u.alive ? I(f_2967290, ag, id) : 0; u.lvl = I(f_296af70, ag, id); u.energy = I(f_296a710, ag, id); });
    if (ailog()) for (auto& q : U) { static std::map<int, bool> was; bool f = afk(q.second); if (f != was[q.first]) { was[q.first] = f; LOG("[afk] %d:%02d %d camp %d %s\n", g_elapsed / 60000, g_elapsed / 1000 % 60, q.first, q.second.camp, f ? "stands still" : "moves again"); } }
    { int a = g_camp2 - 50; g_score[1] = I(f_2968b00, ag, a); g_score[0] = I(f_2968b00, ag, 3 - a); }   // (by team number: 1, 2)
    for (auto& q : U) { Unit& u = q.second; int s = side(u.camp), near_ = 1 << 28; for (auto& w : U) if (w.second.camp != u.camp && w.second.alive) near_ = std::min(near_, dist(u.p, w.second.p));
        u.seen[s] = true; u.seen[!s] = u.alive && near_ < 12000;       // a team sees an enemy only near one of its own
        for (int k : {0, 1}) if (u.seen[k]) u.last[k] = u.p, u.last_t[k] = g_t;
        if (u.alive) u.samples++, u.near_foe += near_ < 9000; }
    if (ailog() && g_elapsed / 30000 != g_mark) { g_mark = g_elapsed / 30000; int lv[2] = {}, de[2] = {}, en[2] = {}, go[2] = {}; for (auto& q : U) if (!q.second.real) { int s = side(q.second.camp); lv[s] += q.second.lvl; de[s] += q.second.deaths; en[s] += q.second.energy; } for (int i = 0; i < g_goals; i++) if (GO[i].alive) go[side(GO[i].camp)]++;
        LOG("[match] %d:%02d score %d-%d levels %d-%d lost %d-%d energy %d-%d goals %d-%d\n", g_elapsed / 60000, g_elapsed / 1000 % 60, g_score[0], g_score[1], lv[0], lv[1], de[0], de[1], en[0], en[1], go[0], go[1]); }
    if (!g_goals) { static const int TAG[2][5] = {{50039, 50040, 50037, 50038, 50036}, {50020, 50021, 50018, 50019, 50017}}; for (int s = 0; s < 2; s++) for (int i = 0; i < 5; i++) { Goal q; q.id = I(f_2980960, ag, TAG[s][i]); q.camp = s ? g_camp2 : 103 - g_camp2; q.base = i == 4; q.p = where(c, q.id); if (q.id > 0 && q.p.ok) GO[g_goals++] = q; }
        LOG("[ai] %d goals, camp2 %d\n", g_goals, g_camp2); if (!g_goals) g_goals = -1; }
    for (int i = 0; i < g_goals; i++) if (GO[i].alive) GO[i].alive = I(f_2966ee0, ag, GO[i].id) == 1;
    int bag_now[2] = {}; for (auto& q : U) if (q.second.alive) bag_now[side(q.second.camp)] += q.second.energy;
    std::map<int, bool> bwas; for (auto& q : B) bwas[q.first] = q.second.alive;
    for (auto& q : B) q.second.alive = false;
    for (int a : ASK) { int id = I(f_2966750, ag, a); if (id <= 0 || U.count(id)) continue; Boss& b = B[id]; if (!b.id) { b.first = g_elapsed; LOG("[ai] objective %d (search %d, unit %d) at %d:%02d\n", id, a, I(f_296b3c0, ag, id), g_elapsed / 60000, g_elapsed / 1000 % 60); } b.id = id; b.kind = a; b.alive = true; b.p = where(c, id); b.hp = I(f_2967290, ag, id); }
    for (auto& q : B) if (bwas[q.first] && !q.second.alive && g_elapsed > 480500) { int up0 = bag_now[0] - g_bag[0], up1 = bag_now[1] - g_bag[1]; if (std::max(up0, up1) >= 25) { g_cap = up1 > up0; g_cap_t = g_t; LOG("[cap] %d:%02d final objective to side %d (bags %+d %+d)\n", g_elapsed / 60000, g_elapsed / 1000 % 60, 51 + g_cap, up0, up1); } }
    g_bag[0] = bag_now[0]; g_bag[1] = bag_now[1];
    if (ailog()) for (auto& q : B) { Boss& b = q.second; static std::map<int, int> at; bool fell = bwas[q.first] && !b.alive; if (!b.alive && !fell) continue; int n[2] = {}, hp[2] = {}, al[2] = {}, bag[2] = {};
        for (auto& w : U) { const Unit& u = w.second; int s = side(u.camp); if (!u.alive) continue; al[s]++; bag[s] += u.energy; if (dist(u.p, b.p) < 13000) n[s]++, hp[s] += u.hp / 100; }
        if (!fell && (g_t - at[q.first] < 3000 || (b.kind != 18000003 && !n[0] && !n[1]))) continue; at[q.first] = g_t;
        LOG("[boss] %d:%02d.%d kind %d %s hp %d at %d,%d there %d-%d their hp %d-%d alive %d-%d bag %d-%d score %d-%d\n", g_elapsed / 60000, g_elapsed / 1000 % 60, g_elapsed / 100 % 10, b.kind, fell ? "FELL" : "up", b.hp / 100, b.p.x, b.p.z, n[0], n[1], n[0] ? hp[0] / n[0] : 0, n[1] ? hp[1] / n[1] : 0, al[0], al[1], bag[0], bag[1], g_score[0], g_score[1]); }
}
// ---- what the bots remember about the player (ai-memory.txt, on this PC only). Used when exactly one person plays: with friends every PC would need the same file.
struct Memory { int matches = 0, wins = 0, aggression = 25, top = 50, objectives = 50, load = 15, caught = 0; std::map<int, int> hero; } ; static Memory g_mem; static bool g_mem_on, g_mem_saved; static int g_top_n, g_bot_n, g_obj_n, g_obj_all, g_load_sum, g_load_n, g_last_energy;
static bool learning() { extern bool pc_settings_learning(); return pc_settings_learning(); }
// the team plays below: on unless switched off (F10 > Bots). Against equal bots without them they win 3 of 4 matches (docs/AI.md). Alone only: with friends every PC must decide alike.
static bool g_plays, g_assist; extern bool pc_settings_plays(), pc_settings_assist();
static void recall() {
    { int h = 0; for (auto& q : U) h += q.second.human; static const char* e = getenv("UN_AI_PLAYS"); g_plays = e ? *e == '1' : h == 1 && pc_settings_plays(); static const char* a = getenv("UN_AI_ASSIST"); g_assist = a ? *a == '1' : h == 1 && pc_settings_assist(); memcpy(SKILL, h == 1 ? g_file : BUILT_IN, sizeof SKILL); LOG("[ai] team plays %s, hidden help %s\n", g_plays ? "on" : "off", g_assist ? "on" : "off"); }
    g_mem = {}; g_mem_on = g_mem_saved = false; g_top_n = g_bot_n = g_obj_n = g_obj_all = g_load_sum = g_load_n = g_last_energy = 0; int humans = 0; for (auto& q : U) humans += q.second.human; if (humans != 1 || !learning()) return; g_mem_on = true;
    const char* f = getenv("UN_AI_MEMORY"); FILE* i = f ? fopen(f, "r") : nullptr; if (!i) return; char k[40]; int v; char l[120]; while (fgets(l, sizeof l, i)) if (sscanf(l, "%39[a-z_.0-9] = %d", k, &v) == 2) { if (!strncmp(k, "hero.", 5)) g_mem.hero[atoi(k + 5)] = v; else if (!strcmp(k, "matches")) g_mem.matches = v; else if (!strcmp(k, "wins")) g_mem.wins = v; else if (!strcmp(k, "fights_often")) g_mem.aggression = v; else if (!strcmp(k, "top_path")) g_mem.top = v; else if (!strcmp(k, "at_objectives")) g_mem.objectives = v; else if (!strcmp(k, "scores_with")) g_mem.load = v; else if (!strcmp(k, "caught_alone")) g_mem.caught = v; }
    fclose(i); LOG("[mem] %d matches, fights %d%%, top path %d%%, objectives %d%%, scores with %d\n", g_mem.matches, g_mem.aggression, g_mem.top, g_mem.objectives, g_mem.load);
}
static void watch() {                        // the player as both teams could see them, four times a second
    if (!g_mem_on) return; const Unit* h = nullptr; for (auto& q : U) if (q.second.human) h = &q.second; if (!h) return;
    if (h->alive && g_elapsed > 25000 && g_elapsed < 150000) { int best = -1, bd = 1 << 28; for (int i = 0; i < g_goals; i++) if (!GO[i].base && dist(h->p, GO[i].p) < bd) bd = dist(h->p, GO[i].p), best = i; if (best >= 0 && bd < 16000) (GO[best].p.z > 0 ? g_top_n : g_bot_n)++; }
    for (auto& q : B) if (q.second.alive && h->alive && g_elapsed > 180000) { g_obj_all++; g_obj_n += dist(h->p, q.second.p) < 14000; }
    if (h->alive && h->energy == 0 && g_last_energy > 0) g_load_sum += g_last_energy, g_load_n++; g_last_energy = h->alive ? h->energy : 0;
}
static void remember() {
    if (!g_mem_on || g_mem_saved) return; g_mem_saved = true; const Unit* h = nullptr; for (auto& q : U) if (q.second.human) h = &q.second; const char* f = getenv("UN_AI_MEMORY"); if (!h || !f || h->samples < 300) return;
    int moved = g_top_n + g_bot_n; Memory m = g_mem; int w = m.matches < 4 ? 50 : 20; auto mix = [&](int& a, int now) { a = m.matches ? (a * (100 - w) + now * w) / 100 : now; };       // (recent matches count more)
    mix(m.aggression, h->near_foe * 100 / h->samples); if (moved > 20) mix(m.top, g_top_n * 100 / moved); if (g_obj_all > 40) mix(m.objectives, g_obj_n * 100 / g_obj_all); if (g_load_n) mix(m.load, g_load_sum / g_load_n); mix(m.caught, h->caught * 100);
    for (auto& q : m.hero) q.second = q.second * 80 / 100; m.hero[h->hero] += 20; if (!m.matches) m.hero[h->hero] = 100; for (auto it = m.hero.begin(); it != m.hero.end();) it = it->second < 3 ? m.hero.erase(it) : std::next(it);
    m.matches++; int s = side(h->camp); m.wins += g_score[s] > g_score[!s];
    if (FILE* o = fopen(f, "w")) { fprintf(o, "matches = %d\nwins = %d\nfights_often = %d\ntop_path = %d\nat_objectives = %d\nscores_with = %d\ncaught_alone = %d\n", m.matches, m.wins, m.aggression, m.top, m.objectives, m.load, m.caught); for (auto& q : m.hero) fprintf(o, "hero.%d = %d\n", q.first, q.second); fclose(o); LOG("[mem] saved\n"); }
}
// tests: which plays are left out (by reason number) and which camp plays them. UN_AI_PLAN names a file "skip 4,5" / "only 51", read again at every match, so one start can play many mixes.
static unsigned g_skip[2]; static int g_only, g_actor_camp, g_actor_style, g_actor_n, g_proxy; static const char* const STYLES[] = {"plain", "fighter", "farmer", "objective"};
static bool play(int why, int camp) { return !(g_skip[side(camp)] >> why & 1); }
static void test_plan() {
    auto mask = [](const char* e) { unsigned m = 0; for (; e && *e;) { m |= 1u << (atoi(e) & 31); e = strchr(e, ','); if (e) e++; } return m; };
    const char* k = getenv("UN_AI_SKIP"); g_skip[0] = g_skip[1] = mask(k && *k ? k : "3,4,5,6,7,10,11,12,14,15,16,19,20,21,23,24,25"); g_actor_camp = g_actor_style = g_actor_n = g_proxy = 0; const char* o = getenv("UN_AI_ONLY"); g_only = o ? atoi(o) : 0;     // as shipped: the set that won 30 of 40 test matches (docs/AI.md); 31 plays them all
    const char* f = getenv("UN_AI_PLAN"); FILE* i = f ? fopen(f, "r") : nullptr; if (!i) return; char l[200], w[16], v[160]; while (fgets(l, sizeof l, i)) if (sscanf(l, "%15s %159s", w, v) == 2) { if (!strcmp(w, "skip")) g_skip[0] = g_skip[1] = mask(v); else if (!strcmp(w, "skip51")) g_skip[0] = mask(v); else if (!strcmp(w, "skip52")) g_skip[1] = mask(v);
        else if (!strcmp(w, "actor")) sscanf(v, "%d,%d,%d", &g_actor_camp, &g_actor_style, &g_actor_n); else if (!strcmp(w, "only")) g_only = atoi(v); } fclose(i); LOG("[plan] skip %x %x only %d actor %d,%d,%d\n", g_skip[0], g_skip[1], g_only, g_actor_camp, g_actor_style, g_actor_n);
}
// ---- the player's style: what this match has shown so far on top of what is remembered (F10 > Bots says how much that counts). Compared with
//      the other nine, so it means the same in a wild match and a quiet one. The plays 19 to 25 in think() answer it, for both teams alike.
struct Style { bool ready = false, fighter = false, farmer = false, caught = false, ahead = false, behind = false; int fight = 0, usual = 0, load = 0; };
static Style g_style; extern int pc_settings_memory();
static void style() {
    g_style = {}; const Unit* h = nullptr; for (auto& q : U) if (q.second.human) h = &q.second; if (!h || !g_mem_on) return;
    int n = 0, sum = 0, lv = 0, nl = 0, de = 0; for (auto& q : U) { const Unit& u = q.second; if (u.id == h->id || afk(u) || u.samples < 40) continue; sum += u.near_foe * 100 / u.samples; n++; if (u.camp != h->camp) lv += u.lvl, de += u.deaths, nl++; } if (!n || !nl) return;
    static const char* e = getenv("UN_AI_HISTORY"); static const int WEIGHT[4] = {0, 240, 720, 1800}; int w = WEIGHT[std::clamp(e ? atoi(e) : pc_settings_memory(), 0, 3)] * std::min(g_mem.matches, 4) / 4;      // (in quarter seconds: 1, 3 or 7.5 minutes' worth of watching)
    Style& s = g_style; s.usual = sum / n; s.fight = (g_mem.aggression * w + s.usual * 160 + h->near_foe * 100) / (w + 160 + h->samples); s.ready = h->samples + w > 240;
    s.fighter = s.ready && s.fight * 100 > s.usual * 125; s.farmer = s.ready && s.fight * 100 < s.usual * 70; s.caught = h->caught * 100 + g_mem.caught * w / 1800 >= 200;
    s.load = g_load_n || w ? (g_load_sum * 720 + g_mem.load * w * 3) / std::max(1, g_load_n * 720 + w * 3) : 15; s.ahead = h->lvl * nl >= lv + nl && g_elapsed > 90000; s.behind = g_elapsed > 90000 && (h->lvl * nl <= lv - 3 * nl / 2 || h->deaths * nl >= de + 2 * nl);
    if (ailog()) { static int mark; int k = g_elapsed / 30000; if (k != mark) { mark = k; LOG("[style] %d:%02d player %d camp %d: fights %d%% (others %d%%)%s%s%s%s%s caught %d load %d lvl %d deaths %d\n", g_elapsed / 60000, g_elapsed / 1000 % 60, h->id, h->camp, s.fight, s.usual, s.fighter ? " FIGHTER" : "", s.farmer ? " FARMER" : "", s.caught ? " CAUGHT" : "", s.ahead ? " AHEAD" : "", s.behind ? " BEHIND" : "", h->caught, s.load, h->lvl, h->deaths); } }
}
struct Near { int ally = 0, foe = 0, na = 0, nf = 0, closest = 1 << 28, foe_id = 0; };
static Near around(const Unit& me, const Pos& p, int r, int predict) {
    Near n; int s = side(me.camp);
    for (auto& q : U) { const Unit& u = q.second; if (!u.alive || afk(u)) continue; Pos w = u.p; if (u.camp != me.camp) { if (g_t - u.last_t[s] > 4000) continue; w = u.last[s]; if (u.seen[s] && predict) w.x += (int)((long long)u.vx * predict / 1000), w.z += (int)((long long)u.vz * predict / 1000); }
        int d = dist(w, p); if (u.camp != me.camp && d < n.closest) n.closest = d, n.foe_id = u.id; if (d > r) continue; if (u.camp == me.camp) n.ally += power(u), n.na++; else n.foe += power(u), n.nf++; }
    return n;
}
static void think(Ctx* c, u64 ag, Unit& me) {
    const Skill& k = SKILL[me.rank]; int s = side(me.camp); Job best = J_NONE; int bv = 0, target = 0, hold = k.think + 250, why = 0; Pos at; (void)c;
    auto offer = [&](Job j, int v, int t, Pos p, int h, int w) { if (j == me.job && t == me.target && me.job) v += 8; if (v > bv && g_plays && play(w, me.camp)) best = j, bv = v, target = t, at = p, hold = h, why = w; };
    auto busy = [&](Job j, int t, int w) { int n = 0; for (auto& q : U) if (q.second.id != me.id && !q.second.human && q.second.camp == me.camp && q.second.alive && q.second.job == j && q.second.until > g_t && (!t || q.second.target == t) && (!w || q.second.why == w)) n++; return n; };
    Near here = around(me, me.p, 9000, k.predict); int lim = std::max(1, I(f_2967a90, ag, me.id)), lead = g_score[s] - g_score[!s], alive[2] = {}; for (auto& q : U) if (q.second.alive && !afk(q.second)) alive[side(q.second.camp)]++;
    const Unit* man = nullptr; for (auto& q : U) if (q.second.human && q.second.camp == me.camp) { man = &q.second; break; }
    const Unit* foe_man = nullptr; for (auto& q : U) if (q.second.human && q.second.camp != me.camp) foe_man = &q.second;
    auto ok = [&](int salt) { return chance(me.id, salt) >= k.miss; };
    // 1. survival is left to the bot's own brain, which knows its skills; only the player's retreat call breaks off a fight from up here
    if (k.odds && here.nf && here.closest < 5000 && here.na >= here.nf + 1 && here.ally * 10 >= here.foe * 18 && me.hp > 6000 && ok(7)) offer(J_FIGHT, 58, here.foe_id, {}, 1500, 12);
    // 2. an undefended goal while holding a good load
    if (me.energy * 100 >= lim * 45 && me.energy > 0) for (int i = 0; i < g_goals; i++) if (GO[i].alive && GO[i].camp != me.camp) { int d = dist(me.p, GO[i].p); Near g = around(me, GO[i].p, 9000, k.predict); if (d < 30000 && (!g.nf || g.ally > g.foe * 13 / 10) && ok(3)) offer(J_SCORE, 62 + me.energy * 15 / lim + (g_elapsed > 480000 ? 14 : 0) - d / 3000, GO[i].id, GO[i].p, 4000, 3); }
    // ... and in the last two minutes every point counts double: nothing may be left in the bag when the clock runs out
    if (k.finale && me.energy > 0 && g_elapsed > 480000) for (int i = 0; i < g_goals; i++) if (GO[i].alive && GO[i].camp != me.camp) { int d = dist(me.p, GO[i].p), left = 600000 - g_elapsed, need = d / 5 + 4000 + me.energy * 60; Near g = around(me, GO[i].p, 8000, 0); if (left < need + 22000) offer(J_SCORE, 90 - d / 4000, GO[i].id, GO[i].p, 6000, 10); else if (me.energy * 100 >= lim * 20 && g.foe <= g.ally + power(me)) offer(J_SCORE, 80 - d / 2500, GO[i].id, GO[i].p, 5000, 10); }
    // 3. our goal is under attack
    if (k.defend) for (int i = 0; i < g_goals; i++) if (GO[i].alive && GO[i].camp == me.camp) { int load = 0, nf = 0; for (auto& q : U) if (q.second.alive && q.second.camp != me.camp && g_t - q.second.last_t[s] < 3000 && dist(q.second.last[s], GO[i].p) < 6500 && q.second.energy >= 5) load += q.second.energy, nf++;
        int d = dist(me.p, GO[i].p); if (nf && d < k.sight && busy(J_GATHER, GO[i].id, 4) < nf && ok(4)) { Near g = around(me, GO[i].p, 9000, 0); if (g.ally + power(me) >= g.foe * 7 / 10 || !k.odds) offer(J_GATHER, 36 + std::min(34, load) + (GO[i].base ? 8 : 0) - d / 2000, GO[i].id, GO[i].p, 4000, 4); } }
    // 4. objectives: fight for one when the numbers allow it, be early when the spot is known, trade it for goals when they do not
    if (k.objective) for (auto& q : B) { Boss& b = q.second; if (!b.p.ok) continue; bool finale = g_elapsed >= 480000; if (!b.alive) continue;
        int d = dist(me.p, b.p); Near g = around(me, b.p, 13000, k.predict); int mine = g.ally + (d > 13000 ? power(me) : 0); for (auto& z : U) if (z.second.alive && z.second.camp != me.camp && g_t - z.second.last_t[s] > 4000) g.foe += power(z.second) / 2; for (auto& z : U) if (z.second.id != me.id && z.second.camp == me.camp && z.second.alive && z.second.job == J_ATTACK && z.second.target == b.id && z.second.until > g_t && dist(z.second.p, b.p) > 13000) mine += power(z.second) * 2 / 3; int v = finale ? 78 : 58; v += (10000 - b.hp) / 1000; if (man && dist(man->p, b.p) < 14000) v += 8;
        if (d < k.sight && me.hp >= 4500 && ok(5)) { if (k.finale && finale && lead > 100) offer(J_GATHER, v - 8, b.id, b.p, 4000, 6);     // ahead: hold the pit, do not open it
            else if (g.foe * 100 <= mine * 115 && alive[s] >= alive[!s] - 1) offer(J_ATTACK, v - d / 4000, b.id, b.p, 4500, 5);
            else if (k.trade && g.nf >= 3 && me.energy * 100 >= lim * 25) for (int i = 0; i < g_goals; i++) if (GO[i].alive && GO[i].camp != me.camp && dist(GO[i].p, b.p) > 18000) offer(J_SCORE, v + 4, GO[i].id, GO[i].p, 5000, 7); } }
    // 5. a teammate in a fight that our arrival can turn; a player who plays aggressively gets backed up sooner
    if (here.nf == 0) for (auto& q : U) { const Unit& a = q.second; if (a.id == me.id || a.camp != me.camp || !a.alive) continue; Near g = around(me, a.p, 9000, 0); int d = dist(me.p, a.p); if (!g.nf || d < 6000 || d > std::min(16000, k.sight / 2) || a.hp < 3000 || !ok(6)) continue;
        bool turn = g.foe * 100 <= (g.ally + power(me)) * 125, need = g.foe * 100 > g.ally * 85; int v = 40 + (need ? 12 : 0) - d / 1500; if (a.human) { int aggr = a.samples > 80 ? a.near_foe * 100 / a.samples : 25; v += 8 + std::min(14, aggr / 4) - std::min(12, a.deaths * 3); }
        if (turn && need && k.rotate && busy(J_GATHER, a.id, 8) < 1) offer(J_GATHER, v, a.id, a.p, 4000, 8); }
    // 6. prepared for the player (Veteran and up): press their path early, meet a fighter in pairs, guard the goal when their usual load is coming
    if (g_mem_on && g_mem.matches >= 2 && me.rank >= 3 && foe_man && here.nf == 0) {
        if (g_elapsed > 60000 && g_elapsed < 150000 && (g_mem.top > 65 || g_mem.top < 35) && me.lvl >= 4) for (int i = 0; i < g_goals; i++) if (GO[i].alive && GO[i].camp != me.camp && !GO[i].base && (GO[i].p.z > 0) == (g_mem.top > 50)) { int n = 0; for (auto& q : U) n += q.second.alive && q.second.camp == me.camp && dist(q.second.p, GO[i].p) < 16000; int want = g_mem.aggression > 40 ? 3 : 2; if (n < want && busy(J_GATHER, 0, 11) < 1 && dist(me.p, GO[i].p) < k.sight && ok(8)) { offer(J_GATHER, 47, GO[i].id, GO[i].p, 5000, 11); break; } }
        if (foe_man->alive && g_t - foe_man->last_t[s] < 3000 && foe_man->energy >= std::max(8, g_mem.load * 8 / 10)) for (int i = 0; i < g_goals; i++) if (GO[i].alive && GO[i].camp == me.camp && dist(foe_man->last[s], GO[i].p) < 16000 && dist(me.p, GO[i].p) < k.sight / 2 && busy(J_GATHER, GO[i].id, 11) < 2) offer(J_GATHER, 55, GO[i].id, GO[i].p, 4000, 11); }
    // 6b. the player's style in this match (style()): their team plays along with it, the other team against it. Not in the last stretch, where 7. counts.
    if (g_style.ready && me.rank >= 3 && here.nf == 0 && me.hp >= 4500 && g_elapsed < 440000) {
        auto helpers = [&](int w) { return busy(J_GATHER, 0, w) + busy(J_ATTACK, 0, w) + busy(J_SCORE, 0, w); };
        if (man && man->alive && !afk(*man)) { int d = dist(me.p, man->p); Near g = around(me, man->p, 10000, 0); int with = g.ally + (d > 10000 ? power(me) : 0);
            // 19. a fighter is in a fight that two more can win; one who keeps getting caught is only followed into clear wins
            if (g_style.fighter && g.nf && d > 5000 && d < 20000 && man->hp > 3500 && g.foe * 100 <= with * (g_style.caught ? 90 : 115) && helpers(19) < 2) offer(J_GATHER, 60 - d / 1500, man->id, man->p, 3000, 19);
            // 20. one who farms or has fallen behind is not left alone against a gank
            if ((g_style.farmer || g_style.behind) && g.nf >= g.na && g.nf && d > 5000 && d < 26000 && g.foe * 100 <= with * 130 && helpers(20) < 1) offer(J_GATHER, 58 - d / 2500, man->id, man->p, 3500, 20);
            // 21. one who is winning gets a partner at the goal they press
            if (g_style.ahead) for (int i = 0; i < g_goals; i++) if (GO[i].alive && GO[i].camp != me.camp && dist(man->p, GO[i].p) < 13000 && g.foe * 100 <= with * 90 && d < 30000 && helpers(21) < 1) { if (me.energy * 100 >= lim * 30) offer(J_SCORE, 58 - d / 2500, GO[i].id, GO[i].p, 4000, 21); else if (d > 6000) offer(J_GATHER, 50 - d / 2500, man->id, man->p, 3500, 21); }
            // 23. the player goes for an objective: the two nearest come along when it can be held
            for (auto& q : B) { const Boss& b = q.second; if (!b.alive || !b.p.ok || dist(man->p, b.p) > 11000) continue; Near e = around(me, b.p, 12000, 0); int db = dist(me.p, b.p); if (db < 26000 && e.foe * 100 <= (e.ally + (db > 12000 ? power(me) : 0)) * 110 && helpers(23) < 2) offer(J_ATTACK, 62 - db / 2500, b.id, b.p, 3500, 23); } }
        if (foe_man && foe_man->alive && !afk(*foe_man) && g_t - foe_man->last_t[s] < 1500) { const Pos& h = foe_man->last[s]; int d = dist(me.p, h), pals = 0, near_pow = 0, theirs = 0; bool home = false; for (auto& q : U) { const Unit& u = q.second; if (!u.alive || afk(u) || u.id == foe_man->id) continue; if (u.camp == me.camp && dist(u.p, h) < 14000) pals++, near_pow += power(u); else if (u.camp != me.camp && dist(u.last[s], h) < 9000 && g_t - u.last_t[s] < 4000) theirs++; } for (int i = 0; i < g_goals; i++) if (GO[i].alive && GO[i].camp != me.camp && dist(GO[i].p, h) < 6500) home = true;
            // 24. a player who is ahead, fights all the time or gets caught alone is met by two or three at once
            if ((g_style.fighter || g_style.caught || g_style.ahead) && !theirs && !home && pals >= 2 && d < 14000 && near_pow * 10 >= power(*foe_man) * 14 && helpers(24) < 3) offer(J_ATTACK, 59 - d / 2500, foe_man->id, h, 2000, 24);
            // 25. their usual load is on its way to one of our goals
            if (foe_man->energy >= std::max(8, g_style.load * 8 / 10)) for (int i = 0; i < g_goals; i++) if (GO[i].alive && GO[i].camp == me.camp && dist(h, GO[i].p) < 14000 && dist(me.p, GO[i].p) < 20000 && helpers(25) < 1) offer(J_GATHER, 56, GO[i].id, GO[i].p, 3000, 25); }
    }
    // 7. the matches are decided at 8:00: half of all points come after it, most of them from the team that takes the final objective (about 30 energy
    //    for everyone alive, scored double). The game's own bots send two and never contest it. So: the whole team there on time, and against whoever is there.
    if (k.objective && k.finale && g_goals > 0) {
        Pos pit, home; { Pos b0, b1; for (int i = 0; i < g_goals; i++) if (GO[i].base) (GO[i].camp == me.camp ? b0 : b1) = GO[i].p; if (b0.ok && b1.ok) pit = b0, pit.x = (b0.x + b1.x) / 2, pit.z = (b0.z + b1.z) / 2, home = pit, home.x += (b0.x - pit.x) / 8, home.z += (b0.z - pit.z) / 8; }
        const Boss* fin = nullptr; for (auto& q : B) if (q.second.alive && g_elapsed > 480000 && q.second.first > 479000) fin = &q.second;
        auto crew = [&](const Pos& p, int boss, int hp, int w, int v) { int d = dist(me.p, p), mine = power(me), foe = 0; for (auto& q : U) { const Unit& u = q.second; if (!u.alive || u.id == me.id) continue; if (u.camp == me.camp ? dist(u.p, p) < 14000 : g_t - u.last_t[s] < 4000 && dist(u.last[s], p) < 12000) (u.camp == me.camp ? mine : foe) += power(u); }
            if (boss && !(d < 16000 && foe * 10 > mine * 14 && hp > 2500)) offer(J_ATTACK, v, boss, p, 3000, w); else offer(J_GATHER, v, 0, home, 2000, w); };
        if (pit.ok && fin && me.hp >= 3000) {
            int mine = power(me), foe = 0, nm = 1, nf = 0, left = 0; for (auto& q : U) { const Unit& u = q.second; if (!u.alive || u.id == me.id || afk(u)) continue; if (u.camp != me.camp) left++; if (u.camp == me.camp ? dist(u.p, fin->p) < 16000 : g_t - u.last_t[s] < 4000 && dist(u.last[s], fin->p) < 13000) (u.camp == me.camp ? mine : foe) += power(u), (u.camp == me.camp ? nm : nf)++; }
            // fight first, objective second: they come one after another and get worn down by it; we wait beside it, together and unhurt
            if (!play(17, me.camp) || fin->hp <= 2000 || (nf ? mine * 10 >= foe * 11 : g_elapsed > 491000 || left <= nm - 2)) crew(fin->p, fin->id, fin->hp, 13, 96); else offer(J_GATHER, 96, 0, home, 1500, 13); }
        else if (pit.ok && !fin && g_cap < 0 && g_elapsed > 440000 && g_elapsed < 486000 && me.hp >= 4500 && g_elapsed >= 480000 - dist(me.p, home) / 4 - 5000) offer(J_GATHER, 90, 0, home, 2000, 13);
        // it is ours: everybody scores, spread over their goals
        if (g_cap == s && g_t - g_cap_t < 45000 && me.energy > 0) for (int i = 0; i < g_goals; i++) if (GO[i].alive && GO[i].camp != me.camp) offer(J_SCORE, 98 - dist(me.p, GO[i].p) / 4000 - 6 * busy(J_SCORE, GO[i].id, 14), GO[i].id, GO[i].p, 5000, 14);
        // the 3:00 objectives: the three nearest, there as it appears (once seen, its place is known for the next time)
        if (g_elapsed < 460000 && me.hp >= 5000) for (auto& q : B) { const Boss& b = q.second; if (!b.alive || !b.p.ok) continue; int nearer = 0; for (auto& z : U) if (z.second.id != me.id && z.second.alive && !z.second.human && !afk(z.second) && z.second.camp == me.camp && dist(z.second.p, b.p) < dist(me.p, b.p)) nearer++; if (nearer < 3 && dist(me.p, b.p) < 45000) crew(b.p, b.id, b.hp, 15, 60); }
        // the last minute before every goal counts double: fill the bag, score it after 8:00
        if (g_elapsed > 435000 && g_elapsed < 480000 && me.energy < lim && here.nf == 0) offer(J_FARM, 44, 0, {}, 1500, 16);
    }
    if (bv < 40) best = J_NONE;
    if (best != me.job || target != me.target) LOG("[ai] %d:%02d %d %s -> %s (%d, reason %d) hp %d lvl %d energy %d | near %d:%d\n", g_elapsed / 60000, g_elapsed / 1000 % 60, me.id, RANKS[me.rank], JOBS[best], bv, why, me.hp, me.lvl, me.energy, here.na, here.nf);
    // tell a human teammate (the same messages the game's own bots use); one per team every 15 seconds, and never for the same plan twice in a row
    if (man && me.rank > 0 && best != J_NONE && (best != me.job || target != me.target) && g_t >= g_say[s]) { int id = why == 5 || why == 6 || why == 13 ? 20 : why == 4 && bv > 60 ? 62 : 0;
        if (id && (id != g_said[s] || g_t > g_say[s] + 15000)) { g_self = true; call(c, f_2959570, ag, id, 10000); g_self = false; g_say[s] = g_t + 15000; g_said[s] = id; LOG("[say] %d:%02d bot %d message %d (%s)\n", g_elapsed / 60000, g_elapsed / 1000 % 60, me.id, id, JOBS[best]); } }
    me.job = best; me.target = target; me.at = at; me.why = why; me.until = g_t + hold; me.next = g_t + k.think;
}
static Order plan(int type, int id, int p1, int p2, int from) {
    Order o; o.from = from; o.target = from; auto set = [&](Job j, int n, int sec) { o.job = j; o.want = n; o.secs = sec; };
    if (type == 2) switch (id) {          // pings on the map
        case 22: o.target = p1 > 0 ? p1 : from; set(J_GATHER, 2, 12); return o;
        case 41: o.target = 0; o.at.x = p1; o.at.z = p2; o.at.ok = true; set(J_GATHER, 2, 12); return o;
        case 26: case 28: case 34: case 37: case 39: set(J_GUARD, 4, 12); return o;
        case 27: case 29: case 31: case 33: case 35: case 38: case 40: case 52: case 114: set(J_PUSH, 4, 15); return o;
        default: if (p1 > 0) { o.target = p1; set(J_ATTACK, 4, 25); } return o; }
    switch (id) {                         // the quick chat wheel
        case 15: case 85: case 66: set(J_GATHER, 2, 12); break;
        case 16: case 17: case 18: set(J_GATHER, 1, 15); break;
        case 20: case 71: case 75: case 63: case 74: set(J_GATHER, 4, 12); break;
        case 21: case 82: case 83: set(J_FLEE, 4, 6); break;
        case 62: case 79: set(J_GUARD, 4, 15); break;
        case 19: case 70: case 78: set(J_PUSH, 4, 18); break;
        case 67: case 69: case 81: set(J_SCORE, 4, 18); break;
        case 68: case 73: case 80: set(J_FARM, 4, 10); break; }
    return o;
}
HOOK(2da0650) { g_human = true; o_2da0650(c); g_human = false; }   // a player's callout, the same frame on every PC
HOOK(2da27f0) {
    int type = (int)c->x[1], from = (int)c->x[3], id = (int)c->x[4], p1 = (int)c->x[5], p2 = (int)c->x[6]; bool human = g_human; if (human) LOG("[ping] player type %d trigger %d from %d id %d params %d %d\n", type, (int)c->x[2], from, id, p1, p2);
    o_2da27f0(c); if (!human || g_self) return; u64 x0 = c->x[0]; std::lock_guard<std::recursive_mutex> l(g_m); int me = 0; seats(c, [&](int e, int obj) { if (obj == from) me = e; }); auto it = U.find(me);
    if (it != U.end() && it->second.human) { Order o = plan(type, id, p1, p2, me); if (o.job) { if (o.target > 0) o.at = where(c, o.target); o.start = g_t; int far = 0, n = 0; std::vector<int> ds;
        for (auto& q : U) if (q.second.camp == it->second.camp && !q.second.human && q.second.alive) ds.push_back(dist(q.second.p, o.at)); std::sort(ds.begin(), ds.end()); for (int d : ds) if (n++ < o.want && d < 1 << 27) far = d;
        o.until = g_t + o.secs * 1000 + (o.job == J_GATHER || o.job == J_ATTACK ? std::min(20000, far / 5) : 0); g_ord[side(it->second.camp)] = o;      // (they run about 5 m a second: time to get there, then the order itself)
        LOG("[order] %s from %d: target %d at %d,%d, %d helpers, %d s\n", JOBS[o.job], me, o.target, o.at.x, o.at.z, o.want, (o.until - g_t) / 1000); } }
    c->x[0] = x0;
}
// a callout against what the bot is doing: survival first, then a critical fight, then the player, then its own plans
static void listen(Unit& me) {
    Order& o = g_ord[side(me.camp)]; if (!o.job || g_t > o.until || g_t < o.start + 250) return; const Skill& k = SKILL[me.rank];
    if (me.job == J_FLEE && me.until > g_t && o.job != J_FLEE) return;                                                     // surviving comes first
    if (me.job == J_ATTACK && me.until > g_t && o.job == J_GATHER && o.target != me.target && g_elapsed >= 480000) return;  // the last objective decides the match
    if (me.until > g_t && me.job == J_SCORE && dist(me.p, me.at) < 8000 && o.job != J_FLEE) return;                          // a goal about to be scored
    std::vector<std::pair<int, int>> v; for (auto& q : U) if (q.second.camp == me.camp && !q.second.human && q.second.alive) v.push_back({dist(q.second.p, o.at), q.first}); std::sort(v.begin(), v.end());
    if (!o.picked) { for (int i = 0; i < (int)v.size() && i < o.want; i++) { Unit& u = U[v[i].second]; u32 h = (u32)o.start * 2654435761u ^ (u32)u.id * 40503u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; bool yes = (int)(h % 100) < SKILL[u.rank].obey; u.beat = yes ? -o.start : 0; LOG("[order] bot %d (%s, %d away) %s\n", u.id, RANKS[u.rank], v[i].first, yes ? "goes" : "has other plans"); } o.picked = true; }
    if (me.beat != -o.start) return; (void)k;
    me.job = o.job; me.target = o.target; me.at = o.at; me.why = 9; me.until = std::max(me.until, g_t + 250);
}
// true: this bot was steered on this frame (its own brain rests)
static bool act(Ctx* c, u64 ag, Unit& me) {
    if (me.until <= g_t || !me.job || !me.alive) return false; if (I(f_296a820, ag, me.id) & 1) return false;             // (a goal in progress is never broken off)
    if (me.target > 0) { if (me.job == J_ATTACK && I(f_2966ee0, ag, me.target) != 1) { me.job = J_NONE; return false; } Pos p = where(c, me.target); if (p.ok) me.at = p; }
    int d = dist(me.p, me.at); Near n = around(me, me.p, 7000, 0); bool beat = g_t % 500 < 70;
    auto go = [&](int to) { call(c, f_2975ba0, ag); if (to > 0) return I(f_295d560, ag, to); return I(f_295d1c0, ag, (u64)(u32)me.at.x | (u64)(u32)me.p.y << 32, (u64)(u32)me.at.z); };
    auto mind = [&](int ps, int old, int ms) { if (!beat) return; if (me.pro) { int s = I(f_2951500, ag, 0); if (s != ps && s != 6) call(c, f_2951640, ag, 0, ps, 0, 0); call(c, f_2952940, ag, ps, ms); } else { int s = I(f_2953150, ag, 0), w = *(int*)(ag + old); if (s != w && s != *(int*)(ag + 0xf4)) call(c, f_2983e30, ag, 0, w); call(c, f_2982360, ag, w, ms); } };
    switch (me.job) {
    case J_FLEE: mind(4, 0x98, 800); if (n.nf && n.closest < 9000) return false;                                   // (its own escape: skills, dashes, dodging)
        { int to = 0, bd = 1 << 28; for (int i = 0; i < g_goals; i++) if (GO[i].alive && GO[i].camp == me.camp) { int a = dist(me.p, GO[i].p), foe = 1 << 28; for (auto& q : U) if (q.second.camp != me.camp && q.second.alive) foe = std::min(foe, dist(q.second.p, GO[i].p)); if (foe < a) a += 30000; if (a < bd) bd = a, to = GO[i].id; }   // then to our nearest goal that no foe reaches first: it heals
        if (to <= 0 || bd < 2000) return false; go(to); return true; }
    case J_GATHER: if (me.why == 13 && !n.nf && d < 2500 && me.hp > 4500) { call(c, f_2975ba0, ag); return true; }                // (waiting beside the pit: no wandering off)
        if (d < 3500 || n.nf || me.hp < 2500) return false; go(me.target); return true;                   // (a foe close by: the fighting is up to its own brain)
    case J_ATTACK: if (me.hp < 2500) return false;
        if (me.why == 24) { if (me.hp < 3500 || n.ally * 10 < n.foe * 9) { me.job = J_NONE; return false; } if (d > 8000) { go(me.target); return true; } call(c, f_2975ba0, ag); call(c, f_297a9b0, ag, me.target, 1); return true; }
        if (me.why == 13 || me.why == 15 || me.why == 23) {                                                                          // a crew: direct commands, since the bots' own brains only join in when it was their idea
            int focus = 0, low = 1 << 28, bhp = B.count(me.target) ? B[me.target].hp : 10000; for (auto& q : U) { const Unit& u = q.second; if (u.alive && u.camp != me.camp && !afk(u) && u.seen[side(me.camp)] && (dist(u.p, me.p) < 7500 || (me.why == 13 && play(17, me.camp) && dist(u.p, me.at) < 12000 && dist(u.p, me.p) < 16000)) && u.hp * (100 + 14 * u.lvl) / 100 < low) low = u.hp * (100 + 14 * u.lvl) / 100, focus = u.id; }
            if (focus && (bhp > 1500 || d > 7000)) { if (n.ally * 10 < n.foe * 8 || me.hp < 3500) return false; if (!play(18, me.camp)) { if (dist(U[focus].p, me.p) < 7000) { mind(3, 0xf8, 800); return false; } go(focus); return true; } call(c, f_2975ba0, ag); call(c, f_297a9b0, ag, focus, 1); return true; }   // together on the weakest; losing or hurt: its own brain gets it out
            if (d > 9000) { go(me.target); return true; } call(c, f_2975ba0, ag); call(c, f_297a9b0, ag, me.target, 1); return true; }
        if (n.nf) { if (n.ally * 10 >= n.foe * 9) mind(3, 0xf8, 800); return false; } if (d > 9000) { go(me.target); return true; } if (me.why == 9) { call(c, f_2975ba0, ag); call(c, f_297a9b0, ag, me.target, 1); return true; } mind(8, 0xa8, 800); return false;
    case J_SCORE: if (me.energy > 0) { if (d > 12000 && !n.nf) { go(me.target); return true; } mind(6, 0xf4, 800); } else mind(10, 0x118, 800); return false;
    case J_PUSH: if (!n.nf) mind(10, 0x118, 800); return false;
    case J_GUARD: if (!n.nf) mind(11, 0xb0, 800); return false;
    case J_FARM: if (!n.nf) mind(2, 0xac, 800); return false;
    case J_FIGHT: if (me.hp < 4000 || !n.nf) { me.job = J_NONE; return false; } mind(3, 0xf8, 800); return false;
    default: return false; }
}
// Tests ("actor camp,style,seat" in the UN_AI_PLAN file): one bot stands in for the player. The others treat it as the player (style(), callouts,
// the plays 19 to 25), and it plays one-sidedly like a certain kind of person. The real, idle player counts as an idle bot meanwhile.
static bool actor(Ctx* c, u64 ag, Unit& me) {
    if (g_actor_style == 1) { int foe = 0, bd = 18000; for (auto& q : U) { const Unit& u = q.second; if (u.camp != me.camp && u.alive && !afk(u) && u.seen[side(me.camp)] && dist(u.p, me.p) < bd) bd = dist(u.p, me.p), foe = u.id; } if (!foe || me.hp < 3000 || I(f_296a820, ag, me.id) & 1) return false; call(c, f_2975ba0, ag); call(c, f_297a9b0, ag, foe, 1); return true; }
    Job j = J_NONE; int target = 0; Near n = around(me, me.p, 9000, 0);
    if (g_actor_style == 2 && g_elapsed < 440000) j = n.nf && n.foe * 10 >= n.ally * 8 ? J_FLEE : J_FARM;
    if (g_actor_style == 3) for (auto& q : B) if (q.second.alive && q.second.p.ok) j = J_ATTACK, target = q.first, me.at = q.second.p;
    if (!j) { me.job = J_NONE; return false; } me.job = j; me.target = target; me.why = j == J_ATTACK ? 9 : 0; me.until = g_t + 300; return act(c, ag, me);
}
static void cast_actor(int idle) {
    if (!g_actor_camp || g_proxy || g_t < g_start + 22000) return; std::vector<int> v; for (auto& q : U) if (q.second.camp == g_actor_camp && !q.second.real && q.first != idle) v.push_back(q.first); if (v.empty()) return;
    g_proxy = v[g_actor_n % v.size()]; for (auto& q : U) q.second.human = q.first == g_proxy; LOG("[actor] bot %d camp %d hero %d plays the player: %s\n", g_proxy, g_actor_camp, U[g_proxy].hero, STYLES[g_actor_style & 3]);
}
// Tests (UN_AI_IDLE): the player stands still, so the other team idles one bot too. Not the last in the list (that could be its
// jungler while the player's team only missed a lane, and side 51 won every rank test): 20 s in, the lane the player's team left
// empty (2-1-2 by each bot's side of the line between the bases) is found and the other team's bot in that lane idles instead.
static int g_idle = 0, g_idle_match = -1;
static int idle_pick(int camp, int t) {
    if (g_idle_match != g_start) { g_idle_match = g_start; g_idle = 0; }
    int last = 0; for (auto& q : U) if (q.second.camp == camp && !q.second.human) last = q.first;
    if (g_idle || t < g_start + 20000 || g_goals <= 0) return g_idle ? g_idle : last;
    Pos b0, b1; for (int i = 0; i < g_goals; i++) if (GO[i].base) (GO[i].camp == camp ? b1 : b0) = GO[i].p;
    const double ax = b1.x - b0.x, az = b1.z - b0.z, len = sqrt(ax * ax + az * az), cx = (b0.x + b1.x) / 2.0, cz = (b0.z + b1.z) / 2.0;
    if (!b0.ok || !b1.ok || len < 1) return g_idle = last;
    auto side = [&](const Pos& p) { return ((p.x - cx) * az - (p.z - cz) * ax) / len; };
    double lane = 0; int nl = 0; for (int i = 0; i < g_goals; i++) if (!GO[i].base) lane += fabs(side(GO[i].p)), nl++;
    lane = nl ? lane / nl : 0; auto zone = [&](const Pos& p) { const double d = side(p); return d > lane / 2 ? 2 : d < -lane / 2 ? 0 : 1; };
    const int want[3] = {2, 1, 2}; int mine[3] = {}, theirs[3] = {}; const int man = man_camp();
    for (auto& q : U) if (!q.second.human && q.second.alive && q.second.p.ok) { if (q.second.camp == man) mine[zone(q.second.p)]++; else if (q.second.camp == camp && q.first != last) theirs[zone(q.second.p)]++; }
    int z = 0; for (int k = 1; k < 3; k++) if (want[k] - mine[k] > want[z] - mine[z]) z = k;
    g_idle = last;
    if (theirs[z] >= want[z]) for (auto& q : U) if (q.second.camp == camp && q.first != last && !q.second.human && q.second.p.ok && zone(q.second.p) == z) { g_idle = q.first; break; }
    static const char* const ZN[3] = {"one side", "middle", "other side"};
    LOG("[ai] idle test: the player's team lacks its %s lane (bots %d-%d-%d); camp %d idles bot %d%s\n", ZN[z], mine[0], mine[1], mine[2], camp, g_idle, g_idle == last ? " (the one idle so far)" : "");
    return g_idle;
}
// Every bot's tree asks BehaviacRunEmptyTick first; "success" skips the tree for this frame.
HOOK(29834d0) {
    u64 ag = c->x[0], comp = ag ? *(u64*)(ag + 0x58) : 0; bool done = false;
    if (comp && *(u64*)(comp + 0x20)) { const char* kn = *(const char**)(*(u64*)ag + 0x10); bool pro = !strcmp(kn, "AgentHeroPro"); static int off = getenv("UN_AI_OFF") ? 1 : 0;
        if (!off && (pro || !strcmp(kn, "AgentHero"))) { std::lock_guard<std::recursive_mutex> l(g_m); knowledge(); int id = *(int*)(*(u64*)(comp + 0x20) + 0x1c), t = I(f_2afa140, 0);
            if (g_t < 0 || t < g_t) { U.clear(); B.clear(); g_goals = 0; g_camp2 = 0; g_ord[0] = g_ord[1] = {}; g_sense = 0; g_start = t; g_cap = -1; g_cap_t = 0; g_bag[0] = g_bag[1] = 0; g_say[0] = g_say[1] = 0; g_said[0] = g_said[1] = 0; g_mark = -1; test_plan(); LOG("[ai] new match, clock %d\n", t); } g_t = t;
            if (t >= g_sense) { bool first = U.empty(); sense(c, ag); g_sense = t + 250; if (first) recall(); watch(); style(); if (g_elapsed > 594000) remember(); if (ailog()) { static int n; int w = g_elapsed / 15000; if (!g_elapsed) n = 0; if (w > 0 && w < 8 && w != n) { n = w; for (auto& q : U) LOG("[lane] %d s: %d camp %d hero %d at %d,%d lvl %d\n", g_elapsed / 1000, q.first, q.second.camp, q.second.hero, q.second.p.x, q.second.p.z, q.second.lvl); } } }
            auto it = U.find(id); if (it != U.end() && !it->second.real) { Unit& me = it->second; if (me.ag != ag) { me.ag = ag; me.pro = pro; LOG("[ai] bot %d camp %d %s %s agent %llx\n", id, me.camp, RANKS[me.rank], pro ? "pro" : "plain", (unsigned long long)ag); }
                static int idle = getenv("UN_AI_IDLE") ? 1 : 0;
                if (idle && me.camp != man_camp() && id == idle_pick(me.camp, t)) { c->x[0] = 1; return; }
                cast_actor(g_idle); if (id == g_proxy) { if (!actor(c, ag, me)) { c->x[0] = ag; c->x[1] = 0; o_29834d0(c); } else c->x[0] = 1; return; }
                if (g_only && me.camp != g_only) { c->x[0] = ag; c->x[1] = 0; o_29834d0(c); return; }
                if (me.alive && t >= me.next && t > g_start + 8000) think(c, ag, me); listen(me); done = act(c, ag, me);
                if (!done && me.alive && t > g_start + 8000) { u32 h = (u32)(t / 400) * 2654435761u ^ (u32)id * 40503u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; done = (int)(h % 100) < SKILL[me.rank].slow; } } } }   // a moment of hesitation: the bot keeps running, but decides and attacks nothing
    if (done) { c->x[0] = 1; return; } c->x[0] = ag; c->x[1] = 0; o_29834d0(c);
}
// The game's own bot brains give themselves strength buffs by the score (easy, normal) and by a level deficit (all): a hidden rubber band.
// Off unless chosen in F10 > Bots, so ranks differ by what they do. With friends always off: every PC must decide alike.
static bool hidden_help(int b) { return (b >= 1000569 && b <= 1000573) || b == 1000580 || b == 1000581 || b == 1000622 || b == 1000623; }
static bool refuse_help(Ctx* c, int buff, int who) { if (!hidden_help(buff)) return false; if (ailog()) { static std::map<int, int> n; if (n[buff]++ < 3) LOG("[help] buff %d for %d %s\n", buff, who, g_assist ? "given" : "left out"); } if (g_assist) return false; c->x[0] = 1; return true; }
HOOK(2975190) { if (!refuse_help(c, (int)c->x[1], 0)) o_2975190(c); }
HOOK(2957a40) { if (!refuse_help(c, (int)c->x[2], (int)c->x[1])) o_2957a40(c); }
// tests: how far the match runs behind the frames that have arrived
G(2ce3dd0)
extern double unite_speed_now(); void unite_heal_tick(Ctx* c);
// [sync] every 10 s: how evenly the match steps move (15 a second, one every 67 ms; the player's Pokemon moves only when a step runs)
static double sync_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static void sync_track(u64 s) {
    if (!s) return;
    static double t0, last_cl, g_cl; static int steps, prev_cl = -1, hist[5];
    double t = sync_ms(); int cl = *(int*)(s + 0x30);
    if (!t0) t0 = last_cl = t;
    if (cl != prev_cl) { double g = t - last_cl; if (prev_cl >= 0 && cl > prev_cl) { g_cl = std::max(g_cl, g); steps += cl - prev_cl; hist[g < 5 ? 0 : g < 40 ? 1 : g < 100 ? 2 : g < 400 ? 3 : 4]++; } prev_cl = cl; last_cl = t; }
    if (t - t0 >= 10000) {
        printf("[sync] %.0f s: %d match steps, longest wait %.0f ms; waits <5 ms %d, 5-40 %d, 40-100 %d, 100-400 %d, 400+ %d\n", (t - t0) / 1000, steps, g_cl, hist[0], hist[1], hist[2], hist[3], hist[4]);
        fflush(stdout); t0 = t; steps = 0; g_cl = 0; memset(hist, 0, sizeof hist);
    }
}
HOOK(2ce3290) {
    sync_track(c->x[1]);
    if (double k = unite_speed_now(); k != 1) { float f = *(float*)&c->v[0] * (float)k; memcpy(&c->v[0], &f, 4); }
    if (ailog()) { static int n; static double sum; u64 s = c->x[1]; sum += *(float*)&c->v[0]; if (s && ++n % 120 == 0) { printf("[sync] client %d newest %d time %d want %.0f ratio %d wait %d delay %d game-sec %.1f\n", *(int*)(s + 0x30), *(int*)(s + 0x38), *(int*)(s + 0x34), *(double*)(s + 0x58), *(int*)(s + 0x60), *(int*)(s + 0xe0), *(int*)(s + 0xdc), sum); fflush(stdout); } }
    o_2ce3290(c); { auto v = c->v[0]; unite_heal_tick(c); c->v[0] = v; }
}
// (with one player the client makes the frames itself)
HOOK(2cdc500) { if (double k = unite_speed_now(); k != 1) { double f = *(double*)&c->v[0] * k; memcpy(&c->v[0], &f, 8); } o_2cdc500(c); }

// Trainer photos: RolePhotoRenderCtrl renders a trainer once into a render texture (the pre-match loading screen's cards,
// the profile card) and reads it back. The renderer skips a draw whose GPU program is not built yet (the frame on screen
// is held instead), but nothing redraws a photo: a jacket or hat whose program was new was left out of it (the head
// floating with no torso or arms). While a photo is taken every draw builds its program first (exec.c g_photo_until,
// as for its one-shot bakes): a few frames of the loading screen take longer instead.
extern "C" uint64_t renderer_present_count(void);
extern "C" volatile uint64_t g_photo_until;   // (exec.c: _Atomic there; an aligned 64-bit store here)
static void photo_window(u64 frames, const char *why) {
    u64 until = renderer_present_count() + frames;
    if (until > g_photo_until) g_photo_until = until;
    static int n;
    if (n++ < 24) { printf("[photo] %s: draws build their programs first until frame %llu\n", why, (unsigned long long)until); fflush(stdout); }
}
HOOK(308ed40) { photo_window(30, "trainer photo started"); o_308ed40(c); }       // RolePhotoRenderCtrl.ProcessRolePhotoRender
HOOK(308fbc0) { photo_window(4, "trainer photo camera"); o_308fbc0(c); }        // RolePhotoRenderCtrl.RenderPipeline_endCameraRendering
HOOK(308f770) { photo_window(2, "trainer photo read back"); o_308f770(c); }     // RolePhotoRenderCtrl.ReadBackToTexture

// Sharper UI text. The game's Text (UGUI) asks the font for glyphs at fontSize x pixelsPerUnit (the field at +0xec, read by
// GetGenerationSettings as the generator's scaleFactor) and divides the mesh by the same field, so while OnPopulateMesh
// runs with the field multiplied, glyphs are rasterized from the game's own font at a higher pixel size and the layout
// is unchanged. The size the game picks is for its 1080p canvas; drawn at 1440p and above, those glyphs are magnified
// (soft). UNITE_TEXT_SCALE (default 2; 1 = the game's own) sets the factor.
static float text_scale() {
    static float k = -1;
    if (k < 0) { const char* e = getenv("UNITE_TEXT_SCALE"); k = e && *e ? (float)atof(e) : 2.0f; if (!(k >= 1 && k <= 4)) k = 1; printf("[text] glyphs rasterized at %.2fx the game's size\n", k); fflush(stdout); }
    return k;
}
static void text_scaled(Ctx* c, void (*o)(Ctx*));
HOOK(6ea1c10) { text_scaled(c, o_6ea1c10); }
// (and the same while the layout measures the text: a box sized to fit (ContentSizeFitter, layout groups) is measured with
// the glyphs it will be filled with, or a line a hair wider at the larger size wraps)
static thread_local int text_in;
static void text_scaled(Ctx* c, void (*o)(Ctx*)) {
    u64 t = c->x[0]; float k = text_scale(); float* ppu = t ? (float*)(t + 0xec) : nullptr; float was = ppu ? *ppu : 0;
    if (k == 1 || !(was > 0 && was < 16)) { o(c); return; }
    *ppu = was * k; text_in++; o(c); text_in--; *ppu = was;
}
// Glyph advances are whole pixels at the rasterized size: at the game's size they round down often enough that a line
// fits its box only by that, and at the larger size the same line wraps. While scaled, a wrapping text's box is 4 % wider,
// its pivot moved so the line stays where it was: left text keeps its left edge, centred its centre, right its right edge.
// (TextGenerationSettings: textAnchor +0x2c, horizontalOverflow +0x44 (0 wrap), generationExtents +0x48, pivot +0x50)
HOOK(6ea18b0) {
    u64 out = c->x[8]; o_6ea18b0(c);
    if (!text_in || !out || *(int*)(out + 0x44) != 0) return;
    float* ext = (float*)(out + 0x48); float* piv = (float*)(out + 0x50); float E = ext[0], p = piv[0];
    if (!(E > 0)) return;
    float E2 = E * 1.04f; int col = *(int*)(out + 0x2c) % 3;
    piv[0] = col == 0 ? p * E / E2 : col == 1 ? 0.5f + (p - 0.5f) * E / E2 : 1 - (1 - p) * E / E2;
    ext[0] = E2;
}
HOOK(6ea27a0) { text_scaled(c, o_6ea27a0); }
HOOK(6ea2930) { text_scaled(c, o_6ea2930); }
