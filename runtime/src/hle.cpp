// Native replacements for guest functions listed in tools/recomp/overrides.txt and wraps.txt (MVP 07 NCAA Baseball).
#include "ee_ops.h"
#include "ee_runtime.h"
#include "settings.h"
#include <functional>
#include "iop.h"
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string>

void hle_return(EEContext* c) { c->r[2].UD[0] = 0; }

int g_year_shift = 0;

// The disc module (0x6443c8-0x645000) waits between polls of the drive. A real drive needed that long; a disc
// image answers at once, so the waits are kept short (the thread still blocks and the others run).
void f_00644360_orig(EEContext* c);
u64 g_cd_delays_cut = 0;
void hle_cd_delay(EEContext* c) {
    const u32 ra = c->r[31].UW[0];
    if (ra >= 0x6443c8 && ra < 0x645100 && c->r[4].UW[0] > 4) { c->r[4].UD[0] = 4; ++g_cd_delays_cut; }
    f_00644360_orig(c);
}

// debug hooks used by the scripted-input tool (gs.cpp)
u32 g_attr_keys[4096]; u32 g_attr_key_n = 0, g_attr_mark = 0;
void db_dump_request(const std::string&) {}

// tty write(buf, len) used by the game's printf: forward to the host console.
void hle_tty_write(EEContext* c) {
    const u32 buf = c->r[4].UW[0], len = c->r[5].UW[0];
    std::string s;
    for (u32 i = 0; i < len && i < 4096; i++) s += (char)ee_rd<u8>(buf + i);
    fprintf(stderr, "[game] %s", s.c_str());
    if (!s.empty() && s.back() != '\n') fputc('\n', stderr);
    c->r[2].SD[0] = (s32)len;
}

// libkernel's wrappers around thread calls patch or read the real kernel: straight to the system calls instead.
void f_0069cd00(EEContext* c); void f_0069ce20(EEContext* c); void f_0069cda0(EEContext* c); void f_0069ce60(EEContext* c);
void hle_start_thread(EEContext* c) { f_0069cd00(c); }
void hle_iwakeup_thread(EEContext* c) { f_0069ce20(c); }
void hle_irotate_queue(EEContext* c) { f_0069cda0(c); }
void hle_isuspend_thread(EEContext* c) { f_0069ce60(c); }

extern int g_nav_icon;                                             // the mod with the new menus is there (below)
// The field's dirt, wall and logo textures are put into video memory once, for good, and their copies in main
// memory are freed (func_004294d0). The loading screen starts with a fade that marks the video memory pool
// (func_004b17a0) and rolls it back to the mark some frames later (func_004b1c40), from another thread. Reading
// the disc took a PS2 far longer than the fade; here the textures were there first and the roll-back dropped them:
// they were sent again every frame from freed memory (bright green dirt). So the load waits for the fade to end.
void f_004294d0_orig(EEContext* c);
void hle_field_load(EEContext* c) {
    static constexpr u32 FADE = 0x0085e558;                   // the fade's picture while one is running, else 0
    const EEContext saved = *c;
    int n = 0;
    while (ee_rd<u32>(FADE) && n < 300) {
        c->r[4].UD[0] = 262; LINK(31, 0x4294d0); f_00644360_orig(c); n++;          // one frame's worth of scan lines
    }
    // The page with the two schools, their records and players was made for a disc that took half a minute; a PC is done before anyone has read a line of it.
    // It stays for four seconds, or until a button is pressed.
    extern u16 g_pad_down; u16 was = 0xffff; int k = 0;
    if (g_nav_icon) for (; k < 240; k++) {
        const u16 now = g_pad_down; if (k > 30 && (now & ~was)) break; was = now;
        c->r[4].UD[0] = 262; LINK(31, 0x4294d0); f_00644360_orig(c);
    }
    std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f);
    rlog("field", "waited %d frames for the loading fade, %d for the page to be read", n, k);
    f_004294d0_orig(c);
}
// The disc module (0x645738) makes a table of all files on the disc and gives up when there are more than the game asked for:
// 560, enough for the 386 of the original, not for a mod with a ballpark for every school.
void f_00645738_orig(EEContext* c);
void hle_file_table(EEContext* c) {
    extern size_t iso_file_count(); const u32 n = (u32)iso_file_count() + 32;
    if (c->r[5].UW[0] < n) { rlog("disc", "table for %u files instead of %u", n, c->r[5].UW[0]); c->r[5].UD[0] = n; }
    f_00645738_orig(c);
}
// The game's font list has names without a file on the disc: ar10b, ar11 ... au11 (numbers 0 to 19). Where a mod adds them to
// FONTS.BIG they are loaded together with frk12, which is there in the menus and on the field, and any screen can use them.
// So are au20b and twc18 (20 and 23), which the game itself only loads for the menus.
u32 g_extra_fonts = 0;                                            // bit per number, set when the mods are read (iso.cpp)
void f_0042c600_orig(EEContext* c);
void hle_load_font(EEContext* c) {
    const u32 mgr = c->r[4].UW[0], which = c->r[5].UW[0];
    f_0042c600_orig(c);
    if (which != 25 || !g_extra_fonts) return;
    const EEContext saved = *c;
    for (u32 i = 0; i < 24; i++) if (g_extra_fonts & (1u << i) || i == 20 || i == 23) { c->r[4].UD[0] = mgr; c->r[5].UD[0] = i; LINK(31, 0x1e4a20); f_0042c600_orig(c); }
    std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f);
}

// The button line at the bottom of the screen has four fixed places, far apart. With a mod that brings textures/teams/nav.txt the buttons
// stand side by side instead, in the order of their numbers (0 is the main button, 1 is back), each as wide as its word.
int g_nav_width[256]; int g_nav_icon = 0, g_nav_gap = 0;           // 1/16 of a page unit
void f_0026def0_orig(EEContext* c);
void f_0026e8b0_orig(EEContext* c);
void f_0026e870(EEContext* c);
static struct Nav { u32 at = 0; u64 used = 0; int w[4] = {}; u32 seen = 0; std::string text[4]; } s_nav[8]; void sb_nav(std::vector<std::pair<int, std::string>> v);      // scorebook.inc: the line is drawn by the runtime
static Nav& nav_of(u32 at) {
    static u64 t = 0; Nav* o = &s_nav[0];
    for (Nav& n : s_nav) { if (n.at == at) { n.used = ++t; return n; } if (n.used < o->used) o = &n; }
    *o = Nav(); o->at = at; o->used = ++t; return *o;
}
static u32 nav_state(u32 at) {
    u32 v = 1; for (u32 i = 0; i < 4; i++) v = v * 64 + (ee_rd<u32>(at + 540 + 4 * i) & 31) * 2 + ((ee_rd<u32>(ee_rd<u32>(at + 524 + 4 * i) + 36) & 3) == 3);
    return v;
}
static void nav_pack(EEContext* c, u32 at) {
    Nav& n = nav_of(at); int x = 0; std::vector<std::pair<int, std::string>> list; n.seen = nav_state(at); const EEContext saved = *c;
    for (u32 b = 0; b < 16; b++) for (u32 i = 0; i < 4; i++) if (ee_rd<u32>(at + 540 + 4 * i) == b && (ee_rd<u32>(ee_rd<u32>(at + 524 + 4 * i) + 36) & 3) == 3) {
        c->r[4].UD[0] = at; c->r[5].UD[0] = i; c->r[6].SD[0] = (x + 8) >> 4; LINK(31, 0x26e7f0); f_0026e870(c);
        x += g_nav_icon + n.w[i] + g_nav_gap; list.push_back({(int)b, n.text[i]});
    }
    if (!list.empty()) sb_nav(std::move(list));
    std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f);
}
void hle_nav_set(EEContext* c) {
    const u32 at = c->r[4].UW[0], i = c->r[5].UW[0], str = c->r[7].UW[0];
    if (g_nav_icon && i < 4) { int w = 0; for (u32 p = str, k = 0; k < 60; k++, p += 2) { const u32 ch = ee_rd<u16>(p); if (!ch) break; w += g_nav_width[ch & 255]; } nav_of(at).w[i] = w; std::string t; for (u32 p = str, k = 0; k < 60; k++, p += 2) { const u32 ch = ee_rd<u16>(p); if (!ch) break; t += ch < 256 ? (char)ch : ch == 0x2019 ? '\'' : ' '; } nav_of(at).text[i] = t; }
    f_0026def0_orig(c);
    if (g_nav_icon) nav_pack(c, at);
}
void hle_nav_off(EEContext* c) {
    const u32 at = c->r[4].UW[0];
    f_0026e8b0_orig(c);
    if (g_nav_icon) nav_pack(c, at);
}
// Tournament and dynasty games begin with the controller between the two schools. X does nothing until it stands with one of them, and nothing on the page said so.
#include "pad.h"
extern std::string g_page_name; void ui_message(const char* m);
extern std::atomic<bool> g_cpu_both; extern std::atomic<int> g_tap_run; bool sb_free_teams(); std::atomic<bool> g_side_none{false};      // (nobody has a school: X means CPU vs. CPU, which the line of buttons says)
std::atomic<int> g_pad_side[6]; std::atomic<bool> g_pad_known{false}, g_pad_none{false}; static bool side_ok(u32 q) { for (u32 i = 0; i < 6; i++) if (const s32 s = ee_rd<s32>(q + 540 + 32 * i); s < -1 || s > 1) return false; return ee_rd<s32>(q + 0x224) < -900; }      // (the last: where its first word would stand, the layout has put it out of the picture)
static void nav_side(u32 at) {
    extern u16 g_pad_down; static const bool script = std::getenv("MVP_INPUT") || std::getenv("MVP_AUTOPRESS"); static int n = 0; static bool was = false; const bool x = ((script ? g_pad_down : g_pad[0].buttons) & PAD_CROSS) != 0, edge = x && !was; was = x;
    const bool teams = g_page_name == "fes_teamselect.fel"; static u32 sel = 0; static int looks = 0, wait = 0; if (!teams && g_page_name != "fes_hrdplayerselect.fel") { n = 0; sel = 0; looks = wait = 0; g_side_none = g_pad_known = g_pad_none = false; for (auto& s : g_pad_side) s = -1; return; }
    // whose side each controller is on: 0 home, 1 away, -1 nobody's. The game's part "CNTRLSELECT" keeps it (32 bytes for each); the runtime draws the pads and the words over them (scorebook.inc, sb_pads), so that nothing flies about
    auto part = [](u32 q) { return ee_rd<u32>(q + 12) == 0x52544e43 && ee_rd<u32>(q + 16) == 0x4c45534c && ee_rd<u32>(q + 20) == 0x544345; };
    if (!sel && looks < 6 && --wait < 0) { wait = 12; looks++; for (u32 q = 0x1000000; q < 0x3000000 && !sel; q += 4) if (ee_rd<u32>(q + 12) == 0x52544e43 && part(q) && side_ok(q)) sel = q; }
    if (sel && part(sel) && side_ok(sel)) for (u32 i = 0; i < 6; i++) g_pad_side[i] = ee_rd<s32>(sel + 540 + 32 * i); else sel = 0; g_pad_known = sel != 0; if (!teams) return;
    int shown = 0; for (u32 i = 0; i < 4; i++) shown += ee_rd<u32>(at + 540 + 4 * i) < 16 && (ee_rd<u32>(ee_rd<u32>(at + 524 + 4 * i) + 36) & 3) == 3;      // the line of buttons has only "Back"
    if (shown == 1) n++; else n = 0; const bool free = sb_free_teams(); g_side_none = free && n >= 10 && !g_tap_run;
    g_pad_none = g_cpu_both && (g_tap_run || shown != 3);              // (they stay in the middle on the pages that follow, though the page only goes on with a side)
    if (shown == 3 && edge && !g_tap_run) g_cpu_both = false;          // (the first step with a side chosen)
    if (n >= 10 && edge && free && !g_tap_run) { g_cpu_both = true; g_tap_run = 1; ui_message("CPU vs. CPU: this game plays by itself"); return; }      // in the middle X means: nobody plays. The page itself only goes on with a side: down and X are pressed for it (frontend.cpp)
    if (n >= 10 && edge) ui_message("Press Up or Down to pick your side");
}
void f_0026f518_orig(EEContext* c);
void hle_nav_tick(EEContext* c) {
    const u32 at = c->r[4].UW[0];
    f_0026f518_orig(c);
    if (g_nav_icon && nav_of(at).seen != nav_state(at)) nav_pack(c, at);
    nav_side(at);
}
// A point of the field on the screen, x and y from 0 to 1. The game's own widescreen mode takes the wider shape of the picture here but forgets that
// the camera also sees 4/3 more in it, so everything pinned to the field stood a third too far from the middle.
extern float g_ws_xscale; void f_004c85c8_orig(EEContext* c); void bc_camera(u32 cam);
void hle_field_point(EEContext* c) {
    const u32 out = c->r[4].UW[0]; bc_camera(c->r[5].UW[0]);
    f_004c85c8_orig(c);
    if (!g_settings.widescreen) return;
    const float k = 1.0f / (g_ws_xscale > 0 ? g_ws_xscale : 4.0f / 3.0f);
    for (int i = 0; i < 2; i++) { const float v = ee_rd<float>(out + 4 * i); ee_wr<float>(out + 4 * i, .5f + (v - .5f) * k); }
}
// The windows with the runners: the button and the shoe over them are as wide as the picture is, a third too wide on 16:9 (the button was a little wide
// before that, too). Their width follows from their height now. (92a6c0, 92a680: width and height in parts of the picture; they stay centred.)
void f_00490ff8_orig(EEContext* c);
void hle_runner_marks(EEContext* c) {
    const float k = .75f / (g_settings.widescreen ? g_ws_xscale > 0 ? g_ws_xscale : 4.0f / 3.0f : 1.0f);
    for (u32 a : {0x92a6c0u, 0x92a680u}) ee_wr<float>(a, ee_rd<float>(a + 4) * k);
    f_00490ff8_orig(c);
}
// After a foul ball or a bad swing the game may show a small window with a replay of the swing in it (batterreplay_top_ball and the like), in the middle of the picture. It asks here whether it may
void f_0049ee48_orig(EEContext* c); void hle_small_replay(EEContext* c) { static const bool keep = std::getenv("MVP_PIP") != nullptr; if (keep) f_0049ee48_orig(c); else c->r[2].SD[0] = 0; }
void f_002ad8a0_orig(EEContext* c); void bc_script(u32 at); void hle_script_replay(EEContext* c) { bc_script(ee_rd<u32>(c->r[5].UW[0] + 3520)); f_002ad8a0_orig(c); }
// How wide a camera sees, in degrees. The places that ask for it to set up a picture (0x4c7000 to 0x4cb000: what is drawn, what is left out, where a point of the field is on the
// screen) get a little more while a game is being played; those that turn one camera into another get what is there. Replays and what is around a game stay as they are.
void f_00458ac0_orig(EEContext* c); bool bc_playing(); void hle_camera_angle(EEContext* c) {
    const u32 ra = c->r[31].UW[0]; f_00458ac0_orig(c); static const float K[3] = {1, 1.07f, 1.14f};
    if (g_settings.camera_back && ra >= 0x4c7000 && ra < 0x4cb000 && bc_playing()) c->f[0].f *= K[std::min(2, std::max(0, g_settings.camera_back))];
    if (extern float photo_wide(float); ra >= 0x4c7000 && ra < 0x4cb000) c->f[0].f = photo_wide(c->f[0].f);      // (the photo mode zooms)
}
// On which side the window with the runners stands (1 left, 0 right): the game goes by the side the batter stands on, and by the ball once it is hit.
void f_0048ff50_orig(EEContext* c); void hle_window_side(EEContext* c) { if (g_nav_icon) c->r[2].SD[0] = 0; else f_0048ff50_orig(c); }
// Every player gets a name out of the game's lists. They were drawn with its random numbers, which start with the clock, so a player had another name
// every day. They now come from one fixed start (4e13d0: the game's own seeding) wherever this is asked for, and the generator goes on from where it was.
void f_00195458_orig(EEContext* c); void f_004e13d0(EEContext* c);
void hle_names_give(EEContext* c) {
    const u32 rnd = 0x989dd0; u32 was[7]; for (int i = 0; i < 7; i++) was[i] = ee_rd<u32>(rnd + 4 * i);
    const GPR128 rosters = c->r[4], ra = c->r[31]; c->r[4].UD[0] = 2027; f_004e13d0(c);
    c->r[4] = rosters; c->r[31] = ra; f_00195458_orig(c);
    for (int i = 0; i < 7; i++) ee_wr<u32>(rnd + 4 * i, was[i]);
}
// After the title the game asks at every start whether players have names or numbers, until options are saved. It gets the answer "names" here;
// what the player picks and saves in Options is left alone. Options: +464 was asked, +460 0 names, 1 numbers.
void f_0076fea8_orig(EEContext* c); void f_00195458(EEContext* c); void f_00195560(EEContext* c);
// At the start the game shows the makers' names for 4 seconds at least (0x2a3728: it goes round in a circle until they are over) and does nothing else in the meantime. Our title picture lies over them.
// Before that it paints the empty screen a hundred times or so, until an old television has found the picture (0x2a2de8, as often as 0x859ac0 says)
void title_hurry() { static const bool as_it_was = std::getenv("MVP_LONG_TITLE") != nullptr; if (as_it_was) return; const u32 shown = ee_rd<u32>(0x85ef64), now = ee_rd<u32>(0x87afac); if (shown && shown <= now && now - shown < 240) ee_wr<u32>(0x85ef64, now - 240); if (ee_rd<s32>(0x859ac0) > 4) ee_wr<u32>(0x859ac0, 4); }
u64 g_title_ready = 0;                                                  // the title waits for START, since this vsync
void hle_first_screens(EEContext* c) {
    static bool fresh = false;
    const u32 me = c->r[4].UW[0], g = ee_rd<u32>(0x857e70), o = g ? ee_rd<u32>(g) : 0, step = ee_rd<u32>(me + 684);
    if (o && !ee_rd<u32>(o + 464)) { ee_wr<u32>(o + 464, 1); ee_wr<u32>(o + 460, 0); fresh = true; }
    // What the game waits for here is only time: 5 seconds for a page with the makers' names and 4 for the flight of its old logo. Our title picture covers both, so they are left out.
    { extern bool sb_title_covers(); const u32 now = ee_rd<u32>(0x87afac); static u32 shown = 0; if (sb_title_covers() && !std::getenv("MVP_LONG_TITLE")) { if (step == 0 && ee_rd<u32>(0x98b178) + 300 > now) ee_wr<u32>(0x98b178, now - 300); if (step == 2) { if (!shown) shown = now; if (now - shown >= 12 && ee_rd<u32>(me + 716) + 240 > now) ee_wr<u32>(me + 716, now - 240); } } }
    f_0076fea8_orig(c);
    if (step == 3 && !g_title_ready) { u64 kernel_vblank_count(); g_title_ready = kernel_vblank_count(); }
    if (fresh && step != 12 && ee_rd<u32>(me + 684) == 12) {               // the step in which the question's answer writes the names into the rosters
        fresh = false; const GPR128 v0 = c->r[2]; c->r[4].UD[0] = g; f_00195458(c); c->r[2] = v0;
        rlog("names", "players have names");
    }
}
// Throwing to the bases: the game has both ways, circle/triangle/square/cross as in the older games and the right stick, but no menu for it.
// +68 of the options (0 buttons, 1 stick): the saved ones and the copy that a match plays with.
void hle_throwing() {
    const auto ok = [](u32 p) { return p >= 0x100000 && p < EE_RAM_SIZE - 256 && !(p & 3); };
    const auto put = [&](u32 o) { if (ok(o) && ee_rd<u32>(o + 68) <= 1 && ee_rd<u32>(o + 60) <= 2 && ee_rd<u32>(o + 64) <= 1) ee_wr<u32>(o + 68, g_settings.throwing ? 1 : 0); };
    if (const u32 g = ee_rd<u32>(0x857e70); ok(g)) put(ee_rd<u32>(g));
    if (const u32 g = ee_rd<u32>(0x857fe8); ok(g)) if (const u32 m = ee_rd<u32>(g + 4); ok(m)) put(ee_rd<u32>(m + 16));
}
void f_007a3f50_orig(EEContext* c); void frontend_settings_changed();
void hle_option_set(EEContext* c) {                                 // the player changes it on the game's own options page: number, options, value
    if (c->r[4].UW[0] == 1 && c->r[6].UW[0] <= 1 && g_settings.throwing != (int)c->r[6].UW[0]) { g_settings.throwing = (int)c->r[6].UW[0]; frontend_settings_changed(); }
    f_007a3f50_orig(c);
}
// The animations of one layout, once a frame. +80 the first one: +0 playing, +4 its name, +20 loops, +28 started at (seconds), +36 its steps, +40 the next one.
// A step: +4 +8 numbers of the two pictures it goes between, +32 the next one. +108 the pictures by number (+76 bit 1: loaded).
void f_0021cbe0_orig(EEContext* c);
static float ee_f(u32 a) { const u32 w = ee_rd<u32>(a); float f; std::memcpy(&f, &w, 4); return f; }
static void ee_f(u32 a, float f) { u32 w; std::memcpy(&w, &f, 4); ee_wr<u32>(a, w); }
// The ball that turns on the loading screens is drawn by the game itself, in a box of its own (x y w h as parts of the screen, one for each kind of
// screen: +612). On widescreen it was a third too wide, and a mod's page may have other things there: textures/teams/ball.txt says where it goes.
float g_load_ball[4]; void f_002a93b0_orig(EEContext* c);
void hle_loading_ball(EEContext* c) {
    const u32 at = 0x905320 + 16 * ee_rd<u32>(c->r[4].UW[0] + 612); float old[4]; for (int i = 0; i < 4; i++) old[i] = ee_f(at + 4 * i);
    const bool move = g_load_ball[2] > 0 && std::fabs(old[0] - .4125f) < .001f && std::fabs(old[1] - .8188f) < .001f;          // (the others stand elsewhere on purpose)
    if (move) for (int i = 0; i < 4; i++) ee_f(at + 4 * i, g_load_ball[i]);
    f_002a93b0_orig(c);
    if (move) for (int i = 0; i < 4; i++) ee_f(at + 4 * i, old[i]);
}
static bool marked(u32 a) { const float len = ee_f(a + 32); return !ee_rd<u32>(a + 20) && len > 0 && len < 0.07f; }       // 40 times as fast as it was: tools/espn/logofit.py
static void slower(u32 a, float k) { ee_f(a + 32, ee_f(a + 32) * k); int n = 0; for (u32 s = ee_rd<u32>(a + 36); s && n < 100; s = ee_rd<u32>(s + 32), n++) { ee_f(s + 12, ee_f(s + 12) * k); ee_f(s + 16, ee_f(s + 16) * k); } }
void bc_gather(EEContext* c); void crowd_gather();
void hle_anim_update(EEContext* c) {
    crowd_gather(); { extern void pci_tick(EEContext*); pci_tick(c); } bc_gather(c); { extern void ach_look(); ach_look(); }                                                            // (once a frame is enough: what the score bug shows)
    const u32 me = c->r[4].UW[0], clock = 0x858af4; const GPR128 a0 = c->r[4], ra = c->r[31]; const u32 now = ee_rd<u32>(clock);
    {   // a page that opens is five and more of these at once that weren't there just before: gs.cpp then lets its parts come in one after the other
        // (the list keeps the ones of the last frames only: they come and go all the time, and with a list that was full every page seemed to open again
        // with every frame, and stayed out of sight. And whatever happens, no more than three pages in three seconds come in like this)
        extern u64 g_gs_frame; extern std::atomic<u64> g_page_open; struct Seen { u32 who = 0; u64 at = 0; }; static Seen list[256]; static u64 first = 0, opened[3] = {}; static int fresh = 0; static u32 turn = 0;
        Seen* mine = nullptr, *spare = &list[0]; for (Seen& e : list) { if (e.who == me) { mine = &e; break; } if (e.at < spare->at) spare = &e; }
        if (!mine || g_gs_frame - mine->at > 4) {
            if (first != g_gs_frame) { first = g_gs_frame; fresh = 0; }
            if (++fresh == 5 && (!opened[turn % 3] || g_gs_frame - opened[turn % 3] > 180)) { opened[turn++ % 3] = g_gs_frame; extern void dt_post(std::function<void()> f); dt_post([] { g_page_open = g_gs_frame; }); }
        }
        if (!mine) mine = spare; *mine = {me, g_gs_frame};
    }
    struct A { u32 at, playing; bool run; }; static std::vector<A> v; v.clear(); bool any = false;
    for (u32 a = ee_rd<u32>(me + 80); a && v.size() < 200; a = ee_rd<u32>(a + 40)) {
        const u32 on = ee_rd<u32>(a); bool run = on && marked(a);
        if (run) {
            bool ready = true; int n = 0;
            for (u32 s = ee_rd<u32>(a + 36); s && n < 100; s = ee_rd<u32>(s + 32), n++) for (u32 k = 4; k <= 8; k += 4) {
                const u32 sc = ee_rd<u32>(me + 108 + 4 * ee_rd<u32>(s + k)); ready = ready && sc && (ee_rd<u32>(sc + 76) >> 1 & 1);
            }
            const float t = now / 60.0f; u32 b; std::memcpy(&b, &t, 4);
            static u32 wait_a = 0; static int waited = 0; if (!ready) { if (wait_a != a) { wait_a = a; waited = 0; } if (++waited > 90) ready = true; }
            if (ready) { any = true; ee_wr<u32>(a + 28, b); } else run = false;
            if (!ready) ee_wr<u32>(a + 28, b);                                // its pictures still load: it starts when they are there
        }
        v.push_back({a, on, run});
    }
    if (any) {                                                              // the clock runs ahead for these alone, then goes back
        for (const A& a : v) { ee_wr<u32>(a.at, a.run); if (a.run) slower(a.at, 40); }
        for (u32 k = 0; k < 600; k++) {                                       // (every tick: a step can be as short as two of them, and the one that takes EA Sports Extras' own rows away was missed)
            bool left = false; for (const A& a : v) left |= a.run && ee_rd<u32>(a.at); if (!left) break;
            ee_wr<u32>(clock, now + k); c->r[4] = a0; c->r[31] = ra; f_0021cbe0_orig(c);
        }
        ee_wr<u32>(clock, now);
        for (const A& a : v) { ee_wr<u32>(a.at, a.run ? 0 : a.playing); if (a.run) slower(a.at, 1 / 40.f); }
    }
    for (const A& a : v) if (!a.run && a.playing && marked(a.at)) ee_wr<u32>(a.at, 0);          // (waiting: nothing yet)
    c->r[4] = a0; c->r[31] = ra; f_0021cbe0_orig(c);
    for (const A& a : v) if (!a.run && a.playing && marked(a.at)) ee_wr<u32>(a.at, a.playing);
}
void f_00202eb8_orig(EEContext* c);
// A mod can turn the Top 25 list into more pages with left and right (projected seeds, bubble, RPI ...), with each page's name and column names in the
// list itself. The layout has a hidden bar for them (MODPAGES): the name goes there, the column's name into the heading, and the rows that part a list are gold.
bool g_mod_pages = false;                                          // the mod's program has these pages (mod_iso.cpp)
static struct { u32 at = 0, col = 0, one = 0, node = 0; std::string x0, x1, first; bool part = false, range = false; } s_page;
static std::string page_text(u32 p) { std::string t; for (u32 i = 0, ch; i < 60 && (ch = ee_rd<u16>(p + 2 * i)); i++) t += ch < 256 ? (char)ch : '?'; return t; }
static bool page_named(u32 node, const char* n) { for (u32 i = 0; ; i++) { if (ee_rd<u8>(node + 12 + i) != (u8)n[i]) return false; if (!n[i]) return true; } }
static u32 page_find(u32 from, const char* n) { for (u32 a = from; a < from + 0x18000 && a + 0x100 < EE_RAM_SIZE; a += 4) if (page_named(a, n)) return a; return 0; }
static void page_put(EEContext* c, u32 node, const std::string& t) {
    if (!node) return;
    const EEContext saved = *c; const u32 sp = c->r[29].UW[0] - 256;
    for (u32 i = 0; i <= t.size() && i < 100; i++) ee_wr<u16>(sp + 2 * i, i < t.size() ? (u8)t[i] : 0);
    c->r[29].SD[0] = (s32)sp; c->r[4].UD[0] = node; c->r[5].UD[0] = sp; { extern void sb_cell_text(u32, u32); sb_cell_text(node, sp); } f_00202eb8_orig(c);
    std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f);
}
static void page_cell(EEContext* c) {
    const u32 node = c->r[4].UW[0], str = c->r[5].UW[0], g = node - 0x58; auto& P = s_page;      // a cell is a group XnYn with one text in it
    if (ee_rd<u8>(g + 12) != 'X' || ee_rd<u8>(g + 14) != 'Y' || ee_rd<u32>(g + 4) != node) return;
    std::string num; for (u32 i = 15; i < 18; i++) num += (char)ee_rd<u8>(g + i);
    const int x = ee_rd<u8>(g + 13) - '0', y = std::atoi(num.c_str());
    const std::string t = page_text(str); static std::string s_week;
    if (x == 0) {
        if (y == 0) { P.at = page_find(node, "MODPAGES"); P.col = P.at ? page_find(node, "TX4") : 0; P.range = false; P.first.clear(); }
        P.x0 = t; if (P.at && P.range && y && !t.empty()) { if (P.first.empty()) P.first = t; page_put(c, P.one, "PLACES " + P.first + "-" + t); }
    }
    if (!P.at) return;
    if (x == 1) { P.node = node; P.x1 = t; if (!y) P.one = node; }
    if (x == 2) {
        P.part = P.x0.empty() && t == "W-L"; static const float gold[3] = {1.f, 198 / 255.f, 39 / 255.f};
        for (u32 i = 0; i < 3; i++) { u32 v; std::memcpy(&v, &gold[i], 4); ee_wr<u32>(P.node + 0x50 + 4 * i, P.part ? v : ee_rd<u32>(node + 0x50 + 4 * i)); }
        if (P.part) c->r[5].UD[0] = str + 2 * (u32)t.size();        // the heading says it
    }
    if (x == 3) {
        if (!y) {
            if (ee_rd<s32>(P.col + 0x48) != -1) s_week = page_text(ee_rd<u32>(P.col + 0x44));
            std::string name = t.empty() ? "TEAM SHEET" : "TOP 25", sub;
            if (P.part) {                                          // "NAME (what it is)" or "NAME: first part"
                name = P.x1; const size_t k = name.find_first_of("(:");
                if (k != std::string::npos) { sub = name.substr(k + 1); name.resize(k); while (!sub.empty() && sub[0] == ' ') sub.erase(0, 1); if (!sub.empty() && sub.back() == ')') sub.pop_back(); }
                while (!name.empty() && name.back() == ' ') name.pop_back();
                P.range = sub.empty(); page_put(c, P.one, sub);
            }
            page_put(c, P.col, P.part || t.empty() ? t : s_week); page_put(c, page_find(P.at, "PAGENAME"), name); ee_wr<u32>(P.at + 0x24, ee_rd<u32>(P.at + 0x24) | 1);
        }
        if (P.part) c->r[5].UD[0] = str + 2 * (u32)t.size();
    }
}
void bc_text(u32 str); void bc_fielder(u32 node, u32 str); void bc_scroll(EEContext* c, u32 node, u32 str); void bc_event(u32 list, u32 id, u32 a, u32 b, float when);
// A picture of a layout keeps the names of its two shapes in five bytes each and copies one into the next: with five letters the end is lost and the copy
// went on through all of the memory.
void f_001ffe18_orig(EEContext* c);
void hle_shape_new(EEContext* c) {
    for (u32 at : {8u, 16u}) { const u32 s = ee_rd<u32>(c->r[29].UW[0] + at); u32 n = 0; while (n < 5 && ee_rd<u8>(s + n)) n++; if (n == 5) { char w[12] = {}; for (int i = 0; i < 11 && (w[i] = (char)ee_rd<u8>(s + i)); i++) {} rlog("mod", "shape name %s is too long", w); ee_wr<u8>(s + 4, 0); } }
    f_001ffe18_orig(c);
}
bool bc_live(u32 phase, bool wanted), bc_live_on(), bc_in_play(); void f_002fa138(EEContext* c); void bc_runners(const u32* who); void f_004906f8_orig(EEContext* c); void f_0048fda0_orig(EEContext* c); void f_00490a70_orig(EEContext* c); void f_001e3a90_orig(EEContext* c);
void hle_windows_wanted(EEContext* c) { const u32 g = ee_rd<u32>(c->r[4].UW[0] + 36), phase = ee_rd<u32>(ee_rd<u32>(g + 1380) + 20); f_004906f8_orig(c); bc_live(phase, c->r[2].UW[0] != 0); if (extern std::atomic<bool> g_photo; g_photo) c->r[2].UD[0] = 0; }
void hle_runners(EEContext* c) {                                        // +52, +56, +60: the one at first, second, third. Only the first window stays, for the one who is the furthest
    const u32 w = c->r[4].UW[0]; f_0048fda0_orig(c); u32 who[3]; for (u32 i = 0; i < 3; i++) who[i] = ee_rd<u32>(w + 52 + 4 * i); bc_runners(who); if (!bc_live_on()) return;
    u32 lead = who[2] ? who[2] : who[1] ? who[1] : who[0];
    if (!lead && bc_in_play()) { const EEContext saved = *c; c->r[29].UD[0] = c->r[29].UW[0] - 512; c->r[4].UD[0] = ee_rd<u32>(w + 36); f_002fa138(c); lead = c->r[2].UW[0]; std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f); c->hi = saved.hi; c->lo = saved.lo; c->fcc = saved.fcc; c->acc = saved.acc; }      // the batter, as soon as he runs
    ee_wr<u32>(w + 52, lead); ee_wr<u32>(w + 56, 0); ee_wr<u32>(w + 60, 0);
}
void hle_windows_draw(EEContext* c) { if (!bc_live_on()) f_00490a70_orig(c); }
void bc_layout(const char* name); void hle_layout_open(EEContext* c) { const u32 p = c->r[5].UW[0]; char n[32] = {}; for (int i = 0; i < 31 && (n[i] = (char)ee_rd<u8>(p + i)); i++) {} bc_layout(n); f_001e3a90_orig(c); }
// how well the pitch was let go, or the swing was timed: early, late, or neither. Whose it is, the original finds out in the same way
void bc_timing(bool pitch, int how); void f_0039b618(EEContext* c);
static bool timing_of_pitch(EEContext* c) {
    const u32 p = ee_rd<u32>(ee_rd<u32>(c->r[5].UW[0] + 1740) + 440); if (!p) return false;
    const EEContext saved = *c; c->r[4].UD[0] = p; c->r[29].UD[0] = c->r[29].UW[0] - 256; f_0039b618(c); const bool r = c->r[2].UW[0] == 0;      // (a player pitches, whichever pitching mode he has)
    std::memcpy(c->r, saved.r, sizeof c->r); std::memcpy(c->f, saved.f, sizeof c->f); c->hi = saved.hi; c->lo = saved.lo; c->fcc = saved.fcc; c->acc = saved.acc; return r;
}
void f_00237898_orig(EEContext* c); void f_00261100_orig(EEContext* c);
void hle_timing_a(EEContext* c) { bc_timing(timing_of_pitch(c), c->r[6].UW[0] ? -1 : c->r[7].UW[0] ? 1 : 0); f_00237898_orig(c); }
void hle_timing_b(EEContext* c) { bc_timing(timing_of_pitch(c), c->r[6].UW[0] ? -1 : c->r[7].UW[0] ? 1 : 0); f_00261100_orig(c); }
// the game's own list of what has happened (24 bytes each: what, when, by whom ...); its scripts, cutscenes and speakers read it
void f_004d80a8_orig(EEContext* c);
void hle_game_event(EEContext* c) { bc_event(c->r[4].UW[0], c->r[5].UW[0], c->r[6].UW[0], c->r[7].UW[0], c->f[12].f); f_004d80a8_orig(c); }
// The mod's two mails about the schedule say "then press Square": there it is the button the player has (Xbox, keys). A mail is set line by line, and the game copies what it is given: ours lies on its stack meanwhile
static bool mail_button(EEContext* c) {
    if (g_page_name.compare(0, 10, "fes_femail")) return false; extern std::string pad_square_word(); const u32 p = c->r[5].UW[0]; if (p < 0x100000 || p >= EE_RAM_SIZE - 1024) return false;
    std::u16string t; for (u32 ch; t.size() < 400 && (ch = ee_rd<u16>(p + 2 * (u32)t.size()));) t += (char16_t)ch; const auto letter = [&](size_t i) { return i < t.size() && t[i] < 128 && std::isalnum((int)t[i]); }; size_t at = 0;
    for (;; at++) { if (at + 6 > t.size()) return false; size_t k = 0; while (k < 6 && (t[at + k] | 32) == u"square"[k]) k++; if (k == 6 && !letter(at + 6) && !(at && letter(at - 1))) break; }
    const std::string w = pad_square_word(); if (w.empty() || w.size() > 40) return false; t.replace(at, 6, std::u16string(w.begin(), w.end()));
    const u64 sp = c->r[29].UD[0]; const u32 to = (u32)sp - 1024; for (u32 i = 0; i <= t.size(); i++) ee_wr<u16>(to + 2 * i, i < t.size() ? (u16)t[i] : 0);
    c->r[29].SD[0] = (s32)to; c->r[5].UD[0] = to; f_00202eb8_orig(c); c->r[29].UD[0] = sp; return true;
}
void hle_text_set(EEContext* c) {
    bc_text(c->r[5].UW[0]); bc_fielder(c->r[4].UW[0], c->r[5].UW[0]); bc_scroll(c, c->r[4].UW[0], c->r[5].UW[0]);
    if (g_mod_pages) page_cell(c); { extern void sb_cell_text(u32, u32); sb_cell_text(c->r[4].UW[0], c->r[5].UW[0]); }
    if (mail_button(c)) return;
    if (g_nav_icon) { const u32 p = c->r[5].UW[0]; u32 n = 0; while (n < 200 && ee_rd<u16>(p + 2 * n) == '-') n++; if (n > 12 && !ee_rd<u16>(p + 2 * n)) c->r[5].UD[0] = p + 2 * n; }
    f_00202eb8_orig(c);
}

// memset by words. The game writes a pattern over all memory it gives back, a help for its makers; what is still shown from there for a moment - the menu
// a film starts from, the uniform that is being left in the mini games - turned bright green. It keeps its last picture now (and the work is saved).
void f_0064ff48_orig(EEContext* c);
void hle_fill(EEContext* c) { static const bool old = std::getenv("MVP_MEMFILL") != nullptr; if (c->r[5].UW[0] == 0xaa55aa55u && !old) { c->r[2] = c->r[4]; return; } f_0064ff48_orig(c); }
// How far a film is, in ms. The player makes up for everything it is behind before it shows the next picture: on a PC too slow for the film that was more
// every time, until one picture took a minute. Now it is told of half a second at most from one shown picture to the next.
extern u64 g_gs_frame; void f_0063e658_orig(EEContext* c);
void hle_film_time(EEContext* c) {
    static u32 me = 0, last = 0, base = 0; static u64 pic = 0;
    const u32 film = c->r[4].UW[0]; f_0063e658_orig(c); u32 t = c->r[2].UW[0];
    if (film != me || t < base) { me = film; last = base = t; }                  // another film
    if (pic != g_gs_frame) { pic = g_gs_frame; base = last; }
    if ((s32)(t - base) > 500) t = base + 500;
    last = t; c->r[2].SD[0] = (s32)t;
}
// movie player: play(this, number, mode). The names stand in a table; the logo and the intro of the old game are only left out the first time
// they are asked for, which is at the start: EA Sports Extras still shows them. START skips a movie, so that is pressed until the game goes on;
// the screen stays black and silent for that moment (frontend.cpp, snd_mix.cpp, iop_pad.cpp).
bool g_movie_skip = false; u64 g_movie_black = 0, g_movie_skip_end = 0; extern u64 g_game_frames;     // g_movie_black: the last picture of a film that was left out stays hidden until this frame
void f_001e4410_orig(EEContext* c); void f_0076ed10_orig(EEContext* c); void f_0076f088(EEContext* c); void f_0021cb68(EEContext* c); void ui_message(const char* m);
static bool film_there(u32 n, char (&w)[12]) {
    std::memset(w, 0, sizeof w); const u32 name = n < 91 ? ee_rd<u32>(0x858c78 + 4 * n) : 0; for (u32 i = 0; i < 11 && name; i++) if (!(w[i] = (char)ee_rd<u8>(name + i))) break;
    if (!w[0]) return true; u32 lba = 0, size = 0; static u8 sec[2048]; const std::string p = std::string("DATA/FRONTEND/MOVIES/") + w + ".MPC";
    return iso_find(p.c_str(), &lba, &size) >= 0 && iso_read_sectors(lba, 1, sec) && !std::memcmp(sec, "MPCh", 4);
}
void hle_learn_page(EEContext* c) {                                    // Learn MVP asks for the film it chose until it is on. One that isn't on the disc: back to its choice
    const u32 page = c->r[4].UW[0]; char w[12];
    if (ee_rd<u32>(page + 528) && !film_there(ee_rd<u32>(page + 532), w)) { rlog("movie", "%s is not on this disc", w); ui_message("This video is not on your game disc"); f_0076f088(c); return; }
    f_0076ed10_orig(c);
}
void hle_movie(EEContext* c) {
    static bool skipped[2];
    const u32 n = c->r[5].UW[0]; if (g_movie_skip) g_movie_black = g_game_frames + 3; g_movie_skip = false; if (getenv("MVP_MOVIE_LOG")) fprintf(stderr, "[movie] %d this0 %x cur %x ra %x frame %llu\n", (int)n, ee_rd<u32>(c->r[4].UW[0]), ee_rd<u32>(c->r[4].UW[0] + 8), c->r[31].UW[0], (unsigned long long)g_game_frames);
    extern bool g_own_intro;                                          // a mod's own intro has played already
    char w[12]; const u32 player = c->r[4].UW[0]; bool skip = false; const bool there = film_there(n, w); if (n != 9 && n >= 8 && !there) {   // (the player itself passes over 0 to 7, the loops behind the first menus)
          // disc images have been made smaller by emptying films: the game waited for ever for their first picture
        static std::string last; if (last != w) rlog("movie", "%s is not on this disc: left out", w); last = w;
        if (!std::strncmp(w, "xsell", 5)) ui_message("This video is not on your game disc");
        c->r[5].UD[0] = 9; skip = true;                                // (the short EA logo in its place, black and at once over)
    }
    if ((!g_settings.intro_movies || g_own_intro) && n < 91) {
        const int k = !strcmp(w, "easports") ? 0 : !strcmp(w, "mvpintro") ? 1 : -1;
        if (k >= 0 && !skipped[k]) skipped[k] = skip = true;
    }
    f_001e4410_orig(c);
    if (skip && ee_rd<u32>(player + 8) < 91) { g_movie_skip = true; g_movie_skip_end = g_game_frames + 600; }                // only if the player took it, and never for ever
}

// The steps before the title: notes about the memory card, the EA logo (film 9), the game's own intro (film 11). The game itself knows a way past both films (0x859b18 isn't 0). Started and then broken off with START
// (hle_movie) the logo ran on for three and a half seconds behind the title picture, and as long as a film is left out there is no sound
void f_00771908_orig(EEContext* c);
void hle_intro_steps(EEContext* c) {
    extern bool g_own_intro; const u32 next = ee_rd<u32>(c->r[4].UW[0] + 684) + 1, was = ee_rd<u32>(0x859b18);
    const bool past = (!g_settings.intro_movies || g_own_intro) && next >= 5 && next <= 7 && !std::getenv("MVP_LONG_TITLE"); if (past) ee_wr<u32>(0x859b18, 1); f_00771908_orig(c); if (past) ee_wr<u32>(0x859b18, was);
}

// Which page comes on. And two questions the pages ask while a game is being set up: about the pitcher, about a man of one of the schools. If nobody is there yet the answer
// is no; the program jumped through a pointer that was empty.
void f_001e33d0_orig(EEContext* c); void f_0025c388_orig(EEContext* c); void f_0018ea68_orig(EEContext* c);
std::string g_page_name; static std::string s_page_now; bool g_on_field = false, g_mini_game = false;            // a mini game: it has its own bar with points, and nothing of the broadcast
void starters_chosen(const EEContext* c);
std::atomic<bool> g_bar_off{false}, g_pause_page{false}; void hle_page_open(EEContext* c) { std::string n; for (u32 p = c->r[5].UW[0], i = 0; p >= 0x100000 && p < EE_RAM_SIZE - 64 && i < 48; i++) { const char k = (char)ee_rd<u8>(p + i); if (!k) break; n += k; } if (n.size() > 1 && n != s_page_now) { g_page_name = s_page_now = n; { extern u64 g_gs_frame; fprintf(stderr, "[page] %s %llu\n", n.c_str(), (unsigned long long)g_gs_frame); }
        { extern std::atomic<bool> g_dyn_game; void dynasty_first_pitch(); for (const char* k : {"dynastyhome", "calendargame", "fplayorsim"}) if (n.find(k) != std::string::npos) g_dyn_game = true; for (const char* k : {"mainmenu", "gamemodes"}) if (n.find(k) != std::string::npos) g_dyn_game = false; const bool parks = n.find("stadium.") != std::string::npos; g_bar_off = parks; g_pause_page = n.find("ingamepausemenu") != std::string::npos; if (g_dyn_game && parks) dynasty_first_pitch(); }
        for (const char* k : {"startinglineup", "fplayorsim.", "teamselect", "stadium", "loading"}) if (n.find(k) != std::string::npos) { starters_chosen(c); break; }
        { extern std::atomic<bool> g_field_page; if (n == "fes_ingamecontrollerinfo.fel") g_field_page = true; }
        for (const char* k : {"ingamebmg", "ingamepmg", "ingamefmg", "ingamehrd", "mgtutorial"}) if (n.find(k) != std::string::npos) g_mini_game = true;
        for (const char* k : {"ingameoverlay", "mainmenu", "loadingout"}) if (n.find(k) != std::string::npos) g_mini_game = false;
        for (const char* k : {"mainmenu", "loadingout", "teamselect", "dynastyhome", "thub", "startingpitcher", "gamemodes"}) if (n == std::string("fes_") + k + ".fel") g_on_field = false;
        if (n.find("ingameoverlay") != std::string::npos) g_on_field = true;
        if (n.find("ingameoverlay") != std::string::npos) { const auto r = [](u32 p) { return p >= 0x100000 && p < EE_RAM_SIZE - 4 ? ee_rd<u32>(p) : 0; }; const u32 m = r(0x8599a0), G = r(m + 8), S = r(r(G + 1732) + 20); fprintf(stderr, "[page]   game %08x (state %u, others %08x %08x), phase %u, schools %08x %08x, half %u, men", G, r(m + 32), r(m + 12), r(m + 16), r(r(G + 1380) + 20), r(S), r(S + 4), r(S + 28)); for (int i = 0; i < 10; i++) fprintf(stderr, " %08x", r(G + 1592 + 4 * i)); fprintf(stderr, "\n"); } } f_001e33d0_orig(c); }
void hle_pitcher_left(EEContext* c) {
    const u32 m = ee_rd<u32>(0x8599a0), G = m ? ee_rd<u32>(m + 8) : 0, man = G ? ee_rd<u32>(G + 1592) : 0, vt = man ? ee_rd<u32>(man + 140) : 0;
    if (!vt || !ee_rd<u32>(vt + 36)) { fprintf(stderr, "[page] no pitcher yet: game %08x man %08x %08x\n", G, man, vt); c->r[2].UD[0] = 0; return; } f_0025c388_orig(c);
}
void hle_man_ready(EEContext* c) { const u32 man = c->r[4].UW[0], vt = man >= 0x100000 ? ee_rd<u32>(man + 4) : 0; if (!vt || !ee_rd<u32>(vt + 28)) { static int n = 0; if (n++ < 20) fprintf(stderr, "[page] asked for a man who isn't there: %08x\n", man); c->r[2].UD[0] = 0; return; } f_0018ea68_orig(c); }

// The rotation. A school's men are put in order by the computer after an injury, and all of them once a week. With the mod's 35 men the list of pitchers lay over the end of the list
// of men (patches.txt, 0x6c9550): the best pitcher was chosen two or three times and places stayed empty, after a month at 118 of 310 schools. If it was such a place's turn, a game
// began without a pitcher and stopped. Seasons saved before that was put right still have those places: before a game the next man who is there takes the turn.
void f_006ca3f8(EEContext* c); void f_001b2038_orig(EEContext* c); void f_001995d8_orig(EEContext* c); void f_0019b670(EEContext* c); void f_006f8748(EEContext* c); void f_006f86d8(EEContext* c);
static void starter_there(const EEContext* c, u32 school) {
    static EEContext k; const auto place = [&](u32 t, u32 i) { k = *c; k.r[4].UD[0] = t; k.r[5].UD[0] = i; f_006f8748(&k); return k.r[2].UW[0] & 255; };
    k = *c; k.r[4].UD[0] = ee_rd<u32>(0x857e70); k.r[5].SD[0] = (s32)school; f_0019b670(&k); const u32 t = k.r[2].UW[0]; if (t < 0x100000 || t >= EE_RAM_SIZE - 0x400) return;
    const u32 turn = ee_rd<u32>(t + 168) >> 10 & 7; if (turn < 3 && place(t, turn) != 255) return;
    if (place(t, 0) == 255 && place(t, 1) == 255 && place(t, 2) == 255) { k = *c; k.r[4].SD[0] = (s32)school; f_006ca3f8(&k); }
    k = *c; k.r[4].UD[0] = t; k.r[5].UD[0] = 1; f_006f86d8(&k); rlog("rotation", "school %u: place %u was empty, now %u's turn", school, turn, ee_rd<u32>(t + 168) >> 10 & 7);
}
static u32 s_side[2];                                                  // the two schools of the game that is being set up
void hle_starter_set(EEContext* c) { const u32 side = c->r[4].UW[0]; if (side != s_side[0]) s_side[1] = s_side[0], s_side[0] = side; starter_there(c, ee_rd<u32>(side + 160)); f_001b2038_orig(c); }
void starters_chosen(const EEContext* c) {                              // "Select Starting Pitcher" takes an (Empty) line too: as soon as the next page comes on, the man whose turn it is stands there again
    for (const u32 side : s_side) { if (side < 0x100000 || side >= EE_RAM_SIZE - 0x2000 || (ee_rd<u8>(side) != 255 && ee_rd<u8>(side + 132) != 255) || !ee_rd<u8>(side + 1500) || ee_rd<u8>(side + 1500) > 40) continue;
        static EEContext k; k = *c; k.r[4].UD[0] = side; k.r[29].UD[0] -= 256; hle_starter_set(&k); if (ee_rd<u8>(side) != 255) { rlog("rotation", "nobody was chosen to start for school %u: number %u of its men", ee_rd<u32>(side + 160), ee_rd<u8>(side)); ui_message("That spot is empty, so your next starter pitches"); } }
}
void hle_starters_two(EEContext* c) { starter_there(c, c->r[5].UW[0]); starter_there(c, c->r[6].UW[0]); f_001995d8_orig(c); }

// The menus look every picture they draw up by its name, in a list of 250 (the mod: 512) files with several names each, and compare texts for it one by one: a third of all the time
// they took. The same, done directly.
extern u8* g_ram; extern bool g_opt_mod27; extern bool g_mod_code; extern u8 g_mod_fn[]; void f_0068fe44_orig(EEContext* c); void f_00432d88_orig(EEContext* c);
void hle_strcmp(EEContext* c) {
    const u32 a = c->r[4].UW[0], b = c->r[5].UW[0]; if (a >= EE_RAM_SIZE - 0x10000 || b >= EE_RAM_SIZE - 0x10000) { f_0068fe44_orig(c); return; }
    const u8* p = g_ram + a, *q = g_ram + b, *const end = g_ram + EE_RAM_SIZE; while (*p && *p == *q) { ++p; ++q; if (p == end || q == end) break; } c->r[2].SD[0] = (s32)*p - (s32)*q;
}
void hle_picture_by_name(EEContext* c) {
    const u32 list = g_opt_mod27 ? 0x7dd0000u : c->r[4].UW[0], n = g_opt_mod27 ? 512 : 250, want = c->r[5].UW[0];
    if ((g_mod_code && (g_mod_fn[(0x432d88 - 0x100000) >> 5] >> ((0x432d88 >> 2) & 7) & 1)) || list >= EE_RAM_SIZE - 60 * n || want >= EE_RAM_SIZE - 64) { f_00432d88_orig(c); return; }
    const u8* w = g_ram + want; for (u32 i = 0; i < n; i++) {
        const u8* e = g_ram + list + 60 * i; u32 used; s32 names; std::memcpy(&used, e, 4); if (!used) continue; std::memcpy(&names, e + 56, 4);
        const u8* p = e + 14; for (s32 k = 0; k < names; k++, p += 5) { if (*p != *w || p + 64 > g_ram + EE_RAM_SIZE) continue; int j = 0; while (p[j] && p[j] == w[j]) j++; if (p[j] == w[j]) { c->r[2].UD[0] = list + 60 * i; return; } }
    }
    c->r[2].UD[0] = 0;
}
