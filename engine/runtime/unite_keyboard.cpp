// nn::swkbd (the Switch's on-screen keyboard) -> a small PC text box over the game window. UN_TEXT=<text> answers without one (tests).
#include "hle.h"
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
static std::string g_initial;
struct Ask { std::wstring text, prompt; int max; bool ok; };
static std::wstring wide(const char* s) { int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0); std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s, -1, w.data(), n); w.resize(n ? n - 1 : 0); return w; }
static BOOL CALLBACK find_game(HWND h, LPARAM out) {
    DWORD pid; GetWindowThreadProcessId(h, &pid); RECT r;
    if (pid == GetCurrentProcessId() && IsWindowVisible(h) && !GetWindow(h, GW_OWNER) && GetClientRect(h, &r) && r.right > 300) { *(HWND*)out = h; return FALSE; }
    return TRUE;
}
static INT_PTR CALLBACK proc(HWND d, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_INITDIALOG) {
        Ask* a = (Ask*)l; SetWindowLongPtrW(d, DWLP_USER, l); SetDlgItemTextW(d, 10, a->prompt.c_str()); SetDlgItemTextW(d, 11, a->text.c_str());
        SendDlgItemMessageW(d, 11, EM_LIMITTEXT, a->max, 0); SendDlgItemMessageW(d, 11, EM_SETSEL, 0, -1);
        HWND g = nullptr; EnumWindows(find_game, (LPARAM)&g); RECT r, q; GetWindowRect(d, &q);
        if (g && GetWindowRect(g, &r) && !IsIconic(g)) SetWindowPos(d, HWND_TOPMOST, (r.left + r.right - (q.right - q.left)) / 2, (r.top + r.bottom - (q.bottom - q.top)) / 2, 0, 0, SWP_NOSIZE);
        SetForegroundWindow(d); SetFocus(GetDlgItem(d, 11)); return FALSE;
    }
    if (m == WM_COMMAND && (LOWORD(w) == IDOK || LOWORD(w) == IDCANCEL)) {
        Ask* a = (Ask*)GetWindowLongPtrW(d, DWLP_USER); wchar_t b[1024]; GetDlgItemTextW(d, 11, b, 1024);
        if (LOWORD(w) == IDOK) a->text = b, a->ok = true;
        EndDialog(d, 0); return TRUE;
    }
    return FALSE;
}
static void put(std::vector<u16>& v, const wchar_t* s) { do v.push_back(*s); while (*s++); }
static void item(std::vector<u16>& v, u32 style, int x, int y, int w, int h, int id, u16 cls, const wchar_t* text) {
    if (v.size() & 1) v.push_back(0);
    style |= WS_CHILD | WS_VISIBLE; for (u32 q : {style, 0u}) v.push_back((u16)q), v.push_back((u16)(q >> 16));
    for (int q : {x, y, w, h, id}) v.push_back((u16)q);
    v.push_back(0xffff); v.push_back(cls); put(v, text); v.push_back(0);
}
static DWORD WINAPI box(void* p) {
    std::vector<u16> v; u32 st = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SETFONT | DS_MODALFRAME;
    for (u32 q : {st, (u32)WS_EX_TOPMOST}) v.push_back((u16)q), v.push_back((u16)(q >> 16));
    for (int q : {4, 0, 0, 220, 74}) v.push_back((u16)q);
    v.push_back(0); v.push_back(0); put(v, L"Pokémon Unite"); v.push_back(11); put(v, L"Segoe UI");
    item(v, SS_LEFT, 10, 8, 200, 12, 10, 0x82, L""); item(v, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 10, 24, 200, 16, 11, 0x81, L"");
    item(v, BS_DEFPUSHBUTTON | WS_TABSTOP, 100, 50, 52, 16, IDOK, 0x80, L"OK"); item(v, WS_TABSTOP, 158, 50, 52, 16, IDCANCEL, 0x80, L"Cancel");
    if (DialogBoxIndirectParamW(GetModuleHandleW(nullptr), (DLGTEMPLATE*)v.data(), nullptr, proc, (LPARAM)p) == -1) printf("[unite] text box failed: %lu\n", GetLastError());
    return 0;
}
HLE_AS(kb_preset, "_ZN2nn5swkbd10MakePresetEPNS0_14KeyboardConfigENS0_6PresetE") { memset((void*)c->x[0], 0, 0x3ac); g_initial.clear(); }
HLE_AS(kb_init8, "_ZN2nn5swkbd18SetInitialTextUtf8EPNS0_15ShowKeyboardArgEPKc") { g_initial = c->x[1] ? (const char*)c->x[1] : ""; }
HLE_AS(kb_initcfg, "_ZN2nn5swkbd24InitializeKeyboardConfigEPNS0_14KeyboardConfigE") { memset((void*)c->x[0], 0, 0x3ac); g_initial.clear(); }
HLE_AS(kb_init16, "_ZN2nn5swkbd14SetInitialTextEPNS0_15ShowKeyboardArgEPKDs") {
    char b[2048] = ""; if (c->x[1]) WideCharToMultiByte(CP_UTF8, 0, (const wchar_t*)c->x[1], -1, b, sizeof b, nullptr, nullptr);
    g_initial = b;
}
HLE_AS(kb_show, "_ZN2nn5swkbd12ShowKeyboardEPNS0_6StringERKNS0_15ShowKeyboardArgE") {
    u16* out = *(u16**)c->x[0]; u64 cap = ((u64*)c->x[0])[1] / 2; const u8* arg = (const u8*)c->x[1];
    int max = *(const int*)(arg + 0x3ac); if (max <= 0 || max > 500) max = 500;
    std::wstring prompt((const wchar_t*)(arg + 0x1a8)); if (prompt.empty() || prompt.size() > 256) prompt = L"Type your text, then press Enter.";
    Ask a{wide(g_initial.c_str()), prompt, max, false};
    if (const char* t = getenv("UN_TEXT")) a.text = wide(t), a.ok = true;
    else if (HANDLE h = CreateThread(nullptr, 0, box, &a, 0, nullptr)) { WaitForSingleObject(h, INFINITE); CloseHandle(h); }
    printf("[unite] text box (up to %d letters): %s\n", max, a.ok ? "answered" : "cancelled");
    if (!a.ok || !out || cap < 2) { c->x[0] = 159 | 1 << 9; return; }       // nn::swkbd::ResultCanceled
    if (arg[0x3bd]) {       // isUseUtf8
        c->x[0] = 0; *(u8*)out = 0; WideCharToMultiByte(CP_UTF8, 0, a.text.c_str(), -1, (char*)out, (int)(cap * 2), nullptr, nullptr); return;
    }
    size_t n = a.text.size(); if (n > cap - 1) n = cap - 1; memcpy(out, a.text.data(), n * 2); out[n] = 0; c->x[0] = 0;
}
