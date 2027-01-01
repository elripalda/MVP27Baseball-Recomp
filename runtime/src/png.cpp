// Minimal PNG and JPEG readers. PNG, for texture replacements: 8-bit grey / grey+alpha / RGB / RGBA / palette (+tRNS),
// non-interlaced. Includes a small zlib inflater (stored, fixed and dynamic Huffman blocks).
#include "ee_context.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <string>
#include <vector>

namespace {
// Bits are taken from a 64-bit buffer; codes are looked up 10 bits at a time (longer ones, which are rare, bit by bit).
// (The first version read every code bit by bit: a 2048x2048 picture took a third of a second.)
struct Bits {
    const u8* p; size_t n, pos = 0; u64 buf = 0; int cnt = 0; bool fail = false;
    inline void fill() {
        if (pos + 8 <= n) { u64 v; std::memcpy(&v, p + pos, 8); buf |= v << cnt; pos += (63 - cnt) >> 3; cnt |= 56; }
        else while (cnt <= 56 && pos < n) { buf |= (u64)p[pos++] << cnt; cnt += 8; }
    }
    inline void drop(int k) { if (cnt < k) { fail = true; cnt = 0; buf = 0; return; } buf >>= k; cnt -= k; }
    inline u32 get(int k) { if (cnt < k) fill(); const u32 v = (u32)(buf & ((1ull << k) - 1)); drop(k); return v; }
    void align() { drop(cnt & 7); pos -= cnt >> 3; buf = 0; cnt = 0; }          // back to whole bytes: what was read ahead is given back
};
enum { FAST = 10 };
struct Huff { u16 count[16]; u16 sym[288]; u16 fast[1 << FAST]; };              // fast: symbol << 4 | length, 0: a longer code
static void build(Huff& h, const u8* len, int n) {
    std::memset(h.count, 0, sizeof h.count); std::memset(h.fast, 0, sizeof h.fast);
    for (int i = 0; i < n; i++) h.count[len[i]]++;
    h.count[0] = 0;
    u16 offs[16]; offs[1] = 0; u32 next[16]; u32 code = 0; next[0] = 0;
    for (int i = 1; i < 16; i++) { if (i < 15) offs[i + 1] = offs[i] + h.count[i]; code = (code + h.count[i - 1]) << 1; next[i] = code; }
    for (int i = 0; i < n; i++) if (const int l = len[i]) {
        h.sym[offs[l]++] = (u16)i;
        const u32 c = next[l]++; if (l > FAST || c >> l) continue;
        u32 r = 0; for (int k = 0; k < l; k++) r |= ((c >> k) & 1) << (l - 1 - k);
        for (u32 k = r; k < (1u << FAST); k += 1u << l) h.fast[k] = (u16)(i << 4 | l);
    }
}
static inline int decode(Bits& b, const Huff& h) {                              // (the caller has filled the buffer: a code has 15 bits at most)
    if (const u16 f = h.fast[b.buf & ((1u << FAST) - 1)]) { b.drop(f & 15); return b.fail ? -1 : f >> 4; }
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; len++) {
        code |= (int)((b.buf >> (len - 1)) & 1);
        const int count = h.count[len];
        if (code - count < first) { b.drop(len); return b.fail ? -1 : h.sym[index + (code - first)]; }
        index += count; first += count; first <<= 1; code <<= 1;
    }
    return -1;
}
static const u16 kLenBase[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
static const u8 kLenExtra[] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
static const u16 kDistBase[] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
static const u8 kDistExtra[] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};

bool inflate(const u8* src, size_t n, std::vector<u8>& out, size_t want) {      // want: the size it has to have; more is not kept
    if (n < 2) return false;
    Bits b{src + 2, n - 2};                      // skip the zlib header
    out.resize(want); u8* const o0 = out.data(); u8* o = o0; u8* const oe = o0 + want;
    static thread_local Huff lit, dist;
    for (;;) {
        u32 last = b.get(1), type = b.get(2);
        if (b.fail) return false;
        if (type == 0) {
            b.align();
            if (b.pos + 4 > b.n) return false;
            size_t len = b.p[b.pos] | (b.p[b.pos + 1] << 8); b.pos += 4;
            if (b.pos + len > b.n) return false;
            const size_t k = std::min<size_t>(len, oe - o); std::memcpy(o, b.p + b.pos, k); o += k; b.pos += len;
        } else if (type == 1 || type == 2) {
            u8 lens[320];
            if (type == 1) {
                for (int i = 0; i < 144; i++) lens[i] = 8;
                for (int i = 144; i < 256; i++) lens[i] = 9;
                for (int i = 256; i < 280; i++) lens[i] = 7;
                for (int i = 280; i < 288; i++) lens[i] = 8;
                build(lit, lens, 288);
                for (int i = 0; i < 30; i++) lens[i] = 5;
                build(dist, lens, 30);
            } else {
                int hlit = (int)b.get(5) + 257, hdist = (int)b.get(5) + 1, hclen = (int)b.get(4) + 4;
                static const u8 order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
                u8 cl[19] = {};
                for (int i = 0; i < hclen; i++) cl[order[i]] = (u8)b.get(3);
                static thread_local Huff ch; build(ch, cl, 19);
                int i = 0;
                while (i < hlit + hdist) {
                    b.fill(); int sym = decode(b, ch);
                    if (sym < 0) return false;
                    if (sym < 16) lens[i++] = (u8)sym;
                    else {
                        int rep, val = 0;
                        if (sym == 16) { if (!i) return false; val = lens[i - 1]; rep = 3 + (int)b.get(2); }
                        else if (sym == 17) rep = 3 + (int)b.get(3);
                        else rep = 11 + (int)b.get(7);
                        if (i + rep > hlit + hdist) return false;
                        while (rep--) lens[i++] = (u8)val;
                    }
                }
                build(lit, lens, hlit);
                build(dist, lens + hlit, hdist);
            }
            for (;;) {
                b.fill();                                  // at least 56 bits: enough for a length, its distance and their extra bits (48)
                int sym = decode(b, lit);
                if (sym < 0) return false;
                if (sym < 256) { if (o < oe) *o++ = (u8)sym; continue; }
                if (sym == 256) break;
                sym -= 257; if (sym >= 29) return false;
                size_t len = kLenBase[sym] + b.get(kLenExtra[sym]);
                const int ds = decode(b, dist); if (ds < 0 || ds >= 30) return false;
                const size_t d = kDistBase[ds] + b.get(kDistExtra[ds]);
                if (d > (size_t)(o - o0)) return false;
                len = std::min<size_t>(len, oe - o); const u8* f = o - d;
                if (d >= len) std::memcpy(o, f, len);
                else if (d == 1) std::memset(o, *f, len);
                else for (size_t k = 0; k < len;) { const size_t m = std::min(d + k, len - k); std::memcpy(o + k, f, m); k += m; }     // a pattern that repeats: what is there doubles each time
                o += len;
                if (b.fail) return false;
            }
        } else return false;
        if (last || o == oe) return o == oe;
    }
}
static u32 be32(const u8* p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
// takes the row filter off in place; up: the row above (zeros for the first)
template <int CH> static void unfilter4(u8* r, const u8* up, size_t n) {          // Paeth, the filter most rows use: the pixel to the left stays in registers
    int a[CH] = {}, c[CH] = {};
    for (size_t x = 0; x + CH <= n; x += CH) for (int k = 0; k < CH; k++) {
        const int b = up[x + k], p = b - c[k], q = a[k] - c[k], pa = std::abs(p), pb = std::abs(q), pc = std::abs(p + q);
        a[k] = (u8)(r[x + k] + ((pa <= pb && pa <= pc) ? a[k] : pb <= pc ? b : c[k])); r[x + k] = (u8)a[k]; c[k] = b;
    }
}
static void unfilter(int ft, u8* r, const u8* up, size_t n, size_t ch) {
    if (ft == 4 && ch == 4) { unfilter4<4>(r, up, n); return; }
    if (ft == 4 && ch == 3) { unfilter4<3>(r, up, n); return; }
    switch (ft) {
    case 1: for (size_t x = ch; x < n; x++) r[x] = (u8)(r[x] + r[x - ch]); break;
    case 2: for (size_t x = 0; x < n; x++) r[x] = (u8)(r[x] + up[x]); break;
    case 3: for (size_t x = 0; x < ch; x++) r[x] = (u8)(r[x] + (up[x] >> 1));
            for (size_t x = ch; x < n; x++) r[x] = (u8)(r[x] + ((r[x - ch] + up[x]) >> 1)); break;
    case 4: for (size_t x = 0; x < ch; x++) r[x] = (u8)(r[x] + up[x]);
            for (size_t x = ch; x < n; x++) {
                const int a = r[x - ch], b = up[x], c = up[x - ch], p = b - c, q = a - c;
                const int pa = std::abs(p), pb = std::abs(q), pc = std::abs(p + q);
                r[x] = (u8)(r[x] + ((pa <= pb && pa <= pc) ? a : pb <= pc ? b : c));
            } break;
    }
}
}  // namespace

bool png_decode(const std::vector<u8>& f, std::vector<u32>& rgba, int& W, int& H) {
    if (f.size() < 33 || std::memcmp(f.data(), "\x89PNG\r\n\x1a\n", 8)) return false;
    size_t pos = 8;
    int bitdepth = 0, ctype = 0, interlace = 0;
    std::vector<u8> idat; u32 pal[256]; int npal = 0;
    for (int i = 0; i < 256; i++) pal[i] = 0xff000000u;
    W = H = 0;
    while (pos + 12 <= f.size()) {
        u32 len = be32(&f[pos]);
        const u8* type = &f[pos + 4];
        const u8* d = &f[pos + 8];
        if (pos + 12 + len > f.size()) return false;
        if (!std::memcmp(type, "IHDR", 4)) { W = (int)be32(d); H = (int)be32(d + 4); bitdepth = d[8]; ctype = d[9]; interlace = d[12]; }
        else if (!std::memcmp(type, "PLTE", 4)) { npal = (int)(len / 3); for (int i = 0; i < npal && i < 256; i++) pal[i] = 0xff000000u | d[i * 3] | (d[i * 3 + 1] << 8) | (d[i * 3 + 2] << 16); }
        else if (!std::memcmp(type, "tRNS", 4) && ctype == 3) { for (u32 i = 0; i < len && i < 256; i++) pal[i] = (pal[i] & 0xffffff) | ((u32)d[i] << 24); }
        else if (!std::memcmp(type, "IDAT", 4)) idat.insert(idat.end(), d, d + len);
        else if (!std::memcmp(type, "IEND", 4)) break;
        pos += 12 + len;
    }
    if (W <= 0 || H <= 0 || W > 16384 || H > 16384 || bitdepth != 8 || interlace) return false;
    int ch = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : ctype == 6 ? 4 : 0;
    if (!ch) return false;
    const size_t stride = (size_t)W * ch;
    std::vector<u8> raw;
    if (!inflate(idat.data(), idat.size(), raw, (stride + 1) * H)) return false;
    const std::vector<u8> zero(stride, 0);
    rgba.resize((size_t)W * H);
    for (int y = 0; y < H; y++) {
        u8* const cur = &raw[(stride + 1) * y + 1];
        unfilter(cur[-1], cur, y ? cur - (stride + 1) : zero.data(), stride, (size_t)ch);
        u32* o = &rgba[(size_t)y * W];
        if (ctype == 6) { std::memcpy(o, cur, stride); continue; }
        for (int x = 0; x < W; x++) {
            const u8* p = &cur[(size_t)x * ch];
            switch (ctype) {
            case 0: o[x] = 0xff000000u | p[0] * 0x010101u; break;
            case 2: o[x] = 0xff000000u | p[0] | (p[1] << 8) | (p[2] << 16); break;
            case 3: o[x] = pal[p[0]]; break;
            case 4: o[x] = ((u32)p[1] << 24) | p[0] * 0x010101u; break;
            }
        }
    }
    return true;
}

bool png_load(const std::string& path, std::vector<u32>& rgba, int& w, int& h) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;
    std::vector<u8> f;
    std::fseek(fp, 0, SEEK_END); long n = std::ftell(fp); std::fseek(fp, 0, SEEK_SET);
    if (n > 0) { f.resize((size_t)n); if (std::fread(f.data(), 1, (size_t)n, fp) != (size_t)n) f.clear(); }
    std::fclose(fp);
    return png_decode(f, rgba, w, h);
}

// ---------------------------------------------------------------- JPEG (the launcher's pictures): baseline, grey or YCbCr, any subsampling
namespace {
struct JHuff { u16 fast[1024]; int maxcode[18], delta[17]; u8 vals[256]; };        // fast: length << 8 | value for codes up to 10 bits
struct JBits {
    const u8 *p, *e; unsigned long long buf = 0; int cnt = 0;
    void fill() { while (cnt <= 56) { u8 b = 0; if (p < e && !(p[0] == 0xff && (p + 1 >= e || p[1]))) { b = *p; p += b == 0xff ? 2 : 1; } buf |= (unsigned long long)b << (56 - cnt); cnt += 8; } }   // (a marker: zeros from here)
    int get(int n) { if (!n) return 0; if (cnt < n) fill(); const int v = (int)(buf >> (64 - n)); buf <<= n; cnt -= n; return v; }
    int code(const JHuff& h) {
        if (cnt < 16) fill();
        if (const u16 f = h.fast[buf >> 54]) { buf <<= f >> 8; cnt -= f >> 8; return f & 255; }
        const int c = (int)(buf >> 48); int l = 11; while (l < 17 && c >= h.maxcode[l]) l++;
        if (l > 16) return -1;
        buf <<= l; cnt -= l; return h.vals[((c >> (16 - l)) + h.delta[l]) & 255];
    }
    int value(int n) { const int v = get(n); return n && v < 1 << (n - 1) ? v - (1 << n) + 1 : v; }
};
static void jhuff(JHuff& h, const u8* counts) {
    int code = 0, k = 0; std::memset(h.fast, 0, sizeof h.fast);
    for (int l = 1; l <= 16; l++) {
        h.delta[l] = k - code;
        for (int i = 0; i < counts[l - 1]; i++, code++, k++) if (l <= 10) for (int j = 0; j < 1 << (10 - l); j++) h.fast[(code << (10 - l) | j) & 1023] = (u16)(l << 8 | h.vals[k]);
        h.maxcode[l] = code << (16 - l); code <<= 1;
    }
    h.maxcode[17] = 1 << 30;
}
static inline void idct1(float* s, int d) {                          // eight values, d apart
    float p2 = s[2 * d], p3 = s[6 * d], p1 = (p2 + p3) * .5411961f, t2 = p1 - p3 * 1.847759065f, t3 = p1 + p2 * .765366865f, t0 = s[0] + s[4 * d], t1 = s[0] - s[4 * d];
    const float x0 = t0 + t3, x3 = t0 - t3, x1 = t1 + t2, x2 = t1 - t2;
    t0 = s[7 * d]; t1 = s[5 * d]; t2 = s[3 * d]; t3 = s[d]; p3 = t0 + t2; float p4 = t1 + t3; p1 = t0 + t3; p2 = t1 + t2; const float p5 = (p3 + p4) * 1.175875602f;
    p1 = p5 - p1 * .899976223f; p2 = p5 - p2 * 2.562915447f; p3 *= -1.961570560f; p4 *= -.390180644f;
    t3 = t3 * 1.501321110f + p1 + p4; t2 = t2 * 3.072711026f + p2 + p3; t1 = t1 * 2.053119869f + p2 + p4; t0 = t0 * .298631336f + p1 + p3;
    s[0] = x0 + t3; s[7 * d] = x0 - t3; s[d] = x1 + t2; s[6 * d] = x1 - t2; s[2 * d] = x2 + t1; s[5 * d] = x2 - t1; s[3 * d] = x3 + t0; s[4 * d] = x3 - t0;
}
static const u8 kZig[64] = {0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};
}  // namespace

bool jpeg_decode(const std::vector<u8>& f, std::vector<u32>& rgba, int& W, int& H) {
    struct Comp { int id, h, v, q, dc = 0, ac = 0, pred = 0, w = 0, ht = 0; std::vector<u8> px; };
    std::vector<Comp> C; std::vector<JHuff> dc(4), ac(4); u16 Q[4][64] = {}; int restart = 0, hm = 1, vm = 1; size_t pos = 2; W = H = 0;
    if (f.size() < 4 || f[0] != 0xff || f[1] != 0xd8) return false;
    while (pos + 4 <= f.size()) {
        if (f[pos] != 0xff) return false;
        const int m = f[pos + 1]; if (m == 0xff) { pos++; continue; }
        const size_t len = (size_t)f[pos + 2] << 8 | f[pos + 3]; const u8 *d = &f[pos + 4], *e = d + len - 2;
        if (len < 2 || pos + 2 + len > f.size()) return false;
        pos += 2 + len;
        if (m == 0xdb) while (d < e) { const int t = *d & 3, wide = *d >> 4; d++; if (d + (wide ? 128 : 64) > e) return false; for (int i = 0; i < 64; i++) { Q[t][kZig[i]] = wide ? (u16)(d[0] << 8 | d[1]) : *d; d += wide ? 2 : 1; } }
        else if (m == 0xc4) while (d + 17 <= e) { JHuff& h = (*d >> 4 ? ac : dc)[*d & 3]; const u8* cn = d + 1; int n = 0; for (int i = 0; i < 16; i++) n += cn[i]; d += 17; if (n > 256 || d + n > e) return false; std::memcpy(h.vals, d, n); d += n; jhuff(h, cn); }
        else if (m == 0xdd) restart = d[0] << 8 | d[1];
        else if (m == 0xc0 || m == 0xc1) {
            if (len < 11 || d[0] != 8) return false;
            H = d[1] << 8 | d[2]; W = d[3] << 8 | d[4]; const int n = d[5]; if (W <= 0 || H <= 0 || W > 16384 || H > 16384 || (n != 1 && n != 3) || d + 6 + 3 * n > e) return false;
            for (int i = 0; i < n; i++) { Comp c; c.id = d[6 + i * 3]; c.h = d[7 + i * 3] >> 4; c.v = d[7 + i * 3] & 15; c.q = d[8 + i * 3] & 3; if (c.h < 1 || c.h > 4 || c.v < 1 || c.v > 4) return false; if (n == 1) c.h = c.v = 1; hm = std::max(hm, c.h); vm = std::max(vm, c.v); C.push_back(std::move(c)); }
        } else if (m > 0xc1 && m <= 0xcf && m != 0xc8 && m != 0xcc) return false;                              // progressive and the like
        else if (m == 0xda) {
            if (C.empty() || d[0] != C.size()) return false;
            for (int i = 0; i < d[0]; i++) for (Comp& c : C) if (c.id == d[1 + i * 2]) { c.dc = d[2 + i * 2] >> 4 & 3; c.ac = d[2 + i * 2] & 3; }
            const int mw = (W + 8 * hm - 1) / (8 * hm), mh = (H + 8 * vm - 1) / (8 * vm);
            for (Comp& c : C) { c.w = mw * c.h * 8; c.ht = mh * c.v * 8; c.px.resize((size_t)c.w * c.ht); }
            JBits b{&f[pos], f.data() + f.size()}; int left = restart;
            for (int my = 0; my < mh; my++) for (int mx = 0; mx < mw; mx++) {
                if (restart && !left) {                                                                       // on to the marker, start afresh
                    while (b.p + 1 < b.e && !(b.p[0] == 0xff && b.p[1] >= 0xd0 && b.p[1] <= 0xd7)) b.p++;
                    b.p = std::min(b.p + 2, b.e); b.buf = 0; b.cnt = 0; for (Comp& c : C) c.pred = 0; left = restart;
                }
                left--;
                for (Comp& c : C) for (int v = 0; v < c.v; v++) for (int h = 0; h < c.h; h++) {
                    float s[64] = {}; const u16* q = Q[c.q]; int t = b.code(dc[c.dc]); if (t < 0 || t > 15) return false;
                    c.pred += b.value(t); s[0] = (float)(c.pred * q[0]); int last = 0;
                    for (int k = 1; k < 64; k++) { t = b.code(ac[c.ac]); if (t < 0) return false; const int r = t >> 4, z = t & 15; if (!z) { if (r < 15) break; k += 15; continue; } k += r; if (k > 63) return false; s[kZig[k]] = (float)(b.value(z) * q[kZig[k]]); last = k; }
                    u8* o = &c.px[(size_t)(my * c.v + v) * 8 * c.w + (mx * c.h + h) * 8];
                    if (!last) { const int g = (int)std::floor(s[0] / 8 + 128.5f); for (int y = 0; y < 8; y++) std::memset(o + (size_t)y * c.w, g < 0 ? 0 : g > 255 ? 255 : g, 8); continue; }
                    for (int i = 0; i < 8; i++) idct1(s + i, 8);
                    for (int y = 0; y < 8; y++) { idct1(s + y * 8, 1); for (int x = 0; x < 8; x++) { const float g = s[y * 8 + x] / 8 + 128.5f; o[(size_t)y * c.w + x] = g < 0 ? 0 : g > 255 ? 255 : (u8)g; } }
                }
            }
            rgba.resize((size_t)W * H);
            auto at = [&](const Comp& c, int x, int y) -> float {                                            // a colour plane that is smaller than the picture: blended between its samples
                if (c.h == hm && c.v == vm) return c.px[(size_t)y * c.w + x];
                const float u = (x + .5f) * c.h / hm - .5f, w = (y + .5f) * c.v / vm - .5f; const int cw = (W * c.h + hm - 1) / hm, ch = (H * c.v + vm - 1) / vm, x0 = std::max(0, (int)std::floor(u)), y0 = std::max(0, (int)std::floor(w)), x1 = std::min(cw - 1, x0 + 1), y1 = std::min(ch - 1, y0 + 1);
                const float a = std::max(0.0f, u - x0), g = std::max(0.0f, w - y0); const u8 *r = &c.px[(size_t)y0 * c.w], *s = &c.px[(size_t)y1 * c.w];
                return (r[x0] * (1 - a) + r[x1] * a) * (1 - g) + (s[x0] * (1 - a) + s[x1] * a) * g; };
            auto by = [](float v) { return v < 0 ? 0u : v > 255 ? 255u : (u32)(v + .5f); };
            for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
                const float Y = C[0].px[(size_t)y * C[0].w + x]; u32& o = rgba[(size_t)y * W + x];
                if (C.size() == 1) { o = 0xff000000u | (u32)Y * 0x010101u; continue; }
                const float cb = at(C[1], x, y) - 128, cr = at(C[2], x, y) - 128; o = 0xff000000u | by(Y + 1.402f * cr) | by(Y - .344136f * cb - .714136f * cr) << 8 | by(Y + 1.772f * cb) << 16;
            }
            return true;
        }
    }
    return false;
}
bool jpeg_load(const std::string& path, std::vector<u32>& rgba, int& w, int& h) {
    FILE* fp = std::fopen(path.c_str(), "rb"); if (!fp) return false;
    std::vector<u8> f; u8 buf[65536]; size_t n; while ((n = std::fread(buf, 1, sizeof buf, fp)) > 0) f.insert(f.end(), buf, buf + n);
    std::fclose(fp); return jpeg_decode(f, rgba, w, h);
}
