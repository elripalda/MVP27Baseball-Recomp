// ---------------------------------------------------------------- the divisions
// Included by frontend.cpp. A mod's disc can hold the game once for each division (mod_iso.cpp). They are chosen on a page of their own that looks like the
// main menu, with the same picture, logo and sheet, from the launcher and from the game's main menu (Create). In the game the program starts again with the other
// division: the new one opens its window where this one is, both show the title picture, and it goes to the main menu by itself.

static const char* const kRoman[3] = {"I", "II", "III"};
static void div_load() { const ModIsoInfo m = modiso_state(); s_divs = m.installed && m.problem.empty() ? std::max(1, std::min(3, m.divisions)) : 0; for (int d = 0; d < 3; d++) s_div[d] = d < s_divs ? modiso_info(d + 1) : ModIsoInfo(); extern std::atomic<int> g_div_sign; g_div_sign = g_settings.mod_iso ? s_divs : 0; }
static int div_now() { return s_divs && g_settings.mod_iso ? std::min(s_divs, std::max(1, g_settings.division)) - 1 : -1; }
static std::string div_name(int d) { return std::string("Division ") + kRoman[d]; }

// a few schools of each, from the pictures the import made (the first division's are the ones of the menus)
static const char* const kDivLogos[3] = {"1 32 117 122 116 44", "7 38 54 302 78 129", "416 343 380 44 108 133"}; enum { IMG_DIV = 4 };
static bool div_logos(int d, float x, float y, float w, float h, float a) {
    static std::future<std::vector<u32>> job[3]; static int state[3] = {}, jw[3], jh[3]; const int W = (int)std::lround(w * S), H = (int)std::lround(h * S); if (W < 8 || H < 8) return false;
    if (state[d] == 1 && job[d].wait_for(std::chrono::seconds(0)) == std::future_status::ready) { const std::vector<u32> p = job[d].get(); s_pres->set_ui_image(IMG_DIV + d, p.data(), jw[d], jh[d]); state[d] = 2; }
    if (state[d] == 0 || state[d] == 2 && (jw[d] != W || jh[d] != H)) {
        jw[d] = W; jh[d] = H; state[d] = 1;
        job[d] = std::async(std::launch::async, [d, W, H] {
            std::vector<float> o((size_t)W * H * 4); const std::string own = d ? "mods/mvp27-d" + std::to_string(d + 1) + "/textures/teams/" : "mods/mvp27/textures/teams/"; std::istringstream in(kDivLogos[d]); int id, n = 0;
            while (in >> id) {
                char f[24]; snprintf(f, sizeof f, "logo%03d.png", id); Pic p; std::string base; std::error_code ec; if (!d) for (const ModFolder& mf : mod_folders(false)) { const std::string q = mf.path; if (!modiso_folder(q) && file_exists(q + "/textures/teams/" + f)) base = q + "/textures/teams/" + f; }
                if (!(!d && !base.empty() && png_load(base, p.px, p.w, p.h)) && !png_load(own + f, p.px, p.w, p.h)) continue;
                int x0 = p.w, x1 = 0, y0 = p.h, y1 = 0; for (int y = 0; y < p.h; y++) for (int x = 0; x < p.w; x++) if (p.px[(size_t)y * p.w + x] >> 24 > 40) x0 = std::min(x0, x), x1 = std::max(x1, x + 1), y0 = std::min(y0, y), y1 = std::max(y1, y + 1);
                if (x1 <= x0) continue;
                // the wide and the tall ones cover about the same area
                const float cw = W / 6.0f, lw = (float)(x1 - x0), lh = (float)(y1 - y0), k = std::min({cw * .80f / lw, H * .96f / lh, std::sqrt(cw * H * .50f / (lw * lh))}), ox = cw * n + (cw - lw * k) / 2, oy = (H - lh * k) / 2; n++;
                for (int y = std::max(0, (int)oy); y < H && y < oy + lh * k; y++) for (int x = std::max(0, (int)ox); x < W && x < ox + lw * k; x++) {        // (each pixel is the mean of those it covers)
                    const float u0 = x0 + (x - ox) / k, v0 = y0 + (y - oy) / k, u1 = u0 + 1 / k, v1 = v0 + 1 / k; float s[4] = {}, sum = 0;
                    for (int j = std::max(y0, (int)v0); j < y1 && j < v1; j++) for (int i = std::max(x0, (int)u0); i < x1 && i < u1; i++) { const u32 c = p.px[(size_t)j * p.w + i]; const float q = (c >> 24) / 255.f; for (int m = 0; m < 3; m++) s[m] += (c >> 8 * m & 255) * q; s[3] += q; sum++; }
                    if (sum > 0 && s[3] > 0) { float* z = &o[((size_t)y * W + x) * 4]; for (int m = 0; m < 3; m++) z[m] = s[m] / s[3]; z[3] = s[3] / sum; }
                }
            }
            std::vector<u32> r((size_t)W * H); for (size_t i = 0; i < r.size(); i++) r[i] = (u32)(o[i * 4] + .5f) | (u32)(o[i * 4 + 1] + .5f) << 8 | (u32)(o[i * 4 + 2] + .5f) << 16 | (u32)(o[i * 4 + 3] * 255 + .5f) << 24;
            return r; });
    }
    if (state[d] != 2) return false;
    s_ui.image(IMG_DIV + d, (float)(int)px(x), (float)(int)py(y), (float)W, (float)H, 0, 0, 1, 1, with_alpha(0xffffffffu, a)); return true;
}
static void draw_div(float t) {
    const float a = t * view_k(); const int now = div_now(); static const float RH3 = 116; clay_menu("DIVISION", t); const float k = ease(open_s() / .4f), x = 196, w = 582, y0 = 340 + 300 * (1 - k), foot = 122; sheet(x, y0 - 2, w, RH3 * 3 + 4 + foot, t);
    for (int i = 1; i < 4; i++) bar_plain(x, y0 + RH3 * i, w, RH3, a); bar_gold(x, y0 + RH3 * s_div_sel, w, RH3, a, true);
    for (int i = 0; i < 3; i++) {
        const float y = y0 + RH3 * i; const bool sel = i == s_div_sel && std::fabs(s_bar.y - (y + 1)) < RH3 * .5f, have = i < s_divs; const u32 ink = with_alpha(sel ? C_INK : have ? C_CREAM : C_GREY, a);
        const float tw = type(x + 28, y + 44, caps(div_name(i)), 50, ink, FONT_COLLEGE);
        if (i == now) { const char* const l = s_launcher ? "SELECTED" : "PLAYING"; const float cw = wide(l, 16, FONT_LABEL, .6f) + 22, cx = x + 28 + tw + 20; box(cx, y + 29, cw, 30, with_alpha(sel ? C_INK : D_PINE, a)); type(cx + 11, y + 44, l, 16, with_alpha(sel ? C_GOLD : D_CREAM, a), FONT_LABEL, 0, .6f); }
        const std::string s = have ? std::to_string(s_div[i].schools) + " SCHOOLS   /   " + std::to_string(s_div[i].conferences) + " CONFERENCES" : "NOT ADDED YET";
        type(x + 30, y + 85, s, 26, with_alpha(sel ? C_INK : C_GREY, a), FONT_BOLD, 0, .6f); hit(x, y, w, RH3, HIT_DIV, i);
    }
    const float y = y0 + RH3 * 3, rise = (1 - ease((float)((host_time_ns() - s_sel_t) / 1e9 / .25))), b = a * (1 - rise);
    if (s_div_sel < s_divs) div_logos(s_div_sel, x + 10 + rise * 14, y + 18, w - 20, 88, b); else type(x + w / 2, y + foot / 2, "COMES WITH COLLEGE BASEBALL 27 V1.0", 26, with_alpha(C_GREY, a), FONT_BOLD, 1, .4f);
    footer({{H_OK, s_div_sel >= s_divs ? s_launcher ? "Add" : "How to Add It" : s_launcher ? "Select" : s_div_sel == now ? "Main Menu" : "Switch", 4}, {H_BACK, "Back", 5}}, t, true);
}
static void div_open() { div_load(); s_div_sel = std::max(0, div_now()); s_view = V_DIV; view_changed(); }
static void div_switch(int d);
static void div_back() { if (s_launcher || !s_div_opens) go_hub(); else s_action = ACT_RESUME; }
static void div_choose(int d) {
    if (d >= s_divs) {
        if (s_launcher) ask(div_name(d), "It comes with College Baseball 27 V1.0. Choose that disc image: all three divisions are added, and your saves stay. It takes a few minutes.", {"Choose Disc Image", "Not Now"}, 0, [](int i) { if (!i) { open_page_kind(2); s_action = ACT_MODDISC_IMPORT; } });
        else ask(div_name(d), "It comes with College Baseball 27 V1.0. Close the game, then in the launcher: Mods, Import Mod Disc. All three divisions are added, and your saves stay.", {"OK"}, 0, nullptr);
        return;
    }
    if (s_launcher) { g_settings.division = d + 1; g_settings.mod_iso = true; settings_changed(); go_hub(); toast(div_name(d) + " is ready. Play Ball"); return; }
    if (d == div_now()) { div_back(); return; }
    extern bool gs_main_menu(); if (s_div_opens || gs_main_menu()) { div_switch(d); return; }
    ask("Switch to " + div_name(d), "The game goes back to the main menu. Progress you have not saved is lost.", {"Switch", "Keep Playing"}, 1, [d](int i) { if (!i) div_switch(d); });
}
static void div_nav(int key) {
    if (key == 2 || key == 7) key = 0; else if (key == 3 || key == 6) key = 1;
    if (key == 0 || key == 1) { s_div_sel = (s_div_sel + (key ? 1 : 2)) % 3; s_sel_t = host_time_ns(); } else if (key == 4) div_choose(s_div_sel); else if (key == 5) div_back();
}

// ---- in the game's main menu Create alone opens the page with the divisions. Nothing there says so: the choice has a line of its own in the launcher, and in the settings during the game
static bool div_chip_wanted() { extern bool gs_main_menu(); return s_divs > 1 && g_settings.mod_iso && gs_main_menu(); }

// ---- the program starts again with another division
static bool s_quick = std::getenv("MVP_QUICK") != nullptr; static u64 s_quick_t = 0; bool g_quick = s_quick;           // this one was started by another: straight on to the main menu
static const char* const kHandover = "switching";                                                                     // the file is there until the new window is
bool program_again(const std::vector<std::string>& args, const std::vector<std::pair<std::string, std::string>>& env);        // paths.cpp
static void div_switch(int d) {
    g_settings.division = d + 1; g_settings.mod_iso = true; s_dirty_t = std::max<u64>(1, s_dirty_t); settings_keep(true);
    int wx = 0, wy = 0, ww = 0, wh = 0; SDL_GetWindowPosition(s_win, &wx, &wy); SDL_GetWindowSize(s_win, &ww, &wh); char at[64]; snprintf(at, sizeof at, "%d,%d,%d,%d", wx, wy, ww, wh);
    snd_audio_pause(true); if (FILE* f = fopen(kHandover, "wb")) fclose(f);
    if (!program_again(g_cfg.iso_path.empty() || g_cfg.iso_path == g_settings.iso ? std::vector<std::string>{"--play"} : std::vector<std::string>{"--play", "--iso", g_cfg.iso_path}, {{"MVP_QUICK", "1"}, {"MVP_WINPOS", at}})) { std::remove(kHandover); toast("Close the game and start it again to play " + div_name(d)); s_action = ACT_RESUME; snd_audio_pause(false); return; }
    // the title picture with the turning ring, until the new window is there
    const u64 began = host_time_ns(); s_menu = false; s_quick = true; s_quick_t = began; s_boot_t = began; s_boot_fade = true; s_cover_t = 0; g_quick = true;
    while (host_time_ns() - began < 30000000000ull) {
        SDL_Event e; while (SDL_PollEvent(&e)) if (e.type == SDL_QUIT) host_end("window closed");
        present(false); if (host_time_ns() - began > 400000000ull && !file_exists(kHandover)) { SDL_Delay(120); break; }
        SDL_Delay(8);
    }
    settings_keep(true); std::remove(kHandover); host_end("another division");
}
// the new one: every frame until the main menu is there. True: the title picture stays. (At the usual pace: the game reads from the disc between its pictures, faster ones would only leave it less time)
static bool quick_boot() {
    if (!s_quick) return false;
    extern bool gs_main_menu(); extern bool g_title_is; const u64 now = host_time_ns(); if (!s_quick_t) s_quick_t = now; static u64 there = 0, title = 0;
    if (gs_main_menu() && !there) there = now; if (g_title_is && !title) title = now;
    if (there && now - there > 250000000ull || title && now - title > 7000000000ull || now - s_quick_t > 120000000000ull) { s_quick = g_quick = false; g_fast_forward = false; return false; }       // (a question about the saves waits for an answer)
    return true;
}
