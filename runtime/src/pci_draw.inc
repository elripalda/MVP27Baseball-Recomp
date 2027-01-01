// The reticle of the zone hitting (pci.cpp works out where it is and how large its regions are; what is drawn here is exactly what counts there). Every part has a shape of its own (pci_shapes.cpp).
// Each part is a small picture of its own at the size of the screen's pixels; only when a size or a colour changes it is drawn again, so that moving it costs nothing.
#include "pci.h"
#include "pci_shapes.h"
#include "settings.h"
// the color of the school that bats, as it can be seen on grass and clay: a dark one gives way to the school's second color, or gets lighter. Between games (the settings page) a light blue
uint32_t pci_school_color() {
    const BcTeam& t = g_bc.team[g_bc.bottom ? 1 : 0]; if (t.c1 == 0x444444 && t.c2 == 0x888888) return 0x7bafd4; const auto light = [](uint32_t c) { return (.299f * (c >> 16 & 255) + .587f * (c >> 8 & 255) + .114f * (c & 255)) / 255; };
    uint32_t c = t.c1 & 0xffffff; if (light(c) < .30f && light(t.c2) > light(c) + .10f) c = t.c2 & 0xffffff; const float l = light(c), k = l < .36f ? (.36f - l) / (1 - l) : 0; uint32_t o = 0; for (int i = 16; i >= 0; i -= 8) { const float v = c >> i & 255; o |= (uint32_t)(v + (255 - v) * k) << i; } return o;
}
// a stroke along an ellipse whose halves stand 'gap' away from the middle (the inner region: three sweet spots one above the other), from angle a0 to a1; w wide
static void pci_arc(BcCanvas& c, float rx, float ry, float gap, float a0, float a1, float w, uint32_t rgb, float a) {
    const int n = std::max(6, (int)((a1 - a0) * (rx + ry + gap) / 5)); std::vector<float> q; q.reserve((size_t)n * 4 + 4);
    auto at = [&](float t, float d) { const float s = std::sin(t), k = std::cos(t), nx = k / std::max(1.f, rx), ny = s / std::max(1.f, ry), l = std::sqrt(nx * nx + ny * ny); q.push_back(k * rx + nx / l * d); q.push_back(s * ry + (s > 0 ? gap : -gap) * std::min(1.f, std::fabs(s) * 6) + ny / l * d); };
    for (int i = 0; i <= n; i++) at(a0 + (a1 - a0) * i / n, w / 2); for (int i = n; i >= 0; i--) at(a0 + (a1 - a0) * i / n, -w / 2); c.poly(q, rgb, a);
}
// one part of the reticle as a picture: first its dark edge, then the part itself
static const BcTex& pci_part(int part, int shape, const PciSize& s, uint32_t rgb, float kx, float ky) {
    static struct { std::string key; float w = 0, h = 0; } made[3]; char k[260]; std::snprintf(k, sizeof k, "%d %d %x %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.2f %.2f %.2f %.2f %d", part, shape, rgb, s.rx, s.ry, s.gap, s.up, s.down, s.sx[0], s.sx[1], s.sy[0], s.sy[1], s.show[0], s.show[1], s.show[2], s.line, s.left);
    auto& m = made[part]; if (m.key != k) { m.key = k; m.w = m.h = 1; for (const PciInk& i : pci_ink(part, shape, s, 1.3f)) for (const auto& p : i.poly) for (size_t j = 0; j < p.size(); j += 2) { m.w = std::max(m.w, std::fabs(p[j]) + 1); m.h = std::max(m.h, std::fabs(p[j + 1]) + 1); } }
    return picture(970 + part, k, 1, -m.w, -m.h, 2 * m.w, 2 * m.h, kx, ky, [&] { return [=](BcCanvas& c) { for (float fat : {1.3f, 0.f}) for (const PciInk& i : pci_ink(part, shape, s, fat)) {
        UiMask q(c.w, c.h); for (std::vector<float> p : i.poly) { for (size_t j = 0; j < p.size(); j += 2) { p[j] = c.X(p[j]); p[j + 1] = c.Y(p[j + 1]); } q.poly(p); } c.mask(q, 0, 0, fat > 0 ? 0x05070a : rgb, fat > 0 ? i.a * .42f : i.a); } }; });
}
static void pci_put(float kx, float ky) {
    const PciView v = pci_view(); if (!v.on && v.test.empty()) return; const Settings& S = g_settings; const float PI = 3.14159265f;
    if (v.on && s_face.size() < 100000) {
        const uint32_t school = pci_school_color(); const float ix = std::hypot(v.ux, v.uy), iy = std::hypot(v.vx, v.vy); const PciShape& z = v.shape; const bool told = v.out.contact[0] != 0, gold = told && v.out.perfect;
        const float line = std::clamp(S.pci_line, 50, 200) / 100.f * std::clamp(ix / 7, .8f, 1.7f), big = std::clamp(S.pci_center_size, 50, 200) / 100.f, a = v.a * std::clamp(S.pci_opacity, 0, 100) / 100; const int shape[3] = {S.pci_shape_c, S.pci_shape_i, S.pci_shape_o}, color[3] = {S.pci_color_c, S.pci_color_i, S.pci_color_o};
        for (int part : {PCI_OUTER, PCI_INNER, PCI_CENTER}) if (shape[part] > 0 && a > 0) {      // how far he reaches at all; where he hits it well; the sweet spots (fly ball, line drive, ground ball), what he likes to hit stands out
            PciSize s = pci_size(z, part, ix, iy, line, big); s.left = v.left; const BcTex& p = pci_part(part, shape[part], s, gold && part != PCI_OUTER ? 0xffd23c : pci_color(color[part], school), kx, ky);
            if (p.id) s_q.push_back({p.id, p.w, p.h, v.x - p.w / kx / 2, v.y - p.h / ky / 2, p.w / kx, p.h / ky, 0, 0, 1, 1, part == PCI_OUTER ? a * .62f : a});
        }
        if (gold && v.since < .7f) {                                   // Perfect-Perfect: a ring of gold runs outward
            const BcTex& p = picture(974, "gold", 1, -110, -110, 220, 220, kx, ky, [&] { return [=](BcCanvas& c) { for (int i = 0; i < 5; i++) pci_arc(c, 96 - i * .8f, 96 - i * .8f, 0, 0, 2 * PI, 14 - 2.6f * i, 0xffd23c, .16f + .12f * i); }; });
            const float u = v.since / .7f, e = 1 - (1 - u) * (1 - u), s = (.35f + 1.15f * e) * std::max(z.in_x * ix, (z.in_y + (z.up + z.down) / 2) * iy) / 60, w = p.w / kx * s, h = p.h / ky * s; if (p.id) s_q.push_back({p.id, p.w, p.h, v.x - w / 2, v.y - h / 2, w, h, 0, 0, 1, 1, (1 - u) * (1 - u) * .95f});
        }
    }
    if (!v.test.empty()) {                                              // what the engine works out, only with pci_test in the settings file
        std::vector<std::string> L; for (size_t i = 0, j; i <= v.test.size(); i = j + 1) { j = std::min(v.test.find('\n', i), v.test.size()); L.push_back(v.test.substr(i, j - i)); } const std::string head = L.empty() ? "" : L[0]; const float H = 24.f * L.size() + 22;
        const BcTex& p = picture(973, v.test, 1, 0, 0, 640, H, kx, ky, [&] { return [=](BcCanvas& c) { static const BcFont T = {"arial-medium", 19, 1, 0, 0xf2f2ee}; c.round(0, 0, 640, H, 8, 0x05070a, .78f); for (size_t i = 0; i < L.size(); i++) c.left(fit(T, L[i], 606), 16, 31.f + 24 * i, L[i]); }; });
        quad(p, 40, 250, kx, ky, 1, 0, 0, 1, 1, true);
    }
}
