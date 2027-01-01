// Sends what pad_feel.cpp has mixed to the controllers, by SDL. A DualSense (USB and Bluetooth) takes the triggers as a report of its own; motors and light bar go the usual way, which SDL knows for every
// controller. SDL hands a DualSense's reports to a thread of its own, so nothing here waits; should another driver be slow all the same it is noticed, and gets less to do.
#include "pad_feel.h"
#include "settings.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef MVP_SDL
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>

u64 host_time_ns(); void rlog(const char* tag, const char* fmt, ...);
static const bool s_log = std::getenv("MVP_FEELLOG") != nullptr, s_test = std::getenv("MVP_FEELPAD") != nullptr;
namespace { struct Dev {
    SDL_GameController* pad = nullptr; SDL_JoystickID id = -1; bool ds5 = false, led = false, rumble = false; u8 fx[11] = {}; u16 low = 0, high = 0; u32 light = ~0u; u64 at = 0, fx_at = 0, slow_from = 0; int slow = 0; bool again = false;
}; }
static Dev s_dev[2];
static std::atomic<bool> s_armed{false}; static bool s_resting = true;          // armed: a trigger or a motor is on somewhere
static double ms() { return host_time_ns() / 1e6; }

static bool triggers(Dev& d, const u8 fx[11]) { u8 b[DS5_BYTES]; ds5_packet(b, fx, fx); d.fx_at = host_time_ns(); d.again = true; return SDL_GameControllerSendEffect(d.pad, b, DS5_BYTES) == 0; }
// how long a call took: a driver that keeps the game's thread waiting again and again gets no more vibration
static void timed(Dev& d, double from, const char* what) {
    const double t = ms() - from; if (t < 8) return; const u64 now = host_time_ns(); if (now - d.slow_from > 20000000000ull) { d.slow_from = now; d.slow = 0; }
    if (++d.slow == 5) { d.rumble = d.ds5 = false; rlog("pad", "%s took %.0f ms, again and again: no vibration for this controller", what, t); }
}
static void all_off(bool lights) {
    u8 off[11]; ds5_trigger_off(off);
    for (Dev& d : s_dev) if (d.pad) { if (d.ds5 && std::memcmp(d.fx, off, 11)) { triggers(d, off); std::memcpy(d.fx, off, 11); } if (d.low || d.high) SDL_GameControllerRumble(d.pad, 0, 0, 0); d.low = d.high = 0; if (lights && d.led && d.light != ~0u && d.light) { SDL_GameControllerSetLED(d.pad, 0, 0, 64); d.light = ~0u; } }
    s_armed = false;
}
// ---- the end of the program. The triggers of a DualSense stay as they are until somebody tells them otherwise
static SDL_sem* s_wake = nullptr; static std::atomic<int> s_panic{0};
static void keeper() { SDL_SemWait(s_wake); all_off(true); SDL_Delay(30); s_panic = 2; }              // (30 ms: SDL's own thread has to get it out)
void feel_panic() {                                                      // from a crash: what holds which lock nobody knows, so it is done by a thread that is there already, and nobody waits long for it
    if (!s_armed || !s_wake || s_panic.exchange(1)) return; SDL_SemPost(s_wake); extern void host_sleep_ns(u64); for (int i = 0; i < 40 && s_panic != 2; i++) host_sleep_ns(5000000);
}
void feel_end() { if (!s_armed) return;                                                   // closing a controller waits until its last report is out (up to 30 ms)
    all_off(true); for (Dev& d : s_dev) if (d.pad && SDL_GameControllerFromInstanceID(d.id) == d.pad) { if (d.ds5) SDL_Delay(25); d.pad = nullptr; }
}
static void arm() {
    static bool once = false; if (!once) { once = true; s_wake = SDL_CreateSemaphore(0); if (s_wake) std::thread(keeper).detach(); } s_armed = true;
}

void feel_hints() {                                                      // by Bluetooth a DualSense and a DualShock 4 only take commands in their full mode, which SDL has to ask for
    const bool want = g_settings.pad_feel || g_settings.light_bar; SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5, "1"); SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4, "1");
    if (want) { SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5_RUMBLE, "1"); SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4_RUMBLE, "1"); }
}
// ---- MVP_FEELPAD=1: a controller that isn't there; it says what it is told, and the tests hold its sticks (file /tmp/run/vpad: buttons, left x y, right x y, L2, R2)
static int vp_rumble(void*, Uint16 a, Uint16 b) { fprintf(stderr, "[vpad] motors %.2f %.2f\n", a / 65535., b / 65535.); return 0; }
static int vp_led(void*, Uint8 r, Uint8 g, Uint8 b) { fprintf(stderr, "[vpad] light bar %d %d %d\n", r, g, b); return 0; }
static int vp_effect(void*, const void* p, int n) { const u8* b = (const u8*)p; fprintf(stderr, "[vpad] report of %d:", n); for (int i = 0; i < n; i++) if (i < 2 || (i >= 10 && i < 32) || b[i]) fprintf(stderr, " %s%02x", i == 10 ? "R " : i == 21 ? "L " : "", b[i]); fprintf(stderr, "\n"); return 0; }
static void vpad() {
#if SDL_VERSION_ATLEAST(2, 24, 0)
    static SDL_Joystick* j = nullptr; static int state = 0;
    if (!state) {
        state = 1; SDL_VirtualJoystickDesc d; SDL_zero(d); d.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION; d.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER; d.naxes = SDL_CONTROLLER_AXIS_MAX; d.nbuttons = 15; d.vendor_id = 0x054c; d.product_id = 0x0ce6; d.name = "Virtual DualSense";
        d.Rumble = vp_rumble; d.SetLED = vp_led; d.SendEffect = vp_effect; const int i = SDL_JoystickAttachVirtualEx(&d); if (i >= 0) j = SDL_JoystickOpen(i); fprintf(stderr, "[vpad] %s\n", j ? "is there" : SDL_GetError());
    }
    if (!j) return; static double at = 0; if (ms() - at < 15) return; at = ms(); if (FILE* f = fopen("/tmp/run/vpad", "r")) {
        unsigned b = 0; float a[6] = {}; if (fscanf(f, "%x %f %f %f %f %f %f", &b, &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) >= 1) { for (int i = 0; i < 15; i++) SDL_JoystickSetVirtualButton(j, i, b >> i & 1); for (int i = 0; i < 4; i++) SDL_JoystickSetVirtualAxis(j, i, (Sint16)(a[i] * 32767)); for (int i = 4; i < 6; i++) SDL_JoystickSetVirtualAxis(j, i, (Sint16)(a[i] * 65535 - 32768)); } fclose(f); }
#endif
}
static void look(Dev& d, SDL_GameController* c) {                       // another one, or none: nothing of what was sent before counts any more
    const SDL_JoystickID id = c ? SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(c)) : -1; if (c == d.pad && id == d.id) return; d = Dev(); if (!c) return; d.pad = c; d.id = id;
    const SDL_GameControllerType t = SDL_GameControllerGetType(c); d.ds5 = t == SDL_CONTROLLER_TYPE_PS5 || (s_test && t == SDL_CONTROLLER_TYPE_VIRTUAL); d.led = SDL_GameControllerHasLED(c); d.rumble = true; ds5_trigger_off(d.fx);
    if (d.ds5 && g_settings.pad_feel == 2 && !triggers(d, d.fx)) { d.ds5 = false; rlog("pad", "a DualSense, but it takes no trigger effects (%s)", SDL_GetError()); }      // (once at the start: whatever another game has left there)
    rlog("pad", "vibration %d, light bar %d, triggers %d", (int)SDL_GameControllerHasRumble(c), (int)d.led, (int)d.ds5);
}
void feel_send(SDL_GameController* p1, SDL_GameController* p2) {
    if (s_test) vpad(); const int mode = g_settings.pad_feel; SDL_GameController* const P[2] = {p1, p2};
    { static int was = -1; const int w = mode * 2 + g_settings.light_bar; if (w != was) { if (was >= 0) feel_hints(); was = w; } }      // (switched on while playing)
    const double t0 = ms(); static double fake = 0; if (static const char* e = std::getenv("MVP_FEELTEST"); e) { if (!fake) fake = t0; extern void feel_test(double); feel_test(t0 - fake); }
    for (int p = 0; p < 2; p++) {
        Dev& d = s_dev[p]; look(d, P[p]); if (!d.pad) continue; const u64 now = host_time_ns(); if (now - d.at < 7000000) continue; const FeelOut o = mode || g_settings.light_bar ? feel_mix(p, mode == 2) : FeelOut();
        if (d.ds5) {                                                      // the triggers only when they change, and no more than ten times a second
            u8 off[11]; ds5_trigger_off(off); const u8* fx = mode == 2 ? o.trigger : off; if (std::memcmp(fx, d.fx, 11) && (now - d.fx_at > 100000000 || fx[0] == 0x05)) { d.at = now; if (fx[0] != 0x05) arm(); const double f = ms(); triggers(d, fx); std::memcpy(d.fx, fx, 11); timed(d, f, "a trigger effect"); if (s_log) fprintf(stderr, "[feel] player %d: triggers %02x %02x%02x %02x%02x%02x%02x\n", p + 1, fx[0], fx[2], fx[1], fx[6], fx[5], fx[4], fx[3]); }
        }
        if (d.rumble) {                                                   // it stops by itself a fifth of a second after the last word from here, should the game get stuck
            u16 l = mode ? (u16)(std::pow(o.low, .8f) * 65535) : 0, h = mode ? (u16)(std::pow(o.high, .8f) * 65535) : 0; l &= 0xff00; h &= 0xff00; const bool runs = l || h, change = std::abs((int)l - d.low) > 1200 || std::abs((int)h - d.high) > 1200 || (!runs && (d.low || d.high));
            if (change || (runs && (d.again || now - d.at > 90000000))) { d.at = now; if (runs) arm(); if (!change) l ^= 0x100; d.low = l; d.high = h; d.again = false; const double f = ms(); if (SDL_GameControllerRumble(d.pad, l, h, runs ? 200 : 0) != 0) { d.rumble = false; } timed(d, f, "the vibration"); }
        }
        if (d.led) {
            const u32 c = g_settings.light_bar ? o.light : 0; if (c != d.light && !(d.light == ~0u && !c)) { d.light = c ? c : ~0u; const u32 v = c ? c : 0x000040; SDL_GameControllerSetLED(d.pad, (Uint8)(v >> 16), (Uint8)(v >> 8), (Uint8)v); if (s_log) fprintf(stderr, "[feel] player %d: light bar %06x\n", p + 1, v); }      // (0, 0, 64: how SDL lights the first controller)
        }
    }
    s_resting = false;
}
void feel_rest() { if (s_resting) return; s_resting = true; all_off(false); }
#else
void feel_hints() {} void feel_send(struct _SDL_GameController*, struct _SDL_GameController*) {} void feel_rest() {} void feel_panic() {}
#endif
