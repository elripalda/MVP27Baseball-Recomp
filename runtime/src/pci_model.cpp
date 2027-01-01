#include "pci_model.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
PciTune g_pci_tune;
#define N(name, value, text) {#name, &PciTune::name, text},
static const struct { const char* name; float PciTune::*at; const char* text; } kNumbers[] = {PCI_NUMBERS(N)};
#undef N
bool PciTune::read(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "r"); if (!f) return false; *this = PciTune(); char l[400], n[64]; float v;
    while (std::fgets(l, sizeof l, f)) if (l[0] != '#' && std::sscanf(l, "%63s %f", n, &v) == 2 && std::isfinite(v)) for (const auto& k : kNumbers) if (!std::strcmp(k.name, n)) this->*k.at = v;
    std::fclose(f); return true;
}
bool PciTune::write(const std::string& path) const {
    FILE* f = std::fopen(path.c_str(), "w"); if (!f) return false; std::fprintf(f, "# Zone hitting (Beta): the numbers behind it, as they are built in. To change one, take the # in front of it away, write another number and save: it counts from the next pitch on.\n");
    for (const auto& k : kNumbers) std::fprintf(f, "#%-15s %-7g # %s\n", k.name, this->*k.at, k.text); std::fclose(f); return true;
}
static float clamp(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static float soft(float a, float b, float v) { const float t = clamp((v - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }
static float curve(const float (*p)[2], int n, float x) {             // through these points without a corner (monotone cubic)
    if (x <= p[0][0]) return p[0][1]; if (x >= p[n - 1][0]) return p[n - 1][1]; int i = 0; while (x > p[i + 1][0]) i++;
    auto slope = [&](int k) { return (p[k + 1][1] - p[k][1]) / (p[k + 1][0] - p[k][0]); }; auto at = [&](int k) { if (k == 0 || k == n - 1) return 0.f; const float a = slope(k - 1), b = slope(k); return a * b <= 0 ? 0.f : 2 * a * b / (a + b); };
    const float h = p[i + 1][0] - p[i][0], t = (x - p[i][0]) / h, t2 = t * t, t3 = t2 * t; return (2 * t3 - 3 * t2 + 1) * p[i][1] + (t3 - 2 * t2 + t) * h * at(i) + (-2 * t3 + 3 * t2) * p[i + 1][1] + (t3 - t2) * h * at(i + 1);
}
float pci_speed(float exit, float launch) { static const float k[9][2] = {{18, 1}, {25, .965f}, {30, .932f}, {35, .90f}, {40, .86f}, {50, .80f}, {60, .77f}, {75, .755f}, {90, .75f}}; return exit * curve(k, 9, launch); }
float pci_ideal(float side) { return -g_pci_tune.t_side * clamp(side, -1.4f, 1.4f); }
PciShape pci_shape(const PciMan& m, const PciArm& a, int type, int difficulty, int strikes, bool scoring) {
    const PciTune& T = g_pci_tune; PciShape s; const int d = clamp((float)difficulty, 0, 3); const float ds[4] = {T.diff_size0, T.diff_size1, T.diff_size2, T.diff_size3}, dt[4] = {T.diff_time0, T.diff_time1, T.diff_time2, T.diff_time3}, mf[4] = {T.miss_from0, T.miss_from1, T.miss_from2, T.miss_from3}, mt[4] = {T.miss_to0, T.miss_to1, T.miss_to2, T.miss_to3}; s.miss_from = mf[d]; s.miss_to = mt[d];
    const float tired = .35f * (1 - clamp(a.energy, 0, 1)), clutch = scoring ? T.clutch_size * (m.clutch - a.clutch) * 2 : 0;      // a tired pitcher loses a third of what he has
    const float con = 1 + T.contact_size * 2 * (m.contact - a.hits * (1 - tired)) + clutch, vis = 1 + T.vision_size * 2 * (m.vision - a.strikeouts * (1 - tired)) + clutch;
    float in = clamp(con, T.size_min, T.size_max) * ds[d], out = clamp(vis, T.size_min, T.size_max) * ds[d];
    if (type == PCI_CONTACT) in *= T.con_inner, out *= T.con_outer; else if (type == PCI_POWER) in *= T.pow_inner, out *= T.pow_outer; if (strikes >= 2) out *= T.two_outer;
    out = std::max(out, in * .8f); s.in_x = T.in_x * in; s.in_y = T.in_y * in; s.out_x = T.out_x * out; s.out_y = T.out_y * out; s.time = std::min(1.54f, dt[d] * (type == PCI_CONTACT ? T.con_time : type == PCI_POWER ? T.pow_time : 1));      // (wider the game cannot bring bat and ball together any more)
    // the three sweet spots: which of them is his
    const float all = std::max(.01f, m.fly + m.line + m.ground); float w[3] = {m.fly / all / .29f * (.72f + .56f * m.power), m.line / all / .25f * (.72f + .56f * m.contact), m.ground / all / .46f * (1.28f - .56f * m.power)}; const float most = std::max(w[0], std::max(w[1], w[2]));
    const float near = std::sqrt(in); s.up = s.down = T.sweet_gap * near; for (int i = 0; i < 3; i++) { s.show[i] = clamp(w[i] / most, .35f, 1); const float k = near * (.82f + .30f * s.show[i]); s.sx[i] = T.sweet_x * k; s.sy[i] = T.sweet_y * k; }
    return s;
}
void pci_help(int difficulty, float& dx, float& dy) {
    const PciTune& T = g_pci_tune; const int d = clamp((float)difficulty, 0, 3); const float k[4] = {T.help0, T.help1, T.help2, T.help3}, full[4] = {T.help_full0, T.help_full1, T.help_full2, T.help_full3}, end[4] = {T.help_end0, T.help_end1, T.help_end2, T.help_end3};
    const float r = std::hypot(dx, dy); if (k[d] <= 0 || r <= T.help_free) return; const float z = 1 - k[d] * (1 - soft(full[d], std::max(full[d] + .5f, end[d]), r)) * (1 - T.help_free / r); dx *= z; dy *= z;
}
PciOut pci_swing(const PciShape& s, const PciMan& m, int type, int strikes, float dx, float dy, float side, float ms, float mph, float (*luck)(bool)) {
    const PciTune& T = g_pci_tune; PciOut o; const float t = std::fabs(ms) / s.time, sg = ms < 0 ? -1.f : 1.f; o.dist = std::sqrt(dx * dx + dy * dy);
    const float qt_[7][2] = {{0, 1}, {T.t_perfect, .97f}, {T.t_good, .86f}, {T.t_slight, .66f}, {T.t_bad, .36f}, {T.t_very, .10f}, {T.t_very * 1.2f, 0}}; o.qt = curve(qt_, 7, t);
    o.grade = t <= T.t_perfect ? 0 : (int)sg * (t <= T.t_good ? 1 : t <= T.t_slight ? 2 : t <= T.t_bad ? 3 : 4);
    static const char* const W[9] = {"Very Late", "Late", "Slightly Late", "Good", "Perfect", "Good", "Slightly Early", "Early", "Very Early"}; o.timing = W[o.grade + 4];
    // the place: beside the column of the three sweet spots, in half widths of the inner region; and from the middle in those of the outer one
    const float vy = dy - clamp(dy, -s.down, s.up), in = std::hypot(dx / s.in_x, vy / s.in_y), out = std::hypot(dx / s.out_x, dy / s.out_y);
    static const float qp_[8][2] = {{0, 1}, {.25f, .985f}, {.5f, .91f}, {1, .66f}, {1.5f, .38f}, {2, .19f}, {3, .06f}, {4, 0}}; o.qp = curve(qp_, 8, in); o.q = std::pow(o.qp, .85f) * std::pow(o.qt, .9f);
    if (t <= T.t_perfect) { float best = 1; const float c[3] = {s.up, 0, -s.down}; for (int i = 0; i < 3; i++) { const float d = std::hypot(dx / s.sx[i], (dy - c[i]) / s.sy[i]); if (d <= best) best = d, o.perfect = 3 - i; } }
    // does he hit it
    float hit = 1 - soft(s.miss_from, s.miss_to, out); hit *= 1 - .3f * soft(T.t_bad, T.t_very, t); hit *= 1 - soft(T.t_very, T.t_very * 1.2f, t); if (o.perfect) hit = 1;
    if (luck(false) >= hit) { o.contact = "Missed"; o.perfect = 0; o.q = 0; return o; }
    // off the bat's edge: straight into the foul ground
    static const float foul_[5][2] = {{.55f, 0}, {1, .30f}, {1.6f, .74f}, {2.2f, 1}, {3, 1}}; float foul = T.foul_near + (T.foul_far - T.foul_near) * curve(foul_, 5, in) + T.foul_time * (1 - o.qt); if (type == PCI_CONTACT || strikes >= 2) foul += T.con_foul * curve(foul_, 5, in);
    if (!o.perfect && luck(false) < foul) { o.what = 1; const float r = luck(false); o.foul = dy > .4f ? (r < .72f ? 0 : 4) : dy < -.4f ? (r < .55f ? 1 : 2) : r < .4f ? 0 : r < .7f ? 2 : 4; o.contact = "Foul"; o.exit = 40 + 40 * luck(false); return o; }
    // the ball
    o.what = 2; const float rough = 1.35f - .8f * o.q;
    o.launch = clamp(T.launch_mid + T.launch_inch * dy - T.launch_early * ms + (type == PCI_POWER ? T.pow_lift : 0) + T.launch_noise * rough * luck(true), -78, 82);
    const float la = std::fabs(o.launch - 14), best = (T.exit_base + T.exit_power * clamp(m.power, 0, 1.1f)) * (type == PCI_CONTACT ? T.con_exit : type == PCI_POWER ? T.pow_exit : 1) * (strikes >= 2 && type != PCI_POWER ? T.two_exit : 1) + T.exit_pitch * clamp(mph - 85, -20, 15);
    float share = T.exit_floor + (1 - T.exit_floor) * o.q; share *= 1 - .42f * soft(24, 72, la); share *= 1 + T.exit_noise * luck(true); 
    o.spray = T.spray_ms * ms / std::sqrt(s.time) - T.spray_side * clamp(side, -1.5f, 1.5f) + T.spray_noise * rough * luck(true);
    if (o.perfect) { const float to = o.perfect == 1 ? T.perfect_ground : o.perfect == 2 ? T.perfect_line : T.perfect_fly; o.launch = to + clamp((o.launch - to) * .3f, -4, 4); share = std::max(share, T.perfect_exit + .02f * luck(false)); }
    o.exit = clamp(best * share, 25, 119);
    if (o.perfect) { static const char* const P[4] = {"", "Perfect Ground Ball", "Perfect Line Drive", "Perfect Fly Ball"}; o.contact = P[o.perfect]; return o; }
    o.contact = o.launch > 48 ? "Under" : o.launch < -22 ? "Chopped" : dx < -s.in_x * .95f && o.q < .6f ? "Jammed" : o.launch < -6 && o.q < .8f ? "Topped" : o.q >= .86f ? "Squared Up" : o.q >= .70f ? "Solid" : o.launch > 36 ? "Under" : o.q >= .48f ? "Good" : "Weak";
    return o;
}
// How far the stick is pushed, 0 to 1 -> how far that goes. The end stays the end whatever the setting, so the reach never changes
static float bend(float v, const PciStick& s, int own) { static const float C[3] = {1.f, 1.45f, 2.f}; const float k = clamp((float)(s.sens + own - 50), 0, 100) / 50 - 1; return std::pow(v, C[s.curve < 0 ? 0 : s.curve > 2 ? 2 : s.curve] * std::exp2(-k * .8f)); }
static const bool EVEN_PUSH = true;                                     // false: diagonals as in Beta 1 and 2 (the same push goes up to half as far again there). Nothing else depends on it
void pci_move(float& x, float& y, float ax, float ay, float sx, float sy, bool keys, float dt, const PciStick& s, float bx, float by) {
    const float dead = clamp((float)s.dead, 0, 40) / 100, r = std::min(1.f, std::hypot(sx, sy)); float ox = 0, oy = 0;
    if (r > dead) {      // the same push goes equally far in every direction; only towards the stick's edge its round way is stretched into the corners (standing where the stick is; wandering needs no corners)
        const float k = std::min(1.f, (r - dead) / (.97f - dead)), l = std::hypot(sx, sy), m = std::max(std::fabs(sx), std::fabs(sy)), f = EVEN_PUSH ? (1 + (s.mode == 1 ? 0 : (l / m - 1) * k * k)) / l : 1 / m; ox = sx * f * bend(k, s, s.sens_x); oy = sy * f * bend(k, s, s.sens_y);
    }
    if (s.mode == 1) {                                                 // it wanders on, and stays when the stick is let go
        const float v = 2.7f * std::exp2((clamp((float)s.sens, 0, 100) / 50 - 1) * 1.2f), len = std::max(1.f, std::hypot(ox, oy)); x += ox / len * v * dt; y += oy / len * v * .9f * dt;
    } else {                                                           // it stands where the stick is
        const float tx = clamp(ax + ox * (ox > 0 ? PCI_REACH_X - ax : PCI_REACH_X + ax) + bx, -PCI_REACH_X, PCI_REACH_X), ty = clamp(ay + oy * (oy > 0 ? PCI_REACH_Y - ay : PCI_REACH_Y + ay) + by, -PCI_REACH_Y, PCI_REACH_Y), tau = clamp((float)s.smooth, 0, 100) * .0012f + (keys ? .055f : 0), k = tau > 0 ? 1 - std::exp(-dt / tau) : 1; x += (tx - x) * k; y += (ty - y) * k;
    }
    x = clamp(x, -PCI_REACH_X, PCI_REACH_X); y = clamp(y, -PCI_REACH_Y, PCI_REACH_Y);
}
