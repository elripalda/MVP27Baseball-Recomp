// The broadcast's theme: a mod's audio/theme.mp2 (48 kHz stereo, MPEG layer 2, decoded by pl_mpeg). It plays before the first pitch, between the halves and after the game,
// mixed into the game's own sound. It opens with the picture, goes down as soon as somebody talks and comes back up after him, and is gone when the ball is thrown.
#include "paths.h"
#include "settings.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <vector>
#include "pl_mpeg.h"

static std::atomic<int> s_scene{0}, s_hold{0};           // from the game's thread: 0 nothing, 1 before the game, 2 between two halves, 3 after it; hold: the pause menu
static std::atomic<int> s_told{0};                       // so many blocks of sound since the game last said so: it has left the field when it stops
void theme_scene(int scene, bool hold) { s_scene = scene; s_hold = hold; s_told = 0; }

static std::vector<uint8_t> s_file; static plm_audio_t* s_dec = nullptr; static const plm_samples_t* s_s = nullptr; static unsigned s_i = 0;
static bool load() {
    static bool tried = false; if (tried) return !s_file.empty(); tried = true; std::error_code ec;
    for (const ModFolder& m : mod_folders(false)) {
        FILE* f = nullptr; const std::filesystem::path p = std::filesystem::path(m.path) / "audio" / "theme.mp2";
#if defined(_WIN32)
        f = _wfopen(p.c_str(), L"rb");
#else
        f = fopen(p.c_str(), "rb");
#endif
        if (!f) continue; fseek(f, 0, SEEK_END); const long n = ftell(f); fseek(f, 0, SEEK_SET); s_file.resize(n > 0 ? (size_t)n : 0); if (n > 0 && fread(s_file.data(), 1, s_file.size(), f) != s_file.size()) s_file.clear(); fclose(f); break;
    }
    return !s_file.empty();
}
static const int FRAME = 768;                             // bytes: 1152 samples at 256 kbit/s, 48 kHz (24 ms)
static void open_at(double t) {
    if (s_dec) plm_audio_destroy(s_dec); const size_t at = std::min(s_file.size(), (size_t)(t * 48000 / 1152) * FRAME); s_s = nullptr; s_i = 0;
    s_dec = plm_audio_create_with_buffer(plm_buffer_create_with_memory(s_file.data() + at, s_file.size() - at, 0), 1);
}
static bool next(float& l, float& r) {
    if (!s_dec) return false; if (!s_s || s_i >= s_s->count) { s_s = plm_audio_decode(s_dec); s_i = 0; if (!s_s) return false; }
    l = s_s->interleaved[s_i * 2]; r = s_s->interleaved[s_i * 2 + 1]; s_i++; return true;
}
// lr: the game's sound, n pairs, +-32768
void theme_mix(float* lr, int n) {
    static int playing = 0, last = 0; static double rest = 1e9; static unsigned breaks = 0; static float gain = 0, duck = 1, fast = 0, floor_ = 400, lp = 0, hp = 0; static int talk = 0; static float age = 0;       // (the first bars are heard, whoever talks)
    // somebody talks: the band of a voice stands well above what the crowd does there
    double e = 0; for (int i = 0; i < n; i++) { const float x = (lr[i * 2] + lr[i * 2 + 1]) * .5f; hp += (x - hp) * .045f; const float y = x - hp; lp += (y - lp) * .32f; e += (double)lp * lp; }
    const float now = (float)std::sqrt(e / std::max(1, n)), dt = n / 48000.f; fast += (now - fast) * std::min(1.f, dt / .06f);
    floor_ += (fast - floor_) * std::min(1.f, dt / (fast < floor_ ? .25f : 9.f)); if (fast > std::max(260.f, floor_ * 1.55f)) talk = (int)(.95f * 48000); else talk = std::max(0, talk - n);
    int want = g_settings.theme && (s_hold || ++s_told < 60) ? s_scene.load() : 0; const bool hold = s_hold; if (want && !load()) want = 0;
    if (playing) last = playing, rest = 0; else rest += dt; if (!s_scene && s_told < 60) last = 0;                  // last: the scene that was heard before, rest: seconds since then
    if (want && !playing && want == last && rest < 20 && s_dec) { playing = want; gain = .02f; age = 48000 * 10; }      // the same one again: the game stood still while it read its files. It goes on where it was, it doesn't begin a second time
    else if (want && want != playing && gain < .02f) {          // a new scene: from the start before a game, at the head of one of three phrases between the halves
        static const double cue[3] = {0, 34.56, 60.84}; open_at(want == 1 ? 0 : want == 3 ? 34.56 : cue[breaks++ % 3]); playing = want; gain = 1; duck = 1; age = 0;
    }
    if (!playing) return; age += n;
    const bool on = want == playing && !hold; const float to = on ? 1.f : 0.f, step = 1 / (48000.f * (hold ? .25f : want ? .5f : 1.8f)), low = age < 48000 * 3.2f ? .72f : .43f, vol = g_settings.theme_volume / 100.f;
    for (int i = 0; i < n; i++) {
        gain = to > gain ? std::min(to, gain + 1 / 24000.f) : std::max(to, gain - step); if (gain <= 0) { if (hold && want == playing) return; playing = 0; return; }
        const float d = talk ? low : 1.f; duck += (d - duck) * (d < duck ? 1 / 7000.f : 1 / 34000.f);
        float l, r; if (!next(l, r)) { gain = 0; if (want == 1 || want == 3) { open_at(10.56); gain = 1; } return; }       // it is over: once more, without the opening; a break stays quiet
        const float g = gain * gain * (3 - 2 * gain) * duck * vol * 32768.f; lr[i * 2] += l * g; lr[i * 2 + 1] += r * g;
    }
}
