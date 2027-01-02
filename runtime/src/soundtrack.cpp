// Soundtracks (see soundtrack.h): the folders in Soundtrack/, and the game's Jukebox that plays them.
#include "soundtrack.h"
#include "music_import.h"
#include "ee_runtime.h"
#include "ee_ops.h"
#include "settings.h"
#include "iop.h"
#include "pad.h"
#include "player.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <thread>
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "stb_image.h"
#pragma GCC diagnostic pop
namespace fs = std::filesystem;
static const char* const DIR_ = "Soundtrack"; static const char* const CACHE = "music/cache"; static const char* const LOOSE = "My Music";

// ---------------------------------------------------------------- what a file says about itself
struct Tags { std::string title, artist, album; int track = 0; size_t pic = 0, pic_n = 0; std::vector<u8> pic_own; };
static void put_utf8(std::string& o, u32 c) { if (c < 0x80) o += (char)c; else if (c < 0x800) { o += (char)(0xc0 | c >> 6); o += (char)(0x80 | (c & 63)); } else if (c < 0x10000) { o += (char)(0xe0 | c >> 12); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); } else { o += (char)(0xf0 | c >> 18); o += (char)(0x80 | (c >> 12 & 63)); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); } }
static std::string id3_text(const u8* p, size_t n) {      // first byte: how it is written. Several values stand behind a 0
    if (!n) return ""; const int enc = p[0]; p++; n--; std::string o;
    if (enc == 1 || enc == 2) {
        bool le = enc == 1; if (n >= 2 && p[0] == 0xff && p[1] == 0xfe) { le = true; p += 2; n -= 2; } else if (n >= 2 && p[0] == 0xfe && p[1] == 0xff) { le = false; p += 2; n -= 2; }
        for (size_t i = 0; i + 1 < n; i += 2) { u32 c = le ? p[i] | p[i + 1] << 8 : p[i] << 8 | p[i + 1]; if (c == 0xfeff || c == 0xfffe) continue; if (c >= 0xd800 && c < 0xdc00 && i + 3 < n) { const u32 d = le ? p[i + 2] | p[i + 3] << 8 : p[i + 2] << 8 | p[i + 3]; c = 0x10000 + ((c - 0xd800) << 10) + (d - 0xdc00); i += 2; } if (!c) o += '/'; else put_utf8(o, c); }
    } else for (size_t i = 0; i < n; i++) { if (!p[i]) o += '/'; else if (enc == 0) put_utf8(o, p[i]); else o += (char)p[i]; }
    while (!o.empty() && (o.back() == '/' || o.back() == ' ')) o.pop_back(); return o;
}
static u32 be(const u8* p, int n) { u32 v = 0; for (int i = 0; i < n; i++) v = v << 8 | p[i]; return v; }
static u32 syn(const u8* p) { return (u32)(p[0] & 127) << 21 | (p[1] & 127) << 14 | (p[2] & 127) << 7 | (p[3] & 127); }
static void flac_picture(const u8* p, size_t n, Tags& t) {
    if (n < 32) return; size_t o = 4; const u32 m = be(p + o, 4); o += 4 + m; if (o + 4 > n) return; const u32 d = be(p + o, 4); o += 4 + d + 16; if (o + 4 > n) return; const u32 k = be(p + o, 4); o += 4; if (o + k <= n) t.pic_own.assign(p + o, p + o + k);
}
static void comment(const std::string& c, Tags& t) {
    const size_t e = c.find('='); if (e == std::string::npos) return; std::string k = c.substr(0, e), v = c.substr(e + 1); for (char& x : k) x = (char)std::toupper((unsigned char)x);
    if (k == "TITLE") t.title = v; else if (k == "ARTIST") t.artist += (t.artist.empty() ? "" : "/") + v; else if (k == "ALBUM") t.album = v; else if (k == "TRACKNUMBER") t.track = std::atoi(v.c_str());
}
static void comments(const u8* p, size_t n, Tags& t) {
    auto le = [&](size_t o) { return o + 4 <= n ? (u32)(p[o] | p[o + 1] << 8 | p[o + 2] << 16 | (u32)p[o + 3] << 24) : 0u; }; size_t o = 4 + (size_t)le(0); u32 k = le(o); o += 4; for (; k-- && o + 4 <= n;) { const u32 l = le(o); o += 4; if (o + l > n) break; comment(std::string((const char*)p + o, l), t); o += l; }
}
// ID3 version 1: the last 128 bytes. WAV: a list of texts, or a whole ID3 tag in a chunk. MP4 (m4a): boxes in boxes, moov/udta/meta/ilst
static std::string fixed_text(const u8* p, size_t n) { std::string o; for (size_t i = 0; i < n && p[i]; i++) { if (p[i] < 0x80) o += (char)p[i]; else put_utf8(o, p[i]); } while (!o.empty() && o.back() == ' ') o.pop_back(); return o; }
static bool is_utf8(const u8* p, size_t n) { for (size_t i = 0; i < n;) { const u8 b = p[i]; int k = b < 0x80 ? 0 : b >= 0xc2 && b < 0xe0 ? 1 : b >= 0xe0 && b < 0xf0 ? 2 : b >= 0xf0 && b < 0xf5 ? 3 : -1; if (k < 0 || i + (size_t)k >= n + (k == 0)) return false; for (int j = 1; j <= k; j++) if ((p[i + (size_t)j] & 0xc0) != 0x80) return false; i += (size_t)k + 1; } return true; }
static std::string any_text(const u8* p, size_t n) { size_t m = 0; while (m < n && p[m]) m++; if (!is_utf8(p, m)) return fixed_text(p, m); std::string o((const char*)p, m); while (!o.empty() && o.back() == ' ') o.pop_back(); return o; }
static void id3_old(FILE* f, Tags& t) {
    u8 d[128]; if (std::fseek(f, -128, SEEK_END) || std::fread(d, 1, 128, f) != 128 || std::memcmp(d, "TAG", 3)) return;
    if (t.title.empty()) t.title = any_text(d + 3, 30); if (t.artist.empty()) t.artist = any_text(d + 33, 30); if (t.album.empty()) t.album = any_text(d + 63, 30); if (!t.track && !d[125] && d[126]) t.track = d[126];
}
static void mp4_boxes(const u8* p, size_t n, Tags& t, int depth) {
    for (size_t o = 0; o + 8 <= n && depth < 8;) {
        const u32 k = be(p + o, 4); const std::string id((const char*)p + o + 4, 4); if (k < 8 || o + k > n) break; const u8* q = p + o + 8; const size_t m = k - 8;
        if (id == "moov" || id == "udta" || id == "ilst") mp4_boxes(q, m, t, depth + 1); else if (id == "meta") { if (m > 4) mp4_boxes(q + 4, m - 4, t, depth + 1); }
        else if (m > 16 && !std::memcmp(q + 4, "data", 4)) {
            const size_t dn = std::min<size_t>(be(q, 4), m); if (dn > 16) { const u8* v = q + 16; const size_t vn = dn - 16;
                if (id == "\xa9nam") t.title = any_text(v, vn); else if (id == "\xa9" "ART") t.artist = any_text(v, vn); else if (id == "\xa9" "alb") t.album = any_text(v, vn); else if (id == "trkn" && vn >= 4) t.track = v[2] << 8 | v[3]; else if (id == "covr" && t.pic_own.empty()) t.pic_own.assign(v, v + vn); } }
        o += k;
    }
}
static void mp4_tags(FILE* f, Tags& t) {
    std::fseek(f, 0, SEEK_END); const long all = std::ftell(f); for (long o = 0; o + 8 <= all;) {
        u8 h[16]; std::fseek(f, o, SEEK_SET); if (std::fread(h, 1, 8, f) != 8) return; u64 k = be(h, 4); if (k == 1) { if (std::fread(h + 8, 1, 8, f) != 8) return; k = (u64)be(h + 8, 4) << 32 | be(h + 12, 4); } else if (k == 0) k = (u64)(all - o); if (k < 8) return;
        if (!std::memcmp(h + 4, "moov", 4)) { std::vector<u8> d((size_t)std::min<u64>(k, 64u << 20)); std::fseek(f, o, SEEK_SET); d.resize(std::fread(d.data(), 1, d.size(), f)); mp4_boxes(d.data(), d.size(), t, 0); return; } if (k > (u64)(all - o)) return; o += (long)k;
    }
}
static bool id3_read(FILE* f, const u8* h, Tags& t);
static void wav_tags(FILE* f, Tags& t) {
    std::fseek(f, 12, SEEK_SET); u8 h[10]; while (std::fread(h, 1, 8, f) == 8) {
        const u32 k = (u32)(h[4] | h[5] << 8 | h[6] << 16) | (u32)h[7] << 24; const long at = std::ftell(f);
        if (!std::memcmp(h, "LIST", 4) && k < (1u << 20)) { std::vector<u8> d(k); d.resize(std::fread(d.data(), 1, k, f)); if (d.size() > 4 && !std::memcmp(d.data(), "INFO", 4)) for (size_t o = 4; o + 8 <= d.size();) { const u32 n = (u32)(d[o + 4] | d[o + 5] << 8 | d[o + 6] << 16) | (u32)d[o + 7] << 24; if (n > d.size() - o - 8) break; const std::string id((const char*)&d[o], 4), v = any_text(&d[o + 8], n); if (id == "INAM") t.title = v; else if (id == "IART") t.artist = v; else if (id == "IPRD") t.album = v; else if (id == "ITRK") t.track = std::atoi(v.c_str()); o += 8 + n + (n & 1); } }
        else if ((!std::memcmp(h, "id3 ", 4) || !std::memcmp(h, "ID3 ", 4)) && k > 10) { u8 q[10]; if (std::fread(q, 1, 10, f) == 10 && !std::memcmp(q, "ID3", 3)) id3_read(f, q, t); }
        if (std::fseek(f, at + (long)k + (long)(k & 1), SEEK_SET)) return;
    }
}
static Tags tags_of(const std::string& file) {
    Tags t; FILE* f = song_file(file.c_str(), "rb"); if (!f) return t; u8 h[10]; if (std::fread(h, 1, 10, f) != 10) { std::fclose(f); return t; }
    if (!std::memcmp(h, "ID3", 3)) { id3_read(f, h, t); id3_old(f, t); }
    else if (!std::memcmp(h, "RIFF", 4)) wav_tags(f, t); else if (!std::memcmp(h + 4, "ftyp", 4)) mp4_tags(f, t);
    else if (!std::memcmp(h, "fLaC", 4)) {
        std::fseek(f, 4, SEEK_SET); for (bool last = false; !last;) { u8 b[4]; if (std::fread(b, 1, 4, f) != 4) break; last = b[0] & 0x80; const u32 n = be(b + 1, 3); std::vector<u8> d(n); if (std::fread(d.data(), 1, n, f) != n) break; if ((b[0] & 127) == 4) comments(d.data(), n, t); else if ((b[0] & 127) == 6) flac_picture(d.data(), n, t); }
    } else if (!std::memcmp(h, "OggS", 4)) {
        std::vector<u8> d(65536); std::fseek(f, 0, SEEK_SET); d.resize(std::fread(d.data(), 1, d.size(), f)); static const u8 m[] = {3, 'v', 'o', 'r', 'b', 'i', 's'}; auto i = std::search(d.begin(), d.end(), m, m + 7); if (i != d.end()) comments(&*i + 7, (size_t)(d.end() - i) - 7, t);
        else { static const u8 o[] = {'O', 'p', 'u', 's', 'T', 'a', 'g', 's'}; i = std::search(d.begin(), d.end(), o, o + 8); if (i != d.end()) comments(&*i + 8, (size_t)(d.end() - i) - 8, t); }
    } else id3_old(f, t);
    std::fclose(f); return t;
}
static bool id3_read(FILE* f, const u8* h, Tags& t) {
    {
        const u32 n = std::min<u32>(syn(h + 6), 24u << 20); std::vector<u8> d(n); d.resize(std::fread(d.data(), 1, n, f)); const int ver = h[3];
        if ((h[5] & 0x80) && ver < 4) { size_t o = 0; for (size_t i = 0; i < d.size(); i++) { d[o++] = d[i]; if (d[i] == 0xff && i + 1 < d.size() && !d[i + 1]) i++; } d.resize(o); }
        size_t p = 0; if ((h[5] & 0x40) && d.size() > 4) p = ver == 4 ? syn(d.data()) : 4 + (size_t)be(d.data(), 4); const size_t hd = ver == 2 ? 6 : 10;
        while (p + hd < d.size() && d[p]) {
            const std::string id((const char*)&d[p], ver == 2 ? 3 : 4); size_t k = ver == 2 ? be(&d[p + 3], 3) : ver == 4 ? syn(&d[p + 4]) : be(&d[p + 4], 4); const int fl = ver == 2 ? 0 : d[p + 9]; p += hd; if (!k || p + k > d.size()) break;
            const u8* q = &d[p]; size_t m = k; std::vector<u8> un; if (ver == 4) { if (fl & 1) { q += 4; m -= std::min<size_t>(m, 4); } if (fl & 2) { for (size_t i = 0; i < m; i++) { un.push_back(q[i]); if (q[i] == 0xff && i + 1 < m && !q[i + 1]) i++; } q = un.data(); m = un.size(); } }
            if (id == "TIT2" || id == "TT2") t.title = id3_text(q, m); else if (id == "TPE1" || id == "TP1") t.artist = id3_text(q, m); else if (id == "TALB" || id == "TAL") t.album = id3_text(q, m); else if (id == "TRCK" || id == "TRK") t.track = std::atoi(id3_text(q, m).c_str());
            else if ((id == "APIC" || id == "PIC") && m > 8 && t.pic_own.empty()) { size_t o = 1; if (id == "PIC") o = 4; else { while (o < m && q[o]) o++; o++; } o++; if (q[0] == 1 || q[0] == 2) { while (o + 1 < m && (q[o] || q[o + 1])) o += 2; o += 2; } else { while (o < m && q[o]) o++; o++; } if (o < m) t.pic_own.assign(q + o, q + m); }
            p += k;
        }
    }
    return true;
}
bool soundtrack_cover(const SoundSong& s, std::vector<u32>& px, int& w, int& h) {
    Tags t = tags_of(s.file); std::vector<u8> d = std::move(t.pic_own);
    if (d.empty()) for (const char* n : {"cover.jpg", "cover.png", "folder.jpg", "Cover.jpg"}) { FILE* f = song_file((fs::path(s.file).parent_path() / n).string().c_str(), "rb"); if (!f) continue; u8 b[65536]; for (size_t k; (k = std::fread(b, 1, sizeof b, f)) > 0;) d.insert(d.end(), b, b + k); std::fclose(f); break; }
    if (d.empty()) return false; int c = 0; u8* p = stbi_load_from_memory(d.data(), (int)d.size(), &w, &h, &c, 4); if (!p) return false; px.assign((const u32*)p, (const u32*)p + (size_t)w * h); stbi_image_free(p); return w > 0 && h > 0;
}

// ---------------------------------------------------------------- the folders
static std::vector<SoundSong> s_all, s_songs; static std::vector<std::string> s_sets; static std::mutex s_mx; static std::atomic<int> s_todo{0}, s_did{0}, s_run{0}; static std::string s_stamp;
static u64 fnv(const std::string& s, u64 h = 1469598103934665603ull) { for (unsigned char c : s) h = (h ^ c) * 1099511628211ull; return h; }
static bool less_num(const std::string& a, const std::string& b) {      // 2 before 10, upper and lower case alike
    size_t i = 0, j = 0; while (i < a.size() && j < b.size()) { if (std::isdigit((unsigned char)a[i]) && std::isdigit((unsigned char)b[j])) { size_t p = i, q = j; const long x = std::strtol(a.c_str() + i, nullptr, 10), y = std::strtol(b.c_str() + j, nullptr, 10); while (p < a.size() && std::isdigit((unsigned char)a[p])) p++; while (q < b.size() && std::isdigit((unsigned char)b[q])) q++; if (x != y) return x < y; i = p; j = q; } else { const int x = std::tolower((unsigned char)a[i]), y = std::tolower((unsigned char)b[j]); if (x != y) return x < y; i++; j++; } } return a.size() - i < b.size() - j;
}
static std::string trimmed(std::string s) { while (!s.empty() && (s.front() == ' ' || s.front() == '-' || s.front() == '_')) s.erase(0, 1); while (!s.empty() && s.back() == ' ') s.pop_back(); return s; }
static void name_of(SoundSong& s, const Tags& t) {                       // only what the file says about itself: its name on the disk says nothing
    s.title = t.title.empty() ? "Unknown Title" : t.title; s.artist = t.artist.empty() ? "Unknown Artist" : t.artist; s.album = t.album; s.order = t.track;
    for (size_t i; (i = s.artist.find('/')) != std::string::npos && s.artist != "AC/DC";) s.artist.replace(i, 1, ", ");
    if (s.artist.find(", ") != std::string::npos) for (const char* f : {" (feat", " (Feat", " (ft", " [feat"}) { const size_t i = s.title.find(f); if (i != std::string::npos && i) { s.title.resize(i); break; } }      // the guests stand with the artist already
}
static bool chosen(const std::string& set) { const std::string& c = g_settings.soundtrack; return c.empty() || c == set || (std::find(s_sets.begin(), s_sets.end(), c) == s_sets.end() && c != "-"); }
static void choose() { s_songs.clear(); for (const SoundSong& s : s_all) if (chosen(s.set)) s_songs.push_back(s); }
static void worker() {
    for (;;) {
        std::string file, asf; { std::lock_guard<std::mutex> g(s_mx); static std::set<std::string> busy; std::error_code ec; for (SoundSong& s : s_all) if (!s.ready && !busy.count(s.asf)) { busy.insert(s.asf); file = s.file; asf = s.asf; break; } } if (file.empty()) break;
        const std::string e = music_convert(file, asf, true); if (!e.empty()) std::fprintf(stderr, "[soundtrack] %s\n", e.c_str()); const double sec = e.empty() ? music_seconds(asf) : 0;
        { std::lock_guard<std::mutex> g(s_mx); for (auto* v : {&s_all, &s_songs}) for (SoundSong& s : *v) if (s.asf == asf) { s.ready = e.empty(); s.seconds = sec; } } s_did++;
    }
    s_run--;
}
void soundtrack_scan() {
    std::error_code ec; fs::create_directories(DIR_, ec); static const char* const how = "How to add a soundtrack.txt";
    if (!fs::exists(fs::path(DIR_) / how, ec)) if (FILE* f = song_file((fs::path(DIR_) / how).string().c_str(), "w")) { std::fputs("Make a folder here and put songs in it: that is a soundtrack, named like the folder.\n\nMP3, M4A, FLAC, OGG and WAV files work. Titles, artists and covers come from the files.\nOnly what a file says about itself counts, not its name: give a song without a title one with any music player.\nA cover.jpg in the folder is used for songs without a cover of their own.\n\nThe songs play in the menus and are in the game's Jukebox (Options), where each can be switched on and off.\nWhich soundtrack plays is chosen in the launcher under Audio.\n", f); std::fclose(f); }
    std::string stamp; std::vector<std::pair<std::string, fs::path>> found; std::vector<std::string> sets;
    auto folder = [&](const fs::path& p, const std::string& set) { bool any = false; for (auto i = fs::directory_iterator(p, ec); !ec && i != fs::directory_iterator(); i.increment(ec)) { std::error_code e2; if (i->is_regular_file(e2) && music_is_audio_file(i->path().string())) { found.push_back({set, i->path()}); any = true; stamp += i->path().string() + std::to_string((u64)i->file_size(e2)) + std::to_string((long long)i->last_write_time(e2).time_since_epoch().count()) + "|"; } } ec.clear(); if (any && std::find(sets.begin(), sets.end(), set) == sets.end()) sets.push_back(set); };
    std::vector<fs::path> dirs; for (auto i = fs::directory_iterator(DIR_, ec); !ec && i != fs::directory_iterator(); i.increment(ec)) { std::error_code e2; if (i->is_directory(e2)) dirs.push_back(i->path()); } ec.clear(); std::sort(dirs.begin(), dirs.end(), [](const fs::path& a, const fs::path& b) { return less_num(a.string(), b.string()); });
    for (const fs::path& d : dirs) folder(d, d.filename().string()); folder(DIR_, LOOSE);
    std::lock_guard<std::mutex> g(s_mx); if (stamp != s_stamp) {
        s_stamp = stamp; s_sets = sets; std::map<std::string, SoundSong> had; for (SoundSong& s : s_all) had[s.key] = s; s_all.clear(); fs::create_directories(CACHE, ec); int todo = 0;
        for (auto& [set, p] : found) {
            std::error_code e2; char id[40]; std::snprintf(id, sizeof id, "%016llx", (unsigned long long)fnv(p.filename().string() + std::to_string((u64)fs::file_size(p, e2)) + "a")); auto o = had.find(set + "/" + id); if (o != had.end() && o->second.file == p.string()) { s_all.push_back(o->second); if (!o->second.ready) todo++; continue; }
            SoundSong s; s.file = p.string(); s.set = set; s.key = set + "/" + id; s.asf = std::string(CACHE) + "/" + id + ".asf"; name_of(s, tags_of(s.file)); s.seconds = fs::exists(s.asf, e2) ? music_seconds(s.asf) : 0; s.ready = s.seconds > 0; if (!s.ready) todo++; s_all.push_back(s);
        }
        std::stable_sort(s_all.begin(), s_all.end(), [&](const SoundSong& a, const SoundSong& b) { if (a.set != b.set) return std::find(s_sets.begin(), s_sets.end(), a.set) < std::find(s_sets.begin(), s_sets.end(), b.set); if (a.order != b.order && a.order && b.order) return a.order < b.order; return less_num(a.file, b.file); });
        s_todo = s_did + todo; if (todo) for (int n = std::clamp((int)std::thread::hardware_concurrency() / 2, 1, 8); n-- > 0 && s_run < 8;) { s_run++; std::thread(worker).detach(); }
    }
    choose();
}
std::vector<std::string> soundtrack_sets() { std::lock_guard<std::mutex> g(s_mx); return s_sets; }
const std::vector<SoundSong>& soundtrack_songs() { return s_songs; }
void soundtrack_progress(int& done, int& all) { done = s_did; all = s_todo; }
void soundtrack_wait(double most_s) { const u64 t = host_time_ns(); while (s_run > 0 && (host_time_ns() - t) / 1e9 < most_s) std::this_thread::sleep_for(std::chrono::milliseconds(20)); }
bool soundtrack_fight_songs() { return g_settings.fight_songs || s_songs.empty(); }

// ---------------------------------------------------------------- the game's Jukebox
// It has 66 songs with a number each: their files' names stand in the program at 0x8e6160 (33 letters each), their titles are texts, and the list of those that are on is kept with the
// options, by number. The player's own come first here, then the game's; which are on is remembered by their files (jukebox.txt), so a song keeps its switch when others come or go.
static const u32 NAMES = 0x8e6160; enum { GAME = 66, MOST = 96 };        // (its list has room for 100, its pool of songs for 200)
static std::vector<SoundSong> s_box; static int s_game = GAME; static char s_name[GAME][33]; static bool s_ours = false, s_silent = false; static std::map<std::string, bool> s_on; static u32 s_list_at = 0; static std::vector<int> s_order;
static std::string key_of(int i) { return i < (int)s_box.size() ? s_box[(size_t)i].key : "game/" + std::string(s_name[i - (int)s_box.size()]); }
static bool on_of(int i) { auto k = s_on.find(key_of(i)); return k != s_on.end() ? k->second : i < (int)s_box.size() || soundtrack_fight_songs(); }
// in a folder of its own: the launcher's save places are folders on a phone, and both have the same ones. Up to 0.25 the file lay beside the program: it is copied and stays there for an older version. When that one
// (or an old copy of the saves) has written it since, it counts, and what was here is kept as jukebox-before.txt. Should it not be possible to copy it, it is used where it is
static const char* box_file() {
    static const char* const file = [] {
        std::error_code e, a, b; const fs::path old = "jukebox.txt", now = "jukebox/jukebox.txt"; fs::create_directories("jukebox", e); if (!fs::is_regular_file(old, e)) return "jukebox/jukebox.txt";
        const auto to = fs::last_write_time(old, a), tn = fs::last_write_time(now, b); if (!b && (a || to <= tn)) return "jukebox/jukebox.txt";
        if (!b) fs::copy_file(now, "jukebox/jukebox-before.txt", fs::copy_options::overwrite_existing, e);
        e.clear(); fs::copy_file(old, now, fs::copy_options::overwrite_existing, e); if (e) return "jukebox.txt";
        fs::last_write_time(now, fs::file_time_type::clock::now(), e); return "jukebox/jukebox.txt";      // (on Windows a copy is as old as what it was made from)
    }();
    return file;
}
static void box_save() { if (FILE* f = song_file(box_file(), "w")) { std::fputs("# the Jukebox: songs that were switched on (1) or off (0) in the game\n", f); for (auto& k : s_on) std::fprintf(f, "%d %s\n", k.second, k.first.c_str()); std::fclose(f); } }
static void box_load() { s_on.clear(); FILE* f = song_file(box_file(), "r"); if (!f) return; char l[700]; while (std::fgets(l, sizeof l, f)) { size_t n = std::strlen(l); while (n && (l[n - 1] == '\n' || l[n - 1] == '\r')) l[--n] = 0; if ((l[0] == '0' || l[0] == '1') && l[1] == ' ') s_on[l + 2] = l[0] == '1'; } std::fclose(f); }
void soundtrack_begin() {
    soundtrack_scan(); if (g_settings.soundtrack != "-") soundtrack_wait(60); std::vector<std::string> names; s_box.clear();
    { std::lock_guard<std::mutex> g(s_mx); choose(); for (const SoundSong& s : s_songs) if (s.ready) s_box.push_back(s); }
    if (s_box.size() > MOST) {                                             // more than the Jukebox has room for: others each time
        std::vector<int> n; for (int i = 0; i < (int)s_box.size(); i++) n.push_back(i); std::mt19937 rng(std::random_device{}()); std::shuffle(n.begin(), n.end(), rng); n.resize(MOST); std::sort(n.begin(), n.end());
        std::vector<SoundSong> v; for (int i : n) v.push_back(s_box[(size_t)i]); std::fprintf(stderr, "[soundtrack] %zu songs, %d of them in the Jukebox this time\n", s_box.size(), (int)MOST); s_box.swap(v);
    }
    names.push_back("SILENCE.ASF"); for (size_t i = 0; i < s_box.size(); i++) { char n[24]; std::snprintf(n, sizeof n, "USR%03zu.ASF", i); names.push_back(n); }
    if (!iso_add_files("DATA/AUDIO/MUSIC", names)) { std::fprintf(stderr, "[soundtrack] the disc has no room for the songs\n"); s_box.clear(); }
    else s_silent = music_silence(std::string(CACHE) + "/silence.asf", 120) && iso_add_overlay_file("DATA/AUDIO/MUSIC/SILENCE.ASF", std::string(CACHE) + "/silence.asf");
    for (size_t i = 0; i < s_box.size(); i++) if (!iso_add_overlay_file(("DATA/AUDIO/MUSIC/" + names[i + 1]).c_str(), s_box[i].asf)) std::fprintf(stderr, "[soundtrack] %s could not be added\n", s_box[i].file.c_str());
    if (std::getenv("MVP_SONGLOG")) for (const SoundSong& g : s_box) std::fprintf(stderr, "[soundtrack] %d %s | %s | %s (%.0f s)\n", g.order, g.title.c_str(), g.artist.c_str(), g.album.c_str(), g.seconds);
    s_game = std::min<int>(GAME, MOST - (int)s_box.size()); std::error_code ec; box_load(); s_ours = !s_box.empty() || !s_on.empty(); std::fprintf(stderr, "[soundtrack] %zu songs of the player's in the Jukebox, %d of the game's\n", s_box.size(), s_game);
}
static bool names_ready() { static bool ok = false; if (!ok && !std::memcmp(g_ram + NAMES, "AUDIO/", 6)) { for (int i = 0; i < GAME; i++) { std::memcpy(s_name[i], g_ram + NAMES + i * 33, 32); s_name[i][32] = 0; } ok = true; } return ok; }
void f_0015cdb0_orig(EEContext* c); void f_0015cdb8_orig(EEContext* c); void f_0015ce68_orig(EEContext* c); void f_001466f0_orig(EEContext* c); void f_0015d9b8_orig(EEContext* c); void f_0015daf0_orig(EEContext* c); void f_0015d7a8_orig(EEContext* c); void f_0015dc60_orig(EEContext* c);
void f_0015d0c0(EEContext* c); void f_0015d740(EEContext* c);
static int box_count() { return (int)s_box.size() + s_game; }
void hle_songs_count(EEContext* c) { if (!s_ours || !names_ready()) { f_0015cdb0_orig(c); return; } c->r[2].SD[0] = box_count(); }
void hle_songs_get(EEContext* c) {
    if (!s_ours || !names_ready()) { f_0015cdb8_orig(c); return; }
    const u32 i = c->r[5].UW[0]; if (i >= (u32)box_count()) { c->r[2].UD[0] = 0; return; } c->r[4].UD[0] = i; f_0015d0c0(c);
}
// The letters of the menus: those of western Europe. Others become the plain letter they come from
static std::u16string plain(const std::string& s, size_t most) {
    std::u16string o; auto add = [&](const char* t) { for (; *t; t++) o += (char16_t)(u8)*t; }; for (size_t i = 0; i < s.size();) {
        const u8 b = (u8)s[i]; u32 c = b; int n = 1; if (b >= 0xf0) { c = b & 7; n = 4; } else if (b >= 0xe0) { c = b & 15; n = 3; } else if (b >= 0xc0) { c = b & 31; n = 2; } for (int k = 1; k < n && i + k < s.size(); k++) c = c << 6 | ((u8)s[i + k] & 63); i += (size_t)n;
        static const char* const lat = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty"; static const char* const ext = "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlLlLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
        if (c < 0x80) o += (char16_t)c; else if (c >= 0xc0 && c <= 0xff) o += (char16_t)lat[c - 0xc0]; else if (c >= 0x100 && c < 0x180) o += (char16_t)ext[c - 0x100]; else if (c == 0x2018 || c == 0x2019 || c == 0x2032) add("'"); else if (c == 0x201c || c == 0x201d) add("\""); else if (c == 0x2013 || c == 0x2014) add("-"); else if (c == 0x2026) add("..."); else if (c != 0xfeff) add(c == 0xa0 ? " " : "?");
    }
    if (o.size() > most) { o.resize(most - 3); while (!o.empty() && (o.back() == u' ' || o.back() == u',')) o.pop_back(); add("..."); } return o;
}
static int s_line = -1; void f_007710e8_orig(EEContext* c); static std::atomic<int> s_shown{-1};                      // the line the Jukebox page is on
const SoundSong* soundtrack_shown() { const int i = s_shown; return i >= 0 && i < (int)s_box.size() ? &s_box[(size_t)i] : nullptr; }
void hle_songs_line(EEContext* c) {
    const u32 page = c->r[4].UW[0], w = page < EE_RAM_SIZE - 0x300 ? ee_rd<u32>(page + 0x254) : 0; if (!s_ours || !w || w != c->r[5].UW[0] || w >= EE_RAM_SIZE - 0x100) { f_007710e8_orig(c); return; }
    const u32 row = ee_rd<u32>(w + 0x6c); s_shown = row < s_box.size() ? (int)row : -1; const bool show = row <= s_box.size(); s_line = (int)row; ee_wr<u32>(w + 0x6c, show ? 0 : 1); f_007710e8_orig(c); ee_wr<u32>(w + 0x6c, row); s_line = -1;
}
void hle_songs_info(EEContext* c) {
    const u32 t = c->r[4].UW[0], to = c->r[5].UW[0]; if (!s_ours || !names_ready() || t < 0x10000 || t >= EE_RAM_SIZE - 16) { f_0015ce68_orig(c); return; }
    const u32 was = ee_rd<u32>(t + 8); int i = (int)was; const int n = (int)s_box.size(); if (c->r[31].UW[0] == 0x77116c && s_line >= 0) i = s_line; if (i < n && i >= 0) {

        const SoundSong& s = s_box[(size_t)i]; ee_wr<u32>(to, 0); ee_wr<u32>(to + 4, 0); auto put = [&](u32 at, const std::string& v) { const std::u16string p = plain(v, 60); std::memset(g_ram + at, 0, 128); std::memcpy(g_ram + at, p.data(), p.size() * 2); };
        put(to + 8, s.title); put(to + 0x88, s.artist.empty() ? s.set : s.artist); put(to + 0x108, s.album.empty() ? s.set : s.album); c->r[2].UD[0] = 1; return;
    }
    ee_wr<u32>(t + 8, (u32)(i - n)); f_0015ce68_orig(c); ee_wr<u32>(t + 8, was);
}
static std::atomic<int> s_playing{-1};
// ---- who really plays: player.cpp. The game's own stream runs along without a sound. Its songs begin anew with every other page, and which one is left to chance; ours goes on
bool sb_takes_r3();
static u32 s_obj = 0, s_vol_of = 0; static float s_vol = 0; static u64 s_skip_at = 0, s_pick_at = 0, s_quiet = 0; u64 kernel_calm_count(); bool bc_game_on(); extern std::string g_page_name; std::string school_song(const char* file);
std::string latin(const std::string& s) {      // the letters the menus have: those of western Europe, others become the plain letter they come from
    std::string o; for (const char16_t c : plain(s, 200)) { if (c < 0x80) o += (char)c; else { o += (char)(0xc0 | c >> 6); o += (char)(0x80 | (c & 63)); } } return o;
}
static PlayerSong song_of(int i) {
    PlayerSong p; p.key = key_of(i); char n[48]; if (i < (int)s_box.size()) { const SoundSong& s = s_box[(size_t)i]; std::snprintf(n, sizeof n, "DATA/AUDIO/MUSIC/USR%03d.ASF", i); p.title = s.title; p.artist = s.artist.empty() ? s.set : s.artist; p.album = s.album.empty() ? s.set : s.album; for (std::string* v : {&p.title, &p.artist, &p.album}) *v = latin(*v); }
    else { std::snprintf(n, sizeof n, "DATA/%s", s_name[i - (int)s_box.size()]); p.title = school_song(n + 17); p.artist = p.title; p.title = "School Song"; p.album = "MVP 07 NCAA Baseball"; } p.path = n; return p;
}
static void play_next(bool soft) {
    std::vector<std::string> k; std::vector<int> at; for (int i = 0; i < box_count(); i++) if (on_of(i)) { k.push_back(key_of(i)); at.push_back(i); } if (k.empty()) return;
    for (int t = 0; t < 4; t++) { const int n = shuffle_next(k, player_song() ? player_song()->key : ""); if (n < 0) return; s_playing = at[(size_t)n]; player_play(song_of(at[(size_t)n]), soft); if (!player_ended()) return; }
}
// How loud the menus' music is: only the game's own slider "Music Volume" counts (it sends 7 for each of its five steps, 36 at the most; the rest of what it does with the volume from page to page is left out), and the
// title is as loud as the menus are: what the slider stood at last is kept in a file, for the game reads its options only after the title
static float menu_level(int v) { return std::min(1.f, (float)v * .026f); }
static int level_read() { int v = 29; if (FILE* f = song_file("music/level.txt", "r")) { if (std::fscanf(f, "%d", &v) != 1) v = 29; std::fclose(f); } return std::clamp(v, 0, 36); }
static void level_keep(int v) { static int was = level_read(); static int next = -1; static u64 at = 0; const u64 now = kernel_calm_count(); if (v >= 0) { if (v != next) next = v, at = now; return; } if (next < 0 || next == was || now - at < 90) return; was = next; if (FILE* f = song_file("music/level.txt", "w")) { std::fprintf(f, "%d\n", was); std::fclose(f); } }      // (a batch of numbers comes at once, the last one counts)
static void plays(bool on, const char* why) { static int was = -1; if ((int)on != was && player_song()) { was = on; std::fprintf(stderr, "[soundtrack] the song %s (%s) at %llu\n", on ? "plays" : "stands still", why, (unsigned long long)kernel_calm_count()); } { extern void title_log(const char*, ...); static int l = -1; if ((int)on != l) l = on, title_log("the music %s (%s)", on ? "starts" : "stands still", why); } player_run(on); }
void soundtrack_tick() {                                                   // every vsync, on the game's thread
    extern u16 g_pad_down; static u16 was = 0; const u16 d = g_pad_down & (u16)~was; was = g_pad_down; const u64 now = kernel_calm_count(); if (d & (PAD_CROSS | PAD_SQUARE)) s_pick_at = now;
#ifdef MVP_SDL
    if (!s_obj) {                                                          // "Press Start": the game has no music of its own there yet. The song that begins here goes on in the menus
        // (not with the title picture: the game still loads and leaves out its films then, and the song broke off again after a second)
        extern std::atomic<bool> g_press_start; extern u64 g_title_ready; static bool begun = false; if (!begun && names_ready() && !bc_game_on() && (g_press_start || (g_title_ready && now - g_title_ready > 60))) { begun = true; player_level(menu_level(level_read()), 250); play_next(false); std::fprintf(stderr, "[soundtrack] the title: %s\n", player_song() ? player_song()->title.c_str() : "-"); }
        if (static bool told = false; begun && !told && bc_game_on()) { told = true; std::fprintf(stderr, "[soundtrack] while the title loads it looks as if a game were on\n"); }
        plays(begun, "title"); if (begun && player_ended()) play_next(false); return;      // (whether a game is on can't be told yet: what stands there in the memory while it loads can look like one)
    }
#endif
    static u64 heard = 0; static bool ever = false; if (ee_rd<u32>(s_obj + 24) == 1) heard = now, ever = true; if (!ever && !heard) heard = now; const bool on = !bc_game_on() && now - heard < (ever ? 110u : 1800u); plays(on, bc_game_on() ? "game" : "menus"); level_keep(-1);      // (until the game's own stream has begun for the first time the song of the title goes on)
    if (on) s_quiet = now; if (on && player_ended()) play_next(false); else if (on && (d & PAD_R3) && !sb_takes_r3() && now - s_skip_at > 30) { s_skip_at = now; play_next(true); }      // (R3: the next song. On the page with the ballparks it is the weather)
    { static const bool lg = std::getenv("MVP_SONGLOG") != nullptr; if (lg && now % 120 == 0) std::fprintf(stderr, "[song] state %u, on %d, song %s, ended %d\n", ee_rd<u32>(s_obj + 24), (int)on, player_song() ? player_song()->title.c_str() : "-", (int)player_ended()); }
}
// While our settings stand over the menus there are no ticks: when the song ends there, the next one begins as it would have. Only where the music of the menus was on (in a game it is not, and stays quiet)
void soundtrack_menu_poll() { if (player_running() && player_ended()) play_next(false); }
void f_001465f8_orig(EEContext* c); void hle_music_volume(EEContext* c) {   // (what plays, percent, milliseconds)
    const u32 o = c->r[4].UW[0]; const u32 ra = c->r[31].UW[0]; const bool stops = ra == 0x1467b8 || ra == 0x146918; if (static const bool lg = std::getenv("MVP_SONGLOG") != nullptr; lg) std::fprintf(stderr, "[song] volume %d in %d ms for %x from %x\n", c->r[5].SW[0], c->r[6].SW[0], o, ra); if (!stops) { s_vol_of = o; s_vol = menu_level(std::clamp(c->r[5].SW[0], 0, 100)); }      // (between two songs it turns the sound off: that is not for us) static const bool lg = std::getenv("MVP_SONGLOG") != nullptr; if (lg) std::fprintf(stderr, "[song] volume of %x: %d in %d ms (state %u, from %x)\n", o, c->r[5].SW[0], c->r[6].SW[0], ee_rd<u32>(o + 24), c->r[31].UW[0]);
    if (!s_obj || o != s_obj || bc_game_on()) { f_001465f8_orig(c); return; } const int v = std::clamp(c->r[5].SW[0], 0, 100), ms = c->r[6].SW[0]; if (!stops) { player_level(menu_level(v), (float)std::max(150, ms)); level_keep(std::min(v, 36)); } c->r[5].SD[0] = 0; c->r[6].SD[0] = 0; f_001465f8_orig(c); if (ee_rd<u32>(o + 28) == 0 && ee_rd<u32>(o + 24) != 2) ee_wr<u32>(o + 32, (u32)v * 127 / 100);
}
static void open_game_file(EEContext* c, bool silent = false) {            // the file the game's own stream runs from. In the menus it has no sound: ours is heard, whatever the game does with the volume of its stream
    const u32 i = c->r[5].UW[0]; if (!names_ready() || (!silent && (!s_ours || i >= (u32)box_count()))) { f_001466f0_orig(c); return; }
    static u32 slot = 0; const u32 k = slot++ % 8, at = NAMES + k * 33; char n[33] = {}; if (silent) std::strcpy(n, "AUDIO/MUSIC/SILENCE.ASF"); else if (i < s_box.size()) std::snprintf(n, sizeof n, "AUDIO/MUSIC/USR%03u.ASF", i); else std::memcpy(n, s_name[i - s_box.size()], 32);
    std::memcpy(g_ram + at, n, 33); c->r[5].UD[0] = k; f_001466f0_orig(c);
}
void hle_songs_open(EEContext* c) {
    static const bool lg = std::getenv("MVP_SONGLOG") != nullptr; const u32 o = c->r[4].UW[0], i = c->r[5].UW[0]; const u64 now = kernel_calm_count(); if (lg) std::fprintf(stderr, "[song] the game opens %u for %x, page %s, game %d, R3 %d ago, pick %d ago\n", i, o, g_page_name.c_str(), (int)bc_game_on(), (int)std::min<u64>(now - s_skip_at, 9999), (int)std::min<u64>(now - s_pick_at, 9999));
    if (bc_game_on() || !names_ready() || (s_ours ? i >= (u32)box_count() : i >= (u32)GAME)) { s_playing = (int)i; open_game_file(c); return; }
    if (s_obj != o) { s_obj = o; if (s_vol_of == o) player_level(s_vol, 200); } const bool jukebox = g_page_name.find("trax") != std::string::npos || g_page_name.find("jukebox") != std::string::npos;
    if (jukebox && s_pick_at && now - s_pick_at < 45) { s_playing = (int)i; player_play(song_of((int)i), true); }      // this one is asked for
    else if (!player_song() || player_ended() || (s_quiet && now - s_quiet > 60 * 60)) play_next(true);      // (and after a game there is another one)
    open_game_file(c, s_silent);
}
// the list of the songs that are on, new: in an order of its own each time
static void box_fill(EEContext* c, u32 list) {
    if (list < 0x10000 || list >= EE_RAM_SIZE - 32) return; static EEContext k; k = *c; k.r[29].UD[0] -= 512; const u32 sp = k.r[29].UW[0]; k.r[4].UD[0] = list; f_0015d740(&k); std::vector<int> v; for (int i = 0; i < box_count(); i++) if (on_of(i)) v.push_back(i);
    static std::mt19937 rng((u32)host_time_ns() ^ 0x5bd1e995u); std::shuffle(v.begin(), v.end(), rng); for (int i : v) { k.r[29].UD[0] = sp; k.r[4].UD[0] = (u32)i; f_0015d0c0(&k); const u32 o = k.r[2].UW[0]; if (!o) break; k.r[29].UD[0] = sp; k.r[4].UD[0] = list; k.r[5].UD[0] = o; f_0015d9b8_orig(&k); } s_list_at = list;
}
void hle_songs_all(EEContext* c) { const u32 l = c->r[4].UW[0]; f_0015d7a8_orig(c); if (s_ours && names_ready()) { const EEContext keep = *c; box_fill(c, l); *c = keep; } }
void hle_songs_load(EEContext* c) { const u32 l = c->r[4].UW[0]; f_0015dc60_orig(c); if (s_ours && names_ready()) { const EEContext keep = *c; box_fill(c, l); *c = keep; } }
static void switched(EEContext* c, u32 track, bool on) { if (!names_ready() || track < 0x10000 || track >= EE_RAM_SIZE - 16) return; const u32 i = ee_rd<u32>(track + 8); if (i >= (u32)box_count()) return; s_on[key_of((int)i)] = on; s_ours = true; box_save(); (void)c; }
void hle_songs_on(EEContext* c) { const u32 t = c->r[5].UW[0], ra = c->r[31].UW[0]; f_0015d9b8_orig(c); if (ra == 0x771344 && c->r[2].UW[0]) switched(c, t, true); }
void hle_songs_off(EEContext* c) { const u32 t = c->r[5].UW[0], ra = c->r[31].UW[0]; const bool page = ra == 0x771300; const u32 i = t >= 0x10000 && t < EE_RAM_SIZE - 16 ? ee_rd<u32>(t + 8) : ~0u; f_0015daf0_orig(c); if (page && c->r[2].UW[0] && i < (u32)box_count() && names_ready()) { s_on[key_of((int)i)] = false; s_ours = true; box_save(); } }
bool picture_from_memory(const u8* d, size_t n, std::vector<u32>& px, int& w, int& h) { int c = 0; u8* p = stbi_load_from_memory(d, (int)n, &w, &h, &c, 4); if (!p) return false; px.assign((const u32*)p, (const u32*)p + (size_t)w * h); stbi_image_free(p); return true; }
