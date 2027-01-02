// The pictures of the buttons (pad_icons.h)
#define IC_DATA
#include "pad_icons.h"
#include "settings.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>

int control_style_ic(int ic); std::string key_label_of(int key);      // control_style.cpp; frontend.cpp (SDL's names)
static std::atomic<int> s_pics{PIC_PS}; static std::atomic<unsigned> s_serial{1}; static std::atomic<bool> s_menus{false};
static std::mutex s_mx; static int s_keys[BIND_COUNT]; static bool s_have = false;                              // the keys as they were at the last look (other threads draw)
int pad_pics() { return s_pics; }
unsigned pad_pics_serial() { return s_serial; }
void pad_pics_tick(bool pad_used, int kind, bool menus) {
    static const float once = ui_cap(1, FONT_HEAVY); (void)once;      // (the letters are laid out before other threads want them)
    const int n = g_settings.button_icons, p = n == 1 ? PIC_PS : n == 2 ? PIC_XBOX : n == 3 ? PIC_KEYS : pad_used ? kind : PIC_KEYS; bool now = false;
    { std::lock_guard<std::mutex> lk(s_mx); if (!s_have || std::memcmp(s_keys, g_settings.key, sizeof s_keys)) { std::memcpy(s_keys, g_settings.key, sizeof s_keys); s_have = true; now = p == PIC_KEYS; } }
    static int style = -1, back = -1; if (style != g_settings.control_style || back != g_settings.menu_back) { style = g_settings.control_style; back = g_settings.menu_back; now = true; }
    { static int gone = 99; if (menus) gone = 0; else if (++gone < 20) menus = s_menus; }                      // (between two pages there is none for a moment)
    if (menus != s_menus) { s_menus = menus; now |= p == PIC_KEYS || control_style_ic(IC_L1) != IC_L1; } if (p != s_pics) { s_pics = p; now = true; } if (now) s_serial++;
}

// ---- outlines
struct Pic { const short* p = nullptr; float w = 1; };
static const Pic& of(bool xbox, int ic) {
    static Pic t[2][IC_COUNT]; static std::once_flag once; std::call_once(once, [] { for (int s = 0; s < 2; s++) { const short* p = s ? kIconsX : kIcons; for (int i = 0; i < IC_COUNT; i++) { t[s][i] = {p + 1, p[0] / 1000.f}; int n = p[1]; p += 2; while (n--) p += 1 + 2 * p[0]; } } });
    return t[xbox][ic >= 0 && ic < IC_COUNT ? ic : 0];
}
float pad_pic_width(int set, int ic, float h) { return of(set == PIC_XBOX, ic).w * h; }
static float area(const short* p, int n) { float a = 0; for (int i = 0; i < n; i++) { const short *u = p + 2 * i, *v = p + 2 * ((i + 1) % n); a += (float)u[0] * v[1] - (float)v[0] * u[1]; } return a; }
static void draw(UiMask& m, const Pic& q, float x, float y, float h, float ax, float ay, bool whole) {
    const short* p = q.p; int n = *p++; float top = 0; { const short* r = p; for (int i = 0; i < n; i++) { const float a = area(r + 1, r[0]); if (std::fabs(a) > std::fabs(top)) top = a; r += 1 + 2 * r[0]; } }
    std::vector<float> v; while (n--) { const int k = *p++; if (!whole || area(p, k) * top > 0) { v.resize(2 * k); for (int i = 0; i < k; i++) { v[2 * i] = (x + p[2 * i] * h / 1000) * ax; v[2 * i + 1] = (y + p[2 * i + 1] * h / 1000) * ay; } m.poly(v); } p += 2 * k; }
}

void pad_pic_of(UiMask& m, int set, int ic, float x, float y, float h) { draw(m, of(set == PIC_XBOX, ic), x, y, h, 1, 1, false); }

// ---- keys
std::string pad_key_label(int key) { return key_label_of(key); }
std::string pad_square_word() {                                                                                  // what Square is called in a sentence, as things are now ("": Square)
    if (s_pics == PIC_XBOX) return "X"; if (s_pics != PIC_KEYS) return ""; const std::string l = pad_key_label(pad_key_of(IC_SQUARE)); return l == "<" ? "Left Arrow" : l == ">" ? "Right Arrow" : l == "^" ? "Up Arrow" : l == "v" ? "Down Arrow" : l;
}
static bool arrow(const std::string& l) { return l.size() == 1 && std::strchr("<>^v", l[0]); }
static bool mouse(const std::string& l) { return l.rfind("Mouse ", 0) == 0; }
static float letters(const std::string& l) { return l.size() == 1 ? .74f : .60f; }                                // their em, by the key's height
float pad_key_aspect(const std::string& l) { return arrow(l) ? 1 : mouse(l) ? .74f : std::max(1.f, ui_text_width(l, 100 * letters(l), FONT_HEAVY) / 100 + (l.size() == 1 ? .3f : .5f)); }
static void put(UiMask& m, std::vector<float> v, float ax, float ay, float turn) {                                // turn: 1 solid, -1 a hole
    float a = 0; const size_t n = v.size() / 2; for (size_t i = 0; i < n; i++) { const float *u = &v[2 * i], *w = &v[2 * ((i + 1) % n)]; a += u[0] * w[1] - w[0] * u[1]; }
    if (a * turn < 0) for (size_t i = 0; i < n / 2; i++) { std::swap(v[2 * i], v[2 * (n - 1 - i)]); std::swap(v[2 * i + 1], v[2 * (n - 1 - i) + 1]); } for (size_t i = 0; i < n; i++) { v[2 * i] *= ax; v[2 * i + 1] *= ay; } m.poly(v);
}
static std::vector<float> rounded(float x, float y, float w, float h, float r0, float r1) {                       // r0: its upper corners, r1: the lower ones
    std::vector<float> o; const float c[4][4] = {{x + w - r0, y + r0, -1, r0}, {x + w - r1, y + h - r1, 0, r1}, {x + r1, y + h - r1, 1, r1}, {x + r0, y + r0, 2, r0}};
    for (auto& e : c) for (int i = 0; i <= 10; i++) { const float t = (e[2] + i / 10.f) * 1.5707963f; o.push_back(e[0] + e[3] * std::cos(t)); o.push_back(e[1] + e[3] * std::sin(t)); } return o;
}
void pad_box(UiMask& m, float x, float y, float w, float h, float r) { put(m, rounded(x, y, w, h, r, r), 1, 1, 1); }
void pad_key_cap(UiMask& m, const std::string& l, float x, float y, float w, float h, float ax, float ay, bool whole) {
    const float as = pad_key_aspect(l), H = std::min(h, w / as), W = H * as; x += (w - W) / 2; y += (h - H) / 2;
    if (mouse(l)) {                                                                                              // a mouse from above, the button that counts left out
        put(m, rounded(x, y, W, H, W * .46f, W * .5f), ax, ay, 1); if (whole) return; const float g = H * .035f, y1 = y + H * .42f; const int n = std::atoi(l.c_str() + 6);
        put(m, rounded(x + W * .06f, y1, W * .88f, 2 * g, g * .9f, g * .9f), ax, ay, -1); if (n == 1 || n == 2) put(m, n == 1 ? rounded(x + W * .10f, y + H * .10f, W * .30f, H * .27f, W * .12f, W * .04f) : rounded(x + W * .60f, y + H * .10f, W * .30f, H * .27f, W * .12f, W * .04f), ax, ay, -1);
        else if (n == 3) put(m, rounded(x + W * .40f, y + H * .10f, W * .20f, H * .27f, W * .1f, W * .1f), ax, ay, -1); else ui_outline(m, std::to_string(n), H * .5f, x + W / 2 - ui_text_width(std::to_string(n), H * .5f, FONT_HEAVY) / 2, y + H * .84f, ax, ay, FONT_HEAVY, true); return;
    }
    put(m, rounded(x, y, W, H, H * .22f, H * .22f), ax, ay, 1); if (whole) return;
    if (arrow(l)) {
        const float cx = x + W / 2, cy = y + H / 2, k = H * .27f; static const float A[14] = {0, -1, .95f, -.02f, .30f, -.02f, .30f, 1, -.30f, 1, -.30f, -.02f, -.95f, -.02f}; std::vector<float> v;      // up
        for (int i = 0; i < 7; i++) { const float u = A[2 * i], w2 = A[2 * i + 1]; const float px = l[0] == '^' ? u : l[0] == 'v' ? -u : l[0] == '>' ? -w2 : w2, py = l[0] == '^' ? w2 : l[0] == 'v' ? -w2 : l[0] == '>' ? u : -u; v.push_back(cx + px * k); v.push_back(cy + py * k); }
        put(m, v, ax, ay, -1); return;
    }
    const float em = H * letters(l), cap = ui_cap(em, FONT_HEAVY); ui_outline(m, l, em, x + (W - ui_text_width(l, em, FONT_HEAVY)) / 2, y + (H + cap) / 2, ax, ay, FONT_HEAVY, true);
}
static int bound(int bind) { std::lock_guard<std::mutex> lk(s_mx); return s_have ? s_keys[bind] : g_settings.key[bind]; }
static bool taken(int key) { for (int i = 0; i < BIND_COUNT; i++) if (bound(i) == key) return true; return false; }
static int bind_of(int ic) { static const signed char t[IC_COUNT] = {BIND_CROSS, BIND_CIRCLE, BIND_SQUARE, BIND_TRIANGLE, BIND_L1, BIND_R1, -1, -1, BIND_START, BIND_SELECT, BIND_L2, BIND_R2, BIND_L3, BIND_R3, BIND_UP, BIND_DOWN, BIND_LEFT, BIND_RIGHT, -1, -1, BIND_RS_UP, BIND_RS_DOWN, BIND_RS_LEFT, BIND_RS_RIGHT, BIND_LS_UP, BIND_LS_DOWN, BIND_LS_LEFT, BIND_LS_RIGHT, -1}; return ic >= 0 && ic < IC_COUNT ? t[ic] : -1; }
int pad_key_of(int ic) {
    const int b = bind_of(ic); if (b < 0) return 0;
    if (s_menus) { if (ic == IC_CROSS && !taken(40)) return 40; if (ic == (g_settings.menu_back ? IC_TRIANGLE : IC_CIRCLE)) return 41; }            // in the menus: Enter and Esc (poll_input)
    return bound(b);
}
static int group(int ic, int* k) {                                                                               // several keys for one picture: how many, and which
    static const int L[4] = {BIND_LS_UP, BIND_LS_LEFT, BIND_LS_DOWN, BIND_LS_RIGHT}, R[4] = {BIND_RS_UP, BIND_RS_LEFT, BIND_RS_DOWN, BIND_RS_RIGHT}, D[4] = {BIND_UP, BIND_LEFT, BIND_DOWN, BIND_RIGHT}; const int* s = ic == IC_LSTICK ? L : ic == IC_RSTICK ? R : ic == IC_DPAD ? D : nullptr;
    if (s) { for (int i = 0; i < 4; i++) k[i] = bound(s[i]); return 4; } if (ic == IC_DPAD_LR) { k[0] = bound(BIND_LEFT); k[1] = bound(BIND_RIGHT); return 2; } if (ic == IC_DPAD_UD) { k[0] = bound(BIND_UP); k[1] = bound(BIND_DOWN); return 2; } return 0;
}
static const float GAP = .10f;
float pad_pic_aspect(int ic) {
    if (s_pics != PIC_KEYS) return of(s_pics == PIC_XBOX, ic).w; int k[4]; const int n = group(ic, k); if (n == 4) return (3 + 2 * GAP) / (2 + GAP); if (n == 2) return 2 + GAP; return pad_key_aspect(pad_key_label(pad_key_of(ic)));
}
void pad_pic(UiMask& m, int ic, float x, float y, float w, float h, float ax, float ay, bool whole) {
    const float as = pad_pic_aspect(ic), H = std::min(h, w / as), W = H * as; x += (w - W) / 2; y += (h - H) / 2; if (s_pics != PIC_KEYS) { draw(m, of(s_pics == PIC_XBOX, ic), x, y, H, ax, ay, whole); return; }
    int k[4]; const int n = group(ic, k); if (!n) { pad_key_cap(m, pad_key_label(pad_key_of(ic)), x, y, W, H, ax, ay, whole); return; }
    const float s = n == 4 ? H / (2 + GAP) : H, d = s * (1 + GAP); auto name = [&](int i) { std::string l = pad_key_label(k[i]); return l.rfind("Num ", 0) == 0 ? l.substr(4) : l; }; for (int i = 0; i < n; i++) pad_key_cap(m, name(i), n == 4 ? (i ? x + (i - 1) * d : x + d) : x + i * d, n == 4 && i ? y + d : y, s, s, ax, ay, whole);
}

// ---- the mod's pictures with buttons in them (the names of the textures are what the game's own look like, and stay). Where the button is, in parts of the picture; col: its colour; under: 0 it stands on
// nothing, 1 on nothing with something dark behind it (they lie on grass and dirt), 2 on what is beside it at the right
namespace { struct Spot { uint64_t hash; int ic; float x, y, w, h; uint32_t col, under; float flat = 1; }; }      // flat: the picture is shown so much wider than it is high
static const uint32_t W_ = 0xffffff, Y_ = 0x24c0ff;                                                              // (0xBBGGRR)
static const std::vector<Spot>& spots() {
    static const std::vector<Spot> s = [] {
        std::vector<Spot> v; auto full = [&](uint64_t h, int ic, uint32_t c, uint32_t u) { v.push_back({h, ic, .035f, .035f, .93f, .93f, c, u}); };
        full(0x6e5d196c910ba720, IC_LSTICK, W_, 0); full(0xc989f41549631d89, IC_RSTICK, W_, 0); full(0xf1af5751a092571f, IC_L1, Y_, 0); full(0xeac2462c28603d4d, IC_R1, Y_, 0); full(0x2c610811aded7770, IC_L2, Y_, 0); full(0xfbcc5c47f6eaf56a, IC_R2, Y_, 0);
        full(0x8b82ad3fabb3209f, IC_CREATE, W_, 0); full(0xcb9653270bc5f671, IC_OPTIONS, W_, 0); full(0xd521edad11b36761, IC_LSTICK, W_, 0); full(0x3b44292451791767, IC_RSTICK, W_, 0); full(0xa1db598f49e74110, IC_LSTICK, Y_, 0); full(0x797e0efcd9ca2707, IC_RSTICK, Y_, 0);
        full(0x732081470016fa57, IC_CROSS, W_, 1); full(0x29e333349765d9d4, IC_CIRCLE, W_, 1); full(0xc4c4f617153be98f, IC_SQUARE, W_, 1); full(0x8b09bf4cb92a9bd9, IC_TRIANGLE, W_, 1); full(0xd8a96e66cb457984, IC_L1, W_, 1); full(0xa6c8ca844749c810, IC_R1, W_, 1); full(0x95fb1b7315bcdb50, IC_L2, W_, 0); full(0xc601add43df9d2d7, IC_R2, W_, 0);
        full(0xc335bf53a7518afe, IC_L3, W_, 0); full(0x1688af566b6976c8, IC_R3, W_, 0); full(0x386103adfc5bb052, IC_RSTICK_U, W_, 0); full(0x15bb559fab53948b, IC_RSTICK_D, W_, 0); full(0x0c7038b3ce4d85fc, IC_RSTICK_L, W_, 0); full(0x75ed095574289f9a, IC_RSTICK_R, W_, 0);
        full(0x7007a21a53a1104b, IC_UP, W_, 0); full(0x4d0bbb5e63c363db, IC_DOWN, W_, 0); full(0x352e32f77766a6d6, IC_LEFT, W_, 0); full(0x3da2ea6cc14b8da6, IC_RIGHT, W_, 0); full(0xb8c9e21d3e4b300f, IC_LSTICK_U, W_, 0); full(0x6e20ebf865039f1d, IC_LSTICK_D, W_, 0); full(0x540a8d329d4b92d1, IC_LSTICK_L, W_, 0); full(0x430e175af53cbc53, IC_LSTICK_R, W_, 0);
        const uint64_t P[5] = {0xa967600b99286d84, 0xec9df278da286d84, 0x1b9abeb41f286d84, 0xb33dff0386286d84, 0xbadb4cbda470e177}; const int Q[5] = {IC_CROSS, IC_CIRCLE, IC_SQUARE, IC_TRIANGLE, IC_R1}; for (int i = 0; i < 5; i++) v.push_back({P[i], Q[i], 0, .11f, 1, .78f, W_, 0, 88.f / 64});
        // the bar of the replay (tools/espn/pages_ig.py: replay_pics): in pixels of its pictures there
        auto at = [&](uint64_t h, int ic, float W, float H, float x, float y, float d) { v.push_back({h, ic, (x - d * .62f) / W, (y - d / 2) / H, d * 1.24f / W, d / H, W_, 0, W / H}); };
        const int T[5] = {IC_SQUARE, IC_L1, IC_CROSS, IC_R1, IC_CIRCLE}; for (int i = 0; i < 5; i++) at(0x227a1292b33129a7, T[i], 900, 146, 44 + 184.f * i, 104, 42); at(0x9c6fd01205211c49, IC_DPAD, 520, 64, 24, 32, 40); at(0x9c6fd01205211c49, IC_LSTICK, 520, 64, 182, 32, 40); at(0x9c6fd01205211c49, IC_RSTICK, 520, 64, 364, 32, 40);
        at(0x1f2d3a10ba450544, IC_TRIANGLE, 640, 64, 24, 32, 38); at(0x1f2d3a10ba450544, IC_R2, 640, 64, 226, 32, 38); at(0x1f2d3a10ba450544, IC_OPTIONS, 640, 64, 394, 32, 38);
        v.push_back({0xa09877e3a6a37150, IC_L3, 7 / 186.f, 5 / 42.75f, 46 / 186.f, 33 / 42.75f, W_, 2, 186 / 42.75f}); v.push_back({0x66cdb372d4b88281, IC_L1, 11 / 186.f, 8 / 42.75f, 42 / 186.f, 27 / 42.75f, W_, 2, 186 / 42.75f});
        return v; }();
    return s;
}
int pad_pic_ic(uint64_t hash, bool& lit) { for (const Spot& s : spots()) if (s.hash == hash) { lit = s.col == Y_; return s.ic; } return -1; }
static const char* pad_picture(uint64_t h) { return h == 0x84dfd4392ffa873a ? "gpad" : h == 0x018bbe9d28997a38 ? "gpdx" : h == 0xecdcee32ef3f6230 ? "gpco" : h == 0xa1cf662325f6ad47 ? "gpa2" : nullptr; }
std::string pad_pic_file(uint64_t hash, const std::string& file) {
    const char* n = s_pics == PIC_PS ? nullptr : pad_picture(hash); if (!n) return file; const size_t c = file.rfind("/replace/"); if (c == std::string::npos) return file;
    const std::string f = file.substr(0, c) + "/buttons/" + (s_pics == PIC_XBOX ? "xbox_" : "keys_") + n + ".png"; if (FILE* q = std::fopen(f.c_str(), "rb")) { std::fclose(q); return f; } return file;
}
const std::vector<uint64_t>& pad_pic_textures() { static const std::vector<uint64_t> v = [] { std::vector<uint64_t> o; for (const Spot& s : spots()) if (std::find(o.begin(), o.end(), s.hash) == o.end()) o.push_back(s.hash); for (uint64_t h : {0x84dfd4392ffa873aull, 0x018bbe9d28997a38ull, 0xecdcee32ef3f6230ull, 0xa1cf662325f6ad47ull}) o.push_back(h); return o; }(); return v; }
bool pad_pic_patch(uint64_t hash, std::vector<uint32_t>& px, int w, int h) {
    bool any = false; const bool field = !s_menus; if (s_pics == PIC_PS && (!field || control_style_ic(IC_L1) == IC_L1)) return false;      // (in the menus L1 is L1, whatever the control style does on the field)
    for (const Spot& s : spots()) if (s.hash == hash) {
        const int ic = field && (s.hash == 0x66cdb372d4b88281 || s.hash == 0xd8a96e66cb457984) ? control_style_ic(s.ic) : s.ic; if (s_pics == PIC_PS && ic == s.ic) continue; any = true; const int x0 = (int)std::lround(s.x * w), y0 = (int)std::lround(s.y * h), x1 = (int)std::lround((s.x + s.w) * w), y1 = (int)std::lround((s.y + s.h) * h); const bool all = s.w > .9f; std::vector<uint32_t> side; if (s.under == 2) for (int y = 0; y < h; y++) side.push_back(px[(size_t)y * w + std::min(w - 1, x1 + 1)]);
        for (int y = all ? 0 : y0; y < (all ? h : y1); y++) for (int x = all ? 0 : x0; x < (all ? w : x1); x++) px[(size_t)y * w + x] = s.under == 2 ? side[y] : s.col;
        const float ay = h / 100.f, ax = w / 100.f / s.flat, bw = s.w * 100 * s.flat, bh = s.h * 100; std::vector<uint8_t> c, d; { UiMask m(w, h); pad_pic(m, ic, s.x * 100 * s.flat, s.y * 100, bw, bh, ax, ay); m.finish(c); }
        if (s.under == 1) { UiMask m(w, h); const float g = 5.5f; pad_pic(m, ic, s.x * 100 * s.flat + g, s.y * 100 + g, bw - 2 * g, bh - 2 * g, ax, ay); m.finish(c); UiMask b(w, h); pad_pic(b, ic, s.x * 100 * s.flat, s.y * 100, bw, bh, ax, ay, true); b.finish(d); }
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { const size_t i = (size_t)y * w + x; const int a = c[i], b = d.empty() ? 0 : d[i]; if (!a && !b) continue; if (s.under == 2) { uint32_t o = px[i] & 0xff000000u; for (int k = 0; k < 24; k += 8) o |= (((px[i] >> k & 255) * (255 - a) + (s.col >> k & 255) * a + 127) / 255) << k; px[i] = o; }
            else if (b) { const int t = std::max(a, b); uint32_t o = (uint32_t)t << 24; static const uint32_t DK = 0x0c0907; for (int k = 0; k < 24; k += 8) o |= (((DK >> k & 255) * (t - a) + (s.col >> k & 255) * a) / std::max(1, t)) << k; px[i] = o; } else px[i] = (uint32_t)a << 24 | s.col; }
    }
    return any;
}
