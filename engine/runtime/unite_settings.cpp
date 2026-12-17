// UNITE's own pages in the F10 window: Bots (ranks, learning), Online (host / join), Events (which days and modes), and the app icon.
// The rows are saved in settings.ini; the game server reads the same file, the launcher too. Nothing here leaves this PC.
#include "../lan/unite_lan.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include "../third_party/imgui/imgui.h"
#include "pc_settings.h"
namespace {
const char* const V_RANK[] = {"auto", "beginner", "great", "expert", "veteran", "ultra", "master", "random", nullptr};
const char* const N_RANK[] = {"Automatic (your rank)", "Beginner", "Great", "Expert", "Veteran", "Ultra", "Master", "Random for each bot", nullptr};
const char* const V_SEAT[] = {"", "beginner", "great", "expert", "veteran", "ultra", "master", nullptr};
const char* const N_SEAT[] = {"Like the team", "Beginner", "Great", "Expert", "Veteran", "Ultra", "Master", nullptr};
const char* const V_ON[] = {"1", "0", nullptr}; const char* const N_ON[] = {"On", "Off", nullptr};
const char* const V_OFF[] = {"0", "1", nullptr}; const char* const N_OFF[] = {"Off", "On", nullptr};
const char* const V_NET[] = {"offline", "host", "join", nullptr}; const char* const N_NET[] = {"Only me (nothing is open)", "Host: friends join my game", "Join a friend's game", nullptr};
const char* const V_MODES[] = {"all", "calendar", nullptr}; const char* const N_MODES[] = {"All open", "Only on their event days", nullptr};
const unsigned R = PC_SET_RESTART;
#define SEAT(k, s, n) {k, "Bots", s, n, "The rank of this one seat, whatever the team's is.", "", V_SEAT, N_SEAT, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr}
const pc_setting k_rows[] = {
    {"ai.allies", "Bots", "Teams", "Your bot teammates", "How well your teammates play. Ranks differ in how often they look at the whole match, how far they look, which plays they know and how "
     "often they miss one. No rank gets stronger statistics. From the next match.", "auto", V_RANK, N_RANK, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr},
    {"ai.opponents", "Bots", "Teams", "Opponents", "How well the other team plays. From the next match.", "auto", V_RANK, N_RANK, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr},
    {"ai.mixed", "Bots", "Teams", "Mixed teams", "Each bot may be one rank above or below its team's, as in real matches.", "0", V_OFF, N_OFF, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr},
    {"ai.learning", "Bots", "Teams", "Bots get to know you", "Veteran bots and above remember your favourite Pokemon and pick against it; with team plays on they also prepare for your path and style. Kept in a small text file on this PC only; "
     "not used while friends play with you.", "1", V_ON, N_ON, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr},
    {"ai.assist", "Bots", "Teams", "The game's hidden help for bots", "The game secretly strengthens or weakens its bots by the score and by a level deficit, to keep matches close. Off: every bot plays with normal "
     "numbers and ranks differ only in what they do. Always off with friends. From the next match.", "0", V_OFF, N_OFF, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr},
    {"ai.strategy", "Bots", "Teams", "Team plays (experimental)", "Bots of Great and above plan together: objectives, defending, helping, trading goals, announcing it. In test matches this made strong bots slightly "
     "worse, so it is off. Callouts work either way. Alone only, from the next match.", "0", V_OFF, N_OFF, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr},
    SEAT("ai.ally2", "Single seats", "Teammate 2"), SEAT("ai.ally3", "Single seats", "Teammate 3"), SEAT("ai.ally4", "Single seats", "Teammate 4"), SEAT("ai.ally5", "Single seats", "Teammate 5"),
    SEAT("ai.opponent1", "Single seats", "Opponent 1"), SEAT("ai.opponent2", "Single seats", "Opponent 2"), SEAT("ai.opponent3", "Single seats", "Opponent 3"), SEAT("ai.opponent4", "Single seats", "Opponent 4"), SEAT("ai.opponent5", "Single seats", "Opponent 5"),
    {"net.mode", "Online", "Playing together", "Who can play", "Host: friends on your network join your game with the password below. Join: your game uses a friend's server instead of your own.", "offline", V_NET, N_NET, 0, 0, 0, R, nullptr, nullptr, nullptr, nullptr},
    {"net.internet", "Online", "Playing together", "Accept other networks too", "Off: only your home network and private networks (Tailscale and the like) can reach your game. On: also addresses from the internet, for a port you forwarded "
     "yourself. The traffic is not encrypted; use a good password.", "0", V_OFF, N_OFF, 0, 0, 0, R, nullptr, nullptr, nullptr, nullptr},
    {"events.modes", "Events", "Event battles", "Limited-time battles", "Halloween in Mer Stadium, Snowball Battle, Pika Party, Full-Fury Battle, Catch 'Em and the others in Quick Battle and Custom Battle.", "all", V_MODES, N_MODES, 0, 0, 0, R, nullptr, nullptr, nullptr, nullptr},
    // (set by the widgets below; no page: not shown as rows)
    {"net.name", "", "", "Your name for friends", nullptr, "Trainer", nullptr, nullptr, 0, 0, 0, PC_SET_KEYS | R, nullptr, nullptr, nullptr, nullptr},
    {"net.password", "", "", "Password", nullptr, "", nullptr, nullptr, 0, 0, 0, PC_SET_KEYS | R, nullptr, nullptr, nullptr, nullptr},
    {"net.address", "", "", "Friend's address", nullptr, "", nullptr, nullptr, 0, 0, 0, PC_SET_KEYS | R, nullptr, nullptr, nullptr, nullptr},
    {"net.port", "", "", "Port", nullptr, "33170", nullptr, nullptr, 0, 0, 0, PC_SET_KEYS | R, nullptr, nullptr, nullptr, nullptr},
    {"events.date", "", "", "Event days", nullptr, "", nullptr, nullptr, 0, 0, 0, PC_SET_KEYS | R, nullptr, nullptr, nullptr, nullptr},
    {"events.days", "", "", "Length of the event days", nullptr, "7", nullptr, nullptr, 0, 0, 0, PC_SET_KEYS | R, nullptr, nullptr, nullptr, nullptr},
    {"app.icon", "", "", "App icon", nullptr, "2021-07 Launch", nullptr, nullptr, 0, 0, 0, PC_SET_KEYS | R, nullptr, nullptr, nullptr, nullptr},
};
struct Add { Add() { pc_settings_add(k_rows, (int)(sizeof k_rows / sizeof k_rows[0])); } } g_add;

std::string root() { const char* e = getenv("UN_ROOT"); return e ? e : ""; }
std::string slurp(const std::filesystem::path& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }
std::string memory_file() { const char* e = getenv("UN_AI_MEMORY"); return e ? e : ""; }
// a text box for one setting; saved when the player leaves the box
void text_row(const char* key, const char* label, bool secret = false, const char* hint = "") {
    static std::string editing; static char b[200]; const char* now = pc_settings_get(key); ImGui::PushID(key); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(label); ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.42f); ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.75f);
    char v[200]; snprintf(v, sizeof v, "%s", editing == key ? b : now ? now : ""); bool ch = ImGui::InputTextWithHint("##t", hint, v, sizeof v, (secret && !ImGui::IsItemActive() ? ImGuiInputTextFlags_Password : 0)); bool act = ImGui::IsItemActive();
    if (act) { editing = key; snprintf(b, sizeof b, "%s", v); } (void)ch; if (ImGui::IsItemDeactivated() && editing == key) { for (char* c = b; *c; c++) if (*c == '#' || *c == '=' || (unsigned char)*c < 32) *c = '-'; pc_settings_set(key, b); editing.clear(); } ImGui::PopID();
}
// ---- Online
std::vector<lan::Seen> g_seen; std::mutex g_seen_m; std::atomic<int> g_search{0};   // 1 searching, 2 done
void online() {
    const std::string mode = pc_settings_get("net.mode"); ImGui::Spacing(); text_row("net.name", "Your name for friends");
    if (mode != "offline") text_row("net.password", "Password", true, mode == "host" ? "choose one for your friends" : "ask the host");
    if (mode == "host") {
        static std::vector<std::string> mine = [] { auto v = lan::addresses(); std::stable_partition(v.begin(), v.end(), [](const std::string& q) { return q.rfind("172.", 0) != 0; }); return v; }();   /* (172.x is mostly a virtual adapter of this PC: last) */ std::string a; for (auto& s : mine) a += (a.empty() ? "" : "   ") + s; const char* pw = pc_settings_get("net.password");
        ImGui::TextWrapped("Friends in your network find your game with the search. If not, they type one of these addresses: %s", a.empty() ? "(no network found)" : a.c_str());
        if (!pw || !*pw) ImGui::TextColored(ImVec4(1, .78f, .3f, 1), "Without a password everybody in your network can join.");
        ImGui::TextDisabled("Windows asks once whether the game may use your network: allow it for private networks."); }
    if (mode == "join") {
        text_row("net.address", "Friend's address", false, "empty: the one game found in your network"); int s = g_search; ImGui::BeginDisabled(s == 1);
        if (ImGui::Button(s == 1 ? "Searching..." : "Search my network")) { g_search = 1; std::thread([] { auto v = lan::discover(); { std::lock_guard<std::mutex> l(g_seen_m); g_seen = v; } g_search = 2; }).detach(); } ImGui::EndDisabled();
        std::lock_guard<std::mutex> l(g_seen_m); if (s == 2 && g_seen.empty()) { ImGui::SameLine(); ImGui::TextDisabled("No game found. Is your friend's game running, and set to Host?"); }
        for (auto& q : g_seen) { char t[200]; snprintf(t, sizeof t, "%s   (%s, %d playing%s)%s###%s", q.name.c_str(), q.address.c_str(), q.players, q.locked ? ", password" : "", q.same_version ? "" : "   other version", q.address.c_str()); if (ImGui::Selectable(t, q.address == pc_settings_get("net.address"))) pc_settings_set("net.address", q.address.c_str()); } }
    static double at = -9; static std::string st; if (ImGui::GetTime() - at > 1) { at = ImGui::GetTime(); const char* f = pc_settings_file(); st = f ? slurp(std::filesystem::path(f).parent_path() / "net-status.txt") : ""; }
    if (!st.empty()) { ImGui::SeparatorText("Right now"); std::istringstream i(st); std::string role, on, note, l; std::getline(i, role); std::getline(i, on); std::getline(i, note); ImGui::Text("%s%s", role == "host" ? "You are the host: " : on == "1" ? "" : "Offline: ", note.c_str()); while (std::getline(i, l)) ImGui::BulletText("%s", l.c_str()); }
}
// ---- Events: events.txt beside the game, "yyyy-mm-dd days  name" a line
struct Event { std::string date, name; int days; };
void events() {
    static std::vector<Event> v = [] { std::vector<Event> r; std::istringstream i(slurp(std::filesystem::u8path(root()) / "events.txt")); std::string l; while (std::getline(i, l)) { char d[16]; int n, at = 0; if (l.empty() || l[0] == '#') continue; if (sscanf(l.c_str(), "%10s %d %n", d, &n, &at) >= 2 && at) { while (!l.empty() && l.back() == '\r') l.pop_back(); r.push_back({d, l.substr(at), n}); } } return r; }();
    static char f[60]; const std::string now = pc_settings_get("events.date"); ImGui::SeparatorText("Event days"); ImGui::TextWrapped("The game's calendar can go back to any of these days; the log-in events, missions and shops of that time are then open. Your rank stays in its own season.");
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f); ImGui::InputTextWithHint("##find", "search", f, sizeof f); if (ImGui::Selectable("Normal (early 2025, goes round by itself)", now.empty())) pc_settings_set("events.date", "");
    auto low = [](std::string s) { for (char& c : s) c = (char)tolower((unsigned char)c); return s; }; std::string want = low(f), year;
    for (auto& e : v) { if (!want.empty() && low(e.name + " " + e.date).find(want) == std::string::npos) continue; if (e.date.substr(0, 4) != year) { year = e.date.substr(0, 4); ImGui::TextDisabled("%s", year.c_str()); } std::string t = e.date.substr(5) + "   " + e.name + "###" + e.date + e.name; if (ImGui::Selectable(t.c_str(), e.date == now)) { pc_settings_set("events.date", e.date.c_str()); pc_settings_set("events.days", std::to_string(e.days).c_str()); } }
    if (v.empty()) ImGui::TextDisabled("(events.txt is missing)");
}
// ---- Bots: what they remember
void bots() {
    ImGui::SeparatorText("What the bots remember about you"); static double at = -9; static std::string t; const std::string f = memory_file(); if (ImGui::GetTime() - at > 2) at = ImGui::GetTime(), t = f.empty() ? "" : slurp(std::filesystem::u8path(f)); static std::string said;
    if (t.empty()) ImGui::TextDisabled("Nothing yet."); else { ImGui::TextUnformatted(t.c_str()); if (ImGui::Button("Forget everything")) ImGui::OpenPopup("##forget"); ImGui::SameLine(); if (ImGui::Button("Copy")) (getenv("TOTK_NO_FOCUS") ? void() : ImGui::SetClipboardText(t.c_str())), said = "Copied."; ImGui::SameLine(); ImGui::TextDisabled("%s", said.c_str()); }
    if (ImGui::BeginPopup("##forget")) { ImGui::TextUnformatted("The bots start from nothing again. This cannot be undone."); if (ImGui::Button("Forget")) { std::error_code e; std::filesystem::remove(std::filesystem::u8path(f), e); at = -9; said = ""; ImGui::CloseCurrentPopup(); } ImGui::SameLine(); if (ImGui::Button("Keep")) ImGui::CloseCurrentPopup(); ImGui::EndPopup(); }
}
// ---- the app's icon: every .ico in the icons folder
void icons() {
    static std::vector<std::string> v = [] { std::vector<std::string> r; std::error_code e; for (auto& q : std::filesystem::directory_iterator(std::filesystem::u8path(root()) / "icons", e)) if (q.path().extension() == ".ico") { auto n = q.path().stem().u8string(); r.emplace_back(n.begin(), n.end()); } std::sort(r.begin(), r.end()); return r; }();
    ImGui::SeparatorText("App icon"); const std::string now = pc_settings_get("app.icon"); ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.6f);
    if (ImGui::BeginCombo("##icon", now == "none" ? "The Switch version's" : now.c_str())) { if (ImGui::Selectable("The Switch version's", now == "none")) pc_settings_set("app.icon", "none"); for (auto& n : v) { if (ImGui::Selectable(n.c_str(), n == now)) pc_settings_set("app.icon", n.c_str()); if (n == now) ImGui::SetItemDefaultFocus(); } ImGui::EndCombo(); }
    ImGui::TextDisabled("For the window and the taskbar, from the next start. Your own: put an .ico file into the icons folder.");
}
}  // namespace
void unite_page_extra(const char* page) { if (!strcmp(page, "Online")) online(); else if (!strcmp(page, "Events")) events(); else if (!strcmp(page, "Bots")) bots(); else if (!strcmp(page, "Game")) icons(); }
// rows of the engine's first game that do nothing in UNITE
bool unite_hidden(const char* key) {
    static const char* const K[] = {"graphics.preset", "graphics.dynamic_resolution", "graphics.upscaler_3d", "graphics.shader_seed", "graphics.shadow_scale", "graphics.soft_shadows", "graphics.contact_shadows", "graphics.scene_upscaler", "controls.gyro", "controls.mouse_aim", "controls.mouse_gyro",
        "controls.mouse_gyro_speed", "game.skip_opening", "game.temperature_unit", "controls.sprint_toggle", "controls.lock_toggle", "controls.mouse_aim_scale", "controls.mouse_wheel", "controls.mouse_map", "controls.mouse_map_speed", "controls.menu_keys", "controls.gyro_scale",
        "controls.ability.rotate_speed", "controls.stick_camera_speed", "controls.gameplay", "graphics.dlss_trails", "launcher.auto_update", "game.save_backups"}; for (auto k : K) if (!strcmp(k, key)) return true; return false;
}
bool pc_settings_learning() { char b[8]; return !pc_settings_copy("ai.learning", b, sizeof b) || b[0] != '0'; }
bool pc_settings_plays() { char b[8]; return pc_settings_copy("ai.strategy", b, sizeof b) && b[0] == '1'; }
bool pc_settings_assist() { char b[8]; return pc_settings_copy("ai.assist", b, sizeof b) && b[0] == '1'; }
