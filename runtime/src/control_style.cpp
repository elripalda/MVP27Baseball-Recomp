// Control Style: which of the player's buttons does what on the field (setting control_style). 0: as in MVP 07. 1, The Show: the places the buttons have in MLB The Show (its button swings, button
// throws), as far as this game can do the same thing; in the menus every button stays as it is. A table of it: docs/CONTROLS.txt
#include "pad_icons.h"
#include "ee_ops.h"
#include "ee_runtime.h"
#include "pad.h"
#include "settings.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>

extern bool g_on_field; extern std::atomic<bool> g_ball_live; extern std::atomic<int> g_swing_want;      // (pci.cpp: 1 the next swing is a contact swing, 2 a power swing)
static bool ok(u32 a) { return a >= 0x100000 && a < EE_RAM_SIZE - 16 && !(a & 3); }
static u32 rd(u32 a) { return ok(a) ? ee_rd<u32>(a) : 0; }
static const bool s_log = std::getenv("MVP_STYLELOG") != nullptr;
enum { R_NONE, R_BAT, R_RUN, R_PITCH, R_FIELD }; static const char* const NAME[] = {"nothing", "bats", "runs", "pitches", "fields"};
static struct { u8 role[16] = {}; u16 raw = 0; int was = -1; bool holds = false; } s_p[2];      // role: what a button that is held was pressed for; holds: his man has the ball

static int role_of(int port) {
    const u32 G = rd(rd(0x8599a0) + 8); if (!g_on_field || !ok(G) || !rd(0x857fe8)) return R_NONE; const u32 ph = rd(rd(G + 1380) + 20), st = rd(rd(G + 1732) + 16); if (ph < 3 || ph > 8 || !ok(st)) return R_NONE;
    int side = -1; for (int t = 0; t < 2; t++) for (int k = 0; k < 4; k++) if (rd(st + 128 + 16 * t + 4 * k) == (u32)port) side = t; if (side < 0) return R_NONE;
    const int bat = rd(rd(rd(G + 1732) + 20) + 28) ? 1 : 0; const u32 ball = rd(rd(G + 1804) + 20); const bool live = g_ball_live; s_p[port].holds = side != bat && live && rd(ball + 804) != 0;
    return side == bat ? live ? R_RUN : R_BAT : live || ph > 5 ? R_FIELD : R_PITCH;
}
u16 control_style(int port, u16 raw) {
    port &= 1; auto& P = s_p[port]; if (!g_settings.control_style) { P.raw = raw; return raw; }
    const u16 down = raw & ~P.raw; P.raw = raw; int now = -1; if (raw) { now = role_of(port); for (int k = 0; k < 16; k++) if (down >> k & 1) P.role[k] = (u8)now; }
    if (s_log && now >= 0 && now != P.was) { P.was = now; std::fprintf(stderr, "[style] player %d %s\n", port + 1, NAME[now]); }
    if (down) for (int k = 0; k < 16; k++) if ((down >> k & 1) && P.role[k] == R_BAT) { const u16 b = (u16)(1u << k); if (b == PAD_CROSS) g_swing_want = 0; else if (b == PAD_SQUARE && !(raw & PAD_R2)) g_swing_want = 2; else if (b == PAD_CIRCLE && !(raw & PAD_R2)) g_swing_want = 1; }
    u16 o = 0; const bool l1 = raw & PAD_L1, l2 = raw & PAD_L2, r2 = raw & PAD_R2;
    for (int k = 0; k < 16; k++) if (raw >> k & 1) {
        const u16 b = (u16)(1u << k); u16 g = b;
        switch (P.role[k]) {
        case R_BAT:                                                  // cross normal, square power, circle contact, triangle bunt; L2 the runners steal. With R2 held the three choose a runner, as in MVP
            if (b == PAD_SQUARE || b == PAD_CIRCLE) g = r2 ? b : PAD_CROSS; else if (b == PAD_TRIANGLE) g = r2 ? b : PAD_R3; else if (b == PAD_L2) g = PAD_L1; else if (b == PAD_L1 || b == PAD_R1 || b == PAD_R2 || b == PAD_R3) g = 0; else if (b == PAD_SELECT) g = PAD_L2; break;
        case R_RUN: if (b == PAD_L2) g = PAD_L1; else if (b == PAD_R2) g = 0; break;
        case R_PITCH:                                                // L2 and a base: pickoff; L1 and cross: pitchout, and circle: walk
            if (l2 && (b == PAD_CIRCLE || b == PAD_TRIANGLE || b == PAD_SQUARE)) g = b | PAD_L1; else if (l1 && b == PAD_CIRCLE) g = PAD_L1 | PAD_R3; else if (l1 && (b == PAD_TRIANGLE || b == PAD_SQUARE)) g = 0; else if (b == PAD_L2) g = PAD_L1; else if (b == PAD_SELECT) g = PAD_L2; else if (b == PAD_R3) g = 0; break;
        case R_FIELD:                                                // the four throw to the bases in both games; L1 to the cutoff man, L2 the next fielder, R1 jump, R2 dive (control_style_sticks), L3 hustle
            if (b == PAD_L1) g = PAD_R2; else if (b == PAD_L2) g = PAD_L1; else if (b == PAD_R1) g = P.holds ? PAD_R1 : 0; else if (b == PAD_R2) g = 0; else if (b == PAD_L3) g = PAD_R1; break;
        }
        o |= g;
    }
    return o;
}
// The sticks: left x y, right x y, 0 to 255
void control_style_sticks(int port, u16 raw, u8 s[4]) {
    if (!g_settings.control_style) return; port &= 1; const auto& P = s_p[port]; const int role = role_of(port); auto pushed = [&](u16 b) { if (!(raw & b)) return false; for (int k = 0; k < 16; k++) if (b >> k & 1) return P.role[k] == role; return false; };
    if (role == R_FIELD && !(g_settings.throwing && P.holds)) {     // the game dives with the right stick to a side, slides with it down, jumps with it up
        const bool jump = pushed(PAD_R1) && !P.holds, dive = pushed(PAD_R2) || (s[3] > 210 && std::abs(s[2] - 128) < 70); if (jump) { s[2] = 128; s[3] = 0; }
        else if (dive) { const int x = s[0] - 128, y = s[1] - 128; if (std::abs(x) > 40 && std::abs(x) * 5 > std::abs(y) * 4) { s[2] = x < 0 ? 0 : 255; s[3] = 128; } else { s[2] = 128; s[3] = 255; } }
    } else if (role == R_BAT) {                         // the lead: L1 more, R1 less
        if (pushed(PAD_L1)) { s[2] = 128; s[3] = 0; } else if (pushed(PAD_R1)) { s[2] = 128; s[3] = 255; }
    } else if (role == R_RUN && std::abs(s[2] - 128) > 90 && std::abs(s[3] - 128) < 60) s[3] = 255;      // a hook slide: the stick to the side alone
}
// The swing without the reticle (pci.cpp, hle_swing_read): the button says which one it is
void control_style_swing(u32 kind, u32 bunt, u32 contact, u32 power) {
    if (!g_settings.control_style || rd(kind) != 1 || rd(bunt)) return; const int w = g_swing_want.exchange(0); if (ok(contact)) ee_wr<u32>(contact, w == 1); if (ok(power)) ee_wr<u32>(power, w == 2);
    if (s_log) std::fprintf(stderr, "[style] %s swing\n", w == 2 ? "power" : w ? "contact" : "normal");
}
int control_style_ic(int ic) { return g_settings.control_style == 1 && ic == IC_L1 ? IC_L2 : ic; }      // what the game shows on the field with L1: the pickoff
// ---- the list of all of them, for the page "Buttons on the Field" (frontend.cpp). The words of the last two columns are buttons (IC_ names), + and /
static const FieldKey T[] = {
    {"Batting"}, {"Swing", "CROSS", "CROSS", "Press it when the ball is over the plate. With the batting control Load and Fire MVP 07 swings with the right stick instead: down, then up. On the keyboard it is always this button."},
    {"Power Swing", "LSTICK_U + CROSS", "SQUARE", "More distance, less room for error. In MVP 07 this is the stick held up with the batting control Classic; Zone Hitting and Load and Fire have it on the triggers."},
    {"Contact Swing", "LSTICK_D + CROSS", "CIRCLE", "A better chance to hit it, less power. In MVP 07 this is the stick held down with the batting control Classic; Zone Hitting and Load and Fire have it on the triggers."},
    {"Check Swing", "CROSS", "CROSS", "Tap the swing button and let go at once."}, {"Bunt", "R3", "TRIANGLE", "Hold it. Let go to pull the bat back."}, {"Aim the Swing", "LSTICK", "LSTICK", "Where the bat goes."},
    {"Men on Base"}, {"Steal, All Runners", "L1", "L2", "Before or during the pitch."}, {"Longer Lead", "RSTICK_U", "L1", "The right stick does it in both styles."}, {"Shorter Lead", "RSTICK_D", "R1", "The right stick does it in both styles."},
    {"Pick One Runner", "CIRCLE / TRIANGLE / SQUARE", "R2 + CIRCLE / TRIANGLE / SQUARE", "The runner on 1st, 2nd or 3rd."}, {"Send Him to a Base", "DPAD", "DPAD", "Right is 1st, up 2nd, left 3rd, down home. Pick the runner first."},
    {"All Runners Advance", "L1", "L1", "While the ball is in play."}, {"All Runners Return", "R1", "R1", "While the ball is in play."}, {"Slide", "RSTICK", "RSTICK", "Up is head first, down feet first, to a side a hook slide."},
    {"Pitching"}, {"Choose the Pitch", "CROSS / CIRCLE / SQUARE / TRIANGLE / R1", "CROSS / CIRCLE / SQUARE / TRIANGLE / R1", "The pitches of the man on the mound."}, {"Aim the Pitch", "LSTICK", "LSTICK", "Hold it where the ball should go."},
    {"Pickoff", "L1 + CIRCLE / TRIANGLE / SQUARE", "L2 + CIRCLE / TRIANGLE / SQUARE", "The button that lies where the base is."}, {"Pitchout", "L1 + CROSS", "L1 + CROSS", "A ball far outside, for the catcher's throw."}, {"Intentional Walk", "L1 + R3", "L1 + CIRCLE", "Puts the batter on first."},
    {"Manager Menus", "L2", "CREATE", "Hold it: bullpen, dugout and how the fielders stand."}, {"Ask Kyle", "L3", "L3", "What the announcer would throw."},
    {"Fielding"}, {"Throw to a Base", "CROSS / CIRCLE / TRIANGLE / SQUARE", "CROSS / CIRCLE / TRIANGLE / SQUARE", "Home, 1st, 2nd, 3rd. Hold it longer to throw harder."}, {"Throw to the Cutoff Man", "R2", "L1", "Hold it longer to throw harder."}, {"Next Fielder", "L1", "L2", "Takes the man closest to the ball."},
    {"Dive", "RSTICK_L / RSTICK_R", "R2", "In The Show style he dives to the side you run to; running down or standing he goes for a sliding catch. The right stick works too."}, {"Sliding Catch", "RSTICK_D", "LSTICK_D + R2", "For a ball that drops in front of him."},
    {"Jump, Climb the Wall", "RSTICK_U", "R1", "The right stick works too."}, {"Hustle", "R1", "L3", "He runs faster for a while."}, {"Fake Throw", "R1", "R1", "While he has the ball."}};
const FieldKey* control_table(int& n) { n = (int)(sizeof T / sizeof *T); return T; }
