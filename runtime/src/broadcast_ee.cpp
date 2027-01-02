// What the broadcast graphics (broadcast.cpp) show, read from the game once a frame. The names in capitals are those of the game's own layouts whose
// functions showed where a number comes from (tools: the recompiled f_0025....).
#include "school_names.h"
#include "broadcast.h"
#include "ee_ops.h"
#include "ee_runtime.h"
#include "settings.h"
#include "pad.h"
#include <random>
#include <atomic>
#include <ctime>
#include <functional>
#include <unordered_map>
#include <map>
#include <set>
#include <memory>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
void f_0025a7c0(EEContext*); void f_0025c608(EEContext*); void f_0025c578(EEContext*); void f_003bf270(EEContext*); void f_003bf0e0(EEContext*); void f_003bf1a8(EEContext*); void f_00216168(EEContext*); void f_002163d8(EEContext*); void f_001bf378(EEContext*);
void f_003be230(EEContext* c); void f_00173238(EEContext* c); void f_0039c688(EEContext* c); void f_003a3968(EEContext* c); void f_0048c1a8(EEContext* c); void f_0025c2b0(EEContext* c);
void f_004c85c8(EEContext*); void f_002fa138(EEContext*); void f_0020f818(EEContext*); void f_0020f710(EEContext*); void f_0020f7a0(EEContext*); void f_00210d58(EEContext*); void f_0025c6a0(EEContext*); void f_0025c720(EEContext*); void f_0025c7a8(EEContext*); void f_0025c828(EEContext*); void f_001ae608(EEContext*); void f_001c19d8(EEContext*); void f_001c1a90(EEContext*); void f_001af4d8(EEContext*); void f_001aefc8(EEContext*);
bool gs_team_colors(int id, u32& a, u32& b);                          // team_art.inc
static bool ok(u32 a) { return a >= 0x100000 && a < EE_RAM_SIZE && !(a & 3); }
static u32 rd(u32 a) { return ok(a) ? ee_rd<u32>(a) : 0; }
static u8 rb(u32 a) { return a >= 0x100000 && a < EE_RAM_SIZE ? ee_rd<u8>(a) : 0; }
static std::string wide(u32 a, int most = 40) { std::string s; for (int i = 0; i < most; i++) { const u32 c = ee_rd<u16>(a + 2 * i); if (!c) break; if (c > 31 && c < 256) s += (char)c; } return s; }
static std::string narrow(u32 a, int most = 32) { std::string s; for (int i = 0; i < most; i++) { const u8 c = ee_rd<u8>(a + i); if (!c) break; if (c > 31) s += (char)c; } return s; }
static u32 call(EEContext* c, void (*f)(EEContext*), std::initializer_list<u32> a) { int i = 4; for (u32 v : a) c->r[i++].SD[0] = (s32)v; LINK(31, 0x26e7f0); f(c); return c->r[2].UW[0]; }
// Schools that go by another name than the one in the game's data (school_names.h). The game has one list of all schools in its memory, from the mod, from the disc or from a dynasty that was saved; menus, schedules and the
// graphics of a game take the name from there. So it is put right there, as soon as a list has come in (checked at every vsync): saves and the mod stay as they are. What a school is known by inside is its number
static bool school_rename(u32 at, int room) {      // at: a name of 16-bit letters with room for so many
    const SchoolName* k = school_find(wide(at, room), false); if (!k) return false; const int n = std::min(room - 1, (int)std::strlen(k->now)); for (int i = 0; i < room; i++) ee_wr<u16>(at + 2 * i, i < n ? (u8)k->now[i] : 0);
    if (k->code && !ee_rd<u16>(at + 2 * room)) for (int i = 0, m = (int)std::strlen(k->code); i < 8; i++) ee_wr<u16>(at + 2 * (room + i), i < m ? (u8)k->code[i] : 0); return true;      // (the code stands right behind the name)
}
static void school_names_tick() {
    static u32 was[3] = {}; static u32 rest = 0; const u32 li = rd(0x19d864), SIZE = li >> 16 == 0x2409 && (li & 0xffff) >= 728 && (li & 0xffff) < 2048 ? li & 0xffff : 728, db = rd(0x857e70), D = ok(db) ? rd(db + 48) : 0, n = ok(D) ? rd(D + 4) : 0, base = ok(D) ? rd(D) : 0;
    if (!ok(base) || n < 2 || n > 511 || base + SIZE * n >= EE_RAM_SIZE) { was[0] = 0; return; }
    static std::vector<u32> mine; if (was[0] == base && was[1] == n && ++rest % 30) { for (u32 i : mine) school_rename(base + SIZE * i + 8, 24); return; }      // (at every vsync only where there was one; all of them twice a second: another list may have come to the same place)
    was[0] = base; was[1] = n; for (u32 i = 1; i < n; i++) if (const u32 q = base + SIZE * i; school_rename(q + 8, 24)) { if (std::find(mine.begin(), mine.end(), i) == mine.end()) mine.push_back(i); fprintf(stderr, "[names] school %u is called %s\n", i, wide(q + 8, 24).c_str()); }
}
static void team(BcTeam& t, u32 T, u32 info) {
    if (!ok(T)) return;
    const int id = (rd(T + 0x158) >> 1) & 0x1ff;
    school_rename(T + 4220, 24);      // (a game that was saved in the middle has its own copy)
    if (id != t.id || t.school.empty()) { t.id = id; t.school = wide(T + 4220, 24); t.abbr = wide(T + 4268, 8); t.nick = wide(T + 4324, 24); }
    u32 a, b; if (gs_team_colors(id, a, b)) { t.c1 = a; t.c2 = b; }
    t.runs = 0; for (int i = 0; i < 128; i++) t.runs += rb(T + 356 + i);
    {   // its conference: a number from 1 on (0 none), the name in the game's own list of them
        const u32 k = rd(T + 0x154) >> 6 & 31, db = rd(0x857e70), L = ok(db) ? rd(db + 40) : 0, n = ok(L) ? rd(L + 8) : 0, at = ok(L) ? rd(L + 16) : 0; t.conf = k && k <= n && n < 64 && ok(at) ? wide(at + 152 * (k - 1) + 78, 16) : ""; }
    const u32 r = rd(info + 40); t.rank = r >= 1 && r <= 25 ? (int)r : 0;
}
// A man on the field belongs to a game (+964) and to one of its two teams (+1512). The game asks for both without looking, so somebody who is left over from the game before, or whose
// game is still being put together, must never be asked about: it would jump to nowhere (a crash while the second game of a session was loading)
static bool man_ok(u32 p) { if (!ok(p)) return false; const u32 G = rd(p + 964), t = rd(p + 1512); if (!ok(G) || t > 1 || G != rd(rd(0x8599a0) + 8)) return false; const u32 S = ok(rd(G + 1732)) ? rd(rd(G + 1732) + 20) : 0; return ok(S) && ok(rd(S + 4 * t)) && ok(rd(p + 1320)); }
static int attr(EEContext* c, u32 p, u32 n) { return !man_ok(p) ? 0 :  (int)call(c, f_003bf0e0, {p + 1320, n}); }                      // 2 position, 8 bats, 9 throws, 10 number, 21 speed
static void who(EEContext* c, u32 p, std::string& first, std::string& last) { const u32 b = c->r[29].UW[0]; call(c, f_003bf270, {p + 1320, 0, b}); first = narrow(b); call(c, f_003bf270, {p + 1320, 1, b}); last = narrow(b); }
static std::string position(EEContext* c, u32 p) { const u32 s = call(c, f_00216168, {(u32)attr(c, p, 2)}); return s >= 0x100000 && s < EE_RAM_SIZE ? narrow(s, 4) : ""; }
static std::string side(EEContext* c, u32 p) { const u32 s = call(c, f_001bf378, {rd(0x858530), call(c, f_002163d8, {(u32)attr(c, p, 8)})}); return s >= 0x100000 && s < EE_RAM_SIZE ? wide(s, 3) : ""; }
static std::string average(float a) { char t[16]; snprintf(t, sizeof t, "%.3f", a); return a < 1 ? t + 1 : t; }
static const bool s_log = getenv("MVP_BCLOG");
// The men of the two teams in a game: a table of 25 each, 0: the home team. A mod with more men on a team has moved it and made it longer, so where it is and how long is read from
// the game's own code (0x2f9d38: li a0,100 and 0x2f9d54: lw a0,1392(v0))
static u32 man_of(u32 G, u32 i, int away) {
    const u32 a = rd(0x2f9d38), b = rd(0x2f9d54), step = a >> 16 == 0x2404 && (a & 3) == 0 ? a & 0xffff : 100, at = b >> 16 == 0x8c44 ? b & 0xffff : 1392;
    return i < step / 4 ? rd(G + at + 4 * i + step * (away ? 1 : 0)) : 0;
}
// (all of these run on the game's stack: the registers are kept by the caller, and there is room for texts from r29 on)
std::string bc_state(int n, bool letters = false); static void body(EEContext* c, BcMan& m, u32 p) { const int h = attr(c, p, 0), w = attr(c, p, 1); m.inches = h > 0 && h < 48 ? 48 + h : 0; m.pounds = w > 0 && w < 256 ? 100 + w : 0; m.year = attr(c, p, 7); m.from = bc_state(attr(c, p, 4)); }      // how tall, how heavy, which year he is in, the state he comes from
static void batter(EEContext* c, BcMan& m, u32 p, u32 T, u32 pitcher, int order) {
    if (!man_ok(p)) { m = BcMan(); return; }
    const u32 b = c->r[29].UW[0]; m.order = order; who(c, p, m.first, m.last); m.number = attr(c, p, 10); m.pos = position(c, p); m.bats = side(c, p);
    // his day, as the game's own plate says it (THISGAME, DESCRIPTION)
    ee_wr<u32>(b, 0); ee_wr<u32>(b + 256, 0); call(c, f_0025a7c0, {p, T, b, 100, b + 256, 100});
    const std::string d = wide(b, 100), e = wide(b + 256, 100); int hits = 0, at = 0; const size_t k = d.find_first_of("0123456789");
    const bool did = k != std::string::npos && sscanf(d.c_str() + k, "%d - %d", &hits, &at) == 2 && (at || !e.empty()); m.turn = did; m.today = did ? "Today: " + std::to_string(hits) + "-" + std::to_string(at) + (e.empty() ? "" : ", " + e) : "";
    // his season; a game outside a season has none
    call(c, f_0025c608, {2, p, 2}); const float avg = c->f[0].f; const int hr = (int)call(c, f_0025c578, {0, p, 2}), rbi = (int)call(c, f_0025c578, {1, p, 2}); m.avg.clear(); m.season.clear(); body(c, m, p);
    if (rd(rd(p + 964) + 1728) && avg > 0 && avg <= 1 && hr >= 0 && hr < 200 && rbi >= 0 && rbi < 400) { m.avg = average(avg); m.hr = hr; m.rbi = rbi; m.season = "Season: " + m.avg + ", " + std::to_string(hr) + " HR, " + std::to_string(rbi) + " RBI"; }
    if (!man_ok(pitcher)) pitcher = 0; const u32 hand = ok(pitcher) && attr(c, pitcher, 9) != 1; m.against = !ok(pitcher) ? "" : hand ? "R" : "L"; m.rate[0] = (int)call(c, f_003bf1a8, {p + 1320, 0, hand}); m.rate[1] = (int)call(c, f_003bf1a8, {p + 1320, 1, hand}); m.rate[2] = attr(c, p, 21);
    if (m.season.empty() && m.rate[0] > 0 && m.rate[0] < 100) m.season = "Contact " + std::to_string(m.rate[0]) + ", Power " + std::to_string(m.rate[1]) + ", Speed " + std::to_string(m.rate[2]);
    { static const bool all = getenv("MVP_ATTR"); if (all) { fprintf(stderr, "[attr] %s %s:", m.first.c_str(), m.last.c_str()); for (u32 i = 0; i < 80; i++) fprintf(stderr, " %u:%d", i, attr(c, p, i)); fprintf(stderr, "\n"); } }
    if (s_log) fprintf(stderr, "[bc] at bat %x no %d %s %s %s bats %s order %d | %s | %s | raw '%s' '%s' avg %f hr %d rbi %d\n", p, m.number, m.first.c_str(), m.last.c_str(), m.pos.c_str(), m.bats.c_str(), order + 1, m.today.c_str(), m.season.c_str(), d.c_str(), e.c_str(), avg, hr, rbi);
}
static void lineup(EEContext* c, BcGame& g, u32 G, u32 T, int away) {
    const u32 order = rd(T + 112); if (!ok(order)) return;
    for (int i = 0; i < 9; i++) { const u32 p = man_of(G, rb(order + i), away); BcRow& r = g.order[away ? 0 : 1][i]; r = BcRow(); if (!man_ok(p)) continue; std::string f; who(c, p, f, r.last); r.name = f.empty() ? r.last : f + " " + r.last; r.pos = position(c, p); r.bats = side(c, p); r.con = (int)call(c, f_003bf1a8, {p + 1320, 0, 1u}); call(c, f_0025c608, {2, p, 2}); const float avg = c->f[0].f; if (avg > 0 && avg <= 1) g.league = true; r.year = attr(c, p, 7); r.from = bc_state(attr(c, p, 4), true); if (avg >= 0 && avg <= 1) { const int hr = (int)call(c, f_0025c578, {0, p, 2}), rbi = (int)call(c, f_0025c578, {1, p, 2}); if (hr >= 0 && hr < 200 && rbi >= 0 && rbi < 400) { r.avg = average(avg); r.hr = hr; r.rbi = rbi; } } }
}
static void season(EEContext* c, BcGame& g, u32 T, int t) {                     // what the loading screen says about a school (its record only in a season: in a game for itself nobody has numbers yet)
    const u32 r = call(c, f_001ae608, {T, 1}); const int w = (int)call(c, f_001c19d8, {r, 6}), l = (int)call(c, f_001c1a90, {r, 6}); std::string a, b;
    if (g.team[t].rank) a = "RANKED NO. " + std::to_string(g.team[t].rank) + " NATIONALLY"; if (g.league && w + l > 0 && w < 200 && l < 200) b = "RECORD " + std::to_string(w) + "-" + std::to_string(l);
    const int cw = (int)call(c, f_001c19d8, {r, 7}), cl = (int)call(c, f_001c1a90, {r, 7}); BcTeam& X = g.team[t]; X.record = w + l > 0 && w < 200 && l < 200 ? std::to_string(w) + "-" + std::to_string(l) : "";
    X.within = !X.record.empty() && !X.conf.empty() && cw + cl > 0 && (cw != w || cl != l || rd(rd(rd(0x8599a0) + 8) + 1728)) ? "(" + std::to_string(cw) + "-" + std::to_string(cl) + " " + X.conf + ")" : "";      // (in a game for itself all of them count as games within it)
    if (s_log) fprintf(stderr, "[bc] %s: %s %s, conference %s, mode %u\n", X.school.c_str(), X.record.c_str(), X.within.c_str(), X.conf.c_str(), rd(rd(rd(0x8599a0) + 8) + 1728));
    if (a.empty()) std::swap(a, b); g.note[t][0] = a; g.note[t][1] = b;
}
static void pitcher(EEContext* c, BcGame& g, u32 p) {
    if (!man_ok(p)) return;
    BcMan& m = g.pitcher; who(c, p, m.first, m.last); m.number = attr(c, p, 10); body(c, m, p); g.card.clear(); g.games.clear();
    const int G = (int)call(c, f_0025c6a0, {0, p}), ip = (int)call(c, f_0025c6a0, {1, p}), third = (int)call(c, f_0025c6a0, {2, p}), W = (int)call(c, f_0025c6a0, {3, p}), L = (int)call(c, f_0025c6a0, {4, p}), so = (int)call(c, f_0025c7a8, {2, p}), bb = (int)call(c, f_0025c7a8, {0, p});
    call(c, f_0025c720, {1, p}); const float era = c->f[0].f; call(c, f_0025c828, {0, p}); const int hits = (int)c->f[0].f;
    if (G > 0 && G < 200) {
        char t[16]; g.games = std::to_string(G) + (G == 1 ? " GAME" : " GAMES") + " THIS SEASON"; g.card.push_back({"W-L", std::to_string(W) + "-" + std::to_string(L)});
        if (ip || third) { snprintf(t, sizeof t, "%.2f", era); g.card.push_back({"ERA", t}); g.card.push_back({"INNINGS", std::to_string(ip), third == 1 || third == 2 ? std::to_string(third) : "", "3"}); }
        g.card.push_back({"HITS", std::to_string(hits)}); g.card.push_back({"K / BB", std::to_string(so) + "/" + std::to_string(bb)});
    }
    else for (u32 i = 0, id = rd(p + 1508); i < 5; i++) {                                 // outside a season: his pitches and how good they are, the best first
        static const char* const N[15] = {"4-SEAM FASTBALL", "CHANGEUP", "CURVEBALL", "KNUCKLEBALL", "SCREWBALL", "SINKER", "SLIDER", "SPLITTER", "2-SEAM FASTBALL", "CUTTER", "CIRCLE CHANGE", "FORKBALL", "KNUCKLE CURVE", "PALMBALL", "SLURVE"};
        const u32 slot = call(c, f_0020f818, {i, id}); if (slot > 4) break;
        const u32 kind = call(c, f_0020f710, {slot, id}); call(c, f_0020f7a0, {slot, id}); c->f[12] = c->f[0]; const int v = (int)call(c, f_00210d58, {}); if (s_log) fprintf(stderr, "[bc] pitch %u kind %u: %d\n", slot, kind, v);
        if (kind < 15 && v > 0 && v < 100) g.card.push_back({N[kind], std::to_string(v)});
    }
    if (s_log) fprintf(stderr, "[bc] pitcher %x no %d %s %s | games %d ip %d+%d/3 %d-%d era %.2f hits %d so %d bb %d\n", p, m.number, m.first.c_str(), m.last.c_str(), G, ip, third, W, L, era, hits, so, bb);
}
static int sum(EEContext* c, void (*f)(EEContext*), u32 T, bool errors) { int v = 0; for (u32 i = 0, n = rb(T + 1500); i < n && i < 40; i++) if (errors) v += (int)call(c, f, {T, 1, i, 0}); else { call(c, f, {T, 0, i, 2, 0}); v += (int)c->f[0].f; } return v; }
// The page with the fielders (DEFENSIVEPOS) has a group for each place, in it one text NAME; in memory a page lies as it is written, so the group with the
// place in its name is the last one before it.
static std::string s_field[9]; static u32 s_fields = 0;
// The dynasty's own news line (FTICKER): fifteen texts that go by, one behind the other. They are what the ticker says there
static void season_news(EEContext* c, std::vector<BcFeed>& out, bool all, const std::string& a = {}, const std::string& b = {}); void bc_news(std::vector<BcFeed> n); static void wire_season(std::vector<BcFeed>& out);
void bc_scroll(EEContext* c, u32 node, u32 str) {
    if (!ok(node) || ee_rd<u32>(node + 12) != 0x4f524353u || str < 0x100000 || str >= EE_RAM_SIZE - 512) return;            // SCROLLTEXTnn
    if (!ee_rd<u16>(str)) return; std::vector<BcFeed> n; season_news(c, n, true); wire_season(n); if (s_log) fprintf(stderr, "[bc] news: %d pages (%s)\n", (int)n.size(), wide(str, 40).c_str()); bc_news(n);
}
void bc_fielder(u32 node, u32 str) {
    if (!ok(node) || ee_rd<u32>(node + 12) != 0x454d414eu || ee_rd<u8>(node + 16) || str < 0x100000 || str >= EE_RAM_SIZE - 128) return;
    static const char* const G[9] = {"PITCHERF", "CATCHERF", "FIRSTFLA", "SECONDFL", "THIRDFLA", "SHORTFLA", "LEFTFLAS", "CENTERFL", "RIGHTFLA"}; u64 want[9]; for (int i = 0; i < 9; i++) std::memcpy(&want[i], G[i], 8);
    for (u32 a = node - 4; a > node - 0x800 && a > 0x100000; a -= 4) { const u64 v = (u64)ee_rd<u32>(a + 4) << 32 | ee_rd<u32>(a); for (int i = 0; i < 9; i++) if (v == want[i]) { const std::string n = wide(str, 24); if (n != s_field[i]) { s_field[i] = n; s_fields++; } if (s_log) fprintf(stderr, "[bc] %s %s (%x)\n", G[i], n.c_str(), node - a); return; } }
}
static bool s_held = false; static u32 s_landed = 0; static u32 s_thrown = 0; static u32 s_call = 0, s_call_at = 0, s_track_end = 0, s_hit = 0, s_homer = 0, s_cross = 0, s_cam = 0, s_cam_at = 0; static int s_how[2] = {-9, -9}; static u32 s_how_at[2] = {0, 0}, s_swung = 0, s_raw_at = 0; static float s_raw = 0;      // s_swung: somebody has swung; s_raw: how far from the best moment the player did (+ early, 1: the end of what still hits)
void bc_swing_raw(float t) { s_raw = t == t ? t : 0; s_raw_at = ee_rd<u32>(0x858af4); if (s_log) fprintf(stderr, "[bc] tick %u: swing raw %.2f\n", s_raw_at, s_raw); }
void bc_timing(bool pitch, int how) { const u32 now = ee_rd<u32>(0x858af4); if (pitch && s_thrown && now - s_thrown < 100) pitch = false;      // the ball is on its way: that was the swing of the other player
    s_how[pitch] = how; s_how_at[pitch] = now; if (s_log) fprintf(stderr, "[bc] tick %u: %s %d\n", s_how_at[pitch], pitch ? "release" : "swing", how); }
// The windows with the runners: the game says when it wants them (somebody is on base, or the ball is in play); in their place the broadcast shows the diamond
static bool s_live = false; static u32 s_live_at = 0, s_phase = 0, s_who[3] = {}; extern std::atomic<bool> g_live_view;      // g_live_view: gs.cpp puts the game's one window into the diamond
// CPU against CPU, chosen on the page with the teams (hle.cpp): the game keeps, four for each side, which controllers play for it. None: the computer does, as after "Select Controller" with the controller in the middle
std::atomic<bool> g_cpu_both{false};
static void cpu_both_tick(u32 phase) {
    static int n = 0; if (!g_cpu_both) { n = 0; return; } auto fine = [](u32 a) { return a >= 0x100000 && a < 0x8000000 && !(a & 3); }; u32 t = ee_rd<u32>(0x857fe8); if (!fine(t) || !fine(t = ee_rd<u32>(t + 4)) || !fine(t = ee_rd<u32>(t + 16))) return;
    for (u32 i = 0; i < 8; i++) if (const int v = (int)ee_rd<u32>(t + 128 + 4 * i); v < -1 || v > 7) return; for (u32 i = 0; i < 8; i++) ee_wr<u32>(t + 128 + 4 * i, ~0u);
    if (phase == 4 && ++n > 60) { g_cpu_both = false; n = 0; }      // (from here on the pause menu can give a side to somebody again)
}
void dt_post(std::function<void()> f);                               // gs_dma.cpp: in its turn among what is drawn
bool bc_live(u32 phase, bool wanted) {
    cpu_both_tick(phase);
    const u32 now = ee_rd<u32>(0x858af4); static u32 was = ~0u; if (s_log && phase != was) { was = phase; fprintf(stderr, "[bc] tick %u: phase %u\n", now, phase); }
    extern bool g_on_field; if (!g_on_field) phase = 1; s_phase = phase; const bool live = wanted; if (live) s_live_at = now; if (s_log && live != s_live) fprintf(stderr, "[bc] tick %u: live %d\n", now, live); s_live = live; { static bool told = false; if (told != live) { told = live; dt_post([live] { g_live_view = live; }); } } return live;
}
bool bc_live_on() { return s_live; } int bc_bases() { return (ok(s_who[0]) ? 1 : 0) | (ok(s_who[1]) ? 2 : 0) | (ok(s_who[2]) ? 4 : 0); }
void gate_begin(int kind, int team); void gate_open(); static int s_gate = 0, s_play_team = 0; static u32 s_bare = 0, s_between = 0; static bool s_runners = false; static int s_strikes = 0; static u32 s_gate_at = 0, s_gate_cut = 0, s_rep_in = 0, s_rep_out = 0, s_rep_cut = 0;
void bc_runners(const u32* who) { extern u32 g_on_base[3]; std::copy(who, who + 3, g_on_base); std::copy(who, who + 3, s_who); }
// The day of a game: when it begins and what the sky does. Chosen on the page with the ballparks (its time, the weather below it: scorebook.inc), or as it is there at that time of the year.
static bool s_day_due = false; std::atomic<int> g_sky_pick{-1}, g_hour_pick{-1}; std::atomic<bool> g_day_page{false};      // the weather chosen: 0 as it comes, 1 clear, 2 overcast, 3 fog, 4 rain; the page was open
void f_001e12c8(EEContext* c); void f_001e16d0(EEContext* c);
// A dynasty's game gets the hour that college baseball plays at on that day of the week: Friday under the lights, Saturday and Sunday in the afternoon, in the week in the evening. It is there when the page with the ballparks opens, and can be changed
std::atomic<bool> g_dyn_game{false};
void dynasty_first_pitch() {
    const u32 H = rd(0x85861c), today = ok(H) ? rd(H + 220) : 0, p = rd(rd(rd(0x857fe8) + 4) + 12); if (today < 1000 || today > 200000 || !ok(p) || ee_rd<u32>(p + 0xa0) >= 1440) return;
    static const u16 hours[7][4] = {{13, 13, 12, 14}, {18, 18, 17, 18}, {18, 18, 18, 17}, {18, 18, 17, 18}, {18, 19, 18, 19}, {18, 19, 19, 18}, {14, 14, 15, 18}};      // Sunday first
    ee_wr<u32>(p + 0xa0, 60u * hours[(today + 3) % 7][(today * 2654435761u) >> 30]);
}
static int region_of(const std::string& school) {         // where the school is, as far as the weather goes: 0 the south, 1 desert, 2 California's coast, 3 the northwest, 4 Texas and the plains, 5 the middle west, 6 the northeast, 7 the mountains
    struct R { int r; const char* n; }; static const R T[] = {
        {5, "Central Arkansas"}, {1, "Arizona"}, {1, "Grand Canyon"}, {1, "UNLV"}, {1, "New Mexico"}, {1, "Bakersfield"}, {1, "Fresno"}, {1, "Nevada"}, {1, "Riverside"}, {1, "Baptist"}, {7, "Utah"}, {7, "BYU"}, {7, "Air Force"}, {7, "Northern Colorado"}, {1, "Sacramento"},
        {2, "Cal"}, {2, "UCLA"}, {2, "USC"}, {2, "Stanford"}, {2, "Pepperdine"}, {2, "San "}, {2, "Santa Clara"}, {2, "Saint Mary's"}, {2, "St. Mary's"}, {2, "Loyola Marymount"}, {2, "LMU"}, {2, "Long Beach"}, {2, "UC "}, {2, "Pacific"}, {2, "Hawai"},
        {3, "Oregon"}, {3, "Washington"}, {3, "Gonzaga"}, {3, "Portland"}, {3, "Seattle"},
        {4, "Texas"}, {4, "TCU"}, {4, "Baylor"}, {4, "Rice"}, {4, "Houston"}, {4, "Dallas"}, {4, "Lamar"}, {4, "Sam Houston"}, {4, "Stephen F"}, {4, "Abilene"}, {4, "Tarleton"}, {4, "UTSA"}, {4, "UTRGV"}, {4, "Incarnate"}, {4, "Prairie View"}, {4, "Oklahoma"}, {4, "Oral Roberts"}, {4, "Kansas"}, {4, "Wichita"}, {4, "Tulsa"},
        {5, "Ohio"}, {5, "Michigan"}, {5, "Indiana"}, {5, "Purdue"}, {5, "Illinois"}, {5, "Iowa"}, {5, "Minnesota"}, {5, "Nebraska"}, {5, "Northwestern"}, {5, "Notre Dame"}, {5, "Creighton"}, {5, "Omaha"}, {5, "Dakota"}, {5, "Missouri"}, {5, "Saint Louis"}, {5, "Bradley"}, {5, "Evansville"}, {5, "Valparaiso"}, {5, "Butler"}, {5, "Ball State"}, {5, "Toledo"}, {5, "Akron"}, {5, "Kent"}, {5, "Bowling Green"}, {5, "Miami (O"}, {5, "Miami, O"}, {5, "Cincinnati"}, {5, "Dayton"}, {5, "Xavier"}, {5, "Wright State"}, {5, "Youngstown"}, {5, "Oakland"}, {5, "Milwaukee"}, {5, "UIC"}, {5, "St. Thomas"}, {5, "SIU"}, {5, "Lindenwood"},
        {6, "Boston"}, {6, "UMass"}, {6, "Massachusetts"}, {6, "Harvard"}, {6, "Yale"}, {6, "Brown"}, {6, "Dartmouth"}, {6, "Cornell"}, {6, "Columbia"}, {6, "Princeton"}, {6, "Penn"}, {6, "Connecticut"}, {6, "UConn"}, {6, "Rhode Island"}, {6, "Bryant"}, {6, "Maine"}, {6, "Merrimack"}, {6, "Holy Cross"}, {6, "Northeastern"}, {6, "Hofstra"}, {6, "Stony Brook"}, {6, "St. John's"}, {6, "Fordham"}, {6, "Manhattan"}, {6, "Iona"}, {6, "Siena"}, {6, "Marist"}, {6, "Canisius"}, {6, "Niagara"}, {6, "Binghamton"}, {6, "Albany"}, {6, "Army"}, {6, "Navy"}, {6, "Rutgers"}, {6, "Seton Hall"}, {6, "Rider"}, {6, "Monmouth"}, {6, "NJIT"}, {6, "Fairfield"}, {6, "Quinnipiac"}, {6, "Sacred Heart"}, {6, "Central Conn"}, {6, "Villanova"}, {6, "Temple"}, {6, "La Salle"}, {6, "Saint Joseph"}, {6, "Lehigh"}, {6, "Lafayette"}, {6, "Bucknell"}, {6, "Delaware"}, {6, "Maryland"}, {6, "UMBC"}, {6, "Towson"}, {6, "Pittsburgh"}, {6, "West Virginia"}, {6, "St. Bonaventure"}, {6, "Wagner"}, {6, "LIU"}, {6, "Georgetown"}, {6, "George Washington"}, {6, "George Mason"}};
    std::string s = school_was(school); for (char& k : s) k = (char)std::tolower((unsigned char)k); for (const R& t : T) { std::string n = t.n; for (char& k : n) k = (char)std::tolower((unsigned char)k); const size_t i = s.find(n); if (i != std::string::npos && (i == 0 || s[i - 1] == ' ')) { if (t.r == 2 && s.find("carolina") != std::string::npos) continue; if (t.r == 4 && s.find("rice") != 0 && n == "rice") continue; return t.r; } } return 0;
}
int light_hour(); int light_sky(); static void game_day(EEContext* c, const std::string& home, bool first) {
    extern std::atomic<int> g_hour_game, g_sky_game; extern std::atomic<bool> g_day_set; static std::mt19937 rng((unsigned)std::time(nullptr)); auto roll = [&](int n) { return (int)(rng() % (unsigned)n); };
    int mode = 0; { const EEContext keep = *c; c->r[29].UD[0] = c->r[29].UW[0] - 1024; const u64 sp = c->r[29].UD[0]; f_001e12c8(c); c->r[4].UD[0] = c->r[2].UD[0]; c->r[29].UD[0] = sp; f_001e16d0(c); mode = (int)c->r[2].UW[0]; *c = keep; }
    static bool page = false; static int chosen = -1, when = -1; if (first) { page = g_day_page.exchange(false); chosen = page ? g_sky_pick.load() : -1; when = page ? g_hour_pick.load() : -1; g_sky_pick = -1; g_hour_pick = -1; } const u32 minutes = rd(rd(rd(rd(0x857fe8) + 4) + 12) + 0xa0); const int region = region_of(home), pick = chosen;
    static const int hours[10] = {0, 0, 0, 0, 1, 1, 1, 2, 2, 2}; g_hour_game = when > 0 ? when - 1 : when == 0 ? hours[roll(10)] : minutes >= 60 && minutes < 1440 ? (minutes < 990 ? 0 : minutes < 1130 ? 1 : 2) : hours[roll(10)];
    // of a hundred games in spring: overcast, fog, rain; the others are clear
    static const int odds[8][3] = {{18, 4, 14}, {9, 0, 2}, {18, 10, 2}, {34, 5, 18}, {18, 3, 10}, {26, 4, 14}, {27, 6, 14}, {18, 2, 7}}; const int* o = odds[region]; const int w = roll(100); int sky = w < o[0] ? 1 : w < o[0] + o[1] ? 2 : w < o[0] + o[1] + o[2] ? 3 : 0; if (sky == 2 && g_hour_game == 0 && region != 2) sky = 1;      // (fog in full daylight belongs to the coast)
    if (pick > 0) sky = pick - 1; g_sky_game = sky; g_day_set = page || g_dyn_game || mode == 1; if (s_log || std::getenv("MVP_DAYLOG")) std::fprintf(stderr, "[bc] the day: mode %d, %s (region %d), first pitch %u, page %d, weather chosen %d: hour %d, sky %d; with the settings: hour %d, sky %d\n", mode, home.c_str(), region, minutes, page, pick, g_hour_game.load(), sky, light_hour(), light_sky());
}
bool bc_game_on() { return s_phase != 0; }
bool bc_begun() { extern bool g_on_field, g_mini_game; return g_on_field && (g_mini_game || s_phase >= 2); }      // play has begun: 1 is the loading screen and what comes before the first batter, and a game never goes back to it
bool bc_in_play() { return (s_phase == 6 || s_phase == 7) && s_hit && s_hit >= s_thrown; }      // hit, not only thrown back
u64 kernel_vblank_count(); u64 g_title_at = 0; bool g_title_is = false;                                        // the title, or the note before it, waits for START since this vsync
void bc_layout(const char* name) { if (!std::strcmp(name, "PRESSSTART") || !std::strcmp(name, "ADVANCE")) g_title_at = kernel_vblank_count(), g_title_is = name[0] == 'P'; const u32 now = ee_rd<u32>(0x858af4); extern u64 g_gs_frame; if (s_log) fprintf(stderr, "[bc] tick %u: layout %s (frame %llu)\n", now, name, (unsigned long long)g_gs_frame); 
    // the quick menus (the bullpen, the dugout, both line-ups) lie over the picture while their button is held: from here to the next layout that comes on, which is "BACK" when he lets go
    { extern std::atomic<bool> g_quick_menu, g_quick_left; static bool was = false; if (const bool on = !std::strncmp(name, "QUICKMENU", 9), left = !std::strcmp(name, "QUICKMENULEFT"); on != was) { was = on; dt_post([on, left] { g_quick_left = left; g_quick_menu = on; }); } }
    // the ways from one picture to the next: over the start of a game, into a replay and out of it
    if (!*name) s_bare = now; else if (!std::strcmp(name, "START")) s_held = false; if (s_between && now - s_between > 40 && s_between != 1) { extern void gs_curtain(); gs_curtain(); s_between = 1; if (s_log) fprintf(stderr, "[bc] tick %u: the curtain\n", now); }      // the break is over: the picture goes through black into the next half
    if (!std::strncmp(name, "REPLAYENTER", 11)) s_rep_in = now; else if (!std::strncmp(name, "REPLAYEXIT", 10)) s_rep_out = now;
    if (!std::strcmp(name, "QUIT")) { void gate_leave(); gate_leave(); } const int kind = !std::strcmp(name, "ADV_INGAME") || (!std::strcmp(name, "INTROWIPE") && !(s_gate == 1 && now - s_gate_at < 30)) ? 1 : !std::strncmp(name, "REPLAYENTER", 11) ? 2 : !std::strncmp(name, "REPLAYEXIT", 10) ? 3 : 0; if (kind && (kind == 1) == (s_phase < 3)) { s_gate = kind; s_gate_at = now; s_gate_cut = 0; gate_begin(kind, s_play_team); }      // (the one for the start only before there is a game)
}
static u32 s_script = 0; void bc_script(u32 at) { if (s_log && at != s_script) fprintf(stderr, "[bc] tick %u: replays run in %x\n", ee_rd<u32>(0x858af4), at); s_script = at; }       // who runs the camera scripts: +68 is 1 while one of them shows a replay
void bc_camera(u32 cam) { if (s_log && cam != s_cam) fprintf(stderr, "[bc] tick %u: camera %x\n", ee_rd<u32>(0x858af4), cam); s_cam = cam; s_cam_at = ee_rd<u32>(0x858af4); }
void bc_event(u32 list, u32 id, u32 a, u32 b, float when) {
    { extern void feel_event(u32, u32, u32, float); feel_event(id, a, b, when); }      // pad_feel.cpp
    const u32 now = ee_rd<u32>(0x858af4);
    if (id == 75 || id == 74 || id == 82 || id == 79 || id == 76) { s_call = id == 82 ? 1 : id == 79 ? 3 : id == 76 ? 4 : 2; s_call_at = now; }
    if (id == 101) s_track_end = now;                                     // he makes the next one
    if (id == 76) s_hit = now; if (id == 71) { s_thrown = now; s_landed = 0; } else if (s_thrown && !s_landed && (id == 76 || id == 195 || id == 75 || id == 74 || id == 82 || id == 79)) s_landed = now;
    static float let_go = 0; if (id == 71) { let_go = when; s_cross = now + 40; } if (id == 194 && when > let_go && when < let_go + 3) s_cross = now + (u32)((when - let_go) * 60);
    if (id == 199) s_homer = now; if (id == 16) s_swung = now;
    if (s_log) { const u32 G = rd(rd(0x8599a0) + 8), ball = rd(rd(G + 1804) + 20); fprintf(stderr, "[bc] tick %u: happens %u (%x %x at %.2f, list %x)", ee_rd<u32>(0x858af4), id, a, b, when, list); if (ok(ball)) fprintf(stderr, " ball %.1f %.1f %.1f", ee_rd<float>(ball + 80), ee_rd<float>(ball + 84), ee_rd<float>(ball + 88)); fprintf(stderr, "\n"); }
}
// The time between two pitches (the ball goes back to the mound, everybody takes his place) can be skipped with the cross: the picture goes dark, the game runs
// on as fast as it can without being drawn, and it comes back once the pitcher can choose his pitch, or winds up
std::atomic<bool> g_skipping{false}; static bool g_in_replay = false; std::atomic<u32> g_menu_seen{0}; static double s_skip_t = 0, s_skip_end = 0; static bool s_skip_on = false; u64 host_time_ns();
static double ms_now() { return host_time_ns() / 1e6; }
// What is to be seen meanwhile: the last picture stands, then it dissolves into the new one (the presenter has kept it). How much of the old one is on the screen
static u64 s_skip_frame = 0, s_skip_last = 0;
float skip_hold(u64& before, bool& keep, float& zoom) {
    extern u64 g_gs_frame; if (!s_skip_on && s_skip_end <= 0) return 0; keep = true; before = s_skip_frame; zoom = 1; if (s_skip_on) return 1;
    if (s_skip_last) { if (g_gs_frame < s_skip_last + 3 && ms_now() - s_skip_end < 400) return 1; s_skip_last = 0; s_skip_end = ms_now(); }          // (until a picture of the new pitch is there)
    float k = (float)std::min(1., (ms_now() - s_skip_end) / 420); if (k >= 1) { s_skip_end = 0; keep = false; return 0; } return 1 - k * k * (3 - 2 * k);
}
// The pause menu: the game stops being live (0x85da64; it does so for its own scenes too) with a page that has no name. It is over when the game is live again, goes on to something else, or says START
static void pause_look(u32 ph, u32 now) { static bool live = false; static u32 was = 0; const bool l = rd(0x85da64) != 0; if (live && !l && s_bare && now - s_bare < 4) s_held = true; if (l || ph != was || !ph) s_held = false; live = l; was = ph;
    // The surest sign, also for a pause that comes in the middle of a scene: the game's pointer to the menu page that is open. While there is one no button belongs to the field
    { const u32 page = rd(0x857cb4); static u32 had = 0; static bool open = false; if (ok(page)) { s_held = open = true; if (s_skip_on) { extern u64 g_gs_frame; s_skip_on = false; g_skipping = false; s_skip_end = ms_now(); s_skip_last = g_gs_frame; } } else if (open) s_held = open = false; if (s_log && page != had) { fprintf(stderr, "[bc] tick %u: pause pages %x (%x), held %d\n", now, page, ok(page) ? rd(page) : 0, (int)s_held); had = page; } } }
// Only for who is pitching, and only within an at-bat: it begins once the pitch is over, and it ends when he can choose the next one, or when another man comes to bat (his way to the plate is to be seen)
static u32 at_bat(u32 G) { const u32 S = rd(rd(G + 1732) + 20), H = ok(S) ? rd(S) : 0, A = ok(S) ? rd(S + 4) : 0; if (!ok(H) || !ok(A)) return 0; const u32 half = rd(S + 28) ? 1 : 0, T = half ? A : H; return 1 + (rd(T + 124) & 15) + 16 * half + 32 * rb(S + 20) + 4096 * (rb(S + 21) & 3); }
std::atomic<bool> g_ball_live{false};                    // a ball has been hit and the play isn't over: no blur (gs_gpu.cpp)
// The other side's pitcher asks, tick for tick, whether he may begin his delivery. While the time between two pitches is being skipped he may not: that is where the skip ends. The picture comes
// back with him standing on the mound, and he stands there for another second, so that one can get ready
void f_0039ea40_orig(EEContext* c); static bool s_set = false; static u32 s_stand = 0; static const u32 STAND = 68;
void hle_pitch_begins(EEContext* c) {
    const u32 now = rd(0x858af4); if (s_skip_on) { s_set = true; c->r[2].UD[0] = 0; return; } if (s_stand && now < s_stand && s_stand - now <= STAND) { c->r[2].UD[0] = 0; return; } s_stand = 0; f_0039ea40_orig(c);
}
extern bool g_on_field; u16 pitch_skip(u16 pressed) {                                            // what is held now on either pad; gives back what of it the game is not to see
    static u16 before = 0; static bool swallow = false; static u32 from = 0, man = 0, half = ~0u, menu_at = 0, pitch = 0; static bool menu0 = false; const bool down = (pressed & PAD_CROSS) && !(before & PAD_CROSS); before = pressed; if (swallow && !(pressed & PAD_CROSS)) swallow = false;
    const u32 G = rd(rd(0x8599a0) + 8), now = rd(0x858af4), st = ok(G) && g_on_field ? rd(G + 1380) : 0, ph = ok(st) ? rd(st + 20) : 0; const bool replay = rd(0x85f0fc) != 0, asked = now - g_menu_seen.load() <= 3; pause_look(ph, now);
    static u32 ask_from = 0, picks = 0; if (from > now || picks > now) picks = ask_from = 0; if (!asked || ph != 4) ask_from = 0; else if (!ask_from) ask_from = now; if (ask_from && now - ask_from >= 10) picks = now; const bool picked = picks && now - picks <= 40;      // (the game's own pitcher is asked as well, for a moment: that isn't the player's half)
    g_ball_live = ph >= 6 && ph <= 8 && s_hit && s_hit >= s_thrown;
    const u32 who = ph ? at_bat(G) : 0, side = who >> 4 & 1; if (!ph || from > now) from = 0; if (picked) { menu_at = now; half = who >> 4 & 0xff; } if (ph == 5) pitch = who;      // (the choice of pitches is only there for who pitches himself: seen in this half, it is his)
    (void)menu_at; (void)side; const bool mine = who && half == (who >> 4 & 0xff), bats = who && !mine && !g_pad[1].connected, menu = mine && now - g_menu_seen.load() <= 40;      // bats: he waits for the other one's next pitch
    static u32 skipped = ~0u; if (down && s_skip_end > 0 && ms_now() - s_skip_end < 500) swallow = true;      // skipped: the pitch after which it was asked for. Once for each pitch: whoever goes on pressing would have the way back to the mound begin again and again; and while the picture comes back a press means nothing yet
    if (!s_skip_on && down && !swallow && s_thrown != skipped && g_settings.skip_pitch && ph && !replay && !g_in_replay && !s_held && !s_gate && (mine || bats) && who == pitch) {
        const bool taken = mine && ph == 6 && s_thrown && !(s_hit && s_hit >= s_thrown) && s_call != 0 && s_call_at > s_thrown && now - s_call_at > 12 && !s_runners && s_strikes < 2;      // caught, and nobody can run
        if (taken || ((ph == 7 || ph == 8 || ph == 3) && !(bats && g_ball_live)) || (ph == 4 && !menu)) { extern u64 g_gs_frame; s_skip_on = swallow = true; skipped = s_thrown; s_set = false; s_stand = 0; s_skip_t = ms_now(); s_skip_frame = g_gs_frame; s_skip_end = 0; from = now; man = who; menu0 = menu; if (s_log) fprintf(stderr, "[bc] tick %u: skip from phase %u\n", now, ph); }
    }
    if (s_skip_on) {
        const double t = ms_now() - s_skip_t; g_skipping = true; if (!menu) menu0 = false;
        if (s_set) s_stand = now + STAND; if (s_set || !ph || ph == 5 || ph == 2 || ph > 8 || replay || g_in_replay || s_gate || (who && who != man) || (ph == 4 && menu && !menu0) || (ph == 6 && t > 400 && s_hit > from) || t > 5000 || now - from > 2400) { extern u64 g_gs_frame; s_skip_on = false; g_skipping = false; s_skip_end = ms_now(); s_skip_last = g_gs_frame; if (s_log) fprintf(stderr, "[bc] tick %u: skip ends in phase %u after %.0f ms%s\n", now, ph, t, who != man ? " (the next man)" : ""); }
    }
    return s_skip_on ? 0xffff : swallow ? PAD_CROSS : 0;
}
bool bc_playing() { return s_phase >= 3 && s_phase <= 8 && !g_in_replay && rd(0x85f0fc) == 0; }           // the game itself has the picture
#include "wire.inc"
// The ticker: this game, who pitches, and how the conferences of the two stand. The schools of the game's data: 728 bytes each (+8 name, +0xa0 bits: the conference), what they have won and lost: 48 each
static std::vector<WireTeam> wire_schools(); u64 host_time_ns(); static const int kDay0 = -8037;                    // kDay0: the day a season counts from (day 0), as days since 1970
static int season_today() { const u32 H = rd(0x85861c), today = ok(H) ? rd(H + 220) : 0; return today < 1000 || today > 200000 ? 0 : kDay0 + (int)today; }
// The date and the time of day in New York while a game is on: s_et (minutes, -1: no game), how far the clock of the ballpark is from there
static int s_et = -1, s_et_zone = 0, s_et_first = 0; static char s_my_zone = 'E'; static bool s_day_over = false;      // of a dynasty: where the player's school is, whether the games of its day have been played
// The player's own calendar: the day, the minute, how far his clock is from New York's. MVP_DATE=2027-04-09 (and MVP_TIME=1905): another one, to look at it
static int pc_day(int& minute, int& zone) {
    static const char* const D = std::getenv("MVP_DATE"); static const char* const M = std::getenv("MVP_TIME"); const std::time_t t = std::time(nullptr); std::tm l = *std::localtime(&t), g = *std::gmtime(&t); int day = cal_day(l.tm_year + 1900, l.tm_mon + 1, l.tm_mday); const int utc = cal_day(g.tm_year + 1900, g.tm_mon + 1, g.tm_mday); minute = l.tm_hour * 60 + l.tm_min; const int off = (day - utc) * 1440 + minute - g.tm_hour * 60 - g.tm_min;
    if (D) { int y = 0, m = 0, d = 0; if (std::sscanf(D, "%d-%d-%d", &y, &m, &d) == 3) day = cal_day(y, m, d); } if (M) minute = hm(std::atoi(M)); zone = off + (cal_summer(day) ? 240 : 300); if (zone < -720 || zone > 1200) zone = 0; return day;
}
static const WireBook& wire_book() { static WireBook K; static u64 at = 0; const u64 now = host_time_ns() / 1000000; if (K.all.empty() || now - at > 20000) { at = now; auto v = wire_schools(); if (v.size() > 8) K.set(std::move(v)); } return K; }
// Without a season there are no numbers of one: what the game itself has to tell, and who hits best in the two lineups
static void game_stories(const BcGame& g, std::vector<BcFeed>& out) {
    if (g.inning > 1 || g.bottom) {
        const BcTeam &a = g.team[0], &b = g.team[1]; const bool rest = (g.phase == 9 || g.phase == 10 || g.phase == 2) && g.half_inn > 0; BcFeed f; f.kind = 3; f.league = "NCAA\nBASEBALL"; BcScore s; for (int t = 0; t < 2; t++) { s.id[t] = g.team[t].id; s.rank[t] = g.team[t].rank; s.runs[t] = g.team[t].runs; s.name[t] = g.team[t].school; s.abbr[t] = g.team[t].abbr; }
        s.when = (rest ? g.half_bot ? "End " : "Mid " : g.bottom ? "Bot " : "Top ") + wire_ord(rest ? g.half_inn : g.inning); if (g.pitches > 0 && !g.pitcher.last.empty()) s.note = g.pitcher.last + ": " + std::to_string(g.pitches) + " pitches"; if (a.hits >= 0 && b.hits >= 0) s.note += (s.note.empty() ? "" : " \x95 ") + std::string("Hits: ") + a.abbr + " " + std::to_string(a.hits) + ", " + b.abbr + " " + std::to_string(b.hits); f.games.push_back(s); out.push_back(f);
    }
    std::vector<std::pair<int, std::string>> L; for (int t = 0; t < 2; t++) for (const BcRow& r : g.order[t]) if (r.con > 0 && r.con < 100 && !r.name.empty()) { const size_t k = r.name.find(" "); L.push_back({r.con, (k == std::string::npos || !k ? r.name : r.name.substr(0, 1) + "." + r.name.substr(k)) + ", " + g.team[t].abbr}); } if (L.size() < 8) return; std::stable_sort(L.begin(), L.end(), [](const auto& p, const auto& q) { return p.first > q.first; }); L.resize(8);
    BcFeed f; f.kind = 2; f.league = "NCAA\nTOP CONTACT"; int place = 0; for (size_t i = 0; i < L.size(); i++) { if (!i || L[i].first != L[i - 1].first) place = (int)i + 1; f.list.push_back({std::to_string(place), L[i].second, std::to_string(L[i].first), ""}); } out.push_back(f);
}
static void feeds(EEContext* c, BcGame& g) {
    static u32 at = 0; const u32 now = g.clock; static std::vector<BcFeed> table, day; auto up = [](std::string s) { for (char& ch : s) if (ch >= 'a' && ch <= 'z') ch -= 32; return s; };
    // (how long the entry of a school is: 728 bytes, longer in a mod with more men on a team, so it is read from the game's own code: 0x19d864, li t1,728)
    static bool never = true; static std::string of; const std::string both = g.team[0].conf + "/" + g.team[1].conf;
    if (never || both != of || now - at > (table.empty() ? 900u : 3600u) || at > now) {
        at = now; never = false; of = both; const u32 li = rd(0x19d864), SIZE = li >> 16 == 0x2409 && (li & 0xffff) >= 728 && (li & 0xffff) < 2048 ? li & 0xffff : 728; table.clear(); const u32 db = rd(0x857e70), D = ok(db) ? rd(db + 48) : 0, n = ok(D) ? rd(D + 4) : 0, base = ok(D) ? rd(D) : 0; std::string done;
        for (int t = 0; t < 2 && ok(base) && n > 1 && n < 512; t++) {
            const std::string& conf = g.team[t].conf; if (conf.empty() || conf == done) continue; done = conf; struct Row { std::string name; int w, l, cw, cl; bool mine; }; std::vector<Row> L; const EEContext saved = *c; c->r[29].UD[0] = c->r[29].UW[0] - 1024; int games = 0;
            for (int which = 0; which < 2 && !games; which++) {           // this season's; before its first game last year's
                const u32 T = rd(db + 72 - 4 * which), R = ok(T) ? rd(T + 12) : 0; L.clear(); if (!ok(R)) continue;
                const u32 want = [&] { for (u32 i = 1; i < n; i++) { const u32 q = base + SIZE * i; if (wide(q + 8, 24) == g.team[t].school) return rd(q + 0xa0) >> 6 & 31; } return 0u; }(); if (!want) break;
                for (u32 i = 1; i < n; i++) { const u32 q = base + SIZE * i; if ((rd(q + 0xa0) >> 6 & 31) != want) continue; const u32 r = R + 48 * i; Row e; e.name = wide(q + 8, 24); if (e.name.empty()) continue; e.w = (int)call(c, f_001c19d8, {r, 6}); e.l = (int)call(c, f_001c1a90, {r, 6}); e.cw = (int)call(c, f_001c19d8, {r, 7}); e.cl = (int)call(c, f_001c1a90, {r, 7}); if (e.w > 200 || e.l > 200) continue; games += e.w + e.l; e.mine = e.name == g.team[0].school || e.name == g.team[1].school; L.push_back(e); }
            }
            std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f); c->hi = saved.hi; c->lo = saved.lo; c->fcc = saved.fcc; c->acc = saved.acc; if (s_log && (!games || L.size() < 2)) fprintf(stderr, "[bc] ticker: %s: %d schools of %u, %u bytes each, %d games\n", conf.c_str(), (int)L.size(), n, SIZE, games); if (!games || L.size() < 2) continue;
            auto pct = [](int w, int l) { return w + l ? (float)w / (w + l) : 0.f; }; std::sort(L.begin(), L.end(), [&](const Row& a, const Row& b) { const float p = pct(a.cw, a.cl), q = pct(b.cw, b.cl); return p != q ? p > q : a.w - a.l > b.w - b.l; });
            for (size_t k = 0; k < L.size(); k += 8) { BcFeed f; f.kind = 2; f.league = up(conf); for (size_t i = k; i < std::min(L.size(), k + 8); i++) f.list.push_back({std::to_string(i + 1), L[i].name, std::to_string(L[i].w) + "-" + std::to_string(L[i].l), L[i].mine ? "x" : ""}); table.push_back(f); }
        }
        if (s_log) fprintf(stderr, "[bc] ticker: %d pages of standings\n", (int)table.size());
    }
    {   // in a dynasty: the other games of its day, the poll
        static u32 when = 0; static std::string whose; const std::string both2 = g.team[0].school + "/" + g.team[1].school; if (whose != both2 || now < when || now - when > 1800) { when = now; whose = both2; day.clear(); season_news(c, day, false, g.team[0].school, g.team[1].school); if (s_log) fprintf(stderr, "[bc] ticker: %d pages of the season\n", (int)day.size()); } }
    {   const EEContext saved = *c; c->r[29].UD[0] = c->r[29].UW[0] - 1024; for (int i = 0; i < 3; i++) { const int v = man_ok(s_who[i]) ? attr(c, s_who[i], 21) : 0; g.fast[i] = v > 0 && v < 101 ? v : 0; } std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f); c->hi = saved.hi; c->lo = saved.lo; c->fcc = saved.fcc; c->acc = saved.acc; }
    // the games of others: not what is seen on the field anyway
    static Wire W; static std::string who; const std::string key = g.team[0].school + "/" + g.team[1].school; const int gone = std::max(0, g.inning - 1) * 20 + (g.bottom ? 10 : 0) + g.outs * 3; static int was = 0; const bool season = !day.empty();
    if (who != key || gone + 15 < was || !W.ready || W.ball == season) {           // the date: a dynasty's own, otherwise today's; the time: what the sky over the ballpark says, on the clock of the place
        who = key; extern int light_hour(); static int first = 0; if (gone + 15 < was || !first || gone < 15) { const int h = light_hour(), p = (int)rd(rd(rd(rd(0x857fe8) + 4) + 12) + 0xa0); first = p >= 600 && p < 1440 && (p < 990 ? 0 : p < 1130 ? 1 : 2) == h ? p : h == 0 ? hm(1305) : h == 1 ? hm(1800) : hm(1935); }
        int minute, zone; int d = pc_day(minute, zone); if (season && season_today()) d = season_today(); const char z = g.state.size() == 2 && g.state != "TN" ? wire_state(g.state) : wire_school(g.team[1].school); s_et_zone = wire_zone(z, d); s_et_first = first - s_et_zone; wire_make(W, wire_book(), d, first, s_et_zone, !season, g.team[0].school, g.team[1].school);
        if (season) { s_et = s_et_first + gone; day.clear(); season_news(c, day, false, g.team[0].school, g.team[1].school); }          // (their hours go by the same clock)
        if (s_log) { int y, m, e; cal_date(d, y, m, e); size_t n = 0; for (auto& v : W.g[0]) n += v.size(); fprintf(stderr, "[bc] ticker: %d-%02d-%02d, first pitch %d:%02d there (%c), %d games of others, season %d\n", y, m, e, first / 60, first % 60, z, (int)n, (int)season); }
    }
    was = gone; s_et = s_et_first + gone; g.feed.clear(); if (season) { g.feed = day; g.feed.insert(g.feed.end(), table.begin(), table.end()); } else game_stories(g, g.feed); wire_pages(W, g.feed, gone);
}
static void season_date(u32 day, int& y, int& m, int& d) { const int z = kDay0 + (int)day + 719468, era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153; d = doy - (153 * mp + 2) / 5 + 1; m = mp < 10 ? mp + 3 : mp - 9; y = yoe + era * 400 + (m <= 2); }
static int season_weekday(u32 day) { return ((kDay0 + (int)day + 4) % 7 + 7) % 7; }
static std::vector<WireTeam> wire_schools() {                              // all schools of the game's own data, those of the poll with their number
    std::vector<WireTeam> v; const u32 li = rd(0x19d864), SIZE = li >> 16 == 0x2409 && (li & 0xffff) >= 728 && (li & 0xffff) < 2048 ? li & 0xffff : 728, db = rd(0x857e70), D = ok(db) ? rd(db + 48) : 0, n = ok(D) ? rd(D + 4) : 0, base = ok(D) ? rd(D) : 0; if (!ok(base) || n < 2 || n > 511) return v; const u32 P = ok(rd(db + 76)) ? rd(rd(db + 76) + 8) : 0, cl_ = rd(db + 40), cn = ok(cl_) ? rd(cl_ + 8) : 0, cat = ok(cl_) ? rd(cl_ + 16) : 0;
    for (u32 i = 1; i < n; i++) { const u32 q = base + SIZE * i; WireTeam t; if (const u32 k = rd(q + 0xa0) >> 6 & 31; k && k <= cn && cn < 64 && ok(cat)) t.conf = wide(cat + 152 * (k - 1) + 78, 16); t.name = wide(q + 8, 24); t.abbr = wide(q + 56, 8); t.id = rd(q + 0xa4) >> 1 & 511; const u32 k = ok(P) ? rd(P + 4 * i) : 0; t.rank = k >= 1 && k <= 25 ? (int)k : 0; if (!t.name.empty() && t.id) v.push_back(t); } return v;
}
// The same in the menus: today, as it is by the player's own clock (main thread, every vsync)
static void wire_season(std::vector<BcFeed>& out) {                     // what the other leagues do on that day: in the morning, or late in the evening once the day's games are over
    static Wire W; static std::string mine; const int d = season_today(); const WireBook& K = wire_book(); if (!d || K.all.size() < 9) return; const int zone = wire_zone(s_my_zone, d), at = s_day_over ? hm(2310) : hm(1000); if (!W.ready || W.day != d || W.zone != zone) wire_make(W, K, d, 0, zone, false); wire_pages(W, out, at);
}
void bc_menu_news(std::vector<BcFeed> n); void bc_menu_tick() {
    school_names_tick();
    extern bool gs_in_menus(); static Wire W; static u32 n = 0; if (!s_phase) s_et = -1; { extern bool sim_fast(); extern u64 kernel_calm_count(); static u64 had = 0; const u64 b = kernel_calm_count(); if (sim_fast() && b == had) return; had = b; } if (s_phase || ++n % 300 != 60 || !gs_in_menus()) return; const WireBook& K = wire_book(); if (K.all.size() < 9) return;
    int minute, zone; const int day = pc_day(minute, zone); if (!W.ready || W.day != day) wire_make(W, K, day, 0, zone, true); std::vector<BcFeed> v; wire_pages(W, v, minute); bc_menu_news(std::move(v));      // (by the clock on the wall)
}
// Stories of a season, each one worked out from the results in the game's own schedule. A school whose results there don't add up to its record is left out
struct StoryTeam { std::string name, conf; int id = 0, rank = 0, w = 0, l = 0, cw = 0, cl = 0; std::vector<std::array<int, 4>> r; /* day, runs, runs against, 0 */ };
static BcFeed story(const std::string& head, const std::string& word, const std::string& line, int id = 0) { BcFeed f; if (id) f.logo.push_back(id); f.kind = 1; f.league = "NCAA\nSTORIES"; f.a = head; f.right = word; f.line = line; return f; }
static std::string story_one(double v) { char t[16]; std::snprintf(t, sizeof t, "%.1f", v); return t; }
static void season_stories(std::vector<StoryTeam>& T, std::vector<BcFeed>& out) {
    auto rec = [](const StoryTeam& t) { return std::to_string(t.w) + "-" + std::to_string(t.l) + " this season" + (t.cw + t.cl && (t.cw != t.w || t.cl != t.l) && !t.conf.empty() ? " \x95 " + std::to_string(t.cw) + "-" + std::to_string(t.cl) + " " + t.conf : ""); }; auto full = [](const StoryTeam& t) { return (t.rank ? "No. " + std::to_string(t.rank) + " " : "") + t.name; };
    const StoryTeam *hot = nullptr, *bats = nullptr, *arms = nullptr; int most = 0, clean = 0, full_ = 0; for (auto& t : T) full_ = std::max(full_, t.w + t.l); double up = 0, low = 1e9; std::string who; for (StoryTeam& t : T) {
        const int n = t.w + t.l; if (!t.l && t.w) { clean++; if (t.rank || clean <= 3) { const std::string w = t.name + " " + std::to_string(t.w) + "-0"; if (t.rank && t.rank <= 6) who = w + (who.empty() ? "" : " \x95 ") + who; else who += (who.empty() ? "" : " \x95 ") + w; } } if (!n || (int)t.r.size() != n) continue; std::stable_sort(t.r.begin(), t.r.end(), [](const auto& a, const auto& b) { return a[0] < b[0]; }); int run = 0, f = 0, g = 0; for (auto& e : t.r) { run = e[1] > e[2] ? run + 1 : 0; f += e[1]; g += e[2]; }
        if (run > most) { most = run; hot = &t; } if (n >= 3 && n * 3 >= full_ * 2) { if ((double)f / n > up) { up = (double)f / n; bats = &t; } if ((double)g / n < low) { low = (double)g / n; arms = &t; } }
    }
    if (hot && most >= 4 && (hot->l || clean < 2)) out.push_back(story(full(*hot) + (most == hot->w && !hot->l ? " is still unbeaten" : " has won " + std::to_string(most) + " in a row"), most == hot->w && !hot->l ? "UNBEATEN" : "HOT STREAK", rec(*hot), hot->id));
    if (clean > 1) out.push_back(story(std::to_string(clean) + " schools are still unbeaten", "PERFECT", who));
    if (bats) out.push_back(story(full(*bats) + " scores the most in the country", story_one(up) + " RUNS A GAME", rec(*bats), bats->id));
    if (arms) out.push_back(story(full(*arms) + " gives up the fewest runs", story_one(low) + " A GAME", rec(*arms), arms->id));
}
// What a season has to tell on the ticker: the scores of its day, who plays today, the poll, how the player's school and its conference stand. All read from the game's own tables:
//   schools   rd(rd(0x857e70) + 48): 768 bytes each, +8 name, +56 short, +0xa0 from bit 6 the conference, +0xa4 from bit 1 the number of its logo; which one the player has: +4 of the table at +4
//   schedule  0x860e0c: from +12 on its pages (one for each conference, one for all others), +16 the first day, +32 how many games, +36 where: 20 bytes each, from bit 0 the day, from bit 20 how it stands (3: played),
//             +4 home side, +12 visitors, the runs at +5 and +13. In a mod with more than 255 schools both are 16 bits wide, their top one belongs to the school, and the table of who is who (0x860f48) is that long
// The word over a school's own pages: the game's short name, but for those that say TECH, a nickname or the letters of another school
static std::string own_code(const std::string& name, const std::string& code) {
    static const std::map<std::string, std::string> K = {{"Georgia Tech", "GA TECH"}, {"Louisiana Tech", "LA TECH"}, {"Texas Tech", "TTU"}, {"Alabama", "ALA"}, {"Arkansas", "ARK"}, {"Gonzaga", "GONZ"}, {"Cal Poly", "CAL POLY"}, {"Texas A&M", "TAMU"}, {"Ole Miss", "OLE MISS"}, {"South Carolina", "SC"}, {"Presbyterian", "PC"}, {"Santa Clara", "SCU"}, {"Connecticut", "UCONN"}, {"The Citadel", "CITADEL"}};
    const auto i = K.find(school_was(name)); return i == K.end() ? code : i->second;
}
static void season_news(EEContext* c, std::vector<BcFeed>& out, bool all, const std::string& a, const std::string& b) {      // a, b: only if these two play each other today
    const u32 li = rd(0x19d864), SIZE = li >> 16 == 0x2409 && (li & 0xffff) >= 728 && (li & 0xffff) < 2048 ? li & 0xffff : 728, db = rd(0x857e70), D = ok(db) ? rd(db + 48) : 0, n = ok(D) ? rd(D + 4) : 0, base = ok(D) ? rd(D) : 0; if (!ok(base) || n < 2 || n > 511) return;
    const u32 S = rd(0x860e0c), X = rd(0x860f48), arr = ok(X) ? rd(X + 12) : 0, H = rd(0x85861c), today = ok(H) ? rd(H + 220) : 0, mine = ok(rd(db + 4)) ? rd(rd(db + 4) + 4) : 0, W = rd(rd(db + 72) + 12), V = rd(rd(db + 68) + 12), P = ok(rd(db + 76)) ? rd(rd(db + 76) + 8) : 0;
    if (!ok(S) || !ok(arr) || today < 1000 || today > 200000 || !ok(W)) return; const bool wide16 = rd(0x28427c) >> 26 == 37;
    struct School { u32 key = 0; int id = 0, rank = 0, conf = 0, bw = 0, bl = 0, w = 0, l = 0, cw = 0, cl = 0; std::string name, abbr; }; std::vector<School> L(n); const EEContext saved = *c; c->r[29].UD[0] = c->r[29].UW[0] - 1024; int games = 0;
    for (u32 i = 1; i < n; i++) { School& s = L[i]; const u32 q = base + SIZE * i, r = W + 48 * i; s.key = i; s.name = wide(q + 8, 24); s.abbr = wide(q + 56, 8); s.conf = rd(q + 0xa0) >> 6 & 31; s.id = rd(q + 0xa4) >> 1 & 511; const u32 k = ok(P) ? rd(P + 4 * i) : 0; s.rank = k >= 1 && k <= 25 ? (int)k : 0;
        s.w = (int)call(c, f_001c19d8, {r, 6}); s.l = (int)call(c, f_001c1a90, {r, 6}); s.cw = (int)call(c, f_001c19d8, {r, 7}); s.cl = (int)call(c, f_001c1a90, {r, 7}); if (s.w > 200 || s.l > 200) s.w = s.l = s.cw = s.cl = 0; games += s.w + s.l; if (i == mine && ok(V)) { s.bw = (int)call(c, f_001c19d8, {V + 48 * i, 6}); s.bl = (int)call(c, f_001c1a90, {V + 48 * i, 6}); if (s.bw > 200 || s.bl > 200) s.bw = s.bl = 0; } }      // (last season's are at +68)
    std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f); c->hi = saved.hi; c->lo = saved.lo; c->fcc = saved.fcc; c->acc = saved.acc;
    auto up = [](std::string s) { for (char& ch : s) if (ch >= 'a' && ch <= 'z') ch -= 32; return s; }; const u32 cl_ = rd(db + 40), cn = ok(cl_) ? rd(cl_ + 8) : 0, cat = ok(cl_) ? rd(cl_ + 16) : 0; auto conf = [&](int k) { return k > 0 && (u32)k <= cn && cn < 64 && ok(cat) ? wide(cat + 152 * (k - 1) + 78, 16) : std::string(); };
    // the games: of the last day that has been played, and of today as far as they are still to come; the player's own first and last ones on the way
    struct Game { const School *a, *b; int ra, rb; u32 day; bool done, off /* rained out */; int at; /* when it begins, minutes from midnight, 0: not known */ }; std::vector<Game> G, soon; Game was{}, next{}; u32 last = 0; std::vector<StoryTeam> tell(n); for (u32 i = 1; i < n; i++) { StoryTeam& t = tell[i]; const School& s = L[i]; t.name = s.name; t.id = s.id; t.conf = conf(s.conf); t.rank = s.rank; t.w = s.w; t.l = s.l; t.cw = s.cw; t.cl = s.cl; }
    for (u32 p = 1; p < 64; p++) {
        const u32 Q = rd(S + 12 + 4 * p); if (!ok(Q) || rd(Q) != S) continue; const u32 from = rd(Q + 16), m = rd(Q + 32), at = rd(Q + 36); if (from > 200000 || m > 20000 || !ok(at)) continue;
        for (u32 i = 0; i < m; i++) {
            const u32 g = at + 20 * i, w = rd(g), day = from + (w & 0x7ff); const u32 ia = wide16 ? ee_rd<u16>(g + 12) : rb(g + 12), ib = wide16 ? ee_rd<u16>(g + 4) : rb(g + 4); if (ia == 255 || ib == 255) continue; const u32 ka = rd(arr + 4 * ia), kb = rd(arr + 4 * ib); if (!ka || !kb || ka >= n || kb >= n) continue;
            const Game e{&L[ka], &L[kb], rb(g + 13) & (wide16 ? 127 : 255), rb(g + 5) & (wide16 ? 127 : 255), day, (w >> 20 & 15) >= 3, (w >> 20 & 15) == 4, (int)(w >> 11 & 511) * 4}; if (e.done && day <= today) last = std::max(last, day); if (e.done && !e.off && day <= today) { tell[ka].r.push_back({(int)day, e.ra, e.rb, 0}); tell[kb].r.push_back({(int)day, e.rb, e.ra, 0}); }
            if (ka == mine || kb == mine) { if (e.done && !e.off && (!was.a || day >= was.day)) was = e; if (!e.done && day >= today && (!next.a || day < next.day)) next = e; }
            if (day <= today && day + 8 > today) G.push_back(e); if (!e.done && day > today && day < today + 7) soon.push_back(e);
        }
    }
    if (!all && std::none_of(G.begin(), G.end(), [&](const Game& g) { return g.day == today && ((g.a->name == a && g.b->name == b) || (g.a->name == b && g.b->name == a)); })) return;
    const int own = mine && mine < n ? L[mine].conf : 0; auto worth = [&](const Game& g) { int v = g.off ? -40 : 0; if (g.a->key == mine || g.b->key == mine) v += 1000; for (const School* s : {g.a, g.b}) { if (s->rank) v += 60 - s->rank; if (own && s->conf == own) v += 25; } return v; };
    std::stable_sort(G.begin(), G.end(), [&](const Game& x, const Game& y) { return worth(x) > worth(y); });
    // the hours of today's games. In the menus: when they begin, on the clock of the player's school. While he plays: how far they are; those that have been played already get their runs inning by inning
    if (mine && mine < n) s_my_zone = wire_school(L[mine].name); if (all) s_day_over = last == today; auto begins = [&](const Game& g, u32 on) {                                   // when a game of that day begins, in New York: so that the clock it is shown by says what the schedule says
        if (g.at >= 480 && g.at < 1440) return g.at - (all ? wire_zone(s_my_zone, kDay0 + (int)today) : s_et_zone);
        static const int H[7][4] = {{1200, 1300, 1300, 1400}, {1600, 1800, 1830, 1900}, {1600, 1800, 1800, 1830}, {1500, 1800, 1800, 1830}, {1700, 1800, 1830, 1900}, {1600, 1800, 1830, 1900}, {1300, 1400, 1500, 1800}}; return hm(H[season_weekday(on)][wire_mix(wire_mix(on, g.b->name), g.a->name) % 4]) - wire_zone(wire_school(g.b->name), kDay0 + (int)on);
    };
    auto hours = [&](const Game& g, BcScore& s) {
        const u32 r = wire_mix(wire_mix(today, g.b->name), g.a->name); int et = begins(g, today); if (all) { if (!g.done) s.when = wire_clock(et + wire_zone(s_my_zone, kDay0 + (int)today)); return; }
        if (!g.done) { s.when = s_et < et ? wire_clock(et + s_et_zone) : "In Progress"; return; }
        WireGame w; w.league = WIRE_NCAA; w.start = et; w.len = 165 + (int)(r / 4 % 30); w.sum[0] = g.ra; w.sum[1] = g.rb; w.r.assign(9, {0, 0}); WireDice D(r); for (int i = 0; i < g.ra; i++) w.r[(size_t)D.of(D.of(3) ? 9 : 3)][0]++; for (int i = 0; i < g.rb; i++) w.r[(size_t)D.of(g.rb > g.ra ? 8 : 9)][1]++; const BcScore q = wire_score(w, s_et, s_et_zone); s.runs[0] = q.runs[0]; s.runs[1] = q.runs[1]; s.when = q.when;
    };
    auto pages = [&](bool done, u32 day, const char* title, const char* when, size_t most) { BcFeed f; f.kind = 3; f.league = title; size_t k = 0; std::vector<std::pair<u32, u32>> two; for (const Game& g : G) if (g.done == done && g.day == day && k < most) { if (!done) { const std::pair<u32, u32> z{g.a->key, g.b->key}; if (std::find(two.begin(), two.end(), z) != two.end()) continue; two.push_back(z); } if (!all && ((g.a->name == a && g.b->name == b) || (g.a->name == b && g.b->name == a)) && g.day == today) continue; BcScore s; for (int t = 0; t < 2; t++) { const School& x = t ? *g.b : *g.a; s.id[t] = x.id; s.rank[t] = x.rank; s.name[t] = x.name; s.abbr[t] = x.abbr; s.runs[t] = done && !g.off ? (t ? g.rb : g.ra) : -1; } s.when = g.off ? "PPD" : when; if (!g.off && g.day == today && (!done || !all)) hours(g, s); if (!g.done && s.when == "In Progress") { continue; }      /* it has begun, but the season has no score of it yet */
            if (!g.off) { const bool over = s.runs[0] >= 0 && !s.when.empty() && s.when[0] == 'F'; const int h = s.runs[1] > s.runs[0]; const School& w = h ? *g.b : *g.a; if (over && w.w + w.l) { s.who = own_code(w.name, w.abbr); s.note = std::to_string(w.w) + "-" + std::to_string(w.l) + " this season" + (w.cw + w.cl && (w.cw != w.w || w.cl != w.l) ? " \x95 " + std::to_string(w.cw) + "-" + std::to_string(w.cl) + " " + conf(w.conf) : ""); }
                else if (!over) { auto rec = [&](const School& x, int won) { const int p = g.done && g.day == today; return x.name + " (" + std::to_string(std::max(0, x.w - (p && won))) + "-" + std::to_string(std::max(0, x.l - (p && !won))) + ")"; }; s.note = rec(*g.a, g.ra > g.rb) + " vs " + rec(*g.b, g.rb > g.ra); } }
            f.games.push_back(s); k++; if (f.games.size() == 4) { out.push_back(f); f.games.clear(); } } if (!f.games.empty()) out.push_back(f); };
    if (mine && mine < n && all) {                                         // how he stands: his record, his last game, his next one
        const School& s = L[mine]; BcFeed f; f.kind = 1; f.league = own_code(s.name, s.abbr); f.a = (s.rank ? "No. " + std::to_string(s.rank) + " " : "") + s.name; std::string l; auto add = [&](const std::string& t) { l += (l.empty() ? "" : " \x95 ") + t; };
        if (s.w + s.l) { add(std::to_string(s.w) + "-" + std::to_string(s.l) + " overall"); if (s.cw + s.cl) add(std::to_string(s.cw) + "-" + std::to_string(s.cl) + " " + conf(own)); } else if (s.bw + s.bl) add(std::to_string(s.bw) + "-" + std::to_string(s.bl) + " last season");
        if (was.a) { const bool h = was.b == &s; const int u = h ? was.rb : was.ra, v = h ? was.ra : was.rb; add("Last game: " + std::string(u > v ? "won " : u < v ? "lost " : "tied ") + std::to_string(std::max(u, v)) + "-" + std::to_string(std::min(u, v)) + (h ? " vs " : " at ") + (h ? was.a : was.b)->name); }
        if (next.a) { const bool h = next.b == &s; const School& o = h ? *next.a : *next.b; const u32 d = next.day - today; add("Next: " + std::string(h ? "" : "at ") + (h ? "vs " : "") + (o.rank ? "No. " + std::to_string(o.rank) + " " : "") + o.name + (d == 0 ? ", today" : d == 1 ? ", tomorrow" : ", in " + std::to_string(d) + " days")); }
        f.line = l; f.right = up(conf(own)); if (!l.empty()) out.push_back(f);
        {   // the same for the dynasty's menus (scorebook.inc)
            SbSeason Z; Z.id = s.id; Z.rank = ok(P) ? (int)rd(P + 4 * mine) : 0; if (Z.rank < 1 || Z.rank > 999) Z.rank = 0; Z.name = s.name; Z.nick = wide(base + SIZE * mine + 112, 24); Z.conf = up(conf(own)); auto rec = [](int w, int l) { return std::to_string(w) + "\x96" + std::to_string(l); }; Z.record = rec(s.w, s.l); Z.within = rec(s.cw, s.cl);
            for (u32 j = 0; j < 35; j++) { const u32 key = rd(base + SIZE * mine + (SIZE > 728 ? 192 : 176) + 8 * j); Z.roster += key && key != ~0u; } auto sub = [&](const School& x) { return rec(x.w, x.l) + (x.rank ? "    /    NO. " + std::to_string(x.rank) : ""); }; Z.sub = sub(s);
            auto date = [&](u32 day, bool full) { int y, m, d; season_date(day, y, m, d); static const char* const M[12] = {"JANUARY", "FEBRUARY", "MARCH", "APRIL", "MAY", "JUNE", "JULY", "AUGUST", "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER"}, *const D[7] = {"SUNDAY", "MONDAY", "TUESDAY", "WEDNESDAY", "THURSDAY", "FRIDAY", "SATURDAY"}; return full ? std::string(D[season_weekday(day)]) + ", " + M[m - 1] + " " + std::to_string(d) : std::string(M[m - 1]).substr(0, 3) + " " + std::to_string(d) + ", " + std::to_string(y); };
            Z.date = date(today, false); Z.year = Z.date.substr(Z.date.size() - 4);
            if (next.a) { Z.home = next.b == &s; const School& o = Z.home ? *next.a : *next.b; Z.oid = o.id; Z.oname = o.name; Z.osub = sub(o); Z.kind = o.conf && o.conf == own ? "CONFERENCE" : "NON-CONFERENCE"; const u32 d = next.day - today; Z.when = date(next.day, true) + "    /    " + (d == 0 ? "TODAY" : d == 1 ? "TOMORROW" : "IN " + std::to_string(d) + " DAYS") + "    /    " + up(wide(base + SIZE * (Z.home ? mine : o.key) + 72, 20)); }
            if (s_log) fprintf(stderr, "[bc] season: day %u, school at %x, %s '%s' %s, %d men, next %s\n", today, base + SIZE * mine, Z.name.c_str(), Z.nick.c_str(), Z.date.c_str(), Z.roster, Z.when.c_str()); sb_season(Z);
        }
    }
    {   // the cards of the Modern ticker: his own next game and those of the poll, today's and the next days'. Never one of the two that play just now
        for (const Game& g : G) if (g.day == today && !g.done) soon.push_back(g); auto merit = [&](const Game& g) { return worth(g) - 8 * (int)(g.day - today); }; std::stable_sort(soon.begin(), soon.end(), [&](const Game& x, const Game& y) { return merit(x) > merit(y); }); std::vector<std::pair<u32, u32>> two; int k = 0, now_ = 0;
        for (const Game& g : soon) {
            const std::pair<u32, u32> z = std::minmax(g.a->key, g.b->key); if (k >= 14 || g.off || !g.a->id || !g.b->id || std::find(two.begin(), two.end(), z) != two.end() || (!all && (g.a->name == a || g.a->name == b || g.b->name == a || g.b->name == b))) continue; BcFeed f; f.kind = 9; BcScore s; for (int t = 0; t < 2; t++) { const School& x = t ? *g.b : *g.a; s.id[t] = x.id; s.rank[t] = x.rank; s.name[t] = x.name; s.abbr[t] = x.abbr; }
            if (g.day == today) hours(g, s); if (s.when == "In Progress") continue; if (g.day == today && ++now_ > 8) continue; two.push_back(z); k++; f.league = wire_tag("", "", "");
            { int et = begins(g, g.day); f.a = wire_when(kDay0 + (int)g.day, kDay0 + (int)today, et + (all ? wire_zone(s_my_zone, kDay0 + (int)today) : s_et_zone), false); } f.games = {s}; out.push_back(f);
        }
    }
    if (last) pages(true, last, !all && last == today ? "TODAY" : "SCORES", "F", 8); pages(false, today, "TODAY", "", games ? 4 : 8);
    if (games) {                                                           // the stories: upsets and the widest win of the last day, then those of the whole season
        const Game *up = nullptr, *wide_ = nullptr; for (const Game& g : G) if (g.done && !g.off && g.day == last && last < today) { const School &w = g.ra > g.rb ? *g.a : *g.b, &l = g.ra > g.rb ? *g.b : *g.a; if (l.rank && !w.rank && (!up || l.rank < (up->ra > up->rb ? up->b : up->a)->rank)) up = &g; if (std::abs(g.ra - g.rb) >= 10 && (!wide_ || std::abs(g.ra - g.rb) > std::abs(wide_->ra - wide_->rb))) wide_ = &g; }
        auto tale = [&](const Game& g, bool upset) { const bool h = g.rb > g.ra; const School &w = h ? *g.b : *g.a, &l = h ? *g.a : *g.b; out.push_back(story(w.name + (upset ? " upsets No. " + std::to_string(l.rank) + " " : " routs ") + l.name, std::to_string(std::max(g.ra, g.rb)) + "-" + std::to_string(std::min(g.ra, g.rb)), w.name + " " + std::to_string(w.w) + "-" + std::to_string(w.l) + " \x95 " + l.name + " " + std::to_string(l.w) + "-" + std::to_string(l.l), w.id)); };
        if (up) tale(*up, true); if (wide_ && wide_ != up) tale(*wide_, false); season_stories(tell, out);
    }
    {   std::vector<const School*> T; for (u32 i = 1; i < n; i++) if (L[i].rank) T.push_back(&L[i]); std::sort(T.begin(), T.end(), [](const School* a, const School* b) { return a->rank < b->rank; });
        for (size_t k = 0; k < T.size(); k += 8) { BcFeed f; f.kind = 2; f.league = "TOP 25"; for (size_t i = k; i < std::min(T.size(), k + 8); i++) f.list.push_back({std::to_string(T[i]->rank), T[i]->name, T[i]->w + T[i]->l ? std::to_string(T[i]->w) + "-" + std::to_string(T[i]->l) : conf(T[i]->conf), T[i]->key == mine ? "x" : ""}), f.logo.push_back(T[i]->id); if (f.list.size() > 1) out.push_back(f); }
    }
    if (own && games && all) {                                             // his conference
        std::vector<const School*> T; for (u32 i = 1; i < n; i++) if (L[i].conf == own) T.push_back(&L[i]); auto pct = [](int w, int l) { return w + l ? (float)w / (w + l) : 0.f; };
        std::sort(T.begin(), T.end(), [&](const School* a, const School* b) { const float p = pct(a->cw, a->cl), q = pct(b->cw, b->cl), r = pct(a->w, a->l), s = pct(b->w, b->l); return p != q ? p > q : r != s ? r > s : a->w > b->w; });
        for (size_t k = 0; k < T.size(); k += 8) { BcFeed f; f.kind = 2; f.league = up(conf(own)); for (size_t i = k; i < std::min(T.size(), k + 8); i++) f.list.push_back({std::to_string(i + 1), T[i]->name, std::to_string(T[i]->w) + "-" + std::to_string(T[i]->l) + (T[i]->cw + T[i]->cl && (T[i]->cw != T[i]->w || T[i]->cl != T[i]->l) ? " (" + std::to_string(T[i]->cw) + "-" + std::to_string(T[i]->cl) + ")" : ""), T[i]->key == mine ? "x" : ""}), f.logo.push_back(T[i]->id); out.push_back(f); }
    }
    if (games) {                                                           // who leads in what: his own men, then all of them
        // men     db+116 / db+172 (those who pitch): sorted, 12 bytes each: key, place in the tables. Tables db+4k: +28 how many, +36 where, +52 bytes. 31 the men (84 bytes: +56 first, +68 last name),
        //         37 (4 bytes: bits 0-7 games, 23.. runs), 38 / 39 at bat against left / right: HR RBI 1B 2B | 3B K BB . | . HBP SF, from bit 21 PA; 49 pitching (G, from 8 innings, 17 thirds, 19 won, 25 lost | R ER), 50 / 51 (from 14 K)
        static u32 of[3]; static std::vector<BcFeed> kept; const u32 stamp[3] = {today, (u32)games, mine};
        if (std::memcmp(of, stamp, sizeof of)) {
            std::memcpy(of, stamp, sizeof of); kept.clear();
            auto table = [&](int k, u32 bytes, u32& many) { const u32 t = rd(db + 4 * k); many = ok(t) ? rd(t + 28) : 0; const u32 at = many && many < 65536 ? rd(t + 36) : 0; return ok(at) && rd(t + 52) >= many * bytes ? at : 0; };
            auto keys = [&](u32 off) { std::unordered_map<u32, u32> m; const u32 t = rd(db + off), at = ok(t) ? rd(t) : 0, k = ok(t) ? rd(t + 4) : 0; if (ok(at) && k < 65536) for (u32 i = 0; i < k; i++) m[rd(at + 12 * i)] = rd(at + 12 * i + 4); return m; };
            u32 nm, nb, nl, nr, np, nq, nu; const u32 M = table(31, 84, nm), B = table(37, 4, nb), BL = table(38, 12, nl), BR = table(39, 12, nr), Q = table(49, 12, np), QL = table(50, 12, nq), QR = table(51, 12, nu); const auto bat = keys(116), arm = keys(172);
            struct Man { const School* s; u32 key; std::string name; int ab = 0, h = 0, hr = 0, rbi = 0, r = 0, pa = 0, w = 0, er = 0, out = 0, k = 0; }; std::vector<Man> all_;
            if (M && B && BL && BR && Q && QL && QR) for (u32 i = 1; i < n; i++) for (u32 j = 0; j < 40; j++) {
                const u32 key = rd(base + SIZE * i + 0xb0 + 8 * j); if (!key) continue; const auto e = bat.find(key); if (e == bat.end() || e->second >= std::min({nm, nb, nl, nr})) continue; Man x{&L[i], key};
                for (u32 t : {BL, BR}) { const u32 a = rd(t + 12 * e->second), b = rd(t + 12 * e->second + 4), d = rd(t + 12 * e->second + 8); const int hr = a & 127, pa = d >> 21; x.hr += hr; x.rbi += a >> 7 & 255; x.h += hr + (a >> 15 & 255) + (a >> 23 & 255) + (b & 127); x.pa += pa; x.ab += pa - (int)(b >> 15 & 255) - (int)(d >> 7 & 127) - (int)(d >> 14 & 127); }
                x.r = rd(B + 4 * e->second) >> 23;
                if (const auto p = arm.find(key); p != arm.end() && p->second < std::min({np, nq, nu})) { const u32 a = rd(Q + 12 * p->second), b = rd(Q + 12 * p->second + 4); x.out = 3 * (a >> 8 & 511) + (a >> 17 & 3); x.w = a >> 19 & 63; x.er = b >> 8 & 255; x.k = (rd(QL + 12 * p->second) >> 14 & 255) + (rd(QR + 12 * p->second) >> 14 & 255); }
                if (!x.pa && !x.out) continue; char s[17] = {}; auto word = [&](u32 off, int k) { std::memset(s, 0, sizeof s); for (int z = 0; z < k; z++) s[z] = (char)rb(M + 84 * e->second + off + z); return std::string(s); }; const std::string first = word(56, 12); x.name = (first.empty() ? "" : first.substr(0, 1) + ". ") + word(68, 16); all_.push_back(x);
            }
            // (who counts for an average: 2.5 times at bat, one inning for each game of his school)
            struct What { const char* name; std::function<double(const Man&)> v; std::function<bool(const Man&)> fit; int form; }; auto played = [](const Man& m) { return std::max(1, m.s->w + m.s->l); };
            const auto any = [](const Man&) { return true; }; const What what[8] = {
                {"AVG", [](const Man& m) { return m.ab ? (double)m.h / m.ab : 0; }, [&](const Man& m) { return m.ab > 0 && m.pa * 2 >= 5 * played(m); }, 1}, {"HR", [](const Man& m) { return (double)m.hr; }, any, 0}, {"RBI", [](const Man& m) { return (double)m.rbi; }, any, 0}, {"RUNS", [](const Man& m) { return (double)m.r; }, any, 0},
                {"ERA", [](const Man& m) { return -27.0 * m.er / std::max(1, m.out); }, [&](const Man& m) { return m.out >= 3 * played(m); }, 2}, {"SO", [](const Man& m) { return (double)m.k; }, any, 0}, {"WINS", [](const Man& m) { return (double)m.w; }, any, 0}, {"HITS", [](const Man& m) { return (double)m.h; }, any, 0}};
            auto told = [](const What& w, const Man& m) { const double v = w.v(m); char t[16]; if (w.form == 1) { std::snprintf(t, sizeof t, "%.3f", v); return std::string(v < 1 ? t + 1 : t); } if (w.form == 2) std::snprintf(t, sizeof t, "%.2f", -v + 0.0); else std::snprintf(t, sizeof t, "%d", (int)v); return std::string(t); };
            auto best = [&](const What& w, bool his, size_t most) { std::vector<const Man*> T; for (const Man& m : all_) if ((!his || m.s->key == mine) && w.fit(m) && (w.form == 2 || w.v(m) > 0)) T.push_back(&m); auto more = [&](const Man* a, const Man* b) { const double p = w.v(*a), q = w.v(*b); return p != q ? p > q : a->pa + a->out != b->pa + b->out ? a->pa + a->out > b->pa + b->out : a->key < b->key; }; const size_t k = std::min(most, T.size()); std::partial_sort(T.begin(), T.begin() + k, T.end(), more); T.resize(k); return T; };
            if (mine && mine < n) { BcFeed f; f.kind = 2; f.league = own_code(L[mine].name, L[mine].abbr) + "\nLEADERS"; for (int i : {0, 1, 2, 3, 4, 5, 6, 7}) if (const auto T = best(what[i], true, 1); !T.empty()) f.list.push_back({what[i].name, T[0]->name, told(what[i], *T[0]), ""}); if (f.list.size() > 3) kept.push_back(f); }
            for (int i : {0, 1, 2, 4, 5}) { BcFeed f; f.kind = 2; f.league = std::string(what[i].name) + "\nLEADERS"; const auto T = best(what[i], false, 8); int place = 0; for (size_t k = 0; k < T.size(); k++) { if (!k || told(what[i], *T[k]) != told(what[i], *T[k - 1])) place = (int)k + 1; f.list.push_back({std::to_string(place), T[k]->name, told(what[i], *T[k]), T[k]->s->key == mine ? "x" : ""}); f.logo.push_back(T[k]->s->id); f.of.push_back(own_code(T[k]->s->name, T[k]->s->abbr)); } if (f.list.size() > 3) kept.push_back(f); }
            if (s_log) { fprintf(stderr, "[bc] leaders: %d men with numbers, %d pages\n", (int)all_.size(), (int)kept.size()); for (auto& f : kept) { fprintf(stderr, "[bc]   %s:", f.league.substr(0, f.league.find('\n')).c_str()); for (auto& e : f.list) fprintf(stderr, " %s %s %s,", e[0].c_str(), e[1].c_str(), e[2].c_str()); fprintf(stderr, "\n"); } }
        }
        for (const BcFeed& f : kept) out.push_back(f);
    }
    // in which order: he himself and his men, the scores, his conference, today's games, who leads at bat, the poll, who leads on the mound
    if (all) { const std::string me = own ? own_code(L[mine].name, L[mine].abbr) : std::string(), cf = own ? up(conf(own)) : std::string(); auto at = [&](const BcFeed& f) { const std::string w = f.league.substr(0, f.league.find('\n')); return f.league == "NCAA\nSTORIES" ? 1 : f.kind == 1 ? 0 : f.league == me + "\nLEADERS" ? 1 : w == "SCORES" ? 2 : f.league == cf ? 3 : w == "TODAY" ? 4 : f.league == "TOP 25" ? 6 : w == "ERA" || w == "SO" ? 7 : 5; }; std::stable_sort(out.begin(), out.end(), [&](const BcFeed& x, const BcFeed& y) { return at(x) < at(y); }); }
    else { auto at = [](const BcFeed& f) { return f.league == "NCAA\nSTORIES" ? 0 : f.league.find("\nLEADERS") != std::string::npos ? 1 : f.league == "TOP 25" ? 2 : 3; }; std::stable_sort(out.begin(), out.end(), [&](const BcFeed& x, const BcFeed& y) { return at(x) < at(y); }); }      // (in a game there is time for a page or two: what is worth telling first, the games last)
}
static u32 s_mph = 0, s_mph_at = 0;                                    // see bc_text
// Where the strike zone is on the screen, and the pitch that has crossed it. x: towards first base, y: up, 1 is the zone's edge; from there to a place on the field (2dfc70: it knows how tall the man
// at bat is) and through the game's camera onto the picture
void f_002dfc70(EEContext*); void f_002f5c58(EEContext*); void bc_swing_usual(int how, int exit);
static void zone_look(EEContext* c, BcGame& g, u32 G, u32 n, u32 now) {
    static u32 pitch = 0, spent = 0; static float was[4] = {}; const u32 ball = rd(rd(G + 1804) + 20); if (n != pitch) { pitch = n; g.mark = 0; spent = 0; }      // spent: this pitch has had its mark
    if (s_thrown > g.mark_on || g.done || g.replay || g.phase < 4 || g.phase > 7) g.mark = 0; if (g.phase < 4 || g.phase > 7 || g.replay || g.paused || !ok(ball)) return;
    BcPitch* const p = g.thrown_to.empty() ? nullptr : &g.thrown_to.back(); const int since = (int)(now - g.crossed); const bool here = p && s_thrown && s_thrown <= g.crossed && since >= 0 && since < 300;
    // a pitch that was let go: what the game calls it; one he swung at: where it was
    if (here && !g.mark && !spent && since >= 2 && since < 40) { int m = 0; if (p->swing || p->call > 2) m = std::fabs(p->x) <= 1 && std::fabs(p->y) <= 1 ? 2 : 1; else if (p->call) m = p->call; else if (since > 25) m = std::fabs(p->x) <= 1 && std::fabs(p->y) <= 1 ? 2 : 1; if (m) { g.mark = m; g.mark_on = now; spent = 1; was[2] = was[0]; if (s_log) fprintf(stderr, "[bc] tick %u: mark %s at %.2f %.2f, call %d, swing %d\n", now, m == 2 ? "strike" : "ball", p->x, p->y, p->call, (int)p->swing); } }
    if (!g.mark && now % 4) return;
    const EEContext saved = *c; const u32 M = c->r[29].UW[0] - 1024; c->r[29].UD[0] = c->r[29].UW[0] - 2048; const u32 view = call(c, f_002f5c58, {G, 1});
    if (ok(view)) {
        auto at = [&](float x, float y, float* o) { ee_wr<float>(M, x); ee_wr<float>(M + 4, y); call(c, f_002dfc70, {M + 16, ball, M}); ee_wr<float>(M + 28, 1); call(c, f_004c85c8, {M + 32, view, M + 16}); o[0] = ee_rd<float>(M + 32); o[1] = ee_rd<float>(M + 36); return std::isfinite(o[0]) && std::isfinite(o[1]) && std::fabs(o[0]) < 4 && std::fabs(o[1]) < 4; };
        float a[2], b[2]; if (at(-1, -1, a) && at(1, 1, b)) { g.zone_at[0] = std::min(a[0], b[0]); g.zone_at[2] = std::max(a[0], b[0]); g.zone_at[1] = std::min(a[1], b[1]); g.zone_at[3] = std::max(a[1], b[1]); }
        // the picture has cut to another camera (the ball is hit): what stood at the zone goes with it
        if (g.mark) { const float w = g.zone_at[2] - g.zone_at[0], o = was[2] - was[0]; if (o > 0 && (w > o * 1.3f || w < o * .75f || std::fabs(g.zone_at[0] - was[0]) + std::fabs(g.zone_at[1] - was[1]) > .08f)) g.mark = 0; std::memcpy(was, g.zone_at, sizeof was); }
        if (g.mark && p) { if (at(p->x, p->y, a) && at(p->x + 1.45f / 9, p->y, b)) { extern float g_hud_k; const float K = g_hud_k > .1f ? g_hud_k : 1.f; g.mark_at[0] = .5f + (a[0] - .5f) / K; g.mark_at[1] = a[1]; g.mark_at[2] = std::fabs(b[0] - a[0]) / K; } else g.mark = 0; }
        if (s_log && now % 240 == 0) fprintf(stderr, "[bc] tick %u: zone %.3f %.3f to %.3f %.3f\n", now, g.zone_at[0], g.zone_at[1], g.zone_at[2], g.zone_at[3]);
    }
    std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f); c->hi = saved.hi; c->lo = saved.lo; c->fcc = saved.fcc; c->acc = saved.acc;
}
static void swing_word(BcGame& g, u32 now) {                // how a swing was, once it is known what came of it. Not for the ones the player sees from the mound: those are the other side's
    BcTrack& t = g.track; if (t.list.empty()) return; BcPitch& p = t.list.back(); if (!p.yours) return; const int since = (int)(now - t.crossed); static u32 told = 0;
    if (const bool mine = s_raw_at && s_raw_at + 40 >= s_thrown && s_raw_at <= now && s_thrown <= t.crossed; (p.bat || mine) && p.word.empty() && told != t.crossed && since >= 8 && since < 90 && !g.replay && !(t.hit_at && !p.exit && since < 20)) { told = t.crossed; int how = p.bat ? p.how : s_raw > .33f ? -1 : s_raw < -.33f ? 1 : 0; if (mine && std::fabs(s_raw) >= 1) how = s_raw > 0 ? -2 : 2; bc_swing_usual(how, t.hit_at ? p.exit : 0); }
    int kind = 0; std::string w; if (bc_swing_said(kind, w) && s_thrown && now - s_thrown < 300) { const size_t k = w.find(", "); p.grade = kind; p.word = w.substr(0, k); p.came = k == std::string::npos ? "" : w.substr(k + 2); p.bat = true; if (s_log) fprintf(stderr, "[bc] tick %u: swing word %d %s\n", now, kind, w.c_str()); }
    if (!g_settings.swing_feedback && p.bat) p.how = -9;
}
// Where the game is. While the next one is being loaded the numbers of the one before are still in memory: the ticker and the score came over the loading page of the second game.
extern bool g_on_field; static u32 phase_of(u32 G) { return g_on_field ? rd(rd(G + 1380) + 20) : 1; }
void theme_scene(int scene, bool hold);              // theme_music.cpp
void bc_gather(EEContext* c) {
    if (static const char* e = std::getenv("MVP_TESTGATE"); e) { static u32 at = 0; const u32 t = ee_rd<u32>(0x858af4), n = std::max(200, std::atoi(e)); if (s_phase >= 4 && t / (n / 2) != at) { at = t / (n / 2); bc_layout(at & 1 ? "REPLAYENTER" : "REPLAYEXIT"); } }      // (to look at the ways into a replay and out of it)
    static BcGame g; static bool was = false; const u32 now = ee_rd<u32>(0x858af4); static u32 last = ~0u; if (now == last) return; last = now; g.clock = now;
    const u32 G = rd(rd(0x8599a0) + 8), sit = rd(G + 1732), S = rd(sit + 20), H = rd(S), A = rd(S + 4);
    extern bool g_mini_game; if (g_mini_game || !ok(G) || !ok(sit) || !ok(S) || !ok(H) || !ok(A)) { if (was) { extern std::atomic<float> g_day_run; g_day_run = -1; g = BcGame(); s_mph = 0; bc_publish(g); was = false; dt_post([] { g_live_view = false; }); theme_scene(0, false); } s_phase = 0; return; }
    static u32 match = 1; { static u32 before = 0; const u32 ph = phase_of(G); if (ph == 1 && before > 1) { g = BcGame(); g.clock = now; s_mph = 0; s_between = 0; ++match; if (s_log) fprintf(stderr, "[bc] tick %u: a new game\n", now); } if (ph == 1 && before != 1) s_day_due = true; before = ph; } g.match = match;      // the next one, or this one from the beginning: nothing of the old one stays on the screen
    was = g.on = true; team(g.team[1], H, rd(S + 8)); team(g.team[0], A, rd(S + 12)); { extern std::string g_park_file; bool bc_place(const std::string&, BcGame&); static std::string known; if (known != g_park_file || g.venue.empty()) { known = g_park_file; g.venue.clear(); g.city.clear(); g.state.clear(); bc_place(known, g); if (s_log) fprintf(stderr, "[bc] the ballpark: %s, %s, %s, %s\n", known.c_str(), g.venue.c_str(), g.city.c_str(), g.state.c_str()); } } { static std::string home; static bool open = false; const std::string& h = g.team[1].school; if (s_day_due) open = true; if (phase_of(G) > 2) open = false; if (open && !h.empty() && (s_day_due || h != home)) { const bool first = s_day_due; s_day_due = false; home = h; game_day(c, h, first); } }      // (while it is being loaded the schools of the one before are still there for a moment)
    g.inning = rb(S + 20) + 1; g.outs = std::min<int>(rb(S + 21), 3); g.strikes = std::min<int>(rb(S + 22), 2); g.balls = std::min<int>(rb(S + 23), 3); s_strikes = g.strikes; const u32 half = rd(S + 28) ? 1 : 0; g.bottom = !half;       // 1: the visitors bat
    { extern std::atomic<float> g_day_run; g_day_run = (g.inning - 1) * 2 + (g.bottom ? 1 : 0) + std::min(g.outs, 3) / 3.f; }
    {   // An at-bat is over when the count goes back (the game sets it to nothing and, after a walk, for a while to the old one again) or another man is up: the network's sign has the place of the count until he gets his first pitch
        static int balls = 0, strikes = 0; static u32 man = 0, at = 0; const u32 k = at_bat(G); if (at > now) at = 0; if (k != man || g.balls < balls || g.strikes < strikes || rb(S + 23) > 3) { if (!g.over) at = now; g.over = true; } if (k != man) at = now; man = k; balls = g.balls; strikes = g.strikes;
        if (g.over && s_thrown > at && s_thrown <= now && !g.balls && !g.strikes) g.over = false; if (g.over && s_thrown > at && now - s_thrown > 100 && (g.balls || g.strikes)) g.over = false;
    }
    {   // a half inning is over when the sides change: with that the game cuts away from the field. The runs of each inning
        static int outs = 0, bot = -1, inn = 0; static u32 game = 0; if (game != H + match) { game = H + match; bot = -1; g.half_at = 0; }
        extern void gs_curtain(); extern void gs_curtain_near(bool); extern u64 g_gs_frame; const bool sides = bot >= 0 && (bot != g.bottom || inn != g.inning); if (sides) { s_between = std::max<u32>(2, now); if (s_log) fprintf(stderr, "[bc] sides change at %u, frame %llu\n", now, (unsigned long long)g_gs_frame); } gs_curtain_near(s_between > 1);        // the curtain falls between the halves
        if (sides && now - g.half_at > 300) { g.half_at = now; g.half_inn = inn; g.half_bot = bot; }
        if (static u32 told = 0; s_log && told != g.half_at) { told = g.half_at; fprintf(stderr, "[bc] half over at %u\n", told); }
        outs = g.outs; bot = g.bottom; inn = g.inning; for (int i = 0; i < 16; i++) { g.line[0][i] = rb(A + 356 + i); g.line[1][i] = rb(H + 356 + i); }
    }
    g.play = bc_in_play();
    if (ok(s_cam) && now - s_cam_at < 60 && g.phase == 4 && now % 8 == 0) {     // where the man at bat and the catcher are on the screen, from the pitcher's side: 36 inches to both sides of the middle of the plate. Nothing is put on top of that
        const EEContext saved = *c; const u32 M = c->r[29].UW[0] - 512; c->r[29].UD[0] = c->r[29].UW[0] - 1024; float at[2]; const float D = 36 * .7071f;
        for (int i = 0; i < 2; i++) { const float d = i ? D : -D; ee_wr<float>(M + 32, d); ee_wr<float>(M + 36, 30); ee_wr<float>(M + 40, -d); ee_wr<float>(M + 44, 1); call(c, f_004c85c8, {M, s_cam, M + 32}); at[i] = ee_rd<float>(M); }
        std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f); c->hi = saved.hi; c->lo = saved.lo; c->fcc = saved.fcc; c->acc = saved.acc;
        const float l = std::min(at[0], at[1]), r = std::max(at[0], at[1]); if (l > -.5f && r < 1.5f && r - l > .02f) { if (s_log && std::fabs(l - g.plate[0]) + std::fabs(r - g.plate[1]) > .02f) fprintf(stderr, "[bc] tick %u: the plate from %.3f to %.3f\n", now, l, r); g.plate[0] = l; g.plate[1] = r; }
    }
    if (g.live = s_live && now - s_live_at < 6; g.live) {                    // the runners: +80 where a man is, +564 out, +976 what he does (9: he runs). The one who is the furthest is on the picture
        const EEContext saved = *c; c->r[29].UD[0] = c->r[29].UW[0] - 1024; const u32 man[4] = {s_who[2], s_who[1], s_who[0], call(c, f_002fa138, {G})};
        std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f); c->hi = saved.hi; c->lo = saved.lo; c->fcc = saved.fcc; c->acc = saved.acc; g.runs.clear(); g.lead = 0;
        for (int i = 0; i < 4; i++) { const u32 r = man[i]; if (!ok(r) || rd(r + 564) || (i == 3 && (!bc_in_play() || rd(r + 976) != 9 || r == man[0] || r == man[1] || r == man[2]))) continue; const float t = ee_rd<float>(r + 80) / 1080, f = ee_rd<float>(r + 88) / 1080; if (t > -.12f && t < 1.15f && f > -.12f && f < 1.15f) { if (!g.lead) g.lead = r; g.runs.push_back({std::min(1.04f, std::max(0.f, t)), std::min(1.04f, std::max(0.f, f))}); } }
    }
    g.bases = 0; for (int i = 0; i < 3; i++) if (ok(s_who[i])) g.bases |= 1 << i; s_runners = g.bases != 0;
    {   // whose play it was, for the logo on the way into its replay: an out is the fielders', anything else the hitters'
        static u32 thrown = 0; static int bot = 0, outs = 0, inn = 0; if (thrown != s_thrown) { thrown = s_thrown; bot = g.bottom; outs = g.outs; inn = g.inning; }
        const bool out = bot != (int)g.bottom || inn != g.inning || g.outs > outs; const int bat = bot ? 1 : 0; s_play_team = out ? 1 - bat : bat;
    }
    if (s_gate) {                                                          // the wood opens again once the picture behind it is another one
        const bool on = rd(0x85f0fc) != 0; const u32 n = now - s_gate_at; if (!s_gate_cut && (s_gate == 1 ? n >= 72 : n >= 28 && (on == (s_gate == 2) || n > 90))) { s_gate_cut = now; if (s_gate == 2) s_rep_cut = now; gate_open(); }
        if ((s_gate_cut && now - s_gate_cut > 60) || n > 600) { if (!s_gate_cut) gate_open(); s_gate = 0; }
    }
    { static u32 game = 0; static bool two = false; if (game != H + match) { game = H + match; two = false; } if (g_pad[1].connected && g_pad[1].buttons) two = true; g.versus = two; }      // a second pad plays in this game
    g.paused = s_held; g.flying = s_thrown && now >= s_thrown && now - s_thrown < 600 && (!s_landed || now - s_landed < 34);
    { const u32 ph = phase_of(G); g.phase = (int)ph; g.between = ph == 2; if (!g.between) s_between = 0; }                    // between two halves there is no at-bat
    { static u32 end = 0; if (g.phase != 11) end = 0; else if (!end) end = now; const int sc = g.phase == 1 ? 1 : g.between ? 2 : end && now - end > 90 ? 3 : 0; if (static int was = 0; s_log && was != sc) { was = sc; fprintf(stderr, "[bc] tick %u: theme %d\n", now, sc); } theme_scene(sc, g.paused); }
    { static bool was = false; if (s_log && was != g.paused) fprintf(stderr, "[bc] tick %u: paused %d\n", now, (int)g.paused); was = g.paused; }      // the pause menu, and all its pages, have the screen
    { static bool was = false; const bool f = rd(0x85f0fc) != 0; if (s_log && was != f) fprintf(stderr, "[bc] tick %u: replay flag %d\n", now, (int)f); was = f; }
    // A replay: the game's flag, or from the wipe into one to the wipe out of it. Whoever presses a button during a wipe calls the replay off, and there is no wipe out of it: as soon as the next pitch
    // is due nothing of a replay or a pause can be left, whatever has been seen or not
    // (0x85f0fc: a replay the player has asked for. The ones the game shows by itself run in its camera scripts, which have a flag of their own: hle_script_replay)
    { static u32 on_at = 0; static bool seen = false, was = false; const u32 ph_ = phase_of(G); const bool own = ok(s_script) && rd(s_script + 68) == 1, on = rd(0x85f0fc) != 0 || own; if (s_rep_in > now || s_rep_out > now || on_at > now) s_rep_in = s_rep_out = on_at = 0;
      if (on) { on_at = now; seen = true; } if (s_rep_in && now - s_rep_in < 3) seen = on; const bool out = s_rep_out && s_rep_out >= s_rep_in;
      if (s_rep_in && !out && !on && now - s_rep_in > 60 && (ph_ == 5 || (seen ? now - on_at > 40 : now - s_rep_in > 240))) s_rep_in = 0;                        // (called off by a button: there is no wipe out of it)
      g.replay = on || (on_at && now - on_at < 20) || (s_rep_in && !out) || (s_rep_out && now - s_rep_out < 50); g_in_replay = g.replay; if (s_log && was != g.replay) fprintf(stderr, "[bc] tick %u: replay %d (asked for %d, script %d, wipe in %u out %u)\n", now, (int)g.replay, (int)rd(0x85f0fc), (int)own, s_rep_in, s_rep_out); was = g.replay; }
    {   // the third out and a replay of it: the board of the half that is over comes 0.8 seconds after the replay's first picture and stays until the sides have changed. Not after the last out of the game, that has its own
        // board, and not over a replay the player has asked for. (R + 32: how many innings the game has)
        const u32 q = rd(G + 1732), R = ok(q) ? rd(q + 16) : 0, all = ok(R) && rd(R + 32) >= 1 && rd(R + 32) <= 9 ? rd(R + 32) : 9; const int d = g.team[1].runs - g.team[0].runs; const bool last = g.inning >= (int)all && (g.bottom ? d != 0 : d > 0); static u32 match_ = 0, in = 0;
        static u32 walk = 0; if (g.phase != 3) walk = now; if (g.ahead.at && (match_ != match || g.half_at + 48 > g.ahead.at || g.phase < 2 || g.phase == 4 || g.phase == 5 || g.phase > 10 || now - walk > 20 || now + 400 < g.ahead.at || (now > g.ahead.at && now - g.ahead.at > 3000))) g.ahead.at = 0;
        if (!g.ahead.at && g.outs > 2 && !last && s_rep_in && g.replay && !rd(0x85f0fc) && s_rep_in != in && g.phase > 5 && g.phase < 10) { in = s_rep_in; if (const bool cut = s_rep_cut >= s_rep_in; cut || now - s_rep_in > 150) { match_ = match; g.ahead.at = (cut ? s_rep_cut : now) + 48; g.ahead.inn = g.inning; g.ahead.bot = g.bottom; if (s_log) fprintf(stderr, "[bc] tick %u: the board over the replay from %u on, %s %d\n", now, g.ahead.at, g.bottom ? "end" : "middle", g.inning); } else in = 0; }
    }
    {   // the pitches he can choose from: the pitch being made has them at +68 (their number at +64) in the order of the buttons, the kind of the chosen one at +60 (15: none yet). What the pitches are like depends on the mode of the game, which is looked up once and kept at G + 1724: asked before the game knows it, everybody pitches by another mode's rules
        const u32 P2 = rd(rd(G + 1740) + 440), man = rd(G + 1592), n = ok(P2) ? rd(P2 + 64) : 0; g.chosen = -1; if (!ok(man) || n < 1 || n > 5) g.slots = 0; else {
            static u32 was = 0, at = 0; const u32 id = rd(man + 1512), h = id * 8 + n + (u32)g.pitches * 64; g.slots = (int)n; if (const u32 k = rd(P2 + 60); k < 15) for (u32 i = 0; i < n; i++) if (rd(P2 + 68 + 4 * i) == k) g.chosen = (int)i;
            if (rd(G + 1724) && s_phase >= 3 && (h != was || now - at > 120)) {
                was = h; at = now; const EEContext saved = *c; c->r[29].UD[0] = c->r[29].UW[0] - 1024; const u32 o = c->r[29].UW[0] + 256; call(c, f_003be230, {man + 992}); g.energy = std::min(1.f, std::max(0.f, c->f[0].f)); { extern void feel_energy(float); feel_energy(g.energy); } g.ask = call(c, f_0048c1a8, {rd(G + 1764)}) != 0;
                for (u32 i = 0; i < n; i++) { BcSlot& s = g.slot[i]; s.kind = (int)rd(P2 + 68 + 4 * i); call(c, f_00173238, {o}); call(c, f_0039c688, {rd(P2 + 4) + 44, id, (u32)s.kind, o}); const float mph = ee_rd<float>(o + 12); s.conf = std::min(1.f, std::max(0.f, ee_rd<float>(o + 32))); s.hi = mph > 30 && mph < 120 ? (int)(mph + .5f) : 0; s.lo = s.hi - 4; }
                std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f); c->hi = saved.hi; c->lo = saved.lo; c->fcc = saved.fcc; c->acc = saved.acc;
            }
            g.pick_off = g.bases != 0;
        }
    }
    // all pitches of the game, 20 bytes each: whose, and at +16 which side he plays for; and what has happened, 20 bytes each too: at +16 what (11 a home run)
    const u32 L = rd(rd(sit + 12) + 12), n = rd(L + 4), list = rd(L + 3688), P = rd(G + 1592), T = half ? A : H; static u32 pitches = ~0u, events = ~0u; static int fast = 0;
    if (ok(L) && n < 2000) {
        if (n != pitches) {
            if (n > pitches && !g.pitch_at) g.pitch_at = now;
            if (n > pitches && n && ok(list)) {                            // a pitch is over the plate: +8 and +12 where (1: the edge of the zone), +16 what it was (from bit 1 on)
                const u32 R = list + 20 * (n - 1); BcPitch p; p.x = ee_rd<float>(R + 8); p.y = ee_rd<float>(R + 12); p.kind = rb(R + 16) >> 1 & 15; if (!(std::fabs(p.x) < 50 && std::fabs(p.y) < 50)) p.x = p.y = 0;
                { const u32 C = rd(rd(G + 1732) + 16); if (ok(C)) for (u32 i = 0; i < 4; i++) p.yours |= rd(C + 128 + 4 * ((half ? 4 : 0) + i)) < 8; } if (now - s_how_at[1] < 150) { p.how = s_how[1]; s_how_at[1] = 0; } if (g.thrown_to.size() > 19) g.thrown_to.clear(); { const float v = ok(rd(rd(G + 1804) + 20)) ? ee_rd<float>(rd(rd(G + 1804) + 20) + 900) : 0; fast = v > 40 && v < 110 ? (int)(v + .5f) : 0; } g.thrown_to.push_back(p); g.crossed = now - s_cross < 0x80000000u ? now : s_cross;
                { BcTrack& t = g.track; if (t.key != g.batter.key || t.list.size() > 19) t = BcTrack(); t.key = g.batter.key; t.man = g.batter; t.bottom = g.bottom; t.crossed = g.crossed; t.hit_at = t.known = 0; t.list.push_back(p); }
                if (ok(s_cam) && now - s_cam_at < 900) {                   // from which side the zone is seen: two points beside the plate on the screen
                    const EEContext saved = *c; const u32 M = c->r[29].UW[0] - 512; c->r[29].UD[0] = c->r[29].UW[0] - 1024; float at[2];
                    for (int i = 0; i < 2; i++) { const float d = i ? 14.f : -14.f; ee_wr<float>(M + 32, d); ee_wr<float>(M + 36, 30); ee_wr<float>(M + 40, -d); ee_wr<float>(M + 44, 1); call(c, f_004c85c8, {M, s_cam, M + 32}); at[i] = ee_rd<float>(M); }
                    std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f); c->hi = saved.hi; c->lo = saved.lo; c->fcc = saved.fcc; c->acc = saved.acc; if (at[0] != at[1]) g.behind = at[0] < at[1]; if (s_log) fprintf(stderr, "[bc] seen: %.3f %.3f\n", at[0], at[1]);
                }
                if (s_log) fprintf(stderr, "[bc] tick %u: pitch %d at %.2f %.2f, let go %d%s\n", now, p.kind, p.x, p.y, p.how, p.yours ? ", a player bats" : "");
            }
            pitches = n; g.thrown = (int)n;
        }
        auto learn = [&](BcPitch& p, u32& hit_at) {                        // what has become known about the last pitch
            if (!p.mph && s_mph && s_mph_at + 60 >= g.crossed) p.mph = (int)s_mph; if (s_call_at + 20 >= g.crossed && s_call_at < g.crossed + 300) p.call = (int)s_call;
            if (s_how_at[0] + 40 >= g.crossed && s_how_at[0]) { p.swing = true; if (p.yours) p.how = s_how[0], p.bat = true; } if (s_swung && s_swung >= s_thrown && s_swung < g.crossed + 60 && s_thrown <= g.crossed) p.swing = true; if (s_hit && s_hit + 60 > g.crossed && s_hit < g.crossed + 300) { hit_at = s_hit; const float v = ee_rd<float>(rd(rd(G + 1804) + 20) + 956) / 17.6f; if (now - s_hit < 4 && now >= s_hit && v > 20 && v < 130) p.exit = (int)(v + .5f); }
        };
        if (!g.thrown_to.empty()) learn(g.thrown_to.back(), g.hit_at);
        if (BcTrack& t = g.track; !t.list.empty() && now - t.crossed + 100 < 700) {      // the card's own copy: with strike three the game has the next man at the plate three ticks after the ball is in the glove
            BcPitch& p = t.list.back(); learn(p, t.hit_at); const bool landed = s_landed && s_landed >= s_thrown; if (!t.known) t.behind = g.behind;
            if (!t.known && (landed ? now - s_landed >= (t.key == g.batter.key ? 34 : 14) : now - t.crossed < 0x80000000u && now - t.crossed > 45)) { t.known = now; if (s_log) fprintf(stderr, "[bc] tick %u: known: call %d, swing %d, how %d, mph %d, exit %d\n", now, p.call, (int)p.swing, p.how, p.mph, p.exit); }
            if (t.known && !p.mph) p.mph = fast; int pci_spot(u32, bool, float*); if (p.aimed < 2 && (!t.known || now - t.known < 60)) { float at[2]; if (const int k = pci_spot(s_thrown, now - t.crossed < 0x80000000u, at); k > p.aimed) { p.aimed = k; p.aim[0] = at[0]; p.aim[1] = at[1]; } }
        }
        const u32 id = rd(P + 1508), own = rd(P + 1512); int k = 0; for (u32 i = 0; i < n && ok(list); i++) if (rd(list + 20 * i) == id && (rd(list + 20 * i + 16) & 1) != own) k++; g.pitches = ok(P) ? k : -1;
        const u32 e = rd(L + 5692); if (e != events) { if (e > events && e <= 100) { u32 w = rd(L + 3692 + 20 * (e - 1) + 16); if (!w && e > 1) w = rd(L + 3692 + 20 * (e - 2) + 16); if (w == 11 && now - g.hr_at > 2400) g.hr_at = now; if (s_log) fprintf(stderr, "[bc] event %u: %u at %u\n", e, w, now); } events = e; }
    } else g.pitches = -1;
    if (s_homer) { if (now - s_homer < 600) g.hr_at = now; s_homer = 0; }                                                                   // over the fence, not only when the play is over
    if (s_mph) { g.mph = (int)s_mph; g.mph_at = s_mph_at; }
    zone_look(c, g, G, n, now); swing_word(g, now);
    {   // the ball that was hit: how fast it left the bat (inches a second) and how far it goes. It is 1 while it flies; over the fence it ends among the seats: from there straight on to the ground
        const u32 ball = rd(rd(G + 1804) + 20); static bool flies = false, falls = false, down = false; static float mph = 0, feet = 0, px = 0, py = 0, pz = 0;
        if (ok(ball) && rd(ball + 836) == 1 && !rd(ball + 804)) {
            const float x = ee_rd<float>(ball + 80), y = ee_rd<float>(ball + 84), z = ee_rd<float>(ball + 88), v = ee_rd<float>(ball + 956) / 17.6f;
            if (!flies || v != mph) { flies = true; falls = down = false; mph = v; feet = 0; } else if (!down && (x != px || y != py || z != pz)) {
                const float dy = y - py, run = std::sqrt((x - px) * (x - px) + (z - pz) * (z - pz)); if (dy < 0) falls = true; if (falls && dy > 0) down = true;
                else { feet = std::sqrt(x * x + z * z) / 12; if (falls && y > 0) feet += std::min(80.f, y / -dy * run / 12); if (falls && y < 8) down = true; }
            }
            px = x; py = y; pz = z;
        } else flies = false;
        if (g.hr_at && now - g.hr_at < 600 && feet > 250 && feet < 600) { g.feet = (int)(feet + .5f); { extern int g_hr_feet; g_hr_feet = g.feet; } g.exit_mph = mph > 60 && mph < 125 ? mph : 0; } else if (g.hr_at == now) { g.feet = 0; g.exit_mph = 0; }
        static float told = 0; if (s_log && mph != told && down) { told = mph; fprintf(stderr, "[bc] hit: %.1f mph, %.0f degrees, %.0f ft\n", mph, ee_rd<float>(ball + 952) * 57.29578f, feet); }
    }
    // the men: only when something about them has changed
    const u32 order = rd(T + 112), at = rd(T + 124), p0 = ok(order) && at < 16 ? man_of(G, rb(order + at), half) : 0, p = man_ok(p0) ? p0 : 0, key = ok(p) ? p ^ at ^ (u32)g.inning << 8 : 0;
    static u32 seen = 0, runs = 0, thrower = 0, lists = 0, whose = 0; if (whose != match) { whose = match; seen = runs = thrower = lists = 0; } const u32 r = (u32)(g.team[0].runs + g.team[1].runs) << 8 | (u32)g.outs; u32 h = H ^ A; for (u32 t : {H, A}) for (int i = 0; i < 9; i++) h = h * 31 + rb(rd(t + 112) + i); h = h * 31 + (u32)g.inning * 2 + half;
    const bool b = P != thrower && ok(P), a = key != seen || r != runs || b, l = h != lists;
    if (man_ok(P) && (a || b || l)) {
        const EEContext saved = *c; c->r[29].UD[0] = c->r[29].UW[0] - 1024;
        if (a && ok(p)) { if (key != seen) { g.batter = BcMan(); g.batter.key = key; g.batter.at = now; g.pitch_at = 0; g.thrown_to.clear(); s_how_at[0] = 0; } batter(c, g.batter, p, T, P, (int)at); }
        if (b) { g.pitcher = BcMan(); g.pitcher.key = P; g.pitcher.at = now; pitcher(c, g, P); }
        if (l) { g.season = rd(G + 1728) != 0; g.league = false; lineup(c, g, G, A, 1); lineup(c, g, G, H, 0); season(c, g, A, 0); season(c, g, H, 1); }
        for (int t = 0; t < 2; t++) { const u32 X = t ? H : A; g.team[t].hits = sum(c, f_001af4d8, X, false); g.team[t].errors = sum(c, f_001aefc8, X, true); }
        std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f); c->hi = saved.hi; c->lo = saved.lo; c->fcc = saved.fcc; c->acc = saved.acc;
        if (key != seen && !ok(p)) g.batter = BcMan(); seen = key; runs = r; thrower = P; lists = h;
    }
    if (static u32 told = 0; (g.ahead.at || g.half_at) && told != (g.ahead.at ? g.ahead.at : g.half_at)) {                 // who comes up now, and what they have done today
        told = g.ahead.at ? g.ahead.at : g.half_at; const EEContext saved = *c; c->r[29].UD[0] = c->r[29].UW[0] - 1024; const int s = (g.ahead.at ? g.ahead.bot : g.half_bot) ? 0 : 1; const u32 U = s ? H : A, o = rd(U + 112), first = rd(U + 124);
        for (int i = 0; i < 3; i++) { g.next[i].clear(); const u32 p = ok(o) && first < 16 ? man_of(G, rb(o + (first + i) % 9), !s) : 0; if (!man_ok(p)) continue; BcMan m; batter(c, m, p, U, 0, 0); if (m.today.size() > 7) g.next[i] = m.today.substr(7); else if (!m.avg.empty()) g.next[i] = m.avg + " BA"; }
        std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f); c->hi = saved.hi; c->lo = saved.lo; c->fcc = saved.fcc; c->acc = saved.acc;
    }
    // the round of the postseason, as the card before the game has it: +20 how it is played (1 single, 2 double elimination, 3 best of three), +24 which one
    const u32 I = rd(S + 16), how = rd(I + 20), round = rd(I + 24); { extern int modiso_division(); static const int d = g_settings.mod_iso ? modiso_division() : 1; g.event = d == 3 ? "DIVISION III BASEBALL" : d == 2 ? "DIVISION II BASEBALL" : "COLLEGE BASEBALL"; } g.kind.clear(); g.plain = !(ok(I) && how >= 1 && how <= 3);
    if (const std::string& k = g.team[0].conf; !k.empty() && k == g.team[1].conf) { g.net = k == "SEC" ? 1 : k == "ACC" ? 2 : 0; if (g.plain) { g.event = k + " BASEBALL"; for (char& ch : g.event) if (ch >= 'a' && ch <= 'z') ch -= 32; } } else g.net = 0;
    if (ok(I) && how >= 1 && how <= 3) {
        if (round == 2) { const std::string t = wide(I + 48, 32); if (!t.empty()) g.event = t; } else if (round == 3) g.event = how == 3 ? "NCAA SUPER REGIONAL" : "NCAA REGIONAL"; else if (round == 5) g.event = "MEN'S COLLEGE WORLD SERIES";
        for (char& ch : g.event) if (ch >= 'a' && ch <= 'z') ch -= 32;
        g.kind = how == 1 ? "ELIMINATION GAME" : how == 2 ? "DOUBLE ELIMINATION" : "BEST OF 3";
    }
    if (g.kind.empty()) {                                                    // in a season: how the two stand, as on the broadcast ("UNC: 54-15  OSU: 50-16")
        std::string w[2]; for (int t = 0; t < 2; t++) for (const std::string& n : g.note[t]) if (n.compare(0, 7, "RECORD ") == 0) w[t] = g.team[t].abbr + ": " + n.substr(7);
        if (!w[0].empty() && !w[1].empty()) g.kind = w[0] + "  " + w[1];
    }
    if (now % 15 == 0 || g.feed.empty()) feeds(c, g);
    { static u32 have = 0; if (have != s_fields || (g.field[0].empty() && !s_field[0].empty())) { have = s_fields; for (int i = 0; i < 9; i++) g.field[i] = s_field[i]; } }
    g.up[0] = std::min<int>(rb(A + 124), 8); g.up[1] = std::min<int>(rb(H + 124), 8); g.due = g.up[half ? 1 : 0];
    if (static const char* test = getenv("MVP_BCTEST"); test) {              // a home run every so many ticks, to look at the pictures in the running game
        static u32 at = 0, by = 0; static int more[2] = {0, 0}; const u32 N = std::max(600, atoi(test)); if (now / N != by) { if (by) { at = now; more[g.bottom]++; } by = now / N; }
        BcGame t = g; for (int i = 0; i < 2; i++) t.team[i].runs += more[i]; if (at) { t.hr_at = at; t.exit_mph = 108.4f; t.feet = 428; } bc_publish(t); return;
    }
    bc_publish(g);
}
// every text the game sets passes here (hle_text_set): "81 MPH" is the speed of a pitch that has just been thrown (the wind is never that fast)
void bc_text(u32 str) {
    int v = 0, i = 0; for (u32 k; i < 4 && (k = ee_rd<u16>(str + 2 * i)) >= '0' && k <= '9'; i++) v = v * 10 + (int)k - '0';
    if (i < 2 || i > 3 || v < 40 || v > 119) return;
    for (int k = 0; k < 5; k++) if (ee_rd<u16>(str + 2 * (i + k)) != (u32)" MPH"[k]) return;
    s_mph = (u32)v; s_mph_at = ee_rd<u32>(0x858af4);
}

// The meter of the classic pitching stands around the pitcher's head on the screen, and the game only keeps it from going too low. Seen from behind the plate his head is so far up that it came to lie
// under the score bug: never higher than just below that now. page + at: the meters for the left and the right hand, in lines of 480
static void meter_down(EEContext* c, u32 page, u32 at) {
    if (!ok(page)) return; const EEContext saved = *c;
    for (u32 i = 0; i < 2; i++) {
        const u32 n = rd(page + at + 4 * i), v = rd(n + 64); if (!ok(n) || !ok(v)) continue; const int y = (s16)ee_rd<u16>(n + 40), top = 74;
        if (s_log) { static int was = -999; if (y != was) { was = y; fprintf(stderr, "[bc] meter %x at %d %d, %d x %d\n", n, (int)(s16)ee_rd<u16>(n + 38), y, (int)(s16)ee_rd<u16>(n + 42), (int)(s16)ee_rd<u16>(n + 44)); } }
        if (y >= top) continue; c->r[4].SD[0] = (s32)(n + (u32)(s32)(s16)ee_rd<u16>(v + 80)); c->r[5].SD[0] = top; LINK(31, 0x26e7f0); ee_call(c, rd(v + 84));
    }
    std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f); c->hi = saved.hi; c->lo = saved.lo; c->fcc = saved.fcc; c->acc = saved.acc;
}
void f_00237180_orig(EEContext* c); void f_002609c8_orig(EEContext* c);
void hle_meter_a(EEContext* c) { const u32 page = c->r[4].UW[0], on = c->r[6].UW[0]; f_00237180_orig(c); if (on) meter_down(c, page, 668); }
void hle_meter_b(EEContext* c) { const u32 page = c->r[4].UW[0], on = c->r[6].UW[0]; f_002609c8_orig(c); if (on) meter_down(c, page, 648); }
