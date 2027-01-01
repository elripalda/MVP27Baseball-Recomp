// ---------------------------------------------------------------- menu drawing
// Included by frontend.cpp. The launcher and the menu over the game look like the game's own menus: the cover athlete and the big rows of the
// main menu on the first page, then pages over the ballpark at dusk with a title, tabs, rows and what the chosen row does at the right.
// All places and sizes are those of a 1920 x 1080 screen.

enum { V_HUB, V_PAGE, V_SETUP, V_DIV };
static int s_view = V_HUB, s_hub_sel = 0;
static u64 s_view_t = 0, s_sel_t = 0;             // when the page / the chosen row last changed (transitions)
static float s_scroll = 0;                        // the first row shown (animated)
static DstRect s_preview{0, 0, 0, 0};             // where the game picture goes on a preview page (0 size: none)
static float s_preview_k = 0;                     // 0 = the game fills the window, 1 = it sits in the preview card
static bool s_under_mode = false;                 // the UI goes under the game picture (it only shows in the preview card)
static DstRect s_last_preview{0, 0, 0, 0};

static float ease(float k) { k = std::min(1.0f, std::max(0.0f, k)); return 1 - (1 - k) * (1 - k) * (1 - k); }
static std::unordered_map<const void*, float> s_k;          // per-element animation values
static float s_dt = 1;                            // how long the last frame took, in 60ths of a second: the same speed on a slow screen
static float step(float rate) { return 1 - std::pow(1 - rate, s_dt); }
static float glide(const void* key, float target, float rate = 0.3f) {
    auto it = s_k.find(key); if (it == s_k.end()) return s_k[key] = target;
    it->second += (target - it->second) * step(rate); if (std::fabs(target - it->second) < 0.001f) it->second = target;
    return it->second;
}
static int div_now(); static std::string div_name(int d); static void draw_div(float t);
// The board drops in and the sheets slide up once, when the menu opens. From page to page nothing moves: the window as it was fades into the new one (PostParams::page_ghost)
static u64 s_open_t = 0; static float open_s() { return (float)((host_time_ns() - s_open_t) / 1e9); }
static void view_changed() { s_view_t = s_sel_t = host_time_ns(); if (s_anim < .05f) s_open_t = s_view_t; }
static float view_k() { return ease(open_s() / .25f); }
static float page_ghost() { const float k = (float)((host_time_ns() - s_view_t) / 1e9 / .16); return s_view_t == s_open_t || k >= 1 ? 0 : (1 - k) * (1 - k) * (1 + 2 * k); }
static bool over(float x, float y, float w, float h) { return s_mouse_x >= px(x) && s_mouse_x < px(x + w) && s_mouse_y >= py(y) && s_mouse_y < py(y + h); }
static void hit(float x, float y, float w, float h, int kind, int a = 0, int b = 0) { s_hits.push_back({px(x), py(y), px(x + w) - px(x), py(y + h) - py(y), kind, a, b}); }

static std::string value_text(const Item& it) {
    if (it.type == IT_CHOICE || it.type == IT_TOGGLE) { int v = it.get(); return v >= 0 && v < (int)it.options.size() ? it.options[v] : "?"; }
    if (it.type == IT_SLIDER) return std::to_string(it.get()) + it.unit;
    return it.info ? it.info() : "";
}

// ---- keys and buttons: solid white, the sign cut out in ink
enum { H_OK, H_BACK, H_RESET, H_SIDES, H_TABS, H_PAGE };
static const float KEY = 26;                                   // their height in the footer
static float keycap_width(const std::string& k, float h = KEY) { return k[0] == '<' || k[0] == '^' ? h : std::max(h, wide(k, h * .60f, FONT_HEAVY, .4f) + h * .55f); }
static void keycap(float x, float cy, const std::string& k, float a, float h = KEY, u32 c = rgba(248, 245, 233), u32 ink = D_INK) {          // "<" ">" "^" "v": an arrow
    const float w = keycap_width(k, h); s_ui.rect(px(x), py(cy - h / 2), px(x + w) - px(x), py(cy + h / 2) - py(cy - h / 2), with_alpha(c, a), 7 * S * h / KEY);
    const std::string arrows = "<>^v"; const size_t d = k.size() == 1 ? arrows.find(k[0]) : std::string::npos;
    if (d == std::string::npos) { type(x + w / 2, cy, k, h * .60f, with_alpha(ink, a), FONT_HEAVY, 1, .4f); return; }
    char n[8]; snprintf(n, sizeof n, "arr%d", (int)d); const float q = h * .5f;
    shape(n, x + (w - q) / 2, cy - q / 2, q, q, with_alpha(ink, a), [&](UiMask& m) { static const std::vector<float> A[4] = {{.12f, .5f, .8f, .06f, .8f, .94f}, {.88f, .5f, .2f, .06f, .2f, .94f}, {.5f, .12f, .94f, .8f, .06f, .8f}, {.5f, .88f, .94f, .2f, .06f, .2f}}; m.poly(A[d], (float)m.w); });
}
static float hint(float x, float cy, int what, const std::string& label, int nav, float a) {              // returns where the next one starts
    const float x0 = x; const int ic = what == H_OK ? IC_CROSS : what == H_BACK ? g_settings.menu_back ? IC_TRIANGLE : IC_CIRCLE : what == H_RESET ? IC_SQUARE : what == H_PAGE ? IC_TRIANGLE : IC_DPAD_LR;
    if (pics()) { icon(ic, x, cy, KEY, with_alpha(rgba(255, 255, 255), a)); x += icon_width(ic, KEY); }
    else if (what == H_SIDES) { keycap(x, cy, "<", a); keycap(x + KEY + 5, cy, ">", a); x += 2 * KEY + 5; }
    else { const char* k = what == H_OK ? "Enter" : what == H_BACK ? "Esc" : what == H_PAGE ? "R" : "Del"; keycap(x, cy, k, a); x += keycap_width(k); }
    x += 8; x += type(x, cy, label, 22.5f, with_alpha(D_CREAM, a), FONT_BOLD);
    if (nav >= 0) hit(x0 - 8, 1003, x - x0 + 16, 77, HIT_NAV, nav);
    return x + 32;
}
struct Hint { int what; std::string label; int nav; };
// the strip at the bottom: the buttons at the left, close together, confirm first and back second; at the right the logo or the cover athlete's school
static void footer(const std::vector<Hint>& v, float a, bool) {
    const float y = py(1001); s_ui.rect(0, y, (float)s_dw, s_dh - y, with_alpha(D_FOOT, a)); s_ui.rect(0, y, (float)s_dw, std::max(1.0f, std::round(2 * S)), with_alpha(rgba(92, 96, 99), a));
    float x = 86; for (const Hint& h : v) x = hint(x, 1041, h.what, h.label, h.nav, a);
    draw_logo(1834 - logo_width(46), 1018, 46, a);
}

// ---- rows: a line of the sheet, and the painted bar behind the chosen one. The bar glides from row to row
static void bar_plain(float x, float y, float w, float h, float a) { box(x, y, w, 1.5f, with_alpha(C_LINE, .34f * a)); }
static struct { float x = 0, w = 0, y = 0, h = 0, to = 0; u64 seen = 0; } s_bar;
static void bar_red(float x, float y, float w, float h, float a) {
    const u64 now = host_time_ns(); const bool same = s_bar.x == x && s_bar.w == w && now - s_bar.seen < 1500000000ull; if (!same) s_bar = {x, w, y, h, y, 0}; s_bar.to = y; if (s_bar.seen != now) { s_bar.y += (y - s_bar.y) * step(.34f); if (std::fabs(y - s_bar.y) < .4f) s_bar.y = y; } s_bar.seen = now; s_bar.h = h;
    const float p = (float)((sb_ms() - s_gear.press) / 260), k = p >= 0 && p < 1 ? (1 - p) * (1 - p) : 0, d = k > 0 ? 5 * std::sin(std::min(1.f, p * 2) * 3.14159f) : 0, X = x + d, Y = s_bar.y + d * .4f, W = w - 2 * d, H = h - d * .8f;
    sb_nine(SB_SHADOW, X - 10, Y - 6, W + 20, H + 18, 40, a * .55f); if (!sb_nine(SB_FOCUS, X, Y, W, H, 12, a)) box(X, Y, W, H, with_alpha(rgba(132, 31, 62), a));
    const float s = (float)((now - s_sel_t) / 1e9 - .08) / .6f; if (s > 0 && s < 1 && sb_have(SB_GLOW)) { const float gw = 150, gx = X + (W + gw) * s - gw, x0 = std::max(X + 3, gx), x1 = std::min(X + W - 3, gx + gw); if (x1 > x0) sb_part(SB_GLOW, px(x0), py(Y + 2), px(x1) - px(x0), py(Y + H - 2) - py(Y + 2), (x0 - gx) / gw, .35f, (x1 - gx) / gw, .65f, a * .55f * (1 - s)); }
    if (k > 0) box(X + 2, Y + 2, W - 4, H - 4, rgba(255, 255, 255, (u8)(107 * a * k)));
}
static void bar_gold(float x, float y, float w, float h, float a, bool arrow) { bar_red(x + 2, y + 1, w - 4, h - 2, a); if (arrow) chevron(x + w - 34, y + h / 2, 10, 20, 5, with_alpha(C_INK, a)); }
static void panel(float x, float y, float w, float h, float a) { const float k = view_k(); sheet(x + (x + w / 2 > 1000 ? 90 : -90) * (1 - k), y + 46 * (1 - k), w, h, a); }
static void header(const std::string& title, const std::string& sub, float a) {        // the title board, which drops in from above
    const float q = std::min(1.f, open_s() / .42f) - 1, dy = -170 * (1 - (1 + 2.2f * q * q * q + 1.2f * q * q));
    if (!sb_pic(SB_LONG, 223, 45.5f + dy, a)) box(232, 54 + dy, 1564, 114, with_alpha(rgba(45, 58, 54), a));
    type(263, 93 + dy, caps(title), 69, with_alpha(D_CREAM, a), FONT_COLLEGE, 0, .4f, 1000); type(265, 144 + dy, s_launcher ? "LAUNCHER" : s_from == FROM_OPTIONS ? "OPTIONS" : "GAME PAUSED", 28, with_alpha(rgba(224, 223, 213), a), FONT_BOLD, 0, 1.2f); if (!sub.empty()) type(1760, 113 + dy, caps(sub), 35, with_alpha(D_CREAM, a), FONT_BOLD, 2, .3f);
}
// ---- the first page: the logo and the rows of the menu
enum { R_PLAY, R_DIV, R_SETTINGS, R_CONTROLS, R_SAVES, R_MODS, R_DISC, R_ABOUT, R_SHOT, R_QUIT };
struct HubRow { int id; const char* title; std::string caption, fact[3]; };
static std::vector<HubRow> hub_rows() {
    const int d = div_now(); const std::string dn = d < 0 ? "DIVISION I" : caps(div_name(d)), sc = d >= 0 && s_div[d].schools ? std::to_string(s_div[d].schools) + " SCHOOLS" : "COLLEGE"; const HubRow div = {R_DIV, "Division", d < 0 ? "Division I, II and III" : div_name(d), {dn, sc, d >= 0 && s_div[d].conferences ? std::to_string(s_div[d].conferences) + " CONFERENCES" : "BASEBALL"}}; std::vector<HubRow> v;
    if (!s_launcher) { v = {{R_PLAY, "Resume", "Back to the game", {"BACK", "TO", "THE GAME"}}, {R_SETTINGS, "Settings", "Picture, sound and controls", {"PICTURE", "SOUND", "CONTROLS"}}, {R_CONTROLS, "Controls", "Keys and buttons", {"KEYBOARD", "PLAYER 1", "PLAYER 2"}}, {R_SHOT, "Take Screenshot", "Saves the game's picture (F12)", {"THIS PICTURE", "AS A FILE", "F12"}}, {R_QUIT, "Quit Game", "Unsaved progress is lost", {"SAVE FIRST", "THEN", "QUIT"}}}; if (s_divs > 1 && d >= 0) v.insert(v.begin() + 3, div); return v; }
    const bool in = modiso_import_progress().running; const std::string pc = std::to_string((int)(modiso_import_progress().fraction * 100)) + "%";
    v = {{R_PLAY, "Play Ball", s_launch_ok ? "Start the game" : "Choose your game disc first", {s_launch_ok ? dn : "NO DISC YET", s_launch_ok ? sc : "CHOOSE IT", s_launch_ok ? "READY" : "FIRST"}}, {R_SETTINGS, "Settings", "Picture, sound and controls", {"PICTURE", "SOUND", "CONTROLS"}}, {R_SAVES, "Saves", "Your memory card", {"DYNASTIES", "ROSTERS", "PROFILES"}}, {R_MODS, "Mods", in ? (modiso_pack_waits() ? "Preparing College Baseball 27, " : "Importing the mod disc, ") + pc : std::string("What changes the game"), {in ? "IMPORTING" : "MOD DISC", in ? pc : "TEXTURES", in ? "PLEASE WAIT" : "MUSIC"}},
         {R_DISC, "Game Disc", s_launch_ok ? "Checked and ready" : s_launch_iso.empty() ? "Choose your disc image" : "This disc can't be used", {"USA", "SLUS-21582", s_launch_ok ? "CHECKED" : s_launch_iso.empty() ? "NOT CHOSEN" : "CAN'T BE USED"}}, {R_ABOUT, "About", "Version and credits", {"THE GAME", "THE MOD", "CREDITS"}}, {R_QUIT, "Quit", "Close the launcher", {"SEE YOU", "NEXT", "GAME"}}};
    if (s_divs > 0) v.insert(v.begin() + 1, div);
    return v;
}
// EA TRAX: the song that has just begun. A plate that slides in from the lower right edge: the badge in its ring at the left, who plays, what it is and the album, a tab at the end; the same in the
// launcher and in the game's menus
static void trax_card(uint32_t count, const std::string& title, const std::string& artist, const std::string& album, bool may) {
    static uint32_t seen = 0; static u64 since = 0; static std::string T, A, B; const u64 now = host_time_ns(); if (count != seen) { seen = count; if (!count) return; T = title; A = artist; B = album; since = now; }
    if (!since || T.empty() || toast_shown()) return; const double t = (now - since) / 1e9, IN = .46, STAY = 5.4, OUT_ = .34; if (t > STAY + OUT_) { since = 0; return; } static bool out_ = false; if (t < .05) out_ = false; if (!may) { if (!out_) since = now; return; } out_ = true;
    const float q = (float)std::min(1., t / IN) - 1, in = 1 + q * q * q, out = t > STAY ? (float)((t - STAY) / OUT_) : 0; const u32 red = rgba(132, 31, 62), dark = rgba(96, 18, 42), paper = rgba(241, 235, 220), ink = rgba(22, 22, 18), grey = rgba(79, 84, 79);
    const float H = 116, D = 132, TAB = 30, w = std::clamp(std::max({wide(A, 38, FONT_HEAVY), wide(T, 28, FONT_BOLD), wide(B, 25, FONT_BOLD)}) + D + 74, 470.f, 820.f), x = 1920 - TAB - 26 - w + (w + 110) * (1 - in + out * out), y = 946 - H, cy = y + H / 2, cx = x + D / 2;
    auto r = [&](float X, float Y, float W, float HH, u32 c, float rad) { s_ui.rect(px(X), py(Y), px(X + W) - px(X), py(Y + HH) - py(Y), c, rad * S); };
    s_ui.shadow(px(x + 46), py(y + 8), px(x + w + TAB - 14) - px(x + 46), py(y + H + 2) - py(y + 8), 10 * S, 26 * S, rgba(0, 0, 0, 150)); s_ui.shadow(px(cx - D / 2 + 4), py(cy - D / 2 + 8), px(cx + D / 2 - 4) - px(cx - D / 2 + 4), py(cy + D / 2) - py(cy - D / 2 + 8), D / 2 * S, 24 * S, rgba(0, 0, 0, 150)); r(x + w - 14, cy - 40, TAB + 14, 80, dark, 7); r(x + w - 14, cy - 37, TAB + 11, 74, red, 6);      // its shadow, the tab
    r(cx - 20, y, w - D / 2 + 20, H, red, 8); r(cx - 20, y + 10, w - D / 2 + 13, H - 20, paper, 4); for (int i = 0; i < 24; i++) box(x + w - 220 + i * 9, y + 10, 9, H - 20, rgba(30, 27, 25, (u8)(i * 1.5f)));      // the plate
    r(cx - D / 2, cy - D / 2, D, D, dark, D / 2); r(cx - D / 2 + 4, cy - D / 2 + 4, D - 8, D - 8, red, D / 2 - 4); r(cx - D / 2 + 13, cy - D / 2 + 13, D - 26, D - 26, rgba(214, 197, 169), D / 2 - 13); r(cx - D / 2 + 17, cy - D / 2 + 17, D - 34, D - 34, D_INK, D / 2 - 17);
    { const float d = D - 40; if (sb_have(SB_LOGO)) sb_part(SB_LOGO, px(cx - d / 2), py(cy - d / 2), px(cx + d / 2) - px(cx - d / 2), py(cy + d / 2) - py(cy - d / 2), 0, 0, 203.f / 735, 1, 1); else draw_logo(cx - logo_width(26) / 2, cy - 13, 26, 1); }
    static const char* const L[4] = {"T", "R", "A", "X"}; for (int i = 0; i < 4; i++) type(x + w + TAB / 2 - 1, cy - 25 + 17 * i, L[i], 18, D_CREAM, FONT_HEAVY, 1);
    const float X = x + D + 12, room = w - D - 40; type(X, y + 31, A, 38, ink, FONT_HEAVY, 0, 0, room); type(X, y + 61, T, 28, ink, FONT_BOLD, 0, 0, room); type(X, y + 89, B, 25, grey, FONT_BOLD, 0, 0, room);
}
static void trax_launcher() { std::string t, a, f; const uint32_t n = menu_music_song(t, a, f); trax_card(n, t, a, f, true); }
static void trax_game() { PlayerSong s; const u32 n = player_news(s); extern bool gs_in_menus(); trax_card(n, s.title, s.artist, s.album, gs_in_menus()); }
static void clay_menu(const std::string& head, float a) { const float q = std::min(1.f, open_s() / .42f) - 1, b = 1 + 2.2f * q * q * q + 1.2f * q * q, y = -130 * (1 - b); if (!sb_pic(SB_SHORT, 174, 211 + y, a)) box(184, 222 + y, 606, 94, with_alpha(rgba(45, 58, 54), a)); type(210, 268 + y, head, 62, with_alpha(D_CREAM, a), FONT_COLLEGE, 0, 0, 550); }
static void draw_hub(float t) {
    const float a = t * view_k(); const std::vector<HubRow> v = hub_rows(); const int n = (int)v.size(); s_hub_sel = std::min(std::max(0, s_hub_sel), n - 1);
    clay_menu(s_launcher ? "LAUNCHER" : "GAME PAUSED", t); const float k = ease(open_s() / .4f), rh = n > 7 ? 66 : 72, x = 196, w = 582, y0 = 340 + 300 * (1 - k); sheet(x, y0 - 2, w, rh * n + 4, t);
    for (int i = 0; i < n; i++) { const float y = y0 + rh * i; if (i & 1) box(x, y, w, rh, with_alpha(C_LINE, .06f * t)); if (i) bar_plain(x, y, w, rh, a); } box(x + 66, y0 - 2, 2, rh * n + 4, with_alpha(C_LINE, .34f * t)); bar_gold(x, y0 + rh * s_hub_sel, w, rh, a, true);
    for (int i = 0; i < n; i++) {
        const float y = y0 + rh * i; const bool sel = i == s_hub_sel && std::fabs(s_bar.y - (y + 1)) < rh * .5f; const float e = ease((open_s() - .12f - .03f * i) / .3f); char num[4]; snprintf(num, sizeof num, "%02d", i + 1);
        type(x + 33, y + rh / 2, num, 37, with_alpha(sel ? C_INK : C_GREY, a * e), FONT_BOLD, 1); type(x + 83 - 40 * (1 - e), y + rh / 2, caps(v[i].title), 46, with_alpha(sel ? C_INK : C_CREAM, a * e), FONT_HEAVY); hit(x, y, w, rh, HIT_HUB, i);
    }
    if (const ModIsoProgress g = modiso_import_progress(); s_launcher && g.running) { const float bw = 486;      // the mod is being put together: how far it is
        type(196, 893, modiso_pack_waits() ? "PREPARING COLLEGE BASEBALL 27" : "IMPORTING THE MOD DISC", 27, with_alpha(D_CREAM, t), FONT_HEAVY); type(x + bw, 893, std::to_string((int)(g.fraction * 100)) + "%", 27, with_alpha(D_CREAM, t), FONT_HEAVY, 2);
        s_ui.rect(px(x), py(912), px(x + bw) - px(x), py(921) - py(912), rgba(20, 24, 22, (u8)(150 * t)), 4 * S); s_ui.rect(px(x), py(912), px(x + std::max(9.f, bw * g.fraction)) - px(x), py(921) - py(912), with_alpha(D_CREAM, t), 4 * S);
    }
    type(196, 958, "VERSION " + caps(game_version()), 25, with_alpha(D_CREAM, t), FONT_COLLEGE);
    footer({{H_OK, "Select", 4}, {H_BACK, s_launcher ? "Quit" : "Resume", 5}}, t, true);
}

// ---- a page: title, tabs (settings), the rows at the left, what the chosen one does at the right
static float draw_reticle_card(float a);
static const int ROWS = 10; static float PY0 = 214;      // where the two sheets begin: lower on the settings, which have tabs
static const float LX = 236, LW = 1040, RX = 1316, RW = 480, RH = 71, PH = ROWS * RH + 4, SLOT = 330;      // the two sheets, a row, the box with a value
static int s_top = 0;                                                       // the first row shown
static void keep_in_view(int sel, int n) { if (sel < s_top) s_top = sel; if (sel >= s_top + ROWS) s_top = sel - ROWS + 1; s_top = std::max(0, std::min(s_top, n - ROWS)); }
static std::string key_name(int sc) {
    switch (sc) { case SDL_SCANCODE_RETURN: return "Enter"; case SDL_SCANCODE_LEFT: return "<"; case SDL_SCANCODE_RIGHT: return ">"; case SDL_SCANCODE_UP: return "^"; case SDL_SCANCODE_DOWN: return "v";
                  case SDL_SCANCODE_LSHIFT: return "L Shift"; case SDL_SCANCODE_RSHIFT: return "R Shift"; case SDL_SCANCODE_LCTRL: return "L Ctrl"; case SDL_SCANCODE_RCTRL: return "R Ctrl"; case SDL_SCANCODE_LALT: return "L Alt"; case SDL_SCANCODE_RALT: return "R Alt"; }
    if (sc >= 501 && sc <= 505) return "Mouse " + std::to_string(sc - 500);
    std::string s = SDL_GetScancodeName((SDL_Scancode)sc); if (s.rfind("Keypad ", 0) == 0) s = "Num " + s.substr(7);
    return s.empty() ? "Key " + std::to_string(sc) : s;
}
std::string key_label_of(int sc) {                       // as short as it goes, for a key's picture
    switch (sc) { case SDL_SCANCODE_BACKSPACE: return "Back"; case SDL_SCANCODE_DELETE: return "Del"; case SDL_SCANCODE_INSERT: return "Ins"; case SDL_SCANCODE_PAGEUP: return "PgUp"; case SDL_SCANCODE_PAGEDOWN: return "PgDn"; case SDL_SCANCODE_CAPSLOCK: return "Caps"; case SDL_SCANCODE_ESCAPE: return "Esc"; case SDL_SCANCODE_LSHIFT: return "Shift"; case SDL_SCANCODE_LCTRL: return "Ctrl"; case SDL_SCANCODE_LALT: return "Alt"; }
    return key_name(sc);
}
static int pad_icon(int b) { static const signed char k[] = {IC_CROSS, IC_CIRCLE, IC_SQUARE, IC_TRIANGLE, IC_CREATE, -1, IC_OPTIONS, IC_L3, IC_R3, IC_L1, IC_R1, IC_UP, IC_DOWN, IC_LEFT, IC_RIGHT}; return b == 100 ? IC_L2 : b == 101 ? IC_R2 : b >= 0 && b < 15 ? k[b] : -1; }
static std::string pad_name(int b) { return b == 5 ? "PS" : b == 15 ? "Mute" : b == 20 ? "Touchpad" : b >= 16 && b < 20 ? "Paddle " + std::to_string(b - 15) : "Button " + std::to_string(b); }
static void draw_bind(const Item& it, int i, float y, bool sel, float a) {
    const Control& c = kControls[it.bind]; const float cy = y + RH / 2; float x = LX + 34;
    if (c.icon >= 0) { const float h = 40, w = icon_width(c.icon, h); icon(c.icon, x + 30 - w / 2, cy, h, with_alpha(sel ? C_INK : C_CREAM, a)); }
    type(x + 84, cy, control_name(it.bind), 36, with_alpha(sel ? C_INK : C_CREAM, a), FONT_HEAVY);
    for (int col = 0; col < 2; col++) {
        if (col && it.bind >= BIND_PADS) continue;
        const float w = 230, sx = LX + LW - 20 - w - (1 - col) * (w + 16); const bool on = sel && col == s_bind_col;
        box(sx, y + 11, w, RH - 22, with_alpha(on ? C_INK : sel ? rgba(30, 10, 18, 70) : rgba(30, 27, 25, 28), a)); if (on) s_ui.outline(px(sx), py(y + 11), px(sx + w) - px(sx), py(y + RH - 11) - py(y + 11), with_alpha(C_CREAM, a), 0, std::max(1.0f, std::round(2 * S)));
        const u32 k = with_alpha(sel && !on ? C_INK : C_CREAM, a), ink = with_alpha(sel && !on ? rgba(132, 31, 62) : C_INK, a);
        if (!col) { const std::string n = key_name(g_settings.key[it.bind]); keycap(sx + (w - keycap_width(n, 40)) / 2, cy, n, a, 40, k, ink); }
        else if (const int b = g_settings.pad[it.bind]; pad_icon(b) >= 0) icon(pad_icon(b), sx + (w - icon_width(pad_icon(b), 40)) / 2, cy, 40, k);
        else keycap(sx + (w - keycap_width(pad_name(b), 40)) / 2, cy, pad_name(b), a, 40, k, ink);
        hit(sx, y, w, RH, HIT_BIND, i, col);
    }
}
// a button as it is shown at the moment, also as a key; and a row of them ("L2 + CIRCLE / SQUARE"), its right end at x
static float any_width(int ic, float h) { return pad_pic_aspect(ic) * h; }
static void any_icon(int ic, float x, float cy, float h, u32 c) { char n[32]; snprintf(n, sizeof n, "any%d_%u", ic, pad_pics_serial()); const float w = any_width(ic, h); s_ui.shape(n, px(x), py(cy - h / 2), (int)std::ceil(w * S) + 1, (int)std::ceil(h * S) + 1, c, [&](UiMask& m) { pad_pic(m, ic, .5f, .5f, w * S, h * S); }); }
static int ic_named(const std::string& s) { static const std::map<std::string, int> t = {{"CROSS", IC_CROSS}, {"CIRCLE", IC_CIRCLE}, {"SQUARE", IC_SQUARE}, {"TRIANGLE", IC_TRIANGLE}, {"L1", IC_L1}, {"R1", IC_R1}, {"L2", IC_L2}, {"R2", IC_R2}, {"L3", IC_L3}, {"R3", IC_R3}, {"LSTICK", IC_LSTICK}, {"RSTICK", IC_RSTICK}, {"LSTICK_U", IC_LSTICK_U}, {"LSTICK_D", IC_LSTICK_D}, {"RSTICK_U", IC_RSTICK_U}, {"RSTICK_D", IC_RSTICK_D}, {"RSTICK_L", IC_RSTICK_L}, {"RSTICK_R", IC_RSTICK_R}, {"DPAD", IC_DPAD}, {"CREATE", IC_CREATE}}; auto i = t.find(s); return i == t.end() ? -1 : i->second; }
static void draw_keys(const std::string& s, float x, float cy, float h, u32 c) {
    std::vector<std::string> w; for (size_t p = 0; p < s.size();) { size_t e = s.find(' ', p); if (e == std::string::npos) e = s.size(); w.push_back(s.substr(p, e - p)); p = e + 1; }
    for (size_t i = w.size(); i-- > 0;) { if (w[i] == "/") { x -= 10; continue; } if (w[i] == "+") { x -= 30; type(x + 15, cy, "+", 34, c, FONT_HEAVY, 1); continue; } const int ic = ic_named(w[i]); if (ic < 0) continue; const float d = ic == IC_L1 || ic == IC_R1 ? h * .72f : ic >= IC_RSTICK_U && ic <= IC_LSTICK_R || ic == IC_LSTICK || ic == IC_RSTICK || ic == IC_DPAD ? h * 1.16f : h, q = pics() ? d : h; x -= any_width(ic, q); any_icon(ic, x, cy, q, c); }
}
static void draw_item(const Item& it, int i, float y, bool sel, float a) {
    if (it.keys == "-") { box(LX + 4, y + 2, LW - 14, RH - 4, with_alpha(D_PINE, a)); type(LX + 28, y + RH / 2, caps(it.label), 34, with_alpha(D_CREAM, a), FONT_HEAVY); return; }
    const float cy = y + RH / 2, right = LX + LW - 24; const bool live = !it.on || it.on();
    if (sel) bar_gold(LX, y, LW, RH - 1, a, it.type == IT_BUTTON);
    if (it.type != IT_INFO || it.look) hit(LX, y, LW, RH, HIT_ROW, i);
    if (it.type == IT_BIND) { draw_bind(it, i, y, sel, a); return; }
    const float d = live ? a : .42f * a; const u32 c = with_alpha(sel ? C_INK : it.type == IT_INFO && !it.look ? C_GREY : C_CREAM, d);
    const float room = it.type == IT_BUTTON ? LW - 180 : it.type == IT_INFO ? it.keys.empty() ? 330 : 470 : LW - SLOT - 150; const float w = type(LX + 28, cy, caps(it.label), 36, c, FONT_HEAVY, 0, 0, room);
    if (it.restart) { const float tw = wide("NEEDS RESTART", 15, FONT_LABEL, .6f) + 20, x = LX + 28 + w + 18; box(x, cy - 14, tw, 28, with_alpha(sel ? C_INK : D_PINE, a)); type(x + 10, cy, "NEEDS RESTART", 15, with_alpha(sel ? C_GOLD : D_CREAM, a), FONT_LABEL, 0, .6f); }
    if (it.type == IT_BUTTON) { if (it.info) type(right - (sel ? 126 : 10), cy, it.info(), 32, c, FONT_SEMI, 2); return; }
    if (it.type == IT_INFO && !it.keys.empty()) { draw_keys(it.keys, right - 6, cy, 40, c); return; }
    if (it.type == IT_INFO) { type(right - 10, cy, it.info(), 31, with_alpha(sel ? C_INK : it.look ? C_GREY : C_CREAM, a), FONT_SEMI, 2, 0, LW - 420); return; }
    // the value in its box, an arrow at each side
    const float bx = right - 44 - SLOT, bh = RH - 24, by = y + 12; const int v = it.get();
    box(bx, by, SLOT, bh, with_alpha(sel ? C_INK : rgba(30, 27, 25, 22), a));
    if (it.type == IT_SLIDER) { box(bx + 14, by + bh - 12, SLOT - 28, 5, with_alpha(rgba(30, 27, 25, 60), a)); const float f = (float)(v - it.lo) / (it.hi - it.lo); if (f > 0) box(bx + 14, by + bh - 12, (SLOT - 28) * f, 5, with_alpha(C_GOLD, d)); }
    type(bx + SLOT / 2, it.type == IT_SLIDER ? cy - 5 : cy, value_text(it), 33, with_alpha(sel ? C_GOLD : C_CREAM, d), FONT_SEMI, 1, 0, SLOT - 24);
    const bool less = it.type != IT_SLIDER || v > it.lo, more = it.type != IT_SLIDER || v < it.hi; const u32 ar = sel ? C_INK : C_GREY;
    chevron(bx - 25, cy, 11, 22, 5, with_alpha(ar, less ? d : .25f * d), true); chevron(bx + SLOT + 25, cy, 11, 22, 5, with_alpha(ar, more ? d : .25f * d));
    hit(bx - 50, y, 50, RH, HIT_LESS, i); hit(bx + SLOT, y, 50, RH, HIT_MORE, i); if (it.type == IT_SLIDER) hit(bx, y, SLOT, RH, HIT_SLIDER, i); else hit(bx, y, SLOT, RH, HIT_MORE, i);
}
static void scrollbar(float x, float y, float h, float first, int shown, int n, float a) { if (n > shown) { box(x, y, 6, h, with_alpha(rgba(30, 27, 25, 50), a)); box(x, y + h * first / n, 6, h * shown / n, with_alpha(C_GOLD, a)); } }
static void draw_about(float x, float y, float w, float a) {
    static const char* const lines[][2] = {
        {"The Game", "MVP 07 NCAA Baseball, \xC2\xA9 2007 Electronic Arts Inc. It runs from your own disc. A fan project, not made or endorsed by EA, ESPN, the NCAA or any school."},
        {"Recompilation", "MVP 2005 recomp by alexsharkey32-cyber. File formats from MVP Workshop by LtCheeseburger. PS2Recomp by ran-j as a reference."},
        {"Lettering", "Barlow Condensed, Poppins, Graduate, JetBrains Mono, Jost and Anton (Open Font License), TeX Gyre Heros (GUST)."},
        {"Icons", "PS5 and Xbox Series Button Icons and Controls by Zacksly and glove by Delapouite, both CC BY 3.0."},
        {"Libraries", "SDL 2 by Sam Lantinga (zlib), pl_mpeg by Dominic Szablewski (MIT)."}};
    const float lw = logo_width(92); plank(RX, PY0, RW, 128, a); draw_logo(x + (w - lw) / 2, y - 14, 92, a); y += 116;
    for (auto& l : lines) { type(x, y, caps(l[0]), 17, with_alpha(C_GOLD, a), FONT_LABEL, 0, .8f); y += 16; y += block(x, y, w, l[1], 22, 25, with_alpha(C_CREAM, .92f * a), FONT_SEMI) + 20; }
}
static void draw_page(float t) {
    const Page& pg = s_pages[s_page]; const float k = view_k(), a = t * k; const int n = (int)pg.items.size(); const bool set = pg.kind == 0; PY0 = set ? 264 : 214;
    header(set ? "Settings" : pg.name, pg.subtitle, set ? t : a);
    if (set) {                                                             // the tabs, L1 and R1 at their ends
        const float TW = 1560, TY = 188, TH = 48; plank(LX, TY, TW, TH, t); box(LX, TY + TH - 1.5f, TW, 1.5f, with_alpha(rgba(20, 24, 22), t));
        const float iw = 80, tw = (TW - 2 * iw); int c = 0, at = 0; for (const Page& p : s_pages) if (p.kind == 0) c++;
        for (int side = 0; side < 2; side++) {
            const float x = side ? LX + TW - iw : LX; if (pics()) { const int ic = side ? IC_R1 : IC_L1; icon(ic, x + (iw - icon_width(ic, 26)) / 2, TY + TH / 2, 26, with_alpha(D_CREAM, t)); } else keycap(x + (iw - 30) / 2, TY + TH / 2, side ? "W" : "Q", t, 30);
            hit(x, TY, iw, TH, HIT_NAV, side ? 6 : 7); }
        static float gx = -1; for (int i = 0; i < (int)s_pages.size(); i++) if (!s_pages[i].kind) { if (i == s_page) { const float to = LX + iw + tw * at / c; gx = gx < 0 || std::fabs(gx - to) < .5f ? to : gx + (to - gx) * step(.3f); if (!sb_nine(SB_FOCUS, gx + 3, TY + 4, tw / c - 6, TH - 8, 12, t)) box(gx, TY, tw / c, TH, with_alpha(rgba(132, 31, 62), t)); } at++; } at = 0;
        for (int i = 0; i < (int)s_pages.size(); i++) {
            if (s_pages[i].kind) continue;
            const float x = LX + iw + tw * at / c, w = tw / c; const bool cur = i == s_page, hov = over(x, TY, w, TH);
            type(x + w / 2, TY + TH / 2, caps(s_pages[i].name), 29, with_alpha(cur || hov ? D_CREAM : rgba(190, 188, 174), t), FONT_BOLD, 1, .3f); hit(x, TY, w, TH, HIT_TAB, i); at++;
        }
    }
    panel(LX, PY0, LW, PH, a); panel(RX, PY0, RW, PH, a);
    keep_in_view(s_sel, n); if (s_top == s_sel && s_sel > 0 && pg.items[s_sel - 1].keys == "-") s_top--;      // (the heading above the first line of a part stays in sight)
    s_scroll += (s_top - s_scroll) * step(.35f); if (std::fabs(s_top - s_scroll) < .02f) s_scroll = (float)s_top;
    const float off = s_scroll - std::floor(s_scroll); const int first = (int)std::floor(s_scroll);
    for (int i = first; i < n && i < first + ROWS + (off > 0); i++) {
        const float y = PY0 + 2 + (i - s_scroll) * RH, e = i == first ? 1 - off : i == first + ROWS ? off : 1;                      // (a row that comes or goes fades)
        if (i > first && y > PY0) bar_plain(LX, y, LW, RH, a);
        if (y > PY0 - RH * .6f && y < PY0 + PH - RH * .4f) draw_item(pg.items[i], i, std::max(PY0 + 2, std::min(PY0 + PH - RH, y)), i == s_sel, a * e * e);
    }
    scrollbar(LX + LW - 8, PY0, PH, s_scroll, ROWS, n, a);
    // the right panel: the picture, and what the chosen row does
    const bool reticle = set && pg.name == "Controls" && g_settings.hit_style == 1 && s_sel < n && pg.items[s_sel].group == 1;      // its own card (frontend_pci.inc)
    const float ix = RX + 30, iw = RW - 60; float y = PY0 + 30; s_preview = {0, 0, 0, 0}; if (reticle) y = draw_reticle_card(a);
    if (pg.preview) {
        const float ph = RW * 9 / 16; s_preview = {(int)px(RX), (int)py(PY0 + 2), (int)(px(RX + RW) - px(RX)), (int)(py(PY0 + 2 + ph) - py(PY0 + 2))}; s_last_preview = s_preview; box(RX, PY0 + 2, RW, ph, with_alpha(C_BLACK, a)); y = PY0 + ph + 36;
    }
    if (pg.kind == 3) draw_about(ix, y, iw, a);
    else if (s_sel < n) {
        const Item& it = pg.items[s_sel]; const float rise = (1 - ease((float)((host_time_ns() - s_sel_t) / 1e9 / .2))) * 8, b = a * (1 - rise / 8);
        if (!pg.preview && !reticle) { plank(RX, PY0, RW, 58, a); type(ix - 10, PY0 + 29, caps(it.label), 36, with_alpha(D_CREAM, b), FONT_HEAVY, 0, 0, iw + 20); y = PY0 + 84 + rise; } else { type(ix, y + 6 + rise, caps(it.label), 36, with_alpha(C_GOLD, b), FONT_HEAVY, 0, 0, iw); y += 36 + rise; }
        y += block(ix, y, iw, it.help, 28, 35, with_alpha(C_CREAM, .94f * b), FONT_SEMI) + 14;
        if (it.on && !it.on()) type(ix, y + 14, it.locked ? "LOCKED DURING A GAME" : "HAS NO EFFECT RIGHT NOW", 17, with_alpha(C_GOLD, b), FONT_LABEL, 0, .6f); else if (it.restart) type(ix, y + 14, "RESTART THE GAME TO SEE IT", 17, with_alpha(C_GOLD, b), FONT_LABEL, 0, .6f);
    }
    if (pg.kind == 0 && pg.name == "Controls" && !reticle) {
        const float by = PY0 + PH - 118; box(ix, by, iw, 1, with_alpha(C_LINE, .3f * a)); type(ix, by + 30, "MENU", 17, with_alpha(C_GOLD, a), FONT_LABEL, 0, .8f); type(ix + iw, by + 30, icon_set() == PIC_XBOX ? "F1 or Menu + D-Pad Right" : "F1 or Options + Touchpad", 28, with_alpha(C_CREAM, a), FONT_SEMI, 2);
        type(ix, by + 78, "SCREENSHOT", 17, with_alpha(C_GOLD, a), FONT_LABEL, 0, .8f); type(ix + iw, by + 78, "F12", 28, with_alpha(C_CREAM, a), FONT_SEMI, 2);
    }
    std::vector<Hint> h; const Item* it = s_sel < n ? &pg.items[s_sel] : nullptr;
    if (it && it->type != IT_INFO && it->type != IT_SLIDER) h.push_back({H_OK, it->type == IT_BUTTON ? "Select" : "Change", 4});
    h.push_back({H_BACK, "Back", 5}); if (it && !it->fixed && it->type != IT_INFO && it->type != IT_BUTTON) h.push_back({H_RESET, "Default", 8});
    if (it && (it->type == IT_BIND || it->type == IT_SLIDER)) h.push_back({H_SIDES, it->type == IT_BIND ? "Key or Button" : "Change", -1});
    if (set && pg.name != "System" && !(pics() && g_settings.menu_back)) h.push_back({H_PAGE, "Reset Page", 9});
    footer(h, t, false);
    if (pg.preview) {                                                      // over the picture: its frame
        if (s_under_mode) s_ui.mark_under();
        const std::string l = s_launcher ? "PREVIEW" : "LIVE PREVIEW"; const float w = wide(l, 15, FONT_LABEL, .8f) + 24, by = PY0 + 2 + RW * 9 / 16 - 32; box(RX, by, w, 32, with_alpha(D_PINE, a)); type(RX + 12, by + 16, l, 15, with_alpha(D_CREAM, a), FONT_LABEL, 0, .8f);
    }
}

// ---- a question over the page
struct Dialog { bool open = false; std::string title, text; std::vector<std::string> rows; int sel = 0; std::function<void(int)> done; };
static Dialog s_dlg;
static void ask(const std::string& title, const std::string& text, std::vector<std::string> rows, int sel, std::function<void(int)> done) { s_dlg = {true, title, text, std::move(rows), sel, std::move(done)}; s_sel_t = host_time_ns(); }
static int s_bind = -1; static u64 s_bind_t = 0;              // the control that waits for its new key or button, since when
static const double BIND_WAIT = 8;
static void draw_dialog(float t) {
    if (!s_dlg.open && s_bind < 0) return;
    s_hits.clear(); s_ui.rect(0, 0, (float)s_dw, (float)s_dh, with_alpha(rgba(6, 5, 4), .62f * t));
    const bool b = s_bind >= 0; const std::string title = b ? control_name(s_bind) : s_dlg.title, text = b ? s_bind_col ? "Press the button on your controller, or wait to keep the one it has." : "Press the key on your keyboard, or a mouse button." : s_dlg.text;
    const float w = 860, x = 530, th = 38.0f * ui_wrap(text, (w - 80) * S, 30 * S, FONT_SEMI).size(), rows = b ? 0 : (float)s_dlg.rows.size() * RH, h = 128 + th + (b ? 84 : 28 + rows), y = std::round((1001 - h) / 2);
    sheet(x, y, w, h, t); plank(x, y, w, 76, t); type(x + 34, y + 38, caps(title), 46, with_alpha(D_CREAM, t), FONT_COLLEGE, 0, 0, w - 68); block(x + 40, y + 102, w - 80, text, 30, 38, with_alpha(C_CREAM, t), FONT_SEMI);
    if (b) {
        const float left = (float)std::max(0.0, 1 - (host_time_ns() - s_bind_t) / 1e9 / BIND_WAIT); box(x + 40, y + h - 56, w - 80, 6, with_alpha(C_SLATE, t)); if (left > 0) box(x + 40, y + h - 56, (w - 80) * left, 6, with_alpha(C_GOLD, t));
        keycap(86, 1041, "Esc", t); type(86 + keycap_width("Esc") + 8, 1041, "Cancel", 22.5f, with_alpha(D_CREAM, t), FONT_BOLD); hit(78, 1003, 150, 77, HIT_NAV, 5); return;                 // (only Esc: every button of the controller counts here)
    }
    for (int i = 0; i < (int)s_dlg.rows.size(); i++) {
        const float ry = y + h - rows + i * RH; const bool sel = i == s_dlg.sel; if (sel) bar_gold(x, ry, w, RH - 1, t, true); else bar_plain(x, ry, w, RH, t);
        type(x + 40, ry + RH / 2, caps(s_dlg.rows[i]), 38, with_alpha(sel ? C_INK : C_CREAM, t), FONT_HEAVY); hit(x, ry, w, RH, HIT_DIALOG, i);
    }
    footer({{H_OK, "Select", 4}, {H_BACK, "Back", 5}}, t, false);
}

static void draw_setup(float t);
static void draw_menu(int dw, int dh) {
    page_begin(dw, dh); s_hits.clear(); static u64 last = 0; const u64 now = host_time_ns(); s_dt = std::min(60.0f, (float)((now - last) / 1e9 * 60)); last = now;
    const float t = s_anim; const bool pv = s_view == V_PAGE && s_pages[s_page].preview;
    s_preview_k = pv ? 1.0f : 0.0f; if (!s_open_t) s_open_t = s_view_t = now; if (s_launcher) for (int i : {SB_FIELD, SB_LONG, SB_STRIP, SB_PINE}) sb_have(i);      // (read ahead: the pages behind the first one)
    s_under_mode = s_launcher || pv;                                       // else the UI is drawn over the game
    const bool front = s_view == V_HUB || s_view == V_DIV; gear_step(s_gear.page < 0 ? 0 : s_gear.page); const float in = ease(open_s() / .5f);
    if (s_under_mode) { const float b = s_launcher ? 1.0f : t; if (front) stage_front(b, in, true); else stage_field(b, view_k()); }
    else if (s_view == V_DIV) stage_front(t, 1, true);                      // over the game's main menu: the same picture again
    else if (front) { s_ui.rect(0, 0, (float)dw, (float)dh, with_alpha(rgba(6, 5, 4), .45f * t)); stage_front(t, in, false); }      // over the game
    else stage_field(t, view_k());
    s_preview = {0, 0, 0, 0};
    if (s_view == V_HUB) draw_hub(t); else if (s_view == V_DIV) draw_div(t); else if (s_view == V_SETUP) draw_setup(t); else draw_page(t);
    if (s_under_mode && !s_ui.under) s_ui.mark_under();
    draw_dialog(t); if (s_launcher) trax_launcher(); draw_toast(976);
    if (s_launcher && t < 1) s_ui.rect(0, 0, (float)dw, (float)dh, rgba(0, 0, 0, (u8)(255 * (1 - t))));   // fade from / to black
}
