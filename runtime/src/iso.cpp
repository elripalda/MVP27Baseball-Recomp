// ISO9660 reader for the user's own disc image. Paths are matched case-insensitively.
// Overlays (mods/<name>/ with the disc's folder layout, e.g. mods/rosters-2026/DATA/DATABASE/DATABASE.BIG)
// replace files without touching the ISO: the replacement is served from sectors past the end of the disc
// and the file's directory record is patched on the fly, because the game parses the ISO directory itself.
#include "iop.h"
#include "ee_runtime.h"
#include "image.h"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

static std::shared_ptr<DiscImage> s_iso;
struct IsoEntry { u32 lba, size; u32 rec_lba = 0, rec_off = 0; u32 orig_lba = 0, orig_size = 0; };
static std::map<std::string, IsoEntry> s_files;   // "DATA/DATABASE/HIST.DAT" -> entry
static std::map<std::string, IsoEntry> s_dirs;    // "DATA/DATABASE" -> its own record

static std::string norm(const char* p) {
    std::string s(p);
    size_t c = s.find(':'); if (c != std::string::npos) s = s.substr(c + 1);
    size_t v = s.find(';'); if (v != std::string::npos) s = s.substr(0, v);
    std::string o;
    for (char ch : s) { if (ch == '\\') ch = '/'; o += (char)std::toupper((unsigned char)ch); }
    while (!o.empty() && o[0] == '/') o.erase(0, 1);
    // collapse "//"
    std::string r; for (char ch : o) { if (ch == '/' && !r.empty() && r.back() == '/') continue; r += ch; }
    return r;
}

// A replacement is a virtual file made of segments, each from memory, from a host file (read when needed) or
// from sectors of the image itself (the original file, or an earlier replacement of it).
struct Seg { u64 voff = 0, len = 0; int kind = 0; std::vector<u8> mem; std::string host; u64 src = 0; };   // kind 0 mem, 1 host file (src = offset), 2 image bytes (src = byte offset)
struct Overlay { u32 lba, size; std::vector<Seg> segs; u32 rec_lba, rec_off; std::string name; };
static std::vector<Overlay> s_over;
static u32 s_over_next = 0;          // first free virtual sector
static u32 s_over_lo = 0xffffffff;    // directories that moved there start here: the records in them are patched too
static bool read_raw(u32 lba, u32 count, u8* dst);
// ---- reading
// The game asks for small pieces, in the middle of a frame and without expecting to wait long. So files are read in blocks of 128 KB that stay in memory
// (the ones used last, 192 MB), the two that follow are fetched ahead by a thread of their own, and that thread also has the computer read the menus' and the
// teams' files once after the start, so that they come from memory from then on.
u64 g_iso_ns = 0;                                              // how long the game has waited for the disc and the mods' files
struct Src {                                                   // a file, or the disc image (image.h: .iso, .chd, .cso, .zso), read at any place from any thread
    HostFile f; std::shared_ptr<DiscImage> img;
    bool open(const std::string& p) { return f.open(p); }
    size_t at(u64 off, u8* d, size_t n) const { return img ? img->at(off, d, n) : f.at(off, d, n); }
};
static const size_t BLOCK = 128 << 10, BLOCKS = 1536;
struct Block { std::shared_ptr<std::vector<u8>> d; u64 used = 0; };
// (never taken down: the thread may outlive the end of the program)
static auto& s_blk_mx = *new std::mutex; static auto& s_blk_cv = *new std::condition_variable; static auto& s_blk = *new std::unordered_map<u64, Block>; static u64 s_blk_tick = 0;
static auto& s_src = *new std::vector<std::shared_ptr<Src>>; static auto& s_src_of = *new std::unordered_map<std::string, int>;          // number 0 is the disc
// Each layout of a mod is a file of its own, and there are hundreds of them. A Mac app may only have 256 files open at once: with all of them kept open, a layout could no longer be read as a game began to load
// and the game crashed on what it had not got. So only the ones used last stay open (and the disc); the others are opened again when something of them is asked for that isn't in memory
static auto& s_src_path = *new std::unordered_map<int, std::string>; static auto& s_src_used = *new std::unordered_map<int, u64>; static const size_t FILES_OPEN = 64;
static auto& s_blk_want = *new std::deque<u64>; static auto& s_warm = *new std::deque<std::pair<u64, u64>>; static u64 s_warm_after = 0; static size_t s_warm_of = 0; static bool s_blk_thread = false;
static std::shared_ptr<Src> src_get(int n) {                                                                              // (with the lock held) nothing: it can't be opened
    if (n < 0 || (size_t)n >= s_src.size()) return nullptr; const auto p = s_src_path.find(n); if (p == s_src_path.end()) return s_src[(size_t)n];      // the disc
    if (!s_src[(size_t)n]) {
        auto f = std::make_shared<Src>(); if (!f->open(p->second)) { static int said = 0; if (said++ < 20) fprintf(stderr, "[iso] can't open %s: %s\n", p->second.c_str(), std::strerror(errno)); return nullptr; }
        if (s_src_used.size() >= FILES_OPEN) { int old = -1; for (auto& u : s_src_used) if ((size_t)u.first != s_warm_of && (old < 0 || u.second < s_src_used[old])) old = u.first; if (old >= 0) { s_src[(size_t)old] = nullptr; s_src_used.erase(old); } }      // (who is reading it right now still has it)
        s_src[(size_t)n] = f;
    }
    s_src_used[n] = ++s_blk_tick; return s_src[(size_t)n];
}
static std::shared_ptr<std::vector<u8>> block_make(const std::shared_ptr<Src>& f, u64 k) {
    auto d = std::make_shared<std::vector<u8>>(BLOCK); d->resize(f->at((k & 0xffffffffffull) * BLOCK, d->data(), BLOCK)); return d;
}
static void block_put(u64 k, std::shared_ptr<std::vector<u8>> d) {                                                        // (with the lock held)
    if (s_blk.size() >= BLOCKS) { std::vector<std::pair<u64, u64>> o; o.reserve(s_blk.size()); for (auto& b : s_blk) o.push_back({b.second.used, b.first}); std::nth_element(o.begin(), o.begin() + BLOCKS / 8, o.end()); for (size_t i = 0; i < BLOCKS / 8; i++) s_blk.erase(o[i].second); }
    Block& b = s_blk[k]; b.d = std::move(d); b.used = ++s_blk_tick;
}
static void block_thread() {
    std::vector<u8> junk(1 << 20); std::unique_lock<std::mutex> lk(s_blk_mx);
    for (;;) {
        if (!s_blk_want.empty()) {
            const u64 k = s_blk_want.front(); s_blk_want.pop_front(); const size_t n = (size_t)(k >> 40); if (s_blk.count(k) || n >= s_src.size() || !s_src[n]) continue;
            const std::shared_ptr<Src> f = s_src[n]; lk.unlock(); auto d = block_make(f, k); lk.lock(); if (n < s_src.size() && s_src[n] == f && !s_blk.count(k)) block_put(k, std::move(d)); continue;
        }
        if (s_warm.empty() || s_warm_of >= s_src.size() || !s_src[s_warm_of]) { s_blk_cv.wait(lk); continue; }
        if (host_time_ns() < s_warm_after) { s_blk_cv.wait_for(lk, std::chrono::milliseconds(50)); continue; }          // the game itself is reading: later
        auto& w = s_warm.front(); const u64 off = w.first; const size_t n = (size_t)std::min<u64>(w.second, junk.size()); w.first += n; w.second -= n; if (!w.second) s_warm.pop_front();
        const std::shared_ptr<Src> f = s_src[s_warm_of]; lk.unlock(); f->at(off, junk.data(), n); std::this_thread::sleep_for(std::chrono::milliseconds(2)); lk.lock();
    }
}
static bool cached(int n, u64 off, u8* dst, size_t len) {
    std::unique_lock<std::mutex> lk(s_blk_mx); if ((size_t)n >= s_src.size()) return false;
    if (!s_blk_thread) { s_blk_thread = true; std::thread(block_thread).detach(); }
    while (len) {
        const u64 b = off / BLOCK, k = (u64)n << 40 | b; const size_t in = (size_t)(off % BLOCK), c = std::min(len, BLOCK - in); auto i = s_blk.find(k); std::shared_ptr<std::vector<u8>> d;
        if (i != s_blk.end()) { i->second.used = ++s_blk_tick; d = i->second.d; }
        else { const std::shared_ptr<Src> f = src_get(n); if (!f) return false; s_warm_after = host_time_ns() + 300000000ull; lk.unlock(); d = block_make(f, k); lk.lock(); if (!s_blk.count(k)) block_put(k, d); }
        bool more = false; for (u64 a = 1; a <= 2; a++) if (d->size() == BLOCK && !s_blk.count(k + a) && std::find(s_blk_want.begin(), s_blk_want.end(), k + a) == s_blk_want.end()) { s_blk_want.push_back(k + a); more = true; }
        if (more) s_blk_cv.notify_one();
        if (d->size() < in + c) return false;
        std::memcpy(dst, d->data() + in, c); dst += c; off += c; len -= c;
    }
    return true;
}
static bool read_host(const std::string& path, u64 off, u8* dst, size_t n) {
    int k = 0; { std::lock_guard<std::mutex> lk(s_blk_mx); auto i = s_src_of.find(path); if (i != s_src_of.end()) k = i->second; }
    if (!k) { std::lock_guard<std::mutex> lk(s_blk_mx); if (s_src.empty()) s_src.emplace_back(); s_src.emplace_back(); k = s_src_of[path] = (int)s_src.size() - 1; s_src_path[k] = path; }      // (opened when it is read)
    return cached(k, off, dst, n);
}
static bool read_bytes_at(u64 off, u8* dst, size_t n);
static std::recursive_mutex s_seg_mx;                       // segments that change while the game runs (iso_big_switch)
static bool overlay_run(const Overlay& o, u32 L, u32 count, u8* d) {
    std::lock_guard<std::recursive_mutex> lk(s_seg_mx);
    const u64 v0 = (u64)(L - o.lba) * 2048, v1 = v0 + (u64)count * 2048;
    std::memset(d, 0, (size_t)count * 2048);
    for (const Seg& g : o.segs) {
        u64 a = std::max(v0, g.voff), b = std::min(v1, g.voff + g.len);
        if (a >= b) continue;
        u8* to = d + (a - v0); const u64 so = a - g.voff; const size_t n = (size_t)(b - a);
        if (g.kind == 0) std::memcpy(to, g.mem.data() + so, n);
        else if (g.kind == 1) { if (!read_host(g.host, g.src + so, to, n)) return false; }
        else if (!read_bytes_at(g.src + so, to, n)) return false;
    }
    return true;
}
static u32 s_over_first = 0xffffffff;                       // the first virtual sector (all of them are past the end of the image)
static bool read_run(u32 lba, u32 count, u8* dst) {
    while (count) {                               // runs of sectors: of the image, or of one replacement; patched directory sectors
        const Overlay* in = nullptr; u32 n = count;
        if (lba >= s_over_first) for (const Overlay& o : s_over) { const u32 k = (o.size + 2047) / 2048; if (lba >= o.lba && lba < o.lba + k) { in = &o; n = std::min(count, o.lba + k - lba); break; } }
        else n = std::min(count, s_over_first - lba);
        if (in) {
            static const bool log = std::getenv("MVP_OVLLOG") != nullptr;          // which replaced files the game reads, and where
            if (log) {
                std::string mem; const u64 a = (u64)(lba - in->lba) * 2048, b = a + (u64)n * 2048;
                for (const Seg& g : in->segs) if (g.kind == 1 && g.voff < b && g.voff + g.len > a) mem += " " + g.host.substr(g.host.find_last_of("/\\") + 1);
                fprintf(stderr, "[ovl] %s: bytes %u.. (%u sectors)%s\n", in->name.c_str(), (lba - in->lba) * 2048, n, mem.c_str());
            }
            if (!overlay_run(*in, lba, n, dst)) return false;
        } else { if (lba >= s_over_first) n = 1; if (!read_raw(lba, n, dst)) return false; }
        if (!in || lba + n > s_over_lo) for (const Overlay& o : s_over) if (o.rec_lba >= lba && o.rec_lba < lba + n && (!in || o.rec_lba >= s_over_lo)) {
            u8* r = dst + (size_t)(o.rec_lba - lba) * 2048 + o.rec_off;
            auto both = [&](int at, u32 v) { std::memcpy(r + at, &v, 4); r[at + 4] = v >> 24; r[at + 5] = v >> 16; r[at + 6] = v >> 8; r[at + 7] = v; };
            both(2, o.lba); both(10, o.size);
        }
        lba += n; count -= n; dst += (size_t)n * 2048;
    }
    return true;
}
bool iso_read_sectors(u32 lba, u32 count, u8* dst) {
    if (!s_iso) return false;
    struct Clock { u64 t0 = host_time_ns(); ~Clock() { g_iso_ns += host_time_ns() - t0; } } clock;
    {   // the game begins to read a ballpark
        static std::unordered_map<u32, std::string> parks; static size_t of = 0; if (of != s_files.size() + s_over.size() * 100000) { of = s_files.size() + s_over.size() * 100000; parks.clear(); for (auto it = s_files.lower_bound("DATA/STADIUM/"); it != s_files.end() && it->first.compare(0, 13, "DATA/STADIUM/") == 0; ++it) if (it->first.size() > 7 && it->first.compare(it->first.size() - 4, 4, ".BIG") == 0) parks[it->second.lba] = it->first; }
        static bool busy = false; if (!busy) { auto it = parks.find(lba); if (it != parks.end()) { busy = true; void park_note(const char*); park_note(it->second.c_str()); busy = false; } }
    }
    return s_over.empty() ? read_raw(lba, count, dst) : read_run(lba, count, dst);
}
static bool read_bytes_at(u64 off, u8* dst, size_t n) {          // bytes of the image (real or virtual sectors)
    const u32 l0 = (u32)(off / 2048), l1 = (u32)((off + n + 2047) / 2048); bool plain = l1 <= s_over_first; if (plain) for (const Overlay& o : s_over) if (o.rec_lba >= l0 && o.rec_lba < l1) plain = false;
    if (plain) return cached(0, off, dst, n);
    u8 sec[2048];
    while (n) {
        u32 L = (u32)(off / 2048); size_t in = (size_t)(off % 2048), c = std::min(n, (size_t)2048 - in);
        if (!in && n >= 2048) { c = n / 2048 * 2048; if (!read_run(L, (u32)(c / 2048), dst)) return false; }
        else { if (!read_run(L, 1, sec)) return false; std::memcpy(dst, sec + in, c); }
        dst += c; off += c; n -= c;
    }
    return true;
}
static bool read_raw(u32 lba, u32 count, u8* dst) { return cached(0, (u64)lba * 2048, dst, (size_t)count * 2048); }
// after the start: what the menus and a game's loading read, once through the computer's own memory for files (where there is enough of it)
void iso_warm() {
#if defined(_WIN32)
    MEMORYSTATUSEX m = {}; m.dwLength = sizeof m; if (!GlobalMemoryStatusEx(&m) || m.ullAvailPhys < (6ull << 30)) return;
#endif
    std::vector<std::pair<u64, u64>> v; u64 sum = 0;
    if (s_iso && s_iso->packed) { u8 b; if (!read_host(s_iso->path, 0, &b, 1)) return; std::lock_guard<std::mutex> lk(s_blk_mx); s_warm_of = (size_t)s_src_of[s_iso->path]; const auto f = src_get((int)s_warm_of); if (!f) return; s_warm.assign(1, {0, std::min<u64>(f->f.size, 4096ull << 20)}); s_blk_cv.notify_one(); rlog("iso", "the %s is read ahead", s_iso->kind); return; }
    for (const char* dir : {"DATA/FRONTEND/", "DATA/DATABASE/", "DATA/LOGOS", "DATA/"}) for (auto it = s_files.lower_bound(dir); it != s_files.end() && it->first.compare(0, std::strlen(dir), dir) == 0; ++it) {
        const u64 o = (u64)it->second.orig_lba * 2048, n = it->second.orig_size; const std::string e = it->first.size() > 4 ? it->first.substr(it->first.size() - 4) : "";
        if (!n || n > (400u << 20) || e == ".PSS" || e == ".MPC" || it->first.find("MOVIE") != std::string::npos) continue; bool had = false; for (auto& w : v) had |= w.first == o; if (had || sum + n > (3072ull << 20)) continue; sum += n; v.push_back({o, n});
    }
    std::lock_guard<std::mutex> lk(s_blk_mx); s_warm_of = 0; s_warm.assign(v.begin(), v.end()); s_blk_cv.notify_one(); rlog("iso", "%zu files, %llu MB, are read ahead", v.size(), (unsigned long long)(sum >> 20));
}

static void walk(u32 lba, u32 size, const std::string& path) {
    std::vector<u8> d((size + 2047) & ~2047u);
    if (!iso_read_sectors(lba, (u32)d.size() / 2048, d.data())) return;
    for (size_t i = 0; i < d.size();) {
        u8 len = d[i];
        if (len == 0) { i = (i / 2048 + 1) * 2048; continue; }
        u32 elba, esz; std::memcpy(&elba, &d[i + 2], 4); std::memcpy(&esz, &d[i + 10], 4);
        u8 flags = d[i + 25], nl = d[i + 32];
        std::string name((const char*)&d[i + 33], nl);
        if (!(nl == 1 && (name[0] == 0 || name[0] == 1))) {
            size_t sc = name.find(';'); if (sc != std::string::npos) name = name.substr(0, sc);
            std::string full = path.empty() ? name : path + "/" + name;
            if (flags & 2) { s_dirs[norm(full.c_str())] = {elba, esz, lba + (u32)(i / 2048), (u32)(i % 2048), elba, esz}; walk(elba, esz, full); }
            else s_files[norm(full.c_str())] = {elba, esz, lba + (u32)(i / 2048), (u32)(i % 2048), elba, esz};
        }
        i += len;
    }
}

static std::string s_open_why;                          // why iso_open said no
bool iso_open(const char* path) {
    s_iso = image_open(path, s_open_why); if (!s_iso) return false;
    { auto f = std::make_shared<Src>(); f->img = s_iso; std::lock_guard<std::mutex> lk(s_blk_mx); if (s_src.empty()) s_src.emplace_back(); s_src[0] = f; }
    u8 pvd[2048];
    if (!iso_read_sectors(16, 1, pvd) || std::memcmp(pvd + 1, "CD001", 5) != 0) { s_iso = nullptr; return false; }
    u32 rl, rs; std::memcpy(&rl, pvd + 156 + 2, 4); std::memcpy(&rs, pvd + 156 + 10, 4);
    walk(rl, rs, "");
    rlog("iso", "opened %s (%s): %zu files", path, s_iso->kind, s_files.size());
    s_over_next = s_over_first = (u32)((s_iso->bytes + 2047) / 2048) + 64;               // just past the end of the image
    return true;
}

static std::map<std::string, IsoEntry>::iterator place_overlay(std::map<std::string, IsoEntry>::iterator f, Overlay&& o) {
    for (Overlay& old : s_over) if (old.name == f->first) { old.rec_lba = 0; }   // later replacements win
    o.lba = s_over_next; s_over_next += (o.size + 2047) / 2048 + 16;
    o.rec_lba = f->second.rec_lba; o.rec_off = f->second.rec_off; o.name = f->first;
    f->second.lba = o.lba; f->second.size = o.size;
    s_over.push_back(std::move(o));
    return f;
}
// Files the disc does not have (a mod's new ballparks): their directory gets more records. It moves to virtual sectors,
// larger; the records of the files in it move along. The new files are empty until something is placed over them.
static bool add_files(const std::string& dir, const std::vector<std::string>& names) {
    auto D = s_dirs.find(dir); if (D == s_dirs.end()) return false;
    const u32 old_lba = D->second.lba, old_size = D->second.size; std::vector<u8> d((old_size + 2047) & ~2047u);
    if (d.empty() || !iso_read_sectors(old_lba, (u32)d.size() / 2048, d.data())) return false;
    size_t end = 0, model = 0;                                          // end of the last record, a file's record to copy
    for (size_t i = 0; i < old_size;) { const u8 len = d[i]; if (!len) { i = (i / 2048 + 1) * 2048; continue; } if (!(d[i + 25] & 2)) model = i; i += len; end = i; }
    if (!model) return false;
    const std::vector<u8> m(d.begin() + (long)model, d.begin() + (long)model + d[model]); const size_t mn = m[32], tail_at = 33 + mn + !(mn & 1);
    const u32 lba = s_over_next; std::vector<std::pair<std::string, size_t>> at;
    for (const std::string& n : names) {
        const std::string id = n + ";1"; std::vector<u8> r(m.begin(), m.begin() + 33); r[32] = (u8)id.size(); r.insert(r.end(), id.begin(), id.end()); if (r.size() & 1) r.push_back(0);
        if (tail_at < m.size()) r.insert(r.end(), m.begin() + (long)tail_at, m.end());
        if (r.size() > 254) return false;
        r[0] = (u8)r.size(); std::memset(&r[2], 0, 16);
        if (end % 2048 + r.size() >= 2048) end = (end / 2048 + 1) * 2048;    // a record never crosses a sector (and the game looks for a 0 after the last one)
        if (d.size() < end + r.size()) d.resize((end + r.size() + 2047) & ~(size_t)2047);
        std::memcpy(&d[end], r.data(), r.size()); at.push_back({dir + "/" + norm(n.c_str()), end}); end += r.size();
    }
    for (int k = 0; k < 4; k++) { d[2 + k] = (u8)(lba >> (8 * k)); d[6 + k] = (u8)(lba >> (24 - 8 * k)); d[10 + k] = (u8)(end >> (8 * k)); d[14 + k] = (u8)(end >> (24 - 8 * k)); }   // its own "." record
    auto moved = [&](u32& rec_lba) { if (rec_lba >= old_lba && rec_lba < old_lba + (old_size + 2047) / 2048) rec_lba += lba - old_lba; };
    for (Overlay& o : s_over) moved(o.rec_lba);
    for (auto& f : s_files) moved(f.second.rec_lba);
    for (auto& f : s_dirs) moved(f.second.rec_lba);
    for (auto& a : at) s_files[a.first] = {0, 0, lba + (u32)(a.second / 2048), (u32)(a.second % 2048), 0, 0};
    Overlay o; o.lba = lba; o.size = (u32)end; o.rec_lba = D->second.rec_lba; o.rec_off = D->second.rec_off; o.name = dir + "/";
    Seg g; g.kind = 0; g.voff = 0; g.len = d.size(); g.mem = std::move(d); o.segs.push_back(std::move(g));
    s_over_next += (u32)((end + 2047) / 2048) + 16; s_over_lo = std::min(s_over_lo, lba);
    D->second.lba = lba; D->second.size = (u32)end; s_over.push_back(std::move(o));
    return true;
}
bool iso_add_files(const char* dir, const std::vector<std::string>& names) { return names.empty() || add_files(norm(dir), names); }
// A file of this computer in place of one of the disc's; it is read when the game asks for it.
bool iso_add_overlay_file(const char* path, const std::string& host, const char* from) {
    auto f = s_files.find(norm(path)); std::error_code ec; const u64 sz = (u64)std::filesystem::file_size(host, ec);
    if (f == s_files.end() || ec || !sz || sz > 0x7fffffffull) return false;
    Overlay o; o.size = (u32)sz; Seg g; g.kind = 1; g.voff = 0; g.len = sz; g.host = host; o.segs.push_back(std::move(g));
    place_overlay(f, std::move(o)); if (from) fprintf(stderr, "overlay: %s (%llu bytes) from %s\n", path, (unsigned long long)sz, from);
    return true;
}
static u32 be32(const u8* p) { return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void put_be32(u8* p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
// Replaces members of an EA "BIGF" archive on the disc without copying the archive: the directory at its start
// is rewritten to point at the new members, which are appended after the original data. Files that are not
// members yet are added: the directory grows into the data that followed it, and the members stored there are
// moved to the end too (the game looks members up by name; the directory is not sorted).
static int overlay_big_members(std::map<std::string, IsoEntry>::iterator f, const std::vector<std::pair<std::string, std::string>>& members, const char* dir) {
    const u64 base = (u64)f->second.lba * 2048; const u32 old_size = f->second.size;
    u8 h[16];
    if (old_size < 16 || !read_bytes_at(base, h, 16) || (std::memcmp(h, "BIGF", 4) && std::memcmp(h, "BIG4", 4))) { rlog("iso", "overlay %s: not a BIG archive, members ignored", f->first.c_str()); return 0; }
    const u32 count = be32(h + 8), hdr = be32(h + 12);
    if (hdr < 16 || hdr > old_size || hdr > (8u << 20) || count > 100000) return 0;
    std::vector<u8> mem(hdr);
    if (!read_bytes_at(base, mem.data(), hdr)) return 0;
    std::map<std::string, size_t> at;                                   // member name (lower case) -> offset of its entry
    size_t pend = 16;                                                   // end of the last entry
    for (size_t p = 16, i = 0; i < count && p + 9 <= hdr; i++) {
        size_t e = p + 8; while (e < hdr && mem[e]) e++;
        std::string nm((const char*)&mem[p + 8], e - p - 8); for (char& c : nm) { c = (char)std::tolower((unsigned char)c); if (c == '\\') c = '/'; }
        if (!at.count(nm)) at[nm] = p;
        p = e + 1; pend = p;
    }
    // new members: their entries go after the last one (the bytes that followed the entries stay after them)
    std::vector<std::pair<std::string, std::string>> fresh;
    for (const auto& m : members) {
        std::string nm = m.first; for (char& c : nm) c = (char)std::tolower((unsigned char)c);
        if (!at.count(nm) && nm.size() < 200) fresh.push_back({nm, m.second});
    }
    static const char* const kFontNames[20] = {"ar10b", "ar11", "nvbr", "frnk1", "frnk2", "frnk3", "frnk4", "frnk5", "frnk6", "avgd0", "avgd1", "avgd2", "avgd3", "ab16i", "ab14i", "ab12i", "ab12", "ab11", "a14i", "au11"};
    for (auto& fm : fresh) for (int i = 0; i < 20; i++) if (fm.first == std::string(kFontNames[i]) + "_en.sfn") { extern u32 g_extra_fonts; g_extra_fonts |= 1u << i; }
    u32 new_hdr = hdr;
    if (!fresh.empty()) {
        std::vector<u8> ins;
        for (auto& fm : fresh) {
            size_t p = pend + ins.size(); at[fm.first] = p;
            for (int k = 0; k < 8; k++) ins.push_back(0);
            ins.insert(ins.end(), fm.first.begin(), fm.first.end()); ins.push_back(0);
        }
        mem.insert(mem.begin() + (long)pend, ins.begin(), ins.end());
        new_hdr = (u32)mem.size();
        put_be32(&mem[8], count + (u32)fresh.size()); put_be32(&mem[12], new_hdr);
    }
    Overlay o; u64 end = std::max<u64>(old_size, new_hdr); int n = 0;
    std::vector<Seg> added;
    auto place = [&](size_t entry, u64 sz) -> u64 {
        end = (end + 63) & ~63ull; u64 off = end;
        put_be32(&mem[entry], (u32)off); put_be32(&mem[entry + 4], (u32)sz); end += sz; return off;
    };
    std::map<size_t, bool> replaced;
    for (const auto& m : members) {
        std::string nm = m.first; for (char& c : nm) c = (char)std::tolower((unsigned char)c);
        auto it = at.find(nm);
        if (it == at.end()) continue;
        std::error_code ec; u64 sz = (u64)std::filesystem::file_size(m.second, ec); if (ec || sz == 0 || sz > 0x7fffffffull) continue;
        u64 off = place(it->second, sz); replaced[it->second] = true;
        Seg g; g.kind = 1; g.voff = off; g.len = sz; g.host = m.second; g.src = 0; added.push_back(std::move(g));
        n++;
    }
    if (!n) return 0;
    if (new_hdr > hdr) {                                                // members the grown directory now covers move to the end
        for (auto& [nm, p] : at) {
            if (replaced.count(p)) continue;
            u32 off = be32(&mem[p]), sz = be32(&mem[p + 4]);
            if (off >= new_hdr || (u64)off + sz > old_size) continue;
            u64 to = place(p, sz); replaced[p] = true;
            Seg g; g.kind = 2; g.voff = to; g.len = sz; g.src = base + off; added.push_back(std::move(g));
        }
    }
    mem[4] = (u8)end; mem[5] = (u8)(end >> 8); mem[6] = (u8)(end >> 16); mem[7] = (u8)(end >> 24);   // total size (little-endian)
    Seg head; head.kind = 0; head.voff = 0; head.len = mem.size(); head.mem = std::move(mem);
    o.size = (u32)end; o.segs.push_back(std::move(head));
    if (new_hdr < old_size) { Seg rest; rest.kind = 2; rest.voff = new_hdr; rest.len = old_size - new_hdr; rest.src = base + new_hdr; o.segs.push_back(std::move(rest)); }
    for (Seg& g : added) o.segs.push_back(std::move(g));
    place_overlay(f, std::move(o));
    fprintf(stderr, "overlay: %s: %d members (%zu new) from %s\n", f->first.c_str(), n, fresh.size(), dir);
    return n;
}
// Adds every file under dir (mirroring the disc layout) as a replacement. A folder named like an archive on the
// disc (mods/x/DATA/MODELS.BIG/u025a.ssh) replaces single members of that archive. Returns the number of files.
int iso_add_overlay(const char* dir) {
    namespace fs = std::filesystem;
    std::error_code ec; int n = 0;
    if (!fs::is_directory(dir, ec)) return 0;
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> members;       // archive -> (member, host file)
    for (auto it = fs::recursive_directory_iterator(dir, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        std::string rel = fs::relative(it->path(), dir, ec).generic_string();
        auto f = s_files.find(norm(rel.c_str()));
        if (f == s_files.end()) {
            std::string parent = fs::path(rel).parent_path().generic_string();
            if (!parent.empty() && s_files.count(norm(parent.c_str()))) { members[norm(parent.c_str())].push_back({it->path().filename().string(), it->path().string()}); continue; }
            if (rel.find('/') != std::string::npos && rel.find("DATA/") == 0) rlog("iso", "overlay %s: no such file on the disc, ignored", rel.c_str());
            continue;
        }
        u64 sz = (u64)fs::file_size(it->path(), ec); if (ec || sz == 0 || sz > 0x7fffffffull) continue;
        Overlay o; o.size = (u32)sz;
        Seg g; g.kind = 1; g.voff = 0; g.len = sz; g.host = it->path().string(); o.segs.push_back(std::move(g));
        place_overlay(f, std::move(o)); n++;
        fprintf(stderr, "overlay: %s (%llu bytes) from %s\n", rel.c_str(), (unsigned long long)sz, dir);
    }
    for (auto& m : members) { std::sort(m.second.begin(), m.second.end()); n += overlay_big_members(s_files.find(m.first), m.second, dir); }
    return n;
}
// Members of a BIG archive whose contents can change while the game runs (an era pack's uniforms follow the
// dynasty's season). Each gets a slot as large as its largest candidate (any member of the archive as it is on the
// disc); the directory never changes, only which disc member fills the slot (the rest of the slot reads as zeros).
struct BigCand { u64 src; u32 size; std::string host; };              // a disc member (image bytes) or a host file
struct BigSwitch { size_t ovl, seg; std::map<std::string, BigCand> cand; std::string cur; };
static std::map<std::string, BigSwitch> s_switch;          // "models.big/u005a.ssh" -> slot
static std::map<std::string, std::pair<u32, u32>> parse_big_dir(u64 base, u32 size, std::vector<u8>* mem_out, std::map<std::string, size_t>* at_out) {
    std::map<std::string, std::pair<u32, u32>> out; u8 h[16];
    if (size < 16 || !read_bytes_at(base, h, 16) || (std::memcmp(h, "BIGF", 4) && std::memcmp(h, "BIG4", 4))) return out;
    const u32 count = be32(h + 8), hdr = be32(h + 12);
    if (hdr < 16 || hdr > size || hdr > (8u << 20) || count > 100000) return out;
    std::vector<u8> mem(hdr); if (!read_bytes_at(base, mem.data(), hdr)) return out;
    for (size_t p = 16, i = 0; i < count && p + 9 <= hdr; i++) {
        size_t e = p + 8; while (e < hdr && mem[e]) e++;
        std::string nm((const char*)&mem[p + 8], e - p - 8); for (char& c : nm) c = (char)std::tolower((unsigned char)c);
        if (!out.count(nm)) { out[nm] = {be32(&mem[p]), be32(&mem[p + 4])}; if (at_out) (*at_out)[nm] = p; }
        p = e + 1;
    }
    if (mem_out) mem_out->swap(mem);
    return out;
}
// slots: member -> candidate members (all looked up on the disc's own archive). Returns the number of slots made.
int iso_big_switchable(const char* archive, const std::map<std::string, std::vector<std::string>>& slots) {
    auto f = s_files.find(norm(archive));
    if (f == s_files.end() || slots.empty()) return 0;
    const u64 base = (u64)f->second.lba * 2048, obase = (u64)f->second.orig_lba * 2048; const u32 size = f->second.size;
    std::vector<u8> mem; std::map<std::string, size_t> at;
    auto cur = parse_big_dir(base, size, &mem, &at);
    auto orig = parse_big_dir(obase, f->second.orig_size, nullptr, nullptr);
    if (cur.empty() || orig.empty()) return 0;
    const u32 hdr = (u32)mem.size();
    u64 end = std::max<u64>(size, hdr);
    Overlay o; std::vector<std::pair<std::string, BigSwitch>> made;
    for (const auto& [member, cands] : slots) {
        std::string m = member; for (char& c : m) c = (char)std::tolower((unsigned char)c);
        auto it = cur.find(m); if (it == cur.end()) continue;
        BigSwitch sw; u32 mx = it->second.second;
        sw.cand[""] = {base + it->second.first, it->second.second, ""};      // "": as the archive had it (pack overlay included)
        for (const std::string& cn : cands) {
            if (!cn.empty() && cn[0] == '@') {                             // "@path": a file of ours
                std::error_code ec; const u64 sz = (u64)std::filesystem::file_size(cn.substr(1), ec);
                if (ec || !sz || sz > (16u << 20)) continue;
                sw.cand[cn] = {0, (u32)sz, cn.substr(1)}; mx = std::max(mx, (u32)sz); continue;
            }
            std::string n = cn; for (char& c : n) c = (char)std::tolower((unsigned char)c);
            auto ot = orig.find(n); if (ot == orig.end()) continue;
            sw.cand[n] = {obase + ot->second.first, ot->second.second, ""}; mx = std::max(mx, ot->second.second);
        }
        if (sw.cand.size() < 2) continue;
        end = (end + 63) & ~63ull; const u64 off = end; end += mx;
        put_be32(&mem[at[m]], (u32)off); put_be32(&mem[at[m] + 4], mx);
        Seg g; g.kind = 2; g.voff = off; g.len = it->second.second; g.src = base + it->second.first;
        sw.seg = 2 + made.size(); made.push_back({f->first + "/" + m, std::move(sw)}); o.segs.push_back(std::move(g));
    }
    if (made.empty()) return 0;
    mem[4] = (u8)end; mem[5] = (u8)(end >> 8); mem[6] = (u8)(end >> 16); mem[7] = (u8)(end >> 24);
    Seg head; head.kind = 0; head.voff = 0; head.len = mem.size(); head.mem = std::move(mem);
    Seg rest; rest.kind = 2; rest.voff = hdr; rest.len = size > hdr ? size - hdr : 0; rest.src = base + hdr;
    o.segs.insert(o.segs.begin(), std::move(rest)); o.segs.insert(o.segs.begin(), std::move(head));
    o.size = (u32)end;
    const size_t idx = s_over.size();
    place_overlay(f, std::move(o));
    for (auto& [k, sw] : made) { sw.ovl = idx; s_switch[k] = std::move(sw); }
    fprintf(stderr, "overlay: %s: %zu members follow the season\n", f->first.c_str(), made.size());
    return (int)made.size();
}
// Fills the slot of archive/member with a candidate ("" = as the archive had it). False if nothing changed.
bool iso_big_switch(const char* archive, const char* member, const char* cand) {
    std::string k = norm(archive) + "/" + member; size_t sl = k.find('/' , norm(archive).size());
    for (size_t i = sl; i < k.size(); i++) k[i] = (char)std::tolower((unsigned char)k[i]);
    auto it = s_switch.find(k); if (it == s_switch.end()) return false;
    std::string c = cand; if (c.empty() || c[0] != '@') for (char& ch : c) ch = (char)std::tolower((unsigned char)ch);
    auto ct = it->second.cand.find(c); if (ct == it->second.cand.end() || it->second.cur == c) return false;
    Seg& g = s_over[it->second.ovl].segs[it->second.seg];
    std::lock_guard<std::recursive_mutex> lk(s_seg_mx);
    if (ct->second.host.empty()) { g.kind = 2; g.src = ct->second.src; g.host.clear(); }
    else { g.kind = 1; g.src = 0; g.host = ct->second.host; }
    g.len = ct->second.size; it->second.cur = c;
    return true;
}
// Whole files whose contents can change while the game runs (an era pack's ballparks follow the dynasty's season):
// the file becomes as large as its largest candidate (other files of the disc, as the disc has them, or "=" for its
// own original); only which one fills it changes (zeros after it). The directory record keeps that size.
struct FileSwitch { size_t ovl; std::map<std::string, std::pair<u64, u32>> cand; std::string cur; };
static std::map<std::string, FileSwitch> s_fswitch;
std::vector<std::string> iso_list(const char* prefix) {             // disc paths starting with prefix, sorted
    std::vector<std::string> out; const std::string p = norm(prefix);
    for (auto it = s_files.lower_bound(p); it != s_files.end() && it->first.compare(0, p.size(), p) == 0; ++it) out.push_back(it->first);
    return out;
}
bool iso_file_switchable(const char* path, const std::vector<std::string>& cands) {
    auto f = s_files.find(norm(path));
    if (f == s_files.end()) return false;
    FileSwitch sw; u32 mx = f->second.size;
    sw.cand[""] = {(u64)f->second.lba * 2048, f->second.size};
    sw.cand["="] = {(u64)f->second.orig_lba * 2048, f->second.orig_size}; mx = std::max(mx, f->second.orig_size);
    for (const std::string& c : cands) {
        auto g = s_files.find(norm(c.c_str())); if (g == s_files.end()) continue;
        sw.cand[g->first] = {(u64)g->second.orig_lba * 2048, g->second.orig_size}; mx = std::max(mx, g->second.orig_size);
    }
    Overlay o; o.size = mx;
    Seg g; g.kind = 2; g.voff = 0; g.len = f->second.size; g.src = (u64)f->second.lba * 2048; o.segs.push_back(std::move(g));
    sw.ovl = s_over.size();
    place_overlay(f, std::move(o));
    s_fswitch[f->first] = std::move(sw);
    return true;
}
bool iso_file_switch(const char* path, const char* cand) {
    auto it = s_fswitch.find(norm(path)); if (it == s_fswitch.end()) return false;
    std::string c = cand[0] && cand[0] != '=' ? norm(cand) : std::string(cand);
    auto ct = it->second.cand.find(c); if (ct == it->second.cand.end() || it->second.cur == c) return false;
    Seg& g = s_over[it->second.ovl].segs[0];
    std::lock_guard<std::recursive_mutex> lk(s_seg_mx);
    g.src = ct->second.first; g.len = ct->second.second; it->second.cur = c;
    return true;
}
// One replacement from memory (custom music, patched string tables). path = the disc path.
bool iso_add_overlay_data(const char* path, std::vector<u8>&& data, const char* from) {
    auto f = s_files.find(norm(path));
    if (f == s_files.end() || data.empty()) return false;
    Overlay o; o.size = (u32)data.size();
    Seg g; g.kind = 0; g.voff = 0; g.len = data.size(); g.mem = std::move(data); o.segs.push_back(std::move(g));
    fprintf(stderr, "overlay: %s (%u bytes) from %s\n", path, o.size, from ? from : "memory");
    place_overlay(f, std::move(o));
    return true;
}
// The file as the game will see it (the disc's, or the overlay that replaces it).
bool iso_file_bytes(const char* path, std::vector<u8>& out) {
    u32 lba, size;
    if (iso_find(path, &lba, &size) < 0) return false;
    std::vector<u8> buf(((size_t)size + 2047) & ~(size_t)2047);
    if (!buf.empty() && !iso_read_sectors(lba, (u32)(buf.size() / 2048), buf.data())) return false;
    buf.resize(size); out.swap(buf);
    return true;
}
bool iso_is_open() { return s_iso != nullptr; }
size_t iso_file_count() { return s_files.size() + s_dirs.size(); }

static char s_last_found[96]; std::string iso_last_file() { char t[96]; std::memcpy(t, s_last_found, 96); t[95] = 0; return t; }      // (for the log: what the game has opened last)
int iso_find(const char* path, u32* lba, u32* size) {
    auto it = s_files.find(norm(path));
    if (it == s_files.end()) return -1;
    snprintf(s_last_found, sizeof s_last_found, "%s", it->first.c_str());
    *lba = it->second.lba; *size = it->second.size;
    return 0;
}

void iso_close() {
    s_iso = nullptr; s_files.clear(); s_dirs.clear(); s_over.clear(); s_over_next = 0; s_over_lo = s_over_first = 0xffffffff;
    std::lock_guard<std::mutex> lk(s_blk_mx); s_blk.clear(); s_src.clear(); s_src_of.clear(); s_src_path.clear(); s_src_used.clear(); s_blk_want.clear(); s_warm.clear();
}

// Launcher: checks that path is the user's MVP 07 NCAA Baseball disc (USA, SLUS-21582) and, if elf_out is set,
// copies the game program out of it. Returns "" when the disc is good, otherwise a message for the user.
u32 crc32_buf(const u8* p, size_t n) {
    static u32 t[256]; static bool init = false;
    if (!init) { for (u32 i = 0; i < 256; i++) { u32 c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1; t[i] = c; } init = true; }
    u32 c = 0xffffffffu; for (size_t i = 0; i < n; i++) c = t[(c ^ p[i]) & 255] ^ (c >> 8); return c ^ 0xffffffffu;
}
// The one disc the recompiled code was made from: MVP 07 NCAA Baseball, USA (NTSC-U), SLUS-21582, program SLUS_215.82
extern const u32 kElfSize = 8883572, kElfCrc = 0x0ed6a0be;
std::string iso_format_problem(const char* path) {      // what people often have instead of a disc image ("" = may be one)
    HostFile f; if (!f.open(path)) return ""; u8 h[300] = {}; f.at(0, h, sizeof h); auto is = [&](const char* m, size_t n, size_t at = 0) { return !std::memcmp(h + at, m, n); };
    if (is("PK\3\4", 4) || is("7z\xbc\xaf\x27\x1c", 6) || is("Rar!", 4) || is("\x1f\x8b", 2) || is("\xfd" "7zXZ", 5) || is("BZh", 3) || is("ustar", 5, 257)) return "This is an archive, not a disc image. Unpack it first, then choose the .iso or .chd inside.";
    if (is("MZ", 2) || is("\x7f" "ELF", 4)) return "This is a program, not a disc image. Choose the .iso or .chd of your MVP 07 NCAA Baseball disc.";
    std::string x = path; const size_t d = x.find_last_of('.'); x = d == std::string::npos ? "" : x.substr(d + 1); for (char& c : x) c = (char)std::tolower((unsigned char)c);
    if (x == "cue" || x == "mds" || x == "ccd" || x == "m3u") return "This file only describes a disc image. Choose the .iso or .chd itself.";
    return "";
}
// The files of the original disc: how many, and a number made of their names and sizes. A copy of the disc has exactly these.
static const size_t kDiscFiles = 386; static const u32 kDiscList = 0xae310bcb;
static u32 disc_list() { std::string t; for (auto& f : s_files) t += f.first + " " + std::to_string(f.second.size) + "\n"; return crc32_buf((const u8*)t.data(), t.size()); }
int g_disc_problem = 0;                                  // of the last check: 0 none, 1 the file can't be read or isn't there, 2 it is not the disc the game needs, 3 the disc but damaged or incomplete, 4 the disc but changed, 5 the game folder can't be written to
static std::string check_disc(const char* path, const char* elf_out) {
    static const char* const WANT = "Only MVP 07 NCAA Baseball for the PlayStation 2, USA version (SLUS-21582), works."; auto mb = [](u64 b) { return std::to_string((b + (1u << 19)) >> 20) + " MB"; };
    g_disc_problem = 1; { std::error_code ec; if (!std::filesystem::exists(path, ec)) return "This file isn't there any more. Was it moved, or is its drive not connected?"; }
    g_disc_problem = 2; if (const std::string e = iso_format_problem(path); !e.empty()) return e;
    if (!iso_open(path)) {
        if (!s_open_why.empty()) { g_disc_problem = s_open_why.find("CHD") != std::string::npos || s_open_why.find("CSO") != std::string::npos || s_open_why.find("ZSO") != std::string::npos ? 3 : 1; return s_open_why; }
        std::string w; auto d = image_open(path, w); u8 b[2048] = {}; const bool some = d && d->at(16 * 2048, b, 2048) == 2048; if (d && d->bytes > (64u << 20) && some && std::all_of(b, b + 2048, [](u8 c) { return !c; })) { g_disc_problem = 3; return "This disc image has nothing at its beginning: the copy or the download was never finished. Make it again."; }
        if (d) { static const u8 sync[12] = {0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0}; d->at(0, b, 12); if (!std::memcmp(b, sync, 12)) return std::string("This is the image of a CD. MVP 07 NCAA Baseball came on a DVD. ") + WANT; }
        return "This file is not a PlayStation 2 disc image. Choose the .iso or .chd you made from your MVP 07 NCAA Baseball disc.";
    }
    u32 lba = 0, size = 0; if (iso_find("SYSTEM.CNF", &lba, &size) < 0 || size > 65536) return std::string("This is not a PlayStation 2 game disc. ") + WANT;
    {
        std::vector<u8> cnf(((size + 2047) & ~2047u) + 1, 0); if (!iso_read_sectors(lba, (size + 2047) / 2048, cnf.data())) { g_disc_problem = 3; return "This disc image can't be read at its beginning, so it is damaged. Make it again from your disc."; } cnf[size] = 0;
        const std::string c((const char*)cnf.data());
        if (c.find("SLUS_215.82") == std::string::npos) {
            const size_t b = c.find("cdrom0:"); std::string id; if (b != std::string::npos) for (size_t i = b + 7; i < c.size() && c[i] != ';' && (unsigned char)c[i] > 32; i++) if (std::isalnum((unsigned char)c[i])) { id += c[i]; if (id.size() == 4) id += '-'; } if (id.size() < 9 || id.size() > 12) id = "unknown number";
            if (id.rfind("SLES", 0) == 0 || id.rfind("SCES", 0) == 0) return "This is a European (PAL) disc (" + id + "). " + WANT;
            if (id.rfind("SLPM", 0) == 0 || id.rfind("SLPS", 0) == 0 || id.rfind("SCPS", 0) == 0 || id.rfind("SLKA", 0) == 0 || id.rfind("SCAJ", 0) == 0) return "This is a Japanese or Asian disc (" + id + "). " + WANT;
            return "This is a different game (" + id + "). " + WANT;
        }
    }
    static const char* const MOD = "This ISO has a mod on it. Choose the original, unmodded MVP 07 NCAA Baseball ISO. You don't need the College Baseball 27 ISO: the mod is already in this game and gets added for you.";
    const u64 end = (u64)[] { u32 e = 0; for (auto& f : s_files) e = std::max(e, f.second.lba + (f.second.size + 2047) / 2048); return e; }() * 2048;
    if (s_iso->bytes < end) { g_disc_problem = 3; return "This disc image is incomplete: it has " + mb(s_iso->bytes) + ", and the disc has " + mb(std::max(end, image_promised(*s_iso))) + ". The copy or the download stopped too early. Make it again."; }
    for (const char* n : {"D1.ELF", "D2.ELF", "PS2DI2.BIN"}) if (s_files.count(n)) { g_disc_problem = 4; return MOD; }
    if (iso_find("SLUS_215.82", &lba, &size) < 0 || iso_find("DATA/DATABASE/DATABASE.BIG", &lba, &size) < 0) { g_disc_problem = 3; return "Files of the game are missing from this disc image. Make it again from your disc."; }
    iso_find("SLUS_215.82", &lba, &size); std::vector<u8> elf((size + 2047) & ~2047u);
    if (elf.empty() || elf.size() > (64u << 20) || !iso_read_sectors(lba, (u32)elf.size() / 2048, elf.data()) || std::memcmp(elf.data(), "\x7f" "ELF", 4)) { g_disc_problem = 3; return "The game's program can't be read from this disc image, so it is damaged. Make it again from your disc."; }
    const bool listed = s_files.size() == kDiscFiles && disc_list() == kDiscList;
    if (size != kElfSize || crc32_buf(elf.data(), size) != kElfCrc) { g_disc_problem = listed ? 3 : 4; return listed ? "The game's program on this disc image is not the original one: the image is damaged, or it was changed. Make a new one from your disc." : MOD; }
    if (!listed) { g_disc_problem = 4; return s_files.size() < kDiscFiles ? "Files of the game are missing from this disc image. Choose a full copy of your original disc." : MOD; }
    if (elf_out) {
        g_disc_problem = 5; std::error_code ec; const std::filesystem::path to(elf_out); if (to.has_parent_path()) std::filesystem::create_directories(to.parent_path(), ec);
        const std::string part = std::string(elf_out) + ".part"; FILE* f = fopen(part.c_str(), "wb"); const bool ok = f && fwrite(elf.data(), 1, size, f) == size; if (f && fclose(f) == 0 && ok) std::filesystem::rename(part, to, ec); else ec = std::make_error_code(std::errc::io_error);
        if (ec) { std::error_code e2; std::filesystem::remove(part, e2); return "The game folder can't be written to (" + std::string(elf_out) + "). Is the drive full or write-protected?"; }
    }
    g_disc_problem = 0; return "";
}
std::string iso_check_game(const char* path, const char* elf_out) { if (s_iso) return "internal error: a disc is already open"; const std::string e = check_disc(path, elf_out); iso_close(); return e; }
// MVP_ISOTEST: every file as the game sees it, in large and in small pieces, and the disc's own ones against the plain file
int iso_selftest() {
    int bad = 0, n = 0; u32 seed = 1; auto rnd = [&](u32 m) { seed = seed * 1103515245u + 12345u; return (seed >> 8) % m; };
    for (auto& f : s_files) {
        const u32 sec = std::min<u32>((f.second.size + 2047) / 2048, 16384); if (!sec) continue; std::vector<u8> a((size_t)sec * 2048), b(a.size()); n++;
        if (!iso_read_sectors(f.second.lba, sec, a.data())) { fprintf(stderr, "[isotest] %s: no\n", f.first.c_str()); bad++; continue; }
        for (u32 i = 0; i < sec;) { const u32 k = std::min(sec - i, 1 + rnd(rnd(4) ? 9 : 200)); iso_read_sectors(f.second.lba + i, k, &b[(size_t)i * 2048]); i += k; }
        if (a != b) { fprintf(stderr, "[isotest] %s: pieces differ\n", f.first.c_str()); bad++; }
        if (f.second.lba == f.second.orig_lba) { if (s_iso->at((u64)f.second.lba * 2048, b.data(), b.size()) != b.size() || a != b) { fprintf(stderr, "[isotest] %s: not as on the disc\n", f.first.c_str()); bad++; } }
        else if (f.second.size < (64u << 20)) for (Overlay& o : s_over) if (o.lba == f.second.lba && o.rec_lba) for (Seg& g : o.segs) if (g.kind == 1) {      // what came from this computer, byte for byte
            std::vector<u8> h(g.len); FILE* p = fopen(g.host.c_str(), "rb"); if (!p) { bad++; continue; } fseek(p, (long)g.src, SEEK_SET); const bool ok = fread(h.data(), 1, h.size(), p) == h.size(); fclose(p);
            if (!ok || g.voff + g.len <= a.size() && std::memcmp(h.data(), &a[g.voff], h.size())) { fprintf(stderr, "[isotest] %s: %s differs\n", f.first.c_str(), g.host.c_str()); bad++; }
        }
    }
    fprintf(stderr, "[isotest] %d files, %d bad\n", n, bad); return bad;
}
