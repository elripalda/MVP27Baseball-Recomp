// The shapes of the reticle (pci_shapes.h)
#include "pci_shapes.h"
#include "settings.h"
#include <algorithm>
#include <cmath>
typedef std::vector<float> Pts;
static const float PI = 3.14159265f;
static float area(const Pts& p) { float a = 0; const size_t n = p.size() / 2; for (size_t i = 0; i < n; i++) { const size_t j = (i + 1) % n; a += p[2 * i] * p[2 * j + 1] - p[2 * j] * p[2 * i + 1]; } return a; }
static void turn(Pts& p) { Pts q; for (size_t i = p.size() / 2; i-- > 0;) { q.push_back(p[2 * i]); q.push_back(p[2 * i + 1]); } p.swap(q); }
// a line w wide along these points. All polygons run the same way round, so that where two lines cross the mask is just full
static void stroke(PciInk& o, const Pts& in, bool closed, float w) {
    Pts p; for (size_t i = 0; i < in.size(); i += 2) if (p.empty() || std::hypot(in[i] - p[p.size() - 2], in[i + 1] - p.back()) > .05f) { p.push_back(in[i]); p.push_back(in[i + 1]); }
    int n = (int)p.size() / 2; if (closed && n > 2 && std::hypot(p[0] - p[2 * n - 2], p[1] - p[2 * n - 1]) < .05f) { p.resize(p.size() - 2); n--; } if (n < 2) return; Pts a, b;
    for (int i = 0; i < n; i++) {
        const int u = closed ? (i + n - 1) % n : std::max(0, i - 1), v = closed ? (i + 1) % n : std::min(n - 1, i + 1); float x0 = p[2 * i] - p[2 * u], y0 = p[2 * i + 1] - p[2 * u + 1], x1 = p[2 * v] - p[2 * i], y1 = p[2 * v + 1] - p[2 * i + 1];
        if (u == i) { x0 = x1; y0 = y1; } if (v == i) { x1 = x0; y1 = y0; } const float l0 = std::hypot(x0, y0), l1 = std::hypot(x1, y1); x0 /= l0; y0 /= l0; x1 /= l1; y1 /= l1;
        float nx = -(y0 + y1), ny = x0 + x1; const float l = std::hypot(nx, ny); if (l < .01f) { nx = -y0; ny = x0; } else { nx /= l; ny /= l; } const float k = w / 2 / std::max(.5f, nx * -y0 + ny * x0);      // a mitre, at most twice as long as the line is wide
        a.push_back(p[2 * i] + nx * k); a.push_back(p[2 * i + 1] + ny * k); b.push_back(p[2 * i] - nx * k); b.push_back(p[2 * i + 1] - ny * k);
    }
    if (closed) { if (std::fabs(area(a)) < std::fabs(area(b))) a.swap(b); if (area(a) < 0) turn(a); if (area(b) > 0) turn(b); o.poly.push_back(a); o.poly.push_back(b); }
    else { turn(b); a.insert(a.end(), b.begin(), b.end()); if (area(a) < 0) turn(a); o.poly.push_back(a); }
}
static void fill(PciInk& o, Pts p, float fat) { if (area(p) < 0) turn(p); if (fat > 0) stroke(o, p, true, 2 * fat); o.poly.push_back(p); }
static Pts disc(float x, float y, float rx, float ry, int n = 40) { Pts p; for (int i = 0; i < n; i++) { p.push_back(x + rx * std::cos(2 * PI * i / n)); p.push_back(y + ry * std::sin(2 * PI * i / n)); } return p; }
// a piece of the region's own edge, from angle a to b; k: so much of its size
static Pts edge(const PciSize& s, float a, float b, float k = 1) {
    const int n = std::max(8, (int)((b - a) * (s.rx + s.ry + s.gap) / 5)); Pts p;
    for (int i = 0; i <= n; i++) { const float t = a + (b - a) * i / n, y = std::sin(t); p.push_back(std::cos(t) * s.rx * k); p.push_back((y * s.ry + (y > 0 ? s.gap : -s.gap) * std::min(1.f, std::fabs(y) * 6)) * k); } return p;
}
static void dashes(PciInk& o, const Pts& p, int n, float fat, float w) {      // n even pieces of a closed line, as long as the gaps and a little more
    const size_t m = p.size() / 2; std::vector<float> at(1, 0.f); for (size_t i = 1; i < m; i++) at.push_back(at.back() + std::hypot(p[2 * i] - p[2 * i - 2], p[2 * i + 1] - p[2 * i - 1])); const float all = at.back(), one = all / n;
    auto put = [&](Pts& q, float s) { s = std::fmod(s + all, all); size_t i = 1; while (i + 1 < m && at[i] < s) i++; const float d = at[i] - at[i - 1], t = d > 0 ? (s - at[i - 1]) / d : 0; q.push_back(p[2 * i - 2] + (p[2 * i] - p[2 * i - 2]) * t); q.push_back(p[2 * i - 1] + (p[2 * i + 1] - p[2 * i - 1]) * t); };
    for (int k = 0; k < n; k++) { Pts q; const float a = (k - .28f) * one - fat, b = (k + .28f) * one + fat; for (int i = 0; i <= 8; i++) put(q, a + (b - a) * i / 8); stroke(o, q, false, w); }
}
static Pts bat(float r, float t, bool left) {                           // lying across the plate, the barrel away from the batter and over the middle; r: half its length, t: half as thick as the barrel
    static const float U[][2] = {{-1, .30f}, {-.995f, .52f}, {-.98f, .62f}, {-.955f, .62f}, {-.94f, .50f}, {-.925f, .34f}, {-.88f, .30f}, {-.55f, .31f}, {-.35f, .36f}, {-.15f, .47f}, {.05f, .64f}, {.25f, .83f}, {.42f, .95f}, {.58f, 1}, {.84f, 1}, {.92f, .93f}, {.965f, .76f}, {.99f, .46f}, {1, .18f}};
    const int n = (int)(sizeof U / sizeof *U); Pts p; const float m = left ? -1.f : 1.f; for (int i = 0; i < n; i++) { p.push_back(m * (U[i][0] - .36f) * r); p.push_back(-U[i][1] * t); } for (int i = n; i-- > 0;) { p.push_back(m * (U[i][0] - .36f) * r); p.push_back(U[i][1] * t); } return p;
}
static void seams(PciInk& o, float rx, float ry, float in, float bend, int stitches, float w, float fat) {      // the two seams of a baseball
    for (float side : {-1.f, 1.f}) {
        auto at = [&](float v, float& x, float& y) { x = side * rx * (in + bend * v * v); y = v * ry; }; Pts p; for (int i = 0; i <= 24; i++) { float x, y; at(-1 + i / 12.f, x, y); p.push_back(x); p.push_back(y); } stroke(o, p, false, w + 2 * fat);
        for (int i = 0; i < stitches; i++) { const float v = -.86f + 1.72f * i / (stitches - 1), l = rx * .13f; float x, y, x2, y2; at(v, x, y); at(v + .02f, x2, y2); const float d = std::hypot(x2 - x, y2 - y), tx = (x2 - x) / d, ty = (y2 - y) / d; stroke(o, {x - side * ty * l - tx * l * .45f, y + side * tx * l - ty * l * .45f, x, y, x + side * ty * l - tx * l * .45f, y - side * tx * l - ty * l * .45f}, false, w * .72f + 2 * fat); }
    }
}
const std::vector<std::string>& pci_shape_names(int part) {
    static const std::vector<std::string> C = {"Off", "Three Diamonds", "Three Dots", "Three Lines", "Dot", "Crosshair", "Diamond", "Small Ring", "Baseball", "Bat"}, R = {"Off", "Circle", "Dashed Circle", "Side Arcs", "Segments", "Brackets", "Diamond", "Hexagon", "Crosshair", "Wings", "Bat Outline", "Baseball Seams", "Home Plate"}; return part == PCI_CENTER ? C : R;
}
const std::vector<PciPreset>& pci_presets() {
    static const std::vector<PciPreset> P = {{"Classic", {1, 5, 2}}, {"Minimal", {4, 0, 4}}, {"Crosshair", {4, 8, 1}}, {"Bat", {4, 10, 4}}, {"Rings", {2, 1, 1}}, {"Wings", {2, 3, 9}}, {"Baseball", {8, 0, 2}}, {"Diamond", {6, 6, 12}}}; return P;
}
uint32_t pci_color(int k, uint32_t school) {
    static const uint32_t C[7] = {0xffffff, 0xffd23c, 0x7be36a, 0x5fd8f2, 0x5c9dff, 0xff5a4c, 0xff9a3c}; if (k == 7) return school & 0xffffff; const Settings& S = g_settings;
    return k == 8 ? (uint32_t)std::clamp(S.pci_red, 0, 255) << 16 | (uint32_t)std::clamp(S.pci_green, 0, 255) << 8 | (uint32_t)std::clamp(S.pci_blue, 0, 255) : C[std::clamp(k, 0, 6)];
}
PciSize pci_size(const PciShape& z, int part, float x, float y, float line, float center) {
    PciSize s; s.line = line; const bool in = part == PCI_INNER; s.rx = (in ? z.in_x : z.out_x) * x; s.ry = (in ? z.in_y : z.out_y) * y; s.gap = in ? (z.up + z.down) / 2 * y : 0; s.up = z.up * y; s.down = z.down * y;
    for (int i = 0; i < 3; i++) { s.sx[i] = z.sx[i] * x * center; s.sy[i] = std::max(2.f, z.sy[i] * y) * center; s.show[i] = .42f + .58f * z.show[i]; } return s;
}
std::vector<PciInk> pci_ink(int part, int shape, const PciSize& s, float fat) {
    std::vector<PciInk> all; if (shape <= 0 || shape >= (int)pci_shape_names(part).size()) return all; const float H = s.ry + s.gap, w = (part == PCI_INNER ? 2.3f : part == PCI_OUTER ? 1.6f : 1.8f) * s.line, W = w + 2 * fat;
    if (part == PCI_CENTER) {
        const float at[3] = {-s.up, 0, s.down}, r = s.sy[1], q = s.sx[1];
        if (shape <= 3) { for (int i = 0; i < 3; i++) { PciInk o; o.a = shape == 3 && i == 1 ? 1 : s.show[i]; const float x = s.sx[i], y = s.sy[i], e = std::min(x, y) * .84f;
            if (shape == 1) fill(o, {0, at[i] - y, x * .66f, at[i], 0, at[i] + y, -x * .66f, at[i]}, fat); else if (shape == 2) fill(o, disc(0, at[i], e, e), fat); else if (i == 1) fill(o, disc(0, 0, y * .72f, y * .72f), fat); else stroke(o, {-x * .5f - fat, at[i], x * .5f + fat, at[i]}, false, W); all.push_back(o); } return all; }
        PciInk o; const float R = 2.1f * r;
        if (shape == 4) fill(o, disc(0, 0, r * .95f, r * .95f), fat);
        else if (shape == 5) { const float a = q * .42f, b = q * 1.35f; for (float m : {-1.f, 1.f}) { stroke(o, {m * (a - fat), 0, m * (b + fat), 0}, false, W); stroke(o, {0, m * (a - fat), 0, m * (b + fat)}, false, W); } fill(o, disc(0, 0, w * .75f, w * .75f, 20), fat); }
        else if (shape == 6) stroke(o, {0, -R, R, 0, 0, R, -R, 0}, true, W);
        else if (shape == 7) stroke(o, disc(0, 0, R * .8f, R * .8f), true, W);
        else if (shape == 8) { stroke(o, disc(0, 0, R * 1.15f, R * 1.15f), true, w * .8f + 2 * fat); seams(o, R * 1.15f, R * .84f, .34f, .20f, 4, w * .62f, fat); }
        else fill(o, bat(q * 2.5f, r * 1.15f, s.left), fat);
        all.push_back(o); return all;
    }
    PciInk o; const float e = fat / std::max(4.f, (s.rx + H) / 2);        // (the dark edge goes a little beyond the ends of a line)
    if (shape == 1) stroke(o, edge(s, 0, 2 * PI), true, W);
    else if (shape == 2) dashes(o, edge(s, 0, 2 * PI), std::clamp((int)((s.rx + H) * PI / 21) / 2 * 2, 12, 32), fat, W);
    else if (shape == 3) for (int i = 0; i < 2; i++) stroke(o, edge(s, PI * i - .95f - e, PI * i + .95f + e), false, W);
    else if (shape == 4) for (int i = 0; i < 4; i++) stroke(o, edge(s, PI / 2 * i + PI / 4 - .30f - e, PI / 2 * i + PI / 4 + .30f + e), false, W);
    else if (shape == 5) for (float x : {-1.f, 1.f}) for (float y : {-1.f, 1.f}) { const float l = std::min(s.rx, H) * .52f, b = l * .42f; stroke(o, {x * s.rx, y * (H - l - fat), x * s.rx, y * (H - b), x * (s.rx - b), y * H, x * (s.rx - l - fat), y * H}, false, W); }
    else if (shape == 6) stroke(o, {0, -H, s.rx, 0, 0, H, -s.rx, 0}, true, W);
    else if (shape == 7) stroke(o, {-s.rx, 0, -s.rx * .52f, -H, s.rx * .52f, -H, s.rx, 0, s.rx * .52f, H, -s.rx * .52f, H}, true, W);
    else if (shape == 8) for (float m : {-1.f, 1.f}) { stroke(o, {m * (s.rx * .56f - fat), 0, m * (s.rx + fat), 0}, false, W); stroke(o, {0, m * (H * .56f - fat), 0, m * (H + fat)}, false, W); }
    else if (shape == 9) for (int i = 0; i < 2; i++) { static const float K[3][2] = {{1, .80f}, {.86f, .52f}, {.73f, .27f}}; for (const auto& k : K) stroke(o, edge(s, PI * i - k[1] - e, PI * i + k[1] + e, k[0]), false, W); }
    else if (shape == 10) stroke(o, bat(s.rx * 1.15f, std::min(.36f * H, .27f * s.rx), s.left), true, W);
    else if (shape == 11) seams(o, s.rx, H * .84f, .45f, .40f, 7, w, fat);
    else stroke(o, {-s.rx, -H, s.rx, -H, s.rx, H * .10f, 0, H, -s.rx, H * .10f}, true, W);
    all.push_back(o); return all;
}
