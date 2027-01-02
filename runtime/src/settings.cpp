// Settings file (simple key = value lines) and applying settings to the runtime.
#include <atomic>
#include "settings.h"
#include "ee_runtime.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <cmath>
#ifdef MVP_SDL
#include <SDL_keyboard.h>
#include <SDL_scancode.h>
#endif
#include <filesystem>
#include <vector>

Settings g_settings;
u32 g_sim_dt_bits[2] = {0x3c888889u, 0x3d088889u};    // 1/60 s, 1/30 s (see ORI_DT in ee_ops.h)

// Real-time simulation: the game treats one vblank as 1/60 s. Its fixed steps (1/60 s, 1/30 s, see ORI_DT)
// are scaled by 60/R when the vblank rate R is raised, so at 120 or 144 Hz the game runs at normal speed.
// The game's own "dynamic vsync" (2 vblanks per frame when it's slow) keeps working on top of this, which
// is why the step follows the vblank rate and not the measured frame time.
float g_fps_ratio = 1.0f;
u64 g_sim_ticks = 0; int g_skip_steps = 0;
u32 g_dt_site_lo = 0, g_dt_site_hi = 0xffffffffu;
static struct DtRangeInit { DtRangeInit() { if (const char* r = std::getenv("MVP_DT_RANGE")) { g_dt_site_lo = (u32)std::strtoul(r, nullptr, 16);
    const char* d = std::strchr(r, '-'); if (d) g_dt_site_hi = (u32)std::strtoul(d + 1, nullptr, 16); } } } s_dt_range_init;
static inline void set_dt(double scale) {
    g_fps_ratio = (float)(1.0 / scale);
    if (scale == 1.0) { g_sim_dt_bits[0] = 0x3c888889u; g_sim_dt_bits[1] = 0x3d088889u; return; }
    float f1 = (float)(scale / 60.0), f2 = (float)(scale / 30.0);
    std::memcpy(&g_sim_dt_bits[0], &f1, 4); std::memcpy(&g_sim_dt_bits[1], &f2, 4);
}
// Adaptive rate: the game can only catch up about 2 ticks per rendered frame, so a rate the PC can't
// render at would run the game in slow motion. Every second we compare game time with real time and
// step the vblank rate down (never below 60) when the game falls behind, and back up when there's room.
int g_effective_hz = 60;
static int s_cur_hz = 0;
// The game's own clock (0x858af4) goes up by one with every step and more than a hundred places read it as sixtieths of a second: how long a word stays on the screen, when a picture of the pitch meter changes, when
// a menu moves. With shorter steps it ran too fast by as much. It is put back so that it goes at 60 in a second again; some steps then see the same number twice, as they do while the game is paused
static void game_clock(int hz) {
    static const u32 AT = 0x858af4; static u32 last = 0; static double part = 0; u32 v; std::memcpy(&v, g_ram + AT, 4);
    if (hz > 60 && v > last && v - last <= 16) { part += (v - last) * 60.0 / hz; const u32 n = (u32)part; part -= n; v = last + n; std::memcpy(g_ram + AT, &v, 4); } else if (hz <= 60 || v != last) part = 0; last = v;
}
void sim_timing_frame(u64 now) {
    static const bool turbo = std::getenv("MVP_TURBO") != nullptr;   // test runs: keep the classic fixed step
    static u64 w_t = 0, w_ticks = 0, w_frames = 0, frames = 0, hold_until = 0, tried = 0, hold = 8000000000ull;
    int& cur = s_cur_hz;
    extern bool g_fast_forward;
    extern void kernel_set_refresh(int hz); extern std::atomic<bool> g_skipping;
    frames++; static const char* const hz = std::getenv("MVP_HZ"); static int test = hz && *hz != '@' ? std::atoi(hz) : 0;      // MVP_HZ=120: steps as at that rate, however slow the PC is; MVP_HZ=@file: what stands in there, read again and again (tests)
    if (hz && *hz == '@' && frames % 8 == 1) { test = 0; if (FILE* f = std::fopen(hz + 1, "r")) { if (std::fscanf(f, "%d", &test) != 1) test = 0; std::fclose(f); } if (!test) test = 60; }
    game_clock(test ? test : cur); if (test) { if (cur != test) { cur = test; kernel_set_refresh(test); } set_dt(60.0 / test); g_effective_hz = test; return; }
    { static const int n = std::getenv("MVP_STEPS") ? std::atoi(std::getenv("MVP_STEPS")) : 16; g_skip_steps = g_skipping ? n : 0; }
    if (g_skipping) { set_dt(1.0); cur = 0; w_t = 0; g_effective_hz = 60; return; }                 // between two pitches: ordinary steps, but several for each picture (longer ones leave the game's clock ahead of its steps, and it runs three times as fast until it has caught up)
    int limit = settings_fps_limit();
    if (!g_settings.sim_timing || turbo || g_fast_forward || limit <= 0 || limit <= 60) {
        if (cur) { cur = 0; kernel_set_refresh(limit); }
        g_effective_hz = limit > 0 ? limit : 0;
        set_dt(g_settings.sim_timing && !turbo && !g_fast_forward && limit > 0 && limit < 60 ? 60.0 / limit : 1.0);
        w_t = 0;
        return;
    }
    if (!cur || cur > limit) { cur = limit; kernel_set_refresh(cur); set_dt(60.0 / cur); w_t = 0; }
    { extern bool sim_fast(); if (sim_fast()) { w_t = 0; g_effective_hz = cur; return; } }      // (days are simulated: that says nothing about the rate this computer can keep)
    if (!w_t) { w_t = now; w_ticks = g_sim_ticks; w_frames = frames; }
    double el = (now - w_t) / 1e9;
    if (el >= 1.0) {
        double dt = 1.0 / cur;
        double speed = (g_sim_ticks - w_ticks) * dt / el, fps = (frames - w_frames) / el;
        bool ticking = g_sim_ticks != w_ticks;                     // menus don't tick: judge by frame rate there
        int next = cur;
        if ((ticking && speed < 0.93) || (!ticking && fps < cur * 0.85)) {
            next = 60;                                             // (the chosen rate, half of it, a third: what a screen of that rate shows evenly. It was every rate in between, and a PC that could not keep 120 went up and down between 60 and 90 for the whole game)
            for (int k = 2; limit / k >= 60; k++) if (limit / k < cur && limit / k <= fps * 1.05) { next = limit / k; break; }
            if (ticking && now - tried < 20000000000ull) hold = std::min<u64>(hold * 3, 300000000000ull); else if (now - tried > 120000000000ull) hold = 8000000000ull;
            hold_until = now + hold;                               // don't retry higher rates for a while: each time it fails again at once, three times as long
        } else if (now > hold_until && fps > cur * 0.95 && (!ticking || speed > 0.98)) {
            next = limit; for (int k = 2; limit / k >= 60; k++) if (limit / k > cur) next = limit / k; tried = now;
        }
        if (next != cur) { cur = next; kernel_set_refresh(cur); set_dt(60.0 / cur); }
        w_t = now; w_ticks = g_sim_ticks; w_frames = frames;
    }
    g_effective_hz = cur;
}

static std::string s_path_override;
void settings_set_path(const std::string& p) { s_path_override = p; }
std::string settings_path() {
    if (!s_path_override.empty()) return s_path_override;
    if (const char* p = std::getenv("MVP_CONFIG")) return p;
    return "mvp07.ini";
}

// One table drives loading, saving and range checks.
struct Field { const char* key; int* i; bool* b; int lo, hi; };
bool settings_mac_rules();
static std::vector<Field> fields() {
    Settings& s = g_settings;
    std::vector<Field> v = {
        {"resolution", &s.resolution, nullptr, 0, 4}, {"window_size", &s.window_size, nullptr, 0, 3}, {"fullscreen", nullptr, &s.fullscreen, 0, 1}, {"fs_exclusive", nullptr, &s.fs_exclusive, 0, 1}, {"display", &s.display, nullptr, 0, 15},
        {"scale_filter", &s.scale_filter, nullptr, 0, 3},
        {"integer_scale", nullptr, &s.integer_scale, 0, 1}, {"vsync", nullptr, &s.vsync, 0, 1},
        {"renderer", &s.renderer, nullptr, 0, 1}, {"gpu_api", &s.gpu_api, nullptr, 0, 3}, {"tex_filter", &s.tex_filter, nullptr, 0, 1}, {"aniso", &s.aniso, nullptr, 0, 16},
        {"version", &s.version, nullptr, 0, 99}, {"graphics_picked", nullptr, &s.gfx_picked}, {"auto_quality", nullptr, &s.auto_quality}, {"auto_step", &s.auto_step, nullptr, 0, 20}, {"texture_quality", &s.tex_quality, nullptr, 0, 3}, {"shadow_quality", &s.shadow_quality, nullptr, 0, 3}, {"shade_quality", &s.shade_quality, nullptr, 0, 3}, {"field_detail", &s.field_detail, nullptr, 0, 2}, {"crowd", &s.crowd, nullptr, 0, 1}, {"aa", &s.aa, nullptr, 0, 5}, {"sharpen", &s.sharpen, nullptr, 0, 100}, {"gs_threads", &s.gs_threads, nullptr, -1, 16},
        {"tex_enhance", &s.tex_enhance, nullptr, 0, 2}, {"tex_replace", nullptr, &s.tex_replace, 0, 1}, {"tex_dump", nullptr, &s.tex_dump, 0, 1},
        {"brightness", &s.brightness, nullptr, -50, 50}, {"contrast", &s.contrast, nullptr, 50, 150},
        {"saturation", &s.saturation, nullptr, 0, 200}, {"gamma", &s.gamma, nullptr, 50, 200}, {"crt", &s.crt, nullptr, 0, 2}, {"film_look", &s.film_look, nullptr, 0, 6}, {"film_amount", &s.film_amount, nullptr, 0, 100}, {"vignette", &s.vignette, nullptr, 0, 100}, {"grain", &s.grain, nullptr, 0, 100}, {"lamp_glow", &s.flares, nullptr, 0, 200}, {"time_passes", nullptr, &s.time_passes, 0, 1}, {"cloud_shadows", nullptr, &s.cloud_shadows, 0, 1},
        {"fps_limit", &s.fps_limit, nullptr, -1, 1000}, {"sim_timing", &s.sim_timing, nullptr, 0, 1},
        {"draw_thread", nullptr, &s.draw_thread, 0, 1}, {"frameskip", &s.frameskip, nullptr, 0, 4}, {"show_fps", &s.show_fps, nullptr, 0, 2}, {"fps_corner", &s.fps_corner, nullptr, 0, 3}, {"pause_unfocused", nullptr, &s.pause_unfocused, 0, 1},
        {"bokeh", &s.bokeh, nullptr, 0, 3}, {"strike_zone", &s.zone, nullptr, 0, 100},
        {"hit_style", &s.hit_style, nullptr, 0, 1}, {"pci_mode", &s.pci_mode, nullptr, 0, 1}, {"pci_sens", &s.pci_sens, nullptr, 0, 100}, {"pci_sens_x", &s.pci_sens_x, nullptr, 0, 100}, {"pci_sens_y", &s.pci_sens_y, nullptr, 0, 100}, {"pci_dead", &s.pci_dead, nullptr, 0, 40}, {"pci_curve", &s.pci_curve, nullptr, 0, 2}, {"pci_smooth", &s.pci_smooth, nullptr, 0, 100},
        {"pci_anchor", &s.pci_anchor, nullptr, 0, 8}, {"pci_anchor_reset", &s.pci_anchor_reset, nullptr, 0, 3}, {"pci_shape_center", &s.pci_shape_c, nullptr, 0, 9}, {"pci_shape_inner", &s.pci_shape_i, nullptr, 0, 12}, {"pci_shape_outer", &s.pci_shape_o, nullptr, 0, 12}, {"pci_center_size", &s.pci_center_size, nullptr, 50, 200}, {"pci_opacity", &s.pci_opacity, nullptr, 0, 100}, {"pci_line", &s.pci_line, nullptr, 50, 200}, {"pci_fade", &s.pci_fade, nullptr, 0, 100},
        {"pci_color_center", &s.pci_color_c, nullptr, 0, 8}, {"pci_color_inner", &s.pci_color_i, nullptr, 0, 8}, {"pci_color_outer", &s.pci_color_o, nullptr, 0, 8}, {"pci_red", &s.pci_red, nullptr, 0, 255}, {"pci_green", &s.pci_green, nullptr, 0, 255}, {"pci_blue", &s.pci_blue, nullptr, 0, 255},
        {"pci_test", nullptr, &s.pci_test, 0, 1}, {"background_blur", &s.background_blur, nullptr, 0, 2}, {"rosters", &s.rosters, nullptr, 0, 2}, {"commentary", nullptr, &s.commentary, 0, 1}, {"launcher", nullptr, &s.launcher, 0, 1}, {"intro_movies", nullptr, &s.intro_movies, 0, 1}, {"ai", &s.ai, nullptr, 0, 1}, {"team", &s.team, nullptr, -1, 29}, {"quick_look", &s.quick_look, nullptr, 0, 1}, {"menu_music", nullptr, &s.menu_music, 0, 1}, {"menu_size", &s.menu_size, nullptr, 70, 110}, {"menu_back", &s.menu_back, nullptr, 0, 1}, {"scorebug", &s.scorebug, nullptr, 0, 1}, {"swing_feedback", nullptr, &s.swing_feedback, 0, 1}, {"skip_pitch", &s.skip_pitch, nullptr, 0, 1}, {"pad_feel", &s.pad_feel, nullptr, 0, 2}, {"trigger_feel", nullptr, &s.trigger_feel, 0, 1}, {"light_bar", nullptr, &s.light_bar, 0, 1}, {"ticker", &s.ticker, nullptr, 0, 2}, {"camera_back", &s.camera_back, nullptr, 0, 2}, {"lighting", &s.light, nullptr, 0, 4}, {"round", nullptr, &s.round, 0, 1}, {"weather", &s.weather, nullptr, 0, 4}, {"hour", &s.hour, nullptr, 0, 3}, {"theme", nullptr, &s.theme, 0, 1}, {"theme_volume", &s.theme_volume, nullptr, 0, 100}, {"throwing", &s.throwing, nullptr, 0, 1}, {"button_icons", &s.button_icons, nullptr, 0, 3}, {"control_style", &s.control_style, nullptr, 0, 1}, {"lower_input_delay", nullptr, &s.lower_delay, 0, 1}, {"pitching_camera", &s.pitching_camera, nullptr, 0, 2}, {"batting_camera", &s.batting_camera, nullptr, 0, 2}, {"check_updates", nullptr, &s.check_updates, 0, 1}, {"fight_songs", nullptr, &s.fight_songs, 0, 1}, {"uniforms", &s.uniforms, nullptr, 0, 1}, {"stadiums", &s.stadiums, nullptr, 0, 1}, {"portraits", nullptr, &s.portraits, 0, 1}, {"head_shapes", nullptr, &s.head_shapes, 0, 1}, {"sim_league", &s.sim_league, nullptr, 0, 1},
        {"volume", &s.volume, nullptr, 0, 100}, {"mute", nullptr, &s.mute, 0, 1}, {"setup_done", nullptr, &s.setup_done, 0, 1}, {"mod_iso", nullptr, &s.mod_iso, 0, 1}, {"division", &s.division, nullptr, 1, 3},
    };
    if (settings_mac_rules()) v.push_back({"mac_sizes", &s.mac_sizes, nullptr, 0, 9});      // (only in a Mac's file. Other versions pass over a line they do not know)
    static const char* const kKeys[BIND_COUNT] = {"key_cross", "key_circle", "key_square", "key_triangle", "key_l1", "key_r1", "key_l2", "key_r2", "key_l3", "key_r3", "key_up", "key_down", "key_left", "key_right", "key_start", "key_select",
        "key_lstick_up", "key_lstick_down", "key_lstick_left", "key_lstick_right", "key_rstick_up", "key_rstick_down", "key_rstick_left", "key_rstick_right", "key_fast_forward"};
    static const char* const kPads[BIND_PADS] = {"pad_cross", "pad_circle", "pad_square", "pad_triangle", "pad_l1", "pad_r1", "pad_l2", "pad_r2", "pad_l3", "pad_r3", "pad_up", "pad_down", "pad_left", "pad_right", "pad_start", "pad_select"};
    for (int i = 0; i < BIND_COUNT; i++) v.push_back({kKeys[i], &s.key[i], nullptr, 0, 511});
    for (int i = 0; i < BIND_PADS; i++) v.push_back({kPads[i], &s.pad[i], nullptr, 0, 101});
    return v;
}
bool settings_get(const std::string& key, int& value) {
    for (auto& fd : fields()) if (key == fd.key) { value = fd.b ? (int)*fd.b : *fd.i; return true; }
    return false;
}
bool settings_set(const std::string& key, int value) {
    for (auto& fd : fields()) {
        if (key != fd.key) continue;
        if (fd.b) *fd.b = value != 0; else if (value >= fd.lo && value <= fd.hi) *fd.i = value; else return false;
        return true;
    }
    return false;
}
// Keys and controller buttons stand in the file by their names (up to version 6: SDL's numbers), so that a person, or RecompLauncher's page, can read and set them
static bool is_key(const char* k) { return !std::strncmp(k, "key_", 4); }
static bool is_pad(const char* k) { return !std::strncmp(k, "pad_", 4) && std::strcmp(k, "pad_feel"); }
static const struct { const char* n; int v; } kPadNames[] = {{"A", 0}, {"B", 1}, {"X", 2}, {"Y", 3}, {"Back", 4}, {"Guide", 5}, {"Start", 6}, {"LS", 7}, {"RS", 8}, {"LB", 9}, {"RB", 10}, {"D-Pad Up", 11}, {"D-Pad Down", 12}, {"D-Pad Left", 13}, {"D-Pad Right", 14}, {"LT", 100}, {"RT", 101},
    {"Cross", 0}, {"Circle", 1}, {"Square", 2}, {"Triangle", 3}, {"Select", 4}, {"Options", 6}, {"L3", 7}, {"R3", 8}, {"L1", 9}, {"R1", 10}, {"L2", 100}, {"R2", 101}};
static bool same_word(const char* a, const char* b) { for (; *a && *b; a++, b++) if (std::tolower((unsigned char)*a) != std::tolower((unsigned char)*b)) return false; return *a == *b; }
static std::string name_of(bool pad, int v) {
    if (pad) { for (auto& p : kPadNames) if (p.v == v) return p.n; }
#ifdef MVP_SDL
    else if (const char* n = SDL_GetScancodeName((SDL_Scancode)v); n && *n && *n != '#' && *n != ';' && *n != '=') return n;
#endif
    return "Number " + std::to_string(v);
}
static int number_of(bool pad, const char* n) {            // -1: nobody knows it
    int v; if (std::sscanf(n, "Number %d", &v) == 1) return v;
    if (pad) { for (auto& p : kPadNames) if (same_word(p.n, n)) return p.v; return -1; }
#ifdef MVP_SDL
    static const char* const also[][2] = {{"Shift", "Left Shift"}, {"Ctrl", "Left Ctrl"}, {"Alt", "Left Alt"}, {"Enter", "Return"}, {"Esc", "Escape"}, {"Page Up", "PageUp"}, {"Page Down", "PageDown"}, {"Del", "Delete"}, {"Ins", "Insert"}}; for (auto& a : also) if (same_word(a[0], n)) { n = a[1]; break; }
    const int s = (int)SDL_GetScancodeFromName(n); return s > 0 ? s : -1;
#else
    return -1;
#endif
}
static bool as_bool(const char* v) { return !std::strcmp(v, "1") || !std::strcmp(v, "true") || !std::strcmp(v, "on") || !std::strcmp(v, "yes"); }

static int s_step_for[2] = {-1, 0};      // the smoothing and the resolution that auto_step was found out with
bool settings_save(const std::string& path);
bool settings_load(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return false;
    g_settings.version = 0; g_settings.mac_sizes = 0; bool own_picture = false, picked = false;
    auto fs = fields();
    char line[1200];
    while (std::fgets(line, sizeof line, f)) {
        char* eq = std::strchr(line, '=');
        if (!eq || line[0] == '#' || line[0] == ';') continue;
        *eq = 0;
        auto trim = [](char* s) { while (*s == ' ' || *s == '\t') s++; char* e = s + std::strlen(s);
                                  while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\n' || e[-1] == '\r')) *--e = 0; return s; };
        char* k = trim(line); char* v = trim(eq + 1);
        // older files
        if (!std::strcmp(k, "filter")) { int x = std::atoi(v); g_settings.scale_filter = x == 0 ? 0 : x == 2 ? 0 : 3; g_settings.integer_scale = x == 2; continue; }
        if (!std::strcmp(k, "iso")) { g_settings.iso = v; continue; }
        if (!std::strcmp(k, "soundtrack")) { g_settings.soundtrack = v; continue; }
        if (!std::strcmp(k, "league")) { g_settings.league = v; continue; }
        if (!std::strcmp(k, "features_url")) { g_settings.features_url = v; continue; }
        if (!std::strcmp(k, "scanlines")) { if (as_bool(v)) g_settings.crt = 1; continue; }
        own_picture |= !std::strcmp(k, "aa") || !std::strcmp(k, "resolution"); picked |= !std::strcmp(k, "graphics_picked");
        for (auto& fd : fs) {
            if (std::strcmp(k, fd.key)) continue;
            if (fd.b) *fd.b = as_bool(v);
            else if ((is_key(k) || is_pad(k)) && (g_settings.version == 0 || g_settings.version > 6)) { const int x = number_of(is_pad(k), v); if (x >= fd.lo && x <= fd.hi) *fd.i = x; }
            else { int x = std::atoi(v); *fd.i = x < fd.lo || x > fd.hi ? *fd.i : x; }
        }
    }
    std::fclose(f); if (own_picture && !picked) g_settings.gfx_picked = true;      // (a file from before that: the player's own choice stays)
    if (g_settings.version < 2 && g_settings.renderer == 1 && (g_settings.aa == 1 || g_settings.aa == 2)) g_settings.aa = 3;       // what smoothed edges until then also softened the lettering
    if (g_settings.version < 3) { if (g_settings.gpu_api == 3) g_settings.gpu_api = 0; if (g_settings.flares == 100) g_settings.flares = 40; }       // the light, the grass and the materials are drawn by OpenGL only so far; the towers glowed too much
    if (g_settings.version < 5 && g_settings.light == 1) g_settings.light = 4;       // (the natural colours came with it)
    {   // the keys lie as in MVP Baseball 2004 since then; whoever has changed one keeps all of his
        static const int was[BIND_COUNT] = {29, 27, 4, 22, 20, 26, 30, 31, 32, 33, 82, 81, 80, 79, 40, 229, 12, 14, 13, 15, 96, 90, 92, 94, 43}; if (g_settings.version < 6 && !std::memcmp(g_settings.key, was, sizeof was)) { const Settings d; std::memcpy(g_settings.key, d.key, sizeof was); }
    }
    if (g_settings.version < 4) g_settings.pause_unfocused = false;       // (it stopped with every click beside the window)
    bool to_save = false; if (settings_mac_rules() && g_settings.mac_sizes < 1) {      // High and Ultra were far too large for a Mac until Mac Test 4: only their size is changed, and only once. Who chooses it again after that keeps it
        g_settings.mac_sizes = 1; to_save = true; const int r = g_settings.resolution, a = g_settings.aa; const bool ultra = r == 4 && a == 5, high = r == 0 && a == 3;
        if (g_settings.gfx_picked && (ultra || high)) { g_settings.resolution = 2; g_settings.aa = 4; const int st = g_settings.auto_step; g_settings.auto_step = 0; std::fprintf(stderr, "[video] the old %s was too large for a Mac: resolution %d -> 2, aa %d -> 4, auto_step %d -> 0 (once; everything else stays)\n", ultra ? "Ultra" : "High", r, a, st); }      // (not picked yet: resolution 0 and aa 3 are only what an empty file begins with)
    }
    g_settings.version = 8; s_step_for[0] = g_settings.aa; s_step_for[1] = g_settings.resolution;
    if (to_save) settings_save(path); return true;
}

bool g_full_for_now = false;                        // full screen only because of RecompLauncher's Big Picture mode: the file keeps what the player has chosen
bool settings_save(const std::string& path) {
    if (s_step_for[0] >= 0 && (s_step_for[0] != g_settings.aa || s_step_for[1] != g_settings.resolution)) { g_settings.auto_step = 0; s_step_for[0] = g_settings.aa; s_step_for[1] = g_settings.resolution; }
    const std::string part = path + ".part"; FILE* f = std::fopen(part.c_str(), "w");       // (never half a file)
    if (!f) return false; if (!g_settings.fullscreen) g_full_for_now = false;
    std::fprintf(f, "# MVP 27 College Baseball settings (also in the game: F1)\n");
    for (auto& fd : fields()) if (fd.i && (is_key(fd.key) || is_pad(fd.key))) std::fprintf(f, "%s = %s\n", fd.key, name_of(is_pad(fd.key), *fd.i).c_str()); else std::fprintf(f, "%s = %d\n", fd.key, fd.b == &g_settings.fullscreen && g_full_for_now ? 0 : fd.b ? (int)*fd.b : *fd.i);
    if (!g_settings.iso.empty()) std::fprintf(f, "iso = %s\n", g_settings.iso.c_str());
    if (!g_settings.soundtrack.empty()) std::fprintf(f, "soundtrack = %s\n", g_settings.soundtrack.c_str());
    if (!g_settings.league.empty()) std::fprintf(f, "league = %s\n", g_settings.league.c_str());
    if (!g_settings.features_url.empty()) std::fprintf(f, "features_url = %s\n", g_settings.features_url.c_str());
    std::error_code ec; const bool ok = !std::ferror(f); if (std::fclose(f) || !ok) { std::filesystem::remove(part, ec); return false; }
    std::filesystem::rename(part, path, ec); if (ec) { std::filesystem::copy_file(part, path, std::filesystem::copy_options::overwrite_existing, ec); std::error_code e; std::filesystem::remove(part, e); }
    return !ec;
}

double g_display_aspect = 16.0 / 9.0;
int g_display_hz = 60;
float g_ws_aspect = 0, g_ws_xscale = 0;             // tools/recomp/patches.txt: the widescreen projection (0 = EA's 16:9)
float g_ws_ui_scale = 0, g_ws_ui_pad = 0;           // sprite coordinates in EA's normalised HUD space
double settings_aspect() {
    switch (g_settings.aspect) {
    case 0: return 4.0 / 3.0;
    case 1: return 16.0 / 9.0;
    case 2: return 16.0 / 10.0;
    case 3: return 64.0 / 27.0;                     // "21:9" (2560x1080, 3440x1440 is 43:18, close)
    case 4: return 32.0 / 9.0;
    default: return std::max(1.25, std::min(4.0, g_display_aspect));
    }
}
int g_out_lines = 1080;                             // the picture's height in the window
// How finely the game's 512 x 448 picture is drawn: across and down on their own, so that every pixel of a 1080p, 1440p or 4K
// screen gets one of its own (a 16:9 picture needs more across than down)
// The rules of a Mac (quality_step.h, gs_gpu.cpp)
bool settings_mac_rules() {
#if defined(__APPLE__)
    return true;
#else
    static const bool t = std::getenv("MVP_MACSTEP") != nullptr; return t;      // (tests)
#endif
}
bool settings_can_step() { return !g_settings.internal_res; }
// Automatic Quality makes the picture smaller in steps, when the graphics card has to: first what is drawn finer than the window shows, then, rather than miss pictures, as far as the Low preset (1536 x 896)
static bool one_smaller(int& over, int& down, int o0, int d0) { if (over * 3 >= down * 4 && over > o0) over--; else if (down > d0) down--; else if (over > o0) over--; else return false; return true; }
int settings_size(bool gpu, int step, int* across, int* steps) {      // steps: how many of them there are
    static const int L[] = {0, 720, 1080, 1440, 2160};
    int down, over, n_steps = 0;
    if (g_settings.internal_res > 0) down = over = g_settings.internal_res;                   // (tests)
    else {
        const int n = g_settings.resolution ? L[g_settings.resolution] : std::max(448, g_out_lines);
        down = std::max(1, std::min(6, (int)std::ceil(n / 448.0 - 0.1))); over = std::max(1, std::min(8, (int)std::ceil(n * 16 / 9.0 / 512.0 - 0.1)));
    }
    if (gpu && (g_settings.aa == 3 || g_settings.aa == 5) && !g_settings.internal_res) {              // supersampling: drawn up to twice as fine, then averaged. As far as the picture can go (4096 x 2688), but every resolution has its own size: a lower one is less work
        const int n = g_settings.resolution ? L[g_settings.resolution] : std::max(448, g_out_lines); const float by = g_settings.aa == 5 ? 2.5f : n <= 1080 ? 2.f : n <= 1440 ? 1.8f : 1.2f;
        down = std::max(down, std::min(6, (int)std::ceil(n * by / 448 - .4f))); over = std::max(over, std::min(8, (int)std::ceil(n * by * 16 / 9 / 512 - .5f)));
    }
    if (gpu && !g_settings.internal_res) { const int o0 = std::min(over, 3), d0 = std::min(down, 2); int o = over, d = down; while (n_steps < 20 && one_smaller(o, d, o0, d0)) { n_steps++; if (n_steps == step) over = o, down = d; } if (step > n_steps) over = o, down = d; }
    if (!gpu) down = over = std::min(4, down);
    if (across) *across = over; if (steps) *steps = n_steps;
    return down;
}
int settings_internal_res(bool gpu, int* across) { extern int g_res_step; return settings_size(gpu, g_res_step, across, nullptr); }
// How far automatic quality may go, and how many dots the picture has at a step
int settings_last_step() { int o, n; settings_size(true, 0, &o, &n); return n; }
int settings_native_step() {      // the last one that is about as fine as the window shows
    const double h = g_out_lines, w = h * 16 / 9; const int last = settings_last_step(); int n = 0; for (int k = 0, o; k <= last; k++) { const int d = settings_size(true, k, &o, nullptr); if (o * 512 >= w * .93 && d * 448 >= h * .93) n = k; } return n;
}
double settings_dots(int step) { int o; const int d = settings_size(true, step, &o, nullptr); return (double)o * 512 * d * 448; }
int settings_fps_limit() { return g_settings.fps_limit >= 0 ? g_settings.fps_limit : std::max(30, std::min(500, g_display_hz)); }
void settings_apply() {
    extern bool g_opt_widescreen;
    const double a = settings_aspect();
    g_settings.widescreen = a > 1.34;
    // The boot patches initialise this word. The camera and HUD continue
    // reading the live DisplaySettings object after a menu aspect change.
    if (g_ram && g_opt_widescreen != g_settings.widescreen) {
        u32 display = 0;
        std::memcpy(&display, g_ram + 0x0085eb98, sizeof display);
        constexpr u32 flag_offset = 0x208;
        if (display >= 0x100000 && !(display & 3) && display <= EE_RAM_SIZE - flag_offset - 8) {
            const u32 wide = g_settings.widescreen ? 1 : 0;
            std::memcpy(g_ram + display + flag_offset, &wide, sizeof wide);
            std::memcpy(g_ram + display + flag_offset + 4, &wide, sizeof wide);        // +0x20c: 16:9 at the normal size, not 720p
        }
    }
    g_opt_widescreen = g_settings.widescreen;
    const bool ea = std::fabs(a - 16.0 / 9.0) < 0.01;              // EA's own numbers when it is exactly 16:9
    g_ws_aspect = g_settings.widescreen && !ea ? (float)a : 0.0f;
    g_ws_xscale = g_settings.widescreen && !ea ? (float)(a * 0.75) : 0.0f;
    // The source sprites are 4:3. Beyond 16:9 the optional GS-side adjustment
    // handles the remaining width, including HUD primitives outside these helpers.
    g_ws_ui_scale = g_settings.widescreen ? (float)((4.0 / 3.0) / std::min(a, 16.0 / 9.0)) : 0.0f;
    g_ws_ui_pad = g_settings.widescreen ? (1.0f - g_ws_ui_scale) * 0.5f : 0.0f;
    extern float g_hud_k;
    g_hud_k = g_settings.hud_169 && a > 16.0 / 9.0 + 0.01 ? (float)(16.0 / 9.0 / a) : 1.0f;
    extern void kernel_set_refresh(int hz);
    kernel_set_refresh(settings_fps_limit());
    s_cur_hz = 0;                                    // real-time mode re-evaluates from the new limit
}
