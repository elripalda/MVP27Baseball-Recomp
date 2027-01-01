// Thousands of turns at bat against the model of the zone hitting (runtime/src/pci_model.cpp), outside the game. What it needs from the game is how a ball flies: pci_flight.txt, written by the
// game itself (MVP_PCI_FLIGHT=1, see pci.cpp); without it a plain model of a baseball in air. The defense is a simple one: nine men with ordinary range.
//   g++ -std=c++20 -O2 -o /tmp/pci_test tools/pci_test.cpp runtime/src/pci_model.cpp && /tmp/pci_test [pci_flight.txt] [n=40000] [tune=pci_tuning.txt]
#include "../runtime/src/pci_model.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <vector>
#include <algorithm>
static std::mt19937 rng(7); static float luck(bool n) { static std::normal_distribution<float> N(0, 1); static std::uniform_real_distribution<float> U(0, 1); return n ? N(rng) : U(rng); }
struct Flight { float feet, hang, top, t60 = 9, t112 = 9, t148 = 9; };
static std::vector<std::vector<Flight>> tab; static float E0, E1, L0, L1;      // by exit speed (5 mph) and launch angle (5 degrees)
static Flight fly_plain(float mph, float la) {                         // drag and lift of a hit baseball
    float vx = mph * 1.4667f * std::cos(la * .0174533f), vy = mph * 1.4667f * std::sin(la * .0174533f), x = 0, y = 3, t = 0, top = 3; const float spin = la > 0 ? std::min(.20f, .06f + la * .005f) : 0;
    while (y > 0 && t < 9) { const float v = std::hypot(vx, vy), k = .0053f * v * .36f, l = .0053f * v * spin; vx += (-k * vx - l * vy) * .005f; vy += (-32.17f - k * vy + l * vx) * .005f; x += vx * .005f; y += vy * .005f; top = std::max(top, y); t += .005f; } return {x, t, top};
}
static Flight fly(float mph, float la) {
    if (tab.empty()) return fly_plain(mph, la); mph = pci_speed(mph, la); const float a = std::clamp((mph - E0) / 5, 0.f, (float)tab.size() - 1.001f), b = std::clamp((la - L0) / 5, 0.f, (float)tab[0].size() - 1.001f); const int i = (int)a, j = (int)b; const float u = a - i, v = b - j;
    auto m = [&](float Flight::*p) { return (tab[i][j].*p * (1 - u) + tab[i + 1][j].*p * u) * (1 - v) + (tab[i][j + 1].*p * (1 - u) + tab[i + 1][j + 1].*p * u) * v; }; return {m(&Flight::feet), m(&Flight::hang), m(&Flight::top), m(&Flight::t60), m(&Flight::t112), m(&Flight::t148)};
}
static float fence(float deg) { const float a = std::fabs(deg) / 45; return a < .55f ? 400 - 27 * a / .55f : 373 - 43 * (a - .55f) / .45f; }      // 330 down the lines, 373 in the gaps, 400 in the middle
enum { OUT, ONE, TWO, THREE, HOMER, FOULOUT };
static float D[9] = {1.55f, .53f, 1.81f, .93f, 1.46f, 1.48f, 1.13f, 1.01f, 2.02f};      // the defense: arm in the air, infielders' and outfielders' speed and reaction in the air, speed and reaction on the ground, a line drive's height, arm on the ground (fitted with fit=1)
static int field(float exit, float launch, float spray) {               // spray: + left side of the field for a man who bats right; the field is the same for both here
    const Flight f = fly(exit, launch); const float deg = spray; const bool fair = std::fabs(deg) <= 45; const float a = deg * .0174533f, x = f.feet * std::sin(a), y = f.feet * std::cos(a);
    if (fair && f.feet > fence(deg) && launch > 8) return HOMER;
    if (f.top > 7.5f || f.feet > 165) {                                  // in the air: who gets there. What a man covers: his arm, then his speed after the time he needs to see it and get going
        static const float M[7][4] = {{-36, 112, 19, .75f}, {-13, 150, 20, .75f}, {13, 150, 20, .75f}, {36, 112, 18, .75f}, {-26, 285, 25, 1.25f}, {0, 312, 26, 1.2f}, {26, 285, 25, 1.25f}};
        for (auto& m : M) { const bool of = &m - M >= 4; const float b = m[0] * .0174533f, d = std::hypot(x - m[1] * std::sin(b), y - m[1] * std::cos(b)), r = D[0] + m[2] * D[of ? 2 : 1] * std::max(0.f, f.hang - m[3] * D[of ? 4 : 3]); if (d <= r) return luck(false) < .97f ? (fair ? OUT : FOULOUT) : fair ? ONE : FOULOUT + 1; }
        for (int i = 0; i < 4; i++) { const float d = std::fabs(std::sin((deg - M[i][0]) * .0174533f)) * M[i][1], t = M[i][1] / std::max(60.f, exit * 1.4667f * .92f), h = 3 + std::tan(launch * .0174533f) * M[i][1] * .94f - 16.1f * t * t; if (fair && h < 9.5f * D[7] && h > 0 && d < 3.5f + 17 * std::max(0.f, t - .35f)) return OUT; }      // a line drive into an infielder's glove
        if (!fair) return FOULOUT + 1; if (f.feet < 200) return luck(false) < .05f ? TWO : ONE; const float side = std::fabs(deg); const bool gap = std::fabs(side - 13) < 7 || side > 35; if (f.feet > 290) return luck(false) < .08f ? THREE : luck(false) < .8f ? TWO : ONE; return luck(false) < (gap ? .45f : .10f) ? TWO : ONE;
    }
    if (!fair) return FOULOUT + 1;                                       // on the ground
    const float v = std::max(30.f, exit * 1.4667f * std::cos(launch * .0174533f) * (launch < 0 ? .60f + .26f * std::exp(launch / 16) : .86f)); static const float G[5][3] = {{-33, 116, 13.5f}, {-12, 148, 15}, {13, 146, 14.5f}, {33, 112, 13}, {0, 58, 5}};
    for (int i = 0; i < 5; i++) { const float t = !tab.empty() ? (i == 4 ? f.t60 : i == 0 || i == 3 ? f.t112 : f.t148) : G[i][1] / (v * .84f), d = std::fabs(std::sin((deg - G[i][0]) * .0174533f)) * G[i][1], r = D[8] + G[i][2] * D[5] * std::max(0.f, t - .35f * D[6]); if (d <= std::min(r, 44.f)) { const float slow = t > 2.4f ? .38f : t > 1.9f ? .16f : .04f; return luck(false) < slow ? ONE : OUT; } }
    return std::fabs(deg) > 38 && luck(false) < .5f ? TWO : ONE;
}
static float check(bool say, int balls = 6000) {                         // the defense on its own, against what is known of real batted balls (batting average on them, spread over the field as real ones are)
    static const float E[4] = {80, 90, 100, 105}, L[9] = {-20, -5, 5, 10, 15, 20, 25, 30, 40}; static const float R[4][9] = {{.08f, .14f, .30f, .52f, .70f, .62f, .17f, .05f, .02f}, {.13f, .23f, .42f, .62f, .68f, .45f, .12f, .05f, .02f}, {.20f, .33f, .55f, .74f, .74f, .67f, .48f, .40f, .18f}, {.24f, .40f, .60f, .77f, .78f, .76f, .73f, .80f, .45f}};
    if (say) { std::printf("the defense alone: batting average on balls hit this hard and high (real ones, roughly)\n          "); for (float l : L) std::printf("  %4.0f deg    ", l); std::printf("\n"); } double off = 0;
    for (int e = 0; e < 4; e++) { if (say) std::printf("%4.0f mph  ", E[e]); for (int l = 0; l < 9; l++) { int h = 0, n = 0; for (int i = 0; i < balls; i++) { const float sp = (L[l] < 10 ? 6 : L[l] < 25 ? 2 : -2) + 24 * luck(true); if (std::fabs(sp) > 45) continue; const int r = field(E[e] + 1.5f * luck(true), L[l] + 1.5f * luck(true), sp); n++; h += r != OUT; } const float v = h / (float)n; off += (v - R[e][l]) * (v - R[e][l]); if (say) std::printf(" .%03d (.%02d)   ", std::min(999, (int)(1000 * v)), (int)(100 * R[e][l] + .5f)); } if (say) std::printf("\n"); } off = std::sqrt(off / 36); if (say) std::printf("          off by .%03d (root of the mean square)\n", (int)(1000 * off)); return (float)off;
}
static void fit() { float best = 9; for (int i = 0; i < 700; i++) { float old[9]; std::copy(D, D + 9, old); const float step = i < 300 ? .16f : .06f; if (i) for (int k = 0; k < 9; k++) if (luck(false) < .4f) D[k] = std::clamp(D[k] * (1 + step * luck(true)), .15f, 9.f); rng.seed(11 + i); std::mt19937 keep = rng; rng.seed(5); const float o = check(false, 700); rng = keep; if (o < best) best = o; else std::copy(old, old + 9, D); } std::printf("fitted defense {"); for (float d : D) std::printf("%.2ff, ", d); std::printf("} off %.3f\n", best); }
struct Skill { const char* name; float aim_x, aim_y, time, bias, eye; };      // where his reticle ends up beside the ball (inches), how he times it (ms), how often he decides rightly
struct Sum { long inz_play = 0, inz = 0, inz_go = 0, out_go = 0, pa = 0, ab = 0, h = 0, d = 0, t = 0, hr = 0, k = 0, bb = 0, swings = 0, miss = 0, foul = 0, play = 0, pitches = 0, perfect = 0, squared = 0, ground = 0, line = 0, flyb = 0, pop = 0, hard = 0; double exit = 0, launch = 0; };
static Sum play(long n, const Skill& u, const PciMan& m, const PciArm& a, int diff, int plan) {
    Sum s; for (long i = 0; i < n; i++) {
        int b = 0, k = 0; s.pa++; for (;;) {
            s.pitches++; const bool brk = luck(false) < .42f; const float mph = brk ? 80 + 3 * luck(true) : 90 + 2.5f * luck(true); float x, y;      // a college pitcher: about 48 % of his pitches in the zone
            const float cx = (luck(false) < .5f ? -1 : 1) * 6.f; x = cx + 7.6f * luck(true); y = (brk ? -6.f : .5f) + 10.4f * luck(true); const bool in = std::fabs(x) < 9.6f && std::fabs(y) < 11.6f; const float off = std::max(std::fabs(x) / 9.6f, std::fabs(y) / 11.6f);
            float go = in ? .66f + .06f * k + .10f * (b == 3) : std::max(0.f, (.76f + .14f * k) * (1 - (off - 1) / 1.25f)) * (1.25f - u.eye); if (b == 3 && k < 2) go *= .55f; if (in) go = std::min(.96f, go + .10f * (u.eye - .5f)) * (k == 2 ? 1.18f : 1);
            s.inz += in; const bool goes = luck(false) < go; if (goes) (in ? s.inz_go : s.out_go)++;
            if (!goes) { if (in) { if (++k == 3) { s.k++; s.ab++; break; } } else if (++b == 4) { s.bb++; break; } continue; }
            const int type = plan == 1 && k == 2 ? PCI_CONTACT : plan == 2 && k < 2 ? PCI_POWER : PCI_NORMAL; const PciShape z = pci_shape(m, a, type, diff, k, false); const float far = std::max(0.f, off - .75f), hard = 1 + .5f * far + (brk ? .12f : 0);
            const float side = x / 9, ms = u.bias + (brk ? 5 : -2) + u.time * (1 + .15f * brk) * luck(true) ; float dx = u.aim_x * hard * luck(true), dy = u.aim_y * hard * luck(true); pci_help(diff, dx, dy); const PciOut o = pci_swing(z, m, type, k, dx, dy, side, ms, mph, luck); s.swings++;
            if (o.what == 0) { s.miss++; if (++k == 3) { s.k++; s.ab++; break; } continue; } if (o.perfect) s.perfect++;
            if (o.what == 1) { s.foul++; if (k < 2) k++; else if (o.foul == 4 && luck(false) < .35f) { s.k++; s.ab++; break; } continue; }
            const int r = field(o.exit, o.launch, o.spray); if (r > FOULOUT) { s.foul++; if (k < 2) k++; continue; } s.play++; s.inz_play += in; s.ab++; s.exit += o.exit; s.launch += o.launch; s.hard += o.exit >= 95; s.squared += o.q >= .86f;
            (o.launch < 10 ? s.ground : o.launch < 25 ? s.line : o.launch < 50 ? s.flyb : s.pop)++; if (r != OUT && r != FOULOUT) { s.h++; if (r == TWO) s.d++; if (r == THREE) s.t++; if (r == HOMER) s.hr++; } break;
        }
    } return s;
}
int main(int c, char** v) {
    long n = 40000; bool fitted = false, brief = false, levels = false; for (int i = 1; i < c; i++) { if (!std::strncmp(v[i], "n=", 2)) n = std::atol(v[i] + 2); else if (!std::strncmp(v[i], "tune=", 5)) std::printf("numbers from %s: %s\n", v[i] + 5, g_pci_tune.read(v[i] + 5) ? "read" : "NOT THERE"); else if (!std::strcmp(v[i], "fit=1")) fitted = true; else if (!std::strcmp(v[i], "brief=1")) brief = true; else if (!std::strcmp(v[i], "levels=1")) levels = brief = true; else if (!std::strncmp(v[i], "write=", 6)) g_pci_tune.write(v[i] + 6);
        else if (FILE* f = std::fopen(v[i], "r")) { int ne, nl; if (std::fscanf(f, "%d %f %d %f", &ne, &E0, &nl, &L0) == 4) { tab.assign(ne, std::vector<Flight>(nl)); for (auto& r : tab) for (auto& q : r) if (std::fscanf(f, "%f %f %f %f %f %f", &q.feet, &q.hang, &q.top, &q.t60, &q.t112, &q.t148) != 6) q = {}; std::printf("the game's own flight: %d speeds, %d angles\n", ne, nl); } std::fclose(f); } }
    { std::printf("flight, feet / seconds:"); for (float e : {70.f, 85.f, 95.f, 105.f}) for (float l : {5.f, 15.f, 28.f, 45.f}) { const Flight f = fly(e, l); std::printf("  %.0f@%.0f %.0f/%.1f", e, l, f.feet, f.hang); } std::printf("\n"); }
    if (tab.empty()) { static const float R[9] = {4, 1, 1, 1, 1, 1, 1, 1, 2.5f}; std::copy(R, R + 9, D); } if (fitted) fit(); if (!brief) check(true);
    static const Skill U[4] = {{"good player", 2.3f, 2.2f, 17, 0, .80f}, {"middling player", 3.4f, 3.1f, 26, 2, .62f}, {"poor player", 4.9f, 4.4f, 37, 5, .45f}, {"perfect robot", .3f, .3f, 4, 0, .95f}}; PciMan M[3]; const char* const MN[3] = {"good hitter", "average hitter", "weak hitter"}; M[0] = {.82f, .80f, .75f, .7f, .34f, .26f, .40f, false}; M[1] = {.5f, .45f, .5f, .5f, .29f, .25f, .46f, false}; M[2] = {.22f, .15f, .25f, .3f, .22f, .20f, .58f, false};
    auto line = [&](const char* a, const char* b, const Sum& s) { const double p = s.pa, h1 = s.h - s.d - s.t - s.hr; std::printf("%-16s %-15s AVG %.3f OBP %.3f SLG %.3f  K %4.1f%% BB %4.1f%% HR %4.1f%% | miss %4.1f%% foul %4.1f%% play %4.1f%% of swings | EV %.1f hard %4.1f%% LA %.0f  GB %.0f LD %.0f FB %.0f PU %.0f  BABIP %.3f  perfect %4.1f%% of swings, P/PA %.1f, zone %.0f%%, swings at %.0f%% in it, %.0f%% outside\n", a, b, s.h / (double)s.ab, (s.h + s.bb) / p, (h1 + 2 * s.d + 3 * s.t + 4 * s.hr) / s.ab, 100 * s.k / p, 100 * s.bb / p, 100 * s.hr / p, 100. * s.miss / s.swings, 100. * s.foul / s.swings, 100. * s.play / s.swings, s.exit / s.play, 100. * s.hard / s.play, s.launch / s.play, 100. * s.ground / s.play, 100. * s.line / s.play, 100. * s.flyb / s.play, 100. * s.pop / s.play, (s.h - s.hr) / (double)(s.ab - s.k - s.hr), 100. * s.perfect / s.swings, s.pitches / p, 100. * s.inz / s.pitches, 100. * s.inz_go / s.inz, 100. * s.out_go / (s.pitches - s.inz)); };
    if (levels) {                                                          // the four difficulties, for three players with an average hitter
        static const char* const DN[4] = {"Rookie", "Pro", "All-Star", "MVP"}; const PciArm a; std::printf("average hitter    level     | contact, of swings: all  foul  in play | AVG   K%%    BB%%   HR%%  | exit mph  95+   strikes swung at that are put in play\n");
        for (int d = 0; d < 4; d++) for (int u : {2, 1, 0}) { const Sum s = play(n, U[u], M[1], a, d, 0); std::printf("%-16s  %-9s |  %5.1f%%  %5.1f%%  %5.1f%% | %.3f %5.1f %5.1f %5.1f | %5.1f  %4.1f%%   %5.1f%%\n", U[u].name, DN[d], 100. * (s.swings - s.miss) / s.swings, 100. * s.foul / s.swings, 100. * s.play / s.swings, s.h / (double)s.ab, 100. * s.k / s.pa, 100. * s.bb / s.pa, 100. * s.hr / s.pa, s.exit / s.play, 100. * s.hard / s.play, 100. * s.inz_play / std::max(1L, s.inz_go)); } return 0;
    }
    const PciArm A; if (brief) { line(U[0].name, MN[1], play(n, U[0], M[1], A, 2, 0)); for (int i = 0; i < 3; i++) line(U[1].name, MN[i], play(n, U[1], M[i], A, 2, 0)); line(U[2].name, MN[1], play(n, U[2], M[1], A, 2, 0)); return 0; }
    for (const Skill& u : U) for (int i = 0; i < 3; i++) line(u.name, MN[i], play(n, u, M[i], A, 2, 0));
    std::printf("\nthe middling player with an average hitter:\n"); static const char* const D[4] = {"Rookie", "Pro", "All-Star", "MVP"}; for (int d = 0; d < 4; d++) line("", D[d], play(n, U[1], M[1], A, d, 0));
    line("contact at 0-2", "All-Star", play(n, U[1], M[1], A, 2, 1)); line("power until 2 K", "All-Star", play(n, U[1], M[1], A, 2, 2)); { PciArm x{.85f, .85f, 1, .7f}, y{.2f, .2f, .5f, .3f}; line("against an ace", "All-Star", play(n, U[1], M[1], x, 2, 0)); line("against a tired one", "All-Star", play(n, U[1], M[1], y, 2, 0)); }
    return 0;
}
