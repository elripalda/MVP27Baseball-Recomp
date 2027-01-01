#include "broadcast.h"
#include "pci_shapes.h"
#include "school_names.h"
#include "pad.h"
#include "ui.h"
#include "pad_icons.h"
#include "sb_cells.h"
#include "gs_gpu.h"
#include "settings.h"
#include "soundtrack.h"
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <initializer_list>
#include <cerrno>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
BcGame g_bc; static BcGame s_new; static bool s_fresh = false; static std::mutex s_mx;
void dt_post(std::function<void()> f);                               // gs_dma.cpp: in its turn among what is drawn
void bc_publish(const BcGame& g) { auto p = std::make_shared<BcGame>(g); dt_post([p] { std::lock_guard<std::mutex> l(s_mx); s_new = std::move(*p); s_fresh = true; }); }
bool png_load(const std::string& path, std::vector<uint32_t>& rgba, int& w, int& h);
struct BcPic { std::vector<uint32_t> px; int w = 0, h = 0; };
static std::map<std::string, BcPic> s_pic;                             // the kit's pictures: teams/bc_<name>.png
static const BcPic& pic(const std::string& path) { static std::mutex mx; std::lock_guard<std::mutex> l(mx); BcPic& p = s_pic[path]; if (!p.w && p.h == 0) { p.h = -1; int w, h; std::vector<uint32_t> v; if (!path.empty() && png_load(path, v, w, h)) { p.px.swap(v); p.w = w; p.h = h; }
        else if (path.find("/bc_sb") != std::string::npos) { static std::map<std::string, int> tries; const int n = ++tries[path]; if (n < 4) p.h = 0; fprintf(stderr, "[art] can't read %s (try %d): %s\n", path.c_str(), n, std::strerror(errno)); } } return p; }      // (the menus' own pictures are always there: what went wrong once is tried again)
static std::string s_dir;
static const BcPic& small_logo(const std::string& path) {                // a school's logo for the ticker: a third of its size, so that hundreds of them take no memory worth speaking of
    static std::mutex mx; static std::map<std::string, BcPic> made; std::lock_guard<std::mutex> l(mx); BcPic& p = made[path]; if (p.w || p.h) return p; p.h = -1; int w, h; std::vector<uint32_t> v; if (path.empty() || !png_load(path, v, w, h) || w < 3 || h < 3) return p;
    const int k = std::max(1, w / 170), W = w / k, H = h / k; p.px.resize((size_t)W * H);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { uint32_t s[4] = {}; for (int j = 0; j < k; j++) for (int i = 0; i < k; i++) { const uint32_t q = v[(size_t)(y * k + j) * w + x * k + i], a = q >> 24; s[3] += a; for (int c = 0; c < 3; c++) s[c] += (q >> (8 * c) & 255) * a; } uint32_t o = s[3] / (k * k) << 24; if (s[3]) for (int c = 0; c < 3; c++) o |= std::min(255u, s[c] / s[3]) << (8 * c); p.px[(size_t)y * W + x] = o; }
    p.w = W; p.h = H; return p;
}
static const BcPic& kit(const char* n) { return pic(s_dir + "bc_" + n + ".png"); }
// ---------------------------------------------------------------- letters
struct BcGlyph { float adv = 0, x0 = 0, x1 = 0; std::vector<std::vector<float>> c; };
struct BcFace { float em = 1000; std::unordered_map<uint32_t, BcGlyph> g; std::unordered_map<uint32_t, float> k; };
static std::map<std::string, BcFace> s_face;
static void cl_load(const std::string& dir); static void sb_front_load(const std::string& dir); static void sb_names_load(const std::string& dir); static void sb_words_load(const std::string& dir);
bool bc_load(const std::string& dir) {
    FILE* f = fopen((dir + "faces.bin").c_str(), "rb"); if (!f) return false; s_face.clear();                 // (another mod's folder without them leaves the ones that are there: the disc mod's came last and took them away)
    auto u = [&] { uint32_t v = 0; if (fread(&v, 4, 1, f) != 1) v = 0; return v; }; auto r = [&] { float v = 0; if (fread(&v, 4, 1, f) != 1) v = 0; return v; };
    bool ok = u() == 0x31464342;                                    // "BCF1"
    for (uint32_t n = ok ? u() : 0; n-- && ok;) {
        char name[16] = {}; ok = fread(name, 1, 16, f) == 16; name[15] = 0; BcFace& F = s_face[name]; F.em = r();
        for (uint32_t i = u(); i-- && ok;) {
            BcGlyph& G = F.g[u()]; G.adv = r(); G.x0 = 1e9f; G.x1 = -1e9f; const uint32_t m = u(); if (m > 400) { ok = false; break; }
            for (uint32_t k = 0; k < m && ok; k++) {
                const uint32_t q = u(); if (q > 20000) { ok = false; break; }
                std::vector<int16_t> p(q * 2); ok = fread(p.data(), 4, q, f) == q; G.c.emplace_back(p.begin(), p.end());
                for (uint32_t j = 0; j < q; j++) { G.x0 = std::min(G.x0, (float)p[2 * j]); G.x1 = std::max(G.x1, (float)p[2 * j]); }
            }
        }
        for (uint32_t i = u(); i-- && ok;) { const uint32_t a = u(), b = u(); F.k[a << 16 | b] = r(); }
    }
    fclose(f); for (auto& F : s_face) if (auto i = F.second.g.find(0x2013); i != F.second.g.end()) { const BcGlyph d = i->second; F.second.g[0x96] = d; } for (auto& F : s_face) if (auto i = F.second.g.find(0x2022); i != F.second.g.end()) { const BcGlyph d = i->second; F.second.g[0x95] = d; }      // the dash between two numbers, as one byte
    if (!ok) s_face.clear(); else { s_dir = dir; for (const char* n : {"homerun", "wood", "helmet", "balls"}) kit(n); cl_load(dir); sb_front_load(dir); sb_names_load(dir); sb_words_load(dir); } return ok;
}
struct BcFont { const char* face; float size, aspect, track; uint32_t rgb; };           // size: the em, aspect: how wide, track: 1/1000 em between the letters
static const BcFace* face(const char* n) { auto i = s_face.find(n); return i == s_face.end() ? nullptr : &i->second; }
struct BcRun { float w = 0, x0 = 0, x1 = 0; };                       // advance, and from where to where there is ink
static BcRun measure(const BcFont& t, const std::string& s) {
    BcRun r; const BcFace* F = face(t.face); if (!F) return r; const float z = t.size / F->em * t.aspect; float x = 0; bool first = true; uint32_t last = 0;
    for (unsigned char ch : s) {
        auto i = F->g.find(ch); if (i == F->g.end()) continue; auto k = F->k.find(last << 16 | ch); if (last && k != F->k.end()) x += k->second * z; last = ch;
        if (!i->second.c.empty()) { if (first) { r.x0 = x + i->second.x0 * z; first = false; } r.x1 = x + i->second.x1 * z; }
        x += i->second.adv * z + t.track / 1000 * t.size * t.aspect;
    }
    r.w = x; return r;
}
static float ink_of(const BcFont& t, const std::string& s) { const BcRun r = measure(t, s); return r.x1 - r.x0; }
// ---------------------------------------------------------------- the canvas: colours with their share of cover, in pixels of the target
struct BcCanvas {
    int w, h, cx0 = 0, cy0 = 0, cx1 = 1 << 20, cy1 = 1 << 20; float kx, ky, ox, oy; std::vector<float> p;             // c..: only in there is drawn; kx, ky: pixels for one unit of the design; ox, oy: the design's point at the corner
    BcCanvas(float x, float y, float W, float H, float KX, float KY) : w(std::max(1, (int)std::lround(W * KX))), h(std::max(1, (int)std::lround(H * KY))), kx(KX), ky(KY), ox(x), oy(y), p((size_t)w * h * 4, 0.f) {}
    float X(float x) const { return (x - ox) * kx; }
    float Y(float y) const { return (y - oy) * ky; }
    void clip(float x0, float y0, float x1, float y1) { cx0 = (int)std::lround(X(x0)); cy0 = (int)std::lround(Y(y0)); cx1 = (int)std::lround(X(x1)); cy1 = (int)std::lround(Y(y1)); }
    void clip() { cx0 = cy0 = 0; cx1 = cy1 = 1 << 20; }
    void dot(int x, int y, const float* c, float a) { if (x < cx0 || y < cy0 || x >= cx1 || y >= cy1) return; float* d = &p[((size_t)y * w + x) * 4]; for (int i = 0; i < 3; i++) d[i] = c[i] * a + d[i] * (1 - a); d[3] = a + d[3] * (1 - a); }
    // a rectangle whose edges stand on whole pixels. shade(y from 0 to 1) gives its colour. A line keeps its exact width instead: rounded, the same stroke would be 1 pixel here and 2 there
    void rect(float x, float y, float W, float H, const std::function<void(float, float*)>& shade, float a = 1) {
        if (std::min(W * kx, H * ky) < 6) {
            const float X0 = X(x), X1 = X(x + W), Y0 = Y(y), Y1 = Y(y + H); float c[3];
            for (int j = std::max(0, (int)std::floor(Y0)); j < std::min<float>(h, Y1); j++) {
                const float v = std::min(j + 1.f, Y1) - std::max((float)j, Y0); shade(std::min(1.f, std::max(0.f, (j + .5f - Y0) / (Y1 - Y0))), c);
                for (int i = std::max(0, (int)std::floor(X0)); i < std::min<float>(w, X1); i++) if (const float u = std::min(i + 1.f, X1) - std::max((float)i, X0); u > 0 && v > 0) dot(i, j, c, a * u * v);
            }
            return;
        }
        int x0 = (int)std::lround(X(x)), y0 = (int)std::lround(Y(y)), x1 = std::max(x0 + 1, (int)std::lround(X(x + W))), y1 = std::max(y0 + 1, (int)std::lround(Y(y + H))); float c[3];
        for (int j = std::max(0, y0); j < std::min(h, y1); j++) { shade((j + .5f - y0) / (y1 - y0), c); for (int i = std::max(0, x0); i < std::min(w, x1); i++) dot(i, j, c, a); }
    }
    void rect(float x, float y, float W, float H, uint32_t rgb, float a = 1) { const float c[3] = {(rgb >> 16 & 255) / 255.f, (rgb >> 8 & 255) / 255.f, (rgb & 255) / 255.f}; rect(x, y, W, H, [&](float, float* o) { std::memcpy(o, c, 12); }, a); }
    void mask(UiMask& m, int at_x, int at_y, uint32_t rgb, float a = 1) {
        std::vector<uint8_t> v; m.finish(v); const float c[3] = {(rgb >> 16 & 255) / 255.f, (rgb >> 8 & 255) / 255.f, (rgb & 255) / 255.f};
        for (int j = std::max(0, -at_y); j < m.h && j + at_y < h; j++) for (int i = std::max(0, -at_x); i < m.w && i + at_x < w; i++) if (const uint8_t q = v[(size_t)j * m.w + i]) dot(i + at_x, j + at_y, c, a * q / 255);
    }
    void poly(const std::vector<float>& q, uint32_t rgb, float a = 1) {  // x, y pairs of the design
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f; for (size_t i = 0; i < q.size(); i += 2) { x0 = std::min(x0, X(q[i])); x1 = std::max(x1, X(q[i])); y0 = std::min(y0, Y(q[i + 1])); y1 = std::max(y1, Y(q[i + 1])); }
        const int ix = (int)std::floor(x0), iy = (int)std::floor(y0); UiMask m((int)std::ceil(x1) - ix + 1, (int)std::ceil(y1) - iy + 1); std::vector<float> t(q.size());
        for (size_t i = 0; i < q.size(); i += 2) { t[i] = X(q[i]) - ix; t[i + 1] = Y(q[i + 1]) - iy; } m.poly(t); mask(m, ix, iy, rgb, a);
    }
    // a stroke all around, t wide on every side; cut: its corners
    void ring(float x, float y, float W, float H, float t, float cut, uint32_t rgb) {
        const int ix = (int)std::floor(X(x)) - 1, iy = (int)std::floor(Y(y)) - 1; UiMask m((int)std::ceil(W * kx) + 4, (int)std::ceil(H * ky) + 4);
        auto edge = [&](float d, float k, bool back) {
            const float q[8][2] = {{x + d + k, y + d}, {x + W - d - k, y + d}, {x + W - d, y + d + k}, {x + W - d, y + H - d - k}, {x + W - d - k, y + H - d}, {x + d + k, y + H - d}, {x + d, y + H - d - k}, {x + d, y + d + k}}; std::vector<float> o;
            for (int i = 0; i < 8; i++) { const auto& p = q[back ? 7 - i : i]; o.push_back(X(p[0]) - ix); o.push_back(Y(p[1]) - iy); } m.poly(o);
        };
        edge(0, cut, false); edge(t, cut * .6f, true); mask(m, ix, iy, rgb);
    }
    void circle(float cx, float cy, float r, uint32_t rgb) { std::vector<float> q; for (int i = 0; i < 48; i++) { q.push_back(cx + r * std::cos(i * 6.2831853f / 48)); q.push_back(cy + r * std::sin(i * 6.2831853f / 48)); } poly(q, rgb); }
    // a picture, every pixel the mean of what falls on it. tint: a grey one in this colour
    void image(const BcPic& p, float x, float y, float W, float H, float a = 1, const uint32_t* tint = nullptr) {
        if (p.w < 1) return;
        const float X0 = X(x), Y0 = Y(y), fx = p.w / (W * kx), fy = p.h / (H * ky);
        for (int j = std::max(0, (int)std::floor(Y0)); j < h && j < Y0 + H * ky; j++) for (int i = std::max(0, (int)std::floor(X0)); i < w && i < X0 + W * kx; i++) {
            const float u0 = std::max(0.f, (i - X0) * fx), u1 = std::min((float)p.w, (i + 1 - X0) * fx), v0 = std::max(0.f, (j - Y0) * fy), v1 = std::min((float)p.h, (j + 1 - Y0) * fy); float s[4] = {};
            for (int v = (int)v0; v < v1; v++) for (int u = (int)u0; u < u1; u++) { const uint32_t c = p.px[(size_t)std::min(v, p.h - 1) * p.w + std::min(u, p.w - 1)]; const float g = (std::min(u + 1.f, u1) - std::max((float)u, u0)) * (std::min(v + 1.f, v1) - std::max((float)v, v0)) * (c >> 24); s[0] += (c & 255) * g; s[1] += (c >> 8 & 255) * g; s[2] += (c >> 16 & 255) * g; s[3] += g; }
            if (s[3] <= 0) continue; float c[3] = {s[0] / s[3] / 255, s[1] / s[3] / 255, s[2] / s[3] / 255};
            if (tint) for (int k = 0; k < 3; k++) { const float t = (*tint >> (16 - 8 * k) & 255) / 255.f, g = c[k] * 1.55f; c[k] = std::min(1.f, g < 1 ? t * g : t + (1 - t) * (g - 1) * 1.2f); }
            dot(i, j, c, a * std::min(1.f, s[3] / (fx * fy) / 255));
        }
    }
    void round(float x, float y, float W, float H, float r, uint32_t top, uint32_t low, float a) {      // round corners, from one colour to another
        std::vector<float> q; const float C[4][3] = {{x + W - r, y + r, -1.5707963f}, {x + W - r, y + H - r, 0}, {x + r, y + H - r, 1.5707963f}, {x + r, y + r, 3.1415927f}}; const int ix = (int)std::floor(X(x)), iy = (int)std::floor(Y(y));
        for (auto& c : C) for (int i = 0; i <= 10; i++) { const float t = c[2] + i * .15707963f; q.push_back(X(c[0] + r * std::cos(t)) - ix); q.push_back(Y(c[1] + r * std::sin(t)) - iy); }
        UiMask m((int)std::ceil(W * kx) + 2, (int)std::ceil(H * ky) + 2); m.poly(q); std::vector<uint8_t> v; m.finish(v);
        for (int j = std::max(0, -iy); j < m.h && j + iy < h; j++) { const float k = std::min(1.f, (float)j / m.h); float c[3]; for (int n = 0; n < 3; n++) c[n] = ((top >> (16 - 8 * n) & 255) * (1 - k) + (low >> (16 - 8 * n) & 255) * k) / 255; for (int i = std::max(0, -ix); i < m.w && i + ix < w; i++) if (const uint8_t o = v[(size_t)j * m.w + i]) dot(i + ix, j + iy, c, a * o / 255); }
    }
    void round(float x, float y, float W, float H, float r, uint32_t rgb, float a = 1) {      // round corners
        std::vector<float> q; const float C[4][3] = {{x + W - r, y + r, -1.5707963f}, {x + W - r, y + H - r, 0}, {x + r, y + H - r, 1.5707963f}, {x + r, y + r, 3.1415927f}};
        for (auto& c : C) for (int i = 0; i <= 10; i++) { const float t = c[2] + i * .15707963f; q.push_back(c[0] + r * std::cos(t)); q.push_back(c[1] + r * std::sin(t)); } poly(q, rgb, a);
    }
    void right(const BcFont& t, float x, float y, const std::string& s) { text(t, x - measure(t, s).x1, y, s); }
    void left(const BcFont& t, float x, float y, const std::string& s) { text(t, x - measure(t, s).x0, y, s); }           // the ink begins at x
    void centre(const BcFont& t, float x, float y, const std::string& s) { const BcRun r = measure(t, s); text(t, x - (r.x0 + r.x1) / 2, y, s); }
    // letters from the pen at x on, standing on the line y (which goes to a whole pixel)
    float text(const BcFont& t, float x, float y, const std::string& s, float a = 1) {
        const BcFace* F = face(t.face); const BcRun r = measure(t, s); if (!F || r.x1 <= r.x0) return r.w;
        const float zx = t.size / F->em * t.aspect * kx, zy = t.size / F->em * ky; const int ix = (int)std::floor(X(x + r.x0)) - 1, by = (int)std::lround(Y(y)), up = (int)std::ceil(t.size * 1.1f * ky) + 1, dn = (int)std::ceil(t.size * .35f * ky) + 1;
        UiMask m((int)std::ceil((r.x1 - r.x0) * kx) + 4, up + dn); float pen = X(x) - ix; uint32_t last = 0; std::vector<float> q;
        for (unsigned char ch : s) {
            auto i = F->g.find(ch); if (i == F->g.end()) continue; auto k = F->k.find(last << 16 | ch); if (last && k != F->k.end()) pen += k->second * zx; last = ch;
            for (const auto& c : i->second.c) { q.resize(c.size()); for (size_t j = 0; j < c.size(); j += 2) { q[j] = pen + c[j] * zx; q[j + 1] = up - c[j + 1] * zy; } m.poly(q); }
            pen += i->second.adv * zx + t.track / 1000 * t.size * t.aspect * kx;
        }
        mask(m, ix, by - up, t.rgb, a); return r.w;
    }
    // the same, each letter on its own: at(which, how many, alpha, move x, move y)
    void letters(const BcFont& t, float x, float y, const std::string& s, const std::function<void(int, int, float&, float&, float&)>& at) {
        const BcFace* F = face(t.face); if (!F) return; const float zx = t.size / F->em * t.aspect, zy = t.size / F->em; const int n = (int)s.size(); uint32_t last = 0;
        for (int i = 0; i < n; i++) {
            const unsigned char ch = s[i]; auto g = F->g.find(ch); if (g == F->g.end()) continue; auto k = F->k.find(last << 16 | ch); if (last && k != F->k.end()) x += k->second * zx; last = ch;
            float a = 1, dx = 0, dy = 0; at(i, n, a, dx, dy);
            if (a > 0 && !g->second.c.empty()) {
                const float base = std::lround(Y(y)) + dy * ky; std::vector<float> q; float x0 = X(x + dx + g->second.x0 * zx), x1 = X(x + dx + g->second.x1 * zx); const int ix = (int)std::floor(x0) - 1, up = (int)std::ceil(t.size * 1.1f * ky) + 1, dn = (int)std::ceil(t.size * .35f * ky) + 1, by = (int)std::floor(base);
                UiMask m((int)std::ceil(x1) - ix + 2, up + dn); for (const auto& c : g->second.c) { q.resize(c.size()); for (size_t j = 0; j < c.size(); j += 2) { q[j] = X(x + dx + c[j] * zx) - ix; q[j + 1] = up + (base - by) - c[j + 1] * zy * ky; } m.poly(q); }
                mask(m, ix, by - up, t.rgb, std::min(1.f, a));
            }
            x += g->second.adv * zx + t.track / 1000 * t.size * t.aspect;
        }
    }
    void middle(const BcFont& t, float cx, float y, const std::string& s, float a = 1) { const BcRun r = measure(t, s); text(t, cx - (r.w - t.track / 1000 * t.size * t.aspect) / 2, y, s, a); }        // the letters' cells around cx
    void finish(std::vector<uint32_t>& o) const {                      // as the console has it: 128 is solid
        o.resize((size_t)w * h);
        for (size_t i = 0; i < o.size(); i++) { const float* d = &p[i * 4]; const float a = d[3], k = a > 0 ? 255 / a : 0; auto b = [&](float v) { return (uint32_t)std::min(255.f, v * k + .5f); }; o[i] = b(d[0]) | b(d[1]) << 8 | b(d[2]) << 16 | (uint32_t)(a * 128 + .5f) << 24; }
    }
};
// ---------------------------------------------------------------- colours of a school on the plates
static void tone(uint32_t c, float k, float add, float* o) { for (int i = 0; i < 3; i++) o[i] = std::min(1.f, std::max(0.f, ((c >> (16 - 8 * i) & 255) * k + add) / 255)); }
static void ramp(const float (*t)[3], int n, float y, float& k, float& add) { int i = 0; while (i < n - 2 && y > t[i + 1][0]) i++; const float f = std::min(1.f, std::max(0.f, (y - t[i][0]) / (t[i + 1][0] - t[i][0]))); k = t[i][1] + f * (t[i + 1][1] - t[i][1]); add = t[i][2] + f * (t[i + 1][2] - t[i][2]); }
static uint32_t clear_of_dark(uint32_t c) { const int l = ((c >> 16 & 255) * 3 + (c >> 8 & 255) * 6 + (c & 255)) / 10; return l < 28 ? 0x3a3f45 : c; }              // black schools: a grey one can still see on black
static uint32_t mix(uint32_t c, float k, float add = 0) { float o[3]; tone(c, k, add, o); return (uint32_t)(o[0] * 255 + .5f) << 16 | (uint32_t)(o[1] * 255 + .5f) << 8 | (uint32_t)(o[2] * 255 + .5f); }
static void strip(BcCanvas& c, float x, float y, float w, float h, uint32_t rgb) {       // the strip under a school's name: lighter at its upper edge
    static const float T[][3] = {{0, .694f, 53.3f}, {.05f, .868f, 33.3f}, {.10f, .936f, 15.2f}, {.15f, .979f, 4.7f}, {.23f, .988f, 2.3f}, {.31f, 1, 0}, {.49f, 1.016f, -5}, {.58f, 1.009f, -10.4f}, {.67f, .98f, -14.6f}, {.89f, .897f, -13.2f}, {1, .828f, -9}};
    c.rect(x, y, w, h, [&](float t, float* o) { float k, a; ramp(T, 11, t, k, a); tone(rgb, k * .866f, a, o); });
}
// ---------------------------------------------------------------- 01 the score bug
static const uint32_t LINE = 0xe0dedb, LIT = 0xe7ed59, DARK = 0x3d411e, WHITE = 0xfafafa;
static const BcFont EVENT = {"arial-bold", 142.8f, .9908f, 36, 0xe7e7e7}, KIND = {"arial-bold", 142.8f, .8366f, 34, 0xd4d3d2}, SEED = {"helv-bold", 191, .815f, 0, 0xe5e5e5}, NAME = {"helv-bold", 197.5f, .975f, 0, WHITE}, SCORE = {"helv-bold", 250, 1.025f, 0, WHITE},
    INNING = {"helv-bold", 222, 1.0137f, 0, LIT}, COUNT = {"helv-bold", 197, 1.034f, 0, WHITE}, PLABEL = {"helv-bold", 150.3f, 1.009f, 0, 0xe6e6e6}, PCOUNT = {"helv-bold", 190.5f, 1.0066f, 12, 0xfbfbfb}, SPEED = {"helv-bold", 201.5f, 1.024f, 0, 0x070707}, UNIT = {"arial-bold", 147.5f, .9f, 12, 0x070707}, PAUSE = {"arial-bold", 156.3f, .841f, 11, 0xf9ea50};
static std::string upper(std::string s) { for (char& ch : s) { const unsigned char u = ch; if ((u >= 'a' && u <= 'z') || (u >= 0xe0 && u <= 0xfe && u != 0xf7)) ch = (char)(u - 32); } return s; }
static BcFont fit(BcFont t, const std::string& s, float w, float least = 0) { const float i = ink_of(t, s); if (i > w) t.aspect *= std::max(least, w / i); return t; }
static float ease(float t) { t = std::min(1.f, std::max(0.f, t)); return 1 - (1 - t) * (1 - t) * (1 - t); }
static float ramp1(float t, float a, float b) { return std::min(1.f, std::max(0.f, (t - a) / (b - a))); }              // 0 before a, 1 from b on
static float soft(float t) { t = std::min(1.f, std::max(0.f, t)); return t * t * (3 - 2 * t); }
// between the points {when, value}, read off the recordings picture by picture
static float track(float t, std::initializer_list<std::array<float, 2>> p) { const std::array<float, 2>* a = p.begin(); if (t <= (*a)[0]) return (*a)[1]; for (auto b = a + 1; b != p.end(); a = b++) if (t < (*b)[0]) return (*a)[1] + ((*b)[1] - (*a)[1]) * (t - (*a)[0]) / ((*b)[0] - (*a)[0]); return (*a)[1]; }
// How the bug stands at a moment of its animations; as it is made here, it is complete. (The timing is that of the network's own, taken frame by frame from Ripalda's recordings.)
struct BugPose {
    float W = 4880, top = 1, y = 0;                                    // its right end; how far the upper line has come down; how far it still has to fall
    bool glued = false;                                               // the cell at the right moves with the end
    struct Cell { float color = 0, from = 0, to = 1, logo = 0, zoom = 1, text = 1e3f, words = 1, score = 1, strip = 1; int was = -1; float roll = 1; } t[2];      // color: the school's colour over the cell, between from and to; text: so many letters are there; was, roll: the runs before and how far the new ones have come
    float event = 1e3f, inning = 1, bases = 1, sign = 1, count = 1, cells = 1;       // cells: how far the inning's cell has opened
    float speed = 0;                                                   // the yellow cell with the speed of the last pitch
    float rec = 0, flip = -1;                                          // rec: how far the schools' records have come up in place of the line above (a game that is no postseason); flip: the count takes the place of the sign
    int take = -1; float reach = 0;                                    // a home run: this school's colour spreads over both cells
};
static const BcPic& logo_of(int id) { return pic(gs_team_picture(id)); }
static void logo_box(const BcPic& p, float& x0, float& y0, float& x1, float& y1) {      // where there is something on the picture
    static std::mutex mx; static std::map<const BcPic*, std::array<float, 4>> known; std::lock_guard<std::mutex> l(mx); auto i = known.find(&p);
    if (i == known.end()) { int a = p.w, b = p.h, c = 0, d = 0; for (int y = 0; y < p.h; y++) for (int x = 0; x < p.w; x++) if ((p.px[(size_t)y * p.w + x] >> 24) > 24) { a = std::min(a, x); c = std::max(c, x + 1); b = std::min(b, y); d = std::max(d, y + 1); } i = known.insert({&p, {(float)a, (float)b, (float)c, (float)d}}).first; }
    x0 = i->second[0]; y0 = i->second[1]; x1 = i->second[2]; y1 = i->second[3];
}
// The school's logo is always the real one. Where it would be lost on what is behind it (its own colour, as a rule) it gets a white edge all around, as a sticker has
static const BcPic& sticker(int id, bool thin = false) {
    static std::mutex mx; static std::map<int, BcPic> made; const BcPic& p = logo_of(id); std::lock_guard<std::mutex> l(mx); const int me = id * 2 + thin; auto i = made.find(me); if (i != made.end()) return i->second; BcPic q; if (p.w < 1) return made[me] = q;
    const int r = thin ? std::max(2, std::max(p.w, p.h) / 110) : std::max(3, std::max(p.w, p.h) / 36), W = p.w + 2 * r, H = p.h + 2 * r; std::vector<uint8_t> a((size_t)W * H, 0), b((size_t)W * H, 0);
    for (int y = 0; y < p.h; y++) for (int x = 0; x < p.w; x++) a[(size_t)(y + r) * W + x + r] = (uint8_t)(p.px[(size_t)y * p.w + x] >> 24);
    for (int pass = 0; pass < 2; pass++) { for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { int m = 0; for (int d = -r; d <= r; d++) { const int u = pass ? x : x + d, v = pass ? y + d : y; if (u >= 0 && v >= 0 && u < W && v < H) m = std::max(m, (int)a[(size_t)v * W + u] * (std::abs(d) * 10 > r * 9 ? 6 : 10) / 10); } b[(size_t)y * W + x] = (uint8_t)m; } a.swap(b); }
    q.w = W; q.h = H; q.px.resize((size_t)W * H);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { const uint32_t e = a[(size_t)y * W + x]; uint32_t o = e << 24 | 0xfcfcfc; const int px = x - r, py = y - r; if (px >= 0 && py >= 0 && px < p.w && py < p.h) { const uint32_t c = p.px[(size_t)py * p.w + px], k = c >> 24; if (k) { uint32_t n = std::max(e, k) << 24; for (int m = 0; m < 24; m += 8) n |= (((c >> m & 255) * k + 252 * (255 - k)) / 255) << m; o = n; } } q.px[(size_t)y * W + x] = o; }
    return made[me] = std::move(q);
}
static const BcPic& logo_for(const BcTeam& t, uint32_t behind, bool thin = false) {
    static std::mutex mx; static std::map<uint64_t, bool> lost; const BcPic& p = logo_of(t.id); bool need; { std::lock_guard<std::mutex> l(mx); const uint64_t key = (uint64_t)t.id << 32 | behind; auto i = lost.find(key);
        if (i == lost.end()) { size_t in = 0, far = 0; const int B[3] = {(int)(behind >> 16 & 255), (int)(behind >> 8 & 255), (int)(behind & 255)}; for (uint32_t x : p.px) if (x >> 31) { in++; int d = 0; for (int m = 0; m < 3; m++) { const int e = (int)(x >> (8 * m) & 255) - B[m]; d += e * e; } far += d > 9000; } i = lost.insert({key, far * 100 < in * 58}).first; }
        need = i->second; }
    return need ? sticker(t.id, thin) : p;
}
// a school's logo in the middle of a place, as large as fits
static void put_logo(BcCanvas& c, const BcPic& p, float cx, float cy, float w, float h, float a) {
    if (p.w < 1 || a <= 0) return; float x0, y0, x1, y1; logo_box(p, x0, y0, x1, y1); if (x1 <= x0) return; const float z = std::min(w / (x1 - x0), h / (y1 - y0)); c.image(p, cx - (x0 + x1) / 2 * z, cy - (y0 + y1) / 2 * z, p.w * z, p.h * z, a);
}
// a school's cell from x on, as far as the line at x1: rank, name, score
static void school(BcCanvas& c, const BcTeam& t, float x, float x1, const BugPose::Cell& q, float dy = 0) {
    auto digits = [&](int runs, float dx, float a) { const std::string sc = std::to_string(runs); BcFont S = SCORE; if (sc.size() > 1) S = fit(S, sc, 250); const BcRun r = measure(S, sc); const float sx = x1 - 63 - (sc.back() == '1' ? 26 : 0) - r.x1; if (a > 0) c.text(S, sx + dx, 414.1f + dy * 1.02f, sc, a); return sx + r.x0; };        // (a 1 stands in the middle of its cell)
    float edge; { const int a = c.cx0, b = c.cy0, d = c.cx1, e = c.cy1; if (q.roll < 1 && q.was >= 0) { c.clip(x, dy < -1 ? 17 : 187, x1, 543); c.cx1 = std::min(c.cx1, d); digits(q.was, ease(q.roll * 2) * 420, q.words * q.score); edge = digits(t.runs, (1 - ease(q.roll * 2 - .9f)) * 420, q.words * q.score); c.cx0 = a; c.cy0 = b; c.cx1 = d; c.cy1 = e; } else edge = digits(t.runs, 0, q.words * q.score); }
    auto shown = [&](int k) { return [&, k](int i, int, float& a, float&, float&) { a = std::min(1.f, std::max(0.f, q.text - i - k)) * q.words; }; };
    float nx = x + 56; int before = 0;
    if (t.rank > 0 && t.rank < 26) { const std::string k = std::to_string(t.rank); const BcRun r = measure(SEED, k); c.letters(SEED, x + 60 - r.x0, 406 + dy, k, shown(0)); nx = x + 178 + (k.size() > 1 ? 84 : 0); before = (int)k.size(); }
    std::string n = upper(t.school); const float room = edge - 92 - nx; auto fits = [&](const std::string& s, float k) { return !s.empty() && room >= k * ink_of(NAME, s); };
    if (!fits(n, .72f)) {                                              // MISSISSIPPI ST, then a little narrower, then the abbreviation
        std::string m = n; if (m.size() > 6 && m.compare(m.size() - 6, 6, " STATE") == 0) m.resize(m.size() - 3);
        n = m != n && fits(m, .72f) ? m : fits(n, .68f) ? n : t.abbr.empty() ? n : upper(t.abbr);
    }
    const BcFont N = fit(NAME, n, room); if (q.text > 100) c.text(N, nx - measure(N, n).x0, 406.6f + dy, n, q.words); else c.letters(N, nx - measure(N, n).x0, 406.6f + dy, n, shown(before));
}
static void speed_cell(BcCanvas& c, int mph, float a) {                 // the yellow cell: 4169, 288, 693 x 254
    c.rect(4169, 288, 694, 256, 0xffea17, a); const std::string n = std::to_string(mph); const BcRun p = measure(SPEED, n), q = measure(UNIT, "MPH"); const float w = p.x1 - p.x0 + 56 + q.x1 - q.x0, x = 4513 - w / 2; c.text(SPEED, x - p.x0, 478, n, a); c.text(UNIT, x + w - q.x1, 480, "MPH", a);
}
static void bug(BcCanvas& c, const BcGame& g, bool logo, const BugPose& P = BugPose()) {
    const float W = P.W, cell = 17 + 170 * P.top; if (W < 60) return;     // cell: where the schools' cells begin
    // the plate has corners cut by one pixel of the design
    c.poly({10, 0, W - 10, 0, W, 10, W, 550, W - 10, 560, 10, 560, 0, 550, 0, 10}, 0x000000);
    auto inner = [&](float x0, float y0, float x1, float y1) { c.clip(std::max(x0, 8.f), y0, std::min(x1, W - 8), y1); };
    auto over = [&](float x0, float x1, uint32_t rgb, float a) { c.rect(x0, cell - 1, x1 - x0, 544 - cell, [&](float t, float* o) { tone(rgb, 1.02f - .16f * t, 6 - 6 * t, o); }, a); };
    for (int i = 0; i < 2; i++) {
        const auto& q = P.t[i]; const float x0 = i ? 1723 : 16, x1 = i ? 3455 : 1723; const uint32_t rgb = clear_of_dark(g.team[i].c1); inner(x0, 8, x1, 552);
        const float sy = g.plain ? 454 - 108 * P.rec : 463, sh = 544 - sy;
        if (q.strip > 0) c.rect(x0, sy, x1 - x0, sh, [&](float t, float* o) { if (sh > 81) { const float d = t * sh; t = d < 25 ? d / 81 : .31f + .69f * (d - 25) / (sh - 25); }  static const float T[][3] = {{0, .694f, 53.3f}, {.05f, .868f, 33.3f}, {.10f, .936f, 15.2f}, {.15f, .979f, 4.7f}, {.23f, .988f, 2.3f}, {.31f, 1, 0}, {.49f, 1.016f, -5}, {.58f, 1.009f, -10.4f}, {.67f, .98f, -14.6f}, {.89f, .897f, -13.2f}, {1, .828f, -9}}; float k, a; ramp(T, 11, t, k, a); tone(rgb, k * .866f, a, o); }, q.strip);
        if (q.color > 0) {
            if (q.to >= 1 && q.from <= 0) over(x0, x1, rgb, q.color);
            else {                                                    // the colour runs in with a broken, slanting edge
                const float w = x1 - x0 + 520, e = x0 - 260 + w * q.to, h = 560 - cell; c.poly({x0, cell, e + 230, cell, e + 150, cell + h * .3f, e + 20, cell + h * .42f, e - 60, cell + h * .7f, e - 250, 560, x0, 560}, mix(rgb, .96f, 2), q.color);
            }
        }
    }
    if (P.take >= 0) { inner(8, 8, 3463, 552); const float a = P.take ? 3455 - 1732 - P.reach * 1707 : 16, b = P.take ? 3455 : 1723 + P.reach * 1732; over(a, b, clear_of_dark(g.team[P.take].c1), 1); }
    for (int i = 0; i < 2; i++) { inner(i ? 1723 : 16, 8, i ? 3455 : 1723, 552); if (P.t[i].logo > 0) put_logo(c, logo_for(g.team[i], clear_of_dark(g.team[i].c1)), i ? 2589 : 916, 284, 900 * P.t[i].zoom, 490 * P.t[i].zoom, P.t[i].logo); if (P.t[i].text > 0) school(c, g.team[i], i ? 1731 : 16, i ? 3447 : 1715, P.t[i], g.plain ? 15.8f - 156 * P.rec : 0);
        if (g.plain && P.rec > 0 && !g.team[i].record.empty()) {              // 19-4 (5-1 ACC), up from below
            static const BcFont R = {"helv-bold", 163.4f, 1.048f, 0, 0xf3eff0}, Q = {"helv-bold", 155.5f, 1.076f, 0, 0xf3eff0}; inner(i ? 1723 : 16, 454 - 108 * P.rec, i ? 3455 : 1723, 544); const BcTeam& t = g.team[i]; const float x = (i ? 1731 : 16) + 57.5f, up = (1 - P.rec) * 150, a = std::min(1.f, P.rec * 2) * P.t[i].words; c.text(R, x, 496.8f + up, t.record, a); if (!t.within.empty()) c.text(Q, x + measure(R, t.record).x1 + 42 - measure(Q, t.within).x0, 493.4f + up, t.within, a);
        } }
    // the line above
    if (P.top > .02f) {
        inner(16, 8, 3447, cell - 14); const float y = 147.3f - 170 * (1 - P.top); BcFont K = KIND, E = EVENT; const float kw = g.kind.empty() ? 0 : ink_of(K, g.kind); const int ne = (int)g.event.size();
        auto text = [&](const BcFont& f, float x, const std::string& s, int k) { if (P.event > 100) c.text(f, x, y, s); else c.letters(f, x, y, s, [&](int i, int, float& a, float&, float&) { a = std::min(1.f, std::max(0.f, P.event - i - k)); }); };
        if (g.plain) { static const BcFont H = {"arial-bold", 150.9f, .9057f, 36, 0xe6e5e2}; const BcFont F = fit(H, g.event, 3200); const BcRun r = measure(F, g.event); text(F, 1737.5f - (r.x0 + r.x1) / 2, g.event, 0); }
        else { if (kw) { const BcRun r = measure(K, g.kind); text(K, 3402 - r.x1, g.kind, ne); } E = fit(E, g.event, 3402 - 46 - (kw ? kw + 110 : 0)); text(E, 46 - measure(E, g.event).x0, g.event, 0); }
        inner(16, 8, 3456, 552); c.rect(16, cell - 14, 3440, 14, 0xbfbfc1);
    }
    inner(8, 8, 4880, 552); const float middle = 1 - (P.take >= 0 ? std::min(1.f, P.reach * 3) : 0); if (middle > 0) c.rect(1715, cell - 14, 16, 558 - cell, LINE, middle);
    // inning, bases, outs
    const float right = P.glued ? W - 727 : 4153, turn = 3447 + 281 * P.cells; if (W > 3470) c.rect(3447, 8, 16, 544, LINE);
    if (W > 3500) {
        inner(3463, 8, std::min(right, turn), 552); auto dim = [&](uint32_t rgb, float a) { return mix(rgb, a); };
        if (P.inning > 0) { c.poly({3594, 91, 3638, 176, 3551, 176}, dim(g.bottom ? DARK : LIT, P.inning)); c.poly({3551, 396, 3638, 396, 3594, 481}, dim(g.bottom ? LIT : DARK, P.inning)); const std::string in = std::to_string(g.inning); BcFont I = in.size() > 1 ? fit(INNING, in, 190) : INNING; I.rgb = dim(I.rgb, P.inning); c.middle(I, 3594.5f, 361, in); }
        inner(3463, 8, right, 552); if (P.cells > .02f && turn < right) c.rect(turn, 8, 16, 544, LINE); inner(turn + 16, 8, right, 552);
        auto base = [&](float x, float y, bool on, float from) { const float a = P.bases >= 1 ? 1 : ramp1(P.bases, from, from + .45f); if (a > 0) c.poly({x, y - 68, x + 76, y, x, y + 68, x - 76, y}, dim(on ? LIT : DARK, a)); };
        if (P.bases > 0) { base(3855, 260, g.bases & 4, .5f); base(3951, 177, g.bases & 2, .33f); base(4051, 260, g.bases & 1, .16f); for (int i = 0; i < 3; i++) c.circle(3834.f + 114 * i, 431, 33.5f, dim(i < g.outs ? LIT : DARK, std::min(1.f, P.bases * 2))); }
        // the right cells
        const float d = right - 4153; inner(std::max(3463.f, right), 8, 4880, 552); c.rect(right, 8, 16, 544, LINE); c.rect(right + 8, 273, 711, 15, LINE);
        if (g.timeout) c.middle(PAUSE, 4516 + d, 206.2f, "TIMEOUT");
        else {
            const float sg = P.sign * (P.flip >= 0 ? 1 - P.flip : logo ? 1 : 0), ct = P.sign * (P.flip >= 0 ? P.flip : logo ? 0 : 1);
            if (sg > 0) { const BcPic& N = g.net ? kit(g.net == 1 ? "sec" : "acc") : kit(""); if (g.net && N.w > 0) { const float w = g.net == 1 ? 482 : 570, h = w * N.h / N.w; c.image(N, 4510 + d - w / 2, 141 - h / 2, w, h, sg); }
                else { BcFont L = {"marks", 160, 1, 0, 0xa9abad}; const BcRun r = measure(L, "E"); L.aspect = 586 / std::max(1.f, r.x1 - r.x0); c.text(L, 4516 + d - 293, 227, "E", sg); } }
            if (ct > 0) { BcFont K = COUNT; c.middle(K, 4404.5f + d, 215.5f, std::to_string(g.balls), ct); c.middle(K, 4621 + d, 215.5f, std::to_string(g.strikes), ct); c.rect(4480 + d, 136, 65, 24, K.rgb, ct); }
        }
        if (g.pitches >= 0 && P.speed <= 0) { const std::string n = std::to_string(g.pitches); const BcRun a = measure(PLABEL, "P:"), b = measure(PCOUNT, n); const float w = a.x1 - a.x0 + 58 + b.x1 - b.x0, x = 4516 + d - w / 2; c.text(PLABEL, x - a.x0, 485.5f, "P:", P.count); c.text(PCOUNT, x + w - b.x1, 485, n, P.count); }
        if (P.speed > 0 && g.mph > 0) speed_cell(c, g.mph, P.speed);
    }
    c.clip(); c.ring(0, 0, W, 560, 17, 10, 0xe6e4e1);
}
// f: pictures of the recordings, 30 a second. The bug opens: the visitors' logo on black, their colour runs in under it, the home side the same, then the names, and the rest unfolds
static const float OPEN = 44;
static BugPose opening(float f, const BcGame& g) {
    BugPose P; if (f >= OPEN) return P;
    P.W = 8 * track(f, {{0, 0}, {1, 58}, {2, 95}, {3, 127}, {4, 155}, {5, 176}, {6, 193}, {7, 207}, {8, 216}, {9, 233}, {10, 256}, {11, 282}, {12, 309}, {13, 335}, {14, 358}, {15, 379}, {16, 397}, {17, 411}, {18, 422}, {19, 430}, {20, 435}, {21, 439}, {22, 449}, {23, 494}, {24, 523}, {25, 543}, {26, 558}, {27, 570}, {28, 580}, {29, 587}, {30, 593}, {31, 598}, {32, 602}, {34, 606}, {37, 609}, {41, 610}});
    P.y = -72 * track(f, {{0, 1}, {1, .95f}, {3, .55f}, {5, .22f}, {7, .05f}, {8, 0}}); P.glued = true; P.top = track(f, {{25, 0}, {26, .15f}, {28, .45f}, {30, .6f}, {32, .72f}, {34, .85f}, {38, .96f}, {42, 1}});
    P.event = track(f, {{26, 0}, {28, .33f}, {30, .46f}, {32, .66f}, {36, .84f}, {41, 1}}) * (g.event.size() + g.kind.size() + 1);
    if (g.plain) P.event = 1e3f;                                          // (there the words come down with the line, all at once)
    for (int i = 0; i < 2; i++) {
        auto& q = P.t[i]; const float since = i ? f - 11 : f, e = i ? track(f, {{14, -30}, {15, 45}, {16, 72}, {18, 112}, {21, 135}, {22, 152}, {23, 170}, {24, 196}, {25.5f, 225}, {27, 262}}) : track(f, {{0, 8}, {1, 42}, {3, 84}, {6, 120}, {10, 156}, {13, 208}, {15, 262}});       // where the colour's edge is
        q.to = e >= 262 ? 1 : (e * 8 + 260) / 2227; q.strip = e >= 262; q.color = e < 0 ? 0 : i ? track(f, {{27, 1}, {30, .72f}, {33, .4f}, {36, .16f}, {40, 0}}) : track(f, {{22, 1}, {24, .74f}, {26, .5f}, {28, .3f}, {30, .14f}, {33, 0}});
        q.logo = since < 0 ? 0 : track(since, {{7, 1}, {10, .75f}, {14, .5f}, {17, .22f}, {19, 0}}); q.zoom = track(since, {{0, 1.2f}, {3, 1.1f}, {6, 1}, {10, .84f}, {14, .75f}, {19, .68f}});
        q.text = std::pow(ramp1(f, i ? 27.5f : 14.5f, i ? 36.f : 23.5f), .72f) * (g.team[i].school.size() + 3); q.score = i ? ramp1(f, 36, 41) : ramp1(f, 23, 28);
    }
    P.cells = ramp1(P.W, 3463 + 711, 4880); P.sign = track(f, {{25, 0}, {28, .16f}, {34, .6f}, {41, 1}}); P.count = track(f, {{25, 0}, {28, .35f}, {32, 1}}); P.bases = track(f, {{30, 0}, {43, 1}}); P.inning = track(f, {{33, 0}, {43, 1}}); return P;
}
// A home run by side s: its colour takes both cells, the rest folds away, Ripalda's letters land one by one, make room for the name, and all of it goes back
static const float HR_NAME = 144, HR_BACK = 274, HR_END = 306;
static BugPose homer(float f, int s) {
    BugPose P; auto& q = P.t[s]; const float b = f - HR_BACK; const bool in = f < HR_BACK; q.color = in ? ramp1(f, 3, 9) : 1 - ramp1(b, 19, 29); P.top = in ? 1 - soft(ramp1(f, 4, 16)) : soft(ramp1(b, 10, 24)); P.speed = in ? 1 - ramp1(f, 5, 11) : 0; P.sign = P.count = in ? 1 : ramp1(b, 6, 12); P.W = 8 * (in ? track(f, {{8.5f, 610}, {9, 594}, {10, 560}, {11.5f, 527}, {13, 498}, {14, 480}, {15, 462}, {16, 453}, {18, 445}, {20, 437}, {22, 433}}) : track(b, {{6, 433}, {8, 453}, {9, 490}, {10, 523}, {12, 556}, {13, 567}, {15, 585}, {17, 598}, {19, 605}, {22, 610}}));
    P.reach = 1 - (in ? track(f, {{9, 216}, {10, 175}, {11.5f, 150}, {13, 116}, {14, 84}, {15, 52}, {16, 38}, {18, 22}, {19, 13}, {20, 7}, {21, 2}, {22, 0}}) : track(b, {{5, 0}, {6, 12}, {8, 74}, {9, 102}, {10, 130}, {11, 155}, {12, 173}, {14, 192}, {16, 208}, {17, 216}})) / 216; P.take = P.reach > 0 && f >= 9 ? s : -1; for (auto& t : P.t) t.words = in ? 1 - ramp1(f, 9, 20) : ramp1(b, 15, 30); return P;
}
// the letters of Ripalda's HOME RUN, cut apart, and the black line with the name under them; f as above
static void homer_sign(BcCanvas& c, float f, const std::string& name) {
    static const float X[7][2] = {{13, 140}, {141, 273}, {274, 426}, {427, 546}, {601, 735}, {738, 869}, {870, 1001}}; static const float LAND[7] = {23, 20, 33.5f, 30.5f, 27, 31.5f, 24.5f}, UP[7] = {HR_NAME, HR_NAME + 1, HR_NAME + 5, HR_NAME + 3, HR_NAME + 6, HR_NAME + 8, HR_NAME + 9}, OUT[7] = {9, 5, 12, 11, 6, 9, 14};
    const float line = ramp1(f, HR_NAME + 11, HR_NAME + 15) * (1 - ramp1(f, HR_BACK + 2, HR_BACK + 5)); c.clip(17, 17, 3447, 543); const BcPic& p = kit("homerun");
    if (line > 0) c.rect(17, 362, 3430, 181, 0x07060c, line * .95f);
    if (p.w > 0) for (int i = 0; i < 7; i++) {
        const float a = ramp1(f, LAND[i], LAND[i] + 2.5f) * (1 - ramp1(f, HR_BACK + OUT[i] - 3, HR_BACK + OUT[i])), l = 1 - ease((f - LAND[i]) / 4), u = soft((f - UP[i]) / 4), z = (1 - .24f * u) * 1.9f; if (a <= 0) continue;
        const float cx = 1731, cy = 285 - 90 * u, x0 = X[i][0], x1 = X[i][1]; BcPic part; part.w = (int)(x1 - x0); part.h = p.h; part.px.resize((size_t)part.w * part.h); for (int y = 0; y < p.h; y++) std::memcpy(&part.px[(size_t)y * part.w], &p.px[(size_t)y * p.w + (int)x0], (size_t)part.w * 4);
        c.image(part, cx + (x0 - 507) * z + 230 * l, cy + (0 - 124) * z - 95 * l, part.w * z, part.h * z, a);
    }
    if (line > 0 && !name.empty()) {
        static const BcFont N = {"helv-bold", 142, 1.06f, 14, 0xece9e4}; const BcFont F = fit(N, name, 3000); const float x = 1731 - (measure(F, name).x0 + measure(F, name).x1) / 2;
        c.letters(F, x, 502, name, [&](int i, int n, float& a, float&, float&) { const float k = (i * 7919 % 13) / 13.f * 9; a = ramp1(f, HR_NAME + 13 + k, HR_NAME + 15.5f + k) * (1 - ramp1(f, HR_BACK - 3 + k * .5f, HR_BACK - 1 + k * .5f)); });
    }
    c.clip();
}
// beside the bug: what the ball did. 'len' gives how long it gets; f: pictures since it came
static const BcFont FACT = {"arial-medium", 193, .985f, 3, 0xf4f1ee};
static float fact_len(const std::string& s) { return 420 + 200 + ink_of(FACT, s) + 190; }
static void fact(BcCanvas& c, const BcTeam& t, const std::string& s, float f) {
    const float L = fact_len(s), W = L * ease(f / 20); if (W < 40) return; const uint32_t rgb = clear_of_dark(t.c1); const float a = ramp1(f, 0, 7); c.clip(0, 0, W, 560);
    c.rect(0, 0, W, 560, [&](float y, float* o) { tone(rgb, .62f - .3f * y, 2, o); }, .35f + .65f * a); c.rect(0, 0, 420, 560, [&](float y, float* o) { tone(rgb, 1.04f - .14f * y, 4, o); }, .4f + .6f * a);
    put_logo(c, logo_for(t, clear_of_dark(t.c1)), 214, 280, 350, 400, ramp1(f, 1, 7)); c.letters(FACT, 620 - measure(FACT, s).x0, 350, s, [&](int i, int n, float& q, float&, float&) { q = std::min(1.f, std::max(0.f, (f - 5) * n / 14 - i) * .5f); }); c.clip(); c.ring(0, 0, W, 560, 17, 0, 0xe6e4e1);
}
static void speed(BcCanvas& c, int mph) { speed_cell(c, mph, 1); c.ring(0, 0, 4880, 560, 17, 10, 0xe6e4e1); }                             // with the piece of the bug's stroke beside it
// ---------------------------------------------------------------- 14 the report under the bug: 3463 wide, 844 high from 560 on
static void report(BcCanvas& c, const BcTeam& t, const BcMan& m) {
    static const float T[][3] = {{0, .63f, 0}, {.09f, .52f, 0}, {.18f, .42f, 0}, {.27f, .315f, 0}, {.36f, .23f, 0}, {.45f, .17f, 1}, {.55f, .12f, 3}, {.73f, .05f, 4}, {.9f, .015f, 1}, {1, 0, 0}};
    static const float F[][3] = {{0, .91f, 30}, {.02f, .8f, 8}, {.1f, .69f, 0}, {.9f, .69f, 0}, {.98f, .74f, 4}, {1, .82f, 14}};
    static const BcFont AB = {"helv-bold", 161.4f, .9218f, 0, WHITE}, NM = {"helv-bold", 179.5f, 1.02f, 0, WHITE}, TX = {"arial-medium", 178.5f, .965f, 0, 0xf6f3f2};
    const float Y = 560; const uint32_t rgb = clear_of_dark(t.c1);
    c.rect(0, Y, 3463, 844, [&](float y, float* o) { float k, a; ramp(T, 10, y, k, a); tone(rgb, k, a, o); });
    auto edge = [&](float x, float y, float w, float h, float from, float to) { c.rect(x, y, w, h, [&](float v, float* o) { float k, a; ramp(F, 6, from + v * (to - from), k, a); tone(rgb, k, a, o); }); };
    edge(18, Y + 18, 3427, 22, 0, .02f); edge(18, Y + 804, 3427, 22, .98f, 1); edge(18, Y + 18, 22, 808, 0, 1); edge(3423, Y + 18, 22, 808, 0, 1);
    c.ring(0, Y, 3463, 844, 18, 0, 0xdedddb);
    c.rect(68, 612, 3328, 244, [&](float y, float* o) { tone(rgb, 1.07f - .14f * y, y < .5f ? 3 * (1 - 2 * y) : 0, o); });
    const std::string ab = upper(t.abbr), n = upper(m.first.empty() ? m.last : m.first + " " + m.last); const BcRun a = measure(AB, ab); c.text(AB, 114 - a.x0, 805, ab);
    const float x = 114 + a.x1 - a.x0 + 98; const BcFont N = fit(NM, n, 3360 - x); c.text(N, x - measure(N, n).x0, 803.5f, n);
    float y = m.today.empty() || m.season.empty() ? 1166 : 1062;
    for (const std::string* s : {&m.today, &m.season}) if (!s->empty()) { const BcFont L = fit(TX, *s, 3240); c.text(L, 114 - measure(L, *s).x0, y, *s); y += 208.7f; }
}
// ---------------------------------------------------------------- 04 home run: 3472 x 560
static uint32_t on_paper(uint32_t c) { const float l = ((c >> 16 & 255) * .3f + (c >> 8 & 255) * .59f + (c & 255) * .11f); return mix(c, l > 100 ? std::max(.55f, 100 / l) : .92f); }        // letters in a school's colour on the light cards
static void silver(BcCanvas& c, float w, float h) { c.ring(0, 0, w, h, 18, 0, 0xdedddb); }
// ---------------------------------------------------------------- 05 06 runs, hits, errors: 1832 x 874; with the next batters 1892 high
static void sheet(BcCanvas& c, const BcGame& g, const std::string& what, bool due) {
    static const BcFont HD = {"helv-bold", 184.4f, 1.0f, 0, WHITE}, CO = {"helv-bold", 192, 1.0f, 0, 0xdfdfde}, TM = {"helv-bold", 240, .97f, 0, WHITE}, RU = {"helv-bold", 248, 1.0f, 0, 0xffffff}, HI = {"helv", 247, 1.02f, 0, 0xe7e7e8}, DU = {"arial-bold", 184.6f, .985f, 19, 0xf3f7fa}, NO = {"helv-bold", 165.5f, 1.02f, 0, 0x0b0b0b}, WH = {"arial-bold", 178, .96f, 0, 0xf0f1f0};
    const float H = due ? 1892 : 874; c.rect(0, 0, 1832, H, 0x010102);
    for (int i = 0; i < 2; i++) { const uint32_t rgb = clear_of_dark(g.team[i].c1); c.rect(18, i ? 576 : 275, 832, i ? 290 : 298, [&](float y, float* o) { tone(rgb, i ? 1.05f - .12f * y : .95f - .22f * y, i ? 4 : 9 - 9 * y, o); }); }
    for (float x : {845.f, 1177.f, 1504.f}) c.rect(x, 274, 14, 592, 0xa5a5a3); c.rect(16, 264, 1800, 14, 0xb6b6b6); c.rect(16, 567, 1800, 16, 0xb5b5b5);
    c.left(fit(HD, what, 700), 111, 209, what); c.centre(CO, 1016, 211, "R"); c.centre(CO, 1336, 211, "H"); c.centre(CO, 1656, 211, "E");
    for (int i = 0; i < 2; i++) {
        const BcTeam& t = g.team[i]; const float y = i ? 804 : 510; std::string n = upper(t.abbr); c.left(fit(TM, n, 730), 78, y, n); c.centre(fit(RU, std::to_string(t.runs), 290), 1016, y, std::to_string(t.runs));
        if (t.hits >= 0) c.centre(fit(HI, std::to_string(t.hits), 290), 1336, y, std::to_string(t.hits)); if (t.errors >= 0) c.centre(fit(HI, std::to_string(t.errors), 260), 1656, y, std::to_string(t.errors));
    }
    if (due) {
        const int s = g.bottom ? 0 : 1; const BcTeam& t = g.team[s]; const uint32_t rgb = clear_of_dark(t.c1);              // after the visitors' half the home side comes up
        static const float T[][3] = {{0, .68f, 0}, {.1f, .52f, 0}, {.2f, .4f, 0}, {.4f, .19f, 0}, {.6f, .1f, 2}, {.8f, .04f, 2}, {1, 0, 1}};
        c.rect(16, 868, 1800, 1008, [&](float y, float* o) { float k, a; ramp(T, 7, y, k, a); tone(rgb, k, a, o); });
        for (int i = 0; i < 4; i++) c.rect(i == 1 ? 1798 : 18, i == 3 ? 1856 : 866, i < 2 ? 18 : 1798, i < 2 ? 1008 : 18, mix(rgb, .92f, 8));
        c.rect(70, 898, 1694, 250, [&](float y, float* o) { tone(rgb, 1.1f - .22f * y, 6 - 6 * y, o); });
        const std::string d = upper(t.nick) + " DUE UP"; c.centre(fit(DU, d, 1560), 916, 1096, d);
        for (int i = 0; i < 3; i++) { const int k = (g.due + i) % 9; const float y = 1206 + 208.f * i; c.rect(88, y, 180, 157, 0xe5e6e2); c.centre(NO, 178, y + 140, std::to_string(k + 1)); const std::string& n = g.order[s][k].last; c.left(fit(WH, n, 1420), 329, y + 148, n); }
    }
    silver(c, 1832, H);
}
// ---------------------------------------------------------------- 12 a batter walks up for the first time: 4804 x 708, four times as large
static void walkup(BcCanvas& c, const BcTeam& t, const BcMan& m) {
    const uint32_t P = 0xebe8db, K = 0x080707, red = mix(t.c1, .93f), dark = mix(t.c1, .87f);
    static const BcFont NM = {"jost-700", 146, .93f, 6, WHITE}, WD = {"jost-900", 196, .96f, 6, 0}, IT = {"jost-600i", 152, .93f, 0, 0x0b0a09}, ST = {"jost-600", 176, .87f, 2, 0xf1efea};
    const std::string n = upper(m.first.empty() ? m.last : m.first + " " + m.last); char o[24]; const int b = m.order + 1; snprintf(o, sizeof o, "BATS %d%s", b, b == 1 ? "ST" : b == 2 ? "ND" : b == 3 ? "RD" : "TH");
    const bool numbers = !m.avg.empty(); const std::string tab = numbers ? "SEASON" : m.against.empty() ? "RATINGS" : "RATINGS VS " + m.against + "HP"; const float tw = ink_of(NM, tab); c.rect(838, 2, tw + 130, 170, K); c.left(NM, 838 + 65, 136, tab);      // what the numbers below are
    // the plate
    c.round(0, 165, 4804, 543, 34, 0xeae5db); c.round(11, 176, 4782, 521, 26, 0xa8a496); c.round(11, 176, 4782, 356, 26, dark); c.rect(11, 420, 4782, 112, dark); c.rect(11, 532, 4782, 100, 0xa5a193);
    c.round(86, 210, 4625, 461, 34, 0xeee8dc); c.round(98, 222, 4601, 437, 24, K); c.round(110, 241, 723, 402, 12, 0xd8d7d4);
    c.image(pic(gs_team_picture(t.id)), 110 + 361 - 230, 250, 460, 384);
    c.rect(849, 240, 3829, 223, P);
    BcFont W = WD; W.rgb = 0x0b0a09; W.size = 214; const std::string pre = m.pos + (m.number >= 0 ? (m.pos.empty() ? "" : " ") + std::to_string(m.number) : ""); float x = 918; if (!pre.empty()) { c.left(IT, x, 412, pre); x += ink_of(IT, pre) + 74; }
    std::string big; for (char ch : n) big += ch == ' ' ? "  " : std::string(1, ch); const float ow = ink_of(IT, o); W = fit(W, big, 4620 - x - ow - 90); c.left(W, x, 424, big); x += ink_of(W, big) + 74; c.left(IT, x, 412, o);
    std::vector<std::string> cell; if (numbers) cell = {m.avg + " BA", std::to_string(m.hr) + " HR", std::to_string(m.rbi) + " RBI"}; else if (m.rate[0] >= 0) cell = {std::to_string(m.rate[0]) + " CONTACT", std::to_string(m.rate[1]) + " POWER", std::to_string(m.rate[2]) + " SPEED"}; if (!cell.empty() && !m.bats.empty()) cell.push_back(m.bats == "S" ? "BATS BOTH" : m.bats == "L" ? "BATS LEFT" : "BATS RIGHT");
    const int nc = (int)cell.size(); const float cw = nc ? (4699.f - 849) / nc : 0; for (int i = 0; i < nc; i++) { if (i) c.rect(849 + cw * i - 10, 463, 21, 180, 0xe8e6de); c.centre(fit(ST, cell[i], cw - 150), 849 + cw * (i + .5f), 616, cell[i]); }
}
// ---------------------------------------------------------------- 11 13 the panels at the left, 2460 x 4320, four times as large; the wood is a picture of its own
static const BcFont SERIES = {"college-i", 160.4f, .875f, 6, 0xe2ded5}, COLL = {"college", 187.4f, .78f, 4, 0}, INKB = {"jost-800", 138, .86f, 3, 0x23201f};
static void papercard(BcCanvas& c, float x, float y, float w, float h) { c.round(x, y, w, h, 16, 0xd4d1c6); c.rect(x + 41, y + 41, w - 82, h - 82, 0x23211f); c.rect(x + 71, y + 71, w - 142, h - 142, 0xc9c6bc); }
static void order_panel(BcCanvas& c, const BcGame& g, int s, bool rows) {
    static const BcFont PO = {"barlow-600", 132, 1.14f, 0, 0x191716}, BA = {"barlow-700", 133, 1.0f, 0, 0x191716}, NM = {"jost-500", 143, .94f, 4, 0x191716}, NO = {"jost-500", 124, .96f, 2, 0x23201f};
    const BcTeam& t = g.team[s]; BcFont C = COLL; C.rgb = on_paper(t.c1);
    if (!rows) {
        c.centre(SERIES, 1370, 359, "COLLEGE BASEBALL"); c.round(376, 532, 1982, 502, 16, 0xd6d3c8); BcFont S = C; S.size = 121.8f; const std::string a = upper(t.school), b = upper(t.nick);
        c.left(fit(S, a, 1860), 440, 663, a); c.left(fit(C, b, 1860), 440, 840, b); c.left(INKB, 440, 983, "BATTING ORDER"); papercard(c, 384, 1096, 1982, 1920);
        if (!g.note[s][0].empty()) { c.round(420, 3076, 1939, 766, 16, 0xd6d3c8); BcFont H = C; H.size = 128.8f; c.left(H, 505, 3237, "THIS SEASON"); c.rect(492, 3278, 1800, 480, 0x23211f); c.rect(506, 3292, 1772, 452, 0xd6d3c8); for (int i = 0; i < 2; i++) c.left(fit(NO, g.note[s][i], 1660), 556, 3480 + 160.f * i, g.note[s][i]); }
        return;
    }
    for (int i = 0; i < 9; i++) {
        const BcRow& r = g.order[s][i]; const float y = 1167 + 198.f * i; const bool on = i == g.up[s]; BcFont a = PO, b = BA, n = NM; if (on) { c.rect(455, y, 1840, 194, mix(clear_of_dark(t.c1), .82f)); a.rgb = b.rgb = n.rgb = 0xfaf7f2; }
        c.centre(fit(a, r.pos, 190), 570, y + 147, r.pos); c.centre(b, 802, y + 147, r.bats); const std::string k = upper(r.name); c.left(fit(n, k, 1262), 966, y + 146, k);
        if (i < 8) c.rect(455, y + 194, 1840, 11, 0x23211f); c.rect(679, y, 10, 198, 0x23211f); c.rect(910, y, 10, 198, 0x23211f);
    }
}
static void pitcher_panel(BcCanvas& c, const BcGame& g) {
    static const BcFont LB = {"jost-800", 146, 1.0f, 4, 0x23201f}, VA = {"jost-500", 146, 1.0f, 2, 0x23201f}, FR = {"jost-500", 86, 1, 0, 0x23201f};
    const BcTeam& t = g.team[g.bottom ? 0 : 1]; BcFont C = COLL; C.rgb = on_paper(t.c1); const BcMan& m = g.pitcher; const std::string n = upper(m.first.empty() ? m.last : m.first + " " + m.last);
    c.centre(SERIES, 1370, 359, "COLLEGE BASEBALL"); c.round(376, 532, 1982, 355, 16, 0xd6d3c8); c.left(fit(C, n, 1860), 440, 721, n); { const std::string s = g.games.empty() ? "PITCHING FOR " + upper(t.school) : g.games; c.left(fit(INKB, s, 1850), 440, 855, s); }
    const int k = (int)g.card.size(); if (k) { papercard(c, 398, 931, 1977, 160 + 218.f * k); for (int i = 0; i < k; i++) {
        const BcLine& l = g.card[i]; const float y = 1002 + 218.f * i; if (i) c.rect(468, y - 5, 1836, 10, 0x23211f); c.left(fit(LB, l.label, 820), 522, y + 160, l.label);
        const BcRun a = measure(VA, l.value); const float w = a.x1 - a.x0 + (l.top.empty() ? 0 : 130), x = 1845 - w / 2; c.left(VA, x, y + 160, l.value); if (!l.top.empty()) { const float q = x + a.x1 - a.x0 + 8; c.left(FR, q, y + 114, l.top); c.poly({q + 96, y + 52, q + 104, y + 52, q + 40, y + 162, q + 32, y + 162}, 0x23201f); c.left(FR, q + 78, y + 160, l.bottom); }
    } c.rect(1382, 1002, 10, 18 + 218.f * k, 0x23211f); }
    const uint32_t cap = clear_of_dark(t.c1); c.image(kit("balls"), 384, 2744, 792, 1140); c.image(kit("helmet"), 526, 2767, 573, 746, 1, &cap); c.image(pic(gs_team_picture(t.id)), 1284, 2900, 968, 726);
}
// The side that takes the field: 4720 x 4320, four times as large. The field in ink on the paper, home plate below, and a plate with place and name where each of the nine stands
static constexpr float DF_W = 4720;
static void defense_panel(BcCanvas& c, const BcGame& g) {
    static const BcFont PO = {"barlow-700", 150, 1.08f, 0, 0xfaf7f2}, NM = {"jost-600", 150, .93f, 3, 0x191716}; static const char* const AT[9] = {"P", "C", "1B", "2B", "3B", "SS", "LF", "CF", "RF"};
    const BcTeam& t = g.team[g.bottom ? 0 : 1]; const uint32_t rgb = mix(clear_of_dark(t.c1), .9f); BcFont C = COLL, D = COLL; C.rgb = D.rgb = on_paper(t.c1); D.size = 121.8f; const std::string a = upper(t.school), b = upper(t.nick);
    c.centre(SERIES, 2472, 359, "COLLEGE BASEBALL"); c.round(376, 532, 4192, 502, 16, 0xd6d3c8); c.left(fit(D, a, 3300), 440, 663, a); c.left(fit(C, b, 3300), 440, 840, b); c.left(INKB, 440, 983, "DEFENSE"); c.image(pic(gs_team_picture(t.id)), 3950, 560, 536, 446);
    papercard(c, 384, 1096, 4176, 2974); const float X0 = 455, Y0 = 1167, X1 = 4489, Y1 = 3999, hx = 2472, hy = 3620, B = 640, R = 2400; const uint32_t ink = 0x4a4640, grass = 0xbfbcb1, dirt = 0xaaa595;
    auto arc = [&](std::vector<float>& q, float x, float y, float r, float from, float to, int n = 90) { for (int i = 0; i <= n; i++) { const float w = (from + (to - from) * i / n) * 3.14159265f / 180; q.push_back(x + r * std::cos(w)); q.push_back(y - r * std::sin(w)); } };
    auto line = [&](float x, float y, float u, float v, float w, uint32_t k) { const float l = std::hypot(u - x, v - y), dx = (v - y) / l * w / 2, dy = -(u - x) / l * w / 2; c.poly({x + dx, y + dy, u + dx, v + dy, u - dx, v - dy, x - dx, y - dy}, k); };
    auto band = [&](float x, float y, float r, float w, float from, float to, uint32_t k) { std::vector<float> q; arc(q, x, y, r + w / 2, from, to); std::vector<float> i; arc(i, x, y, r - w / 2, to, from); q.insert(q.end(), i.begin(), i.end()); c.poly(q, k); };
    c.clip(X0, Y0, X1, Y1);
    { std::vector<float> q = {hx, hy}; arc(q, hx, hy, R, 45, 135); c.poly(q, grass); }                                      // the outfield, the track along the fence
    band(hx, hy, R - 70, 140, 45, 135, mix(dirt, 1.06f)); band(hx, hy, R, 22, 45, 135, ink);
    { std::vector<float> f = {hx, hy + 60}; const float cy = hy - B * .95f; for (int i = 0; i <= 90; i++) { const float w = (-20 + 220.f * i / 90) * 3.14159265f / 180; float x = hx + 1130 * std::cos(w), y = cy - 1130 * std::sin(w); const float lim = hy + 60 - std::fabs(x - hx); if (y > lim) y = lim; f.push_back(x); f.push_back(y); } c.poly(f, dirt); }
    c.poly({hx, hy - 150, hx + B - 150, hy - B, hx, hy - 2 * B + 150, hx - B + 150, hy - B}, grass);
    { std::vector<float> q; arc(q, hx, hy - B * .95f, 130, 0, 360); c.poly(q, dirt); } { std::vector<float> q; arc(q, hx, hy, 210, 0, 360); c.poly(q, dirt); }
    const float e = R * .70711f; line(hx, hy, hx + e, hy - e, 18, 0xf0ede3); line(hx, hy, hx - e, hy - e, 18, 0xf0ede3); line(hx + B, hy - B, hx, hy - 2 * B, 10, 0xe6e3d9); line(hx - B, hy - B, hx, hy - 2 * B, 10, 0xe6e3d9);
    { const float Q[3][2] = {{hx + B - 22, hy - B}, {hx, hy - 2 * B + 22}, {hx - B + 22, hy - B}}; for (const auto& p : Q) c.poly({p[0], p[1] - 46, p[0] + 46, p[1], p[0], p[1] + 46, p[0] - 46, p[1]}, 0xf6f4ec); }
    c.poly({hx - 40, hy - 40, hx + 40, hy - 40, hx + 40, hy, hx, hy + 40, hx - 40, hy}, 0xf6f4ec); c.rect(hx - 34, hy - B * .95f - 9, 68, 18, 0xf6f4ec); c.clip();
    static const float P[9][2] = {{0, 640}, {0, -178}, {1310, 850}, {760, 1400}, {-1310, 850}, {-760, 1400}, {-1360, 1990}, {0, 2290}, {1360, 1990}};
    for (int i = 0; i < 9; i++) {
        std::string n = upper(g.field[i]); if (n.empty()) for (const BcRow& r : g.order[g.bottom ? 0 : 1]) if (r.pos == AT[i]) n = upper(r.last); if (n.empty() && !i) n = upper(g.pitcher.last);
        const float w = 1250, h = 236, x = hx + P[i][0] - w / 2, y = hy - P[i][1] - h / 2; c.rect(x + 14, y + 18, w, h, 0x0b0a09, .28f); c.rect(x, y, w, h, 0x23211f); c.rect(x + 11, y + 11, w - 22, h - 22, 0xd9d6cb); c.rect(x + 11, y + 11, 264, h - 22, rgb); c.rect(x + 275, y + 11, 10, h - 22, 0x23211f);
        c.centre(PO, x + 143, y + 171, AT[i]); const BcFont N = fit(NM, n, w - 285 - 100); c.left(N, x + 335, y + 171, n);
    }
}
// Between the half innings: the wooden scoreboard (runs, hits and errors, beside it who is up next), after some innings the one with the score by innings. 5600 x 1330, four times as large
static constexpr float SB_W = 5600, SB_H = 1330;
// boards out of the kit's wood: light: bleached, as the frame around the paper is
static void planks(BcCanvas& c, float x, float y, float w, float h, float sy, bool light, uint32_t in = 0, int from = 0) {
    const BcPic& p = kit("wood"); if (p.w < 1) { c.rect(x, y, w, h, light ? 0xb9b6ac : 0x3b322d); return; } const int X0 = p.w * 200 / 1230, W = p.w - X0 - 12, Y0 = (int)(sy * p.h / 2160), H = std::max(8, std::min(p.h - Y0, (int)(h / 4 * p.h / 2160)));
    BcPic q; q.w = (int)(w / 4 * p.w / 1230) + 1; q.h = H; q.px.resize((size_t)q.w * q.h);
    for (int j = 0; j < H; j++) for (int i = 0; i < q.w; i++) {                  // it goes on in a mirror where the picture ends
        const int k = (i + from) % (2 * W), u = X0 + (k < W ? k : 2 * W - 1 - k); const uint32_t v = p.px[(size_t)(Y0 + j) * p.w + u]; float r = v & 255, g = v >> 8 & 255, b = v >> 16 & 255; const float l = (r + g + b) / 3 - 52;
        if (light) { r = 184 + l * 1.15f; g = 181 + l * 1.15f; b = 172 + l * 1.15f; } else if (in) { const float e = 1 + l / 130; r = (in >> 16 & 255) * e; g = (in >> 8 & 255) * e; b = (in & 255) * e; } else { r *= .92f; g *= .92f; b *= .92f; }
        auto B = [](float f) { return (uint32_t)std::min(255.f, std::max(0.f, f)); }; q.px[(size_t)j * q.w + i] = 0xff000000u | B(b) << 16 | B(g) << 8 | B(r);
    }
    c.image(q, x, y, w, h);
}
static std::string nth(int n) { const int k = n % 100; return std::to_string(n) + (k > 10 && k < 14 ? "TH" : n % 10 == 1 ? "ST" : n % 10 == 2 ? "ND" : n % 10 == 3 ? "RD" : "TH"); }
static const uint32_t PAPER = 0xd2d1c5, INK = 0x1e1b19, SLATE = 0x37413c;
static void board_top(BcCanvas& c, const BcGame& g, float x, float w) {              // the dark boards above: whose broadcast it is, what is played
    static const BcFont EV = {"jost-800", 178, 1.0f, 6, 0xf6f4ee}, SU = {"jost-600", 112, 1.0f, 2, 0xe6e3da}; planks(c, x, 0, w, 205, 540, false); planks(c, x, 205, w, 155, 1350, false); c.rect(x, 200, w, 7, 0x14100e, .8f);
    BcFont E = {"marks", 112, 1, 0, 0xf6f4ee}; const std::string t = upper(g.event.empty() ? "COLLEGE BASEBALL" : g.event), k = g.kind.empty() ? "" : g.kind; const float ew = ink_of(E, "E"), room = w - 260 - ew - 60; const BcFont F = fit(EV, t, room); const float tw = ink_of(F, t), X = x + (w - ew - 60 - tw) / 2;
    c.left(E, X, 162, "E"); c.left(F, X + ew + 60, 166, t); if (!k.empty()) c.centre(fit(SU, k, w - 300), x + w / 2, 318, k);
}
static void board_logos(BcCanvas& c, const BcGame& g, float x, float y, float w, float h) {
    for (int i = 0; i < 2; i++) { const BcTeam& t = g.team[i]; const uint32_t rgb = clear_of_dark(t.c1); const float Y = y + i * h / 2; planks(c, x, Y, w, h / 2, i ? 1075 : 805, false, mix(rgb, .95f)); c.rect(x, Y, w, h / 2, [&](float v, float* o) { o[0] = o[1] = o[2] = 0; }, 0); put_logo(c, logo_for(t, mix(rgb, .95f)), x + w / 2, Y + h / 4, w - 110, h / 2 - 60, 1); if (i) c.rect(x, Y - 7, w, 14, 0x14100e, .75f); }
}
static void board_rhe(BcCanvas& c, const BcGame& g) {
    static const BcFont TM = {"jost-900", 218, .97f, 4, INK}, NU = {"jost-700", 214, .95f, 0, INK}, HD = {"jost-800", 118, 1.0f, 0, 0xefeee6}, IN = {"jost-800", 116, 1.0f, 8, INK}, DU = {"jost-800", 164, 1.0f, 6, 0xf1efe8}, NM = {"jost-700", 150, .95f, 3, INK}, TX = {"jost-600", 124, .95f, 0, INK};
    const float B = 3560, L = 700, Y = 345, H = SB_H - 345; board_top(c, g, 170, 3260);
    c.round(0, Y, B, H, 26, 0x8f8c82); planks(c, 10, Y + 10, B - 20, H - 20, 270, true); board_logos(c, g, 10, Y + 10, L, H - 20); c.rect(L + 10, Y + 10, 12, H - 20, 0x0f0d0c, .55f);
    const float X0 = L + 100, X1 = B - 70, Y0 = Y + 50, R = 268, h0 = 150, h1 = 268, Y1 = Y0 + 30 + h0 + 2 * h1 + 26; c.rect(X0, Y0, X1 - X0, Y1 - Y0, 0x100e0d); const float x0 = X0 + 28, x1 = X1 - 28, y0 = Y0 + 28, xr = x1 - 3 * R;
    auto cell = [&](float a, float b, float d, float e) { c.rect(a + 5, b + 5, d - 10, e - 10, PAPER); }; cell(x0 - 5, y0 - 5, xr - x0 + 10, h0);
    for (int i = 0; i < 3; i++) { cell(xr + R * i, y0 - 5, R, h0); c.rect(xr + R * i + 26, y0 + 18, R - 52, h0 - 44, SLATE); c.centre(HD, xr + R * (i + .5f), y0 + h0 / 2 + 38, std::string(1, "RHE"[i])); }
    for (int t = 0; t < 2; t++) {
        const BcTeam& Q = g.team[t]; const float y = y0 - 5 + h0 + h1 * t; cell(x0 - 5, y, xr - x0 + 10, h1); const std::string n = upper(Q.school); c.left(fit(TM, n, xr - x0 - 130), x0 + 58, y + h1 / 2 + 77, n);
        const int V[3] = {Q.runs, Q.hits, Q.errors}; for (int i = 0; i < 3; i++) { cell(xr + R * i, y, R, h1); if (V[i] >= 0) c.centre(fit(NU, std::to_string(V[i]), R - 60), xr + R * (i + .5f), y + h1 / 2 + 77, std::to_string(V[i])); }
    }
    const std::string what = std::string(g.half_bot ? "END OF " : "MIDDLE OF ") + nth(g.half_inn) + " INNING"; c.rect(X0, Y1 + 24, X1 - X0, SB_H - 40 - Y1 - 24, 0xe9e7df, .8f); c.centre(IN, (X0 + X1) / 2, (Y1 + 24 + SB_H - 40) / 2 + 40, what);
    // who comes up
    const float D0 = B + 64, D1 = SB_W; c.round(D0, Y, D1 - D0, H, 26, 0x8f8c82); planks(c, D0 + 10, Y + 10, D1 - D0 - 20, H - 20, 540, true); const float a0 = D0 + 40, a1 = D1 - 40, b0 = Y + 40, b1 = SB_H - 40, th = 220, rh = (b1 - b0 - 56 - th) / 3, split = a0 + 28 + (a1 - a0 - 56) * .62f; c.rect(a0, b0, a1 - a0, b1 - b0, 0x100e0d);
    const int s = g.half_bot ? 0 : 1; const BcTeam& t = g.team[s]; planks(c, a0 + 28, b0 + 28, a1 - a0 - 56, th - 10, 1713, false); c.rect(a0 + 28, b0 + 28, 34, th - 10, clear_of_dark(t.c1)); c.left(DU, a0 + 110, b0 + 28 + th / 2 + 52, "DUE UP"); put_logo(c, logo_for(t, 0x3b322d), a1 - 210, b0 + 28 + th / 2 - 5, 290, 176, 1);
    for (int i = 0; i < 3; i++) {
        const int k = (g.up[s] + i) % 9; const float y = b0 + 28 + th + rh * i; cell(a0 + 23, y, split - a0 - 18, rh); cell(split, y, a1 - 23 - split, rh); const std::string n = std::to_string(k + 1) + ". " + upper(g.order[s][k].last), d = g.next[i].empty() ? g.order[s][k].pos : g.next[i];
        c.left(fit(NM, n, split - a0 - 110), a0 + 62, y + rh / 2 + 53, n); c.left(fit(TX, d, a1 - split - 90), split + 42, y + rh / 2 + 44, d);
    }
}
static void board_line(BcCanvas& c, const BcGame& g) {                                  // the score by innings
    static const BcFont TM = {"jost-900", 208, .95f, 4, INK}, NU = {"jost-700", 196, .93f, 0, INK}, HD = {"jost-800", 112, 1.0f, 0, 0xefeee6}, IN = {"jost-800", 116, 1.0f, 8, INK};
    const float B = SB_W, L = 800, Y = 345, H = SB_H - 345; board_top(c, g, 250, SB_W - 500); c.round(0, Y, B, H, 26, 0x8f8c82); planks(c, 10, Y + 10, B - 20, H - 20, 270, true); board_logos(c, g, 10, Y + 10, L, H - 20); c.rect(L + 10, Y + 10, 12, H - 20, 0x0f0d0c, .55f);
    const float X0 = L + 90, Y0 = Y + 50, R = 232, h0 = 150, h1 = 268, Y1 = Y0 + 30 + h0 + 2 * h1 + 26, E1 = B - 60, E0 = E1 - 3 * R - 56, X1 = E0 - 44; c.rect(X0, Y0, X1 - X0, Y1 - Y0, 0x100e0d); c.rect(E0, Y0, E1 - E0, Y1 - Y0, 0x100e0d);
    const float x0 = X0 + 28, y0 = Y0 + 28, xi = X1 - 28 - 9 * R; const int first = std::max(1, g.half_inn - 8); auto cell = [&](float a, float b, float d, float e) { c.rect(a + 5, b + 5, d - 10, e - 10, PAPER); };
    cell(x0 - 5, y0 - 5, xi - x0 + 10, h0);
    for (int i = 0; i < 12; i++) { const float x = i < 9 ? xi + R * i : E0 + 28 + R * (i - 9); cell(x, y0 - 5, R, h0); c.rect(x + 24, y0 + 18, R - 48, h0 - 44, SLATE); c.centre(HD, x + R / 2, y0 + h0 / 2 + 36, i < 9 ? std::to_string(first + i) : std::string(1, "RHE"[i - 9])); }
    for (int t = 0; t < 2; t++) {
        const BcTeam& Q = g.team[t]; const float y = y0 - 5 + h0 + h1 * t; cell(x0 - 5, y, xi - x0 + 10, h1); const std::string n = upper(Q.school); c.left(fit(TM, n, xi - x0 - 110), x0 + 50, y + h1 / 2 + 73, n);
        for (int i = 0; i < 12; i++) {
            const float x = i < 9 ? xi + R * i : E0 + 28 + R * (i - 9); cell(x, y, R, h1); std::string v; const int k = first + i;
            if (i > 8) { const int V[3] = {Q.runs, Q.hits, Q.errors}; if (V[i - 9] >= 0) v = std::to_string(V[i - 9]); } else if (!(k > g.half_inn || (k == g.half_inn && t && !g.half_bot) || k > 16)) v = std::to_string(g.line[t][k - 1]);
            if (!v.empty()) c.centre(fit(NU, v, R - 50), x + R / 2, y + h1 / 2 + 71, v);
        }
    }
    const std::string what = std::string(g.half_bot ? "END OF " : "MIDDLE OF ") + nth(g.half_inn) + " INNING"; c.rect(X0, Y1 + 24, E1 - X0, SB_H - 40 - Y1 - 24, 0xe9e7df, .8f); c.centre(IN, (X0 + E1) / 2, (Y1 + 24 + SB_H - 40) / 2 + 40, what);
}
static bool by_innings(const BcGame& g) { return g.half_bot && (g.half_inn == 3 || g.half_inn == 5 || g.half_inn >= 7); }
// The pitch tracker, after every pitch: who bats and how good he is, how well the pitch or the swing was timed, where it crossed the plate, what it was
static constexpr float TR_W = 1350, TR_U = 1350 / 324.f; static bool tr_row(const BcPitch& p) { return p.how != -9 || !p.word.empty(); } static float tr_h(const BcGame& g) { return g.thrown_to.empty() || !tr_row(g.thrown_to.back()) ? 1884 : 2049; }      // Ripalda's panel ("Scorebug"): 1350 x 2049 as drawn, 324 wide on a 1080p picture
// A strike is a filled circle, a ball a hollow ring, as at the zone itself. A pitch that was let go is what the game has called it, one he swung at goes by where it was
static bool pitch_strike(const BcPitch& p) { return !p.swing && (p.call == 1 || p.call == 2) ? p.call == 2 : std::fabs(p.x) <= 1 && std::fabs(p.y) <= 1; }
static void track_mark(BcCanvas& c, float x, float y, float r, bool ball, uint32_t rgb, bool last) {
    if (!ball) { c.circle(x, y, r + 5, 0x111113); if (last) { c.circle(x, y, r, 0xfafafa); c.circle(x, y, r - 10, 0x111113); r -= 15; } c.circle(x, y, r, rgb); return; }
    auto ring = [&](float R, float q, uint32_t k) { std::vector<float> o; for (int s = 0; s < 2; s++) for (int i = 0; i <= 64; i++) { const float w = (s ? 64 - i : i) * .09817477f, z = s ? q : R; o.push_back(x + z * std::cos(w)); o.push_back(y + z * std::sin(w)); } c.poly(o, k); }; const float t = last ? 20 : 12; c.circle(x, y, r + 5, 0x111113); ring(r, r - t, last ? 0xffffff : 0xdedede);      // (dark inside: the lines of home plate would cross it)
}
// Zone hitting: where the player had his reticle for the last pitch, in his own shapes and colors and as large as an average man's is, in the same places as the marks. An inch: ux across, uy up
static void track_aim(BcCanvas& c, float x, float y, float ux, float uy, uint32_t school) {
    const Settings& S = g_settings; extern std::atomic<int> g_pci_level; const PciShape z = pci_shape(PciMan(), PciArm(), PCI_NORMAL, g_pci_level, 0, false); int in = S.pci_shape_i, mid = S.pci_shape_c; if (in <= 0 && mid <= 0) in = 6;
    for (const float fat : {4.5f, 0.f}) for (const int part : {PCI_INNER, PCI_CENTER}) { const int shape = part == PCI_INNER ? in : mid; if (shape <= 0) continue; const PciSize s = pci_size(z, part, ux, uy, 4, 1); for (const PciInk& i : pci_ink(part, shape, s, fat)) {
        UiMask q(c.w, c.h); for (std::vector<float> p : i.poly) { for (size_t j = 0; j < p.size(); j += 2) { p[j] = c.X(x + p[j]); p[j + 1] = c.Y(y + p[j + 1]); } q.poly(p); } c.mask(q, 0, 0, fat > 0 ? 0x05070a : pci_color(part == PCI_INNER ? S.pci_color_i : S.pci_color_c, school), fat > 0 ? .8f : 1); } }
}
static std::string track_aim_key() { const Settings& S = g_settings; extern std::atomic<int> g_pci_level; char b[90]; snprintf(b, sizeof b, "%d %d %d %d %d %d %d %d", g_pci_level.load(), S.pci_shape_i, S.pci_shape_c, S.pci_color_i, S.pci_color_c, S.pci_red, S.pci_green, S.pci_blue); return b; }
static void tracker(BcCanvas& c, const BcGame& g) {
    static const char* const KIND_OF[15] = {"4-SEAM", "CHANGEUP", "CURVEBALL", "KNUCKLER", "SCREWBALL", "SINKER", "SLIDER", "SPLITTER", "2-SEAM", "CUTTER", "CIRCLE CHG", "FORKBALL", "KNUCKLE CV", "PALMBALL", "SLURVE"};
    static const BcFont PS = {"barlow-700", 100.2f, 1, 0, 0xfffdf7}, NM = {"poppins-700", 124.5f, 1, 0, 0xffffff}, LB = {"poppins-700", 75.1f, 1, 0, 0xfffdf7}, VA = {"poppins-700", 91, 1, -10, 0xfffdf7}, FB = {"barlowr-700", 96, 1, -10, 0xfffdf7}, RS = {"poppins-800", 95.5f, 1, -20, 0x090806},
        NO = {"poppins-800", 77, 1, 0, 0x121111}, KI = {"barlowr-700", 104.3f, 1, -11, 0xfffdf7}, IN = {"poppins-800", 123.4f, 1, -20, 0x0d0b09}, UN = {"poppins-700", 76.4f, 1, -14, 0x0d0b09};
    const BcTeam& t = g.team[g.bottom ? 1 : 0]; const BcMan& m = g.batter; const uint32_t rgb = clear_of_dark(t.c1), RULE = 0xc9c9c3, YEL = 0xfcf235; const float H = tr_h(g), W = TR_W;
    auto luma = [](uint32_t k) { return (k >> 16 & 255) * .3f + (k >> 8 & 255) * .59f + (k & 255) * .11f; }; const uint32_t gold = luma(t.c2) > 120 && t.c2 != t.c1 ? t.c2 : luma(rgb) > 150 ? 0xf2f0e8 : 0xffce32;          // the school's second colour where it shows on black
    c.round(0, 0, W, H, 10, 0xd7d7d5); c.rect(7, 7, W - 14, H - 14, 0x070708);
    c.rect(9, 9, 1332, 198, [&](float y, float* o) { tone(rgb, 1.02f - .26f * y, 0, o); }); c.rect(9, 195, 1332, 12, gold);
    std::string ps = m.pos; if (!m.bats.empty()) ps += (ps.empty() ? "" : "/") + m.bats; std::string n = upper(m.first.empty() ? m.last : m.first + " " + m.last); float nx = 64;
    if (!ps.empty()) { c.left(PS, 64, 137.2f, ps); const float e = 64 + ink_of(PS, ps); c.rect(e + 30, 45, 5, 114, 0xffffff, .56f); nx = e + 59; }
    if (ink_of(NM, n) * .8f > W - 50 - nx && !m.first.empty()) n = upper(m.first.substr(0, 1) + ". " + m.last); c.left(fit(NM, n, W - 50 - nx), nx, 146, n);
    // how good he is, and his school
    c.rect(9, 207, 1332, 351, [&](float v, float* o) { o[0] = (0x1b - 0x12 * v) / 255; o[1] = (0x19 - 0x10 * v) / 255; o[2] = (0x1e - 0x13 * v) / 255; }); static const char* const RA[3] = {"CON", "POW", "SPD"}; const std::string vs = m.against.empty() ? "" : " " + m.against;
    for (int i = 0; i < 3; i++) { const float Y = 264 + 102.f * i; const int v = m.rate[i]; c.left(LB, 51, Y + 38.4f, RA[i] + (i < 2 ? vs : "")); c.rect(324, Y, 318, 24, 0x535158); if (v > 0) { c.rect(324, Y, 318 * std::min(100, v) / 100.f, 24, gold); const std::string s = std::to_string(v); c.left(VA, 834 - ink_of(VA, s), Y + 44, s); } }
    c.rect(876, 243, 3, 279, 0x6b686d); put_logo(c, logo_for(t, 0x121114), 1110, 382, 390, 270, 1); float y = 558;
    const BcPitch* const p = g.thrown_to.empty() ? nullptr : &g.thrown_to.back();
    if (p && tr_row(*p) && !p->word.empty() && p->came.empty()) {                // the best there is: the whole row
        c.rect(9, y, 1332, 165, p->grade == 1 ? YEL : 0xe8e6df); c.rect(9, y, 1332, 6, RULE); c.rect(9, y + 159, 1332, 6, RULE); const std::string s = upper(p->word); c.centre(fit(RS, s, 1240), W / 2, y + 116.6f, s); y += 165;
    } else if (p && tr_row(*p) && !p->word.empty()) {                            // how the swing was timed, and what came of it
        c.rect(9, y, 1332, 165, 0x070708); c.rect(846, y + 6, 495, 153, p->grade == 1 ? YEL : 0xe8e6df); c.rect(9, y, 1332, 6, RULE); c.rect(9, y + 159, 1332, 6, RULE); const std::string s = upper(p->word), w = upper(p->came); c.centre(fit(FB, s, 760), 427.5f, y + 116.2f, s); c.centre(fit(RS, w, 440), 1093.5f, y + 116.6f, w); y += 165;
    } else if (p && tr_row(*p)) {                                                // how he let it go, or how the swing was timed
        c.rect(9, y, 1332, 165, 0x070708); c.rect(846, y + 6, 495, 153, p->how ? 0xe8e6df : YEL); c.rect(9, y, 1332, 6, RULE); c.rect(9, y + 159, 1332, 6, RULE);
        const char* const f = p->bat ? "SWING TIMING" : "PITCH RELEASE"; c.centre(fit(FB, f, 760), 427.5f, y + 116.2f, f); const char* const w = p->how < 0 ? "EARLY" : p->how ? "LATE" : "PERFECT"; c.centre(fit(RS, w, 440), 1093.5f, y + 116.6f, w); y += 165;
    }
    // the strike zone and the pitches of this turn at bat: a circle with a number each, yellow for a strike; the last one is the ball
    c.rect(9, y, 1332, 1134, [&](float v, float* o) { const float k = 1 - std::fabs(v - .45f) / .55f, q = (0x0b + 0x11 * std::max(0.f, k)) / 255; o[0] = o[1] = q; o[2] = q + 1 / 255.f; }); const float cx = 675, cy = y + 567, zw = 225, zh = 285;
    c.rect(cx - zw, cy - zh, 2 * zw, 2 * zh, 0xffffff, .065f); for (int i = 1; i < 3; i++) { c.rect(cx - zw + 2 * zw * i / 3 - 2, cy - zh, 4, 2 * zh, 0x8d8e92, .75f); c.rect(cx - zw, cy - zh + 2 * zh * i / 3 - 2, 2 * zw, 4, 0x8d8e92, .75f); }
    c.rect(cx - zw - 12, cy - zh - 12, 2 * zw + 24, 12, 0xf4f4f2); c.rect(cx - zw - 12, cy + zh, 2 * zw + 24, 12, 0xf4f4f2); c.rect(cx - zw - 12, cy - zh, 12, 2 * zh, 0xf4f4f2); c.rect(cx + zw, cy - zh, 12, 2 * zh, 0xf4f4f2);
    { const float py = cy + 363; auto P = [&](float d, uint32_t k, float a) { c.poly({468 + d, py + d, 882 - d, py + d, 882 - d, py + 65 - d * .4f, 675, py + 150 - d * 1.6f, 468 + d, py + 65 - d * .4f}, k, a); }; P(0, 0xc9c9c9, 1); P(7, 0x2b2b2d, 1); }      // home plate
    auto at = [&](const BcPitch& q, float& X, float& Y) { X = cx + std::max(-2.55f, std::min(2.55f, q.x * (g.behind ? -1 : 1))) * zw; Y = cy - std::max(-1.68f, std::min(1.62f, q.y)) * zh; };
    for (size_t i = 0; i + 1 < g.thrown_to.size(); i++) { const BcPitch& q = g.thrown_to[i]; float X, Y; at(q, X, Y); const bool ball = !pitch_strike(q); c.round(X - 64, Y - 58, 128, 128, 64, 0x000000, .45f); track_mark(c, X, Y, 58, ball, YEL, false); BcFont n = NO; if (ball) { n.rgb = 0xf4f4f2; n.size = 66; } c.centre(n, X, Y + (ball ? 24 : 28), std::to_string(i + 1)); }
    if (p) { float X, Y; at(*p, X, Y); track_mark(c, X, Y, 78, !pitch_strike(*p), YEL, true); }
    if (p && p->aimed) { BcPitch q = *p; q.x = p->aim[0]; q.y = p->aim[1]; float X, Y; at(q, X, Y); track_aim(c, X, Y, zw / 9, zh / 11, rgb); }
    y += 1134; const std::string k = p && p->kind >= 0 && p->kind < 15 ? KIND_OF[p->kind] : ""; const bool out = p && p->yours && p->call > 2 && p->exit > 0; const std::string w = out ? "EXIT VELO" : k; const int mph = !p ? 0 : out ? p->exit : p->mph;
    c.rect(9, y, 1332, 183, 0x070708); if (mph > 0) c.rect(846, y, 495, 183, YEL); c.rect(9, y, 1332, 6, RULE); c.left(fit(KI, w, mph > 0 ? 770 : 1250), 48, y + 129.7f, w);
    if (mph > 0) { const std::string s = std::to_string(mph); const float a = ink_of(IN, s), b = ink_of(UN, "MPH"), X = 1093.5f - (a + 14 + b) / 2; c.left(IN, X, y + 142, s); c.left(UN, X + a + 14, y + 139.5f, "MPH"); }
}
// The bases from above, above on the right, as Ripalda has drawn them ("Infield"): between two pitches the game's own camera on the runner who is the furthest inside
// (gs.cpp puts it there), while the ball is in play black; on the lines a dot for each runner. BD_K: how much larger than drawn; the numbers are pixels of a 4K picture
static constexpr float BD_K = 1.46f, BD_RX = 80 * BD_K, BD_RY = 76 * BD_K, BD_M = 26 * BD_K, BD_X = 1920 - 92.875f - 34 - BD_RX - 11 * BD_K, BD_Y = 43.6f + BD_RY + 11 * BD_K;
static void bar_line(BcCanvas& c, float x0, float y0, float x1, float y1, float w, uint32_t rgb, float a = 1) { const float dx = x1 - x0, dy = y1 - y0, l = std::max(1.f, std::sqrt(dx * dx + dy * dy)), nx = -dy / l * w / 2, ny = dx / l * w / 2; c.poly({x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny}, rgb, a); }
static constexpr float BC_X = 206, BC_Y = 202;                                   // the middle on its canvas of 412 x 404
static void rhomb(BcCanvas& c, float x, float y, float rx, float ry, uint32_t rgb, float a = 1) { c.poly({x, y - ry, x + rx, y, x, y + ry, x - rx, y}, rgb, a); }
static void bases_black(BcCanvas& c) { rhomb(c, BC_X, BC_Y, 157, 149, 0x000000); }
static void bases_frame(BcCanvas& c, uint32_t rgb) {
    const float P[5][2] = {{BC_X, BC_Y + 152}, {BC_X + 160, BC_Y}, {BC_X, BC_Y - 152}, {BC_X - 160, BC_Y}, {BC_X, BC_Y + 152}};
    for (int i = 0; i < 4; i += 3) { bar_line(c, P[i][0], P[i][1] + 14, P[i + 1][0], P[i + 1][1] + 14, 10, 0x000000, .4f); bar_line(c, P[i][0], P[i][1] + 9.5f, P[i + 1][0], P[i + 1][1] + 9.5f, 8.4f, rgb); }      // the school below the foul lines
    for (int i = 0; i < 4; i++) { const float dx = i == 0 || i == 3 ? 0 : 0; (void)dx; const float nx = (i == 0 || i == 1 ? -1 : 1) * 3.4f, ny = (i == 0 || i == 3 ? -1 : 1) * 3.6f; bar_line(c, P[i][0] + nx, P[i][1] + ny, P[i + 1][0] + nx, P[i + 1][1] + ny, 9, 0x000000); }      // black inside
    for (int i = 0; i < 4; i++) bar_line(c, P[i][0], P[i][1], P[i + 1][0], P[i + 1][1], 8.6f, 0x12110f);
    for (int i = 0; i < 4; i++) bar_line(c, P[i][0], P[i][1], P[i + 1][0], P[i + 1][1], 5, i == 0 || i == 3 ? 0xf3f0e6 : 0xe6e2d8);
    for (int i = 1; i < 4; i++) { const float x = P[i][0], y = P[i][1]; rhomb(c, x, y + 4, 17.6f, 16.4f, 0x12110f); rhomb(c, x, y, 17.4f, 16.2f, 0x12110f); rhomb(c, x, y + 2.4f, 14.4f, 13.4f, 0x5a5852); rhomb(c, x, y, 14.6f, 13.4f, 0xd6d2c8); rhomb(c, x, y - 1.2f, 13.4f, 12.0f, 0xf6f4ee); }
    { const float x = P[0][0], y = P[0][1]; auto H = [&](float w, float t, float m, float b, uint32_t k) { c.poly({x - w, y + t, x + w, y + t, x + w, y + m, x, y + b, x - w, y + m}, k); }; H(17, -9.4f, 6, 18.6f, 0x12110f); H(14.6f, -6.6f, 5.4f, 15.6f, 0x5a5852); H(14.6f, -7, 3.6f, 13, 0xd9d6cc); H(13.4f, -6, 2.4f, 10.6f, 0xf6f4ee); }
}
static void bases_dot(BcCanvas& c, uint32_t rgb) { for (int i = 3; i > 0; i--) { const float R = 15.5f + i; c.round(28 - R, 31.5f - R, 2 * R, 2 * R, R, 0x000000, .2f); } c.circle(28, 28, 17.2f, 0x12110f); c.circle(28, 28, 16, 0xffffff); c.circle(28, 28, 12.6f, rgb); }      // 56 x 60
struct LiveView { float x, y, w, h; bool show; } g_lv; static std::vector<BcQuad> s_lq; std::atomic<bool> g_live_view{false}, g_quick_menu{false}, g_quick_left{false}; static uint32_t s_quick_card = 0;      // s_quick_card: when a player's card of the quick menu was last seen in the corner of the score bug
// ---------------------------------------------------------------- when what is shown
// A thread of its own draws the pictures (a panel takes longer than a frame); until one is ready the old one stays, or nothing if it said something else.
struct BcJob { std::string key; std::function<void(BcCanvas&)> draw; float unit, x, y, w, h, kx, ky; std::vector<uint32_t> px; int pw = 0, ph = 0; std::atomic<bool> done{false}, dead{false}; void run() { if (dead) return; BcCanvas c(x, y, w, h, kx / unit, ky / unit); draw(c); c.finish(px); pw = c.w; ph = c.h; done = true; } };
struct BcTex { double used = 0; unsigned id = 0; std::string key; int w = 0, h = 0; bool now = false; std::shared_ptr<BcJob> job; };      // now: it shows what was asked for
static std::map<int, BcTex> s_tex; bool g_bc_wait = false;               // g_bc_wait: recordings and tests, everything at once
static void work(std::shared_ptr<BcJob> j) {
    static std::mutex* mx = new std::mutex; static std::condition_variable* cv = new std::condition_variable; static auto* q = new std::deque<std::shared_ptr<BcJob>>; static bool on = false;       // (never taken down: the thread may outlive the program's end)
    std::lock_guard<std::mutex> l(*mx); q->push_back(std::move(j)); cv->notify_one(); if (on) return; on = true;
    for (int n = std::max(1, std::min(5, (int)std::thread::hardware_concurrency() / 3)); n-- > 0;) std::thread([] { extern void host_paint_thread(); host_paint_thread(); for (;;) { std::shared_ptr<BcJob> j; { std::unique_lock<std::mutex> l(*mx); cv->wait(l, [] { return !q->empty(); }); j = q->front(); q->pop_front(); } j->run(); } }).detach();
}
// make() gives the drawing with copies of all it needs; it is only asked when a new picture is due
static std::map<int, int> s_made;                                        // how often each was drawn anew, for the log (999: the film)
std::string bc_made() { std::string o; static const int lim = std::getenv("MVP_FRAMES") ? 5 : 40; for (auto& m : s_made) if (m.second > lim) o += (o.empty() ? "; graphics made anew:" : ",") + (" " + std::to_string(m.first) + " x" + std::to_string(m.second)); s_made.clear(); return o; }
template <class F> static BcTex& picture(int n, const std::string& key, float unit, float x, float y, float w, float h, float kx, float ky, F make) {
    BcTex& t = s_tex[n]; const std::string k = key + "|" + std::to_string(kx) + "," + std::to_string(ky);
    if (static const bool log = std::getenv("MVP_BCLOG") != nullptr; log) { extern u64 g_gs_frame; static std::map<int, std::pair<u64, std::string>> last; static std::set<std::string> told; auto& l = last[n]; if (l.first == g_gs_frame + 1 && l.second != k && told.insert(std::to_string(n) + l.second.substr(0, 6) + k.substr(0, 6)).second) fprintf(stderr, "[bc] slot %d is asked for two pictures at once: %.60s / %.60s\n", n, l.second.c_str(), k.c_str()); l = {g_gs_frame + 1, k}; }      // (two that share a place throw each other out in every picture)
    if (t.job && t.job->done) { s_made[n]++; if (t.id) gpu_tex_free(t.id); t.id = gpu_tex_create(t.job->px.data(), t.job->pw, t.job->ph); t.w = t.job->pw; t.h = t.job->ph; t.key = t.job->key;
        if (n == 115 || n == 106) { static int said = 0; const std::vector<uint32_t>& q = t.job->px; size_t lit = 0; for (size_t i = 0; i < q.size(); i += 997) lit += (q[i] >> 24) > 0 && (q[i] & 0xffffff); if (said++ < 12) fprintf(stderr, "[art] %s: %d x %d, texture %u, %zu of %zu dots looked at have a colour\n", n == 115 ? "cover picture" : "field", t.w, t.h, t.id, lit, (q.size() + 996) / 997); }
        t.job.reset(); }
    { static const auto t0 = std::chrono::steady_clock::now(); const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() + 1; const bool stale = t.id && t.key != k && ms - t.used > 400; t.used = ms; if (stale && !g_bc_wait) { gpu_tex_free(t.id); t.id = 0; } }       // what it showed the last time it was seen is long over: rather nothing for a moment
    t.now = t.id && t.key == k; if (t.now || t.job) return t;
    auto j = std::make_shared<BcJob>(); j->key = k; j->draw = make(); j->unit = unit; j->x = x; j->y = y; j->w = w; j->h = h; j->kx = kx; j->ky = ky; t.job = j;
    if (g_bc_wait) { j->run(); return picture(n, key, unit, x, y, w, h, kx, ky, make); }
    work(j); return t;
}
// Something that moves from picture to picture. One picture takes longer to draw than it is to be seen, so they are drawn ahead, by several threads at once, and each is shown
// at its moment (i: 60 a second). The first ones need a little time: who starts one of these begins with a negative i.
struct BcFilm { std::string kind, key; std::map<int, std::shared_ptr<BcJob>> ahead; BcTex cur; int at = -1; void clear() { for (auto& j : ahead) j.second->dead = true; ahead.clear(); } };
static BcFilm s_film; static const int FILM_LEAD = 8, FILM_AHEAD = 16;
template <class F> static const BcTex* film(const std::string& kind, const std::string& what, int i, int last, float unit, float x, float y, float w, float h, float kx, float ky, F make) {
    BcFilm& f = s_film; const std::string key = kind + "|" + what + "|" + std::to_string(kx) + "," + std::to_string(ky); if (f.kind != kind) { f.clear(); f.kind = kind; f.at = -1; if (f.cur.id) gpu_tex_free(f.cur.id); f.cur = BcTex(); }
    if (f.key != key) { f.clear(); f.key = key; }                                                                       // (it says something else now: the pictures to come are drawn again, the last one stays until then)
    if (i > last) return nullptr;
    const int from = std::max(0, i); for (int n = from; n <= std::min(last, from + (g_bc_wait ? 0 : FILM_AHEAD)); n++) if (n > f.at || g_bc_wait) if (auto& j = f.ahead[n]; !j) { j = std::make_shared<BcJob>(); j->draw = make(n); j->unit = unit; j->x = x; j->y = y; j->w = w; j->h = h; j->kx = kx; j->ky = ky; if (g_bc_wait) j->run(); else work(j); }
    if (i >= 0) { auto best = f.ahead.end(); for (auto j = f.ahead.begin(); j != f.ahead.end() && j->first <= i; ++j) if (j->second->done) best = j;
        if (best != f.ahead.end()) { BcJob& j = *best->second; s_made[999]++; if (f.cur.id) gpu_tex_free(f.cur.id); f.cur.id = gpu_tex_create(j.px.data(), j.pw, j.ph); f.cur.w = j.pw; f.cur.h = j.ph; f.at = best->first; const int upto = f.at; for (auto q = f.ahead.begin(); q != f.ahead.end() && q->first <= upto;) { q->second->dead = true; q = f.ahead.erase(q); } } }
    f.cur.now = true; return f.cur.id ? &f.cur : nullptr;
}
struct BcShow { uint32_t from = 0, seen = 0; float a = 0; int age(uint32_t now, float A) { if (now - seen > 12) from = now; seen = now; a = A; return (int)(now - from); } };     // how long something stands there
static std::vector<BcQuad> s_q;
static bool s_late = false;                                             // something that belongs there isn't drawn yet
static void quad(const BcTex& t, float x, float y, float kx, float ky, float a, float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1, bool old = false) {      // old: rather the last one than nothing
    if (!t.now) s_late = true; if (!t.id || (!t.now && !old)) return;
    x = std::round(x * kx) / kx; y = std::round(y * ky) / ky; const float w = t.w / kx, h = t.h / ky; if (u1 > u0 && v1 > v0 && a > 0) s_q.push_back({t.id, t.w, t.h, x + u0 * w, y + v0 * h, (u1 - u0) * w, (v1 - v0) * h, u0, v0, u1, v1, a});
}
static BcShow S[18], S11;
// The score bug belongs to the picture as long as there is a game: it comes with the first look at the batter and stays, through the pitch, the play and what follows, until
// one of the big cards takes its place. The game itself takes its own away with every ball that is hit and brings it back for the next pitch.
struct BcFade { float v = 0; uint32_t at = 0; void go(uint32_t now, bool on, float ticks) { const uint32_t d = now - at; at = now; if (g_bc_wait) v = on; else if (d > 30) { if (d > 600 || !on) v = 0; } else v = std::min(1.f, std::max(0.f, v + (on ? 1.f : -1.f) * (float)d / ticks)); } };
static struct {
    bool on = false; uint32_t drawn = 0, plate = 0; BcFade bug, report, track, live; BcMan shown;            // plate: who has had his big plate; shown: whose report hangs there
    int half = -1, first = 0; bool rec = false; uint32_t rec_at = 0;                                // the records: they come up after the first pitch of each half
    uint32_t open = 0, hr = 0; int side = 0, before = 0; uint32_t man = 0; std::string name;       // open: since when the bug opens; hr: the home run that is shown, whose, by whom; before: his home runs when he came to bat
    int runs[2] = {-1, -1}, was[2] = {0, 0}; uint32_t roll[2] = {0, 0};                          // the score as it is shown, before, since when it changes
} s_up;
static std::string ordinal(int n) { const int k = n % 100; return std::to_string(n) + (k > 10 && k < 14 ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th"); }
static std::string bug_key(const BcGame& g, bool logo) {
    const BcTeam &A = g.team[0], &B = g.team[1]; char k[200]; snprintf(k, sizeof k, "%d %d %x %d %d %x %d %d %d %d %d %d %d %d %d ", A.runs, A.rank, A.c1, B.runs, B.rank, B.c1, g.inning, g.bottom, g.outs, g.balls, g.strikes, g.bases, g.pitches, g.timeout, logo);
    return k + A.school + A.abbr + B.school + B.abbr + g.event + (g.plain ? A.record + A.within + B.record + B.within + char('0' + g.net) + (s_up.rec ? "r" : "h") : g.kind + char('0' + g.net));
}
static void score(float a, float open, float kx, float ky) {                  // open: how far the batter's report has come out from under the bug
    const BcGame& g = g_bc; const uint32_t now = g.clock; const float x = std::round(93.5f * kx) / kx, y = std::round(43.5f * ky) / ky; const BcTeam& T = g.team[g.bottom ? 1 : 0]; char k[200];
    const BcMan& m = s_up.shown; bool logo = (!g.balls && !g.strikes && !g.pitch_at) || g.over;
    if (g.plain) {
        const int h = g.inning * 2 + g.bottom; if (h != s_up.half || g.thrown < s_up.first) { s_up.half = h; s_up.first = g.thrown; s_up.rec = false; s_up.rec_at = 0; }
        if (!s_up.rec && g.thrown > s_up.first && !g.flying && !(s_up.hr && ((int)(now - s_up.hr)) / 2.f - 4 < HR_END)) { s_up.rec = true; s_up.rec_at = now + (g_bc_wait ? 0 : FILM_LEAD); } logo = !s_up.rec || g.over;
    }
    const bool shows = s_up.rec && !(g.team[0].record.empty() && g.team[1].record.empty());
    if (m.key) {
        snprintf(k, sizeof k, "%x %x ", m.key, T.c1); const BcTex& t = picture(1, k + T.abbr + m.first + m.last + m.today + m.season, 8, 0, 560, 3463, 844, kx, ky, [&] { return [=](BcCanvas& c) { report(c, T, m); }; });
        if (open > 0) { const float skip = std::round((1 - ease(open)) * t.h) / std::max(1, t.h); quad(t, x, y + 70 - skip * t.h / ky, kx, ky, a, 0, skip); }
    }
    // is something about it moving? n: pictures since then, 60 a second; below 0 it is about to
    struct Move { bool open = false, hr = false, flip = false, roll[2] = {false, false}; int o = 0, h = 0, f = 0, r[2] = {0, 0}; } M; int last = -1, i = 0; std::string kind;
    const int no = s_up.open ? (int)(now - s_up.open) : 9999, nh = s_up.hr ? (int)(now - s_up.hr) - 8 : 9999, nf = s_up.rec && s_up.rec_at ? (int)(now - s_up.rec_at) : 9999, EO = (int)(2 * OPEN), EH = (int)(2 * HR_END); const float fh = nh / 2.f, fo = no / 2.f;
    auto adds = [&](bool& on, int& at, int n, int end) { if (n >= end || n < -30) return; on = true; at = n; last = std::max(last, end - n); };       // last: so many pictures from now on
    adds(M.open, M.o, no, EO); adds(M.hr, M.h, nh, EH); if (g.plain) adds(M.flip, M.f, nf, 46); for (int t = 0; t < 2; t++) if (s_up.roll[t]) adds(M.roll[t], M.r[t], (int)(now - s_up.roll[t]), 70);
    const bool hr = M.hr && nh >= -8, moves = last > 0;
    const bool gun = now - g.mph_at < 190; auto pose = [g, M, shows, was0 = s_up.was[0], was1 = s_up.was[1], side = s_up.side, gun](int d) {        // d: so many pictures from now on
        BugPose P; const float fh = (M.h + d) / 2.f, fo = (M.o + d) / 2.f, fr = (M.f + d) / 2.f; const bool hr = M.hr && fh >= 0 && fh < HR_END; if (hr) P = homer(fh, side); else if (M.open && fo < OPEN) P = opening(std::max(0.f, fo), g);
        if (g.plain && s_up.rec) { const float r = M.flip ? fr : 1000; const float up = ramp1(r, 7, 21), top = ramp1(r, 7, 15.5f); P.rec = shows ? .75f * up + .25f * soft(up) : 0; if (shows) P.top *= 1 - top; if (r < 23) P.flip = ramp1(r, 1.5f, 8); }           // (measured on Ripalda's recording: both go at an even pace, the line above is gone first)
        for (int t = 0; t < 2; t++) if (const int n = M.r[t] + d; M.roll[t] && n < 70) { auto& q = P.t[t]; q.was = t ? was1 : was0; q.roll = std::max(0, n) / 24.f; if (!hr) q.color = std::max(q.color, std::min(1.f, std::max(0, n) / 10.f) * (1 - ramp1((float)n, 40, 70))); }
        if (!gun && !(hr && fh < 12)) P.speed = 0; else if (!hr) P.speed = 1;
        return P; };
    static bool fresh = false;                   // the last picture of an animation is newer than the still one: it stands until that is drawn (and only then: later it would show an old score for a moment)
    const std::string key = bug_key(g, logo); bool drawn = false, waits = false;                // waits: its first picture isn't drawn yet, the last still one stays
    if (moves) {
        // counted from the start of what began first, so that a picture keeps its number
        static uint32_t base = 0; static bool running = false; static uint32_t seen = 0; if (!running || now - seen > 20) { base = now - (M.hr ? M.h : M.open ? M.o : M.flip ? M.f : M.roll[0] ? M.r[0] : M.r[1]); running = true; } seen = now;
        snprintf(k, sizeof k, "%u %u %u %u %u %d", s_up.open, s_up.hr, s_up.rec_at, s_up.roll[0], s_up.roll[1], gun); kind = std::to_string(base); i = (int)(now - base); const int end = i + last - 1; const std::string name = s_up.name; const float up = std::floor(80 * ky / 8) * 8 / ky;       // (whole pixels, so that it stands where the still picture does)
        const BcTex* A = film(kind, k + key, i, end, 8, 0, -up, 4880, 560 + up, kx, ky, [&](int n) { const BugPose P = pose(n - i); const float f = (M.h + n - i) / 2.f; const bool h = M.hr && f >= 0 && f < HR_END; return [=](BcCanvas& c) { c.oy -= P.y; bug(c, g, logo || P.flip >= 0, P); if (h) homer_sign(c, f, name); }; });
        if (A) { quad(*A, x, y - up / 8, kx, ky, a, 0, 0, 1, 1, true); drawn = true; fresh = true; } s_late = false; if (end - i > 12 && !(M.open && no < 0)) { if (!drawn && !M.open) { waits = true; BcTex& t = s_tex[0]; quad(t, x, y, kx, ky, a, 0, 0, 1, 1, true); s_late = false; } drawn = true; } else if (M.open && no < 0) drawn = true;
    }
    const BcTex* still = nullptr; if (!moves || last < 40) still = &picture(0, key, 8, 0, 0, 4880, 560, kx, ky, [&] { BugPose Q; Q.rec = g.plain && shows; Q.top = 1 - Q.rec; return [=](BcCanvas& c) { bug(c, g, logo, Q); }; });
    if (still && still->now && !drawn) fresh = false;
    if (!drawn && still) { if (!still->now && fresh && s_film.cur.id) { const float up = std::floor(80 * ky / 8) * 8 / ky; quad(s_film.cur, x, y - up / 8, kx, ky, a, 0, 0, 1, 1, true); } else quad(*still, x, y, kx, ky, a, 0, 0, 1, 1, true); }
    if ((!moves || waits) && g.mph > 0 && now - g.mph_at < 190) {                                       // wipes in from the left, and out the same way
        const uint32_t n = now - g.mph_at; const float px = std::floor(4169 * kx / 8) * 8 / kx, py = std::floor(288 * ky / 8) * 8 / ky;       // (whole pixels from the corner of the bug: its stroke goes on in this picture)
        quad(picture(2, std::to_string(g.mph), 8, px, py, 4880 - px, 560 - py, kx, ky, [&] { return [=](BcCanvas& c) { speed(c, g.mph); }; }), x + px / 8, y + py / 8, kx, ky, a, n > 180 ? ease((n - 180) / 10.f) : 0, 0, ease(n / 10.f));
    }
    // how far it went, beside the bug once it is itself again
    if (const float f = fh - HR_END - 8; s_up.hr && f > 0 && f < 230 && !(g.mph_at > s_up.hr + 60)) {      // (gone with the next pitch)
        std::string s; if (g.exit_mph > 0) { snprintf(k, sizeof k, "Exit Velocity: %.1f MPH", g.exit_mph); s = k; } if (g.feet > 0) { if (!s.empty()) s += "  |  "; s += "Distance: " + std::to_string(g.feet) + " ft"; }
        if (!s.empty()) { const float e = f < 24 ? f : std::min(24.f, (230 - f) * 2); const BcTeam& H = g.team[s_up.side]; snprintf(k, sizeof k, "%.1f %x ", e, H.c1); quad(picture(11, k + s, 8, 0, 0, fact_len(s) + 8, 560, kx, ky, [&] { return [=](BcCanvas& c) { fact(c, H, s, e); }; }), x + std::round(612.5f * kx) / kx, y, kx, ky, a, 0, 0, 1, 1, true); }
    }
}
static struct { std::atomic<int> want{0}, side{0}; std::atomic<bool> open{false}; int kind = 0, team = 0; bool caps = false; float n = 0, o = -1; double last = 0; unsigned shot = 0; int sw = 0, sh = 0; } s_gate; static bool s_gate_out = false; static float s_tick = 0; static float lift();
#include "bc_classic.inc"
#include "bc_ticker10.inc"
// ---------------------------------------------------------------- the pitches to choose from, as Ripalda has drawn them: a tag for each button. Numbers: pixels of a 4K picture
static const char* const PT_NAME[15] = {"4-SEAM", "CHANGEUP", "CURVEBALL", "KNUCKLEBALL", "SCREWBALL", "SINKER", "SLIDER", "SPLITTER", "2-SEAM", "CUTTER", "CIRCLE CHANGE", "FORKBALL", "KNUCKLE CURVE", "PALMBALL", "SLURVE"};
// A button that is not the PlayStation's own (pad_icons.h), as large as fits into w x h around x, y; false: it is, and the caller draws it as ever. n: 0 cross, circle, square, triangle, R1, L1, L3, 7 R2, R3, START
static std::string bk() { return "|" + std::to_string(pad_pics_serial()); }          // for the names of pictures with buttons in them
static bool key_pic(BcCanvas& c, int n, float x, float y, float w, float h, uint32_t disc, uint32_t sign) {
    static const int I[10] = {IC_CROSS, IC_CIRCLE, IC_SQUARE, IC_TRIANGLE, IC_R1, IC_L1, IC_L3, IC_R2, IC_R3, IC_OPTIONS}; extern int control_style_ic(int ic); const int ic = n == 5 ? control_style_ic(I[n]) : I[n]; if (pad_pics() == PIC_PS && ic != IC_L3 && ic != IC_R3) return false; const int X0 = (int)std::floor(c.X(x - w / 2)) - 1, Y0 = (int)std::floor(c.Y(y - h / 2)) - 1, W = (int)std::ceil(w * c.kx) + 3, H = (int)std::ceil(h * c.ky) + 3;
    const float ox = x - w / 2 - (X0 / c.kx + c.ox), oy = y - h / 2 - (Y0 / c.ky + c.oy); { UiMask m(W, H); pad_pic(m, ic, ox, oy, w, h, c.kx, c.ky, true); c.mask(m, X0, Y0, sign); } UiMask m(W, H); pad_pic(m, ic, ox, oy, w, h, c.kx, c.ky); c.mask(m, X0, Y0, disc); return true;
}
static void pad_key(BcCanvas& c, int n, float x, float y, float r, uint32_t disc, uint32_t sign) {          // cross, circle, square, triangle, R1
    if (key_pic(c, n, x, y, r * 2.24f, r * 1.86f, disc, sign)) return;
    const float k = r / 33;
    if (n == 4) { c.round(x - 38 * k, y - 24 * k, 76 * k, 48 * k, 13 * k, disc); c.rect(x - 38 * k, y + 8 * k, 14 * k, 8 * k, disc); BcFont F = {"poppins-700", 32.3f * k, 1, 0, sign}; c.centre(F, x, y + 11.4f * k, "R1"); return; }
    c.circle(x, y, r * .93f, disc); auto line = [&](float x0, float y0, float x1, float y1) { bar_line(c, x + x0 * k, y + y0 * k, x + x1 * k, y + y1 * k, 5.6f * k, sign); };
    if (n == 0) { line(-11, -11, 11, 11); line(-11, 11, 11, -11); } else if (n == 1) { c.circle(x, y, 15.4f * k, sign); c.circle(x, y, 9.8f * k, disc); }
    else if (n == 2) { c.rect(x - 14 * k, y - 14 * k, 28 * k, 28 * k, sign); c.rect(x - 8.6f * k, y - 8.6f * k, 17.2f * k, 17.2f * k, disc); }
    else { auto T = [&](float h, uint32_t q) { c.poly({x, y - 2 * k - h * 1.0f, x + h * .98f, y - 2 * k + h * .72f, x - h * .98f, y - 2 * k + h * .72f}, q); }; T(18.5f * k, sign); T(8.8f * k, disc); }
}
static std::string mph_of(const BcSlot& p) { return p.hi <= 0 ? "" : p.lo < p.hi ? std::to_string(p.lo) + "\x96" + std::to_string(p.hi) : std::to_string(p.hi); }
static void pitch_tag(BcCanvas& c, int n, bool lit, uint32_t rgb, const BcSlot& p) {                      // 416 x 166, the tag at 18, 18
    const bool right = n == 2 || n == 3; for (int i = 6; i > 0; i--) c.round(18 - i * 2.2f, 24 - i * 2.2f, 380 + i * 4.4f, 122 + i * 4.4f, 10 + i * 2.f, 0x000000, .045f);
    c.round(18, 18, 380, 122, 10, 0xefeee5); c.round(20.6f, 20.6f, 374.8f, 116.8f, 8, 0xcac5b7, 0x827e76, 1); c.round(27, 27, 362, 104, 5, 0x141313);
    const float K = 18 + (right ? 270 : 14), N = 18 + (right ? 14 : 114), y = 32; c.round(K, y, 96, 94, 2, lit ? 0xf0ece0 : 0x33302b, lit ? 0xd7d2c4 : 0x171614, 1); pad_key(c, n, K + 48, y + 47, n == 4 ? 34.6f : 33, lit ? rgb : 0xe9e5d9, lit ? 0xefebdf : 0x252320);
    if (lit) { c.rect(N, y, 252, 48, rgb); c.rect(N, y + 48, 252, 46, mix(rgb, .71f)); } else { c.round(N, y, 252, 48, 2, 0xedeadd, 0xdedacd, 1); uint32_t z = 77 + n; for (int i = 0; i < 260; i++) { z = z * 1664525 + 1013904223; c.rect(N + (z >> 8 & 1023) * 248 / 1024.f, y + (z >> 18 & 63) * 46 / 64.f, 1.5f + (z & 3), 1, z & 16 ? 0xffffff : 0x9a9484, .16f); } }
    const std::string s = p.kind >= 0 && p.kind < 15 ? PT_NAME[p.kind] : "", m = mph_of(p); static const BcFont F = {"poppins-800", 35.8f, 1, -13, 0x211f1c}, G = {"poppins-600", 32, 1, 0, 0xfffdf7}; BcFont f = fit(F, s, 234); if (lit) f.rgb = 0xf9f5ed; c.centre(f, N + 126, 68.7f, s); if (!m.empty()) c.centre(G, N + 126, 114.8f, m + " MPH");
}
static void pitch_bar(BcCanvas& c) {                                              // 628 x 126, the bar at 18, 18
    for (int i = 6; i > 0; i--) c.round(18 - i * 2.2f, 23 - i * 2.2f, 592 + i * 4.4f, 82 + i * 4.4f, 6 + i * 2.f, 0x000000, .04f); c.round(18, 18, 592, 82, 5, 0xe2ded2); c.round(20.6f, 20.6f, 586.8f, 76.8f, 3, 0x0d0e0d);
    static const BcFont L = {"poppins-600", 33.1f, .784f, 0, 0xfffdf7}, C = {"poppins-600", 33, .7316f, 0, 0xfffdf7}; c.left(L, 41.5f, 71.3f, "ENERGY"); c.left(C, 304, 71.3f, "CONFIDENCE"); c.rect(156, 50, 124, 18, 0x56534e); c.rect(472, 50, 116, 18, 0x56534e);
}
static const char* pad_shoulder() { extern int control_style_ic(int); return control_style_ic(IC_L1) == IC_L2 ? "L2" : "L1"; }      // what the pickoff is on
static void pitch_help(BcCanvas& c, bool pick) {                   // 234 x 56: what else a button does
    c.round(0, 0, 234, 56, 1.5f, 0x100f0e); static const BcFont K = {"poppins-800", 27, 1, 0, 0x252320}, T = {"poppins-700", 32.5f, .974f, -12, 0xe9e5d9}; if (!key_pic(c, pick ? 5 : 6, 38, 28, 52, 40, 0xe9e5d9, 0x252320)) { c.round(14, 9, 48, 38, 6, 0xe9e5d9); c.centre(K, 38, 38, pad_shoulder()); } const std::string s = pick ? "PICK OFF" : "ASK KYLE"; c.left(fit(T, s, 148), 74, 39.5f, s);
}
#include "bc_tags.inc"
#include "bc_zone.inc"
static bool s_menu_left = false; void bc_side(bool left) { s_menu_left = left; }
static void pitches(float a, bool card, float kx, float ky) {
    static struct { uint32_t from = 0, gone = 0, pick = 0; int chosen = -1; bool on = false; float conf = 0, energy = 0; BcGame g; } M; const BcGame& g = g_bc; const uint32_t now = g.clock; const BcShow& W = S11;
    if (g_quick_menu) { M.on = false; M.from = 0; M.chosen = -1; return; }      // (they stood over the quick menu for a moment when it opened. Once it is closed they come in again)
    const bool on = W.from && now - W.seen <= 3 && !card && !g.replay && !g.paused && g.slots > 0; const uint32_t rgb = clear_of_dark(g.team[g.bottom ? 0 : 1].c1);
    if (g.replay || g.paused || g.between || g.phase < 4 || g.phase > 6 || g.outs > 2) { M.on = false; M.from = 0; M.chosen = -1; return; }                    // (gone at once, not faded: the game's clock may stand)
    if (on && !M.on && (M.chosen < 0 || now - M.pick > 40)) { M.on = true; M.from = now; M.chosen = -1; M.conf = M.energy = 0; } if (!on && M.on) { M.on = false; M.gone = now; } if (M.on) M.g = g;
    { static bool not_his = false; if (!on) not_his = false; if (M.on && g.chosen >= 0 && now - M.from < 8) not_his = true; if (not_his) { M.on = false; M.from = 0; M.chosen = -1; return; } }      // (the game's own pitcher has made up his mind the moment he is asked: a white box used to flash where one of the signs would have come)
    if (g.chosen >= 0 && g.chosen < M.g.slots && M.chosen < 0 && (M.on || now - M.gone < 8)) { M.chosen = g.versus ? 9 : g.chosen; M.pick = now; }      // (with somebody playing against him, nothing tells which one it is: they all go)
    if (!M.from) return; const int t = (int)(now - M.from), c = M.chosen >= 0 ? (int)(now - M.pick) : -1, o = M.on || c >= 0 ? 0 : (int)(now - M.gone); if (o > 12 || c > 46) { if (!M.on) return; if (c > 46) return; }
    const BcGame& G = M.g; auto lerp = [&](float& v, float to) { v += (to - v) * .16f; }; float mean = 0; for (int i = 0; i < G.slots; i++) mean += G.slot[i].conf / G.slots; if (t > 9) { lerp(M.energy, G.energy); lerp(M.conf, c >= 0 && M.chosen < G.slots ? G.slot[M.chosen].conf : mean); }
    auto back = [](float k) { k = std::min(1.f, std::max(0.f, k)) - 1; return 1 + 2.1f * k * k * k + 1.1f * k * k; }; auto lin = [](float k) { return std::min(1.f, std::max(0.f, k)); }; const bool wait = g_bc_wait; const float T_ = wait ? 100 : (float)t; char k[96];
    auto put = [&](const BcTex& p, float cx, float cy, float s, float al, float u0 = 0, float u1 = 1, bool old = true) { if (!p.now) s_late = true; if (!p.id || (!p.now && !old) || al <= 0 || u1 <= u0) return; const float w = p.w / kx * s, h = p.h / ky * s; s_q.push_back({p.id, p.w, p.h, cx - w / 2 + u0 * w, cy - h / 2, (u1 - u0) * w, h, u0, 0, u1, 1, std::min(1.f, al) * a}); };
    auto solid = [&](int n, uint32_t rgb) -> const BcTex& { char b[20]; snprintf(b, sizeof b, "s%x", rgb); return picture(n, b, 1, 0, 0, 16, 16, 1, 1, [&] { return [=](BcCanvas& c) { c.rect(0, 0, 16, 16, rgb); }; }); };
    auto bar = [&](int n, float x, float y, float w, float h, float v, uint32_t col, float al) { const BcTex& p = solid(n, col); if (p.id && v > 0) s_q.push_back({p.id, p.w, p.h, x, y, w * std::min(1.f, v), h, 0, 0, 1, 1, al * a}); };
    const uint32_t green = G.energy > .5f ? 0xb6d491 : G.energy > .25f ? 0xe6cf6a : 0xd9705c; const float shut = 1 - lin(o / 8.f), MX = s_menu_left ? -1 : 1, at = s_menu_left ? 1584 - 624 : 0; (void)MX;        // the whole set stands on the other side for a pitcher whose camera is there
    static float aside = 0; {                                              // clear of the men at the plate, whatever the camera: further out, as far as there is room
        const float need = g.plate[1] <= g.plate[0] || g.plate[1] - g.plate[0] > .6f ? 0 :      // (from behind the plate the zone is all there is in the middle: they stand between it and the edge)
             std::min(classic() ? 100.f : 118.f, std::max(0.f, s_menu_left ? (classic() ? 606 : 532) - g.plate[0] * 1920 : g.plate[1] * 1920 - (classic() ? 1314 : 1388))); if (t < 2) aside = need; else if (M.on) aside += (need - aside) * .12f; }
    auto place = [&](float x) { return x / 2 + (s_menu_left ? -2 * 624 - aside : aside) + 0 * at; };
    if (classic()) { pt_show(G, T_, c, M.chosen, shut, M.energy, M.conf, aside, s_menu_left, a, kx, ky); return; }
    {
        static const float P[5][2] = {{2974, 1114}, {3180, 974}, {2776, 974}, {2776, 834}, {3180, 834}}, D[5][2] = {{0, 1}, {1, .15f}, {-1, .15f}, {-.8f, -.8f}, {.8f, -.8f}}; static const float WAIT[5] = {0, 3, 5, 7, 9}; const float up = s_menu_left ? -52 : 0;
        {   const float e = lin((T_ - 10) / 12), q = 1 - (1 - e) * (1 - e) * (1 - e), al = q * shut * (c < 0 ? 1 : 1 - lin((c - (M.chosen > 4 ? 0 : 26)) / 10.f)), y = 779 / 2.f + up - 16 * (1 - q); put(picture(40, "bar", 2, 0, 0, 628, 126, kx, ky, [&] { return [=](BcCanvas& c) { pitch_bar(c); }; }), place(3170), y + 2, 1, al);
            bar(41, place(3012), y - 4.5f, 62, 9, M.energy, green, al); bar(42, place(3328), y - 4.5f, 58, 9, M.conf, 0x92bcdb, al); }
        for (int z = 0; z < 2; z++) for (int i = 0; i < G.slots && i < 5; i++) {
            const bool mine = i == M.chosen; if (mine != (z == 1)) continue; const float w = (T_ - WAIT[i]) / 14, e = back(w); float al = lin(w * 2.6f) * shut, s = .62f + .38f * e, dx = D[i][0] * 40 * (1 - e), dy = D[i][1] * 34 * (1 - e); if (o) s *= .9f + .1f * shut;
            if (c >= 0 && !mine) { const float q = lin(c / 9.f); al *= 1 - q; s *= 1 - .14f * q; dx += D[i][0] * 12 * q; dy += D[i][1] * 12 * q; } if (mine) { s *= 1 + .10f * lin(c / 4.f) * (1 - .6f * lin((c - 4) / 9.f)); const float q = ease((c - 32) / 12.f); al *= 1 - q; dy -= 14 * q; }
            const float cx = place(P[i][0] + 190) + dx, cy = (P[i][1] + 61) / 2 + up + dy; const BcSlot S = G.slot[i]; snprintf(k, sizeof k, "%d %d %d %d", i, S.kind, S.lo, S.hi);
            const BcTex& n = picture(30 + i, k + bk(), 2, 0, 0, 416, 166, kx, ky, [&] { return [=](BcCanvas& c) { pitch_tag(c, i, false, 0, S); }; }); snprintf(k, sizeof k, "%d %d %d %d %x", i, S.kind, S.lo, S.hi, rgb); const BcTex& l = picture(35 + i, k + bk(), 2, 0, 0, 416, 166, kx, ky, [&] { return [=](BcCanvas& c) { pitch_tag(c, i, true, rgb, S); }; });
            put(mine && l.id ? l : n, cx, cy + 2, s, al);
            const float f = (T_ - 24 - WAIT[i] * 1.6f) / 22; const BcTex& L = picture(43, "light", 2, 0, 0, 150, 122, kx, ky, [&] { return [=](BcCanvas& c) { for (int j = 0; j < 12; j++) c.poly({50.f + j * 3, 7, 80.f - j * 3 + 20, 7, 50.f - j * 3 + 20, 115, 0.f + j * 3 + 20, 115}, 0xffffff, .05f); }; });      // a light runs over them once they lie there
            if (f > 0 && f < 1 && c < 0 && !wait && L.id) { const float x0 = -75 + 190 * f, l0 = std::max(4.f, x0), l1 = std::min(186.f, x0 + 75); if (l1 > l0) s_q.push_back({L.id, L.w, L.h, cx - 95 + l0, cy - 30.5f, l1 - l0, 61, (l0 - x0) / 75, 0, (l1 - x0) / 75, 1, al * a}); }
            if (mine && c < 10) { const BcTex& w = picture(44, "flash", 2, 0, 0, 380, 122, kx, ky, [&] { return [=](BcCanvas& c) { c.round(0, 0, 380, 122, 10, 0xffffff); }; }); put(w, cx, cy, s, al * .75f * (1 - c / 10.f)); }
        }
        const float e = lin((T_ - 16) / 10), al = e * shut * (c < 0 ? 1 : 1 - lin(c / 8.f)), y = 641 + up + 8 * (1 - e); const bool L1 = G.pick_off; const BcTex &H = picture(45, "ask" + bk(), 2, 0, 0, 234, 56, kx, ky, [&] { return [=](BcCanvas& c) { pitch_help(c, false); }; }), &Q = picture(46, "pick" + bk(), 2, 0, 0, 234, 56, kx, ky, [&] { return [=](BcCanvas& c) { pitch_help(c, true); }; });
        const bool ask = G.ask; if (ask) put(H, place(3169 + (L1 ? 124 : 0)), y, 1, al); if (L1) put(Q, place(3169 - (ask ? 124 : 0)), y, 1, al);
    }
}
// The break between two halves, by the game's own count: 9 from the last out on (its replay, who is due up), 10 and 2 its pages until the next half. With 3 the first man walks up to the plate, and the game's end is 11
static bool in_break(const BcGame& g) { return g.phase == 9 || g.phase == 10 || g.phase == 2; }
// The ticker, over everything else (gs.cpp draws it last): between the halves, or always. Between the halves it is gone with the cut to the first man of the next one (bc_frame), before his card is there. Always: it comes up once, when the game begins, and from there on it stays where it is: through the
// breaks, the replays and the big pages; only the pause menu has one of its own in the same place
static void tickerline(const std::vector<BcFeed>& feed, float up, float a, float kx, float ky, float floor); static double gate_ms();
static void ticker_now(float kx, float ky) {
    static double last = 0; const double t = gate_ms(); const float d = (float)std::min(60., t - last); last = t; static std::vector<BcFeed> feed; static uint32_t match = 0; const BcGame& g = g_bc; const uint32_t now = g.clock; const int how = g_settings.ticker; if (g.match != match) { match = g.match; feed.clear(); } if (static uint32_t at = 0; !g.feed.empty() && (feed.empty() || now - at > 20)) { feed = g.feed; at = now; } if (g.paused) return;
    const bool on = !feed.empty() && (how == 2 ? s_tick > 0 || g.phase >= 2 : how == 1 && in_break(g) && !g.replay); s_tick = g_bc_wait ? on : std::min(1.f, std::max(0.f, s_tick + (on ? d : -d) / 420)); if (s_tick > 0) tickerline(feed, s_tick, 1, kx, ky, 1080);
}
static constexpr int TRACK_HIT = 280; static bool fh_running(uint32_t now) { const float f = (now - s_up.hr) / 2.f - 4; return f >= 0 && f < HR_END; }
static constexpr int LINE_IN = 34, LINE_FOR = 420, LINE_CARD = 280, LINE_BACK = 210; static uint32_t s_hr_seen = 0;       // ticks: until the line score comes, how long it and the card after it stay
static void pitches(float a, bool card, float kx, float ky);
static void tickerline(const std::vector<BcFeed>& feed, float up, float a, float kx, float ky, float floor); static double gate_ms(); static float lift() { return 100 * soft(s_tick); }      // what stands at the lower edge moves up for the ticker
// The line score between the halves. v: how far it has come, back: the game is there again for the next half
static void half_board(float v, bool back, bool line, const BcGame& g, float a, float kx, float ky) {
    if (classic()) cl_between(v, back, g, a, kx, ky); else if (line) {
        std::string k; for (int t = 0; t < 2; t++) { char b[80]; snprintf(b, sizeof b, "%d %x %d %d %d:", g.team[t].id, g.team[t].c1, g.team[t].runs, g.team[t].hits, g.team[t].errors); k += b; for (int v : g.line[t]) k += std::to_string(v) + ","; } k += std::to_string(g.half_inn * 2 + g.half_bot);
        const bool all = by_innings(g); k += all ? "i" : "r"; if (!all) { const int s = g.half_bot ? 0 : 1; k += std::to_string(g.up[s]); for (int i = 0; i < 3; i++) k += g.order[s][(g.up[s] + i) % 9].last + g.next[i]; } k += g.event + g.kind;
        static float before = 0; const bool coming = v > before; before = v;      // (while it comes nothing of the one before is to be seen)
        const float in = ease(v); const BcTex& p = picture(15, k, 4, 0, 0, SB_W, SB_H, kx, ky, [&] { return [=](BcCanvas& c) { all ? board_line(c, g) : board_rhe(c, g); }; });
        quad(p, 960 - SB_W / 8, 1080 - 60 - lift() - SB_H / 4 + 34 * (1 - in), kx, ky, a * std::min(1.f, v * 1.6f), 0, 0, 1, 1, !coming);
    }
}
static void always(float a, float kx, float ky) {
    const BcGame& g = g_bc; const uint32_t now = g.clock; auto seen = [&](int n) { return S[n].from && now - S[n].seen <= 12; }; bool card = false; for (int i = 3; i < 9; i++) card |= seen(i);
    static uint32_t match = 0; const bool anew = g.match != match; if (anew) { match = g.match; s_up = {}; s_tick = 0; s_lq.clear(); }
    // a half inning is over: the line score below, then who is up next, unless the game says that itself
    // (while a replay or the pause menu has the screen its time doesn't run). When the game comes back for the next half it is there once more, until the first pitch or the plate of the man at bat
    static uint32_t half = 0, out = 0, held = 0, back = 0, before = 0; static BcFade lf; if (g.half_at != half) { half = g.half_at; out = held = back = 0; } if ((g.replay || g.paused) && now - before < 60) held += now - before; before = now;
    const int n = half && !g.done ? (int)(now - half - held) - LINE_IN : -1; const bool ready = g.phase >= 4 && g.phase <= 6; const bool next = g.bottom != g.half_bot || g.inning != g.half_inn, busy = seen(2) || seen(5) || seen(6) || seen(7) || seen(8) || seen(4), free = !g.replay && !g.paused && !busy;
    if (half && next && !back && (g.phase == 4 || g.phase == 3) && !g.replay && now - half < 6000) back = now; if (n >= 0 && n < LINE_FOR + LINE_CARD && (busy || back) && !out) out = now;
    const bool ahead = g.ahead.at && now >= g.ahead.at && !g.paused; static bool carried = false; if (ahead) carried = true; else if (lf.v <= 0) carried = false;       // (over the replay of the third out already, and from there into the break: one and the same board)
    const bool rest = free && n >= 0 && n < LINE_FOR && !back, again = free && back && now - back < (uint32_t)(classic() ? 330 : LINE_BACK) && g.phase < 4 && now - half < 6000; lf.go(now, rest || again || ahead, 14); if (!ahead && (g.replay || (next && ready))) lf.v = 0;      // (whoever goes on early has the field to himself at once)
    const bool line = lf.v > 0, mine = n >= LINE_FOR + 16 && n < LINE_FOR + LINE_CARD && !out && free && !(S[3].from && S[3].from >= half);
    card |= (line && (!back || ahead)) || mine;
    auto board = [&] { static BcGame q; if (g.ahead.at) { q = g; q.half_inn = g.ahead.inn; q.half_bot = g.ahead.bot; } half_board(lf.v, back != 0 && !carried, line, g.ahead.at ? q : g, a, kx, ky); };
    if (g.replay) { static uint32_t last = 0; static int pics = 0; pics = now - last < 60 || !last ? pics + 1 : 1; last = now; if (pics > 14 || s_up.bug.v <= 0) { s_up.bug.v = s_up.report.v = s_up.track.v = s_up.live.v = 0; s_up.bug.at = s_up.report.at = s_up.track.at = s_up.live.at = now; s_up.drawn = now; if (g_settings.ticker != 2) s_tick = 0; s_lq.clear(); g_lv.show = false; if (ahead || lf.v > 0) board(); return; } }       // (counted in pictures: the game's clock may stand)
    const bool view = seen(0), plate = seen(2) && (g.phase == 3 || g_bc_wait); static uint32_t since = 0, last = 0; if (!view || now - last > 30) since = now; last = now;       // (while the park is shown the game has its own one up for a moment, and takes it down again)
    if ((view && (now - since >= 45 || g.phase == 5 || g.phase == 6 || g.flying) || plate) && !s_up.on && !card && !g.between && !g.replay) { s_up.on = true; static uint32_t opened = 0, half0 = 0, match0 = 0; if (!opened || opened > now || half0 != g.half_at || match0 != g.match) { opened = now; half0 = g.half_at; match0 = g.match; s_up.open = now + (g_bc_wait ? 0 : 24); s_up.bug.v = 1; } static const bool log = std::getenv("MVP_BCLOG"); if (log) fprintf(stderr, "[bc] the bug opens at %u\n", now); } if (card || g.between) s_up.on = false;                                     // (the half is over: nothing of an at-bat until the next one) if (s_up.drawn && now - s_up.drawn > 30) s_up.bug.v = s_up.report.v = 0; s_up.drawn = now;
    if (static uint32_t made = 0; classic() && g.batter.key && made != g.batter.key && g.phase > 1 && g.phase < 4 && !g_bc_wait && cl_made([&](float u) { cl_element(2, u, 0, g, kx, ky); })) made = g.batter.key;      // (its pictures are there before it is due)
    const BcMan& m = g.batter; if (plate && !m.turn && now - S[2].from > 60) s_up.plate = m.key;                    // his first time up, and he has had the big plate
    static BcMan prior, cur; static uint32_t came = 0; static int had = 0; if (m.key && m.key != s_up.man) { prior = cur; had = s_up.before; came = now; s_up.man = m.key; s_up.before = m.hr; } cur = m;
    if (g.hr_at && g.hr_at != s_hr_seen && now - g.hr_at < 400) { s_up.hr = now; s_hr_seen = g.hr_at; s_up.on = true; s_up.bug.v = 1; s_up.side = g.bottom ? 1 : 0; const bool gone = !prior.last.empty() && now - came < 90; const BcMan& w = gone ? prior : m; const int n = gone ? had : s_up.before; s_up.name = upper(w.first.empty() ? w.last : w.first + " " + w.last) + (n >= 0 ? " (" + ordinal(n + 1) + ")" : ""); }      // (inside the park the next man is up by the time the game counts it)
    for (int i = 0; i < 2; i++) if (g.team[i].runs != s_up.runs[i]) { if (s_up.runs[i] >= 0 && g.team[i].runs > s_up.runs[i] && s_up.bug.v > 0) { s_up.was[i] = s_up.runs[i]; s_up.roll[i] = now + (g_bc_wait ? 0 : 5); } s_up.runs[i] = g.team[i].runs; }
    const bool due = view && m.key && !g.pitch_at && now - m.at > 12 && (!m.today.empty() || !m.season.empty()) && s_up.plate != m.key && (int)(now - s_up.open) > (int)(2 * OPEN);
    if (s_up.report.v <= 0 && due) s_up.shown = m;
    { static int shown = 0; shown = g.replay ? shown + 1 : 0; if (shown > 12) { s_up.bug.v = 0; s_up.track.v = 0; s_up.live.v = 0; } }      // in a replay nothing of it is left, whatever the game's clock does meanwhile (counted in pictures)
    if (g.paused) { s_up.bug.v = 0; s_up.track.v = 0; s_up.live.v = 0; }                                        // (under the pause menu there is nothing of it)
    if (g_settings.quick_look) { extern void ql_warm(); ql_warm(); }
    const bool aside = g_quick_menu && (g_quick_left || classic() || (s_quick_card && now - s_quick_card <= 6));      // (the card has the man's name just where the score bug is, and a menu on the left its title, and the long one of the Classic Presentation any menu's: that goes for as long)
    s_up.bug.go(now, s_up.on && !card && !g.replay && !g.paused && !aside, 10); s_up.report.go(now, due && s_up.shown.key == m.key && s_up.bug.v >= 1, 14); if (s_up.shown.key == m.key && s_up.report.v > 0) s_up.shown = m;
    if (s_up.bug.v > 0) { if (classic()) cl_bug(a * s_up.bug.v, kx, ky); else score(a * s_up.bug.v, s_up.report.v, kx, ky); }
    {   // the pitch tracker, below on the left: from the first pitch at the plate until the picture cuts to the next man, new after every pitch; when the ball is hit it stays for the first seconds of the play
        // It comes after every pitch, whatever came of that: all it waits for is that this is known (g.track.known). It stays between the pitches; the last one of a man too, until the picture cuts to the next
        static BcGame q; static uint32_t man = 0, known = 0; static bool right = false; const bool want = s_menu_left && S11.from && S11.seen + 6 >= g.half_at && now >= S11.seen;      // the pitches to choose from and their meter are on the left (a left-hander): so it is on the right
        const BcTrack& T = g.track; const bool room = !g.done && !card && !plate && !g.replay && !g.paused && !g.between && s_up.bug.v > 0 && !(s_up.hr && s_up.hr > T.crossed);
        // While a pitch is on its way nothing about it is given away: what is there stays as it is. Only half a second after the ball has been hit or is in the glove the card learns of it
        if (T.known && !T.list.empty() && room && (T.known != known || man != T.key || now - T.known < 330)) { known = T.known; man = T.key; q = g; q.batter = T.man; q.bottom = T.bottom; q.behind = T.behind; q.thrown_to = T.list; q.hit_at = T.hit_at; }
        const bool same = man && !q.thrown_to.empty() && (man == g.batter.key || (man == T.key && T.known && g.phase > 5 && g.phase < 10)), hit = q.hit_at && !q.thrown_to.empty() && q.thrown_to.back().call != 3 && now - q.hit_at >= TRACK_HIT;      // (a ball in play: for the first seconds of it. A foul isn't one)
        const bool on = room && same && !hit; if (right != want) { right = want; s_up.track.v = 0; } s_up.track.go(now, on, 12); if (!on && !same) s_up.track.v = 0;
        if (static const bool log = std::getenv("MVP_BCLOG"); log) { static uint32_t told = 0; static bool was = false; if (on && s_up.track.v >= 1 && told != known) { told = known; fprintf(stderr, "[bc] tick %u: the card is there, pitch %d of %x, call %d\n", now, (int)q.thrown_to.size(), man, q.thrown_to.back().call); } if (was != on) { was = on; fprintf(stderr, "[bc] tick %u: card %s (room %d, same %d, hit %d, phase %d)\n", now, on ? "on" : "off", (int)room, (int)same, (int)hit, g.phase); } }
        if (s_up.track.v > 0 && !q.thrown_to.empty()) {
            std::string s = std::to_string(q.batter.key) + (q.behind ? "b" : "f"); char b[64]; for (const BcPitch& p : q.thrown_to) { snprintf(b, sizeof b, "|%.2f %.2f %d %d %d %d %d %d", p.x, p.y, p.kind, p.mph, p.call, p.how, p.exit, p.swing + 2 * p.bat); s += b; } if (const BcPitch& p = q.thrown_to.back(); true) { s += "/" + p.word + "/" + p.came + char('0' + p.grade); if (p.aimed) { snprintf(b, sizeof b, "/%.2f %.2f ", p.aim[0], p.aim[1]); s += b + track_aim_key(); } } const float H = tr_h(q); const BcGame Q = q;
            const bool goes = !on; const float v = s_up.track.v; quad(picture(16, s, TR_U, 0, 0, TR_W, H, kx, ky, [&] { return [=](BcCanvas& c) { if (classic()) cl_tracker(c, Q); else tracker(c, Q); }; }), right ? 1920 - 92.875f - TR_W / TR_U : 92.875f, 1080 - 43.625f - H / TR_U - lift(), kx, ky, a * (goes ? v : std::min(1.f, v * 2)), 0, 0, 1, goes ? 1 : ease(v), goes || v >= 1);
        }
    }
    {   // the bases with the runners: while the game wants its windows with them
        static BcGame q; static uint32_t lead = 0, cut = 0; const bool on = g.live && !g.runs.empty() && !card && !g.replay && !g.between && s_up.bug.v > 0 && !(s_up.hr && fh_running(now)); s_up.live.go(now, on, 10); if (!on) s_up.live.v = 0; if (on) q = g; static uint32_t shown = 0; if (s_up.live.v < 1) shown = now; if (q.lead != lead) { lead = q.lead; cut = now; }
        const float v = a * s_up.live.v, CX = 77 * BD_K, CY = 73 * BD_K; const bool cam = on; static uint32_t live = 0; if (!cam) live = now; g_lv = {BD_X - CX, BD_Y - CY, 2 * CX, 2 * CY, cam && s_up.live.v >= 1 && now - live > 6};
        s_lq.clear(); if (s_up.live.v > 0) { std::swap(s_q, s_lq);
            const float X = BD_X - BC_X / 2 * BD_K, Y = BD_Y - BC_Y / 2 * BD_K, U = 2 / BD_K, dark = g_bc_wait ? (g_lv.show ? 0 : 1) : !g_lv.show ? 1 : 1 - ease(std::min(1.f, (now - std::max(cut, live + 6)) / 16.f)); char b[48];      // (the picture comes out of the black, also when it changes to another man)
            if (dark > .01f) quad(picture(18, "black", U, 0, 0, 412, 404, kx, ky, [&] { return [=](BcCanvas& c) { bases_black(c); }; }), X, Y, kx, ky, v * dark, 0, 0, 1, 1, true);
            const uint32_t rgb = classic() ? 0xb5141a : clear_of_dark(q.team[q.bottom ? 1 : 0].c1); snprintf(b, sizeof b, "%x", rgb); quad(picture(17, b, U, 0, 0, 412, 404, kx, ky, [&] { return [=](BcCanvas& c) { bases_frame(c, rgb); }; }), X, Y, kx, ky, v, 0, 0, 1, 1, true);
            const BcTex& m = picture(19, b, U, 0, 0, 56, 60, kx, ky, [&] { return [=](BcCanvas& c) { bases_dot(c, rgb); }; });
            if (m.id) for (auto& r : q.runs) s_q.push_back({m.id, m.w, m.h, BD_X + (r[1] - r[0]) * BD_RX - 14 * BD_K, BD_Y + BD_RY - (r[0] + r[1]) * BD_RY - 14 * BD_K, m.w / kx, m.h / ky, 0, 0, 1, 1, v});
            std::swap(s_q, s_lq); if (!g_lv.show) s_q.insert(s_q.end(), s_lq.begin(), s_lq.end());       // (with the picture in it: once that is drawn, see element 9)
        }
    }
    pitches(a, card, kx, ky);
    zone_marks(a, !g.done && !card && !plate && !g.between && !(s_up.hr && fh_running(now)), kx, ky); if (g_bc_wait) ticker_now(kx, ky);
    board();
    if (mine && !classic()) {
        const std::string w = (g.half_bot ? "END " : "MID ") + std::to_string(g.half_inn); char k[200]; const BcTeam &A = g.team[0], &B = g.team[1]; snprintf(k, sizeof k, "%s %d %d %d %d %d %d %d %x %x", w.c_str(), A.runs, A.hits, A.errors, B.runs, B.hits, B.errors, g.due, A.c1, B.c1);
        const int m = n - LINE_FOR; BcGame q = g; q.bottom = g.half_bot; q.due = g.up[g.half_bot ? 0 : 1]; quad(picture(5, k, 8, 0, 0, 1832, 1892, kx, ky, [&] { return [=](BcCanvas& c) { sheet(c, q, w, true); }; }), 92.875f, 43.625f, kx, ky, a * std::min(1.f, (LINE_CARD - m) / 10.f), 0, 0, 1, ease(m / 18.f));
    }
}
// ---------------------------------------------------------------- from one picture to the next
// Boards slide in from both sides until they are a wall, helmets and balls in front of them and the logo in the middle; behind it the game changes its picture, then the boards
// go on to the other side and the logo comes towards the camera. Over the start of a game, into a replay and out of it. It runs by the real clock and never makes a jump, however the
// game stutters behind it; all its pictures are made long before (gate_ready), and whose they are is settled when it begins. n, o: sixtieths of a second since it began, since it opens
std::atomic<bool> g_gate_shot{false};
static constexpr float GATE_OUT = 34; static float s_gkx = 1, s_gky = 1;
static double gate_ms() { static const bool film = std::getenv("MVP_FRAMES") != nullptr; extern u64 g_gs_frame; if (film) return g_gs_frame * (1000 / 60.); /* (recordings go by the pictures) */ return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
// s_gate_out: out of a game: the wall stands until the menus are there, the game itself leaves its last picture where it was
void gate_begin(int kind, int team) { dt_post([=] { s_gate_out = false; s_gate.open = false; s_gate.side = team; s_gate.want = kind; if (kind == 1) g_gate_shot = true; }); }
void gate_leave() { gate_begin(1, 0); dt_post([] { s_gate_out = true; }); }
void gate_open() { dt_post([] { s_gate.open = true; }); }
void bc_shot(unsigned tex, int w, int h) { if (s_gate.shot) gpu_tex_free(s_gate.shot); s_gate.shot = tex; s_gate.sw = w; s_gate.sh = h; }
static bool gate_ready(const BcGame& g, int kind, int team, bool* caps);
static void gate_end() { s_gate.kind = 0; s_gate.last = 0; if (s_gate.shot) { gpu_tex_free(s_gate.shot); s_gate.shot = 0; } }
std::atomic<bool> g_gate_over{false}; std::atomic<float> g_gate_kx{0}, g_gate_ky{0};      // the window draws the boards itself (frontend.cpp)
bool bc_gate_on() { return s_gate.kind || s_gate.want; }
bool bc_gate() {
    if (const int k = s_gate.want.exchange(0)) { BcGame g; { std::lock_guard<std::mutex> l(s_mx); g = s_new; } bool caps = false; if (!s_face.empty() && gate_ready(g, k, s_gate.side, &caps)) { extern u64 g_gs_frame; static const bool lg = std::getenv("MVP_BCLOG") != nullptr; if (lg) fprintf(stderr, "[bc] gate %d begins (frame %llu)\n", k, (unsigned long long)g_gs_frame); s_gate.kind = k; s_gate.team = s_gate.side; s_gate.caps = caps; s_gate.n = k == 1 ? -8 : 0; /* over the start of a game: right after its first pictures the game makes the ballpark and stands still for a moment. Nothing is to be seen until then, or the end of one board stood there alone */ s_gate.o = -1; s_gate.last = gate_ms(); g_bc = g; } else gate_end(); }
    if (!s_gate.kind) return false; const double t = gate_ms(); const float d = std::min(2.2f, (float)((t - s_gate.last) * .06)); s_gate.last = t; s_gate.n += d;
    if (s_gate.o >= 0) s_gate.o += d; else if ((s_gate.open && s_gate.n >= 34 && !(classic() && cl_gate_hold())) || s_gate.n > (s_gate_out ? 1800 : 420)) s_gate.o = 0;
    if (s_gate.o > GATE_OUT + (s_gate.kind == 1 ? 6 : 0)) { gate_end(); return false; } return true;
}
static const float ROW[9] = {0, 137, 274, 411, 548, 685, 822, 959, 1080};
static void wall(BcCanvas& c, uint32_t rgb) {                                       // 1920 x 1080, 4 per pixel; the four rows in the middle in the school's colour
    static const float SY[8] = {805, 1075, 540, 1350, 805, 1075, 1713, 540}; static const int DX[8] = {0, 380, 130, 610, 510, 250, 40, 700};
    for (int r = 0; r < 8; r++) { const bool mid = rgb && r >= 2 && r <= 5; const float y = ROW[r] * 4, h = (ROW[r + 1] - ROW[r]) * 4; planks(c, 0, y, 7680, h, SY[r] + 6, false, mid ? mix(rgb, .92f) : 0, DX[r]); c.rect(0, y, 7680, 5, 0xffffff, .10f); c.rect(0, y + h - 9, 7680, 9, 0x000000, .55f); }
}
static void gate_quad(const BcTex& t, float kx, float ky, float cx, float cy, float s, float turn, float a) { if (!t.id || !t.now || a <= 0) return; const float w = t.w / kx * s, h = t.h / ky * s; s_q.push_back({t.id, t.w, t.h, cx - w / 2, cy - h / 2, w, h, 0, 0, 1, 1, a, turn, cx, cy}); }
// its pictures, each in a place of its own: 50 51 the walls in the schools' colours, 52 53 their helmets, 54 55 their logos, 56 the plain wall, 57 the game's logo, 58 the ball
static const BcTex& gate_wall(uint32_t rgb, int slot) { char k[40]; snprintf(k, sizeof k, "wall %x", rgb); return picture(slot, k, 4, 0, 0, 7680, 4320, 2, 2, [&] { return [=](BcCanvas& c) { wall(c, rgb); }; }); }
static const BcTex& gate_cap(const BcTeam& T, int i) { const uint32_t col = clear_of_dark(T.c1); char k[40]; snprintf(k, sizeof k, "cap %x", col); return picture(52 + i, k, 1, 0, 0, 573, 746, s_gkx, s_gky, [&] { return [=](BcCanvas& c) { for (int j = 6; j > 0; j--) c.round(40 - 5.f * j, 60 - 5.f * j, 493 + 10.f * j, 640 + 10.f * j, 230, 0x000000, .06f); c.image(kit("cap"), 20, 10, 533, 694, 1, &col); }; }); }
static const BcTex& gate_logo(const BcTeam& T, int i) { char k[60]; snprintf(k, sizeof k, "team %d %x", T.id, T.c1); return picture(54 + i, k, 1, 0, 0, 1000, 700, s_gkx * 1.6f, s_gky * 1.6f, [&] { return [=](BcCanvas& c) { put_logo(c, logo_for(T, mix(clear_of_dark(T.c1), .92f)), 500, 350, 900, 600, 1); }; }); }
static const BcTex& gate_mvp() { return picture(57, "mvp", 1, 0, 0, 1180, 380, s_gkx * 1.6f, s_gky * 1.6f, [&] { return [=](BcCanvas& c) { const BcPic& p = kit("logo"); const float w = 1100, h = p.w > 0 ? w * p.h / p.w : 300; const uint32_t D = 0x000000; for (int j = 5; j > 0; j--) c.image(p, 40 - 1.5f * j, 30 - 1.5f * j + 8, w + 3.f * j, h + 3.f * j, .12f, &D); c.image(p, 40, 30, w, h); }; }); }
static bool gate_ready(const BcGame& g, int kind, int team, bool* caps) {
    if (classic()) { *caps = false; return cl_gate_ready(g, kind == 1, s_gkx, s_gky); }
    if (kind == 1) { if (g.on) { const bool a = gate_cap(g.team[0], 0).now, b = gate_cap(g.team[1], 1).now; *caps = a && b; } const bool w = gate_wall(0, 56).now, l = gate_mvp().now, b = true; return w && l && b; }
    const BcTeam& T = g.team[team]; const bool w = gate_wall(clear_of_dark(T.c1), 50 + team).now, c = gate_cap(T, team).now, l = gate_logo(T, team).now, b = true; *caps = true; return w && c && l && b;
}
// once a frame, from the menus on: whatever a transition will need is made in time
static void pause_warm(float kx, float ky); static void sb_warm(float kx, float ky);
void bc_prewarm(float kx, float ky) {
    if (s_face.empty() || g_bc_wait) return; s_gkx = g_gate_over ? g_gate_kx.load() : kx; s_gky = g_gate_over ? g_gate_ky.load() : ky; if (s_gate.kind) return; static uint32_t turn = 0; if (++turn % 8) return; bool c = false; static BcGame g; { std::lock_guard<std::mutex> l(s_mx); g.on = s_new.on; g.team[0] = s_new.team[0]; g.team[1] = s_new.team[1]; }
    if (g.on) { gate_ready(g, 1, 0, &c); if (gate_ready(g, 2, 0, &c) & gate_ready(g, 2, 1, &c)) pause_warm(kx, ky); } else { sb_warm(kx, ky); gate_ready(g, 1, 0, &c); }
}
void gate_test(const BcGame& g, int kind, float n, float o, int team) { bool c = true; s_gate.kind = kind; s_gate.team = team; s_gate.n = n; s_gate.o = o; s_gate.caps = true; gate_ready(g, kind, team, &c); }
static void gate(float kx, float ky) {
    if (classic()) { cl_gate(kx, ky); return; }
    const int kind = s_gate.kind; if (!kind) return; const float n = s_gate.n, o = s_gate.o; const BcGame& g = g_bc; const BcTeam& T = g.team[s_gate.team]; const bool start = kind == 1; const uint32_t rgb = start ? 0 : clear_of_dark(T.c1);
    auto out3 = [](float t) { t = std::min(1.f, std::max(0.f, t)); return 1 - (1 - t) * (1 - t) * (1 - t); }; auto in2 = [](float t) { t = std::min(1.f, std::max(0.f, t)); return t * t * (1.6f * t - .6f + 0.f); };
    if (start && s_gate.shot && n < 26 && o < 0) s_q.push_back({s_gate.shot, s_gate.sw, s_gate.sh, 0, 0, 1920, 1080, 0, 0, 1, 1, 1});
    const BcTex& W = start ? gate_wall(0, 56) : gate_wall(rgb, 50 + s_gate.team); static const int WAIT[8] = {5, 2, 1, 0, 1, 3, 4, 6}; const float push = 1 + .025f * out3(n / 200); if (!W.id) return;
    for (int r = 0; r < 8; r++) {
        const float side = r & 1 ? 1 : -1, e = out3((n - WAIT[r]) / 17), q = o < 0 ? 0 : in2((o - (start ? 6 : 0) - WAIT[r] * .8f) / 20), x = side * 2000 * (1 - e) - side * 2100 * q, y0 = 540 + (ROW[r] - 540) * push, y1 = 540 + (ROW[r + 1] - 540) * push;
        if (std::fabs(x) < 1960) s_q.push_back({W.id, W.w, W.h, 960 - 960 * push + x, y0 - (r ? .5f : 0), 1920 * push, y1 - y0 + 1, 0, ROW[r] / 1080, 1, ROW[r + 1] / 1080, 1});
    }
    // what lies on the boards comes in together with them, and moves a little, each by itself
    const float fly = o < 0 ? 0 : in2((o - (start ? 6 : 0)) / 22), drift = n * .2f;
    for (int i = 0; i < 2; i++) {
        const float s = i ? 1 : -1, e = out3((n - 1 - 2 * i) / 19); const int who = start ? i : s_gate.team;
        if (s_gate.caps && !start) gate_quad(gate_cap(g.team[who], who), kx, ky, 960 + s * (815 + 620 * (1 - e) + 900 * fly - drift), i ? 822 - drift * .6f : 258 + drift * .6f, (.92f + .0011f * n) * (1 + .9f * fly), s * (.5f + .9f * (1 - e) + .0016f * n + .5f * fly), 1);
    }
    const float l = out3((n - 6) / 15), z = (1 + .55f * (1 - l)) * (1 + .0009f * n) * (o < 0 ? 1 : 1 + 4.2f * in2((o + 5) / 22)), a = l * (o < 0 ? 1 : 1 - ease((o - 8) / 10)); const float R = 1.6f;      // (sharp also when it comes close)
    if (start) {                                                         // the game's sign: only when the wall stands does it settle on it, and it is gone before the boards part. It is never seen over a picture behind
        const float t = (n - 19) / 14, e = out3(t), q = o < 0 ? 0 : std::min(1.f, o / 6); if (t > 0) gate_quad(gate_mvp(), kx * R, ky * R, 960, 540, (1.16f - .16f * e) * (1 + .0004f * n) * (1 + .05f * q), 0, std::min(1.f, t * 2.2f) * (1 - q));
    } else gate_quad(gate_logo(T, s_gate.team), kx * R, ky * R, 960, (ROW[2] + ROW[6]) / 2, z, 0, a);
}
static std::mutex s_news_mx; static std::vector<BcFeed> s_menu_news, s_news; static double s_menu_ticker_at = -1e9;
// The ticker of the chosen look at the lower edge of a page of the menus (for scorebook.inc; hooks.md). up: how far it has come up, a: how solid. false: there is nothing to say yet
static bool menu_ticker(float up, float a, float kx, float ky) {
    static std::vector<BcFeed> n; { std::lock_guard<std::mutex> l(s_news_mx); n = !s_news.empty() ? s_news : s_menu_news; } s_menu_ticker_at = gate_ms(); if (n.empty() || up <= 0) return !n.empty(); tickerline(n, up, a, kx, ky, 1080); return true;
}
#include "bc_pause.inc"
#include "pci_draw.inc"
#include "scorebook.inc"
#include "quick_look.inc"
// In the menus of a dynasty: the same bar, over the line with the buttons, for as long as the game shows its own news there
void bc_news(std::vector<BcFeed> n) { std::lock_guard<std::mutex> l(s_news_mx); s_news.swap(n); }
void bc_menu_news(std::vector<BcFeed> n) { std::lock_guard<std::mutex> l(s_news_mx); s_menu_news.swap(n); }
static void news(float a, float kx, float ky) {
    static double last = 0; static float up = 0; const double t = gate_ms(); if (t - last > 6000) up = 0; const bool room = g_page_name != "fes_stadium.fel"; up = g_bc_wait ? room : std::clamp(up + (room ? 1 : -1) * (float)std::min(60., t - last) / 420, 0.f, 1.f);      /* (the weather has its place on the page with the ballparks) */ last = t; static std::vector<BcFeed> n; { std::lock_guard<std::mutex> l(s_news_mx); n = s_news; }
    if (!n.empty() && up > 0 && t - s_menu_ticker_at > 300) tickerline(n, up, a, kx, ky, 1001);
}
bool bc_wants() {
    std::lock_guard<std::mutex> l(s_mx); const BcGame& g = s_new; if (!g.on || s_face.empty()) return false; const uint32_t now = g.clock;
    if (g.paused) return false; if (s_tick > 0 || (g_settings.ticker == 2 && g.phase >= 2) || (g_settings.ticker == 1 && in_break(g))) return true;                                         // the pause menu has the screen
    return s_up.on || (S[2].from && now - S[2].seen <= 3) || (g.hr_at && now - g.hr_at < (uint32_t)(2 * (HR_END + 250))) || (g.half_at && now - g.half_at < 6000) || g.ahead.at;
}
const std::vector<BcQuad>& bc_frame(int element, float a, float kx, float ky) {
    if (element == 9) return s_lq;
    if (element == 18) { s_q.clear(); s_late = false; if (g_bc.on && !s_face.empty()) ticker_now(kx, ky); return s_q; }
    if (element == 11) { { extern std::atomic<uint32_t> g_menu_seen; std::lock_guard<std::mutex> l(s_mx); g_menu_seen = s_new.clock; } static const bool log = std::getenv("MVP_BCLOG") != nullptr; if (log && g_bc.clock - S11.seen > 12) fprintf(stderr, "[bc] tick %u: the pitch menu is there\n", g_bc.clock); S11.age(g_bc.clock, a); s_q.clear(); return s_q; }
    if (element == 15) { { std::lock_guard<std::mutex> l(s_mx); if (s_fresh) { g_bc = s_new; s_fresh = false; } } s_q.clear(); s_late = false; if (g_bc.on) pause_screen(1, kx, ky); return s_q; }
    if (element == 10) { s_q.clear(); s_late = false; gate(kx, ky); if (s_gate_out && s_gate.n > 45) sb_spinner({1776, 892, 104, 104}, std::min(1.f, (s_gate.n - 45) / 20) * (s_gate.o < 0 ? 1 : std::max(0.f, 1 - s_gate.o / 6)), kx, ky, gate_ms()); return s_q; }
    if (element == 16) { s_q.clear(); s_late = false; if (!s_face.empty() && !sb_dyn_bar(a, kx, ky)) news(a, kx, ky); return s_q; }
    { std::lock_guard<std::mutex> l(s_mx); if (s_fresh) { g_bc = s_new; s_fresh = false; } } if (g_settings.ticker == 1 && !in_break(g_bc) && !g_bc.paused) s_tick = 0;      // (before the cards: they stand higher above a ticker)
    s_q.clear(); if (!g_bc.on || element < 0 || (element > 8 && !(element == 17 && classic())) || s_face.empty()) { if (!g_bc.on) s_up = {}; return s_q; }
    const float was = S[element].a; const int n = S[element].age(g_bc.clock, a); static struct { bool on = false; float a = 1; uint32_t at = 0; } LV[18]; auto& lv = LV[element]; if (n < 8 || a > was + .02f) lv = {false, 1, g_bc.clock}; else if (!lv.on && n > 40 && a < .985f && a < was - .0005f) lv = {true, 1, g_bc.clock};       // out: it fades, so it goes, all the way, by its own clock
    if (lv.on) { lv.a = std::max(0.f, lv.a - std::min(8u, g_bc.clock - lv.at) / 22.f); lv.at = g_bc.clock; } const float out = element >= 5 ? lv.a : n > 40 && a < was + .001f && a < 1 ? a : 1; if (element >= 5 && lv.on && lv.a <= 0) return s_q;
    static BcGame held[18]; BcGame& h = held[element]; if (element > 2 && (!n || !h.on)) h = g_bc;            // cards and panels keep what they said when they came: under them the game goes on to the next half
    if (element == 8) for (int i = 0; i < 9; i++) h.field[i] = g_bc.field[i];                           // (the names may come a moment after the page)
    const BcGame& g = element > 2 ? h : g_bc;
    const BcTeam& T = g.team[g.bottom ? 1 : 0]; char k[200]; s_late = false;
    if (element == 3 && g_bc.ahead.at) return s_q;                                       // the board that came over the replay is there already
    if (g.replay && element > 1) return s_q;                                               // a replay has the screen to itself
    if (element == 2 && g_bc.phase != 3 && !g_bc_wait) { S[2].from = g_bc.clock; return s_q; }                         // the card of the man at bat belongs to his way to the plate: gone as soon as the picture cuts to the pitcher or the plate
    if (element == 1) { pci_put(kx, ky); always(a, kx, ky); if (classic()) { const uint32_t now = g_bc.clock; bool other = false; for (int i : {2, 5, 6, 7, 8}) other |= S[i].from && now - S[i].seen < 12; cl_match_run(other, a, kx, ky); cl_sweep(); } }
#ifndef CLTEST
    if (element == 17) { cl_match_due(); return s_q; }
#endif
    if (classic()) {                                                                        // the look of 2006 to 2010 (bc_classic.inc)
        if (element < 2) return s_q; const float o = lv.on ? 1 - lv.a : 0; static bool begun[18]; if (n < 2) begun[element] = false; if (!begun[element]) { { const uint32_t w = s_cl_large; begun[element] = cl_made([&](float u) { cl_element(element, u, 0, g, kx, ky); }); s_cl_large = w; } if (!begun[element]) { S[element].from = g_bc.clock; h = g_bc; return s_q; } } const size_t from = s_q.size(); if (o < 1) { cl_element(element, g_bc_wait && !std::getenv("BC_FILM") ? 5 : n / 60.f, o, g, kx, ky); cl_above(element, from); } return s_q;
    }
    if (element == 2) {                                                                     // the plate of the man at bat, his first time up
        const BcMan& m = g.batter; if (!m.key || m.turn) return s_q;
        snprintf(k, sizeof k, "%x %x %d ", m.key, T.c1, T.id); const float e = ease(n / 15.f); quad(picture(4, k + m.first + m.last + m.today + m.season + m.against, 4, 0, 0, 4804, 708, kx, ky, [&] { return [=](BcCanvas& c) { walkup(c, T, m); }; }), 190.75f, 772.75f + 36 * (1 - e), kx, ky, a * e);
    }
    if (element == 3 || element == 4) {
        const bool due = element == 3; const std::string w = due ? (g.bottom ? "END " : "MID ") + std::to_string(g.inning) : "FINAL"; const BcTeam &A = g.team[0], &B = g.team[1];
        snprintf(k, sizeof k, "%s %d %d %d %d %d %d %d %x %x", w.c_str(), A.runs, A.hits, A.errors, B.runs, B.hits, B.errors, g.due, A.c1, B.c1);
        quad(picture(5, k, 8, 0, 0, 1832, due ? 1892 : 874, kx, ky, [&] { return [=](BcCanvas& c) { sheet(c, g, w, due); }; }), 92.875f, 43.625f, kx, ky, a, 0, 0, 1, ease(n / 18.f));
    }
    const size_t panel = s_q.size();
    if (element >= 5) {                                                                     // the panels: the wood comes in from the left, then the card with the name, the others are wiped on from the upper left corner
        const bool field = element == 8; const float f = n / 2.f, wide = field ? DF_W / 4 : 615, x = -wide * (1 - ease(f / 15) * out); const int s = element - 5; const BcTeam& t = g.team[s < 2 ? s : g.bottom ? 0 : 1]; std::string key;
        const BcTex& wood = field ? picture(13, "wood 2", 4, 0, 0, DF_W, 4320, 2, 2, [&] { return [=](BcCanvas& c) {                 // the planks go on, turned round, so that the grain meets
                const BcPic& p = kit("wood"); const int m = p.w * 2300 / 2460, w = p.w * 1500 / 2460; BcPic q; q.w = w; q.h = p.h; q.px.resize((size_t)w * p.h); for (int y = 0; y < p.h; y++) for (int i = 0; i < w; i++) q.px[(size_t)y * w + i] = p.px[(size_t)y * p.w + m - 1 - i];
                BcPic l; l.w = m; l.h = p.h; l.px.resize((size_t)m * p.h); for (int y = 0; y < p.h; y++) std::memcpy(&l.px[(size_t)y * m], &p.px[(size_t)y * p.w], (size_t)m * 4);
                c.image(l, 0, 0, 2300, 4320); c.image(q, 2300, 0, 1500, 4320); BcPic r; r.w = w; r.h = p.h; r.px = q.px; for (int y = 0; y < p.h; y++) std::reverse(&r.px[(size_t)y * w], &r.px[(size_t)y * w] + w); c.image(r, 3800, 0, 1500, 4320); c.rect(DF_W - 22, 0, 22, 4320, 0xb9b3a8, .8f); }; })
            : picture(6, "wood", 4, 0, 0, 2460, 4320, 1920 / 1920.f * 2, 2, [&] { return [=](BcCanvas& c) { c.image(kit("wood"), 0, 0, 2460, 4320); }; });
        if (wood.now) s_q.push_back({wood.id, wood.w, wood.h, x, 0, wide, 1080, 0, 0, 1, 1, 1}); else s_late = true;
        snprintf(k, sizeof k, "logo %d", t.id); const float faint = field ? 0 : .2f * ramp1(f, 6, 11) * (1 - ramp1(f, 20, 25)); const BcTex& L = picture(12, k, 4, 376, 1300, 1984, 1500, kx, ky, [&] { return [=](BcCanvas& c) { put_logo(c, logo_of(t.id), 1368, 2050, 1960, 1480, 1); }; });
        if (faint > 0) quad(L, x + 94, 325, kx, ky, faint); else if (!L.now) s_late = true;
        // one picture with everything on it, shown in parts: the line above, the card with the name (as far as 'name'), the board, and from 'low' on a card that flies in from below
        auto page = [&](const BcTex& p, float name, float low) {
            const float a = 520 / 4320.f, b = name / 4320, d = low / 4320, w = ramp1(f, 20, 28); if (!p.now) s_late = true;
            auto fly = [&](float v0, float v1, float e, float dx, float dy, float turn, float cx, float cy) { if (e <= 0) return; const size_t k = s_q.size(); quad(p, x - dx * (1 - e), dy * (1 - e), kx, ky, 1, 0, v0, 1, v1); if (e < 1 && s_q.size() > k) { BcQuad& q = s_q.back(); q.turn = turn * (1 - e); q.cx = x - dx * (1 - e) + cx; q.cy = dy * (1 - e) + cy; } };
            if (const float e = ramp1(f, 13, 15); e > 0) { const size_t k = s_q.size(); quad(p, x, 0, kx, ky, e, 0, 0, 1, a); if (f < 18 && s_q.size() > k) { s_q.back().turn = .035f * (1 - ramp1(f, 13, 18)); s_q.back().cx = x + 342; s_q.back().cy = 80; } }
            fly(a, b, ease((f - 8) / 9), 600, 0, -.05f, 342, (520 + name) / 8); if (d < 1) fly(d, 1, ease((f - 11) / 11), 330, 470, .3f, 342, 860);
            if (w >= 1) quad(p, x, 0, kx, ky, 1, 0, b, 1, d); else if (w > 0) for (int i = 0; i < 270; i++) { const float u = std::min(1.f, w * 1.9f - .9f * (i + .5f) / 270); if (u > 0) quad(p, x, 0, kx, ky, 1, 0, b + (d - b) * i / 270, u, b + (d - b) * (i + 1) / 270); }
        };
        if (s < 2) {
            snprintf(k, sizeof k, "%d %x %d ", s, t.c1, g.up[s]); key = k + t.school + t.nick + g.note[s][0] + g.note[s][1]; for (const BcRow& r : g.order[s]) key += r.pos + r.bats + r.name;
            page(picture(7, key, 4, 0, 0, 2460, 4320, kx, ky, [&] { return [=](BcCanvas& c) { order_panel(c, g, s, false); order_panel(c, g, s, true); }; }), 1060, 3046);
        } else if (field) {
            snprintf(k, sizeof k, "d %d %x ", t.id, t.c1); key = k + t.school + t.nick + g.pitcher.last; for (const std::string& n : g.field) key += n + "/";
            page(picture(14, key, 4, 0, 0, DF_W, 4320, kx, ky, [&] { return [=](BcCanvas& c) { defense_panel(c, g); }; }), 1060, 4320);
        } else { snprintf(k, sizeof k, "p %x %x ", g.pitcher.key, t.c1); key = k + g.pitcher.first + g.pitcher.last + g.games; for (const BcLine& l : g.card) key += l.label + l.value + l.top; page(picture(9, key, 4, 0, 0, 2460, 4320, kx, ky, [&] { return [=](BcCanvas& c) { pitcher_panel(c, g); }; }), 909, 4320); }
    }
    if (element >= 5 && s_tick > 0) { const float z = 1 - .1f * soft(s_tick); for (size_t i = panel; i < s_q.size(); i++) { BcQuad& q = s_q[i]; q.x *= z; q.y *= z; q.w *= z; q.h *= z; } }      // above the ticker, whole
    if (s_late && element > 1) { S[element].from = g_bc.clock; if (element > 2) s_q.clear(); }       // it starts when everything is there
    return s_q;
}
// ---------------------------------------------------------------- the state as a text, one value a line
static std::string bc_text_of(BcGame& g, const std::vector<std::string>* in) {      // in: read from there, otherwise it is written
    std::string o; size_t n = 0;
    auto str = [&](std::string& s) { if (in) s = n < in->size() ? (*in)[n++] : ""; else o += s + "\n"; };
    auto num = [&](auto& v) { std::string t = std::to_string((long long)v); str(t); if (in) v = (std::decay_t<decltype(v)>)std::atoll(t.c_str()); };
    std::string v = "5"; str(v); if (in && v != "3" && v != "4" && v != "5") { g.on = false; return o; }                  // (written by another version)
    num(g.on); num(g.clock);
    for (BcTeam& t : g.team) { num(t.id); num(t.rank); num(t.runs); num(t.hits); num(t.errors); num(t.c1); num(t.c2); str(t.school); str(t.abbr); str(t.nick); }
    for (int* p : {&g.inning, &g.bottom, &g.outs, &g.balls, &g.strikes, &g.bases, &g.pitches, &g.thrown, &g.mph, &g.due}) num(*p);
    num(g.up[0]); num(g.up[1]); num(g.mph_at); num(g.timeout); num(g.pitch_at); num(g.hr_at); num(g.feet); { int m = (int)(g.exit_mph * 10 + .5f); num(m); g.exit_mph = m / 10.f; } str(g.event); str(g.kind); str(g.games);
    for (BcMan* m : {&g.batter, &g.pitcher}) { num(m->key); num(m->at); num(m->number); num(m->order); num(m->turn); for (std::string* s : {&m->first, &m->last, &m->pos, &m->bats, &m->today, &m->season, &m->avg, &m->against}) str(*s); num(m->hr); num(m->rbi); for (int& r : m->rate) num(r); }
    for (auto& t : g.order) for (BcRow& r : t) { str(r.pos); str(r.bats); str(r.name); str(r.last); }
    for (auto& t : g.note) for (std::string& s : t) str(s);
    if (v != "3") for (std::string& s : g.field) str(s);
    if (v == "5") { num(g.half_at); num(g.half_inn); num(g.half_bot); for (auto& t : g.line) for (int& r : t) num(r); }
    int k = (int)g.card.size(); num(k); g.card.resize(k < 0 || k > 12 ? 0 : k); for (BcLine& l : g.card) { str(l.label); str(l.value); str(l.top); str(l.bottom); }
    return o;
}
void bc_save(const std::string& path) { BcGame g; { std::lock_guard<std::mutex> l(s_mx); g = s_new; } if (!g.on) { std::remove(path.c_str()); return; } if (FILE* f = fopen(path.c_str(), "wb")) { const std::string t = bc_text_of(g, nullptr); fwrite(t.data(), 1, t.size(), f); fclose(f); } }
bool bc_restore(const std::string& path) {
    g_bc_wait = true; FILE* f = fopen(path.c_str(), "rb"); if (!f) return false; std::vector<std::string> v(1); for (int c; (c = fgetc(f)) != EOF;) if (c == '\n') v.emplace_back(); else v.back() += (char)c; fclose(f);
    BcGame g; bc_text_of(g, &v); const char* age = std::getenv("MVP_BCAGE"); const int old = age ? std::atoi(age) : 200;
    for (int i = 0; i < 9; i++) { S[i].from = g.clock - old; S[i].seen = i < 3 ? g.clock : g.clock - 100; S[i].a = 1; }        // what is there has been there for a while
    s_up = {}; s_up.on = true; s_up.drawn = s_up.bug.at = s_up.report.at = g.clock; s_up.bug.v = 1; s_up.shown = g.batter; s_up.report.v = g.batter.key && !g.pitch_at ? 1 : 0;
    if (const char* e = std::getenv("MVP_LV")) { g.live = g_live_view = true; g.lead = 1; float t = 0, f = .92f; for (const char* p = e; sscanf(p, "%f,%f", &t, &f) == 2;) { g.runs.push_back({t, f}); p = std::strchr(p, ' '); if (!p) break; p++; } }      // (a recording with the runners' windows, shown as the diamond)
    bc_publish(g); return true;
}

#ifdef CLTEST
static void cltest_line(const BlPage& P, const BlCard* C, float kx, float ky) {      // one page of the Modern ticker and a card, standing still
    s_q.clear(); g_bc_wait = true; box(solid_(70, 0x1c1c1d), 0, 972, 1920, 110, 1); box(solid_(71, 0x3f3f42), 0, 972, 1920, 1, 1); piece(picture(75, "espn", 2, 144, 1944, 364, 216, kx, ky, [&] { return [=](BcCanvas& c) { espn_tile(c); }; }), 72, 972, kx, ky, 1); fprintf(stderr, "page %s%s%s\n", P.key().c_str(), C ? "   card " : "", C ? (C->key() + " " + C->name[0] + " AT " + C->name[1]).c_str() : "");
    piece(picture(78, P.key(), 2, 508, 1944, 2012, 216, kx, ky, [&] { return [=](BcCanvas& c) { bl_row(c, {P.sect}); c.rect(bl_rule(P.sect), 1960, 3.3f, 138, 0xa0a0a0); for (float x : bl_rules(P)) c.rect(x, 1962, 3.6f, 58, 0x939394); bl_page(c, P); }; }), TICK_X, 972, kx, ky, 1); if (C) { const BlCard G = *C; piece(picture(76, G.key(), 2, 2520, 1944, 1320, 216, kx, ky, [&] { return [=](BcCanvas& c) { bl_card(c, G); }; }), 1260, 972, kx, ky, 1); }
}
#include "bc_test.inc"
void cltest_classic() { g_settings.scorebug = std::getenv("CLT_MODERN") ? 0 : 1; }
const std::vector<BcQuad>& cltest_tick(float t, float kx, float ky) {
    static std::vector<BcFeed> F; if (F.empty()) {
        auto game = [](const char* a, int ra, int sa, const char* b, int rb, int sb, const char* w) { BcScore s; s.name[0] = a; s.name[1] = b; s.rank[0] = ra; s.rank[1] = rb; s.runs[0] = sa; s.runs[1] = sb; s.when = w; return s; };
        BcFeed f; f.kind = 3; f.league = "NCAA\nBASEBALL"; f.games = {game("Omaha", 0, 8, "Texas", 5, 3, "F"), game("Mississippi State", 11, 2, "North Carolina", 2, 14, "Bot 7th"), game("Elon", 0, -1, "Duke", 1, -1, "7:00 PM")}; f.games[2].id[0] = 1; f.games[2].id[1] = 2; F.push_back(f);
        f = BcFeed(); f.kind = 1; f.league = "SEC"; f.a = "LSU"; f.status = "beat Alabama 6-3"; f.line = "Vanderbilt won its eighth straight at home. South Carolina and Tennessee play the last game of the series tonight at eight"; F.push_back(f);
        f = BcFeed(); f.kind = 2; f.league = "ACC"; for (int i = 0; i < 8; i++) f.list.push_back({std::to_string(i + 1), std::vector<std::string>{"North Carolina", "Wake Forest", "Virginia", "Clemson", "Duke", "Florida State", "Louisville", "Miami"}[i], std::to_string(40 - 2 * i) + "-" + std::to_string(10 + i), ""}); F.push_back(f);
        f = BcFeed(); f.kind = 3; f.league = "MLB"; f.games = {game("Dodgers", 0, 4, "Diamondbacks", 0, 7, "Top 9th"), game("Yankees", 0, 1, "Red Sox", 0, 2, "F/11")}; F.push_back(f);
        for (const char* n : {"NBA", "NHL", "NFL"}) { f = BcFeed(); f.kind = 3; f.league = n; f.games = {game("Suns", 0, 101, "Bulls", 0, 99, "F")}; F.push_back(f); } }
    if (t < 0) { const int at = std::getenv("CLT_PAGE") ? std::atoi(std::getenv("CLT_PAGE")) : 0; std::vector<BlPage> L; std::vector<BlCard> C; bl_pages(F, L, C); cltest_line(L.empty() ? BlPage() : L[(size_t)at % L.size()], C.empty() ? nullptr : &C[(size_t)at % C.size()], kx, ky); return s_q; }
    s_q.clear(); cl_ticker(F, std::min(1.f, t / .42f), 1, kx, ky); return s_q; }
const std::vector<BcQuad>& cltest_more(int el, float t, float kx, float ky) { if (el == 106) return cltest_tick(t, kx, ky); if (el == 107) return cltest_tick(-t - 1, kx, ky); { std::lock_guard<std::mutex> l(s_mx); if (s_fresh) { g_bc = s_new; s_fresh = false; } } s_q.clear(); if (el >= 108) return cltest_tv(el, t, kx, ky); const BcGame& g = g_bc; const float out = ramp1(t, 5, 5.6f); if (el == 102) { cl_batter(1, t, out, g, g.batter, 1, kx, ky, 0); return s_q; } if (el == 105) { BcGame q = g; q.batter.rate[0] = 95; q.batter.rate[1] = 80; q.batter.rate[2] = 56; q.batter.against = "R"; q.thrown_to = {{}, {}, {}}; float P[3][2] = {{-.6f, .4f}, {1.3f, -.7f}, {.3f, -.2f}}; for (int i = 0; i < 3; i++) { BcPitch& p = q.thrown_to[i]; p.x = P[i][0]; p.y = P[i][1]; p.kind = 6 + i; p.mph = 91; p.call = i == 1 ? 1 : 2; p.how = 0; } s_q.clear(); quad(picture(16, "x", TR_U, 0, 0, TR_W, tr_h(q), kx, ky, [&] { return [=](BcCanvas& c) { classic() ? cl_tracker(c, q) : tracker(c, q); }; }), 92.875f, 1080 - 43.625f - tr_h(q) / TR_U, kx, ky, 1); return s_q; } if (el == 104) { cl_batter(0, t, out, g, g.batter, 1, kx, ky, 0); return s_q; } s_up.name = "JONATHAN HERNANDEZ-RODRIGUEZ"; if (!s_up.hr && t > .05f) s_up.hr = g.clock; s_up.open = 1; cl_bug(1, kx, ky); return s_q; }
const std::vector<BcQuad>& cltest_board(bool large, float t, float kx, float ky) { { std::lock_guard<std::mutex> l(s_mx); if (s_fresh) { g_bc = s_new; s_fresh = false; } } s_q.clear(); ClBoard B; const BcGame& g = g_bc; B.l1 = cl_event(g); if (large) { B.tab = "BOTTOM 1ST"; B.l2 = cl_where(g); cl_large(t, 0, g, B, 1, kx, ky, 0); } else { B.tab = "MIDDLE 1st"; B.l2 = "DUE UP: GALLAHER, NICHOLSON, JOHNSON"; cl_small(t, 0, g, B, 1, kx, ky, 0); } return s_q; }
#endif
