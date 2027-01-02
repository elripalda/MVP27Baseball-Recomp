// When something was pressed, finer than a picture. The controllers are read by a thread of its own a thousand times a second (on Windows the keys too), and every change is kept with its time.
// The window's thread takes the state from here when it looks for events; the game's own reading of the controller (hle_pad_read, iop_pad.cpp) takes it once more, at the last moment.
#include "pad_time.h"
#include "ee_runtime.h"
#include "settings.h"
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

static const u16 kBit[BIND_PADS] = {PAD_CROSS, PAD_CIRCLE, PAD_SQUARE, PAD_TRIANGLE, PAD_L1, PAD_R1, PAD_L2, PAD_R2, PAD_L3, PAD_R3, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_START, PAD_SELECT};
u16 pad_bind_bit(int bind) { return bind >= 0 && bind < BIND_PADS ? kBit[bind] : 0; }

// ---- the changes, for each player: a ring of states, the newest at head - 1
namespace {
struct Line {
    PadSnap ring[1024]; u32 head = 0, taken = 0, polled = 0;          // taken: how far the game has read, polled: how far the window's thread has looked
    PadSnap src[2] = {};                                              // the controller, and (player 1) the keys: put together at every change
    u64 down[16] = {}, up[16] = {}; u16 was = 0;                      // the game's buttons (after the control style), as the game read them
};
}
static Line s_line[2]; static std::mutex s_mx; static std::atomic<int> s_last{-1};
static std::atomic<bool> s_on_keys{false}; bool pad_on_keys() { return s_on_keys; }      // player 1 plays with the keyboard at the moment
int pad_last_used() { return s_last.exchange(-1); }                  // since the last time somebody asked: 1, 2 that player's controller, 0 a key, -1 nothing
static std::atomic<u64> s_read_at[2] = {};                            // when the state was taken that the game works with now

static PadSnap both(const Line& l) {
    PadSnap o = l.src[0]; const PadSnap& k = l.src[1]; o.buttons |= k.buttons;
    for (int i = 0; i < 4; i += 2) if (o.stick[i] == 128 && o.stick[i + 1] == 128) { o.stick[i] = k.stick[i]; o.stick[i + 1] = k.stick[i + 1]; }
    return o;
}
void pad_source(int port, int from, const PadSnap& s) {              // from: 0 the controller, 1 the keys. s.t: when it was so
    std::lock_guard<std::mutex> lk(s_mx); Line& l = s_line[port]; if (l.src[from].buttons == s.buttons && !std::memcmp(l.src[from].stick, s.stick, 4)) return;
    { bool more = s.buttons & ~l.src[from].buttons; for (int i = 0; i < 4; i++) more |= std::abs(s.stick[i] - 128) > 70; if (more) { s_last = from ? 0 : 1 + port; if (port == 0) s_on_keys = from != 0; } }
    l.src[from] = s; PadSnap n = both(l); n.t = s.t; l.ring[l.head++ % 1024] = n;
}
static PadSnap last_of(const Line& l) { return l.head ? l.ring[(l.head - 1) % 1024] : both(l); }
static u16 went_down(const Line& l, u32 from) {                       // also what is let go again already
    if (l.head - from > 1024) from = l.head - 1024; u16 was = from ? l.ring[(from - 1) % 1024].buttons : 0, o = 0;
    for (u32 i = from; i != l.head; i++) { const u16 b = l.ring[i % 1024].buttons; o |= b & ~was; was = b; } return o;
}
PadSnap pad_look(int port) {                                          // what is held now, and what was pressed since the game has read it last (a quick tap must not get lost), for 60 ms at most
    std::lock_guard<std::mutex> lk(s_mx); Line& l = s_line[port]; PadSnap o = last_of(l); const u64 now = host_time_ns();
    while (l.taken != l.head && now - l.ring[l.taken % 1024].t > 60000000ull) { if (l.head - l.taken > 1024) l.taken = l.head - 1024; if (l.taken + 1 == l.head) break; l.taken++; }
    if (l.head && l.taken + 1 == l.head && now - last_of(l).t > 60000000ull) l.taken = l.head;
    o.buttons |= went_down(l, l.taken); o.t = now; l.polled = l.head; return o;
}
PadSnap pad_take(int port, u16 (*as_game)(int, u16), u16 fixed, bool late) {     // the game reads: the newest state, and the time of every change since the last reading goes to the button of the game it means. late: also what came after the window's thread has looked
    std::lock_guard<std::mutex> lk(s_mx); Line& l = s_line[port]; const u32 end = late ? l.head : l.polled; PadSnap o = end ? l.ring[(end - 1) % 1024] : both(l); if (l.head - l.taken > 1024) l.taken = l.head - 1024; if ((s32)(end - l.taken) < 0) l.taken = end;
    u16 was = l.was, all = 0;
    for (u32 i = l.taken; i != end; i++) {
        const PadSnap& s = l.ring[i % 1024]; const u16 g = as_game ? as_game(port, s.buttons) : s.buttons; const u16 d = g & ~was, u = was & ~g; all |= d; was = g;
        for (int k = 0; k < 16; k++) { if (d >> k & 1) l.down[k] = s.t; if (u >> k & 1) l.up[k] = s.t; }
    }
    l.taken = end; const u16 held = as_game ? as_game(port, o.buttons) : o.buttons; const u64 now = host_time_ns(); s_read_at[port] = now;
    for (int k = 0; k < 16; k++) if ((fixed & ~l.was) >> k & 1 && now - l.down[k] > 40000000ull) l.down[k] = now;      // (pressed by a test script: now)
    l.was = held | fixed; o.raw = o.buttons; o.buttons = held | all | fixed; o.t = now; return o;
}
void pad_forget() { std::lock_guard<std::mutex> lk(s_mx); for (Line& l : s_line) l.taken = l.polled = l.head; }        // what was pressed until now was for a page of ours
void pad_mark(int port, u16 button, u64 when) { std::lock_guard<std::mutex> lk(s_mx); for (int k = 0; k < 16; k++) if (button >> k & 1) s_line[port & 1].down[k] = when; }
// ---- MVP_PADLOG=1: how long the way from the controller to the window is
static const bool s_plog = std::getenv("MVP_PADLOG") != nullptr;
int g_delay_test = std::getenv("MVP_DELAY") ? std::atoi(std::getenv("MVP_DELAY")) : 1;                                                  // (MVP_DELAY=0 is how it was; 1 the late reading, 2 the early picture, 4 the wait before the reading)
bool pad_late_off() { if (!(g_delay_test & 1)) return true; static const bool off = std::getenv("MVP_PADLATE") && std::getenv("MVP_PADLATE")[0] == '0'; return off; }      // MVP_PADLATE=0: as it was, for comparison
namespace { struct Way { u64 frame = 0, vblank = 0, read = 0, list = 0, drawn = 0, shown = 0; }; }
static Way s_way[64]; static std::mutex s_way_mx; extern u64 g_game_frames;      // by the number of the picture: the list that is worked on now is kicked as g_game_frames + 1
void pad_trace(const char*); void pad_log_read(u64 vblank) { if (!s_plog) return; pad_trace("the game reads the controller"); std::lock_guard<std::mutex> lk(s_way_mx); extern bool pad_list_waits(); const u64 f = g_game_frames + 1 + pad_list_waits(); Way& w = s_way[f % 64]; if (w.frame == f) return; w = Way(); w.frame = f; w.vblank = vblank; w.read = host_time_ns(); }
u64 kernel_vblank_ns(); void pad_log_step(u64 frame, int what) {                               // 0 the game has finished its list, 1 it is drawn, 2 it is in the window
    if (!s_plog) return; pad_trace(what == 0 ? "list finished" : what == 1 ? "drawn" : "in the window"); std::lock_guard<std::mutex> lk(s_way_mx); Way& w = s_way[frame % 64]; const u64 now = host_time_ns(); if (w.frame != frame) return; if (what == 0) { w.list = now; return; } if (what == 1) { if (!w.drawn) w.drawn = now; return; } if (w.shown) return; w.shown = now; if (!w.drawn) w.drawn = now;
    static double a[5] = {}, top = 0; static int n = 0; const double d[5] = {(w.read - w.vblank) / 1e6, w.list ? (w.list - w.read) / 1e6 : 0, (w.drawn - w.read) / 1e6, (w.shown - w.read) / 1e6, (w.shown - w.vblank) / 1e6};
    for (int i = 0; i < 5; i++) a[i] += d[i]; top = std::max(top, d[3]); if (++n < (kernel_vblank_ns() > 50000000 ? 15 : 120)) return;
    fprintf(stderr, "[padlog] frame %llu: from vblank to reading %.2f ms, reading to finished list %.2f, to drawn %.2f, to the window %.2f (most %.2f); vblank to the window %.2f\n", (unsigned long long)frame, a[0] / n, a[1] / n, a[2] / n, a[3] / n, top, a[4] / n); for (double& v : a) v = 0; top = 0; n = 0;
}
// MVP_PADLOG=2: what comes after what in a frame, in ms since the last vblank, and from where it was called (addresses for addr2line; MVP_PADTRACE=N: from the Nth picture on)
#if defined(__linux__) && defined(__GLIBC__)
#include <execinfo.h>
#endif
u64 kernel_next_vblank(); u64 kernel_vblank_ns(); u64 kernel_vblank_count();
static std::atomic<u64> s_trace_go{~0ull}; void pad_trace_now() { s_trace_go = g_game_frames; }
void pad_trace(const char* what) {
    static const bool on = s_plog && std::getenv("MVP_PADLOG")[0] == '2'; if (!on || g_game_frames < s_trace_go || g_game_frames > s_trace_go + 5) return;
    static std::mutex mx; std::lock_guard<std::mutex> lk(mx); const u64 now = host_time_ns(); static u64 was = 0; static std::vector<std::pair<std::string, u64>> told;
    fprintf(stderr, "[trace] frame %llu vblank %llu +%.2f ms (+%.2f) %s\n", (unsigned long long)g_game_frames, (unsigned long long)kernel_vblank_count(), ((double)now - (double)(kernel_next_vblank() - kernel_vblank_ns())) / 1e6, was ? (now - was) / 1e6 : 0, what); was = now;
#if defined(__linux__) && defined(__GLIBC__)
    for (auto& t : told) if (t.first == what && t.second == s_trace_go) return; told.push_back({what, s_trace_go}); void* a[24]; const int n = backtrace(a, 24); fprintf(stderr, "[trace]   from"); for (int i = 1; i < n; i++) fprintf(stderr, " %llx", (unsigned long long)((char*)a[i] - (char*)&pad_forget)); fprintf(stderr, "\n");
#endif
}
// ---- When the game looks at the controller. It does so at the beginning of a frame: controller, men and ball move on, and then, before it draws them, it waits until the vblank has started the list
// of the picture before. So a press was up to a vblank old before it was even drawn. With Lower Input Delay (or MVP_DELAY=7) it waits first and looks then, which costs nothing as long as a frame's own work fits between two vblanks
// (s_need); when lists come too late it looks at once again for a while, as before. Lower Input Delay also waits for the end of the time that is left over then.
static float s_need = 6, s_spare = 2.5f; static u64 s_from = 0, s_due = 0; static int s_rest = 0;
void kernel_yield(EEContext* c); void ee_wait_poll(EEContext* c); extern std::atomic<bool> g_skipping; extern bool g_fast_forward;
bool pad_list_waits(); static bool list_waits() { auto rd = [](u32 a) { return *(const u32*)(g_ram + (a & 0x1fffffc)); }; const u32 x = rd(0x8755bc) & 0x1ffffff; return x > 0x100000 && rd(x + 2092) == 1; }      // the last picture's list is done, and the vblank that starts it is still to come
bool pad_list_waits() { return list_waits(); }
void pad_hold(EEContext* c) {
    const u64 span = kernel_vblank_ns(); s_from = 0; s_due = 0; if (g_skipping || g_fast_forward || span < 7000000) return; const float ms = span / 1e6f;
    if ((g_delay_test & 4) || g_settings.lower_delay) { if (s_rest > 0) s_rest--; else if (s_need + s_spare < ms) for (const u64 end = host_time_ns() + span * 5 / 4; list_waits() && host_time_ns() < end;) ee_wait_poll(c); if (list_waits() && !s_rest) s_rest = 300; }
    const u64 next = kernel_next_vblank(), now = host_time_ns(); s_from = now; if (list_waits() || next <= now || next - now > span) { s_from = 0; return; }
    s_due = next; if (!g_settings.lower_delay || s_rest > 0) return; const u64 keep = (u64)((s_need + s_spare) * 1e6f); if (next - now <= keep + 500000) return;
    const u64 until = next - keep; for (u64 t; (t = host_time_ns()) < until && kernel_next_vblank() == next;) { if (until - t > 700000) ee_wait_poll(c); else kernel_yield(c); } s_from = host_time_ns();      // (the picture that is done goes into the window meanwhile: frontend_idle)
}
void pad_list_done() {                                               // the game's own work on this picture is done (then it waits until the one before is drawn)
    if (!s_from) return; const u64 now = host_time_ns(); const float t = (float)((now - s_from) / 1e6), ms = kernel_vblank_ns() / 1e6f; s_from = 0; static float late = 0;
    s_need = t > s_need ? std::min(s_need + (t - s_need) * .2f, ms * .9f) : s_need - (s_need - t) * .01f;      // (one slow picture alone, because Windows had something else to do, doesn't count for much)
    if (s_due && now > s_due) { s_spare = std::min(ms * .24f, s_spare + .5f); late += 1; if (late > 3) { late = 0; s_rest = 300; } } else { s_spare = std::max(1.5f, s_spare - .004f); late = std::max(0.f, late - .02f); }      // (too late a few times in two seconds: as before for a while)
}
static int index_of(u16 b) { for (int k = 0; k < 16; k++) if (b >> k & 1) return k; return 0; }
u64 pad_press_time(u16 b, int port) { std::lock_guard<std::mutex> lk(s_mx); return b ? s_line[port & 1].down[index_of(b)] : 0; }
u64 pad_release_time(u16 b, int port) { std::lock_guard<std::mutex> lk(s_mx); return b ? s_line[port & 1].up[index_of(b)] : 0; }
u64 pad_read_time(int port) { return s_read_at[port & 1]; }
float pad_press_age(u16 b, int port) { const u64 t = pad_press_time(b, port), r = pad_read_time(port); return !t || !r ? -1.f : t >= r ? 0.f : (float)((r - t) / 1e6); }
bool pad_stick_at(int port, int right, u64 t, float& x, float& y) {
    std::lock_guard<std::mutex> lk(s_mx); const Line& l = s_line[port & 1]; const PadSnap* s = nullptr; for (u32 i = l.head, n = 0; i && n < 1024; n++) { const PadSnap& a = l.ring[--i % 1024]; if (a.t <= t) { s = &a; break; } }
    x = y = 0; if (!s) return false; auto f = [](u8 v) { return std::clamp((v - 127.5f) / 127.5f, -1.f, 1.f); }; const int k = right ? 2 : 0; if (s->stick[k] != 128 || s->stick[k + 1] != 128) { x = f(s->stick[k]); y = f(s->stick[k + 1]); } return true;
}

#ifdef MVP_SDL
#define SDL_MAIN_HANDLED
#include <SDL.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <timeapi.h>
#endif
static std::mutex s_dev_mx; static SDL_GameController* s_dev[2] = {};
static std::atomic<bool> s_front{false}, s_run{false};                       // the window is in front
#if defined(_WIN32)
static std::atomic<int> s_vk[BIND_COUNT];
static int vk_of(int sc) {                                            // (501 to 505: the mouse)
    if (sc >= 501 && sc <= 505) { static const int m[5] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2}; return m[sc - 501]; }
    // SDL's number of a key -> the one Windows asks for (by what is printed on it, as Windows does)
    switch (sc) {
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: return VK_RETURN; case SDL_SCANCODE_ESCAPE: return VK_ESCAPE; case SDL_SCANCODE_BACKSPACE: return VK_BACK; case SDL_SCANCODE_TAB: return VK_TAB; case SDL_SCANCODE_SPACE: return VK_SPACE; case SDL_SCANCODE_CAPSLOCK: return VK_CAPITAL;
    case SDL_SCANCODE_LSHIFT: return VK_LSHIFT; case SDL_SCANCODE_RSHIFT: return VK_RSHIFT; case SDL_SCANCODE_LCTRL: return VK_LCONTROL; case SDL_SCANCODE_RCTRL: return VK_RCONTROL; case SDL_SCANCODE_LALT: return VK_LMENU; case SDL_SCANCODE_RALT: return VK_RMENU;
    case SDL_SCANCODE_UP: return VK_UP; case SDL_SCANCODE_DOWN: return VK_DOWN; case SDL_SCANCODE_LEFT: return VK_LEFT; case SDL_SCANCODE_RIGHT: return VK_RIGHT; case SDL_SCANCODE_HOME: return VK_HOME; case SDL_SCANCODE_END: return VK_END; case SDL_SCANCODE_PAGEUP: return VK_PRIOR; case SDL_SCANCODE_PAGEDOWN: return VK_NEXT; case SDL_SCANCODE_INSERT: return VK_INSERT; case SDL_SCANCODE_DELETE: return VK_DELETE;
    case SDL_SCANCODE_KP_0: return VK_NUMPAD0; case SDL_SCANCODE_KP_PERIOD: return VK_DECIMAL; case SDL_SCANCODE_KP_PLUS: return VK_ADD; case SDL_SCANCODE_KP_MINUS: return VK_SUBTRACT; case SDL_SCANCODE_KP_MULTIPLY: return VK_MULTIPLY; case SDL_SCANCODE_KP_DIVIDE: return VK_DIVIDE;
    }
    if (sc >= SDL_SCANCODE_KP_1 && sc <= SDL_SCANCODE_KP_9) return VK_NUMPAD1 + sc - SDL_SCANCODE_KP_1; if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12) return VK_F1 + sc - SDL_SCANCODE_F1;
    const SDL_Keycode k = SDL_GetKeyFromScancode((SDL_Scancode)sc); if (k >= 'a' && k <= 'z') return k - 32; if (k >= '0' && k <= '9') return k; if (k > 32 && k < 256) { const SHORT v = VkKeyScanW((WCHAR)k); if (v != -1) return v & 0xff; } return 0;
}
#endif
static u8 from_axis(int v) { return (u8)((v + 32768) >> 8); }
static PadSnap read_pad(SDL_GameController* c) {                      // (s_dev_mx is held)
    PadSnap s; s.t = host_time_ns(); if (!c) return s;
    for (int i = 0; i < BIND_PADS; i++) { const int b = g_settings.pad[i]; const bool on = b >= 100 ? SDL_GameControllerGetAxis(c, b == 100 ? SDL_CONTROLLER_AXIS_TRIGGERLEFT : SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 8000 : b >= 0 && b < SDL_CONTROLLER_BUTTON_MAX && SDL_GameControllerGetButton(c, (SDL_GameControllerButton)b); if (on) s.buttons |= kBit[i]; }
    static const SDL_GameControllerAxis ax[4] = {SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY, SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY};
    for (int k = 0; k < 4; k += 2) { const u8 x = from_axis(SDL_GameControllerGetAxis(c, ax[k])), y = from_axis(SDL_GameControllerGetAxis(c, ax[k + 1])); const int dz = k ? 0x18 : 0x20; if (std::abs(x - 128) > dz || std::abs(y - 128) > dz) { s.stick[k] = x; s.stick[k + 1] = y; } }
    return s;
}
// The settings in the middle of a game: START together with the touchpad (PlayStation controllers), START together with right on the cross pad (all others). START alone waits 80 ms for the second button,
// or the game's own pause would come up first; let go before that, it counts for 60 ms
static std::atomic<bool> s_chord{false}; bool pad_menu_chord() { return s_chord.exchange(false); }
struct StartHold {
    u64 since = 0, until = 0; bool spent = false;
    bool step(bool down, bool second, u64 t, bool& start) {              // true: both are down now; start: what the game gets to know of it
        start = false; if (spent) { since = until = 0; if (!down && !second) spent = false; return false; } if (down && second) { spent = true; since = until = 0; return true; }
        if (down) { if (!since) since = t; start = t - since >= 80000000ull; } else { if (since && t - since < 80000000ull) until = t + 60000000ull; since = 0; } if (t < until) start = true; return false;
    }
};
static PadSnap read_player(int p) {                                   // (s_dev_mx is held)
    PadSnap s = read_pad(s_dev[p]); SDL_GameController* const c = s_dev[p]; static StartHold h[2]; if (!c) return s; const SDL_GameControllerType k = SDL_GameControllerGetType(c); const bool ps = k == SDL_CONTROLLER_TYPE_PS3 || k == SDL_CONTROLLER_TYPE_PS4 || k == SDL_CONTROLLER_TYPE_PS5 || k == SDL_CONTROLLER_TYPE_VIRTUAL;
    bool start = false; if (h[p].step((s.buttons & PAD_START) != 0, SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_TOUCHPAD) || (!ps && SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)), s.t, start)) s_chord = true;
    s.buttons = (u16)((s.buttons & ~PAD_START) | (start ? PAD_START : 0)); return s;
}
static std::atomic<int> s_raw[2][4]; static void raw_sticks(int p) {      // (s_dev_mx is held) both sticks without the dead zone, for the reticle of the zone hitting
    static const SDL_GameControllerAxis ax[4] = {SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY, SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY}; for (int i = 0; i < 4; i++) s_raw[p][i] = SDL_GameControllerGetAxis(s_dev[p], ax[i]);
}
bool pad_raw_stick(int port, int right, float& x, float& y) { x = y = 0; if (!s_dev[port & 1]) return false; x = std::max(-1.f, s_raw[port & 1][right ? 2 : 0] / 32767.f); y = std::max(-1.f, s_raw[port & 1][right ? 3 : 1] / 32767.f); return true; }
static PadSnap keys_to_snap(bool (*held)(int)) {
    PadSnap s; s.t = host_time_ns(); for (int i = 0; i < BIND_PADS; i++) if (held(i)) s.buttons |= kBit[i];
    static const int d[4][2] = {{BIND_LS_LEFT, BIND_LS_RIGHT}, {BIND_LS_UP, BIND_LS_DOWN}, {BIND_RS_LEFT, BIND_RS_RIGHT}, {BIND_RS_UP, BIND_RS_DOWN}};
    for (int k = 0; k < 4; k++) { const bool l = held(d[k][0]), m = held(d[k][1]); s.stick[k] = l == m ? 0x80 : l ? 0x00 : 0xff; } return s;
}
static bool key_sdl(int b) { static int n = 0; const Uint8* k = SDL_GetKeyboardState(&n); const int c = g_settings.key[b]; if (c >= 501 && c <= 505) { static const int m[5] = {SDL_BUTTON_LEFT, SDL_BUTTON_RIGHT, SDL_BUTTON_MIDDLE, SDL_BUTTON_X1, SDL_BUTTON_X2}; return SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON(m[c - 501]); } return c > 0 && c < n && k[c]; }
bool pad_key_held(int bind) { return key_sdl(bind); }
#if defined(_WIN32)
static bool key_win(int b) { const int v = s_vk[b]; return v && (GetAsyncKeyState(v) & 0x8000); }
#endif
static bool s_keys_by_thread = false;
void pad_pump() {                                                     // window's thread: the keys and controllers as SDL has them now
    if (!s_keys_by_thread) pad_source(0, 1, keys_to_snap(key_sdl));
    std::lock_guard<std::mutex> lk(s_dev_mx); for (int p = 0; p < 2; p++) if (s_dev[p]) pad_source(p, 0, read_player(p)), raw_sticks(p);
}
void pad_key_tap(int scancode) {                                       // a key went down (and may be up again before anybody asks): where no thread looks after the keys
    if (s_keys_by_thread) return; PadSnap s = keys_to_snap(key_sdl); for (int i = 0; i < BIND_PADS; i++) if (g_settings.key[i] == scancode) s.buttons |= kBit[i]; pad_source(0, 1, s);
}
#include <functional>
void host_on_main_stack(const std::function<void()>& f); void pad_pump_events() {
#if defined(__APPLE__)
    host_on_main_stack([] { try { SDL_PumpEvents(); } catch (...) { static int said = 0; if (said++ < 20) { std::fprintf(stderr, "[window] events for the controller: not done\n"); std::fflush(stderr); } } });
#else
    SDL_PumpEvents();
#endif
    pad_pump();
}
static u64 s_samples = 0;
static void sampler() {
#if defined(_WIN32)
    CoInitializeEx(nullptr, COINIT_MULTITHREADED); timeBeginPeriod(1); SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#endif
    while (s_run) {
        bool any = false; { std::lock_guard<std::mutex> lk(s_dev_mx); any = s_dev[0] || s_dev[1]; if (any) { SDL_GameControllerUpdate(); for (int p = 0; p < 2; p++) if (s_dev[p]) pad_source(p, 0, read_player(p)), raw_sticks(p); } }
#if defined(_WIN32)
        if (s_front) { pad_source(0, 1, keys_to_snap(key_win)); any = true; } else pad_source(0, 1, PadSnap());
#endif
        s_samples++; SDL_Delay(any ? 1 : 20);
    }
}
void pad_devices(SDL_GameController* a, SDL_GameController* b, bool front) {      // window's thread, whenever it looks for events: who plays with what; nullptr before a controller is closed
    { std::lock_guard<std::mutex> lk(s_dev_mx); if (a != s_dev[0]) pad_source(0, 0, PadSnap()); if (b != s_dev[1]) pad_source(1, 0, PadSnap()); s_dev[0] = a; s_dev[1] = b; } s_front = front;
#if defined(_WIN32)
    { static int was[BIND_COUNT]; static bool once = false; if (!once || std::memcmp(was, g_settings.key, sizeof was)) { once = true; std::memcpy(was, g_settings.key, sizeof was); for (int i = 0; i < BIND_COUNT; i++) s_vk[i] = vk_of(was[i]); } }
#endif
    static bool started = false; static const bool off = std::getenv("MVP_NO_PADTHREAD") != nullptr; if (started || off) return; started = true; s_run = true;
#if defined(_WIN32)
    s_keys_by_thread = true;
#endif
    std::thread(sampler).detach();
}
bool pad_keys_by_thread() { return s_keys_by_thread; }
#else
bool pad_menu_chord() { return false; }
bool pad_raw_stick(int, int, float& x, float& y) { x = y = 0; return false; } void pad_pump() {} void pad_devices(struct _SDL_GameController*, struct _SDL_GameController*, bool) {} bool pad_keys_by_thread() { return false; } void pad_key_tap(int) {} void pad_pump_events() {}
#endif
void pad_time_end() { if (s_run.exchange(false)) SDL_Delay(3); }
