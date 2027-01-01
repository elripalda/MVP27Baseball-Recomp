#include "player.h"
#include "iop.h"
#include "music_import.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <random>
#include <set>

// ---------------------------------------------------------------- the order
int shuffle_next(const std::vector<std::string>& keys, const std::string& now) {
    static const char* const FILE_ = "music/played.txt"; static std::vector<std::string> had; static bool read = false; if (keys.empty()) return -1;
    if (!read) { read = true; if (FILE* f = song_file(FILE_, "r")) { char l[700]; while (std::fgets(l, sizeof l, f)) { size_t n = std::strlen(l); while (n && (l[n - 1] == '\n' || l[n - 1] == '\r')) l[--n] = 0; if (n) had.push_back(l); } std::fclose(f); } }
    std::vector<int> left; for (int round = 0; round < 2 && left.empty(); round++) {
        const std::set<std::string> h(had.begin(), had.end()); for (int i = 0; i < (int)keys.size(); i++) if (!h.count(keys[(size_t)i]) && (keys[(size_t)i] != now || keys.size() == 1)) left.push_back(i);
        if (left.empty()) { had.clear(); if (!now.empty()) had.push_back(now); }      // all of them were heard: from the beginning, but not with the one that has just ended
    }
    if (left.empty()) return 0; static std::mt19937 rng(std::random_device{}()); const int k = left[rng() % left.size()]; had.push_back(keys[(size_t)k]);
    if (FILE* f = song_file(FILE_, "w")) { for (auto& s : had) std::fprintf(f, "%s\n", s.c_str()); std::fclose(f); } return k;
}

// ---------------------------------------------------------------- one song: an EA "SCHl" stream, blocks of EA-XA ADPCM per channel
struct Reader {
    u32 lba = 0, size = 0; u64 pos = 0; int rate = 44100, ch = 2, rev = 3; int hist[2][2] = {}; std::vector<s16> pcm; size_t at = 0; double frac = 0; bool open = false, end = false;
    std::vector<u8> buf; u32 buf_at = ~0u; float gain = 0;
    bool rd(u64 off, void* dst, size_t n) {
        u8* o = (u8*)dst; if (off + n > size) return false; const u32 S = 32;
        while (n) { const u32 b = (u32)(off / 2048 / S); if (b != buf_at) { const u32 first = b * S, c = std::min<u32>(S, (size + 2047) / 2048 - first); buf.resize((size_t)S * 2048); if (!iso_read_sectors(lba + first, c, buf.data())) return false; buf_at = b; } const size_t in = (size_t)(off - (u64)b * S * 2048), k = std::min(n, buf.size() - in); std::memcpy(o, &buf[in], k); o += k; off += k; n -= k; }
        return true;
    }
    bool start(const std::string& path) {
        *this = Reader(); if (iso_find(path.c_str(), &lba, &size) < 0 || size < 64) return false; u8 h[8]; if (!rd(0, h, 8) || std::memcmp(h, "SCHl", 4)) return false; const u32 hs = h[4] | h[5] << 8 | h[6] << 16 | (u32)h[7] << 24; if (hs < 12 || hs > 4096) return false;
        std::vector<u8> pt(hs); if (!rd(0, pt.data(), hs)) return false; int codec = 10; rate = 22050; ch = 1; rev = 1;
        for (size_t i = 12; i + 2 < hs;) { const u8 tag = pt[i++]; if (tag == 0xff) break; if (tag >= 0xfc) continue; const u8 len = pt[i++]; u32 v = 0; for (int k = 0; k < len && i < hs; k++) v = v << 8 | pt[i++]; if (tag == 0x82) ch = (int)v; else if (tag == 0x84) rate = (int)v; else if (tag == 0x80) rev = (int)v; else if (tag == 0xa0) codec = (int)v; }
        if (ch < 1 || ch > 2 || rate < 8000 || rate > 48000 || codec != 10) return false; pos = hs; open = true; return true;
    }
    int channel(const u8* p, size_t n, int count, s16* out, int* hi) {
        static const int T[8] = {0, 240, 460, 392, 0, 0, -208, -220}; int h1 = hi[0], h2 = hi[1], done = 0; size_t q = 0; if (rev < 3) { if (n < 4) return 0; h1 = (s16)(p[0] | p[1] << 8); h2 = (s16)(p[2] | p[3] << 8); q = 4; }
        while (done < count && q < n) {
            const u8 f = p[q]; if (f == 0xee && rev >= 3) { if (q + 61 > n) break; h1 = (s16)(p[q + 1] << 8 | p[q + 2]); h2 = (s16)(p[q + 3] << 8 | p[q + 4]); for (int i = 0; i < 28 && done < count; i++) out[(size_t)done++ * ch] = (s16)(p[q + 5 + i * 2] << 8 | p[q + 6 + i * 2]); q += 61; continue; }
            if (q + 15 > n) break; const int c1 = T[f >> 4 & 3], c2 = T[(f >> 4 & 3) + 4], sh = (f & 15) + 8;
            for (int i = 0; i < 28 && done < count; i++) { const u8 b = p[q + 1 + i / 2]; const int nib = i & 1 ? b & 15 : b >> 4; int s = (int)((u32)nib << 28) >> sh; s = std::clamp((s + c1 * h1 + c2 * h2 + 128) >> 8, -32768, 32767); h2 = h1; h1 = s; out[(size_t)done++ * ch] = (s16)s; } q += 15;
        }
        hi[0] = h1; hi[1] = h2; return done;
    }
    void more() {                                                         // the next block of sound behind what is left of the one before
        pcm.erase(pcm.begin(), pcm.begin() + (long)std::min(pcm.size(), at * ch)); at = 0;
        for (int guard = 0; guard < 64; guard++) {
            u8 h[8]; if (pos + 8 > size || !rd(pos, h, 8)) { end = true; return; } const u32 bs = h[4] | h[5] << 8 | h[6] << 16 | (u32)h[7] << 24; if (bs < 8 || !std::memcmp(h, "SCEl", 4)) { end = true; return; }
            if (!std::memcmp(h, "SCDl", 4) && bs > 12u + 4 * ch && bs < (1u << 20)) {
                std::vector<u8> b(bs); if (!rd(pos, b.data(), bs)) { end = true; return; } pos += bs; const u32 n = b[8] | b[9] << 8 | b[10] << 16 | (u32)b[11] << 24; if (!n || n > 65535) continue; const size_t had = pcm.size(); pcm.resize(had + (size_t)n * ch, 0); const u32 data = 12 + 4 * ch;
                for (int c = 0; c < ch; c++) { const u32 o = b[12 + c * 4] | b[13 + c * 4] << 8 | b[14 + c * 4] << 16 | (u32)b[15 + c * 4] << 24; if (data + o < bs) channel(&b[data + o], bs - data - o, (int)n, pcm.data() + had + c, hist[c]); } return;
            }
            pos += bs;
        }
    }
    bool next(float& l, float& r) {                                       // one sample at 48 kHz
        if (!open || end) return false; while ((at + 2) * ch > pcm.size()) { more(); if (end) return false; } const float f = (float)frac; const s16* a = &pcm[at * ch]; l = a[0] + (a[ch] - a[0]) * f; r = ch > 1 ? a[1] + (a[ch + 1] - a[1]) * f : l;
        frac += rate / 48000.; while (frac >= 1) { frac -= 1; at++; } return true;
    }
};
// ---------------------------------------------------------------- what is heard. Everything here runs on the game's own thread, but for player_news
static Reader s_now, s_old; static PlayerSong s_song; static bool s_have = false, s_run = false, s_ended = false; static float s_level = 0, s_to = 0, s_step = 0, s_on = 0; static std::mutex s_mx; static PlayerSong s_told; static u32 s_count = 0;
void player_play(const PlayerSong& s, bool soft) {
    if (s_have && s_now.open && !s_now.end && soft) { s_old = std::move(s_now); } else if (!soft) s_old = Reader();
    s_have = s_now.start(s.path); s_ended = !s_have; s_now.gain = 0; s_song = s; if (!s_have) { std::fprintf(stderr, "[music] %s can't be read\n", s.path.c_str()); return; } std::lock_guard<std::mutex> l(s_mx); s_told = s; s_count++;
}
void player_level(float v, float ms) { s_to = std::clamp(v, 0.f, 1.f); s_step = ms < 20 ? 1 / 960.f : std::max(1e-6f, std::fabs(s_to - s_level) / (ms * 48)); }
void player_run(bool on) { s_run = on; }
bool player_ended() { return s_have && s_now.end || s_ended; } bool player_running() { return s_have && s_run; } const PlayerSong* player_song() { return s_have ? &s_song : nullptr; }
u32 player_news(PlayerSong& s) { std::lock_guard<std::mutex> l(s_mx); s = s_told; return s_count; }
void player_mix(float* lr, int n) {
    if (!s_have && !s_old.open) return; const float want = s_run ? 1.f : 0.f; if (want == 0 && s_on <= 0) return;      // (it stands still, and goes on from there)
    for (int i = 0; i < n; i++) {
        s_on += std::clamp(want - s_on, -1 / 21600.f, 1 / 12000.f); s_level += std::clamp(s_to - s_level, -s_step, s_step); if (s_on <= 0) break; float l, r, L = 0, R = 0;
        if (s_old.open) { s_old.gain -= 1 / 24000.f; if (s_old.gain <= 0 || !s_old.next(l, r)) s_old = Reader(); else { const float g = s_old.gain * s_old.gain; L += l * g; R += r * g; } }      // half a second
        if (s_have && (!s_old.open || s_old.gain < .35f) && s_now.next(l, r)) { s_now.gain = std::min(1.f, s_now.gain + 1 / 33600.f); const float g = s_now.gain * s_now.gain * (3 - 2 * s_now.gain); L += l * g; R += r * g; }
        const float g = s_on * s_on * s_level; lr[i * 2] += L * g; lr[i * 2 + 1] += R * g;
    }
}
