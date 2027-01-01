// The photo mode's camera and its pictures: see photo.h.
// The game goes on drawing the ballpark while it is paused. Before each picture it hands its camera's matrix to the 3D engine (4c84e0): there the player's own takes its place, so that everything after it,
// also what the game leaves out because it isn't on the picture, goes by the new one. The camera object itself is moved as well, for the parts that look there, and put back at the end.
#include "photo.h"
#include "ee_ops.h"
#include "ee_runtime.h"
#include "settings.h"
#include "pad.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <thread>

std::atomic<bool> g_photo{false}, g_photo_wait{false}; std::atomic<float> g_photo_focus{0}; std::atomic<int> g_photo_auto{0};
extern std::atomic<bool> g_pause_root; extern bool g_on_field;
static const bool s_log = std::getenv("MVP_PHOTOLOG") != nullptr;
static bool ok(u32 a) { return a >= 0x100000 && a < EE_RAM_SIZE - 512 && !(a & 3); }
static float rf(u32 a) { float f; const u32 v = ee_rd<u32>(a); std::memcpy(&f, &v, 4); return f; }
static void wf(u32 a, float f) { u32 v; std::memcpy(&v, &f, 4); ee_wr<u32>(a, v); }

namespace { struct V3 { float x = 0, y = 0, z = 0; }; }
static V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; } static V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
static float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; } static V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static V3 unit(V3 a) { const float l = std::sqrt(dot(a, a)); return l > 1e-6f ? a * (1 / l) : V3{0, 0, 1}; }

// ---------------------------------------------------------------- the camera
// The view matrix: a point times it (row by column) is the point as the camera sees it. Its columns are the camera's own axes in the ballpark, some of them turned round: which ones is learned from the game's own
static struct { bool have = false, fresh = false; V3 at; float yaw = 0, pitch = 0, roll = 0, zoom = 1; float sx = 1, sy = 1, sz = 1; float seen = 45, far0 = 0, high0 = 0; int light = 0; u32 cam = 0; u32 keep[96]; } s_c;
static u32 s_seen_cam = 0, s_seen_view = 0; static u64 s_seen_at = 0; extern u64 g_game_frames;
static void axes(V3& look, V3& up, V3& side) {           // side: up x look
    look = {std::cos(s_c.pitch) * std::sin(s_c.yaw), std::sin(s_c.pitch), std::cos(s_c.pitch) * std::cos(s_c.yaw)}; const V3 u0 = {-std::sin(s_c.pitch) * std::sin(s_c.yaw), std::cos(s_c.pitch), -std::sin(s_c.pitch) * std::cos(s_c.yaw)}, x0 = cross(u0, look);
    up = u0 * std::cos(s_c.roll) + x0 * std::sin(s_c.roll); side = cross(up, look);
}
static void learn(u32 view, u32 cam) {                   // where the game's camera is and how it looks: the photo mode begins there
    float m[16]; for (int i = 0; i < 16; i++) m[i] = rf(view + 96 + 4 * i); const V3 X = {m[0], m[4], m[8]}, Y = {m[1], m[5], m[9]}, Z = {m[2], m[6], m[10]}; const float t[3] = {m[12], m[13], m[14]};
    s_c.at = X * -t[0] + Y * -t[1] + Z * -t[2]; const V3 own = {rf(cam + 80), rf(cam + 84), rf(cam + 88)}, dir = {rf(cam + 320), rf(cam + 324), rf(cam + 328)};
    if (s_log) { fprintf(stderr, "[photo] view %x camera %x: its place %.1f %.1f %.1f, by the matrix %.1f %.1f %.1f, looks %.3f %.3f %.3f, angle %.1f\n", view, cam, own.x, own.y, own.z, s_c.at.x, s_c.at.y, s_c.at.z, dir.x, dir.y, dir.z, s_c.seen); for (int r = 0; r < 4; r++) fprintf(stderr, "[photo]   %9.4f %9.4f %9.4f %9.4f\n", m[r * 4], m[r * 4 + 1], m[r * 4 + 2], m[r * 4 + 3]); }
    s_c.sz = dot(Z, dir) < 0 ? -1.f : 1.f; const V3 look = unit(Z * s_c.sz); s_c.sy = Y.y < 0 ? -1.f : 1.f; const V3 up = unit(Y * s_c.sy); s_c.sx = dot(X, cross(up, look)) < 0 ? -1.f : 1.f;
    s_c.pitch = std::asin(std::clamp(look.y, -1.f, 1.f)); s_c.yaw = std::atan2(look.x, look.z); const V3 u0 = {-std::sin(s_c.pitch) * std::sin(s_c.yaw), std::cos(s_c.pitch), -std::sin(s_c.pitch) * std::cos(s_c.yaw)}; s_c.roll = std::atan2(dot(up, cross(u0, look)), dot(up, u0)); if (std::fabs(s_c.roll) < .004f) s_c.roll = 0;
    s_c.zoom = 1; s_c.far0 = std::hypot(s_c.at.x - 1500, s_c.at.z - 1500); s_c.high0 = s_c.at.y;
}
// tests, MVP_VIEW=file: "x y z  tx ty tz  angle", read again and again: the picture from there while it goes on (nothing in the file: the game's own). With a second place and a number of pictures behind it the camera moves there evenly
static bool s_view = false; static float s_angle = 45; static void test_view() {
    static const char* const f = std::getenv("MVP_VIEW"); if (!f || g_photo) { s_view = false; return; } static float v[7], w[15]; static int have = 0; static u64 at = ~0ull, from = 0;
    if (g_game_frames / 4 != at) { at = g_game_frames / 4; float n[15] = {}; int k = 0; if (FILE* q = std::fopen(f, "r")) { while (k < 15 && std::fscanf(q, "%f", n + k) == 1) k++; std::fclose(q); } if (k != have || std::memcmp(n, w, sizeof n)) { std::memcpy(w, n, sizeof w); have = k; from = g_game_frames; } s_view = k >= 7; }
    const float go = have == 15 && w[14] > 0 ? std::min(1.f, (float)(g_game_frames - from) / w[14]) : 0.f; for (int i = 0; i < 7; i++) v[i] = w[i] + (have == 15 ? (w[i + 7] - w[i]) * go : 0.f);
    if (!s_view) { s_c.have = false; return; } if (!s_c.have) s_c.fresh = true; const V3 d = unit({v[3] - v[0], v[4] - v[1], v[5] - v[2]}); s_c.at = {v[0], v[1], v[2]}; s_c.pitch = std::asin(d.y); s_c.yaw = std::atan2(d.x, d.z); s_c.roll = 0; s_angle = v[6];
}
void f_004c84e0_orig(EEContext* c); void f_004c7ec8_orig(EEContext* c); void f_0059cfe8(EEContext* c);
void hle_view_set(EEContext* c) {                        // a view gets its matrix from its camera: +8 the 3D engine's part of it, +12 the camera, +84 which view (3: the whole picture)
    const u32 V = c->r[4].UW[0]; f_004c84e0_orig(c); const u32 cam = ee_rd<u32>(V + 12), view = ee_rd<u32>(V + 8); if (!ok(cam) || !ok(view)) return;
    if (s_log && g_game_frames % 120 == 0) fprintf(stderr, "[photo] frame %llu view %x: engine %x camera %x number %u\n", (unsigned long long)g_game_frames, V, view, cam, ee_rd<u32>(V + 84));
    s_seen_cam = cam; s_seen_view = view; s_seen_at = g_game_frames; test_view(); if (!g_photo && !s_view) return;
    if (s_c.fresh) { s_c.fresh = false; learn(view, cam); s_c.cam = cam; for (int i = 0; i < 96; i++) s_c.keep[i] = ee_rd<u32>(cam + 4 * i); s_c.have = true; if (s_view) test_view(); } if (s_view) s_c.cam = cam;
    if (!s_c.have || cam != s_c.cam) return;
    V3 look, up, side; axes(look, up, side); const V3 X = side * s_c.sx, Y = up * s_c.sy, Z = look * s_c.sz; const float m[16] = {X.x, Y.x, Z.x, 0, X.y, Y.y, Z.y, 0, X.z, Y.z, Z.z, 0, -dot(s_c.at, X), -dot(s_c.at, Y), -dot(s_c.at, Z), 1};
    const EEContext saved = *c; const u32 M = (c->r[29].UW[0] - 512) & ~15u; for (int i = 0; i < 16; i++) wf(M + 4 * i, m[i]); c->r[29].UD[0] = M - 64; c->r[4].UD[0] = view; c->r[5].UD[0] = M; LINK(31, 0x4c851c); f_0059cfe8(c);
    std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f); c->hi = saved.hi; c->lo = saved.lo; c->fcc = saved.fcc; c->acc = saved.acc;
    static const u32 dirs[3] = {0x9fd4b8, 0x9fd4c8, 0x9fd4d8}; const float d[3] = {look.x, look.y, look.z}; for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) wf(dirs[i] + 4 * k, d[i]); wf(0x9fd4a8, s_c.at.x); wf(0x9fd4ac, s_c.at.y); wf(0x9fd4b0, s_c.at.z);      // (kept there by the original for whoever asks; written again with every picture)
}
void hle_view_near(EEContext* c) { f_004c7ec8_orig(c); if ((g_photo || s_view) && s_c.have) c->f[0].f = std::min(c->f[0].f, 18.f); }      // from where on something is drawn at all: closer than in the game, one can go up to a face
float photo_wide(float a) { s_c.seen = a; if (s_view) return s_angle; return g_photo && s_c.have ? std::clamp(a * s_c.zoom, 5.f, 105.f) : a; }           // hle.cpp, hle_camera_angle
float photo_angle() { return std::clamp(s_c.seen * s_c.zoom, 5.f, 105.f); }

float photo_tilt() { return s_c.roll * 57.29578f; }
bool photo_can() { return g_pause_root && g_on_field && ok(ee_rd<u32>(0x857fe8)) && ok(s_seen_cam) && g_game_frames - s_seen_at < 30; }
bool photo_paused() { return g_on_field && ok(ee_rd<u32>(0x857cb4)); }
bool photo_open() { if (g_photo || !photo_can()) return false; s_c = {}; s_c.fresh = true; s_c.light = g_settings.light; g_photo_focus = 0; g_photo_auto = 0; g_photo = true; return true; }
void photo_close() { if (!g_photo) return; g_photo = false; g_settings.light = s_c.light; g_photo_focus = 0; g_photo_auto = 0; s_c.have = s_c.fresh = false; }
int photo_look(int by) { if (g_photo && by) g_settings.light = g_settings.light + by > 4 ? (s_c.light ? 1 : 0) : g_settings.light + by; return g_settings.light; }

static float curve(float v) { const float a = std::fabs(v), d = .10f; if (a <= d) return 0; const float k = (std::min(1.f, a) - d) / (1 - d); return (v < 0 ? -1 : 1) * k * k * (1.4f - .4f * k); }      // small movements stay small
void photo_move(const PhotoPad& p) {
    if (!g_photo || !s_c.have) return; const float dt = std::min(.1f, p.dt), z = std::clamp(photo_angle() / 45, .12f, 1.6f); V3 look, up, side; axes(look, up, side);
    // the sticks: on the level of the ground, wherever the camera looks; the further it has zoomed in, the slower
    const V3 fwd = unit({std::sin(s_c.yaw), 0, std::cos(s_c.yaw)}), right = cross(fwd, V3{0, 1, 0}); const float go = 560 * dt * std::sqrt(z) * (.35f + .65f * std::min(1.f, s_c.at.y / 260)), lx = curve(p.lx), ly = curve(p.ly);
    V3 to = s_c.at + right * (lx * go) + fwd * (-ly * go); to.y += (curve(p.r2) - curve(p.l2)) * 330 * dt * (.35f + .65f * std::min(1.f, s_c.at.y / 260));
    // not into the ground, not over the roofs, and not out of the ballpark. Where the game's own camera stands may be further out: it can be left, but not gone beyond
    to.y = std::clamp(to.y, 9.f, std::max(1500.f, s_c.high0)); const float far_ = std::max(4700.f, s_c.far0), dx = to.x - 1500, dz = to.z - 1500, r = std::hypot(dx, dz); if (r > far_) { to.x = 1500 + dx * far_ / r; to.z = 1500 + dz * far_ / r; } s_c.at = to;
    s_c.yaw -= curve(p.rx) * 1.5f * dt * z; s_c.pitch = std::clamp(s_c.pitch - curve(p.ry) * 1.15f * dt * z, -1.45f, 1.45f); if (s_c.yaw > 3.14159265f) s_c.yaw -= 6.2831853f; if (s_c.yaw < -3.14159265f) s_c.yaw += 6.2831853f;
    if (p.held & PAD_LEFT) s_c.roll -= .5f * dt; if (p.held & PAD_RIGHT) s_c.roll += .5f * dt; s_c.roll = std::clamp(s_c.roll, -1.5708f, 1.5708f);
    if (p.held & PAD_R1) s_c.zoom /= std::exp(.75f * dt); if (p.held & PAD_L1) s_c.zoom *= std::exp(.75f * dt); s_c.zoom = std::clamp(s_c.zoom, 5 / s_c.seen, 105 / s_c.seen);
    if (p.held & (PAD_UP | PAD_DOWN)) { float f = g_photo_focus; const float k = std::exp(1.1f * dt); if (p.held & PAD_DOWN) f = f <= 0 ? 6000 : std::max(24.f, f / k); else if (f > 0) { f *= k; if (f > 6000) f = 0; } g_photo_focus = f; }
}

// ---------------------------------------------------------------- the picture file: a PNG that is packed (gs.cpp only stores: 25 MB for a 4K picture)
namespace { struct PngBits { std::string& o; u32 v = 0; int n = 0; void put(u32 x, int c) { v |= x << n; n += c; while (n >= 8) { o += (char)(v & 255); v >>= 8; n -= 8; } } void end() { if (n) o += (char)(v & 255); v = 0; n = 0; } }; }
// lengths of a Huffman code, none longer than `most`
static void code_lengths(std::vector<u32> f, std::vector<u8>& len, int most) {
    const int n = (int)f.size(); len.assign(n, 0); int used = 0; for (u32 x : f) used += x != 0; if (used < 2) { int k = 0; for (int i = 0; i < n && k < 2; i++) if (f[i] || i >= n - 2 || used == 0) { if (!len[i]) len[i] = 1, k++; } if (k < 2) for (int i = 0; i < n && k < 2; i++) if (!len[i]) len[i] = 1, k++; return; }
    for (;;) {
        struct N { u32 f; int up; }; std::vector<N> t; t.reserve(2 * n); std::vector<std::pair<u32, int>> h; auto more = [](const std::pair<u32, int>& a, const std::pair<u32, int>& b) { return a.first > b.first || (a.first == b.first && a.second > b.second); }; std::vector<int> who;
        for (int i = 0; i < n; i++) if (f[i]) { h.push_back({f[i], (int)t.size()}); t.push_back({f[i], -1}); who.push_back(i); } std::make_heap(h.begin(), h.end(), more);
        while (h.size() > 1) { std::pair<u32, int> a[2]; for (auto& x : a) { std::pop_heap(h.begin(), h.end(), more); x = h.back(); h.pop_back(); } const int k = (int)t.size(); t.push_back({a[0].first + a[1].first, -1}); t[a[0].second].up = t[a[1].second].up = k; h.push_back({t[k].f, k}); std::push_heap(h.begin(), h.end(), more); }
        int top = 0; for (size_t i = 0; i < who.size(); i++) { int d = 0; for (int k = t[i].up; k >= 0; k = t[k].up) d++; len[who[i]] = (u8)std::min(d, 255); top = std::max(top, d); } if (top <= most) return; for (u32& x : f) if (x) x = (x >> 1) + 1;
    }
}
static void codes_of(const std::vector<u8>& len, std::vector<u16>& code) {
    u32 cnt[16] = {}, next[16] = {}; for (u8 l : len) cnt[l]++; cnt[0] = 0; u32 c = 0; for (int i = 1; i < 16; i++) { c = (c + cnt[i - 1]) << 1; next[i] = c; } code.assign(len.size(), 0);
    for (size_t i = 0; i < len.size(); i++) if (len[i]) { u32 v = next[len[i]]++, r = 0; for (int k = 0; k < len[i]; k++) r |= (v >> k & 1) << (len[i] - 1 - k); code[i] = (u16)r; }
}
bool photo_compress(const u8* d, size_t n, std::string& out) {
    static const u16 LB[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258}, DB[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const u8 LX[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0}, DX[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13}, ORDER[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    u8 lc[259]; for (int l = 3, k = 0; l < 259; l++) { while (k < 28 && LB[k + 1] <= l) k++; lc[l] = (u8)k; } auto dcode = [&](u32 x) { int a = 0, b = 29; while (a < b) { const int m = (a + b + 1) / 2; if (DB[m] <= x) a = m; else b = m - 1; } return a; };
    out += "\x78\x9c"; PngBits B{out}; std::vector<int> head(1 << 15, -1), prev(1 << 15, -1); struct S { u16 len, dist; }; std::vector<S> sym; sym.reserve(1 << 16); size_t at = 0;
    auto hash = [&](size_t i) { return ((u32)d[i] * 0x9e37u ^ (u32)d[i + 1] * 0x79b9u << 3 ^ (u32)d[i + 2] * 0x7f4au << 5) >> 4 & 0x7fff; }; auto enter = [&](size_t i) { if (i + 2 < n) { const u32 h = hash(i); prev[i & 0x7fff] = head[h]; head[h] = (int)i; } };
    do {
        sym.clear(); while (at < n && sym.size() < 60000) {
            int best = 0, dist = 0; if (at + 3 <= n) { const int most = (int)std::min<size_t>(258, n - at); int k = head[hash(at)]; for (int tries = 0; k >= 0 && at - k <= 32767 && tries < 12; tries++) { if (!best || d[k + best] == d[at + best]) { int l = 0; while (l < most && d[k + l] == d[at + l]) l++; if (l > best) { best = l; dist = (int)(at - k); if (l == most) break; } } const int q = prev[k & 0x7fff]; if (q >= k) break; k = q; } }
            if (best >= 4 || (best == 3 && dist < 4096)) { sym.push_back({(u16)best, (u16)dist}); for (int i = 0; i < best; i++) enter(at++); } else { sym.push_back({d[at], 0}); enter(at++); }
        }
        std::vector<u32> fl(286, 0), fd(30, 0); fl[256] = 1; for (const S& s : sym) if (s.dist) { fl[257 + lc[s.len]]++; fd[dcode(s.dist)]++; } else fl[s.len]++;
        std::vector<u8> ll, dl; code_lengths(fl, ll, 15); code_lengths(fd, dl, 15); std::vector<u16> lcode, dcode_; codes_of(ll, lcode); codes_of(dl, dcode_); std::vector<u8> all(ll); all.insert(all.end(), dl.begin(), dl.end());
        std::vector<std::pair<u8, u8>> run; for (size_t i = 0; i < all.size();) { size_t j = i; while (j < all.size() && all[j] == all[i]) j++; size_t k = j - i; if (all[i] == 0) { while (k >= 11) { const size_t t = std::min<size_t>(138, k); run.push_back({18, (u8)(t - 11)}); k -= t; } if (k >= 3) { run.push_back({17, (u8)(k - 3)}); k = 0; } } else { run.push_back({all[i], 0}); k--; while (k >= 3) { const size_t t = std::min<size_t>(6, k); run.push_back({16, (u8)(t - 3)}); k -= t; } } while (k--) run.push_back({all[i], 0}); i = j; }
        std::vector<u32> fc(19, 0); for (auto& r : run) fc[r.first]++; std::vector<u8> cl; code_lengths(fc, cl, 7); std::vector<u16> cc; codes_of(cl, cc); int nc = 19; while (nc > 4 && !cl[ORDER[nc - 1]]) nc--;
        B.put(at >= n, 1); B.put(2, 2); B.put(286 - 257, 5); B.put(30 - 1, 5); B.put(nc - 4, 4); for (int i = 0; i < nc; i++) B.put(cl[ORDER[i]], 3); for (auto& r : run) { B.put(cc[r.first], cl[r.first]); if (r.first >= 16) B.put(r.second, r.first == 16 ? 2 : r.first == 17 ? 3 : 7); }
        for (const S& s : sym) if (s.dist) { const int a = lc[s.len], b = dcode(s.dist); B.put(lcode[257 + a], ll[257 + a]); B.put(s.len - LB[a], LX[a]); B.put(dcode_[b], dl[b]); B.put(s.dist - DB[b], DX[b]); } else B.put(lcode[s.len], ll[s.len]);
        B.put(lcode[256], ll[256]);
    } while (at < n);
    B.end(); u32 a = 1, b = 0; for (size_t i = 0; i < n;) { const size_t e = std::min(n, i + 3800); for (; i < e; i++) { a += d[i]; b += a; } a %= 65521; b %= 65521; } const u32 ad = b << 16 | a; for (int i = 3; i >= 0; i--) out += (char)(ad >> (8 * i)); return true;
}
static bool write_packed(const std::string& path, const std::vector<u32>& px, int w, int h) {
    const size_t row = (size_t)w * 3; std::vector<u8> raw((row + 1) * h), was(row), now(row), f[5]; for (auto& x : f) x.resize(row);
    for (int y = 0; y < h; y++) {                          // the filter of each line: the one that leaves the least
        for (int x = 0; x < w; x++) { const u32 c = px[(size_t)y * w + x]; now[x * 3] = (u8)c; now[x * 3 + 1] = (u8)(c >> 8); now[x * 3 + 2] = (u8)(c >> 16); }
        u64 sum[5] = {}; for (size_t i = 0; i < row; i++) { const int l = i >= 3 ? now[i - 3] : 0, u = was[i], k = i >= 3 ? was[i - 3] : 0, v = now[i], p = l + u - k, pa = std::abs(p - l), pb = std::abs(p - u), pc = std::abs(p - k), q = pa <= pb && pa <= pc ? l : pb <= pc ? u : k; const u8 r[5] = {(u8)v, (u8)(v - l), (u8)(v - u), (u8)(v - (l + u) / 2), (u8)(v - q)}; for (int t = 1; t < 5; t++) { f[t][i] = r[t]; sum[t] += std::abs((int)(s8)r[t]); } }
        int best = 1; for (int t = 2; t < 5; t++) if (sum[t] < sum[best]) best = t; raw[(row + 1) * y] = (u8)best; std::memcpy(&raw[(row + 1) * y + 1], f[best].data(), row); was.swap(now);
    }
    std::string z; z.reserve(raw.size() / 2); photo_compress(raw.data(), raw.size(), z); u32 T[256]; for (u32 i = 0; i < 256; i++) { u32 k = i; for (int j = 0; j < 8; j++) k = k & 1 ? 0xedb88320u ^ k >> 1 : k >> 1; T[i] = k; }
    FILE* o = std::fopen(path.c_str(), "wb"); if (!o) return false; auto be = [](u32 v, u8* b) { for (int i = 0; i < 4; i++) b[i] = (u8)(v >> (24 - 8 * i)); };
    auto chunk = [&](const char* type, const void* d, size_t n) { u8 b[4]; be((u32)n, b); std::fwrite(b, 1, 4, o); std::fwrite(type, 1, 4, o); if (n) std::fwrite(d, 1, n, o); u32 c = ~0u; for (int i = 0; i < 4; i++) c = T[(c ^ (u8)type[i]) & 255] ^ c >> 8; for (size_t i = 0; i < n; i++) c = T[(c ^ ((const u8*)d)[i]) & 255] ^ c >> 8; be(~c, b); std::fwrite(b, 1, 4, o); };
    std::fwrite("\x89PNG\r\n\x1a\n", 1, 8, o); u8 ih[13] = {}; be((u32)w, ih); be((u32)h, ih + 4); ih[8] = 8; ih[9] = 2; chunk("IHDR", ih, 13); const u8 srgb = 0; chunk("sRGB", &srgb, 1); chunk("IDAT", z.data(), z.size()); chunk("IEND", nullptr, 0); const bool good = !std::ferror(o); return std::fclose(o) == 0 && good;
}
// The game draws more dots across than a 16:9 picture has: Lanczos 2 in both directions, as for the other screenshots (gs.cpp)
static void resize(std::vector<u32>& px, int w, int h, int W, int H) {
    auto weights = [](int n, int m, std::vector<int>& at, std::vector<float>& wt, int& taps) {
        const double k = std::max(1.0, (double)n / m); taps = (int)std::ceil(2 * k) * 2 + 1; at.resize(m); wt.assign((size_t)m * taps, 0);
        for (int i = 0; i < m; i++) { const double c = (i + .5) * n / m - .5; at[i] = (int)std::floor(c) - taps / 2; double sum = 0; for (int t = 0; t < taps; t++) { const double x = (at[i] + t - c) / k, p = x * 3.14159265358979; const double v = std::fabs(x) < 1e-6 ? 1 : std::fabs(x) >= 2 ? 0 : std::sin(p) * std::sin(p / 2) / (p * p / 2); wt[(size_t)i * taps + t] = (float)v; sum += v; } for (int t = 0; t < taps; t++) wt[(size_t)i * taps + t] /= (float)sum; }
    };
    std::vector<int> ax, ay; std::vector<float> wx, wy; int tx, ty; weights(w, W, ax, wx, tx); weights(h, H, ay, wy, ty); std::vector<u32> out((size_t)W * H);
    std::vector<std::vector<float>> line(ty); std::vector<int> has(ty, -1); auto across = [&](int y) -> const float* { const int s = y % ty; std::vector<float>& L = line[s]; if (has[s] != y || L.empty()) { has[s] = y; L.assign((size_t)W * 3, 0); const u32* p = &px[(size_t)y * w]; for (int x = 0; x < W; x++) for (int t = 0; t < tx; t++) { const u32 c = p[std::clamp(ax[x] + t, 0, w - 1)]; const float k = wx[(size_t)x * tx + t]; L[x * 3] += k * (c & 255); L[x * 3 + 1] += k * (c >> 8 & 255); L[x * 3 + 2] += k * (c >> 16 & 255); } } return L.data(); };
    std::vector<float> sum((size_t)W * 3); for (int y = 0; y < H; y++) {
        std::fill(sum.begin(), sum.end(), 0.f); for (int t = 0; t < ty; t++) { const float k = wy[(size_t)y * ty + t]; if (k == 0) continue; const float* L = across(std::clamp(ay[y] + t, 0, h - 1)); for (int i = 0; i < W * 3; i++) sum[i] += k * L[i]; }
        for (int x = 0; x < W; x++) { u32 o = 0xff000000u; for (int c = 0; c < 3; c++) o |= (u32)std::clamp(sum[x * 3 + c] + .5f, 0.f, 255.f) << (8 * c); out[(size_t)y * W + x] = o; }
    }
    px.swap(out);
}
bool photo_write(std::vector<u32>&& px, int w, int h, int W, int H, const std::string& path) {
    static std::atomic<bool> busy{false}; if (w < 8 || h < 8 || W < 8 || H < 8 || px.size() < (size_t)w * h || busy.exchange(true)) return false;
    auto job = std::make_shared<std::vector<u32>>(std::move(px)); auto run = [job, w, h, W, H, path] { bool good = false; try { if (W != w || H != h) resize(*job, w, h, W, H); good = write_packed(path, *job, W, H); } catch (const std::bad_alloc&) {} if (!good) { extern void ui_message(const char*); ui_message("The picture could not be saved"); } rlog("photo", "%s %d x %d: %s", path.c_str(), W, H, good ? "saved" : "could not be written"); busy = false; };
    try { std::thread(run).detach(); } catch (...) { run(); } return true;
}
