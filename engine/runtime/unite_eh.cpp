// UNITE: C++ exceptions and setjmp / longjmp for recompiled code. The guest's own .eh_frame is walked over the guest stack
// (every callee-saved register is spilled there, as on the console); the guest personality picks the landing pad; the host
// stack is then unwound by a Windows exception that only the target function's __except accepts (tools/gen_eh.py).
#include "hle.h"
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
static const DWORD kCode = 0x2E554E49;
static thread_local u64 t_pad;
extern "C" int un_eh_filter(void* p, u64 cfa, u64 lo, u64 hi) {
    auto* r = ((EXCEPTION_POINTERS*)p)->ExceptionRecord;
    if (r->ExceptionCode != kCode || r->ExceptionInformation[0] != cfa || r->ExceptionInformation[1] < lo || r->ExceptionInformation[1] >= hi) return EXCEPTION_CONTINUE_SEARCH;
    t_pad = r->ExceptionInformation[1]; return EXCEPTION_EXECUTE_HANDLER;
}
extern "C" u64 un_eh_pad(void) { return t_pad; }
[[noreturn]] static void jump(u64 cfa, u64 pad) {
    ULONG_PTR a[2] = { cfa, pad }; RaiseException(kCode, 0, 2, a);
    fprintf(stderr, "[eh] no host frame for pad %llx cfa %llx\n", pad, cfa); fflush(stderr); abort();
}

struct Mod { u64 base, hdr, n, text_end; };
static const std::vector<Mod>& mods() {
    static const std::vector<Mod> m = [] {
        std::vector<Mod> v;
        for (u64 b : { 0x7100000000ull, 0x7180000000ull, 0x7190000000ull }) {
            u64 m0 = b + *(u32*)(b + 4), h = m0 + *(s32*)(m0 + 16);
            v.push_back({ b, h, *(u32*)(h + 8), h });
        }
        return v;
    }();
    return m;
}
struct Cur { u64 x[31], sp, d[8], pc; };           // a frame: registers as they are at pc (a return address)
struct Fde { u64 start, end, lsda, pers, cie_i, cie_e, fde_i, fde_e; s64 daf; u64 caf; };
static u64 uleb(const u8*& p) { u64 v = 0; int s = 0; u8 b; do { b = *p++; v |= (u64)(b & 127) << s; s += 7; } while (b & 128); return v; }
static s64 sleb(const u8*& p) { s64 v = 0; int s = 0; u8 b; do { b = *p++; v |= (s64)(b & 127) << s; s += 7; } while (b & 128); if (s < 64 && b & 64) v |= -(1ll << s); return v; }
static u64 eptr(const u8*& p, u8 enc) {            // sdata4 / absptr, pc-relative, indirect: all this game uses
    u64 at = (u64)p, v;
    if ((enc & 15) == 11) { v = (u64)(s64)*(s32*)p; p += 4; } else if ((enc & 15) == 12 || !(enc & 15)) { v = *(u64*)p; p += 8; } else { v = *(u32*)p; p += 4; }
    if (!v) return 0;
    if ((enc & 0x70) == 0x10) v += at;
    return enc & 0x80 ? *(u64*)v : v;
}
static bool find(u64 pc, Fde& f) {
    for (auto& m : mods()) {
        if (pc < m.base || pc >= m.text_end) continue;
        const s32* t = (const s32*)(m.hdr + 12); u64 lo = 0, hi = m.n; s64 k = (s64)(pc - m.hdr);
        while (lo < hi) { u64 q = (lo + hi) / 2; if (t[q * 2] <= k) lo = q + 1; else hi = q; }
        if (!lo) return false;
        const u8* e = (const u8*)(m.hdr + t[(lo - 1) * 2 + 1]); u32 len = *(u32*)e; const u8* c = e + 4 - *(u32*)(e + 4);
        f = {}; f.fde_e = (u64)(e + 4 + len); f.cie_e = (u64)(c + 4 + *(u32*)c);
        const char* aug = (const char*)c + 9; const u8* p = (const u8*)aug + strlen(aug) + 1; u8 fe = 0, le = 0xff;
        f.caf = uleb(p); f.daf = sleb(p); uleb(p); u64 al = uleb(p); f.cie_i = (u64)p + al;
        for (const char* a = aug + 1; *a; a++) if (*a == 'R') fe = *p++; else if (*a == 'L') le = *p++; else if (*a == 'P') { u8 pe = *p++; f.pers = eptr(p, pe); }
        p = e + 8; f.start = eptr(p, fe); f.end = f.start + *(u32*)p; p += 4; al = uleb(p); f.fde_i = (u64)p + al;
        if (le != 0xff) f.lsda = eptr(p, le);
        return pc < f.end;
    }
    return false;
}
struct Rule { u8 k = 0; s64 v = 0; };              // 0 same, 1 at CFA + v, 2 in register v
struct Row { Rule r[96]; int cr = 31; s64 co = 0; };
static bool run(const Fde& f, u64 p0, u64 p1, u64 pc, Row& r, const Row* init) {
    const u8 *p = (const u8*)p0, *e = (const u8*)p1; u64 loc = f.start; static thread_local std::vector<Row> st; st.clear();
    while (p < e) {
        u8 b = *p++; u64 a = 0, n; s64 o;
        switch (b >> 6) {
        case 1: loc += (b & 63) * f.caf; if (loc > pc) return true; continue;
        case 2: o = (s64)uleb(p) * f.daf; if ((b & 63) < 96) r.r[b & 63] = { 1, o }; continue;
        case 3: r.r[b & 63] = init ? init->r[b & 63] : Rule{}; continue;
        }
        switch (b) {
        case 0: case 0x2d: break;
        case 2: a = *p++; goto adv; case 3: a = *(u16*)p; p += 2; goto adv; case 4: a = *(u32*)p; p += 4;
        adv: loc += a * f.caf; if (loc > pc) return true; break;
        case 5: n = uleb(p); o = (s64)uleb(p) * f.daf; if (n < 96) r.r[n] = { 1, o }; break;
        case 0x11: n = uleb(p); o = sleb(p) * f.daf; if (n < 96) r.r[n] = { 1, o }; break;
        case 6: n = uleb(p); if (n < 96) r.r[n] = init ? init->r[n] : Rule{}; break;
        case 7: case 8: n = uleb(p); if (n < 96) r.r[n] = {}; break;
        case 9: n = uleb(p); o = (s64)uleb(p); if (n < 96) r.r[n] = { 2, o }; break;
        case 10: st.push_back(r); break;
        case 11: if (!st.empty()) { r = st.back(); st.pop_back(); } break;
        case 12: r.cr = (int)uleb(p); r.co = (s64)uleb(p); break;
        case 13: r.cr = (int)uleb(p); break;
        case 14: r.co = (s64)uleb(p); break;
        case 0x12: r.cr = (int)uleb(p); r.co = sleb(p) * f.daf; break;
        case 0x13: r.co = sleb(p) * f.daf; break;
        case 0x10: case 0x16: uleb(p); n = uleb(p); p += n; break;
        case 0x2e: uleb(p); break;
        default: fprintf(stderr, "[eh] CFA op %x in function %llx\n", b, f.start); return false;
        }
    }
    return true;
}
static bool cfa_of(const Cur& c, Fde& f, Row& r, u64& cfa) {
    if (c.pc < 0x7100000000ull || !find(c.pc - 1, f)) return false;
    if (!run(f, f.cie_i, f.cie_e, ~0ull, r, nullptr)) return false;
    Row init = r; if (!run(f, f.fde_i, f.fde_e, c.pc - 1, r, &init)) return false;
    cfa = (r.cr == 31 ? c.sp : c.x[r.cr]) + r.co; return true;
}
static void step(Cur& c, const Row& r, u64 cfa) {
    Cur o = c;
    for (int i = 0; i < 31; i++) if (r.r[i].k == 1) c.x[i] = *(u64*)(cfa + r.r[i].v); else if (r.r[i].k == 2 && r.r[i].v < 31) c.x[i] = o.x[r.r[i].v];
    for (int i = 0; i < 8; i++) if (r.r[72 + i].k == 1) c.d[i] = *(u64*)(cfa + r.r[72 + i].v);
    c.sp = cfa; c.pc = c.x[30];
}
static Cur here(Ctx* c) { Cur k; for (int i = 0; i < 31; i++) k.x[i] = c->x[i]; k.sp = c->sp; for (int i = 0; i < 8; i++) k.d[i] = c->v[8 + i].d[0]; k.pc = c->x[30]; return k; }

struct UCtx { Cur c; Fde f; u64 cfa, ip; };        // the opaque _Unwind_Context
static int personality(Ctx* c, UCtx& u, u64 exc, int actions) {
    static thread_local Ctx save; save = *c;
    c->x[0] = 1; c->x[1] = (u64)actions; c->x[2] = *(u64*)exc; c->x[3] = exc; c->x[4] = (u64)&u; c->x[30] = 0;
    call_ind(c, u.f.pers); int r = (int)c->x[0]; *c = save; return r;
}
static bool g_log = !getenv("UNITE_EH_LOG") || atoi(getenv("UNITE_EH_LOG")); static std::atomic<u64> g_throws{0};
static void phase2(Ctx* c, u64 exc, Cur k) {
    const u64 handler = *(u64*)(exc + 24);
    for (int n = 0; n < 4096; n++) {
        UCtx u{}; Row r; u.c = k; if (!cfa_of(k, u.f, r, u.cfa)) break;
        if (u.f.lsda && u.f.pers) {
            u.ip = k.pc; int rc = personality(c, u, exc, 2 | (u.cfa == handler ? 4 : 0));
            if (rc == 7) {
                for (int i = 0; i < 31; i++) c->x[i] = u.c.x[i];
                c->sp = u.c.sp; for (int i = 0; i < 8; i++) c->v[8 + i].d[0] = u.c.d[i];
                jump(u.cfa, u.ip);
            }
            if (rc != 8) { fprintf(stderr, "[eh] personality answered %d at %llx\n", rc, k.pc); break; }
        }
        if (u.cfa == handler) break;
        step(k, r, u.cfa);
    }
    fprintf(stderr, "[eh] phase 2 found no pad (exception %llx)\n", exc); fflush(stderr);
}
HLE(_Unwind_RaiseException) {
    const u64 exc = c->x[0]; const Cur k0 = here(c); Cur k = k0; u64 t = ++g_throws; bool log = g_log && (t <= 60 || !(t % 1000)); char tr[400]; int tn = 0;
    if (log) printf("[eh] throw #%llu from", (unsigned long long)t);
    for (int n = 0; n < 4096; n++) {
        UCtx u{}; Row r; u.c = k; if (!cfa_of(k, u.f, r, u.cfa)) break;
        if (log && n && n < 12 && tn < 380) tn += snprintf(tr + tn, sizeof tr - tn, " %llx", (unsigned long long)k.pc);
        if (u.f.lsda && u.f.pers) {
            u.ip = k.pc; int rc = personality(c, u, exc, 1);
            if (rc == 6) { if (log) printf("%s: caught in %llx\n", tn ? tr : "", (unsigned long long)u.f.start); *(u64*)(exc + 16) = 0; *(u64*)(exc + 24) = u.cfa; phase2(c, exc, k0); c->x[0] = 2; return; }
            if (rc != 8) { c->x[0] = 3; return; }
        }
        step(k, r, u.cfa);
    }
    printf("%s[eh] throw #%llu: nothing catches it (walk ended at %llx)\n", log ? "\n" : "", (unsigned long long)t, (unsigned long long)k.pc); fflush(stdout);
    c->x[0] = 5;
}
HLE(_Unwind_Resume) { phase2(c, c->x[0], here(c)); rt_trap(c, c->x[30], "_Unwind_Resume: no frame"); }
HLE(_Unwind_DeleteException) { u64 e = c->x[0], f = *(u64*)(e + 8); if (f) { c->x[0] = 1; c->x[1] = e; call_ind(c, f); } }
HLE(_Unwind_GetIP) { c->x[0] = ((UCtx*)c->x[0])->ip; }
HLE(_Unwind_GetIPInfo) { *(u32*)c->x[1] = 0; c->x[0] = ((UCtx*)c->x[0])->ip; }
HLE(_Unwind_SetIP) { ((UCtx*)c->x[0])->ip = c->x[1]; }
HLE(_Unwind_GetGR) { c->x[0] = ((UCtx*)c->x[0])->c.x[c->x[1] % 31]; }
HLE(_Unwind_SetGR) { ((UCtx*)c->x[0])->c.x[(u32)c->x[1] % 31] = c->x[2]; }
HLE(_Unwind_GetCFA) { c->x[0] = ((UCtx*)c->x[0])->cfa; }
HLE(_Unwind_GetRegionStart) { c->x[0] = ((UCtx*)c->x[0])->f.start; }
HLE(_Unwind_GetLanguageSpecificData) { c->x[0] = ((UCtx*)c->x[0])->f.lsda; }
HLE(_Unwind_GetTextRelBase) { c->x[0] = 0; }
HLE(_Unwind_GetDataRelBase) { c->x[0] = 0; }
HLE_AS(diag_GetBacktrace, "_ZN2nn4diag12GetBacktraceEPmi") {
    u64* o = (u64*)c->x[0]; int m = (int)c->x[1], n = 0; Cur k = here(c);
    while (n < m) { Fde f; Row r; u64 cfa; if (!cfa_of(k, f, r, cfa)) break; o[n++] = k.pc; step(k, r, cfa); }
    c->x[0] = (u64)n;
}
// setjmp's buffer: x19-x30, sp, d8-d15 (hle_libc.cpp)
void un_longjmp(Ctx* c) {
    u64* b = (u64*)c->x[0]; u64 v = (u32)c->x[1]; Cur k = here(c);
    for (int i = 0; i < 12; i++) k.x[19 + i] = b[i];
    k.sp = b[12]; for (int i = 0; i < 8; i++) k.d[i] = b[13 + i];
    k.pc = b[11]; Fde f; Row r; u64 cfa;
    if (!cfa_of(k, f, r, cfa)) rt_trap(c, k.pc, "longjmp: setjmp's function has no unwind record");
    for (int i = 19; i < 31; i++) c->x[i] = k.x[i];
    c->sp = k.sp; for (int i = 0; i < 8; i++) c->v[8 + i].d[0] = k.d[i];
    c->x[0] = v ? v : 1; jump(cfa, k.pc);
}
// Crash reports: the IL2CPP class (name +0x10, namespace +0x18) a register is, or points to an object of.
static bool rd(u64 a, void* o, size_t n) { SIZE_T g = 0; return a > 0x10000 && ReadProcessMemory(GetCurrentProcess(), (void*)a, o, n, &g) && g == n; }
static bool txt(u64 a, char* o) {
    if (!rd(a, o, 64) && !rd(a, o, 16)) return false;
    o[63] = 0; int n = 0; for (; o[n]; n++) if ((u8)o[n] < 32 || (u8)o[n] > 126) return false;
    return n > 1;
}
void un_crash_names(Ctx* c) {
    for (int i = 0; i < 29; i++) {
        u64 v = c->x[i], k, p[2]; char a[65] = {}, b[65] = {};
        for (int lv = 0; lv < 2; lv++) {
            k = v; if (lv && !rd(v, &k, 8)) break;
            if (rd(k + 16, p, 16) && txt(p[0], a)) { if (!txt(p[1], b)) b[0] = 0; fprintf(stderr, "[names] x%d is %s %s%s%s\n", i, lv ? "an object of class" : "class / method", b, b[0] ? "." : "", a); break; }
        }
        if (txt(v, a)) fprintf(stderr, "[names] x%d text \"%s\"\n", i, a);
    }
    fflush(stderr);
}
