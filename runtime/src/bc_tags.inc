// The pitches to choose from in the Classic Presentation: Ripalda's kit "CWS-2010-Pitch-Tags" (Vector/Neutral.svg, Selected.svg), shape by shape and in its own colors, so that every pitch
// the game knows gets a tag out of the same parts. In pixels of a 4K picture; a tag is 468 x 151 and lies at 10, 8 on its canvas of 488 x 172
struct PtStop { float at; uint32_t rgb; };
static void pt_color(const PtStop* s, int n, float t, float* o) { int i = 0; while (i < n - 2 && t > s[i + 1].at) i++; const float f = std::min(1.f, std::max(0.f, (t - s[i].at) / (s[i + 1].at - s[i].at))); for (int k = 0; k < 3; k++) o[k] = ((s[i].rgb >> (16 - 8 * k) & 255) * (1 - f) + (s[i + 1].rgb >> (16 - 8 * k) & 255) * f) / 255; }
// a shape filled by paint(x, y, color): gives how solid it is there
static void pt_paint(BcCanvas& c, const std::vector<float>& q, const std::function<float(float, float, float*)>& paint) {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f; for (size_t i = 0; i < q.size(); i += 2) { x0 = std::min(x0, c.X(q[i])); x1 = std::max(x1, c.X(q[i])); y0 = std::min(y0, c.Y(q[i + 1])); y1 = std::max(y1, c.Y(q[i + 1])); }
    const int ix = (int)std::floor(x0), iy = (int)std::floor(y0); UiMask m((int)std::ceil(x1) - ix + 1, (int)std::ceil(y1) - iy + 1); std::vector<float> t(q.size()); for (size_t i = 0; i < q.size(); i += 2) { t[i] = c.X(q[i]) - ix; t[i + 1] = c.Y(q[i + 1]) - iy; } m.poly(t);
    std::vector<uint8_t> v; m.finish(v); float o[3]; for (int j = std::max(0, -iy); j < m.h && j + iy < c.h; j++) for (int i = std::max(0, -ix); i < m.w && i + ix < c.w; i++) if (const uint8_t k = v[(size_t)j * m.w + i]) { const float a = paint((i + ix + .5f) / c.kx + c.ox, (j + iy + .5f) / c.ky + c.oy, o); if (a > 0) c.dot(i + ix, j + iy, o, a * k / 255); }
}
static void pt_grad(BcCanvas& c, const std::vector<float>& q, float y0, float y1, const PtStop* s, int n) { pt_paint(c, q, [&](float, float y, float* o) { pt_color(s, n, (y - y0) / (y1 - y0), o); return 1.f; }); }
static std::vector<float> pt_round(float x, float y, float W, float H, float r) { std::vector<float> q; const float C[4][3] = {{x + W - r, y + r, -1.5707963f}, {x + W - r, y + H - r, 0}, {x + r, y + H - r, 1.5707963f}, {x + r, y + r, 3.1415927f}}; for (auto& e : C) for (int i = 0; i <= 8; i++) { const float t = e[2] + i * .19634954f; q.push_back(e[0] + r * std::cos(t)); q.push_back(e[1] + r * std::sin(t)); } return q; }
static const PtStop PT_IVORY[] = {{0, 0xd7d6d2}, {.13f, 0xebeae6}, {.485f, 0xffffff}, {.5f, 0xffffff}, {.512f, 0xe4e4e3}, {1, 0xf6f6f6}}, PT_SCARLET[] = {{0, 0x850001}, {.11f, 0xb41012}, {.485f, 0xc91b1e}, {.5f, 0xc91b1e}, {.512f, 0xa20005}, {.89f, 0x8f0000}, {1, 0x740004}},
    PT_CLARET[] = {{0, 0x380003}, {.34f, 0xb71314}, {.5f, 0xc21d21}, {.519f, 0x7b0000}, {.9f, 0x700001}, {1, 0x8b0d0e}}, PT_OX[] = {{0, 0x1b0000}, {.5f, 0x730709}, {.52f, 0x490001}, {1, 0x330002}}, PT_SLATE[] = {{0, 0x080809}, {.13f, 0x161618}, {.5f, 0x29292b}, {.515f, 0x0b0b0d}, {1, 0x020203}}, PT_FRAME[] = {{0, 0x181819}, {.2f, 0x0d0c0c}, {1, 0x050505}};
// the red foot with the dark plate on it. w: how wide the bar above is
static void pt_foot(BcCanvas& c, float x, float y, float w) {
    const std::vector<float> T = {x + 43, y + 73, x + w - 43, y + 73, x + w - 72, y + 151, x + 72, y + 151}, R = {x + w / 2, y + 73, x + w - 43, y + 73, x + w - 72, y + 151, x + w / 2, y + 151}; pt_grad(c, T, y + 73, y + 151, PT_CLARET, 6); pt_grad(c, R, y + 73, y + 151, PT_OX, 4);
    pt_paint(c, T, [&](float u, float, float* o) { o[0] = o[1] = o[2] = 0; const float t = (u - x - 43) / (w - 86); return t < .11f ? .72f * (1 - t / .11f) : t < .64f ? 0.f : std::min(.36f, .36f * (t - .64f) / .35f); }); pt_grad(c, pt_round(x + 102, y + 76, w - 204, 76, 2), y + 76, y + 152, PT_SLATE, 5);
}
static void pt_shade(BcCanvas& c, float x, float y, float w) { c.poly({x + 43, y + 78, x + w - 43, y + 78, x + w - 72, y + 156, x + 72, y + 156}, 0, .19f); c.round(x, y + 5, w, 84, 7, 0x000000, .19f); }
static void pt_plate(BcCanvas& c, float x, float y, float w, bool lit) { pt_grad(c, pt_round(x, y, w, 84, 7), y, y + 84, PT_FRAME, 3); pt_grad(c, pt_round(x + 10, y + 6, w - 20, 72, 3), y + 6, y + 78, lit ? PT_SCARLET : PT_IVORY, lit ? 7 : 6); }
// the button: cross, circle, square, triangle, R1 (the numbers of pad_key)
static void pt_key(BcCanvas& c, int n, float x, float y, uint32_t disc, uint32_t sign) {
    if (key_pic(c, n, x, y, 66, 56, disc, sign)) return;
    if (n == 4) { c.round(x - 30, y - 21, 60, 42, 7, disc); c.centre({"arial-bold", 32, 1, 0, sign}, x, y + 11.5f, "R1"); return; } c.circle(x, y, 28, disc); auto line = [&](float x0, float y0, float x1, float y1, float w) { bar_line(c, x + x0, y + y0, x + x1, y + y1, w, sign); };
    if (n == 0) { line(-13.9f, -13.9f, 13.9f, 13.9f, 5.4f); line(-13.9f, 13.9f, 13.9f, -13.9f, 5.4f); } else if (n == 1) { c.circle(x, y, 17.7f, sign); c.circle(x, y, 12.3f, disc); } else if (n == 2) { c.rect(x - 15.7f, y - 15.7f, 31.4f, 31.4f, sign); c.rect(x - 10.3f, y - 10.3f, 20.6f, 20.6f, disc); }
    else { line(0, -17, 17, 12, 4.9f); line(17, 12, -17, 12, 4.9f); line(-17, 12, 0, -17, 4.9f); for (auto& p : {std::array<float, 2>{0, -17}, {17, 12}, {-17, 12}}) c.circle(x + p[0], y + p[1], 2.45f, sign); }
}
static void pt_word(BcCanvas& c, float x, float base, const std::string& s, uint32_t rgb, float most, float cap = 45.4f) { std::string t; for (char ch : s) t += ch == ' ' ? "  " : std::string(1, ch); BcFont f = {"impact", cap / cl_cap("impact") * 1000, 1.27f, 0, rgb}; c.centre(fit(f, t, most), x, base, t); }      // (two blanks between words, as in the kit)
static void pt_tag(BcCanvas& c, int n, bool lit, const BcSlot& p) {
    static const char* const NAME[15] = {"4-SEAM", "CHANGEUP", "CURVEBALL", "KNUCKLEBALL", "SCREWBALL", "SINKER", "SLIDER", "SPLITTER", "2-SEAM", "CUTTER", "CIRCLE CHANGE", "FORKBALL", "KNUCKLE CURVE", "PALMBALL", "SLURVE"};
    const float x = 10, y = 8; const bool right = n == 2 || n == 3; pt_shade(c, x, y, 468); pt_foot(c, x, y, 468);
    if (p.hi > 0) { const std::string m = p.lo < p.hi ? std::to_string(p.lo) + " - " + std::to_string(p.hi) : std::to_string(p.hi); const BcFont N = {"arial-bi", 48.7f, .94f, 0, 0xfafafa}, U = {"arial-bi", 34.8f, .97f, 0, 0xfafafa}; c.centre(fit(N, m, 146), x + 192.7f, y + 133.5f, m); c.left(U, x + 274.5f, y + 134, "MPH"); }
    pt_plate(c, x, y, 468, lit); c.rect(x + (right ? 380 : 88), y + 15, 2, 54, lit ? 0x720005 : 0xb3b2b0); pt_key(c, n, x + (right ? 419 : 49), y + 42, lit ? 0xffffff : 0x101012, lit ? 0xa00005 : 0xfafafa);
    pt_word(c, x + (right ? 195 : 273), y + 65.2f, p.kind >= 0 && p.kind < 15 ? NAME[p.kind] : "", lit ? 0xffffff : 0x101012, 333);
}
// how much is left in his arm and how sure he is of it, out of the same parts: 700 x 78, its bars at 178 and 512, 150 x 16 each
static void pt_bar(BcCanvas& c) {
    c.round(10, 13, 680, 58, 7, 0x000000, .19f); pt_grad(c, pt_round(10, 8, 680, 58, 7), 8, 66, PT_FRAME, 3); const std::vector<float> L = {18, 14, 40, 14, 34, 60, 18, 60}, R = {660, 14, 682, 14, 682, 60, 666, 60}; pt_grad(c, L, 14, 60, PT_CLARET, 6); pt_grad(c, R, 14, 60, PT_OX, 4); pt_grad(c, pt_round(44, 14, 612, 46, 2), 14, 60, PT_SLATE, 5);
    const BcFont F = {"arial-bi", 30, .94f, 0, 0xfafafa}; c.left(F, 60, 47.6f, "ENERGY"); c.left(fit(F, "CONFIDENCE", 158), 346, 47.6f, "CONFIDENCE"); for (float x : {190.f, 518.f}) { c.rect(x - 3, 26, 126, 22, 0x9b9b9e); c.rect(x, 29, 120, 16, 0x060607); }
}
static void pt_help(BcCanvas& c, bool pick) { c.round(6, 9, 232, 52, 6, 0x000000, .19f); pt_grad(c, pt_round(6, 4, 232, 52, 6), 4, 56, PT_FRAME, 3); pt_grad(c, pt_round(12, 8, 220, 44, 3), 8, 52, PT_IVORY, 6); if (!key_pic(c, pick ? 5 : 6, 44, 30, 52, 37, 0x101012, 0xfafafa)) { c.round(20, 13, 48, 34, 6, 0x101012); c.centre({"arial-bold", 26, 1, 0, 0xfafafa}, 44, 39.2f, pad_shoulder()); } pt_word(c, 151, 43.6f, pick ? "PICK OFF" : "ASK KYLE", 0x101012, 140, 28); }      // 244 x 66: what else a button does
// t: ticks since they came, c: since one was chosen (-1: not yet), o: since they were taken away; shut: 1 there, 0 gone; aside: how far out they stand
static const float PT_AT[5][2] = {{2878, 1110}, {3128, 928}, {2628, 928}, {2628, 746}, {3128, 746}};
static void pt_show(const BcGame& G, float t, int c, int chosen, float shut, float energy, float conf, float aside, bool left, float a, float kx, float ky) {
    auto lin = [](float k) { return std::min(1.f, std::max(0.f, k)); }; const float dx = left ? -1192 - aside : aside, up = left ? -52 : 0, X = 1556 + dx; char k[60]; static const float WAIT[5] = {0, 3, 3, 6, 6};
    auto piece = [&](const BcTex& p, float cx, float cy) { ClPiece q; if (!p.now) s_late = true; if (p.id) { q.t = &p; q.w = p.w / kx; q.h = p.h / ky; q.x = std::round((cx - q.w / 2) * kx) / kx; q.y = std::round((cy - q.h / 2) * ky) / ky; } return q; };
    {   const float e = lin((t - 8) / 14), al = shut * (c < 0 ? 1 : 1 - lin((c - (chosen > 4 ? 0 : 26)) / 10.f)), y = 350 + up; const ClPiece b = piece(picture(40, "bar 10", 2, 0, 0, 700, 78, kx, ky, [&] { return [=](BcCanvas& c) { pt_bar(c); }; }), X, y); cl_put(b, a * al * std::min(1.f, 2 * e), cl_flip(b, ease(e), false));
        if (e >= 1 && al > 0) { const float q = lin((t - 20) / 10) * al * a; cl_fill(cl_plain(energy > .5f ? 0xe6b84a : energy > .25f ? 0xdd7a28 : 0xd21c1c), X - 80, y - 5, 60 * lin(energy), 8, q); cl_fill(cl_plain(0xd2d2ce), X + 84, y - 5, 60 * lin(conf), 8, q); } }
    for (int z = 0; z < 2; z++) for (int i = 0; i < G.slots && i < 5; i++) {
        const bool mine = i == chosen; if (mine != (z == 1)) continue; const BcSlot S = G.slot[i]; const float cx = PT_AT[i][0] / 2 + 117 + dx, cy = PT_AT[i][1] / 2 + 37.75f + up + 1.25f, n = t - WAIT[i], e = ease(n / 14), top = cy - 42; if (n <= 0) continue;
        snprintf(k, sizeof k, "10 %d %d %d %d", i, S.kind, S.lo, S.hi); const BcTex& p = picture(30 + i, k + bk(), 2, 0, 0, 488, 172, kx, ky, [&] { return [=](BcCanvas& c) { pt_tag(c, i, false, S); }; }); const BcTex& l = picture(35 + i, std::string("lit ") + k + bk(), 2, 0, 0, 488, 172, kx, ky, [&] { return [=](BcCanvas& c) { pt_tag(c, i, true, S); }; });
        float al = std::min(1.f, 3 * e) * shut, open = e; if (c >= 0 && !mine) { const float q = lin(c / 9.f); open *= 1 - q; al *= 1 - q * q; } if (mine) al *= 1 - lin((c - 34) / 10.f); const ClPiece P = piece(mine && l.id ? l : p, cx, cy); ClM m; if (open < 1) m = cl_flip(P, open); else { m.px = m.ex = cx; m.py = m.ey = cy; } if (mine) m.z = 1 + .05f * lin(c / 4.f) * (1 - lin((c - 6) / 10.f)); cl_put(P, a * al, m);
        if (n < 26) { const float f = cl_hump(n, 0, 5, 8, 24) * shut; cl_light("haze", cx, top + 4, 300 * f, 60 * f, .8f * f * a); } if (c < 0) cl_run(n, 16, 34, cx - 118, cx + 118, top + 1, 190, 14, .8f * a * shut);                        // they fold open under a light, a gold streak runs along the edge
        if (mine && c < 30) { const float f = cl_hump((float)c, 0, 3, 6, 26); cl_light("flare", cx, cy - 20, 320 * f, 200 * f, .7f * f * a); cl_light("haze", cx, cy - 20, 420 * f, 110 * f, .7f * f * a); cl_run((float)c, 2, 26, cx - 120, cx + 120, top + 1, 220, 16, a); cl_run((float)c, 6, 26, cx + 120, cx - 120, top + 43, 220, 16, a); }
    }
    const float e = lin((t - 16) / 10), al = e * shut * (c < 0 ? 1 : 1 - lin(c / 8.f)) * a, y = 657 + up; const bool L1 = G.pick_off, ask = G.ask; const BcTex &H = picture(45, "ask 10" + bk(), 2, 0, 0, 244, 66, kx, ky, [&] { return [=](BcCanvas& c) { pt_help(c, false); }; }), &Q = picture(46, "pick 10" + bk(), 2, 0, 0, 244, 66, kx, ky, [&] { return [=](BcCanvas& c) { pt_help(c, true); }; });
    if (ask) cl_put(piece(H, X + (L1 ? 64 : 0), y), al); if (L1) cl_put(piece(Q, X - (ask ? 64 : 0), y), al);
}
