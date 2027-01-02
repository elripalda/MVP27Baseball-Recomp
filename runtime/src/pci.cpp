// Zone hitting (Beta). How the game's own batting works, with all addresses: notes/batting_engine.md. This takes over at one place only: 0x321e68, where the game decides what comes of a
// swing that has begun (hle_swing). Contact or not, exit speed, launch angle and direction come from pci_model.cpp; the way the bat meets the ball, its spin, its flight, the fielders and
// the park stay the game's. The computer's batters and a second player never come here, and with the setting on Classic nobody does.
// What stands in for ratings that the game doesn't have:
//   vision           half how rarely he misses (fastball, slow and hard breaking balls: the kind that is coming), half plate discipline
//   clutch           star power, for batter and pitcher
//   hits per nine    how good the pitch is that he throws (the game's one number for movement and control of it) and his confidence in it
//   strikeouts per 9 the same pitch, its speed and how much he has beyond his other pitches
//   difficulty       the game has four: Rookie, Pro, All-Star, MVP stand for Rookie, Veteran, All-Star, Hall of Fame; there is no fifth
#include "pci.h"
#include "pci_shapes.h"
#include "ee_ops.h"
#include "ee_runtime.h"
#include "pad.h"
#include "settings.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <random>
#include <sys/stat.h>
#include <vector>
#define F(a) void f_##a(EEContext*);
F(00321e68_orig) F(00320338_orig) F(00320b78_orig) F(0031f870) F(002f7988) F(002fa138) F(0032f8c0) F(003263e0) F(003234f8) F(00324070) F(003244c0) F(00324458) F(00324618) F(00323ad0) F(003223a8) F(00322988) F(003253a0) F(003339a0) F(003b94f0) F(003b9328)
F(003bf0e0) F(003bf1a8) F(003be230) F(003be458) F(0039c688) F(00173238) F(004c85c8) F(002f5c58) F(002dfc70) F(0020f818) F(0020f710) F(0020f7a0)
#undef F
static bool ok(u32 a) { return a >= 0x100000 && a < EE_RAM_SIZE && !(a & 3); }      // (the game's stack is at the very top)
static u32 rd(u32 a) { return ok(a) ? ee_rd<u32>(a) : 0; }
static float rf(u32 a) { return ok(a) ? ee_rd<float>(a) : 0; }
static const bool s_log = std::getenv("MVP_PCILOG") != nullptr;
static u32 call(EEContext* c, void (*f)(EEContext*), std::initializer_list<u32> a, std::initializer_list<float> v = {}) { int i = 4, k = 12; for (u32 x : a) c->r[i++].SD[0] = (s32)x; for (float x : v) c->f[k++].f = x; LINK(31, 0x26e7f0); f(c); return c->r[2].UW[0]; }
static float callf(EEContext* c, void (*f)(EEContext*), std::initializer_list<u32> a, std::initializer_list<float> v = {}) { call(c, f, a, v); return c->f[0].f; }
static bool asks(EEContext* c, u32 man, int slot) { const u32 vt = rd(man + 140), fn = rd(vt + slot + 4); if (!ok(fn)) return false; c->r[4].SD[0] = (s32)(man + (s32)(s16)ee_rd<u16>(vt + slot)); LINK(31, 0x26e7f0); ee_call(c, fn); return c->r[2].UW[0] != 0; }      // one of his own functions: 32 does he bat left-handed
namespace { struct Keep { EEContext* c; std::unique_ptr<EEContext> was; explicit Keep(EEContext* x, u32 room) : c(x), was(new EEContext(*x)) { c->r[29].UD[0] = c->r[29].UW[0] - room; } ~Keep() { std::memcpy(c->r, was->r, sizeof c->r); std::memcpy(c->f, was->f, sizeof c->f); c->hi = was->hi; c->lo = was->lo; c->fcc = was->fcc; c->acc = was->acc; } }; }      // the registers are the caller's again afterwards

// ---------------------------------------------------------------- where everything is
static u32 the_game() { return rd(rd(0x8599a0) + 8); }
static u32 the_bat(u32 G) { return rd(rd(G + 1740) + 428); }
static u32 the_ball(u32 G) { return rd(rd(G + 1804) + 20); }
static u32 the_pitch(u32 G) { return rd(rd(G + 1740) + 440); }
static u32 the_state(u32 G) { return rd(rd(G + 1732) + 20); }
static const float ZX = 9, REACH_X = PCI_REACH_X, REACH_Y = PCI_REACH_Y;            // half the plate in inches
static bool ours(EEContext* c, u32 B, u32 G) {                         // is it the player with the first controller who bats
    extern bool g_mini_game; if (g_mini_game || !ok(B) || !ok(G) || rd(B + 464) != G) return false;
    return !call(c, f_0031f870, {B}) && call(c, f_002f7988, {G, 3, 0}) == 0;
}
// ---------------------------------------------------------------- who bats against whom
static std::mutex s_mx;
std::atomic<int> g_pci_level{2};      // the difficulty: the mark on the card after the pitch is as large as the reticle was
static struct Duel { PciMan man, man0; PciArm arm, arm0; /* 0: before the ball is on its way, against the average of his pitches: the size on the screen must not tell which one is coming */ int difficulty = 2, strikes = 0, type = 0; bool scoring = false, versus = false; u32 batter = 0, pitcher = 0; int kind = -1; float height = 11; char name[2][40] = {}; } s_duel;
static void look_at(EEContext* c, u32 G) {                             // (between Keep and the caller)
    Duel d; const u32 p = call(c, f_002fa138, {G}), q = rd(G + 1592), P = the_pitch(G), S = the_state(G); if (!ok(p) || !ok(q) || !ok(S) || !ok(rd(p + 1320)) || !ok(rd(q + 1320))) return;
    auto attr = [&](u32 m, u32 n) { return (int)call(c, f_003bf0e0, {m + 1320, n}); }; const u32 hand = attr(q, 9) != 1; auto lr = [&](u32 n) { return (int)call(c, f_003bf1a8, {p + 1320, n, hand}); };
    d.batter = p; d.pitcher = q; d.man.left = asks(c, p, 32); d.man.contact = std::clamp(callf(c, f_003b94f0, {p + 2732, rd(p + 2724), rd(p + 964), rd(p + 1512), 0}), 0.f, 1.1f); d.man.power = std::clamp(callf(c, f_003b9328, {p + 2732, rd(p + 2724), rd(p + 964), rd(p + 1512), 0}), 0.f, 1.1f);
    d.kind = ok(P) ? (int)rd(P + 60) : -1; if (d.kind > 14) d.kind = -1; const int sort = d.kind == 0 || d.kind == 8 || d.kind == 5 || d.kind < 0 ? 17 : d.kind == 6 || d.kind == 9 || d.kind == 7 ? 19 : 18;      // fastballs, hard breaking balls, slow ones
    const float most = sort == 17 ? 10.f : sort == 18 ? 12.f : 15.f, eye = std::clamp((most - lr(sort)) / 9, 0.f, 1.f), disc = std::clamp(attr(p, 28) / 15.f, 0.f, 1.f);      // misses: 1 to 10 of a hundred at fastballs, 3 to 12 at slow and 6 to 15 at hard breaking balls; discipline 0 to 15, star power 0 to 4
    d.man.vision = .5f * disc + .5f * eye; const float vision0 = .5f * disc + .5f * std::clamp((10.f - lr(17)) / 9, 0.f, 1.f); d.man.clutch = std::clamp(attr(p, 12) / 4.f, 0.f, 1.f); d.arm.clutch = std::clamp(attr(q, 12) / 4.f, 0.f, 1.f);
    { const int fly = lr(24) + lr(23), line = lr(25), ground = lr(26); if (fly + line + ground > 0) { d.man.fly = (float)fly; d.man.line = (float)line; d.man.ground = (float)ground; } }
    d.arm.energy = std::clamp(callf(c, f_003be230, {q + 992}), 0.f, 1.f);
    {   // the pitch that is coming (before he has chosen: the average of all he has)
        const u32 id = rd(q + 1508); float sum = 0, his = -1, conf = .5f, mph = 0; int n = 0; for (u32 i = 0; i < 5; i++) { const u32 slot = call(c, f_0020f818, {i, id}); if (slot > 4) break; const int k = (int)call(c, f_0020f710, {slot, id}); const float v = callf(c, f_0020f7a0, {slot, id}); if (!(v >= 0 && v <= 1.2f)) continue; sum += v; n++; if (k == d.kind) his = v; }
        const float all = n ? sum / n : .5f; if (his < 0) his = all; if (d.kind >= 0 && ok(rd(P + 4))) { const u32 o = c->r[29].UW[0] + 256; call(c, f_00173238, {o}); call(c, f_0039c688, {rd(P + 4) + 44, rd(q + 1512), (u32)d.kind, o}); mph = rf(o + 12); conf = std::clamp(rf(o + 32), 0.f, 1.f); }
        const float fast = mph > 40 ? std::clamp((mph - (sort == 17 ? 88 : sort == 19 ? 81 : 76)) / 16, -.5f, .5f) : 0; d.arm.hits = std::clamp(-.05f + .65f * his + .26f * conf, 0.f, 1.f); d.arm.strikeouts = std::clamp(-.03f + .80f * his + .35f * fast + .25f * (his - all), 0.f, 1.f);
        d.man0 = d.man; d.man0.vision = vision0; d.arm0 = d.arm; d.arm0.hits = std::clamp(-.05f + .65f * all + .26f * .5f, 0.f, 1.f); d.arm0.strikeouts = std::clamp(-.03f + .80f * all, 0.f, 1.f);
        if (s_log && (p != s_duel.batter || q != s_duel.pitcher || d.kind != s_duel.kind)) {
            std::fprintf(stderr, "[pci] batter %x %s: contact %.2f power %.2f vision %.2f (discipline %d, misses %d) clutch %d, fly/line/ground %.0f/%.0f/%.0f, chases %d %d %d takes %d %d %d misses %d %d %d, lf cf rf %d %d %d hr %d | pitcher %x: pitch %d good %.2f of %.2f, %.0f mph, sure %.2f, energy %.2f, star %d\n", p, d.man.left ? "left" : "right", d.man.contact, d.man.power, d.man.vision, attr(p, 28), lr(sort), attr(p, 12), d.man.fly, d.man.line, d.man.ground,
                lr(11), lr(12), lr(13), lr(14), lr(15), lr(16), lr(17), lr(18), lr(19), lr(20), lr(21), lr(22), lr(23), q, d.kind, his, all, mph, conf, d.arm.energy, attr(q, 12));
        }
    }
    d.difficulty = std::clamp((int)call(c, f_003be458, {p}), 0, 3); d.strikes = ee_rd<u8>(S + 22); extern int bc_bases(); d.scoring = (bc_bases() & 6) != 0;
    { const u32 R = rd(rd(G + 1732) + 16); bool side[2] = {}; if (ok(R)) for (u32 i = 0; i < 8; i++) side[i / 4] |= rd(R + 128 + 4 * i) < 8; d.versus = side[0] && side[1]; }      // which controllers play for whom, four for each side: people against each other get no help
    std::lock_guard<std::mutex> l(s_mx); d.type = s_duel.type; d.height = s_duel.height; s_duel = d; g_pci_level = d.difficulty;
}
// ---------------------------------------------------------------- the reticle
// In halves of the strike zone from its middle: x towards first base, y up. It is moved whenever somebody asks (every frame of the game, every picture), by the time that has gone by, so the frame rate doesn't matter
static struct Aim { bool live = false, held = false; float x = 0, y = 0, ax = 0, ay = 0; bool own = false; float ox = 0, oy = 0; u64 at = 0; float side = 1; bool past = false; u32 past_at = 0; bool home = true; u64 seen = 0; float set = 0, sr = 0, sx = 0, sy = 0; } s_aim;      // held: a swing is running; ax ay: where it starts from, own: the player has put that somewhere himself; side: +1 first base is on the right of the picture; past: this pitch is over the plate, since when: the reticle stands still and goes, until the pitcher is ready again. home: it is to go back to where it starts from, as soon as nobody sees it; seen: when it was last on the screen. set: L3 was pressed with the stick pushed that far (sr): sx sy, how far the stick would take it away from there, and how much of that still counts
static float s_bot[2] = {0, 0}; static bool s_bot_on = false;
static void preset(float& x, float& y) {                               // the nine places; "in" is where the batter stands
    static const float P[9][2] = {{0, 0}, {0, .667f}, {0, -.667f}, {-.667f, 0}, {.667f, 0}, {-.667f, .667f}, {.667f, .667f}, {-.667f, -.667f}, {.667f, -.667f}}; const int k = std::clamp(g_settings.pci_anchor, 0, 8); x = P[k][0] * (s_duel.man.left ? -1 : 1); y = P[k][1];
}
static void aim_step() {                                               // (s_mx is held)
    const u64 now = host_time_ns(); Aim& A = s_aim; const float dt = A.at && now > A.at ? std::min(.05f, (now - A.at) / 1e9f) : 0; A.at = now; float ax, ay; if (A.own) ax = A.ox, ay = A.oy; else preset(ax, ay); A.ax = ax; A.ay = ay;
    if (now - A.seen > 120000000ull && (A.home || (!A.live && g_settings.pci_mode != 1))) { A.x = ax; A.y = ay; A.home = false; A.set = 0; }      // (Fixed: it stays where it was left, also from pitch to pitch)
    if (!A.live || A.held || A.past) return; if (s_bot_on) { A.x = s_bot[0]; A.y = s_bot[1]; return; }
    extern bool pad_on_keys(); float x = 0, y = 0; bool keys = false; if (!pad_raw_stick(0, 0, x, y) || (x == 0 && y == 0) || (pad_on_keys() && std::hypot(x, y) < .25f)) {      // (a controller that lies there is never quite at 0: the keys count all the same)
        x = (g_pad[0].lx - 127.5f) / 127.5f; y = (g_pad[0].ly - 127.5f) / 127.5f; if (g_pad[0].lx == 128) x = 0; if (g_pad[0].ly == 128) y = 0; keys = (std::fabs(x) > .99f || x == 0) && (std::fabs(y) > .99f || y == 0); }
    const Settings& S = g_settings; const PciStick how = {S.pci_mode, S.pci_sens, S.pci_sens_x, S.pci_sens_y, S.pci_dead, S.pci_curve, S.pci_smooth}; const float r = std::min(1.f, std::hypot(x, y));
    if (A.set < 0) { PciStick at = how; at.smooth = 0; float tx = ax, ty = ay; pci_move(tx, ty, ax, ay, x * A.side, -y, false, 1, at); A.set = S.pci_mode == 1 ? 0.f : 1.f; A.sr = r; A.sx = ax - tx; A.sy = ay - ty; }      // just set: it stays there, and the stick takes over bit by bit, on its way back or on its way out
    if (A.set > 0) A.set = std::min(A.set, r <= A.sr || A.sr > .9f ? r / std::max(.05f, A.sr) : (1 - r) / (1 - A.sr));
    pci_move(A.x, A.y, ax, ay, x * A.side, -y, keys, dt, how, A.sx * A.set, A.sy * A.set);
}
// ---------------------------------------------------------------- what is on the screen, and the words afterwards
static struct Show { bool on = false; float a = 0; u64 at = 0; float c[2] = {}, ux[2] = {}, uy[2] = {}; bool flying = false, swung = false; float bx = 0, by = 0; bool ball = false; PciOut out; u64 out_at = 0; std::string test; int type = 0; PciShape shape = {}; bool sized = false; } s_show;      // c, ux, uy: the zone's middle, half a zone to first base, half a zone up, 0 to 1 across the picture
static struct { bool due = false; float at = 0; PciOut out; } s_word; static float s_exit = 0; /* what the displays are to say about the ball that is being hit */ static std::atomic<bool> s_live{false}; bool pci_on() { return s_live; }
void bc_swing_feedback(int kind, const char* text, float exit_mph);      // broadcast.h: the words on the card with the strike zone
std::atomic<int> g_swing_want{0};                                      // 1: the next swing is a contact swing, 2: a power swing (control_style.cpp may set it with the button; 0: as the triggers say)
static const bool s_bot_env = std::getenv("MVP_PCI_BOT") != nullptr;
// MVP_PCI_SHOW="x y w h px py kind": over a recorded picture (--gs-replay) the zone stands there, its middle and halves in shares of the picture; kind 0 as it waits, 1 to 3 after Perfect-Perfect; then the preset and the overlay (1)
static bool shown_for_a_test(PciView& v) {
    static const char* const e = std::getenv("MVP_PCI_SHOW"); if (!e) return false; float x, y, w, h, px, py; int k = 0, look = 0, test = 0; if (std::sscanf(e, "%f %f %f %f %f %f %d %d %d", &x, &y, &w, &h, &px, &py, &k, &look, &test) < 6) return false; { const auto& all = pci_presets(); const int* s = all[std::clamp(look, 0, (int)all.size() - 1)].shape; g_settings.pci_shape_c = s[0]; g_settings.pci_shape_i = s[1]; g_settings.pci_shape_o = s[2]; } g_settings.pci_test = test; const PciMan m; const PciArm a;
    v.on = true; v.a = 1; v.x = (x + px * w) * 1920; v.y = (y - py * h) * 1080; v.ux = w * 1920 / ZX; v.vy = -h * 1080 / 11; v.shape = pci_shape(m, a, PCI_NORMAL, 2, 0, false); if (k > 0) { v.swung = true; v.out.perfect = k; v.out.contact = "Perfect"; v.since = .22f; } else v.since = 9;
    if (g_settings.pci_test) v.test = "PCI  +0.20 +0.10    +1.8 +1.1 in\nTiming  +4.2 ms  Perfect\nPlace  +0.4 across  -0.2 up  0.5 in\nQuality  0.98  =  place 0.99  timing 0.99\nPerfect Line Drive"; return true;
}
PciView pci_view() {
    PciView v; if (shown_for_a_test(v)) return v; std::lock_guard<std::mutex> l(s_mx); Show& s = s_show; const u64 now = host_time_ns(); const float dt = s.at && now > s.at ? std::min(.1f, (now - s.at) / 1e9f) : 0; s.at = now;
    float want = s.on ? 1.f : 0.f; if (s.on && s.flying && !s.swung) want = 1 - std::clamp(g_settings.pci_fade, 0, 100) / 100.f; s.a += std::clamp(want - s.a, -dt / (s_aim.past ? .09f : .22f), dt / .12f); if (s.a > .004f) s_aim.seen = now; else s.sized = false; if (s.a <= 0.004f && !s.on) { if (!s.test.empty() && g_settings.pci_test) v.test = s.test; return v; }
    aim_step(); v.on = true; v.a = s.a; const float W = 1920, H = 1080, h = s_duel.height > 1 ? s_duel.height : 11; v.x = (s.c[0] + s_aim.x * s.ux[0] + s_aim.y * s.uy[0]) * W; v.y = (s.c[1] + s_aim.x * s.ux[1] + s_aim.y * s.uy[1]) * H;
    v.ux = s.ux[0] * W / ZX; v.uy = s.ux[1] * H / ZX; v.vx = s.uy[0] * W / h; v.vy = s.uy[1] * H / h; v.left = s_duel.man.left; v.swung = s.swung; v.out = s.out; v.since = s.out_at ? (now - s.out_at) / 1e9f : 9;
    {   // its size: what counts now. A change runs over a moment (the pitch is on its way, a trigger is held) and is over long before the ball is there
        const bool thrown = s.flying || s.swung || s_aim.past; PciShape z = pci_shape(thrown ? s_duel.man : s_duel.man0, thrown ? s_duel.arm : s_duel.arm0, s.swung ? s_duel.type : s.type, s_duel.difficulty, s_duel.strikes, s_duel.scoring); static_assert(sizeof(PciShape) % sizeof(float) == 0);
        float *to = (float*)&z, *is = (float*)&s.shape, most = 0; const size_t n = sizeof z / sizeof(float); const float k = 1 - std::exp(-dt / .045f); for (size_t i = 0; i < n; i++) most = std::max(most, std::fabs(to[i] - is[i]) / std::max(.2f, std::fabs(to[i]))); if (!s.sized || most < .006f) s.shape = z; else for (size_t i = 0; i < n; i++) is[i] += (to[i] - is[i]) * k; s.sized = true; v.shape = s.shape;
    }
    if (g_settings.pci_test) { char t[160]; std::snprintf(t, sizeof t, "PCI  %+.2f %+.2f    %+.1f %+.1f in", s_aim.x, s_aim.y, s_aim.x * ZX, s_aim.y * h); v.test = std::string(t) + "\n" + s.test; } return v;
}
// ---------------------------------------------------------------- once a frame
static void tuning() {                                                  // pci_tuning.txt: read when it is new or has been changed
    static time_t seen = 0; static u32 n = 0; if (n++ % 60) return; struct stat st; static const char* const path = "pci_tuning.txt"; if (::stat(path, &st)) { if (seen) { seen = 0; std::lock_guard<std::mutex> l(s_mx); g_pci_tune = PciTune(); } if (g_settings.pci_test) g_pci_tune.write(path); return; }
    if (st.st_mtime == seen) return; seen = st.st_mtime; PciTune t; if (t.read(path)) { std::lock_guard<std::mutex> l(s_mx); g_pci_tune = t; if (s_log) std::fprintf(stderr, "[pci] numbers from %s\n", path); }
}
static struct { u32 tick = 0; float age = -1; } s_press[8];            // the newest frames in which the swing button went down, and how long before the frame's reading that was
static void anchor(u32 G, u32 S, u32 man) {                            // when the starting point goes back to the chosen one
    static u32 pitch = 0, who = 0, half = 0, game = 0, was = 0; const u32 L = rd(rd(rd(G + 1732) + 12) + 12), n = rd(L + 4), inn = ee_rd<u8>(S + 20) * 2u + (rd(S + 28) ? 1 : 0), m = rd(S) ^ rd(S + 4); const int how = std::clamp(g_settings.pci_anchor_reset, 0, 3);
    static int place = -1; const int wish = g_settings.pci_anchor * 2 + g_settings.pci_mode; const bool other = wish != place || m != game || (how <= 2 && inn != half) || (how <= 1 && man != who) || (how == 0 && n != pitch); game = m; half = inn; who = man; pitch = n; place = wish; std::lock_guard<std::mutex> l(s_mx); if (other) { s_aim.own = false; s_aim.home = true; s_aim.set = 0; }
    const u32 b = g_pad[0].buttons & PAD_L3;      /* (R3 is the bunt) */ if (b && !was && s_aim.live && !s_aim.held) { s_aim.own = true; s_aim.ox = s_aim.x; s_aim.oy = s_aim.y; s_aim.set = -1; } was = b;
}
static void bot(EEContext* c, u32 G, u32 B, u32 ball); int pci_type();
void pci_tick(EEContext* c) {
    extern bool g_on_field; extern std::atomic<bool> g_skipping; bool bc_playing(); if (g_settings.hit_style != 1) { if (s_live.exchange(false) || s_show.a > 0) { std::lock_guard<std::mutex> l(s_mx); s_show.on = false; s_aim.live = false; } return; }
    tuning(); const u32 G = the_game(), B = ok(G) && g_on_field ? the_bat(G) : 0, ball = B ? the_ball(G) : 0, S = B ? the_state(G) : 0; bool on = false; if (!ok(B) || !ok(ball) || !ok(S) || !ok(rd(S)) || !ok(rd(B + 292)) || !bc_playing()) { s_live = false; std::lock_guard<std::mutex> l(s_mx); s_show.on = false; s_aim.live = false; s_word.due = false; return; }
    Keep k(c, 2048); const u32 tick = rd(G + 76), state = rd(B + 468), st = rd(ball + 836); const bool mine = ours(c, B, G); s_live = mine; { const float age = pad_press_age(PAD_CROSS); if (age >= 0 && age < 17) s_press[tick % 8] = {tick, age}; }
    if (mine && !ok(rd(0x857cb4)) && !g_skipping) {
        const u32 phase = rd(rd(G + 1380) + 20), man = call(c, f_002fa138, {G}); if (ok(man)) {
            anchor(G, S, man); const bool waits = state == 1 && phase >= 4 && phase <= 6, swings = state >= 2 && state <= 6; on = (waits || swings) && rd(B + 300) != 2 && st != 1; const u32 kind = ok(the_pitch(G)) ? rd(the_pitch(G) + 60) : 15; if (man != s_duel.batter || rd(G + 1592) != s_duel.pitcher || (int)kind != s_duel.kind || tick % 30 == 0) look_at(c, G);
            // the zone as this camera sees it: the point the game itself uses for its marker
            const u32 at = c->r[29].UW[0] + 1024, view = call(c, f_002f5c58, {G, 1}); float q[3][2]; bool fine = ok(view); float w[3][3] = {};
            for (int i = 0; i < 3 && fine; i++) { ee_wr<float>(at, i == 1 ? 1.f : 0.f); ee_wr<float>(at + 4, i == 2 ? 1.f : 0.f); call(c, f_002dfc70, {at + 16, ball, at}); for (int j = 0; j < 3; j++) w[i][j] = ee_rd<float>(at + 16 + 4 * j); ee_wr<float>(at + 28, 1); call(c, f_004c85c8, {at + 32, view, at + 16}); q[i][0] = ee_rd<float>(at + 32); q[i][1] = ee_rd<float>(at + 36); fine = std::isfinite(q[i][0]) && std::isfinite(q[i][1]); }
            const float dx = q[1][0] - q[0][0], dy = q[2][1] - q[0][1]; if (!fine || std::fabs(dx) < .005f || std::fabs(dy) < .01f || std::fabs(dx) > .6f || q[0][0] < -.2f || q[0][0] > 1.2f || q[0][1] < -.2f || q[0][1] > 1.3f) on = false;
            std::lock_guard<std::mutex> l(s_mx); if (on) { for (int j = 0; j < 2; j++) { extern float g_hud_k; const float K = j == 0 && g_hud_k > .1f ? g_hud_k : 1.f; s_show.c[j] = j ? q[0][j] : .5f + (q[0][j] - .5f) / K; s_show.ux[j] = (q[1][j] - q[0][j]) / K; s_show.uy[j] = (q[2][j] - q[0][j]) / K; } s_aim.side = dx < 0 ? -1.f : 1.f; s_duel.height = w[2][1] - w[0][1]; }
            s_aim.live = waits || swings; s_show.type = pci_type(); if (state <= 1) s_aim.held = false, s_show.swung = false, s_show.out = PciOut(); s_show.flying = st == 2;
            if (s_log) { static u32 a0 = 99, b0 = 99, c0 = 99; if (a0 != st || b0 != phase || c0 != state) { a0 = st; b0 = phase; c0 = state; std::fprintf(stderr, "[pci] tick %u: ball %u phase %u state %u, clock %.3f of %.3f\n", tick, st, phase, state, rf(ball + 940), rf(ball + 980)); } }
            static bool flew = false; static float last = 0; const float clock = rf(ball + 940); if (phase < 5 || phase > 8) s_aim.past = flew = false; else if (!s_aim.past) { if (st == 2) flew = true, last = clock; if (flew && (st != 2 || clock + .009f >= rf(ball + 980))) { s_aim.past = true; s_aim.past_at = tick; if (s_log) std::fprintf(stderr, "[pci] tick %u: over the plate, ball %u, clock %.3f (%.3f) of %.3f\n", tick, st, clock, last, rf(ball + 980)); } } if (s_aim.past && (!s_show.swung || tick - s_aim.past_at > 24)) on = false;      // (after a swing it stands a moment longer: how the ball was met) s_duel.strikes = ee_rd<u8>(S + 22);
            { static u32 told = 0; if (s_log && tick - told > 300) { told = tick; std::fprintf(stderr, "[pci] tick %u: phase %u state %u ball %u, zone at %.3f %.3f, half %.3f %.3f, seen %d, aim %.2f %.2f, height %.1f, control %u\n", tick, phase, state, st, q[0][0], q[0][1], dx, dy, on, s_aim.x, s_aim.y, s_duel.height, rd(rd(rd(G + 1732) + 16) + 60)); } }
        }
    }
    if (s_exit > 0 && st == 1) { ee_wr<float>(ball + 956, s_exit); s_exit = 0; }
    if (mine && s_bot_env) bot(c, G, B, ball);
    if (s_word.due && (st != 2 || rf(ball + 940) >= s_word.at)) {       // the word comes with the ball, not with the button
        s_word.due = false; const PciOut& o = s_word.out; const std::string t = o.perfect ? o.contact : std::string(o.timing) + ", " + o.contact; bc_swing_feedback(o.perfect ? 1 : o.what == 2 && o.q >= .7f ? 2 : 3, t.c_str(), o.what == 2 ? o.exit : 0); std::lock_guard<std::mutex> l(s_mx); s_show.out = o; s_show.out_at = host_time_ns();
    }
    std::lock_guard<std::mutex> l(s_mx); if (s_show.on != on) s_show.on = on; aim_step();
}
int pci_type() { const int w = g_swing_want; if (w || g_settings.control_style) return w; const u16 b = g_pad[0].buttons; const bool l = b & PAD_L2, r = b & PAD_R2; return l == r ? PCI_NORMAL : r ? PCI_POWER : PCI_CONTACT; }
// The batting control the player has chosen in the game (0 Classic, 1 Load and Fire: the right stick, 2 its own Zone Hitting): with the reticle he swings with the button, whatever stands there. Asked for all over the batting code
void hle_bat_control(EEContext* c) { f_00320b78_orig(c); extern bool pad_on_keys(); if (c->r[2].UW[0] && (g_settings.control_style || (c->r[2].UW[0] == 1 && pad_on_keys()) || (g_settings.hit_style == 1 && s_live))) c->r[2].UD[0] = 0; }      // (so does he in the control style The Show, and on the keyboard instead of the right stick)
// The buttons for a swing (0x320338: B, how he swings, bunt out of it, contact, power, defensive). With the reticle the stick is for the place, so it no longer says how hard he swings
void hle_swing_read(EEContext* c) {
    const u32 B = c->r[4].UW[0], kind = c->r[5].UW[0], bunt = c->r[6].UW[0], con = c->r[7].UW[0], pow = c->r[8].UW[0], def = c->r[9].UW[0]; f_00320338_orig(c);
    if (g_settings.hit_style != 1 || !s_live) { extern void control_style_swing(u32, u32, u32, u32); if (g_settings.control_style && rd(kind) == 1 && B) { Keep k(c, 512); if (ours(c, B, the_game())) control_style_swing(kind, bunt, con, pow); } return; }
    if (rd(kind) != 1 || rd(bunt)) return; const int t = pci_type(); if (ok(con)) ee_wr<u32>(con, t == PCI_CONTACT); if (ok(pow)) ee_wr<u32>(pow, t == PCI_POWER); if (ok(def)) ee_wr<u32>(def, 0); g_swing_want = 0; std::lock_guard<std::mutex> l(s_mx); s_duel.type = t; (void)B;
}
// ---------------------------------------------------------------- the swing
static float luck(bool normal) { static std::mt19937 g((unsigned)std::time(nullptr) ^ (unsigned)host_time_ns()); static std::normal_distribution<float> N(0, 1); static std::uniform_real_distribution<float> U(0, 1); if (!normal) return U(g); float v; do v = N(g); while (std::fabs(v) > 2.6f); return v; }
static struct { u32 tick = 0; float x = 0, y = 0; } s_spot;             // where the reticle was at the last swing
// for the card with the strike zone (broadcast_ee.cpp): 2 where it was when he swung at the pitch thrown at that tick, 0 he let it go, or nobody bats with it
int pci_spot(u32 thrown, bool, float* at) { std::lock_guard<std::mutex> l(s_mx); if (s_spot.tick && s_spot.tick + 40 >= thrown && s_spot.tick <= ee_rd<u32>(0x858af4)) { at[0] = s_spot.x; at[1] = s_spot.y; return 2; } return 0; }
void bc_swing_raw(float t);
void hle_swing(EEContext* c) {
    const u32 B = c->r[4].UW[0], G = rd(B + 464), S = rd(B + 292), ball = ok(G) ? the_ball(G) : 0; bool he = false; if (ok(S) && ok(ball)) { Keep k(c, 512); he = ours(c, B, G); } const bool mine = he && g_settings.hit_style == 1;
    const u32 was = rd(B + 304); if (!mine || rd(B + 300) != 1 || was == 5) { const bool full = he && rd(B + 300) == 1 && was != 5; f_00321e68_orig(c); if (full) bc_swing_raw(rf(S + 12)); return; }
    Keep keep(c, 2048); const u32 out = c->r[29].UW[0] + 1024; look_at(c, G); { std::lock_guard<std::mutex> l(s_mx); aim_step(); s_aim.held = true; s_show.swung = true; s_spot.tick = ee_rd<u32>(0x858af4); s_spot.x = s_aim.x; s_spot.y = s_aim.y; }
    const Duel d = s_duel; const float px = s_aim.x, py = s_aim.y, h = d.height > 1 ? d.height : 11; const int type = d.type; const u32 as = type == PCI_CONTACT ? 7 : type == PCI_POWER ? 6 : 0;
    ee_wr<u32>(B + 296, 1); ee_wr<u32>(B + 412, 6); ee_wr<float>(S + 4, 0); ee_wr<float>(S + 8, 0); call(c, f_0032f8c0, {S, as}); ee_wr<u32>(B + 304, as); const bool flies = rd(ball + 836) == 2;
    // where the ball crosses the plate, and how far from the best moment he swung. The game sees the button once a frame; when it went down is known more exactly (pad_time.cpp), 8.3 ms is the middle of a frame
    const float bx = rf(ball + 880), by = rf(ball + 884), side = d.man.left ? -bx : bx; const u32 from = rd(B + 312); float age = 8.3f; for (const auto& p : s_press) if (p.age >= 0 && from - p.tick <= 1) age = std::clamp(p.age, 0.f, 16.7f); if (s_bot_on) age = 8.3f;
    const float raw = rf(S + 16) * 1000 + age - 8.3f; float ms = flies ? raw - pci_ideal(side) : 400; if (!std::isfinite(ms)) ms = 0;
    const PciShape z = pci_shape(d.man, d.arm, type, d.difficulty, d.strikes, d.scoring); const float dx = (bx - px) * ZX * (d.man.left ? -1 : 1), dy = (by - py) * h, mph = rf(ball + 900); float hx = dx, hy = dy; if (!d.versus) pci_help(d.difficulty, hx, hy);      // what counts: on the easier levels nearer to the ball than he had it
    PciOut o = pci_swing(z, d.man, type, d.strikes, hx, hy, side, ms, mph, luck); o.dist = std::hypot(dx, dy);
    // the game works out when and where bat and ball meet, and how fast the swing has to run for it
    ee_wr<float>(S + 12, std::clamp(ms / 110.f, -.97f, .97f)); ee_wr<u32>(B + 412, 6); call(c, f_003263e0, {B}); const u32 r = rd(B + 412); const bool near = r == 6 && call(c, f_00324618, {B}) != 0;
    if (!near && o.what) { o.what = 0; o.perfect = 0; o.contact = "Missed"; o.exit = o.launch = o.spray = o.q = 0; } ee_wr<float>(S + 32, o.qt); ee_wr<float>(S + 44, o.qp); ee_wr<float>(S + 8, std::clamp(py, -1.f, 1.f));
    if (r == 4) call(c, f_00324070, {B});
    else if (!o.what) {                                                // the bat goes where the reticle was
        const float shift = callf(c, f_00324458, {B}), x = px - shift; ee_wr<u32>(B + 412, r == 6 ? 1 : r); ee_wr<float>(S + 4, d.man.left ? -x : x); ee_wr<float>(S + 8, py); call(c, f_003234f8, {B});
    } else {
        ee_wr<u32>(B + 412, 6); ee_wr<u32>(S, o.what == 2 ? 5 : (u32)o.foul);
        if (o.what == 1) call(c, f_003339a0, {S, out}); else { call(c, f_00323ad0, {B}, {std::clamp(.35f + .65f * o.q, 0.f, 1.f)}); call(c, f_003253a0, {out}, {o.launch, 45 + (d.man.left ? -o.spray : o.spray), pci_speed(o.exit, o.launch)}); }
        for (u32 i = 0; i < 12; i += 4) ee_wr<u32>(B + 420 + i, ee_rd<u32>(out + i)); ee_wr<u32>(B + 416, 1); call(c, f_003223a8, {B}); call(c, f_00322988, {B}); for (u32 i = 0; i < 8; i += 4) ee_wr<u32>(0x98a200 + i, ee_rd<u32>(B + 324 + i));
        s_exit = o.what == 2 ? o.exit * 17.6f : 0; if (o.what == 1) { const float a = rf(B + 420), b = rf(B + 424), e = rf(B + 428); o.exit = std::sqrt(a * a + b * b + e * e) / 17.6f; }
    }
    // A swing whose button is let go before its time is a check swing in this game (0x324780). Decided is decided: +452 is the game's own mark for a swing that can't be held back any more
    if (r != 4 && (o.what || g_pci_tune.check_swing < .5f)) ee_wr<u32>(B + 452, 1);
    s_word = {true, r == 6 && o.what ? rf(ball + 940) + rf(B + 372) - rd(G + 76) / 60.f : rf(ball + 980), o};      // (+372 is on the game's clock)
    if (r == 4) { s_word.due = false; std::lock_guard<std::mutex> l(s_mx); s_spot.tick = 0; }      // (there was no ball yet)
    char t[400]; std::snprintf(t, sizeof t, "Timing  %+.1f ms  %s\nPlace  %+.1f across  %+.1f up  %.1f in   counts as %.1f, level %d%s\nQuality  %.2f  =  place %.2f  timing %.2f\n%s%s\nExit  %.1f mph   Launch  %.0f   Spray  %.0f\nPitch  %.0f mph  at %+.2f %+.2f   regions x%.2f x%.2f  time x%.2f\n%s swing, %d strikes", ms, o.timing, dx, dy, o.dist, std::hypot(hx, hy), d.difficulty, d.versus ? ", versus" : "", o.q, o.qp, o.qt, o.contact, o.what == 1 ? " ball" : "", o.exit, o.launch, o.spray, mph, bx, by, z.in_x / g_pci_tune.in_x, z.out_x / g_pci_tune.out_x, z.time, type == PCI_CONTACT ? "Contact" : type == PCI_POWER ? "Power" : "Normal", d.strikes);
    { std::lock_guard<std::mutex> l(s_mx); s_show.test = t; } if (s_log) { for (char* p = t; *p; p++) if (*p == '\n') *p = '|'; std::fprintf(stderr, "[pci] tick %u (%u since the start): result %u, raw %.1f age %.1f, aim %.2f %.2f, contact in %.3f s, clock %.3f of %.3f, speed %.2f | %s | what %d foul %d perfect %d\n", rd(G + 76), rd(G + 76) - from, r, rf(S + 16) * 1000, age, px, py, rf(B + 372) - rd(G + 76) / 60.f, rf(ball + 940), rf(ball + 980), rf(B + 320), t, o.what, o.foul, o.perfect); }
}
// ---------------------------------------------------------------- for tests only
void pci_test_aim(float x, float y) { std::lock_guard<std::mutex> l(s_mx); s_bot_on = s_aim.live = true; s_aim.held = false; s_bot[0] = x; s_bot[1] = y; } PciOut pci_test_out() { return s_word.out; }      // (the lab: a memory image of a swing, swung again and again)
// MVP_PCI_BOT="aim ms bias hands": hands 1: first the sticks and buttons are tried, one after the other, and what comes of them is told. Then a player who puts the reticle that many inches beside the ball (a normal deviation) and swings that many ms from the best moment, at what is in the zone and some of what isn't
static void bot(EEContext*, u32 G, u32 B, u32 ball) {
    extern void pad_script_press(const char*, u64); static float aim = 3, dev = 25, bias = 0; static int hands = 0, once = std::sscanf(std::getenv("MVP_PCI_BOT"), "%f %f %f %d", &aim, &dev, &bias, &hands), t = 0; (void)once;
    if (hands) {
        static const struct { const char* name; int hold; } H[] = {{"LX+", 40}, {"LX-", 40}, {"LY+", 40}, {"LY-", 40}, {"LX++LY+", 40}, {"LX-", 40}, {"L2", 30}, {"R2", 30}, {"LX+", 40}}; const int n = t / 80; s_bot_on = false; if (rd(B + 468) != 1 || !s_aim.live) return;
        if (n >= (int)(sizeof H / sizeof *H)) { hands = 0; return; } if (t % 80 == 0) pad_script_press(H[n].name, (u64)H[n].hold); if (t == 5 * 80 + 24) pad_script_press("L3", 4);      // (his own starting point, on the left)
        if (t % 8 == 4) { std::lock_guard<std::mutex> l(s_mx); std::fprintf(stderr, "[pci] hands %-8s %2d of %d: aim %+.2f %+.2f, starts from %+.2f %+.2f, kind of swing %d\n", H[n].name, t % 80, H[n].hold, s_aim.x, s_aim.y, s_aim.ax, s_aim.ay, pci_type()); } t++; return;
    }
    static bool fly = false, go = false; static float err = 0; const bool f = rd(ball + 836) == 2 && rd(B + 468) == 1; s_bot_on = true;
    if (f && !fly) { const float bx = rf(ball + 880), by = rf(ball + 884), h = s_duel.height > 1 ? s_duel.height : 11, off = std::max(std::fabs(bx), std::fabs(by)); go = luck(false) < (off < 1.05f ? .85f : std::max(0.f, .6f * (1 - (off - 1.05f) / .7f))); err = bias + dev * luck(true); s_bot[0] = std::clamp(bx + aim * luck(true) / ZX, -REACH_X, REACH_X); s_bot[1] = std::clamp(by + aim * .9f * luck(true) / h, -REACH_Y, REACH_Y); }
    fly = rd(ball + 836) == 2; if (f && go && rf(ball + 980) - rf(ball + 940) <= .19f + .055f + err / 1000) { go = false; pad_script_press("CROSS", 4); } (void)G;
}
