// Views of our own for pitching and batting (settings pitching_camera, batting_camera). The game's camera manager (4624c8) moves the main camera on by a step; while the pitcher and the batter face each
// other another place is written into the camera object right after that, and what the game had there comes back before its next step. So everything that looks at the camera (what is drawn, the
// markers at the plate, the strike zone, the depth of field) goes by the new view, and the game's own cameras never notice.
#include "ee_ops.h"
#include "ee_runtime.h"
#include "settings.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

static bool ok(u32 a) { return a >= 0x100000 && a < EE_RAM_SIZE - 512 && !(a & 3); }
static u32 rd(u32 a) { return ok(a) ? ee_rd<u32>(a) : 0; }
static float rf(u32 a) { const u32 v = rd(a); float f; std::memcpy(&f, &v, 4); return std::isfinite(f) ? f : 0; }
static const bool s_log = std::getenv("MVP_CAMLOG") != nullptr; static const char* const s_test = std::getenv("MVP_CAMTEST");      // MVP_CAMTEST=file: lines "b1 eye(3) at(3) angle" (b1 b2 p1 p2: the views below), or "B 1 0 0 0 0 0 0": a setting (batting, Pitching, Style, Icons, Delay, E: g_delay_test); read again and again
extern bool g_on_field; extern std::atomic<bool> g_photo;
void f_004624c8_orig(EEContext* c); void f_00458d80(EEContext* c);

namespace { struct Pose { float p[3] = {}, r[3] = {}, fov = 45; }; }                      // place in inches (home plate 0 0 0, first base along z, third along x, y up), pitch heading roll in degrees, the angle across
static Pose get(u32 cam) { Pose o; for (int i = 0; i < 3; i++) { o.p[i] = rf(cam + 80 + 4 * i); o.r[i] = rf(cam + 96 + 4 * i); } o.fov = rf(cam + 148); return o; }
static void put(EEContext* c, u32 cam, const Pose& o) {
    for (int i = 0; i < 3; i++) { ee_wr<float>(cam + 80 + 4 * i, o.p[i]); ee_wr<float>(cam + 96 + 4 * i, o.r[i]); } ee_wr<float>(cam + 148, o.fov);
    const EEContext saved = *c; c->r[4].UD[0] = cam; c->r[29].UD[0] = (c->r[29].UW[0] - 512) & ~15u; LINK(31, 0x4627e8); f_00458d80(c); std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f); c->hi = saved.hi; c->lo = saved.lo; c->fcc = saved.fcc; c->acc = saved.acc;
}
static std::string text(u32 a) { std::string s; for (int i = 0; i < 31; i++) { const u8 ch = ee_rd<u8>(a + i); if (!ch) break; s += ch >= 32 && ch < 127 ? (char)ch : '?'; } return s; }
// ---- the views. eye and target in inches, from home plate: out (towards the middle of the outfield), right (towards first base, seen from behind the plate), up
namespace { struct View { float eye[3], at[3], fov; }; }
static void world(const float a[3], float o[3]) { const float k = .70710678f; o[0] = (a[0] - a[1]) * k; o[2] = (a[0] + a[1]) * k; o[1] = a[2]; }
static Pose pose_of(EEContext* c, u32 cam, const View& v) {
    static float sp = 0, sh = 0; Pose o; float t[3]; world(v.eye, o.p); world(v.at, t); const float d[3] = {t[0] - o.p[0], t[1] - o.p[1], t[2] - o.p[2]}, l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), pitch = std::asin(d[1] / l), yaw = std::atan2(d[0], d[2]); o.fov = v.fov;
    if (!sp) { float best = -2; for (float a : {1.f, -1.f}) for (float b : {1.f, -1.f}) { Pose q = o; q.r[0] = a * pitch; q.r[1] = b * yaw; q.r[2] = 0; put(c, cam, q); float s = 0; for (int i = 0; i < 3; i++) s += rf(cam + 320 + 4 * i) * d[i] / l; if (s > best) best = s, sp = a, sh = b; } if (s_log) std::fprintf(stderr, "[cam] pitch %+.0f heading %+.0f, %.4f\n", sp, sh, best); }
    o.r[0] = sp * pitch; o.r[1] = sh * yaw; o.r[2] = 0; return o;
}

// b1, b2: batting (close behind the plate; a little further back); p1: the television's camera beyond second base; p2: pitching seen from behind the batter
static View s_views[4] = {{{-150, 0, 46}, {0, 0, 38}, 22}, {{-180, 0, 48}, {0, 0, 39}, 23}, {{2600, -230, 290}, {240, 0, 22}, 6.8f}, {{-180, 0, 48}, {0, 0, 39}, 23}};
static void tests() {
    if (!s_test) return; static u32 n = 0; if (n++ % 3) return; if (FILE* f = std::fopen(s_test, "r")) { char k[8]; View v; while (std::fscanf(f, "%7s %f %f %f %f %f %f %f", k, &v.eye[0], &v.eye[1], &v.eye[2], &v.at[0], &v.at[1], &v.at[2], &v.fov) == 8) { const int i = !std::strcmp(k, "b1") ? 0 : !std::strcmp(k, "b2") ? 1 : !std::strcmp(k, "p1") ? 2 : !std::strcmp(k, "p2") ? 3 : -1; if (i >= 0) s_views[i] = v; else if (k[0] == 'B') g_settings.batting_camera = (int)v.eye[0]; else if (k[0] == 'P') g_settings.pitching_camera = (int)v.eye[0]; else if (k[0] == 'S') g_settings.control_style = (int)v.eye[0]; else if (k[0] == 'I') g_settings.button_icons = (int)v.eye[0]; else if (k[0] == 'D') g_settings.lower_delay = v.eye[0] != 0; else if (k[0] == 'V') { static int was = 60; extern void kernel_set_refresh(int); if ((int)v.eye[0] != was) { was = (int)v.eye[0]; kernel_set_refresh(was); } } else if (k[0] == 'T') { static int was = 0; extern void pad_trace_now(); if ((int)v.eye[0] != was) { was = (int)v.eye[0]; pad_trace_now(); } } else if (k[0] == 'E') { extern int g_delay_test; g_delay_test = (int)v.eye[0]; } } std::fclose(f); }
}
static std::atomic<bool> s_turned{false};      // the pitcher is seen from the plate. Left and right on the stick are the game's business: it asks for the view too (hle_view_pitching) and turns the aim around itself, as it does when a second player bats
// Which of the game's cameras is on: its names don't tell (the texts stay behind, and one of the pitching views is called BattingView6). The camera at bat stands a few feet behind the plate, looks out and
// leaves the catcher away (node + 8, "HideCatcher"); the one for pitching stands behind the pitcher and looks in, with a narrow angle.
static int kind_of(const Pose& o, u32 cam) {      // 1 batting, 2 pitching, 0 anything else
    const u32 node = rd(cam + 144); if (rd(node) != 0x8a92a0) return 0; const float k = .70710678f, out = (o.p[0] + o.p[2]) * k, right = (o.p[2] - o.p[0]) * k, look = (rf(cam + 320) + rf(cam + 328)) * k;
    if (std::fabs(right) > 420 || o.p[1] > 420 || o.fov > 46) return 0; if (look > .9f && out < 0 && out > -420 && rd(node + 8)) return 1; if (o.fov > 40 || look > -.8f || out < 300 || out > 2400 || rd(node + 8)) return 0;
    float t = 0, d = 0; const float to[3] = {-o.p[0], 30 - o.p[1], -o.p[2]}; for (int i = 0; i < 3; i++) t += to[i] * rf(cam + 320 + 4 * i); for (int i = 0; i < 3; i++) { const float e = to[i] - t * rf(cam + 320 + 4 * i); d += e * e; } return d < 120 * 120 ? 2 : 0;      // it looks at the plate
}
static struct { u32 cam = 0, node = 0, hid[2] = {}; bool on = false, whole = false; Pose own, mine; int left = 0, k = -1; } s_c;          // own: what the game had there; whole: ours alone was on; left: ticks that ours is still held after the game's has begun to move; k: which of ours; hid: the node's own marks
static void give_back(EEContext* c, u32 cam) {
    if (s_c.node) { ee_wr<u32>(s_c.node + 8, s_c.hid[0]); ee_wr<u32>(s_c.node + 16, s_c.hid[1]); s_c.node = 0; } if (s_c.on && ok(s_c.cam) && s_c.cam == cam) put(c, cam, s_c.own); s_c.on = false;
}
void hle_camera_step(EEContext* c) {
    const u32 M = c->r[4].UW[0], cam = rd(M + 112); const bool was_on = s_c.on && s_c.whole; const Pose last = s_c.own; give_back(c, cam); s_c.whole = false;
    { extern void pad_trace(const char*); pad_trace("camera step"); } f_004624c8_orig(c); if (!ok(cam) || !g_on_field) { s_turned = false; s_c.left = 0; return; } tests();
    const u32 G = rd(rd(0x8599a0) + 8), ph = rd(rd(G + 1380) + 20), now = rd(0x858af4); const std::string n = s_log ? text(M + 164) : std::string();
    if (s_log) {
        { extern std::atomic<bool> g_ball_live; static bool live = false; if (g_ball_live != live) { live = !live; std::fprintf(stderr, "[cam] tick %u phase %u the ball is %s\n", now, ph, live ? "live" : "dead"); } }
        static std::string was; static u32 at = 0, wph = 0; if (n != was || ph != wph || now - at > 240 || now < at) {
            was = n; at = now; wph = ph; const Pose o = get(cam); std::fprintf(stderr, "[cam] tick %u phase %u manager %x camera %x \"%s\" node %x: at %.1f %.1f %.1f turned %.3f %.3f %.3f angle %.2f (%.3f %.3f), looks %.3f %.3f %.3f\n", now, ph, M, cam, n.c_str(), rd(cam + 144), o.p[0], o.p[1], o.p[2], o.r[0], o.r[1], o.r[2], o.fov, rf(cam + 152), rf(cam + 156), rf(cam + 320), rf(cam + 324), rf(cam + 328)); }
    }
    const Pose own = get(cam); const int kind = g_photo ? 0 : kind_of(own, cam), k = kind == 1 ? g_settings.batting_camera - 1 : kind == 2 && g_settings.pitching_camera ? g_settings.pitching_camera + 1 : -1; s_turned = k == 3;
    if (g_photo) { s_c.left = 0; return; }
    if (k >= 0) {
        s_c.own = own; s_c.cam = cam; s_c.mine = pose_of(c, cam, s_views[k]); put(c, cam, s_c.mine); s_c.on = s_c.whole = true; s_c.left = 0; s_c.k = k;
        if (k == 3) { const u32 node = rd(cam + 144); s_c.node = node; s_c.hid[0] = rd(node + 8); s_c.hid[1] = rd(node + 16); ee_wr<u32>(node + 8, 1); ee_wr<u32>(node + 16, 1); }      // nobody stands before the camera: catcher, umpire and net go as in the game's view at bat
        return;
    }
    // The ball is hit: the game's camera moves a little at first and cuts to the field a few ticks later. What it shows until then is its own close view, so ours stays until the cut, and nothing glides:
    // from the television's place beyond second base that was half a turn around the field. At bat its camera pulls back from behind the plate without a cut, there ours lasts only a moment
    float d = 0; for (int i = 0; i < 3; i++) d += (own.p[i] - last.p[i]) * (own.p[i] - last.p[i]); const float near = s_c.k >= 2 ? 150.f : 30.f; extern std::atomic<bool> g_ball_live;
    const bool looks_in = s_c.k >= 2 && ph == 6 && g_ball_live && (rf(cam + 320) + rf(cam + 328)) * .70710678f < -.7f, goes_on = looks_in || (d < near * near && std::fabs(own.r[1] - last.r[1]) < .6f);      // looks_in: some close view of the mound that the game shows for a moment before it cuts to the field
    if (was_on) s_c.left = s_c.k >= 2 ? 24 : 4;
    if (s_c.left > 0 && goes_on) {
        s_c.left--; s_c.own = own; s_c.cam = cam; put(c, cam, s_c.mine); s_c.on = true; s_turned = s_c.k == 3;
        if (s_turned) { const u32 node = rd(cam + 144); if (ok(node)) { s_c.node = node; s_c.hid[0] = rd(node + 8); s_c.hid[1] = rd(node + 16); ee_wr<u32>(node + 8, 1); ee_wr<u32>(node + 16, 1); } }
    } else s_c.left = 0;
    if (s_log) { static int more = 0; if (was_on) more = 60; if (more > 0) { more--; const Pose o = get(cam); std::fprintf(stderr, "[cam] step %u phase %u kind %d look %.2f angle %.0f the game's %.0f %.0f %.0f turned %.2f, shown %.0f %.0f %.0f%s\n", now, ph, kind, (rf(cam + 320) + rf(cam + 328)) * .7071f, own.fov, own.p[0], own.p[1], own.p[2], own.r[1], o.p[0], o.p[1], o.p[2], s_c.on ? " (ours)" : ""); } }
}
// "Is this the view for pitching?" The game asks before it draws the sky and what lies beyond the walls, and leaves them out: its own view looks in to the plate, where none of that is to be seen.
// Seen from behind the plate, and with the free camera of the photo mode, they were missing: a black night over a field in the sun
void f_00463018(EEContext* c); void hle_view_pitching(EEContext* c) { f_00463018(c); if (s_turned || g_photo) c->r[2].UD[0] = 0; }
// A man is drawn (252: who, there + 180: his place, 32 bytes for each picture in the works). The game leaves the catcher and the plate umpire away in its view at bat only when a player bats; seen from
// behind the batter while the computer bats they stand before the camera just the same
void f_004ce750_orig(EEContext* c);
void hle_draw_man(EEContext* c) {
    if (s_turned) {
        const u32 man = rd(c->r[4].UW[0] + 252), G = rd(man + 964); const int i = std::clamp((int)rd(G + 1360), 0, 6); const u32 at = man + 180 + 32 * i; const float x = rf(at), z = rf(at + 8), out = (x + z) * .70710678f, right = (z - x) * .70710678f;
        if (ok(man) && ok(G) && out < -28 && out > -260 && std::fabs(right) < 70) return;
    }
    f_004ce750_orig(c);
}
