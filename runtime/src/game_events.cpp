// See game_events.h
#include "game_events.h"
#include <algorithm>

GeMan GeSide::sum() const { GeMan s; for (const GeMan& m : man) { s.hr += m.hr; s.rbi += m.rbi; s.b1 += m.b1; s.b2 += m.b2; s.b3 += m.b3; s.k += m.k; s.bb += m.bb; s.hbp += m.hbp; s.pa += m.pa; s.sb += m.sb; s.runs += m.runs; } return s; }
static int half_of(const GeLook& g) { return (g.inning - 1) * 2 + (g.bottom ? 1 : 0); }
static int outs_of(const GeLook& g) { return half_of(g) * 3 + std::min(g.outs, 3); }              // counted through, so that the third one is still there when the sides have changed
static int batting(const GeLook& g) { return g.bottom ? 0 : 1; }

void GameEvents::begin(const GeLook& g) {
    match = g.match; mine = g.human; over = omaha = false; whole = g.inning == 1 && !g.bottom && g.outs == 0 && g.side[0].sum().pa + g.side[1].sum().pa == 0;
    half = half_of(g); half_k = half_pa = last_hr = deficit = 0; half_from = g.thrown; base_outs = outs_of(g); pas = g.side[0].sum().pa + g.side[1].sum().pa; last_pa_hr = false; third = -1; set = GeSide(); pa = Pa(); open(g);
}
void GameEvents::open(const GeLook& g) { pa.open = true; pa.up = g.up; pa.bat = batting(g); pa.inning = g.inning; pa.side[0] = g.side[0]; pa.side[1] = g.side[1]; pa.ends = 0; }

// A time at bat is over: what has come out of it
void GameEvents::finish(const GeLook& g) {
    if (!pa.open) return; pa.open = false; const int s = pa.bat; const GeMan a = pa.side[s].sum(), b = g.side[s].sum(); const int more = b.pa - a.pa; if (more <= 0) return;      // (he was called back for a pinch hitter, or a runner made the last out)
    const int all = g.side[0].sum().pa + g.side[1].sum().pa; if (more > 1 || all - pas > 1) whole = false; pas = all; half_pa += more;       // several at once: that was simulated
    if (more > 1 || g.human < 0) { last_hr = 0; last_pa_hr = false; if (g.human != mine) whole = false; return; }
    if (g.human != mine) whole = false;
    const int hr = b.hr - a.hr; last_pa_hr = hr > 0;
    if (s == g.human) {
        if (b.hits() > a.hits()) say("first_hit");
        if (hr > 0) { say("first_home_run"); if (last_hr) say("back_to_back"); if (g.feet >= 449.5f && g.feet < 700) say("homer_450"); }
        for (size_t i = 0; i < g.side[s].man.size(); i++) {
            const GeMan& m = g.side[s].man[i]; const GeMan o = i < pa.side[s].man.size() ? pa.side[s].man[i] : GeMan(); if (m.hits() <= o.hits()) continue;
            if (m.hr > o.hr && m.rbi - o.rbi >= 4) say("grand_slam"); if (m.hr >= 3 && m.hr > o.hr) say("three_homers"); if (m.hits() >= 5) say("five_hits"); if (m.b1 && m.b2 && m.b3 && m.hr) say("cycle");
        }
        if (half_pa == 9) say("bat_around"); last_hr = hr > 0;
    } else {
        last_hr = 0; if (b.k > a.k) { half_k++; say("first_strikeout"); if (half_k == 3) say("strike_out_side"); if (b.k >= 10) say("strikeouts_10"); if (b.k >= 20) say("strikeouts_20"); }
    }
}
// Three are out, the sides change
void GameEvents::half_over(const GeLook& g) {
    const int s = half & 1 ? 0 : 1;                                   // who has batted
    if (g.human >= 0 && s != g.human && half_k == 3 && half_pa == 3 && g.thrown - half_from == 9) say("immaculate_inning");
    half_k = half_pa = last_hr = 0;
}
void GameEvents::end(const GeLook& g) {
    if (g.human < 0 || g.human != mine || !whole) return;
    const GeSide &me = g.side[mine], &he = g.side[1 - mine]; const bool won = me.runs > he.runs; say("first_game");
    const GeMan h = he.sum(); const int outs = mine == 0 ? std::min(g.inning, 99) * 3 : (g.bottom ? (g.inning - 1) * 3 + std::min(g.outs, 3) : (g.inning - 1) * 3);          // how many the player's side has made
    const bool full = g.innings >= 9;
    if (full && me.pitchers == 1 && outs >= 24) say("complete_game");
    if (won && full && outs >= 27) { if (!he.runs) say("shutout"); if (!h.hits()) { say("no_hitter"); if (!he.runs && !h.bb && !h.hbp && !me.errors && h.pa == outs) say("perfect_game"); } }
    if (won) {
        say("first_win"); if (mine == 1) say("road_win"); if (deficit >= 5) say("comeback_5"); if (g.inning > g.innings) say("extra_innings"); if (g.level >= 2) say("hardest_win");
        if (mine == 0 && g.bottom && g.inning >= g.innings && pa.side[0].runs <= pa.side[1].runs) { say("walk_off"); if (last_pa_hr) say("walk_off_homer"); }
    }
    if (g.mode != 1) return;
    // a dynasty: only the games that were played count. The same day again (an older save was loaded) takes the place of what came of it before
    auto& G = kept.games; G.erase(std::remove_if(G.begin(), G.end(), [&](const GeKept::Game& x) { return x.school == g.school && (x.day >= g.day); }), G.end()); G.push_back({g.school, g.year, g.day, won}); if (G.size() > 400) G.erase(G.begin(), G.begin() + 100);
    int row = 0; for (size_t i = G.size(); i-- > 0;) { if (G[i].school != g.school) continue; if (!G[i].won) break; row++; } if (row >= 5) say("win_streak_5"); if (row >= 10) say("win_streak_10");
    if (won && g.round == 5 && g.how == 3 && g.before >= 1) {        // the final is a best of three
        say("national_champions"); auto& T = kept.titles; T.erase(std::remove_if(T.begin(), T.end(), [&](const GeKept::Title& t) { return t.school == g.school && t.year >= g.year; }), T.end()); T.push_back({g.school, g.year});
        for (const auto& t : T) if (t.school == g.school && t.year == g.year - 1) { say("back_to_back_titles"); break; }
    }
    if (keep) keep();
}

void GameEvents::look(const GeLook& g) {
    if (!g.on) { any = false; match = 0; return; }
    if (!any || g.match != match) { any = true; begin(g); was = g; return; }
    if (over) return;
    if (g.mode == 1 && g.round == 5 && g.human >= 0 && g.phase >= 3 && !omaha) { omaha = true; say("make_omaha"); }
    const bool sides = half_of(g) != half;
    // he is done, or the sides have changed: his numbers may still be a moment on their way, so it is looked at a little later (or at once if the next one is done already)
    if (pa.open && !pa.ends && (g.up != pa.up || sides || g.phase == 11)) pa.ends = std::max<uint32_t>(1, was.now);
    if (pa.open && pa.ends && (g.now - pa.ends > 30 || g.now < pa.ends || g.phase == 11)) { finish(g); if (g.phase != 11 && !sides) open(g); }
    if (g.human >= 0) {
        const int f = 1 - batting(was), made = outs_of(g) - base_outs;   // outs of one play, for the side that was in the field
        if (f == g.human && outs_of(g) > outs_of(was)) { if (made == 2) say("double_play"); else if (made == 3) say("triple_play"); }
        const GeMan a = was.side[g.human].sum(), b = g.side[g.human].sum(); if (b.sb > a.sb && b.pa - a.pa <= 1) { say("stolen_base"); }
        // home: who was on third before the pitch has one more stolen base and one more run, and nobody has hit the ball
        if (g.human == pa.bat && third >= 0 && third < (int)g.side[g.human].man.size() && third < (int)set.man.size()) { const GeMan &m = g.side[g.human].man[third], &o = set.man[third], t = set.sum(); if (m.sb > o.sb && m.runs > o.runs && b.hits() == t.hits() && b.bb == t.bb) { say("steal_home"); third = -1; } }
        if (g.side[g.human].runs > was.side[g.human].runs && g.inning <= 20 && g.side[g.human].line[g.inning - 1] >= 10) say("runs_10");
        deficit = std::max(deficit, g.side[1 - g.human].runs - g.side[g.human].runs);
    }
    if (g.phase == 3 || g.phase == 4) { base_outs = outs_of(g); third = g.third; if (g.human >= 0) set = g.side[g.human]; }
    if (sides) { if (half_of(g) != half + 1) whole = false; /* (innings were passed over) */ if (pa.open) finish(g); half_over(was.thrown > g.thrown ? was : g); half = half_of(g); half_from = g.thrown; open(g); base_outs = outs_of(g); }
    if (g.phase == 11 && !over) { over = true; if (pa.open) finish(g); end(g); }
    was = g;
}
