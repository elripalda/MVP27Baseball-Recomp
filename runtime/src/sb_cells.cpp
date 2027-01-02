// What the game writes into the lists of a dynasty's pages, line by line, and whose name that is: so that the runtime can put a school's logo into its line and tell more about the chosen one (sb_lists.inc).
// All of it stands in the game's own tables, nothing is made up.
#include "sb_cells.h"
#include "ee_runtime.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
extern u8* g_ram; extern std::string g_page_name; bool gs_in_menus();
static u32 rd32(u32 a) { u32 v = 0; if (a >= 0x100000 && a < EE_RAM_SIZE - 4 && !(a & 3)) std::memcpy(&v, g_ram + a, 4); return v; }
static u16 rd16(u32 a) { u16 v = 0; if (a >= 0x100000 && a < EE_RAM_SIZE - 2 && !(a & 1)) std::memcpy(&v, g_ram + a, 2); return v; }
static std::string wide(u32 a, int most) { std::string s; for (int i = 0; i < most; i++) { const u16 c = rd16(a + 2 * i); if (!c) break; s += c < 256 ? (char)c : c == 0x2019 ? '\'' : ' '; } return s; }
static std::mutex s_mx; static std::map<int, std::string> s_cell; static std::string s_of; static std::map<std::string, SbSchool> s_name; static unsigned s_changes = 0;
static std::string s_hint; static u32 s_g = 0; static int s_gx = 0, s_gy = 0;      // (a cell of the list, to find the list itself by)
static bool watched(const std::string& p) { for (const char* k : {"fes_ftop25rank.fel", "fes_standings.fel", "fes_leaders.fel", "fes_statsteam.fel", "fes_fconflineup2.fel"}) if (p == k) return true; return false; }
// the schools: rd(rd(0x857e70) + 48), see season_news in broadcast_ee.cpp
static void schools() {
    const u32 li = rd32(0x19d864), size = li >> 16 == 0x2409 && (li & 0xffff) >= 728 && (li & 0xffff) < 2048 ? li & 0xffff : 728, db = rd32(0x857e70), D = rd32(db + 48), n = rd32(D + 4), base = rd32(D), P = rd32(rd32(db + 76) + 8), cl = rd32(db + 40), cn = rd32(cl + 8), cat = rd32(cl + 16);
    s_name.clear(); if (!base || n < 2 || n > 511) return;
    for (u32 i = 1; i < n; i++) { const u32 q = base + size * i; SbSchool s; s.name = wide(q + 8, 24); s.abbr = wide(q + 56, 8); s.id = rd32(q + 0xa4) >> 1 & 511; const u32 c = rd32(q + 0xa0) >> 6 & 31, k = P ? rd32(P + 4 * i) : 0; if (c && c <= cn && cn < 64 && cat) s.conf = wide(cat + 152 * (c - 1) + 78, 16); s.rank = k >= 1 && k < 1000 ? (int)k : 0; if (s.name.empty()) continue; s_name[s.name] = s; if (!s.abbr.empty()) s_name.emplace("|" + s.abbr, s); }
}
// the mod's sentence below the list, a text part HINT: its number in the language file stands at +0x48, or its words where +0x44 points
static void hint(u32 from) {
    extern bool g_mod_pages; static const char* const T[4] = {"LEFT / RIGHT: MORE PAGES  L1: BUBBLE  R1: TOUGHEST PLACES", "UP / DOWN: PICK A SERIES  SELECT: DROP ITS GAMES", "LEFT / RIGHT: MORE CHOICES", "LOCKED: THE SEASON HAS STARTED"};
    s_hint = g_mod_pages ? T[0] : ""; static u32 at = 0; auto is = [](u32 a) { return rd32(a + 12) == 0x544e4948 && !g_ram[a + 16] && g_ram[a + 11] < 0x80; };
    if (!at || !is(at)) { at = 0; for (u32 d = 0; d < 0x40000 && !at; d += 4) for (int s = 0; s < 2; s++) { const u32 a = s ? from - d : from + d; if (a >= 0x100000 && a < EE_RAM_SIZE - 0x100 && is(a)) { at = a; break; } } }
    if (std::getenv("MVP_CELLS")) std::fprintf(stderr, "[hint] at %x, number %d, words at %x\n", at, at ? (int)rd32(at + 0x48) : 0, at ? rd32(at + 0x44) : 0);
    if (!at) return; const int n = (int)rd32(at + 0x48); if (n >= 30501 && n <= 30504) { s_hint = T[n - 30501]; return; } const u32 p = rd32(at + 0x44); if (p < 0x100000 || p > EE_RAM_SIZE - 256 || p & 1) return; const std::string w = wide(p, 90); if (w.find(": ") != std::string::npos) s_hint = w;
}
std::string sb_hint_text() { std::lock_guard<std::mutex> l(s_mx); return s_of == g_page_name && s_of == "fes_ftop25rank.fel" ? s_hint : std::string(); }
// The list on the left shows seven men at a time; the game keeps all of them in one block of its heap: a line for each, in it four texts of 100 letters
static bool man_at(u32 a, SbMan& m) { m = {wide(a, 6), wide(a + 200, 28), wide(a + 400, 4), wide(a + 600, 8)}; static const char* const P[] = {"C", "1B", "2B", "3B", "SS", "LF", "CF", "RF", "DH", "P", "SP"}; for (const char* p : P) if (m.pos == p) return m.name.size() > 1 && !m.rest.empty(); return false; }
std::vector<SbMan> sb_lineup() {
    std::vector<SbMan> v; { std::lock_guard<std::mutex> l(s_mx); if (s_of != g_page_name || s_of != "fes_fconflineup2.fel") return v; for (int y = 0; y < 7; y++) { SbMan m; auto t = [&](int x) { auto i = s_cell.find(x * 100 + y); return i == s_cell.end() ? std::string() : i->second; }; m = {t(0), t(1), t(2), t(3)}; if (m.pos.empty() || m.name.empty()) break; v.push_back(m); } }
    if (v.empty() || v[0].pos == "SP") return v; static u32 at = 0; auto block = [&](u32 a) { if ((rd32(a) & 0xffff) != 0x424d || rd32(a + 4) != 9 * 800) return false; SbMan m; int same = 0; for (int i = 0; i < 9; i++) { if (!man_at(a + 16 + 800 * i, m) || m.pos == "SP") return false; for (auto& q : v) same += q.name == m.name; } return same >= (int)v.size(); };
    if (!at || !block(at)) { static int wait = 0; if (at) wait = 0; at = 0; if (wait-- > 0) return v; wait = 40; for (u32 a = 0x1000000; a < 0x4000000 && !at; a += 4) if (rd32(a + 4) == 9 * 800 && block(a)) at = a; if (!at) return v; }
    std::vector<SbMan> w(9); for (int i = 0; i < 9; i++) man_at(at + 16 + 800 * i, w[i]); return w;
}
void sb_cell_text(u32 node, u32 str) {                          // a cell is a group XnYn with one text in it
    if (!g_page_name.compare(0, 12, "fes_calendar") && str >= 0x100000 && str < EE_RAM_SIZE - 40 && !(str & 1)) { const std::string t = wide(str, 12); if (t == "1st Game" || t == "2nd Game") { const char* n = t[0] == '1' ? "Game 1" : "Game 2"; for (int i = 0; i < 7; i++) { const u16 c = (u8)n[i]; std::memcpy(g_ram + str + 2 * i, &c, 2); } } return; }      // (two games on a day: one short line)
    if (!watched(g_page_name) || node < 0x100000 || node >= EE_RAM_SIZE - 64) return; const u32 g = node - 0x58; const bool cell = g >= 0x100000 && g < EE_RAM_SIZE - 64 && g_ram[g + 12] == 'X' && g_ram[g + 13] >= '0' && g_ram[g + 13] <= '9' && g_ram[g + 14] == 'Y' && rd32(g + 4) == node;
    if (!cell && g_ram[node + 12] == 'T' && g_ram[node + 13] == 'X' && g_ram[node + 14] >= '1' && g_ram[node + 14] <= '9' && !g_ram[node + 15]) { const std::string t = wide(str, 60); std::lock_guard<std::mutex> l(s_mx); s_cell[-(g_ram[node + 14] - '0')] = t; return; }      // (a heading TXn; in some lists the text of a cell has such a name too)
    if (!cell) return;
    int y = 0; for (u32 i = 15; i < 18 && g_ram[g + i] >= '0' && g_ram[g + i] <= '9'; i++) y = y * 10 + g_ram[g + i] - '0'; const std::string t = wide(str, 60);
    int grid = 0; if (g_page_name == "fes_fconflineup2.fel") {            // two lists side by side, CELL1 and CELL2 (its columns count from 10 on): the nodes lie in memory as in the layout, a list right before its cells
        static std::map<u32, int> of; auto i = of.find(g); if (i != of.end() && rd32(g - i->second % 65536 * 4 + 12) != 0x4c4c4543) of.clear(), i = of.end(); if (i == of.end()) { int k = 1; while (k < 16000 && !(rd32(g - 4 * k + 12) == 0x4c4c4543 && (rd32(g - 4 * k + 16) & 0xffff) - 0x31 < 2)) k++; if (k == 16000) return; i = of.emplace(g, k + 65536 * (int)((rd32(g - 4 * k + 16) & 0xff) - 0x31)).first; }
        grid = 10 * (i->second / 65536);
    }
    std::lock_guard<std::mutex> l(s_mx); if (s_of != g_page_name) { s_of = g_page_name; s_cell.clear(); schools(); s_g = 0; } s_g = g; s_gx = g_ram[g + 13] - '0'; s_gy = y; if (s_of == "fes_ftop25rank.fel" && !grid && g_ram[g + 13] == '0' && !y) hint(g); std::string& o = s_cell[(grid + g_ram[g + 13] - '0') * 100 + y]; if (o != t) { o = t, s_changes++; static const bool say = std::getenv("MVP_CELLS"); if (say) std::fprintf(stderr, "[cell] X%dY%d %s\n", grid + g_ram[g + 13] - '0', y, t.c_str()); }
}
std::string sb_cell(int x, int y) { std::lock_guard<std::mutex> l(s_mx); auto i = s_cell.find(y < 0 ? -x : x * 100 + y); return i == s_cell.end() || s_of != g_page_name ? std::string() : i->second; }
// The game writes the words of a long list once, all of its lines (the Top 25: 25, 12 of them are to be seen), and moves the cells when it scrolls. The list: +0x4c lines,
// +0x50 columns, +0x5c lines to be seen, +0x64 lines that always stay (a heading), +0x74 how far it is scrolled, +0x9c its cells, line by line (0x1f6758, 0x1fa4d8)
int sb_row(int line) {
    std::lock_guard<std::mutex> l(s_mx); if (line < 0 || !s_g || s_of != g_page_name || (s_of != "fes_ftop25rank.fel" && s_of != "fes_standings.fel")) return line;
    static u32 at = 0, none = 0; static int wait = 0; auto is = [](u32 a) { const u32 n = rd32(a + 0x4c), c = rd32(a + 0x50), t = rd32(a + 0x9c); return c > (u32)s_gx && c < 64 && n > (u32)s_gy && n < 100 && t && rd32(t + 4 * (s_gy * c + s_gx)) == s_g; };
    if (!at || !is(at)) {                                          // it lies right before its cells, as in the layout
        at = 0; if (none == s_g && wait-- > 0) return line; for (u32 d = 4; d < 0x40000 && !at; d += 4) { if (is(s_g - d)) at = s_g - d; else if (is(s_g + d)) at = s_g + d; }
        if (std::getenv("MVP_CELLS")) std::fprintf(stderr, "[list] at %x, cell X%dY%d at %x\n", at, s_gx, s_gy, s_g); if (!at) { none = s_g; wait = 600; return line; }
    }
    if (rd32(at + 0x88) & 4) return line;                          // (this kind writes the words again instead)
    const int n = (int)rd32(at + 0x4c), seen = (int)rd32(at + 0x5c), stay = (int)rd32(at + 0x64), off = (int)rd32(at + 0x74); if (seen < 1 || seen > n || stay < 0 || stay > seen || off < 0 || off > n - seen) return line;
    return line >= seen ? -1 : line < stay ? line : line + off;
}
bool sb_school_of(const std::string& n, SbSchool& s) { std::lock_guard<std::mutex> l(s_mx); auto i = s_name.find(n); if (i == s_name.end()) i = s_name.find("|" + n); if (i == s_name.end()) return false; s = i->second; return true; }
// Tests: a recorded page (--gs-replay) with the game's memory of that moment and the texts of its lists ("[cell] X0Y0 text", a line each)
void sb_cells_replay() {
    const char *r = std::getenv("MVP_REPLAY_RAM"), *t = std::getenv("MVP_REPLAY_CELLS"); if (!t) return; if (!g_ram) g_ram = (u8*)std::calloc(1, EE_RAM_SIZE + 64);
    if (FILE* f = r ? std::fopen(r, "rb") : nullptr) { if (std::fread(g_ram, 1, EE_RAM_SIZE, f)) {} std::fclose(f); } std::lock_guard<std::mutex> l(s_mx); s_of = g_page_name; s_cell.clear(); schools();
    if (FILE* f = std::fopen(t, "r")) { char b[200]; int x, y, n; while (std::fgets(b, sizeof b, f)) if (n = 0, std::sscanf(b, "[cell] X%dY%d %n", &x, &y, &n) == 2 && n) { std::string s = b + n; while (!s.empty() && s.back() == '\n') s.pop_back(); s_cell[y < 0 ? -x : x * 100 + y] = s; } std::fclose(f); }
}
