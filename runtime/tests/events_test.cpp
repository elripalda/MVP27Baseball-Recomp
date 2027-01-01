// Tests of the achievements' events (runtime/src/game_events.cpp) with made-up games, and with recorded ones (MVP_ACHLOG).
//   g++ -std=c++17 -Iruntime/src runtime/tests/events_test.cpp runtime/src/game_events.cpp -o /tmp/events_test && /tmp/events_test [recorded.txt]
#include "game_events.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <sstream>
#include <fstream>
#include <iostream>
#include <map>
#include <algorithm>

struct Game {                                                       // plays like the game does: phases, counts, a moment between a play and its numbers
    GameEvents ev; GeLook g; std::map<std::string, int> got; int up[2] = {0, 0};
    Game(int human, int innings = 9, int mode = 0) { ev.fire = [this](const char* e) { got[e]++; }; start(human, innings, mode); }
    void start(int human, int innings = 9, int mode = 0, int level = 1) { const uint32_t m = g.match + 1, t = g.now + 1000; const int sc = g.school, yr = g.year; const uint32_t d = g.day; g = GeLook(); g.on = false; g.now = t; ev.look(g); g.school = sc; g.year = yr; g.day = d; g.on = true; g.match = m; g.now = t; g.human = human; g.innings = innings; g.mode = mode; g.level = level; g.phase = 3;
        for (auto& s : g.side) { s.man.assign(25, GeMan()); s.pitchers = 1; } up[0] = up[1] = 0; who(); tick(5); }
    void tick(int n = 1) { while (n--) { g.now++; ev.look(g); } }
    int bat() const { return g.bottom ? 0 : 1; }
    void who() { g.up = 1 + up[bat()] + 16 * (g.bottom ? 1 : 0) + 32 * g.inning; }
    GeMan& man(int i = -1) { return g.side[bat()].man[i < 0 ? up[bat()] : i]; }
    void ready() { g.phase = 3; tick(3); g.phase = 4; tick(20); }
    void pitch() { ready(); g.phase = 5; g.thrown++; tick(30); }
    void score(int n) { g.side[bat()].runs += n; g.side[bat()].line[g.inning - 1] += n; }
    void done() { tick(4); up[bat()] = (up[bat()] + 1) % 9; if (g.outs >= 3) { sides(); return; } g.phase = 3; tick(40); who(); tick(60); }
    void sides() { g.phase = 9; tick(20); if (over()) return; g.phase = 10; tick(1); g.phase = 2; tick(20); if (g.bottom) { g.bottom = 0; g.inning++; } else g.bottom = 1; g.outs = 0; tick(2); who(); tick(100); g.phase = 3; tick(5); }
    bool stop = false; bool over() { const int h = g.side[0].runs, a = g.side[1].runs; if (g.inning >= g.innings && ((g.bottom && h != a) || (!g.bottom && h > a))) { finish(); return true; } return false; }
    void finish() { stop = true; g.phase = 11; tick(200); }      // (11: seen in complete games of the real program. 10 is only the end of a half)
    void out(int n = 1) { pitch(); g.phase = 6; tick(60); for (int i = 0; i < n; i++) { g.outs++; tick(25); } man().pa++; done(); }
    void strikeout(int pitches = 3) { for (int i = 1; i < pitches; i++) { pitch(); g.phase = 5; tick(10); } pitch(); g.outs++; tick(3); man().k++; man().pa++; done(); }
    void walk() { for (int i = 0; i < 4; i++) pitch(); man().bb++; man().pa++; done(); }
    void hit(int bases, int runs = 0, float feet = 0) { pitch(); g.phase = 6; tick(90); GeMan& m = man(); if (bases == 4) { m.hr++; m.runs++; g.feet = feet; } else (bases == 1 ? m.b1 : bases == 2 ? m.b2 : m.b3)++; m.rbi += runs; m.pa++; score(runs); tick(10);
        if (g.bottom && g.inning >= g.innings && g.side[0].runs > g.side[1].runs) { finish(); return; } done(); }
    void three() { const int i = g.inning, b = g.bottom; while (!stop && g.inning == i && g.bottom == b) out(); }
    void to(int inning, int bottom) { while (!stop && g.inning < 16 && (g.inning < inning || g.bottom != bottom)) three(); }
    void rest() { while (!stop && g.inning < 16) three(); if (!stop) { std::printf("(no end)\n"); finish(); } }
    int n(const char* e) { return got.count(e) ? got[e] : 0; }
};
static int bad = 0, tests = 0; static std::set<std::string> seen;
static void check(bool x, const char* what, Game& G) { tests++; for (auto& e : G.got) seen.insert(e.first); if (!x) { bad++; std::printf("WRONG: %s   (got:", what); for (auto& e : G.got) std::printf(" %s*%d", e.first.c_str(), e.second); std::printf(")\n"); } }
static void has(Game& G, const char* t, std::initializer_list<const char*> yes, std::initializer_list<const char*> no = {}) {
    for (const char* e : yes) check(G.n(e) > 0, (std::string(t) + ": " + e + " is missing").c_str(), G); for (const char* e : no) check(G.n(e) == 0, (std::string(t) + ": " + e + " must not come").c_str(), G); }

static bool replay(const char* path, std::map<std::string, int>& got, int human, bool show = true) {
    std::ifstream f(path); if (!f) return false; GameEvents ev; ev.fire = [&](const char* e) { got[e]++; if (show) std::printf("    %s\n", e); }; std::string l, part[2]; int looks = 0;
    while (std::getline(f, l)) { if (l[0] != 'L') continue;
        {   std::string head = l.substr(0, l.find(" |")), out = head; size_t at = head.size(); for (int t = 0; t < 2; t++) { const size_t e = l.find(" |", at + 2); std::string p = l.substr(at, e == std::string::npos ? e : e - at); if (p == " | =") p = part[t]; part[t] = p; out += p; at = e == std::string::npos ? l.size() : e; } l = out; }      // ("| =": this side stands as it did in the line before)
        std::replace(l.begin(), l.end(), '|', ' '); std::istringstream s(l.substr(1)); GeLook g; int on; s >> on >> g.match >> g.now >> g.mode >> g.school >> g.year >> g.day >> g.inning >> g.bottom >> g.outs >> g.phase >> g.innings >> g.human >> g.level >> g.thrown >> g.up >> g.feet >> g.third >> g.round >> g.how >> g.before; g.on = on; if (human >= 0) g.human = human;
        for (auto& d : g.side) { s >> d.runs >> d.errors >> d.pitchers; for (int i = 0; i < 12; i++) s >> d.line[i]; int n; s >> n; d.man.assign(25, GeMan()); while (n--) { std::string t; s >> t; int i; GeMan m; if (std::sscanf(t.c_str(), "%d:%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d", &i, &m.hr, &m.rbi, &m.b1, &m.b2, &m.b3, &m.k, &m.bb, &m.hbp, &m.pa, &m.sb, &m.runs) == 12 && i < 25) d.man[i] = m; } }
        static GeLook was; if (!looks) was = GeLook(); if (looks++ && was.on && g.now > was.now) for (uint32_t t = was.now + 1; t < g.now && t < was.now + 400; t++) { GeLook x = was; x.now = t; ev.look(x); } ev.look(g); was = g; }
    if (show) std::printf("%s: %d looks\n", path, looks); return true;
}

// Games of the real program, recorded with MVP_ACHLOG: next to this file in tests/games
static void recorded(const char* file, int human, std::initializer_list<const char*> yes, std::initializer_list<const char*> no) {
    std::string p = __FILE__; p = p.substr(0, p.find_last_of("/\\") + 1) + "games/" + file; Game G(human); G.got.clear(); check(replay(p.c_str(), G.got, human, false), (p + " can't be read").c_str(), G); has(G, file, yes, no);
}

int main(int argc, char** argv) {
    if (argc > 1) { std::map<std::string, int> got; for (int h = 0; h < 2; h++) { std::printf("the player on side %d:\n", h); replay(argv[1], got, h); } return 0; }
    { Game G(0); G.to(9, 1); G.hit(4, 1, 400); has(G, "a home run in the last of the ninth", {"first_game", "first_hit", "first_home_run", "first_win", "walk_off", "walk_off_homer"}, {"road_win", "extra_innings", "homer_450", "comeback_5", "grand_slam"}); }
    { Game G(0); G.to(9, 1); G.hit(1, 1); has(G, "a single ends it", {"walk_off", "first_win"}, {"walk_off_homer"}); }
    { Game G(0); G.three(); G.hit(4, 1); G.rest(); has(G, "ahead from the first inning on", {"first_win", "shutout", "no_hitter", "perfect_game", "complete_game"}, {"walk_off", "extra_innings"}); }
    { Game G(0); G.walk(); G.out(2); G.out(); G.hit(4, 1); G.rest(); has(G, "a walk, gone in a double play", {"no_hitter", "double_play", "shutout"}, {"perfect_game", "triple_play"}); }
    { Game G(0); G.g.side[0].errors = 1; G.three(); G.hit(4, 1); G.rest(); has(G, "an error", {"no_hitter"}, {"perfect_game"}); }
    { Game G(0); G.hit(1); G.three(); G.hit(4, 1); G.rest(); has(G, "a hit against", {"shutout", "complete_game"}, {"no_hitter", "perfect_game"}); }
    { Game G(0); G.hit(4, 1); G.three(); G.hit(4, 1); G.hit(4, 1); G.rest(); has(G, "two in a row", {"back_to_back", "first_win", "complete_game"}, {"shutout", "no_hitter"}); }
    { Game G(0); G.three(); G.hit(4, 1); G.out(); G.hit(4, 1); G.rest(); has(G, "an out between them", {}, {"back_to_back"}); }
    { Game G(0); G.three(); G.out(); G.out(); G.hit(4, 1); G.out(); G.three(); G.hit(4, 1); G.rest(); has(G, "the next one an inning later", {}, {"back_to_back"}); }
    { Game G(0); G.three(); G.hit(4, 1); G.g.side[0].pitchers = 2; G.rest(); has(G, "two pitchers", {"shutout", "no_hitter"}, {"complete_game"}); }
    { Game G(0, 7); G.three(); G.hit(4, 1); G.rest(); has(G, "seven innings", {"first_win"}, {"complete_game", "shutout", "no_hitter", "perfect_game", "extra_innings"}); }
    { Game G(1); G.hit(4, 1, 452); G.rest(); has(G, "on the road", {"road_win", "homer_450", "shutout", "perfect_game"}, {"walk_off"}); }
    { Game G(1); G.hit(4, 1, 449); G.rest(); has(G, "449 feet", {}, {"homer_450"}); }
    { Game G(1); G.walk(); G.walk(); G.walk(); G.hit(4, 4, 380); G.rest(); has(G, "slam", {"grand_slam"}); }
    { Game G(1); G.walk(); G.walk(); G.hit(4, 3, 380); G.rest(); has(G, "three runs", {}, {"grand_slam"}); }
    { Game G(1); for (int i = 0; i < 9; i++) G.walk(); has(G, "nine up", {"bat_around"}, {"runs_10"}); G.score(9); G.hit(1, 1); G.tick(3); has(G, "ten runs", {"runs_10"}); G.rest(); }
    { Game G(1); for (int i = 0; i < 8; i++) G.walk(); G.g.outs = 2; G.out(); G.rest(); check(G.n("bat_around") == 1, "the ninth makes the last out", G); }
    { Game G(1); G.hit(4, 1); while (G.up[1] != 0 || G.g.bottom) { if (G.g.bottom) G.three(); else G.out(); } G.hit(4, 1); for (int k = 0; k < 40 && !(G.up[1] == 0 && !G.g.bottom); k++) { if (G.g.bottom) G.three(); else G.out(); } G.hit(4, 1); G.rest(); has(G, "three by one man", {"three_homers"}, {"cycle", "five_hits"}); }
    { Game G(1); int b[4] = {1, 2, 3, 4}; for (int i = 0; i < 4; i++) { while (G.up[1] != 0 || G.g.bottom) { if (G.g.bottom) G.three(); else G.out(); } G.hit(b[i], b[i] == 4); } has(G, "one of each", {"cycle"}, {"five_hits"}); G.rest(); }
    { Game G(1); for (int i = 0; i < 5; i++) { while (G.up[1] != 0 || G.g.bottom) { if (G.g.bottom) G.three(); else G.walk(), G.walk(), G.walk(), G.walk(), G.walk(), G.walk(), G.walk(), G.walk(); } G.hit(1); } has(G, "five hits", {"five_hits"}, {"cycle"}); }
    { Game G(0); G.strikeout(3); G.strikeout(3); G.strikeout(3); has(G, "nine pitches", {"first_strikeout", "strike_out_side", "immaculate_inning"}); G.rest(); }
    { Game G(0); G.strikeout(3); G.strikeout(4); G.strikeout(3); has(G, "ten pitches", {"strike_out_side"}, {"immaculate_inning"}); }
    { Game G(0); G.strikeout(3); G.strikeout(3); G.walk(); G.strikeout(3); has(G, "a walk between", {"strike_out_side"}, {"immaculate_inning"}); }
    { Game G(1); G.strikeout(3); G.strikeout(3); G.strikeout(3); has(G, "his own men strike out", {}, {"first_strikeout", "strike_out_side", "immaculate_inning"}); }
    { Game G(0); for (int i = 0; i < 7 && !G.stop; i++) { while (!G.stop && !G.g.bottom) G.strikeout(4); if (i == 3) has(G, "twelve", {"strikeouts_10"}, {"strikeouts_20"}); if (!G.stop) G.three(); } has(G, "twenty-one", {"strikeouts_20"}); }
    { Game G(0); G.walk(); G.out(2); has(G, "turn two", {"double_play"}, {"triple_play"}); }
    { Game G(0); G.walk(); G.walk(); G.out(3); has(G, "three at once", {"triple_play"}); }
    { Game G(1); G.walk(); G.out(2); has(G, "the other side turns two", {}, {"double_play"}); }
    { Game G(0); G.out(); G.pitch(); G.ready(); G.g.outs++; G.tick(5); G.ready(); G.out(); has(G, "a pick-off is not a double play", {}, {"double_play", "triple_play"}); }
    { Game G(1); G.walk(); G.pitch(); G.g.side[1].man[0].sb++; G.tick(20); G.out(); has(G, "second base", {"stolen_base"}, {"steal_home"}); }
    { Game G(0); G.walk(); G.pitch(); G.g.side[1].man[0].sb++; G.tick(20); G.out(); has(G, "the others steal", {}, {"stolen_base"}); }
    { Game G(1); G.hit(3); G.g.third = 0; G.ready(); G.pitch(); G.g.side[1].man[0].sb++; G.tick(4); G.g.side[1].man[0].runs++; G.score(1); G.g.third = -1; G.tick(20); G.out(); has(G, "home", {"stolen_base", "steal_home"}); }
    { Game G(1); G.hit(2); G.g.third = -1; G.ready(); G.pitch(); G.g.side[1].man[0].sb++; G.tick(4); G.g.third = 0; G.ready(); G.pitch(); G.g.side[1].man[0].runs++; G.score(1); G.g.third = -1; G.tick(20); G.out(); has(G, "third, then a wild pitch", {"stolen_base"}, {"steal_home"}); }
    { Game G(0); for (int i = 0; i < 5; i++) G.hit(4, 1); G.three(); for (int i = 0; i < 6; i++) G.hit(4, 1); G.rest(); has(G, "five behind", {"comeback_5", "first_win", "back_to_back"}); }
    { Game G(0); for (int i = 0; i < 4; i++) G.hit(4, 1); G.three(); for (int i = 0; i < 6; i++) G.hit(4, 1); G.rest(); has(G, "four behind", {"first_win"}, {"comeback_5"}); }
    { Game G(1); G.to(10, 0); G.hit(4, 1); G.rest(); has(G, "the tenth", {"extra_innings", "road_win"}); }
    { Game G(1, 3); G.to(4, 0); G.hit(4, 1); G.rest(); has(G, "the fourth of a game of three", {"extra_innings"}); }
    { Game G(0); G.start(0, 9, 0, 2); G.three(); G.hit(4, 1); G.rest(); has(G, "the hardest", {"hardest_win"}); }
    { Game G(-1); G.hit(4, 1, 470); G.strikeout(); G.rest(); check(G.got.empty(), "the computer against itself", G); }
    { Game G(0); G.three(); G.hit(4, 1); G.g.human = -1; G.three(); G.g.human = 0; G.rest(); has(G, "handed to the computer for an inning", {"first_home_run"}, {"first_win", "first_game", "no_hitter"}); }
    { Game G(0); G.three(); G.g.side[0].man[0].hr++; G.g.side[0].man[0].pa += 3; G.g.side[1].man[0].pa += 9; G.score(3); G.g.inning = 5; G.g.bottom = 0; G.tick(50); G.rest(); has(G, "innings that were simulated", {}, {"first_win", "first_game", "no_hitter"}); }
    { Game G(0); G.three(); G.hit(4, 1); G.g.on = false; G.tick(5); has(G, "left before the end", {}, {"first_game", "first_win"}); }
    { Game G(0, 9, 1); G.g.school = 7; G.g.year = 2027; G.g.day = 100; int keep = 0; G.ev.keep = [&] { keep++; };
      auto win = [&](bool w, uint32_t day) { G.g.day = day; G.start(0, 9, 1); G.stop = false; if (w) { G.three(); G.hit(4, 1); } else G.hit(4, 1); G.rest(); };
      G.stop = false; for (int i = 0; i < 4; i++) win(true, 101 + i); has(G, "four in a row", {}, {"win_streak_5"}); win(true, 110); has(G, "five", {"win_streak_5"}, {"win_streak_10"}); G.got.clear(); win(false, 111); win(true, 112); has(G, "lost one", {}, {"win_streak_5"});
      win(true, 111); has(G, "the lost one again from an older save", {"win_streak_5"}); for (int i = 0; i < 4; i++) win(true, 120 + i); has(G, "ten", {"win_streak_10"}); check(keep > 10, "kept", G); check(G.ev.kept.games.size() == 10, "ten games are kept", G); }
    { Game G(0, 9, 1); auto final = [&](int year, int before, int how, int round) { G.g.school = 7; G.g.year = year; G.g.day = year * 365; G.start(0, 9, 1); G.g.round = round; G.g.how = how; G.g.before = before; G.stop = false; G.three(); G.hit(4, 1); G.rest(); };
      final(2027, 0, 2, 5); has(G, "Omaha", {"make_omaha"}, {"national_champions"}); G.got.clear(); final(2027, 0, 3, 5); has(G, "the first game of the final", {}, {"national_champions"}); final(2027, 1, 3, 5); has(G, "the second", {"national_champions"}, {"back_to_back_titles"}); G.got.clear(); final(2027, 1, 3, 3); has(G, "a super regional", {}, {"national_champions", "make_omaha"});
      final(2029, 1, 3, 5); has(G, "two years later", {"national_champions"}, {"back_to_back_titles"}); final(2030, 1, 3, 5); has(G, "and again", {"back_to_back_titles"}); }
    { Game G(0, 9, 2); G.g.round = 5; G.g.how = 3; G.g.before = 1; G.tick(5); G.three(); G.hit(4, 1); G.rest(); has(G, "a tournament is no dynasty", {"first_win"}, {"make_omaha", "national_champions", "win_streak_5"}); }
    // the computer against itself, 9 innings, the home side wins 9 to 0 with one pitcher and six hits against him: once with the home side as the player, once with the visitors
    recorded("whole_game.txt", 0, {"first_game", "first_win", "shutout", "complete_game", "first_hit", "first_home_run", "grand_slam", "bat_around", "double_play", "first_strikeout"}, {"road_win", "no_hitter", "perfect_game", "walk_off", "extra_innings", "comeback_5", "hardest_win", "back_to_back", "win_streak_5"});
    recorded("whole_game.txt", 1, {"first_game", "first_hit", "first_strikeout"}, {"first_win", "road_win", "shutout", "complete_game", "first_home_run", "grand_slam"});
    recorded("simulated_game.txt", 0, {}, {"first_game", "first_win", "shutout", "no_hitter", "complete_game"}); recorded("simulated_game.txt", 1, {}, {"first_game", "first_win", "shutout", "no_hitter", "complete_game"});      // jumps from the second inning to the end
    std::printf("%d checks, %d wrong; %zu different events seen:", tests, bad, seen.size()); for (auto& e : seen) std::printf(" %s", e.c_str()); std::printf("\n"); return bad != 0;
}
