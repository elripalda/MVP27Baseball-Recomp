// ---------------------------------------------------------------- a ballfield seen from behind home plate, for the pages with the men at their places (part of scorebook.inc, mark 198). In feet from home plate, x to the right, y to center field
struct SbField { float w, h; float x(float X, float Y) const { return w / 2 + X * w * .00323f / (1 + Y / 396); } float y(float Y) const { return h * .944f - Y * h * .00445f / (1 + Y / 396); } };
static void sb_field_art(BcCanvas& c, float W, float H) {
    const SbField F{W, H}; auto shape = [&](const std::vector<std::pair<float, float>>& p, uint32_t rgb, float a = 1) { std::vector<float> v; for (auto& q : p) { v.push_back(F.x(q.first, q.second)); v.push_back(F.y(q.second)); } c.poly(v, rgb, a); };
    auto arc = [](float cx, float cy, float r, float a0, float a1, int n = 48) { std::vector<std::pair<float, float>> p; for (int i = 0; i <= n; i++) { const float t = (a0 + (a1 - a0) * i / n) * 3.14159265f / 180; p.push_back({cx + r * std::sin(t), cy + r * std::cos(t)}); } return p; };
    auto fence = [&](float d) { std::vector<std::pair<float, float>> p; for (int i = 0; i <= 60; i++) { const float t = (-45 + 1.5f * i) * 3.14159265f / 180, r = 330 + 70 * std::cos(2 * t) + d; p.push_back({r * std::sin(t), r * std::cos(t)}); } return p; };
    c.rect(0, 0, W, H, 0x2b4a35); { auto p = fence(12); p.push_back({640, 200}); p.push_back({640, -20}); p.push_back({-640, -20}); p.push_back({-640, 200}); shape(p, 0x9a5b3a); }      // what lies outside, then the warning track
    shape({{0, 0}, {235, 235}, {640, 200}, {640, -40}, {-640, -40}, {-640, 200}, {-235, 235}}, 0x3f6a45); { auto p = fence(-4); p.push_back({0, 0}); shape(p, 0x4a7a4d); }      // foul ground, fair ground
    for (int i = 0; i < 9; i += 2) { std::vector<std::pair<float, float>> p; for (int k = 0; k <= 6; k++) { const float t = (-45 + 10.f * i + 10.f * k / 6) * 3.14159265f / 180, r = 326 + 70 * std::cos(2 * t); p.push_back({r * std::sin(t), r * std::cos(t)}); } p.push_back({0, 0}); shape(p, 0x53865a); }
    { auto p = arc(0, 60.5f, 95, -73, 73); p.push_back({0, -6}); shape(p, 0xa9663f); } const float b = 63.64f; shape({{0, 13}, {b - 6.5f, b}, {0, 2 * b - 13}, {-b + 6.5f, b}}, 0x4f8055);      // the infield: clay, the grass in it
    shape(arc(0, 0, 13, 0, 360), 0xa9663f); shape(arc(0, 60.5f, 9, 0, 360, 28), 0xa9663f); shape({{-1.6f, 60}, {1.6f, 60}, {1.6f, 61.4f}, {-1.6f, 61.4f}}, 0xf8f5e9);
    for (int s = -1; s < 2; s += 2) shape({{s * 1.f, 1}, {s * 235.f, 235}, {s * 238.f, 235}, {s * 2.8f, 0}}, 0xf1ebdc, .92f);                                                     // the lines
    for (auto& q : {std::pair<float, float>{b, b}, {0, 2 * b}, {-b, b}}) shape({{q.first, q.second - 3.6f}, {q.first + 3.6f, q.second}, {q.first, q.second + 3.6f}, {q.first - 3.6f, q.second}}, 0xf8f5e9); shape({{-2, 1.6f}, {2, 1.6f}, {2, 0}, {0, -2}, {-2, 0}}, 0xf8f5e9);
    { auto p = fence(16), q = fence(21); std::vector<std::pair<float, float>> r(p); for (size_t i = q.size(); i-- > 0;) r.push_back(q[i]); shape(r, 0x25382f); }                    // the wall
}
static void sb_field_board(SbBox b, float a, float kx, float ky) {      // in the frame the sheets have
    const float m = 13; const SbBox o = {b.x - m, b.y - m, b.w + 2 * m, b.h + 2 * m}; sb_nine(sb_shadow(kx, ky), {o.x - 16, o.y - 12, o.w + 32, o.h + 34}, 80, kx, ky, a, true); sb_nine(sb_frame(kx, ky), o, 60, kx, ky, a, true);
    const float w = 2 * b.w, h = 2 * b.h; const BcTex& T = picture(1022, "diamond" + std::to_string((int)w) + "x" + std::to_string((int)h), 2, 0, 0, w, h, kx, ky, [&] { return [=](BcCanvas& c) { sb_field_art(c, w, h); }; }); if (T.id) piece(T, b.x, b.y, kx, ky, a); else { sb_flat(0x25382f, b, a); s_late = true; }
    sb_fill(sbt(158, "grain", 1800, 880, kx, ky), b, kx, ky, a * .55f);
}
