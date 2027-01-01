// The photo mode (photo.h): its buttons, the pictures, and the line that says what the buttons do
#include "photo.h"
enum { PHOTO_ZOOM = 1, PHOTO_FOCUS, PHOTO_LOOK, PHOTO_TILT, PHOTO_SAVED, PHOTO_BUSY };
static std::atomic<bool> s_ph_help{true}; static std::atomic<int> s_ph_say{0}; static std::atomic<u64> s_ph_say_t{0}, s_ph_shot_t{0}, s_ph_open_t{0}; static u16 s_ph_was = 0, s_ph_eat = 0; static u64 s_ph_ask = 0;
static void photo_say(int what) { s_ph_say = what; s_ph_say_t = host_time_ns(); }
static void photo_leave() { if (!g_photo) return; photo_close(); s_ph_eat = 0xffff; rlog("photo", "back to the pause menu"); }
static bool photo_enter() { if (!photo_open()) return false; s_ph_ask = 0; g_photo_wait = false; s_ph_help = true; s_ph_say = 0; s_ph_was = 0xffff; s_ph_open_t = host_time_ns(); s_toast.clear(); feel_rest(); rlog("photo", "on"); return true; }
static void photo_shoot() {                             // the ballpark as it is drawn, with all its dots, without a line of ours
    if (host_time_ns() - s_ph_open_t < 400000000ull) return; std::vector<u32> px; int w = 0, h = 0; bool got; { Loan loan; extern bool gs_get_display(std::vector<u32>&, int&, int&); got = gs_get_display(px, w, h); } if (!got) return;
    extern int g_out_lines; const int H = std::max(720, std::min(4320, std::max(g_out_lines, h))) & ~1, W = (int)(H * settings_aspect() + .5) & ~1; std::error_code ec; std::filesystem::create_directories("screenshots", ec); std::string p = "screenshots/MVP 27 Photo " + stamp(); for (int i = 2; std::filesystem::exists(p + ".png", ec) && i < 100; i++) p = "screenshots/MVP 27 Photo " + stamp() + " " + std::to_string(i);
    if (photo_write(std::move(px), w, h, W, H, p + ".png")) { s_ph_shot_t = host_time_ns(); photo_say(PHOTO_SAVED); } else photo_say(PHOTO_BUSY);
}
static void photo_key() {                               // F9: also from the middle of a game, which is paused for it
    extern bool bc_playing(); extern void pad_script_press(const char*, u64); if (g_photo) { photo_leave(); return; } if (photo_enter()) return;
    if (bc_playing() && !g_quick) { s_ph_ask = host_time_ns(); g_photo_wait = true; pad_script_press("START", 3); } else toast("Photo Mode works while a game is paused");
}
// Once per vblank with what is held: does the photo mode have the controller? Then the game gets nothing
template <class Held> static bool photo_input(const Held& held, u16 b) {
    static u64 last = 0; const u64 now = host_time_ns(); const float dt = last ? (float)std::min(.1, (now - last) / 1e9) : 0; last = now; static u64 gone = 0;
    { extern std::atomic<bool> g_pause_root; static bool told = false; if (!told && !g_photo && photo_can()) { told = true; const auto key = [](int i) { return pad_icon(g_settings.pad[i]) >= 0 ? std::string(control_name(i)) : std::string(); }; toast(s_pad ? "Photo Mode: press " + key(BIND_L3) + " and " + key(BIND_R3) + " together" : "Photo Mode: press F9"); } }      // (once each time the game is started)
    if (s_ph_ask) { if (photo_enter()) {} else if (now - s_ph_ask > 6000000000ull) { s_ph_ask = 0; g_photo_wait = false; } }
    if (!g_photo) {
        const u16 both = PAD_L3 | PAD_R3; static bool was = false; const bool on = (b & both) == both; if (on && !was && photo_enter()) { was = on; return true; } was = on;
        s_ph_eat &= b; return s_ph_eat != 0;             // (the button that ended it isn't one for the menu)
    }
    // the game goes on without us, whatever the reason: out
    { if (photo_paused()) gone = 0; else if (!gone) gone = now; else if (now - gone > 400000000ull) { gone = 0; photo_leave(); return true; } }
    PhotoPad p; p.held = b; p.pressed = b & (u16)~s_ph_was; s_ph_was = b; p.dt = dt; auto axis = [&](SDL_GameControllerAxis a) { float v = 0; for (SDL_GameController* c : {s_pad, s_pad2}) if (c) { const float q = SDL_GameControllerGetAxis(c, a) / 32767.f; if (std::fabs(q) > std::fabs(v)) v = q; } return v; };
    auto stick = [&](SDL_GameControllerAxis a, int less, int more) { const float v = axis(a), k = (held(more) ? 1.f : 0.f) - (held(less) ? 1.f : 0.f); return std::fabs(k) > std::fabs(v) ? k * .8f : v; };
    p.lx = stick(SDL_CONTROLLER_AXIS_LEFTX, BIND_LS_LEFT, BIND_LS_RIGHT); p.ly = stick(SDL_CONTROLLER_AXIS_LEFTY, BIND_LS_UP, BIND_LS_DOWN); p.rx = stick(SDL_CONTROLLER_AXIS_RIGHTX, BIND_RS_LEFT, BIND_RS_RIGHT); p.ry = stick(SDL_CONTROLLER_AXIS_RIGHTY, BIND_RS_UP, BIND_RS_DOWN);
    auto pull = [&](int bind) { const int k = g_settings.pad[bind]; const float v = k == 100 ? axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT) : k == 101 ? axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) : 0; return v > .04f ? v : b & (bind == BIND_L2 ? PAD_L2 : PAD_R2) ? .8f : 0.f; }; p.l2 = pull(BIND_L2); p.r2 = pull(BIND_R2);
    photo_move(p); if (b & (PAD_L1 | PAD_R1)) photo_say(PHOTO_ZOOM); if (b & (PAD_UP | PAD_DOWN)) photo_say(PHOTO_FOCUS); if (b & (PAD_LEFT | PAD_RIGHT)) photo_say(PHOTO_TILT);
    if (p.pressed & PAD_SQUARE) { photo_look(1); photo_say(PHOTO_LOOK); } if (p.pressed & PAD_R3) { g_photo_auto = 1; photo_say(PHOTO_FOCUS); } if (p.pressed & PAD_TRIANGLE) s_ph_help = !s_ph_help; if (p.pressed & PAD_CROSS) photo_shoot(); if (p.pressed & PAD_CIRCLE) photo_leave();
    return true;
}
// ---- what is seen of it, on the drawing thread
static float photo_hint(float x, float cy, std::initializer_list<int> binds, const char* label, float a, bool draw) {       // one button or two, and what they do; returns where the next one starts
    const float K = 25; int n = 0; for (int i : binds) {
        const int ic = pics() ? i >= BIND_LS_UP ? i < BIND_RS_UP ? IC_LSTICK : IC_RSTICK : pad_icon(g_settings.pad[i]) : -1; const std::string k = ic >= 0 ? "" : pics() ? pad_name(g_settings.pad[i]) : key_name(g_settings.key[i]); if (n++) x += 4;
        if (ic >= 0) { if (draw) icon(ic, x, cy, K, with_alpha(rgba(255, 255, 255), a)); x += icon_width(ic, K); } else { if (draw) keycap(x, cy, k, a, K - 1); x += keycap_width(k, K - 1); }
    }
    x += 7; if (draw) type(x, cy, label, 20.5f, with_alpha(D_CREAM, a), FONT_BOLD); return x + wide(label, 20.5f, FONT_BOLD) + 22;
}
static void draw_photo() {
    const u64 now = host_time_ns(); static float a = 1; static u64 last = 0; const float dt = last ? (float)std::min(.1, (now - last) / 1e9) : 0; last = now; const bool fresh = now - s_ph_open_t < 60000000ull; if (fresh) a = 0; a = std::clamp(a + (s_ph_help ? dt / .2f : -dt / .15f), 0.f, 1.f);
    if (const float t = (now - s_ph_shot_t) / 1e9f; t < .30f) s_ui.rect(0, 0, (float)s_dw, (float)s_dh, rgba(255, 255, 255, (int)(150 * (1 - t / .30f) * (1 - t / .30f))));      // the shutter
    auto line = [&](float x, bool draw) {
        const bool pad = pics(); const float cy = 1022; if (pad) x = photo_hint(x, cy, {BIND_LS_UP}, "Move", a, draw), x = photo_hint(x, cy, {BIND_RS_UP}, "Look Around", a, draw); else x = photo_hint(x, cy, {BIND_LS_UP, BIND_LS_LEFT, BIND_LS_DOWN, BIND_LS_RIGHT}, "Move", a, draw), x = photo_hint(x, cy, {BIND_RS_UP, BIND_RS_LEFT, BIND_RS_DOWN, BIND_RS_RIGHT}, "Look Around", a, draw);
        x = photo_hint(x, cy, {BIND_L2, BIND_R2}, "Down, Up", a, draw); x = photo_hint(x, cy, {BIND_L1, BIND_R1}, "Zoom", a, draw); x = photo_hint(x, cy, {BIND_LEFT, BIND_RIGHT}, "Tilt", a, draw); x = photo_hint(x, cy, {BIND_DOWN, BIND_UP}, "Focus", a, draw); x = photo_hint(x, cy, {BIND_SQUARE}, "Look", a, draw);
        x = photo_hint(x, cy, {BIND_CROSS}, "Take Picture", a, draw); x = photo_hint(x, cy, {BIND_TRIANGLE}, "Hide", a, draw); return photo_hint(x, cy, {BIND_CIRCLE}, "Back", a, draw) - 22;
    };
    if (a > 0) { const float w = line(0, false), x = 960 - w / 2; box(x - 24, 998, w + 48, 48, with_alpha(D_PINE, .93f * a)); box(x - 24, 998, w + 48, 2, with_alpha(D_GOLD, .85f * a)); line(x, true); }
    if (const int say = s_ph_say; say) {                 // what has just been changed, for a moment
        const float t = (now - s_ph_say_t) / 1e9f, STAY = say == PHOTO_SAVED ? 2.2f : 1.3f, k = std::min(1.f, (STAY - t) / .25f); if (k > 0) {
            char v[64]; const char* n = ""; static const char* const LOOK[] = {"Original", "Broadcast", "Vivid", "Cinematic", "Realistic"}; const float f = g_photo_focus / 12;
            if (say == PHOTO_ZOOM) n = "Zoom", snprintf(v, sizeof v, "%.1fx", 45 / photo_angle()); else if (say == PHOTO_FOCUS) { n = "Focus"; if (f <= 0) snprintf(v, sizeof v, "Everything Sharp"); else snprintf(v, sizeof v, f < 10 ? "%.1f ft" : "%.0f ft", f); } else if (say == PHOTO_LOOK) n = "Look", snprintf(v, sizeof v, "%s", LOOK[std::clamp(g_settings.light, 0, 4)]);
            else if (say == PHOTO_TILT) n = "Tilt", snprintf(v, sizeof v, "%d\xC2\xB0", (int)std::lround(photo_tilt())); else if (say == PHOTO_SAVED) n = "Saved", snprintf(v, sizeof v, "Folder \"screenshots\""); else n = "One Moment", snprintf(v, sizeof v, "The last picture is still being saved");
            const float w = wide(n, 17, FONT_LABEL, .6f) + 14 + wide(v, 24, FONT_BOLD), x = 960 - w / 2, y = s_ph_help ? 942 : 998; box(x - 20, y, w + 40, 44, with_alpha(D_PINE, .93f * k)); type(x, y + 22, n, 17, with_alpha(D_GOLD, k), FONT_LABEL, 0, .6f); type(x + w, y + 22, v, 24, with_alpha(D_CREAM, k), FONT_BOLD, 2);
        }
    }
}
