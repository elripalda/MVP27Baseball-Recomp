// Differences between two pieces of data, as mods/mvp27.pack and layouts.pack hold them: again and again a length and so many new bytes, then a length and a place to copy from (length 0: nothing to copy).
// Used by the game (mod_pack.inc, mod_layouts.inc) and by the tools that make the packs (tools/release).
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>
typedef uint8_t u8; typedef uint32_t u32; typedef uint64_t u64;
static void put_n(std::vector<u8>& o, u64 v) { while (v > 127) { o.push_back((u8)(v | 128)); v >>= 7; } o.push_back((u8)v); }
static bool get_n(const u8*& p, const u8* e, u64& v) { v = 0; for (int s = 0; p < e && s < 63; s += 7) { const u8 b = *p++; v |= (u64)(b & 127) << s; if (!(b & 128)) return true; } return false; }
static const int PB = 48;                                    // the shortest piece looked for in the original
static std::vector<u8> differences(const std::vector<u8>& base, const std::vector<u8>& f) {
    std::vector<u8> o; const u64 M = 0x9e3779b97f4a7c15ull | 1; u64 top = 1; for (int i = 0; i < PB; i++) top *= M; auto hash = [&](const u8* p) { u64 h = 0; for (int i = 0; i < PB; i++) h = h * M + p[i] + 1; return h; };
    int bits = 12; while (bits < 26 && (1ull << bits) < base.size() / 8) bits++; std::vector<u32> t((size_t)1 << bits, 0); auto slot = [&](u64 h) { return (size_t)((h ^ h >> 29) * 0xbf58476d1ce4e5b9ull >> (64 - bits)); };
    for (size_t i = 0; i + PB <= base.size(); i += 16) { size_t k = slot(hash(&base[i])); for (int n = 0; n < 4 && t[k]; n++) k = (k + 1) & (t.size() - 1); if (!t[k]) t[k] = (u32)(i / 16 + 1); }
    size_t lit = 0, at = 0; auto flush = [&](size_t end, size_t len, size_t from) { put_n(o, end - lit); o.insert(o.end(), f.begin() + lit, f.begin() + end); put_n(o, len); if (len) put_n(o, from); };
    if (f.size() >= PB && base.size() >= PB) {
        u64 h = hash(&f[0]);
        while (at + PB <= f.size()) {
            size_t best = 0, from = 0, back = 0; size_t k = slot(h);
            for (int n = 0; n < 5 && t[k]; n++, k = (k + 1) & (t.size() - 1)) { const size_t b = (size_t)(t[k] - 1) * 16; if (std::memcmp(&base[b], &f[at], PB)) continue; size_t e = PB; while (at + e < f.size() && b + e < base.size() && f[at + e] == base[b + e]) e++; size_t r = 0; while (at - r > lit && b > r && f[at - r - 1] == base[b - r - 1]) r++; if (e + r > best) best = e + r, from = b - r, back = r; }
            if (best) { flush(at - back, best, from); at = lit = at - back + best; if (at + PB <= f.size()) h = hash(&f[at]); continue; }
            if (at + PB < f.size()) h = h * M + f[at + PB] + 1 - top * (f[at] + 1); at++;
        }
    }
    if (lit < f.size() || f.empty()) flush(f.size(), 0, 0); return o;
}
static bool put_together(const std::vector<u8>& base, const u8* p, const u8* e, u64 size, std::vector<u8>& f) {
    f.clear(); f.reserve(size); while (f.size() < size) { u64 n, l, b; if (!get_n(p, e, n) || n > (u64)(e - p) || f.size() + n > size) return false; f.insert(f.end(), p, p + n); p += n; if (!get_n(p, e, l)) return false; if (l) { if (!get_n(p, e, b) || b > base.size() || l > base.size() - b || f.size() + l > size) return false; f.insert(f.end(), base.begin() + b, base.begin() + b + l); } else if (!n) return false; }
    return f.size() == size;
}
