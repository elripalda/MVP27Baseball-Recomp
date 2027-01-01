// The quick menus of a game (setting quick_look 1): the plates, lines and the bar of the chosen row as the broadcast that is on has them. Modern: the score bug's
// black with its thin white lines and the two schools' strips. Classic: the black gloss and the scarlet plate of its pitch tags, the title in a gold bezel. Pages, lines and words stay the game's own, so
// does everything with quick_look 0. gs.cpp finds the plain rectangles of the layouts by their colors and asks for what belongs there; what it gives back lies exactly where the rectangle was
enum { QL_BAR, QL_BODY, QL_CHOSEN };
static BcTex& ql_pic(const std::string& what, const SbBox& b, float kx, float ky, std::function<void(BcCanvas&, float, float)> f) {      // in pixels of a 4K picture, 12 around it on every side
    char k[64]; snprintf(k, sizeof k, " %.1f %.1f", b.w, b.h); const std::string key = what + k; static std::map<std::string, int> place; auto i = place.find(key); if (i == place.end()) i = place.emplace(key, (int)place.size()).first;      // (each size has a place of its own: two that share one would be drawn anew in every picture)
    const float w = b.w * 2, h = b.h * 2; return picture(1230 + i->second % 40, key, 2, -12, -12, w + 24, h + 24, kx, ky, [&] { return [=](BcCanvas& c) { f(c, w, h); }; });
}
static void ql_bezel(BcCanvas& c, const char* n, float x, float y, float w, float h, float end) {      // a bezel of the kit, as high as it has to be: its ends keep their shape
    const BcPic& p = kit(n); if (p.w < 1) return; const int k = (int)(end * p.h / h); auto part = [&](int u0, int u1) { BcPic q; q.w = u1 - u0; q.h = p.h; q.px.resize((size_t)q.w * q.h); for (int j = 0; j < q.h; j++) std::memcpy(&q.px[(size_t)j * q.w], &p.px[(size_t)j * p.w + u0], (size_t)q.w * 4); return q; };
    c.image(part(0, k), x, y, end, h); c.image(part(k, p.w - k), x + end, y, w - 2 * end, h); c.image(part(p.w - k, p.w), x + w - end, y, end, h);
}
// the board with the title on it: w and h in pixels of a 4K picture
static BcTex& ql_title(const SbBox& b, float kx, float ky) {
    const BcTeam &A = g_bc.team[0], &B = g_bc.team[1]; const uint32_t c0 = clear_of_dark(A.c1), c1 = clear_of_dark(B.c1); const bool old = classic(); char k[40]; snprintf(k, sizeof k, "title %x %x %d", c0, c1, old);
    return ql_pic(k, b, kx, ky, [=](BcCanvas& c, float w, float h) {
        if (old) { c.rect(-4, 0, w + 8, h, 0x060607); ql_bezel(c, "csname", -12, -6, w + 24, h + 18, 60); return; }
        c.rect(-4, -4, w + 8, h + 4, LINE); c.rect(0, 0, w, h, 0x0a0a0a); strip(c, 0, h - 16, w / 2 - 2, 12, c0); strip(c, w / 2 + 2, h - 16, w / 2 - 2, 12, c1); c.rect(w / 2 - 2, h - 16, 4, 12, LINE); c.rect(0, h - 4, w, 4, LINE); });
}
static BcTex& ql_plate(const SbBox& b, float kx, float ky) {      // a smaller heading
    const bool old = classic(); return ql_pic(old ? "gloss" : "black", b, kx, ky, [old](BcCanvas& c, float w, float h) {
        if (old) { c.rect(0, 0, w, h, 0x060607); pt_grad(c, {0, 0, w, 0, w, h - 6, 0, h - 6}, 0, h - 6, PT_SLATE, 5); pt_grad(c, {0, h - 7, w, h - 7, w, h, 0, h}, h - 7, h, PT_SCARLET, 7); } else { c.rect(0, 0, w, h, 0x0a0a0a); c.rect(0, 0, w, 4, LINE); c.rect(0, h - 4, w, 4, LINE); } });
}
static void ql_show(const BcTex& t, const SbBox& b, float a, float kx, float ky) { if (t.id) s_q.push_back({t.id, t.w, t.h, b.x - 6, b.y - 6, t.w / kx, t.h / ky, 0, 0, 1, 1, a}); else s_late = true; }
// The card of a player next to a line-up (the same marks as on the pages of paper, scorebook.inc): as dark as the menu, his name on a board like the menu's title. true: drawn. Everywhere else the card stays on paper
static SbBox s_ql_card; static uint64_t s_ql_card_at = 0;
static bool ql_card(int mat, SbBox b, float a, uint64_t frame, float kx, float ky) {
    if (!g_settings.quick_look || !g_quick_menu) return false; const bool all = mat == SB_NOTE && std::fabs(b.w - 843) < 12 && std::fabs(b.h - 576) < 12; if (all) { s_ql_card = b; s_ql_card_at = frame; }
    if (s_ql_card_at != frame || !(all || mat == SB_STRIP || mat == SB_CELL || mat == SB_SHADE || mat == SB_RULE) || b.x < s_ql_card.x - 6 || b.x + b.w > s_ql_card.x + s_ql_card.w + 6 || b.y < s_ql_card.y - 6 || b.y + b.h > s_ql_card.y + s_ql_card.h + 6) return false;
    const bool old = classic(); const float x1 = std::round((b.x + b.w) * kx) / kx, y1 = std::round((b.y + b.h) * ky) / ky, lx = std::max(1.f, std::round(2 * kx)) / kx, ly = std::max(1.f, std::round(2 * ky)) / ky; const SbBox given = b; b.x = std::round(b.x * kx) / kx; b.y = std::round(b.y * ky) / ky; b.w = x1 - b.x; b.h = y1 - b.y; a = std::min(1.f, a * 1.7f);
    const BcTex &L = solid_(old ? 1211 : 1210, old ? 0x77777a : LINE), &K = solid_(old ? 1213 : 1212, old ? 0x060607 : 0x0a0a0a), &G = solid_(old ? 1215 : 1214, old ? 0x1b1b1e : 0x24252a);
    if (all) { box(K, b.x, b.y, b.w, b.h, a * .96f); box(L, b.x - lx, b.y, lx, b.h + ly, a); box(L, b.x + b.w, b.y, lx, b.h + ly, a); box(L, b.x, b.y + b.h, b.w, ly, a); }
    else if (mat == SB_CELL) box(G, b.x, b.y, b.w, b.h, a);              // behind his picture
    else if (mat == SB_RULE) box(L, b.x, b.y, std::max(lx, std::min(b.w, 2 * lx)), b.h, a * (old ? 1 : .55f));
    else if (mat == SB_STRIP) { const float top = std::round((s_ql_card.y - 7.5f) * ky) / ky; b.h += b.y - top; b.y = top; ql_show(ql_title(b, kx, ky), b, a, kx, ky); }      // (as high as the menu's title next to it)
    else ql_show(ql_plate(b, kx, ky), b, a, kx, ky);
    sb_ink(given, SB_PINE); return true;                                 // (light words, and the light ones of the buttons)
}
const std::vector<BcQuad>& ql_mark(int what, float x, float y, float w, float h, float a, float kx, float ky) {
    s_q.clear(); if (s_face.empty()) return s_q; const bool old = classic(); const float x0 = std::round(x * kx) / kx, x1 = std::round((x + w) * kx) / kx, y0 = std::round(y * ky) / ky, y1 = std::round((y + h) * ky) / ky; SbBox b = {x0, y0, x1 - x0, y1 - y0}; const float lx = std::max(1.f, std::round(2 * kx)) / kx, ly = std::max(1.f, std::round(2 * ky)) / ky;
    const BcTex &L = solid_(old ? 1211 : 1210, old ? 0x77777a : LINE), &K = solid_(old ? 1213 : 1212, old ? 0x060607 : 0x0a0a0a);
    auto sides = [&](float from, float to) { box(L, b.x - lx, from, lx, to - from, a); box(L, b.x + b.w, from, lx, to - from, a); };
    if (what == QL_BODY) { box(K, b.x, b.y, b.w, b.h, a * .96f); sides(b.y, b.y + b.h + ly); box(L, b.x, b.y + b.h, b.w, ly, a); return s_q; }
    BcTex* t = nullptr; float up = 0;
    if (what == QL_CHOSEN) t = &ql_pic(old ? "scarlet" : "cream", b, kx, ky, [old](BcCanvas& c, float w, float h) {
        if (old) { pt_grad(c, pt_round(0, 0, w, h, 2), 0, h, PT_FRAME, 3); pt_grad(c, pt_round(5, 4, w - 10, h - 8, 3), 4, h - 4, PT_SCARLET, 7); } else c.round(4, 3, w - 8, h - 6, 3, 0xedeadd, 0xdedacd, 1); });
    else if (y < 100) {                                                  // the title
        up = std::round(5 * ky) / ky; b.y -= up; b.h += up; t = &ql_title(b, kx, ky);
    } else t = &ql_plate(b, kx, ky);
    ql_show(*t, b, a, kx, ky); if (what == QL_BAR && y >= 100) sides(w > 600 && std::fabs(y - 450) < 12 ? 134 : b.y, b.y + b.h); return s_q;      // (the one under the small picture: beside that as well)
}
// The menu fonts' sheets in the lettering of the broadcast: every letter stands where it stood, as high, and as wide as its place allows, so the words keep their length and their place
#include "quick_glyphs.h"
static const BcTex& ql_sheet(int i) {
    const bool old = classic(); return picture(1220 + i, old ? "abk" : "helv", 1, 0, 0, QL_SHEET[i].w * 8.f, QL_SHEET[i].h * 8.f, 1, 1, [=] { return [=](BcCanvas& c) {
        const QlSheet& S = QL_SHEET[i]; const char* const f = old ? "abk" : "helv-bold"; const BcFace* F = face(f); if (!F) return; const float size = S.cap * 8 / cl_cap(f) * 1000, full = .643f; float room = 0, takes = 0;
        for (int k = 0; k < S.n; k++) if (S.g[k].code >= 'A' && S.g[k].code <= 'Z') { room += S.g[k].adv * 8.f; if (auto g = F->g.find(S.g[k].code); g != F->g.end()) takes += g->second.adv * size / F->em; }
        const float all = std::min(full, room / std::max(1.f, takes));
        for (int k = 0; k < S.n; k++) { const QlGlyph& g = S.g[k]; const bool has = g.code < 256 && F->g.count(g.code); BcFont t = {has ? f : "poppins-700", size, all, 0, 0xffffff}; const std::string s(1, (char)g.code); const float most = std::min(g.adv * 8 * .97f + 3, g.w * 8 - 6.f), w = ink_of(t, s); if (w > most) t.aspect *= most / w;
                  // (the modern ones a little bolder: set this narrow they come out thinner than on the score bug)
            c.clip(g.u * 8.f, g.v * 8.f, (g.u + g.w) * 8.f, (g.v + g.h) * 8.f); for (float o : {-1.7f, 1.7f}) c.centre(t, g.u * 8 + g.middle2 * 4.f + (old ? 0 : o), (g.v + g.base) * 8.f, s); } c.clip(); }; });
}
void ql_warm() { static int done = -1; if (done == (int)classic() || s_face.empty()) return; bool all = true; for (int i = 0; i < 4; i++) all &= ql_sheet(i).now; if (all) done = classic(); }      // (before a menu opens, so that its words are right at once)
unsigned ql_letters(uint64_t hash, int& k) { for (int i = 0; i < 4; i++) if (QL_SHEET[i].hash == hash) { const BcTex& t = ql_sheet(i); k = 8; return t.now ? t.id : 0; } return 0; }
uint32_t ql_ink() { return classic() ? 0xffffff : 0x141313; }            // the words on the chosen row
