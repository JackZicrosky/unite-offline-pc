// UNITE: Full Heal works whenever it is off cooldown. Stuns, silences, a running move or a map rule can no longer switch it off, and using it
// ends every effect that keeps the Pokemon from acting. Only its cooldown and being knocked out still count. The same for every player and bot,
// from the match's own numbers only: every PC of a match decides the same. UN_HEAL_ORIGINAL=1: the game's own rule. UN_HEAL_LOG=1: log.
#include "hle.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#define HOOK(x) void o_##x(Ctx* __restrict); void f_##x(Ctx* __restrict c)
#define G(x) void f_##x(Ctx* __restrict);
G(363c000) G(30b6690) G(2c98180) G(2c97fa0) G(30b3310) G(30b8cc0) G(2e77930) G(2e779d0) G(30c5f70) G(30b9f40) G(30b9ff0) G(30ba290)
namespace {
constexpr int FULL_HEAL = 1100003, TRAINER_SLOT = 3, CAN_USE_SKILL = 9;
bool flag(const char* n) { const char* e = getenv(n); return e && *e == '1'; }
bool on() { static const bool b = !flag("UN_HEAL_ORIGINAL"); return b; }
bool logging() { static const bool b = flag("UN_HEAL_LOG"); return b; }
template <class... A> u64 call(Ctx* c, void (*f)(Ctx* __restrict), A... a) { u64 v[] = {(u64)a..., 0}; for (size_t i = 0; i <= sizeof...(a); i++) c->x[i] = v[i]; f(c); return c->x[0]; }
struct Keep { Ctx* c; u64 x[31]; Keep(Ctx* k) : c(k) { for (int i = 0; i < 31; i++) x[i] = k->x[i]; } ~Keep() { for (int i = 0; i < 31; i++) c->x[i] = x[i]; } };
struct Set { int& v; int was; Set(int& r, int n) : v(r), was(r) { r = n; } ~Set() { v = was; } };
int g_cut = 0;                                             // (log) how many effects the last Full Heal ended
int g_own = 0;                                             // (log) the player's own Pokemon
thread_local int t_can = 0, t_using = 0, t_heal = 0;      // Full Heal is being checked / a move is being used / that move is Full Heal
bool is_heal(Ctx* c, u64 slot) {
    if (!slot) return false; Keep k(c); u64 s = call(c, f_2c97fa0, slot); if (!s) s = call(c, f_2c98180, slot);
    const u64 cfg = s ? *(u64*)(s + 0x60) : 0; return cfg && *(int*)(cfg + 0x1C) == FULL_HEAL;
}
u64 slot_of(Ctx* c, u64 skills, int type, int index) {
    if (!skills) return 0; Keep k(c); static thread_local u64 id[2]; id[0] = id[1] = 0; call(c, f_363c000, (u64)id, (u64)(u32)type, (u64)(u32)index); return call(c, f_30b6690, skills, (u64)id);
}
u64 skills_of(Ctx* c, int id) { Keep k(c); const u64 m = call(c, f_2e77930, 0), e = m && id > 0 ? call(c, f_2e779d0, m, (u64)(u32)id, 1) : 0; return e ? *(u64*)(e + 0x40) : 0; }
// what keeps a Pokemon from acting: control effects, and the "oppression" ones the game's own cleansing leaves alone
bool holds(u64 cfg) {
    const int type = *(int*)(cfg + 0x28), sub = *(int*)(cfg + 0x2C); const bool fixed = *(int*)(cfg + 0x30) == 1;
    return type == 5 || (type == 3 && (!fixed || (sub >= 10 && sub <= 19) || sub == 24));
}
void free_from_control(Ctx* c, u64 skills) {
    Keep k(c); const u64 list = *(u64*)(skills + 0x178), all = *(u64*)(skills + 0x160); if (!list || !all) return;
    std::vector<u64> gone; const u64 a = *(u64*)(list + 0x10); const int n = *(int*)(list + 0x18);
    for (int i = 0; a && i < n; i++) gone.push_back(*(u64*)(a + 0x20 + 8 * i));
    for (u64 g : gone) {
        const u64 b = call(c, f_30b3310, all, g), cfg = b ? *(u64*)(b + 0x60) : 0; if (!cfg || !holds(cfg)) continue;
        if (logging()) { printf("[full-heal] unit %d: ends effect %d (type %d, kind %d)\n", *(int*)(skills + 0x1C), *(int*)(cfg + 0x1C), *(int*)(cfg + 0x28), *(int*)(cfg + 0x2C)); fflush(stdout); }
        g_cut++; call(c, f_30b8cc0, (u64)(u32)*(int*)(skills + 0x1C), g);
    }
}
int locked(Ctx* c, u64 skills) {     // (log) which of the Pokemon's buttons are locked, by the game's own account: a bit for each kind of button
    int m = 0; for (int t = 0; t < 6; t++) if (const u64 slot = slot_of(c, skills, t, 0)) { Keep k(c); if (call(c, f_30b9f40, slot) & 1) m |= 1 << t; } return m;
}
bool flag_test() { static const bool b = flag("UN_HEAL_TEST"); return b; }
struct After { int id, was, ended; u64 step; }; std::vector<After> g_after; u64 g_step = 0;  // (tests) what is left of a stun some steps later
std::vector<int> g_units;                                 // (tests) who carries Full Heal
}  // namespace

// LPropertyUtil.IsCapable(who, ability): "may use moves" while Full Heal is being asked about
HOOK(2e8ef80) { if (t_can && (int)c->x[1] == CAN_USE_SKILL) { c->x[0] = 1; return; } o_2e8ef80(c); }
// LSkillUtil.IsActiveSkillUsable(skills, who, slot type, index, cooldown too): energy, knocked out and the cooldown are still checked by the game
HOOK(30bfcd0) {
    const u64 skills = c->x[0]; u64 slot = on() && (int)c->x[2] == TRAINER_SLOT ? slot_of(c, skills, TRAINER_SLOT, (int)c->x[3]) : 0; const bool heal = is_heal(c, slot);
    if (t_using) t_heal = heal;
    if (heal && flag_test()) { const int id = *(int*)(skills + 0x1C); bool known = false; for (int u : g_units) known |= u == id; if (!known) g_units.push_back(id); }
    if (!heal) { Set s(t_can, 0); o_30bfcd0(c); return; }
    u8& ignore = *(u8*)(slot + 0xB1); const u8 was = ignore; ignore = 1; { Set s(t_can, 1); o_30bfcd0(c); } ignore = was;
}
// LSkillUtil.CheckUseSkillCondition(slot type, index, who, target, position, direction, out skills, out slot): the button press
HOOK(30c58f0) { const bool heal = on() && (int)c->x[0] == TRAINER_SLOT && is_heal(c, slot_of(c, skills_of(c, (int)c->x[2]), TRAINER_SLOT, (int)c->x[1])); Set s(t_can, heal); o_30c58f0(c); }
// LSkillSys.UseActiveSkill(this, how) .. LSkillUtil.TryAbortCurUseSkill(skills, why): Full Heal does not wait for a move that cannot be broken off
HOOK(2c9cfe0) {
    Set u(t_using, 1), h(t_heal, 0); o_2c9cfe0(c);
}
HOOK(30bee70) {
    const u64 skills = c->x[0]; const bool heal = t_using && t_heal; o_30bee70(c); if (!heal) return;
    if (!(c->x[0] & 1) && logging()) printf("[full-heal] unit %d: used during a move that cannot be broken off\n", *(int*)(skills + 0x1C));
    c->x[0] = 1; Set u(t_using, 0); const int id = *(int*)(skills + 0x1C); const int was = logging() ? locked(c, skills) : 0; g_cut = 0; free_from_control(c, skills); if (flag_test()) g_after.push_back({id, was, g_cut, g_step});
    if (logging()) { printf("[full-heal] unit %d uses Full Heal: locked buttons before %02x, after %02x\n", id, was, locked(c, skills)); fflush(stdout); }
}
// MSkillSlot.get_IsForbid: the button is not greyed out (its cooldown is shown separately)
HOOK(3030df0) { const u64 slot = c->x[0]; o_3030df0(c); if (logging() && slot && *(u8*)(slot + 0x68) && g_own != *(int*)(slot + 0x64)) { g_own = *(int*)(slot + 0x64); printf("[full-heal] own unit %d\n", g_own); fflush(stdout); } if (logging() && slot && *(int*)(slot + 0x28) == FULL_HEAL) { static u64 was; if ((c->x[0] & 1) != was) { was = c->x[0] & 1; printf("[full-heal] own button: the game says %s\n", was ? "OFF" : "on"); fflush(stdout); } } if (on() && slot && *(int*)(slot + 0x28) == FULL_HEAL) c->x[0] = 0; }
// (tests) UN_HEAL_TEST=1, before every match step: whoever the original rule would refuse and this one allows uses it at once, then tries a second time
void unite_heal_tick(Ctx* c) {
    if (!flag_test()) return; Keep k(c); static u64 told[64]; const u64 step = ++g_step;
    for (size_t i = 0; i < g_after.size();) {
        const After a = g_after[i]; const u64 n = step - a.step, skills = skills_of(c, a.id); if (n > 10 || !skills) { g_after.erase(g_after.begin() + i); continue; } i++;
        if ((!a.ended && !a.was) || (n != 1 && n != 3 && n != 10)) continue;
        printf("[full-heal] unit %d: %d effects ended, locked %02x at the time; %d steps later %02x; still on it:", a.id, a.ended, a.was, (int)n, locked(c, skills));
        const u64 list = *(u64*)(skills + 0x178), all = *(u64*)(skills + 0x160), arr = list ? *(u64*)(list + 0x10) : 0; const int cnt = list ? *(int*)(list + 0x18) : 0;
        for (int j = 0; arr && all && j < cnt; j++) { const u64 b = call(c, f_30b3310, all, *(u64*)(arr + 0x20 + 8 * j)), cfg = b ? *(u64*)(b + 0x60) : 0; if (cfg && *(int*)(cfg + 0x28) > 1) printf(" %d(%d/%d/%d)", *(int*)(cfg + 0x1C), *(int*)(cfg + 0x28), *(int*)(cfg + 0x2C), *(int*)(cfg + 0x30)); }
        printf("\n"); fflush(stdout);
    }
    if (g_own) {     // the player's own: locked for two seconds out of eight the way a stun locks it, for the real button
        bool known = false; for (int u : g_units) known |= u == g_own; if (!known) g_units.push_back(g_own);
        // (as soon as it is ready it is locked the strongest way, until it is used)
        const u64 skills = skills_of(c, g_own), m = call(c, f_2e77930, 0), e = m ? call(c, f_2e779d0, m, (u64)(u32)g_own, 1) : 0, who = e ? *(u64*)(e + 0x38) : 0; static int held = 0;
        if (skills && who) {
            const bool ready = call(c, f_30bfcd0, skills, who, TRAINER_SLOT, 0, 1) & 1; c->x[0] = who; c->x[1] = CAN_USE_SKILL; c->x[2] = 0; o_2e8ef80(c); const bool begun = c->x[0] & 1;
            if (begun && held != (int)ready) { held = ready; for (int t = 0; t < 4; t++) call(c, held ? f_30b9ff0 : f_30ba290, (u64)(u32)g_own, (u64)t, 0, 99); printf("[full-heal] own unit %d: %s, locked %02x\n", g_own, held ? "ready, held" : "used, let go", locked(c, skills)); fflush(stdout); }
        }
    }
    const std::vector<int> l = g_units;
    for (size_t i = 0; i < l.size() && i < 64; i++) {
        const int id = l[i]; const u64 skills = skills_of(c, id), m = call(c, f_2e77930, 0), e = m ? call(c, f_2e779d0, m, (u64)(u32)id, 1) : 0, who = e ? *(u64*)(e + 0x38) : 0; if (!skills || !who) continue;
        c->x[0] = skills; c->x[1] = who; c->x[2] = TRAINER_SLOT; c->x[3] = 0; c->x[4] = 1; c->x[5] = 0; o_30bfcd0(c); const bool original = c->x[0] & 1; if (original) continue;
        if (!(call(c, f_30bfcd0, skills, who, TRAINER_SLOT, 0, 1) & 1) || step < told[i]) continue;
        told[i] = step + 30; const int was = locked(c, skills);
        if (id == g_own) { printf("[full-heal] own unit %d is stopped by the original rule: press the button (locked %02x)\n", id, was); fflush(stdout); continue; }
        const bool first = call(c, f_30c5f70, TRAINER_SLOT, 0, (u64)(u32)id, 0, 0, 0, 0, 0) & 1, second = call(c, f_30c5f70, TRAINER_SLOT, 0, (u64)(u32)id, 0, 0, 0, 0, 0) & 1;
        printf("[full-heal] unit %d: the original rule says no (locked %02x): new rule %s, locked now %02x; again at once: %s\n", id, was, first ? "accepted" : "refused", locked(c, skills), second ? "ACCEPTED" : "refused, cooldown"); fflush(stdout);
    }
}
