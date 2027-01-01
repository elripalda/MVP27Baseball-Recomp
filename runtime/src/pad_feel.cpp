// What the controller lets the player feel: see pad_feel.h. Everything here runs on the game's own thread.
#include "pad_feel.h"
#include "ee_ops.h"
#include "ee_runtime.h"
#include "settings.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

u64 host_time_ns(); static const bool s_log = std::getenv("MVP_FEELLOG") != nullptr;           // MVP_FEELLOG=1: what is felt and why, in the log
static double ms() { return host_time_ns() / 1e6; }
static bool ok(u32 a) { return a >= 0x100000 && a < EE_RAM_SIZE - 16 && !(a & 3); }
static u32 rd(u32 a) { return ok(a) ? ee_rd<u32>(a) : 0; }
static float rf(u32 a) { const u32 v = rd(a); float f; std::memcpy(&f, &v, 4); return std::isfinite(f) ? f : 0; }
static u8 rb(u32 a) { return a >= 0x100000 && a < EE_RAM_SIZE ? ee_rd<u8>(a) : 0; }

// ---------------------------------------------------------------- the DualSense's bytes
void ds5_trigger_off(u8 t[11]) { std::memset(t, 0, 11); t[0] = 0x05; }
void ds5_trigger_zones(u8 t[11], const u8 strength[10]) {
    u32 on = 0, force = 0; for (int i = 0; i < 10; i++) if (const u32 s = std::min<u32>(8, strength[i])) { on |= 1u << i; force |= (s - 1) << (3 * i); }
    ds5_trigger_off(t); if (!on) return; t[0] = 0x21; t[1] = (u8)on; t[2] = (u8)(on >> 8); for (int i = 0; i < 4; i++) t[3 + i] = (u8)(force >> (8 * i));
}
void ds5_trigger_shake(u8 t[11], int from, int strength, int hz) {
    u8 s[10] = {}; for (int i = std::max(0, from); i < 10; i++) s[i] = (u8)std::clamp(strength, 0, 8); ds5_trigger_zones(t, s); if (t[0] != 0x21 || hz <= 0) { ds5_trigger_off(t); return; } t[0] = 0x26; t[9] = (u8)std::min(255, hz);
}
void ds5_packet(u8 out[DS5_BYTES], const u8 right[11], const u8 left[11]) {
    std::memset(out, 0, DS5_BYTES); out[0] = 0x04 | 0x08; std::memcpy(out + DS5_RIGHT, right, 11); std::memcpy(out + DS5_LEFT, left, 11);      // (which parts of the report count: only these two)
}
u32 feel_light(u32 c1, u32 c2) {                         // a dark navy hardly shows on a light bar, black not at all: the same color, brighter; the second one if the first has none
    auto part = [](u32 c, int i) { return (float)(c >> (16 - 8 * i) & 255); }; auto top = [&](u32 c) { return std::max(part(c, 0), std::max(part(c, 1), part(c, 2))); }; auto low = [&](u32 c) { return std::min(part(c, 0), std::min(part(c, 1), part(c, 2))); };
    auto dull = [&](u32 c) { return top(c) < 26 || top(c) - low(c) < 22; }; const u32 c = dull(c1) && !dull(c2) ? c2 : c1; if (top(c) < 12) return 0x303030;
    float v[3]; for (int i = 0; i < 3; i++) { v[i] = part(c, i) / top(c); v[i] = std::pow(v[i], 1.7f); }           // (the lamps are not a screen: pale colors turn white)
    const float k = 190; return (u32)(v[0] * k + .5f) << 16 | (u32)(v[1] * k + .5f) << 8 | (u32)(v[2] * k + .5f);
}

// ---------------------------------------------------------------- the waves on top of the game's own vibration
enum { W_CRACK, W_THUD, W_GRIND, W_SWELL };
namespace { struct Wave { int port = -1, kind = 0; double at = -1e9; float ms = 0, low = 0, high = 0; }; }
static Wave s_wave[8]; static u32 s_wave_n = 0;
static void wave(int port, int kind, float len, float low, float high, const char* why) {
    if (port < 0 || port > 1) return; s_wave[s_wave_n++ % 8] = {port, kind, ms(), len, std::min(1.f, low), std::min(1.f, high)};
    if (s_log) fprintf(stderr, "[feel] tick %u: player %d, %s (%.0f ms, heavy %.2f, light %.2f)\n", rd(0x858af4), port + 1, why, len, low, high);
}
static void wave_now(const Wave& w, double t, float& low, float& high) {
    const float k = (float)((t - w.at) / std::max(1.f, w.ms)); if (k < 0 || k >= 1) return; float a = 1, b = 1;
    if (w.kind == W_CRACK) { a = k < .35f ? 1 : (1 - k) / .65f; b = k < .55f ? 1 : (1 - k) / .45f; }                                                            // at once there, at once gone
    else if (w.kind == W_THUD) a = b = 1 - k * k;
    else if (w.kind == W_GRIND) { const float n = .72f + .28f * std::sin((float)(t - w.at) * .115f) * std::sin((float)(t - w.at) * .041f); a = b = n * (1 - k); }      // dirt under the shoes
    else { a = k < .22f ? k / .22f : k < .55f ? 1 : (1 - k) / .45f; a *= a * (3 - 2 * a); b = a * (.75f + .25f * std::sin((float)(t - w.at) * .02f)); }             // it comes up, stays, and goes
    low = std::max(low, w.low * a); high = std::max(high, w.high * b);
}

// ---------------------------------------------------------------- the game
static struct { bool on = false, held = false, throws[2] = {}, wants[2] = {}; int side[2] = {-1, -1}; float energy = 1; float own[2][2] = {}; int id[2] = {}; } s_g;      // throws: this player's side is in the field and the ball isn't hit; wants: the game's own option Vibration
void feel_energy(float e) { if (e >= 0 && e <= 1) s_g.energy = e; }
void feel_quiet() { for (Wave& w : s_wave) w.port = -1; }
extern bool g_on_field; bool gs_team_colors(int id, u32& a, u32& b); extern bool g_mini_game;
static u32 the_game() { return rd(rd(0x8599a0) + 8); }
static int s_struck = 0; static bool s_gone = false; static float s_struck_x = 0, s_struck_z = 0;      // the bat has met the ball: how hard, and which way it goes, is known a moment later
static const bool s_all = std::getenv("MVP_FEELALL") != nullptr;      // MVP_FEELALL=1, for tests: the first controller feels what happens to either side
static int port_of(int side) { if (s_all) return 0; for (int p = 0; p < 2; p++) if (s_g.side[p] == side) return p; return -1; }
static int batting() { return rd(rd(rd(the_game() + 1732) + 20) + 28) ? 1 : 0; }                // 0 the home side, 1 the visitors (they bat in the first half)

void feel_event(u32 id, u32 a, u32 b, float when) {
    const u32 now = rd(0x858af4), G = the_game(); if (!ok(G) || !g_on_field) return; (void)a; (void)b; (void)when;
    const int bat = port_of(batting()), field = port_of(1 - batting()); (void)field;
    if (s_log) { const u32 B = rd(rd(G + 1804) + 20); fprintf(stderr, "[feel] tick %u: event %u (%x %x) phase %u ball %.0f %.0f %.0f held %x flies %u speed %.1f | batting %d, players %d %d\n", now, id, a, b, rd(rd(G + 1380) + 20), rf(B + 80), rf(B + 84), rf(B + 88), rd(B + 804), rd(B + 836), rf(B + 956) / 17.6f, bat, s_g.side[0], s_g.side[1]); }
    if (id == 76) { const u32 B = rd(rd(G + 1804) + 20); s_struck = 1; s_gone = false; s_struck_x = rf(B + 80); s_struck_z = rf(B + 88); }
    if (id == 199 && !s_gone) { s_gone = true; wave(bat, W_SWELL, 1700, .85f, .45f, "home run"); }
}
static bool s_fake = false;
void feel_test(double t) {                               // MVP_FEELTEST=1: no game needed: one thing after the other, the arm grows tired
    static int step = -1; s_fake = true; s_g.on = true; s_g.held = false; s_g.side[0] = 0; s_g.side[1] = 1; s_g.wants[0] = s_g.wants[1] = true; s_g.id[0] = 44; s_g.id[1] = 101; const int n = (int)(t / 1500); s_g.throws[0] = n % 8 < 6; s_g.energy = (float)std::max(0., 1 - t / 40000);
    if (n == step) return; step = n; switch (n % 8) { case 0: wave(0, W_CRACK, 120, 1, 1, "test: a hard hit"); break; case 1: wave(0, W_CRACK, 58, .3f, .55f, "test: a soft one"); break; case 2: wave(0, W_CRACK, 46, .10f, .42f, "test: a foul tip"); break; case 3: wave(0, W_THUD, 60, .42f, .2f, "test: the glove"); break; case 4: wave(0, W_GRIND, 420, .35f, .4f, "test: a slide"); break; case 5: wave(0, W_SWELL, 1700, .85f, .45f, "test: a home run"); break; case 7: s_g.held = true; break; }
}
void feel_read() {
    if (s_fake) return; const u32 G = the_game(), now = rd(0x858af4); const bool on = ok(G) && g_on_field && rd(0x857fe8) != 0; const u32 st = on ? rd(rd(G + 1732) + 16) : 0, ph = on ? rd(rd(G + 1380) + 20) : 0;
    s_g.on = on && ph >= 1; s_g.held = ok(rd(0x857cb4)) || rd(0x85f0fc);
    for (int p = 0; p < 2; p++) {                       // the game's own two motors: what it would send to a DualShock 2 (scePadSetActDirect keeps it here: 0x98e0d4 + 112 * port)
        const u32 P = rd(0x98e0d4 + 112 * p), s = ok(P) ? rb(P + 12) : 0, l = ok(P) ? rb(P + 13) : 0; const float h = s ? .8f : 0.f, w = l / 255.f * .8f;
        if (s_log && (h != s_g.own[p][1] || w != s_g.own[p][0])) fprintf(stderr, "[feel] tick %u: the game itself, player %d: heavy %.2f light %.2f\n", now, p + 1, w, h);
        s_g.own[p][0] = w; s_g.own[p][1] = h;
        int side = -1; if (ok(st)) for (int t = 0; t < 2; t++) for (int k = 0; k < 4; k++) if (rd(st + 128 + 16 * t + 4 * k) == (u32)p) side = t;
        s_g.side[p] = side; s_g.wants[p] = !ok(st) || rd(st + 100 + 4 * p) == 1;
        const u32 T = side >= 0 ? rd(rd(rd(G + 1732) + 20) + 4 * side) : 0; s_g.id[p] = ok(T) ? (int)(rd(T + 0x158) >> 1 & 0x1ff) : 0;
        s_g.throws[p] = s_g.on && !s_g.held && side >= 0 && side != batting() && ph >= 3 && ph <= 5;      // (from the way back to the mound until the ball is on its way)
    }
    if (!s_g.on || s_g.held || g_mini_game) { s_struck = 0; return; }
    const u32 B = rd(rd(G + 1804) + 20); const float v = rf(B + 956) / 17.6f;
    if (s_log) { static u32 h = 0, f = 9; const u32 H = rd(B + 804), F = rd(B + 836); if (H != h || F != f) { h = H; f = F; fprintf(stderr, "[feel] tick %u: ball held by %x, flies %u, speed %.1f, at %.0f %.0f %.0f, phase %u\n", now, H, F, v, rf(B + 80), rf(B + 84), rf(B + 88), ph); } }
    if (s_struck) {                                      // from the bat: a slow roller to a ball that leaves it at 110 miles an hour; one that is only touched goes on behind the plate (the field is where x and z grow)
        const float x = rf(B + 80) - s_struck_x, z = rf(B + 88) - s_struck_z; if (std::fabs(x) + std::fabs(z) > 14 || ++s_struck > 5) {
            const int bat = port_of(batting()); const float k = std::clamp(((v > 8 && v < 140 ? v : 60) - 45) / 62, 0.f, 1.f); s_struck = 0;
            if (x + z < 0) wave(bat, W_CRACK, 46, .10f, .42f, "a foul tip"); else wave(bat, W_CRACK, 58 + 62 * k, .30f + .70f * k, .55f + .45f * k, "bat meets ball");
        }
    }
    {   // the glove: who holds the ball now that was in the air (836: 1 off the bat, 2 pitched, 3 thrown), and how fast it came. Not the easy throws back to the mound
        static float x = 0, y = 0, z = 0, speed = 0; static u32 t = 0, air = 0; const float a = rf(B + 80), b = rf(B + 84), c = rf(B + 88); const u32 f = rd(B + 836), held = rd(B + 804);
        if (f && !held && now > t && now - t < 8) { const float s = std::sqrt((a - x) * (a - x) + (b - y) * (b - y) + (c - z) * (c - z)) / (now - t) * 60 / 17.6f; if (s < 140) speed += (s - speed) * .5f; } else if (f && !held && now != t) speed = 0;
        if (held && air) { if ((ph == 5 || ph == 6) && speed > 12) { const float k = std::clamp((speed - 12) / 80, 0.f, 1.f); wave(port_of(1 - batting()), W_THUD, 44 + 36 * k, .16f + .40f * k, .10f + .16f * k, air == 1 ? "caught off the bat" : air == 2 ? "the pitch in the mitt" : "a throw in the glove"); } speed = 0; }
        air = held ? 0 : f; x = a; y = b; z = c; t = now;
    }
    {   // who slides (3b3500: +2908 when it begins, +2912 when it is over, in seconds of the game's clock): the nine in the field at G + 1296, then the batter and the three runners
        static float begin[13] = {}; const float T = rd(G + 76) / 60.f;
        for (int i = 0; i < 13; i++) {
            const u32 P = rd(G + 1296 + 4 * i); const float b = ok(P) ? rf(P + 2908) : 0, e = ok(P) ? rf(P + 2912) : 0; if (b <= 0) { begin[i] = 0; continue; } if (b == begin[i] || T < b) continue; begin[i] = b; if (T - b > .5f) continue;
            const float len = std::clamp((e - b) * 1000, 260.f, 700.f); if (i >= 9) wave(port_of(batting()), W_GRIND, len, .42f, .46f, "a slide"); else wave(port_of(1 - batting()), W_GRIND, len * .8f, .30f, .34f, "a fielder on the ground");
        }
    }
}
FeelOut feel_mix(int p, bool full) {
    FeelOut o; ds5_trigger_off(o.trigger); if (p < 0 || p > 1) return o; const double t = ms(); const bool live = s_g.on && !s_g.held;
    if (!s_g.held) { o.low = s_g.own[p][0]; o.high = s_g.own[p][1]; if (s_g.wants[p]) for (const Wave& w : s_wave) if (w.port == p) wave_now(w, t, o.low, o.high); }
    if (full && live && s_g.throws[p] && g_settings.trigger_feel) {      // the arm: light at first, heavier with every pitch, and it takes hold earlier
        const float tired = std::clamp(1 - s_g.energy, 0.f, 1.f); const int step = (int)(tired * 6 + .5f); u8 z[10] = {}; const int from = step >= 5 ? 1 : step >= 3 ? 2 : 3;
        for (int i = from; i < 10; i++) z[i] = (u8)std::min(8, 1 + step + (i - from) / 3); ds5_trigger_zones(o.trigger, z);
    }
    if (g_settings.light_bar && s_g.on && s_g.id[p]) { u32 a, b; if (gs_team_colors(s_g.id[p], a, b)) o.light = feel_light(a, b); }
    return o;
}
