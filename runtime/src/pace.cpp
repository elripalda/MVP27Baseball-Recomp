// The game's clock and the screen's. The game makes 59.94 pictures a second and keeps to that clock: after something slow it hurries until it has caught up. With VSync every picture waits for the screen, and
// on a 60 Hz screen there is nothing left to hurry with: once the game is behind it stays behind, every swap holds it up for most of a refresh, the next picture then is not ready in time, and it falls to 40 or
// 50 pictures a second with the PC half asleep; the sound, which the game mixes itself, gets holes. So the running game never waits for the screen where the system puts the windows together (a window, the
// ordinary full screen, Steam Deck): nothing tears there, and the screen shows the newest picture. In exclusive full screen it waits, but not with a picture that is late.
// Our own menus wait as ever. MVP_PACE=0: as before, 1: always as in exclusive full screen, 2: never waits. MVP_PACELOG=5: a line every five seconds. MVP_FAKE_HZ=59.88: tests, the swap waits as on a screen of that rate
#include "pace.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "settings.h"
u64 host_time_ns(); void host_sleep_ns(u64); u64 kernel_vblank_late_ns(); u64 kernel_vblank_ns(); extern u64 g_frames_skipped;
static const int kPace = std::getenv("MVP_PACE") ? std::atoi(std::getenv("MVP_PACE")) : -1;
static const double kFake = std::getenv("MVP_FAKE_HZ") ? std::atof(std::getenv("MVP_FAKE_HZ")) : 0; static const int kLog = std::getenv("MVP_PACELOG") ? std::max(1, std::atoi(std::getenv("MVP_PACELOG"))) : 0;
bool pace_on() { return kPace != 0; } bool pace_fake() { return kFake > 0; }
std::atomic<bool> g_pace_live{false};
int pace_interval() {
    if (!g_settings.vsync) return 0; if (!pace_on() || !g_pace_live) return 1;
    const bool alone = kPace == 1 || (kPace != 2 && g_settings.fullscreen && g_settings.fs_exclusive);
    return alone && kernel_vblank_late_ns() < kernel_vblank_ns() / 4 ? 1 : 0;
}
// a screen with one picture waiting: the swap comes back when the one before has gone onto the screen
static u64 s_fake_missed = 0;
static void fake_swap(bool wait) {
    static u64 flip = 0, t0 = 0; const double P = 1e9 / kFake; const u64 now = host_time_ns(); if (!t0) { t0 = flip = now; return; }
    auto slot = [&](u64 t) { return (u64)std::ceil((t - t0) / P); }; const u64 before = flip, k0 = slot(before);
    const u64 k = wait ? std::max(slot(now), k0 + 1) : slot(now); flip = t0 + (u64)(k * P + .5); if (k > k0 + 1) s_fake_missed += k - k0 - 1;
    if (wait) while (host_time_ns() < before) { const u64 t = host_time_ns(); if (before > t + 600000) host_sleep_ns(before - t - 500000); }
}
void pace_game_frame() {                                         // the log
    if (!kLog) return; static std::vector<float> ft; static u64 last = 0, t0 = 0, miss0 = 0, skip0 = 0; const u64 now = host_time_ns(); if (last) ft.push_back((now - last) / 1e6f); last = now; if (!t0) t0 = now;
    if (now - t0 < (u64)kLog * 1000000000ull || ft.empty()) return;
    extern u32 snd_holes(); extern int snd_ahead_ms(); static u32 h0 = 0; const u32 h = snd_holes(); std::sort(ft.begin(), ft.end()); const size_t n = ft.size(); int late = 0; for (float f : ft) late += f > 20;
    fprintf(stderr, "[pace] %.1f fps, 1%% low %.1f, longest %.1f ms, over 20 ms %d of %d, left out %llu, screen missed %llu, holes %u, sound %d ms\n", n / ((now - t0) / 1e9), 1000 / ft[n - 1 - n / 100], ft.back(), late, (int)n, (unsigned long long)(g_frames_skipped - skip0), (unsigned long long)(s_fake_missed - miss0), h - h0, snd_ahead_ms());
    fflush(stderr); h0 = h; miss0 = s_fake_missed; skip0 = g_frames_skipped; ft.clear(); t0 = now;
}
void pace_swap(const std::function<void()>& swap) { swap(); if (kFake > 0) fake_swap(pace_interval() != 0); }
