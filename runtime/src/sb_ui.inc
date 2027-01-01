// ---------------------------------------------------------------- the "Scorebook" look in the launcher and in the menu over the game
// Included by frontend.cpp. The same boards, paper, clay and gear as in the game's own menus (scorebook.inc), from the same pictures: bc_sb*.png in the mod's textures/teams.
// Until a picture has been read, and without that mod, plain colours take its place. All places are those of a 1920 x 1080 screen.
struct SbPic { const char* name; float w, h; };                            // its size there
enum { SB_ART, SB_FIELD, SB_CLAY, SB_RAIL, SB_HELM, SB_SHEET, SB_FRAME, SB_SHADOW, SB_PINE, SB_STRIP, SB_FOCUS, SB_SHORT, SB_LONG, SB_LOWER, SB_MARK, SB_ARROW, SB_BALL0, SB_BALL1, SB_DUST, SB_GLOW, SB_WALL, SB_LOGO, SB_PICS, IMG_SB = 56 };
static const SbPic kSb[SB_PICS] = {{"art", 1920, 1080}, {"field", 1920, 1080}, {"clay", 874, 1000}, {"rail", 148, 854}, {"helm", 146.5f, 209}, {"sheet", 1570, 860}, {"frame", 100, 100}, {"shadow", 100, 100}, {"pine", 1000, 700}, {"strip", 1712, 112}, {"focus", 1684, 57},
    {"board", 626, 116}, {"long", 1587, 137}, {"lower", 867, 175}, {"mark", 52, 99}, {"arrow", 25, 33}, {"ball0", 117, 117}, {"ball1", 117, 117}, {"dust", 32, 32}, {"glow", 150, 150}, {"tclay", 116, 1080}, {"tlogo", 735, 203}};
struct SbHave { std::future<Pic> job; int w = 0, h = 0, jw = 0, jh = 0; bool none = false; }; static SbHave s_sb[SB_PICS];
static Pic sb_read(int i, int W, int H) {                                  // brought to W x H, each pixel the mean of those it stands for
    Pic p, o; const std::string f = art_file((std::string("textures/teams/bc_sb") + kSb[i].name + ".png").c_str()); if (f.empty() || !png_load(f, p.px, p.w, p.h) || p.w < 1) { fprintf(stderr, "[art] launcher: can't read bc_sb%s.png (%s)\n", kSb[i].name, f.empty() ? "no mod has it" : f.c_str()); return o; } W = std::min(W, p.w); H = std::min(H, p.h); if (W == p.w && H == p.h) return p;
    o.w = W; o.h = H; o.px.resize((size_t)W * H); const double kx = (double)p.w / W, ky = (double)p.h / H;
    for (int y = 0; y < H; y++) { const double y0 = y * ky, y1 = std::min((double)p.h, y0 + ky); for (int x = 0; x < W; x++) { const double x0 = x * kx, x1 = std::min((double)p.w, x0 + kx); double s[4] = {}, n = 0;
        for (int j = (int)y0; j < y1; j++) { const double wy = std::min(y1, j + 1.0) - std::max(y0, (double)j); for (int q = (int)x0; q < x1; q++) { const double g = wy * (std::min(x1, q + 1.0) - std::max(x0, (double)q)); const u32 c = p.px[(size_t)j * p.w + q]; const double a = (c >> 24) * g; s[0] += (c & 255) * a; s[1] += (c >> 8 & 255) * a; s[2] += (c >> 16 & 255) * a; s[3] += a; n += g; } }
        u32 r = 0; if (s[3] > 0) for (int m = 0; m < 3; m++) r |= (u32)(s[m] / s[3] + .5) << 8 * m; o.px[(size_t)y * W + x] = r | (u32)(s[3] / n + .5) << 24; } }
    return o;
}
static bool sb_have(int i) {                                               // there, in the size of this window
    SbHave& b = s_sb[i]; if (b.none || !s_pres) return false; const float over = i == SB_BALL0 || i == SB_BALL1 ? 1.5f : 1; const int W = std::max(1, (int)std::lround(kSb[i].w * S * over)), H = std::max(1, (int)std::lround(kSb[i].h * S * over));
    if (b.job.valid() && b.job.wait_for(std::chrono::seconds(s_win_shot_frame >= 0 ? 20 : 0)) == std::future_status::ready) { Pic p = b.job.get(); if (p.w) { s_pres->set_ui_image(IMG_SB + i, p.px.data(), p.w, p.h); b.w = b.jw; b.h = b.jh; } else b.none = true; }
    if (!b.none && !b.job.valid() && (b.w != W || b.h != H)) { static u64 since = 0; static int lw = 0, lh = 0; const u64 now = host_time_ns(); if (lw != s_dw || lh != s_dh) { lw = s_dw; lh = s_dh; since = now; } if (!b.w || now - since > 150000000ull) { b.jw = W; b.jh = H; b.job = std::async(std::launch::async, sb_read, i, W, H); } }
    return b.w > 0;
}
static void sb_release() { for (int i : {SB_ART, SB_CLAY, SB_LOWER, SB_WALL, SB_LOGO, SB_FIELD}) { SbHave& b = s_sb[i]; if (b.job.valid()) b.job.get(); if (b.w) s_pres->set_ui_image(IMG_SB + i, nullptr, 0, 0); b.w = b.h = 0; } }      // the game is there: only what its menu shows stays
static void sb_part(int i, float x, float y, float w, float h, float u0, float v0, float u1, float v1, float a) { if (a > 0 && w > 0 && h > 0) s_ui.image(IMG_SB + i, x, y, w, h, u0, v0, u1, v1, with_alpha(0xffffffffu, a)); }      // window pixels
static bool sb_pic(int i, float x, float y, float a, float k = 1, float turn = 0, float tx = 0, float ty = 0) {      // at x, y, k times its size, turned around tx, ty
    if (!sb_have(i)) return false; if (turn == 0 && k == 1) { sb_part(i, px(x), py(y), (float)s_sb[i].w / (i == SB_BALL0 || i == SB_BALL1 ? 1.5f : 1), (float)s_sb[i].h / (i == SB_BALL0 || i == SB_BALL1 ? 1.5f : 1), 0, 0, 1, 1, a); return true; }
    const size_t before = s_ui.q.size(); sb_part(i, OX + x * S, OY + y * S, kSb[i].w * k * S, kSb[i].h * k * S, 0, 0, 1, 1, a); if (s_ui.q.size() == before) return true;      // (too faint to be drawn at all)
    UiQuad& q = s_ui.q.back(); q.turn = turn, q.tx = OX + tx * S, q.ty = OY + ty * S; return true;
}
static bool sb_fill(int i, float x, float y, float w, float h, float a, float du = 0, float dv = 0) {      // as much of the picture as fits in there
    if (!sb_have(i)) return false; const float X = px(x), Y = py(y), W = px(x + w) - X, H = py(y + h) - Y, u = std::min(1 - du, W / s_sb[i].w), v = std::min(1 - dv, H / s_sb[i].h); sb_part(i, X, Y, W, H, du, dv, du + u, dv + v, a); return true;
}
static bool sb_nine(int i, float x, float y, float w, float h, float c, float a) {      // its corners, c wide, keep their shape
    if (!sb_have(i)) return false; const float X[4] = {px(x), px(x + c), px(x + w - c), px(x + w)}, Y[4] = {py(y), py(y + c), py(y + h - c), py(y + h)}, U[4] = {0, c / kSb[i].w, 1 - c / kSb[i].w, 1}, V[4] = {0, c / kSb[i].h, 1 - c / kSb[i].h, 1};
    for (int j = 0; j < 3; j++) for (int k = 0; k < 3; k++) sb_part(i, X[k], Y[j], X[k + 1] - X[k], Y[j + 1] - Y[j], U[k], V[j], U[k + 1], V[j + 1], a); return true;
}
static void sheet(float x, float y, float w, float h, float a, bool pine) {      // paper (or painted wood) in its frame, which lies around the place itself
    const float m = 13; sb_nine(SB_SHADOW, x - m - 16, y - m - 12, w + 2 * m + 32, h + 2 * m + 34, 40, a); if (!sb_nine(SB_FRAME, x - m, y - m, w + 2 * m, h + 2 * m, 30, a)) { box(x - m, y - m, w + 2 * m, h + 2 * m, with_alpha(rgba(214, 197, 169), a)); box(x - m + 6, y - m + 6, w + 2 * m - 12, h + 2 * m - 12, with_alpha(rgba(38, 35, 31), a)); }
    if (!sb_fill(pine ? SB_PINE : SB_SHEET, x, y, w, h, a)) box(x, y, w, h, with_alpha(pine ? rgba(45, 58, 54) : rgba(241, 235, 220), a));
}
static void plank(float x, float y, float w, float h, float a) { if (!sb_fill(SB_STRIP, x, y, w, h, a, .05f, std::max(0.f, (112 - h) / 2 / 112))) box(x, y, w, h, with_alpha(rgba(39, 52, 48), a)); }
static double sb_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }      // (the same clock as scorebook.inc: the title picture goes on where this one stops)
static struct { float th = 0, side = 1; double press = -1e9; int page = -1; } s_gear;      // the helmet on its hook
static void gear_step(int page) {
    if (page != s_gear.page) { s_gear.page = page; s_gear.side = -s_gear.side; } const float t = (float)(std::fmod(sb_ms(), 3600000) / 1000); s_gear.th = .009f * std::sin(t * .71f) + .004f * std::sin(t * .43f + 1);      // hardly to be seen, and it does not mind what is pressed (scorebook.inc, sb_swing)
}
static void motes(float a, float x0, float x1, float y1) {                  // what floats in the sun
    if (!sb_have(SB_DUST)) return; const double t = sb_ms() / 1000; for (int i = 0; i < 26; i++) { auto R = [&](float k) { const float s = std::sin(i * k + 1.7f) * 43758.5453f; return s - std::floor(s); }; const float T = 14 + 16 * R(3.1f), p = (float)std::fmod(t / T + R(7.7f), 1.0), z = 3 + 8 * R(5.3f) * R(5.3f), x = x0 + (x1 - x0) * (R(1.3f) + .06f * std::sin((float)t * .4f + i) + .1f * p), y = y1 * (1.05f - 1.15f * p); sb_part(SB_DUST, OX + x * S, OY + y * S, z * S, z * S, 0, 0, 1, 1, a * .42f * std::sin(p * 3.14159f) * (.4f + .6f * R(9.1f))); }
}
static void rail(float x, float y, float a) { if (!sb_pic(SB_RAIL, x, y, a)) box(x, y, 140, 854, with_alpha(rgba(224, 218, 201), a)); sb_pic(SB_HELM, x - 28, y + 28, a, 1, s_gear.th == 0 ? 1e-6f : s_gear.th, x + 50, y + 30); }
static void sb_cover(int i, float a, float z, float dx, float dy, float ax = 960, float ay = 540) {      // over the whole window, whatever its shape
    const float K = std::max(s_dw / 1920.f, s_dh / 1080.f) * z, X = OX + ax * S, Y = OY + ay * S; if (!sb_have(i)) { s_ui.rect(0, 0, (float)s_dw, (float)s_dh, with_alpha(i == SB_FIELD ? rgba(138, 74, 42) : rgba(10, 12, 14), a)); return; }
    sb_part(i, std::min(0.f, X - ax * K + dx * S), std::min(0.f, Y - ay * K + dy * S), 1920 * K, 1080 * K, 0, 0, 1, 1, a);
}
static void sb_spin(float x, float y, float w, float a) {                   // something is being loaded: a ring of chalk that turns (scorebook.inc, sb_spinner)
    const float T = (float)(sb_ms() / 1000), cx = x + w / 2, cy = y + w / 2, r = w * .42f; const bool d = sb_have(SB_DUST); { extern std::atomic<int> g_title_ring; g_title_ring = (int)(std::fmod(sb_ms(), 3600000)) | 1; }
    for (int i = 0; i < 36; i++) { const float u = i / 36.f, g = u * 5.6f + T * 3.6f, z = r * (.07f + .15f * u), X = cx + std::cos(g) * r, Y = cy + std::sin(g) * r, k = a * (.06f + .94f * u * u); if (d) sb_part(SB_DUST, OX + (X - z) * S, OY + (Y - z) * S, 2 * z * S, 2 * z * S, 0, 0, 1, 1, k); else s_ui.rect(OX + (X - z * .3f) * S, OY + (Y - z * .3f) * S, .6f * z * S, .6f * z * S, rgba(255, 238, 205, (u8)(255 * k)), z * S); }
}
static const char* const COPYRIGHT = "MVP 07 NCAA Baseball   \xC2\xA9 2007 Electronic Arts Inc.";
static bool s_div_mod() { static u64 at = 0; static bool on = false; const u64 now = host_time_ns(); if (!at) { at = now; on = g_settings.mod_iso && modiso_state().installed; } return on; }      // is the college mod there
static void stage_title(float a, float spin) {                              // the title picture, the same as the game's (scorebook.inc, sb_stage_title), so that nothing jumps on the way into the game
    const float T = (float)(sb_ms() / 1000), all = a; static float there = -1; static double t0 = 0; const bool have = sb_have(SB_ART) & sb_have(SB_WALL) & sb_have(SB_RAIL) & sb_have(SB_HELM);
    if (there < 0) there = have ? 1.f : 0.f; else if (have) there = std::min(1.f, there + (float)std::min(100., sb_ms() - t0) / 220); t0 = sb_ms(); a = all * there;      // (pictures that are still being read come in together: until then the logo stands alone)
    if (a > 0) { sb_cover(SB_ART, a, 1.03f + .022f * std::sin(T * .13f), 9 * std::sin(T * .17f), 0, 1360, 420); if (sb_have(SB_GLOW)) sb_part(SB_GLOW, OX + (1000 + 420 * std::sin(T * .09f)) * S, OY + (-700 + 120 * std::cos(T * .07f)) * S, 1500 * S, 1400 * S, 0, 0, 1, 1, a * .22f); motes(a * .8f, 160, 1920, 1000);
    sb_pic(SB_WALL, 0, 0, a); rail(0, 85, a); } a = all; if (!sb_pic(SB_LOGO, 198, 346 + 2.5f * std::sin(T * .8f), a, 1.0001f)) draw_logo(198, 346, 203, a); type(960, 1027.8f, COPYRIGHT, 23.5f, with_alpha(rgba(217, 211, 197), a), FONT_SEMI, 1, .52f); type(960, 992, s_div_mod() ? "2027 Mod provided by @ElChibo  |  MVP 27 College Baseball created by @ElRipalda" : "MVP 27 College Baseball created by @ElRipalda", 23.5f, with_alpha(D_GOLD, a), FONT_BOLD, 1, .52f); if (spin > 0) sb_spin(1726, 876, 120, a * spin);
}
static void stage_front(float a, float in, bool art, float dim = 0) {       // the first page: the cover athlete, and a board of clay that comes in from the left
    const float T = (float)(sb_ms() / 1000); if (art) { sb_cover(SB_ART, a, 1.03f + .022f * std::sin(T * .13f), 9 * std::sin(T * .17f), 0, 1360, 420); if (sb_have(SB_GLOW)) sb_part(SB_GLOW, OX + (1000 + 420 * std::sin(T * .09f)) * S, OY + (-700 + 120 * std::cos(T * .07f)) * S, 1500 * S, 1400 * S, 0, 0, 1, 1, a * .22f); motes(a * .8f, 860, 1920, 1000); }
    const float x = -874 * (1 - in); if (sb_have(SB_SHADOW)) sb_part(SB_SHADOW, px(x + 830), 0, 90 * S, (float)s_dh, .5f, .3f, 1, .7f, a); if (OX > 0) s_ui.rect(0, 0, std::max(0.f, px(x)), (float)s_dh, with_alpha(rgba(126, 66, 38), a)); if (!sb_pic(SB_CLAY, x, 0, a)) box(x, 0, 870, 1000, with_alpha(rgba(138, 74, 42), a)); motes(a * .7f, x + 60, x + 860, 1000); rail(x, 0, a);
    draw_logo(230 + x * 1.15f, 41 + 2 * std::sin(T * .8f), 142, a);
}
static void stage_field(float a, float k) {                                  // every other page: the ground around home plate
    const float t = (float)(sb_ms() / 1000); sb_cover(SB_FIELD, a, 1.035f, std::sin(t * .11f) * 14 + s_gear.side * 16 * (1 - k), std::cos(t * .083f) * 7); if (sb_have(SB_GLOW)) for (int i = 0; i < 2; i++) sb_part(SB_GLOW, OX + (-500 + 700 * i + 420 * std::sin(t * .07f + i * 2.2f)) * S, OY + (-620 + 260 * std::cos(t * .05f + i)) * S, 1500 * S, 1300 * S, 0, 0, 1, 1, a * .30f);
    motes(a, 120, 1920, 1000);
    rail(0, 0, a);
}
