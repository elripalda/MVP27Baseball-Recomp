// "Add Mod From Disc" (see mod_iso.h). A mod of this game made for emulators is a whole disc image: changed and new files,
// and a changed game program. Nothing of it is in this source: everything is read from the player's own image.
//
//   files     every file that differs from the original disc is copied, except the menus' own art and layouts (kOurs). Files
//             the original doesn't have get records in the disc's directory (iso_add_files).
//   program   its data replaces the original's; the functions it changed run in the interpreter (ee_interp.cpp), all others
//             stay recompiled. It may use the 128 MB of memory emulators offer.
//   texts     the mod's string tables with the strings our own mods changed put in
//   pictures  the mod's logos are other pictures than the original's, so replacements made for the originals would no longer
//             be found. The import writes down which picture is the same school's (alias.txt), and makes logo, colours and
//             bars for the schools the original doesn't have (textures/teams, textures/replace).
#include "mod_iso.h"
#include "refbest.h"
#include "image.h"
#include "game_art.h"
#include "iop.h"
#include "ee_runtime.h"
#include "loc_patch.h"
#include "settings.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <unordered_map>
#include <thread>
namespace fs = std::filesystem;

static const char* const kDir = "mods/mvp27", * const kInfo = "/modiso.txt";
// A disc can hold the game more than once, for one division each (College Baseball 27 from V1.0 on): the programs D1.ELF, D2.ELF and D3.ELF, each with a table of its own that
// says where its files are (PS2DIR.BIN, PS2DI2.BIN, PS2DI3.BIN). Every division gets a folder; what the second and third share with the first is only there once.
static std::string dir_of(int division) { return division > 1 ? std::string(kDir) + "-d" + std::to_string(division) : kDir; }
static std::string part_of(int division) { return dir_of(division) + ".part"; }
static std::string cur_dir() { return dir_of(modiso_division()); }
static const int kFormat = 3;                                          // of what the import writes
static const char* const kProgram = "SLUS_215.82";
extern const u32 kElfSize, kElfCrc; u32 crc32_buf(const u8* p, size_t n);
int ee_mod_program(const std::vector<u8>& elf, const std::vector<u32>& skip);

// Files that stay as they are on the original disc: menus, loading screens, fonts, the score bar. Our own art goes over these.
static const char* const kOurs[] = {
    "DATA/FONTS/FONTS.BIG", "DATA/FRONTEND/BKGNDS.BIG", "DATA/FRONTEND/CREATEBP.BIG", "DATA/FRONTEND/FEONLY.BIG", "DATA/FRONTEND/IGONLY.BIG",
    "DATA/FRONTEND/INGAME.BIG", "DATA/FRONTEND/COOPLAY.BIG", "DATA/FRONTEND/FRONTEND.BIG", "DATA/FRONTEND/APT.BIG", "DATA/FRONTEND/TITLE.BIG", "DATA/FRONTEND/MINIGAME.BIG",
    "DATA/FRONTEND/CBPLAY.BIG", "DATA/FRONTEND/ONLOAD.BIG", "DATA/FRONTEND/OSDKLOAD.BIG", "DATA/FRONTEND/SPLASH.BIG", "DATA/FRONTEND/SUONLY.BIG",
    "DATA/APTANIMS/EASOAPT.BIG",                                       // the online lobby
    "PS2DIR.BIN", "SYSTEM.CNF" };
// Changed functions that stay ours too: they feed a score bar of the mod's own, which our layouts don't have ...
static const std::vector<u32> kOurCode = {
    0x001e48b0,                                                        // loads two more fonts for it
    0x002357a0, 0x00236138,                                            // update it when the count or the score changes
    0x001e4d18, 0x001edde0 };                                          // in games with Hawaii they load a score bar of its own (COOPLAY.BIG, COOPOV.BIG): ours isn't made for that, the game stopped as it began
// ... and so does this part of the game's font list (two names, for those fonts)
static const struct { u32 at, n; } kOurData[] = {{0x009208e8, 16}, {0x00904278, 12}};       // (and the name of the table with the files: ours has them all)
// Conferences whose logo has been drawn anew since 2006: the mod's is the right one, a replacement for the old one is not
static const char* const kNewLook[] = {"Big Ten Conference", "Big 12 Conference", "Big West Conference"};

static u32 le32(const u8* p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
static u32 be32(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static std::string up(std::string s) { for (char& c : s) c = c == '\\' ? '/' : (char)std::toupper((unsigned char)c); return s; }
static std::string low(std::string s) { for (char& c : s) c = c == '\\' ? '/' : (char)std::tolower((unsigned char)c); return s; }

// ---------------------------------------------------------------- a disc image, next to the one the game uses
struct Disc {
    struct Ent { u32 lba, size; };
    std::shared_ptr<DiscImage> f; u64 bytes = 0; std::map<std::string, Ent> files;
    bool read(u64 off, void* to, size_t n) { return f && f->at(off, (u8*)to, n) == n; }
    void walk(u32 lba, u32 size, const std::string& path, int depth) {
        if (depth > 8 || size > (4u << 20)) return;
        std::vector<u8> d((size + 2047) & ~2047u); if (d.empty() || !read((u64)lba * 2048, d.data(), d.size())) return;
        for (size_t i = 0; i + 33 < d.size();) {
            const u8 len = d[i], nl = d[i + 32]; if (!len) { i = (i / 2048 + 1) * 2048; continue; }
            if (i + 33 + nl > d.size()) break;
            std::string n((const char*)&d[i + 33], nl); const bool self = nl == 1 && (n[0] == 0 || n[0] == 1); n = up(n.substr(0, n.find(';')));
            if (!self) { const std::string full = path.empty() ? n : path + "/" + n; const Ent e{le32(&d[i + 2]), le32(&d[i + 10])}; if (d[i + 25] & 2) walk(e.lba, e.size, full, depth + 1); else files[full] = e; }
            i += len;
        }
    }
    bool open(const std::string& p) {
        std::string why; f = image_open(p, why); if (!f) return false; bytes = f->bytes;
        u8 v[2048]; if (!read(16 * 2048, v, 2048) || std::memcmp(v + 1, "CD001", 5)) return false;
        walk(le32(v + 158), le32(v + 166), "", 0); return !files.empty();
    }
    // the divisions: how many, and the files of one of them
    std::map<std::string, Ent> all;
    int divisions() const { const auto& f = all.empty() ? files : all; int n = 0; for (int d = 1; d <= 3; d++) if (f.count("D" + std::to_string(d) + ".ELF") && f.count(d == 1 ? std::string("PS2DIR.BIN") : "PS2DI" + std::to_string(d) + ".BIN")) n++; else break; return n > 1 ? n : 0; }
    bool take(int d) {
        if (all.empty()) all = files; files = all; std::vector<u8> t; if (!get(d == 1 ? std::string("PS2DIR.BIN") : "PS2DI" + std::to_string(d) + ".BIN", t) || t.size() < 16) return false;
        const u32 n = le32(&t[0]), at = le32(&t[8]); if (n > 8192 || (u64)at + 16ull * n > t.size()) return false;
        auto name = [&](u32 o) { std::string r; while (o < t.size() && t[o]) r += (char)t[o++]; return r; };
        for (u32 i = 0; i < n; i++) {
            const u8* e = &t[at + 16 * i]; std::string f = up(name(le32(e + 12)) + name(le32(e))); if (const size_t c = f.find(':'); c != std::string::npos) f = f.substr(c + 1);
            f = f.substr(0, f.find(';')); while (!f.empty() && f[0] == '/') f.erase(0, 1); if (!f.empty()) files[f] = {le32(e + 4), le32(e + 8)};
        }
        return true;
    }
    bool get(const std::string& n, std::vector<u8>& out) { auto i = files.find(n); if (i == files.end()) return false; out.resize(i->second.size); return out.empty() || read((u64)i->second.lba * 2048, out.data(), out.size()); }
};
// ---------------------------------------------------------------- BIG archives in memory
struct Big {
    std::vector<u8> d; std::map<std::string, std::pair<u32, u32>> m;
    bool load(std::vector<u8>&& v) {
        d.swap(v); m.clear(); if (d.size() < 16 || (std::memcmp(d.data(), "BIGF", 4) && std::memcmp(d.data(), "BIG4", 4))) return false;
        const u32 n = be32(&d[8]);
        for (size_t p = 16, i = 0; i < n && p + 9 <= d.size(); i++) { const u32 o = be32(&d[p]), s = be32(&d[p + 4]); size_t e = p + 8; while (e < d.size() && d[e]) e++; if ((u64)o + s <= d.size()) m.emplace(low(std::string((const char*)&d[p + 8], e - p - 8)), std::make_pair(o, s)); p = e + 1; }
        return !m.empty();
    }
    bool get(const std::string& n, std::vector<u8>& out) const { auto i = m.find(n); if (i == m.end()) return false; out.assign(d.begin() + i->second.first, d.begin() + i->second.first + i->second.second); art_unpack(out); return true; }
};
static bool read_file(const std::string& p, std::vector<u8>& d) {
    FILE* f = fopen(p.c_str(), "rb"); if (!f) return false;
    std::error_code ec; d.resize((size_t)fs::file_size(p, ec)); const bool ok = !ec && fread(d.data(), 1, d.size(), f) == d.size(); fclose(f); return ok;
}
static bool write_file(const std::string& p, const void* d, size_t n) { FILE* f = fopen(p.c_str(), "wb"); if (!f) return false; const bool ok = fwrite(d, 1, n, f) == n; return fclose(f) == 0 && ok; }

// The archives' members are RefPack-compressed: a plain packer, quick
static std::vector<u8> pack(const std::vector<u8>& d) { return ref_plain(d); }
// puts changed members at the end of an archive
static void replace_members(Big& b, const std::map<std::string, std::vector<u8>>& m) {
    const u32 n = be32(&b.d[8]);
    for (size_t p = 16, i = 0; i < n; i++) {
        size_t e = p + 8; while (b.d[e]) e++; const auto it = m.find(low(std::string((const char*)&b.d[p + 8], e - p - 8)));
        if (it != m.end()) { while (b.d.size() & 63) b.d.push_back(0); const u32 v[2] = {(u32)b.d.size(), (u32)it->second.size()}; b.d.insert(b.d.end(), it->second.begin(), it->second.end()); for (int k = 0; k < 8; k++) b.d[p + k] = (u8)(v[k / 4] >> (24 - 8 * (k & 3))); }
        p = e + 1;
    }
    const u32 z = (u32)b.d.size(); for (int k = 0; k < 4; k++) b.d[4 + k] = (u8)(z >> (8 * k));
}

// ---------------------------------------------------------------- schools and conferences (plain text tables)
struct School { std::string abbr, nick, city; };
static std::map<int, School> schools_of(const Big& misc) {               // teaminfo.csv: Abbr,Logo ID,Nickname,City,Location ID
    std::map<int, School> r; std::vector<u8> t; if (!misc.get("teaminfo.csv", t)) return r;
    std::string s((const char*)t.data(), t.size()); size_t a = 0; bool head = true;
    while (a < s.size()) {
        size_t e = s.find('\n', a); if (e == std::string::npos) e = s.size(); std::string l = s.substr(a, e - a); a = e + 1; if (head) { head = false; continue; }
        std::vector<std::string> f; size_t p = 0; for (;;) { size_t q = l.find(',', p); f.push_back(l.substr(p, q == std::string::npos ? q : q - p)); if (q == std::string::npos) break; p = q + 1; }
        if (f.size() >= 4 && std::atoi(f[1].c_str()) > 0) r[std::atoi(f[1].c_str())] = {f[0], f[2], f[3]};
    }
    return r;
}
// Mods give a school that left the game's conferences to another one, with all its numbers: number 9 is another school then.
static bool same_school(const School& a, const School& b) { return a.city == b.city && (a.abbr == b.abbr || a.nick == b.nick); }
static std::map<std::string, int> conferences_of(const Big& db) {        // conf.dat: "<key>,0 <name>,1 <abbr>,2 <number of its logo>,..."
    std::map<std::string, int> r; std::vector<u8> t; if (!db.get("conf.dat", t)) return r;
    std::string s((const char*)t.data(), t.size()); size_t a = s.find('\n');
    while (a != std::string::npos && ++a < s.size()) {
        const size_t e = s.find('\n', a); const std::string l = s.substr(a, e - a); const size_t n = l.find(",0 "), b = l.find(",1 "), c = l.find(",2 ");
        if (n != std::string::npos && b != std::string::npos && c != std::string::npos) r[l.substr(n + 3, b - n - 3)] = std::atoi(l.c_str() + c + 3);
        a = e;
    }
    return r;
}
static int count_ballparks(const std::map<std::string, Disc::Ent>& f) { int n = 0; for (auto& e : f) n += e.first.rfind("DATA/STADIUM/", 0) == 0 && e.first.size() > 7 && e.first.compare(e.first.size() - 7, 7, "DAY.BIG") == 0; return n; }

// ---------------------------------------------------------------- pictures
static u64 mix64(u64 h, u64 v) { h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); return h * 0xff51afd7ed558ccdull; }
static u64 tex_hash(const ArtImage& a) { u64 h = mix64((u64)a.w, (u64)a.h); for (u32 c : a.px) h = (h ^ c) * 0x100000001b3ull; return h; }   // the name gs.cpp gives a texture
static std::string tex_file(const ArtImage& a) { char b[64]; snprintf(b, sizeof b, "%dx%d_%016llx.png", a.w, a.h, (unsigned long long)tex_hash(a)); return b; }
struct Rgb { float r, g, b; float lum() const { return .3f * r + .59f * g + .11f * b; } u32 hex() const { auto k = [](float v) { return (u32)std::lround(std::max(0.f, std::min(255.f, v))); }; return k(r) << 16 | k(g) << 8 | k(b); } };
static Rgb rgb_of(u32 px) { return {(float)(px & 255), (float)(px >> 8 & 255), (float)(px >> 16 & 255)}; }
static Rgb mul(Rgb c, float k) { return {c.r * k, c.g * k, c.b * k}; }
static void lab_of(Rgb c, float o[3]) {
    auto l = [](float v) { v /= 255; return v > .04045f ? std::pow((v + .055f) / 1.055f, 2.4f) : v / 12.92f; }; const float r = l(c.r), g = l(c.g), b = l(c.b);
    auto t = [](float v) { return v > .008856f ? std::cbrt(v) : 7.787f * v + 16.f / 116; }; const float X = t((.412453f * r + .357580f * g + .180423f * b) / .950456f), Y = t(.212671f * r + .715160f * g + .072169f * b), Z = t((.019334f * r + .119193f * g + .950227f * b) / 1.088754f);
    o[0] = 116 * Y - 16; o[1] = 500 * (X - Y); o[2] = 200 * (Y - Z);
}
// The colour behind a school's logo: its own colour where the logo stands out from it, else cream or black
static Rgb box_colour(const ArtImage& a, Rgb main, Rgb second) {
    std::vector<std::array<float, 3>> all, edge; auto on = [&](int x, int y) { return x >= 0 && y >= 0 && x < a.w && y < a.h && (a.px[(size_t)y * a.w + x] >> 24) > 115; };
    for (int y = 0; y < a.h; y++) for (int x = 0; x < a.w; x++) if (on(x, y)) { std::array<float, 3> q; lab_of(rgb_of(a.px[(size_t)y * a.w + x]), q.data()); all.push_back(q); if (!on(x - 1, y) || !on(x + 1, y) || !on(x, y - 1) || !on(x, y + 1)) edge.push_back(q); }
    const Rgb cream{0xec, 0xe5, 0xd4}, black{0x15, 0x18, 0x1c}, dark = mul(main, .62f), alt = second.r + second.g + second.b < 330 ? second : main; if (all.empty()) return dark;
    auto part = [&](const std::vector<std::array<float, 3>>& v, Rgb c) { float L[3]; lab_of(c, L); size_t n = 0; for (auto& q : v) n += (q[0] - L[0]) * (q[0] - L[0]) + (q[1] - L[1]) * (q[1] - L[1]) + (q[2] - L[2]) * (q[2] - L[2]) > 34 * 34; return (float)n / v.size(); };
    for (auto& t : {std::make_pair(main, .80f), std::make_pair(dark, .80f), std::make_pair(alt, .85f), std::make_pair(cream, .80f)}) if (std::min(part(all, t.first), part(edge, t.first)) >= t.second) return t.first;
    return black;
}
// A small PNG writer for these: every row is stored as the difference to the one above, runs of equal bytes as one code
static std::vector<u8> png_of(const std::vector<u32>& px, int w, int h) {
    std::vector<u8> raw, z = {0x78, 0x01}; raw.reserve((size_t)h * (w * 4 + 1)); const u8* p = (const u8*)px.data(); const size_t row = (size_t)w * 4;
    for (int y = 0; y < h; y++) { raw.push_back(y ? 2 : 1); for (size_t x = 0; x < row; x++) { const u8* c = p + y * row + x; raw.push_back((u8)(*c - (y ? c[-(long)row] : x >= 4 ? c[-4] : 0))); } }
    u32 buf = 0; int cnt = 0; auto bits = [&](u32 v, int n) { buf |= v << cnt; cnt += n; while (cnt >= 8) { z.push_back((u8)buf); buf >>= 8; cnt -= 8; } };
    auto code = [&](u32 v, int n) { u32 r = 0; for (int i = 0; i < n; i++) r |= (v >> i & 1) << (n - 1 - i); bits(r, n); };      // (codes go in from their top bit)
    auto sym = [&](u32 v) { if (v < 144) code(0x30 + v, 8); else if (v < 256) code(0x190 + v - 144, 9); else if (v < 280) code(v - 256, 7); else code(0xc0 + v - 280, 8); };
    static const u16 base[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258}; static const u8 extra[] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    bits(1, 1); bits(1, 2);
    for (size_t i = 0; i < raw.size();) {
        size_t n = 0; if (i) while (n < 258 && i + n < raw.size() && raw[i + n] == raw[i - 1]) n++;
        if (n < 3) { sym(raw[i++]); continue; }
        int k = 28; while (base[k] > n) k--;
        sym(257 + k); bits((u32)(n - base[k]), extra[k]); code(0, 5); i += n;
    }
    sym(256); if (cnt) { z.push_back((u8)buf); }
    u32 s1 = 1, s2 = 0; for (u8 c : raw) { s1 = (s1 + c) % 65521; s2 = (s2 + s1) % 65521; }
    const u32 ad = s2 << 16 | s1; for (int k = 24; k >= 0; k -= 8) z.push_back((u8)(ad >> k));
    std::vector<u8> o = {0x89, 'P', 'N', 'G', 13, 10, 26, 10}; auto be = [](std::vector<u8>& v, u32 x) { for (int k = 24; k >= 0; k -= 8) v.push_back((u8)(x >> k)); };
    auto chunk = [&](const char* id, const std::vector<u8>& d) { be(o, (u32)d.size()); std::vector<u8> c(id, id + 4); c.insert(c.end(), d.begin(), d.end()); o.insert(o.end(), c.begin(), c.end()); be(o, crc32_buf(c.data(), c.size())); };
    std::vector<u8> hd; be(hd, (u32)w); be(hd, (u32)h); hd.insert(hd.end(), {8, 6, 0, 0, 0}); chunk("IHDR", hd); chunk("IDAT", z); chunk("IEND", {}); return o;
}
static bool write_png(const std::string& path, const std::vector<u32>& px, int w, int h) { const std::vector<u8> f = png_of(px, w, h); return write_file(path, f.data(), f.size()); }
// The logo in the middle of a W x H picture (the shape of the places it is shown in), at most mw x mh large, smooth.
// Its own shape is right: unlike the original's, which are drawn 1.29 times too wide for the boxes of a 4:3 screen, the mod's pictures hold the
// true logo (25 logos with the same outline on both discs: 1.27 to 1.32 between them).
static std::vector<u8> logo_png(const ArtImage& a, const int W, const int H, float mw, float mh) {
    int x0 = a.w, y0 = a.h, x1 = -1, y1 = -1; for (int y = 0; y < a.h; y++) for (int x = 0; x < a.w; x++) if (a.px[(size_t)y * a.w + x] >> 24 > 8) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
    if (x1 < x0) return {};
    const float bw = (float)(x1 - x0 + 1), bh = (float)(y1 - y0 + 1), s = std::min(mw / bw, mh / bh), ox = (W - bw * s) / 2, oy = (H - bh * s) / 2;
    auto at = [&](int x, int y, float* c) { const u32 p = x < 0 || y < 0 || x >= a.w || y >= a.h ? 0 : a.px[(size_t)y * a.w + x]; const float al = std::min(1.f, (p >> 24) / 128.f); c[0] = (p & 255) * al; c[1] = (p >> 8 & 255) * al; c[2] = (p >> 16 & 255) * al; c[3] = al; };
    auto w4 = [](float t, float* w) { for (int k = 0; k < 4; k++) { const float d = std::fabs(t - (k - 1)); w[k] = d < 1 ? (1.5f * d - 2.5f) * d * d + 1 : d < 2 ? ((-.5f * d + 2.5f) * d - 4) * d + 2 : 0; } };
    std::vector<u32> o((size_t)W * H, 0);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        const float u = (x + .5f - ox) / s + x0 - .5f, v = (y + .5f - oy) / s + y0 - .5f; if (u < x0 - 1 || v < y0 - 1 || u > x1 + 1 || v > y1 + 1) continue;
        const int iu = (int)std::floor(u), iv = (int)std::floor(v); float wu[4], wv[4], q[4] = {}; w4(u - iu, wu); w4(v - iv, wv);
        for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) { float c[4]; at(iu + i - 1, iv + j - 1, c); for (int k = 0; k < 4; k++) q[k] += c[k] * wu[i] * wv[j]; }
        const float al = std::max(0.f, std::min(1.f, q[3])); if (al < .004f) continue;
        u32 p = (u32)std::lround(al * 255) << 24; for (int k = 0; k < 3; k++) p |= (u32)std::lround(std::max(0.f, std::min(255.f, q[k] / al))) << (8 * k); o[(size_t)y * W + x] = p;
    }
    return png_of(o, W, H);
}
// The bars every school has in its colours, drawn as tools/espn/teambars.py draws those of the original schools
static void bar_png(const ArtImage& a, char kind, Rgb main, const std::string& path) {
    const int S = 8, W = a.w * S, H = a.h * S; const Rgb dark{13, 21, 29}, m = mul(main, std::min(1.f, 120 / std::max(main.lum(), 1.f))), line = mul(m, std::min(1.6f, 150 / std::max(m.lum(), 30.f))); std::vector<u32> o((size_t)W * H);
    auto pack = [](float r, float g, float b, float al) { auto k = [](float v) { return (u32)std::lround(std::max(0.f, std::min(255.f, v))); }; return k(al) << 24 | k(b) << 16 | k(g) << 8 | k(r); };
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        const float p = (float)x / (W - 1); u32& q = o[(size_t)y * W + x];
        if (kind == 'd') { float t = std::max(0.f, std::min(1.f, (p - .3f) / .5f)); t = t * t * (3 - 2 * t); auto c = [&](float v, float d) { return v * (1 - t) + (v * .3f + d * .7f) * t; }; q = pack(c(m.r, dark.r), c(m.g, dark.g), c(m.b, dark.b), 245 * (1 - std::max(0.f, std::min(1.f, (p - .9f) / .1f)) * .25f)); }
        else q = y < 18 ? pack(line.r, line.g, line.b, 255) : pack(dark.r, dark.g, dark.b, 246);
    }
    write_png(path, o, W, H);
}
// In one shape of a shape file every texel (or palette entry) of one colour becomes another
static bool recolour(std::vector<u8>& f, const std::string& shape, Rgb from, Rgb to) {
    for (u32 i = 0, n = le32(&f[8]); i < n && 24 + i * 8 <= f.size(); i++) {
        if (std::string((const char*)&f[16 + i * 8], 4) != shape) continue;
        const u32 at = le32(&f[20 + i * 8]); if ((size_t)at + 16 > f.size()) return false;
        const u32 type = f[at], next = f[at + 1] | f[at + 2] << 8 | f[at + 3] << 16, w = f[at + 4] | f[at + 5] << 8, h = f[at + 6] | f[at + 7] << 8;
        size_t p = at + 16, c = (size_t)w * h; if (type == 2) { p = (size_t)at + next + 16; c = 256; } else if (type != 5) return false;
        if (p + c * 4 > f.size()) return false;
        const u32 t = to.hex(); bool any = false; for (u8* q = &f[p]; c--; q += 4) if (std::abs(q[0] - from.r) + std::abs(q[1] - from.g) + std::abs(q[2] - from.b) < 12) { q[0] = (u8)(t >> 16); q[1] = (u8)(t >> 8); q[2] = (u8)t; any = true; }
        return any;
    }
    return false;
}
// dir: the import; orig: the original disc. Writes textures/teams/{alias,logos,colors,schools}.txt, logoNNN.png and textures/replace/
static std::string s_base;                                              // the first division's folder while another one is imported
static bool read_mod(const std::string& dir, const char* f, std::vector<u8>& d) { return read_file(dir + f, d) || (!s_base.empty() && read_file(s_base + f, d)); }
static bool make_art(const std::string& dir, Disc& orig, const std::function<bool(float)>& progress) {
    Big L, O, C, K, m0, m1, d0, d1; std::vector<u8> v, w; std::error_code ec;
    if (!read_mod(dir, "/DATA/DATABASE/DBMISC.BIG", v) || !m1.load(std::move(v)) || !orig.get("DATA/DATABASE/DBMISC.BIG", v) || !m0.load(std::move(v))) return false;
    if (!orig.get("DATA/FRONTEND/LOGOS.BIG", v) || !O.load(std::move(v))) return false;
    if (!read_mod(dir, "/DATA/FRONTEND/LOGOS.BIG", v)) return true;                    // (a mod that leaves the logos alone)
    if (!L.load(std::move(v))) return false;
    const std::string T = dir + "/textures/teams/", R = dir + "/textures/replace/"; fs::create_directories(T, ec); fs::create_directories(R, ec);
    const auto s0 = schools_of(m0), s1 = schools_of(m1); std::string alias, logos, colors, list; char l[256]; ArtImage a, b; std::map<std::string, std::vector<u8>> changed; std::map<u64, int> whose;          // (0: a picture several schools share)
    std::map<std::string, std::vector<u32>> shape; std::map<std::string, ArtImage> look;      // picture of the disc -> the logo to show for it
    auto shows = [&](const ArtImage& x, int id) { int& w = whose.emplace(tex_hash(x), id).first->second; if (w != id) w = 0; };
    float at = 0; for (auto& [id, sc] : s1) {
        if (!progress(at++ / s1.size() * .7f)) return true;      // (stopped: the caller looks again)
        char f[16], n[8]; snprintf(f, sizeof f, "l%03d.ssh", id); if (!L.get(f, v)) continue;
        const auto o = s0.find(id); const bool same = o != s0.end() && same_school(o->second, sc), was = same && O.get(f, w); std::map<char, ArtImage> pic;
        for (const char* k = "aijlde"; *k; k++) {
            snprintf(n, sizeof n, "%c%03d", *k, id); if (!art_shape(v, n, true, a)) continue;
            if (*k == 'a' || *k == 'l' || *k == 'i' || *k == 'j') shows(a, id);
            if (was && art_shape(w, n, true, b) && a.w == b.w && a.h == b.h && tex_hash(a) != tex_hash(b)) { snprintf(l, sizeof l, "%dx%d %016llx %016llx\n", a.w, a.h, (unsigned long long)tex_hash(a), (unsigned long long)tex_hash(b)); alias += l; }
            pic[*k] = a;
        }
        if (same || !pic.count('a') || !pic.count('l') || !pic.count('d')) continue;
        // the bars hold two colours: behind white letters stands the first one, unless it is a light one and the other is not
        Rgb c1 = rgb_of(pic['l'].px[(size_t)pic['l'].w * (pic['l'].h / 2) + pic['l'].w / 6]), c2 = rgb_of(pic['d'].px[(size_t)pic['d'].w * (pic['d'].h / 2) + 1]); if (c1.lum() > 150 && c2.lum() < 140) std::swap(c1, c2);
        // Both bars get that colour: the pictures drawn for them below are found by their pixels, so schools that share a bar have to share its colour
        const Rgb cl = rgb_of(pic['l'].px[(size_t)pic['l'].w * (pic['l'].h / 2) + pic['l'].w / 6]), cd = rgb_of(pic['d'].px[(size_t)pic['d'].w * (pic['d'].h / 2) + 1]); bool any = false;
        for (char k : {'d', 'l', 'e'}) { const Rgb from = k == 'd' ? cd : cl; if (from.hex() == c1.hex() || !pic.count(k)) continue; snprintf(n, sizeof n, "%c%03d", k, id); if (recolour(v, n, from, c1) && art_shape(v, n, true, a)) { pic[k] = a; any = true; if (k == 'l') shows(a, id); } }
        if (any) changed[f] = pack(v);
        const Rgb bx = box_colour(pic['a'], c1, c2); snprintf(l, sizeof l, "%d %06x %06x\n", id, c1.hex(), bx.hex()); colors += l;
        snprintf(l, sizeof l, "%d %s\t%s\t%s\t%06x\t%06x\t", id, sc.abbr.c_str(), sc.nick.c_str(), sc.city.c_str(), c1.hex(), c2.hex()); list += l; for (auto& p : pic) list += std::string(1, p.first) + "=" + tex_file(p.second).substr(0, tex_file(p.second).size() - 4) + " "; list += "\n";
        snprintf(l, sizeof l, "logo%03d.png", id); if (auto f1 = logo_png(pic['a'], 256, 192, 236, 182); !f1.empty()) write_file(T + l, f1.data(), f1.size());
        // The lists show the pictures a, i and j in boxes of 2:1. On the disc i is cut off and j is a detail, so all three become the whole logo
        for (char k : {'a', 'i', 'j'}) if (pic.count(k)) { auto& q = shape[tex_file(pic[k])]; if (q.empty()) q = pic['a'].px, look[tex_file(pic[k])] = pic['a']; else if (q != pic['a'].px) look.erase(tex_file(pic[k])); }
        for (char k : {'d', 'l', 'e'}) if (pic.count(k)) bar_png(pic[k], k, c1, R + tex_file(pic[k]));
    }
    std::map<u64, std::vector<std::string>> same; for (auto& q : look) same[tex_hash(q.second)].push_back(q.first);          // drawn once for a, i and j
    at = 0; for (auto& q : same) { if (!progress(.7f + at++ / same.size() * .3f)) return true; const auto f = logo_png(look[q.second[0]], 256, 128, 228, 116); if (!f.empty()) for (auto& n : q.second) write_file(R + n, f.data(), f.size()); }
    for (auto& w : whose) if (w.second) { snprintf(l, sizeof l, "%016llx %d\n", (unsigned long long)w.first, w.second); logos += l; }
    if (!changed.empty()) { replace_members(L, changed); if (!write_file(dir + "/DATA/FRONTEND/LOGOS.BIG", L.d.data(), L.d.size())) return false; }
    // conferences: the same one can have another number in the mod
    if (read_mod(dir, "/DATA/FRONTEND/CONFLOGO.BIG", v) && C.load(std::move(v)) && orig.get("DATA/FRONTEND/CONFLOGO.BIG", v) && K.load(std::move(v)) && read_mod(dir, "/DATA/DATABASE/DATABASE.BIG", v) && d1.load(std::move(v)) && orig.get("DATA/DATABASE/DATABASE.BIG", v) && d0.load(std::move(v))) {
        const auto c0 = conferences_of(d0); auto c1 = conferences_of(d1);
        for (auto& c : c1) {
            const auto o = c0.find(c.first); if (o == c0.end()) continue; bool skip = false; for (const char* k : kNewLook) skip |= c.first == k; if (skip) continue;
            for (const char* p : {"le", "lt"}) { char f0[16], f1[16]; snprintf(f0, sizeof f0, "%s%02d", p, o->second); snprintf(f1, sizeof f1, "%s%02d", p, c.second); std::vector<u8> x, y;
                if (K.get(std::string(f0) + ".ssh", x) && C.get(std::string(f1) + ".ssh", y) && art_shape(x, f0, true, b) && art_shape(y, f1, true, a) && a.w == b.w && a.h == b.h && tex_hash(a) != tex_hash(b)) { snprintf(l, sizeof l, "%dx%d %016llx %016llx\n", a.w, a.h, (unsigned long long)tex_hash(a), (unsigned long long)tex_hash(b)); alias += l; } }
        }
    }
    return write_file(T + "alias.txt", alias.data(), alias.size()) && write_file(T + "logos.txt", logos.data(), logos.size()) && write_file(T + "colors.txt", colors.data(), colors.size()) && write_file(T + "schools.txt", list.data(), list.size());
}

// ---------------------------------------------------------------- checking an image
static bool is_division(const std::string& f) { return f == "D1.ELF" || f == "D2.ELF" || f == "D3.ELF" || f == "PS2DI2.BIN" || f == "PS2DI3.BIN"; }
static bool is_ours(const std::string& f) { for (const char* k : kOurs) if (f == k) return true; return false; }
static std::string files_are(int n, const char* of) { return std::to_string(n) + (n == 1 ? " file " : " files ") + of + (n == 1 ? " is" : " are"); }
static std::string mb(u64 b) { char s[32]; snprintf(s, sizeof s, "%llu MB", (unsigned long long)((b + (1u << 19)) >> 20)); return s; }
static std::string check(const std::string& path, Disc& mod, Disc& orig, std::vector<u8>& program, ModIsoInfo& info, int division = 0) {
    std::error_code ec; if (!fs::exists(path, ec)) return "This file isn't there any more. Choose the mod's disc image (.iso) again.";
    if (std::string e = iso_format_problem(path.c_str()); !e.empty()) return e;
    if (g_settings.iso.empty() && g_cfg.iso_path.empty()) return "Import your original disc of MVP 07 NCAA Baseball first. The mod is added on top of it.";
    if (!orig.f && !orig.open(g_cfg.iso_path.empty() ? g_settings.iso : g_cfg.iso_path)) return "Your original disc image could not be opened. Import it again first, the mod is added on top of it.";
    if (!mod.f && !mod.open(path)) return "This file is not a DVD image (ISO 9660). Choose the .iso file of the mod.";
    const int divisions = mod.divisions(); if (divisions && !mod.take(std::max(1, division))) return "The list of files could not be read from this disc image (damaged file?).";
    std::vector<u8> t; if (!mod.get("SYSTEM.CNF", t) || std::string((const char*)t.data(), t.size()).find(kProgram) == std::string::npos) return "This is another game. Choose the disc image of a mod of MVP 07 NCAA Baseball (USA, SLUS-21582).";
    u64 end = 0; for (auto& f : mod.files) end = std::max(end, (u64)f.second.lba * 2048 + f.second.size);
    if (end > mod.bytes) return "This disc image is cut off: " + mb(end - mod.bytes) + " are missing. Copy or download it again.";
    int gone = 0; std::string first; for (auto& f : orig.files) if (!mod.files.count(f.first) && !gone++) first = f.first;
    if (gone) return "This disc image isn't complete: " + files_are(gone, "of the game") + " missing (" + first + ").";
    if (!mod.get(kProgram, program) || program.size() < 0x2000 || std::memcmp(program.data(), "\x7f" "ELF", 4)) return "The game program could not be read from this disc image (damaged file?).";
    if (program.size() == kElfSize && crc32_buf(program.data(), program.size()) == kElfCrc) {
        bool same = mod.files.size() == orig.files.size(); for (auto& f : orig.files) if (same && mod.files[f.first].size != f.second.size) same = false;
        if (same) return "This is the original game, without a mod. Choose the disc image of the mod.";
    }
    std::vector<u8> own; if (!orig.get(kProgram, own) || own.size() != program.size() || std::memcmp(&own[24], &program[24], 4) || std::memcmp(&own[52], &program[52], 32)) return "This mod is made from another version of the game than the USA disc (SLUS-21582), so it can't be added.";
    size_t diff = 0; for (size_t i = 0x1000; i + 4 <= own.size(); i += 4) diff += std::memcmp(&own[i], &program[i], 4) != 0;
    if (diff > own.size() / 4 / 8) return "The game program of this disc image is too different from the original, so it can't be added.";
    Big misc, db, m0; if (!mod.get("DATA/DATABASE/DBMISC.BIG", t) || !misc.load(std::move(t)) || !mod.get("DATA/DATABASE/DATABASE.BIG", t) || !db.load(std::move(t)) || !orig.get("DATA/DATABASE/DBMISC.BIG", t) || !m0.load(std::move(t))) return "The rosters could not be read from this disc image (damaged file?).";
    const auto s = schools_of(misc), s0 = schools_of(m0); if (s.empty()) return "The list of schools could not be read from this disc image (damaged file?).";
    info.schools = (int)s.size(); for (auto& e : s) { auto o = s0.find(e.first); info.new_schools += o == s0.end() || !same_school(o->second, e.second); }
    info.conferences = (int)conferences_of(db).size(); info.ballparks = count_ballparks(mod.files); info.new_ballparks = info.ballparks - count_ballparks(orig.files);
    info.name = fs::path(path).stem().string(); info.source = path; info.bytes = 0; info.divisions = std::max(1, divisions); info.division = std::max(1, division);
    if (divisions && !division) {                                          // all of them together, for the player
        const std::map<std::string, Disc::Ent> first = mod.files; std::set<std::string> parks; auto count = [&] { for (auto& f : mod.files) if (f.first.compare(0, 13, "DATA/STADIUM/") == 0) parks.insert(f.first + std::to_string(f.second.lba)); }; count(); u64 more = 0;
        for (int d = 2; d <= divisions; d++) {
            if (!mod.take(d)) return "The list of files could not be read from this disc image (damaged file?).";
            Big b; if (!mod.get("DATA/DATABASE/DBMISC.BIG", t) || !b.load(std::move(t))) return "The rosters could not be read from this disc image (damaged file?)."; const auto x = schools_of(b); info.schools += (int)x.size(); info.new_schools += (int)x.size();
            info.ballparks += count_ballparks(mod.files); info.new_ballparks += count_ballparks(mod.files);
            for (auto& f : mod.files) { auto o = first.find(f.first); if (!is_ours(f.first) && f.first != kProgram && (o == first.end() || o->second.lba != f.second.lba)) more += f.second.size; }
        }
        mod.take(1); info.bytes = more;
    }
    for (auto& f : mod.files) { auto o = orig.files.find(f.first); if (!is_ours(f.first) && (o == orig.files.end() || o->second.size != f.second.size)) info.bytes += f.second.size; }
    return "";
}
bool modiso_check(const std::string& path, std::string& err, ModIsoInfo* info) {
    Disc m, o; std::vector<u8> p; ModIsoInfo i; err = check(path, m, o, p, i); if (info) *info = i; return err.empty();
}

// ---------------------------------------------------------------- import
struct First { std::map<std::string, Disc::Ent> files; std::set<std::string> take; };          // the first division, for the others
static std::string import_one(Disc& mod, Disc& orig, const std::string& path, int division, First& first, const std::function<bool(float, const char*)>& progress) {
    std::vector<u8> program; ModIsoInfo info; std::error_code ec; const std::string dir = dir_of(division), kPart = part_of(division);
    if (!progress(0, "Checking the disc image")) return "Stopped.";
    std::string e = check(path, mod, orig, program, info, division); if (!e.empty()) return e;
    const int divisions = info.divisions; auto shared = [&](const std::string& n) { if (division < 2) return false; const auto i = first.files.find(n); return i != first.files.end() && i->second.lba == mod.files[n].lba && i->second.size == mod.files[n].size; };
    // Files of another size have changed. Of the others the small ones are compared, of the large ones (speech, movies) some places.
    std::vector<std::string> take; u64 todo = 0, done = 0, total = 0; std::vector<std::string> look;
    for (auto& f : mod.files) { if (is_ours(f.first) || is_division(f.first) || f.first == kProgram || !f.second.size || shared(f.first)) continue; auto o = orig.files.find(f.first); if (o == orig.files.end() || o->second.size != f.second.size) { take.push_back(f.first); todo += f.second.size; } else look.push_back(f.first); }
    std::vector<u8> a, b;
    for (size_t k = 0; k < look.size(); k++) {
        const Disc::Ent x = mod.files[look[k]], y = orig.files[look[k]]; const u32 step = 1u << 20; bool same = true;
        const u32 n = x.size <= 16 * step ? (x.size + step - 1) / step : 16, len = x.size <= 16 * step ? step : 1u << 16;
        for (u32 i = 0; i < n && same; i++) {
            const u64 at = x.size <= 16 * step ? (u64)i * step : (u64)(x.size - len) * i / (n - 1); const size_t c = (size_t)std::min<u64>(len, x.size - at); a.resize(c); b.resize(c);
            if (!mod.read((u64)x.lba * 2048 + at, a.data(), c) || !orig.read((u64)y.lba * 2048 + at, b.data(), c)) return "The disc image could not be read (" + look[k] + "). Is the drive still connected?";
            same = a == b;
        }
        if (!same) { take.push_back(look[k]); todo += x.size; }
        if (!progress(.12f * (k + 1) / look.size(), "Comparing it with your original disc")) return "Stopped.";
    }
    const auto room = fs::space(".", ec); total = std::max<u64>(todo, 1);
    if (!ec && room.available < todo + (64ull << 20)) return "Not enough space on this drive: " + mb(todo + (64ull << 20)) + " are needed, " + mb(room.available) + " are free.";
    fs::remove_all(kPart, ec); fs::create_directories(kPart, ec); if (ec) return "The folder mods could not be written to (is the game's folder read-only?).";
    const std::string part = kPart; std::string list; a.resize(4u << 20);
    for (const std::string& n : take) {
        const Disc::Ent x = mod.files[n]; const std::string to = part + "/" + n; fs::create_directories(fs::path(to).parent_path(), ec);
        FILE* f = fopen(to.c_str(), "wb"); if (!f) return "Could not write " + to + ".";
        for (u64 at = 0; at < x.size;) {
            const size_t c = (size_t)std::min<u64>(a.size(), x.size - at);
            if (!mod.read((u64)x.lba * 2048 + at, a.data(), c)) { fclose(f); return "The disc image could not be read (" + n + "). Is the drive still connected?"; }
            if (at == 0 && c > 4 && n.size() > 4 && n.compare(n.size() - 4, 4, ".BIG") == 0 && std::memcmp(a.data(), "BIG", 3)) { fclose(f); return "A file on this disc image is damaged (" + n + "). Copy or download the image again."; }
            if (fwrite(a.data(), 1, c, f) != c) { fclose(f); return "Could not write " + to + " (is the drive full?)."; }
            at += c; done += c; if (!progress(.12f + .80f * done / total, "Copying schools, uniforms and ballparks")) { fclose(f); return "Stopped."; }
        }
        if (fclose(f)) return "Could not write " + to + " (is the drive full?).";
    }
    if (!write_file(part + "/program.elf", program.data(), program.size())) return "Could not write the game program (is the drive full?).";
    if (!progress(.93f, "Preparing logos and colors")) return "Stopped.";
    bool go = true; auto art = [&](float f) { return go = progress(.93f + .06f * f, "Preparing logos and colors"); };
    s_base = division > 1 ? part_of(1) : ""; const bool drawn = make_art(part, orig, art); s_base.clear(); if (!go) return "Stopped.";
    if (!drawn) return "The logos could not be read from this disc image (damaged file?).";
    char l[512]; const auto when = fs::file_size(path, ec);
    for (const std::string& n : take) list += "file = " + n + " " + std::to_string((u64)fs::file_size(part + "/" + n, ec)) + "\n";
    if (division < 2) { first.files = mod.files; first.take.insert(take.begin(), take.end()); } else for (const std::string& n : first.take) if (shared(n)) list += "shared = " + n + " " + std::to_string(mod.files[n].size) + "\n";
    snprintf(l, sizeof l, "format = %d\nsource_size = %llu\nprogram = %08x\nschools = %d\nnew_schools = %d\nconferences = %d\nballparks = %d\nnew_ballparks = %d\nbytes = %llu\n", kFormat, (unsigned long long)when, crc32_buf(program.data(), program.size()), info.schools, info.new_schools, info.conferences, info.ballparks, info.new_ballparks, (unsigned long long)(todo + program.size()));
    {   // the disc's menus without a school's own logo and colours, mini games and the online game: our layouts have a second set for them (disc10)
        Big x, y; std::vector<u8> v, w; if (mod.get("DATA/FRONTEND/FRONTEND.BIG", v) && x.load(std::move(v)) && orig.get("DATA/FRONTEND/FRONTEND.BIG", w) && y.load(std::move(w)) && x.get("fes_creationzone.fel", v) && y.get("fes_creationzone.fel", w) && v != w) list = "menus = 1\n" + list;
    }
    list = "division = " + std::to_string(division) + "\ndivisions = " + std::to_string(divisions) + "\n" + list;
    const std::string t = "# made by \"Add Mod From Disc\"\nname = " + info.name + "\nsource = " + path + "\n" + l + list;
    if (!write_file(part + kInfo, t.data(), t.size())) return "Could not write mods/mvp27 (is the drive full?).";
    if (!progress(.99f, "Finishing")) return "Stopped.";
    progress(1, "Done"); return "";
}
static void drop_parts() { std::error_code ec; for (int d = 1; d <= 3; d++) fs::remove_all(part_of(d), ec); }
static std::string import(const std::string& path, const std::function<bool(float, const char*)>& progress) {
    Disc mod, orig; First first; std::error_code ec; { std::vector<u8> p; ModIsoInfo i; if (!progress(0, "Checking the disc image")) return "Stopped."; if (std::string e = check(path, mod, orig, p, i); !e.empty()) return e; }
    const int n = std::max(1, mod.divisions()); static const char* const N[4] = {"", "Division I: ", "Division II: ", "Division III: "};
    for (int d = 1; d <= n; d++) {
        std::string t; const std::string e = import_one(mod, orig, path, d, first, [&](float f, const char* s) { t = (n > 1 ? N[d] : "") + std::string(s); return progress((d - 1 + f) / n * .995f, t.c_str()); }); if (!e.empty()) return e;
    }
    for (int d = 1; d <= 3; d++) { fs::remove_all(dir_of(d), ec); if (!ec && d <= n) fs::rename(part_of(d), dir_of(d), ec); if (ec) return "The folder " + dir_of(d) + " is in use by another program. Close it and try again."; }
    progress(1, "Done"); return "";
}
bool modiso_import(const std::string& path, const std::function<bool(float, const char*)>& progress, std::string& err) {
    err = import(path, progress); std::error_code ec;
    if (!err.empty()) { drop_parts(); return false; }
    (void)ec;
    g_settings.mod_iso = true; return true;
}
static std::mutex s_mx; static ModIsoProgress s_prog; static std::atomic<bool> s_stop{false};
void modiso_import_start(const std::string& path) {
    { std::lock_guard<std::mutex> lk(s_mx); if (s_prog.running) return; s_prog = ModIsoProgress(); s_prog.running = true; s_stop = false; }
    std::thread([path] {
        std::string e; const bool ok = modiso_import(path, [](float f, const char* s) { std::lock_guard<std::mutex> lk(s_mx); s_prog.fraction = f; s_prog.step = s; return !s_stop.load(); }, e);
        std::lock_guard<std::mutex> lk(s_mx); s_prog.running = false; s_prog.done = ok; s_prog.error = ok || s_stop ? "" : e;
    }).detach();
}
ModIsoProgress modiso_import_progress() { std::lock_guard<std::mutex> lk(s_mx); return s_prog; }
void modiso_import_cancel() { s_stop = true; }

// ---------------------------------------------------------------- what is installed
struct Installed { ModIsoInfo info; int format = 0; bool menus = false; u64 source_size = 0; std::string dir; std::vector<std::pair<std::string, u64>> files; std::set<std::string> shared; };      // shared: in the first division's folder
static bool installed(Installed& in, int division) {
    in.dir = dir_of(division); const std::string kDir = in.dir; auto where = [&](const std::string& f) { return (in.shared.count(f) ? dir_of(1) : in.dir) + "/" + f; };
    std::vector<u8> d; if (!read_file(std::string(kDir) + kInfo, d)) return false;
    std::string s((const char*)d.data(), d.size()); ModIsoInfo& i = in.info; i.installed = true; u64 bytes = 0;
    for (size_t a = 0; a < s.size();) {
        size_t e = s.find('\n', a); if (e == std::string::npos) e = s.size(); const std::string l = s.substr(a, e - a); a = e + 1; const size_t q = l.find(" = "); if (q == std::string::npos || l[0] == '#') continue;
        const std::string k = l.substr(0, q), v = l.substr(q + 3); const long long n = std::atoll(v.c_str());
        if (k == "name") i.name = v; else if (k == "source") i.source = v; else if (k == "format") in.format = (int)n; else if (k == "source_size") in.source_size = (u64)n; else if (k == "schools") i.schools = (int)n; else if (k == "new_schools") i.new_schools = (int)n;
        else if (k == "conferences") i.conferences = (int)n; else if (k == "ballparks") i.ballparks = (int)n; else if (k == "new_ballparks") i.new_ballparks = (int)n; else if (k == "bytes") bytes = (u64)n;
        else if (k == "division") i.division = (int)n; else if (k == "divisions") i.divisions = (int)n; else if (k == "menus") in.menus = n > 0;
        else if (k == "file" || k == "shared") { const size_t sp = v.find_last_of(' '); if (sp != std::string::npos && k == "shared") in.shared.insert(v.substr(0, sp)); if (sp != std::string::npos) in.files.push_back({v.substr(0, sp), (u64)std::strtoull(v.c_str() + sp, nullptr, 10)}); }
    }
    i.bytes = bytes; std::error_code ec; int bad = 0; std::string first;
    for (auto& f : in.files) if ((u64)fs::file_size(where(f.first), ec) != f.second || ec) if (!bad++) first = f.first;
    if (!fs::exists(std::string(kDir) + "/program.elf", ec) && !bad++) first = "program.elf";
    if (bad) i.problem = files_are(bad, "of the mod") + " missing or damaged (" + first + "). Add the mod's disc image again.";
    else if (in.format < kFormat) i.problem = "This mod was added by an older version of the game. Add its disc image once more.";
    else if (in.format > kFormat) i.problem = "This mod was added by a newer version of the game. Add its disc image again.";
    return true;
}
ModIsoInfo modiso_state() {                                              // all divisions together
    Installed in; installed(in, 1); ModIsoInfo r = in.info;
    for (int d = 2; r.installed && d <= std::min(3, r.divisions); d++) { Installed x; if (!installed(x, d)) { r.problem = "Division " + std::string(d, 'I') + " is missing. Add the mod's disc image again."; break; }
        r.schools += x.info.schools; r.new_schools += x.info.schools; r.ballparks += x.info.ballparks; r.new_ballparks += x.info.ballparks; r.bytes += x.info.bytes; if (r.problem.empty()) r.problem = x.info.problem; }
    return r;
}
ModIsoInfo modiso_info(int division) { Installed x; installed(x, division); return x.info; }
int modiso_division() {
    static int n = -1; static fs::file_time_type at{}; std::error_code ec; const auto t = fs::last_write_time(std::string(kDir) + kInfo, ec); if (ec) return 1;
    if (n < 0 || t != at) { at = t; std::vector<u8> d; n = 1; if (read_file(std::string(kDir) + kInfo, d)) { const std::string s((const char*)d.data(), d.size()); const size_t p = s.find("\ndivisions = "); if (p != std::string::npos) n = std::atoi(s.c_str() + p + 13); } }
    return n > 1 ? std::min(n, std::max(1, g_settings.division)) : 1;
}
bool modiso_remove() { std::error_code ec; bool ok = true; for (int d = 1; d <= 3; d++) { fs::remove_all(dir_of(d), ec); ok = ok && !ec; } g_settings.mod_iso = false; return ok; }

#include "mod_pack.inc"
#include "mod_layouts.inc"

// ---------------------------------------------------------------- start of the game
// A version of the mod can redraw small pictures of the menus (V1.0.9: a ball instead of the badge that turns in a corner). What we have drawn for the original's picture of that name stands for it, too.
std::vector<std::pair<u64, u64>> g_mod_alias;
static void follow_menus(const Installed& in) {
    g_mod_alias.clear(); static const char* const big[] = {"LOGOS.BIG", "CONFLOGO.BIG", "UNIFORMS.BIG", "SMSTAD.BIG", "STADIUMS.BIG", "FRONTEND.BIG"};
    for (auto& f : in.files) {
        if (f.first.compare(0, 14, "DATA/FRONTEND/") || f.second > (8u << 20) || f.first.size() < 18 || f.first.compare(f.first.size() - 4, 4, ".BIG")) continue; bool skip = false; for (const char* b : big) skip |= f.first.substr(14) == b; if (skip) continue;
        std::vector<u8> v, w; Big x, y; if (!read_file((in.shared.count(f.first) ? dir_of(1) : in.dir) + "/" + f.first, v) || !x.load(std::move(v)) || !iso_file_bytes(f.first.c_str(), w) || !y.load(std::move(w))) continue;
        for (auto& e : x.m) {
            if (e.first.size() < 5 || e.first.compare(e.first.size() - 4, 4, ".ssh") || !x.get(e.first, v) || !y.get(e.first, w) || v == w || v.size() < 24 || std::memcmp(v.data(), "SHPS", 4)) continue; const u32 n = v[8] | v[9] << 8;
            for (u32 i = 0; i < n && 24 + (size_t)i * 8 <= v.size(); i++) {
                std::string nm((const char*)&v[16 + i * 8], 4); while (!nm.empty() && (nm.back() == ' ' || !nm.back())) nm.pop_back(); ArtImage a, b;
                if (!nm.empty() && art_shape(v, nm, true, a) && art_shape(w, nm, true, b) && a.w == b.w && a.h == b.h && a.px != b.px) g_mod_alias.push_back({tex_hash(a), nm == "ealo" || (nm.size() == 4 && nm.compare(0, 2, "md") == 0) ? 0x94f8c1ffdc146531ull : tex_hash(b)});      // (the first of these: the original's badge, which is nothing with us)
            }
        }
    }
}
static bool s_active = false, s_menus = false; bool modiso_menus() { return s_active && s_menus; } static std::vector<u8> s_feeng0, s_igeng0;    // the original string tables
bool modiso_active() { return s_active; }
bool modiso_folder(const std::string& dir) { std::error_code ec; const std::string n = fs::path(dir).filename().string(); return n.compare(0, 5, "mvp27") == 0 && n.size() > 5 && n.compare(n.size() - 5, 5, ".part") == 0 || fs::exists(dir + kInfo, ec); }
bool modiso_begin() {
    s_active = false; if (!g_settings.mod_iso) return false;
    Installed in; if (!installed(in, modiso_division())) { fprintf(stderr, "mod: not installed, playing the original game\n"); return false; }
    if (!in.info.problem.empty()) { fprintf(stderr, "mod: %s Playing the original game.\n", in.info.problem.c_str()); return false; }
    iso_file_bytes("DATA/FEENG.LOC", s_feeng0); iso_file_bytes("DATA/IGENG.LOC", s_igeng0);
    follow_menus(in); std::map<std::string, std::vector<std::string>> fresh; u32 lba, size;
    for (auto& f : in.files) if (iso_find(f.first.c_str(), &lba, &size) < 0) { const size_t s = f.first.find_last_of('/'); if (s != std::string::npos) fresh[f.first.substr(0, s)].push_back(f.first.substr(s + 1)); }
    for (auto& d : fresh) if (!iso_add_files(d.first.c_str(), d.second)) fprintf(stderr, "mod: no room for new files in %s\n", d.first.c_str());
    for (auto& f : in.files) if (!is_ours(f.first)) iso_add_overlay_file(f.first.c_str(), (in.shared.count(f.first) ? dir_of(1) : in.dir) + "/" + f.first, "the mod");
    s_menus = in.menus; extern void gs_add_replace_dir(const char*); gs_add_replace_dir((in.dir + "/textures/replace").c_str());
    extern std::string g_mod_teams; g_mod_teams = in.dir + "/textures/teams/";
    fprintf(stderr, "mod: %s: %d schools (%d new), %d conferences, %d ballparks\n", in.info.name.c_str(), in.info.schools, in.info.new_schools, in.info.conferences, in.info.ballparks);
    return s_active = true;
}
// The mod's string tables hold its new names; the strings our own mods changed against the original go into them.
void modiso_strings() {
    if (!s_active) return;
    for (int k = 0; k < 2; k++) {
        const char* file = k ? "DATA/IGENG.LOC" : "DATA/FEENG.LOC"; LocFile o, m, now; std::vector<u8> d, cur;
        if ((!read_file(cur_dir() + "/" + file, d) && !read_file(dir_of(1) + "/" + file, d)) || !m.parse(d) || !o.parse(k ? s_igeng0 : s_feeng0) || !iso_file_bytes(file, cur) || cur == d || !now.parse(cur)) continue;
        int n = 0; for (size_t i = 0; i < now.str.size() && i < o.str.size() && i < m.str.size(); i++) if (now.str[i] != o.str[i]) { m.str[i] = now.str[i]; n++; }
        iso_add_overlay_data(file, m.build(), "the mod's names"); fprintf(stderr, "mod: %s: %zu strings, %d of ours\n", file, m.str.size(), n);
    }
}
void modiso_program() {
    if (!s_active) return;
    std::vector<u8> d; if (!read_file(cur_dir() + "/program.elf", d) || d.size() < 0x1000) rfatal("the mod's game program could not be read (mods/mvp27/program.elf)");
    {   // The disc holds parts of the program a second time, packed, and the game loads those over the first ones: that is what runs. A version of the mod may have changed only them.
        extern void art_unpack(std::vector<u8>&); std::vector<u8> v; u32 ph[8]; std::memcpy(ph, &d[52], 32); const auto be = [&](size_t i) { return (u32)v[i] << 24 | v[i + 1] << 16 | v[i + 2] << 8 | v[i + 3]; };
        if ((read_file(cur_dir() + "/DATA/OVLAY_C.BIG", v) || read_file(dir_of(1) + "/DATA/OVLAY_C.BIG", v)) && v.size() > 16 && !std::memcmp(v.data(), "BIGF", 4)) {
            static const struct { const char* name; u32 at, n; } PART[] = {{"apt_codeoverlay_c.bin", 0x7e0540, 474468}, {"database_codeoverlay_c.bin", 0x6a83e8, 435700}, {"frontend_codeoverlay_c.bin", 0x7129e0, 842588}};
            const u32 n = be(8); size_t p = 16; int words = 0; for (u32 i = 0; i < n && p + 9 < v.size(); i++) {
                const u32 at = be(p), sz = be(p + 4); const std::string name((const char*)&v[p + 8], strnlen((const char*)&v[p + 8], v.size() - p - 8)); p += 9 + name.size();
                for (auto& t : PART) if (name == t.name && (u64)at + sz <= v.size() && sz) {
                    std::vector<u8> f(v.begin() + at, v.begin() + at + sz); art_unpack(f); const size_t to = (size_t)ph[1] + t.at - ph[2]; if (f.size() != t.n || to + t.n > d.size()) { rlog("mod", "%s: %d bytes instead of %u, left out", t.name, (int)f.size(), t.n); continue; }
                    for (size_t k = 0; k + 4 <= t.n; k += 4) words += std::memcmp(&d[to + k], &f[k], 4) != 0; std::memcpy(&d[to], f.data(), t.n);
                }
            }
            if (words) fprintf(stderr, "mod program: %d words only in the parts that are loaded later\n", words);
        }
    }
    std::vector<std::vector<u8>> keep; for (auto& k : kOurData) keep.emplace_back(g_ram + k.at, g_ram + k.at + k.n);
    if (ee_mod_program(d, kOurCode) < 0) rfatal("the mod's game program is not a version of MVP 07 NCAA Baseball (USA)");
    extern bool g_mod_pages; static const char kPages[] = "RPI RANKINGS"; g_mod_pages = std::search(d.begin(), d.end(), kPages, kPages + sizeof kPages - 1) != d.end();
    size_t i = 0; for (auto& k : kOurData) std::memcpy(g_ram + k.at, keep[i++].data(), k.n);
}
