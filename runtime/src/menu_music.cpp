// Menu music for the launcher: streams the game's own menu songs straight from the user's disc image
// (DATA/AUDIO/MUSIC/*.ASF, the schools' songs: EA "SCHl" streams, blocks of EA-XA ADPCM per channel, 44.1 kHz stereo) and/or the
// player's imported songs (music/*.asf, the same format) through SDL's audio queue, shuffled, one after another.
// Nothing is copied or shipped; a song is decoded while it plays.
#include "menu_music.h"
#include "school_names.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// DATA/AUDIO/MUSIC: the schools' songs, by the names of their files
static const char* const kSongs[][2] = {{"AIRFORCE", "Air Force"}, {"ARIZONA", "Arizona"}, {"ARIZST", "Arizona State"}, {"ARKANSAS", "Arkansas"}, {"ARMY", "Army"}, {"AUBURN", "Auburn"}, {"BOSTNCOL", "Boston College"}, {"CALBEAR", "California"},
    {"CINCIN", "Cincinnati"}, {"CLEMSON", "Clemson"}, {"CONNET", "Connecticut"}, {"DUKE", "Duke"}, {"ECU", "East Carolina"}, {"FLORIDA", "Florida"}, {"FRESST", "Fresno State"}, {"GEORGIA", "Georgia"}, {"GEORGTN", "Georgetown"}, {"GEOTECH", "Georgia Tech"},
    {"HAWAII", "Hawaii"}, {"HOUSTON", "Houston"}, {"ILLINOIS", "Illinois"}, {"INDIANA", "Indiana"}, {"IOWA", "Iowa"}, {"KANSASST", "Kansas State"}, {"KANST2", "Kansas State"}, {"KENTUCKY", "Kentucky"}, {"LAFAY", "Louisiana-Lafayette"}, {"LOUVIL", "Louisville"},
    {"MASS", "Massachusetts"}, {"MEMPHIS", "Memphis"}, {"MIAMI", "Miami"}, {"MICHIGAN", "Michigan"}, {"MICHST", "Michigan State"}, {"MINN", "Minnesota"}, {"MISSOURI", "Missouri"}, {"MISSST", "Mississippi State"}, {"NAVY", "Navy"}, {"NCARO", "North Carolina"},
    {"NCSTATE", "NC State"}, {"NDAME", "Notre Dame"}, {"NEBRASKA", "Nebraska"}, {"NEWMEX", "New Mexico"}, {"NMEXST", "New Mexico State"}, {"OHIOST", "Ohio State"}, {"OKLAHOMA", "Oklahoma"}, {"OREGON", "Oregon"}, {"OREGONST", "Oregon State"}, {"PENNST", "Penn State"},
    {"PITTS", "Pittsburgh"}, {"PURDUE", "Purdue"}, {"RUTGERS", "Rutgers"}, {"SDST", "San Diego State"}, {"SJOSEST", "San Jose State"}, {"SOUMISS", "Southern Miss"}, {"TCU", "TCU"}, {"TEXAS", "Texas"}, {"TEXAS_AM", "Texas A&M"}, {"TULANE", "Tulane"}, {"UCLA", "UCLA"},
    {"UNLV", "UNLV"}, {"USF", "South Florida"}, {"UTAH", "Utah"}, {"VAND", "Vanderbilt"}, {"VILLA", "Villanova"}, {"VIRGCAV", "Virginia"}};
std::vector<std::string> menu_music_files() { std::vector<std::string> v; for (auto& t : kSongs) v.push_back(std::string("DATA/AUDIO/MUSIC/") + t[0] + ".ASF"); return v; }

std::string school_song(const char* file) { std::string f = file; const size_t d = f.find('.'); if (d != std::string::npos) f.resize(d); for (auto& t : kSongs) if (f == t[0]) return school_now(t[1]); return f; }      // the school of a file in DATA/AUDIO/MUSIC
#ifdef MVP_SDL
#include <SDL.h>
#include "game_art.h"
#include "soundtrack.h"
#include "player.h"
#include "music_import.h"
#include "settings.h"
#include <filesystem>

struct Song { std::string file; u64 off = 0, size = 0; std::string label, key, title, artist, own; };   // a disc song (inside the image) or music/x.asf
static std::vector<Song> s_list;
static FILE* s_f = nullptr; static std::string s_f_path;
static u64 s_base = 0, s_pos = 0, s_size = 0;       // current song inside its file
static SDL_AudioDeviceID s_dev = 0;
static int s_rate = 32000, s_ch = 2, s_track = -1, s_dev_rate = 0, s_dev_ch = 0, s_rev = 1, s_bad = 0;
static float s_gain = 0;                             // smoothed volume

static bool rd(u64 off, void* dst, size_t n) {
    if (!s_f) return false;
#if defined(_WIN32)
    _fseeki64(s_f, (long long)off, SEEK_SET);
#else
    fseeko(s_f, (off_t)off, SEEK_SET);
#endif
    return fread(dst, 1, n, s_f) == n;
}
// A song that is read wrong hits the limits all the time (4 of 100 samples; a real one 0 to 3 of 10000): loud static. It is never
// played, it could hurt someone's ears.
static int s_clipped = 0;
// EA-XA: 15-byte frames (1 header + 28 nibbles), or a frame that starts with 0xee: 2 history samples and 28 plain ones. The older kind
// (imported songs) has two 16-bit history samples in front of every block; the disc's songs (revision 3) go on from the block before.
static int s_hist[2][2];
static int decode_channel(const u8* p, size_t n, int count, s16* out, int stride, bool own_history, int* hist) {
    static const int T[8] = {0, 240, 460, 392, 0, 0, -208, -220};
    int h1 = hist[0], h2 = hist[1]; size_t q = 0; int done = 0;
    if (own_history) { if (n < 4) return 0; h1 = (s16)(p[0] | p[1] << 8); h2 = (s16)(p[2] | p[3] << 8); q = 4; }
    while (done < count && q < n) {
        u8 f = p[q];
        if (f == 0xee && !own_history) {
            if (q + 61 > n) break;
            h1 = (s16)(p[q + 1] << 8 | p[q + 2]); h2 = (s16)(p[q + 3] << 8 | p[q + 4]);
            for (int i = 0; i < 28 && done < count; i++) out[(size_t)done++ * stride] = (s16)(p[q + 5 + i * 2] << 8 | p[q + 6 + i * 2]);
            q += 61; continue;
        }
        if (q + 15 > n) break;
        int c1 = T[f >> 4 & 3], c2 = T[(f >> 4 & 3) + 4], sh = (f & 15) + 8;
        for (int i = 0; i < 28 && done < count; i++) {
            u8 b = p[q + 1 + i / 2]; int nib = (i & 1) ? (b & 15) : (b >> 4);
            int s = (int)((u32)nib << 28) >> sh;
            s = (s + c1 * h1 + c2 * h2 + 128) >> 8;
            if (s < -32768) { s = -32768; s_clipped++; } else if (s > 32767) { s = 32767; s_clipped++; }
            h2 = h1; h1 = s; out[(size_t)done * stride] = (s16)s; done++;
        }
        q += 15;
    }
    hist[0] = h1; hist[1] = h2;
    return done;
}
static bool open_track(int track) {
    if (track < 0 || track >= (int)s_list.size()) return false;
    const Song& sg = s_list[(size_t)track];
    if (!s_f || s_f_path != sg.file) { if (s_f) fclose(s_f); s_f = song_file(sg.file.c_str(), "rb"); s_f_path = sg.file; if (!s_f) return false; }
    const u64 off = sg.off; const u64 size = sg.size;
    if (size < 64) return false;
    u8 h[8];
    if (!rd(off, h, 8) || std::memcmp(h, "SCHl", 4) != 0) return false;
    u32 hs = h[4] | h[5] << 8 | h[6] << 16 | (u32)h[7] << 24;
    if (hs < 12 || hs > 4096) return false;
    std::vector<u8> pt(hs); rd(off, pt.data(), hs);
    int rate = 22050, ch = 1, rev = 1, codec = 0x0a;                                   // "PT" header: tag, length, big-endian value
    for (size_t i = 12; i + 2 < hs;) {
        u8 tag = pt[i++]; if (tag == 0xff) break;
        if (tag == 0xfc || tag == 0xfd || tag == 0xfe) continue;
        u8 len = pt[i++]; u32 v = 0; for (int k = 0; k < len && i < hs; k++) v = v << 8 | pt[i++];
        if (tag == 0x82) ch = (int)v; else if (tag == 0x84) rate = (int)v; else if (tag == 0x80) rev = (int)v; else if (tag == 0xa0) codec = (int)v;
    }
    if (ch < 1 || ch > 2 || rate < 8000 || rate > 48000 || codec != 0x0a) return false;
    s_base = off; s_size = size; s_pos = hs; s_rate = rate; s_ch = ch; s_track = track; s_rev = rev; std::memset(s_hist, 0, sizeof s_hist);
    return true;
}
static u32 s_songs_begun = 0; static bool s_leave = false;
static bool open_next() { std::vector<std::string> k; for (auto& g : s_list) k.push_back(g.key); for (int t = 0; t < 6; t++) { const int n = shuffle_next(k, s_track >= 0 && s_track < (int)k.size() ? k[(size_t)s_track] : ""); if (n >= 0 && open_track(n)) { s_songs_begun++; s_leave = false; std::fprintf(stderr, "[music] %s\n", s_list[(size_t)n].label.c_str()); return true; } } return false; }      // (each one once before any comes again: player.cpp)
static bool open_device() {                          // for the rate of the song that is open (the disc's have 44.1 kHz, imported ones 32)
    if (s_dev && s_dev_rate == s_rate && s_dev_ch == s_ch) return true;
    if (s_dev) SDL_CloseAudioDevice(s_dev);
    SDL_AudioSpec want = {}, have = {};
    want.freq = s_dev_rate = s_rate; want.format = AUDIO_S16LSB; want.channels = (Uint8)(s_dev_ch = s_ch); want.samples = 1024;
    s_dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0); if (s_dev) SDL_PauseAudioDevice(s_dev, 0);
    return s_dev != 0;
}
// decodes blocks until `want` more sample frames are queued
static void pump(float volume) {
    if (!s_dev || !s_f) return;
    const u32 bytes_per_frame = 2 * s_ch;
    int guard = 0;
    while (SDL_GetQueuedAudioSize(s_dev) / bytes_per_frame < (u32)s_rate * 6 / 10 && guard++ < 64) {
        u8 h[8];
        if (s_pos + 8 > s_size || !rd(s_base + s_pos, h, 8)) { s_pos = s_size; }
        u32 bs = s_pos < s_size ? (h[4] | h[5] << 8 | h[6] << 16 | (u32)h[7] << 24) : 0;
        if (s_pos >= s_size || bs < 8 || !std::memcmp(h, "SCEl", 4)) {          // end of the song: the next one
            if (!open_next() || !open_device()) return;
            continue;
        }
        if (!std::memcmp(h, "SCDl", 4) && bs > 8u + 4 + 4 * s_ch && bs < (1u << 20)) {
            std::vector<u8> blk(bs); rd(s_base + s_pos, blk.data(), bs);
            u32 n = blk[8] | blk[9] << 8 | blk[10] << 16 | (u32)blk[11] << 24;
            if (n > 0 && n < 65536) {
                std::vector<s16> pcm((size_t)n * s_ch, 0);
                const u32 data = 12 + 4 * s_ch; s_clipped = 0;
                for (int c = 0; c < s_ch; c++) {
                    u32 o = blk[12 + c * 4] | blk[13 + c * 4] << 8 | blk[14 + c * 4] << 16 | (u32)blk[15 + c * 4] << 24;
                    if (data + o < bs) decode_channel(&blk[data + o], bs - data - o, (int)n, pcm.data() + c, s_ch, s_rev < 3, s_hist[c]);
                }
                if (s_clipped > (int)pcm.size() / 50) {                                    // skip the rest of this song; if many are like that, no music at all
                    s_pos = s_size; if (++s_bad >= 3) { std::fprintf(stderr, "[music] the songs can't be read, music off\n"); SDL_ClearQueuedAudio(s_dev); SDL_PauseAudioDevice(s_dev, 1); s_list.clear(); s_size = 0; return; }
                    continue;
                }
                for (size_t i = 0; i < pcm.size(); i++) {
                    if ((i % s_ch) == 0) s_gain += ((s_leave ? 0.f : volume) - s_gain) * (s_leave ? 0.0002f : 0.0005f);       // no clicks when the volume changes
                    pcm[i] = (s16)(pcm[i] * s_gain);
                }
                SDL_QueueAudio(s_dev, pcm.data(), (u32)(pcm.size() * 2));
            }
        }
        s_pos += bs; if (s_leave && s_gain < .02f) s_pos = s_size;               // it was sent away and is gone: the next one
    }
}
void menu_music_skip() { if (s_dev) s_leave = true; }

// the songs that can play now: the player's own ones, and the schools' where they are wanted or there are no others
static std::vector<Song> songs_now(const char* iso_path) {
    std::vector<Song> list;
    for (const SoundSong& t : soundtrack_songs()) if (t.ready) { Song sg; sg.file = t.asf; std::error_code ec; sg.size = (u64)std::filesystem::file_size(t.asf, ec); if (ec) continue; sg.label = t.artist.empty() ? t.title : t.artist + " - " + t.title; sg.key = t.key; extern std::string latin(const std::string&); sg.title = latin(t.title); sg.artist = latin(t.artist.empty() ? t.set : t.artist); sg.own = latin(t.album.empty() ? t.set : t.album); list.push_back(std::move(sg)); }
    const size_t own = list.size();
    if ((g_settings.fight_songs || !own) && iso_path && iso_path[0]) for (auto& t : kSongs) {      // the disc's songs (needs game_art_open())
        Song sg; u32 size = 0; if (!game_art_file((std::string("DATA/AUDIO/MUSIC/") + t[0] + ".ASF").c_str(), sg.off, size)) continue;
        sg.size = size; sg.file = iso_path; sg.label = std::string(t[1]) + ", School Song"; sg.key = std::string("game/AUDIO/MUSIC/") + t[0] + ".ASF"; sg.title = "School Song"; sg.artist = t[1]; sg.own = "MVP 07 NCAA Baseball"; list.push_back(std::move(sg));
    }
    return list;
}
bool menu_music_start(const char* iso_path, float volume) {
    if (s_dev) return true; if (std::getenv("MVP_NO_AUDIO")) return false; s_list = songs_now(iso_path); s_track = -1;
    if (s_list.empty()) return false; const bool ok = open_next();
    if (ok && SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) open_device();
    if (!s_dev) { if (s_f) fclose(s_f); s_f = nullptr; s_f_path.clear(); return false; }
    s_gain = 0; s_bad = 0; pump(volume);
    return true;
}
void menu_music_change(const char* iso_path) {                            // other songs, and the one that plays goes on if it is still among them; else it fades away
    if (!s_dev) return; const std::string key = s_track >= 0 && s_track < (int)s_list.size() ? s_list[(size_t)s_track].key : ""; s_list = songs_now(iso_path); s_track = -1; for (size_t i = 0; i < s_list.size(); i++) if (s_list[i].key == key) s_track = (int)i;
    if (s_list.empty()) menu_music_stop(); else if (s_track < 0) s_leave = true;
}
void menu_music_update(float volume) { pump(volume); }
void menu_music_stop() {
    if (s_dev) { SDL_ClearQueuedAudio(s_dev); SDL_CloseAudioDevice(s_dev); s_dev = 0; SDL_QuitSubSystem(SDL_INIT_AUDIO); }
    if (s_f) { fclose(s_f); s_f = nullptr; } s_f_path.clear();
}
bool menu_music_playing() { return s_dev != 0; }
u32 menu_music_song(std::string& t, std::string& a, std::string& f) { if (!s_dev || s_track < 0 || s_track >= (int)s_list.size()) return 0; const Song& s = s_list[(size_t)s_track]; t = s.title; a = s.artist; f = s.own; return s_songs_begun; }
std::string menu_music_label() { return s_dev && s_track >= 0 && s_track < (int)s_list.size() ? s_list[(size_t)s_track].label : std::string(); }
#else
void menu_music_skip() {}
u32 menu_music_song(std::string&, std::string&, std::string&) { return 0; }
bool menu_music_start(const char*, float) { return false; }
void menu_music_change(const char*) {}
void menu_music_update(float) {}
void menu_music_stop() {}
bool menu_music_playing() { return false; }
std::string menu_music_label() { return std::string(); }
#endif
