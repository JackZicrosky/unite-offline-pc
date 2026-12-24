// UNITE: who gets the reward of a boss (the Regis, Rayquaza). The game gives it to whoever lands the last hit; here it goes to the team
// that took the larger share of the boss's health. When the boss heals, that much of the damage no longer counts: every trainer's share
// shrinks by the same factor, so the shares always add up to the health the boss is missing right now, and a full heal starts it over.
// Only the match's own numbers are used and only whole numbers: every PC of a match decides the same.
// UN_BOSS_LASTHIT=1: the game's own rule. For tests: UN_BOSS_LOG=1; UN_BOSS_SNIPE=1 lets an enemy land the last hit; UN_BOSS_HEAL=1 heals once.
#include "hle.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <vector>
#define HOOK(x) void o_##x(Ctx* __restrict); void f_##x(Ctx* __restrict c)
#define G(x) void f_##x(Ctx* __restrict);
G(2e77930) G(2e779d0) G(2e878d0) G(2e8b4c0) G(5165ff0) G(5167c80) G(5169110) G(2e923e0)
namespace {
typedef long long i64_;
bool flag(const char* n) { const char* e = getenv(n); return e && *e == '1'; }
bool logging() { static const bool b = flag("UN_BOSS_LOG") || flag("UN_AILOG"); return b; }
template <class... A> u64 call(Ctx* c, void (*f)(Ctx* __restrict), A... a) { u64 v[] = {(u64)a..., 0}; for (size_t i = 0; i <= sizeof...(a); i++) c->x[i] = v[i]; f(c); return c->x[0]; }
struct Keep { Ctx* c; u64 x[31]; Keep(Ctx* k) : c(k) { for (int i = 0; i < 31; i++) x[i] = k->x[i]; } ~Keep() { for (int i = 0; i < 31; i++) c->x[i] = x[i]; } };
u64 entity(Ctx* c, int id) { Keep k(c); const u64 m = call(c, f_2e77930, 0); return m && id > 0 ? call(c, f_2e779d0, m, id, 1, 0) : 0; }
int unit_of(Ctx* c, u64 comp) {    // the unit number in the game's tables (as LAgentBase.GetConfigId reads it)
    if (!comp) return 0; const u64 e = entity(c, *(int*)(comp + 0x1C)), i = e ? *(u64*)(e + 0x30) : 0; return i ? *(int*)(i + 0x140) : 0;
}
bool is_boss(Ctx* c, u64 comp) {          // the units with their pictures in the game's monster table, every map
    const int u = unit_of(c, comp); if (!u) return false;
    static const int K[] = {30001125, 21110009,                                                                             // Rayquaza
        30001133, 20982101, 20982103, 20982104, 21011202, 21011502, 21020001, 21021202, 21030001, 21040001,                 // Registeel
        30001134, 20983101, 20983103, 20983104, 21011203, 21011503, 21021203,                                               // Regice
        30001135, 20981101, 20981105, 20981106, 21011204, 21011504, 21021204,                                               // Regirock
        30001136, 21110003, 21110004, 21110005, 21110006, 21110007, 21110008, 30001142};                                    // Regidrago, Regieleki (not the one marching for a team)
    for (int k : K) if (k == u) return true; return false;
}
int hp(Ctx* c, u64 comp, bool full) {
    Keep k(c); const u64 set = *(u64*)(comp + (full ? 0x70 : 0x78)); if (!set) return 0;
    const u64 v = full ? call(c, f_5167c80, set, 1, 0) : call(c, f_5165ff0, set, 1, 0); return v ? (int)call(c, f_5169110, v, 0) : 0;
}
u64 owner(Ctx* c, int id) {       // the trainer's Pokemon behind an attack (a summoned helper counts for its owner): its property component
    u64 e = entity(c, id); if (!e) return 0;
    { Keep k(c); static thread_local u64 out[2]; out[0] = 0; if ((call(c, f_2e878d0, e, (u64)out, 0) & 1) && out[0]) e = out[0]; }
    return *(u64*)(e + 0x38);
}
int id_of(u64 comp) { return comp ? *(int*)(comp + 0x1C) : 0; }
int camp_of(u64 comp) { return comp ? *(int*)(comp + 0xC4) : 0; }
bool player_camp(int camp) { return camp > 50 && camp < 151; }
bool alive(Ctx* c, u64 comp) { Keep k(c); return comp && (call(c, f_2e8b4c0, comp, 0) & 1); }
struct Share { int camp = 0; i64_ dmg = 0; };
struct Boss { std::map<int, Share> by; int last_t = 0; bool tested = false; };        // by the attacker's entity
std::recursive_mutex g_m; std::map<int, Boss> g_boss;
struct Blow { int boss = 0, by = 0, camp = 0; i64_ dmg = 0; }; Blow g_blow;            // the hit being applied right now
i64_ sum(const Boss& b) { i64_ s = 0; for (auto& q : b.by) s += q.second.dmg; return s; }
void shrink(Boss& b, i64_ to) { const i64_ s = sum(b); if (to <= 0) { b.by.clear(); return; } if (s > to) for (auto& q : b.by) q.second.dmg = q.second.dmg * to / s; }
void teams(const Boss& b, i64_ t[2], int cp[2]) {
    t[0] = t[1] = 0; cp[0] = cp[1] = 0;
    for (auto& q : b.by) if (player_camp(q.second.camp)) { int i = cp[0] == 0 || cp[0] == q.second.camp ? 0 : 1; if (i && cp[1] && cp[1] != q.second.camp) continue; cp[i] = q.second.camp; t[i] += q.second.dmg; }
}
bool last_hit() { static const bool b = flag("UN_BOSS_LASTHIT"); return b; }
int an_enemy(Ctx* c, int camp) {   // (tests) any living enemy of that team
    Keep k(c); const u64 l = call(c, f_2e923e0, 103 - camp, 0); if (!l) return 0; const u64 a = *(u64*)(l + 0x10); const int n = *(int*)(l + 0x18);
    for (int i = 0; i < n && a; i++) { const int id = *(int*)(a + 0x20 + 4 * i); if (alive(c, owner(c, id))) return id; } return 0;
}
}  // namespace

// LPropertySys.ChangeHPImpl(this, who, change, attacker, ..): every change of anybody's health
HOOK(29ae170) {
    const u64 comp = c->x[1]; if (!is_boss(c, comp)) { o_29ae170(c); return; }
    std::lock_guard<std::recursive_mutex> l(g_m); const int id = id_of(comp), full = hp(c, comp, true), was = hp(c, comp, false);
    if (was <= 0 || full <= 0) { o_29ae170(c); return; }
    Boss& b = g_boss[id]; shrink(b, full - was);                                          // (health that came back in any other way)
    int change = (int)c->x[2], by = (int)c->x[3]; u64 o = owner(c, by);
    static const bool snipe = flag("UN_BOSS_SNIPE"), heal = flag("UN_BOSS_HEAL");
    if (heal && !b.tested && change < 0 && was < full / 2) { b.tested = true; c->x[2] = (u64)(u32)(full * 3 / 10); change = full * 3 / 10; }
    if (snipe && change < 0 && was + change <= 0 && player_camp(camp_of(o))) {
        i64_ t[2]; int cp[2]; teams(b, t, cp); const int lead = t[1] > t[0] ? cp[1] : cp[0];
        if (lead == camp_of(o)) if (int e = an_enemy(c, lead)) { if (logging()) printf("[boss-reward] test: the last hit on %d goes from %d to the enemy %d\n", id, by, e); by = e; c->x[3] = (u64)(u32)e; o = owner(c, e); }
    }
    const Blow before = g_blow; g_blow = change < 0 ? Blow{id, id_of(o), camp_of(o), was < -(i64_)change ? was : -(i64_)change} : Blow{};
    o_29ae170(c);
    const Blow mine = g_blow; g_blow = before; const int now = hp(c, comp, false);
    if (now <= 0 && mine.boss) return;                                                    // it fell: settled below, in ChangeStatus
    if (now < was && mine.by) { Share& s = b.by[mine.by]; s.camp = mine.camp; s.dmg += was - now; }
    if (now > was) { const i64_ s = sum(b); shrink(b, full - was > 0 ? s * (full - now) / (full - was) : 0); if (logging() && now - was > full / 50) { i64_ t[2]; int cp[2]; teams(b, t, cp); printf("[boss-reward] boss %d healed %d -> %d of %d: counted %lld -> %lld (team %d %lld, team %d %lld)\n", id, was, now, full, s, sum(b), cp[0], t[0], cp[1], t[1]); fflush(stdout); } }
}
// LPropertySys.ChangeStatus(this, who, status 2 = alive, value, slot, attacker, normal death): the attacker here is who the reward, the
// announcement and the team's effect go to
HOOK(29a5bc0) {
    const u64 comp = c->x[1]; const bool dies = (int)c->x[2] == 2 && !(c->x[3] & 1) && is_boss(c, comp);
    if (logging() && comp && (int)c->x[2] == 2 && !(c->x[3] & 1) && !player_camp(camp_of(comp)) && hp(c, comp, true) > 8000) { printf("[boss-reward] a large unit falls: %d type %d camp %d, health %d\n", unit_of(c, comp), *(int*)(comp + 0xAC), camp_of(comp), hp(c, comp, true)); fflush(stdout); }
    if (!dies) { o_29a5bc0(c); return; }
    std::lock_guard<std::recursive_mutex> l(g_m); const int id = id_of(comp); if (!alive(c, comp)) { o_29a5bc0(c); return; }
    Boss b = g_boss[id]; g_boss.erase(id); if (g_boss.size() > 64) g_boss.clear();
    if (g_blow.boss == id && g_blow.by) { Share& s = b.by[g_blow.by]; s.camp = g_blow.camp; s.dmg += g_blow.dmg; }
    i64_ t[2]; int cp[2]; teams(b, t, cp); const int last = (int)c->x[5], last_camp = camp_of(owner(c, last)); int win = t[0] == t[1] ? last_camp : t[0] > t[1] ? cp[0] : cp[1], to = last;
    if (!last_hit() && player_camp(win) && win != last_camp) {                            // the winner's hardest hitter, one still standing if possible
        i64_ best = -1; for (int pass = 0; pass < 2 && best < 0; pass++) for (auto& q : b.by) if (q.second.camp == win && q.second.dmg > best && (pass || alive(c, owner(c, q.first)))) { best = q.second.dmg; to = q.first; }
        c->x[5] = (u64)(u32)to;
    }
    if (logging()) { const i64_ s = t[0] + t[1] ? t[0] + t[1] : 1; printf("[boss-reward] unit %d fell: team %d %lld (%lld%%), team %d %lld (%lld%%); last hit %d of team %d; reward to %d of team %d\n", unit_of(c, comp), cp[0], t[0], t[0] * 100 / s, cp[1], t[1], t[1] * 100 / s, last, last_camp, to, last_hit() ? last_camp : win); fflush(stdout); }
    o_29a5bc0(c);
}
// (tests) LBattleStatSys.OnAddBuffSuccess, OnKill: what the game itself made of it
HOOK(2cfb6e0) { if (logging()) if (u64 e = c->x[1]) { const u64 d = entity(c, *(int*)(e + 0x20)); if (d && is_boss(c, *(u64*)(d + 0x38))) { printf("[boss-reward] the game counts the kill for %d (Pokemon %d), team %d\n", *(int*)(e + 0x24), *(int*)(e + 0x28), camp_of(owner(c, *(int*)(e + 0x24)))); fflush(stdout); } } o_2cfb6e0(c); }
