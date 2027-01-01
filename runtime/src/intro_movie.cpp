// The movie at the start: a mod's movies/intro.mpg (MPEG-1 with MP2 sound, any size and rate). Decoded by pl_mpeg (Dominic Szablewski, MIT licence)
// on a thread of its own that stays a few pictures ahead; pictures that come too late are left out, so the sound never waits.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"
#include "intro_movie.h"
#include <SDL.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

static double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static FILE* open_file(const std::string& p) {
#if defined(_WIN32)
    std::wstring w; for (size_t i = 0; i < p.size();) {                 // UTF-8 path
        unsigned c = (unsigned char)p[i++]; int n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0; if (n) c &= 0x3f >> n;
        while (n-- && i < p.size()) c = c << 6 | ((unsigned char)p[i++] & 0x3f);
        if (c > 0xffff) { c -= 0x10000; w += (wchar_t)(0xd800 + (c >> 10)); w += (wchar_t)(0xdc00 + (c & 0x3ff)); } else w += (wchar_t)c;
    }
    return _wfopen(w.c_str(), L"rb");
#else
    return fopen(p.c_str(), "rb");
#endif
}
static inline unsigned clamp8(int v) { return v < 0 ? 0u : v > 255 ? 255u : (unsigned)v; }
static void to_rgba(const plm_frame_t* f, unsigned* out) {                 // BT.601, studio range
    const int w = (int)f->width, h = (int)f->height;
    for (int y = 0; y < h; y++) {
        const uint8_t* Y = f->y.data + (size_t)y * f->y.width; const uint8_t* B = f->cb.data + (size_t)(y >> 1) * f->cb.width; const uint8_t* R = f->cr.data + (size_t)(y >> 1) * f->cr.width;
        unsigned* o = out + (size_t)y * w;
        for (int x = 0; x < w; x += 2) {
            const int b = B[x >> 1] - 128, r = R[x >> 1] - 128, rr = 104597 * r + 32768, gg = -25675 * b - 53279 * r + 32768, bb = 132201 * b + 32768;
            for (int i = x; i < x + 2 && i < w; i++) { const int l = (Y[i] - 16) * 76309; o[i] = 0xff000000u | clamp8((l + bb) >> 16) << 16 | clamp8((l + gg) >> 16) << 8 | clamp8((l + rr) >> 16); }
        }
    }
}
bool movie_play(const std::string& path, float volume, const std::function<bool(const unsigned*, int, int)>& show) {
    std::vector<uint8_t> file;
    if (FILE* f = open_file(path)) { fseek(f, 0, SEEK_END); const long n = ftell(f); fseek(f, 0, SEEK_SET); file.resize(n > 0 ? (size_t)n : 0); if (file.size() && fread(file.data(), 1, file.size(), f) != file.size()) file.clear(); fclose(f); }
    if (file.empty()) return false;
    // the sound first, all of it
    std::vector<float> pcm; int rate = 0;
    if (plm_t* a = plm_create_with_memory(file.data(), file.size(), 0)) {
        plm_set_video_enabled(a, 0); rate = plm_get_samplerate(a);
        while (plm_samples_t* s = plm_decode_audio(a)) for (unsigned i = 0; i < s->count * 2; i++) pcm.push_back(s->interleaved[i] * volume);
        plm_destroy(a);
    }
    std::unique_ptr<plm_t, void (*)(plm_t*)> a_len(plm_create_with_memory(file.data(), file.size(), 0), [](plm_t* q) { if (q) plm_destroy(q); });      // (only asked for the length: the other one belongs to the worker)
    plm_t* v = plm_create_with_memory(file.data(), file.size(), 0); if (!v || !a_len) return false;
    plm_set_audio_enabled(v, 0); const int w = plm_get_width(v), h = plm_get_height(v); if (w <= 0 || h <= 0) { plm_destroy(v); return false; }
    struct Pic { std::vector<unsigned> px; double t = 0; };
    std::vector<Pic> ring(10); for (Pic& p : ring) p.px.resize((size_t)w * h);
    std::mutex mx; std::condition_variable cv; size_t made = 0, used = 0; bool end = false, stop = false; std::atomic<double> clock{-1.0};
    std::thread worker([&] {
        double last = 0;
        while (plm_frame_t* f = plm_decode_video(v)) {
            if (const double now = clock.load(); now > f->time + 0.05) { if (now - last < 0.2) continue; last = now; }        // too late: don't even turn it into colours; but on a PC that never catches up five pictures a second are shown all the same
            Pic* p; { std::unique_lock<std::mutex> l(mx); cv.wait(l, [&] { return stop || made - used < ring.size(); }); if (stop) return; p = &ring[made % ring.size()]; }
            to_rgba(f, p->px.data()); p->t = f->time;
            std::lock_guard<std::mutex> l(mx); made++; cv.notify_all();
        }
        std::lock_guard<std::mutex> l(mx); end = true; cv.notify_all();
    });
    { std::unique_lock<std::mutex> l(mx); cv.wait_for(l, std::chrono::seconds(2), [&] { return end || made >= ring.size(); }); }
    SDL_AudioDeviceID dev = 0;
    if (!pcm.empty() && rate > 0 && volume > 0 && SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
        SDL_AudioSpec s{}; s.freq = rate; s.format = AUDIO_F32SYS; s.channels = 2; s.samples = 1024;
        if ((dev = SDL_OpenAudioDevice(nullptr, 0, &s, nullptr, 0))) { SDL_QueueAudio(dev, pcm.data(), (Uint32)(pcm.size() * sizeof(float))); SDL_PauseAudioDevice(dev, 0); }
    }
    const double sound = rate > 0 ? pcm.size() / 2.0 / rate : 0, film = std::max(sound, plm_get_duration(a_len.get()));
    const double t0 = seconds(); bool go = true;
    while (go) {
        const double t = seconds() - t0; clock.store(t); if (film > 1 && t > film + 0.5) break;      // (a slow PC: the film ends with its sound)
        const Pic* p = nullptr; bool done;
        {   std::lock_guard<std::mutex> l(mx);
            while (used + 1 < made && ring[(used + 1) % ring.size()].t <= t) used++;                  // the newest one that is due
            if (used < made && ring[used % ring.size()].t <= t) p = &ring[used % ring.size()];
            done = end && used >= made; cv.notify_all();
        }
        if (p) { go = show(p->px.data(), w, h); std::lock_guard<std::mutex> l(mx); used++; cv.notify_all(); }
        else if (done) break;
        else { go = show(nullptr, 0, 0); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
    }
    { std::lock_guard<std::mutex> l(mx); stop = true; cv.notify_all(); }
    worker.join(); if (dev) SDL_CloseAudioDevice(dev);
    plm_destroy(v); return true;
}
