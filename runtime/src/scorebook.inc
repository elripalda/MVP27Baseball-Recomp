#include "opt_rows.h"
// ---------------------------------------------------------------- the menus ("Scorebook", drawn by Ripalda): the field behind them, the rail with the helmet, the title board, sheets of paper and
// boards of wood wherever the layouts have a place for one (tools/espn/theme.py puts small marks there), and what moves. Numbers: pixels of a 4K picture; what is handed over is 1920 x 1080
enum { SB_FIELD = 100, SB_FRONT, SB_TITLE, SB_PAPER = 110, SB_PINE, SB_STRIP, SB_FOCUS, SB_CELL, SB_SHADE, SB_BLACK, SB_RULE, SB_BOARD, SB_NOTE, SB_PLATE, SB_LINE, SB_PAGE = 140 };
static double s_sb_clock = 0; static float s_sb_dt = 0;                   // milliseconds, of the picture that is being drawn
static const BcTex& sbt(int slot, const char* name, float w, float h, float kx, float ky) { return picture(slot, name, 2, 0, 0, w, h, kx, ky, [&] { const std::string n = std::string("sb") + name; return [=](BcCanvas& c) { c.image(kit(n.c_str()), 0, 0, w, h); }; }); }
static const BcTex& sb_sheet(float kx, float ky) { return sbt(100, "sheet", 3140, 1720, kx, ky); }
static const BcTex& sb_frame(float kx, float ky) { return sbt(101, "frame", 200, 200, kx, ky); }
static const BcTex& sb_pine(float kx, float ky) { return sbt(102, "pine", 2000, 1400, kx, ky); }
static const BcTex& sb_strip(float kx, float ky) { return sbt(103, "strip", 3424, 224, kx, ky); }
static const BcTex& sb_focus(float kx, float ky) { return sbt(104, "focus", 3368, 114, kx, ky); }
static const BcTex& sb_shadow(float kx, float ky) { return sbt(105, "shadow", 200, 200, kx, ky); }
static const BcTex& sb_field(float kx, float ky) { return sbt(106, "field", 3840, 2160, kx, ky); }
static const BcTex& sb_rail(float kx, float ky) { return sbt(107, "rail", 296, 1708, kx, ky); }
static const BcTex& sb_helm(float kx, float ky) { return sbt(108, "helm", 293, 418, kx, ky); }
static const BcTex& sb_long(float kx, float ky) { return sbt(109, "long", 3174, 274, kx, ky); }
static const BcTex& sb_dust(float kx, float ky) { return sbt(110, "dust", 64, 64, kx, ky); }
static const BcTex& sb_glow(float kx, float ky) { return sbt(111, "glow", 1200, 1200, kx / 4, ky / 4); }
static const BcTex& sb_arrow(float kx, float ky) { return sbt(112, "arrow", 50, 66, kx, ky); }
static const BcTex& sb_ball(int i, float kx, float ky) { return sbt(113 + i, i ? "ball1" : "ball0", 234, 234, kx * 1.3f, ky * 1.3f); }
static const BcTex& sb_art(float kx, float ky) { return sbt(115, "art", 3840, 2160, kx, ky); }
static const BcTex& sb_clay(float kx, float ky) { return sbt(116, "clay", 1748, 2000, kx, ky); }
static const BcTex& sb_logo(float kx, float ky) { return sbt(117, "logo", 1028, 284, kx, ky); }
static const BcTex& sb_short(float kx, float ky) { return sbt(118, "board", 1252, 232, kx, ky); }
static const BcTex& sb_lower(float kx, float ky) { return sbt(119, "lower", 1734, 350, kx, ky); }
static const BcTex& sb_team(float kx, float ky) { return picture(120, "wood", 2, 0, 0, 1686, 166, kx, ky, [&] { return [=](BcCanvas& c) { c.image(kit("sbplate"), 0, 0, 1686, 166); }; }); }
static const BcTex& sb_tpic(int i, const char* n, float w, float h, float kx, float ky) { return sbt(1210 + i, n, w, h, kx, ky); }
struct SbBox { float x, y, w, h; };                                      // 1920 x 1080
static float sb_snap(float v, float k) { return std::round(v * k) / k; }
static void sbq(const BcTex& t, float x, float y, float w, float h, float u0, float v0, float u1, float v1, float a) { if (t.id && a > 0 && w > 0 && h > 0) s_q.push_back({t.id, t.w, t.h, x, y, w, h, u0, v0, u1, v1, a}); }
// a picture whose corners (c pixels of 4K wide) keep their size; from: the middle is taken from another picture as it is, not stretched as long as it is large enough
static void sb_nine(const BcTex& t, SbBox b, float c, float kx, float ky, float a, bool middle) {
    if (!t.id) return; const float W = t.w / kx, H = t.h / ky, cx = std::min(c / 2, b.w / 2), cy = std::min(c / 2, b.h / 2), ux = cx / W, uy = cy / H; const float X[4] = {b.x, b.x + cx, b.x + b.w - cx, b.x + b.w}, Y[4] = {b.y, b.y + cy, b.y + b.h - cy, b.y + b.h}, U[4] = {0, ux, 1 - ux, 1}, V[4] = {0, uy, 1 - uy, 1};
    for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) if (middle || i != 1 || j != 1) sbq(t, X[i], Y[j], X[i + 1] - X[i], Y[j + 1] - Y[j], U[i], V[j], U[i + 1], V[j + 1], a);
}
static void sb_fill(const BcTex& t, SbBox b, float kx, float ky, float a, float du = 0, float dv = 0) {      // as much of a picture as fits in there, from its corner on
    if (!t.id) return; const float W = t.w / kx, H = t.h / ky, uw = std::min(1.f, b.w / W), vh = std::min(1.f, b.h / H), u = std::min(du, 1 - uw), v = std::min(dv, 1 - vh); sbq(t, b.x, b.y, b.w, b.h, u, v, u + uw, v + vh, a);
}
static void sb_flat(uint32_t rgb, SbBox b, float a) { box(solid_(rgb == 0xf1ebdc ? 121 : rgb == 0x1e1b19 ? 122 : rgb == 0xffffff ? 123 : rgb == 0x0a0c0e ? 124 : rgb == 0xf7f7f8 ? 170 : rgb == 0x17181a ? 171 : rgb == 0xd3101f ? 172 : rgb == 0xd4d6d9 ? 173 : rgb == 0xc3c6ca ? 174 : rgb == 0x000000 ? 175 : rgb == 0xeceef0 ? 176 : rgb == 0x07080a ? 177 : 125, rgb), b.x, b.y, b.w, b.h, a); }
// ---- what a mark in a layout stands for
static bool s_espn = false;      // the box score: a page of the network and not of the scorebook, white and black with a red line
static bool sb_espn(int mat, SbBox b, float a) {
    if (mat == SB_PAPER) { for (int i = 1; i < 5; i++) sb_flat(0x000000, {b.x - i * 3, b.y - i * 3 + 5, b.w + i * 6, b.h + i * 6}, a * .10f); sb_flat(0xc3c6ca, {b.x - 2, b.y - 2, b.w + 4, b.h + 4}, a); sb_flat(0xf7f7f8, b, a); }
    else if (mat == SB_STRIP || mat == SB_PINE) { sb_flat(0x17181a, b, a); sb_flat(0xd3101f, {b.x, b.y + b.h - 4, b.w, 4}, a); }
    else if (mat == SB_RULE) sb_flat(0xd4d6d9, b, a); else if (mat == SB_CELL) sb_flat(0xeceef0, b, a); else return false; return true;
}
static void sb_board(int mat, SbBox b, float a, float kx, float ky) {
    if (s_espn && sb_espn(mat, b, a)) return;
    const float x1 = sb_snap(b.x + b.w, kx), y1 = sb_snap(b.y + b.h, ky); b.x = sb_snap(b.x, kx); b.y = sb_snap(b.y, ky); b.w = x1 - b.x; b.h = y1 - b.y; if (b.w <= 0 || b.h <= 0) return;
    const float m = 13;                                                 // mat and black line lie around the place itself, so that what stands in it is not covered
    if (mat == SB_PAPER || mat == SB_PINE || mat == SB_NOTE) {
        const SbBox o = {b.x - m, b.y - m, b.w + 2 * m, b.h + 2 * m}; sb_nine(sb_shadow(kx, ky), {o.x - 16, o.y - 12, o.w + 32, o.h + 34}, 80, kx, ky, a, true); sb_nine(sb_frame(kx, ky), o, 60, kx, ky, a, true); sb_fill(mat == SB_PINE ? sb_pine(kx, ky) : sb_sheet(kx, ky), b, kx, ky, a);
    } else if (mat == SB_STRIP) sb_fill(sb_strip(kx, ky), b, kx, ky, a, .05f, std::max(0.f, (112 - b.h) / 2 / 112));
    else if (mat == SB_CELL) sb_fill(sb_sheet(kx, ky), b, kx, ky, a, .1f, .2f);
    else if (mat == SB_SHADE) sb_flat(0x1e1b19, b, a * .085f);
    else if (mat == SB_BLACK) sb_flat(0x0a0c0e, b, a);
    else if (mat == SB_RULE) sb_flat(0x1e1b19, b, a * .34f);
    else if (mat == SB_LINE) sb_flat(0xf1ebdc, b, a * .4f);
    else if (mat == SB_BOARD) { const BcTex& t = sb_short(kx, ky); sb_nine(t, {b.x - 10, b.y - 10, b.w + 20, b.h + 24}, 90, kx, ky, a, true); }
}
static std::vector<SbInk> s_sb_ink; static void sb_ink(const SbBox& b, int mat) { s_sb_ink.push_back({b.x, b.y, b.x + b.w, b.y + b.h, mat}); }
// ---- the bar behind the chosen line: it glides, its front edge ahead of the other one; pressed, it flashes and throws up some chalk
struct SbBar { float x, w, y0, y1, ty0, ty1; double at = -1e9, seen = 0; bool there = false; int on = 0; }; static SbBar s_sbar[12]; static double s_press = -1e9; static double s_shake = -1e9;
static SbBox sb_bar_box(const SbBar& b) { return {b.x, b.y0, b.w, b.y1 - b.y0}; }
static void sb_bar(const SbBar& b, float a, float kx, float ky) {
    if (s_espn) { const SbBox q = sb_bar_box(b); sb_flat(0xd3101f, q, a); return; }
    SbBox r = sb_bar_box(b); const double t = s_sb_clock; const float p = (float)((t - s_press) / 260), k = p >= 0 && p < 1 ? (1 - p) * (1 - p) : 0; r.x -= 1; r.w += 2; if (k > 0) { const float d = 5 * std::sin(std::min(1.f, p * 2) * 3.14159f); r.x += d; r.w -= 2 * d; r.y += d * .4f; r.h -= d * .8f; }
    const float y1 = sb_snap(r.y + r.h, ky); r.y = sb_snap(r.y, ky); r.h = y1 - r.y; sb_nine(sb_shadow(kx, ky), {r.x - 10, r.y - 6, r.w + 20, r.h + 18}, 80, kx, ky, a * .55f, true); sb_nine(sb_focus(kx, ky), r, 24, kx, ky, a, true);
    const float s = (float)((t - b.at - 120) / 620); if (s > 0 && s < 1) { const float w = 150, x = r.x + (r.w + w) * s - w; const float x0 = std::max(r.x + 3, x), x1 = std::min(r.x + r.w - 3, x + w); if (x1 > x0) sbq(sb_glow(kx, ky), x0, r.y + 2, x1 - x0, r.h - 4, (x0 - x) / w, .35f, (x1 - x) / w, .65f, a * .55f * (1 - s)); }      // a glint runs over it once it has arrived
    if (k > 0) sb_flat(0xffffff, {r.x + 2, r.y + 2, r.w - 4, r.h - 4}, a * .42f * k);
}
static void sb_puff(const SbBar& b, float a, float kx, float ky) {      // chalk
    const float p = (float)((s_sb_clock - s_press) / 520); if (p <= 0 || p >= 1) return; const BcTex& D = sb_dust(kx, ky); const float cy = (b.y0 + b.y1) / 2;
    for (int i = 0; i < 16; i++) { const float s = std::sin(i * 12.9898f) * 43758.5453f, r = s - std::floor(s), q = std::sin(i * 78.233f) * 12543.123f, f = q - std::floor(q), e = out3(p), z = (7 + 20 * r) * (.5f + e); const bool l = i & 1; const float x = l ? b.x - 4 - 60 * e * f : b.x + b.w + 4 + 60 * e * f, y = cy + (r - .5f) * (b.y1 - b.y0) + (r - .5f) * 46 * e + 26 * p * p; sbq(D, x - z / 2, y - z / 2, z, z, 0, 0, 1, 1, a * .5f * (1 - p)); }
}
// ---- the field
static struct { float th = 0; uint64_t page = 0; } s_sway;
static const bool s_byframe = std::getenv("MVP_FRAMES") != nullptr; static uint64_t s_film_at = 0; static double sb_now() { return s_byframe ? s_film_at * (1000 / 60.) : gate_ms(); }      // recordings go by the pictures, not by the clock
static void sb_time() { const double t = sb_now(); s_sb_dt = (float)std::min(60., std::max(0., t - s_sb_clock)); s_sb_clock = t; if (g_bc_wait) s_sb_dt = 16; }
static void sb_swing() { const float t = (float)(std::fmod(s_sb_clock, 3600000) / 1000); s_sway.th = .009f * std::sin(t * .71f) + .004f * std::sin(t * .43f + 1); }      // hardly to be seen, and it does not mind what is pressed
static void sb_dusts(float a, float kx, float ky, float x0, float x1, float y1) {      // what floats in the sun
    const BcTex& D = sb_dust(kx, ky); const double t = s_sb_clock / 1000; for (int i = 0; i < 30; i++) { auto R = [&](float k) { const float s = std::sin(i * k + 1.7f) * 43758.5453f; return s - std::floor(s); }; const float T = 14 + 16 * R(3.1f), p = (float)std::fmod(t / T + R(7.7f), 1.0), z = 3 + 8 * R(5.3f) * R(5.3f), x = x0 + (x1 - x0) * (R(1.3f) + .06f * std::sin((float)t * .4f + i) + .1f * p), y = y1 * (1.05f - 1.15f * p); sbq(D, x, y, z, z, 0, 0, 1, 1, a * .42f * std::sin(p * 3.14159f) * (.4f + .6f * R(9.1f))); }
}
static void sb_railing(float a, float x, float y, float kx, float ky) {
    piece(sb_rail(kx, ky), x, y, kx, ky, a); const BcTex& H = sb_helm(kx, ky); if (!H.id) return; BcQuad q{H.id, H.w, H.h, x - 28, y + 28, H.w / kx, H.h / ky, 0, 0, 1, 1, a}; q.turn = s_sway.th; q.cx = x + 50; q.cy = y + 30; s_q.push_back(q);
}
static void sb_page(uint64_t page) { if (page == s_sway.page) return; s_espn = false; s_sway.page = page; }
struct SbSince { int what = -1; double at = 0, seen = -1e9; float ms(int now_, bool wait) { const double t = s_sb_clock; if (now_ != what || t - seen > 700) { what = now_; at = t; } if (wait && t - at < 900) at = t; seen = t; return g_bc_wait ? 1e6f : (float)(t - at); } }; static SbSince s_tag_t, s_menu_t, s_board_t; static float sb_board_ms() { return g_bc_wait ? 1e6f : (float)(s_sb_clock - s_board_t.at); }      // (the board stays from page to page, only what is written on it changes)
// From page to page nothing moves: the old page fades into the new one, the boards stay where they are. Only the first main menu after the start comes in from the side
static double s_first_in = 0; float sb_title_dy(float) { return 0; }                      // (the title board used to drop in with every page)
static void sb_stage_field(float a, float ms, float kx, float ky) {
    const BcTex& F = sb_field(kx, ky); const float t = (float)(s_sb_clock / 1000); if (!F.id) { sb_flat(0x8a4a2a, {0, 0, 1920, 1080}, a); s_late = true; }
    const float z = 1.035f, dx = std::sin(t * .11f) * 14, dy = std::cos(t * .083f) * 7; sbq(F, 960 - 960 * z + dx, 540 - 540 * z + dy, 1920 * z, 1080 * z, 0, 0, 1, 1, a);
    const BcTex& G = sb_glow(kx, ky); for (int i = 0; i < 2; i++) sbq(G, -500 + 700 * i + 420 * std::sin(t * .07f + i * 2.2f), -620 + 260 * std::cos(t * .05f + i), 1500, 1300, 0, 0, 1, 1, a * .30f);
    sb_dusts(a, kx, ky, 120, 1920, 1000); sb_railing(a, 0, 0, kx, ky);
}
static void sb_title_board(float a, float ms, float kx, float ky) {
    if (s_espn) { const float y = 57 + sb_title_dy(ms); sb_flat(0x000000, {229, y + 5, 1572, 114}, a * .3f); sb_flat(0x17181a, {235, y, 1560, 110}, a); sb_flat(0xd3101f, {235, y + 106, 1560, 4}, a); sb_flat(0x000000, {235, y, 212, 106}, a); piece(picture(166, "espnsign", 2, 0, 0, 424, 212, kx, ky, [] { return [](BcCanvas& c) { BcFont L = {"marks", 63, 1, 0, 0xffffff}; const BcRun r = measure(L, "E"); L.size *= 330 / std::max(1.f, r.x1 - r.x0); const BcRun q = measure(L, "E"); c.text(L, 212 - (q.x0 + q.x1) / 2, 138, "E"); }; }), 235, y, kx, ky, a); return; }
    piece(sb_long(kx, ky), 446 / 2.f, 91 / 2.f + sb_title_dy(ms), kx, ky, a); }
// ---- the menus with the cover athlete: heading, lines and what the card at the lower right says come from teams/front.txt (tools/espn/theme.py)
struct SbRow { std::string label, fact[3]; }; struct SbPageText { std::string head, tab; float y0 = 680, pitch = 144; std::vector<SbRow> row; }; static std::map<int, SbPageText> s_front;
static void sb_front_load(const std::string& dir) {
    FILE* f = fopen((dir + "front.txt").c_str(), "r"); if (!f) return; char l[600]; int p = -1; s_front.clear();
    while (fgets(l, sizeof l, f)) { std::vector<std::string> v; std::string s = l; while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back(); size_t at = 0; for (;;) { const size_t e = s.find('|', at); v.push_back(s.substr(at, e == std::string::npos ? e : e - at)); if (e == std::string::npos) break; at = e + 1; }
        if (v[0] == "P" && v.size() >= 6) { p = std::atoi(v[1].c_str()); SbPageText& t = s_front[p]; t.head = v[2]; t.tab = v[3]; t.y0 = (float)std::atof(v[4].c_str()); t.pitch = (float)std::atof(v[5].c_str()); } else if (v[0] == "R" && p >= 0 && v.size() >= 5) s_front[p].row.push_back({v[1], {v[2], v[3], v[4]}}); }
    fclose(f);
}
static struct { int page = -1, row = 0, was = 0; double since = 0, moved = 0, in = -1e9, seen = 0, card = 0; } s_fm; static std::atomic<uint64_t> g_sb_front_at{0};
static void sb_stage_front(float a, float ms, float kx, float ky) {
    { static int was = -1, said = 0; const BcTex& P = sb_art(kx, ky); const int is = (P.id ? 1 : 0) | (a > .01f ? 2 : 0); if (is != was && said++ < 12) fprintf(stderr, "[art] main menu: cover picture %s (texture %u), strength %.2f\n", P.id ? "is drawn" : "is not there yet", P.id, a); was = is; }      // (for the log of a player who doesn't see it)
    const double t = s_sb_clock; const float T = (float)(t / 1000); if (t - s_fm.seen > 700) { s_fm.in = t; } s_fm.seen = t; if (!s_first_in) s_first_in = s_fm.in; const float in = s_fm.in == s_first_in ? out3((float)((t - s_fm.in) / 560)) : 1;
    const BcTex& A = sb_art(kx, ky); if (!A.id) { sb_flat(0x0a0c0e, {0, 0, 1920, 1080}, a); s_late = true; } const float z = 1.03f + .022f * std::sin(T * .13f), ax = 1360, ay = 420; sbq(A, ax - ax * z + 9 * std::sin(T * .17f), ay - ay * z, 1920 * z, 1080 * z, 0, 0, 1, 1, a);
    const BcTex& G = sb_glow(kx, ky); sbq(G, 1000 + 420 * std::sin(T * .09f), -700 + 120 * std::cos(T * .07f), 1500, 1400, 0, 0, 1, 1, a * .22f); sb_dusts(a * .8f, kx, ky, 860, 1920, 1000);
    const float x = -874 * (1 - in); sbq(sb_shadow(kx, ky), x + 830, -80, 90, 1240, .5f, .2f, 1, .8f, a); piece(sb_clay(kx, ky), x, 0, kx, ky, a); sb_dusts(a * .7f, kx, ky, x + 60, x + 860, 1000); sb_railing(a, x, 0, kx, ky);
    static float low = 0; { const float to = s_fm.page == 0 ? 82.f : 0.f; low = to; }      // (the main menu has no board above its lines)
    piece(sb_logo(kx, ky), 230 + x * 1.15f, 41 + low + 2 * std::sin(T * .8f), kx, ky, a);
}
static const BcFont SB_COLL = {"college", 120, 1.05f, 0, 0xf8f5e9}, SB_COLLI = {"college-i", 88, .94f, 0, 0xf8f5e9}, SB_BAR = {"barlow-800", 91.8f, 1, 0, 0x161612}, SB_NUM = {"barlow-700", 74.3f, 1, 0, 0x4f544f}, SB_POP = {"poppins-800", 96.3f, 1, 0, 0x841f3e}, SB_POPS = {"poppins-800", 55, 1, 0, 0xf8f5e9};
// its lines: their words twice, dark and light; what the bar covers shows the light ones
static const BcTex& sb_words(int slot, const SbPageText& P, bool lit, bool numbers, float w, float kx, float ky) {
    const int n = (int)P.row.size(); const float pt = P.pitch; std::string key = lit ? "L" : "D"; for (auto& r : P.row) key += r.label + "|"; key += std::to_string((int)pt) + (numbers ? "n" : "");
    return picture(slot, key, 2, 0, 0, w, n * pt, kx, ky, [&] { return [=](BcCanvas& c) { for (int j = 0; j < n; j++) { BcFont N = SB_NUM, L = SB_BAR; N.rgb = lit ? 0xf8f5e9 : 0x4f544f; L.rgb = lit ? 0xf8f5e9 : 0x161612; const float k = std::min(1.f, pt / 128); N.size *= .82f + .18f * k; L.size *= .82f + .18f * k; const float y = j * pt + pt / 2; char b[4]; snprintf(b, sizeof b, "%02d", j + 1); if (numbers) c.centre(N, 67, y + N.size * .345f, b); fitted(c, L, numbers ? 166.f : 38.f, y + L.size * .35f, w - (numbers ? 304 : 38 + 118), P.row[j].label); if (lit) c.image(kit("sbarrow"), w - 98, y - 33, 50, 66); } }; });
}
std::atomic<int> g_front_row{-1};      // the line the game itself has chosen
static struct { int row = -1; double lit_at = -1e9; uint32_t dim = 0, here = 0, dim_now = 0, here_now = 0; SbBar bar; } s_fr;
// the lines of a menu on their sheet, the bar behind the chosen one
static void sb_lines(const SbPageText& P, int page, SbBox r, float a, float ms, bool numbers, int slot, float kx, float ky) {
    const double t = s_sb_clock; const float n = (float)P.row.size(), H = P.pitch / 2, top = r.y + 2; for (int k = 0; k < (int)n; k++) { const float y = top + k * H; if (k & 1) sb_board(SB_SHADE, {r.x, y, r.w, H}, a * .7f, kx, ky); if (k) sb_board(SB_RULE, {r.x, y, r.w, 1.5f}, a, kx, ky); } if (numbers) sb_board(SB_RULE, {r.x + 66, r.y, 2, n * H + 4}, a, kx, ky);
    auto words = [&](const BcTex& W, float y0, float y1) { if (!W.id) { s_late = true; return; } for (int k = 0; k < (int)n; k++) { const float e = 1, a0 = std::max(y0, k * H), a1 = std::min(y1, (k + 1) * H); if (a1 > a0 && e > 0) { const float f = s_fr.dim >> k & 1 ? .4f : 1; sbq(W, r.x + (k == s_fr.row ? 0 : -46 * (1 - e)), top + a0, W.w / kx, a1 - a0, 0, a0 / (n * H), 1, a1 / (n * H), a * e * f); } } };
    words(sb_words(slot, P, false, numbers, 2 * r.w, kx, ky), 0, n * H); const BcTex& L = sb_words(slot + 1, P, true, numbers, 2 * r.w, kx, ky);
    if (s_fr.row < 0 || s_fr.row >= (int)n) return;
    SbBar& z = s_fr.bar; const float y0 = s_fr.row * H, y1 = y0 + H; if (!z.there || z.w != (float)page) { z = {0, (float)page, y0, y1, y0, y1, t, t, true}; s_fm.row = s_fr.row; } if (z.ty0 != y0) z.at = t; z.ty0 = y0; z.ty1 = y1;
    const bool dn = z.ty0 > z.y0; const float f = 1 - std::exp(-s_sb_dt / 24), s = 1 - std::exp(-s_sb_dt / 50); z.y0 += (z.ty0 - z.y0) * (dn ? s : f); z.y1 += (z.ty1 - z.y1) * (dn ? f : s); if (g_bc_wait || std::fabs(z.ty0 - z.y0) < .3f) z.y0 = z.ty0; if (g_bc_wait || std::fabs(z.ty1 - z.y1) < .3f) z.y1 = z.ty1; s_fm.row = s_fr.row;
    const float e = 1; SbBar w = z; w.x = r.x + 2; w.w = (r.w - 4) * e; w.y0 = top + z.y0; w.y1 = top + z.y1; if (e > 0) { sb_puff(w, a, kx, ky); sb_bar(w, a, kx, ky); words(L, z.y0 + 2, z.y1 - 2); }
}
static bool s_dyn_open = false;      // a dynasty is open: its own menus were the last ones seen, not the game's
// "Exit", the last line of the main menu, is the runtime's own, and so is the question behind it (frontend.cpp, exit_line). g_exit_row: it is chosen; g_exit_box: the question is open, 1 "Exit", 2 "Keep Playing"
std::atomic<int> g_exit_row{0}, g_exit_box{0}, g_front_aim{-1};      // g_front_aim: the line the game is on its way to, from Exit round to its other end; it is shown as chosen at once
static void sb_exit_box(float a, float kx, float ky) {
    static double at = 0; static float up = 0; static int last = 2; const double t = s_sb_clock; const int now = g_exit_box; if (now) last = now; if (up <= 0) at = t; { static double was = 0; const float d = (float)std::min(60., t - was); was = t; up = std::min(1.f, std::max(0.f, up + (now ? d : -d) / 130)); } if (g_bc_wait) up = now ? 1.f : 0.f; if (up <= 0) return;
    static const SbPageText Q = {"", "", 0, 144, {{"EXIT", {}}, {"KEEP PLAYING", {}}}}; static const BcFont T = {"barlow-700", 58, 1, 4, 0x3a3d39}; const float al = a * up; sb_flat(0x000000, {0, 0, 1920, 1080}, al * .62f); const SbBox r = {610, 330 + 14 * (1 - up), 700, 362}; sb_board(SB_PAPER, r, al, kx, ky); sb_board(SB_STRIP, {r.x, r.y, r.w, 62}, al, kx, ky);
    piece(picture(5402, "exit box", 2, 0, 0, 1400, 420, kx, ky, [] { return [](BcCanvas& c) { static const BcFont H = {"poppins-800", 70, 1, 8, 0xf8f5e9}; c.centre(H, 700, 83, "EXIT THE GAME?"); c.centre(T, 700, 232, "The game closes and you are back on your desktop."); c.centre(T, 700, 304, "What you have saved stays."); }; }), r.x, r.y, kx, ky, al);
    static auto mine = s_fr; const auto game = s_fr; const int row = s_fm.row; s_fr = mine; s_fr.row = last == 1 ? 0 : 1; s_fr.dim = 0; sb_board(SB_RULE, {r.x, r.y + r.h - 148, r.w, 1.5f}, al, kx, ky); sb_lines(Q, 900, {r.x, r.y + r.h - 148, r.w, 148}, al, 0, false, 5403, kx, ky); mine = s_fr; s_fr = game; s_fm.row = row; if (!now && up <= .05f) mine.bar.there = false;
}
std::atomic<int> g_front_page{-1}; std::atomic<uint64_t> g_front_at{0}, g_sb_note_at{0};      // the page whose lines were drawn last, and when; the picture in which the game asked something
// Options: the game has nine lines of its own there; what is shown is the list of opt_rows.h (chosen in frontend_opts.inc)
static const SbPageText& sb_front_text(int page) {
    static const SbPageText O = [] { SbPageText o{"OPTIONS", "OPTIONS", 680, OPT_ROWS > 9 ? 116.f : 144.f, {}}; for (const OptRow& r : kOptRows) o.row.push_back({r.label, {}}); return o; }(); return page == 13 ? O : s_front[page];
}
// the main menu: a sign at the lower right with the division that is played. L1 and R1 go on to the page where it is changed
std::atomic<int> g_div_sign{0};                                            // how many divisions there are, 0: no sign
static void sb_div_sign(float a, float kx, float ky) {
    if (g_div_sign < 2) return; extern int modiso_division(); const int d = modiso_division(); const SbBox r = {1316, 846, 520, 104}; sb_board(SB_BOARD, r, a, kx, ky);
    piece(picture(5410, "div" + std::to_string(d) + bk(), 2, 0, 0, 1040, 208, kx, ky, [=] { return [=](BcCanvas& c) {
        static const BcFont S = {"barlow-700", 46, 1, 42, 0xe0dfd5}; BcFont T = SB_COLL; T.size = d == 3 ? 92 : 104; c.centre(T, 520, 114, d == 3 ? "DIVISION III" : d == 2 ? "DIVISION II" : "DIVISION I"); c.centre(S, 520, 176, "CHANGE DIVISION");
        for (int i = 0; i < 2; i++) { const int ic = i ? IC_R1 : IC_L1; const float h = 62, w = h * pad_pic_aspect(ic), x = i ? 1040 - 44 - w : 44.f; for (int k = 0; k < 2; k++) { UiMask m((int)std::ceil(1040 * c.kx) + 2, (int)std::ceil(208 * c.ky) + 2); pad_pic(m, ic, x, 73, w, h, c.kx, c.ky, !k); c.mask(m, 0, 0, k ? 0xf8f5e9 : 0x0a0c0e); } } }; }), r.x, r.y, kx, ky, a);
}
static void sb_front(float a, float ms, int page, float kx, float ky) { s_dyn_open = false; g_front_page = page; g_front_at = s_film_at;
    auto i = s_front.find(page); if (i == s_front.end()) return; const SbPageText& P = sb_front_text(page); const double t = s_sb_clock; if (s_fm.page != page) { s_fm.page = page; s_fm.since = t; s_fr.row = -1; } { extern std::atomic<int> g_extra_row; if (page == 13 && s_fr.row >= 0) { extern std::atomic<int> g_opt_row; s_fr.row = std::min<int>(g_opt_row, OPT_ROWS - 1); s_fr.dim = 0; } if (page == 15 && s_fr.row >= 0 && g_extra_row > 0) s_fr.row = g_extra_row; if (page == 0 && s_fr.row >= 0) { if (g_exit_row) s_fr.row = (int)P.row.size() - 1; else if (const int aim = g_front_aim; aim >= 0) s_fr.row = aim; } }      // (EA Sports Extras: the lines after the first one are the runtime's own)
    const bool in1 = !g_bc_wait && s_fm.in == s_first_in; const float x = in1 ? -874 * (1 - out3((float)((t - s_fm.in) / 560))) : 0, b = 1, n = (float)P.row.size(), H = P.pitch / 2; extern int modiso_division(); const int d = modiso_division(); (void)d; const std::string head = P.head; const float up = page ? 0.f : 28.f;
    { static const bool lg = std::getenv("MVP_BCLOG") != nullptr; static int was = -1; const int now = page * 100 + s_fr.row; if (lg && now != was) { was = now; fprintf(stderr, "[front] %d row %d\n", page, s_fr.row); } }
    if (page) { piece(sb_short(kx, ky), 174 + x, 211 - 130 * (1 - b), kx, ky, a); piece(picture(127, "h" + head, 2, 374, 448, 1200, 172, kx, ky, [&] { return [=](BcCanvas& c) { fitted(c, SB_COLL, 420, 571, 1110, head); }; }), 187 + x, 224 - 130 * (1 - b), kx, ky, a); }
    SbBox r = {196 + x, P.y0 / 2 - 2 - up, 582, n * H + 4}; const float q = in1 ? back3((float)((t - s_fm.in - 90) / 460)) : 1; r.y += 460 * (1 - q); sb_board(SB_PAPER, r, a, kx, ky); sb_lines(P, page, r, a, ms, true, 128, kx, ky); if (page == 13) s_fm.row = std::max<int>(0, g_front_row);      /* (the pages behind it are named after the game's own line) */ if (!page) sb_div_sign(a * (in1 ? std::min(1.f, std::max(0.f, (float)((t - s_fm.in - 300) / 300))) : 1), kx, ky), sb_exit_box(a, kx, ky);
}
// ---- a dynasty's menus: the lines on the left, the next game and how the school stands on the right
static SbSeason s_dyn; static std::mutex s_dyn_mx; void sb_season(const SbSeason& n) { std::lock_guard<std::mutex> l(s_dyn_mx); s_dyn = n; } static SbSeason sb_dyn() { std::lock_guard<std::mutex> l(s_dyn_mx); return s_dyn; }
static const BcFont SB_HEAD = {"poppins-800", 55, 1, 8, 0xf8f5e9}, SB_HEADR = {"barlow-700", 58, 1, 7, 0xf8f5e9}, SB_LAB = {"poppins-700", 43, 1, 30, 0x4f544f}, SB_BIGN = {"poppins-800", 104, 1, 0, 0x9f1730}, SB_SCH = {"college", 84, 1.04f, 6, 0x161612};
static void sb_popup_board(SbBox b, float e, float dx, float dy, float a, float kx, float ky) { b.x += dx * (1 - e); b.y += dy * (1 - e); sb_board(SB_PAPER, b, a, kx, ky); }
static void sb_hub(float a, float ms, int page, float kx, float ky) { s_dyn_open = true;
    auto it = s_front.find(page); if (it == s_front.end()) return; const SbPageText& P = it->second; if (s_fm.page != page) { s_fm.page = page; s_fr.row = -1; } const SbSeason S = sb_dyn(); const float n = (float)P.row.size(), H = P.pitch / 2, T = (float)(s_sb_clock / 1000);
    auto in = [&](float) { return 1.f; }; auto fade = [&](float from) { return a * std::min(1.f, std::max(0.f, (ms - from) / 140)); };
    // the lines
    {   const float e = in(40), al = fade(40); SbBox r = {238 - 190 * (1 - e), 200, 530, 38 + n * H + 4}; sb_board(SB_PAPER, r, al, kx, ky); sb_board(SB_STRIP, {r.x, r.y, r.w, 38}, al, kx, ky); const std::string nick = S.id ? upper(S.nick.empty() ? S.name : S.nick) : "COLLEGE BASEBALL";
        piece(picture(132, "hub" + nick + S.year, 2, 0, 0, 1060, 76, kx, ky, [&] { return [=](BcCanvas& c) { fitted(c, SB_HEAD, 24, 57, 760, nick); right(c, SB_HEADR, 1036, 58, S.year); }; }), r.x, r.y, kx, ky, al); sb_lines(P, page, {r.x, r.y + 38, r.w, n * H + 4}, al, ms, false, 128, kx, ky); }
    if (!S.id) return;
    // the next game
    {   const float e = in(120), al = fade(120); SbBox r = {812 + 190 * (1 - e), 200, 982, 374}; sb_board(SB_PAPER, r, al, kx, ky); sb_board(SB_STRIP, {r.x, r.y, r.w, 38}, al, kx, ky); const bool any = S.oid != 0; const std::string kind = any ? S.kind : "";
        piece(picture(143, "next" + kind + S.when + (any ? "" : "-"), 2, 0, 0, 1964, 76, kx, ky, [&] { return [=](BcCanvas& c) { fitted(c, SB_HEAD, 24, 57, 900, any ? "NEXT GAME" : "NO GAME AHEAD"); right(c, SB_HEADR, 1940, 58, kind); }; }), r.x, r.y, kx, ky, al);
        if (any) {
            const int id[2] = {S.home ? S.oid : S.id, S.home ? S.id : S.oid}; const std::string nm[2] = {S.home ? S.oname : S.name, S.home ? S.name : S.oname}, sub[2] = {S.home ? S.osub : S.sub, S.home ? S.sub : S.osub};
            for (int i = 0; i < 2; i++) { const float cx = r.x + (i ? 736 : 246), g = in(260 + 90.f * i), bob = 3 * std::sin(T * .9f + i * 2.4f); char k[30]; snprintf(k, sizeof k, "hl%d", id[i]); const int who = id[i]; const BcTex& L = picture(144 + i, k, 2, 0, 0, 760, 400, kx, ky, [&] { return [=](BcCanvas& c) { put_logo(c, logo_of(who), 380, 200, 740, 380, 1); }; });
                if (L.id && g > 0) { const float w = L.w / kx * g, h = L.h / ky * g; sbq(L, cx - w / 2, r.y + 150 - h / 2 + bob, w, h, 0, 0, 1, 1, al); } const std::string N = upper(nm[i]), B = sub[i]; const BcTex& W = picture(146 + i, "hn" + N + B, 2, 0, 0, 960, 180, kx, ky, [&] { return [=](BcCanvas& c) { c.centre(fit(SB_SCH, N, 900), 480, 82, N); c.centre(SB_LAB, 480, 150, B); }; }); const float f = 1; piece(W, cx - 240, r.y + 246 + 14 * (1 - f), kx, ky, al * f); }
            const float g = in(420); const BcTex& A = picture(148, "at", 2, 0, 0, 140, 140, kx, ky, [&] { return [=](BcCanvas& c) { static const BcFont F = {"college-i", 70, 1, 0, 0xf8f5e9}; c.circle(70, 70, 66, 0xf8f5e9); c.circle(70, 70, 60, 0x161612); c.centre(F, 70, 94, "AT"); }; }); if (A.id && g > 0) sbq(A, r.x + 491 - 35 * g, r.y + 150 - 35 * g, 70 * g, 70 * g, 0, 0, 1, 1, al);
            sb_board(SB_RULE, {r.x, r.y + 332, r.w, 1.5f}, al, kx, ky); piece(picture(149, "when" + S.when, 2, 0, 0, 1964, 80, kx, ky, [&] { return [=](BcCanvas& c) { c.centre(SB_LAB, 982, 56, S.when); }; }), r.x, r.y + 333, kx, ky, al);
        } }
    // how it stands
    {   const float e = in(200), al = fade(200); SbBox r = {812 + 190 * (1 - e), 618, 982, 172}; sb_board(SB_PAPER, r, al, kx, ky); sb_board(SB_STRIP, {r.x, r.y, r.w, 38}, al, kx, ky); const std::string name = upper(S.name);
        piece(picture(150, "std" + name + S.conf, 2, 0, 0, 1964, 76, kx, ky, [&] { return [=](BcCanvas& c) { fitted(c, SB_HEAD, 24, 57, 1200, name); right(c, SB_HEADR, 1940, 58, S.conf); }; }), r.x, r.y, kx, ky, al);
        static const char* const LAB[4] = {"OVERALL", "CONFERENCE", "NATIONAL RANK", "ROSTER"}; const std::string v[4] = {S.record.empty() ? "0\x96" "0" : S.record, S.within.empty() ? "0\x96" "0" : S.within, S.rank ? std::to_string(S.rank) : "-", std::to_string(S.roster)};
        for (int i = 0; i < 4; i++) { const float w = r.w / 4, x = r.x + w * i, g = 1; if (i) sb_board(SB_RULE, {x, r.y + 54, 1.5f, 102}, al, kx, ky); const std::string V = v[i]; const char* lab = LAB[i]; piece(picture(151 + i, "st" + V, 2, 0, 0, 2 * w, 240, kx, ky, [&] { return [=](BcCanvas& c) { c.centre(SB_LAB, w, 62, lab); c.centre(fit(SB_BIGN, V, 2 * w - 40), w, 176, V); }; }), x, r.y + 44 + 16 * (1 - g), kx, ky, al * g); } }
}
// ---- a page's name on the board: teams/pages.txt
struct SbName { std::string title, sub, how; }; static std::map<int, SbName> s_names; static const BcFont SB_TITLEF = {"college", 138, 1.05f, 3, 0xf1eee4}, SB_SUB = {"barlow-700", 56, 1, 42, 0xe0dfd5}, SB_INFO = {"barlow-700", 70.2f, 1, 7, 0xf8f5e9};
static void sb_names_load(const std::string& dir) { FILE* f = fopen((dir + "pages.txt").c_str(), "r"); if (!f) return; char l[400]; s_names.clear(); while (fgets(l, sizeof l, f)) { std::string s = l; while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back(); std::vector<std::string> v; size_t at = 0; for (;;) { const size_t e = s.find('|', at); v.push_back(s.substr(at, e == std::string::npos ? e : e - at)); if (e == std::string::npos) break; at = e + 1; } if (v.size() >= 4) s_names[std::atoi(v[0].c_str())] = {v[1], v[2], v[3]}; } fclose(f); }
static bool sb_final(const std::string& title) {      // the game is over: from the page that says so on, until something else happens (its box score)
    static std::string over; const std::string now = g_bc.team[0].school + "|" + g_bc.team[1].school + "|" + std::to_string(g_bc.inning * 2 + g_bc.bottom) + "|" + std::to_string(g_bc.team[0].runs) + "|" + std::to_string(g_bc.team[1].runs); if (title == "GAME OVER") over = now; return g_bc.phase == 11 || over == now;
}
static void sb_name(int id, float a, float ms, float kx, float ky) { extern std::string g_page_name;
    auto i = s_names.find(id); if (i == s_names.end()) return; SbName N = i->second; { extern std::atomic<bool> g_dyn_game; if (N.sub == "PLAY NOW" && g_dyn_game && s_dyn_open && sb_dyn().id) { N.how = "d"; N.sub = "DYNASTY"; } else if (N.sub == "PLAY NOW" && (s_fm.page == 1 || s_fm.page == 18) && s_fm.row == 0) N.sub = "EXHIBITION"; }      // (the same pages behind the first line of Game Modes)
    if (N.how == "d" && (N.title == "BASEBALL AMERICA TOP 100" || N.title == "STATISTICS")) if (auto m = s_front.find(s_fm.page); m != s_front.end() && s_fm.row >= 0 && s_fm.row < (int)m->second.row.size()) { const std::string& w = m->second.row[s_fm.row].label; if (N.title[0] == 'B' ? g_page_name == "fes_top100.fel" && w.find("PROSPECTS") != std::string::npos : g_page_name == "fes_playerstats.fel" && w.find(" STATS") != std::string::npos) N.title = w; }      // (one list for several lines of the menu: Interested Prospects, Pitching Stats)
    if (N.how == "l" || N.how == "m" || N.how == "s") if (auto m = s_front.find(s_fm.page); m != s_front.end() && s_fm.row >= 0 && s_fm.row < (int)m->second.row.size()) { const std::string& w = m->second.row[s_fm.row].label; const bool tun = m->second.head.find("TUNING") != std::string::npos; auto has = [&](const char* t) { return w.find(t) != std::string::npos; }; if (N.how == "s" ? has("SAVE") || has("LOAD") || has("DELETE") : N.how == "m" || tun || has("OPTIONS")) N.title = tun ? w + " TUNING" : w; else if (N.how == "l" && (m->first == 2 || m->first == 3)) N.title = m->second.head + " OPTIONS"; } /* (one page for several lines of the menu before it) */ int team = 0; std::string sub = N.sub, info; if (N.how == "d" && !s_dyn_open) sub = N.title == "TEAM SETUP" || N.title == "PLAYOFF TREE" ? "TOURNAMENT" : N.title == "GAME CAST" ? "COACH MODE" : N.title == "SELECT TEAM" ? "NEW DYNASTY" : N.title.find("SIM") != std::string::npos ? "MVP 27 COLLEGE BASEBALL" : "MANAGE ROSTERS"; else if (N.how == "d") if (const SbSeason S = sb_dyn(); S.id) { team = S.id; sub += "    /    " + upper(S.name); info = S.date; } else sub = N.title == "GAME CAST" ? "COACH MODE" : N.title == "TEAM SETUP" || N.title == "PLAYOFF TREE" ? "TOURNAMENT" : N.title == "SELECT TEAM" ? "NEW DYNASTY" : N.title.find("SIM") != std::string::npos ? "MVP 27 COLLEGE BASEBALL" : "MANAGE ROSTERS"; if (N.how == "g" && !g_bc.team[0].school.empty()) { const BcTeam &A = g_bc.team[0], &B = g_bc.team[1]; auto code = [](const BcTeam& t) { return upper(t.abbr.empty() ? t.school : t.abbr); }; sub = upper(A.school) + "    AT    " + upper(B.school); info = code(A) + "  " + std::to_string(A.runs) + "      " + code(B) + "  " + std::to_string(B.runs) + "      " + (sb_final(N.title) ? g_bc.inning > 9 ? "FINAL / " + std::to_string(g_bc.inning) : "FINAL" : inning_now(g_bc, true)); }
    extern int modiso_division(); const int d = modiso_division(); if (info.empty()) info = d == 3 ? "DIVISION III" : d == 2 ? "DIVISION II" : "DIVISION I";
    s_espn = N.title == "BOX SCORE" && N.how == "g"; if (s_espn) team = -1; char k[20]; snprintf(k, sizeof k, "|%d", team); const float x = team > 0 ? 792 : team < 0 ? 940 : 526, dy = sb_title_dy(sb_board_ms()), e = 1;
    const BcTex& T = picture(131, "t" + N.title + "|" + sub + "|" + info + k, 2, 470, 114, 3126, 220, kx, ky, [&] { return [=](BcCanvas& c) { if (team > 0) { put_logo(c, logo_of(team), 616, 223, 200, 168, 1); c.rect(746, 150, 4, 146, 0xe0dfd5, .5f); } const float w = ink_of(SB_INFO, info); static const BcFont ET = {"barlow-800i", 128, 1, 2, 0xffffff}; fitted(c, team < 0 ? ET : SB_TITLEF, x, 238, 3480 - w - x, N.title); fitted(c, SB_SUB, x + 5, 306, 1500, sub); right(c, SB_INFO, 3520, 250, info); }; });
    if (T.id && e > 0) piece(T, 235, 57 + dy, kx, ky, a, 0, 0, e, 1); else if (!T.id) s_late = true;
}
// ---- the line of buttons at the lower edge
static double s_mail_at = -1e9; static std::vector<std::pair<int, std::string>> s_nav; static double s_nav_at = -1e9; static double s_nav_hit[12] = {-1e9, -1e9, -1e9, -1e9, -1e9, -1e9, -1e9, -1e9, -1e9, -1e9, -1e9, -1e9};
static std::vector<std::pair<int, std::string>> s_nav_next;
void sb_nav(std::vector<std::pair<int, std::string>> v) { dt_post([v] { s_nav_next = v; }); }      // (some pages write their buttons anew one by one in every step: what counts is how they stand when the line is drawn)
static const char* sb_cred_word();      // (sb_credits.inc)
// what the mod writes below its lists as a sentence ("LEFT / RIGHT: MORE PAGES   L1: BUBBLE"): buttons with their words in the line of buttons
static std::vector<std::pair<int, std::string>> sb_hints() {
    std::vector<std::pair<int, std::string>> v; const std::string s = sb_hint_text(); for (size_t i = 0; i < s.size();) {
        size_t e = s.find("  ", i); if (e == std::string::npos) e = s.size(); std::string t = s.substr(i, e - i); while (e < s.size() && s[e] == ' ') e++; i = e; if (t.empty()) continue;
        const size_t c = t.find(": "); static const std::pair<const char*, int> K[] = {{"LEFT / RIGHT", 9}, {"UP / DOWN", 10}, {"L1", 7}, {"R1", 8}, {"SELECT", 6}, {"R2", 5}, {"START", 4}}; int key = 11; if (c != std::string::npos) for (auto& k : K) if (t.compare(0, c, k.first) == 0) key = k.second, t = t.substr(c + 2);
        bool up = true; for (char& ch : t) { if (!up) ch = (char)std::tolower((unsigned char)ch); up = ch == ' '; } v.push_back({key, t});
    } return v;
}
static void sb_buttons(float a, float kx, float ky, float mid = 1041, float S = 1.24f) {      // S: how large
    extern u16 g_pad_down; bool gs_menu_swap(); const bool swap = gs_menu_swap(); const double t = s_sb_clock; if (s_nav_next != s_nav) { s_nav = s_nav_next; s_nav_at = t; } float x = 86; int slot = 133, n = 0;
    auto list = s_nav; extern std::atomic<bool> g_side_none; if (g_side_none) list.insert(list.begin(), {0, "CPU vs. CPU"}); if (t - s_mail_at < 120) list.push_back({5, "Email"}); if (const char* w = sb_cred_word()) list.push_back({2, w}); for (auto& h : sb_hints()) list.push_back(h);
    for (auto& b : list) {
        const int key = b.first == 1 ? (swap ? 1 : 3) : b.first == 3 ? (swap ? 3 : 1) : b.first; static const u16 M[12] = {PAD_CROSS, PAD_CIRCLE, PAD_SQUARE, PAD_TRIANGLE, PAD_START, PAD_R2, PAD_SELECT, PAD_L1, PAD_R1, PAD_LEFT | PAD_RIGHT, PAD_UP | PAD_DOWN, 0}; static const int IC[12] = {IC_CROSS, IC_CIRCLE, IC_SQUARE, IC_TRIANGLE, IC_OPTIONS, IC_R2, IC_CREATE, IC_L1, IC_R1, IC_DPAD_LR, IC_DPAD_UD, -1}; const std::string word = b.second; if (key < 0 || key > 11 || word.empty()) continue; if (slot == 143) slot = 2100;
        const bool down = g_pad_down & M[key]; static bool was[12] = {}; if (down && !was[key]) s_nav_hit[key] = t; was[key] = down; const float hit = (float)((t - s_nav_hit[key]) / 340), e = 1, al = a * e, dy = 14 * (1 - e), K = .84f * S, ka = key == 11 ? 0 : pad_pics() == PIC_KEYS || key >= 6 ? std::max(key >= 6 ? .4f : 1.f, pad_pic_aspect(IC[key])) : 0, iw = (ka > 0 ? 34 * ka : key == 11 ? 0.f : key == 5 ? 50.f : key == 4 ? 78.f : 34.f) * K, y = mid + dy;
        const BcFont F = {"barlow-700", 45 * S, 1, 4, 0xf8f5e9}; const float w = ink_of(F, word) / 2; char k[20]; snprintf(k, sizeof k, "key%d", key);
        const float pw = ka > 0 ? 68 * ka + 8 : key == 4 ? 164.f : 108.f; const BcTex& I = picture(slot++ + 0, k + bk(), 2, 0, 0, pw, 80, kx * 1.3f, ky * 1.3f, [&] { return [=](BcCanvas& c) { if (key == 11) return; if (key >= 6) { const int ic = IC[key]; for (int i = 0; i < 2; i++) { UiMask m((int)std::ceil(pw * c.kx) + 2, (int)std::ceil(80 * c.ky) + 2); pad_pic(m, ic, pw / 2 - 34 * ka, 6, 68 * ka, 68, c.kx, c.ky, !i); c.mask(m, 0, 0, i ? 0xf8f5e9 : 0x0a0c0e); } } else if (ka > 0) key_pic(c, key == 4 ? 9 : key == 5 ? 7 : key, pw / 2, 40, 68 * ka, 68, 0xf8f5e9, 0x0a0c0e); else if (key < 4) pad_key(c, key, 54, 40, 36.5f, 0xf8f5e9, 0x0a0c0e); else if (!key_pic(c, key == 4 ? 9 : 7, pw / 2, 40, pw - 8, 66, 0xf8f5e9, 0x0a0c0e)) { c.round(4, 14, pw - 8, 52, key == 4 ? 26 : 13, 0xf8f5e9); static const BcFont R = {"poppins-700", 38, 1, 0, 0x0a0c0e}, S = {"poppins-700", 34, 1, 20, 0x0a0c0e}; c.centre(key == 4 ? S : R, pw / 2, key == 4 ? 52 : 54, key == 4 ? "START" : "R2"); } }; });
        const BcTex& W = picture(slot++ + 0, "w" + word, 2, 0, 0, 2 * w + 16, 90 * S, kx, ky, [&] { return [=](BcCanvas& c) { c.left(F, 4, 59 * S, word); }; });
        const float z = down ? .86f : hit < 1 ? 1 + .16f * std::sin(hit * 3.14159f) : 1; if (hit >= 0 && hit < 1) { const float g = 34 + 60 * out3(hit); sbq(sb_dust(kx, ky), x + iw / 2 - g, y - g, 2 * g, 2 * g, 0, 0, 1, 1, al * .5f * (1 - hit)); }
        if (I.id) sbq(I, x + iw / 2 - pw / 4 * z * K, y - 20 * z * K, pw / 2 * z * K, 40 * z * K, 0, 0, 1, 1, al); if (W.id) piece(W, x + iw + 7 * S, y - 22 * S, kx, ky, al); x += iw + 9 * S + w + 32 * S; if (slot > 2120) break;
    }
}
// a dynasty's pages: the network's own ticker along the lower edge, the buttons in a thin row above it. The ticker's mark and that of the buttons come in any order, the menus' own bar between them: everything is
// drawn with the later one, so that it lies on that bar
static float s_dyn_up = 0; static bool s_dyn_late = false; static uint64_t s_dyn_bar = 0, s_dyn_keys = 0; static bool sb_dyn_bar_on(uint64_t now) { return s_dyn_bar && now - s_dyn_bar <= 6; }
static void sb_dyn_draw(float a, float kx, float ky, bool keys) { const float y = 912 + 168 * (1 - out3(s_dyn_up)); sb_flat(0x07080a, {0, y - 16, 1920, 1096 - y}, a); sb_flat(0xf1ebdc, {0, y - 16, 1920, 1.5f}, a * .28f); if (keys) sb_buttons(a, kx, ky, y + 30); menu_ticker(s_dyn_up, a, kx, ky); }
static bool sb_dyn_bar(float a, float kx, float ky) {
    extern u64 g_gs_frame; extern std::string g_page_name; if (g_page_name == "fes_stadium.fel") return false; static double last = 0; static float up = 0; const double t = gate_ms(); if (t - last > 6000) up = 0; up = g_bc_wait ? 1 : std::min(1.f, up + (float)std::min(60., t - last) / 420); last = t; s_dyn_up = up; const uint64_t now = g_gs_frame + 1; const bool keys = s_dyn_keys == now; s_dyn_bar = now; if (keys) s_dyn_late = false; if (!s_dyn_late || now - s_dyn_keys > 8) sb_dyn_draw(a, kx, ky, keys); return true;
}
// something is being loaded: a ball that turns in a ring of chalk
// the Jukebox: the cover of the song the bar stands on, like a photograph on the board
static bool sb_cover(SbBox b, float a, float kx, float ky) {
    const SoundSong* s = soundtrack_shown(); if (!s) return false; struct Cov { std::string key; uint32_t id = 0; int w = 0, h = 0; uint64_t used = 0; }; static Cov C[12]; static uint64_t n = 0; static std::string now; static double since = 0; if (now != s->key) { now = s->key; since = s_sb_clock; }
    const float R = 316; const int P = std::max(64, (int)std::lround(R * ky)), Q = std::max(64, (int)std::lround(R * kx)); Cov* c = nullptr; for (Cov& x : C) if (x.key == s->key) c = &x;
    if (!c) {
        c = &C[0]; for (Cov& x : C) if (x.used < c->used) c = &x; if (c->id) gpu_tex_free(c->id); *c = Cov(); c->key = s->key; std::vector<uint32_t> px; int w = 0, h = 0;
        if (soundtrack_cover(*s, px, w, h)) {               // the middle square of it, brought to the size it is seen at
            const int q = std::min(w, h), ox = (w - q) / 2, oy = (h - q) / 2; std::vector<uint32_t> o((size_t)P * Q);
            for (int y = 0; y < P; y++) for (int x = 0; x < Q; x++) { const float x0 = x * (float)q / Q, x1 = (x + 1) * (float)q / Q, y0 = y * (float)q / P, y1 = (y + 1) * (float)q / P; float r = 0, g = 0, l = 0, k = 0; for (int j = (int)y0; j < std::min(q, (int)std::ceil(y1)); j++) for (int i = (int)x0; i < std::min(q, (int)std::ceil(x1)); i++) { const float v = (std::min(x1, i + 1.f) - std::max(x0, (float)i)) * (std::min(y1, j + 1.f) - std::max(y0, (float)j)); const uint32_t p = px[(size_t)(oy + j) * w + ox + i]; r += (p & 255) * v; g += (p >> 8 & 255) * v; l += (p >> 16 & 255) * v; k += v; } k = std::max(k, 1e-4f); o[(size_t)y * Q + x] = (uint32_t)(r / k + .5f) | (uint32_t)(g / k + .5f) << 8 | (uint32_t)(l / k + .5f) << 16 | 0x80000000u; }
            c->w = Q; c->h = P; c->id = gpu_tex_create(o.data(), Q, P);
        }
    }
    c->used = ++n; if (!c->id) return false; const float in = std::min(1.f, (float)((s_sb_clock - since) / 160)), x = b.x + b.w / 2 - R / 2, y = b.y + b.h / 2 - R / 2 + 4, f = 7;
    sbq(sb_shadow(kx, ky), x - 26, y - 14, R + 52, R + 48, 0, 0, 1, 1, a * .9f); sb_flat(0xf1ebd9, {x - f, y - f, R + 2 * f, R + 2 * f}, a); BcQuad q{c->id, c->w, c->h, x, y, R, R, 0, 0, 1, 1, a * (.35f + .65f * in)}; s_q.push_back(q); return true;
}
static void sb_spinner(SbBox b, float a, float kx, float ky, double clock = 0) {      // a ring of chalk that turns
    const float T = (float)(std::fmod(clock ? clock : s_sb_clock, 3600000) / 1000), cx = b.x + b.w / 2, cy = b.y + b.h / 2, r = b.w * .42f; const BcTex& D = sb_dust(kx, ky); if (!D.id) return; { extern std::atomic<int> g_title_ring; g_title_ring = (int)(T * 1000) | 1; }
    for (int i = 0; i < 36; i++) { const float u = i / 36.f, g = u * 5.6f + T * 3.6f, z = r * (.07f + .15f * u); sbq(D, cx + std::cos(g) * r - z, cy + std::sin(g) * r - z, 2 * z, 2 * z, 0, 0, 1, 1, a * (.06f + .94f * u * u)); }
}
// the title picture and everything the game shows before it: one picture from the first moment on, so that nothing jumps. While something loads the ring turns at the lower right
static std::atomic<int> s_title_n{0}; bool sb_title_there() { extern u64 g_gs_frame; return s_title_n > 2 || s_fm.seen > 0 || (s_names.empty() && g_gs_frame > 600); }      // the title is drawn, with its picture; or there are no such menus
std::atomic<float> g_title_wait{0}; std::atomic<u64> g_title_wait_at{~0ull >> 1}; std::atomic<bool> g_press_start{false};      // how strong the ring is, in which picture of the game; "Press Start" is there
bool sb_title_covers() { return s_title_n > 2; }
static double s_card_seen = -1e9; static void sb_stage_title(float a, float kx, float ky) {
    if (sb_art(kx, ky).id && s_title_n < 1000) s_title_n++; const double t = s_sb_clock; if (t - s_fm.seen < 250) return;      // (the main menu is there already)
    const float T = (float)(t / 1000); static SbSince in; const float ms = in.ms(1, false);
    const BcTex& A = sb_art(kx, ky); if (!A.id) { sb_flat(0x0a0c0e, {0, 0, 1920, 1080}, a); s_late = true; } const float z = 1.03f + .022f * std::sin(T * .13f), ax = 1360, ay = 420; sbq(A, ax - ax * z + 9 * std::sin(T * .17f), ay - ay * z, 1920 * z, 1080 * z, 0, 0, 1, 1, a);
    sbq(sb_glow(kx, ky), 1000 + 420 * std::sin(T * .09f), -700 + 120 * std::cos(T * .07f), 1500, 1400, 0, 0, 1, 1, a * .22f); sb_dusts(a * .8f, kx, ky, 160, 1920, 1000);
    const float x = -160 * (1 - out3(ms / 520)); piece(sb_tpic(0, "tclay", 232, 2160, kx, ky), x, 0, kx, ky, a); sb_railing(a, x, 85, kx, ky);
    piece(sb_tpic(2, "tlogo", 1470, 406, kx, ky), 198, 346 + 2.5f * std::sin(T * .8f), kx, ky, a);
    static const BcFont C = {"barlow-600", 47, 1, 22, 0xd9d3c5}; piece(picture(147, "copyright", 2, 1120, 2010, 1600, 90, kx, ky, [] { return [](BcCanvas& c) { c.centre(C, 1920, 2072, "MVP 07 NCAA Baseball   \xa9 2007 Electronic Arts Inc."); }; }), 560, 1005, kx, ky, a);
    extern bool modiso_active(); { const bool mod = modiso_active(); piece(picture(130, mod ? "makers" : "maker", 2, 720, 1950, 2400, 66, kx, ky, [=] { return [=](BcCanvas& c) { static const BcFont M = {"barlow-700", 47, 1, 22, 0xf6d575}; c.centre(M, 1920, 1998, mod ? "2027 Mod provided by @ElChibo  |  MVP 27 College Baseball created by @ElRipalda" : "MVP 27 College Baseball created by @ElRipalda"); }; }), 360, 975, kx, ky, a); }
    static float w = 0; const bool wait = t - s_card_seen > 300; w = std::min(1.f, std::max(0.f, w + (wait ? 1 : -1) * s_sb_dt / 220)); if (!g_bc_wait) { extern std::atomic<float> g_title_wait; extern std::atomic<u64> g_title_wait_at; extern u64 g_gs_frame; g_title_wait = a * w; g_title_wait_at = g_gs_frame; } else if (w > 0) sb_spinner({1726, 876, 120, 120}, a * w, kx, ky);      // (the window draws it: the game makes no picture while it reads, and the ring stood still)
}
static const SbBox SB_CARD = {286, 612, 560, 66};      // its middle is that of the logo
static void sb_start_card(float a, float kx, float ky) {                  // PRESS START, with the button's own shape
    g_press_start = true; { extern void title_log(const char*, ...); static bool told = false; if (!told) told = true, title_log("Press Start comes in"); }
    const double t = s_sb_clock; static SbSince in; const float ms = in.ms(1, false), e = g_bc_wait ? 1 : back3(ms / 460), p = (float)((t - s_press) / 420), k = p >= 0 && p < 1 ? (1 - p) * (1 - p) : 0; s_card_seen = t; if (p > .8f && p < 12) return;      /* (pressed: a message may take its place now) */ SbBox b = SB_CARD; b.y += 90 * (1 - e); a = std::min(1.f, a * 1.5f) * std::min(1.f, ms / 140 + (g_bc_wait ? 1 : 0)); const float d = k > 0 ? 5 * std::sin(std::min(1.f, p * 2) * 3.14159f) : 0; b.x += d; b.w -= 2 * d; b.y += d * .4f; b.h -= d * .8f;
    if (k > 0) { SbBar q; q.x = b.x; q.w = b.w; q.y0 = b.y; q.y1 = b.y + b.h; sb_puff(q, a, kx, ky); } sb_board(SB_PAPER, b, a, kx, ky);
    const float g = .5f + .5f * std::sin((float)(t / 1000) * 3.6f); static const BcFont F = {"college", 84, 1.05f, 0, 0x161612}; const char* const words = pad_pics() == PIC_KEYS ? "PRESS ENTER" : "PRESS START"; const float w = ink_of(F, words) / 2;
    piece(picture(149, "press" + bk(), 2, 0, 0, 2 * w + 20, 2 * SB_CARD.h, kx, ky, [&] { return [=](BcCanvas& c) { c.centre(F, w + 10, SB_CARD.h + 84 * .35f, words); }; }), b.x + b.w / 2 - w / 2 - 5, b.y, kx, ky, a * (.72f + .28f * g));
    if (k > 0) sb_flat(0xffffff, b, a * .6f * k); sb_ink(b, SB_PAPER);
}
std::string bc_note_title();
// words the layouts name by a number (teams/words.txt: number|style|align|role|text) and boards in the colours of the school whose logo stands on them
struct SbWord { char style = 'l', align = 'l'; int role = 0; std::string text; }; static std::map<int, SbWord> s_words; static int s_hint_mat = 0; static uint32_t s_hint_rgb = 0x3a3f3a; void sb_hint(int mat, uint32_t rgb) { s_hint_mat = mat; s_hint_rgb = rgb; }
static void sb_words_load(const std::string& dir) { FILE* f = fopen((dir + "words.txt").c_str(), "r"); if (!f) return; char l[400]; s_words.clear(); while (fgets(l, sizeof l, f)) { std::string s = l; while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back(); std::vector<std::string> v; size_t at = 0; for (;;) { const size_t e = v.size() < 4 ? s.find('|', at) : std::string::npos; v.push_back(s.substr(at, e == std::string::npos ? e : e - at)); if (e == std::string::npos) break; at = e + 1; } if (v.size() == 5) { SbWord w; w.style = v[1].empty() ? 'l' : v[1][0]; w.align = v[2].empty() ? 'l' : v[2][0]; w.role = std::atoi(v[3].c_str()); w.text = v[4]; s_words[std::atoi(v[0].c_str())] = w; } } fclose(f); }
static void sb_word(int id, float x, float y, float a, float kx, float ky) {      // x: its left edge, middle or right edge; y: the middle of its capitals
    auto i = s_words.find(id); if (i == s_words.end()) return; const SbWord& W = i->second; const bool paper = s_hint_mat == SB_PAPER || s_hint_mat == SB_CELL; const uint32_t rgb = W.role == 1 ? (paper ? 0x4f544f : 0xcfcabb) : W.role == 2 ? (paper ? 0x9f1730 : 0xf6d575) : W.role == 3 ? 0xf6d575 : paper ? 0x161612 : 0xf8f5e9;
    static const std::map<char, BcFont> F = {{'h', {"poppins-800", 55, 1, 8, 0}}, {'l', {"poppins-700", 43, 1, 30, 0}}, {'s', {"poppins-700", 36, 1, 20, 0}}, {'b', {"barlow-700", 62, 1, 7, 0}}, {'n', {"barlow-800", 92, 1, 0, 0}}, {'m', {"barlow-800", 74, 1, 4, 0}}, {'c', {"college", 92, 1.05f, 0, 0}}, {'i', {"college-i", 80, .94f, 0, 0}}}; auto f = F.find(W.style); BcFont B = f == F.end() ? F.at('l') : f->second; B.rgb = rgb;
    struct Slot { int id = -1; uint32_t rgb = 0; uint64_t at = 0; }; static Slot S[70]; int n = -1; for (int k = 0; k < 70; k++) if (S[k].id == id && S[k].rgb == rgb) { n = k; break; } if (n < 0) { n = 0; for (int k = 1; k < 70; k++) if (S[k].at < S[n].at) n = k; S[n].id = id; S[n].rgb = rgb; } S[n].at = s_film_at;
    const float w = ink_of(B, W.text); char c[24]; snprintf(c, sizeof c, "%x|", rgb); const BcTex& T = picture(200 + n, c + W.text + W.style, 2, 0, 0, w + 16, B.size * 1.3f, kx, ky, [&] { return [=](BcCanvas& q) { q.left(B, 8, B.size, W.text); }; });
    const float cap = B.size * (W.style == 'c' || W.style == 'i' ? .74f : .7f); if (T.id) piece(T, sb_snap(x - 4 - (W.align == 'c' ? w / 4 : W.align == 'r' ? w / 2 : 0), kx * 2), sb_snap(y - (B.size - cap / 2) / 2, ky * 2), kx, ky, a); else s_late = true;
}
static void sb_paint(uint32_t rgb, SbBox b, float a, float kx, float ky) {      // painted wood in any color
    const float x1 = sb_snap(b.x + b.w, kx), y1 = sb_snap(b.y + b.h, ky); b.x = sb_snap(b.x, kx); b.y = sb_snap(b.y, ky); b.w = x1 - b.x; b.h = y1 - b.y; box(solid_(1100 + (int)(rgb % 997), rgb), b.x, b.y, b.w, b.h, a); sb_fill(sbt(158, "grain", 1800, 880, kx, ky), b, kx, ky, a, std::fmod(b.x * .00041f, .5f), std::fmod(b.y * .00057f, .4f));
}
// L1, R1, L2, R2 on paper: a black key with light letters where the game shows its white one
int g_sb_key = -1; bool g_sb_key_lit = false, g_sb_key_done = false;      // which one it is (gs.cpp), and whether it was drawn
static void sb_key(SbBox b, float a, float kx, float ky) {
    const int ic = g_sb_key; const bool lit = g_sb_key_lit; const float h = std::min(b.h, b.w) * 1.86f, w = std::max(h, 2 * b.w * .93f); char k[60]; snprintf(k, sizeof k, "bk%d %d %.1f %.1f %u", ic, (int)lit, w, h, pad_pics_serial());
    const BcTex& T = picture(1010 + 2 * (ic % 40) + lit, k, 2, 0, 0, w, h, kx, ky, [&] { return [=](BcCanvas& c) { for (int i = 0; i < 2; i++) { UiMask m((int)std::ceil(w * c.kx), (int)std::ceil(h * c.ky)); pad_pic(m, ic, 0, 0, w, h, c.kx, c.ky, !i); c.mask(m, 0, 0, i ? lit ? 0x841f3e : 0x161612 : 0xf8f5e9); } }; });
    if (T.id) piece(T, b.x + b.w / 2 - w / 4, b.y + b.h / 2 - h / 4, kx, ky, a); else s_late = true;
}
static void sb_school(bool head, SbBox b, float a, float kx, float ky) {      // wood painted in a school's colour
    const uint32_t c = s_hint_rgb; float l = .3f * (c >> 16 & 255) + .59f * (c >> 8 & 255) + .11f * (c & 255), k = std::min(1.f, 120 / std::max(l, 1.f)) * (head ? .74f : 1); uint32_t o = 0; for (int i = 0; i < 24; i += 8) { float v = c >> i & 255; if (l < 22) v = std::max(v, 30.f); o |= (uint32_t)std::min(255.f, v * k + .5f) << i; }
    /* a tournament's page has 16 colors at once: with fewer places a color was replaced while it was still to be drawn */ static uint32_t have[32] = {}; static uint64_t seen[32] = {}; int n = -1; for (int i = 0; i < 32; i++) if (have[i] == (o | 0xff000000u)) n = i; if (n < 0) { n = 0; for (int i = 1; i < 32; i++) if (seen[i] < seen[n]) n = i; have[n] = o | 0xff000000u; } seen[n] = s_film_at;
    box(solid_(5200 + n, o), b.x, b.y, b.w, b.h, a); if (head) sb_fill(sbt(159, "grainh", 3424, 224, kx, ky), b, kx, ky, a, .05f, std::max(0.f, (112 - b.h) / 2 / 112)); else sb_fill(sbt(158, "grain", 1800, 880, kx, ky), b, kx, ky, a); sb_flat(0x1e1b19, {b.x, b.y + b.h - 1.5f, b.w, 1.5f}, a);
}
static void sb_warm(float kx, float ky) { sb_sheet(kx, ky); sb_frame(kx, ky); sb_pine(kx, ky); sb_strip(kx, ky); sb_focus(kx, ky); sb_shadow(kx, ky); sb_field(kx, ky); sb_rail(kx, ky); sb_helm(kx, ky); sb_long(kx, ky); sb_dust(kx, ky); sb_glow(kx, ky); sb_arrow(kx, ky); sb_ball(0, kx, ky); sb_ball(1, kx, ky); sb_art(kx, ky); sb_clay(kx, ky); sb_logo(kx, ky); sb_short(kx, ky); sb_lower(kx, ky); for (uint32_t c : {0xf1ebdcu, 0x1e1b19u, 0xffffffu, 0x0a0c0eu}) sb_flat(c, {0, 0, 1, 1}, 0); }
// ---------------------------------------------------------------- what is where in this frame, and how it moves
struct SbPan { SbBox b; int mat; double born; float dx, dy, a; }; static std::vector<SbPan> s_pan, s_pan0; static std::vector<SbBox> s_seen_bar; static std::vector<int> s_seen_on; static uint64_t s_sb_frame = 0; static int s_sb_stage = 0; static float s_sb_ms = 1e6f; static bool s_sb_wait = false; static std::atomic<double> s_sb_press{-1e9};
static bool s_bar_drawn[12]; static bool in_box(const SbBox& b, float x, float y, float m = 0) { return x >= b.x - m && x <= b.x + b.w + m && y >= b.y - m && y <= b.y + b.h + m; }
void sb_pressed() { s_sb_press = sb_now(); }
static void sb_bars_step() {                                             // the marks of the last frame say where the bars have to be now
    for (size_t n = 0; n < s_seen_bar.size(); n++) { SbBox& r = s_seen_bar[n]; const int on = n < s_seen_on.size() ? std::min(s_seen_on[n], (int)s_pan0.size()) : 0, all = (int)s_pan0.size();       // (one that goes over most of a sheet goes over all of it: the sheet that lay on top when the bar was drawn)
        for (int k = 0; k < all; k++) { const SbPan& p = s_pan0[k < on ? on - 1 - k : k]; if (p.mat != SB_PINE && r.h < 100 && in_box(p.b, r.x + r.w / 2, r.y + r.h / 2) && r.w > .62f * p.b.w && r.w < 1.15f * p.b.w) { r.x = p.b.x + 2; r.w = p.b.w - 4; break; } } }
    const double t = s_sb_clock; bool used[12] = {}; for (size_t n = 0; n < s_seen_bar.size(); n++) { const SbBox& r = s_seen_bar[n]; int at = -1; float best = 1e9f; for (int i = 0; i < 12; i++) if (!used[i] && s_sbar[i].there && std::fabs(s_sbar[i].x - r.x) < 7 && std::fabs(s_sbar[i].w - r.w) < 16) { const float d = std::fabs(s_sbar[i].ty0 - r.y); if (d < best) best = d, at = i; }
        if (at < 0) { for (int i = 0; i < 12 && at < 0; i++) if (!used[i] && !s_sbar[i].there) at = i; if (at < 0) continue; s_sbar[at] = {r.x, r.w, r.y, r.y + r.h, r.y, r.y + r.h, t, t, true}; } SbBar& b = s_sbar[at]; used[at] = true; b.x = r.x; b.w = r.w; b.seen = t; b.on = n < s_seen_on.size() ? s_seen_on[n] : 0;
        if (std::fabs(b.ty0 - r.y) > 2) b.at = t; b.ty0 = r.y; b.ty1 = r.y + r.h; if (g_bc_wait) { b.y0 = b.ty0; b.y1 = b.ty1; continue; }
        const bool dn = b.ty0 > b.y0; const float f = 1 - std::exp(-s_sb_dt / 26), s = 1 - std::exp(-s_sb_dt / 52); b.y0 += (b.ty0 - b.y0) * (dn ? s : f); b.y1 += (b.ty1 - b.y1) * (dn ? f : s); if (std::fabs(b.ty0 - b.y0) < .3f) b.y0 = b.ty0; if (std::fabs(b.ty1 - b.y1) < .3f) b.y1 = b.ty1; }
    for (int i = 0; i < 12; i++) if (!used[i]) s_sbar[i].there = false; s_seen_bar.clear(); s_seen_on.clear(); std::memset(s_bar_drawn, 0, sizeof s_bar_drawn);
}
static void sb_bar_now(int i, const SbPan* p, float a, float kx, float ky) { SbBar b = s_sbar[i]; if (p) { b.x += p->dx; b.y0 += p->dy; b.y1 += p->dy; } sb_puff(b, a, kx, ky); sb_bar(b, a, kx, ky); s_bar_drawn[i] = true; sb_ink(sb_bar_box(s_sbar[i]), SB_FOCUS); }
static void sb_bars_in(const SbPan& p, float kx, float ky) { for (int i = 0; i < 12; i++) if (s_sbar[i].there && !s_bar_drawn[i] && in_box(p.b, s_sbar[i].x + s_sbar[i].w / 2, (s_sbar[i].ty0 + s_sbar[i].ty1) / 2)) { bool upper = false; const size_t top = s_sbar[i].on > 0 ? std::min(s_pan0.size(), (size_t)s_sbar[i].on) : s_pan0.size(); for (size_t k = s_pan.size(); k < top; k++) upper |= in_box(s_pan0[k].b, s_sbar[i].x + s_sbar[i].w / 2, (s_sbar[i].ty0 + s_sbar[i].ty1) / 2); if (!upper) sb_bar_now(i, &p, p.a, kx, ky); } }      // (it belongs to the uppermost sheet there, of those that lay there when it came)
static SbPan& sb_pan_new(int mat, const SbBox& b) {
    const size_t i = s_pan.size(); SbPan p{b, mat, 0, 0, 0, 1}; const bool like = i < s_pan0.size() && s_pan0[i].mat == mat && std::fabs(s_pan0[i].b.w - b.w) < 5 && std::fabs(s_pan0[i].b.h - b.h) < 5, same = like && std::fabs(s_pan0[i].b.x - b.x) < 2 && std::fabs(s_pan0[i].b.y - b.y) < 2 && s_sb_clock - s_pan0[i].born > 500; if (same || like && !s_sb_wait) p.born = s_pan0[i].born; else p.born = s_sb_clock;
    s_pan.push_back(p); return s_pan.back();
}
static void sb_pan_in(SbPan& p) { if (!s_sb_stage) { p.dx = p.dy = 0; p.a = g_bc_wait ? 1.f : std::min(1.f, std::max(0.f, (float)(s_sb_clock - p.born) / 130)); return; }      // (over the field a sheet appears where it is)
    static const bool log = std::getenv("MVP_SBLOG") != nullptr; if (log && s_sb_frame % 30 == 0) fprintf(stderr, "[sb] pan %d of %d born %.0f ago, ms %.0f wait %d\n", (int)s_pan.size(), (int)s_pan0.size(), s_sb_clock - p.born, s_sb_ms, (int)s_sb_wait);                                         // from the side it is on, and from below
    const float t = g_bc_wait ? 1e6f : (float)(s_sb_clock - p.born), e = 1, cx = p.b.x + p.b.w / 2; p.dx = (cx - 1020) / 960 * 170 * (1 - e); p.dy = 64 * (1 - e); p.a = std::min(1.f, std::max(0.f, t / 130)); if (s_sb_stage == SB_TITLE) p.dx += p.b.w > SB_CARD.w && p.b.h >= 110 ? SB_CARD.x - p.b.x : SB_CARD.x + SB_CARD.w / 2 - cx, p.dy += SB_CARD.y + SB_CARD.h / 2 - p.b.y - p.b.h / 2;      // (what it says while it starts stands below the logo)
}
bool sb_there() { return !s_names.empty(); }      // there are menus in this look
bool sb_on(uint64_t frame) { return s_sb_stage && frame - s_sb_frame <= 1; }
bool sb_front_on(uint64_t frame) { return sb_on(frame) && s_sb_stage == SB_FRONT; }
SbMove sb_move(float cx, float cy) {
    if (cy > 996 || !s_sb_stage) return {0, 0, 1}; for (size_t i = s_pan.size(); i-- > 0;) if (in_box(s_pan[i].b, cx, cy, 3)) return {s_pan[i].dx, s_pan[i].dy, s_pan[i].a};
    if (s_sb_stage == SB_TITLE) return {0, 0, 1}; if (s_sb_stage == SB_FIELD && cy < 176) return {0, sb_title_dy(sb_board_ms()), 1}; const float e = out3(s_sb_ms / 420); return {0, 0, std::min(1.f, e * 1.3f)};
}
// the page with the ballparks: the weather, on a sheet of its own below the picture. L3 and R3 change it
extern std::string g_page_name;
static void sb_weather(float a, float ms, float kx, float ky) {
    extern u16 g_pad_down; extern std::atomic<int> g_sky_pick; extern std::atomic<bool> g_day_page; g_day_page = true; if (g_sky_pick < 0) g_sky_pick = g_settings.weather < 4 ? g_settings.weather + 1 : 0;
    static bool was[2] = {}; const bool d[2] = {(g_pad_down & PAD_L3) != 0, (g_pad_down & PAD_R3) != 0}; static double hit[2] = {-1e9, -1e9}; for (int i = 0; i < 2; i++) { if (d[i] && !was[i]) { g_sky_pick = (g_sky_pick + (i ? 1 : 4)) % 5; hit[i] = s_sb_clock; } was[i] = d[i]; }
    const float e = std::min(1.f, ms / 130), x = 232, y = 802, w = 1564, hh = 44, h = 132, cw = (w - 120) / 5; if (e <= 0) return; a *= e; sb_board(SB_PAPER, {x, y, w, h}, a, kx, ky); sb_board(SB_STRIP, {x, y, w, hh}, a, kx, ky);
    static SbSince seen; static float at = -1; const int n = g_sky_pick; const float want = (float)n; if (seen.ms(1, false) < 40 || at < 0) at = want; at += (want - at) * std::min(1.f, s_sb_dt / 70);
    for (int i = 1; i < 5; i++) sb_board(SB_RULE, {x + 60 + cw * i, y + hh, 1.5f, h - hh}, a, kx, ky);
    const SbBox r = {x + 60 + cw * at + 1, y + hh + 3, cw - 1, h - hh - 5}; sb_nine(sb_focus(kx, ky), r, 24, kx, ky, a, true);
    piece(picture(163, "wx" + std::to_string(n) + bk(), 2, 0, 0, 2 * w, 2 * h, kx, ky, [=] { return [=](BcCanvas& c) {
        static const BcFont H = {"poppins-700", 36, 1, 20, 0xf8f5e9}, V = {"barlow-800", 62, 1, 7, 0x161612}, G = {"barlow-800", 62, 1, 7, 0xf6d575}; static const char* const N[5] = {"RANDOM", "CLEAR", "OVERCAST", "FOG", "RAIN"};
        c.left(H, 36, 57, "WEATHER"); for (int i = 0; i < 5; i++) c.centre(i == n ? G : V, 2 * (60 + cw * (i + .5f)), 2 * (hh + (h - hh) / 2) + 22, N[i]);
        for (int i = 0; i < 2; i++) { const float cx = i ? 2 * w - 60 : 60.f, cy = 2 * (hh + (h - hh) / 2); key_pic(c, i ? 8 : 6, cx, cy, 90, 68, 0x25382f, 0xf8f5e9); }
    }; }), x, y, kx, ky, a);
    for (int i = 0; i < 2; i++) { const float p = (float)((s_sb_clock - hit[i]) / 300); if (p < 1) { const float g = 24 + 40 * out3(p), cx = i ? x + w - 30 : x + 30, cy = y + hh + (h - hh) / 2; sbq(sb_dust(kx, ky), cx - g, cy - g, 2 * g, 2 * g, 0, 0, 1, 1, a * .6f * (1 - p)); } }
}
bool sb_free_teams() { extern std::atomic<bool> g_dyn_game; return g_page_name == "fes_teamselect.fel" && (s_fm.page == 0 || s_fm.page == 1 || s_fm.page == 18) && s_fm.row == 0 && !g_dyn_game; }      // Select Teams of Play Now, or of Exhibition among the game modes: both schools are free, and the computer can play both
bool sb_takes_r3() { return g_page_name == "fes_stadium.fel"; }      // (there R3 is the weather, not the next song)
// Select Teams: who plays a school. A pad and a word on the board between its logo and its grades: the controllers that stand on this side, or the CPU
extern std::atomic<int> g_pad_side[6];
static bool sb_pad_page() { return g_page_name == "fes_teamselect.fel" || g_page_name == "fes_hrdplayerselect.fel"; }
static bool sb_pad_board(int mat, float x, float w) {                    // also in the last pictures of the page, when the next one is loaded already (and the page has its name): else the pads are gone for a moment while it still stands there
    static double seen = -1e9; if (mat != SB_STRIP || std::fabs(x - 960) >= 3 || std::fabs(w - 146) >= 4) return false; const bool on = sb_pad_page(); if (on) seen = s_sb_clock; else if (s_sb_clock - seen > 1500) return false; return true;
}
extern std::atomic<bool> g_pad_known, g_pad_none;      // where they stand has been found; CPU vs. CPU was chosen, they stand with nobody
static std::string sb_pad_who(int side) {                                // the controllers on a side: 0 home, 1 away, -1 with nobody
    std::string who; for (int i = 0; i < 6; i++) { const int at = g_pad_none ? -1 : g_pad_side[i].load(); if (at == side && (at >= 0 || i == 0 || (i == 1 && g_pad[1].connected))) who += (who.empty() ? "P" : " P") + std::to_string(i + 1); } return who;
}
static std::string sb_pad_pic(bool cpu) { return pad_pic_file(cpu ? 0x018bbe9d28997a38ull : 0x84dfd4392ffa873aull, s_dir + "../replace/64x64_" + (cpu ? "018bbe9d28997a38" : "84dfd4392ffa873a") + ".png"); }
static const BcFont SB_PADF = {"barlow-800", 116, 1, 8, 0xf8f5e9};
static uint64_t s_mid_frame = 0; static float s_mid_a = 0;              // sb_pads: Select Teams is in this picture
static void sb_pad_middle(float a, float kx, float ky) {                 // with nobody: on a small board of its own between the two schools, over the AT, in line with the places on their sheets. Drawn last, with the line of buttons, so that it lies on the schools' bars
    static float v = 0; static std::string who; static std::string last; if (sb_pad_page()) last = g_pad_known ? sb_pad_who(-1) : ""; const std::string now = last; if (!now.empty()) who = now; v = g_bc_wait ? !now.empty() : std::clamp(v + (now.empty() ? -1 : 1) * (float)(s_sb_dt / 130), 0.f, 1.f); if (v <= 0 || who.empty()) return; a *= v;
    BcFont F = SB_PADF; F.size = 88; const float lw = ink_of(F, who) / 2, pw = 82, h = 60, w = 20 + lw + 14 + pw + 14, x = 1033 - w / 2, y = 505 - h / 2; sb_board(SB_PINE, {x, y, w, h}, a, kx, ky); const std::string file = sb_pad_pic(false), t = who;
    const BcTex& T = picture(1008, "mid" + who + file, 2, 0, 0, 2 * w, 2 * h, kx, ky, [&] { return [=](BcCanvas& c) { c.left(F, 40, h + 31, t); const float iw = 224, ih = iw * .75f; c.image(pic(file), 2 * (20 + lw + 14) + pw - iw / 2, h - ih / 2, iw, ih); }; }); if (T.id) piece(T, x, y, kx, ky, a); else s_late = true;
}
static void sb_pads(SbBox b, float a, float kx, float ky) {
    const int home = b.y > 540; static std::string last[2]; if (sb_pad_page()) last[home] = sb_pad_who(!home); std::string who = last[home]; const bool cpu = who.empty(); if (cpu) who = "CPU"; const std::string file = sb_pad_pic(cpu);
    const BcTex& P = picture(1000 + 4 * home + 2 * cpu, "pad" + file, 2, 0, 0, 292, 288, kx, ky, [&] { return [=](BcCanvas& c) { const float iw = 332; c.image(pic(file), 146 - iw / 2, 144 - iw * .375f, iw, iw * .75f); }; }); if (P.id) piece(P, b.x, b.y + 75, kx, ky, a); else s_late = true;      // (the picture is 512 x 512 for a place of 4 to 3; its empty edges hang over the board. iw: how wide, so that the pad has air on both sides)
    const BcTex& W = picture(1001 + 4 * home + 2 * cpu, "who" + who, 2, 0, 0, 292, 110, kx, ky, [&] { return [=](BcCanvas& c) { c.centre(fit(SB_PADF, who, 270), 146, 55 + 40, who); }; }); if (W.id) piece(W, b.x, b.y + 36, kx, ky, a); else s_late = true;
    if (home) s_mid_frame = s_sb_frame, s_mid_a = a;
}
uint64_t sb_seen_frame() { return s_sb_frame; }
const std::vector<SbInk>& sb_inks() { return s_sb_ink; }
#include "sb_credits.inc"
#include "sb_field.inc"
#include "sb_lists.inc"
static bool ql_card(int mat, SbBox b, float a, uint64_t frame, float kx, float ky);
// a mark: what it stands for is drawn there now. ms: since the page has opened, less than nothing: it isn't to be seen yet
const std::vector<BcQuad>& sb_mark(int mat, float x, float y, float w, float h, float a, uint64_t frame, float ms, uint64_t page, float kx, float ky) {
    if (mat == 119 && g_quick_menu && x < 700 && x + w > 94 && y < 115) s_quick_card = g_bc.clock;
    s_q.clear(); s_sb_ink.clear(); s_late = false; if (s_face.empty()) return s_q; { extern std::atomic<bool> g_pause_page; if (g_pause_page && y > 985) return s_q; }
    if (frame != s_sb_frame) { s_film_at = frame; if (frame - s_sb_frame > 3 && sb_now() - s_sb_clock > 700) { s_pan.clear(); s_seen_bar.clear(); s_seen_on.clear(); for (auto& b : s_sbar) b.there = false; } s_sb_frame = frame; s_pan0.swap(s_pan); s_pan.clear(); s_sb_stage = 0; sb_time(); sb_swing(); sb_bars_step(); s_press = s_sb_press; s_fr.dim = s_fr.dim_now; s_fr.here = s_fr.here_now; s_fr.dim_now = s_fr.here_now = 0; }
    { static const bool log = std::getenv("MVP_SBLOG") != nullptr; if (log && frame % 30 == 0) fprintf(stderr, "[sb] %llu mark %d at %.0f %.0f %.0f %.0f a %.2f ms %.0f\n", (unsigned long long)frame, mat, x, y, w, h, a, ms); }
    if (s_gate_out && mat < 110 && s_gate.n > 45) s_gate.open = true;        // the menus are back after a game
    s_sb_wait = ms < 0; s_sb_ms = std::max(0.f, ms); const SbBox b = {x, y, w, h};
    if (ql_card(mat, b, a, frame, kx, ky)) return s_q;                   // (a player next to a quick menu, in the look of the broadcast)
    if (mat == SB_TITLE) { s_sb_stage = mat; sb_page(page); sb_stage_title(a, kx, ky); return s_q; }
    if (mat == 183) { sb_start_card(a, kx, ky); return s_q; }
    if (mat == SB_FIELD || mat == SB_FRONT) { s_sb_stage = mat; sb_page(page); if (mat == SB_FIELD) { s_board_t.ms(1, false); sb_stage_field(a, s_sb_ms, kx, ky); if (s_espn) sb_flat(0x07080a, {0, 0, 1920, 1003}, a * .62f); sb_title_board(a, sb_board_ms(), kx, ky); sb_ink({232, 54, 1564, 114}, SB_PINE); if (g_page_name == "fes_teamselect.fel") { sb_ink({960, 258, 146, 250}, SB_PINE); sb_ink({960, 718, 146, 246}, SB_PINE); } if (g_page_name == "fes_credits.fel") { sb_name(421, a, 1e6f, kx, ky); sb_credits(a, kx, ky); } } else sb_stage_front(a, s_sb_ms, kx, ky); return s_q; }
    if (mat == SB_FOCUS) {
        if (!s_seen_bar.empty()) { SbBox& l = s_seen_bar.back(); if (std::fabs(l.y - y) < 5 && x <= l.x + l.w + 4 && x + w >= l.x - 4) { const float x1 = std::max(l.x + l.w, x + w); l.x = std::min(l.x, x); l.w = x1 - l.x; return s_q; } } s_seen_bar.push_back(b); s_seen_on.push_back((int)s_pan.size());
        for (int i = 0; i < 12; i++) if (s_sbar[i].there && in_box(b, s_sbar[i].x + 8, (s_sbar[i].ty0 + s_sbar[i].ty1) / 2)) { if (!s_bar_drawn[i]) { const SbMove m = sb_move(x + w / 2, y + h / 2); SbPan p{b, 0, 0, m.dx, m.dy, m.a}; sb_bar_now(i, &p, a * m.a, kx, ky); } return s_q; }
        return s_q;
    }
    if (mat >= 130 && mat < 134) {
        const int v = std::min(63, std::max(0, (int)std::lround((w / 3 - 16) / 8))); if (mat == 130) { s_fr.row = v; g_front_row = v; s_fr.lit_at = s_sb_clock; static const bool say = std::getenv("MVP_CELLS"); if (say) { static int was = -1; if (was != v) std::fprintf(stderr, "[row] %d\n", v); was = v; } } if (mat == 132) s_fr.dim_now |= 1u << (v & 31); if (mat != 133) { s_fr.here_now |= 1u << (v & 31); return s_q; }
        if (!s_front.count(v)) return s_q; const float T = s_menu_t.ms(v, s_sb_wait); const SbPageText& P = sb_front_text(v); if (v < 20) { sb_front(a, T, v, kx, ky); sb_pan_new(mat, {196, P.y0 / 2 - 2 - (v ? 0.f : 28.f), 582, P.row.size() * P.pitch / 2 + 4}); } else sb_hub(a, T, v, kx, ky); return s_q;
    }
    if (mat == 191) { const int id = (int)std::lround((w / 3 - 16) / 8) + 70 * (int)std::lround((h / 2.25f - 12) / 8); const SbMove m = sb_move(x + 2, y + 2); sb_word(id, x + m.dx, y + m.dy, a * m.a, kx, ky); return s_q; }
    if (mat == 192 || mat == 193) { a = std::min(1.f, a * 1.7f); const SbMove m = sb_move(x + w / 2, y + h / 2); sb_school(mat == 193, {x + m.dx, y + m.dy, w, h}, a * m.a, kx, ky); sb_ink(b, SB_PINE); for (int i = 0; i < 12; i++) if (s_sbar[i].there && in_box(b, s_sbar[i].x + s_sbar[i].w / 2, (s_sbar[i].ty0 + s_sbar[i].ty1) / 2)) sb_bar_now(i, nullptr, a * m.a, kx, ky); return s_q; }      // (what is chosen on it lies on top)
    if (mat == 184) { g_sb_key_done = s_hint_mat == SB_PAPER; if (g_sb_key_done) { const SbMove m = sb_move(x + w / 2, y + h / 2); sb_key({x + m.dx, y + m.dy, w, h}, a * m.a, kx, ky); } return s_q; }
    if (mat == 182) { if (!sb_cover(b, a, kx, ky)) sb_spinner(b, a, kx, ky); return s_q; }
    if (mat == 181) { s_mail_at = s_sb_clock; return s_q; }
    if (mat == 180) { if (s_mid_frame == frame) sb_pad_middle(s_mid_a, kx, ky); static const char* const test = std::getenv("MVP_SB_LIST"); int tw = 0; float tx = 0, ty = 0; if (test && std::sscanf(test, "%d %f %f", &tw, &tx, &ty) == 3) sb_list(tw, 0, tx, ty, 1, kx, ky);      // (tests: a panel on a recorded page)
        s_dyn_keys = frame; if (!sb_dyn_bar_on(frame)) sb_buttons(a, kx, ky); else if (s_dyn_bar == frame) { s_dyn_late = true; sb_dyn_draw(a, kx, ky, true); } return s_q; }      // (with a dynasty's ticker: in the row above it)
    if (mat == 190) { const int id = (int)std::lround((w / 3 - 16) / 8) + 70 * (int)std::lround((h / 2.25f - 12) / 8); sb_name(id, a, s_tag_t.ms(id, s_sb_wait), kx, ky); if (auto i = s_names.find(id); i != s_names.end() && i->second.title == "SELECT STADIUM" && g_page_name == "fes_stadium.fel") sb_weather(a, s_sb_ms, kx, ky); return s_q; }      // (with its name, not with its field: the page that loads the game still counts as this one)
    if (mat == SB_CELL || mat == SB_PAPER) { for (const SbPan& p : s_pan) if (p.mat != SB_PINE && in_box(p.b, x, y, 9) && in_box(p.b, x + w, y + h, 9)) { sb_ink(b, SB_PAPER); for (int i = 0; i < 12; i++) if (s_sbar[i].there && s_bar_drawn[i] && in_box(b, s_sbar[i].x + s_sbar[i].w / 2, (s_sbar[i].ty0 + s_sbar[i].ty1) / 2)) sb_ink(sb_bar_box(s_sbar[i]), SB_FOCUS); return s_q; } mat = SB_PAPER; }      // a sheet on a sheet: there is paper already
    if ((mat == SB_PINE || mat == SB_STRIP) && sb_covers(frame)) return s_q;      // (the board of the original credits)
    if (mat == 198) { const SbMove m = sb_move(x + w / 2, y + h / 2); sb_field_board({x + m.dx, y + m.dy, w, h}, std::min(1.f, a * 1.7f) * m.a, kx, ky); sb_ink(b, SB_PINE); return s_q; }      // a ballfield
    if (mat == 199) { const SbMove m = sb_move(x + 2, y + 2); sb_list((int)std::lround((w / 3 - 16) / 8), (int)std::lround((h / 2.25f - 12) / 8), x + m.dx, y + m.dy, a * m.a, kx, ky); return s_q; }      // a school's logo in its line, and more about it
    if (mat == 195) mat = SB_PAPER;      // (this one lies on top of whatever is there)
    if (mat == 196 || mat == 197) { const SbMove m = sb_move(x + w / 2, y + h / 2); sb_paint(mat == 196 ? 0x9a1b33 : 0x22548f, {x + m.dx, y + m.dy, w, h}, a * m.a, kx, ky); sb_ink(b, SB_PINE); return s_q; }      // a day with a game: at home, away
    if (mat == SB_PAPER || mat == SB_PINE || mat == SB_NOTE) { SbPan& p = sb_pan_new(mat, b); sb_pan_in(p); a = std::min(1.f, a * 1.7f); if (s_sb_stage == SB_TITLE && h < 110 && mat != SB_PINE) { x += w / 2 - SB_CARD.w / 2; w = SB_CARD.w; y += h / 2 - SB_CARD.h / 2; h = SB_CARD.h; }      // (as large as PRESS START)
        if (mat == SB_NOTE) g_sb_note_at = frame;
        if (mat == SB_NOTE && s_sb_stage != SB_TITLE && h > 120) {      // a question or a message: with a board across its top that says what it is about, like the launcher's
            const float H = 58, X = x + p.dx, Y = y + p.dy - H; const std::string T = bc_note_title(); sb_board(mat, {X, Y, w, h + H}, a * p.a, kx, ky); sb_board(SB_STRIP, {X, Y, w, H}, a * p.a, kx, ky); static const BcFont F = {"college", 74, 1.05f, 3, 0xf1eee4};
            piece(picture(165, "note" + T, 2, 0, 0, 2 * w, 2 * H, kx, ky, [=] { return [=](BcCanvas& c) { fitted(c, F, 44, H + 26, 2 * w - 88, T); }; }), X, Y, kx, ky, a * p.a); sb_ink(b, SB_PAPER); sb_bars_in(p, kx, ky); return s_q;
        }
        if (s_espn && mat == SB_PAPER && h > 300) {      // the players: whose they are on a dark band, below it the names of the columns on grey
            const float X = x + p.dx, Y = y + p.dy, H = 122, C = 62; sb_board(mat, {X, Y, w, h}, a * p.a, kx, ky); sb_board(SB_STRIP, {X, Y, w, H}, a * p.a, kx, ky); sb_board(SB_CELL, {X, Y + H + 14, w, C}, a * p.a, kx, ky); sb_board(SB_RULE, {X, Y + H + 14 + C, w, 1.5f}, a * p.a, kx, ky); sb_ink(b, SB_PAPER); sb_ink({x, y, w, H}, SB_PINE); sb_bars_in(p, kx, ky); return s_q;
        }
        sb_board(mat, {x + p.dx, y + p.dy, w, h}, a * p.a, kx, ky); sb_ink(b, mat == SB_PINE ? SB_PINE : SB_PAPER); sb_bars_in(p, kx, ky); return s_q; }
    if (mat == SB_PAPER) a = std::min(1.f, a * 1.7f); const SbMove m = sb_move(x + w / 2, y + h / 2); sb_board(mat, {x + m.dx, y + m.dy, w, h}, a * m.a, kx, ky); if (sb_pad_board(mat, x, w)) sb_pads(b, a * m.a, kx, ky); if (mat != SB_RULE && mat != SB_LINE && mat != SB_SHADE) sb_ink(b, mat == SB_CELL ? SB_PAPER : mat == SB_BLACK ? SB_BLACK : SB_PINE); return s_q;
}
