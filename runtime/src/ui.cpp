// UI batch building, drawing letters and shapes from their outlines, and text layout (see ui.h).
#include "ui.h"
#include "ui_font.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

const UiAtlas& ui_atlas() { static UiAtlas a; if (a.px.empty()) { a.w = a.h = 8; a.px.assign(64, 255); } return a; }

// ---------------------------------------------------------------- the fonts
struct Letter { int cp, adv, n; const short* p; };             // p: the outlines
struct Face { const short* data; int count; const short* kern; int nkern; float cap; std::vector<Letter> g; std::unordered_map<int, int> other; };
static Face s_face[UI_FONTS];
static Face& face(UiFont f) {
    static bool ready = false;
    if (!ready) {
        ready = true;
#define FACE(id, N) s_face[id].data = kFont##N; s_face[id].count = kGlyphs##N; s_face[id].kern = kKern##N; s_face[id].nkern = kKern##N##_N; s_face[id].cap = kCap##N / 1000.0f;
        FACE(FONT_REGULAR, Regular) FACE(FONT_BOLD, Bold) FACE(FONT_DISPLAY, Display) FACE(FONT_SEMI, Semi) FACE(FONT_HEAVY, Heavy) FACE(FONT_MONO, Mono) FACE(FONT_COLLEGE, College) FACE(FONT_LABEL, Label)
#undef FACE
        for (Face& c : s_face) {
            const short* p = c.data;
            for (int i = 0; i < c.count; i++) {
                Letter l{(unsigned short)p[0], p[1], p[2], p + 3}; p += 3; for (int k = 0; k < l.n; k++) p += 1 + 2 * p[0];
                c.g.push_back(l); if (i >= 95) c.other[l.cp] = i;            // (the first 95 are the plain ones, 32 to 126, in order)
            }
        }
    }
    return s_face[f < UI_FONTS ? f : FONT_REGULAR];
}
static const Letter& letter(Face& f, uint32_t cp) {
    if (cp >= 32 && cp < 127) return f.g[cp - 32];
    auto it = f.other.find((int)cp); return f.g[it != f.other.end() ? it->second : '?' - 32];
}
static int kerning(const Face& f, uint32_t a, uint32_t b) {
    if (!f.nkern || a > 126 || b > 126) return 0;
    const int k = (int)(a << 8 | b); int lo = 0, hi = f.nkern - 1;
    while (lo <= hi) { const int m = (lo + hi) / 2, v = f.kern[m * 2]; if (v == k) return f.kern[m * 2 + 1]; if (v < k) lo = m + 1; else hi = m - 1; }
    return 0;
}
static uint32_t next_cp(const std::string& s, size_t& i) {       // UTF-8
    unsigned char c = (unsigned char)s[i++];
    if (c < 0x80) return c;
    int n = (c >= 0xf0) ? 3 : (c >= 0xe0) ? 2 : 1;
    uint32_t cp = c & (0x3f >> n);
    for (int k = 0; k < n && i < s.size(); k++) cp = (cp << 6) | ((unsigned char)s[i++] & 0x3f);
    return cp;
}

// ---------------------------------------------------------------- outlines to coverage: every edge adds the exact area it leaves to its right
void UiMask::line(float x0, float y0, float x1, float y1) {
    if (y0 == y1) return;
    float dir = 1; if (y0 > y1) { std::swap(x0, x1); std::swap(y0, y1); dir = -1; }
    const float dx = (x1 - x0) / (y1 - y0), W = (float)w; float x = x0; if (y0 < 0) x -= y0 * dx;
    for (int y = std::max(0, (int)std::floor(y0)); y < h && y < y1; y++) {
        const float dy = std::min((float)(y + 1), y1) - std::max((float)y, y0), xn = x + dx * dy, d = dy * dir;
        const float l = std::min(W, std::max(0.0f, std::min(x, xn))), r = std::min(W, std::max(0.0f, std::max(x, xn))); x = xn;
        float* o = &a[(size_t)y * (w + 2)]; const float lf = std::floor(l); const int li = (int)lf, ri = (int)std::ceil(r);
        if (ri <= li + 1) { const float m = .5f * (l + r) - lf; o[li] += d - d * m; o[li + 1] += d * m; }
        else {
            const float s = 1 / (r - l), xf = l - lf, a0 = .5f * s * (1 - xf) * (1 - xf), rf = r - ri + 1, am = .5f * s * rf * rf;
            o[li] += d * a0;
            if (ri == li + 2) o[li + 1] += d * (1 - a0 - am);
            else { const float a1 = s * (1.5f - xf); o[li + 1] += d * (a1 - a0); for (int k = li + 2; k < ri - 1; k++) o[k] += d * s; o[ri - 1] += d * (1 - (a1 + (ri - li - 3) * s) - am); }
            o[ri] += d * am;
        }
    }
}
void UiMask::poly(const short* p, int n, float k, float ox, float oy) {
    for (int i = 0; i < n; i++) { const short *u = p + 2 * i, *v = p + 2 * ((i + 1) % n); line(u[0] * k + ox, u[1] * k + oy, v[0] * k + ox, v[1] * k + oy); }
}
void UiMask::poly(const std::vector<float>& p, float k, float ox, float oy) {
    const size_t n = p.size() / 2;
    for (size_t i = 0; i < n; i++) { const float *u = &p[2 * i], *v = &p[2 * ((i + 1) % n)]; line(u[0] * k + ox, u[1] * k + oy, v[0] * k + ox, v[1] * k + oy); }
}
void UiMask::finish(std::vector<uint8_t>& out) const {
    out.resize((size_t)w * h);
    for (int y = 0; y < h; y++) { float s = 0; const float* r = &a[(size_t)y * (w + 2)]; for (int x = 0; x < w; x++) { s += r[x]; out[(size_t)y * w + x] = (uint8_t)(std::min(1.0f, std::fabs(s)) * 255 + .5f); } }
}

// ---------------------------------------------------------------- the pages
struct Slot { int page = -1, x = 0, y = 0, w = 0, h = 0, ox = 0, oy = 0; };         // ox, oy: from the pen to the picture's corner
static std::vector<UiPage> s_pages; static std::unordered_map<uint64_t, Slot> s_letters; static std::unordered_map<std::string, Slot> s_shapes;
static int s_dw = 0, s_dh = 0; static bool s_full = false;
std::vector<UiPage>& ui_pages() { return s_pages; }
void ui_new_frame(int dw, int dh) {
    if (dw == s_dw && dh == s_dh && !s_full) return;
    s_dw = dw; s_dh = dh; s_full = false; s_letters.clear(); s_shapes.clear();
    for (UiPage& p : s_pages) { p.x = p.y = p.row = 0; std::fill(p.px.begin(), p.px.end(), 0x00ffffffu); }
}
static Slot place(const UiMask& m) {
    std::vector<uint8_t> c; m.finish(c); Slot s; s.w = m.w; s.h = m.h;
    for (int i = 0; i < UI_PAGES; i++) {
        if (i == (int)s_pages.size()) { const int n = std::max(std::max(m.w, m.h) + 2, s_dh > 1100 ? 2048 : 1024); UiPage p; p.w = p.h = n; p.px.assign((size_t)n * n, 0x00ffffffu); s_pages.push_back(std::move(p)); }
        UiPage& p = s_pages[i];
        if (p.x + m.w + 1 > p.w) { if (p.y + p.row + m.h + 1 > p.h) continue; p.x = 0; p.y += p.row; p.row = 0; }
        if (m.w + 1 > p.w || p.y + m.h + 1 > p.h) continue;
        s.page = i; s.x = p.x; s.y = p.y; p.x += m.w + 1; p.row = std::max(p.row, m.h + 1); p.dirty = true;
        for (int y = 0; y < m.h; y++) for (int x = 0; x < m.w; x++) p.px[(size_t)(s.y + y) * p.w + s.x + x] = 0x00ffffffu | (uint32_t)c[(size_t)y * m.w + x] << 24;
        return s;
    }
    s_full = true; return s;                                      // the next frame starts afresh
}
static void put(UiBatch& b, const Slot& s, float x, float y, uint32_t color) {
    if (s.page < 0) return; const UiPage& p = s_pages[s.page];
    b.q.push_back({x, y, (float)s.w, (float)s.h, (float)s.x / p.w, (float)s.y / p.h, (float)(s.x + s.w) / p.w, (float)(s.y + s.h) / p.h, color, 0, (float)(UI_PAGE0 + s.page), UI_IMAGE});
}
static const Slot& draw_letter(Face& f, UiFont font, const Letter& l, int size4, int phase) {
    const uint64_t key = (uint64_t)font << 40 | (uint64_t)l.cp << 20 | (uint64_t)size4 << 2 | phase;
    auto it = s_letters.find(key); if (it != s_letters.end()) return it->second;
    const float k = size4 / 4000.0f, sub = phase / 4.0f; float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f; const short* p = l.p;
    for (int i = 0; i < l.n; i++) { const int n = *p++; for (int j = 0; j < n; j++, p += 2) { x0 = std::min(x0, p[0] * k); x1 = std::max(x1, p[0] * k); y0 = std::min(y0, p[1] * k); y1 = std::max(y1, p[1] * k); } }
    Slot s;
    if (l.n) {
        const int ox = (int)std::floor(x0 + sub), oy = (int)std::floor(y0); UiMask m((int)std::ceil(x1 + sub) - ox + 1, (int)std::ceil(y1) - oy + 1); p = l.p;
        for (int i = 0; i < l.n; i++) { const int n = *p++; m.poly(p, n, k, sub - ox, (float)-oy); p += 2 * n; }
        s = place(m); s.ox = ox; s.oy = oy;
    }
    (void)f; return s_letters[key] = s;
}
void UiBatch::shape(const char* name, float x, float y, int w, int h, uint32_t color, const std::function<void(UiMask&)>& draw) {
    if (w <= 0 || h <= 0 || (color >> 24) == 0) return;
    const std::string key = std::string(name) + ":" + std::to_string(w) + "x" + std::to_string(h);
    auto it = s_shapes.find(key);
    if (it == s_shapes.end()) { UiMask m(w, h); draw(m); it = s_shapes.emplace(key, place(m)).first; }
    put(*this, it->second, std::round(x), std::round(y), color);
}

// ---------------------------------------------------------------- the batch
void UiBatch::rect(float x, float y, float w, float h, uint32_t color, float radius) {
    if ((color >> 24) == 0 || w <= 0 || h <= 0) return;
    q.push_back({x, y, w, h, 0, 0, 0, 0, color, radius, 0, UI_RECT});
}
void UiBatch::image(int id, float x, float y, float w, float h, float u0, float v0, float u1, float v1, uint32_t color, float radius) {
    if ((color >> 24) == 0 || w <= 0 || h <= 0) return;
    q.push_back({x, y, w, h, u0, v0, u1, v1, color, radius, (float)id, UI_IMAGE});
}
void UiBatch::gradient(float x, float y, float w, float h, uint32_t color, float a0, float a1, bool vertical, float radius) {
    if (w <= 0 || h <= 0 || (a0 <= 0 && a1 <= 0)) return;
    // the alpha ramp rides in the texture coordinates: u (horizontal) or v (vertical) runs a0 -> a1
    if (vertical) q.push_back({x, y, w, h, 0, a0, 0, a1, color, radius, 1, UI_GRADIENT});
    else q.push_back({x, y, w, h, a0, 0, a1, 0, color, radius, 0, UI_GRADIENT});
}
void UiBatch::outline(float x, float y, float w, float h, uint32_t color, float radius, float width) {
    if ((color >> 24) == 0) return;
    q.push_back({x, y, w, h, 0, 0, 0, 0, color, radius, width, UI_RECT});
}
void UiBatch::shadow(float x, float y, float w, float h, float radius, float blur, uint32_t color) {
    q.push_back({x - blur, y - blur, w + 2 * blur, h + 2 * blur, 0, 0, 0, 0, color, radius, blur, UI_SHADOW});
}
float UiBatch::text_base(float x, float y, const std::string& s, float size, uint32_t color, UiFont font, float spacing) {
    Face& f = face(font); const int size4 = std::max(4, (int)std::lround(size * 4)); const float k = size4 / 4000.0f, base = std::round(y); float pen = x; uint32_t last = 0;
    for (size_t i = 0; i < s.size();) {
        const uint32_t cp = next_cp(s, i); const Letter& l = letter(f, cp);
        if (last) pen += kerning(f, last, cp) * k; last = cp;
        if (l.n && (color >> 24)) { const float px = std::floor(pen * 4 + .5f) / 4, whole = std::floor(px); const Slot& g = draw_letter(f, font, l, size4, (int)((px - whole) * 4)); put(*this, g, whole + g.ox, base + g.oy, color); }
        pen += l.adv * k + spacing;
    }
    return pen - x;
}
float UiBatch::text(float x, float y, const std::string& s, float size, uint32_t color, UiFont font, float spacing) { return text_base(x, y + size * (.6f + face(font).cap / 2), s, size, color, font, spacing); }
float ui_text_width(const std::string& s, float size, UiFont font, float spacing) {
    Face& f = face(font); const float k = std::max(4, (int)std::lround(size * 4)) / 4000.0f; float w = 0; uint32_t last = 0;
    for (size_t i = 0; i < s.size();) { const uint32_t cp = next_cp(s, i); if (last) w += kerning(f, last, cp) * k; last = cp; w += letter(f, cp).adv * k + spacing; }
    return w;
}
float ui_line_height(float size) { return size * 1.2f; }
float ui_cap(float size, UiFont font) { return size * face(font).cap; }
std::string ui_fit(const std::string& s, float maxw, float size, UiFont font, float spacing) {
    if (ui_text_width(s, size, font, spacing) <= maxw) return s;
    std::string t = s;
    while (!t.empty()) {
        while (!t.empty() && ((unsigned char)t.back() & 0xc0) == 0x80) t.pop_back();
        if (!t.empty()) t.pop_back();
        while (!t.empty() && t.back() == ' ') t.pop_back();
        if (ui_text_width(t + "\xE2\x80\xA6", size, font, spacing) <= maxw) break;
    }
    return t + "\xE2\x80\xA6";
}
std::vector<std::string> ui_wrap(const std::string& s, float maxw, float size, UiFont font) {
    std::vector<std::string> out; std::string line; size_t p = 0;
    while (p <= s.size()) {
        size_t e = s.find_first_of(" \n", p); if (e == std::string::npos) e = s.size();
        const std::string word = s.substr(p, e - p), cand = line.empty() ? word : line + " " + word;
        if (!line.empty() && ui_text_width(cand, size, font) > maxw) { out.push_back(line); line = word; } else line = cand;
        if (e < s.size() && s[e] == '\n') { out.push_back(line); line.clear(); }
        p = e + 1;
    }
    if (!line.empty()) out.push_back(line);
    return out;
}
float ui_text_wrapped(UiBatch& b, float x, float y, float maxw, const std::string& s, float size, uint32_t color, UiFont font) {
    float yy = y; for (const std::string& l : ui_wrap(s, maxw, size, font)) { b.text(x, yy, l, size, color, font); yy += ui_line_height(size); }
    return yy - y;
}
void ui_outline(UiMask& m, const std::string& s, float size, float x, float base, float ax, float ay, UiFont font, bool hole) {
    Face& f = face(font); const float k = size / 1000; uint32_t was = 0; std::vector<float> v;
    for (size_t i = 0; i < s.size();) {
        const uint32_t cp = next_cp(s, i); const Letter& l = letter(f, cp); if (was) x += kerning(f, was, cp) * k; was = cp; const short* p = l.p; float top = 0;
        for (int pass = 0; pass < 2; pass++) { const short* q = p; for (int j = 0; j < l.n; j++) { const int n = *q++; if (!pass) { float a = 0; for (int t = 0; t < n; t++) { const short *u = q + 2 * t, *w = q + 2 * ((t + 1) % n); a += (float)u[0] * w[1] - (float)w[0] * u[1]; } if (std::fabs(a) > std::fabs(top)) top = a; }
            else { v.resize(2 * n); const bool turn = (top > 0) == hole; for (int t = 0; t < n; t++) { const int e = turn ? n - 1 - t : t; v[2 * t] = (x + q[2 * e] * k) * ax; v[2 * t + 1] = (base + q[2 * e + 1] * k) * ay; } m.poly(v); } q += 2 * n; } }
        x += l.adv * k;
    }
}
