// ---------------------------------------------------------------- lists of schools: a logo in every line, and beside the list more about the chosen one (part of scorebook.inc, mark 199: what it is stands in its width, the line in its height)
// All that is told comes from the game's own list (sb_cells.cpp)
enum { LIST_LOGO, LIST_MOVE, LIST_PANEL, LIST_MINE, LIST_LEAD, LIST_NINE }; static float s_line_y[40]; static uint64_t s_line_at[40];
static void sb_logo_at(int slot, int id, float cx, float cy, float w, float h, float a, float kx, float ky) {      // a school's logo, as large as fits into w x h
    if (id <= 0) return; const BcTex& T = picture(slot, "l" + std::to_string(id), 2, 0, 0, 2 * w, 2 * h, kx, ky, [&] { return [=](BcCanvas& c) { put_logo(c, logo_of(id), w, h, 2 * w, 2 * h, 1); }; }); if (T.id && T.now) piece(T, sb_snap(cx - w / 2, kx), sb_snap(cy - h / 2, ky), kx, ky, a); else s_late = true;
}
static int sb_line_chosen() {                                      // the line the red bar stands on
    int best = -1; float d0 = 16; for (int i = 0; i < 12; i++) if (s_sbar[i].there) for (int k = 0; k < 40; k++) if (s_line_at[k] && s_sb_frame - s_line_at[k] <= 12) { const float d = std::fabs((s_sbar[i].ty0 + s_sbar[i].ty1) / 2 - s_line_y[k]); if (d < d0) d0 = d, best = k; } return best;
}
static int sb_number(const std::string& s) { int n = 0; for (char c : s) { if (c < '0' || c > '9') return 0; n = n * 10 + c - '0'; } return s.empty() || s.size() > 3 ? 0 : n; }
static void sb_leader(float x, float y, float a, float kx, float ky) {      // the statistics' leaders: the chosen man, his place and all his numbers of this list
    const int k = sb_line_chosen(); if (k < 0) return; const std::string who = sb_cell(1, k), rank = sb_cell(0, k); if (who.empty()) return; const float w = 460, h = 618, top = 214; std::string key = who + "|" + rank; std::vector<std::pair<std::string, std::string>> v;
    for (int i = 2; i < 9; i++) { const std::string n = upper(sb_cell(i, 0)), t = sb_cell(i, k); if (!n.empty() && !t.empty()) v.push_back({n, t}), key += "|" + n + " " + t; }
    { const u32 keep = s_hint_rgb; s_hint_rgb = 0x2b3f38; sb_school(false, {x, y + 42, w, top - 42}, a, kx, ky); s_hint_rgb = keep; }      // (wood without a frame of its own)
    const BcTex& T = picture(1112, key, 2, 0, 0, 2 * w, 2 * h, kx, ky, [&] { return [=](BcCanvas& c) {
        static const BcFont H = {"poppins-800", 55, 1, 8, 0xf8f5e9}, B = {"college", 250, 1, 0, 0xffc627}, N = {"college", 84, 1.04f, 4, 0xf8f5e9}, L = {"poppins-700", 46, 1, 30, 0x4f544f}, V = {"poppins-800", 66, 1, 0, 0x9f1730};
        c.left(H, 28, 61, "PLAYER"); const std::string W = upper(who); const size_t s = W.find(' '); float nx = 60; if (!rank.empty()) { const BcFont R = fit(B, rank, 250); c.left(R, 40, 350, rank); nx = 40 + ink_of(R, rank) + 50; }
        const float room = 2 * w - nx - 40; if (s == std::string::npos) c.left(fit(N, W, room), nx, 294, W); else { c.left(fit(N, W.substr(0, s), room), nx, 232, W.substr(0, s)); c.left(fit(N, W.substr(s + 1), room), nx, 340, W.substr(s + 1)); }
        const float rh = v.empty() ? 1 : (2 * h - 2 * top) / v.size(); for (size_t i = 0; i < v.size(); i++) { const float m = 2 * top + rh * (i + .5f); if (i) c.rect(28, m - rh / 2 - 1.5f, 2 * w - 56, 3, 0x1e1b19, .22f); c.left(L, 40, m + 16, v[i].first); right(c, V, 2 * w - 40, m + 23, v[i].second); }
    }; }); if (T.id) piece(T, x, y, kx, ky, a); else s_late = true;
}
// the page with batting order, defensive alignment and pitching rotation, between its two lists: the men at their places on a field; of the starters, how much they have left
static void sb_nine_men(float x, float y, float a, float kx, float ky) {
    const std::vector<SbMan> v = sb_lineup(); const float w = 520, h = 398; if (v.empty()) { sb_board(SB_PAPER, {x, y, w, h}, a, kx, ky); return; }
    int at = -1; for (int i = 0; i < 12; i++) if (s_sbar[i].there && s_sbar[i].x < 700) at = (int)std::floor(((s_sbar[i].ty0 + s_sbar[i].ty1) / 2 - y - 42) / ((h - 42) / 7)); const std::string who = at >= 0 && at < 7 ? sb_cell(1, at) : ""; std::string key = who; for (auto& m : v) key += "|" + m.pos + " " + m.name + " " + m.rest;
    if (v[0].pos == "SP") {                                       // a line for each starter: his name, and a bar as long as what he has left
        sb_board(SB_PAPER, {x, y, w, h}, a, kx, ky); sb_board(SB_STRIP, {x, y, w, 42}, a, kx, ky);
        const BcTex& T = picture(1113, "r" + key, 2, 0, 0, 2 * w, 2 * h, kx, ky, [&] { return [=](BcCanvas& c) {
            static const BcFont H = {"poppins-800", 50, 1, 8, 0xf8f5e9}, N = {"barlow-800", 56, 1, 6, 0x161612}, L = {"poppins-700", 38, 1, 20, 0x4f544f}, V = {"poppins-800", 66, 1, 0, 0x161612}; c.centre(H, w, 60, "STAMINA LEFT"); const float rh = std::min(142.f, (2 * h - 92) / v.size());
            for (size_t i = 0; i < v.size(); i++) {
                const float t = 88 + rh * i, m = t + rh / 2; const int p = std::min(100, std::atoi(v[i].rest.c_str())); if (i) c.rect(28, t - 1.5f, 2 * w - 56, 3, 0x1e1b19, .22f); if (v[i].name == who) c.rect(0, t + 2, 12, rh - 4, 0x9f1730);
                c.left(fit(N, v[i].name, 560), 40, m - 8, v[i].name); if (!v[i].hand.empty()) right(c, L, 760, m - 10, v[i].hand == "L" ? "LHP" : v[i].hand == "R" ? "RHP" : v[i].hand); right(c, V, 2 * w - 36, m + 24, v[i].rest);
                c.round(40, m + 14, 720, 26, 13, 0xcfc8b6); if (p > 3) c.round(40, m + 14, 7.2f * p, 26, 13, p >= 80 ? 0x2e6b41 : p >= 50 ? 0xc98a12 : 0x9f1730);
            }
        }; }); if (T.id) piece(T, x, y, kx, ky, a); else s_late = true; return;
    }
    sb_board(SB_PAPER, {x, y, w, h}, a, kx, ky); sb_board(SB_STRIP, {x, y, w, 42}, a, kx, ky); { const float fw = 2 * w, fh = 2 * (h - 42); const BcTex& F = picture(1115, "nine", 2, 0, 0, fw, fh, kx, ky, [&] { return [=](BcCanvas& c) { sb_field_art(c, fw, fh); }; }); if (F.id) piece(F, x, y + 42, kx, ky, a); else { sb_flat(0x25382f, {x, y + 42, w, h - 42}, a); s_late = true; } }      // (on the strip the game writes against which pitchers)
    static const struct { const char* pos; float x, y; } S[] = {{"CF", 260, 76}, {"LF", 88, 118}, {"RF", 432, 118}, {"SS", 166, 188}, {"2B", 354, 188}, {"3B", 84, 266}, {"1B", 436, 266}, {"P", 260, 266}, {"C", 260, 360}, {"DH", 436, 360}};
    bool order = v.size() > 3 && !(v[0].pos == "1B" && v[1].pos == "2B" && v[2].pos == "3B");      // (in the order they bat)
    const BcTex& T = picture(1114, "f" + key, 2, 0, 0, 2 * w, 2 * h, kx, ky, [&] { return [=](BcCanvas& c) {
        static const BcFont P = {"poppins-800", 32, 1, 20, 0xffc627}, N = {"barlow-800", 45, 1, 4, 0xf8f5e9};
        for (size_t i = 0; i < v.size(); i++) for (auto& s : S) if (v[i].pos == s.pos) { const bool me = v[i].name == who; const float W = 304, H = 92, X = 2 * s.x - W / 2, Y = 2 * s.y - H / 2; c.round(X - 4, Y - 4, W + 8, H + 8, 14, me ? 0xf8f5e9 : 0xf1ebdc, me ? 1 : .55f); c.round(X, Y, W, H, 10, me ? 0x9f1730 : 0x1d2b26); c.centre(P, 2 * s.x, Y + 35, order ? v[i].pos + "   NO. " + std::to_string(i + 1) : v[i].pos); c.centre(fit(N, v[i].name, W - 24), 2 * s.x, Y + 78, v[i].name); }
    }; }); if (T.id) piece(T, x, y, kx, ky, a); else s_late = true;
}
static void sb_list(int what, int line, float x, float y, float a, float kx, float ky) {      // x, y: the middle (of a panel: its upper left corner)
    SbSchool S; if (what == LIST_LOGO && line < 40) s_line_y[line] = y, s_line_at[line] = s_sb_frame; if (what == LIST_LOGO || what == LIST_MINE || what == LIST_MOVE) { line = sb_row(line); if (line < 0) return; }      // (from here on: the line of the whole list)
    if (what == LIST_LOGO) { if (sb_school_of(sb_cell(1, line), S)) sb_logo_at(1030 + line, S.id, x, y, 74, 37, a, kx, ky); return; }
    if (what == LIST_MINE) { if (sb_school_of(sb_cell(1, line), S) && S.id == sb_dyn().id) sb_flat(0xd3101f, {x - 3, y - 15, 6, 30}, a); return; }
    if (what == LIST_MOVE) {                                       // up or down since last week
        const int now = sb_number(sb_cell(0, line)), was = sb_number(sb_cell(3, line)); if (!now || !was || now == was) return; const bool up = now < was; const std::string n = std::to_string(std::abs(now - was));
        const BcTex& T = picture(1070 + line, (up ? "u" : "d") + n, 2, 0, 0, 130, 64, kx, ky, [&] { return [=](BcCanvas& c) { static const BcFont F = {"barlow-800", 48, 1, 4, 0}; BcFont f = F; f.rgb = up ? 0x2e6b41 : 0x9f1730; c.poly(up ? std::vector<float>{8, 46, 26, 16, 44, 46} : std::vector<float>{8, 18, 44, 18, 26, 48}, f.rgb); c.left(f, 56, 49, n); }; }); if (T.id) piece(T, x - 13, y - 16, kx, ky, a); return;
    }
    if (what == LIST_NINE) { sb_nine_men(x, y, a, kx, ky); return; }
    if (what == LIST_LEAD) { sb_leader(x, y, a, kx, ky); return; }
    if (what != LIST_PANEL) return; int k = sb_row(sb_line_chosen()); for (int n = 0; n < 3 && k >= 0 && !sb_school_of(sb_cell(1, k), S); n++) k++;      // (on a heading, "Last Four In": the first school below it)
    if (std::getenv("MVP_CELLS")) { std::fprintf(stderr, "[panel] line %d, frame %llu, first line %.0f at %llu, bars", k, (unsigned long long)s_sb_frame, s_line_y[0], (unsigned long long)s_line_at[0]); for (int i = 0; i < 12; i++) if (s_sbar[i].there) std::fprintf(stderr, " %d: %.0f %.0f-%.0f", i, s_sbar[i].x, s_sbar[i].ty0, s_sbar[i].ty1); std::fprintf(stderr, "\n"); } if (k < 0 || !sb_school_of(sb_cell(1, k), S)) return; const float w = 460;
    { extern bool gs_team_colors(int, u32&, u32&); u32 c1 = 0x3a4440, c2 = 0; gs_team_colors(S.id, c1, c2); const u32 keep = s_hint_rgb; s_hint_rgb = c1; sb_school(false, {x, y + 42, w, 250}, a, kx, ky); s_hint_rgb = keep; } sb_logo_at(1110, S.id, x + w / 2, y + 42 + 125, 380, 200, a, kx, ky);
    const std::string rank = sb_cell(0, k), rec = sb_cell(2, k), wk = sb_cell(3, k), h3 = upper(sb_cell(3, -1)), h4 = upper(sb_cell(4, -1)), name = upper(S.name), conf = upper(S.conf);
    const BcTex& T = picture(1111, "p" + name + "|" + rank + "|" + rec + "|" + wk + "|" + h3 + "|" + h4 + conf, 2, 0, 0, 2 * w, 1040, kx, ky, [&] { return [=](BcCanvas& c) {
        static const BcFont H = {"poppins-800", 55, 1, 8, 0xf8f5e9}, HR = {"barlow-700", 58, 1, 7, 0xf8f5e9}, N = {"college", 92, 1.04f, 4, 0x161612}, L = {"poppins-700", 43, 1, 30, 0x4f544f}, V = {"poppins-800", 104, 1, 0, 0x9f1730};
        c.left(H, 28, 61, rank.empty() ? "SCHOOL" : "NO. " + rank); right(c, fit(HR, conf, 560), 2 * w - 28, 61, conf); c.centre(fit(N, name, 2 * w - 60), w, 690, name); c.rect(60, 740, 2 * w - 120, 3, 0x1e1b19, .34f);
        if (!rec.empty()) { c.centre(fit(L, h3.empty() ? "RECORD" : h3, w - 40), w / 2, 822, h3.empty() ? "RECORD" : h3); c.centre(fit(V, rec, w - 40), w / 2, 946, rec); } if (!wk.empty()) { c.centre(fit(L, h4.empty() ? "LAST WEEK" : h4, w - 40), w * 1.5f, 822, h4.empty() ? "LAST WEEK" : h4); c.centre(fit(V, wk, w - 40), w * 1.5f, 946, wk); } c.rect(w - 1.5f, 770, 3, 200, 0x1e1b19, .34f);
    }; }); if (T.id) piece(T, x, y, kx, ky, a); else s_late = true;
}
