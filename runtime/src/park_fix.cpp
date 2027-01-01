// Faults in the ballparks' models, worked out from the files and put right in the game's memory once a ballpark is loaded, where the graphics are read from in every picture:
// - the wall is missing at the foul poles (all ballparks of the added disc that come from its template, and some of its others): what players run into is there (wall.dat), but nothing is drawn. The outfield wall is drawn on
//   around the corner and the low wall along the foul line up to it, with their own pictures at their own size
// - two faces in exactly the same place (a roof's upper and lower side, a road over a road): the picture flickers between them. One of them is moved an inch or two
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "ee_runtime.h"
#include "iop.h"
#include <array>
#include <future>
#include "park_fix.h"
#include "park_model.h"
namespace {
struct Change { size_t at; float from, to; };
struct Tag { size_t at; u32 to, words; };                                                      // a place in the model that says where a packet's data are: it gets another address
struct Chain { std::vector<Tag> tags; size_t from; u32 len; std::vector<u8> more; };           // data that are sent together, with more behind them
struct Work { std::string model; std::vector<Change> todo; std::vector<Chain> chains; std::vector<Change> sure; size_t next = 0; bool done = false, list = false; };      // sure: numbers that only have to be there
std::vector<Work> s_work; std::future<std::vector<Work>> s_plan; int s_wait = 0; u32 s_free = 0; std::string s_name, s_want, s_what;
using pm::Park; using pm::Tri; using pm::Packet; using pm::V3; using pm::Bytes;
struct Line { float ax, az, bx, bz; };
template <class T> void slice(const std::vector<T>& tr, float y, std::vector<Line>& out, const Park* P) {      // what stands at this height, seen from above
    for (auto& t : tr) { const V3* p; if constexpr (std::is_same_v<T, Tri>) { p = t.p; const std::string& n = P->texname[t.tex]; if (t.kind == 2 || n == "glo0" || n == "shad") continue; } else p = t.data(); float c[3][2]; int n = 0; for (int i = 0; i < 3; i++) { const V3 &a = p[i], &b = p[(i + 1) % 3]; if ((a.y < y) == (b.y < y)) continue; const float k = (y - a.y) / (b.y - a.y); c[n][0] = a.x + (b.x - a.x) * k; c[n++][1] = a.z + (b.z - a.z) * k; } if (n == 2 && std::hypot(c[0][0] - c[1][0], c[0][1] - c[1][1]) > .01f) out.push_back({c[0][0], c[0][1], c[1][0], c[1][1]}); }
}
float shoot(const std::vector<Line>& s, float ox, float oz, float dx, float dz, float from) { float best = 1e9f; for (auto& g : s) { const float ex = g.bx - g.ax, ez = g.bz - g.az, den = dx * ez - dz * ex; if (std::fabs(den) < 1e-6f) continue; const float t = ((g.ax - ox) * ez - (g.az - oz) * ex) / den; if (t <= from || t >= best) continue; const float u = ((g.ax - ox) * dz - (g.az - oz) * dx) / den; if (u >= -.0005f && u <= 1.0005f) best = t; } return best; }
struct Edge { int pk, i; float x, z, lo, hi; };                 // two corners one above the other: numbers i and i + 1 of a packet
float at3(const Bytes& d, const Packet& k, int i, int c) { return pm::rdf(d, k.pos + 12 * (size_t)i + 4 * (size_t)c); }
struct Hole { std::vector<std::array<float, 2>> way; int side; };      // from the foul pole on
const float OX = 1300, OZ = 1300;                               // looked from: behind second base
// where players run into a wall that isn't drawn, next to the foul poles
std::vector<Hole> holes(const Park& P) {
    std::vector<Hole> r; std::vector<Line> W[2], D[2]; const float Y[2] = {14, 30}; for (int h = 0; h < 2; h++) { slice(P.wall, Y[h], W[h], &P); slice(P.tris, Y[h], D[h], &P); }
    for (int side = 0; side < 2; side++) {
        struct Ray { float x, z; int is; }; std::vector<Ray> ray; const int N = 1500;      // from fair ground over the pole back to the infield. is: 0 a wall, 1 something behind it, 2 nothing
        for (int i = 0; i < N; i++) {
            const float a = (float)((side ? 25 - 100. * i / N : 65 + 100. * i / N) * M_PI / 180), dx = std::cos(a), dz = std::sin(a); int is = 0; float at = 0; bool open = true, wall = false, far_ = false;
            for (int h = 0; h < 2; h++) { const float w = shoot(W[h], OX, OZ, dx, dz, 700); if (w > 6000) { far_ = true; break; } if (!h) at = w; const float d = shoot(D[h], OX, OZ, dx, dz, std::max(600.f, w - 60)); if (d < w + 90) open = false; if (d < w + 30) wall = true; } if (far_) { ray.push_back({0, 0, -1}); continue; }
            is = open ? 2 : wall ? 0 : 1; ray.push_back({OX + dx * at, OZ + dz * at, is});
        }
        for (size_t i = 0; i < ray.size(); i++) {
            if (ray[i].is != 2) continue; size_t e = i, k = i + 1; float free_ = 0; for (float post = 0; k < ray.size() && ray[k].is >= 0; k++) { if (ray[k].is == 2) e = k; if (ray[k].is) post = 0; else if ((post += std::hypot(ray[k].x - ray[k - 1].x, ray[k].z - ray[k - 1].z)) > 45) break; } Hole h; h.side = side; size_t b = i;
            for (size_t j = b; j <= e; j++) if (ray[j].is == 2 && j) free_ += std::hypot(ray[j].x - ray[j - 1].x, ray[j].z - ray[j - 1].z);
            const float run = side ? ray[b].x : ray[b].z; i = k; if (free_ < 12 || run < 2000 || e - b < 1) continue;
            std::vector<std::array<float, 2>> p; for (size_t j = b; j <= e; j++) p.push_back({ray[j].x, ray[j].z}); std::vector<char> keep(p.size(), 0); keep.front() = keep.back() = 1;      // only the corners of the way
            std::vector<std::pair<size_t, size_t>> todo{{0, p.size() - 1}}; while (!todo.empty()) { auto [u, v] = todo.back(); todo.pop_back(); const float ex = p[v][0] - p[u][0], ez = p[v][1] - p[u][1], l = std::hypot(ex, ez) + 1e-3f; float far = 5; size_t m = 0; for (size_t j = u + 1; j < v; j++) { const float q = std::fabs((p[j][0] - p[u][0]) * ez - (p[j][1] - p[u][1]) * ex) / l; if (q > far) { far = q; m = j; } } if (m) { keep[m] = 1; todo.push_back({u, m}); todo.push_back({m, v}); } }
            for (size_t j = 0; j < p.size(); j++) if (keep[j]) h.way.push_back(p[j]); r.push_back(h);
        }
    }
    return r;
}
std::vector<Edge> edges(const Park& P, std::vector<const Bytes*>& D) {
    std::vector<Edge> r; for (int k = 0; k < (int)P.packets.size(); k++) { const Packet& p = P.packets[k]; if (p.kind == 2 || !p.uv) continue; const Bytes& d = *D[p.model]; for (int i = 0; i + 1 < (int)p.n; i++) { const float x = at3(d, p, i, 0), z = at3(d, p, i, 2), x1 = at3(d, p, i + 1, 0), z1 = at3(d, p, i + 1, 2), y = at3(d, p, i, 1), y1 = at3(d, p, i + 1, 1); if (std::fabs(x - x1) < 3 && std::fabs(z - z1) < 3 && std::min(y, y1) <= 14 && std::min(y, y1) >= -14 && std::max(y, y1) >= 25 && std::max(y, y1) <= 230) r.push_back({k, i, (x + x1) / 2, (z + z1) / 2, std::min(y, y1), std::max(y, y1)}); } } return r;
}
// a wall in the manner of the piece that ends at e: along the way, n legs; heights: hi0 up to the leg `step`, hi1 from there on
struct Quad { float x[2], z[2], hi, lo, s0, s1; };
bool lay(const Park& P, const std::vector<const Bytes*>& D, const std::vector<Edge>& E, const Edge& e, const std::vector<Quad>& Q, std::vector<u8>& out) {
    const Packet& k = P.packets[e.pk]; const Bytes& d = *D[k.model]; const Edge* nb = nullptr; float best = 1e9f; for (const Edge& p : E) if (p.pk == e.pk && std::abs(p.i - e.i) == 2) { const float l = std::hypot(e.x - p.x, e.z - p.z); if (l > 5 && l < best) { best = l; nb = &p; } } if (!nb || !k.uv) return false;
    const auto uv = [&](int i, int c) { return pm::rdf(d, k.uv + 8 * (size_t)i + 4 * (size_t)c); }; const bool up = at3(d, k, e.i, 1) > at3(d, k, e.i + 1, 1), nup = at3(d, k, nb->i, 1) > at3(d, k, nb->i + 1, 1); const int top = up ? e.i : e.i + 1, bot = up ? e.i + 1 : e.i, ntop = nup ? nb->i : nb->i + 1; const float ru = (uv(top, 0) - uv(ntop, 0)) / best, rv = (uv(top, 1) - uv(ntop, 1)) / best;
    // The state a packet is drawn with (its picture) lies in one of two halves of the vector unit's memory, which take turns, and each half gets it by itself: the model's own meshes are one packet, or one packet, the state again
    // and then any number. Behind a mesh's first packet the other half still has the picture before: so an empty packet goes there, and every wall comes in the half that is right (and what follows finds the turn as it was)
    const Quad none{{e.x, e.x}, {e.z, e.z}, 0, 0, 0, 0};
    for (size_t step = 0; step < (Q.size() + 12) / 13 * 2; step++) {
        const bool empty = !(step & 1); const size_t from = step / 2 * 13, q = empty ? 1 : std::min<size_t>(13, Q.size() - from); const u32 n = (u32)q * 4; const auto quad = [&](size_t i) -> const Quad& { return empty ? none : Q[i]; }; const size_t a = out.size(); auto put = [&](const void* v, size_t l) { out.insert(out.end(), (const u8*)v, (const u8*)v + l); }; auto word = [&](size_t at, u32 v) { std::memcpy(&out[at], &v, 4); }; auto count = [&](size_t at) { out[at + 2] = (u8)n; };
        put(&d[k.head], k.pos - k.head); word(a + 4, n); int nth = 1; for (size_t w = a + 20; w + 8 <= out.size(); w += 4) if (out[w + 3] == 0x6e && out[w + 2] == 1) { for (int b = 0; b < 4; b++) { out[w + 4 + b] = nth < (int)q ? (u8)(nth * 12) : 0; nth++; } w += 4; } count(out.size() - 4); if (nth <= (int)q) return false;      // (no room for so many strips)
        for (size_t i = from; i < from + q; i++) { const Quad& g = quad(i); for (int c = 0; c < 4; c++) { const float v[3] = {g.x[c / 2], c & 1 ? g.lo : g.hi, g.z[c / 2]}; put(v, 12); } }
        put(&d[k.pos + 12 * k.n], k.uv - k.pos - 12 * k.n); count(out.size() - 4);
        for (size_t i = from; i < from + q; i++) { const Quad& g = quad(i); for (int c = 0; c < 4; c++) { const int j = c & 1 ? bot : top; const float s = c / 2 ? g.s1 : g.s0, v[2] = {uv(j, 0) + ru * s, uv(j, 1) + rv * s}; put(v, 8); } }
        if (k.col) { put(&d[k.uv + 8 * k.n], k.col - k.uv - 8 * k.n); count(out.size() - 4); for (size_t i = from; i < from + q; i++) for (int c = 0; c < 4; c++) put(&d[k.col + 4 * (size_t)(c & 1 ? bot : top)], 4); }
        const u32 go = 0x17000000; put(&go, 4); while (out.size() & 15) out.push_back(0);
    }
    return true;
}
void fill(const Park& P, std::vector<Work>& out) {
    std::vector<const Bytes*> D; std::vector<Bytes> data; for (auto& m : P.models) { const Bytes& f = P.f.at(m + ".ord"); data.emplace_back(f.begin() + pm::DATA_AT, f.end()); } for (auto& d : data) D.push_back(&d); const std::vector<Hole> H = holes(P); if (H.empty()) return; const std::vector<Edge> E = edges(P, D);
    for (const Hole& h : H) {
        auto w = h.way; const auto ends_at = [&](const std::array<float, 2>& p, float reach, float lo) { const Edge* r = nullptr; float best = 1e9f; for (const Edge& e : E) { if (e.hi < lo) continue; const Packet& k = P.packets[e.pk]; bool nb = false; for (const Edge& q : E) nb |= q.pk == e.pk && std::abs(q.i - e.i) == 2 && std::fabs(q.hi - e.hi) < 40 && std::hypot(q.x - e.x, q.z - e.z) > 20; const float l = std::hypot(e.x - p[0], e.z - p[1]) + (nb ? 0 : 400) + (k.uv ? 0 : 400); if (l < reach && l < best) { best = l; r = &e; } } return r; };
        const Edge *a = ends_at(w.front(), 140, 40), *b = ends_at(w.back(), 160, 25); if (!a && !b) continue; if (a && b && a != b && std::hypot(a->x - b->x, a->z - b->z) < 8) b = nullptr;
        const auto join = [&](std::array<float, 2> p, bool front) { std::array<float, 2>& q = front ? w.front() : w.back(); if (std::hypot(p[0] - q[0], p[1] - q[1]) < 10) q = p; else if (front) w.insert(w.begin(), p); else w.push_back(p); }; if (a) join({a->x, a->z}, true); if (b) join({b->x, b->z}, false);
        // the outfield wall goes round the corner, from there on it is the wall along the foul line
        size_t turn = 0; float way = 0; for (size_t i = 1; i + 1 < w.size(); i++) { way += std::hypot(w[i][0] - w[i - 1][0], w[i][1] - w[i - 1][1]); const float ux = w[i][0] - w[i - 1][0], uz = w[i][1] - w[i - 1][1], vx = w[i + 1][0] - w[i][0], vz = w[i + 1][1] - w[i][1]; if (way < 700 && (ux * vx + uz * vz) < .9f * std::hypot(ux, uz) * std::hypot(vx, vz)) turn = i; } if (!a) turn = 0; else if (!turn) turn = b ? 1 : w.size() - 1;
        std::vector<Quad> Q[2]; float s = 0; for (size_t i = 1; i < w.size(); i++) { const bool low = i > turn; const float l = std::hypot(w[i][0] - w[i - 1][0], w[i][1] - w[i - 1][1]); if (l < .5f) continue; const int cut = std::max(1, (int)std::ceil(l / 380)); for (int c = 0; c < cut; c++) { Quad q; for (int j = 0; j < 2; j++) { const float f = (float)(c + j) / cut; q.x[j] = w[i - 1][0] + (w[i][0] - w[i - 1][0]) * f; q.z[j] = w[i - 1][1] + (w[i][1] - w[i - 1][1]) * f; } q.s0 = s; q.s1 = s + l / cut; s = q.s1; q.lo = -2; q.hi = low && b ? b->hi : low ? std::min(a->hi, 60.f) : a->hi; Q[low && b].push_back(q); } }
        const float whole = s; for (Quad& q : Q[1]) { q.s0 = whole - q.s0; q.s1 = whole - q.s1; }      // (its picture is counted from its own end)
        static const bool say = std::getenv("MVP_PARKLOG") != nullptr; if (say) { std::fprintf(stderr, "[park] %s: open from %.0f %.0f to %.0f %.0f, %zu corners, turn %zu, pole end %s, other end %s\n", h.side ? "left" : "right", w.front()[0], w.front()[1], w.back()[0], w.back()[1], w.size(), turn, a ? P.texname[P.packets[a->pk].tex].c_str() : "-", b ? P.texname[P.packets[b->pk].tex].c_str() : "-"); }
        for (int j = 0; j < 2; j++) if (!Q[j].empty()) {
            const Edge& e = j ? *b : *a; const Packet& k = P.packets[e.pk]; Chain c; c.from = k.chain; if (!lay(P, D, E, e, Q[j], c.more)) { if (say) std::fprintf(stderr, "[park] no wall like that at %.0f %.0f\n", e.x, e.z); continue; }
            for (auto& t : P.refs[k.model]) if (t.second == k.chain) { const u32 v = pm::rd32(*D[k.model], t.first - 4); if (v >> 28 == 3) c.tags.push_back({t.first, (u32)t.second, v}); } if (c.tags.empty()) { if (say) std::fprintf(stderr, "[park] nothing points to the wall at %.0f %.0f\n", e.x, e.z); continue; } c.len = (c.tags[0].words & 0xffff) * 16; const std::string file = P.models[k.model] + ".ord"; Work* to = nullptr; for (auto& x : out) if (x.model == file) to = &x; if (!to) { out.push_back({}); to = &out.back(); to->model = file; }
            bool same = false; for (auto& x : to->chains) if (x.from == c.from) { x.more.insert(x.more.end(), c.more.begin(), c.more.end()); same = true; } if (!same) to->chains.push_back(c); for (int i = 0; i < 6; i++) { const size_t o = k.pos + 4 * (size_t)i; const float v = pm::rdf(*D[k.model], o); to->sure.push_back({o + pm::DATA_AT, v, v}); }
        }
    }
}
// Faces that lie in one another. What is drawn later was meant to be seen: on the ground it goes up, on a wall towards the field; of a roof the brighter side goes up
float dot3(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float shared(const Tri& a, const Tri& b, int drop) {      // the area two triangles have in common, seen along an axis
    auto g = [&](const V3& p, float* q) { const float v[3] = {p.x, p.y, p.z}; int k = 0; for (int j = 0; j < 3; j++) if (j != drop) q[k++] = v[j]; }; float A[12][2], Q[12][2], B[3][2]; int n = 3; for (int i = 0; i < 3; i++) { g(a.p[i], A[i]); g(b.p[i], B[i]); } const float o = (B[1][0] - B[0][0]) * (B[2][1] - B[0][1]) - (B[2][0] - B[0][0]) * (B[1][1] - B[0][1]);
    for (int e = 0; e < 3 && n > 2; e++) { const float *s = B[e], *t = B[(e + 1) % 3]; auto side = [&](const float* p) { return ((t[0] - s[0]) * (p[1] - s[1]) - (t[1] - s[1]) * (p[0] - s[0])) * (o > 0 ? 1 : -1); }; int m = 0; for (int i = 0; i < n; i++) { const float *p = A[i], *q = A[(i + 1) % n]; const float u = side(p), v = side(q); if (u >= 0) { Q[m][0] = p[0]; Q[m++][1] = p[1]; } if ((u >= 0) != (v >= 0)) { const float k = u / (u - v); Q[m][0] = p[0] + (q[0] - p[0]) * k; Q[m++][1] = p[1] + (q[1] - p[1]) * k; } } n = m; std::memcpy(A, Q, sizeof A); }
    float r = 0; for (int i = 2; i < n; i++) r += (A[i - 1][0] - A[0][0]) * (A[i][1] - A[0][1]) - (A[i][0] - A[0][0]) * (A[i - 1][1] - A[0][1]); return std::fabs(r) / 2;
}
void apart(const Park& P, std::vector<Work>& out) {
    struct Face { V3 n, lo, hi; float d, area; int i; }; std::vector<Face> F;
    for (int k = 0; k < (int)P.tris.size(); k++) { const Tri& t = P.tris[k]; const std::string& pic = P.texname[t.tex]; if (t.kind == 2 || pic == "glo0" || pic == "shad" || pic == "shdw") continue; const V3 a{t.p[1].x - t.p[0].x, t.p[1].y - t.p[0].y, t.p[1].z - t.p[0].z}, b{t.p[2].x - t.p[0].x, t.p[2].y - t.p[0].y, t.p[2].z - t.p[0].z}; V3 n{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; const float l = std::sqrt(dot3(n, n)); if (l < 600) continue; n = {n.x / l, n.y / l, n.z / l}; if (n.x + n.y * 1.01f + n.z * 1.03f < 0) n = {-n.x, -n.y, -n.z};
        Face f{n, t.p[0], t.p[0], dot3(n, t.p[0]), l / 2, k}; for (auto& p : t.p) { f.lo = {std::min(f.lo.x, p.x), std::min(f.lo.y, p.y), std::min(f.lo.z, p.z)}; f.hi = {std::max(f.hi.x, p.x), std::max(f.hi.y, p.y), std::max(f.hi.z, p.z)}; } F.push_back(f); }
    std::sort(F.begin(), F.end(), [](const Face& a, const Face& b) { return a.lo.x < b.lo.x; }); auto strip = [&](const Tri& t) { return (t.pk << 8) | t.from; }; struct Pair { int a, b; V3 n; float d; }; std::map<std::pair<int, int>, Pair> pairs;
    for (size_t x = 0; x < F.size(); x++) for (size_t y = x + 1; y < F.size() && F[y].lo.x <= F[x].hi.x; y++) {
        const Face &a = F[x], &b = F[y]; if (a.lo.y > b.hi.y + .4f || b.lo.y > a.hi.y + .4f || a.lo.z > b.hi.z || b.lo.z > a.hi.z || std::fabs(dot3(a.n, b.n)) < .9998f) continue; const bool sm = a.area < b.area; const Face &s = sm ? a : b, &g = sm ? b : a; float gap = 0; for (auto& p : P.tris[s.i].p) gap = std::max(gap, std::fabs(dot3(g.n, p) - g.d)); if (gap > .35f) continue;
        const Tri &s1 = P.tris[a.i], &t1 = P.tris[b.i]; const bool first = std::make_pair(s1.model, strip(s1)) < std::make_pair(t1.model, strip(t1)); const Tri &u = first ? s1 : t1, &v = first ? t1 : s1; if (u.pk == v.pk && u.from == v.from) continue; const float ax = std::fabs(g.n.x), ay = std::fabs(g.n.y), az = std::fabs(g.n.z); const int drop = ax >= ay && ax >= az ? 0 : ay >= az ? 1 : 2; if (shared(u, v, drop) / std::max(ax, std::max(ay, az)) < 300) continue;
        if (u.tex == v.tex) { bool same = true; for (int i = 0; i < 3; i++) { bool f = false; for (int j = 0; j < 3; j++) if (std::fabs(u.p[i].x - v.p[j].x) + std::fabs(u.p[i].y - v.p[j].y) + std::fabs(u.p[i].z - v.p[j].z) < .5f) { f = std::abs(u.rgba[i][0] - v.rgba[j][0]) + std::abs(u.rgba[i][1] - v.rgba[j][1]) + std::abs(u.rgba[i][2] - v.rgba[j][2]) < 12 && std::fabs(u.uv[i][0] - v.uv[j][0]) + std::fabs(u.uv[i][1] - v.uv[j][1]) < .02f; break; } same &= f; } if (same) continue; }      // (the same face twice)
        pairs.insert({{strip(u), strip(v)}, {(int)(&u - P.tris.data()), (int)(&v - P.tris.data()), g.n, g.d}});
    }
    std::map<int, int> level; struct Move { V3 dir; float d; int t; }; std::map<int, Move> move; auto light = [](const Tri& t) { int s = 0; for (auto& c : t.rgba) s += c[0] + c[1] + c[2]; return s; };
    for (auto& k : pairs) {      // (from what is drawn first to what is drawn last)
        const Tri &u = P.tris[k.second.a], &v = P.tris[k.second.b]; V3 n = k.second.n; const float y = (v.p[0].y + v.p[1].y + v.p[2].y) / 3; if (std::fabs(n.y) > .8f) { const bool up = y < 120 || light(v) >= light(u); if ((n.y > 0) != up) n = {-n.x, -n.y, -n.z}; } else if (n.x * (1300 - v.p[0].x) + n.z * (1300 - v.p[0].z) < 0) n = {-n.x, -n.y, -n.z};
        int& l = level[k.first.second]; const auto w = level.find(k.first.first); l = std::min(4, std::max(l, (w == level.end() ? 0 : w->second) + 1)); move[k.first.second] = {n, dot3(n, v.p[0]), k.second.b};
    }
    std::map<std::string, std::map<size_t, Change>> all; size_t count = 0;
    for (auto& m : move) {
        const Tri& t = P.tris[m.second.t]; const Packet& k = P.packets[t.pk]; if (k.chain == ~(size_t)0) continue; const std::string file = P.models[t.model] + ".ord"; const Bytes& d = P.f.at(file); const V3 n = m.second.dir;
        for (int i = t.from; i < t.to; i++) { const size_t at = k.pos + 12 * (size_t)i + pm::DATA_AT; const V3 p{pm::rdf(d, at), pm::rdf(d, at + 4), pm::rdf(d, at + 8)}; if (std::fabs(dot3(n, p) - m.second.d) > .5f) continue; const float s = (1 + std::hypot(p.x - 1300, p.z - 1300) / 5000) * level[m.first], q[3] = {p.x + n.x * s, p.y + n.y * s, p.z + n.z * s}; for (int c = 0; c < 3; c++) if (const float was = pm::rdf(d, at + 4 * (size_t)c); q[c] != was && ++count < 20000) all[file][at + 4 * (size_t)c] = {at + 4 * (size_t)c, was, q[c]}; }
    }
    for (auto& f : all) { Work* w = nullptr; for (auto& x : out) if (x.model == f.first) w = &x; if (!w) { out.push_back({}); w = &out.back(); w->model = f.first; } for (auto& c : f.second) w->todo.push_back(c.second); }
}
// The mod's ballparks are made from one of the disc's, whose six flags still fly where its poles stood; the poles themselves are folded up into one point. Each flag gets a round pole again, of the metal the old ones had, where
// one can stand: behind the wall, on the ground, with nothing in its way. Where it can't (a roof, seats, the scoreboard, the field) the flag is left out. Ballparks that have their poles stay as they are
const bool FLAG_POLES = true;
struct Corner { V3 p; float u, v; };
bool packet(const Bytes& d, const Packet& k, const std::vector<Corner>& c, const std::vector<int>& strips, u8 shade, std::vector<u8>& out) {      // corners in the manner of packet k. strips: where the second one begins, the third...
    const u32 n = (u32)c.size(); const size_t a = out.size(); auto put = [&](const void* v, size_t l) { out.insert(out.end(), (const u8*)v, (const u8*)v + l); }; auto count = [&] { out[out.size() - 2] = (u8)n; }; if (!k.uv || !k.col || n > 72 || strips.size() > 12) return false;
    put(&d[k.head], k.pos - k.head); std::memcpy(&out[a + 4], &n, 4); size_t nth = 0; for (size_t w = a + 20; w + 8 <= out.size(); w += 4) if (out[w + 3] == 0x6e && out[w + 2] == 1) { for (int b = 0; b < 4; b++, nth++) out[w + 4 + b] = nth < strips.size() ? (u8)(strips[nth] * 3) : 0; w += 4; } count(); if (nth < strips.size()) return false;
    for (auto& q : c) { const float v[3] = {q.p.x, q.p.y, q.p.z}; put(v, 12); } put(&d[k.pos + 12 * k.n], k.uv - k.pos - 12 * k.n); count(); for (auto& q : c) { const float v[2] = {q.u, q.v}; put(v, 8); } put(&d[k.uv + 8 * k.n], k.col - k.uv - 8 * k.n); count();
    for (u32 i = 0; i < n; i++) { const u8 v[4] = {shade, shade, shade, 0x7f}; put(v, 4); } const u32 go = 0x17000000; put(&go, 4); while (out.size() & 15) out.push_back(0); return true;
}
void flags(const Park& P, std::vector<Work>& out) {
    const auto csv = P.f.find("flags.csv"); if (!FLAG_POLES || csv == P.f.end()) return; std::vector<std::array<float, 6>> F; {      // size, place
        std::string t(csv->second.begin(), csv->second.end()); for (size_t i = 0; i < t.size();) { const size_t e = std::min(t.find('\n', i), t.size()); std::array<float, 6> f; float kind; if (std::sscanf(t.substr(i, e - i).c_str(), "%f,%f,%f,%f,%f,%f,%f", &kind, &f[0], &f[1], &f[2], &f[3], &f[4], &f[5]) == 7) F.push_back(f); i = e + 1; } }
    int with = -1; for (int i = 0; i < (int)P.packets.size(); i++) if (const Packet& k = P.packets[i]; P.texname[k.tex] == "flp3" && P.models[k.model] == "mstadium" && k.uv && k.col) { const Bytes& o = P.f.at("mstadium.ord"); for (u32 j = 1; j < k.n; j++) for (int c = 0; c < 3; c++) if (pm::rdf(o, pm::DATA_AT + k.pos + 12 * j + 4 * c) != pm::rdf(o, pm::DATA_AT + k.pos + 4 * c)) return; if (with < 0) with = i; }
    if (with < 0 || F.empty() || F.size() > 8) return; const Packet& k = P.packets[with]; const Bytes& o = P.f.at("mstadium.ord"); const Bytes d(o.begin() + pm::DATA_AT, o.end()); std::vector<Line> W; slice(P.wall, 14, W, &P); static const bool say = std::getenv("MVP_PARKLOG") != nullptr;
    const auto close = [](const std::vector<Line>& L, float x, float z) { float r = 1e9f; for (auto& g : L) { const float ex = g.bx - g.ax, ez = g.bz - g.az, l = ex * ex + ez * ez, u = l > 0 ? std::clamp(((x - g.ax) * ex + (z - g.az) * ez) / l, 0.f, 1.f) : 0; r = std::min(r, std::hypot(g.ax + ex * u - x, g.az + ez * u - z)); } return r; };
    std::vector<std::vector<Line>> at; for (int y = 0; y < 1300; y += 40) { at.push_back({}); slice(P.tris, (float)y + .37f, at.back(), &P); } std::vector<char> gone(F.size(), 0); Chain chain; chain.from = k.chain;
    for (size_t f = 0; f < F.size(); f++) {
        const float X = F[f][3], Y = F[f][4], Z = F[f][5], away = std::hypot(X - OX, Z - OZ); const char* why = nullptr; float ground = -1e9f; const float w = shoot(W, OX, OZ, (X - OX) / away, (Z - OZ) / away, 700); if (w > 6000 || away < w + 25) why = "over the field";
        for (auto& t : P.tris) {      // what lies under it, and is a scoreboard behind it, seen from home?
            const std::string& pic = P.texname[t.tex]; if (t.kind == 2 || pic == "shad" || pic == "shdw") continue; const V3 *p = t.p; const auto s = [&](int i, int j) { return (p[j].x - p[i].x) * (Z - p[i].z) - (p[j].z - p[i].z) * (X - p[i].x); }; const float a = s(0, 1), b = s(1, 2), c = s(2, 0), all = a + b + c;
            if (std::fabs(all) > 1 && ((a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0))) { const float y = (b * p[0].y + c * p[1].y + a * p[2].y) / all; if (y < Y + 30) ground = std::max(ground, y); }
            if (pic == "scor" || P.models[t.model] == "jumbo") { float lo = 9, hi = -9, far = 0; for (int i = 0; i < 3; i++) { const float an = std::atan2(p[i].x, p[i].z) - std::atan2(X, Z); lo = std::min(lo, an); hi = std::max(hi, an); far = std::max(far, std::hypot(p[i].x, p[i].z)); } if (lo < .004f && hi > -.004f && hi - lo < 1 && far > std::hypot(X, Z) - 80 && far < std::hypot(X, Z) + 1500) why = "in front of the scoreboard"; }
        }
        if (!why && ground < -200) why = "no ground"; if (!why && ground > 60) why = "on a roof or seats"; for (int i = 0; i < (int)at.size() && !why; i++) { const float y = i * 40.f; if (y > ground + 24 && y < Y + 20 && close(at[i], X, Z) < (y > Y - 90 ? 70.f : 14.f)) why = y > Y - 90 ? "something where it waves" : "something in the pole's way"; }
        if (say) std::fprintf(stderr, "[park] flag %zu at %.0f %.0f %.0f: %s\n", f, X, Y, Z, why ? why : "gets a pole"); if (why) { gone[f] = 1; continue; }
        std::vector<Corner> c; const float ax = X - OX, az = Z - OZ, al = std::hypot(ax, az), top = Y + 9; const auto ring = [&](float r0, float y0, float r1, float y1) { for (int i = 0; i <= 8; i++) { const float an = i * (float)M_PI / 4, ex = std::cos(an), ez = std::sin(an), u = .5f + .48f * (ex * az - ez * ax) / al; c.push_back({{X + ex * r0, y0, Z + ez * r0}, u, .05f}); c.push_back({{X + ex * r1, y1, Z + ez * r1}, u, .95f}); } };
        ring(3, top, 5, ground - 6); const float R = 6, m = top + 4; for (int i = 0; i < 3; i++) { const float a = (float)M_PI * (.5f - i / 3.f), b = a - (float)M_PI / 3; ring(R * std::max(0.f, std::cos(a)), m + R * std::sin(a), R * std::max(0.f, std::cos(b)), m + R * std::sin(b)); }      // the pole and a ball on it
        std::vector<Corner> none(4, c[0]); if (!packet(d, k, none, {}, 0, chain.more) || !packet(d, k, c, {18, 36, 54}, 140, chain.more)) return;      // (the empty one: see lay)
    }
    if (!chain.more.empty()) {
        for (auto& t : P.refs[k.model]) if (t.second == k.chain) { const u32 v = pm::rd32(d, t.first - 4); if (v >> 28 == 3) chain.tags.push_back({t.first, (u32)t.second, v}); } if (chain.tags.empty()) return; chain.len = (chain.tags[0].words & 0xffff) * 16; Work* to = nullptr; for (auto& x : out) if (x.model == "mstadium.ord") to = &x; if (!to) { out.push_back({}); to = &out.back(); to->model = "mstadium.ord"; }
        to->chains.push_back(chain); if (to->sure.empty() && to->todo.empty()) for (auto& q : P.packets) if (q.model == k.model && std::fabs(pm::rdf(d, q.pos)) > 100) { for (int i = 0; i < 6; i++) { const float v = pm::rdf(d, q.pos + 4 * i); to->sure.push_back({q.pos + 4 * i + pm::DATA_AT, v, v}); } break; }
    }
    // The game keeps the flags twice: size and place (24 bytes each), and as matrices (64 bytes each, the place in the last row). One that is left out goes far below the ground
    if (std::count(gone.begin(), gone.end(), 1)) for (const size_t step : {24u, 64u}) { Work w; w.model = step == 24 ? "flags" : "flags' matrices"; w.list = true; for (size_t f = 0; f < F.size(); f++) for (size_t c = 0; c < 3; c++) { const float v = F[f][3 + c]; const size_t a = f * step + 4 * c; if (gone[f] && c == 1) w.todo.push_back({a, v, -20000}); else w.sure.push_back({a, v, v}); } out.push_back(w); }
}
std::vector<Work> plan(const std::vector<u8>& big) {
    std::vector<Work> r; Park P; if (!pm::open_big(big, P.f)) return r; pm::read_park(P, big, {"background0", "background1", "background2", "mounds", "mstadium", "seat", "removable", "camaligned", "jumbo", "track", "net", "alphablend"}, 1, false); apart(P, r); fill(P, r); flags(P, r);
    for (Work& w : r) w.sure.erase(std::remove_if(w.sure.begin(), w.sure.end(), [&](const Change& c) { for (auto& t : w.todo) if (t.at == c.at) return true; return false; }), w.sure.end()); return r;
}
}
std::string g_park_file; static bool s_reading = false; void park_note(const char* name) { if (!s_reading && !std::strstr(name, "LIGHTING") && !std::strstr(name, "CSASSETS") && !std::strstr(name, "STADIUMS")) { s_want = name; const char* q = std::strrchr(name, '/'); g_park_file = q ? q + 1 : name; } }      // g_park_file: whose ballpark it is, for the broadcast (bc_classic.inc)
// The ballpark's models are in memory as they are in the file, only addresses in them have changed: each is found by one of its numbers, sure by all of them. A few megabytes are looked through in every picture, for a
// minute at most, and every copy that is found gets its changes. More corners go to memory the game never uses: the lower end of the stack, 1 MB large, of which a few KB at the upper end are in use
extern bool g_opt_bigmem; static const u32 FREE_AT = 0x07f00000, FREE_END = 0x07f40000;
static bool give(Work& w, size_t base) {      // base: where the file would begin
    bool did = false; for (const Change& c : w.todo) { float q; std::memcpy(&q, g_ram + base + c.at, 4); if (q != c.from) return false; } for (const Change& c : w.sure) { float q; std::memcpy(&q, g_ram + base + c.at, 4); if (q != c.to && q != c.from) return false; }
    const size_t data = base + pm::DATA_AT; bool live = true; for (const Chain& c : w.chains) for (const Tag& t : c.tags) { u32 v[2]; std::memcpy(v, g_ram + data + t.at - 4, 8); if (v[0] != t.words || (v[1] & 0x0fffffff) != data + t.to) live = false; }
    for (const Change& c : w.todo) { std::memcpy(g_ram + base + c.at, &c.to, 4); did = true; } if (!live) return did;
    if (g_opt_bigmem) for (const Chain& c : w.chains) {
        const u32 len = c.len + (u32)c.more.size(); if (s_free + len > FREE_END || (len >> 4) > 0xffff) { rlog("park", "%s: no room for more walls", s_name.c_str()); break; } std::memcpy(g_ram + s_free, g_ram + data + c.from, c.len); std::memcpy(g_ram + s_free + c.len, c.more.data(), c.more.size());
        for (const Tag& t : c.tags) { const u32 v[2] = {(t.words & 0xffff0000u) | len >> 4, s_free + (t.to - (u32)c.from)}; std::memcpy(g_ram + data + t.at - 4, v, 8); } s_free += (len + 63) & ~63u; did = true;
    }
    return did;
}
void park_tick() {
    if (!s_want.empty()) {
        s_name.swap(s_want); s_want.clear(); std::vector<u8> b; s_work.clear(); s_wait = 0; if (s_plan.valid()) s_plan.wait(); s_reading = true; const bool got = iso_file_bytes(s_name.c_str(), b); s_reading = false; static const bool off = std::getenv("MVP_NOPARKFIX") != nullptr; if (!got || off) return;
        s_plan = std::async(std::launch::async, [b = std::move(b)] { extern void crowd_rows(const std::vector<u8>&); crowd_rows(b); return plan(b); }); return;
    }
    if (s_plan.valid() && s_plan.wait_for(std::chrono::seconds(0)) == std::future_status::ready) { s_work = s_plan.get(); s_free = FREE_AT; s_wait = s_work.empty() ? 0 : 60 * 60; if (std::getenv("MVP_PARKLOG")) for (auto& w : s_work) rlog("park", "%s: %s, %zu numbers to change, %zu walls to add", s_name.c_str(), w.model.c_str(), w.todo.size(), w.chains.size()); }
    if (!s_wait) return; s_wait--; bool all = true; for (const Work& w : s_work) all &= w.done; if (all) s_wait = std::min(s_wait, 60 * 10);      // (once everything is found, ten more seconds: there may be a second copy)
    for (Work& w : s_work) {
        const Change* f = nullptr; for (auto* v : {&w.sure, &w.todo}) for (const Change& c : *v) if (!f && std::fabs(c.from) > 1 && c.from == (v == &w.todo ? c.from : c.to)) f = &c; if (!f) continue; u32 key, key2; std::memcpy(&key, &f->from, 4); std::memcpy(&key2, &f->to, 4);
        const size_t end = std::min<size_t>(FREE_AT, w.next + (w.done ? 1 << 20 : 4 << 20)); size_t top = pm::DATA_AT; for (auto* v : {&w.sure, &w.todo}) for (const Change& c : *v) top = std::max(top, c.at + 4); for (const Chain& c : w.chains) top = std::max(top, c.from + c.len + pm::DATA_AT);
        for (size_t p = w.next; p < end; p += 4) { u32 v; std::memcpy(&v, g_ram + p, 4); if ((v != key && v != key2) || p < f->at || p - f->at + top > FREE_AT) continue; if (give(w, p - f->at)) { if (!w.done || std::getenv("MVP_PARKLOG")) rlog("park", "%s: %s put right (%zu numbers, %zu walls) at %zx", s_name.c_str(), w.model.c_str(), w.todo.size(), w.chains.size(), p - f->at); w.done = true; } } w.next = end >= FREE_AT ? 0 : end;
    }
}
