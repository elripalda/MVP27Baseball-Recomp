// find_original DISC FILE... : how much of our files is also on the original disc?
// Every 512-byte block of the files is looked for at every place of the disc image (a rolling sum, as rsync does), so a piece of the game is found
// in any file, under any name and at any offset, as soon as it is about 1 KB long. Blocks with hardly any content (one colour, silence, zeros) don't count.
//   g++ -O2 -std=c++17 find_original.cpp -o find_original
// The disc's archives (BIG) are opened too and their packed members (RefPack) unpacked, on the disc's side and on ours: a changed copy of such a member would not be seen otherwise.
//   -u: looks only at packed members of our archives that are not on the disc in the same packed form (somebody has packed them again), at what is in them
//   -n BYTES: the length of a block (512); -l FILE: the names of our files, with a zero byte after each (find ... -print0)
// Prints "bytes_found bytes_all file [first place on the disc]" for each file with a find, then a total. Exit code: 0 nothing, 1 something found, 2 error.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>
#include <functional>
typedef uint64_t u64; typedef uint8_t u8; static size_t N = 512; static const u64 B = 0x9E3779B97F4A7C15ull | 1;
static inline u64 mix(u64 h) { h ^= h >> 32; h *= 0xD6E8FEB86659FD93ull; return h ^ h >> 32; }
static u64 sum(const u8* p) { u64 h = 0; for (size_t i = 0; i < N; i++) h = h * B + p[i] + 1; return h; }
static bool dull(const u8* p) { bool seen[256] = {}; int n = 0; for (size_t i = 0; i < N; i++) if (!seen[p[i]]) { seen[p[i]] = true; n++; } if (n < (N >= 512 ? 24 : N >= 128 ? 16 : 10)) return true; for (size_t d : {1, 2, 3, 4, 8, 16, 32, 64}) { if (d * 3 > N) break; size_t same = 0; for (size_t i = d; i < N; i++) same += p[i] == p[i - d]; if (same > (N - d) * 9 / 10) return true; } return false; }
struct Block { u64 h; uint32_t file; uint32_t no; };

static bool unpack(const u8* s, size_t n, std::vector<u8>& o) {                 // RefPack
    if (n < 6 || s[1] != 0xfb || (s[0] & 0x3e) != 0x10) return false; size_t i = 2; const int f = s[0]; const int w = f & 0x80 ? 4 : 3; if (f & 1) i += w; size_t size = 0; for (int k = 0; k < w && i < n; k++) size = size << 8 | s[i++]; if (size > (256u << 20)) return false; o.clear(); o.reserve(size);
    while (i < n && o.size() <= size) { const int c = s[i]; size_t lit, len = 0, off = 0;
        if (c < 0x80) { if (i + 2 > n) return false; lit = c & 3; len = (c >> 2 & 7) + 3; off = ((c & 0x60) << 3) + s[i + 1] + 1; i += 2; } else if (c < 0xc0) { if (i + 3 > n) return false; lit = s[i + 1] >> 6; len = (c & 0x3f) + 4; off = ((s[i + 1] & 0x3f) << 8) + s[i + 2] + 1; i += 3; }
        else if (c < 0xe0) { if (i + 4 > n) return false; lit = c & 3; len = ((c & 0x0c) << 6) + s[i + 3] + 5; off = ((c & 0x10) << 12) + (s[i + 1] << 8) + s[i + 2] + 1; i += 4; } else if (c < 0xfc) { lit = ((c & 0x1f) + 1) * 4; i++; } else { lit = c & 3; i++; if (i + lit <= n) o.insert(o.end(), s + i, s + i + lit); break; }
        if (i + lit > n) return false; o.insert(o.end(), s + i, s + i + lit); i += lit; if (off > o.size()) return false; for (; len; len--) o.push_back(o[o.size() - off]); }
    return o.size() == size;
}
static uint32_t be(const u8* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
struct Part { size_t at, len; std::string name; };
static std::vector<Part> members(const u8* p, size_t n) { std::vector<Part> v; if (n < 16 || (std::memcmp(p, "BIGF", 4) && std::memcmp(p, "BIG4", 4))) return v; const uint32_t c = be(p + 8); size_t i = 16; for (uint32_t k = 0; k < c && i + 8 < n; k++) { const size_t o = be(p + i), l = be(p + i + 4); i += 8; const size_t e = i; while (i < n && p[i]) i++; if (o + l <= n) v.push_back({o, l, std::string((const char*)p + e, i - e)}); i++; } return v; }
// everything in there that can only be seen unpacked, one after the other
static void open_all(const u8* p, size_t n, const std::string& name, int deep, const std::function<void(const std::vector<u8>&, const std::string&)>& got) {
    std::vector<u8> o; if (unpack(p, n, o)) { got(o, name); if (deep < 4) open_all(o.data(), o.size(), name, deep + 1, got); return; }
    if (deep < 4) for (const Part& m : members(p, n)) open_all(p + m.at, m.len, name + "/" + m.name, deep + 1, got);
}
struct DiscFile { u64 at, len; std::string name; };
static void walk(FILE* d, uint32_t lba, uint32_t len, const std::string& dir, std::vector<DiscFile>& v, int deep) {
    std::vector<u8> b(len); if (len > (4u << 20) || fseeko(d, (off_t)lba * 2048, SEEK_SET) || std::fread(b.data(), 1, len, d) != len) return; auto le = [&](size_t i) { return (uint32_t)b[i] | b[i + 1] << 8 | b[i + 2] << 16 | (uint32_t)b[i + 3] << 24; };
    for (size_t i = 0; i + 34 < len;) { const size_t n = b[i]; if (!n) { i = (i / 2048 + 1) * 2048; continue; } if (i + n > len) break; const size_t k = b[i + 32]; std::string s((const char*)&b[i + 33], k); if (k > 1 || (u8)s[0] > 1) { if (const size_t q = s.find(';'); q != std::string::npos) s.resize(q); if (b[i + 25] & 2) { if (deep < 8) walk(d, le(i + 2), le(i + 10), dir + s + "/", v, deep + 1); } else v.push_back({(u64)le(i + 2) * 2048, le(i + 10), dir + s}); } i += n; }
}
struct Search {
    std::vector<Block> v; std::vector<bool> hit; std::vector<u64> bloom, found; std::vector<std::string> place; u64 top = 1;
    void add(const u8* p, size_t n, uint32_t file) { uint32_t no = 0; for (size_t i = 0; i + N <= n; i += N, no++) if (!dull(p + i)) v.push_back({sum(p + i), file, no}); }
    void ready(size_t files) { std::sort(v.begin(), v.end(), [](const Block& a, const Block& b) { return a.h < b.h; }); hit.resize(v.size()); size_t w = 1u << 16; while (w * 8 < v.size()) w *= 2; bloom.assign(w * 4, 0); for (auto& b : v) { const u64 m = mix(b.h); bloom[m >> 6 & (bloom.size() - 1)] |= 1ull << (m & 63); } found.assign(files, 0); place.resize(files); for (size_t i = 0; i < N; i++) top *= B; }
    template <class F> void look(u64 h, F&& where) { const u64 m = mix(h); if (!(bloom[m >> 6 & (bloom.size() - 1)] >> (m & 63) & 1)) return; for (auto it = std::lower_bound(v.begin(), v.end(), h, [](const Block& b, u64 x) { return b.h < x; }); it != v.end() && it->h == h; ++it) { const size_t k = it - v.begin(); if (!hit[k]) { hit[k] = true; if (!found[it->file]) place[it->file] = where(); found[it->file] += N; } } }
    void roll(const u8* w, size_t n, const std::string& name) { if (n < N) return; u64 h = sum(w); for (size_t i = 0;; i++) { look(h, [&] { return name + " @" + std::to_string(i); }); if (i + N >= n) break; h = h * B + w[i + N] + 1 - top * (w[i] + 1); } }
};
static u64 blob(const u8* p, size_t n) { u64 h = 1469598103934665603ull ^ n; for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull; return h; }
static void blobs(const u8* p, size_t n, int deep, const std::function<void(const u8*, size_t)>& got) { if (n > 6 && p[1] == 0xfb && (p[0] & 0x3e) == 0x10) { got(p, n); return; } if (deep < 4) for (const Part& m : members(p, n)) blobs(p + m.at, m.len, deep + 1, got); }
static std::vector<DiscFile> disc_files(FILE* d) { std::vector<DiscFile> files; u8 pvd[2048]; if (!fseeko(d, 16 * 2048, SEEK_SET) && std::fread(pvd, 1, 2048, d) == 2048 && !std::memcmp(pvd + 1, "CD001", 5)) { auto le = [&](size_t i) { return (uint32_t)pvd[i] | pvd[i + 1] << 8 | pvd[i + 2] << 16 | (uint32_t)pvd[i + 3] << 24; }; walk(d, le(158), le(166), "", files, 0); } else { std::fseek(d, 0, SEEK_END); files.push_back({0, (u64)ftello(d), "file"}); } return files; }
int main(int argc, char** argv) {
    bool only_packed = false; std::vector<std::string> names; std::string disc; for (int i = 1; i < argc; i++) { const std::string a = argv[i]; if (a == "-u") only_packed = true; else if (a == "-n" && i + 1 < argc) N = std::max(16, std::atoi(argv[++i])); else if (a == "-l" && i + 1 < argc) { if (FILE* f = std::fopen(argv[++i], "rb")) { std::string s; int c; while ((c = std::fgetc(f)) != EOF) if (c) s += (char)c; else { names.push_back(s); s.clear(); } std::fclose(f); } else { std::perror(argv[i]); return 2; } } else if (disc.empty()) disc = a; else names.push_back(a); }
    if (names.empty()) { std::fprintf(stderr, "find_original [-n BYTES] [-l LIST] DISC FILE...\n"); return 2; }
    Search S; std::vector<u64> size(names.size()); const size_t CH = (N * 4096 + (8u << 20)) / N * N; std::vector<u8> buf(CH);
    std::vector<u64> same; u64 again = 0, members_again = 0; if (only_packed) { FILE* d = std::fopen(disc.c_str(), "rb"); if (!d) { std::perror(disc.c_str()); return 2; } std::vector<u8> w; for (const DiscFile& f : disc_files(d)) if (f.len < (512u << 20)) { w.resize(f.len); if (fseeko(d, (off_t)f.at, SEEK_SET) || std::fread(w.data(), 1, f.len, d) != f.len) return 2; blobs(w.data(), w.size(), 0, [&](const u8* p, size_t n) { same.push_back(blob(p, n)); }); } std::fclose(d); std::sort(same.begin(), same.end());
        for (size_t a = 0; a < names.size(); a++) { FILE* f = std::fopen(names[a].c_str(), "rb"); if (!f) { std::perror(names[a].c_str()); return 2; } fseeko(f, 0, SEEK_END); w.resize((size_t)ftello(f)); rewind(f); if (std::fread(w.data(), 1, w.size(), f) != w.size()) return 2; std::fclose(f); std::vector<u8> o; blobs(w.data(), w.size(), 0, [&](const u8* p, size_t n) { if (std::binary_search(same.begin(), same.end(), blob(p, n)) || !unpack(p, n, o)) return; members_again++; again += n; size[a] += o.size(); S.add(o.data(), o.size(), (uint32_t)a); }); }
        std::fprintf(stderr, "%llu members (%llu bytes packed) are not on the disc in this form\n", (unsigned long long)members_again, (unsigned long long)again); }
    else for (size_t a = 0; a < names.size(); a++) { FILE* f = std::fopen(names[a].c_str(), "rb"); if (!f) { std::perror(names[a].c_str()); return 2; } size_t n; bool whole = true; while ((n = std::fread(buf.data(), 1, CH, f)) > 0) { whole = whole && size[a] == 0 && n < CH; size[a] += n; S.add(buf.data(), n, (uint32_t)a); } if (whole && size[a]) open_all(buf.data(), size[a], "", 0, [&](const std::vector<u8>& o, const std::string&) { S.add(o.data(), o.size(), (uint32_t)a); }); std::fclose(f); }
    S.ready(names.size()); FILE* d = std::fopen(disc.c_str(), "rb"); if (!d) { std::perror(disc.c_str()); return 2; }
    std::vector<DiscFile> files = disc_files(d);
    u64 seen = 0, inside = 0; std::vector<u8> w; for (const DiscFile& f : files) {
        const size_t part = 64u << 20; if (fseeko(d, (off_t)f.at, SEEK_SET)) continue; u64 left = f.len; size_t keep = 0; bool first = true; u64 base = 0;
        while (left) { const size_t n = (size_t)std::min<u64>(left, part); w.resize(keep + n); const size_t g = std::fread(&w[keep], 1, n, d); if (g != n) { std::fprintf(stderr, "%s can't be read to its end\n", f.name.c_str()); return 2; } left -= n; seen += n; S.roll(w.data(), w.size(), f.name + (first ? "" : " (+" + std::to_string(base - keep) + ")")); base += n;
            if (first && !left) open_all(w.data(), w.size(), f.name, 0, [&](const std::vector<u8>& o, const std::string& n) { inside += o.size(); S.roll(o.data(), o.size(), n); });
            first = false; keep = std::min(w.size(), N - 1); std::memmove(w.data(), &w[w.size() - keep], keep); }
        if (f.len > part) { u8 h[16]; if (!fseeko(d, (off_t)f.at, SEEK_SET) && std::fread(h, 1, 16, d) == 16 && !std::memcmp(h, "BIG", 3)) { const size_t hd = std::min<u64>(f.len, (u64)be(h + 12) + 4096); std::vector<u8> t(hd); fseeko(d, (off_t)f.at, SEEK_SET); if (std::fread(t.data(), 1, hd, d) != hd) return 2; const uint32_t c = be(h + 8); size_t i = 16; for (uint32_t k = 0; k < c && i + 8 < hd; k++) { const u64 o = be(&t[i]), l = be(&t[i + 4]); i += 8; const size_t e = i; while (i < hd && t[i]) i++; const std::string nm((const char*)&t[e], i - e); i++; if (o + l > f.len || l > (256u << 20)) continue; std::vector<u8> x(l); if (fseeko(d, (off_t)(f.at + o), SEEK_SET) || std::fread(x.data(), 1, l, d) != l) return 2; open_all(x.data(), x.size(), f.name + "/" + nm, 1, [&](const std::vector<u8>& q, const std::string& n) { inside += q.size(); S.roll(q.data(), q.size(), n); }); } } }
    }
    std::fclose(d); u64 all = 0, sz = 0; for (size_t a = 0; a < names.size(); a++) { all += S.found[a]; sz += size[a]; if (S.found[a]) std::printf("%llu %llu %s <- %s\n", (unsigned long long)S.found[a], (unsigned long long)size[a], names[a].c_str(), S.place[a].c_str()); }
    std::printf("total %llu of %llu bytes in %zu files are also on the disc (%zu files, %llu bytes of it searched, and %llu bytes unpacked out of its archives)\n", (unsigned long long)all, (unsigned long long)sz, names.size(), files.size(), (unsigned long long)seen, (unsigned long long)inside); return all != 0;
}
