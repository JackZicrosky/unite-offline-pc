// Pokémon Unite.exe: starts the private database and game server (this PC only), then the game; closes both with the game.
#define UNICODE
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include "../engine/lan/unite_lan.h"
#include <string>
#pragma comment(lib, "ws2_32") 
#pragma comment(lib, "user32")
#pragma comment(lib, "gdi32")
using std::wstring;
static wstring R, g_icon; static HANDLE g_job; static HWND g_wnd; static const wchar_t *g_text = L"Starting the server\u2026", *g_new = L"New save: starting the server\u2026"; static const wchar_t TITLE[] = L"Pok\u00e9mon Unite";
static std::string u8(const wstring &w) { std::string s(WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), 0, 0, 0, 0), 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), (int)s.size(), 0, 0); return s; }
static wstring wide(const std::string &s) { wstring w(MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), 0, 0), 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), (int)w.size()); return w; }
static std::string read(const wstring &f) { std::string t; HANDLE h = CreateFileW(f.c_str(), GENERIC_READ, 7, 0, OPEN_EXISTING, 0, 0); if (h == INVALID_HANDLE_VALUE) return t; char b[4096]; DWORD n; while (ReadFile(h, b, sizeof b, &n, 0) && n) t.append(b, n); CloseHandle(h); return t; }
static void write(const wstring &f, const std::string &t) { HANDLE h = CreateFileW(f.c_str(), GENERIC_WRITE, 3, 0, CREATE_ALWAYS, 0, 0); if (h == INVALID_HANDLE_VALUE) return; DWORD n; WriteFile(h, t.data(), (DWORD)t.size(), &n, 0); CloseHandle(h); }
static std::string setting(const std::string &file, const char *key, const char *def) {           // one value of settings.ini: "key = value  # label"
    std::string out = def; size_t at = 0; while (at < file.size()) { size_t e = file.find('\n', at); if (e == std::string::npos) e = file.size(); std::string l = file.substr(at, e - at); at = e + 1; l = l.substr(0, l.find(" #")); size_t q = l.find('='); if (q == std::string::npos || l[0] == '#') continue;
        auto trim = [](std::string t) { size_t a = t.find_first_not_of(" \t\r"), b = t.find_last_not_of(" \t\r"); return a == std::string::npos ? std::string() : t.substr(a, b - a + 1); }; if (trim(l.substr(0, q)) == key) { auto v = trim(l.substr(q + 1)); out = v.empty() ? def : v; } } return out; }
static lan::Host g_host; static lan::Guest g_guest;
static bool port(int p) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0); u_long nb = 1; ioctlsocket(s, FIONBIO, &nb);
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons((u_short)p); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    connect(s, (sockaddr *)&a, sizeof a); fd_set w; FD_ZERO(&w); FD_SET(s, &w); timeval t{0, 200000};
    bool ok = select(0, nullptr, &w, nullptr, &t) == 1; closesocket(s); return ok;
}
static void pump_messages() { MSG m; while (PeekMessageW(&m, 0, 0, 0, PM_REMOVE)) TranslateMessage(&m), DispatchMessageW(&m); }
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps; HDC d = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); int u = GetDpiForWindow(h);
        auto px = [&](int v) { return MulDiv(v, u, 96); };
        FillRect(d, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
        HICON i = g_icon.empty() ? nullptr : (HICON)LoadImageW(0, g_icon.c_str(), IMAGE_ICON, 256, 256, LR_LOADFROMFILE); if (!i) i = (HICON)LoadImageW(GetModuleHandleW(0), MAKEINTRESOURCEW(1), IMAGE_ICON, 256, 256, 0); DrawIconEx(d, px(20), px(20), i, px(96), px(96), 0, 0, DI_NORMAL); DestroyIcon(i);
        SetBkMode(d, TRANSPARENT);
        auto text = [&](const wchar_t *s, int y, int size, int weight, COLORREF c) {
            HFONT f = CreateFontW(-px(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); HGDIOBJ o = SelectObject(d, f);
            RECT t{px(134), px(y), r.right - px(12), r.bottom}; SetTextColor(d, c); DrawTextW(d, s, -1, &t, DT_SINGLELINE); SelectObject(d, o); DeleteObject(f); };
        text(TITLE, 36, 22, 600, RGB(255, 255, 255)); text(g_text, 70, 14, 400, RGB(190, 190, 190)); EndPaint(h, &ps); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static void say(const wchar_t *t) { g_text = t; if (g_wnd) InvalidateRect(g_wnd, 0, FALSE), UpdateWindow(g_wnd); }
static HANDLE run(wstring cmd, const wstring &cwd, const wstring &log, DWORD flags, DWORD *pid = nullptr) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE o = CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, &sa, CREATE_ALWAYS, 0, 0), n = CreateFileW(L"NUL", GENERIC_READ, 3, &sa, OPEN_EXISTING, 0, 0);
    STARTUPINFOW si{sizeof si}; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = si.hStdError = o; si.hStdInput = n; PROCESS_INFORMATION p{};
    BOOL ok = CreateProcessW(0, cmd.data(), 0, 0, TRUE, flags | CREATE_NO_WINDOW | CREATE_SUSPENDED, 0, cwd.c_str(), &si, &p); CloseHandle(o); CloseHandle(n);
    if (!ok) return nullptr;
    AssignProcessToJobObject(g_job, p.hProcess); ResumeThread(p.hThread); CloseHandle(p.hThread); if (pid) *pid = p.dwProcessId; return p.hProcess;
}
static bool wait_port(int p, HANDLE h, int secs) {
    for (ULONGLONG end = GetTickCount64() + secs * 1000; GetTickCount64() < end;) { if (port(p)) return true; if (WaitForSingleObject(h, 100) == WAIT_OBJECT_0) return false; pump_messages(); }
    return false;
}
static bool g_test;
static int fail(const wstring &t) { if (g_test) { HANDLE f = CreateFileW((R + L"server\\work\\test-error.txt").c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0); DWORD n; WriteFile(f, t.data(), (DWORD)t.size() * 2, &n, 0); CloseHandle(f); return 1; }
    if (g_wnd) ShowWindow(g_wnd, SW_HIDE); MessageBoxW(0, t.c_str(), TITLE, MB_ICONERROR); return 1; }
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR args, int) {
    HANDLE mx = CreateMutexW(0, TRUE, L"PokemonUniteLocalLauncher"); if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WSADATA wd; WSAStartup(MAKEWORD(2, 2), &wd);
    wchar_t p[MAX_PATH]; GetModuleFileNameW(0, p, MAX_PATH); R = p; R.resize(R.rfind(L'\\') + 1);
    g_job = CreateJobObjectW(0, 0); JOBOBJECT_EXTENDED_LIMIT_INFORMATION j{}; j.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE; SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &j, sizeof j);
    const bool test = g_test = wcsstr(args, L"--test"), fresh = wcsstr(args, L"--save=new");   // fresh: the second save, which starts from nothing (its own database and user data)
               // (my checks: a silent window that does not take the focus)
    const wstring G = R + L"v1.17.2\\", U = G + L"run\\", SET = U + (test ? L"settings-test.ini" : L"settings.ini"); const std::string cfg = read(SET); auto get = [&](const char *k, const char *d) { return setting(cfg, k, d); };
    { wstring n = wide(get("app.icon", "2021-07 Launch")); if (!n.empty() && n.find_first_of(L"\\/:") == wstring::npos) { g_icon = R + L"icons\\" + n + L".ico"; if (GetFileAttributesW(g_icon.c_str()) == INVALID_FILE_ATTRIBUTES) g_icon.clear(); } }
    WNDCLASSW wc{}; wc.lpfnWndProc = proc; wc.hInstance = inst; wc.lpszClassName = L"UniteLauncher"; wc.hIcon = g_icon.empty() ? nullptr : (HICON)LoadImageW(0, g_icon.c_str(), IMAGE_ICON, 0, 0, LR_LOADFROMFILE | LR_DEFAULTSIZE); if (!wc.hIcon) wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)); wc.hCursor = LoadCursorW(0, IDC_WAIT); RegisterClassW(&wc);
    int u = GetDpiForSystem(), w = MulDiv(400, u, 96), h = MulDiv(136, u, 96);
    if (fresh) g_text = g_new;
    if (!test) {                                          // (a test run shows nothing at all)
        g_wnd = CreateWindowExW(0, wc.lpszClassName, TITLE, WS_POPUP, (GetSystemMetrics(SM_CXSCREEN) - w) / 2, (GetSystemMetrics(SM_CYSCREEN) - h) / 2, w, h, 0, 0, inst, 0);
        ShowWindow(g_wnd, SW_SHOW); UpdateWindow(g_wnd); }
    pump_messages();

    const wstring S = R + L"server\\", W = S + L"work\\", B = S + L"src\\src\\SpiritUnite.Core\\bin\\Release\\net10.0\\";
    HANDLE db = nullptr, srv = nullptr; DWORD dbpid = 0;
    SetEnvironmentVariableW(L"UNITE_SETTINGS", SET.c_str()); SetEnvironmentVariableW(L"NXR_SETTINGS", SET.c_str()); SetEnvironmentVariableW(L"UN_AI_KNOWLEDGE", (R + L"ai-knowledge.txt").c_str()); SetEnvironmentVariableW(L"UN_ROOT", R.c_str()); SetEnvironmentVariableW(L"UNITE_META", (R + L"ai-meta.txt").c_str()); SetEnvironmentVariableW(L"UN_AI_MEMORY", (U + (test ? L"ai-memory-test.txt" : L"ai-memory.txt")).c_str()); if (!g_icon.empty()) SetEnvironmentVariableW(L"UN_ICON", g_icon.c_str());
    SetEnvironmentVariableW(L"UNITE_SAVE", fresh ? L"new" : nullptr);
    const std::string mode = get("net.mode", "offline"), me = get("net.name", "Trainer"), pw = get("net.password", ""); const wstring status = U + L"net-status.txt"; DeleteFileW(status.c_str()); static std::string note; static std::mutex nm; bool join = false;
    auto say_net = [](const std::string &t) { std::lock_guard<std::mutex> l(nm); note = t; };
    while (mode == "join") {                                // a friend's game: their server, reached through the tunnel (engine/lan)
        std::string to = get("net.address", ""); say(L"Joining your friend\u2026"); pump_messages(); lan::start(); if (to.empty()) { auto v = lan::discover(); if (v.size() == 1) to = v[0].address; }   // (no address: the one host in this network)
        lan::split(to, g_guest.host, g_guest.port); g_guest.name = me; g_guest.password = pw; g_guest.log = say_net; int r = to.empty() ? (int)lan::NO_HOST : g_guest.join();
        if (!r) { join = true; if (!g_guest.knowledge.empty()) write(U + L"ai-knowledge-host.txt", g_guest.knowledge), SetEnvironmentVariableW(L"UN_AI_KNOWLEDGE", (U + L"ai-knowledge-host.txt").c_str()); SetEnvironmentVariableW(L"UN_SERVER_IP", L"127.0.0.2"); say_net("connected to " + g_guest.host_name); break; }
        if (test) return fail(L"join: " + wide(lan::text(r)));
        int a = MessageBoxW(g_wnd, (L"Your friend's game could not be joined: " + wide(lan::text(r)) + L".\n\nYes: try again\nNo: play on your own this time\nCancel: close").c_str(), TITLE, MB_YESNOCANCEL | MB_ICONINFORMATION); if (a == IDCANCEL) return 0; if (a == IDNO) break; }

    if (!join && !port(33071)) {
        db = run(L"\"" + S + L"mariadb\\bin\\mariadbd.exe\" \"--defaults-file=" + W + (test ? (fresh ? L"my-new-test.ini" : L"my-test.ini") : fresh ? L"my-new.ini" : L"my.ini") + L"\" --console", S, W + L"db.log", 0, &dbpid);
        if (!db || !wait_port(33071, db, 60)) return fail(L"The save database did not start.\nDetails: " + W + L"db.log");
    }
    if (!join && !port(10002)) {
        SetEnvironmentVariableW(L"DOTNET_ROOT", (S + L"dotnet").c_str()); SetEnvironmentVariableW(L"DOTNET_CLI_TELEMETRY_OPTOUT", L"1"); SetEnvironmentVariableW(L"DOTNET_MULTILEVEL_LOOKUP", L"0");
        srv = run(L"\"" + S + L"dotnet\\dotnet.exe\" \"" + B + L"SpiritUnite.Core.dll\"", B, W + L"game.log", 0);
        if (!srv || !wait_port(10002, srv, 90)) return fail(L"The game server did not start.\nDetails: " + W + L"game.log");
    }
    if (mode == "host") {
        g_host.name = me; g_host.password = pw; g_host.knowledge = read(R + L"ai-knowledge.txt"); g_host.internet = get("net.internet", "0") == "1"; int q = atoi(get("net.port", "33170").c_str()); if (q > 1023 && q < 65536) g_host.port = (uint16_t)q; g_host.log = say_net;
        if (g_host.open(test ? htonl(INADDR_LOOPBACK) : INADDR_ANY)) say_net("waiting for friends"); else { say_net("port " + std::to_string(g_host.port) + " is in use: friends cannot join"); if (!test) MessageBoxW(g_wnd, (L"Port " + std::to_wstring(g_host.port) + L" is already in use, so friends cannot join this time. You can play as usual.").c_str(), TITLE, MB_ICONINFORMATION); } }
    if (join || mode == "host") std::thread([status, join] { for (std::string was;; Sleep(1000)) { std::string t = join ? std::string("join\n") + (g_guest.online ? "1" : "0") + "\n" : "host\n1\n"; { std::lock_guard<std::mutex> l(nm); t += note + "\n"; } if (!join) for (auto &p : g_host.players()) t += p + "\n"; if (t != was) write(status, t), was = t; } }).detach();   // (F10, page Online, shows it)
    say(fresh ? L"New save: starting the game\u2026" : L"Starting the game\u2026"); pump_messages();
    for (const wchar_t *d : {L"userdata", L"userdata-new", L"overlay", L"crashes", L"cache"}) CreateDirectoryW((U + d).c_str(), 0);
    CreateDirectoryW((R + L"Screenshots").c_str(), 0);
    auto set = [](const wchar_t *k, const wstring &v) { SetEnvironmentVariableW(k, v.empty() ? nullptr : v.c_str()); };
    if (!test) set(L"TOTK_PRIORITY", L"normal");   // (without it the engine puts itself at idle priority, whatever it was started with)
    set(L"VULKAN_SDK", L""); set(L"TOTK_IMG", G + L"img"); set(L"TOTK_ROMFS", U + L"romfs-none"); set(L"TOTK_ROMFS_PACK", G + L"romfs.bin"); set(L"TOTK_USERDATA", U + (test ? (fresh ? L"userdata-new-test" : L"userdata-test") : fresh ? L"userdata-new" : L"userdata"));   // (my checks never touch the real trainer)
   
    set(L"TOTK_OVERLAY", U + L"overlay"); set(L"TOTK_CRASH_DIR", U + L"crashes"); if (!test) set(L"TOTK_PC_SHOT_DIR", R + L"Screenshots"); set(L"TOTK_DLSS_FG", L"0"); set(L"TOTK_FSR_FG", L"0"); set(L"TOTK_PAUSE_UNFOCUSED", L"0"); set(L"TOTK_RENDER_RES", L"1920x1080"); set(L"TOTK_RES_SCALE", L"auto");
    if (test) { set(L"TOTK_AUDIO", L"null"); set(L"TOTK_NO_FOCUS", L"1"); set(L"UN_OFFSCREEN", L"1"); if (!GetEnvironmentVariableW(L"NX_SET_DISPLAY_WINDOW_MODE", p, MAX_PATH)) set(L"NX_SET_DISPLAY_WINDOW_MODE", L"windowed"); }
    HANDLE g = run(L"\"" + G + L"rt\\unite.exe\" \"" + G + L"img\"", U, U + L"out.txt", test ? BELOW_NORMAL_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS); DWORD code = 0;
    if (!g) return fail(L"The game could not be started:\n" + G + L"rt\\unite.exe");
    for (int i = 0; i < 80 && WaitForSingleObject(g, 100) == WAIT_TIMEOUT; i++) { pump_messages(); if (FindWindowW(L"TotKRecomp", nullptr)) break; }
    if (g_wnd) DestroyWindow(g_wnd); g_wnd = nullptr; WaitForSingleObject(g, INFINITE); GetExitCodeProcess(g, &code);
    if (srv) { TerminateProcess(srv, 0); WaitForSingleObject(srv, 5000); }
    if (db) {                                            // a clean stop of the database: the event it listens to on Windows
        HANDLE e = OpenEventW(EVENT_MODIFY_STATE, FALSE, (L"MySQLShutdown" + std::to_wstring(dbpid)).c_str()); if (e) SetEvent(e), WaitForSingleObject(db, 15000);
    }
    if (code) { wchar_t t[16]; wsprintfW(t, L"0x%08X", code); return fail(wstring(L"The game closed unexpectedly (") + t + L").\nDetails are in " + U + L"crashes"); }
    return 0;
}
