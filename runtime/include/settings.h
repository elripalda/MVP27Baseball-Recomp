// User settings: loaded from mvp07.ini (or --config / $MVP_CONFIG), edited in the launcher and in the in-game menu (F1),
// which save every change by themselves.
#pragma once
#include <string>

// What a key or a controller button can be set to do. The buttons come first (keyboard and controller), then the sticks and fast forward (keyboard only).
enum { BIND_CROSS, BIND_CIRCLE, BIND_SQUARE, BIND_TRIANGLE, BIND_L1, BIND_R1, BIND_L2, BIND_R2, BIND_L3, BIND_R3, BIND_UP, BIND_DOWN, BIND_LEFT, BIND_RIGHT, BIND_START, BIND_SELECT,
       BIND_LS_UP, BIND_LS_DOWN, BIND_LS_LEFT, BIND_LS_RIGHT, BIND_RS_UP, BIND_RS_DOWN, BIND_RS_LEFT, BIND_RS_RIGHT, BIND_FAST, BIND_COUNT, BIND_PADS = BIND_LS_UP };
struct Settings {
    // display
    bool widescreen = false;      // EA's hidden widescreen mode (derived from aspect: anything but 4:3)
    int  resolution = 0;          // the picture's size: 0 the window's or screen's own, 1 1280x720, 2 1920x1080, 3 2560x1440, 4 3840x2160
    int  window_size = 1;         // 0 1280x720, 1 1600x900, 2 1920x1080, 3 2560x1440
    int  aspect = 1;              // 0 4:3, 1 16:9, 2 16:10, 3 21:9, 4 32:9, 5 match the display
    bool hud_169 = false;         // wider than 16:9: keep the game's 2D sprites at 16:9 proportions (experimental)
    bool fullscreen = false;
    bool fs_exclusive = false;    // fullscreen: false = borderless at the desktop resolution, true = exclusive mode
    int  display = 0;             // which monitor the window opens on (fullscreen uses it)
    int  window_scale = 2;        // initial window size: 640x448 * scale
    int  scale_filter = 3;        // 0 nearest, 1 bilinear, 2 bicubic, 3 auto (area when shrinking, bicubic when enlarging)
    bool integer_scale = false;   // whole-number scaling only (sharpest pixels)
    bool vsync = false;           // present with the display's vsync (can cap the frame rate at the monitor's)
    // graphics
    int  renderer = 1;            // 0 software, 1 GPU when available
    int  gpu_api = 0;             // 0 auto (Metal on Apple GPUs, else OpenGL), 1 OpenGL, 2 Metal, 3 Vulkan (applied at start)
    int  internal_res = 0;        // 0 auto (from the window height), 1-6: render the game's main 3D/UI target at this multiple of 512x448
    int  tex_filter = 1;          // 0 nearest everywhere, 1 bilinear where the game asks for it (as on PS2)
    int  aniso = 16;               // anisotropic filtering (GPU renderer): 0 off (PS2-exact), 2, 4, 8, 16
    int  tex_quality = 2, shadow_quality = 2, shade_quality = 2, field_detail = 1;      // 0 low, 1 medium, 2 high, 3 ultra; the shade between things: 0 off; the field: 0 plain, 1 high, 2 ultra
    int  auto_step = 0;           // how many steps the automatic quality had come down when the game was last played
    int  mac_sizes = 1;           // a Mac: the sizes of the old High and Ultra have been looked after (settings_load); a new file has nothing to look after
    bool gfx_picked = false;      // the preset for this PC's graphics card has been set (gfx_preset.cpp): once, at the first start
    bool auto_quality = true;     // supersampling steps down by itself when the graphics card can't keep up
    int  aa = 3;                  // anti-aliasing: 0 off, 1 FXAA, 2 FXAA high quality (both on the finished picture), 3 supersampling (drawn finer: settings_internal_res)
    int  version = 8;             // of the settings file: what older ones have to be moved over (settings_load)
    int  sharpen = 0;             // 0-100 contrast adaptive sharpening
    int  gs_threads = -1;         // rasterizer threads: -1 auto, 0 = main thread only (applied at start)
    // textures
    int  tex_enhance = 0;         // built-in HD upscaling: 0 off, 1 = 2x, 2 = 4x
    bool tex_replace = true;      // use texture packs in textures/replace/
    bool tex_dump = false;        // write every new texture to textures/dump/ (to make packs)
    // image
    int  brightness = 0;          // -50..50
    int  contrast = 100;          // 50..150 %
    int  saturation = 100;        // 0..200 %
    int  gamma = 100;             // 50..200 (100 = unchanged)
    int  film_look = 0;           // the ballpark's picture: 0 off, 1 film, 2 vivid, 3 classic TV, 4 golden, 5 cool, 6 black and white
    int  film_amount = 100;       // how strong the look is, %
    int  vignette = 0;            // darker corners, %
    int  grain = 0;               // film grain, %
    bool time_passes = true, cloud_shadows = true;      // the day goes on during a game; the shadows of clouds on the field
    int  flares = 40;            // the glow around the tower lamps at night, %
    int  crt = 0;                 // 0 off, 1 scanlines, 2 CRT (scanlines + curvature + vignette)
    // frame rate
    int  fps_limit = 60;          // vblank rate in Hz: 60 = normal; 0 = unlimited; -1 = the display's refresh rate
    int  sim_timing = 1;          // 0 classic (game speed follows frame rate, as on PS2), 1 real-time (fixed speed)
    bool draw_thread = true;      // the drawing on a thread of its own (gs_dma.cpp); read at the start
    int  frameskip = 1;           // 0 off, 1 auto, 2..4 = always draw 1 of n frames
    int  show_fps = 0;            // 0 off, 1 simple, 2 detailed (with frame-time graph)
    int  fps_corner = 0;          // where the counter sits: 0 top left, 1 top right, 2 bottom left, 3 bottom right
    bool pause_unfocused = false;  // pause the game (and its sound) while the window is in the background
    // game data (applied at start: the game reads its database when it boots)
    int  rosters = 0;             // 0 original 2005 rosters, 1 modern (mods/rosters-2026, if present), 2 a league pack (league)
    std::string league;           // rosters 2: the league pack's folder in mods/ (tools/leaguepack.py build: mods/pack-<name>)
    bool commentary = false;       // modern rosters: commentators say new players' surnames (mods/commentary-2026)
    bool launcher = true;         // show the launcher before the game starts
    bool intro_movies = true;     // play the EA Sports logo and the intro movie at boot (off: straight to the title)
    std::string iso;              // the disc image the launcher imported
    std::string features_url;     // where the launcher gets the list of features (empty: the release's, built in)
    bool setup_done = false;      // the first-start setup (disc, features) has been through once
    bool mod_iso = true;           // play with the mod added from its disc image (mods/mvp27, see mod_iso.h), when there is one
    int division = 1;              // which of its games, if there are more: Division I, II, III
    int  ai = 0;                  // CPU play: 0 original (2005), 1 2026 rules (mods/ai-2026)
    int  team = -1;               // home team for the launcher / menu theme (0..29 in the game's order, -1 none)
    bool check_updates = false;    // the launcher looks for a newer version on the releases page at start
    int  menu_size = 100;         // the game's menus, in percent of the size they are laid out for (gs.cpp: menu_scale)
    int  menu_back = 0;           // the menus go back with 0 circle, 1 triangle (as on the PS2)
    int  quick_look = 1;          // the quick menus of a game: 1 in the look of the broadcast that is on (quick_look.inc), 0 as they were before, in slate and gold
    int  scorebug = 0;            // the score bug and the graphics that belong to it: 0 modern (broadcast.cpp), 1 the network's look of 2006 to 2010 (bc_classic.inc); from the next start on
    int  ticker = 1; int camera_back = 1;       // how much more of the field is on the picture: 0 as the game has it, 1 a little, 2 more              // the ticker at the lower edge: 0 never, 1 between the halves, 2 always
    int  light = 4;               // the light of the ballpark (OpenGL): 0 as it was, 1 broadcast, 2 vivid, 3 cinematic, 4 realistic
    int  weather = 4;             // 0 clear, 1 overcast, 2 fog, 3 rain, 4 another one each game
    int background_blur = 1;     // the depth of field: 0 off, 1 while batting, 2 while batting and pitching (OpenGL)
    int zone = 85;               // the strike zone's corners and the ring of the guess while batting: how solid they are, 0 to 100
    int bokeh = 1;               // how large its discs are: 0 small .. 3 huge
    bool round = true;            // rounder bodies (OpenGL)
    int  crowd = 1;               // the people in the stands (OpenGL): 0 the console's, 1 everybody different, in the schools' colours, following the game (crowd.cpp)
    int  hour = 3;                // the time of day in the ballpark: 0 day, 1 evening, 2 night, 3 another one each game
    bool theme = true; int theme_volume = 75;       // the network's theme before the game and between the halves (theme_music.cpp), and how loud
    int  pad_feel = 2;            // what the controller lets one feel: 0 nothing, 1 vibration, 2 also what a DualSense can do (pad_feel.cpp)
    bool trigger_feel = true, light_bar = true;      // L2 and R2 get heavier while pitching; the light bar in the school's colors
    int  skip_pitch = 1;          // the time between two pitches can be skipped with the cross button
    bool swing_feedback = true;   // on the card with the strike zone after a swing: how it was timed, what came of it
    int  hit_style = 0;           // how one bats: 0 the game's own way, 1 with a reticle (Zone, Beta: pci.cpp). What follows belongs to it:
    int  pci_mode = 0, pci_sens = 50, pci_sens_x = 50, pci_sens_y = 50, pci_dead = 8, pci_curve = 1, pci_smooth = 10;      // 0 it follows the stick and comes back, 1 it stays; how it answers to the stick
    int  pci_anchor = 0, pci_anchor_reset = 1;      // where it starts from (middle, up, down, in, away, up in, up away, down in, down away); a place set with L3 holds for 0 a pitch, 1 a batter, 2 a half inning, 3 the game
    int  pci_shape_c = 1, pci_shape_i = 5, pci_shape_o = 2, pci_center_size = 100;      // the shape of each part (pci_shapes.cpp), 0 off
    int  pci_opacity = 85, pci_line = 100, pci_fade = 0, pci_color_c = 0, pci_color_i = 0, pci_color_o = 0, pci_red = 255, pci_green = 120, pci_blue = 0;      // its picture (pci_draw.inc); colors: 0 white .. 7 the school's, 8 the own one
    bool pci_test = false;                          // what the engine works out stands on the screen
    int  throwing = 0;            // fielders throw with 0 the four buttons, 1 the right stick
    int  button_icons = 0;        // the pictures of the buttons: 0 what was used last, 1 PlayStation, 2 Xbox, 3 the keys (pad_icons.cpp)
    int  control_style = 0;       // the buttons on the field: 0 as in MVP 07, 1 as in The Show (control_style.cpp)
    bool lower_delay = false;     // the game waits with each picture until it only just has time for it, and looks at the controller then (pad_time.cpp)
    int  pitching_camera = 0;     // (camera.cpp) 0 the game's own, 1 broadcast, 2 behind the batter
    int  batting_camera = 0;      // 0 the game's own, 1 the strike zone from close by, 2 the same a little wider
    bool menu_music = true;       // the launcher plays the game's menu music from the disc
    int  uniforms = 0;            // 0 the 2005 uniforms, 1 today's looks from the game's own wardrobe (mods/uniforms-2026)
    int  sim_league = 0;          // simulated games: 0 the game's own numbers, 1 the real league of the season being played
    bool head_shapes = false;      // the 15 generic heads with more varied jaws, cheekbones and chins (mods/heads)
    bool portraits = false;        // rendered portraits of today's players (mods/portraits-2026, with the modern rosters)
    int  stadiums = 0;            // 0 the 2005 ballparks, 1 today's names and outfield dimensions (mods/stadiums-2026)
    std::string soundtrack;       // the folder in Soundtrack/ that plays; empty: all of them, "-": only the schools' songs
    bool fight_songs = false;     // the schools' fight songs play among them too (what the Jukebox has on to begin with)
    // audio
    int  volume = 100;            // 0..100 %
    bool mute = false;
    // controls: SDL scancodes, 501 to 505 the buttons of the mouse (left, right, middle, side); SDL controller buttons, 100 and 101 are the left and right trigger. The standard layout is that of
    // MVP Baseball 2004 on the PC: J K L I where the buttons and the bases are (square, cross, circle, triangle), the number pad for the right stick; W A S D for the left one, the arrows, Q E U O, F R, P, Backspace, Tab
    int  key[BIND_COUNT] = {14, 15, 13, 12, 20, 8, 24, 18, 9, 21, 82, 81, 80, 79, 19, 42, 26, 22, 4, 7, 96, 90, 92, 94, 43};
    int  pad[BIND_PADS] = {0, 1, 2, 3, 9, 10, 100, 101, 7, 8, 11, 12, 13, 14, 6, 4};
};
extern Settings g_settings;

bool settings_load(const std::string& path);   // missing file = defaults
bool settings_save(const std::string& path);
std::string settings_path();                    // --config, $MVP_CONFIG or ./mvp07.ini
void settings_set_path(const std::string& path);
bool settings_set(const std::string& key, int value);
bool settings_get(const std::string& key, int& value);    // one setting by its name in the .ini (features turn theirs on/off)
void settings_apply();                          // push values into the runtime (vblank rate, widescreen flag)
double settings_aspect();                       // the picture's aspect ratio (width / height) from aspect
int settings_internal_res(bool gpu, int* across = nullptr);            // the internal resolution in effect (auto resolved, capped)
int settings_fps_limit();                       // fps_limit with -1 (match the display) resolved
extern double g_display_aspect;                 // the desktop's aspect ratio and refresh rate (set by the window code)
extern int g_display_hz;
