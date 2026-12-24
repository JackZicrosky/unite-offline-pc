// UNITE: the only words the game still hides in names and chat are racial slurs. Everything else is left alone, in every language.
// The list is written in ROT13 so nobody has to read it. '#' in front: only as a word of its own (with a plural s), else anywhere in a word.
#pragma once
#include <cstring>
#include <string>
#include <vector>
namespace words {
inline const char* const LIST[] = {"avttre", "avttn", "avttnu", "avtabt", "jrgonpx", "gbjryurnq", "enturnq", "wvtnobb", "cbepuzbaxrl", "cvpxnavaal", "mvccreurnq", "pheelzhapure", "puvatpubat", "tbyyvjbt",
    "#avttr", "#avtn", "#avttnm", "#puvax", "#puvaxl", "#puvaxvr", "#puvanzna", "#tbbx", "#fcvp", "#fcvpx", "#xvxr", "#xlxr", "#pbba", "#cnxv", "#wnc", "#qnexvr", "#qnexl", "#fnzob", "#ornare", "#erqfxva", "#fdhnj",
    "#vawha", "#obbat", "#xnssve", "#xnsve", "#jbc", "#qntb", "#cbynpx", "#ubaxl", "#ubaxvr", "#tlccb", "#jbt", "#urro", "#ulzvr", "#lvq", "#gneonol", "#artebvq"};
inline char16_t fold(char16_t c) {
    if (c >= 0xFF01 && c <= 0xFF5E) c -= 0xFEE0;                                  // full-width letters
    if (c >= 'A' && c <= 'Z') return c + 32;
    switch (c) { case '1': case '!': case '|': return 'i'; case '3': return 'e'; case '4': case '@': return 'a'; case '0': return 'o'; case '5': case '$': return 's'; case '7': return 't'; case '9': return 'g'; }
    return c;
}
inline bool letter(char16_t c) { return c >= 'a' && c <= 'z'; }
// Hides each slur in place with '*'; the number of words hidden. Dots, dashes and the like between letters do not help ("a.b.c"), nor
// do stretched letters: a letter written three times or more is tried as one and as two.
inline int mask(char16_t* t) {
    int hits = 0; static const std::vector<std::pair<std::string, bool>> L = [] { std::vector<std::pair<std::string, bool>> v; for (const char* w : LIST) { bool own = *w == '#'; std::string s; for (const char* p = w + own; *p; p++) s += (char)((*p - 'a' + 13) % 26 + 'a'); v.push_back({s, own}); } return v; }();
    for (int i = 0; t[i];) {
        struct Run { char c; int from, to, n; }; std::vector<Run> runs; int j = i; bool plain = true;
        for (; t[j]; j++) {
            const bool mark = t[j] == '!' || t[j] == '|', next = letter(fold(t[j + 1])) && t[j + 1] != '!' && t[j + 1] != '|'; const char16_t f = mark && !next ? u' ' : fold(t[j]);     // "!" is a letter only inside a word
            if (letter(f)) { if (f != t[j] && !(t[j] >= 'A' && t[j] <= 'Z')) plain = false; if (!runs.empty() && runs.back().c == (char)f) runs.back().to = j, runs.back().n++; else runs.push_back({(char)f, j, j, 1}); }
            else if ((t[j] == '.' || t[j] == '-' || t[j] == '_' || t[j] == '*' || t[j] == '\'') && !runs.empty() && letter(fold(t[j + 1]))) continue; else break; }
        if (runs.empty()) { i = j + 1; continue; }
        bool found = false, stretched = false; for (auto& q : runs) stretched |= q.n > 2;
        for (int as = 2; as >= (stretched ? 1 : 2) && !found; as--) {
            std::string w; std::vector<int> a, b; for (auto& q : runs) for (int k = 0, n = q.n > 2 ? as : q.n; k < n; k++) w += q.c, a.push_back(q.from), b.push_back(q.to);
            for (auto& q : L) { size_t p = 0; const std::string& s = q.first; int from = -1, to = -1;
                if (q.second) { if (w == s || w == s + "s" || w == s + "z" || w == s + "es") from = 0, to = (int)w.size(); }
                else while ((p = w.find(s, p)) != w.npos) {
                    const bool innocent = plain && ((p == 1 && w[0] == 's' && s.size() == 6) || w.compare(p + s.size(), 2, "rd") == 0);    // two ordinary English words that contain one
                    if (!innocent) { from = (int)p; to = (int)(p + s.size()); break; } p++; }
                if (from < 0) continue;
                static const char16_t tidy[] = u" and span"; int k = 0; while (tidy[k] && t[j + k] && fold(t[j + k]) == tidy[k]) k++; if (!tidy[k] && w[0] == 's') continue;      // (the saying)
                for (int x = a[from]; x <= b[to - 1]; x++) if (letter(fold(t[x]))) t[x] = '*';
                hits++; found = true; break; } }
        i = j;
    }
    return hits;
}
}  // namespace words
