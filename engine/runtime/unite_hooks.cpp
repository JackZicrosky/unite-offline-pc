// UNITE: our code in front of single game functions (tools/hook.py renames each original to o_<offset>).
#include "hle.h"
#include "unite_words.h"
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <algorithm>
#include <cmath>
#include <map>
#include <vector>
#include <string>
#define HOOK(x) void o_##x(Ctx* __restrict); void f_##x(Ctx* __restrict c)
static std::string cs(u64 s) {          // a System.String as UTF-8
    if (!s) return "(null)"; int n = *(int*)(s + 0x10); if (n < 0 || n > 1 << 20) return "(bad)";
    std::string r(n * 3, 0); r.resize(WideCharToMultiByte(CP_UTF8, 0, (wchar_t*)(s + 0x14), n, r.data(), (int)r.size(), nullptr, nullptr)); return r;
}
// The game draws its lobby with edge smoothing (2 samples a pixel) and turns it off when a match begins (for the Switch's sake):
// back on here, in the pipeline's asset (+0x58, as LODMgr.SyncUrpMSAASetting does for the lobby) and Unity's quality settings. The
// renderer raises the 2 to graphics.msaa's samples. UN_MATCH_MSAA=0 or graphics.msaa "The game's own": as the game has it.
extern "C" { void renderer_set_in_match(int on); int renderer_msaa_wanted(void); }
void f_4176f70(Ctx* __restrict); void f_5c574b0(Ctx* __restrict);
HOOK(300b470) {
    o_300b470(c);
    renderer_set_in_match(1);
    const char* e = getenv("UN_MATCH_MSAA");
    if ((e && *e == '0') || renderer_msaa_wanted() < 2) return;
    c->x[0] = 0; f_4176f70(c);
    if (c->x[0]) *(int*)(c->x[0] + 0x58) = 2;
    c->x[0] = 2; c->x[1] = 0; f_5c574b0(c);
    printf("[render] edge smoothing on for the match\n");
}
HOOK(300c450) { o_300c450(c); renderer_set_in_match(0); }
static const char* dumpdir() { static const char* d = getenv("UN_DUMP"); return d; }
static std::mutex g_dm;
static void dump(const char* kind, const std::string& name, const void* p, size_t n) {
    std::lock_guard<std::mutex> l(g_dm); static int k; char f[600]; snprintf(f, sizeof f, "%s/%s_%06d.bin", dumpdir(), kind, k++);
    if (FILE* o = fopen(f, "wb")) { fwrite(p, 1, n, o); fclose(o); }
    snprintf(f, sizeof f, "%s/names.txt", dumpdir()); if (FILE* o = fopen(f, "ab")) { fprintf(o, "%s\t%d\t%zu\t%s\n", kind, k - 1, n, name.c_str()); fclose(o); }
}
static void decoded(const char* kind, Ctx* c, void (*orig)(Ctx* __restrict)) {
    if (!dumpdir()) return orig(c);
    u64 name = c->x[1], out = c->x[4]; std::string s = cs(name); orig(c);
    u64 a = out ? *(u64*)out : 0; if (a) dump(kind, s, (void*)(a + 0x20), *(u32*)(a + 0x18));
}
HOOK(3a6b140) { decoded("res", c, o_3a6b140); }
HOOK(3a6aaa0) { decoded("dread", c, o_3a6aaa0); }
HOOK(3bddcc0) { if (dumpdir() && c->x[1]) dump("lua", cs(c->x[3]), (void*)(c->x[1] + 0x20), (u32)c->x[2]); o_3bddcc0(c); }
HOOK(5cf8a50) { printf("[unity] %d %s\n", (int)c->x[0], cs(c->x[2]).c_str()); fflush(stdout); o_5cf8a50(c); }
HOOK(5cf8b80) { u64 e = c->x[1]; const char* n = e ? *(const char**)(*(u64*)e + 0x10) : "?"; printf("[unity] exception %s: %s\n%s\n", n, e ? cs(*(u64*)(e + 0x18)).c_str() : "", e ? cs(*(u64*)(e + 0x40)).c_str() : ""); o_5cf8b80(c); }
HOOK(36f9f90) { std::string s = cs(c->x[1]); o_36f9f90(c); if (u64 a = c->x[0]) if (dumpdir()) dump("luafile", s, (void*)(a + 0x20), *(u32*)(a + 0x18)); }
HOOK(21a6260) { std::string s = c->x[0] ? (const char*)c->x[0] : ""; u64 n = c->x[4], off = c->x[5]; u64 in = c->x[1], il = c->x[2], io = c->x[3]; o_21a6260(c);
    if (dumpdir()) { printf("[aes] %s in=%llx len=%llu off=%llu outLen=%llu outOff=%llu -> %llx\n", s.c_str(), in, il, io, n, off, c->x[0]); if (c->x[0]) dump("aes", s, (void*)c->x[0], n > 0 && n < 1u << 28 ? n : il); } }
// luaL_loadbufferx(L, text, size, name, mode): see unite_lua.h. UN_LUA_DEV=<file>: for tests, that file runs in the lobby whenever it changes.
#include "unite_lua.h"
extern "C" bool pc_overlay_open(void); extern "C" int osd_menu_is_open(void);
static std::string quoted(const u8* p, size_t n) {
    std::string r; r.reserve(n * 4 + 2); r += '"'; char b[8];
    for (size_t i = 0; i < n; i++) { snprintf(b, sizeof b, "\\%03u", p[i]); r += b; }
    return r += '"';
}
static std::string dev_script() {
    static const char* f = getenv("UN_LUA_DEV"); static unsigned long long seen; if (!f) return "";
    WIN32_FILE_ATTRIBUTE_DATA a; if (!GetFileAttributesExA(f, GetFileExInfoStandard, &a)) return "";
    unsigned long long t = (unsigned long long)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime; if (t == seen) return ""; seen = t;
    std::string r; if (FILE* o = fopen(f, "rb")) { char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, o)) > 0) r.append(b, n); fclose(o); } return r;
}
HOOK(2282fb0) { if (dumpdir() && c->x[1]) dump("lua", c->x[3] ? (const char*)c->x[3] : "", (void*)c->x[1], c->x[2]); o_2282fb0(c); }
HOOK(22813a0) {
    const char* name = c->x[3] ? (const char*)c->x[3] : ""; const u8* p = (const u8*)c->x[1];
    std::string t;                                   // must live until the call returns
    if (p && !strcmp(name, "=unite!")) { printf("[lua] %.*s\n", (int)c->x[2], (const char*)p); fflush(stdout); t = "\n"; }      // a script's own log line
    else if (p && !strcmp(name, "=unite?")) t = pc_overlay_open() || osd_menu_is_open() ? "return true" : "return false";   // is the L3 + R3 settings menu open?
    else if (p && !strcmp(name, "=unite")) t = dev_script() + "\n";
    else if (p && c->x[2] > 4 && p[0] == 0x1b && name[0] == '@') {
        const bool lobby = !strcmp(name, "@lua_GameLobbyNewPage"); const char* own = lobby ? k_lua_lobby : "";
        for (auto& a : k_lua_added) if (!strcmp(name, a.script)) own = a.add;
        if (*own) {
            t = "local f = load(" + quoted(p, c->x[2]) + ", '=" + (name + 1) + "')\nlocal r = f(...)\n";
            for (const char* add : { own, lobby ? k_lua_more : "", lobby && getenv("UN_LUA_DEV") ? k_lua_dev : "" })
                if (*add) t += std::string("do local ok, e = pcall(function(...) ") + add + "\nend, r); if not ok then load('script: ' .. tostring(e), '=unite!') end end\n";
            t += "return r";
            printf("[lua] %s: our script added\n", name + 1);
        }
    }
    if (!t.empty()) { c->x[1] = (u64)t.data(); c->x[2] = t.size(); c->x[4] = 0; }
    o_22813a0(c);
}
// the game's own log calls (it drops most of them in a release build)
static std::string arg(u64 o) {
    if (!o) return "null"; u64 k = *(u64*)o; const char* n = *(const char**)(k + 0x10); if (!strcmp(n, "String")) return cs(o).substr(0, 400);
    char b[200]; if (!strcmp(n, "Single")) snprintf(b, sizeof b, "%g", *(float*)(o + 0x10)); else if (!strcmp(n, "Boolean")) return *(u8*)(o + 0x10) ? "true" : "false"; else if (!strcmp(n, "UInt64") || !strcmp(n, "Int64")) snprintf(b, sizeof b, "%lld", *(long long*)(o + 0x10));
    else if (strstr(n, "Exception")) return std::string(n) + ": " + cs(*(u64*)(o + 0x18)) + "\n" + cs(*(u64*)(o + 0x40)); else snprintf(b, sizeof b, "%s(%d)", n, *(int*)(o + 0x10)); return b;
}
static void glog(const char* k, Ctx* c) {
    static bool on = getenv("UN_GLOG") != nullptr; if (!on) return; std::string s = cs(c->x[0]); if (u64 a = c->x[1]) { u32 n = *(u32*)(a + 0x18); for (u32 i = 0; i < n && i < 12; i++) s += " | " + arg(*(u64*)(a + 0x20 + i * 8)); }
    printf("[log] %s %s\n", k, s.c_str()); fflush(stdout);
}
#define LOGHOOK(x, k) HOOK(x) { glog(k, c); o_##x(c); }
LOGHOOK(3fc10c0, "login") LOGHOOK(3fc1120, "special") LOGHOOK(3fc1270, "EXC") LOGHOOK(3fc15a0, "ERR") LOGHOOK(3fc1a90, "LUAERR") LOGHOOK(3fc1be0, "warn") LOGHOOK(3fc1fd0, "dbg") LOGHOOK(3fc2270, "info") LOGHOOK(3fc2120, "luadbg") LOGHOOK(3fc1e80, "luawarn")
// GCloud's native log: (logger, level, file, line, function, tag, format, ...)
static std::string gfmt(Ctx* c, const char* f, int reg, u64* st) {
    std::string r; int vi = 0; auto next = [&]() -> u64 { return reg < 8 ? c->x[reg++] : *st++; };
    for (; *f; f++) { if (*f != '%') { r += *f; continue; } std::string q = "%"; f++; while (*f && strchr("-+ #0123456789.lhzjq*", *f)) { if (*f == '*') q += std::to_string((int)next()); else if (!strchr("lhzjq", *f)) q += *f; else if (*f != 'h' && q.find('L') == q.npos) q += 'L'; f++; }
        char b[64]; bool l = q.find('L') != q.npos; if (l) q.erase(q.find('L'), 1);
        if (*f == '%') r += '%'; else if (*f == 's') { const char* s = (const char*)next(); r += !s ? "(null)" : (u64)s < 0x10000 ? "(bad)" : std::string(s, strnlen(s, 1500)); }
        else if (strchr("diuxXc", *f) && *f) { u64 v = next(); if (*f != 'c') q += "ll"; q += *f; if (*f == 'c') snprintf(b, sizeof b, q.c_str(), (int)v); else snprintf(b, sizeof b, q.c_str(), l ? v : *f == 'd' || *f == 'i' ? (u64)(s64)(int)v : (u64)(u32)v); r += b; }
        else if (*f == 'p') { snprintf(b, sizeof b, "%llx", next()); r += b; } else { r += "<f>"; vi++; if (!*f) break; } }
    return r;
}
static bool nlog() { static bool b = getenv("UN_NLOG") != nullptr; return b; }
HOOK(1bcf8f0) { if (nlog()) c->x[0] = 1; else o_1bcf8f0(c); }
HOOK(1bcf940) { if (nlog()) { printf("[gcloud] %d %s: %s\n", (int)c->x[1], c->x[4] ? (const char*)c->x[4] : "", gfmt(c, (const char*)c->x[6], 7, (u64*)c->sp).c_str()); fflush(stdout); } else o_1bcf940(c); }
// no online resource downloads: everything the game has is in the dump, so the check ends as "nothing to update"
HOOK(3658f90) { if (c->x[1]) *(u8*)(c->x[1] + 0x20) = 1; o_3658f90(c); }
void f_3660230(Ctx* __restrict);
HOOK(365fc00) { printf("[unite] resource check skipped: all files are local\n"); c->x[1] = 0; f_3660230(c); }
// the bundled anti-cheat module asks the Switch kernel directly; answers for a PC: no such service, closed, no debugger
HOOK(22248a4) { *(u32*)c->x[0] = 0; c->x[0] = 0xf201; }
HOOK(22248b8) { c->x[0] = 0; }
HOOK(22248c0) { *(u64*)c->x[0] = 0; c->x[0] = 0; }
// the Switch's word filter for names and chat: nothing to filter on the player's own server
HOOK(23c7000) { const int n = c->x[2] ? words::mask((char16_t*)c->x[2]) : 0; if (c->x[1]) *(int*)c->x[1] = n; c->x[0] = 0; }   // names and chat: racial slurs only
static const bool words_test = [] {   // UN_WORDS_TEST=<file>: every line of it through the word filter into <file>.out, then the program ends
    const char* f = getenv("UN_WORDS_TEST"); FILE* i = f && *f ? fopen(f, "rb") : nullptr; if (!i) return false; FILE* o = fopen((std::string(f) + ".out").c_str(), "wb"); char l[2000];
    while (o && fgets(l, sizeof l, i)) { wchar_t w[2000]; l[strcspn(l, "\r\n")] = 0; MultiByteToWideChar(CP_UTF8, 0, l, -1, w, 2000); const int n = words::mask((char16_t*)w); WideCharToMultiByte(CP_UTF8, 0, w, -1, l, sizeof l, nullptr, nullptr); fprintf(o, "%d\t%s\n", n, l); }
    if (o) fclose(o); fclose(i); ExitProcess(0); }();
// the bots' decision trees, for reading (UN_DUMP)
HOOK(4a4c8c0) { if (dumpdir()) { printf("[ai] tree %s\n", cs(c->x[1]).c_str()); fflush(stdout); } o_4a4c8c0(c); }
HOOK(4dd4690) { if (dumpdir()) if (u64 a = c->x[1]) dump("bson", "tree", (void*)(a + 0x20), *(u32*)(a + 0x18)); o_4dd4690(c); }
HOOK(4dd4040) { if (dumpdir()) if (u64 a = c->x[2]) dump("xml", cs(c->x[1]), (void*)(a + 0x20), *(u32*)(a + 0x18)); o_4dd4040(c); }
HOOK(4dc2fb0) { static int al = getenv("UN_AILOG") ? 1 : 0; if (al) if (std::string t = cs(c->x[1]); t.find("ero") != t.npos) { printf("[brain] %llx %s\n", (unsigned long long)c->x[0], t.c_str()); fflush(stdout); }
    if (dumpdir()) { printf("[brain] %s\n", cs(c->x[1]).c_str()); fflush(stdout); } o_4dc2fb0(c); }
