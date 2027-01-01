// Achievements, all through RecompLauncher (Recomp Achievements, third_party/rl-achievements): started without it the library does nothing, and the game itself never shows anything of them.
// Once a tick the game's memory is read into a GeLook; game_events.cpp finds out what has happened. The names of the events are those in recomplauncher.json.
//   MVP_ACHLOG=file   every look that differs from the one before, one line each (runtime/tests/events_test.cpp plays such a file again)
//   MVP_ACHSIDE=0|1   tests: the home side or the visitors count as the player's, also when the computer plays both
//   RL_ACH_TEST=recomplauncher.json   the library's own test mode: every unlock is written to rl_achievements_test.log
#include "game_events.h"
#include "ee_ops.h"
#include "ee_runtime.h"
#include "installer.h"
#include "save_backup.h"
#include "settings.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include "rl_achievements.h"

static bool ok(u32 a) { return a >= 0x100000 && a < EE_RAM_SIZE && !(a & 3); }
static u32 rd(u32 a) { return ok(a) ? ee_rd<u32>(a) : 0; }
static u8 rb(u32 a) { return a >= 0x100000 && a < EE_RAM_SIZE ? ee_rd<u8>(a) : 0; }
static std::string wide(u32 a, int most) { std::string s; for (int i = 0; i < most && a >= 0x100000 && a < EE_RAM_SIZE - 128; i++) { const u32 c = ee_rd<u16>(a + 2 * i); if (!c) break; if (c > 31 && c < 128) s += (char)c; else if (c > 159 && c < 256) { s += (char)(0xc0 | c >> 6); s += (char)(0x80 | (c & 63)); } } return s; }
u32 g_on_base[3] = {}; int g_hr_feet = 0;                    // broadcast_ee.cpp: the men on first, second, third; how far the last home run went

static GameEvents s_ge; static GeLook s_now; static std::string s_name[2];
// ---------------------------------------------------------------- what is kept of dynasties: achievements.txt, beside the saves
static const char* const KEPT = "memcards/achievements.txt";
static void kept_load() {
    FILE* f = std::fopen(KEPT, "r"); if (!f) return; char l[200]; int a, b, w; unsigned d;
    while (std::fgets(l, sizeof l, f)) { if (std::sscanf(l, "game %d %d %u %d", &a, &b, &d, &w) == 4) s_ge.kept.games.push_back({a, b, d, w != 0}); else if (std::sscanf(l, "title %d %d", &a, &b) == 2) s_ge.kept.titles.push_back({a, b}); } std::fclose(f);
}
static void kept_save() {
    std::error_code ec; std::filesystem::create_directories("memcards", ec); const std::string part = std::string(KEPT) + ".part"; FILE* f = std::fopen(part.c_str(), "w"); if (!f) return; std::fputs("# Dynasty games you have played (school, year, day, won) and titles, for achievements like a win streak\n", f);
    for (auto& g : s_ge.kept.games) std::fprintf(f, "game %d %d %u %d\n", g.school, g.year, g.day, (int)g.won); for (auto& t : s_ge.kept.titles) std::fprintf(f, "title %d %d\n", t.school, t.year); std::fclose(f); std::filesystem::rename(part, KEPT, ec);
}

// ---------------------------------------------------------------- the game's memory
static void side(GeSide& s, u32 T) {
    s.runs = 0; for (int i = 0; i < 128; i++) { const int r = rb(T + 356 + i); s.runs += r; if (i < 20) s.line[i] = r; }
    auto table = [&](u32 at, u32& n) { n = ok(at) ? std::min<u32>(rd(at + 28), 40) : 0; const u32 p = n ? rd(at + 36) : 0; if (!ok(p)) n = 0; return p; };
    u32 nl, nr, ng, np, nf; const u32 L = table(rd(T + 3092), nl), R = table(rd(T + 3096), nr), run = table(T + 3052, ng), pit = table(T + 3004, np), fld = table(T + 3100, nf);
    s.man.assign(std::max(nl, nr), GeMan());
    for (u32 k = 0; k < 2; k++) for (u32 i = 0; i < (k ? nr : nl); i++) {
        const u32 q = (k ? R : L) + 12 * i, a = rd(q), b = rd(q + 4), d = rd(q + 8); GeMan& m = s.man[i]; const int hr = a & 127;
        m.hr += hr; m.rbi += a >> 7 & 255; m.b1 += a >> 15 & 255; m.b2 += a >> 23 & 255; m.b3 += b & 127; m.k += b >> 7 & 255; m.bb += b >> 15 & 255; m.hbp += d >> 7 & 127; m.pa += d >> 21; }
    for (u32 i = 0; i < ng && i < s.man.size(); i++) { const u32 w = rd(run + 4 * i); s.man[i].sb = w >> 8 & 255; s.man[i].runs = w >> 23 & 255; }
    s.pitchers = 0; for (u32 i = 0; i < np; i++) if (rd(pit + 12 * i) & 255 || rd(pit + 12 * i + 4)) s.pitchers++;
    s.errors = 0; for (u32 i = 0; i < nf; i++) s.errors += rd(fld + 4 * i) >> 11 & 63;
}
static int year_of(u32 day) { const int z = -8037 + (int)day + 719468, era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100); return yoe + era * 400 + (doy >= 306); }      // (as season_date in broadcast_ee.cpp)
// The games won against this school in the last days: what a best of three stands at
static int won_before(int me, int he, u32 today) {
    const u32 li = rd(0x19d864), SIZE = li >> 16 == 0x2409 && (li & 0xffff) >= 728 && (li & 0xffff) < 2048 ? li & 0xffff : 728, db = rd(0x857e70), D = ok(db) ? rd(db + 48) : 0, n = ok(D) ? rd(D + 4) : 0, base = ok(D) ? rd(D) : 0, S = rd(0x860e0c), X = rd(0x860f48), arr = ok(X) ? rd(X + 12) : 0;
    if (!ok(base) || n < 2 || n > 511 || !ok(S) || !ok(arr)) return 0; const bool wide16 = rd(0x28427c) >> 26 == 37; int won = 0; auto id = [&](u32 k) { return k && k < n ? (int)(rd(base + SIZE * k + 0xa4) >> 1 & 511) : -1; };
    for (u32 p = 1; p < 64; p++) {
        const u32 Q = rd(S + 12 + 4 * p); if (!ok(Q) || rd(Q) != S) continue; const u32 from = rd(Q + 16), m = rd(Q + 32), at = rd(Q + 36); if (from > 200000 || m > 20000 || !ok(at)) continue;
        for (u32 i = 0; i < m; i++) {
            const u32 g = at + 20 * i, w = rd(g), day = from + (w & 0x7ff); if ((w >> 20 & 15) != 3 || day >= today || day + 8 < today) continue;
            const u32 ia = wide16 ? ee_rd<u16>(g + 12) : rb(g + 12), ib = wide16 ? ee_rd<u16>(g + 4) : rb(g + 4); if (ia == 255 || ib == 255) continue; const int a = id(rd(arr + 4 * ia)), b = id(rd(arr + 4 * ib)), ra = rb(g + 13) & (wide16 ? 127 : 255), rh = rb(g + 5) & (wide16 ? 127 : 255);
            if ((a == me && b == he && ra > rh) || (b == me && a == he && rh > ra)) won++;
        }
    }
    return won;
}
extern bool g_on_field, g_mini_game;
static void read(GeLook& g) {
    static u32 match = 0, before = 0; const u32 G = rd(rd(0x8599a0) + 8), sit = rd(G + 1732), S = rd(sit + 20), R = rd(sit + 16), H = rd(S), A = rd(S + 4); g.now = rd(0x858af4);
    g.on = !g_mini_game && ok(G) && ok(sit) && ok(S) && ok(R) && ok(H) && ok(A); if (!g.on) { before = 0; return; }
    g.phase = g_on_field ? (int)rd(rd(G + 1380) + 20) : 1; if (g.phase <= 1) { g.on = false; before = 1; return; }
    if (before <= 1) { match++; g.match = match; const u32 mode = rd(R + 696); g.mode = mode == 9 || mode == 10 ? 1 : mode == 14 ? 2 : 0; g.innings = std::max(1, std::min(20, (int)rd(R + 32))); g.round = g.how = g.before = 0; g.day = 0; g.year = 0;
        if (const u32 I = rd(S + 16), how = rd(I + 20); ok(I) && how >= 1 && how <= 3) { g.how = (int)how; g.round = (int)rd(I + 24); } for (int t = 0; t < 2; t++) s_name[t] = wide((t ? A : H) + 4220, 24);
        if (const u32 C = rd(0x85861c), today = ok(C) ? rd(C + 220) : 0; g.mode == 1 && today >= 1000 && today < 200000) { g.day = today; g.year = year_of(today); } g_hr_feet = 0; before = (u32)g.phase; }
    g.inning = rb(S + 20) + 1; g.outs = std::min<int>(rb(S + 21), 3); g.bottom = rd(S + 28) ? 0 : 1; side(g.side[0], H); side(g.side[1], A);
    g.human = -1; for (int port = 0; port < 2 && g.human < 0; port++) for (int t = 0; t < 2; t++) for (int k = 0; k < 4; k++) if (rd(R + 128 + 16 * t + 4 * k) == (u32)port) g.human = t;
    static const char* const test = std::getenv("MVP_ACHSIDE"); if (test) g.human = std::atoi(test) & 1;
    if (g.human >= 0) { g.level = (int)rd(R + 20 + 4 * g.human); if (g.mode == 1) { g.school = (int)(rd((g.human ? A : H) + 0x158) >> 1 & 511); if (g.how == 3 && g.round == 5 && !g.before) g.before = won_before(g.school, (int)(rd((g.human ? H : A) + 0x158) >> 1 & 511), g.day); } }
    const u32 T = g.bottom ? H : A; g.up = 1 + (int)(rd(T + 124) & 15) + 16 * (g.bottom ? 1 : 0) + 32 * g.inning; g.feet = (float)g_hr_feet;
    { const u32 L = rd(rd(sit + 12) + 12); g.thrown = ok(L) && rd(L + 4) < 2000 ? (int)rd(L + 4) : 0; } g.third = -1; if (ok(g_on_base[2]) && rd(g_on_base[2] + 964) == G) g.third = rb(g_on_base[2] + 1516);
}

// ---------------------------------------------------------------- for tests: the looks as text
static void write(FILE* f, const GeLook& g) {
    std::fprintf(f, "L %d %u %u %d %d %d %u %d %d %d %d %d %d %d %d %d %.0f %d %d %d %d", (int)g.on, g.match, g.now, g.mode, g.school, g.year, g.day, g.inning, g.bottom, g.outs, g.phase, g.innings, g.human, g.level, g.thrown, g.up, g.feet, g.third, g.round, g.how, g.before);
    for (const GeSide& s : g.side) { std::fprintf(f, " | %d %d %d", s.runs, s.errors, s.pitchers); for (int i = 0; i < 12; i++) std::fprintf(f, " %d", s.line[i]); int n = 0; for (auto& m : s.man) n += m.pa || m.sb || m.runs || m.hits(); std::fprintf(f, " %d", n);
        for (size_t i = 0; i < s.man.size(); i++) { const GeMan& m = s.man[i]; if (m.pa || m.sb || m.runs || m.hits()) std::fprintf(f, " %d:%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d", (int)i, m.hr, m.rbi, m.b1, m.b2, m.b3, m.k, m.bb, m.hbp, m.pa, m.sb, m.runs); } }
    std::fputc('\n', f); std::fflush(f);
}
static std::string ordinal(int n) { const int t = n % 100; return std::to_string(n) + (t >= 11 && t <= 13 ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th"); }
static void presence(const GeLook& g) {
    std::string t; if (g_mini_game && g_on_field) t = "Practicing"; else if (!g.on) t = "In the Menus";
    else { t = std::string(g.mode == 1 ? "Dynasty: " : g.mode == 2 ? "Tournament: " : "") + s_name[1] + " at " + s_name[0] + ", " + (g.phase == 11 ? std::string("Final") : (g.bottom ? "Bottom " : "Top ") + ordinal(g.inning)) + ", " + std::to_string(g.side[1].runs) + "-" + std::to_string(g.side[0].runs); }
    rl_ach_presence(t.c_str());
}
// from bc_gather, on the game's own thread
void ach_look() {
    static bool begun = false; static FILE* log = nullptr; if (!begun) {
        begun = true; rl_ach_set_info("mvp27baseball-recomp", game_version()); rl_ach_init("", nullptr, nullptr); kept_load(); s_ge.keep = kept_save; s_ge.fire = [](const char* e) { rl_ach_event(e); rlog("ach", "%s", e); if (log) { std::fprintf(log, "E %s\n", e); std::fflush(log); } };
        if (const char* p = std::getenv("MVP_ACHLOG")) log = std::fopen(p, "w");
    }
    static u32 last = ~0u; const u32 now = rd(0x858af4); if (now == last) return; last = now; rl_ach_frame();
    read(s_now); if (log) { static GeLook was; GeLook a = s_now, b = was; a.now = b.now = 0; auto same = [](const GeLook& x, const GeLook& y) { bool r = x.on == y.on && x.match == y.match && x.inning == y.inning && x.bottom == y.bottom && x.outs == y.outs && x.phase == y.phase && x.human == y.human && x.thrown == y.thrown && x.up == y.up && x.third == y.third && x.feet == y.feet; for (int t = 0; t < 2 && r; t++) { const GeSide &p = x.side[t], &q = y.side[t]; r = p.runs == q.runs && p.errors == q.errors && p.pitchers == q.pitchers && p.man.size() == q.man.size(); for (size_t i = 0; r && i < p.man.size(); i++) r = !std::memcmp(&p.man[i], &q.man[i], sizeof(GeMan)); } return r; };
        if (!same(a, b)) { write(log, s_now); was = s_now; } }
    s_ge.look(s_now); static u32 told = 0; if (now - told > 120 || now < told) { told = now; presence(s_now); }
}
// iop_mc.cpp: a file of the memory card has been read and is closed again. The save itself (named like its folder), read for the most part: the achievements library wants to know that a save was loaded
static std::atomic<bool> s_loaded{false}; void ach_save_read(const std::string& file, long at) { std::error_code ec; const std::filesystem::path p(file); if (p.filename() == p.parent_path().filename() && at > 0 && (unsigned long long)at * 2 >= std::filesystem::file_size(p, ec) && !ec) s_loaded = true; }
void ach_menu() { if (s_loaded.exchange(false)) { rl_ach_save_loaded(); rlog("ach", "a save was loaded"); }
    { static bool once = false; if (!once) { once = true; backup_begin(); } backup_tick(); }
    static u64 n = 0; if (++n % 120 == 0 && !s_now.on) { rl_ach_frame(); presence(s_now); } else rl_ach_frame(); }      // every vsync; the menus have no ticks
