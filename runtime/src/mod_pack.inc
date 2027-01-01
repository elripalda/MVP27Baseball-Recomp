// The mod as a part of the release (mods/mvp27.pack): what "Add Mod From Disc" makes, written down as differences to the player's own disc. The pack holds nothing of the original game: where the mod has the same
// bytes as the original it only says where on the disc they are. The launcher puts the folders mods/mvp27, -d2, -d3 together from it as soon as the player has chosen his disc.
//   "MVP27PK1", u32 files, u64 its number; for each file: u16 length + name ("1/DATA/..", the division first), u8 what it is made from (1 the disc's file of that name, 2 division I's, 4 also the whole disc, wherever it is: tools/release/pack_more.cpp; a place is then written times two, plus one if it is a place on the disc; 8 it has packed members, see below), u64 size, u32 crc, u64 length of
//   what follows: again and again a length and a place to copy from, then a length and so many new bytes
//   With 8 (tools/release/open_pack.cpp) the file's members that somebody has packed again come first, because what is in them is partly the original's: how many; for each of them how many members of the disc it is made
//   from (times two, plus one if the plain packer has packed it) and their names (u16 length + "archive|member"), its size, u32 crc, the length of the differences and these. They are packed here again (refbest.h), byte for byte as the mod has them, and lie one after the other;
//   a place is written times four, plus 0 the bases, 1 the disc, 2 these members
//   "MVP27PK2" (what a release has, made by tools/release/shrink_pack.py): u32 files, u64 its number, u64 how much room the folders need; the rest is the same, as one zstd stream
#include "paths.h"
#include "zstd.h"
#include "pack_bits.h"
#include "refbest.h"
static const char* const kPack = "mods/mvp27.pack"; static const char kPackSign[9] = "MVP27PK1", kPackSign2[9] = "MVP27PK2";
struct PackIn {                                              // reads either of them from its first file on
    FILE* f; ZSTD_DStream* z = nullptr; std::vector<u8> in, few; size_t few_at = 0; ZSTD_inBuffer b{}; u64 took = 20; bool end = false;
    PackIn(FILE* f_, bool packed) : f(f_) { if (packed) { z = ZSTD_createDStream(); ZSTD_initDStream(z); in.resize(1 << 18); took = 28; } }
    ~PackIn() { if (z) ZSTD_freeDStream(z); }
    bool read(void* to, size_t n) {
        if (!z) { took += n; return fread(to, 1, n, f) == n; } u8* t = (u8*)to;
        while (n) {                                         // (single numbers come from a small store)
            if (few_at < few.size()) { const size_t k = std::min(n, few.size() - few_at); std::memcpy(t, &few[few_at], k); few_at += k; t += k; n -= k; continue; }
            if (n >= 32768) return more(t, n) == n; few.resize(65536); few_at = 0; few.resize(more(few.data(), few.size())); if (few.empty()) return false;
        }
        return true;
    }
    size_t more(u8* to, size_t n) {                         // how many bytes there still were
        ZSTD_outBuffer o{to, n, 0};
        while (o.pos < o.size) {
            if (b.pos == b.size && !end) { b = {in.data(), fread(in.data(), 1, in.size(), f), 0}; took += b.size; end = !b.size; }
            const size_t was = o.pos, r = ZSTD_decompressStream(z, &o, &b); if (ZSTD_isError(r)) return 0; if (end && o.pos == was) break;
        }
        return o.pos;
    }
};
static bool base_of(Disc& orig, int division, const std::string& name, const std::string& first, int what, std::vector<u8>& base) {
    base.clear(); std::vector<u8> v; if (what & 1) { if (!orig.get(name == "program.elf" ? std::string(kProgram) : name, base)) return false; } if (what & 2) { (void)division; if (!read_file(first + "/" + name, v)) return false; base.insert(base.end(), v.begin(), v.end()); } return true;
}
struct Members {                                             // members of the disc's archives, without reading the archives whole
    Disc& orig; std::map<std::string, std::map<std::string, std::pair<u32, u32>>> of; explicit Members(Disc& o) : orig(o) {}
    const std::map<std::string, std::pair<u32, u32>>& list(const std::string& a) {
        const auto i = of.find(a); if (i != of.end()) return i->second; auto& m = of[a]; const auto f = orig.files.find(a); if (f == orig.files.end()) return m; const u64 at = (u64)f->second.lba * 2048; u8 h[16]; if (f->second.size < 16 || !orig.read(at, h, 16) || (std::memcmp(h, "BIGF", 4) && std::memcmp(h, "BIG4", 4))) return m;
        const u32 n = be32(h + 8), hd = std::min(be32(h + 12) + 16, f->second.size); if (hd > (8u << 20)) return m; std::vector<u8> d(hd); if (!orig.read(at, d.data(), hd)) return m;
        for (size_t p = 16, k = 0; k < n && p + 9 <= hd; k++) { const u32 o = be32(&d[p]), s = be32(&d[p + 4]); size_t e = p + 8; while (e < hd && d[e]) e++; if ((u64)o + s <= f->second.size) m.emplace(low(std::string((const char*)&d[p + 8], e - p - 8)), std::make_pair(o, s)); p = e + 1; } return m;
    }
    bool get(const std::string& name, std::vector<u8>& out) {
        const size_t b = name.find('|'); if (b == std::string::npos) return orig.get(name, out); const std::string a = name.substr(0, b); const auto& m = list(a); const auto i = m.find(name.substr(b + 1)); if (i == m.end()) return false;
        out.resize(i->second.second); if (!orig.read((u64)orig.files[a].lba * 2048 + i->second.first, out.data(), out.size())) return false; art_unpack(out); return true;
    }
};
static u64 pack_number(FILE* f, u32* files = nullptr) { char s[20]; if (fseek(f, 0, SEEK_SET) || fread(s, 1, 20, f) != 20 || (std::memcmp(s, kPackSign, 8) && std::memcmp(s, kPackSign2, 8))) return 0; if (files) *files = le32((const u8*)s + 8); return (u64)le32((const u8*)s + 12) | (u64)le32((const u8*)s + 16) << 32; }
// Made here, for a release: --make-mod-pack <the original disc> from the folders as they are
std::string modiso_make_pack(const std::string& disc) {
    if (const ModIsoInfo m = modiso_state(); !m.installed || !m.problem.empty()) return "The folders of the mod are not complete, so no pack is made: " + m.problem;
    Disc orig; if (!orig.open(disc)) return "The disc could not be read."; std::error_code ec; FILE* o = fopen(kPack, "wb"); if (!o) return "Could not write the pack."; u32 n = 0; u64 number = 0xcbf29ce484222325ull, all = 0, kept = 0; u8 head[20] = {}; fwrite(head, 1, 20, o);
    auto put = [&](const void* p, size_t c) { fwrite(p, 1, c, o); }; std::vector<u8> f, base;
    for (int d = 1; d <= 3; d++) {
        const std::string dir = dir_of(d); if (!fs::exists(dir, ec)) break; std::vector<std::string> names; for (auto& e : fs::recursive_directory_iterator(dir, ec)) if (e.is_regular_file()) { const std::string q = fs::relative(e.path(), dir, ec).generic_string(); if ((q.compare(0, 9, "textures/") || (!q.compare(0, 15, "textures/teams/") && q.compare(q.size() - 4, 4, ".txt") == 0)) && q != "pack.txt") names.push_back(q); }      // (logos: drawn again from the files, as an import does. The lists of colours go along: an import paints the bars of the files in one colour, the second one cannot be read from them again)
         std::sort(names.begin(), names.end());
        for (const std::string& name : names) {
            if (!read_file(dir + "/" + name, f)) { fclose(o); return "Could not read " + name + "."; }
            if (name == "modiso.txt") { std::string s((const char*)f.data(), f.size()); const size_t a = s.find("\nsource = "); if (a != std::string::npos) { const size_t b = s.find('\n', a + 1); s.replace(a, b - a, "\nsource = College Baseball 27"); } f.assign(s.begin(), s.end()); }      // (not where it lay on this computer)
            int what = 0; if (orig.files.count(name == "program.elf" ? std::string(kProgram) : name)) what |= 1; if (d > 1 && fs::exists(dir_of(1) + "/" + name, ec)) what |= 2; if (name == "modiso.txt") what = 0; if (what & 1) { std::vector<u8> b; if (!orig.get(name == "program.elf" ? std::string(kProgram) : name, b) || std::all_of(b.begin(), b.end(), [](u8 c) { return !c; })) { what &= ~1; fprintf(stderr, "pack: %s is empty on this disc image, nothing is taken from there\n", name.c_str()); } }      /* an image that was shortened for the way: with a real disc the zeros would be something else */ if (!base_of(orig, d, name, dir_of(1), what, base)) { fclose(o); return "Could not read what " + name + " is made from."; }
            const std::vector<u8> q = differences(base, f); std::vector<u8> back; if (!put_together(base, q.data(), q.data() + q.size(), f.size(), back) || back != f) { fclose(o); return "The differences of " + name + " are wrong."; }
            const std::string full = std::to_string(d) + "/" + name; const u16 l = (u16)full.size(); const u8 w = (u8)what; const u64 size = f.size(), len = q.size(); const u32 crc = crc32_buf(f.data(), f.size()); put(&l, 2); put(full.data(), l); put(&w, 1); put(&size, 8); put(&crc, 4); put(&len, 8); put(q.data(), q.size());
            n++; all += size; kept += len; number = (number ^ crc ^ size) * 0x100000001b3ull; if (len > (1u << 20)) fprintf(stderr, "pack: %s %llu -> %llu\n", full.c_str(), (unsigned long long)size, (unsigned long long)len);
        }
    }
    std::memcpy(head, kPackSign, 8); std::memcpy(head + 8, &n, 4); std::memcpy(head + 12, &number, 8); fseek(o, 0, SEEK_SET); put(head, 20); const bool ok = !ferror(o); fclose(o); fprintf(stderr, "pack: %u files, %llu MB as %llu MB\n", n, (unsigned long long)(all >> 20), (unsigned long long)(kept >> 20)); return ok && n ? "" : "Could not write the pack.";
}
// Is there a pack whose folders are not there yet, or are those of an older one?
bool modiso_pack_waits() {
    FILE* f = fopen(shipped(kPack).c_str(), "rb"); if (!f) return false; const u64 n = pack_number(f); fclose(f); if (!n) return false; std::vector<u8> d; if (!read_file(std::string(kDir) + "/pack.txt", d)) { std::error_code ec; return !fs::exists(std::string(kDir) + kInfo, ec); }      // (a folder without the number was made from the mod's own disc: that one stays)
    const std::string s((const char*)d.data(), d.size()); if (std::strtoull(s.c_str(), nullptr, 16) != n) return true;
    if (s.find("as it is") != std::string::npos) return false; return !modiso_state().problem.empty();      // (somebody has deleted some of it: put together again)
}
// What a file of the mod is put together from, read where it is needed: a few megabytes in memory, however large the archives are
struct BaseIn {
    Disc* disc = nullptr; u64 at0 = 0, n0 = 0, n1 = 0, n2 = 0; std::vector<u8> made; bool four = false; Members* members = nullptr; std::map<std::string, std::vector<u8>>* kept = nullptr; size_t* held = nullptr; HostFile f; struct Piece { u64 k = ~0ull, used = 0; std::vector<u8> d; } c[12]; u64 tick = 0; static const u32 P = 256 << 10;
    bool open(Disc& orig, const std::string& name, const std::string& first, int what) {
        if (what & 1) { const auto i = orig.files.find(name == "program.elf" ? std::string(kProgram) : name); if (i == orig.files.end()) return false; disc = &orig; at0 = (u64)i->second.lba * 2048; n0 = i->second.size; }
        if (what & 2) { if (!f.open(first + "/" + name)) return false; n1 = f.size; } if (what & 12) { disc = &orig; n2 = orig.bytes; } four = what & 8; return true;
    }
    bool raw(u64 o, u8* d, size_t n) { if (o < n0) { const size_t k = (size_t)std::min<u64>(n, n0 - o); if (!disc->read(at0 + o, d, k)) return false; o += k; d += k; n -= k; } if (n && o < n0 + n1) { const size_t k = (size_t)std::min<u64>(n, n0 + n1 - o); if (f.at(o - n0, d, k) != k) return false; o += k; d += k; n -= k; } return !n || (n2 && disc->read(o - n0 - n1, d, n)); }
    bool get(u64 o, u8* d, size_t n) {
        while (n) {
            const u64 k = o / P; Piece* q = nullptr; for (Piece& x : c) if (x.k == k) q = &x;
            if (!q) { q = &c[0]; for (Piece& x : c) if (x.used < q->used) q = &x; q->k = ~0ull; q->d.resize((size_t)std::min<u64>(P, n0 + n1 + n2 - k * P)); if (!raw(k * P, q->d.data(), q->d.size())) return false; q->k = k; }
            q->used = ++tick; const size_t in = (size_t)(o % P), m = std::min(n, q->d.size() - in); std::memcpy(d, &q->d[in], m); o += m; d += m; n -= m;
        }
        return true;
    }
};
static u32 crc32_more(u32 c, const u8* p, size_t n) { static u32 t[256]; static const bool once = [] { for (u32 i = 0; i < 256; i++) { u32 v = i; for (int k = 0; k < 8; k++) v = v & 1 ? 0xedb88320u ^ (v >> 1) : v >> 1; t[i] = v; } return true; }(); (void)once; for (size_t i = 0; i < n; i++) c = t[(c ^ p[i]) & 255] ^ (c >> 8); return c; }
// One file: 0 it is there, 1 the pack is damaged, 2 its base can't be read, 3 it came out wrong, 4 it can't be written
// The packed members of a file: read, put together from the disc's, packed again on all cores. Results as one_file
static int members_of(PackIn& P, u64& left, Members& M, std::map<std::string, std::vector<u8>>& kept, size_t& held, std::vector<u8>& out) {
    auto take = [&](void* p, size_t n) { if (left < n || !P.read(p, n)) return false; left -= n; return true; }; auto number = [&](u64& v) { v = 0; for (int s = 0; s < 63; s += 7) { u8 x; if (!take(&x, 1)) return false; v |= (u64)(x & 127) << s; if (!(x & 128)) return true; } return false; };
    u64 n; if (!number(n) || n > 100000) return 1; std::vector<std::vector<u8>> v((size_t)n), o((size_t)n); std::vector<u8> plain((size_t)n); std::mutex mx; std::condition_variable cv; size_t next = 0, ready = 0, busy = 0; bool end = false; std::vector<std::thread> T; const int cores = std::max(1, std::min(16, (int)std::thread::hardware_concurrency()));
    auto work = [&] { RefBest R; std::unique_lock<std::mutex> lk(mx); for (;;) { cv.wait(lk, [&] { return end || (next < ready && (!busy || busy + v[next].size() <= (6u << 20))); }); if (next >= ready) { if (end) return; continue; } const size_t k = next++, z = v[k].size(); busy += z; lk.unlock(); std::vector<u8> q = plain[k] ? ref_plain(v[k]) : R.pack(v[k]); std::vector<u8>().swap(v[k]); if (z > (256u << 10)) R = RefBest(); lk.lock(); o[k] = std::move(q); busy -= z; cv.notify_all(); } };      // (a member needs about forty times its size while it is packed: not too many at once, and nobody keeps the room for a large one)
    for (int k = 0; k < cores; k++) T.emplace_back(work); int r = 0; std::vector<u8> base, d, f; std::string s;
    for (u64 k = 0; k < n && !r; k++) {
        u64 c, size, len; u32 crc; base.clear(); if (!number(c) || c > 129) { r = 1; break; } plain[(size_t)k] = c & 1; c >>= 1;
        for (u64 b = 0; b < c && !r; b++) { u16 l; if (!take(&l, 2) || l > 400) { r = 1; break; } s.resize(l); if (!take(&s[0], l)) { r = 1; break; } auto q = kept.find(s); if (q == kept.end()) { std::vector<u8> x; if (!M.get(s, x)) { r = 2; break; } if (held > (40u << 20)) { kept.clear(); held = 0; } held += x.size(); q = kept.emplace(s, std::move(x)).first; } base.insert(base.end(), q->second.begin(), q->second.end()); }
        if (r) break; if (!number(size) || !take(&crc, 4) || !number(len) || size > (64u << 20) || len > left || len > size * 2 + 64) { r = 1; break; } d.resize((size_t)len); if (!take(d.data(), d.size())) { r = 1; break; }
        if (!put_together(base, d.data(), d.data() + d.size(), size, f) || crc32_buf(f.data(), f.size()) != crc) { r = 3; break; } std::unique_lock<std::mutex> lk(mx); v[(size_t)k] = std::move(f); f = std::vector<u8>(); ready++; cv.notify_all(); cv.wait(lk, [&] { return ready - next < 64; });
    }
    { std::lock_guard<std::mutex> lk(mx); end = true; if (r) next = ready; } cv.notify_all(); for (auto& t : T) t.join(); if (r) return r; out.clear(); for (auto& x : o) out.insert(out.end(), x.begin(), x.end()); return 0;
}
static int one_file(PackIn& P, u64 len, u64 size, u32 crc, BaseIn& b, const std::string& to) {
    FILE* f = fopen(to.c_str(), "wb"); if (!f) return 4; struct Close { FILE*& f; ~Close() { if (f) fclose(f); } } close{f};
    std::vector<u8> d(1 << 20); u64 made = 0, left = len; u32 c = ~0u; int r = b.four ? members_of(P, left, *b.members, *b.kept, *b.held, b.made) : 0; if (r) return r;
    auto number = [&](u64& v) { v = 0; for (int s = 0; s < 63; s += 7) { u8 x; if (!left || !P.read(&x, 1)) return false; left--; v |= (u64)(x & 127) << s; if (!(x & 128)) return true; } return false; };
    auto out = [&](size_t n) { c = crc32_more(c, d.data(), n); made += n; return fwrite(d.data(), 1, n, f) == n; };
    while (made < size && !r) {
        u64 n, l, at; if (!number(n) || n > left || made + n > size) return 1;
        while (n && !r) { const size_t k = (size_t)std::min<u64>(n, d.size()); if (!P.read(d.data(), k)) return 1; left -= k; n -= k; if (!out(k)) r = 4; }
        if (r) break; if (!number(l)) return 1; if (!l) continue; if (!number(at)) return 1; if (b.four) { const int k = (int)(at & 3); at >>= 2; if (k == 2) { if (at > b.made.size() || l > b.made.size() - at || made + l > size) return 1; while (l) { const size_t q = (size_t)std::min<u64>(l, d.size()); std::memcpy(d.data(), &b.made[(size_t)at], q); at += q; l -= q; if (!out(q)) { r = 4; break; } } continue; } if (k == 1) at += b.n0 + b.n1; } else if (b.n2) at = at & 1 ? (at >> 1) + b.n0 + b.n1 : at >> 1; const u64 most = b.n0 + b.n1 + b.n2; if (at > most || l > most - at || made + l > size) return at > most || l > most - at ? 3 : 1;
        while (l && !r) { const size_t k = (size_t)std::min<u64>(l, d.size()); if (!b.get(at, d.data(), k)) return 2; at += k; l -= k; if (!out(k)) r = 4; }
    }
    while (!r && left) { u8 x; if (!P.read(&x, 1)) return 1; left--; }      // (an empty file has two numbers all the same)
    if (!r && fflush(f)) r = 4; if (r) return r; FILE* g = f; f = nullptr; if (fclose(g)) return 4; return (c ^ ~0u) == crc ? 0 : 3;
}
static std::string unpack(const std::string& disc, const std::function<bool(float, const char*)>& progress) {
    static const char* const W = "Preparing College Baseball 27"; if (!progress(0, W)) return "Stopped."; Disc orig; if (!orig.open(disc)) return "Your game disc could not be read. Is the drive still connected?"; const std::string pack = shipped(kPack); FILE* f = fopen(pack.c_str(), "rb"); if (!f) return "The file mods/mvp27.pack is missing."; struct Close { FILE* f; ~Close() { fclose(f); } } c{f};
    u32 n = 0; bool zipped = false; const u64 number = pack_number(f, &n); if (!number) return "The file mods/mvp27.pack is damaged. Download the game again."; std::error_code ec; { const auto room = fs::space(".", ec); u64 need = 2300ull << 20; char sg[8]; if (!fseek(f, 0, SEEK_SET) && fread(sg, 1, 8, f) == 8 && !std::memcmp(sg, kPackSign2, 8)) { u8 r[8]; fseek(f, 20, SEEK_SET); if (fread(r, 1, 8, f) == 8) need = (le32(r) | (u64)le32(r + 4) << 32) + (150ull << 20); zipped = true; } else fseek(f, 20, SEEK_SET); if (!ec && room.available < need) return "Not enough space on this drive: " + mb(need) + " are needed, " + mb(room.available) + " are free."; }
    for (int d = 1; d <= 3; d++) fs::remove_all(part_of(d), ec); std::vector<u8> q; int last = 0; const u64 bytes = fs::file_size(pack, ec); PackIn P(f, zipped); Members M(orig); std::map<std::string, std::vector<u8>> kept; size_t held = 0;
    for (u32 i = 0; i < n; i++) {
        u8 h[21]; u16 l; if (!P.read(&l, 2) || l < 3 || l > 1000) return "The file mods/mvp27.pack is damaged. Download the game again."; std::string name(l, 0); if (!P.read(&name[0], l) || !P.read(h, 21)) return "The file mods/mvp27.pack is damaged. Download the game again.";
        const int what = h[0], d = name[0] - '0'; if (what > 15) return "The file mods/mvp27.pack is damaged. Download the game again."; u64 size, len; u32 crc; std::memcpy(&size, h + 1, 8); std::memcpy(&crc, h + 9, 4); std::memcpy(&len, h + 13, 8); name = name.substr(2); if (d < 1 || d > 3 || size > (1ull << 30) || len > (what & 8 ? size * 16 : size + (size >> 1)) + 4096 || name.find("..") != std::string::npos) return "The file mods/mvp27.pack is damaged. Download the game again.";
        BaseIn B; B.members = &M; B.kept = &kept; B.held = &held; const std::string to = part_of(d) + "/" + name; fs::create_directories(fs::path(to).parent_path(), ec);
        if (!B.open(orig, name, part_of(1), what)) return "Your game disc image has no " + name + ", so it is not complete. Make it again from your disc.";
        const int r = one_file(P, len, size, crc, B, to); if (r == 1) return "The file mods/mvp27.pack is damaged. Download the game again."; if (r == 2) return "Your game disc image can't be read at " + name + ", so it is damaged. Make it again from your disc.";
        if (r == 3) return "Your game disc image is not like the original disc in " + name + ": it is damaged, or somebody changed it. Make a new one from your own MVP 07 NCAA Baseball disc (USA, SLUS-21582).";
        if (r == 4) return "Could not write " + to + " (is the drive full?)."; last = std::max(last, d); if (!progress(.90f * std::min<u64>(P.took, bytes) / std::max<u64>(1, bytes), W)) return "Stopped.";
    }
    for (int d = 1; d <= last; d++) {
        bool go = true; std::map<std::string, std::vector<u8>> lists; for (const char* t : {"alias.txt", "logos.txt", "colors.txt", "schools.txt"}) { const std::string l = part_of(d) + "/textures/teams/" + t; if (read_file(l, q)) lists[l] = q; }
        s_base = d > 1 ? part_of(1) : ""; const bool drawn = make_art(part_of(d), orig, [&](float q) { return go = progress(.90f + .09f * (d - 1 + q) / last, "Preparing logos and colors"); }); s_base.clear(); if (!go) return "Stopped."; if (!drawn) return "The logos could not be prepared (damaged file?). Download the game again."; for (auto& l : lists) write_file(l.first, l.second.data(), l.second.size());
    }
    char s[24]; snprintf(s, sizeof s, "%016llx\n", (unsigned long long)number); write_file(part_of(1) + "/pack.txt", s, 17);
    // (the first division last: it has the pack's number, so whatever is cut off before that is made again. A virus scanner may still be looking at the new files)
    for (int d = 3; d >= 1; d--) for (int tries = 0;; tries++) { fs::remove_all(dir_of(d), ec); if (!ec && d <= last) fs::rename(part_of(d), dir_of(d), ec); if (!ec) break; if (tries > 40) return "The folder " + dir_of(d) + " is in use by another program. Close it and try again."; std::this_thread::sleep_for(std::chrono::milliseconds(250)); }
    if (const ModIsoInfo m = modiso_state(); !m.problem.empty()) { rlog("mod", "the pack itself is not complete: %s", m.problem.c_str()); if (FILE* p = fopen((dir_of(1) + "/pack.txt").c_str(), "ab")) { fputs("as it is\n", p); fclose(p); } }      // (not again at every start)
    progress(1, "Done"); return "";
}
void modiso_unpack_start(const std::string& disc) {
    { std::lock_guard<std::mutex> lk(s_mx); if (s_prog.running) return; s_prog = ModIsoProgress(); s_prog.running = true; s_stop = false; }
    std::thread([disc] {
        const std::string e = unpack(disc, [](float f, const char* s) { std::lock_guard<std::mutex> lk(s_mx); s_prog.fraction = f; s_prog.step = s; return !s_stop.load(); }); if (!e.empty()) drop_parts(); else g_settings.mod_iso = true;
        std::lock_guard<std::mutex> lk(s_mx); s_prog.running = false; s_prog.done = e.empty(); s_prog.error = e.empty() || s_stop ? "" : e;
    }).detach();
}
bool modiso_unpack_now(const std::string& disc, std::string& err, const std::function<bool(float, const char*)>& progress) { err = unpack(disc, progress ? progress : [](float, const char*) { return true; }); if (!err.empty()) drop_parts(); return err.empty(); }
void modiso_tidy() { if (!modiso_import_progress().running) drop_parts(); }
