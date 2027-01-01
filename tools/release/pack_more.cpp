// pack_more DISC PACK_IN PACK_OUT : takes out of a mod pack (MVP27PK1) what is also on the original disc in another place.
// --make-mod-pack compares each file with the disc's file of the same name; mods also copy pieces from one file to another (a ballpark made from another one). Here every piece of 256 bytes or more that is anywhere on the
// disc becomes "so many bytes from there" (base 4 in mod_pack.inc: the whole disc). The files that come out of the pack stay the same, byte for byte.
//   g++ -O2 -std=c++17 pack_more.cpp -o pack_more
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
typedef uint64_t u64; typedef uint32_t u32; typedef uint8_t u8; static const size_t N = 128, LEAST = 256; static const u64 B = 0x9E3779B97F4A7C15ull;
struct Map { const u8* p = nullptr; u64 n = 0; bool open(const char* f) { const int d = ::open(f, O_RDONLY); struct stat s; if (d < 0 || fstat(d, &s)) return false; n = (u64)s.st_size; p = (const u8*)mmap(nullptr, n, PROT_READ, MAP_PRIVATE, d, 0); ::close(d); return p != MAP_FAILED; } };
static inline u64 mix(u64 h) { h ^= h >> 32; h *= 0xD6E8FEB86659FD93ull; return h ^ h >> 32; }
static u64 sum(const u8* p) { u64 h = 0; for (size_t i = 0; i < N; i++) h = h * B + p[i] + 1; return h; }
static bool flat(const u8* p) { for (size_t i = 1; i < N; i++) if (p[i] != p[0]) return false; return true; }
static bool get_n(const u8*& p, const u8* e, u64& v) { v = 0; for (int s = 0; p < e && s < 63; s += 7) { const u8 b = *p++; v |= (u64)(b & 127) << s; if (!(b & 128)) return true; } return false; }
static void put_n(std::vector<u8>& o, u64 v) { while (v > 127) { o.push_back((u8)(v | 128)); v >>= 7; } o.push_back((u8)v); }
struct Block { u64 h, at; }; static u32 le32(const u8* p) { u32 v; std::memcpy(&v, p, 4); return v; } static u64 le64(const u8* p) { u64 v; std::memcpy(&v, p, 8); return v; }
struct Ent { std::string name; u8 what; u64 size; u32 crc; u64 at, len; };
int main(int argc, char** argv) {
    Map D, P; if (argc < 4 || !D.open(argv[1]) || !P.open(argv[2]) || P.n < 20 || std::memcmp(P.p, "MVP27PK1", 8)) { std::fprintf(stderr, "pack_more DISC PACK_IN(MVP27PK1) PACK_OUT\n"); return 2; }
    std::vector<Ent> ents; const u32 n = le32(P.p + 8); u64 at = 20; for (u32 i = 0; i < n; i++) { u32 l = P.p[at] | P.p[at + 1] << 8; Ent e; e.name.assign((const char*)P.p + at + 2, l); at += 2 + l; e.what = P.p[at]; e.size = le64(P.p + at + 1); e.crc = le32(P.p + at + 9); e.len = le64(P.p + at + 13); e.at = at + 21; at = e.at + e.len; if (at > P.n || e.what & 4) { std::fprintf(stderr, "damaged pack, or done before\n"); return 2; } ents.push_back(e); }
    // 1: the new bytes in pieces of N
    std::vector<Block> v; for (auto& e : ents) { const u8* p = P.p + e.at, * z = p + e.len; u64 made = 0; while (made < e.size) { u64 k, l, b; if (!get_n(p, z, k)) return 2; for (u64 i = 0; i + N <= k; i += N) if (!flat(p + i)) v.push_back({sum(p + i), (u64)(p + i - P.p)}); p += k; made += k; if (!get_n(p, z, l)) return 2; if (l) { if (!get_n(p, z, b)) return 2; made += l; } } }
    std::sort(v.begin(), v.end(), [](const Block& a, const Block& b) { return a.h != b.h ? a.h < b.h : a.at < b.at; }); std::vector<u64> bloom(1u << 23); for (auto& b : v) { const u64 m = mix(b.h); bloom[m >> 6 & (bloom.size() - 1)] |= 1ull << (m & 63); } std::fprintf(stderr, "%zu pieces\n", v.size());
    // 2: where are they on the disc?
    std::vector<Block> hit; { std::vector<bool> got(v.size()); u64 top = 1; for (size_t i = 0; i < N; i++) top *= B; u64 h = sum(D.p); for (u64 i = 0;; i++) { const u64 m = mix(h); if (bloom[m >> 6 & (bloom.size() - 1)] >> (m & 63) & 1) for (auto it = std::lower_bound(v.begin(), v.end(), h, [](const Block& b, u64 x) { return b.h < x; }); it != v.end() && it->h == h; ++it) { const size_t k = it - v.begin(); if (got[k]) break; if (std::memcmp(P.p + it->at, D.p + i, N)) continue; got[k] = true; hit.push_back({it->at, i}); } if (i + N >= D.n) break; h = h * B + D.p[i + N] + 1 - top * (D.p[i] + 1); if (!(i & ((64u << 20) - 1)) && i > (128u << 20)) madvise((void*)(D.p + i - (128u << 20)), 64u << 20, MADV_DONTNEED); } }
    std::sort(hit.begin(), hit.end(), [](const Block& a, const Block& b) { return a.h < b.h; }); std::fprintf(stderr, "%zu of them are on the disc\n", hit.size());
    // 3: written again
    FILE* o = std::fopen(argv[3], "wb"); if (!o) return 2; std::fwrite(P.p, 1, 20, o); u64 was = 0, is = 0; std::vector<u8> q; size_t files = 0;
    for (auto& e : ents) {
        q.clear(); const u8* p = P.p + e.at, * z = p + e.len; u64 made = 0, base = 0; bool used = false; std::string nm = e.name.substr(2); (void)nm;
        // the whole disc comes after the other bases: the reader knows their lengths, so places on it are written from the end on, as (place << 1 | 1); the others as (place << 1)
        std::vector<u8> lit; auto copy = [&](u64 l, u64 b) { put_n(q, lit.size()); q.insert(q.end(), lit.begin(), lit.end()); lit.clear(); put_n(q, l); if (l) put_n(q, b); };
        while (made < e.size) { u64 k, l, b; get_n(p, z, k); const u64 a0 = (u64)(p - P.p), a1 = a0 + k; u64 a = a0; auto it = std::lower_bound(hit.begin(), hit.end(), a0, [](const Block& x, u64 y) { return x.h < y; });
            for (; it != hit.end() && it->h < a1; ++it) { if (it->h < a) continue; u64 s = it->h, d = it->at, len = N; while (s + len < a1 && d + len < D.n && P.p[s + len] == D.p[d + len]) len++; while (s > a && d > 0 && P.p[s - 1] == D.p[d - 1]) { s--; d--; len++; } if (len < LEAST) continue; lit.insert(lit.end(), P.p + a, P.p + s); copy(len, d << 1 | 1); used = true; a = s + len; base += len; }
            lit.insert(lit.end(), P.p + a, P.p + a1); p += k; made += k; get_n(p, z, l); if (l) { get_n(p, z, b); copy(l, b << 1); made += l; } }
        if (!lit.empty() || !e.size) copy(0, 0); const u8* body = P.p + e.at; u64 len = e.len; u8 what = e.what; if (used) { body = q.data(); len = q.size(); what |= 4; files++; } was += e.len; is += len;
        const uint16_t l = (uint16_t)e.name.size(); std::fwrite(&l, 2, 1, o); std::fwrite(e.name.data(), 1, l, o); std::fwrite(&what, 1, 1, o); std::fwrite(&e.size, 8, 1, o); std::fwrite(&e.crc, 4, 1, o); std::fwrite(&len, 8, 1, o); std::fwrite(body, 1, len, o);
    }
    const bool ok = !std::ferror(o) && !std::fclose(o); std::fprintf(stderr, "%zu files take pieces from other places of the disc: %llu MB of differences, %llu MB before\n", files, (unsigned long long)(is >> 20), (unsigned long long)(was >> 20)); return ok ? 0 : 2;
}
