// RefPack with the shortest result, the way the tool that made College Baseball 27 does it, byte for byte: the cheapest way through a graph of commands. A place is the end of a command; blocks of 4 to 112 loose bytes,
// matches with 0 to 3 loose bytes before them. In ties: the longest block, the fewest loose bytes, the first place found; for each kind of match the nearest offset that gives the longest length the kind can say.
#pragma once
#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstring>
#include <vector>
struct RefBest {
    std::vector<int> D, Dm, head, kid, last, rank; int tries = 20000; std::vector<uint64_t> fm; std::vector<uint32_t> fr;      // fm: off << 16 | len << 2 | lit; fr: 0 a match (see fm), else the length of the block
    static uint32_t h2(const uint8_t* p) { return ((uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2]) * 2654435761u >> 16; }
    std::vector<uint8_t> pack(const std::vector<uint8_t>& d) {
        typedef uint8_t u8; const int n = (int)d.size(), BIG = INT_MAX / 2; const u8* s = d.data(); D.assign(n + 1, BIG); Dm.assign(n + 1 + 1032, BIG); fm.resize(n + 1 + 1032); fr.assign(n + 1, 0); const int bits = n < 4096 ? 12 : n < 65536 ? 15 : 17; head.assign((size_t)1 << bits, -1); kid.resize(2 * (size_t)n + 2); rank.resize(n + 1); last.assign((size_t)1 << 16, -1); std::vector<int> same(n + 1, -1); D[0] = 0;
        static const int FAR[3] = {1024, 16384, 131072}, CAP[3] = {10, 67, 1028};
        for (int i = 0; i <= n; i++) {
            if (i) { int br = BIG, bk = 0; for (int k = std::min(112, i & ~3); k >= 4; k -= 4) { const int c = D[i - k] + 1 + k; if (c < br) { br = c; bk = k; } } if (br < Dm[i]) { D[i] = br; fr[i] = bk; } else D[i] = Dm[i]; }
            if (i + 3 > n) continue; int len[3] = {}, off[3] = {}; const int limit = std::min(1028, n - i); const uint32_t h = ((uint32_t)s[i] << 16 | (uint32_t)s[i + 1] << 8 | s[i + 2]) * 2654435761u >> (32 - bits);
            {   int cur = head[h]; head[h] = i; { const uint32_t k = h2(s + i); int p = last[k]; while (p >= 0 && (s[p] != s[i] || s[p + 1] != s[i + 1] || s[p + 2] != s[i + 2])) p = same[p]; rank[i] = p < 0 ? 0 : rank[p] + 1; same[i] = last[k]; last[k] = i; } int *lo = &kid[2 * i], *hi = &kid[2 * i + 1]; int l0 = 0, l1 = 0, best = 2; const u8* a = s + i;
                for (;;) {
                    if (cur < 0 || i - cur > FAR[2]) { *lo = *hi = -1; break; } const u8* b = s + cur; int l = std::min(l0, l1);
                    if (b[l] == a[l]) { l++; while (l + 8 <= limit) { uint64_t x, y; std::memcpy(&x, a + l, 8); std::memcpy(&y, b + l, 8); if (x != y) { l += __builtin_ctzll(x ^ y) >> 3; goto done; } l += 8; } while (l < limit && a[l] == b[l]) l++; done:;
                        if (l > best && rank[i] - rank[cur] <= tries) { const int o = i - cur; for (int c = o <= FAR[0] ? 0 : o <= FAR[1] ? 1 : 2; c < 3; c++) if (std::min(l, CAP[c]) > len[c]) { len[c] = std::min(l, CAP[c]); off[c] = o; } best = l; }
                        if (l == limit) { *lo = kid[2 * cur]; *hi = kid[2 * cur + 1]; break; } }
                    if (b[l] < a[l]) { *lo = cur; lo = &kid[2 * cur + 1]; cur = *lo; l0 = l; } else { *hi = cur; hi = &kid[2 * cur]; cur = *hi; l1 = l; }
                } }
            if (len[2] < 3) continue; int bl = BIG, r = 0; for (int l = 0; l < 4 && l <= i; l++) if (D[i - l] + l < bl) { bl = D[i - l] + l; r = l; } if (bl >= BIG) continue;
            auto put = [&](int from, int to, int c, int o) { int* q = &Dm[i]; uint64_t* f = &fm[i]; const uint64_t w = (uint64_t)o << 16 | r; for (int L = from; L <= to; L++) if (c < q[L]) { q[L] = c; f[L] = w | (uint64_t)L << 2; } };
            int at = 3; if (len[0] >= at) { put(at, len[0], bl + 2, off[0]); at = len[0] + 1; } at = std::max(at, 4); if (len[1] >= at) { put(at, len[1], bl + 3, off[1]); at = len[1] + 1; } at = std::max(at, 5); if (len[2] >= at) put(at, len[2], bl + 4, off[2]);
        }
        int e = 0, be = BIG; for (int q = 0; q < 4 && q <= n; q++) if (D[n - q] + q < be) { be = D[n - q] + q; e = q; }
        way.clear(); for (int i = n - e; i > 0;) { way.push_back(i); i -= fr[i] ? (int)fr[i] : (int)(fm[i] >> 2 & 0x3fff) + (int)(fm[i] & 3); }
        std::vector<u8> o; o.reserve(be + 8); o.push_back((u8)(n > 0xffffff ? 0x90 : 0x10)); o.push_back(0xfb); if (n > 0xffffff) o.push_back((u8)(n >> 24)); for (int k = 16; k >= 0; k -= 8) o.push_back((u8)(n >> k));
        for (size_t k = way.size(); k-- > 0;) { const int i = way[k]; if (const int L = fr[i]) { o.push_back((u8)(0xe0 + L / 4 - 1)); o.insert(o.end(), s + i - L, s + i); continue; } const int L = fm[i] >> 2 & 0x3fff, r = fm[i] & 3, q = (int)(fm[i] >> 16) - 1, at = i - L - r;
            if (q < 1024 && L <= 10) { o.push_back((u8)((q >> 8 << 5) + ((L - 3) << 2) + r)); o.push_back((u8)q); } else if (q < 16384 && L <= 67) { o.push_back((u8)(0x80 + L - 4)); o.push_back((u8)((r << 6) + (q >> 8))); o.push_back((u8)q); } else { o.push_back((u8)(0xc0 + (q >> 16 << 4) + ((L - 5) >> 8 << 2) + r)); o.push_back((u8)(q >> 8)); o.push_back((u8)q); o.push_back((u8)(L - 5)); } o.insert(o.end(), s + at, s + at + r); }
        o.push_back((u8)(0xfc + e)); o.insert(o.end(), s + n - e, s + n); return o;
    }
    std::vector<int> way;
};
// The plain packer of the mod import (mod_iso.cpp): the nearest earlier place with the same three bytes, matches of 4 to 67 bytes only
static std::vector<uint8_t> ref_plain(const std::vector<uint8_t>& d) {
    const size_t n = d.size(); std::vector<uint8_t> o = {0x10, 0xfb, (uint8_t)(n >> 16), (uint8_t)(n >> 8), (uint8_t)n}; std::vector<int> head(1 << 16, -1), prev(n, -1);
    auto hash = [&](size_t i) { return (size_t)(((uint32_t)d[i] << 16 | d[i + 1] << 8 | d[i + 2]) * 2654435761u >> 16); }; auto add = [&](size_t i) { if (i + 3 <= n) { int& h = head[hash(i)]; prev[i] = h; h = (int)i; } };
    size_t lit = 0, i = 0; auto flush = [&](size_t keep) { while (i - lit > keep) { const size_t c = std::min<size_t>(112, (i - lit) & ~(size_t)3); if (!c) break; o.push_back((uint8_t)(0xe0 | (c / 4 - 1))); o.insert(o.end(), d.begin() + (long)lit, d.begin() + (long)(lit + c)); lit += c; } };
    while (i < n) {
        size_t best = 0, off = 0; int at = i + 3 <= n ? head[hash(i)] : -1;
        for (int k = 0; at >= 0 && k < 32 && i - (size_t)at <= 16384; k++, at = prev[at]) { size_t l = 0; while (l < 67 && i + l < n && d[at + l] == d[i + l]) l++; if (l > best) { best = l; off = i - (size_t)at; } }
        if (best < 4) { add(i++); continue; }
        flush(3); const uint8_t k = (uint8_t)(i - lit); o.push_back((uint8_t)(0x80 | (best - 4))); o.push_back((uint8_t)(k << 6 | (off - 1) >> 8)); o.push_back((uint8_t)(off - 1)); o.insert(o.end(), d.begin() + (long)lit, d.begin() + (long)i);
        for (size_t e = i + best; i < e;) add(i++);
        lit = i;
    }
    flush(3); o.push_back((uint8_t)(0xfc | (i - lit))); o.insert(o.end(), d.begin() + (long)lit, d.end()); return o;
}
