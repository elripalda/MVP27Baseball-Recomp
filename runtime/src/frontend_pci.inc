// The card beside the rows of the page "Hitting": the reticle over a strike zone, just as the game draws it (pci_shapes.cpp), for an average hitter. The right stick moves it with
// the settings of the page, so that they can be felt at once.
#include "pci_shapes.h"
uint32_t pci_school_color();                                            // broadcast.cpp
static const float PCI_CARD = 440;
static void pci_card_part(int part, int shape, const PciShape& z, float x, float y, float in, uint32_t rgb, float a) {
    const Settings& Z = g_settings; const float line = std::clamp(Z.pci_line, 50, 200) / 100.f * std::clamp(in / 7, .8f, 1.7f), big = std::clamp(Z.pci_center_size, 50, 200) / 100.f; PciSize s = pci_size(z, part, in * S, in * S, line * S, big);
    for (int edge = 1; edge >= 0; edge--) { int i = 0; for (const PciInk& k : pci_ink(part, shape, s, edge ? 1.3f * S : 0)) {
        float w = 0, h = 0; for (const auto& p : k.poly) for (size_t j = 0; j < p.size(); j += 2) { w = std::max(w, std::fabs(p[j])); h = std::max(h, std::fabs(p[j + 1])); } const int W = 2 * (int)std::ceil(w + 1), H = 2 * (int)std::ceil(h + 1);
        char name[80]; std::snprintf(name, sizeof name, "pci%d.%d.%d.%d.%d.%d", part, shape, Z.pci_line, part == PCI_CENTER ? Z.pci_center_size : 0, i++, edge);
        s_ui.shape(name, px(x) - W / 2, py(y) - H / 2, W, H, with_alpha(edge ? rgba(5, 7, 10) : 0xff000000u | rgb, a * k.a * (edge ? .42f : 1)), [&](UiMask& m) { for (const auto& p : k.poly) m.poly(p, 1, W / 2, H / 2); }); } }
}
static float draw_reticle_card(float a) {                               // returns where the text under it begins
    const Settings& Z = g_settings; const float x0 = RX, y0 = PY0, in = 11.5f, cx = x0 + RW / 2, cy = y0 + PCI_CARD / 2, zw = 9 * in, zh = 11 * in;
    // where it stands: at the starting point, moved by the right stick
    static const float P[9][2] = {{0, 0}, {0, .667f}, {0, -.667f}, {-.667f, 0}, {.667f, 0}, {-.667f, .667f}, {.667f, .667f}, {-.667f, -.667f}, {.667f, -.667f}}; static float rx = 0, ry = 0; static int start = -1, mode = -1; static u64 at = 0; const u64 now = host_time_ns();
    const int k = std::clamp(Z.pci_anchor, 0, 8); if (k != start || Z.pci_mode != mode || now - at > 500000000ull) { start = k; mode = Z.pci_mode; rx = P[k][0]; ry = P[k][1]; } const float dt = std::min(.05f, (now - at) / 1e9f); at = now;
    const float sx = s_pad ? std::max(-1.f, SDL_GameControllerGetAxis(s_pad, SDL_CONTROLLER_AXIS_RIGHTX) / 32767.f) : 0, sy = s_pad ? std::max(-1.f, SDL_GameControllerGetAxis(s_pad, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.f) : 0;
    pci_move(rx, ry, P[k][0], P[k][1], sx, -sy, false, dt, {Z.pci_mode, Z.pci_sens, Z.pci_sens_x, Z.pci_sens_y, Z.pci_dead, Z.pci_curve, Z.pci_smooth});
    // grass, clay and the plate, the zone and its nine fields
    const auto fade = [&](float x, float y, float w, float h, u32 c, float a0, float a1) { s_ui.gradient(px(x), py(y), px(x + w) - px(x), py(y + h) - py(y), c, a0 * a, a1 * a, true); }; const float clay = y0 + 354;
    box(x0, y0, RW, PCI_CARD, with_alpha(rgba(33, 52, 40), a)); fade(x0, y0, RW, clay - y0, rgba(8, 14, 11), .72f, .05f); box(x0, clay, RW, y0 + PCI_CARD - clay, with_alpha(rgba(104, 66, 44), a)); fade(x0, clay, RW, y0 + PCI_CARD - clay, rgba(20, 11, 7), .10f, .55f);
    { const int W = (int)std::ceil(17 * in * 1.14f * S) + 4, H = (int)std::ceil(46 * S) + 2; s_ui.shape("pciplate", px(cx) - W / 2, py(y0 + 373), W, H, with_alpha(rgba(236, 232, 222), .92f * a), [&](UiMask& m) { const float w = W - 4.f, h = H - 2.f; m.poly(std::vector<float>{2 + w * .06f, 1, 2 + w * .94f, 1, 2 + w, 1 + h * .42f, 2 + w / 2, 1 + h, 2, 1 + h * .42f}); }); }
    const u32 white = rgba(255, 255, 255); for (int i = 1; i < 3; i++) { box(cx - zw + 2 * zw * i / 3, cy - zh, 1, 2 * zh, with_alpha(white, .16f * a)); box(cx - zw, cy - zh + 2 * zh * i / 3, 2 * zw, 1, with_alpha(white, .16f * a)); }
    box(cx - zw - 1, cy - zh - 1, 2 * zw + 2, 2, with_alpha(white, .55f * a)); box(cx - zw - 1, cy + zh - 1, 2 * zw + 2, 2, with_alpha(white, .55f * a)); box(cx - zw - 1, cy - zh + 1, 2, 2 * zh - 2, with_alpha(white, .55f * a)); box(cx + zw - 1, cy - zh + 1, 2, 2 * zh - 2, with_alpha(white, .55f * a));
    const PciShape z = pci_shape(PciMan(), PciArm(), PCI_NORMAL, 2, 0, false); const float x = cx + rx * zw, y = cy - ry * zh, o = a * std::clamp(Z.pci_opacity, 0, 100) / 100; const uint32_t school = pci_school_color();
    pci_card_part(PCI_OUTER, Z.pci_shape_o, z, x, y, in, pci_color(Z.pci_color_o, school), o * .62f); pci_card_part(PCI_INNER, Z.pci_shape_i, z, x, y, in, pci_color(Z.pci_color_i, school), o); pci_card_part(PCI_CENTER, Z.pci_shape_c, z, x, y, in, pci_color(Z.pci_color_c, school), o);
    const auto tag = [&](const std::string& l, bool right) { const float w = wide(l, 15, FONT_LABEL, .8f) + 24, by = y0 + PCI_CARD - 32, bx = right ? x0 + RW - w : x0; box(bx, by, w, 32, with_alpha(D_PINE, a)); type(bx + 12, by + 16, l, 15, with_alpha(D_CREAM, a), FONT_LABEL, 0, .8f); };
    tag("PREVIEW", false); if (s_pad) tag("RIGHT STICK: TRY IT", true); return y0 + PCI_CARD + 22;
}
