// Disc images: see image.h
#include "image.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <mutex>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
extern "C" {
#include "libchdr/chd.h"
#include "libchdr/coretypes.h"
#define MINIZ_NO_DEFLATE_APIS
#define MINIZ_NO_ARCHIVE_APIS
#define MINIZ_NO_STDIO
#define MINIZ_NO_TIME
#include "miniz.h"
}

// ---------------------------------------------------------------- files
#if defined(_WIN32)
HostFile::~HostFile() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
bool HostFile::open(const std::string& p) {
    h = CreateFileW(std::filesystem::path(p).wstring().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS, nullptr); if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER n; size = GetFileSizeEx(h, &n) ? (u64)n.QuadPart : 0; return true;
}
size_t HostFile::at(u64 off, u8* d, size_t n) const {
    size_t got = 0; while (got < n) { OVERLAPPED o = {}; o.Offset = (DWORD)(off + got); o.OffsetHigh = (DWORD)((off + got) >> 32); DWORD r = 0; if (!ReadFile(h, d + got, (DWORD)std::min<size_t>(n - got, 1u << 24), &r, &o) || !r) break; got += r; } return got;
}
#else
HostFile::~HostFile() { if (fd >= 0) ::close(fd); }
bool HostFile::open(const std::string& p) { fd = ::open(p.c_str(), O_RDONLY | O_CLOEXEC); if (fd < 0) return false; struct stat s; if (fstat(fd, &s) || !S_ISREG(s.st_mode)) { ::close(fd); fd = -1; return false; } size = (u64)s.st_size; return true; }
size_t HostFile::at(u64 off, u8* d, size_t n) const { size_t got = 0; while (got < n) { const ssize_t r = pread(fd, d + got, n - got, (off_t)(off + got)); if (r <= 0) break; got += (size_t)r; } return got; }
#endif

// ---------------------------------------------------------------- .iso
struct PlainImage : DiscImage {
    HostFile f;
    size_t at(u64 off, u8* d, size_t n) override { return f.at(off, d, n); }
};

// ---------------------------------------------------------------- .chd
// What is read comes in hunks (2 or 4 KB, up to 64). libchdr keeps one place in the file and one set of decoders for each opened image, so there are a few of them:
// whoever finds the first one busy takes the next, and the game never waits for what is read ahead.
struct ChdFile { std::shared_ptr<HostFile> f; u64 pos = 0; };
static const core_file_callbacks kChdFile = {
    [](void* a) -> uint64_t { return ((ChdFile*)a)->f->size; },
    [](void* to, size_t s, size_t n, void* a) -> size_t { ChdFile& c = *(ChdFile*)a; if (!s || !n) return 0; const size_t r = c.f->at(c.pos, (u8*)to, s * n); c.pos += r; return r / s; },
    [](void* a) -> int { delete (ChdFile*)a; return 0; },
    [](void* a, int64_t off, int from) -> int { ChdFile& c = *(ChdFile*)a; const int64_t p = (from == SEEK_SET ? 0 : from == SEEK_CUR ? (int64_t)c.pos : (int64_t)c.f->size) + off; if (p < 0) return -1; c.pos = (u64)p; return 0; } };
struct ChdImage : DiscImage {
    static const int READERS = 3;
    struct Reader { std::mutex mx; chd_file* c = nullptr; std::vector<u8> hunk; u32 have = ~0u; bool bad = false; } r[READERS];
    std::shared_ptr<HostFile> f; u32 hunk = 0, hunks = 0, unit = 2048, skip = 0; std::atomic<unsigned> turn{0};      // unit, skip: a disc kept as a CD has 2448 bytes for each sector, and what counts begins somewhere in them
    ~ChdImage() override { for (Reader& q : r) if (q.c) chd_close(q.c); }
    chd_error open_one(Reader& q) {
        ChdFile* a = new ChdFile{f, 0}; const chd_error e = chd_open_core_file_callbacks(&kChdFile, a, CHD_OPEN_READ, nullptr, &q.c);
        if (e != CHDERR_NONE) q.c = nullptr; return e;           // (it has closed the file)
    }
    bool get(Reader& q, u32 k) { if (q.have == k) return true; q.have = ~0u; if (k >= hunks || chd_read(q.c, k, q.hunk.data()) != CHDERR_NONE) return false; q.have = k; return true; }
    size_t from(Reader& q, u64 off, u8* d, size_t n) {
        if (off >= bytes) return 0; n = (size_t)std::min<u64>(n, bytes - off); size_t done = 0;
        if (unit == 2048 && !skip) while (done < n) {
            const u32 k = (u32)((off + done) / hunk), in = (u32)((off + done) % hunk); const size_t c = std::min<size_t>(n - done, hunk - in);
            if (c == hunk && q.have != k) { if (k >= hunks || chd_read(q.c, k, d + done) != CHDERR_NONE) return done; } else { if (!get(q, k)) return done; std::memcpy(d + done, &q.hunk[in], c); }
            done += c;
        } else { const u32 per = hunk / unit; while (done < n) {
            const u64 s = (off + done) / 2048; const u32 in = (u32)((off + done) % 2048); const size_t c = std::min<size_t>(n - done, 2048 - in); if (!get(q, (u32)(s / per))) return done;
            std::memcpy(d + done, &q.hunk[(size_t)(s % per) * unit + skip + in], c); done += c; } }
        return done;
    }
    size_t at(u64 off, u8* d, size_t n) override {
        for (int i = 0; i < READERS; i++) {
            Reader& q = r[i]; std::unique_lock<std::mutex> lk(q.mx, std::try_to_lock); if (!lk.owns_lock()) continue;
            if (!q.c) { if (q.bad || open_one(q) != CHDERR_NONE) { q.bad = true; continue; } q.hunk.resize(hunk); } return from(q, off, d, n);
        }
        std::lock_guard<std::mutex> lk(r[0].mx); return from(r[0], off, d, n);
    }
};
static std::shared_ptr<DiscImage> chd_image(const std::shared_ptr<HostFile>& f, std::string& why) {
    auto m = std::make_shared<ChdImage>(); m->f = f; m->kind = "CHD"; m->packed = true; const chd_error e = m->open_one(m->r[0]);
    if (e == CHDERR_REQUIRES_PARENT || e == CHDERR_INVALID_PARENT) { why = "This CHD only holds the differences to another one, so it can't be read by itself. Make a full one: chdman createdvd -i game.iso -o game.chd."; return nullptr; }
    if (e == CHDERR_UNSUPPORTED_VERSION || e == CHDERR_UNSUPPORTED_FORMAT || e == CHDERR_CODEC_ERROR || e == CHDERR_NOT_SUPPORTED) { why = "This CHD was made with a compression the game can't read. Make it again with a current chdman: chdman createdvd -i game.iso -o game.chd."; return nullptr; }
    if (e == CHDERR_OUT_OF_MEMORY) { why = "There is not enough free memory to open this CHD."; return nullptr; }
    if (e != CHDERR_NONE) { why = "This CHD is damaged or incomplete, so it can't be opened. Copy it again, or make a new one from your disc."; return nullptr; }
    const chd_header& h = *chd_get_header(m->r[0].c); m->hunk = h.hunkbytes; m->hunks = h.totalhunks; m->bytes = h.logicalbytes; m->r[0].hunk.resize(h.hunkbytes);
    if (h.unitbytes == 2448 || h.unitbytes == 2352) {            // a DVD that somebody made with "createcd"
        char t[256] = {}, type[32] = {}; u32 len = 0; int n = 0, frames = 0; m->unit = h.unitbytes;
        if (chd_get_metadata(m->r[0].c, CDROM_TRACK_METADATA2_TAG, 0, t, sizeof t - 1, &len, nullptr, nullptr) != CHDERR_NONE && chd_get_metadata(m->r[0].c, CDROM_TRACK_METADATA_TAG, 0, t, sizeof t - 1, &len, nullptr, nullptr) != CHDERR_NONE) t[0] = 0;
        if (std::sscanf(t, "TRACK:%d TYPE:%31s SUBTYPE:%*s FRAMES:%d", &n, type, &frames) < 3 || frames < 17) { why = "This CHD is not one of a DVD. Make it again from your disc's .iso: chdman createdvd -i game.iso -o game.chd."; return nullptr; }
        const std::string y = type; m->skip = y == "MODE1_RAW" ? 16 : y == "MODE2_RAW" ? 24 : y == "MODE2_FORM_MIX" || y == "MODE2" ? 8 : 0; m->bytes = std::min<u64>((u64)frames, (u64)m->hunks * (m->hunk / m->unit)) * 2048;
    } else m->bytes = std::min<u64>(m->bytes, (u64)m->hunks * m->hunk);
    if (!m->hunk || !m->hunks || m->hunk > (16u << 20) || m->bytes < 17 * 2048) { why = "There is no disc in this CHD."; return nullptr; }
    return m;
}

// ---------------------------------------------------------------- .cso and .zso: blocks of 2 KB (or more), each packed for itself (deflate, LZ4), and a list of where they begin
static bool lz4_block(const u8* s, size_t n, u8* d, size_t want) {
    const u8* const e = s + n; u8* o = d; u8* const oe = d + want;
    while (s < e) {
        const u8 t = *s++; size_t l = t >> 4; if (l == 15) { u8 b; do { if (s >= e) return false; l += b = *s++; } while (b == 255); }
        l = std::min<size_t>(l, (size_t)(oe - o)); if (l > (size_t)(e - s)) return false; std::memcpy(o, s, l); o += l; s += l; if (o == oe) return true; if (e - s < 2) return false;
        const size_t back = s[0] | s[1] << 8; s += 2; size_t m = (t & 15) + 4; if ((t & 15) == 15) { u8 b; do { if (s >= e) return false; m += b = *s++; } while (b == 255); }
        if (!back || back > (size_t)(o - d)) return false; m = std::min<size_t>(m, (size_t)(oe - o)); for (size_t i = 0; i < m; i++, o++) *o = o[-(ptrdiff_t)back]; if (o == oe) return true;
    }
    return o == oe;
}
struct CsoImage : DiscImage {
    std::shared_ptr<HostFile> f; u32 block = 2048; int shift = 0, version = 1; bool zso = false; std::vector<u32> list;
    size_t at(u64 off, u8* d, size_t n) override {
        if (off >= bytes || !n) return 0; n = (size_t)std::min<u64>(n, bytes - off); size_t done = 0; std::vector<u8> in, one(block); tinfl_decompressor z;
        while (done < n) {                                      // as many blocks as fit into a megabyte at a time
            const u64 k0 = (off + done) / block; u64 k1 = std::min<u64>(list.size() - 1, (off + n + block - 1) / block); const u64 p0 = place(k0); while (k1 > k0 + 1 && place(k1) - p0 > (1u << 20)) k1 = k0 + std::max<u64>(1, (k1 - k0) / 2);
            const u64 p1 = place(k1); if (p1 < p0 || p1 - p0 > (4u << 20)) return done; in.resize((size_t)(p1 - p0)); const size_t got = f->at(p0, in.data(), in.size()); if (got < in.size() && p0 + got < f->size) return done;
            for (u64 k = k0; k < k1; k++) {
                const u64 a = place(k) - p0, b = place(k + 1) - p0; const size_t want = (size_t)std::min<u64>(block, bytes - k * block), len = (size_t)(std::min<u64>(b, got) - std::min<u64>(a, got)); const bool top = list[(size_t)k] >> 31; const u8* s = in.data() + a; bool ok;
                if (version < 2 ? top : len >= block) { ok = len >= want; if (ok) std::memcpy(one.data(), s, want); }
                else if (zso || (version >= 2 && top)) ok = lz4_block(s, len, one.data(), want);
                else { tinfl_init(&z); size_t i = len, o = block; const tinfl_status r = tinfl_decompress(&z, s, &i, one.data(), one.data(), &o, TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF); ok = (r == TINFL_STATUS_DONE || r == TINFL_STATUS_HAS_MORE_OUTPUT || o == want) && o >= want; }
                if (!ok) return done; const size_t from = (size_t)(off + done - k * block), c = std::min(n - done, want - from); std::memcpy(d + done, &one[from], c); done += c; if (done >= n) break;
            }
        }
        return done;
    }
    u64 place(u64 k) const { return (u64)(list[(size_t)k] & 0x7fffffffu) << shift; }
};
static std::shared_ptr<DiscImage> cso_image(const std::shared_ptr<HostFile>& f, const u8* h, std::string& why) {
    auto m = std::make_shared<CsoImage>(); m->f = f; m->zso = h[0] == 'Z'; m->kind = m->zso ? "ZSO" : "CSO"; m->packed = true; u32 head; std::memcpy(&head, h + 4, 4); std::memcpy(&m->bytes, h + 8, 8); std::memcpy(&m->block, h + 16, 4); m->version = h[20]; m->shift = h[21]; if (m->version != 2) head = 24;
    const std::string bad = std::string("This ") + m->kind + " is damaged or incomplete, so it can't be opened. Copy it again, or make a new one from your disc.";
    if (m->block < 512 || m->block > (1u << 20) || m->shift > 16 || !m->bytes || m->bytes > (64ull << 30) || head < 24 || head > 4096) { why = bad; return nullptr; }
    m->list.resize((size_t)((m->bytes + m->block - 1) / m->block) + 1); if (f->at(head, (u8*)m->list.data(), m->list.size() * 4) != m->list.size() * 4) { why = bad; return nullptr; }
    for (size_t k = 1; k < m->list.size(); k++) if ((m->list[k] & 0x7fffffffu) < (m->list[k - 1] & 0x7fffffffu)) { why = bad; return nullptr; }
    if (m->place(m->list.size() - 1) > f->size + (1u << m->shift)) { why = std::string("This ") + m->kind + " is incomplete: the end of the file is missing. Copy it again, or make a new one from your disc."; return nullptr; }
    return m;
}

// ----------------------------------------------------------------
std::shared_ptr<DiscImage> image_open(const std::string& path, std::string& why) {
    why.clear(); std::error_code ec; const std::filesystem::path p(path); auto f = std::make_shared<HostFile>();
    if (std::filesystem::is_directory(p, ec)) { why = "This is a folder. Choose the disc image itself (.iso or .chd)."; return nullptr; }
    if (!std::filesystem::exists(p, ec)) { why = "This file isn't there any more. Was it moved, or is its drive not connected?"; return nullptr; }
    if (!f->open(path)) { why = "This file can't be opened. Another program may be using it, or you don't have permission to read it."; return nullptr; }
    u8 h[24] = {}; if (f->size < 24 || f->at(0, h, 24) != 24) { why = f->size && f->size < 24 ? "This file is far too small to be a disc image." : f->size ? "This file can't be read. Is the drive still connected, and has the file been downloaded to this PC?" : "This file is empty."; return nullptr; }
    std::shared_ptr<DiscImage> m; if (!std::memcmp(h, "MComprHD", 8)) m = chd_image(f, why); else if (!std::memcmp(h, "CISO", 4) || !std::memcmp(h, "ZISO", 4)) m = cso_image(f, h, why);
    else { auto i = std::make_shared<PlainImage>(); i->f.open(path); i->bytes = i->f.size; m = i; }
    if (m) m->path = path; return m;
}
u64 image_promised(DiscImage& d) { u8 v[2048]; if (d.at(16 * 2048, v, 2048) != 2048 || std::memcmp(v + 1, "CD001", 5)) return 0; u32 n; std::memcpy(&n, v + 80, 4); return (u64)n * 2048; }
