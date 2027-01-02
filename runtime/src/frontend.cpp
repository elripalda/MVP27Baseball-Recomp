// Window, input, the pause/settings menu and on-screen overlays. Built with SDL2 when available (-DMVP_SDL),
// otherwise headless. Drawing goes through a Presenter (OpenGL with post effects, or SDL_Renderer).
//
// Keyboard:  arrows = D-pad       Enter = START      Right Shift = SELECT
//            Z = Cross   X = Circle   A = Square   S = Triangle
//            Q = L1   W = R1   1 = L2   2 = R2       I/J/K/L = left stick
//            (these and the controller's buttons can be changed: Settings, Controls)
//            F1 / Esc = menu (pauses)   F2 = FPS counter   F9 = photo mode   F11 = fullscreen   F12 = screenshot
//            Tab (hold) = fast forward
// Gamepads are mapped automatically; Back+Start or the Guide button opens the menu. The mouse works in the menu.
#if defined(__linux__) && !defined(__ANDROID__)
#include <chrono>
#include <future>
#include <sys/wait.h>
#endif
#include "pci_shapes.h"
#include "ee_runtime.h"
#include "gs.h"
#include "pad.h"
#include <map>
#include "pad_time.h"
#include "pace.h"
[[noreturn]] void host_end(const char* why); [[noreturn]] void host_kill(int rc);      // ee_runtime.cpp
static void pics_tick();
#include "settings.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <future>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

bool g_headless = false;

#ifdef MVP_SDL
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include "present.h"
#include "gs_gpu.h"
#include "ui.h"
#include "game_art.h"
#include "menu_music.h"
#include "intro_movie.h"
#include "music_import.h"
#include "paths.h"
#include "save_backup.h"
#include "report_bug.h"
#include "soundtrack.h"
#include "player.h"
#include "pad_feel.h"
#include "photo.h"
#include "mod_iso.h"
#include <ctime>

extern bool g_fast_forward;
extern u64 g_game_frames, g_frames_drawn, g_frames_skipped;
u64 kernel_vblank_count();
size_t gs_replacement_count();

// ---------------------------------------------------------------- state
static SDL_Window* s_win = nullptr;
static Presenter* s_pres = nullptr;
static SDL_GameController* s_pad = nullptr; static SDL_GameController* s_pad2 = nullptr;      // the first two gamepads: player 1 and player 2
static std::vector<u32> s_px;
static int s_game_w = 0, s_game_h = 0;
static u64 s_shown_version = ~0ull;
static u64 s_last_present = 0;
static bool s_cur_fullscreen = false, s_cur_vsync = false, s_cur_excl = false; static int s_cur_display = -1;
static UiBatch s_ui;
static float s_mouse_x = -1, s_mouse_y = -1;         // drawable pixels
static bool s_mouse_down = false;

static std::string s_toast; static u64 s_toast_t = 0;
std::string g_card, g_card_driver;                              // what draws the picture, and its driver (present_gl.cpp)
static std::string card_name() { std::string c = g_card; if (const size_t k = c.find('/'); k != std::string::npos) c.resize(k); return c; }
static bool dlss_file(std::string* version) {                   // NVIDIA's file in the folder dlss5
    static std::string v; static bool have = false; static u64 at = 0; if (const u64 t = host_time_ns(); !at || t - at > 3000000000ull) { at = t; have = false; std::error_code ec; const std::string p = "dlss5/nvngx_dlssnr.dll"; if (std::filesystem::exists(p, ec)) {
#if defined(_WIN32)
        extern bool win_nvidia_file(const std::string&, std::string&); have = win_nvidia_file(p, v);
#endif
    } } if (version) *version = v; return have;
}
static void report_now();                                       // "Report a Bug"
static void toast(const std::string& m) { s_toast = m; s_toast_t = host_time_ns(); }
std::atomic<int> g_tap_run{0};
static std::atomic<const char*> s_message{nullptr}; void ui_message(const char* m) { s_message = m; }      // the same from the game's side (a fixed text)

// test hooks
static const long long s_gui_test = std::getenv("MVP_GUI_TEST") ? std::atoll(std::getenv("MVP_GUI_TEST")) : -1;
static bool s_gui_test_done = false;
static long long s_win_shot_frame = std::getenv("MVP_WIN_SHOT") ? std::atoll(std::getenv("MVP_WIN_SHOT")) : -1;
static std::string s_win_shot_path = std::getenv("MVP_WIN_SHOT") && std::strchr(std::getenv("MVP_WIN_SHOT"), ':') ? std::strchr(std::getenv("MVP_WIN_SHOT"), ':') + 1 : "window.png";

// the look (tools/espn/art.py has the same colours): dark navy panels, gold for the chosen row, maroon as the second accent, cream lettering
// what stands on paper is dark (C_CREAM: its letters), what stands on the chosen bar is cream (C_INK), C_GOLD is the red of the accents. D_...: on painted wood and on the dark
static const u32 C_PANEL = rgba(241, 235, 220), C_GOLD = rgba(159, 23, 48), C_MAROON = rgba(159, 23, 48), C_CREAM = rgba(22, 22, 18), C_INK = rgba(248, 245, 233);
static const u32 C_SLATE = rgba(205, 197, 178), C_GREY = rgba(79, 84, 79), C_LINE = rgba(30, 27, 25), C_BLACK = rgba(4, 9, 14);
static const u32 D_CREAM = rgba(248, 245, 233), D_GOLD = rgba(246, 213, 117), D_INK = rgba(10, 12, 14), D_FOOT = rgba(8, 12, 16), D_PINE = rgba(39, 52, 48);

// ---------------------------------------------------------------- menu model
enum ItemType { IT_CHOICE, IT_TOGGLE, IT_SLIDER, IT_BUTTON, IT_INFO, IT_BIND };
struct Item {
    ItemType type; std::string label, help;
    std::vector<std::string> options;              // IT_CHOICE
    std::function<int()> get; std::function<void(int)> set;
    int lo = 0, hi = 100, step = 5; std::string unit; // IT_SLIDER
    bool restart = false, fixed = false, look = false, locked = false;           // applies at the next start; has no default to go back to; IT_INFO that can be chosen, to read more about it
    std::function<std::string()> info;             // IT_INFO / the text at the right of a button
    std::function<bool()> on;                      // whether the setting has an effect right now (else the row is dim)
    int group = 0;                                 // 1: how one bats (the reticle is shown beside it)
    int bind = 0;                                  // IT_BIND: which control
    std::string keys;                              // IT_INFO: buttons instead of a text (control_style.cpp: control_table); "-": a heading
};
struct Page { std::string name, subtitle; std::vector<Item> items; int kind = 0; bool preview = false; };
// kind 0: a settings page (a tab), then the pages of their own: 1 saves, 2 mods, 3 about; preview: a live picture beside the rows
static std::vector<Page> s_pages;
static bool s_menu = false;
static int s_page = 0, s_sel = 0;                  // selected page / item
static int s_bind_col = 0;                         // controls: 0 the keyboard's column, 1 the controller's
static float s_anim = 0;                           // open animation
static int s_action = -1;
#include "opt_rows.h"
enum { FROM_KEY, FROM_OPTIONS, FROM_PAUSE };
static int s_from = FROM_KEY; static std::string s_from_page;           // where the next menu opens from (frontend_opts.inc), and its page
static int s_native = -1;                                                // a page of the game's own that is wanted: its line in the game's list (0 to 8)
static bool s_native_yes = false;                                        // and the game's question behind it is answered with yes (everything back to its default: asked once, by us)
enum { ACT_REPORT = 100, ACT_DISCORD, ACT_FIELD_KEYS, ACT_RECOMMENDED, ACT_RESUME = 0, ACT_RESET, ACT_SHOT, ACT_QUIT, ACT_RESET_IMAGE, ACT_RESET_KEYS, ACT_IMPORT, ACT_PLAY, ACT_MUSIC_IMPORT, ACT_MUSIC_CLEAR, ACT_DLSS, ACT_GET_UPDATE, ACT_SAVES_COPY, ACT_SAVES_BACK, ACT_OPEN_SAVES, ACT_OPEN_MODS, ACT_OPEN_HOME, ACT_MODDISC_IMPORT, ACT_MODDISC_REMOVE, ACT_RESET_PAGE, ACT_NATIVE = 200 };      // ACT_NATIVE + n: a page of the game's own, by its line in Options
static u64 s_songs_looked = 0; static std::string s_songs_seen = "?";      // Soundtrack/ is looked at every two seconds while the menu is open
static bool s_music_failed = false; static std::string s_music_mode = "?";       // launcher music: no device or nothing to play / what is playing
static std::vector<std::string> soundtrack_options() { std::vector<std::string> v = {"All Soundtracks"}; for (const std::string& n : soundtrack_sets()) v.push_back(n); v.push_back("Fight Songs Only"); return v; }
static int soundtrack_option() { const std::vector<std::string> v = soundtrack_options(); if (g_settings.soundtrack == "-") return (int)v.size() - 1; for (size_t i = 1; i + 1 < v.size(); i++) if (v[i] == g_settings.soundtrack) return (int)i; return 0; }
static std::string soundtrack_state() {
    int d = 0, a = 0; soundtrack_progress(d, a); if (d < a) return "Getting Ready: " + std::to_string(d) + " of " + std::to_string(a); const auto& v = soundtrack_songs(); if (v.empty()) return "No Songs Yet"; double sec = 0; int bad = 0; for (const SoundSong& t : v) { sec += t.seconds; bad += !t.ready; }
    return std::to_string(v.size() - (size_t)bad) + (v.size() - (size_t)bad == 1 ? " Song, " : " Songs, ") + std::to_string((int)(sec / 60 + .5)) + " Min";
}
static void soundtrack_look(bool now = false) {
    const u64 t = host_time_ns(); if (!now && s_songs_looked && t - s_songs_looked < 2000000000ull) return; s_songs_looked = t; soundtrack_scan();
    for (Page& p : s_pages) for (Item& it : p.items) if (it.label == "Soundtrack" && it.type == IT_CHOICE) it.options = soundtrack_options();
}
static u64 s_dirty_t = 0;                          // when a setting last changed: it is written to mvp07.ini a moment later
static void settings_changed() { s_dirty_t = host_time_ns(); }
void frontend_settings_changed() { settings_changed(); }                // from the game's own options page (hle.cpp)
static void settings_keep(bool now) { if (s_dirty_t && (now || host_time_ns() - s_dirty_t > 700000000ull)) { s_dirty_t = 0; settings_save(settings_path()); } }

// launcher state (the menu shown before the game starts)
static bool s_launcher = false;
static std::string s_launch_iso, s_launch_elf, s_launch_msg;
static bool s_launch_ok = false;
static bool s_pad_used = false;                    // the last thing touched was the controller: its buttons are shown, else keys
static std::string short_path(const std::string& p, size_t n = 38) { return p.size() <= n ? p : "\xE2\x80\xA6" + p.substr(p.size() - n); }
static bool file_exists(const std::string& p) { if (FILE* f = fopen(p.c_str(), "rb")) { fclose(f); return true; } return false; }

static const int kFps[] = {30, 50, 60, 72, 75, 90, 100, 120, 144, 165, 180, 200, 240, 360, -1, 0};
static const int kNFps = 16;
static std::vector<std::string> fps_options() {
    std::vector<std::string> o;
    for (int i = 0; i < kNFps; i++) o.push_back(kFps[i] == 0 ? std::string("Unlimited (Experimental)") : kFps[i] < 0 ? "Match My Display (" + std::to_string(g_display_hz) + (g_display_hz > 60 ? ", Experimental)" : ")") : kFps[i] == 60 ? std::string("60 (Standard)") : std::to_string(kFps[i]) + (kFps[i] > 60 ? " (Experimental)" : ""));
    return o;
}
static int fps_index() {
    for (int i = 0; i < kNFps; i++) if (kFps[i] == g_settings.fps_limit) return i;
    int best = 2, bd = 1 << 30;
    for (int i = 0; i < kNFps; i++) { if (kFps[i] <= 0) continue; int d = std::abs(kFps[i] - g_settings.fps_limit); if (d < bd) { bd = d; best = i; } }
    return best; }
static std::vector<std::string> display_names() {
    std::vector<std::string> o; int n = std::max(1, SDL_GetNumVideoDisplays());
    for (int i = 0; i < n; i++) {
        SDL_DisplayMode m{}; const char* nm = SDL_GetDisplayName(i);
        std::string s = std::to_string(i + 1) + ": " + (nm && *nm ? nm : "Display");
        if (SDL_GetDesktopDisplayMode(i, &m) == 0) s += " (" + std::to_string(m.w) + " x " + std::to_string(m.h) + ")";
        o.push_back(s);
    }
    return o;
}
static std::vector<std::string> api_options() {
#if defined(__APPLE__) && !defined(MVP_METAL)      // the Metal renderer doesn't know the new light, grass, cloth and crowd yet: OpenGL, which Apple's own driver turns into Metal
    return {"Auto (OpenGL)", "OpenGL"};
#elif defined(__APPLE__)
    return {"Auto (Metal)", "OpenGL", "Metal", "Vulkan"};
#else
    return {"Auto (OpenGL)", "OpenGL", "Vulkan"};
#endif
}
// quality presets (0 = custom: none matches)
#include "gfx_preset.h"
static const char* const kPresetNames[6] = {"Custom", "Low", "Medium", "High", "Ultra", "Handheld"};
static void resize_window_to_aspect();
#include "installer.h"
static void apply_video();

static Item choice(const std::string& l, std::vector<std::string> o, std::function<int()> g, std::function<void(int)> s, const std::string& h) {
    Item it{IT_CHOICE, l, h}; it.options = std::move(o); it.get = g; it.set = s; return it;
}
static Item toggle(const std::string& l, bool* v, const std::string& h) {
    Item it{IT_TOGGLE, l, h}; it.options = {"Off", "On"}; it.get = [v] { return (int)*v; }; it.set = [v](int x) { *v = x != 0; }; return it;
}
static Item slider(const std::string& l, int* v, int lo, int hi, int step, const std::string& unit, const std::string& h) {
    Item it{IT_SLIDER, l, h}; it.get = [v] { return *v; }; it.set = [v, lo, hi](int x) { *v = std::min(hi, std::max(lo, x)); };
    it.lo = lo; it.hi = hi; it.step = step; it.unit = unit; return it;
}
static Item button(const std::string& l, int act, const std::string& h, std::function<std::string()> f = nullptr) {
    Item it{IT_BUTTON, l, h}; it.get = [] { return 0; }; it.set = [act](int) { s_action = act; }; it.info = f; return it;
}
static Item info(const std::string& l, std::function<std::string()> f) { Item it{IT_INFO, l, ""}; it.info = f; return it; }
static void pages_again(); static Item only(Item it, std::function<bool()> f) { it.on = f; return it; }
static Item heading(const std::string& l) { Item it = info(l, [] { return std::string(); }); it.keys = "-"; return it; }
static Item next_start(Item it) { it.restart = true; return it; }
bool bc_game_on(); static Item between_games(Item it) { it.restart = it.locked = true; it.on = [] { return !bc_game_on(); }; return it; }      // it can't be changed while a game is on
// the controls: name, and the button's picture (icons.inc; -1: none)
struct Control { const char* name; int icon; const char* xbox = nullptr; };      // xbox: what it is called on an Xbox controller
#include "pad_icons.h"
static const char* control_name(int bind); static void pages_again();
static const Control kControls[BIND_COUNT] = {{"Cross", IC_CROSS, "A"}, {"Circle", IC_CIRCLE, "B"}, {"Square", IC_SQUARE, "X"}, {"Triangle", IC_TRIANGLE, "Y"}, {"L1", IC_L1, "LB"}, {"R1", IC_R1, "RB"}, {"L2", IC_L2, "LT"}, {"R2", IC_R2, "RT"}, {"L3", IC_L3, "Left Stick Click"}, {"R3", IC_R3, "Right Stick Click"},
    {"Up", IC_UP}, {"Down", IC_DOWN}, {"Left", IC_LEFT}, {"Right", IC_RIGHT}, {"Start", IC_OPTIONS, "Menu"}, {"Select", IC_CREATE, "View"}, {"Left Stick Up", IC_LSTICK_U}, {"Left Stick Down", IC_LSTICK_D}, {"Left Stick Left", IC_LSTICK_L}, {"Left Stick Right", IC_LSTICK_R},
    {"Right Stick Up", IC_RSTICK_U}, {"Right Stick Down", IC_RSTICK_D}, {"Right Stick Left", IC_RSTICK_L}, {"Right Stick Right", IC_RSTICK_R}, {"Fast Forward", -1}};

static void build_pages() {
    Settings& S = g_settings;
    s_pages.clear();
    s_pages.push_back({"Display", "Resolution and Window", {
        choice("Resolution", {"Auto (Your Screen)", "1280 x 720", "1920 x 1080", "2560 x 1440", "3840 x 2160 (4K)"}, [&] { return S.resolution; }, [&](int v) { S.resolution = v; S.internal_res = 0; },
               "How finely the game is drawn. Auto matches your window or screen exactly."),
        
#if defined(__APPLE__)
        choice("Display Mode", {"Window", "Fullscreen"}, [&] { return (int)S.fullscreen; }, [&](int v) { S.fullscreen = v > 0; }, "Fullscreen switches instantly (F11)."),
#else
        choice("Display Mode", {"Window", "Fullscreen", "Exclusive Fullscreen"},
               [&] { return S.fullscreen ? (S.fs_exclusive ? 2 : 1) : 0; }, [&](int v) { S.fullscreen = v > 0; if (v) S.fs_exclusive = v == 2; },
               "Fullscreen switches instantly (F11). Exclusive takes over the display, which can lower input lag."),
#endif
        only(choice("Window Size", {"1280 x 720", "1600 x 900", "1920 x 1080", "2560 x 1440"}, [&] { return S.window_size; }, [&](int v) { S.window_size = v; resize_window_to_aspect(); },
               "The size of the window when the game is not in fullscreen."), [&] { return !S.fullscreen; }),
        choice("Monitor", display_names(), [&] { return std::min(S.display, std::max(0, SDL_GetNumVideoDisplays() - 1)); }, [&](int v) { S.display = v; },
               "The screen the game opens on."),
#if defined(__APPLE__)      // (there is no exclusive full screen)
        toggle("VSync", &S.vsync, "Waits for the monitor to avoid tearing."),
#else
        toggle("VSync", &S.vsync, "Waits for the monitor to avoid tearing, in Exclusive Fullscreen. In a window, in Fullscreen and on a Steam Deck the system shows whole pictures anyway."),
#endif
    }, 0, true});
    s_pages.push_back({"Graphics", "Quality and Sharpness", {
        choice("Graphics Preset", {"Custom", "Low", "Medium", "High", "Ultra", "Handheld"},
               [&] { return gfx_preset_get(); }, [&](int v) { gfx_preset_set(v); },
               "Sets the options below in one go. High is right for most gaming PCs, Ultra needs a strong one. Handheld is for Steam Deck and the like."),
        button("Use Recommended Settings", ACT_RECOMMENDED, "Sets the preset that suits the graphics card in this PC. The game does this by itself the first time it runs.", [] { const int r = gfx_recommended_now(); return std::string(r ? kPresetNames[r] : ""); }),
        choice("Anti-Aliasing", {"Off", "FXAA", "FXAA High Quality", "SMAA", "Supersampling", "Supersampling + SMAA"}, [&] { static const int at[6] = {0, 1, 2, 4, 3, 5}; return at[S.aa]; }, [&](int v) { static const int of[6] = {0, 1, 2, 4, 3, 5}; S.aa = of[v]; },
               "Smooths jagged edges. SMAA is light and stays sharp. Supersampling draws finer than the screen and looks the cleanest; with SMAA on top it is the best there is."),
        toggle("Automatic Quality", &S.auto_quality, "Draws the picture a little smaller by itself when the graphics card can't keep 60 pictures a second, and larger again when it can."),
        choice("Anisotropic Filtering", {"Off", "2x", "4x", "8x", "16x"},
               [&] { int a = S.aniso; return a >= 16 ? 4 : a >= 8 ? 3 : a >= 4 ? 2 : a >= 2 ? 1 : 0; },
               [&](int v) { static const int m[] = {0, 2, 4, 8, 16}; S.aniso = m[v]; },
               "Keeps the field, the crowd and signs sharp in the distance."),
        slider("Sharpening", &S.sharpen, 0, 100, 5, "%", "Brings out fine detail in the finished picture."),
        choice("Texture Quality", {"Low", "Medium", "High", "Ultra"}, [&] { return S.tex_quality; }, [&](int v) { S.tex_quality = v; }, "The size of the uniforms, logos and ballparks. High has them in full, Ultra keeps more of them ready. Low and Medium are for cards with little memory."),
        choice("Shadow Quality", {"Low", "Medium", "High", "Ultra"}, [&] { return S.shadow_quality; }, [&](int v) { S.shadow_quality = v; }, "How fine and how soft the shadows on the players are."),
        choice("Ambient Shading", {"Off", "Medium", "High", "Ultra"}, [&] { return S.shade_quality; }, [&](int v) { S.shade_quality = v; }, "The soft shade where things meet: under the cap, between arm and body, at the foot of the walls."),
        choice("Field Detail", {"Low", "High", "Ultra"}, [&] { return S.field_detail; }, [&](int v) { S.field_detail = v; }, "Blades of grass and crumbs of dirt. Ultra shows the depth between the blades from further away."),
        choice("Crowd", {"Classic", "Lively"}, [&] { return S.crowd; }, [&](int v) { S.crowd = v; }, "Lively fills the stands with people who are all different, wear the colors of the two schools and follow the game. Classic is the crowd of 2007."),
        toggle("HD Textures", &S.tex_replace, "The new menus, logos and graphics. Off shows the 2007 originals."),
        choice("Renderer", {"Software", "Graphics Card"}, [&] { return S.renderer; }, [&](int v) { S.renderer = v; },
               "Graphics Card is right for nearly everyone. Software is slow, for troubleshooting."),
#if defined(MVP_METAL)
        next_start(choice("Graphics API", api_options(), [&] { return S.gpu_api; }, [&](int v) { S.gpu_api = v; },
#else
        next_start(choice("Graphics API", api_options(), [&] { return S.gpu_api == 3 ? 2 : S.gpu_api == 1 ? 1 : 0; }, [&](int v) { S.gpu_api = v == 2 ? 3 : v; },
#endif
               "OpenGL has the new lighting, grass, dirt and uniforms. Vulkan is plainer, for PCs where OpenGL gives trouble.")),
    }, 0, true});
    s_pages.push_back({"Image", "Color, Film and Retro Effects", {
        choice("Picture Look", {"Off", "Film", "Vivid", "Classic TV", "Golden Hour", "Cool", "Black and White"}, [&] { return S.film_look; }, [&](int v) { S.film_look = v; }, "A color style for the ballpark. The scoreboard and the menus keep their own colors."),
        only(slider("Look Strength", &S.film_amount, 0, 100, 5, "%", "How much of the picture look is mixed in."), [&] { return S.film_look > 0; }),
        slider("Vignette", &S.vignette, 0, 100, 5, "%", "Darkens the corners of the ballpark picture, as a camera lens does. 0% is off."),
        slider("Film Grain", &S.grain, 0, 100, 5, "%", "Fine moving grain over the ballpark picture. 0% is off."),
        slider("Brightness", &S.brightness, -50, 50, 5, "", "Adds or removes light evenly."),
        slider("Contrast", &S.contrast, 50, 150, 5, "%", "The distance between dark and bright."),
        slider("Saturation", &S.saturation, 0, 200, 5, "%", "How strong the colors are. 0% is black and white."),
        slider("Gamma", &S.gamma, 50, 200, 5, "", "Brightens (above 100) or darkens the mid-tones."),
        choice("Retro Effect", {"Off", "Scanlines", "CRT Screen"}, [&] { return S.crt; }, [&](int v) { S.crt = v; },
               "Imitates a TV of the era. CRT Screen adds a curved picture and darker corners."),
    }, 0, true});
    s_pages.push_back({"Lighting", "Light and Shadows in the Ballpark", {
        choice("Enhanced Lighting", {"Off", "Realistic", "Broadcast", "Vivid", "Cinematic"}, [&] { return S.light == 4 ? 1 : S.light ? S.light + 1 : 0; }, [&](int v) { S.light = v == 1 ? 4 : v ? v - 1 : 0; }, "The light on the ballpark. Realistic has the natural colors of a camera at the game, Broadcast is brighter, Vivid has the strongest colors, Cinematic the deepest shade. The scoreboard keeps its colors."),
        choice("Time of Day", {"Day", "Evening", "Night", "Mixed"}, [&] { return S.hour; }, [&](int v) { S.hour = v; }, "Evening has a low sun and a colored sky, night has the stadium lights on. Works in every ballpark. Exhibition games begin when the Select Stadium page says."),
        choice("Weather", {"Clear", "Overcast", "Fog", "Rain", "Mixed"}, [&] { return S.weather; }, [&](int v) { S.weather = v; }, "Changes how the ballpark looks. For Exhibition it is chosen on the Select Stadium page; Dynasty games have the weather of the home school's part of the country."),
        toggle("Time Passes", &S.time_passes, "The day goes on while you play: an afternoon game ends under the lights, an evening game at night."),
        toggle("Cloud Shadows", &S.cloud_shadows, "On clear days the shadows of clouds drift over the field."),
        slider("Tower Light Glow", &S.flares, 0, 200, 10, "%", "The halo and streaks around the stadium lights in the evening and at night. 0% is off."),
        choice("Background Blur", {"Off", "Batting", "Batting and Pitching"}, [&] { return S.background_blur; }, [&](int v) { S.background_blur = v; }, "The camera focuses on the pitcher and the field. The stands and everything behind them go soft, and sharp again when the ball is hit."),
        only(choice("Bokeh Size", {"Small", "Medium", "Large", "Extra Large"}, [&] { return S.bokeh; }, [&](int v) { S.bokeh = v; }, "How far out of focus the background is, like a longer lens."), [&] { return S.background_blur > 0; }),
        toggle("Rounder Players", &S.round, "Smooths the outlines of players, caps, helmets and gloves."),
        info("Graphics Card", [] { std::string c = card_name(); return c.empty() ? std::string(s_pres ? s_pres->name() : "none") : c; }),
        info("Driver", [] { const size_t k = g_card_driver.find("NVIDIA "); return k == std::string::npos ? std::string("Not NVIDIA") : g_card_driver.substr(k + 7); }),
    }, 0, true});
    s_pages.push_back({"Frame Rate", "Speed and the FPS Counter", {
        choice("Frame Rate Limit", fps_options(), [&] { return fps_index(); }, [&](int v) { S.fps_limit = kFps[v]; },
               "60 is what the game was made for. Everything above it is experimental: the picture is smoother, but some animations and graphics may not look right yet."),
        choice("Game Timing", {"Classic", "Real-Time"}, [&] { return S.sim_timing; }, [&](int v) { S.sim_timing = v; },
               "Real-Time keeps the game's speed the same at any frame rate. Classic: the speed follows the frame rate, as on the PS2."),
        choice("Frame Skip", {"Off", "Auto", "Draw 1 of 2", "Draw 1 of 3", "Draw 1 of 4"}, [&] { return S.frameskip; }, [&](int v) { S.frameskip = v; },
               "Auto skips drawing a frame only when the PC falls behind."),
        next_start(toggle("Graphics Thread", &S.draw_thread, "Draws on a processor core of its own, for a steadier frame rate.")),
        choice("FPS Counter", {"Off", "Simple", "Detailed"}, [&] { return S.show_fps; }, [&](int v) { S.show_fps = v; },
               "The frame rate in a corner of the picture. Detailed adds a graph. F2 switches it at any time."),
        only(choice("Counter Position", {"Top Left", "Top Right", "Bottom Left", "Bottom Right"}, [&] { return S.fps_corner; }, [&](int v) { S.fps_corner = v; },
               "The corner the FPS counter sits in."), [&] { return S.show_fps > 0; }),
        toggle("Pause in the Background", &S.pause_unfocused, "Pauses the game and its sound while you are in another window. Off: it goes on as if nothing had happened."),
    }});
    {   // what has to do with the picture stands on two pages, under headings: Display is the screen, the frame rate and the colors, Graphics is how the game is drawn and its light
        const auto take = [](const char* n) { std::vector<Item> v; for (size_t i = 0; i < s_pages.size(); i++) if (s_pages[i].name == n) { v = s_pages[i].items; s_pages.erase(s_pages.begin() + i); break; } return v; };
        const std::vector<Item> rate = take("Frame Rate"), color = take("Image"), light = take("Lighting"); const auto part = [](Page& p, const char* head, const std::vector<Item>& v) { p.items.push_back(heading(head)); p.items.insert(p.items.end(), v.begin(), v.end()); };
        Page &d = s_pages[0], &g = s_pages[1]; d.subtitle = "Screen, Frame Rate and Colors"; d.items.insert(d.items.begin(), heading("Screen")); part(d, "Frame Rate", rate); part(d, "Image", color); g.subtitle = "Quality and Lighting"; g.items.insert(g.items.begin(), heading("Quality")); part(g, "Lighting", light);
    }
    s_pages.push_back({"Audio", "Volume and Music", {
        slider("Volume", &S.volume, 0, 100, 5, "%", "The volume of everything: game, music and commentary."),
        choice("Sound", {"On", "Muted"}, [&] { return S.mute ? 1 : 0; }, [&](int v) { S.mute = v != 0; },
               "Mutes the game."),
        toggle("Broadcast Theme", &S.theme, "The network's theme plays before the game, between innings and after the last out. It goes down when the announcers talk."),
        only(slider("Theme Volume", &S.theme_volume, 0, 100, 5, "%", "How loud the theme is."), [&] { return S.theme; }),
        toggle("Music in the Launcher", &S.menu_music, "The launcher plays the soundtrack chosen below."),
        next_start(choice("Soundtrack", soundtrack_options(), [] { return soundtrack_option(); }, [&](int v) { const std::vector<std::string> o = soundtrack_options(); S.soundtrack = v <= 0 ? "" : v >= (int)o.size() - 1 ? "-" : o[(size_t)v]; soundtrack_look(true); },
               "Every folder of songs in the Soundtrack folder is one. They play in the menus and are in the game's Jukebox, with their names and covers.")),
        next_start(only(toggle("Fight Songs", &S.fight_songs, "The schools' fight songs play among them. In the Jukebox each one can be switched on and off."), [] { return !soundtrack_songs().empty() && g_settings.soundtrack != "-"; })),
        button("Open Soundtrack Folder", ACT_MUSIC_CLEAR, "Put a folder with songs in there (MP3, FLAC, OGG or WAV) and it shows up here by itself.", [] { return soundtrack_state(); }),
        button("Add Songs", ACT_MUSIC_IMPORT, "Choose songs, or drop them onto this window. They are copied into the soundtrack chosen above."),
    }});
    std::vector<Item> hitting;
    {   // how one bats; the rows of the reticle are only there with it
        const std::vector<std::string> colors = {"White", "Yellow", "Green", "Cyan", "Blue", "Red", "Orange", "School Color", "Custom"}; std::vector<std::string> presets; for (const PciPreset& p : pci_presets()) presets.push_back(p.name); presets.push_back("Custom");
        Page p{"Hitting", "Classic or Zone, and the Reticle", {      // (a part of Controls: below)
            choice("Hitting Style", {"Classic", "Zone (Beta)"}, [&] { return S.hit_style; }, [&](int v) { S.hit_style = v; pages_again(); }, "Classic is the hitting of MVP 07. Zone (Beta): move a reticle to where the ball will cross the plate and swing in time. Where and when decide how well you hit it. The computer bats as always."),
        }};
        if (S.hit_style == 1) for (Item& it : std::vector<Item>{
            slider("Sensitivity", &S.pci_sens, 0, 100, 5, "", "Low is finer around the starting point, high gets to the edge sooner. The reticle reaches every corner at any setting."),
            slider("Horizontal Sensitivity", &S.pci_sens_x, 0, 100, 5, "", "Only from side to side. 50 is the same as Sensitivity above."),
            slider("Vertical Sensitivity", &S.pci_sens_y, 0, 100, 5, "", "Only up and down. 50 is the same as Sensitivity above."),
            choice("Reticle Movement", {"Standard", "Fixed"}, [&] { return S.pci_mode; }, [&](int v) { S.pci_mode = v; }, "Standard follows the left stick and springs back when you let go. Fixed moves while you push and stays where you leave it; better for the keyboard."),
            slider("Stick Dead Zone", &S.pci_dead, 0, 40, 1, "%", "How far the stick moves before the reticle does. Raise it if the reticle drifts by itself."),
            choice("Response Curve", {"Linear", "Smooth", "Strong"}, [&] { return S.pci_curve; }, [&](int v) { S.pci_curve = v; }, "Smooth and Strong move the reticle less near the middle of the stick and more towards its edge."),
            slider("Movement Smoothing", &S.pci_smooth, 0, 100, 5, "%", "Takes the shaking out of the stick. 0% answers at once."),
            choice("Starting Point", {"Middle", "Up", "Down", "Inside", "Outside", "Up and In", "Up and Away", "Down and In", "Down and Away"}, [&] { return S.pci_anchor; }, [&](int v) { S.pci_anchor = v; }, "Where the reticle waits before the pitch. In a game, click the left stick (L3) to set your own point where the reticle is."),
            choice("Your Own Point Lasts", {"One Pitch", "One Batter", "Half an Inning", "The Whole Game"}, [&] { return S.pci_anchor_reset; }, [&](int v) { S.pci_anchor_reset = v; }, "How long a point set with L3 stays before the reticle goes back to the starting point above. With Fixed the reticle returns then, too."),
            choice("Reticle Preset", presets, [&] { const int s[3] = {S.pci_shape_c, S.pci_shape_i, S.pci_shape_o}; int i = 0; for (const PciPreset& p : pci_presets()) { if (std::equal(s, s + 3, p.shape)) return i; i++; } return i; },
                [&](int v) { static int own[3] = {-1}; int s[3] = {S.pci_shape_c, S.pci_shape_i, S.pci_shape_o}; const auto& P = pci_presets(); bool made = true; for (const PciPreset& p : P) made &= !std::equal(s, s + 3, p.shape); if (made) std::copy(s, s + 3, own); if (v < (int)P.size()) std::copy(P[v].shape, P[v].shape + 3, s); else if (own[0] >= 0) std::copy(own, own + 3, s); S.pci_shape_c = s[0]; S.pci_shape_i = s[1]; S.pci_shape_o = s[2]; },
                "Ready-made reticles. Change any of the three shapes below and it becomes your own."),
            choice("Center Shape", pci_shape_names(PCI_CENTER), [&] { return S.pci_shape_c; }, [&](int v) { S.pci_shape_c = v; }, "Your sweet spots. With three marks the upper one stands for fly balls, the middle one for line drives, the lower one for ground balls. The spots count even when they are off."),
            choice("Inner Shape", pci_shape_names(PCI_INNER), [&] { return S.pci_shape_i; }, [&](int v) { S.pci_shape_i = v; }, "Where your batter hits the ball well. The shape is only the look: the region stays the same, even when it is off."),
            choice("Outer Shape", pci_shape_names(PCI_OUTER), [&] { return S.pci_shape_o; }, [&](int v) { S.pci_shape_o = v; }, "How far your batter reaches at all. The shape is only the look: the region stays the same, even when it is off."),
            only(slider("Center Size", &S.pci_center_size, 50, 200, 10, "%", "How large the center is drawn. The size of the other two comes from the ratings of batter and pitcher."), [&] { return S.pci_shape_c > 0; }),
            only(choice("Center Color", colors, [&] { return S.pci_color_c; }, [&](int v) { S.pci_color_c = v; pages_again(); }, "The color of the sweet spots."), [&] { return S.pci_shape_c > 0; }),
            only(choice("Inner Color", colors, [&] { return S.pci_color_i; }, [&](int v) { S.pci_color_i = v; pages_again(); }, "The color of the inner region."), [&] { return S.pci_shape_i > 0; }),
            only(choice("Outer Color", colors, [&] { return S.pci_color_o; }, [&](int v) { S.pci_color_o = v; pages_again(); }, "The color of the outer region."), [&] { return S.pci_shape_o > 0; }),
        }) p.items.push_back(it);
        if (S.hit_style == 1 && (S.pci_color_c == 8 || S.pci_color_i == 8 || S.pci_color_o == 8)) for (Item& it : std::vector<Item>{slider("Custom Red", &S.pci_red, 0, 255, 5, "", "The red in your own color."), slider("Custom Green", &S.pci_green, 0, 255, 5, "", "The green in your own color."), slider("Custom Blue", &S.pci_blue, 0, 255, 5, "", "The blue in your own color.")}) p.items.push_back(it);
        if (S.hit_style == 1) for (Item& it : std::vector<Item>{
            slider("Reticle Opacity", &S.pci_opacity, 0, 100, 5, "%", "How solid the reticle is. 0% hides it."),
            slider("Line Thickness", &S.pci_line, 50, 200, 10, "%", "How thick its lines are."),
            slider("Fade During the Pitch", &S.pci_fade, 0, 100, 5, "%", "Lets the reticle fade once the ball is on its way, so that you see the ball better."),
        }) p.items.push_back(it);
        for (Item& it : p.items) it.group = 1; hitting = p.items;
    }
    const std::vector<Item> camera = {
        choice("Pitching Camera", {"Original", "Broadcast", "Behind the Batter"}, [&] { return S.pitching_camera; }, [&](int v) { S.pitching_camera = v; }, "Broadcast stands far beyond second base, high up, like the camera on TV. Behind the Batter shows your pitches from the plate."),
        choice("Batting Camera", {"Original", "Strike Zone", "Strike Zone 2"}, [&] { return S.batting_camera; }, [&](int v) { S.batting_camera = v; }, "Strike Zone goes in close behind the plate, so the zone is large and the ball easy to read. Strike Zone 2 stands a little further back."),
        choice("Field of View", {"Original", "A Little Wider", "Wider"}, [&] { return S.camera_back; }, [&](int v) { S.camera_back = v; }, "How much of the field is on the picture, with every camera."),
    };
    {
        Page p{"Controls", "Buttons, Hitting and Camera", {
            heading("Controller and Menus"),
            choice("Button Icons", {"Automatic", "PlayStation", "Xbox", "Keyboard"}, [&] { return S.button_icons; }, [&](int v) { S.button_icons = v; pages_again(); }, "The buttons you see in the menus and in the game. Automatic shows those of what you touched last."),
            choice("Control Style", {"MVP 07", "The Show"}, [&] { return S.control_style; }, [&](int v) { S.control_style = v; }, "The buttons on the field. MVP 07 is how the game was made. The Show puts swings, throws, dives and pickoffs where MLB The Show has them. The menus stay as they are."),
            button("Buttons on the Field", ACT_FIELD_KEYS, "What every button does while you bat, run, pitch and field, in the style chosen above."),
            choice("Throwing", {"Buttons", "Right Stick"}, [&] { return S.throwing; }, [&](int v) { S.throwing = v; }, "Buttons: each base has the button that lies like it, right for 1st, top for 2nd, left for 3rd, bottom for home. Hold longer to throw harder."),
            choice("Back in the Menus", {control_name(BIND_CIRCLE), control_name(BIND_TRIANGLE)}, [&] { return S.menu_back; }, [&](int v) { S.menu_back = v; }, "The button that goes back in the game's menus. On the field every button stays as it is."),
            toggle("Lower Input Delay", &S.lower_delay, "Your buttons show up on the screen sooner: fewer finished pictures wait for their turn. Try it if swings feel late, and turn it off if the game does not run evenly."),
            choice("Controller Feedback", {"Off", "Rumble", "Full"}, [&] { return S.pad_feel; }, [&](int v) { S.pad_feel = v; }, "You feel the bat, the glove, slides and home runs. Full also uses what a DualSense can do. The game's own Vibration option has to be on."),
            only(toggle("Trigger Resistance", &S.trigger_feel, "On a DualSense, L2 and R2 get heavier while you pitch, the more tired your pitcher is."), [&] { return S.pad_feel == 2; }),
            toggle("Light Bar In School Colors", &S.light_bar, "The light bar of a DualSense or DualShock 4 shows the color of the school you play with."),
        }};
        p.items.push_back(heading("Hitting")); p.items.insert(p.items.end(), hitting.begin(), hitting.end()); p.items.push_back(heading("Camera")); p.items.insert(p.items.end(), camera.begin(), camera.end()); p.items.push_back(heading("Keys and Buttons"));
        for (int i = 0; i < BIND_COUNT; i++) {
            Item it{IT_BIND, control_name(i), i == BIND_FAST ? "The game runs as fast as it can while this key is held." : i >= BIND_LS_UP ? "The key that pushes the stick. On a controller, use the stick itself." : "The key and the controller button for this. A key that is already in use swaps places."};
            it.bind = i; p.items.push_back(it);
        }
        p.items.push_back(button("Reset Keys and Buttons", ACT_RESET_KEYS, "Every key and button back to the standard layout."));
        s_pages.push_back(p);
    }
    for (Page& p : s_pages) p.items.push_back(button("Reset " + p.name + " Settings", ACT_RESET_PAGE, p.name == "Graphics" ? "The quality goes back to what suits the graphics card in this PC, the lighting to its default. The other pages stay as they are." : "Everything on this page back to its default. The other pages stay as they are."));
    s_pages.push_back({"System", "Game, Launcher and Files", {
        toggle("Show the Launcher at Start", &S.launcher, "When this is off, the game starts straight away. Hold Shift while it starts to see the launcher again."),
        toggle("EA Sports Intro", &S.intro_movies, "The short intro when the game starts. Any button skips it."),
        between_games(choice("Broadcast Look", {"Modern", "Classic Presentation"}, [&] { return S.scorebug; }, [&](int v) { S.scorebug = v; }, "The score bug, player cards, lineups and transitions. Modern is today's broadcast. Classic Presentation is the ESPN look of 2006 to 2010. Choose it before a game: it changes when the game starts again. Both need the GPU renderer.")),
        toggle("Swing Feedback", &S.swing_feedback, "After a swing the pitch card says how it was, in a row above the strike zone: how it was timed, and with Zone hitting what came of it."),
        choice("ESPN Ticker", {"Off", "Between Innings", "Always"}, [&] { return S.ticker; }, [&](int v) { S.ticker = v; }, "Scores, standings and the count in a bar at the lower edge."),
        slider("Strike Zone", &S.zone, 0, 100, 5, "%", "How solid the white strike zone and the ring for your guess are while you bat. 0% hides them."),
        choice("Skip Between Pitches", {"Off", "On"}, [&] { return S.skip_pitch; }, [&](int v) { S.skip_pitch = v; }, "After a pitch, Cross goes straight to the next one, whether you pitch or bat."),
        button("Take Screenshot", ACT_SHOT, "Saves the game's picture in the screenshots folder. F12 does it at any time. F9 during a game opens Photo Mode, with a camera of your own."),
        button("Report a Bug", ACT_REPORT, "Opens the bug page of the game in your browser, with your version, system and graphics card filled in, and a folder with the log. Drag the log into the page. Your name and folders are left out."),
        button("Open Game Folder", ACT_OPEN_HOME, "Where your settings, saves, mods and screenshots are."),
        button("Reset All Settings", ACT_RESET, "Every setting back to its default. Your disc and your saves stay."),
        info("Settings File", [] { return settings_path(); }),
        info("Graphics", [] { return std::string(s_pres ? s_pres->name() : "none"); }),
        info("Version", [] { return std::string(game_version()); }),
    }});
    if (s_from) for (Page& p : s_pages) p.preview = false;                   // (the picture behind them is a menu: it would show nothing of what is changed)
    if (s_from == FROM_OPTIONS) {                                            // from the main menu: the game's own pages that belong there
        for (Page& p : s_pages) if (p.name == "Audio") p.items.insert(p.items.begin(), {button("Game Volumes", ACT_NATIVE + OPT_AUDIO, "The commentary, the music, the crowd and the sounds of the game, each on its own."), button("Jukebox", ACT_NATIVE + OPT_JUKEBOX, "Every song in the menus: switch them on and off one by one.")});
        std::vector<Item>& v = s_pages.back().items; size_t at = v.size(); for (size_t i = 0; i < v.size(); i++) if (v[i].label == "Take Screenshot") at = i;
        v.insert(v.begin() + at, {button("Save Game Options", ACT_NATIVE + OPT_SAVE, "Saves Gameplay Options, Gameplay Tuning and Game Volumes on your memory card. Everything else on these pages is saved by itself."), button("Load Game Options", ACT_NATIVE + OPT_LOAD, "Brings back gameplay options you have saved."), button("Delete Game Options", ACT_NATIVE + OPT_DELETE, "Deletes gameplay options you have saved."), button("Online Options", ACT_NATIVE + OPT_ONLINE, "The game's own page of 2007.")});
    }
    if (s_launcher) { std::vector<Item>& v = s_pages.back().items; for (size_t i = 0; i < v.size(); i++) if (v[i].label == "Take Screenshot") { v.erase(v.begin() + i); break; } }      // (no game picture yet)
}

static bool s_pages_dirty = false;                             // build the page again, between two frames
static void pages_again() { s_pages_dirty = true; }

// ---------------------------------------------------------------- layout helpers
struct Hit { float x, y, w, h; int kind, a, b; };              // what can be clicked: see menu_mouse()
enum { HIT_ROW, HIT_LESS, HIT_MORE, HIT_SLIDER, HIT_HUB, HIT_NAV, HIT_BIND, HIT_TAB, HIT_SETUP, HIT_FEATURE, HIT_GROUP, HIT_DIALOG, HIT_DIV };
static std::vector<Hit> s_hits;
static bool inside(const Hit& h, float x, float y) { return x >= h.x && y >= h.y && x < h.x + h.w && y < h.y + h.h; }

// Everything is laid out on a page of 1920 x 1080, like the game's own menus, and drawn at the size of the window: S pixels to the unit.
static float S = 1, OX = 0, OY = 0;
static int s_dw = 1920, s_dh = 1080;
static void page_begin(int dw, int dh) { s_dw = dw; s_dh = dh; S = std::min(dw / 1920.0f, dh / 1080.0f); OX = std::round((dw - 1920 * S) / 2); OY = std::round((dh - 1080 * S) / 2); }
static float px(float v) { return std::round(OX + v * S); }
static float py(float v) { return std::round(OY + v * S); }
static void box(float x, float y, float w, float h, u32 c) { const float a = px(x), b = py(y); s_ui.rect(a, b, std::max(1.0f, px(x + w) - a), std::max(1.0f, py(y + h) - b), c); }      // edges on whole pixels
static void ramp(float x, float y, float w, float h, u32 c, float a0, float a1, bool down = false) { const float a = px(x), b = py(y); s_ui.gradient(a, b, px(x + w) - a, std::max(1.0f, py(y + h) - b), c, a0, a1, down); }
static float wide(const std::string& s, float size, UiFont f, float space = 0) { return ui_text_width(s, size * S, f, space * S) / S; }
// a line of text whose capitals are centred on cy. align: 0 from x, 1 around x, 2 up to x; most: cut to this width. Returns its width.
static float type(float x, float cy, const std::string& s, float size, u32 c, UiFont f, int align = 0, float space = 0, float most = 0) {
    const std::string t = most > 0 ? ui_fit(s, most * S, size * S, f, space * S) : s; const float w = ui_text_width(t, size * S, f, space * S) - space * S, X = OX + x * S - (align == 2 ? w : align == 1 ? w / 2 : 0);
    s_ui.text_base(X, OY + cy * S + ui_cap(size * S, f) / 2, t, size * S, c, f, space * S); return w / S;
}
static float block(float x, float y, float w, const std::string& s, float size, float line, u32 c, UiFont f = FONT_REGULAR, int most = 99) {       // wrapped text from y down; returns its height
    std::vector<std::string> v = ui_wrap(s, w * S, size * S, f); if ((int)v.size() > most) { v.resize(most); v.back() = ui_fit(v.back() + " \xE2\x80\xA6" + std::string(40, ' '), w * S, size * S, f); }
    for (size_t i = 0; i < v.size(); i++) type(x, y + line * (i + .5f), v[i], size, c, f); return line * v.size();
}
static void shape(const char* name, float x, float y, float w, float h, u32 c, const std::function<void(UiMask&)>& f) { s_ui.shape(name, px(x), py(y), std::max(1, (int)std::lround(w * S)), std::max(1, (int)std::lround(h * S)), c, f); }
static std::string caps(std::string s) { for (char& c : s) c = (char)std::toupper((unsigned char)c); return s; }
// a line of the given thickness through points, as an outline with pointed corners
static std::vector<float> stroke(const std::vector<float>& p, float t) {
    const int n = (int)p.size() / 2; std::vector<float> a, b;
    for (int i = 0; i < n; i++) {
        auto nrm = [&](int k, float& x, float& y) { x = p[2 * k + 1] - p[2 * k + 3]; y = p[2 * k + 2] - p[2 * k]; const float l = std::hypot(x, y); x /= l; y /= l; };
        float x0, y0, x1, y1; nrm(std::max(0, i - 1), x0, y0); nrm(std::min(n - 2, i), x1, y1); float x = x0 + x1, y = y0 + y1; const float k = t / (1 + x0 * x1 + y0 * y1) / 2; x *= k; y *= k;
        a.push_back(p[2 * i] + x); a.push_back(p[2 * i + 1] + y); b.push_back(p[2 * i] - x); b.push_back(p[2 * i + 1] - y);
    }
    for (int i = n - 1; i >= 0; i--) { a.push_back(b[2 * i]); a.push_back(b[2 * i + 1]); }
    return a;
}
static void chevron(float cx, float cy, float w, float h, float t, u32 c, bool left = false) {       // > or <, w x h between the ends of its middle line
    char n[48]; snprintf(n, sizeof n, "chev%d:%g:%g:%g", (int)left, w, h, t); const float W = w + 2 * t, H = h + 2 * t;
    shape(n, cx - W / 2, cy - H / 2, W, H, c, [&](UiMask& m) { const float k = m.w / W; m.poly(stroke(left ? std::vector<float>{t + w, t, t, t + h / 2, t + w, t + h} : std::vector<float>{t, t, t + w, t + h / 2, t, t + h}, t), k); });
}
static void slashes(float x, float y, float w, u32 c) {                                              // the three strokes before a title; 46 x 38 at full size
    shape("slashes", x, y, w, w * 38 / 46, c, [](UiMask& m) { const float k = m.w / 46.0f; for (int i = 0; i < 3; i++) { const float d = i * 14.0f; m.poly({10 + d, 0, 17 + d, 0, 7 + d, 38, d, 38}, k); } });
}
static void tick(float cx, float cy, float w, float t, u32 c) { shape(t > 5 ? "tick" : "tickthin", cx - w / 2, cy - w / 2, w, w, c, [&](UiMask& m) { m.poly(stroke({.12f, .52f, .40f, .78f, .88f, .22f}, t / w), (float)m.w); }); }
static int pad_kind(SDL_GameController* c);                                                          // whose buttons a controller has
static bool pics() { return pad_pics() != PIC_KEYS; }                                                // a controller's buttons are shown, not keys
static int icon_set() { return pics() ? pad_pics() : pad_kind(s_pad); }
static const char* control_name(int bind) { const Control& c = kControls[bind]; return c.xbox && icon_set() == PIC_XBOX ? c.xbox : c.name; }
static float icon_width(int icon, float h) { return pad_pic_width(icon_set(), icon, h); }
static void icon(int id, float x, float cy, float h, u32 c) {                                        // a controller button, h high
    const int set = icon_set(); char n[16]; snprintf(n, sizeof n, "ic%d_%d", set, id); const float w = icon_width(id, h);
    s_ui.shape(n, px(x), py(cy - h / 2), (int)std::ceil(w * S) + 1, (int)std::ceil(h * S) + 1, c, [&](UiMask& m) {
        pad_pic_of(m, set, id, .5f, .5f, h * S); });
}

// ---------------------------------------------------------------- overlays (FPS, toast)
static double s_fps = 0, s_speed = 0, s_drawn_pct = 100;
static float s_ft_hist[120]; static int s_ft_pos = 0;
static void update_fps() {
    static u64 t0 = 0, f0 = 0, v0 = 0, d0 = 0, k0 = 0, lastf = 0, lastt = 0;
    u64 t = host_time_ns();
    if (g_game_frames != lastf) {
        if (lastt) { s_ft_hist[s_ft_pos++ % 120] = (float)((t - lastt) / 1e6 / std::max<u64>(1, g_game_frames - lastf)); }
        lastf = g_game_frames; lastt = t;
    }
    if (!t0) { t0 = t; f0 = g_game_frames; v0 = kernel_vblank_count(); d0 = g_frames_drawn; k0 = g_frames_skipped; return; }
    if (t - t0 < 500000000ull) return;
    double dt = (t - t0) / 1e9;
    const double steps = (g_game_frames - f0) / dt;   // what the game has worked out; some of it may not have been drawn (Frame Skip), and only what was drawn is a picture on the screen
    extern u32 g_sim_dt_bits[2];
    float step; std::memcpy(&step, &g_sim_dt_bits[0], 4);
    s_speed = steps * step * 100.0;                   // game time per real second (sim step x frames)
    u64 dd = g_frames_drawn - d0, dk = g_frames_skipped - k0;
    s_drawn_pct = dd + dk ? 100.0 * dd / (dd + dk) : 100; s_fps = steps * s_drawn_pct / 100;
    t0 = t; f0 = g_game_frames; v0 = kernel_vblank_count(); d0 = g_frames_drawn; k0 = g_frames_skipped;
}
static float logo_width(float h); static void draw_logo(float x, float y, float h, float a);
static void sheet(float x, float y, float w, float h, float a, bool pine = false); static void stage_title(float a, float spin); static void sb_release();
static bool toast_shown() { return !s_toast.empty() && host_time_ns() - s_toast_t < 4000000000ull; }
static void draw_toast(float bottom) {                // a short message at the lower right
    if (const char* m = s_message.exchange(nullptr)) toast(m);
    if (!toast_shown()) return;
    const double age = (host_time_ns() - s_toast_t) / 1e9; const float a = (float)std::min(1.0, std::min(age / .15, (4.0 - age) / .4)), size = 29;
    std::vector<std::string> v = ui_wrap(s_toast, 1000 * S, size * S, FONT_SEMI); if (v.size() > 3) v.resize(3);
    float w = 0; for (const std::string& l : v) w = std::max(w, wide(l, size, FONT_SEMI));
    const float W = w + 60, H = 34 * v.size() + 30, x = 1840 - W + (1 - a) * 16, y = bottom - H;
    sheet(x, y, W, H, a, true);
    for (size_t i = 0; i < v.size(); i++) type(x + 30, y + 32 + 34 * i, v[i], size, with_alpha(D_CREAM, a), FONT_SEMI);
}
static u64 s_boot_t = 0, s_cover_t = 0; static bool s_boot_fade = false;       // when the game was started (the boot message), and whether it comes out of the dark (after a film)
static bool art_back(int kind, float a, const DstRect* at = nullptr); static void art_release(); enum { IMG_HUB, IMG_PARK, IMG_OVER, IMG_BACKS, IMG_PREVIEW = 8 };           // (IMG_PREVIEW and up: pictures of the features)
static DstRect game_rect(int dw, int dh);
static ModIsoInfo s_div[3]; static int s_divs = 0, s_div_sel = 0; static bool s_div_opens = false; static int s_div_turn = 0;     // the divisions of a mod's disc (frontend_div.inc). s_divs: what is installed (0: no such disc); opens: the next menu starts with this page
static bool quick_boot(); static void div_load(); static int div_now(); static std::string div_name(int d); static bool div_chip_wanted(); extern bool g_quick;
static void trax_game(); static void draw_photo();
static void sb_spin(float x, float y, float w, float a); static float title_waits() {                                                // the ring over the game's title: how strong
    extern std::atomic<float> g_title_wait; extern std::atomic<u64> g_title_wait_at; extern u64 g_gs_frame, g_movie_black; extern bool g_movie_skip; const u64 at = g_title_wait_at;
    return s_boot_t || g_movie_skip || g_game_frames < g_movie_black || g_gs_frame > at + 3 || at > g_gs_frame + 3 ? 0.f : g_title_wait.load();
}
static void draw_overlays(int dw, int dh) {
    page_begin(dw, dh);
    {   // the title picture with a small sign that something happens: from Play Ball until the game shows its first picture (which is the same), and in the place of the films that are left out
        extern bool g_movie_skip; extern u64 g_movie_black; extern bool gs_main_menu();      // (the pictures are needed until the main menu is there: a film of the mod is left out behind the title)
        static u64 last = 0; static float cover = 0; const u64 now = host_time_ns(); const float dt = last ? (float)std::min(0.1, (now - last) / 1e9) : 0; last = now;
        extern bool sb_title_there(); if (s_boot_t && g_game_frames > 2 && gs_display_version() > 2 && (sb_title_there() || now - s_boot_t > 90000000000ull)) { extern void title_log(const char*, ...); title_log("the game has its own title (game picture %llu)", (unsigned long long)g_game_frames); s_boot_t = 0; }      // (until the game has its own title: before that it shows some black pictures)
        const bool want = quick_boot() || s_boot_t || g_movie_skip || g_game_frames < g_movie_black;
        cover = want ? s_boot_fade ? std::min(1.0f, cover + dt / 0.3f) : 1.0f : std::max(0.0f, cover - dt / 0.35f); if (want && !s_cover_t) s_cover_t = now; if (cover <= 0) s_cover_t = 0, s_boot_fade = false;
        static bool freed = false; if (!want && cover <= 0 && !freed && gs_main_menu() && s_divs < 2) freed = true, art_release(), sb_release();
        if (cover > 0) {
            s_toast_t = now;                                   // (a message waits until the game is there)
            if (want) s_ui.rect(0, 0, (float)dw, (float)dh, rgba(6, 9, 13)); stage_title(cover, 1);      // (the game goes on with the same picture: scorebook.inc)
            if (int d = 0, a = 0; want && s_boot_t && now - s_boot_t > 1500000000ull && (soundtrack_progress(d, a), d < a)) { char t[80]; snprintf(t, sizeof t, "Getting Your Songs Ready: %d of %d", d, a); type(960, 930, t, 22, rgba(255, 255, 255, 200), FONT_SEMI, 1); }
            else if (extern bool gpu_first_start(); want && s_boot_t && now - s_boot_t > 500000000ull && gpu_first_start()) type(960, 930, "Getting Your Graphics Ready (Only on the First Start)", 22, rgba(255, 255, 255, 200), FONT_SEMI, 1);
        }
    }
    if (const float w = title_waits(); w > 0) { sb_spin(1726, 876, 120, w); }      // the game's own title, until "Press Start"
    if (g_photo) { draw_photo(); return; }
    trax_game();
    const float W = dw / S, H = dh / S; OX = OY = 0;
    if (g_settings.show_fps) {
        // small: the number and its unit. Large: under that how long the frames took (a line), and three numbers with their names
        char a[32]; snprintf(a, sizeof a, "%.0f", s_fps); const bool det = g_settings.show_fps >= 2, slow = s_speed < 95;
        const u32 white = rgba(255, 255, 255), grey = rgba(255, 255, 255, 150), tone = !slow ? white : s_speed > 80 ? rgba(255, 196, 84) : rgba(255, 110, 96);
        const float nw = std::max(wide(a, 30, FONT_BOLD), wide("60", 30, FONT_BOLD)), uw = wide("FPS", 16, FONT_SEMI), w = det ? 292.0f : nw + uw + 35, h = det ? 170.0f : 42.0f;
        const float x = g_settings.fps_corner & 1 ? W - w - 18 : 18, y = g_settings.fps_corner & 2 ? H - h - 18 : 18;
        s_ui.rect(px(x), py(y), w * S, h * S, rgba(12, 14, 17, 178), 9 * S);
        const float tx = x + (det ? 16 : 14); type(tx + nw - wide(a, 30, FONT_BOLD), y + 21.5f, a, 30, tone, FONT_BOLD); type(tx + nw + 7, y + 25.5f, "FPS", 16, grey, FONT_SEMI);
        if (det) {
            const float gx = x + 16, gw = w - 32, gy = y + 46, gh = 34, target = 1000.0f / (settings_fps_limit() ? settings_fps_limit() : 60), top = std::max(target * 2, 1.0f); const int n = 120;
            float worst = 0, sum = 0; std::vector<float> all; for (int i = 0; i < n; i++) { const float t = s_ft_hist[(s_ft_pos + i) % n]; worst = std::max(worst, t); sum += t; if (t > 0) all.push_back(t); }
            std::sort(all.begin(), all.end()); const float low = all.empty() ? 0 : all[std::min(all.size() - 1, all.size() * 99 / 100)];
            char v[64]; snprintf(v, sizeof v, "%.1f ms", all.empty() ? 0 : sum / all.size()); type(x + w - 16, y + 23, v, 19, grey, FONT_SEMI, 2);
            box(gx, gy + gh, gw, 1, rgba(255, 255, 255, 40));
            for (int i = 0; i < n; i++) {                          // from one frame to the next a line of the same strength
                const float p = s_ft_hist[(s_ft_pos + (i ? i - 1 : 0)) % n], t = s_ft_hist[(s_ft_pos + i) % n], y0 = gy + gh - gh * std::min(1.0f, p / top), y1 = gy + gh - gh * std::min(1.0f, t / top);
                box(gx + i * gw / n, std::min(y0, y1) - .8f, gw / n + .4f, std::fabs(y1 - y0) + 1.6f, t > target * 1.5f ? rgba(255, 110, 96) : rgba(255, 255, 255, 215));
            }
            extern int g_effective_hz; int across = 0; const int down = settings_internal_res(g_settings.renderer == 1, &across); char q[3][48];
            snprintf(q[0], sizeof q[0], "%.0f", low > 0 ? 1000 / low : 0); snprintf(q[1], sizeof q[1], "%.0f%%", s_speed); snprintf(q[2], sizeof q[2], "%d x %d", across * 512, down * 448);
            const char* const l[3] = {"1% Low", "Game Speed", g_settings.renderer == 1 && (g_settings.aa == 3 || g_settings.aa == 5) ? "Supersampled" : "Drawn At"};
            for (int i = 0; i < 3; i++) { type(gx, y + 101 + 24 * i, l[i], 17, grey, FONT_REGULAR); type(x + w - 16, y + 101 + 24 * i, q[i], 17, i == 1 ? tone : white, FONT_SEMI, 2); }
        }
    }
    if (g_fast_forward && !g_quick) {
        const float w = 246, x = W - w - 20, y = g_settings.show_fps && g_settings.fps_corner == 1 ? (g_settings.show_fps > 1 ? 206 : 76) : 20;
        box(x, y, w, 52, with_alpha(D_PINE, .94f)); chevron(x + 30, y + 26, 9, 18, 5, D_GOLD); chevron(x + 44, y + 26, 9, 18, 5, D_GOLD); type(x + 66, y + 26, "FAST FORWARD", 19, D_CREAM, FONT_LABEL, 0, .6f);
    }
    page_begin(dw, dh); if (!s_boot_t) draw_toast(1040);
}

// ---------------------------------------------------------------- pictures: the logo and the backgrounds
bool png_load(const std::string& path, std::vector<u32>& px, int& w, int& h);
bool jpeg_load(const std::string& path, std::vector<u32>& px, int& w, int& h);
struct Pic { std::vector<u32> px; int w = 0, h = 0; };
// a file of the mod that brings the new look: mods/<any>/<name> (also when that mod is switched off)
static std::string art_file(const char* name, bool off_too = true) { for (const ModFolder& m : mod_folders(off_too)) if (const std::string f = m.path + "/" + name; file_exists(f)) return f; return ""; }
// The logo: mods/x/logo.png, white on nothing, brought down to the size it is shown at; without one, the lettering drawn from its outlines.
#include "logo.inc"
static const Pic& logo_file() { static Pic L; static bool tried = false; if (!tried) { tried = true; const std::string f = art_file("logo.png"); if (!f.empty() && !png_load(f, L.px, L.w, L.h)) L.w = L.h = 0; } return L; }
static float logo_width(float h) { const Pic& L = logo_file(); return L.w ? h * L.w / L.h : h * 956.0f / 375.2424f; }
static void draw_logo(float x, float y, float h, float a) {
    const Pic& L = logo_file();
    for (int gold = 0; gold < 2; gold++) shape(gold ? "logo27" : "logo", x, y, logo_width(h), h, with_alpha(rgba(255, 255, 255), a), [&](UiMask& m) {
        if (!L.w) {
            const float k = m.h / 375.2424f;
            for (const float* p = kLogo; *p >= 0;) { const int row = (int)p[0], n = (int)p[1]; const float* q = p + 2; p = q + n * 2; if ((row == 0 && q[0] > 660) == (gold != 0)) m.poly(std::vector<float>(q, p), k, -34 * k, -35 * k); }
            return;
        }
        const double kx = (double)L.w / m.w, ky = (double)L.h / m.h;                               // the mean of the part of the picture under each pixel
        for (int v = 0; v < m.h; v++) {
            const double y0 = v * ky, y1 = std::min((double)L.h, y0 + ky); float last = 0;
            for (int u = 0; u < m.w; u++) {
                const double x0 = u * kx, x1 = std::min((double)L.w, x0 + kx); double sum = 0;
                for (int j = (int)y0; j < y1 && j < L.h; j++) { const double wy = std::min(y1, j + 1.0) - std::max(y0, (double)j); if (j < L.h * .75)
                    for (int i = (int)x0; i < x1 && i < L.w; i++) { if ((i >= L.w * .755) == (gold != 0)) sum += (L.px[(size_t)j * L.w + i] >> 24) * wy * (std::min(x1, i + 1.0) - std::max(x0, (double)i)); }
                    else if (!gold) for (int i = (int)x0; i < x1 && i < L.w; i++) sum += (L.px[(size_t)j * L.w + i] >> 24) * wy * (std::min(x1, i + 1.0) - std::max(x0, (double)i)); }
                const float c = (float)(sum / (255 * kx * ky)); m.a[(size_t)v * (m.w + 2) + u] = c - last; last = c;
            }
        }
    });
}
// The backgrounds, made once for the size of the window, on a thread of their own: the cover athlete (the launcher's first page), the ballpark at
// dusk (all other pages), and the dark left side with its dots that lies over the game.
static float s_img_aspect[kUiImages];
static std::mutex s_art_mx; static Pic s_art[2]; static bool s_art_tried[2];             // keyart.jpg, backdrop.jpg
static const Pic& art_pic(int i) {
    if (!s_art_tried[i]) { s_art_tried[i] = true; const std::string f = art_file(i ? "launcher/backdrop.jpg" : "launcher/keyart.jpg"); if (!f.empty() && !jpeg_load(f, s_art[i].px, s_art[i].w, s_art[i].h)) s_art[i] = Pic(); }
    return s_art[i];
}
// covers w x h with the picture (its middle), each pixel weighed over the pixels it stands for (cubic)
static void art_cover(const Pic& p, int w, int h, std::vector<float>& out) {
    const double k = std::min((double)p.w / w, (double)p.h / h), x0 = (p.w - w * k) / 2, y0 = (p.h - h * k) / 2, r = std::max(1.0, k);
    struct Taps { int first; std::vector<float> w; };
    auto taps = [&](int n, double at, int size) { std::vector<Taps> v(n); for (int i = 0; i < n; i++) { const double c = at + (i + .5) * k - .5; const int a = (int)std::ceil(c - 2 * r), b = (int)std::floor(c + 2 * r); v[i].first = std::max(0, a); v[i].w.assign(std::min(size - 1, b) - v[i].first + 1, 0); double s = 0;
        for (int j = a; j <= b; j++) { const double t = std::fabs(j - c) / r, q = t < 1 ? 1.5 * t * t * t - 2.5 * t * t + 1 : t < 2 ? -.5 * t * t * t + 2.5 * t * t - 4 * t + 2 : 0; v[i].w[std::min(size - 1, std::max(0, j)) - v[i].first] += (float)q; s += q; }
        for (float& f : v[i].w) f /= (float)s; } return v; };
    const std::vector<Taps> X = taps(w, x0, p.w), Y = taps(h, y0, p.h); std::vector<std::vector<float>> rows(p.h); out.assign((size_t)w * h * 3, 0);
    for (int y = 0; y < h; y++) {
        float* o = &out[(size_t)y * w * 3];
        for (size_t j = 0; j < Y[y].w.size(); j++) {
            std::vector<float>& R = rows[Y[y].first + j]; const float g = Y[y].w[j]; if (g == 0) continue;
            if (R.empty()) { R.assign((size_t)w * 3, 0); const u32* s = &p.px[(size_t)(Y[y].first + j) * p.w];
                for (int x = 0; x < w; x++) for (size_t i = 0; i < X[x].w.size(); i++) { const u32 c = s[X[x].first + i]; const float f = X[x].w[i]; R[x * 3] += (c & 255) * f; R[x * 3 + 1] += (c >> 8 & 255) * f; R[x * 3 + 2] += (c >> 16 & 255) * f; } }
            for (int x = 0; x < w * 3; x++) o[x] += R[x] * g;
        }
        if (y && Y[y].first > Y[y - 1].first) for (int j = Y[y - 1].first; j < Y[y].first; j++) std::vector<float>().swap(rows[j]);
    }
}
static float curve(float x, std::initializer_list<std::pair<float, float>> p) { const std::pair<float, float>* a = p.begin(); if (x <= a->first) return a->second; for (const std::pair<float, float>* b = a + 1; b != p.end(); a = b++) if (x < b->first) return a->second + (b->second - a->second) * (x - a->first) / (b->first - a->first); return a->second; }
static std::vector<u32> art_make(int kind, int W, int H) {
    std::vector<u32> o((size_t)W * H); std::vector<float> c; const float s = std::min(W / 1920.0f, H / 1080.0f);
    if (kind != IMG_OVER) { std::lock_guard<std::mutex> lk(s_art_mx); const Pic& p = art_pic(kind == IMG_PARK); if (p.w) art_cover(p, W, H, c); }
    const bool drawn = kind != IMG_OVER && c.empty(), dots = kind == IMG_OVER || (drawn && kind == IMG_HUB);
    auto grain = [](int x, int y, int k) { u32 n = (u32)x * 374761393u + (u32)y * 668265263u + (u32)k * 1442695041u; n = (n ^ (n >> 13)) * 1274126177u; return (float)((n ^ (n >> 16)) & 0xffff) / 65535.0f; };       // (against steps in the soft shades)
    const float hx = 1330, hy = 1010, B = 470;                              // without the pictures: the lines of a ballpark from above, home plate at the bottom
    auto seg = [](float x, float y, float ax, float ay, float bx, float by) { const float vx = bx - ax, vy = by - ay, t = std::min(1.0f, std::max(0.0f, ((x - ax) * vx + (y - ay) * vy) / (vx * vx + vy * vy))); return std::hypot(x - ax - vx * t, y - ay - vy * t); };
    auto line = [&](float d, float w) { return std::min(1.0f, std::max(0.0f, (w / 2 - d) * s + .5f)); };
    std::vector<float> A(W), DR(W), DA(W); const float pitch = 12;
    for (int x = 0; x < W; x++) { const float u = (x + .5f) / W, X = (x + .5f) / s; A[x] = curve(u, {{0, .97f}, {.30f, .95f}, {.46f, .92f}, {.56f, .66f}, {.70f, .32f}, {1, .22f}}); DR[x] = curve(X, {{0, 3.3f}, {30, 3.2f}, {215, .6f}}); DA[x] = curve(X, {{0, .62f}, {165, .30f}, {225, 0}}); }
    for (int y = 0; y < H; y++) {
        const float v = (y + .5f) / H, Y = (y + .5f) / s, BB = curve(v, {{0, .30f}, {.10f, .08f}, {.55f, 0}, {.80f, .35f}, {.927f, .85f}, {1, .95f}}), top = curve(Y, {{0, .90f}, {86, .66f}, {144, 0}});
        for (int x = 0; x < W; x++) {
            const float X = (x + .5f) / s; float r, g, b, a = 1;
            if (kind == IMG_OVER) { r = 13; g = 8; b = 11; a = 1 - (1 - A[x]) * (1 - BB); }
            else if (!drawn) {
                const float* q = &c[((size_t)y * W + x) * 3]; r = q[0]; g = q[1]; b = q[2];
                if (kind == IMG_PARK) { const float k = .45f; r += (7 - r) * k; g += (13 - g) * k; b += (20 - b) * k; r += (7 - r) * top; g += (11 - g) * top; b += (16 - b) * top; }        // (darker than in the game: there is more to read here)
            } else {
                float k = 0; auto add = [&](float d, float f) { k = std::max(k, d * f); }; const float bx[3] = {hx + B * .7071f, hx, hx - B * .7071f}, by[3] = {hy - B * .7071f, hy - B * 1.4142f, hy - B * .7071f}, dm = std::hypot(X - hx, Y - (hy - B * .672f)), side = hy - Y - std::fabs(X - hx);
                add(line(seg(X, Y, hx, hy, hx + 1500, hy - 1500), 5), .34f); add(line(seg(X, Y, hx, hy, hx - 1500, hy - 1500), 5), .34f); add(line(seg(X, Y, bx[0], by[0], bx[1], by[1]), 4), .2f); add(line(seg(X, Y, bx[1], by[1], bx[2], by[2]), 4), .2f);
                add(line(std::fabs(dm - 46), 3), .22f); if (side > 0) add(line(std::fabs(dm - 1.14f * B), 3), .16f);
                for (int i = 0; i < 3; i++) add(line(std::max(std::fabs(X - bx[i] + Y - by[i]), std::fabs(X - bx[i] - Y + by[i])) * .7071f, 26), .62f);
                const float gx = (X - 1500) / 1200, gy = (Y - 330) / 760, f = (.4f + .75f * std::exp(-(gx * gx + gy * gy) * 1.6f)) * (kind == IMG_PARK ? .7f : 1); r = (16 + 216 * k) * f; g = (24 + 212 * k) * f; b = (36 + 204 * k) * f;
            }
            if (dots && DA[x] > 0) {
                const int row = (int)std::floor(Y / pitch); const float dx = std::fmod(X + (row & 1) * pitch / 2, pitch) - pitch / 2, dy = Y - (row + .5f) * pitch, d = std::min(1.0f, std::max(0.0f, (DR[x] - std::hypot(dx, dy)) * s + .5f)) * DA[x];
                const float na = 1 - (1 - a) * (1 - d); r = (r * a * (1 - d) + 140 * d) / na; g = (g * a * (1 - d) + 29 * d) / na; b = (b * a * (1 - d) + 64 * d) / na; a = na;
            }
            auto by8 = [&](float t, int i) { t += grain(x, y, i); return t <= 0 ? 0u : t >= 255 ? 255u : (u32)t; };
            o[(size_t)y * W + x] = by8(r, 0) | by8(g, 1) << 8 | by8(b, 2) << 16 | (kind == IMG_OVER ? by8(a * 255, 3) : 255u) << 24;
        }
    }
    return o;
}
struct Back { std::future<std::vector<u32>> job; int jw = 0, jh = 0, w = 0, h = 0; };
static Back s_back[IMG_BACKS];
static bool art_back(int kind, float a, const DstRect* at) {      // the background over the whole window, or a part of it; false while there is none yet
    Back& b = s_back[kind]; static int lw = 0, lh = 0; static u64 since = 0; const u64 now = host_time_ns(); const int W = at ? at->w : s_dw, H = at ? at->h : s_dh;
    if (lw != s_dw || lh != s_dh) { lw = s_dw; lh = s_dh; since = now; }
    if (b.job.valid() && b.job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) { const std::vector<u32> p = b.job.get(); s_pres->set_ui_image(kind, p.data(), b.jw, b.jh); b.w = b.jw; b.h = b.jh; }
    if (!b.job.valid() && (b.w != W || b.h != H) && W > 0 && (!b.w || now - since > 150000000ull)) { b.jw = W; b.jh = H; b.job = std::async(std::launch::async, art_make, kind, W, H); }       // (not at every step while the window is being resized)
    if (!b.w) return false;
    s_ui.image(kind, at ? (float)at->x : 0, at ? (float)at->y : 0, (float)W, (float)H, 0, 0, 1, 1, with_alpha(0xffffffffu, a)); return true;
}
static void art_release() {                                  // the game starts: only what its menu needs stays
    Back& b = s_back[IMG_HUB]; if (b.job.valid()) b.job.get(); b.w = b.h = 0; s_pres->set_ui_image(IMG_HUB, nullptr, 0, 0);
    std::lock_guard<std::mutex> lk(s_art_mx); s_art[0] = Pic(); s_art_tried[0] = false;
}
// the picture beside the picture settings in the launcher (in the game it is the game itself): the cover athlete, cut to 16:9
static void art_preview() {
    static std::future<Pic> job; static bool done = false; if (done) return;
    if (!job.valid()) job = std::async(std::launch::async, [] { std::lock_guard<std::mutex> lk(s_art_mx); const Pic& p = art_pic(0); Pic o; if (p.w < 3840) { o = art_pic(1); return o; }
        o.w = 1920; o.h = 1080; o.px.resize((size_t)o.w * o.h); for (int y = 0; y < o.h; y++) std::memcpy(&o.px[(size_t)y * o.w], &p.px[(size_t)(y + 40) * p.w + 1840], (size_t)o.w * 4); return o; });
    if (job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    done = true; Pic p = job.get(); if (!p.w) { p.w = 1280; p.h = 720; p.px = art_make(IMG_HUB, p.w, p.h); }
    s_pres->set_game(p.px.data(), p.w, p.h);
}

#include "sb_ui.inc"
#include "frontend_menu.inc"
#include "frontend_pci.inc"
#include "frontend_setup.inc"

// ---------------------------------------------------------------- video
static DstRect game_rect(int dw, int dh) {
    const double aspect = settings_aspect();
    int w, h;
    if (g_settings.integer_scale && s_game_h > 0) {
        // scale the native 448-line picture by a whole number (use the native height even at higher internal res)
        int native_h = 448;
        int k = std::max(1, dh / native_h);
        h = native_h * k; w = (int)(h * aspect + 0.5);
        while (w > dw && k > 1) { k--; h = native_h * k; w = (int)(h * aspect + 0.5); }
        if (w > dw) { w = dw; h = (int)(dw / aspect); }
    } else {
        w = dw; h = (int)(dw / aspect);
        if (h > dh) { h = dh; w = (int)(dh * aspect); }
    }
    return {(dw - w) / 2, (dh - h) / 2, w, h};
}
static PostParams post_params() {
    const Settings& S = g_settings;
    PostParams p;
    p.scale_filter = S.integer_scale && S.internal_res == 1 ? 0 : S.scale_filter;
    extern int g_res_step; p.aa = S.aa == 3 ? (g_res_step > 0 && g_gpu_api == GPU_API_GL ? 4 : 0) : S.aa == 5 ? 4 : S.aa;      // (Automatic Quality draws less fine now: SMAA takes care of the edges)
    p.sharpen = S.sharpen / 100.0f;
    p.brightness = S.brightness / 100.0f; p.contrast = S.contrast / 100.0f; p.saturation = S.saturation / 100.0f;
    p.gamma = S.gamma / 100.0f; p.crt = S.crt; p.native_lines = 448;
    return p;
}
// the desktop the window is on: its shape (Match my display) and refresh rate (frame rate Match my display)
static void update_display_info() {
    int di = s_win ? SDL_GetWindowDisplayIndex(s_win) : 0; if (di < 0) di = 0;
    SDL_DisplayMode m{};
    if (SDL_GetDesktopDisplayMode(di, &m) == 0 && m.w > 0 && m.h > 0) {
        const double a = (double)m.w / m.h; const int hz = m.refresh_rate > 0 ? m.refresh_rate : 60;
        if (std::fabs(a - g_display_aspect) > 1e-6 || hz != g_display_hz) { g_display_aspect = a; g_display_hz = hz; settings_apply(); }
    }
}
static u64 s_window_t = 0;                          // when the window last changed its size or mode
void host_on_main_stack(const std::function<void()>& f);
#if defined(__APPLE__)
#include <dlfcn.h>
// AppKit throws when it doesn't like a change of a window: the reason goes into the log, and the game goes on with the window as it is
static void* (*s_objc_before)(void*) = nullptr;
static void* objc_say(void* e) {
    static int said = 0; typedef void* (*Send)(void*, void*); typedef void* (*Sel)(const char*); static const Send send = (Send)dlsym(RTLD_DEFAULT, "objc_msgSend"); static const Sel sel = (Sel)dlsym(RTLD_DEFAULT, "sel_registerName");
    if (e && send && sel && said++ < 20) { void* const n = send(e, sel("name")), * const r = send(e, sel("reason")); const char* const a = n ? (const char*)send(n, sel("UTF8String")) : nullptr, * const b = r ? (const char*)send(r, sel("UTF8String")) : nullptr; fprintf(stderr, "[window] macOS: %s: %s\n", a ? a : "?", b ? b : "?"); fflush(stderr); }
    return s_objc_before ? s_objc_before(e) : e;
}
static void objc_listen() {
    static bool done = false; if (done) return; done = true; typedef void* (*Fn)(void*); typedef Fn (*Set)(Fn); if (const Set set = (Set)dlsym(RTLD_DEFAULT, "objc_setExceptionPreprocessor")) s_objc_before = set(objc_say);
}
static bool mac_space() {      // is the window alone on a desktop of its own (the green button does that, too, and SDL counts it as an ordinary window)?
    typedef void* (*Send)(void*, void*); typedef void* (*Sel)(const char*); typedef void* (*Cls)(const char*); static const Send send = (Send)dlsym(RTLD_DEFAULT, "objc_msgSend"); static const Sel sel = (Sel)dlsym(RTLD_DEFAULT, "sel_registerName"); static const Cls cls = (Cls)dlsym(RTLD_DEFAULT, "objc_getClass");
    if (!send || !sel || !cls) return false; void* const app = send(cls("NSApplication"), sel("sharedApplication")); if (!app) return false; void* const w = send(app, sel("mainWindow")); if (!w) return false; return ((unsigned long)(uintptr_t)send(w, sel("styleMask")) & (1ul << 14)) != 0;
}
template <class F> static bool window_do(const char* what, F f) {
    bool ok = true; host_on_main_stack([&] { objc_listen(); try { f(); } catch (...) { ok = false; } }); if (!ok) { fprintf(stderr, "[window] %s: not done\n", what); fflush(stderr); } return ok;
}
#else
template <class F> static bool window_do(const char*, F f) { f(); return true; }
static bool mac_space() { return false; }
#endif
static void window_throw() {      // MVP_WINDOWTEST: as if AppKit had refused
#if defined(__APPLE__)
    typedef void* (*Send)(void*, void*); typedef void* (*Str)(void*, void*, const char*); typedef void (*Raise)(void*, void*, void*, void*); typedef void* (*Sel)(const char*); typedef void* (*Cls)(const char*);
    void* const send = dlsym(RTLD_DEFAULT, "objc_msgSend"); const Sel sel = (Sel)dlsym(RTLD_DEFAULT, "sel_registerName"); const Cls cls = (Cls)dlsym(RTLD_DEFAULT, "objc_getClass"); if (!send || !sel || !cls) return;
    void* const s = ((Str)send)(cls("NSString"), sel("stringWithUTF8String:"), "only a test"); ((Raise)send)(cls("NSException"), sel("raise:format:"), s, s);
#endif
}
#if defined(__APPLE__)
// A file windowtest.txt in the game's folder (or MVP_WINDOWTEST): once, from a game thread, three refusals as macOS makes them. The log has to say "yes" three times
bool host_on_game_stack();
static void window_check() {
    static bool done = false; if (done || !host_on_game_stack()) return; done = true; FILE* const t = fopen("windowtest.txt", "rb"); if (t) fclose(t); if (!t && !std::getenv("MVP_WINDOWTEST")) return;
    fprintf(stderr, "[window] check starts\n"); fflush(stderr);
    for (int i = 1; i <= 3; i++) { const bool thrown = !window_do("check", [] { window_throw(); }); fprintf(stderr, "[window] check %d of 3, caught on the main stack: %s\n", i, thrown ? "yes" : "NO"); fflush(stderr); }
}
#else
static void window_check() {}
#endif
// Tests: MVP_KEYS=FILE. When FILE is there it is read, removed and worked through, in the game as in its menus. One command a line:
// KEY name (SDL's names: F1, F11, Down, Return, Escape ...), SIZE w h (as if the player pulled at the window's edge), GREEN (the Mac's green button), WAIT seconds, REPEAT n (all lines before it, n times in all)
static void test_keys() {
    static const char* const file = std::getenv("MVP_KEYS"); if (!file || !s_win) return;
    static std::vector<std::string> list; static size_t at = 0; static int round = 1; static u64 next = 0, looked = 0; const u64 now = host_time_ns();
    auto state = [&](const char* what) {
        int w = 0, h = 0, dw = 0, dh = 0, x = 0, y = 0; SDL_GetWindowSize(s_win, &w, &h); SDL_GL_GetDrawableSize(s_win, &dw, &dh); SDL_GetWindowPosition(s_win, &x, &y);
        fprintf(stderr, "[keys] round %d, %s: window %d x %d at %d %d, drawn %d x %d, display %d, full screen %d (setting %d), own space %d\n", round, what, w, h, x, y, dw, dh, SDL_GetWindowDisplayIndex(s_win), (SDL_GetWindowFlags(s_win) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0, (int)g_settings.fullscreen, (int)mac_space()); fflush(stderr);
    };
    if (at >= list.size()) {
        if (now - looked < 500000000ull) return; looked = now; FILE* const f = fopen(file, "rb"); if (!f) return; list.clear(); at = 0; round = 1; next = now; char l[200];
        while (fgets(l, sizeof l, f)) { std::string t = l; while (!t.empty() && (unsigned char)t.back() <= ' ') t.pop_back(); if (!t.empty()) list.push_back(t); } fclose(f); std::remove(file); fprintf(stderr, "[keys] %zu commands\n", list.size()); return;
    }
    if (now < next) return; const std::string c = list[at++]; next = now + 250000000ull; double sec = 0; int w = 0, h = 0, n = 0;
    if (c.compare(0, 4, "KEY ") == 0) {
        const SDL_Scancode k = SDL_GetScancodeFromName(c.c_str() + 4); if (k == SDL_SCANCODE_UNKNOWN) { fprintf(stderr, "[keys] unknown key: %s\n", c.c_str()); return; }
        SDL_Event e{}; e.type = SDL_KEYDOWN; e.key.windowID = SDL_GetWindowID(s_win); e.key.state = SDL_PRESSED; e.key.keysym.scancode = k; e.key.keysym.sym = SDL_GetKeyFromScancode(k); SDL_PushEvent(&e); e.type = SDL_KEYUP; e.key.state = SDL_RELEASED; SDL_PushEvent(&e); fprintf(stderr, "[keys] %s\n", c.c_str());
    } else if (std::sscanf(c.c_str(), "WAIT %lf", &sec) == 1) { next = now + (u64)(std::clamp(sec, 0., 3600.) * 1e9); state("before the wait"); }
    else if (std::sscanf(c.c_str(), "SIZE %d %d", &w, &h) == 2 && w > 0 && h > 0) { window_do("size", [&] { SDL_SetWindowSize(s_win, w, h); }); state(c.c_str()); }
    else if (c == "GREEN") {
#if defined(__APPLE__)
        window_do("green button", [] {
            typedef void* (*Send)(void*, void*); typedef void (*Send1)(void*, void*, void*); typedef void* (*Sel)(const char*); typedef void* (*Cls)(const char*); void* const send = dlsym(RTLD_DEFAULT, "objc_msgSend"); const Sel sel = (Sel)dlsym(RTLD_DEFAULT, "sel_registerName"); const Cls cls = (Cls)dlsym(RTLD_DEFAULT, "objc_getClass"); if (!send || !sel || !cls) return;
            void* const app = ((Send)send)(cls("NSApplication"), sel("sharedApplication")); void* const win = app ? ((Send)send)(app, sel("mainWindow")) : nullptr; if (!win) { fprintf(stderr, "[keys] GREEN: the game isn't in front\n"); return; } ((Send1)send)(win, sel("toggleFullScreen:"), nullptr);
        });
#endif
        state("GREEN");
    } else if (std::sscanf(c.c_str(), "REPEAT %d", &n) == 1) { if (round < n) { round++; at = 0; } else { at = list.size(); state("done"); } }
    else fprintf(stderr, "[keys] unknown: %s\n", c.c_str());
}
static int next_event(SDL_Event* e) { window_check(); test_keys(); int r = 0; window_do("events", [&] { r = SDL_PollEvent(e); }); return r; }
static void resize_window_now(); static void resize_window_to_aspect() { window_do("window size", [] { resize_window_now(); }); }
static void resize_window_now() {
    if (!s_win || g_settings.fullscreen || (SDL_GetWindowFlags(s_win) & SDL_WINDOW_MAXIMIZED) || mac_space()) return;
    static const int WH[] = {720, 900, 1080, 1440}; const int wh = WH[g_settings.window_size], ww0 = wh * 16 / 9; int ww = ww0;
    SDL_Rect b{}; int di = SDL_GetWindowDisplayIndex(s_win);
    if (SDL_GetDisplayUsableBounds(di < 0 ? 0 : di, &b) == 0 && b.w > 0) {            // keep it on the screen
        const double k = std::min(1.0, std::min((b.w - 40) / (double)ww, (b.h - 60) / (double)wh));
        ww = (int)(ww * k); int h2 = (int)(wh * k); SDL_SetWindowSize(s_win, ww, h2);
    } else SDL_SetWindowSize(s_win, ww, wh);
    s_window_t = host_time_ns();
    SDL_SetWindowPosition(s_win, SDL_WINDOWPOS_CENTERED_DISPLAY(di < 0 ? 0 : di), SDL_WINDOWPOS_CENTERED_DISPLAY(di < 0 ? 0 : di));       // (it would grow past the edge of the screen)
}
// Full screen, the ordinary one: a window without a border over the whole monitor, one line higher than it. A window of exactly its size is taken over by the graphics driver as if it were alone there:
// other windows turn it black, and capture cards and recorders that watch the desktop see nothing
static bool s_borderless = false; static SDL_Rect s_windowed{0, 0, 0, 0};
static void borderless(bool on) {
#ifdef _WIN32
    if (on) { SDL_Rect b{}; int di = SDL_GetWindowDisplayIndex(s_win); if (s_cur_display >= 0) di = s_cur_display; if (SDL_GetDisplayBounds(di < 0 ? 0 : di, &b) || b.w <= 0) return; if (!s_borderless) { SDL_GetWindowPosition(s_win, &s_windowed.x, &s_windowed.y); SDL_GetWindowSize(s_win, &s_windowed.w, &s_windowed.h); }
        if (SDL_GetWindowFlags(s_win) & SDL_WINDOW_MAXIMIZED) SDL_RestoreWindow(s_win); SDL_SetWindowResizable(s_win, SDL_FALSE); SDL_SetWindowBordered(s_win, SDL_FALSE); SDL_SetWindowPosition(s_win, b.x, b.y); SDL_SetWindowSize(s_win, b.w, b.h + 1); SDL_RaiseWindow(s_win); s_borderless = true; }
    else if (s_borderless) { s_borderless = false; SDL_SetWindowBordered(s_win, SDL_TRUE); SDL_SetWindowResizable(s_win, SDL_TRUE); if (s_windowed.w > 0) { SDL_SetWindowSize(s_win, s_windowed.w, s_windowed.h); SDL_SetWindowPosition(s_win, s_windowed.x, s_windowed.y); } }
#else
    s_borderless = on; SDL_SetWindowFullscreen(s_win, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
#endif
}
static void apply_video_now();
static void apply_video() {
#if defined(__APPLE__)
    g_settings.fs_exclusive = false;      // (a Mac has one kind of full screen: the other one changes the window's frame by force, which macOS refuses where the window has a desktop of its own)
#endif
    const bool done = window_do("video settings", [] { static const bool test = std::getenv("MVP_WINDOWTEST") != nullptr; if (test) window_throw(); apply_video_now(); });
    if (!done) { s_cur_fullscreen = s_borderless = (SDL_GetWindowFlags(s_win) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0; g_settings.fullscreen = s_cur_fullscreen; s_cur_excl = false; settings_apply(); }      // what the window is now counts
}
static void windowed_again() { if (s_borderless) borderless(false); else SDL_SetWindowFullscreen(s_win, 0); }
static void apply_video_now() {
    const int nd = std::max(1, SDL_GetNumVideoDisplays());
    const int disp = std::min(g_settings.display, nd - 1);
    if (disp != s_cur_display) {                                              // move to the chosen monitor
        if (s_cur_display >= 0) {
            if (s_cur_fullscreen) windowed_again();
            SDL_SetWindowPosition(s_win, SDL_WINDOWPOS_CENTERED_DISPLAY(disp), SDL_WINDOWPOS_CENTERED_DISPLAY(disp));
            s_cur_fullscreen = false;
        }
        s_cur_display = disp; update_display_info();
    }
    if (g_settings.fullscreen != s_cur_fullscreen || (g_settings.fullscreen && g_settings.fs_exclusive != s_cur_excl)) {
        if (g_settings.fullscreen && g_settings.fs_exclusive) {
            SDL_DisplayMode m{};
            if (SDL_GetDesktopDisplayMode(disp, &m) == 0) SDL_SetWindowDisplayMode(s_win, &m);
            if (s_cur_fullscreen) windowed_again();
            SDL_SetWindowFullscreen(s_win, SDL_WINDOW_FULLSCREEN);
        } else {
            if (s_cur_fullscreen && s_cur_excl) SDL_SetWindowFullscreen(s_win, 0);
            borderless(g_settings.fullscreen);
        }
        s_cur_fullscreen = g_settings.fullscreen; s_cur_excl = g_settings.fs_exclusive; s_window_t = host_time_ns();
    }
    if (g_settings.vsync != s_cur_vsync) { s_pres->set_vsync(g_settings.vsync); s_cur_vsync = g_settings.vsync; }
    settings_apply();                    // widescreen flag, frame rate
}
static void screenshot_window(const char* path) {               // (with the context: see Loan)
    int dw, dh; s_pres->drawable_size(dw, dh);
    std::vector<u32> px; int w, h;
    if (!s_pres->read_window(px, w, h)) return;
    extern bool gs_write_png(const char*, const std::vector<u32>&, int, int);
    gs_write_png(path, px, w, h);
}
// the drawing thread (gs_dma.cpp) has the graphics card's context: the window's picture is made there, and what else needs the context here borrows it
void dt_call(const std::function<void()>& f); void dt_post(std::function<void()> f); void dt_borrow(); void dt_return(); void dt_finish(); bool dt_active();
struct Loan { Loan() { dt_borrow(); } ~Loan() { dt_return(); } };
bool frontend_can_lend() { return !s_pres || s_pres->can_lend(); }
static thread_local bool t_context = false; void frontend_context(bool here) { t_context = here; if (s_pres) s_pres->context(here); }
static void present_here(bool menu);
// The running game does not wait for the swap: the drawing thread does, and the game goes on with its next picture meanwhile
static bool s_live = false;
static void present(bool menu) {
    const bool live = s_live, late = pace_on() && live && !menu && dt_active() && s_pres->can_late_swap() && s_win_shot_frame < 0;
    dt_call([menu, late, live] { g_pace_live = live; s_pres->late_swap = late; present_here(menu); s_pres->late_swap = false; if (!late) g_pace_live = false; }); if (late) dt_post([] { s_pres->swap(); g_pace_live = false; });
}
struct Live { Live() { s_live = true; } ~Live() { s_live = false; } };          // (a picture of the running game)
static void present_here(bool menu) {
    { extern bool g_test_null; static int k = 0; if (g_test_null && !menu && ++k % 60) return; }      // (tests at full speed: nothing is drawn)
    extern bool gs_get_display_gpu(uintptr_t& fbo, int& x0, int& y0, int& w, int& h);
    uintptr_t gfbo; int gx, gy, gw, gh;
    static bool shown_gpu = false; extern bool bc_gate_on(); static int held = 0;
    if (s_launcher) {}
    else if (gs_get_display_gpu(gfbo, gx, gy, gw, gh) && s_pres->set_game_gpu(gfbo, gx, gy, gw, gh)) {
        s_game_w = gw; s_game_h = gh; s_shown_version = gs_display_version(); shown_gpu = true; held = 0;
    } else if (shown_gpu && bc_gate_on() && held < 90) held++;                      // on the way into a game: its screen is gray for a moment, the last picture stays
    else if (gs_display_version() != s_shown_version || s_px.empty() || shown_gpu) {
        const bool was = shown_gpu; shown_gpu = false;
        int w, h; bool got = gs_get_display(s_px, w, h);
        if (got && was && held < 90) {                                     // the plain gray screen the game shows while it goes from one part to another: the last picture stays instead
            bool gray = true; const size_t n = s_px.size(); for (size_t i = 0; i < n && gray; i += n / 61 + 1) { const u32 p = s_px[i] & 0xffffff; gray = p == 0x808080 || p == 0x7f7f7f; }
            if (gray) { got = false; shown_gpu = true; held++; }
        }
        if (got) { s_pres->set_game(s_px.data(), w, h); s_game_w = w; s_game_h = h; s_shown_version = gs_display_version(); }
    }
    int dw, dh; s_pres->drawable_size(dw, dh);
    {   // the resolution follows the picture's height in the window
        const DstRect gr = game_rect(dw, dh);
        extern int g_out_lines; g_out_lines = gr.h;
    }
    s_ui.clear(); ui_new_frame(dw, dh);
    if (menu) draw_menu(dw, dh); else draw_overlays(dw, dh);
    std::vector<UiPage>& pages = ui_pages();                                                     // new letters and shapes
    for (size_t i = 0; i < pages.size(); i++) if (pages[i].dirty) { pages[i].dirty = false; s_pres->set_ui_image(UI_PAGE0 + (int)i, pages[i].px.data(), pages[i].w, pages[i].h); }
    DstRect r = game_rect(dw, dh);
    extern bool g_movie_skip; extern u64 g_movie_black; if (g_movie_skip || g_game_frames < g_movie_black) r = DstRect{0, 0, 0, 0};
    if (s_launcher) r = menu && s_preview.w > 0 ? s_preview : DstRect{0, 0, 0, 0};           // the preview picture, in its card
    else if (menu && s_preview_k > 0.01f && s_last_preview.w > 0) {                            // the game glides into the card
        const DstRect& p = s_preview.w > 0 ? s_preview : s_last_preview; const float k = s_preview_k;
        r = {(int)(r.x + (p.x - r.x) * k), (int)(r.y + (p.y - r.y) * k), (int)(r.w + (p.w - r.w) * k), (int)(r.h + (p.h - r.h) * k)};
    }
    extern double g_gpu_t_present;
    const auto tp = std::chrono::steady_clock::now();
    PostParams pp = post_params(); if (menu) { pp.page_keep = true; pp.page_stamp = s_view_t; pp.page_ghost = page_ghost(); }
    if (!s_launcher && !menu && s_game_w) { extern u64 g_gs_frame; extern float gs_page_fade(u64&, bool&); pp.stamp = g_gs_frame; pp.ghost = gs_page_fade(pp.ghost_before, pp.keep); static const bool lg = std::getenv("MVP_FADELOG"); if (lg && pp.ghost > 0) fprintf(stderr, "[fade] game %llu gs %llu ghost %.2f before %llu\n", (unsigned long long)g_game_frames, (unsigned long long)g_gs_frame, pp.ghost, (unsigned long long)pp.ghost_before); }
    if (!s_launcher && !menu && s_game_w && pp.ghost <= 0) { extern float gs_curtain_fade(u64&, bool&, float&); float dark = 0; pp.ghost = gs_curtain_fade(pp.ghost_before, pp.keep, dark); if (dark > 0) s_ui.rect((float)r.x, (float)r.y, (float)r.w, (float)r.h, rgba(0, 0, 0, (int)(255 * dark + .5f))); }
    if (!s_launcher && !menu && s_game_w && pp.ghost <= 0) { extern float skip_hold(u64&, bool&, float&); pp.ghost = skip_hold(pp.ghost_before, pp.keep, pp.ghost_zoom); }
    {   // the boards between two scenes are drawn here, over the picture: at the window's pace, also while the game, which loads, makes one picture in two refreshes
        extern std::atomic<bool> g_gate_over; extern std::atomic<float> g_gate_kx, g_gate_ky; bool bc_gate(); const bool can = !s_launcher && g_gpu_api == GPU_API_GL && s_pres->can_over(); g_gate_over = can; s_pres->over.clear();
        if (can) { const float kx = r.w / 1920.f, ky = r.h / 1080.f; g_gate_kx = kx; g_gate_ky = ky; if (bc_gate()) s_pres->over = bc_frame(10, 1, kx, ky); }
    }
    extern void gpu_time(int what); gpu_time(2); s_pres->frame(dw, dh, r, pp, s_ui); gpu_time(-1);
    g_gpu_t_present += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tp).count();
}

// ---------------------------------------------------------------- init
static bool s_hidden = false; static u64 s_hidden_t = 0;                                       // the window waits for its first picture
void frontend_init() {
    if (g_headless) return;
    SDL_SetMainReady();
#if defined(__linux__) && !defined(__ANDROID__)
    setenv("SDL_VIDEO_X11_WMCLASS", "mvp27", 0); setenv("SDL_VIDEO_WAYLAND_WMCLASS", "mvp27", 0);      // (the name by which the desktop finds the icon: MVP27.desktop)
#endif
#if defined(__APPLE__)
    SDL_SetHint(SDL_HINT_MAC_OPENGL_ASYNC_DISPATCH, "1");      // (otherwise, after a change of the window, the drawing thread waits for the main thread, which may be waiting for it. An environment variable SDL_MAC_OPENGL_ASYNC_DISPATCH wins over this)
#endif
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0"); SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, rl_on() ? "0" : "1");      // another window in front: the game goes on, the controller too (not under RecompLauncher: its own overlay is used with the controller)
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");      // real pixels: otherwise Windows enlarges (and blurs) the picture on scaled screens
    { extern void feel_hints(); feel_hints(); } SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");      // (Windows: an Xbox controller's reports don't wait for the window's messages)
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        fprintf(stderr, "SDL init failed (%s) - running headless\n", SDL_GetError()); if (rl_on()) { host_kill(RL_NO_WINDOW); }
        g_headless = true;
        return;
    }
    {   // the shape of the desktop first: Match my display and the window's size depend on it
        SDL_DisplayMode m{}; const int di = std::min(g_settings.display, std::max(0, SDL_GetNumVideoDisplays() - 1));
        if (SDL_GetDesktopDisplayMode(di, &m) == 0 && m.w > 0 && m.h > 0) { g_display_aspect = (double)m.w / m.h; if (m.refresh_rate > 0) g_display_hz = m.refresh_rate; }
        settings_apply();
    }
    static const int WH[] = {720, 900, 1080, 1440}; int wh = WH[g_settings.window_size], ww = wh * 16 / 9;
    {   // fits the screen it opens on
        SDL_Rect b{}; const int di = std::min(g_settings.display, std::max(0, SDL_GetNumVideoDisplays() - 1));
        if (SDL_GetDisplayUsableBounds(di, &b) == 0 && b.w > 0) { const double k = std::min(1.0, std::min((b.w - 40) / (double)ww, (b.h - 60) / (double)wh)); ww = (int)(ww * k); wh = (int)(wh * k); }
    }
    if (const char* t = std::getenv("MVP_WIN")) std::sscanf(t, "%dx%d", &ww, &wh);             // (tests: the window's exact size)
    // OpenGL 3.3 core (macOS: 3.2+ forward-compatible core gives 4.1)
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
#ifdef __APPLE__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
#endif
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    // graphics API: settings (Auto = Metal on Apple, else OpenGL); MVP_GPU_API=gl|metal|vulkan overrides
    int api = g_settings.gpu_api;
    if (const char* e = std::getenv("MVP_GPU_API")) api = !std::strcmp(e, "metal") ? 2 : !std::strcmp(e, "vulkan") ? 3 : !std::strcmp(e, "gl") ? 1 : 0;
#if defined(MVP_METAL)
    if (api == 0) api = 2;
#else
    extern bool gpu_avoid_gl(); if (api == 0 || api == 2) api = gpu_avoid_gl() ? 3 : 1;
#endif
    int hx, hy; const char* at = std::getenv("MVP_WINPOS"); const bool placed = at && std::sscanf(at, "%d,%d,%d,%d", &hx, &hy, &ww, &wh) == 4; s_hidden = at && !g_settings.fullscreen;       // started by the one before (frontend_div.inc)
    const Uint32 wflags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (s_hidden ? SDL_WINDOW_HIDDEN : 0);
    const int wpos = SDL_WINDOWPOS_CENTERED_DISPLAY(std::min(g_settings.display, std::max(0, SDL_GetNumVideoDisplays() - 1)));
#if defined(MVP_METAL)
    if (api == 2) {
        s_win = SDL_CreateWindow("MVP 27 College Baseball", wpos, wpos, ww, wh, wflags | SDL_WINDOW_METAL);
        if (s_win && (s_pres = presenter_metal_create(s_win))) g_gpu_api = GPU_API_METAL;
        else if (s_win) { SDL_DestroyWindow(s_win); s_win = nullptr; }
        else fprintf(stderr, "[metal] no window (%s) - using OpenGL\n", SDL_GetError());
    }
#endif
#ifdef MVP_VULKAN
    if (api == 3 && !s_pres) {
#ifdef __APPLE__
        const Uint32 vkflag = SDL_WINDOW_METAL;            // MoltenVK draws into the window's CAMetalLayer
#else
        const Uint32 vkflag = SDL_WINDOW_VULKAN;
#endif
        s_win = SDL_CreateWindow("MVP 27 College Baseball", wpos, wpos, ww, wh, wflags | vkflag);
        if (s_win && (s_pres = presenter_vk_create(s_win))) g_gpu_api = GPU_API_VULKAN;
        else if (s_win) { SDL_DestroyWindow(s_win); s_win = nullptr; }
        else fprintf(stderr, "[vulkan] no window (%s) - using OpenGL\n", SDL_GetError());
    }
#endif
    if (!s_pres) {
        s_win = SDL_CreateWindow("MVP 27 College Baseball", wpos, wpos, ww, wh, wflags | SDL_WINDOW_OPENGL);
        if (s_win && (s_pres = presenter_gl_create(s_win))) g_gpu_api = GPU_API_GL;
    }
    if (!s_pres) {
        if (s_win) SDL_DestroyWindow(s_win);
        s_win = SDL_CreateWindow("MVP 27 College Baseball", wpos, wpos, ww, wh, SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
        if (s_win) s_pres = presenter_sdl_create(s_win);
    }
    if (!s_win || !s_pres) {
        fprintf(stderr, "no window (%s) - running headless\n", SDL_GetError());
        if (rl_on()) { host_kill(RL_NO_WINDOW); } SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "MVP 27 College Baseball", "The game could not open a window. Install the newest driver for your graphics card and start the game again.", nullptr);
        g_headless = true; return; }
    rlog("video", "presenter: %s", s_pres->name());
    build_pages();
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i)) { s_pad = SDL_GameControllerOpen(i); break; }
    s_pad_used = s_pad || rl_pad();                   // (the right buttons from the first picture on)
    if (placed) SDL_SetWindowPosition(s_win, hx, hy);
    s_cur_vsync = !g_settings.vsync;                  // force the first apply
    s_cur_display = std::min(g_settings.display, std::max(0, SDL_GetNumVideoDisplays() - 1));
    apply_video();
    div_load(); if (g_quick) s_boot_t = host_time_ns();
}

// ---------------------------------------------------------------- the pages of their own: saves, mods, about
static std::string iso_time(std::filesystem::file_time_type t) {                                   // local date and time of a file
    const auto s = std::chrono::time_point_cast<std::chrono::system_clock::duration>(t - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
    const time_t c = std::chrono::system_clock::to_time_t(s); char b[40]; const tm* l = localtime(&c); if (!l) return ""; strftime(b, sizeof b, "%b ", l); const size_t n = std::strlen(b); snprintf(b + n, sizeof b - n, "%d, %d  %d:%02d %s", l->tm_mday, l->tm_year + 1900, (l->tm_hour + 11) % 12 + 1, l->tm_min, l->tm_hour < 12 ? "AM" : "PM"); return b;
}
static std::string stamp() { const time_t c = time(nullptr); char b[40]; strftime(b, sizeof b, "%Y-%m-%d %H.%M.%S", localtime(&c)); return b; }
static std::string read_text(const std::string& path) { std::string j; if (FILE* f = fopen(path.c_str(), "rb")) { char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) j.append(b, n); fclose(f); } return j; }
static std::string json_str(const std::string& j, const char* key) {
    size_t p = j.find(std::string("\"") + key + "\""); if (p == std::string::npos) return "";
    p = j.find(':', p); if (p == std::string::npos) return "";
    p = j.find('"', p); std::string out; if (p != std::string::npos) for (p++; p < j.size() && j[p] != '"'; p++) { if (j[p] == '\\' && p + 1 < j.size()) p++; out += j[p]; }
    return out;
}
// opens a folder in the system's file manager
static void open_folder(const std::string& dir) {
    std::error_code ec; std::filesystem::create_directories(dir, ec); std::string p = std::filesystem::absolute(dir, ec).lexically_normal().generic_string(), u = p.empty() || p[0] != '/' ? "file:///" : "file://";
    for (unsigned char c : p) { char b[4]; if (std::isalnum(c) || c > 127 || std::strchr("/:._-~", c)) u += (char)c; else { snprintf(b, sizeof b, "%%%02X", c); u += b; } }
    if (SDL_OpenURL(u.c_str()) != 0) toast(p);
}
static void report_now() { std::string dir; const bool ok = report_bug(dir); if (dir.empty()) { toast(ok ? "The report is open in your browser" : "Your browser did not open"); return; } open_folder(dir); toast(ok ? "The report is open in your browser. Drag the log into it" : "Your browser did not open. The log is in " + short_path(dir, 40)); }
static std::string saves_dir() { const char* e = std::getenv("MVP_MEMCARDS"); return e ? e : "memcards"; }
// the name a save shows on the PS2: icon.sys, wide letters in Shift-JIS
static std::string save_title(const std::string& dir) {
    const std::string d = read_text(dir + "/icon.sys"); std::string s;
    for (size_t i = 0xc0; i + 1 < d.size() && i < 0xc0 + 66;) {
        const int a = (u8)d[i], b = (u8)d[i + 1]; if (!a) break;
        if (a < 0x80) { s += (char)a; i++; continue; }
        i += 2; const int c = a == 0x82 ? (b >= 0x4f && b <= 0x58 ? b - 0x4f + '0' : b >= 0x60 && b <= 0x79 ? b - 0x60 + 'A' : b >= 0x81 && b <= 0x9a ? b - 0x81 + 'a' : '?') : a == 0x81 ? (b == 0x40 ? ' ' : b == 0x44 ? '.' : b == 0x46 ? ':' : b == 0x5e ? '/' : b == 0x66 ? '\'' : b == 0x69 ? '(' : b == 0x6a ? ')' : b == 0x7c ? '-' : b == 0x95 ? '&' : '?') : '?'; s += (char)c;
    }
    if (s.rfind("MVP 07 ", 0) == 0) s = s.substr(7);
    return s;
}
static Page saves_page() {
    Page p{"Saves", "Memory Card", {}, 1}; std::error_code ec; std::vector<std::pair<std::filesystem::file_time_type, Item>> v;
    for (const char* root : {"", "/mvp27", "/mvp27-d2", "/mvp27-d3"}) for (int slot = 1; slot <= 2; slot++) for (auto it = std::filesystem::directory_iterator(saves_dir() + root + "/slot" + std::to_string(slot), ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        if (!it->is_directory(ec)) continue;
        const std::string dir = it->path().string(), id = it->path().filename().string(); std::string name = save_title(dir); uint64_t bytes = 0; auto t = std::filesystem::file_time_type::min();
        for (auto f = std::filesystem::directory_iterator(it->path(), ec); !ec && f != std::filesystem::directory_iterator(); f.increment(ec)) { bytes += f->file_size(ec); t = std::max(t, f->last_write_time(ec)); }
        const std::string when = iso_time(t); Item i{IT_INFO, name.empty() ? id : name, "Saved " + when + "\n" + human_bytes(bytes) + ", memory card slot " + std::to_string(slot) + (!*root ? "" : root[6] ? std::string("\nCollege Baseball 27, ") + (root[8] == '2' ? "Division II" : "Division III") : "\nCollege Baseball 27") + "\n\n" + id}; i.look = true; i.info = [when] { return when; }; v.push_back({t, i});
    }
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    p.items.push_back(button("Back Up All Saves", ACT_SAVES_COPY, "Copies the memory card into the memcards-backup folder, under today's date. Your saves stay where they are.", [n = v.size()] { return n == 1 ? std::string("1 Save") : std::to_string(n) + " Saves"; }));
    if (s_launcher) p.items.push_back(button("Restore a Backup", ACT_SAVES_BACK, "The game keeps the last ten states of your memory card, each one made after you saved. Go back to one of them here."));
    p.items.push_back(button("Open Saves Folder", ACT_OPEN_SAVES, "The memory card as a folder: one folder for each save. To bring one from another PC, put its folder in slot1."));
    if (v.empty()) p.items.push_back(info("No Saves Yet", [] { return std::string("The game makes them"); }));
    for (auto& i : v) p.items.push_back(i.second);
    return p;
}
static void open_page_kind(int kind);
static std::string many(int n, const char* what) { return std::to_string(n) + " " + what + (n == 1 ? "" : "s"); }
// a mod that comes as a disc image of its own (mod_iso.h): on or off, import, remove
static void mod_disc_rows(std::vector<Item>& v) {
    if (modiso_import_progress().running) {
        const bool pk = modiso_pack_waits(); v.push_back(button(pk ? "College Baseball 27" : "Import Mod Disc", ACT_MODDISC_IMPORT, pk ? "It is being put together with the files on your disc. This happens once and takes a few minutes." : "The mod is being copied into the game folder. You can look at the other pages meanwhile. Choose this row to stop it.",
            [] { const ModIsoProgress g = modiso_import_progress(); return g.step + "  " + std::to_string((int)(g.fraction * 100)) + "%"; })); return; }
    const ModIsoInfo m = modiso_state();
    if (m.installed && m.problem.empty()) {
        Item t = toggle("Mod Disc", &g_settings.mod_iso, m.name + "\n\n" + many(m.schools, "school") + ", " + std::to_string(m.new_schools) + " of them new\n" + many(m.ballparks, "ballpark") + ", " + std::to_string(m.new_ballparks) + " new\n" + many(m.conferences, "conference") + "\n" + human_bytes(m.bytes) +
            (m.divisions > 1 ? "\n\n" + std::to_string(m.divisions) + " divisions. Choose one with Division on the first page." : "") + "\n\nOff: the game of your own disc. The two have saves of their own."); t.fixed = true; v.push_back(t); }
    v.push_back(button("Import Mod Disc", ACT_MODDISC_IMPORT, !m.problem.empty() ? m.problem : m.installed ? "Choose a newer disc image of the mod. It takes the place of this one, your saves stay." :
        "Choose the disc image (.iso or .chd) of a mod of MVP 07 NCAA Baseball. Its schools, ballparks and uniforms are added to the game. Your own disc is needed too and stays as it is.", [bad = !m.problem.empty(), on = m.installed] { return std::string(bad ? "Needed Again" : on ? "Choose a Newer One" : "None Yet"); }));
    if (m.installed) v.push_back(button("Remove Mod Disc", ACT_MODDISC_REMOVE, "Deletes what was copied from the mod's disc image. The image itself and your saves stay."));
}
static Page mods_page() {
    Page p{"Mods", "What Changes the Game", {}, 2}; std::error_code ec; std::vector<Item> v; mod_disc_rows(p.items);
    for (const ModFolder& mf : mod_folders(true)) {
        if (modiso_folder(mf.path)) continue;                      // (the mod disc has its own rows)
        const std::string dir = mf.path, id = mf.id, j = read_text(dir + "/mod.json"); std::string name = json_str(j, "name"), text = json_str(j, "description"); size_t files = 0, pics = 0; uint64_t bytes = 0;
        for (auto f = std::filesystem::recursive_directory_iterator(mf.path, ec); !ec && f != std::filesystem::recursive_directory_iterator(); f.increment(ec)) if (f->is_regular_file(ec)) { bytes += f->file_size(ec); (f->path().extension() == ".png" ? pics : files)++; }
        ec.clear(); if (name.empty()) name = id;
        Item i{IT_TOGGLE, name, (text.empty() ? "A folder in mods. Its files are used instead of the ones on your disc." : text) + "\n\n" + std::to_string(pics) + (pics == 1 ? " picture, " : " pictures, ") + std::to_string(files) + (files == 1 ? " other file, " : " other files, ") + human_bytes(bytes)};
        i.options = {"Off", "On"}; i.fixed = true; i.get = [on = mf.on] { return (int)on; };
        i.set = [mf](int x) { std::string why; if (!mod_switch(mf, x != 0, why)) toast("Could not move the folder: " + why); s_pages_dirty = true; };      // off: the folder moves out of mods/
        v.push_back(i);
    }
    std::sort(v.begin(), v.end(), [](const Item& a, const Item& b) { return a.label < b.label; });
    if (v.empty()) p.items.push_back(info("No Mod Folders Yet", [] { return std::string("Put a mod's folder into mods"); }));
    for (Item& i : v) p.items.push_back(i);
    p.items.push_back(button("Open Mods Folder", ACT_OPEN_MODS, "A mod is a folder laid out like the disc (DATA/...), with a folder textures/replace for its pictures. Put it in here and it is on."));
    return p;
}
static Page about_page() {
    Page p{"About", "Version and Credits", {}, 3}; GameUpdate u; const bool newer = update_available(&u);
    if (newer) p.items.push_back(button("Get Version " + u.version, ACT_GET_UPDATE, ""));
    p.items.push_back(button("Report a Bug", ACT_REPORT, "")); p.items.push_back(button("Join the Discord", ACT_DISCORD, ""));
    p.items.push_back(button("Open Game Folder", ACT_OPEN_HOME, ""));
    p.items.push_back(info("Version", [] { return std::string(game_version()); }));
    p.items.push_back(info("Graphics", [] { return std::string(s_pres ? s_pres->name() : "none"); }));
    p.items.push_back(info("Game Disc", [] { return s_launch_ok ? std::string("SLUS-21582, checked") : std::string("Not chosen yet"); }));
    p.items.push_back(info("Game Folder", [] { std::error_code ec; return short_path(std::filesystem::current_path(ec).string(), 54); }));
    p.items.push_back(info("Settings File", [] { return short_path(settings_path(), 54); }));
    static const char* const C[][2] = {{"College Baseball 27", "@ElChibo"}, {"MVP 27 for PC", "@ElRipalda"}, {"Original Game", "MVP 07 NCAA Baseball, (c) 2007 Electronic Arts Inc."}, {"Button Icons", "Zacksly, CC BY 3.0"}, {"Edge Smoothing", "SMAA by Jimenez, Echevarria, Masia, Navarro and Gutierrez"}, {"Music and Pictures", "David Reid (dr_libs), Sean Barrett (stb)"}, {"Window and Controllers", "SDL2 by Sam Lantinga and contributors"}, {"All Credits", "CREDITS.txt in the game folder"}};
    for (auto& c : C) { const std::string t = c[1]; p.items.push_back(info(c[0], [t] { return t; })); }
    return p;
}

// ---------------------------------------------------------------- menu input
static int page_items() { return (int)s_pages[s_page].items.size(); }
static bool selectable(int i) { return i >= 0 && i < page_items() && (s_pages[s_page].items[i].type != IT_INFO || s_pages[s_page].items[i].look); }
static void choose(int i) { if (i != s_sel) { s_sel = i; s_sel_t = host_time_ns(); } }
static void move_sel(int d) {
    const int n = page_items(); int i = s_sel;
    for (int k = 0; k < n; k++) { i = (i + d + n) % n; if (selectable(i)) { choose(i); return; } }
}
static void change(Item& it, int d) {
    if (it.locked && it.on && !it.on()) return;                              // (not while a game is on)
    switch (it.type) {
    case IT_CHOICE: { int n = (int)it.options.size(); it.set((it.get() + d + n) % n); break; }
    case IT_TOGGLE: it.set(!it.get()); break;
    case IT_SLIDER: it.set(it.get() + d * it.step); break;
    default: return;
    }
    settings_changed(); apply_video();
}
static void open_page(int p) {
    s_page = (p + (int)s_pages.size()) % (int)s_pages.size();
    s_sel = 0; s_top = 0; s_scroll = 0; for (int i = 0; i < page_items(); i++) if (selectable(i)) { s_sel = i; break; }
    view_changed();
}
static int page_named(const char* name) { for (size_t i = 0; i < s_pages.size(); i++) if (s_pages[i].name == name) return (int)i; return -1; }
static void open_page_named(const char* name) { int i = page_named(name); if (i >= 0) { open_page(i); s_view = V_PAGE; } }
static Page field_page() {                                          // every button on the field, in the style the player has chosen
    Page p{"Buttons on the Field", g_settings.control_style ? "Control Style: The Show" : "Control Style: MVP 07"}; p.kind = 6; int n = 0; const FieldKey* t = control_table(n);
    for (int i = 0; i < n; i++) { Item it{IT_INFO, t[i].what, t[i].help}; it.info = [] { return std::string(); }; it.look = t[i].mvp != nullptr; it.keys = !t[i].mvp ? "-" : g_settings.control_style ? t[i].show : t[i].mvp; p.items.push_back(it); } return p;
}
// the copies of the saves, to go back to one (only before the game starts: while it runs, its own card is in use)
static Page backups_page() {
    Page p{"Backups", "Restore a Backup", {}, 7}; const std::vector<SaveBackup> v = backup_list(); if (v.empty()) p.items.push_back(info("No Backups Yet", [] { return std::string("The game makes one after you save"); }));
    static const char* const M[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    for (const SaveBackup& b : v) {
        int y, m, d, h, n, s; std::string when = b.when; if (std::sscanf(b.when.c_str(), "%d-%d-%d %d-%d-%d", &y, &m, &d, &h, &n, &s) == 6 && m >= 1 && m <= 12) { char t[60]; snprintf(t, sizeof t, "%s %d, %d  %d:%02d:%02d %s", M[m - 1], d, y, (h + 11) % 12 + 1, n, s, h < 12 ? "AM" : "PM"); when = t; }
        Item it = button(when, 0, many(b.saves, "save") + ", " + human_bytes(b.bytes) + (b.by_hand ? "\nYou made this backup." : "\nMade after you saved.") + "\n\nYour present saves are backed up before anything changes.", [k = b.saves] { return many(k, "Save"); });
        it.set = [b, when](int) { ask("Restore a Backup", "Your saves go back to " + when + ". The ones you have now are backed up first, so you can come back to them.", {"Restore", "Cancel"}, 1, [b](int k) { if (k) return; std::string why; const bool ok = backup_restore(b.dir, why); if (ok) open_page_kind(1); toast(ok ? "Your saves are restored" : why); }); };
        p.items.push_back(it);
    }
    return p;
}
static bool s_field_opens = false; std::atomic<bool> g_field_page{false};      // the game's own page about the controller has been opened (hle_page_open): ours comes instead of it
static Page make_page(int kind) { return kind == 7 ? backups_page() : kind == 6 ? field_page() : kind == 1 ? saves_page() : kind == 2 ? mods_page() : about_page(); }
static void open_page_kind(int kind) {
    for (size_t i = s_pages.size(); i-- > 0;) if (s_pages[i].kind) s_pages.erase(s_pages.begin() + i);
    s_pages.push_back(make_page(kind)); open_page((int)s_pages.size() - 1); s_view = V_PAGE;
}
static void go_hub() { settings_keep(true); s_view = V_HUB; view_changed(); }
extern void snd_audio_pause(bool);
#include "frontend_div.inc"
static void hub_activate(int i) {
    switch (hub_rows()[i].id) {
    case R_DIV: div_open(); break;
    case R_PLAY: s_action = s_launcher ? ACT_PLAY : ACT_RESUME; break;
    case R_SETTINGS: open_page(0); s_view = V_PAGE; break;
    case R_CONTROLS: open_page_named("Controls"); break;
    case R_SAVES: open_page_kind(1); break;
    case R_MODS: open_page_kind(2); break;
    case R_ABOUT: open_page_kind(3); break;
    case R_DISC: setup_open(0, false); break;
    case R_SHOT: s_action = ACT_SHOT; break;
    case R_QUIT: s_action = ACT_QUIT; break;
    }
}
static void next_section(int d) {                                  // L1, R1: the next tab
    if (s_pages[s_page].kind) return;
    int p = s_page; do p = (p + d + (int)s_pages.size()) % (int)s_pages.size(); while (s_pages[p].kind); open_page(p);
}
// ---- the controls
static void bind_set(int col, int i, int v) {                      // a key that something else has swaps places with the old one
    int* a = col ? g_settings.pad : g_settings.key; const int n = col ? (int)BIND_PADS : (int)BIND_COUNT;
    for (int j = 0; j < n; j++) if (j != i && a[j] == v) a[j] = a[i];
    a[i] = v; settings_changed();
}
static void bind_start(int i, int col) {
    if (col && i >= BIND_PADS) return;
    if (col && !s_pad) { toast("Connect a controller first"); return; }
    s_bind = i; s_bind_col = col; s_bind_t = host_time_ns();
}
static void set_default(int i) {                                   // the chosen setting back to its default
    Item& it = s_pages[s_page].items[i];
    if (it.type == IT_BIND) { const Settings d; if (s_bind_col && it.bind < BIND_PADS) bind_set(1, it.bind, d.pad[it.bind]); else bind_set(0, it.bind, d.key[it.bind]); return; }
    if (it.fixed || !it.get || it.type == IT_BUTTON) return;
    if (it.locked && it.on && !it.on()) return; const Settings now = g_settings; g_settings = Settings(); const int v = it.get(); g_settings = now; it.set(v); settings_changed(); apply_video();
}
static void dialog_nav(int key) {
    const int n = (int)s_dlg.rows.size();
    if (key == 0 || key == 1) { s_dlg.sel = (s_dlg.sel + (key ? 1 : n - 1)) % n; s_sel_t = host_time_ns(); }
    else if (key == 4 || key == 5) { s_dlg.open = false; const auto f = s_dlg.done; if (key == 4 && f) f(s_dlg.sel); s_sel_t = host_time_ns(); }
}
static void ask_reset_page();
static void menu_nav(int key) {    // 0 up 1 down 2 left 3 right 4 ok 5 back 6 next tab 7 previous tab 8 default 9 the whole page
    if (s_bind >= 0) { if (key == 5) s_bind = -1; return; }
    if (s_dlg.open) { dialog_nav(key); return; }
    if (s_view == V_SETUP) { setup_nav(key); return; }
    if (s_view == V_DIV) { div_nav(key); return; }
    if (s_view == V_HUB) {
        const int n = (int)hub_rows().size();
        switch (key) {
        case 0: s_hub_sel = (s_hub_sel + n - 1) % n; s_sel_t = host_time_ns(); break;
        case 1: s_hub_sel = (s_hub_sel + 1) % n; s_sel_t = host_time_ns(); break;
        case 4: hub_activate(s_hub_sel); break;
        case 5: if (!s_launcher) s_action = ACT_RESUME; else ask("Quit", "Close the launcher?", {"Quit", "Stay"}, 0, [](int i) { if (!i) s_action = ACT_QUIT; }); break;
        default: break;
        }
        return;
    }
    if (key == 9) { ask_reset_page(); return; }
    if (key == 5) { if (s_from && !s_pages[s_page].kind) { s_action = ACT_RESUME; return; } if (s_pages[s_page].kind == 7) { open_page_kind(1); return; } if (s_pages[s_page].kind == 6) { if (s_field_opens) s_action = ACT_RESUME; else open_page_named("Controls"); return; } go_hub(); return; }
    if (key == 6 || key == 7) { next_section(key == 6 ? 1 : -1); return; }
    if (key == 0 || key == 1) { move_sel(key ? 1 : -1); return; }
    if (!selectable(s_sel)) return;
    Item& it = s_pages[s_page].items[s_sel];
    if (key == 8) { set_default(s_sel); return; }
    if (it.type == IT_BIND) { if (key == 4) bind_start(it.bind, it.bind < BIND_PADS ? s_bind_col : 0); else s_bind_col = key == 3; return; }
    if (it.type == IT_BUTTON) { if (key == 4) it.set(0); return; }
    if (key != 4 || it.type != IT_SLIDER) change(it, key == 2 ? -1 : 1);
}
static int s_drag_item = -1;
static void menu_mouse(float x, float y, bool click, bool drag) {
    if (s_bind >= 0 && click) { for (const Hit& h : s_hits) if (inside(h, x, y) && h.kind == HIT_NAV) menu_nav(h.a); return; }
    for (size_t n = s_hits.size(); n-- > 0;) {
        const Hit h = s_hits[n];
        if (!inside(h, x, y) && !(drag && h.kind == HIT_SLIDER && h.a == s_drag_item)) continue;
        if (drag && h.kind != HIT_SLIDER) continue;
        if (!click && !drag) {                                       // the row under the pointer is the chosen one
            switch (h.kind) {
            case HIT_DIV: if (s_div_sel != h.a) { s_div_sel = h.a; s_sel_t = host_time_ns(); } break;
            case HIT_HUB: if (s_hub_sel != h.a) { s_hub_sel = h.a; s_sel_t = host_time_ns(); } break;
            case HIT_BIND: s_bind_col = h.b; choose(h.a); break;
            case HIT_ROW: case HIT_LESS: case HIT_MORE: case HIT_SLIDER: if (selectable(h.a)) choose(h.a); break;
            case HIT_DIALOG: if (s_dlg.sel != h.a) { s_dlg.sel = h.a; s_sel_t = host_time_ns(); } break;
            case HIT_SETUP: if (s_setup_btn != h.a) { s_setup_btn = h.a; s_sel_t = host_time_ns(); } break;
            case HIT_FEATURE: if (s_feat_sel != h.a || s_setup_btn >= 0) { s_feat_sel = h.a; s_setup_btn = -1; s_sel_t = host_time_ns(); } break;
            }
            return;
        }
        switch (h.kind) {
        case HIT_NAV: menu_nav(h.a); return;
        case HIT_DIALOG: s_dlg.sel = h.a; dialog_nav(4); return;
        case HIT_HUB: s_hub_sel = h.a; hub_activate(h.a); return;
        case HIT_DIV: s_div_sel = h.a; div_choose(h.a); return;
        case HIT_TAB: open_page(h.a); return;
        case HIT_SETUP: case HIT_FEATURE: case HIT_GROUP: setup_click(h); return;
        case HIT_BIND: choose(h.a); bind_start(s_pages[s_page].items[h.a].bind, h.b); return;
        case HIT_LESS: case HIT_MORE: choose(h.a); change(s_pages[s_page].items[h.a], h.kind == HIT_LESS ? -1 : 1); return;
        case HIT_SLIDER: {                                            // set from the position
            Item& it = s_pages[s_page].items[h.a]; choose(h.a); s_drag_item = h.a;
            const float f = std::min(1.0f, std::max(0.0f, (x - h.x - 14 * S) / (h.w - 28 * S))); it.set(it.lo + (int)std::lround(f * (it.hi - it.lo) / it.step) * it.step); settings_changed(); apply_video(); return; }
        case HIT_ROW: { if (!selectable(h.a)) return; choose(h.a); Item& it = s_pages[s_page].items[h.a]; if (it.type == IT_BUTTON) it.set(0); else if (it.type == IT_TOGGLE) change(it, 1); return; }
        }
        return;
    }
}
static void to_drawable(int wx, int wy, float& x, float& y) {
    int ww, wh, dw, dh; SDL_GetWindowSize(s_win, &ww, &wh); s_pres->drawable_size(dw, dh);
    x = ww ? wx * (float)dw / ww : (float)wx; y = wh ? wy * (float)dh / wh : (float)wy;
}

// ---------------------------------------------------------------- game input
static void take_screenshot() {
    std::error_code ec; std::filesystem::create_directories("screenshots", ec); const std::string p = "screenshots/MVP 27 " + stamp() + ".png";
    toast(gs_screenshot(p.c_str()) ? "Screenshot saved: " + p : "There is no picture to save yet");
}
#include "frontend_photo.inc"
static void handle_common_key(int sc) {
    if (sc == SDL_SCANCODE_F9) photo_key();
    if (sc != SDL_SCANCODE_F11 && sc != SDL_SCANCODE_F2 && sc != SDL_SCANCODE_F12) return; Loan loan;
    if (sc == SDL_SCANCODE_F11) { g_settings.fullscreen = !g_settings.fullscreen; apply_video(); settings_changed(); }
    if (sc == SDL_SCANCODE_F2) { g_settings.show_fps = (g_settings.show_fps + 1) % 3; settings_changed(); }
    if (sc == SDL_SCANCODE_F12) take_screenshot();
}
// Pause in the background: stay inside this vsync (the game, its timers and sound stop) until the window is back
struct OwnWait { static inline int deep = 0; const u64 t0 = host_time_ns(); OwnWait() { deep++; } ~OwnWait() { extern u64 g_own_wait_ns; if (!--deep) g_own_wait_ns += host_time_ns() - t0; } };      // (ee_kernel.cpp, deliver_events)
static void pause_until_focus() {
    OwnWait own;
    extern void snd_audio_pause(bool);
    snd_audio_pause(true); g_fast_forward = false; feel_rest();
    rlog("ui", "window in the background: paused");
    for (;;) {
        SDL_Event e;
        int got = 0; window_do("events", [&] { got = SDL_WaitEventTimeout(&e, 250); }); if (!got) continue;
        if (e.type == SDL_QUIT) { settings_keep(true); host_end("window closed"); }
        if (e.type == SDL_WINDOWEVENT && (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED)) break;
        if (e.type == SDL_WINDOWEVENT && (e.window.event == SDL_WINDOWEVENT_EXPOSED || e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED)) present(false);
    }
    snd_audio_pause(false);
    rlog("ui", "window back: resumed");
}
static void run_menu();
static bool s_tap_key[SDL_NUM_SCANCODES], s_tap_pad[2][SDL_CONTROLLER_BUTTON_MAX];      // pressed since the last look, maybe released again already: a quick tap must not get lost
static int pad_kind(SDL_GameController* c) {
    if (!c) return PIC_PS; switch (SDL_GameControllerGetType(c)) { case SDL_CONTROLLER_TYPE_PS3: case SDL_CONTROLLER_TYPE_PS4: case SDL_CONTROLLER_TYPE_PS5: case SDL_CONTROLLER_TYPE_VIRTUAL: return PIC_PS; default: return PIC_XBOX; }
}
static int s_last_port = 0;                        // whose controller was used last
static void pics_tick() { extern bool gs_menu_open(), bc_game_on(); pad_pics_tick(s_pad_used, !s_pad && rl_pad() ? rl_pad() == 1 ? PIC_PS : PIC_XBOX : pad_kind(s_last_port && s_pad2 ? s_pad2 : s_pad), !s_launcher && (gs_menu_open() || !bc_game_on())); }
static SDL_JoystickID pad_id(SDL_GameController* c) { return c ? SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(c)) : -1; }
// Controllers come and go: looked at once a second and whenever one is plugged in or out. The first one is player 1, the second one player 2.
static void pads_scan(bool now) {
    static u64 at = 0; const u64 t = host_time_ns(); if (!now && t - at < 1000000000ull) return; at = t;
    for (SDL_GameController** p : {&s_pad, &s_pad2}) if (*p && !SDL_GameControllerGetAttached(*p)) { SDL_GameController* const gone = *p; *p = nullptr; s_pad_used = false; pad_devices(s_pad, s_pad2, false); SDL_GameControllerClose(gone); }
    for (int i = 0; i < SDL_NumJoysticks() && !(s_pad && s_pad2); i++) {
        const SDL_JoystickID j = SDL_JoystickGetDeviceInstanceID(i); if (!SDL_IsGameController(i) || j == pad_id(s_pad) || j == pad_id(s_pad2)) continue;
        SDL_GameController* c = SDL_GameControllerOpen(i); if (!c) continue;
        (s_pad ? s_pad2 : s_pad) = c;
        rlog("pad", "player %d: %s", c == s_pad ? 1 : 2, SDL_GameControllerName(c) ? SDL_GameControllerName(c) : "controller");
    }
}
static bool pad_held(int n, int b) {               // player n's controller, a button by its number in the settings (100, 101: the triggers)
    SDL_GameController* c = n ? s_pad2 : s_pad; if (!c) return false;
    if (b >= 100) return SDL_GameControllerGetAxis(c, b == 100 ? SDL_CONTROLLER_AXIS_TRIGGERLEFT : SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 8000;
    return b >= 0 && b < SDL_CONTROLLER_BUTTON_MAX && (s_tap_pad[n][b] || SDL_GameControllerGetButton(c, (SDL_GameControllerButton)b));
}
static void pad_sticks(SDL_GameController* c, int st[4]) {        // left x y, right x y (0..255), where they are pushed out of the middle
    static const SDL_GameControllerAxis ax[4] = {SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY, SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY};
    for (int k = 0; k < 4; k += 2) {
        const int x = (SDL_GameControllerGetAxis(c, ax[k]) + 32768) >> 8, y = (SDL_GameControllerGetAxis(c, ax[k + 1]) + 32768) >> 8;
        const int dz = k ? 0x18 : 0x20; if (std::abs(x - 128) > dz || std::abs(y - 128) > dz) { st[k] = x; st[k + 1] = y; }
    }
}
static u64 s_cursor_t = 1;                         // when the mouse last moved (0: the pointer is hidden)
static u16 s_esc = 0, s_enter = 0;                 // what Esc and Enter mean until they are let go
// Enter and Esc in the game: the button they stand for right now, 0: none. A key the player has bound himself only does what he wants of it
static u16 key_means(bool enter) {
    extern bool gs_menu_open(), gs_main_menu(), g_on_field, g_movie_skip; const int sc = enter ? SDL_SCANCODE_RETURN : SDL_SCANCODE_ESCAPE; for (int k : g_settings.key) if (k == sc) return 0;
    if (gs_menu_open()) return enter ? PAD_CROSS : gs_main_menu() ? 0 : g_settings.menu_back ? PAD_TRIANGLE : PAD_CIRCLE; if (enter) return g_on_field ? 0 : PAD_START; return g_on_field ? PAD_START : 0;
}
// The main menu's last line, "Exit", and the question behind it are ours (drawn in scorebook.inc): the game knows seven lines and goes round from the last to the first. While ours is chosen, or the
// question is open, it gets none of the buttons. True: the sticks don't count for the game either
static bool s_exit_esc = false;
static bool exit_line(u16& b, u16& b2, int y1, int y2) {
    extern std::atomic<int> g_exit_row, g_exit_box, g_front_row, g_front_aim; extern bool sb_front_on(u64), gs_main_menu(); extern void sb_pressed(); extern u64 g_gs_frame; static bool wu = true, wd = true, wx = true, wo = true, hush = false; static u64 held = 0, aimed = 0; static u16 key = 0;
    if (!gs_main_menu() || g_quick) { if (!sb_front_on(g_gs_frame + 1)) g_exit_row = g_exit_box = 0; g_front_aim = -1; wu = wd = wx = wo = true; hush = s_exit_esc = false; return false; }
    const u16 all = b | b2; const bool u = (all & PAD_UP) || y1 < 60 || y2 < 60, d = !u && ((all & PAD_DOWN) || y1 > 200 || y2 > 200), x = (all & PAD_CROSS) != 0, o = (all & (PAD_CIRCLE | PAD_TRIANGLE)) || s_exit_esc; s_exit_esc = false; const bool up = u && !wu, dn = d && !wd, ok = x && !wx, no = o && !wo; const u64 t = host_time_ns(); if (up || dn) held = t; const bool on = (u || d) && t - held > 380000000ull;
    const int row = g_front_row;
    if (g_front_aim >= 0) {                                               // the game is on its way round to its other end: it gets the button until it has moved; the line he sees is there already (scorebook.inc), and what he presses meanwhile counts as soon as the game has arrived
        if (!u) wu = false; if (!d) wd = false; if (!x) wx = false; if (!o) wo = false; if (!(u || d || x || o)) hush = false;
        const bool there = row == g_front_aim || t - aimed > 700000000ull; if (there) g_front_aim = -1; b = there ? 0 : key; b2 = 0; return true;
    }
    wu = u; wd = d; wx = x; wo = o; bool eat = hush;
    if (g_exit_box) {
        eat = true; if (up || dn) g_exit_box = g_exit_box == 1 ? 2 : 1; else if (ok) { sb_pressed(); if (g_exit_box == 1) { settings_keep(true); host_end("quit from the main menu"); } g_exit_box = 0; } else if (no) g_exit_box = 0;
    } else if (g_exit_row) {                                              // up: to the game's last line, down: to its first; if it stands at the other end it gets the button and goes round by itself
        eat = true; if (up || dn) { g_exit_row = 0; if (row == (up ? 0 : 6)) { g_front_aim = up ? 6 : 0; key = up ? PAD_UP : PAD_DOWN; aimed = t; } } else if (ok) { sb_pressed(); g_exit_box = 2; }
    } else if (!hush && ((d && row == 6) || (u && row == 0))) { if (up || dn || on) { g_exit_row = 1; held = t; } eat = true; }
    hush = eat && (u || d || x || o || (all & PAD_START)); if (!eat) return false; b &= PAD_SELECT; b2 &= PAD_SELECT; return true;
}
#include "frontend_opts.inc"
static void poll_input() {
    SDL_Event e;
    while (next_event(&e)) {
        switch (e.type) {
        case SDL_QUIT: photo_close(); settings_keep(true); host_end("window closed");
        case SDL_WINDOWEVENT:
            if (e.window.event == SDL_WINDOWEVENT_MOVED || e.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED) update_display_info();
            if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST && !g_quick && g_settings.pause_unfocused && s_gui_test < 0 && s_win_shot_frame < 0 && !std::getenv("MVP_NO_PAUSE")) { pause_until_focus(); return; }
            break;
        case SDL_KEYDOWN:
            if (e.key.repeat) break;
            s_pad_used = false; s_tap_key[e.key.keysym.scancode] = true; pad_key_tap(e.key.keysym.scancode); if (g_quick) break;
            if (g_photo && (e.key.keysym.scancode == SDL_SCANCODE_ESCAPE || e.key.keysym.scancode == SDL_SCANCODE_F1)) { photo_leave(); break; }
            if (extern std::atomic<int> g_exit_box; e.key.keysym.scancode == SDL_SCANCODE_ESCAPE && g_exit_box) { s_exit_esc = true; break; }
            if (e.key.keysym.scancode == SDL_SCANCODE_ESCAPE && (s_esc = key_means(false))) break;      // (back in the game's menus, the pause on the field)
            if (e.key.keysym.scancode == SDL_SCANCODE_ESCAPE || e.key.keysym.scancode == SDL_SCANCODE_F1) { run_menu(); return; }
            if (e.key.keysym.scancode == SDL_SCANCODE_RETURN && !(e.key.keysym.mod & KMOD_ALT)) s_enter = key_means(true);
            handle_common_key(e.key.keysym.scancode);
            break;
        case SDL_CONTROLLERBUTTONDOWN:
            s_pad_used = true; if (e.cbutton.button < SDL_CONTROLLER_BUTTON_MAX) s_tap_pad[e.cbutton.which == pad_id(s_pad2)][e.cbutton.button] = true;
            if (!g_quick && (e.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE ||
                (e.cbutton.button == SDL_CONTROLLER_BUTTON_START && s_pad && SDL_GameControllerGetButton(s_pad, SDL_CONTROLLER_BUTTON_BACK)) ||
                (e.cbutton.button == SDL_CONTROLLER_BUTTON_BACK && s_pad && SDL_GameControllerGetButton(s_pad, SDL_CONTROLLER_BUTTON_START)))) {
                if (g_photo) { photo_leave(); break; }
                run_menu(); return;
            }
            break;
        case SDL_CONTROLLERDEVICEADDED: case SDL_CONTROLLERDEVICEREMOVED: pads_scan(true); break;
        case SDL_MOUSEMOTION: s_cursor_t = host_time_ns(); SDL_ShowCursor(SDL_ENABLE); break;
        }
    }
    if (s_cursor_t && host_time_ns() - s_cursor_t > 2000000000ull) { s_cursor_t = 0; SDL_ShowCursor(SDL_DISABLE); }          // no mouse pointer over the game
    const Uint8* k = SDL_GetKeyboardState(nullptr); const int* K = g_settings.key;
    auto held = [&](int b) { return K[b] > 0 && K[b] < SDL_NUM_SCANCODES && (s_tap_key[K[b]] || pad_key_held(b)); };
    g_fast_forward = held(BIND_FAST) && !g_quick;
    static const u16 bit[BIND_PADS] = {PAD_CROSS, PAD_CIRCLE, PAD_SQUARE, PAD_TRIANGLE, PAD_L1, PAD_R1, PAD_L2, PAD_R2, PAD_L3, PAD_R3, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_START, PAD_SELECT};
    pads_scan(false); feel_send(s_pad, s_pad2); pad_devices(s_pad, s_pad2, SDL_GetKeyboardFocus() == s_win); pad_pump(); const PadSnap in1 = pad_look(0), in2 = pad_look(1);
    u16 b = in1.buttons, b2 = in2.buttons; for (int i = 0; i < BIND_PADS; i++) { const bool st = i == BIND_START; if (held(i) || (!st && pad_held(0, g_settings.pad[i]))) b |= bit[i]; if (!st && pad_held(1, g_settings.pad[i])) b2 |= bit[i]; }      // (START of a controller may be half of what opens the settings: pad_time.cpp)
    if (extern bool pad_menu_chord(); pad_menu_chord() && !g_quick) { if (g_photo) photo_leave(); else run_menu(); return; }
    if (s_esc) { if (k[SDL_SCANCODE_ESCAPE] || s_tap_key[SDL_SCANCODE_ESCAPE]) b |= s_esc; else s_esc = 0; } if (s_enter) { if (k[SDL_SCANCODE_RETURN] || s_tap_key[SDL_SCANCODE_RETURN]) b |= s_enter; else s_enter = 0; }
    if (const int l = pad_last_used(); l >= 0) { s_pad_used = l > 0; if (l) s_last_port = l - 1; } pics_tick();
    const bool photo = photo_input(held, b | b2); if (photo) b = b2 = 0;
    if (g_quick) b = b2 = 0;
    {   // CPU against CPU (hle.cpp, nav_side): down, then X, for the page with the teams
        extern std::atomic<int> g_tap_run; if (int t = g_tap_run) { b = t > 8 && t < 16 ? PAD_DOWN : t > 40 && t < 48 ? PAD_CROSS : 0; g_tap_run = t < 60 ? t + 1 : 0; }
    }
    extern std::string g_page_name; const bool one_row = g_page_name == "fes_eaextras_menu.fel";
    {   // EA Sports Extras: the credits are the game's own line, "Report a Bug" below it is ours
        extern std::atomic<int> g_extra_row; extern bool sb_front_on(u64); extern u64 g_gs_frame; static bool ws = false, wx = true; const int ly = in1.stick[1]; const bool up = (b & PAD_UP) || ly < 60, dn = (b & PAD_DOWN) || ly > 200, x = (b & PAD_CROSS) != 0;
        if (!one_row) g_extra_row = 0, wx = true; else { if ((up || dn) && !ws) g_extra_row = !g_extra_row; if (g_extra_row) { if (x && !wx && sb_front_on(g_gs_frame + 1)) { extern void sb_pressed(); sb_pressed(); report_now(); } b &= ~(PAD_CROSS | PAD_START); } wx = x; } ws = up || dn;
    }
    const bool still = exit_line(b, b2, in1.stick[1], in2.stick[1]) | opt_line(b, b2, in1.stick[1], in2.stick[1]) | pause_line(b, b2, in1.stick[1], in2.stick[1]);
    if (one_row) b &= ~(PAD_UP | PAD_DOWN), b2 &= ~(PAD_UP | PAD_DOWN);      // only the credits are left there: two films of 2006 for other games are not in the list any more
    {   // Create alone in the main menu: the page with the divisions
        static bool was = false, combo = false; const bool h = (b & PAD_SELECT) != 0; if (h && !was) combo = false; if (b & PAD_START) combo = true;
        extern std::atomic<int> g_exit_box; static bool side = true; const u16 lr = (b | b2) & (PAD_L1 | PAD_R1); const bool on = div_chip_wanted() && !g_exit_box, turn = on && lr && !side; side = lr != 0 || !on; const bool open = turn || on && was && !h && !combo; was = h; if (on) b &= ~(PAD_SELECT | PAD_L1 | PAD_R1), b2 &= ~(PAD_SELECT | PAD_L1 | PAD_R1);
        s_div_turn = !turn ? 0 : lr & PAD_R1 ? 1 : -1;
        if (open) { s_div_opens = true; std::memset(s_tap_key, 0, sizeof s_tap_key); std::memset(s_tap_pad, 0, sizeof s_tap_pad); run_menu(); return; }
    }
    {   // START chooses nothing in the main menu and the menus like it: that is what cross is for. One that was pressed there counts for nothing until it is let go
        extern bool sb_front_on(u64), gs_main_menu(); extern u64 g_gs_frame; const bool front = sb_front_on(g_gs_frame + 1) || gs_main_menu(); static bool eat[2] = {}; int i = 0; for (u16* p : {&b, &b2}) { if (!(*p & PAD_START)) eat[i] = false; else if (front) eat[i] = true; if (eat[i]) *p &= (u16)~PAD_START; i++; }
    }
    if (g_field_page.exchange(false) && !g_quick && !s_launcher) { s_field_opens = true; std::memset(s_tap_key, 0, sizeof s_tap_key); std::memset(s_tap_pad, 0, sizeof s_tap_pad); run_menu(); extern void pad_script_press(const char*, u64); pad_script_press("TRIANGLE", 4); return; }
    {   // the pause menu: circle goes back to the game, like START; triangle has nothing to do there
        extern std::atomic<bool> g_pause_root; static bool back[2] = {}, was[2] = {}; int i = 0; for (u16* p : {&b, &b2}) { const bool c = (*p & PAD_CIRCLE) != 0; if (c && !was[i] && g_pause_root) back[i] = true; if (!c) back[i] = false; was[i] = c; if (back[i]) *p = (u16)((*p & ~PAD_CIRCLE) | (g_pause_root ? PAD_START : 0)); if (g_pause_root) *p &= (u16)~PAD_TRIANGLE; i++; }
    }
    // Menus go back with circle (setting menu_back): it and triangle change places while one is open. A button that was pressed before the change
    // keeps its meaning until it is let go, or going back to the game would be the first throw
    extern bool gs_menu_swap(); static bool swap[2] = {false, false}; int n = 0;
    for (u16* p : {&b, &b2}) { bool& w = swap[n++]; if (!(*p & (PAD_CIRCLE | PAD_TRIANGLE))) w = gs_menu_swap(); else if (w) *p = (u16)((*p & ~(PAD_CIRCLE | PAD_TRIANGLE)) | (*p & PAD_CIRCLE ? PAD_TRIANGLE : 0) | (*p & PAD_TRIANGLE ? PAD_CIRCLE : 0)); }
    auto stick = [&](int less, int more) { const bool l = held(less), m = held(more); return l == m ? 0x80 : l ? 0x00 : 0xff; };
    {   // on the field: the game reads the controllers once more itself, as late as it can be (hle_pad_read); everywhere else what is found here counts
        extern std::atomic<bool> g_pause_root; extern std::atomic<int> g_tap_run; extern bool g_on_field; g_pad_late = g_on_field && !photo && !g_quick && !one_row && !g_pause_root && !g_tap_run && !swap[0] && !swap[1] && !gs_menu_swap(); if (g_pad_late) b = control_style(0, b), b2 = control_style(1, b2);
    }
    int st[4] = {stick(BIND_LS_LEFT, BIND_LS_RIGHT), stick(BIND_LS_UP, BIND_LS_DOWN), stick(BIND_RS_LEFT, BIND_RS_RIGHT), stick(BIND_RS_UP, BIND_RS_DOWN)};
    if (s_pad) pad_sticks(s_pad, st); if (photo) for (int& v : st) v = 0x80;
    std::memset(s_tap_key, 0, sizeof s_tap_key); std::memset(s_tap_pad, 0, sizeof s_tap_pad);
    g_pad[0].connected = true;
    g_pad[0].buttons = b; g_pad[0].lx = (u8)st[0]; g_pad[0].ly = one_row || still ? 128 : (u8)st[1]; g_pad[0].rx = (u8)st[2]; g_pad[0].ry = (u8)st[3];
    int s2[4] = {0x80, 0x80, 0x80, 0x80};
    g_pad[1].connected = s_pad2 != nullptr; if (static const char* const second = std::getenv("MVP_PAD2"); second) if (FILE* f = std::fopen(second, "r")) { std::fclose(f); g_pad[1].connected = true; }      /* (tests: a second controller for as long as that file is there) */ g_pad[1].buttons = b2; if (s_pad2 && !photo) pad_sticks(s_pad2, s2);
    g_pad[1].lx = (u8)s2[0]; g_pad[1].ly = one_row || still ? 128 : (u8)s2[1]; g_pad[1].rx = (u8)s2[2]; g_pad[1].ry = (u8)s2[3];
}

// ---------------------------------------------------------------- launcher
#include "iop.h"
static void launcher_check(const std::string& path, bool extract) {
    s_launch_iso = path; s_launch_ok = false;
    if (path.empty()) { s_launch_msg.clear(); return; }
    if (!file_exists(path)) { s_launch_msg = "The disc image " + path + " can't be found any more. Choose it again."; return; }
    std::string err = iso_check_game(path.c_str(), extract || !file_exists(s_launch_elf) ? s_launch_elf.c_str() : nullptr);
    s_launch_ok = err.empty();
    s_launch_msg = s_launch_ok ? (extract ? "Ready" : "") : err;
}
static void launcher_import(const std::string& p) {
    if (p.empty()) return;
    std::error_code ec; std::string abs = p;
    try { abs = std::filesystem::absolute(p, ec).string(); if (ec) abs = p; } catch (...) { abs = p; }
    launcher_check(abs, true);
    if (s_launch_ok) { g_settings.iso = s_launch_iso; settings_save(settings_path()); toast("Game disc ready"); }
    
    if (s_view != V_SETUP || s_setup_step != 0) setup_open(0, s_setup_first);
    s_setup_btn = s_launch_ok ? SB_NEXT : SB_CHOOSE; s_sel_t = host_time_ns();
}
static void present(bool menu);
static void dlss_add();
// native "open file" dialog (returns when it is closed). music: several audio files, otherwise the disc image.
#if defined(_WIN32)
#include <SDL_syswm.h>
std::vector<std::string> win_pick_files(void* owner, const wchar_t* title, const wchar_t* filter, bool many, void (*idle)());
static std::vector<std::string> pick_files(bool music, bool mod = false) {
    SDL_SysWMinfo wi; SDL_VERSION(&wi.version);
    void* owner = SDL_GetWindowWMInfo(s_win, &wi) ? (void*)wi.info.win.window : nullptr;
    // over an exclusive full screen the dialog can't be seen: borderless until it is closed
    const bool excl = s_cur_fullscreen && s_cur_excl;
    if (excl) SDL_SetWindowFullscreen(s_win, SDL_WINDOW_FULLSCREEN_DESKTOP);
    std::vector<std::string> files = win_pick_files(owner, music ? L"Choose Songs to Import" : mod ? L"Choose the Mod's Disc Image" : L"Choose Your MVP 07 NCAA Baseball Disc Image",
        music ? L"Music\0*.wav;*.mp3;*.m4a;*.flac;*.ogg;*.aiff;*.aif\0All Files\0*.*\0" : L"Disc Images (*.iso, *.chd, *.cso, *.zso)\0*.iso;*.chd;*.cso;*.zso\0All Files\0*.*\0", music,
        [] { SDL_PumpEvents(); SDL_FlushEvents(SDL_KEYDOWN, SDL_MOUSEWHEEL); present(true); SDL_Delay(10); });
    if (excl) SDL_SetWindowFullscreen(s_win, SDL_WINDOW_FULLSCREEN);
    return files;
}
#else
static std::vector<std::string> pick_files(bool music, bool mod = false) {
#if defined(__APPLE__)
    const char* cmd = music
        ? "osascript -e 'set fs to choose file with prompt \"Choose songs to import (MP3, M4A, FLAC, AIFF, WAV)\" with multiple selections allowed' "
          "-e 'set out to \"\"' -e 'repeat with f in fs' -e 'set out to out & POSIX path of f & linefeed' -e 'end repeat' -e 'return out' 2>/dev/null"
        : mod ? "osascript -e 'POSIX path of (choose file with prompt \"Choose the mod disc image (.iso or .chd)\")' 2>/dev/null"
        : "osascript -e 'POSIX path of (choose file with prompt \"Choose your MVP 07 NCAA Baseball disc image (.iso or .chd)\")' 2>/dev/null";
#else
    const std::string title = music ? "Choose Songs to Import" : mod ? "Choose the Disc Image of the Mod" : "Choose Your MVP 07 NCAA Baseball Disc Image";
    const std::string z = "zenity --file-selection " + std::string(music ? "--multiple --separator='\n' " : "") + "--title='" + title + "'", k = "kdialog --title '" + title + "' --getopenfilename \"$HOME\" " + (music ? "--multiple --separate-output" : "");
    const std::string whole = "unset LD_LIBRARY_PATH LD_PRELOAD; has() { command -v \"$1\" >/dev/null 2>&1; }; case \"$XDG_CURRENT_DESKTOP\" in *KDE*) has kdialog && exec " + k + " 2>/dev/null;; esac; has zenity && exec " + z + " 2>/dev/null; has kdialog && exec " + k + " 2>/dev/null; exit 127";
    const char* cmd = whole.c_str();
#endif
    std::vector<std::string> files; std::string out;
#if defined(__linux__) && !defined(__ANDROID__)
    std::future<std::string> reading = std::async(std::launch::async, [cmd] { std::string o; char b[1024]; if (FILE* p = popen(cmd, "r")) { while (fgets(b, sizeof b, p)) o += b; if (const int rc = pclose(p); WIFEXITED(rc) && WEXITSTATUS(rc) == 127) fprintf(stderr, "no zenity and no kdialog: there is no file window\n"); } return o; });
    while (reading.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) { SDL_PumpEvents(); SDL_FlushEvents(SDL_KEYDOWN, SDL_MOUSEWHEEL); present(true); SDL_Delay(10); }
    out = reading.get();
#else
    FILE* f = popen(cmd, "r");
    if (!f) return files;
    char buf[1024];
    while (fgets(buf, sizeof buf, f)) out += buf;
    pclose(f);
#endif
    for (size_t p = 0; p < out.size();) {
        size_t e = out.find('\n', p); if (e == std::string::npos) e = out.size();
        std::string line = out.substr(p, e - p); p = e + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty()) files.push_back(line);
    }
    if (files.empty() && mod) toast("No file chosen. You can also drop the disc image onto this page");
    if (files.empty() && !music && !mod) s_launch_msg = s_launch_ok ? s_launch_msg : "No file chosen. If no window appeared, drop your disc image onto this one instead.";
    return files;
}
#endif
static void dlss_add() {
#if defined(_WIN32)
    SDL_SysWMinfo wi; SDL_VERSION(&wi.version); void* owner = SDL_GetWindowWMInfo(s_win, &wi) ? (void*)wi.info.win.window : nullptr;
    const std::vector<std::string> f = win_pick_files(owner, L"Choose nvngx_dlssnr.dll", L"NVIDIA DLSS 5 (nvngx_dlssnr.dll)\0nvngx_dlssnr.dll\0", false, [] { SDL_PumpEvents(); SDL_FlushEvents(SDL_KEYDOWN, SDL_MOUSEWHEEL); present(true); SDL_Delay(10); }); if (f.empty()) return;
    extern bool win_nvidia_file(const std::string&, std::string&); std::string v; if (!win_nvidia_file(f[0], v)) { toast("This file is not signed by NVIDIA, or it was changed"); return; }
    std::error_code ec; std::filesystem::create_directories("dlss5", ec); std::filesystem::copy_file(f[0], "dlss5/nvngx_dlssnr.dll", std::filesystem::copy_options::overwrite_existing, ec); toast(ec ? "Could not copy it: " + ec.message() : "DLSS 5 file added: " + v);
#else
    toast("DLSS 5 needs Windows");
#endif
}
static std::string pick_file() { std::vector<std::string> v = pick_files(false); return v.empty() ? std::string() : v[0]; }
// converts the chosen songs into music/ (a few seconds each: the menu shows which one it is working on)
static void present(bool menu);
static void music_import_files(const std::vector<std::string>& files) {
    if (files.empty()) return; const std::vector<std::string> sets = soundtrack_sets(); const std::string set = std::find(sets.begin(), sets.end(), g_settings.soundtrack) != sets.end() ? g_settings.soundtrack : "My Music"; const std::filesystem::path to = std::filesystem::path("Soundtrack") / set; std::error_code ec; std::filesystem::create_directories(to, ec);
    int ok = 0; for (const std::string& f : files) { std::error_code e2; std::filesystem::copy_file(f, to / std::filesystem::path(f).filename(), std::filesystem::copy_options::overwrite_existing, e2); if (!e2) ok++; else rlog("music", "%s: %s", f.c_str(), e2.message().c_str()); }
    if (ok && g_settings.soundtrack == "-") { g_settings.soundtrack.clear(); settings_changed(); } soundtrack_look(true); toast(ok == (int)files.size() ? (ok == 1 ? "1 song added to " : std::to_string(ok) + " songs added to ") + set : "Some songs could not be copied");
}
// The mod's disc image: checked, asked, copied on a thread of its own (mod_disc_tick says how it went)
static void mod_disc_import(const std::string& path) {
    if (path.empty()) return;
    if (!s_launch_ok) { toast("Choose your own game disc first"); setup_open(0, false); return; }
    toast("Checking the disc image"); s_toast_t = host_time_ns() - 200000000ull; present(true);
    std::string err; ModIsoInfo m; const bool ok = modiso_check(path, err, &m); s_toast_t = 0;
    if (!ok) { ask("Mod Disc", err, {"Choose Another File", "Close"}, 0, [](int i) { if (!i) s_action = ACT_MODDISC_IMPORT; }); return; }
    ask("Import Mod Disc", m.name + ": " + many(m.schools, "school") + " (" + std::to_string(m.new_schools) + " new), " + many(m.ballparks, "ballpark") + " (" + std::to_string(m.new_ballparks) + " new). " + human_bytes(m.bytes) + " are copied into the game folder.",
        {"Import", "Cancel"}, 0, [path](int i) { if (i) return; modiso_import_start(path); s_pages_dirty = true; });
}
static void mods_again() { if (s_view == V_PAGE && s_pages[s_page].kind == 2) { s_pages[s_page] = make_page(2); s_top = 0; s_scroll = 0; choose(0); } }     // the page has other rows now: from the top
static void mod_disc_tick() {                                       // every frame: the import has ended
    static bool was = false, packed = false; static std::string tried; const ModIsoProgress g = modiso_import_progress(); if (g.running) { was = true; return; }
    if (!was && s_launch_ok && tried != s_launch_iso) { tried = s_launch_iso; if (modiso_pack_waits()) { packed = true; modiso_unpack_start(s_launch_iso); s_pages_dirty = true; { extern bool g_launch_on; if (g_launch_on) open_page_kind(2); } return; } }      // College Baseball 27 comes with the game: put together with the player's disc, once
    if (!was) return;
    if (packed) { packed = was = false; mods_again(); if (g.done) { settings_changed(); div_load(); extern bool g_launch_on; if (g_launch_on) { g_launch_on = false; s_action = ACT_PLAY; } else toast("College Baseball 27 is ready"); } else if (!g.error.empty()) ask("College Baseball 27", g.error, {"Close"}, 0, nullptr); return; }
    was = false; mods_again();
    if (g.done) { settings_changed(); div_load(); if (s_divs > 1 && s_view != V_SETUP) { div_open(); toast("All " + std::to_string(s_divs) + " divisions are added"); } else toast("The mod is added. Play Ball starts the game with it"); }
    else if (!g.error.empty()) ask("Mod Disc", g.error, {"Close"}, 0, nullptr); else toast("Import stopped. Nothing was changed");
}
static bool s_launch_play = false;

// for pictures of single pages: MVP_GUI_PAGE = "hub[:row]", "setup[:step]", "quit", "bind", "saves", "mods", "about", or a tab's name or number; MVP_GUI_SEL = the row
static void gui_test_page(const char* p) {
    const std::string v = p; const char* sel = std::getenv("MVP_GUI_SEL");
    if (v.rfind("hub", 0) == 0) { s_view = V_HUB; s_hub_sel = v.size() > 4 ? std::atoi(v.c_str() + 4) : 0; return; }
    if (v.rfind("setup", 0) == 0) {
        const int st = v.size() > 6 ? std::atoi(v.c_str() + 6) : 0; if (st) { features_load_async(); for (int w = 0; w < 200 && features_load_state() == 1; w++) SDL_Delay(50); }
        setup_open(std::min(st, 1), !g_settings.setup_done); if (sel) s_feat_sel = std::atoi(sel); if (st == 2) setup_press(SB_INSTALL); return; }
    if (v == "quit") { menu_nav(5); return; } if (v == "div") { div_open(); if (sel) s_div_sel = std::atoi(sel); return; }
    if (v == "saves" || v == "backups" || v == "mods" || v == "about") open_page_kind(v == "saves" ? 1 : v == "backups" ? 7 : v == "mods" ? 2 : 3);
    else { const int i = v == "bind" || v == "Hitting" || v == "Camera" ? page_named("Controls") : v == "Image" || v == "Frame Rate" ? page_named("Display") : v == "Lighting" ? page_named("Graphics") : std::isdigit((unsigned char)v[0]) ? std::atoi(v.c_str()) : page_named(v.c_str()); if (i < 0 || i >= (int)s_pages.size()) return; open_page(i); s_view = V_PAGE; }
    if (sel && selectable(std::atoi(sel))) s_sel = std::atoi(sel);
    if (v == "bind") { s_bind = s_sel; s_bind_t = host_time_ns(); }
}
static void menu_action(bool& closing, u64& close_t) {
    const int act = s_action; s_action = -1;
    switch (act) {
    case ACT_RESET: ask("Reset All Settings", s_from == FROM_OPTIONS ? "Every option and setting goes back to its default: picture, sound, controls and gameplay. Your disc and your saves stay." : "Every setting goes back to its default, the controls too. Your disc and your saves stay.", {"Reset", "Keep My Settings"}, 1, [](int i) {
        if (s_from == FROM_OPTIONS && (!i || s_from_page == "!reset")) s_action = ACT_RESUME; if (i) return; if (s_from == FROM_OPTIONS) s_native = OPT_DEFAULTS, s_native_yes = true; const Settings old = g_settings; g_settings = Settings(); g_settings.gs_threads = old.gs_threads; g_settings.iso = old.iso; g_settings.setup_done = old.setup_done; g_settings.features_url = old.features_url; g_settings.gfx_picked = old.gfx_picked; g_settings.division = old.division; g_settings.mod_iso = old.mod_iso; gfx_use_recommended(); apply_video(); resize_window_to_aspect(); settings_changed(); pages_again(); toast("All settings are back to their defaults"); }); break;
    case ACT_RECOMMENDED: gfx_use_recommended(); apply_video(); settings_changed(); toast(std::string(kPresetNames[gfx_recommended_now()]) + " set, the preset for your graphics card"); break;
    case ACT_RESET_PAGE: ask_reset_page(); break;
    case ACT_NATIVE: case ACT_NATIVE + 1: case ACT_NATIVE + 2: case ACT_NATIVE + 3: case ACT_NATIVE + 4: case ACT_NATIVE + 5: case ACT_NATIVE + 6: case ACT_NATIVE + 7: case ACT_NATIVE + 8: s_native = act - ACT_NATIVE; s_native_yes = false; s_action = ACT_RESUME; break;
    case ACT_RESET_IMAGE: g_settings.brightness = 0; g_settings.contrast = 100; g_settings.saturation = 100; g_settings.gamma = 100; g_settings.crt = 0; g_settings.film_look = 0; g_settings.film_amount = 100; g_settings.vignette = 0; g_settings.grain = 0; settings_changed(); toast("Image settings reset"); break;
    case ACT_FIELD_KEYS: open_page_kind(6); break;
    case ACT_RESET_KEYS: { const Settings d; std::memcpy(g_settings.key, d.key, sizeof d.key); std::memcpy(g_settings.pad, d.pad, sizeof d.pad); settings_changed(); toast("Controls reset"); break; }
    case ACT_SHOT: take_screenshot(); break;
    case ACT_QUIT: {
        const auto quit = [] { if (modiso_import_progress().running) { modiso_import_cancel(); for (int i = 0; i < 100 && modiso_import_progress().running; i++) SDL_Delay(100); } if (features_busy()) { features_cancel(); for (int i = 0; i < 60 && features_busy(); i++) SDL_Delay(100); } settings_keep(true); host_end("quit from the menu"); };
        if (s_launcher) quit(); else ask("Quit Game", "Progress you have not saved in the game is lost.", {"Quit Game", "Keep Playing"}, 1, [quit](int i) { if (!i) quit(); }); break; }
    case ACT_IMPORT: launcher_import(pick_file()); break;
    case ACT_GET_UPDATE: { GameUpdate u; if (update_available(&u) && !u.url.empty()) toast(SDL_OpenURL(u.url.c_str()) == 0 ? "The download page is open in your browser" : "Open " + u.url); break; }
    case ACT_MODDISC_IMPORT:
        if (modiso_import_progress().running) { ask("Import Mod Disc", "The mod is still being copied.", {"Keep Going", "Stop the Import"}, 0, [](int i) { if (i) modiso_import_cancel(); }); break; }
        mod_disc_import([] { const std::vector<std::string> v = pick_files(false, true); return v.empty() ? std::string() : v[0]; }()); break;
    case ACT_MODDISC_REMOVE: ask("Remove Mod Disc", "What was copied from the mod's disc image is deleted. The image itself and your saves stay.", {"Remove", "Keep"}, 1, [](int i) {
        if (i) return; toast(modiso_remove() ? "The mod is removed" : "Some of its files could not be deleted"); div_load(); settings_changed(); mods_again(); }); break;
    case ACT_DLSS: dlss_add(); break;
    case ACT_MUSIC_IMPORT: music_import_files(pick_files(true)); break;
    case ACT_MUSIC_CLEAR: { std::error_code ec; std::filesystem::create_directories("Soundtrack", ec); open_folder("Soundtrack"); break; }
    case ACT_SAVES_COPY: { std::string w; const bool ok = backup_make(true, w); toast(ok ? "Saves copied to " + w : w.empty() ? "There is no save to copy yet" : "Could not copy the saves: " + w); break; }
    case ACT_SAVES_BACK: open_page_kind(7); break;
    case ACT_OPEN_SAVES: open_folder(saves_dir() + "/slot1"); break;
    case ACT_OPEN_MODS: open_folder("mods"); break;
    case ACT_OPEN_HOME: open_folder("."); break;
    case ACT_REPORT: report_now(); break;
    case ACT_DISCORD: if (SDL_OpenURL("https://discord.gg/FUzqGM2cvf")) toast("discord.gg/FUzqGM2cvf"); break;
    case ACT_PLAY:
        if (!s_launch_ok) { setup_open(0, false); break; }
        if (features_busy()) { toast("Features are still installing"); setup_open(2, s_setup_first); break; }
        if (modiso_import_progress().running) { toast(modiso_pack_waits() ? "College Baseball 27 is still being prepared" : "The mod disc is still being imported"); open_page_kind(2); break; }
        s_launch_play = true;                                        // and on:
    case ACT_RESUME: if (!closing) { s_dirty_t = std::max<u64>(1, s_dirty_t); settings_keep(true); closing = true; close_t = host_time_ns(); } break;
    }
}
// the control that waits for its key or button: takes this event if it is one
static bool bind_event(const SDL_Event& e) {
    if (e.type == SDL_KEYDOWN && !e.key.repeat) {
        const int k = e.key.keysym.scancode; if (k == SDL_SCANCODE_ESCAPE) { s_bind = -1; return true; }
        if (s_bind_col) return true;
        if (k == SDL_SCANCODE_F1 || k == SDL_SCANCODE_F2 || k == SDL_SCANCODE_F9 || k == SDL_SCANCODE_F11 || k == SDL_SCANCODE_F12) { toast("This key belongs to the menu, choose another one"); return true; }
        bind_set(0, s_bind, k); s_bind = -1; return true;
    }
    if (e.type == SDL_MOUSEBUTTONDOWN && !s_bind_col && e.button.button >= 1 && e.button.button <= 5) {
        int wh = 1; SDL_GetWindowSize(s_win, nullptr, &wh); if (e.button.y > wh * 1001 / 1080) return false; static const int n[6] = {0, 501, 503, 502, 504, 505}; bind_set(0, s_bind, n[e.button.button]); s_bind = -1; return true;      // (the lower edge: Cancel)
    }
    if (e.type == SDL_CONTROLLERBUTTONDOWN && s_bind_col && e.cbutton.button != SDL_CONTROLLER_BUTTON_GUIDE) { bind_set(1, s_bind, e.cbutton.button); s_bind = -1; return true; }
    if (e.type == SDL_CONTROLLERAXISMOTION && s_bind_col && e.caxis.axis >= SDL_CONTROLLER_AXIS_TRIGGERLEFT && e.caxis.value > 20000) { bind_set(1, s_bind, e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ? 100 : 101); s_bind = -1; return true; }
    if (e.type == SDL_CONTROLLERBUTTONDOWN && !s_bind_col) { s_bind = -1; return true; }
    return e.type == SDL_KEYDOWN || e.type == SDL_CONTROLLERBUTTONDOWN;
}
// The menu pauses the game: we stay inside this vsync until it's closed.
static void run_menu() {
    Loan loan; OwnWait own;
    s_menu = true; s_action = -1; s_anim = 0;
    if (!std::getenv("MVP_GUI_PAGE")) { s_bind = -1; s_dlg.open = false;
        s_view = V_HUB; s_hub_sel = 0; if (s_launcher && (!g_settings.setup_done || !s_launch_ok)) setup_open(0, !g_settings.setup_done); if (s_div_opens) { div_open(); if (s_div_turn) s_div_sel = (s_div_sel + s_div_turn + 3) % 3; } if (s_field_opens) open_page_kind(6);
        if (!s_launcher) { build_pages(); if (s_from) { const bool all = s_from_page == "!reset"; open_page_named(all ? "System" : s_from_page.c_str()); if (all) s_action = ACT_RESET; } else if (s_view == V_HUB) open_page(0), s_view = V_HUB; } }
    std::memset(s_tap_key, 0, sizeof s_tap_key); std::memset(s_tap_pad, 0, sizeof s_tap_pad);
    view_changed(); g_pad[0].buttons = 0; g_fast_forward = false; feel_rest(); SDL_ShowCursor(SDL_ENABLE);
    u64 opened = host_time_ns(), close_t = 0, dir_t = 0; bool closing = false; int dir = -1, held_key = 0;
    while (s_menu) {
        SDL_Event e;
        while (next_event(&e)) {
            int nav = -1;
            if (e.type == SDL_QUIT) { settings_keep(true); host_end("window closed"); }
            if (e.type == SDL_CONTROLLERDEVICEADDED || e.type == SDL_CONTROLLERDEVICEREMOVED) { pads_scan(true); continue; }
            if (e.type == SDL_WINDOWEVENT && (e.window.event == SDL_WINDOWEVENT_MOVED || e.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED)) update_display_info();
            if (e.type == SDL_KEYUP && e.key.keysym.scancode == held_key) held_key = 0;
            if (e.type == SDL_KEYDOWN && !e.key.repeat) s_pad_used = false; else if (e.type == SDL_CONTROLLERBUTTONDOWN) s_pad_used = true, s_last_port = e.cbutton.which == pad_id(s_pad2);
            if (closing) continue;
            if (s_bind >= 0 && bind_event(e)) { if (e.type == SDL_KEYDOWN) held_key = e.key.keysym.scancode; continue; }
            if (e.type == SDL_KEYDOWN) {
                if (e.key.repeat && e.key.keysym.scancode == held_key) continue;                    // (the key that was just set, still down)
                switch (e.key.keysym.scancode) {
                case SDL_SCANCODE_UP: nav = 0; break;
                case SDL_SCANCODE_DOWN: nav = 1; break;
                case SDL_SCANCODE_LEFT: nav = 2; break;
                case SDL_SCANCODE_RIGHT: nav = 3; break;
                case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_Z: case SDL_SCANCODE_SPACE: nav = 4; break;
                case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_X: case SDL_SCANCODE_BACKSPACE: nav = 5; break;
                case SDL_SCANCODE_W: case SDL_SCANCODE_E: nav = 6; break;
                case SDL_SCANCODE_Q: nav = 7; break;
                case SDL_SCANCODE_TAB: nav = e.key.keysym.mod & KMOD_SHIFT ? 7 : 6; break;
                case SDL_SCANCODE_DELETE: case SDL_SCANCODE_A: nav = 8; break;
                case SDL_SCANCODE_R: nav = 9; break;
                case SDL_SCANCODE_F1: if (!s_launcher) s_action = ACT_RESUME; break;
                default: if (!e.key.repeat) handle_common_key(e.key.keysym.scancode);
                }
                if (nav >= 4 && e.key.repeat) nav = -1;
            } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
                switch (e.cbutton.button) {
                case SDL_CONTROLLER_BUTTON_DPAD_UP: nav = 0; break;
                case SDL_CONTROLLER_BUTTON_DPAD_DOWN: nav = 1; break;
                case SDL_CONTROLLER_BUTTON_DPAD_LEFT: nav = 2; break;
                case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: nav = 3; break;
                case SDL_CONTROLLER_BUTTON_A: nav = 4; break;
                case SDL_CONTROLLER_BUTTON_Y: nav = s_view == V_PAGE && !s_pages[s_page].kind && !g_settings.menu_back && !s_dlg.open ? 9 : 5; break;      // (a page of settings: back to its defaults; circle goes back)
                case SDL_CONTROLLER_BUTTON_B: nav = 5; break;             // (the game's menus go back with Triangle, others with Circle)
                case SDL_CONTROLLER_BUTTON_X: nav = 8; break;
                case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: nav = 6; break;
                case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: nav = 7; break;
                case SDL_CONTROLLER_BUTTON_RIGHTSTICK: if (s_launcher) menu_music_skip(); break;
                case SDL_CONTROLLER_BUTTON_START: if (s_launcher) nav = 4; else s_action = ACT_RESUME; break;
                case SDL_CONTROLLER_BUTTON_BACK: if (s_div_opens && s_view == V_DIV) nav = 5; break;
                case SDL_CONTROLLER_BUTTON_GUIDE: if (!s_launcher) s_action = ACT_RESUME; break;
                default: break;
                }
                if (nav >= 0 && nav < 4) { dir = nav; dir_t = host_time_ns() + 380000000ull; }
            } else if (e.type == SDL_MOUSEMOTION) {
                static int lx = -1, ly = -1; int gx, gy; SDL_GetGlobalMouseState(&gx, &gy); if ((gx == lx && gy == ly) || host_time_ns() - s_window_t < 600000000ull) { lx = gx; ly = gy; continue; } lx = gx; ly = gy;       // (the window moved, not the mouse)
                to_drawable(e.motion.x, e.motion.y, s_mouse_x, s_mouse_y);
                menu_mouse(s_mouse_x, s_mouse_y, false, s_mouse_down && s_drag_item >= 0);
            } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                to_drawable(e.button.x, e.button.y, s_mouse_x, s_mouse_y);
                s_mouse_down = true; s_drag_item = -1; s_pad_used = false;
                menu_mouse(s_mouse_x, s_mouse_y, true, false);
            } else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT) nav = 5;
            else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) { s_mouse_down = false; s_drag_item = -1; }
            else if (e.type == SDL_DROPFILE) {
                if (e.drop.file) {
                    std::string f = e.drop.file;
                    if (music_is_audio_file(f)) { music_import_files({f}); open_page_named("Audio"); }
                    else if (s_launcher && s_view == V_PAGE && s_pages[s_page].kind == 2) mod_disc_import(f);
                    else if (s_launcher) launcher_import(f);
                    SDL_free(e.drop.file);
                }
            } else if (e.type == SDL_MOUSEWHEEL && e.wheel.y) nav = e.wheel.y > 0 ? 0 : 1;
            if (nav >= 0) menu_nav(nav);
        }
        if (s_pad && !closing && s_bind < 0) {               // the left stick moves too, and a direction that is held repeats
            const int x = SDL_GameControllerGetAxis(s_pad, SDL_CONTROLLER_AXIS_LEFTX), y = SDL_GameControllerGetAxis(s_pad, SDL_CONTROLLER_AXIS_LEFTY), push = dir >= 0 ? 12000 : 20000; int d = -1;
            for (int i = 0; i < 4; i++) if (SDL_GameControllerGetButton(s_pad, (SDL_GameControllerButton)(SDL_CONTROLLER_BUTTON_DPAD_UP + i))) d = i;
            if (d < 0 && std::max(std::abs(x), std::abs(y)) > push) { d = std::abs(x) > std::abs(y) ? (x < 0 ? 2 : 3) : (y < 0 ? 0 : 1); s_pad_used = true; }
            const u64 now = host_time_ns(); if (d < 0) dir = -1; else if (d != dir) { dir = d; dir_t = now + 380000000ull; menu_nav(d); } else if (now >= dir_t) { dir_t = now + 95000000ull; menu_nav(d); }
        }
        if (s_bind >= 0 && (host_time_ns() - s_bind_t) / 1e9 > BIND_WAIT) s_bind = -1;
        if (s_launcher) {                                    // the game's menu music, from the disc
            float vol = g_settings.mute ? 0.0f : g_settings.volume / 100.0f * 0.7f;
            soundtrack_look(); std::string mode = g_settings.soundtrack + (g_settings.fight_songs ? "|f" : "|"); bool none_yet = false; { int d = 0, a = 0; soundtrack_progress(d, a); int n = 0; for (const SoundSong& t : soundtrack_songs()) { n += t.ready; if (t.ready) mode += t.key.substr(t.key.size() - 6); } none_yet = !n && d < a && !soundtrack_songs().empty(); if (n && d < a) mode = "first"; }      // (the first song that is ready begins; the rest join when all are. Until then it is quiet: the schools' songs are only for a folder without any)
            if (s_music_mode != mode || !g_settings.menu_music) {          // soundtrack changed: rebuild the playlist
                if (menu_music_playing()) { if (!g_settings.menu_music) menu_music_stop(); else if (!none_yet && game_art_open(s_launch_iso.c_str())) { menu_music_change(s_launch_iso.c_str()); game_art_close(); } }
                s_music_failed = false; if (!none_yet) s_music_mode = mode;
            }
            if (g_settings.menu_music && s_launch_ok && !none_yet && !menu_music_playing() && !closing && !s_music_failed) {
                if (game_art_open(s_launch_iso.c_str())) { s_music_failed = !menu_music_start(s_launch_iso.c_str(), vol); game_art_close(); }
            }
            menu_music_update(closing ? 0.0f : vol); art_preview();
        }
        if (s_launcher) mod_disc_tick(); else menu_test();
        if (s_action >= 0) menu_action(closing, close_t);
        if (s_pages_dirty) {                                 // something changed what a page says: build it again, stay on the same row
            s_pages_dirty = false; const int kind = s_pages[s_page].kind, page = s_page, sel = s_sel; const std::string label = page_items() ? s_pages[page].items[sel].label : "";
            if (kind) s_pages[page] = make_page(kind); else { build_pages(); s_page = std::min(page, (int)s_pages.size() - 1); }
            s_sel = std::min(sel, page_items() - 1); for (int i = 0; i < page_items(); i++) if (s_pages[s_page].items[i].label == label) s_sel = i;
        }
        settings_keep(false); pics_tick(); if (!s_launcher) { extern void snd_menu_poll(); snd_menu_poll(); }      // (the launcher has music of its own)
        static bool waited = false; if (s_launcher && !waited) { waited = sb_have(s_view == V_HUB || s_view == V_DIV ? SB_ART : SB_FIELD) && sb_have(SB_SHEET) && sb_have(SB_CLAY) && sb_have(SB_RAIL) || host_time_ns() - opened > 4000000000ull; if (waited) opened = host_time_ns(); }       // the first picture is on its way: stay black until it is there
        double t_open = s_launcher && !waited ? 0 : (host_time_ns() - opened) / 1e9;
        const double d_open = s_launcher ? 0.55 : 0.18, d_close = s_launcher ? 0.45 : 0.14;   // the launcher fades from / to black
        s_anim = (float)std::min(1.0, t_open / d_open);
        if (closing) {
            double tc = (host_time_ns() - close_t) / 1e9;
            s_anim = std::min(s_anim, (float)std::max(0.0, 1.0 - tc / d_close));
            if (tc >= d_close) s_menu = false;
        }
        s_anim = 1 - (1 - s_anim) * (1 - s_anim);        // ease out
        static const double shot_at = std::getenv("MVP_GUI_WAIT") ? std::atof(std::getenv("MVP_GUI_WAIT")) : 1.0;
        const char* shot = std::getenv("MVP_GUI_SHOT"); const bool now = shot && t_open > shot_at;
        if (now) s_pres->request_capture();
        present(s_menu);
        if (now) { screenshot_window(shot); s_menu = false; }   // GUI self-test
        if (!s_pres->holds_up(g_settings.vsync)) SDL_Delay(12);
    }
    s_mouse_x = s_mouse_y = -1; s_mouse_down = false; s_cursor_t = 1; s_div_opens = s_field_opens = false; s_from = FROM_KEY; pad_forget();
}

// Shown before the game starts (settings + importing the disc). Returns false if the player quit.
// iso_path: in = --iso (may be empty), out = the disc to play.
bool frontend_launcher(std::string& iso_path, const std::string& elf_path, bool force) {
    if (g_headless || !s_win) return true;
    window_do("events", [] { SDL_PumpEvents(); });
    bool shift = (SDL_GetModState() & KMOD_SHIFT) != 0;
    s_launch_elf = elf_path;
    std::string cand = !iso_path.empty() ? iso_path : g_settings.iso;
    if (cand.empty() || !file_exists(cand)) {
        const char* guesses[] = {"game/MVP 07 NCAA Baseball (USA).iso", "game/game.iso", "game/mvp07.iso", "game/MVP 07 NCAA Baseball (USA).chd", "game/game.chd", "game/mvp07.chd"};
        for (const char* g : guesses) if (file_exists(g)) { cand = g; break; }
    }
#if defined(__linux__) && !defined(__ANDROID__)
    if (cand.empty() || !file_exists(cand)) {
        std::vector<std::string> found; for (const std::string& dir : {std::string("."), std::string("game"), program_folder()}) {
            std::error_code ec; if (dir != "." && std::filesystem::equivalent(dir, ".", ec)) continue;
            for (auto it = std::filesystem::directory_iterator(dir, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
                std::string x = it->path().extension().string(); for (char& c : x) c = (char)std::tolower((unsigned char)c); std::error_code e;
                if ((x == ".iso" || x == ".chd" || x == ".cso" || x == ".zso") && it->is_regular_file(e)) found.push_back(std::filesystem::absolute(it->path(), e).lexically_normal().string());
            }
        }
        if (found.size() == 1) cand = found[0];
    }
#endif
    launcher_check(cand, false);
    extern bool g_launch_on; if (!force && !shift && !g_settings.launcher && s_launch_ok) { if (!modiso_pack_waits()) { iso_path = s_launch_iso; return true; } g_launch_on = true; }
    if (g_launch_on && s_launch_ok) { g_settings.iso = s_launch_iso; g_settings.setup_done = true; }
    s_launcher = true; backup_begin(); div_load(); build_pages(); open_page(0); s_toast.clear();
    //features_load_async();                                     // the list of features, in the background
    //update_check_async();                                      // a newer version of the game?
    s_view = V_HUB; s_pad_used = s_pad != nullptr;
    if (const char* pg = std::getenv("MVP_GUI_PAGE")) { gui_test_page(pg); }   // screenshots
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    s_launch_play = false;
    run_menu();
    menu_music_stop();
    s_launcher = false; build_pages(); open_page(0); s_view = V_HUB;
    s_px.clear(); s_shown_version = ~0ull;
    if (!s_launch_play) return false;
    iso_path = s_launch_iso;
    s_boot_t = host_time_ns();
    return true;
}

// The movie at the start, when a mod brings one (movies/intro.mpg): it takes the place of the old game's logo and intro. Any key or button ends it.
bool g_own_intro = false;
void frontend_intro() {
    extern void title_log(const char*, ...); struct Told { ~Told() { title_log("the intro is over"); } } told; static const double most = std::getenv("MVP_INTRO_MOST") ? std::atof(std::getenv("MVP_INTRO_MOST")) : 1e9;      // (tests: skipped after so many seconds)
    if (g_quick) { g_own_intro = true; return; }
    if (g_headless || !s_win || !g_settings.intro_movies) return;
    const std::string f = art_file("movies/intro.mpg", false); if (f.empty()) return;
    g_own_intro = true; bool skip = false; SDL_ShowCursor(SDL_DISABLE);
    const float vol = g_settings.mute ? 0.0f : g_settings.volume / 100.0f; const u64 began = host_time_ns();
    const char* shot = std::getenv("MVP_INTRO_SHOT"); int n = 0;                         // test: the first pictures of the window
    auto draw = [&](DstRect r) { int dw, dh; s_pres->drawable_size(dw, dh); s_ui.clear(); s_pres->frame(dw, dh, r, PostParams{}, s_ui); };
    movie_play(f, vol, [&](const unsigned* px, int w, int h) {
        SDL_Event e;
        while (next_event(&e)) {
            if (e.type == SDL_QUIT) { settings_keep(true); host_end("window closed"); }
            if (e.type == SDL_CONTROLLERDEVICEADDED || e.type == SDL_CONTROLLERDEVICEREMOVED) pads_scan(true);
            const bool key = e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.scancode != SDL_SCANCODE_F11 && !(e.key.keysym.mod & (KMOD_ALT | KMOD_GUI));
            if (e.type == SDL_KEYDOWN && !e.key.repeat && !key) handle_common_key(e.key.keysym.scancode);
            if ((key || e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_MOUSEBUTTONDOWN) && host_time_ns() - began > 400000000ull) skip = true;      // (not the press that started the game)
        }
        if (host_time_ns() - began > most * 1e9) skip = true;
        if (skip || !px) return !skip;
        int dw, dh; s_pres->drawable_size(dw, dh); DstRect r{0, 0, dw, dh};
        if ((long long)dw * h > (long long)dh * w) { r.w = (int)((long long)dh * w / h); r.x = (dw - r.w) / 2; } else { r.h = (int)((long long)dw * h / w); r.y = (dh - r.h) / 2; }
        page_begin(dw, dh); for (int i : {SB_ART, SB_GLOW, SB_WALL, SB_LOGO, SB_RAIL, SB_HELM}) sb_have(i);      // the title comes next: its pictures are read meanwhile
        s_pres->set_game(px, w, h); const bool pic = shot && n < 12; if (pic) s_pres->request_capture();
        draw(r); if (pic) { char b[300]; snprintf(b, sizeof b, shot, n); screenshot_window(b); } n++;
        return true;
    });
    if (shot) fprintf(stderr, "[intro] %d pictures shown in %.2f s\n", n, (host_time_ns() - began) / 1e9);
    s_px.clear(); s_shown_version = ~0ull; s_boot_t = host_time_ns(); s_boot_fade = true;  // the boot message until then (it also keeps the redrawing from taking all the time)
}

// The game's files are still being read (ee_runtime.cpp): the title picture with the sign that something happens
void frontend_wait(const std::atomic<bool>& ready) {
    extern bool gpu_preparing(); if (g_headless || !s_win) return; const u64 t0 = host_time_ns(); int n = 0; if (!s_boot_t) s_boot_t = t0;
    do {
        SDL_Event e; while (next_event(&e)) {
            if (e.type == SDL_QUIT) { settings_keep(true); host_end("window closed"); }
            if (e.type == SDL_CONTROLLERDEVICEADDED || e.type == SDL_CONTROLLERDEVICEREMOVED) pads_scan(true); else if (e.type == SDL_KEYDOWN && !e.key.repeat) handle_common_key(e.key.keysym.scancode);
        }
        static const char* shot = std::getenv("MVP_WAIT_SHOT"); const bool pic = shot && host_time_ns() - t0 > 4000000000ull; if (pic) s_pres->request_capture();      // (tests: a picture of it after 4 seconds)
        present(false); if (pic) { screenshot_window(shot); shot = nullptr; } n++; if (!s_pres->holds_up(g_settings.vsync)) SDL_Delay(8);
    } while (!ready || gpu_preparing());
    fprintf(stderr, "[boot] %d pictures in %.2f s while the disc was read\n", n, (host_time_ns() - t0) / 1e9);
}

u64 g_window_ns = 0, g_input_ns = 0;                                                         // for the log: everything about the window, and of that events and pads
// The game has nothing to do until the next vblank, and its picture may be drawn already: then it goes into the window now, not at that vblank, up to two thirds of a picture sooner. Always at the same
// distance from the vblank before, which goes by the slowest of the last pictures, so that they follow each other evenly. True: some time has passed
static u64 s_early_frame = ~0ull, s_vb_at = 0; static float s_early_at = 0; bool gt_picture_done();
bool frontend_idle(u64 now, u64 next) {
    static const bool off = std::getenv("MVP_EARLY") && std::getenv("MVP_EARLY")[0] == '0'; extern u64 g_gs_frame, kernel_vblank_ns(); extern bool g_on_field; static u64 done_frame = ~0ull, done_at = 0; static float cost = 1;
    extern int g_delay_test; if (off || !((g_delay_test & 2) || g_settings.lower_delay) || g_headless || !s_win || s_menu || s_boot_t || g_fast_forward || !g_pad_late || !s_vb_at || now < s_vb_at || next <= now || g_settings.fps_limit == 0) return false;
    if (!gt_picture_done()) return false; const u64 f = g_gs_frame; if (f == s_early_frame || gs_display_version() == s_shown_version) return false;
    static int bad = 0; if (f != done_frame) { if (bad > 0) bad--; done_frame = f; done_at = now; const float d = (float)((now - s_vb_at) / 1e6); s_early_at = std::max(d + .3f, s_early_at - .02f); }
    const float span = (float)(kernel_vblank_ns() / 1e6), left = (float)((next - now) / 1e6); if (s_early_at > span * .75f || left < cost + 1.f) { bad = 40; return false; } if (bad > 0) return false; if ((now - s_vb_at) / 1e6f < s_early_at) return false;      // (too close to the vblank: it is shown there, as ever, and so are the next forty, or they would come now sooner, now later)
    s_early_frame = f; s_last_present = now; pad_log_step(f, 1); { Live live; present(false); } pad_log_step(f, 2); const float t = (float)((host_time_ns() - now) / 1e6); cost += (std::min(t, 8.f) - cost) * .1f; return true;
}
// The drawing thread has nothing to do: behind the title the game may be reading something for a second and doesn't get here at all. The ring turns on
void frontend_ring() {
    if (!t_context || s_menu || g_headless || !s_win || g_photo || g_game_frames >= 2000 || s_win_shot_frame >= 0) return; const u64 now = host_time_ns();
    if (now - s_last_present < 30000000ull || !(s_boot_t || title_waits() > 0)) return; s_last_present = now; Live live; present(false);
}
void frontend_vsync() {
    if (g_headless || !s_win) return;
    struct T { u64 t = host_time_ns(); ~T() { g_window_ns += host_time_ns() - t; } } whole;
    dt_finish(); poll_input(); g_input_ns += host_time_ns() - whole.t; settings_keep(false);
    update_fps();
    static const bool gui_vb = std::getenv("MVP_GUI_VB") != nullptr;          // count vblanks instead (movies draw no frames)
    if (s_gui_test >= 0 && (long long)(gui_vb ? kernel_vblank_count() : g_game_frames) >= s_gui_test && !s_gui_test_done) {
        s_gui_test_done = true;
        if (const char* p = std::getenv("MVP_GUI_PAGE")) gui_test_page(p);
        run_menu();
    }
    s_vb_at = host_time_ns(); { extern u64 g_gs_frame; if (g_gs_frame == s_early_frame && !s_boot_t && s_win_shot_frame < 0 && host_time_ns() - s_last_present < 100000000ull) return; }      // (in the window already)
    // present when the picture changed, at most ~1 per display refresh, at least every 100 ms (overlays)
    u64 now = host_time_ns();
    bool changed = gs_display_version() != s_shown_version;
    u64 min_gap = g_settings.vsync ? 12000000ull : 4000000ull;
    { extern bool sim_fast(); if (g_fast_forward || sim_fast()) min_gap = 16000000ull; }
    if (now - s_last_present < min_gap) return;
    // Redrawing an unchanged picture (boot spinner, overlays) must never take more than a quarter of the time: on a
    // slow GPU one redraw can outlast a vblank, the next one is then already due and the game would never get to run.
    static u64 s_present_cost = 0;
    // (Until the game's first picture there is nothing to show, so the picture always counts as changed.)
    const u64 slow_gap = s_present_cost > 18000000ull ? s_present_cost * 4 : 0;
    const bool ring = s_boot_t || title_waits() > 0;
    if ((!changed || s_boot_t) && now - s_last_present < std::max<u64>(ring ? 16000000ull : 100000000ull, slow_gap)) return;
    s_last_present = now;
    bool want_shot = s_win_shot_frame >= 0 && (long long)g_game_frames >= s_win_shot_frame;
    struct Shot { bool on; Shot(bool b) : on(b) { if (on) dt_borrow(); } ~Shot() { if (on) dt_return(); } } shot_loan(want_shot);
    if (want_shot) s_pres->request_capture();
    // (while it starts the game doesn't wait for this picture either: half of its time went into that. If the drawing thread has something to do still, the next one will be shown)
    if (s_boot_t && !want_shot && dt_active() && g_game_frames < 400 && !std::getenv("MVP_BOOT_WAIT")) { extern bool dt_free(); if (dt_free()) dt_post([] { Live live; present(false); }); } else
    { Live live; present(false); } { extern u64 g_gs_frame; pad_log_step(g_gs_frame, 2); }
    if (!s_hidden_t) s_hidden_t = now;
    if (g_quick && (s_back[IMG_HUB].w || now - s_hidden_t > 3000000000ull)) { static bool told = false; if (!told) { told = true; if (s_hidden) { window_do("window shown", [] { SDL_ShowWindow(s_win); SDL_RaiseWindow(s_win); }); s_hidden = false; present(false); } std::remove(kHandover); } }
    { static u64 before = 0; const u64 took = host_time_ns() - now; s_present_cost = std::min(took, before); before = took; }      // (the lesser of the last two: after a single slow one, when the driver had something to prepare, the title stood still four times as long again)
    if (want_shot) {             // MVP_WIN_SHOT=FRAME[:path]; a path with %d: one every MVP_WIN_SHOT_EVERY frames (default 600)
        if (s_win_shot_path.find("%d") != std::string::npos) {
            char p[512]; std::snprintf(p, sizeof p, s_win_shot_path.c_str(), (int)g_game_frames);
            screenshot_window(p);
            const char* e = std::getenv("MVP_WIN_SHOT_EVERY");
            s_win_shot_frame = (long long)g_game_frames + (e ? std::atoll(e) : 600);
        } else { screenshot_window(s_win_shot_path.c_str()); s_win_shot_frame = -1; }
    }
}

#else   // headless build
bool g_quick = false;

bool g_own_intro = false; void frontend_intro() {} void frontend_wait(const std::atomic<bool>& ready) { while (!ready) std::this_thread::sleep_for(std::chrono::milliseconds(5)); } u64 g_window_ns = 0, g_input_ns = 0;
void frontend_init() { g_headless = true; }
void frontend_vsync() {} void frontend_ring() {}
bool frontend_idle(u64, u64) { return false; } bool frontend_can_lend() { return true; } void frontend_context(bool) {}
bool frontend_launcher(std::string&, const std::string&, bool) { return true; }

#endif
