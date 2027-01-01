// A ballpark file (DATA/STADIUM/*.BIG) as triangles, pictures (RGBA) and the walls players run into: read by the repair of the ballparks (park_fix.cpp) and by the tools in tools/parks, without the game
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
namespace pm {
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef std::vector<u8> Bytes;
struct V3 { float x, y, z; };
struct Tri { V3 p[3]; float uv[3][2]; u8 rgba[3][4]; int tex; u8 kind; int model; size_t at; int pk; u8 k, from, to; };      // kind: 0 plain, 1 blended, 2 added; at: where the first corner is in the model's data; pk: its packet, k: its first corner there, from..to: the corners of its strip
struct Packet { int model, tex; u8 kind; u32 n; size_t head, end, pos, uv, col, chain; };      // where a packet's head, corners, picture places and colors are in the model's data; chain: where the data begin that are sent together with it
struct Pic { int w = 0, h = 0; std::vector<u32> px; };
struct Added { std::string model; size_t chain; Bytes data; };      // packets of our own, sent behind a chain of the model
struct Park { std::vector<Added> added; std::map<std::string, Bytes> f; std::vector<std::string> models, texname; std::vector<Tri> tris; std::vector<Packet> packets; std::vector<std::vector<std::pair<size_t, size_t>>> refs; std::map<std::string, Pic> pics; std::vector<std::array<V3, 3>> wall; };      // refs: for every model, places in its data that hold the address of data, and which
inline u32 rd32(const Bytes& d, size_t o) { u32 v = 0; if (o + 4 <= d.size()) std::memcpy(&v, &d[o], 4); return v; }
inline float rdf(const Bytes& d, size_t o) { float v = 0; if (o + 4 <= d.size()) std::memcpy(&v, &d[o], 4); return v; }
inline bool refpack(const Bytes& s, Bytes& out) {
    if (s.size() < 5 || s[1] != 0xfb || (s[0] & 0x7e) != 0x10) return false; size_t p = 2; const int n = s[0] & 0x80 ? 4 : 3; if (s[0] & 1) p += n; size_t size = 0; for (int i = 0; i < n; i++) size = size << 8 | s[p++]; out.clear(); out.reserve(size);
    while (p < s.size()) {
        const u32 a = s[p++]; size_t lit = 0, len = 0, off = 0; auto g = [&]() -> u32 { return p < s.size() ? s[p++] : 0; };
        if (!(a & 0x80)) { const u32 b = g(); lit = a & 3; len = ((a >> 2) & 7) + 3; off = ((a & 0x60) << 3 | b) + 1; }
        else if (!(a & 0x40)) { const u32 b = g(), c = g(); lit = b >> 6; len = (a & 0x3f) + 4; off = ((b & 0x3f) << 8 | c) + 1; }
        else if (!(a & 0x20)) { const u32 b = g(), c = g(), d = g(); lit = a & 3; len = ((a & 0x0c) << 6 | d) + 5; off = ((a & 0x10) << 12 | b << 8 | c) + 1; }
        else if (a < 0xfc) lit = ((a & 0x1f) << 2) + 4; else { lit = a & 3; for (size_t i = 0; i < lit && p < s.size(); i++) out.push_back(s[p++]); break; }
        for (size_t i = 0; i < lit && p < s.size(); i++) out.push_back(s[p++]); if (len) { if (off > out.size()) return false; for (size_t i = 0; i < len; i++) out.push_back(out[out.size() - off]); }
    }
    return true;
}
inline bool read_whole(const char* path, Bytes& b) { FILE* f = fopen(path, "rb"); if (!f) return false; fseek(f, 0, SEEK_END); b.resize((size_t)ftell(f)); fseek(f, 0, SEEK_SET); const bool ok = fread(b.data(), 1, b.size(), f) == b.size(); fclose(f); return ok; }
inline bool open_big(const Bytes& b, std::map<std::string, Bytes>& f) {
    if (b.size() < 16 || std::memcmp(b.data(), "BIGF", 4)) return false; auto be = [&](size_t o) { return (u32)b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3]; }; const u32 n = be(8); size_t o = 16;
    for (u32 i = 0; i < n && o + 9 < b.size(); i++) { const u32 a = be(o), l = be(o + 4); const std::string s((const char*)&b[o + 8]); o += 9 + s.size(); if ((size_t)a + l > b.size()) continue; Bytes r(b.begin() + a, b.begin() + a + l), u; if (refpack(r, u)) r.swap(u); f[s].swap(r); }
    return true;
}
constexpr size_t DATA_AT = 64;      // where a model's data begin in its file
// one packet of corners: a head (their number and up to twelve places where a new strip begins), positions, picture places, colors
inline bool read_packet(Park& P, const Bytes& d, size_t h, int tex, u8 kind, int mi, size_t chain) {
    const u32 n = rd32(d, h + 4); if (rd32(d, h) != 0x6c01c000 || n < 3 || n > 250) return false; std::vector<int> brk; size_t q = h + 20, pos = 0, uv = 0, col = 0;
    for (const size_t e = q + 160; q < e && !pos; q += 4) { const u32 v = rd32(d, q); if (v >> 24 == 0x6e && (v >> 16 & 255) == 1) { for (int k = 0; k < 4; k++) if (q + 4 + k < d.size() && d[q + 4 + k]) brk.push_back(d[q + 4 + k] / 3); q += 4; } else if (v >> 24 == 0x78 && (v >> 16 & 255) == n) pos = q + 4; }
    if (!pos || pos + 12 * n > d.size()) return false;
    for (q = pos + 12 * n; q < pos + 12 * n + 120 && !uv; q += 4) { const u32 v = rd32(d, q); if ((v >> 24 == 0x74 || v >> 24 == 0x64) && (v >> 16 & 255) == n) uv = q + 4; } if (uv + 8 * n > d.size()) uv = 0;
    for (q = (uv ? uv + 8 * n : pos + 12 * n); q < pos + 20 * n + 300 && !col; q += 4) { const u32 v = rd32(d, q); if ((v >> 24 == 0x6e || v >> 24 == 0x7e) && (v >> 16 & 255) == n) col = q + 4; } if (col + 4 * n > d.size()) col = 0;
    const int pk = (int)P.packets.size(); size_t end = col ? col + 4 * n : uv ? uv + 8 * n : pos + 12 * n; for (q = end; q < end + 24; q += 4) if (rd32(d, q) == 0x17000000) { end = q + 4; break; } P.packets.push_back({mi, tex, kind, n, h, end, pos, uv, col, chain}); brk.push_back((int)n); int from = 0;
    for (int to : brk) { if (to > (int)n) to = (int)n; for (int k = from; k + 2 < to; k++) { Tri t{}; t.tex = tex; t.kind = kind; t.model = mi; t.at = pos + 12 * (size_t)k; t.pk = pk; t.k = (u8)k; t.from = (u8)from; t.to = (u8)to; for (int c = 0; c < 3; c++) { const size_t e = (size_t)(k + c); t.p[c] = {rdf(d, pos + 12 * e), rdf(d, pos + 12 * e + 4), rdf(d, pos + 12 * e + 8)}; if (uv) { t.uv[c][0] = rdf(d, uv + 8 * e); t.uv[c][1] = rdf(d, uv + 8 * e + 4); } for (int b = 0; b < 4; b++) t.rgba[c][b] = col ? d[col + 4 * e + b] : 128; } P.tris.push_back(t); } from = std::max(from, to); }
    return true;
}
inline void read_model(Park& P, const std::string& name) {
    auto i = P.f.find(name + ".ord"), j = P.f.find(name + ".orl"); if (i == P.f.end() || j == P.f.end()) return; const Bytes& o = i->second; Bytes all(o); all.insert(all.end(), j->second.begin(), j->second.end());
    if (all.size() < 52 || std::memcmp(all.data(), "\177ELF", 4)) return; const u32 sh = rd32(all, 32); auto S = [&](int k, int w) { return rd32(all, sh + 40 * (size_t)k + 4 * (size_t)w); }; const size_t data = S(1, 4), dlen = S(1, 5), str = S(3, 4), sym = S(4, 4), rel = S(5, 4), nrel = S(5, 5) / 8; if (data != DATA_AT || data + dlen > all.size()) return;
    struct Ref { size_t at; int kind; std::string what; }; std::vector<Ref> refs; std::map<size_t, std::pair<std::string, std::string>> use;      // which picture and which state a packet is drawn with
    for (size_t k = 0; k < nrel; k++) { const u32 a = rd32(all, rel + 8 * k), info = rd32(all, rel + 8 * k + 4); const size_t nm = str + rd32(all, sym + 16 * (size_t)(info >> 8)); if (nm >= all.size()) continue; const char* s = (const char*)&all[nm]; if (const char* q = std::strstr(s, "SHAPENAME=")) refs.push_back({a, 0, std::string(q + 10, 4)}); else if (std::strstr(s, "GeoPrimState")) refs.push_back({a, 1, s}); else if (!*s) refs.push_back({a, 2, ""}); }
    std::sort(refs.begin(), refs.end(), [](const Ref& a, const Ref& b) { return a.at < b.at; }); const int mi = (int)P.models.size(); P.models.push_back(name); P.refs.push_back({}); std::map<std::string, int> tex; const Bytes d(all.begin() + data, all.begin() + data + dlen); std::string pic, state; std::map<size_t, size_t> head;
    for (auto& r : refs) { if (r.kind == 0) pic = r.what; else if (r.kind == 1) state = r.what; else { const u32 to = rd32(d, r.at); for (u32 k : {0u, 16u}) if (rd32(d, to + k) == 0x6c01c000) { P.refs[mi].push_back({r.at, to}); if (!k || !head.count(to + k)) head[to + k] = to; use.insert({to + k, {pic, state}}); break; } } }
    const std::pair<std::string, std::string>* with = nullptr; size_t chain = 0;
    for (size_t h = 0; h + 100 < d.size(); h += 4) {
        if (rd32(d, h) != 0x6c01c000) continue; if (auto us = use.find(h); us != use.end()) { with = &us->second; chain = head[h]; } if (!with) continue; const std::string &pn = with->first, &st = with->second;      // (a packet nobody points to is sent with the one before)
        if (!tex.count(pn)) { tex[pn] = (int)P.texname.size(); P.texname.push_back(pn); } read_packet(P, d, h, tex[pn], st.find("ABM_ADD") != std::string::npos ? 2 : st.find("ABM_BLEND") != std::string::npos && st.find("TM_ALPHA") != std::string::npos ? 1 : 0, mi, chain);
    }
    for (auto& a : P.added) if (a.model == name + ".ord") { int t = -1, nth = 0; u8 kind = 0; for (auto& k : P.packets) if (k.model == mi && k.chain == a.chain) { t = k.tex; kind = k.kind; } int own = 0; for (auto& k : P.packets) own += k.model == mi && k.chain == a.chain;
        if (t >= 0) for (size_t h = 0; h + 100 < a.data.size(); h += 4) { const bool other = own == 1 && (nth & 1) == 0; if (other && !tex.count("old!")) { tex["old!"] = (int)P.texname.size(); P.texname.push_back("old!"); } nth += read_packet(P, a.data, h, other ? tex["old!"] : t, kind, mi, a.chain); } }      // (behind a mesh's only packet every other one would get the picture before it: park_fix.cpp, lay)
}
// ---- pictures
inline const std::vector<u32>& gs_index(int w32, int h32, bool as8) {      // where a pixel of a 32 bit (or, over the same memory, an 8 bit) picture lies
    static std::map<int, std::vector<u32>> known; std::vector<u32>& r = known[w32 | h32 << 12 | (int)as8 << 28]; if (!r.empty()) return r;
    static const u8 B[4][8] = {{0, 1, 4, 5, 16, 17, 20, 21}, {2, 3, 6, 7, 18, 19, 22, 23}, {8, 9, 12, 13, 24, 25, 28, 29}, {10, 11, 14, 15, 26, 27, 30, 31}};
    static const u8 C8[16][16] = {{0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54}, {8, 12, 24, 28, 40, 44, 56, 60, 10, 14, 26, 30, 42, 46, 58, 62}, {33, 37, 49, 53, 1, 5, 17, 21, 35, 39, 51, 55, 3, 7, 19, 23}, {41, 45, 57, 61, 9, 13, 25, 29, 43, 47, 59, 63, 11, 15, 27, 31}, {96, 100, 112, 116, 64, 68, 80, 84, 98, 102, 114, 118, 66, 70, 82, 86}, {104, 108, 120, 124, 72, 76, 88, 92, 106, 110, 122, 126, 74, 78, 90, 94}, {65, 69, 81, 85, 97, 101, 113, 117, 67, 71, 83, 87, 99, 103, 115, 119}, {73, 77, 89, 93, 105, 109, 121, 125, 75, 79, 91, 95, 107, 111, 123, 127}, {128, 132, 144, 148, 160, 164, 176, 180, 130, 134, 146, 150, 162, 166, 178, 182}, {136, 140, 152, 156, 168, 172, 184, 188, 138, 142, 154, 158, 170, 174, 186, 190}, {161, 165, 177, 181, 129, 133, 145, 149, 163, 167, 179, 183, 131, 135, 147, 151}, {169, 173, 185, 189, 137, 141, 153, 157, 171, 175, 187, 191, 139, 143, 155, 159}, {224, 228, 240, 244, 192, 196, 208, 212, 226, 230, 242, 246, 194, 198, 210, 214}, {232, 236, 248, 252, 200, 204, 216, 220, 234, 238, 250, 254, 202, 206, 218, 222}, {193, 197, 209, 213, 225, 229, 241, 245, 195, 199, 211, 215, 227, 231, 243, 247}, {201, 205, 217, 221, 233, 237, 249, 253, 203, 207, 219, 223, 235, 239, 251, 255}};
    const int bw = std::max(1, (w32 + 63) / 64);
    if (!as8) { r.resize((size_t)w32 * h32); for (int y = 0; y < h32; y++) for (int x = 0; x < w32; x++) { const int cx = x & 7, cy = y & 7, c = (cy >> 1) * 16 + (cy & 1) * 2 + (cx >> 1) * 4 + (cx & 1); r[(size_t)y * w32 + x] = (u32)((((y >> 5) * bw + (x >> 6)) * 32 + B[(y >> 3) & 3][(x >> 3) & 7]) * 64 + c); } }
    else { const int W = w32 * 2, H = h32 * 2, bw8 = std::max(1, bw); r.resize((size_t)W * H); for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) r[(size_t)y * W + x] = (u32)((((y >> 6) * bw8 + (x >> 7)) * 32 + B[(y >> 4) & 3][(x >> 4) & 7]) * 256 + C8[y & 15][x & 15]); }
    return r;
}
inline Bytes to8(const std::vector<u32>& words, int w, int h) { const auto &a = gs_index(w, h, false), &b = gs_index(w, h, true); Bytes mem(((size_t)(h + 31) / 32 * std::max(1, (w + 63) / 64) * 2048 + 4096) * 4, 0); for (size_t i = 0; i < words.size(); i++) std::memcpy(&mem[(size_t)a[i] * 4], &words[i], 4); Bytes r(b.size()); for (size_t i = 0; i < b.size(); i++) r[i] = b[i] < mem.size() ? mem[b[i]] : 0; return r; }
inline void read_pics(Park& P, const std::string& file) {
    auto it = P.f.find(file); if (it == P.f.end()) return; const Bytes& d = it->second; if (d.size() < 16 || std::memcmp(d.data(), "SHPS", 4)) return; const u32 n = rd32(d, 8);
    for (u32 i = 0; i < n; i++) {
        const std::string name((const char*)&d[16 + 8 * i], 4); const size_t at = rd32(d, 20 + 8 * i); if (at + 16 > d.size()) continue; const int type = d[at], w = d[at + 4] | d[at + 5] << 8, h = d[at + 6] | d[at + 7] << 8; if (w < 1 || h < 1 || w > 1024 || h > 1024) continue;
        size_t pal = 0; for (size_t p = at, guard = 0; p + 16 <= d.size() && guard < 9; guard++) { const u32 sz = d[p + 1] | d[p + 2] << 8 | d[p + 3] << 16; if (d[p] >= 0x21 && d[p] <= 0x24) pal = p + 16; if (!sz) break; p += sz; }
        Pic q; q.w = w; q.h = h; q.px.assign((size_t)w * h, 0xff808080); Bytes ix;
        if (type == 5) { if (at + 16 + 4 * (size_t)w * h <= d.size()) std::memcpy(q.px.data(), &d[at + 16], 4 * (size_t)w * h); }
        else if (type == 2) { if (at + 16 + (size_t)w * h <= d.size()) ix.assign(&d[at + 16], &d[at + 16] + (size_t)w * h); }
        else if (type == 14 && at + 16 + (size_t)w * h * 3 / 8 <= d.size()) {
            const int aw = w / 8, bw = w / 4, bh = h / 4; const u8* A = &d[at + 16]; std::vector<u32> B((size_t)bw * bh); std::memcpy(B.data(), A + (size_t)aw * bh * 4, B.size() * 4); const Bytes o = to8(B, bw, bh); std::vector<u32> wd((size_t)(w / 2) * (h / 2)); 
            for (int y = 0; y < h / 2; y++) for (int x = 0; x < w / 2; x++) { const u8* a = A + 4 * ((size_t)(y / 2) * aw + x / 4); const u8 s = o[(size_t)y * (w / 2) + x]; u8 v[4]; for (int k = 0; k < 4; k++) { const int m = s >> (2 * k) & 3; v[k] = (u8)(k < 3 ? std::min(255, a[k] + m) : (a[k] & 0xfc) | ((a[k] + m) & 3)); } std::memcpy(&wd[(size_t)y * (w / 2) + x], v, 4); }
            ix = to8(wd, w / 2, h / 2);
        }
        if (!ix.empty() && pal && pal + 1024 <= d.size()) for (size_t k = 0; k < q.px.size() && k < ix.size(); k++) { const int e = ix[k], c = (e & 0xe7) | (e & 8) << 1 | (e & 16) >> 1; std::memcpy(&q.px[k], &d[pal + 4 * (size_t)c], 4); }
        for (u32& c : q.px) c = (c & 0xffffff) | std::min(255u, (c >> 24) * 255 / 128) << 24; P.pics[name] = q;
    }
}
inline void read_wall(Park& P) {
    auto i = P.f.find("wall.dat"); if (i == P.f.end()) return; Bytes t(i->second); t.push_back(0); std::vector<V3> v; for (const char* p = (const char*)t.data(); *p;) { V3 a; if (std::sscanf(p, "%f,%f,%f", &a.x, &a.y, &a.z) == 3) { v.push_back(a); if (v.size() == 3) { P.wall.push_back({v[0], v[1], v[2]}); v.clear(); } } else v.clear(); p = std::strchr(p, '\n'); if (!p) break; p++; }
}
inline bool read_park(Park& P, const Bytes& big, const std::vector<std::string>& models, int hour, bool pics) {
    if (P.f.empty() && !open_big(big, P.f)) return false; for (auto& m : models) read_model(P, m); read_wall(P); if (pics) for (auto& s : {std::string("cram.ssh"), std::string("vram.ssh"), "field" + std::to_string(hour) + ".ssh", "vfield" + std::to_string(hour) + ".ssh", "crowd" + std::to_string(hour) + ".ssh", "sky" + std::to_string(hour) + ".ssh"}) read_pics(P, s); return true;
}
}
