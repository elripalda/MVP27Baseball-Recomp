// Uniforms, drawn again sharp. Every school's jersey (pants, cap, helmet...) is the same piece of cloth in the game: the same folds and the same light, only the
// colours and what is sewn on differ. So a uniform picture = its flat colours x that light. The light is known (mods/x/textures/cloth.bin, tools/uniforms/cloth_shade.py);
// divided by it, what is left are a few flat colours, whose shapes are drawn at four times the size with clean edges, and then lit again.
// Nothing is made up: each edge goes where the soft edge of the game's picture says it is.
// what a man's picture shows, for the light on it (man_light in gs_gpu.cpp): 1 shirt, 2 trousers and socks, 3 cap, 4 batting helmet, 5 catcher's helmet, 6 wristband, 7 leather (gloves, shoes, gear), 8 skin, 9 the far man, all in one, 10 and 11 trousers with a sock below
struct ClothPiece { char name[5] = {}; int w = 0, h = 0; std::vector<float> light, look, fine; };
static std::vector<ClothPiece> s_cloth;
static void cloth_look(const float* lum, int w, int h, std::vector<float>& o) {          // the folds alone, whatever the colour
    std::vector<float> l((size_t)w * h), t((size_t)w * h), m((size_t)w * h); for (size_t i = 0; i < l.size(); i++) l[i] = std::log(lum[i] + 8.f);
    auto at = [](int i, int n) { return i < 0 ? -i : i >= n ? 2 * n - 2 - i : i; };
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { float s = 0; for (int k = -4; k <= 4; k++) s += l[(size_t)y * w + at(x + k, w)]; t[(size_t)y * w + x] = s / 9; }
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { float s = 0; for (int k = -4; k <= 4; k++) s += t[(size_t)at(y + k, h) * w + x]; m[(size_t)y * w + x] = s / 9; }
    o.resize(l.size()); double a = 0, n = 0; for (size_t i = 0; i < l.size(); i++) { o[i] = std::clamp(l[i] - m[i], -.25f, .25f); a += o[i]; } a /= (double)l.size(); for (float& v : o) { v -= (float)a; n += v * v; } const float r = 1 / (float)std::sqrt(n + 1e-9); for (float& v : o) v *= r;
}
static void cloth_load(const std::string& path) {
    if (const char* e = std::getenv("MVP_CLOTH")) if (*e == 48) return;
    FILE* f = std::fopen(path.c_str(), "rb"); if (!f) return; char m[4]; u32 n = 0; s_cloth.clear();
    if (std::fread(m, 1, 4, f) == 4 && !std::memcmp(m, "CLO2", 4) && std::fread(&n, 4, 1, f) == 1 && n < 64) while (n--) {
        ClothPiece p; u32 d[2]; if (std::fread(p.name, 1, 4, f) != 4 || std::fread(d, 4, 2, f) != 2 || d[0] > 1024 || d[1] > 1024 || !d[0] || !d[1]) break; p.w = (int)d[0]; p.h = (int)d[1]; const size_t c = (size_t)p.w * p.h; std::vector<u16> q(c * 18); if (std::fread(q.data(), 2, q.size(), f) != q.size()) break;
        p.light.resize(c); std::vector<float> l(c); for (size_t i = 0; i < c; i++) { p.light[i] = std::max(p.name[0] == 'l' && p.name[1] == 'e' && i / (size_t)p.w >= 25 && i / (size_t)p.w < 40 ? .12f : .35f, q[i] * .001f);      /* (the cut of a pocket is darker than any cloth) */ l[i] = q[c + i] * .15f; } p.fine.resize(c * 16); for (size_t i = 0; i < c * 16; i++) p.fine[i] = q[c * 2 + i] * .001f; cloth_look(l.data(), p.w, p.h, p.look); s_cloth.push_back(std::move(p));
    }
    std::fclose(f); rlog("tex", "%zu uniform pieces to draw sharp (%s)", s_cloth.size(), path.c_str());
}
const float* cloth_lie(int piece, int& w, int& h) { if (piece < 1 || piece > (int)s_cloth.size()) return nullptr; const ClothPiece& p = s_cloth[(size_t)piece - 1]; w = p.w * 4; h = p.h * 4; return p.fine.data(); }      // how the cloth lies, without what is printed on it (for the light: gs_gpu.cpp)
// Bold stripes and dark cloth hide the folds: which piece such a picture is, is written down (textures/uniforms/names.tbl: "NAM1", number, then {u64 key, name[4]})
static u64 cloth_key(const std::vector<u32>& px, size_t n);
static std::unordered_map<u64, int> s_named;
static void names_load(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb"); if (!f) return; char m[4]; u32 n = 0; if (std::fread(m, 1, 4, f) == 4 && !std::memcmp(m, "NAM1", 4) && std::fread(&n, 4, 1, f) == 1 && n < 100000) while (n--) { u8 e[12]; if (std::fread(e, 1, 12, f) != 12) break; u64 k; std::memcpy(&k, e, 8); for (size_t i = 0; i < s_cloth.size(); i++) if (!std::memcmp(s_cloth[i].name, e + 8, 4)) s_named[k] = (int)i + 1; }
    std::fclose(f);
}
static int cloth_piece(int w, int h, const std::vector<u32>& px) {        // 1 + its number, 0: no uniform
    bool any = false; for (const ClothPiece& p : s_cloth) any = any || (p.w == w && p.h == h); if ((!any && !std::getenv("MVP_MANTEX")) || px.size() < (size_t)w * h) return 0;
    if (any && !s_named.empty()) { auto it = s_named.find(cloth_key(px, (size_t)w * h)); if (it != s_named.end() && s_cloth[(size_t)it->second - 1].w == w && s_cloth[(size_t)it->second - 1].h == h) return it->second; }
    std::vector<float> l((size_t)w * h), o; for (size_t i = 0; i < l.size(); i++) l[i] = ((px[i] & 255) + (px[i] >> 8 & 255) + (px[i] >> 16 & 255)) / 3.f; cloth_look(l.data(), w, h, o);
    int b = 0; float best = .24f, all = 0; for (size_t i = 0; i < s_cloth.size(); i++) { const ClothPiece& p = s_cloth[i]; if (p.w != w || p.h != h) continue; float s = 0; for (size_t k = 0; k < o.size(); k++) s += o[k] * p.look[k]; all = std::max(all, s); if (s > best) { best = s; b = (int)i + 1; } }
    static const bool lg = std::getenv("MVP_CLOTHLOG") != nullptr; if (lg) std::fprintf(stderr, "[cloth] %dx%d %s %.2f\n", w, h, b ? s_cloth[(size_t)b - 1].name : "-", all);
    if (const char* dir = std::getenv("MVP_MANTEX")) { extern bool gs_write_png(const char*, const std::vector<u32>&, int, int); static int n = 0; std::vector<u32> q(px.begin(), px.begin() + (long)((size_t)w * h)); for (u32& c : q) c |= 0xff000000u; char f[256]; std::snprintf(f, sizeof f, "%s/%s_%03d_%dx%d.png", dir, b ? s_cloth[(size_t)b - 1].name : "other", n++, w, h); gs_write_png(f, q, w, h); }
    return b;
}
static u8 man_mat(int w, int h, const std::vector<u32>& px, int piece) {
    if (piece) { const char* n = s_cloth[(size_t)piece - 1].name; return !std::strcmp(n, "llod") ? 9 : !std::strcmp(n, "lega") ? 10 : !std::strcmp(n, "legb") ? 11 : !std::strncmp(n, "leg", 3) ? 2 : !std::strncmp(n, "hlm", 3) ? 4 : !std::strcmp(n, "hhlm") ? 5 : !std::strncmp(n, "hat", 3) ? 3 : 1; }
    const size_t N = (size_t)w * h; if (px.size() < N) return 0; size_t skin = 0, seen = 0; for (size_t i = 0; i < N; i++) { const int r = px[i] & 255, g = px[i] >> 8 & 255, b = px[i] >> 16 & 255; if (px[i] >> 24 < 8) continue; seen++; skin += r > g && g >= b && r > 40 && (r - b) * 100 > r * 14 && (r - b) * 100 < r * 78 && (r - g) * 100 < r * 52; }
    if (seen < N / 4) return 0; if (skin * 2 > seen) { if (w == 128 && h == 64) return 7; return 8; }      /* (a tan glove is the colour of skin) */
    if (N <= 256) return 6; return w == 128 && (h == 64 || h == 128) ? 7 : 0;
}
struct ClothRgb { float r = 0, g = 0, b = 0; };
static inline float rgb_d2(const ClothRgb& a, const ClothRgb& b) { const float x = a.r - b.r, y = a.g - b.g, z = a.b - b.b; return x * x + y * y + z * z; }
static inline float rgb_dim(const ClothRgb& c) { const float m = .42f + .58f * std::min(1.f, std::max({c.r, c.g, c.b}) / 235.f); return 1 / (m * m); }       // in the dark, less makes a difference
static inline float rgb_far(const ClothRgb& a, const ClothRgb& b) { return rgb_d2(a, b) * std::min(rgb_dim(a), rgb_dim(b)); }
// how much of each of the colours a dot has: one of them, or two along the line between them. Returns how far off that is.
static float cloth_split(const ClothRgb& q, const std::vector<ClothRgb>& pal, int& A, int& B, float& f) {
    const int K = (int)pal.size(); float be = 1e30f, real = 0; A = B = 0; f = 0; for (int x = 0; x < K; x++) { const float e = rgb_d2(q, pal[(size_t)x]); if (e < be) { be = real = e; A = B = x; f = 0; } }
    for (int x = 0; x < K; x++) for (int y = x + 1; y < K; y++) { const ClothRgb &p = pal[(size_t)x], &e = pal[(size_t)y]; const float dx = e.r - p.r, dy = e.g - p.g, dz = e.b - p.b, t = std::clamp(((q.r - p.r) * dx + (q.g - p.g) * dy + (q.b - p.b) * dz) / (dx * dx + dy * dy + dz * dz + 1e-6f), 0.f, 1.f), d = rgb_d2(q, {p.r + dx * t, p.g + dy * t, p.b + dz * t}), c = d + 90 + (x + y) * 4; if (c < be) { be = c; real = d; A = x; B = y; f = t; } }
    (void)real; return be;
}
static std::vector<ClothRgb> cloth_colours(std::vector<ClothRgb> a, int w, int h, const std::vector<u8>& cut) {      // cut: dots that are cut off at white, their colour is not to be trusted
    struct C { ClothRgb s; float n; ClothRgb c() const { return {s.r / n, s.g / n, s.b / n}; } }; std::vector<C> pal; std::vector<ClothRgb> X; const size_t N = (size_t)w * h;
    auto near4 = [&](int x, int y) { const ClothRgb& c = a[(size_t)y * w + x]; int n = 0; const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1}; for (int k = 0; k < 4; k++) { const int i = (x + dx[k] + w) % w, j = (y + dy[k] + h) % h; const ClothRgb& e = a[(size_t)j * w + i]; n += std::max({std::fabs(c.r - e.r), std::fabs(c.g - e.g), std::fabs(c.b - e.b)}) < 18; } return n; };
    for (size_t i = 0; i < N; i++) { const size_t k = (i * 40503u) % N; if (!cut[k] && near4((int)(k % w), (int)(k / w)) >= 3) X.push_back(a[k]); if (X.size() >= 20000) break; }       // (40503 is odd and no factor of the sizes: every dot once, in no order)
    if (X.empty()) X = a;
    for (const ClothRgb& c : X) { C* b = nullptr; float bd = 1000; for (C& p : pal) { const float d = rgb_far(p.c(), c); if (d < bd) { bd = d; b = &p; } } if (b) { b->s.r += c.r; b->s.g += c.g; b->s.b += c.b; b->n++; } else if (pal.size() < 60) pal.push_back({c, 1}); }
    std::sort(pal.begin(), pal.end(), [](const C& x, const C& y) { return x.n > y.n; }); while (!pal.empty() && pal.size() > 1 && pal.back().n < std::max(5.f, X.size() * .0007f)) pal.pop_back();
    // do they meet at an edge (within two dots it is the one, then the other), or does one fade into the other?
    auto edge = [&](const ClothRgb& p, const ClothRgb& q) { const float D = rgb_d2(p, q) * .13f; int hard = 0, soft = 0; for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) for (int k = 0; k < 2; k++) { const int i = x + (k ? 0 : 2), j = y + (k ? 2 : 0); if (i >= w || j >= h) continue; const ClothRgb &a_ = a[(size_t)y * w + x], &b_ = a[(size_t)j * w + i]; const float ap = rgb_d2(a_, p), aq = rgb_d2(a_, q), bp = rgb_d2(b_, p), bq = rgb_d2(b_, q); if ((ap < aq) == (bp < bq) || std::min(ap, aq) > D * 8 || std::min(bp, bq) > D * 8) continue; if (std::min(ap, aq) < D && std::min(bp, bq) < D) hard++; else soft++; } static const bool lg = std::getenv("MVP_CLOTHLOG") != nullptr; if (lg) std::fprintf(stderr, "[edge %.0f,%.0f,%.0f / %.0f,%.0f,%.0f: %d hard %d soft] ", p.r, p.g, p.b, q.r, q.g, q.b, hard, soft); return hard > 40 && hard > soft * .3f; };
    std::vector<C> keep; for (const C& p : pal) { bool same = false; for (const C& q : keep) { const ClothRgb a = q.c(), b = p.c(); const float t = (a.r * b.r + a.g * b.g + a.b * b.b) / (a.r * a.r + a.g * a.g + a.b * a.b + 1e-6f), off = rgb_d2(b, {a.r * t, a.g * t, a.b * t}), all = rgb_d2(a, b), k = std::min(rgb_dim(a), rgb_dim(b)); if (all * k < 3000) same = same || !(p.n > X.size() * .03f && ((all - off) * .6f + off * 6) * k >= 3000 && edge(a, b)); }      /* the same colour in more or less light, unless it is another hue with a clear edge */ if (!same) keep.push_back(p); }
    for (size_t i = keep.size(); i-- > 2;) { bool mix = false; const ClothRgb z = keep[i].c(); for (size_t x = 0; x < keep.size() && !mix; x++) for (size_t y = x + 1; y < keep.size() && !mix; y++) if (x != i && y != i) { const ClothRgb p = keep[x].c(), e = keep[y].c(); const float dx = e.r - p.r, dy = e.g - p.g, dz = e.b - p.b, t = ((z.r - p.r) * dx + (z.g - p.g) * dy + (z.b - p.b) * dz) / (dx * dx + dy * dy + dz * dz + 1e-6f); mix = t > .12f && t < .88f && rgb_d2(z, {p.r + t * dx, p.g + t * dy, p.b + t * dz}) < 500 && keep[i].n < keep[x].n * 1.2f && keep[i].n < std::max(keep[y].n * 2.5f, 1.f); } if (mix) keep.erase(keep.begin() + (long)i); }
    std::vector<ClothRgb> o; for (size_t i = 0; i < keep.size() && i < 5; i++) o.push_back(keep[i].c());
    for (int go = 0; go < 6 && o.size() < 8; go++) {                          // colours that are nowhere wider than a line (a gold edge around the letters)
        struct Q { ClothRgb c; float e; }; std::vector<Q> q; for (size_t i = (size_t)w; i < N; i++) { int A, B; float f; const float e = cloth_split(a[i], o, A, B, f); if (e * rgb_dim(a[i]) > 1900) q.push_back({a[i], e * rgb_dim(a[i])}); } if (q.size() < 14) break;
        std::vector<float> es; for (const Q& c : q) es.push_back(c.e); std::nth_element(es.begin(), es.begin() + (long)(es.size() * 4 / 5), es.end()); const float cut = es[es.size() * 4 / 5];
        auto median = [](const std::vector<ClothRgb>& v) { std::vector<float> r, g, b; for (const ClothRgb& c : v) { r.push_back(c.r); g.push_back(c.g); b.push_back(c.b); } auto m = [](std::vector<float>& x) { std::nth_element(x.begin(), x.begin() + (long)(x.size() / 2), x.end()); return x[x.size() / 2]; }; return ClothRgb{m(r), m(g), m(b)}; };
        std::vector<ClothRgb> far; for (const Q& c : q) if (c.e >= cut) far.push_back(c.c); const ClothRgb md = median(far); ClothRgb m0 = far[0]; for (const ClothRgb& c : far) if (rgb_d2(c, md) < rgb_d2(m0, md)) m0 = c; std::vector<ClothRgb> sel; for (const Q& c : q) if (rgb_far(c.c, m0) < 2600) sel.push_back(c.c); if (sel.size() < 12) break;
        const ClothRgb z = median(sel); bool shade = std::max({z.r, z.g, z.b}) < 100 && sel.size() < 60; for (const ClothRgb& p : o) { const float pp = p.r * p.r + p.g * p.g + p.b * p.b + 1e-6f, t = (z.r * p.r + z.g * p.g + z.b * p.b) / pp, hi = std::max({p.r, p.g, p.b}), lo = std::min({p.r, p.g, p.b}); const bool col = hi - lo > 40; shade = shade || (t > (col ? .25f : .5f) && t < (col ? 1.95f : 1.4f) && rgb_d2(z, {p.r * t, p.g * t, p.b * t}) < 900); }
        if (shade) { for (ClothRgb& c : a) if (rgb_far(c, z) < 2600) c = o[0]; continue; }      // (one we have, in more or less light)
        o.push_back(z);
    }
    static const bool lg = std::getenv("MVP_CLOTHLOG") != nullptr; if (lg) { for (const C& k : pal) std::fprintf(stderr, "(%.0f %.0f %.0f)x%.0f ", k.c().r, k.c().g, k.c().b, k.n); std::fprintf(stderr, "->"); for (const ClothRgb& k : o) std::fprintf(stderr, " %.0f,%.0f,%.0f", k.r, k.g, k.b); std::fprintf(stderr, "\n"); }
    return o;
}
// the uniform without its light: what is sewn and printed on it, in flat colours. a: as it is, g: a little smoothed (the threads of the cloth), but not over edges
static void cloth_flat(const TexData& t, std::vector<ClothRgb>& a, std::vector<ClothRgb>& g) {
    const ClothPiece& P = s_cloth[(size_t)t.cloth - 1]; const int w = t.w, h = t.h; const size_t N = (size_t)w * h; const float* S = P.light.data();
    a.resize(N); g.resize(N); for (size_t i = 0; i < N; i++) { const u32 c = t.px[i]; const float k = 1 / S[i]; a[i] = {std::min(300.f, (c & 255) * k), std::min(300.f, (c >> 8 & 255) * k), std::min(300.f, (c >> 16 & 255) * k)}; }
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { const ClothRgb& c = a[(size_t)y * w + x]; ClothRgb s; float n = 0; for (int j = -2; j <= 2; j++) for (int i = -2; i <= 2; i++) { const ClothRgb& e = a[(size_t)std::clamp(y + j, 0, h - 1) * w + std::clamp(x + i, 0, w - 1)]; const float d = std::fabs(c.r - e.r) + std::fabs(c.g - e.g) + std::fabs(c.b - e.b), v = std::exp(-d * d / 968.f - (i * i + j * j) / 8.f); s.r += e.r * v; s.g += e.g * v; s.b += e.b * v; n += v; } g[(size_t)y * w + x] = {s.r / n, s.g / n, s.b / n}; }
}
static std::vector<ClothRgb> cloth_pal(const TexData& t, const std::vector<ClothRgb>& g) { const ClothPiece& P = s_cloth[(size_t)t.cloth - 1]; std::vector<u8> cut(g.size()); for (size_t i = 0; i < g.size(); i++) { const u32 c = t.px[i]; cut[i] = P.light[i] > 1.02f && std::max({c & 255, c >> 8 & 255, c >> 16 & 255}) >= 250; } return cloth_colours(g, t.w, t.h, cut); }
// The network is shown the uniform with its colours pulled apart, so that a thin gold edge on cream is as plain to it as a black one on white: one and the same
// turn and stretch of the colour space for every dot (soft edges stay soft edges). spread: where each of the uniform's colours ends up.
struct ClothMap { float m[3][4]; std::vector<ClothRgb> spread; ClothRgb of(const ClothRgb& c) const { auto f = [&](int i) { return std::clamp(m[i][0] * c.r + m[i][1] * c.g + m[i][2] * c.b + m[i][3], 0.f, 255.f); }; return {f(0), f(1), f(2)}; } };
static ClothMap cloth_map(const std::vector<ClothRgb>& pal) {
    ClothMap o{}; const size_t K = pal.size(); std::vector<ClothRgb> C = pal; for (ClothRgb& c : C) c = {std::min(c.r, 255.f), std::min(c.g, 255.f), std::min(c.b, 255.f)}; const float D = 190;
    for (int go = 0; go < 200; go++) for (size_t i = 0; i < K; i++) for (size_t j = i + 1; j < K; j++) { const float d = std::sqrt(rgb_d2(C[i], C[j])) + 1e-3f; if (d >= D) continue; const float k = (D - d) / d * .08f; const ClothRgb e{(C[i].r - C[j].r) * k, (C[i].g - C[j].g) * k, (C[i].b - C[j].b) * k}; auto in = [](float v) { return std::clamp(v, 0.f, 255.f); }; C[i] = {in(C[i].r + e.r), in(C[i].g + e.g), in(C[i].b + e.b)}; C[j] = {in(C[j].r - e.r), in(C[j].g - e.g), in(C[j].b - e.b)}; }
    // least squares, held back towards leaving the colours as they are
    double A[4][4] = {}, B[4][3] = {}; const double L = .10 * (double)K * 80 * 80; ClothRgb mean; for (const ClothRgb& c : pal) { mean.r += c.r / K; mean.g += c.g / K; mean.b += c.b / K; }
    for (size_t k = 0; k < K; k++) { const double v[4] = {pal[k].r - mean.r, pal[k].g - mean.g, pal[k].b - mean.b, 1}, t[3] = {C[k].r, C[k].g, C[k].b}; for (int i = 0; i < 4; i++) { for (int j = 0; j < 4; j++) A[i][j] += v[i] * v[j]; for (int j = 0; j < 3; j++) B[i][j] += v[i] * t[j]; } }
    for (int i = 0; i < 3; i++) { A[i][i] += L; B[i][i] += L; } A[3][3] += 1e-6;
    for (int i = 0; i < 4; i++) { int p = i; for (int j = i + 1; j < 4; j++) if (std::fabs(A[j][i]) > std::fabs(A[p][i])) p = j; for (int j = 0; j < 4; j++) std::swap(A[i][j], A[p][j]); for (int j = 0; j < 3; j++) std::swap(B[i][j], B[p][j]); for (int j = 0; j < 4; j++) if (j != i) { const double f = A[j][i] / A[i][i]; for (int q = 0; q < 4; q++) A[j][q] -= f * A[i][q]; for (int q = 0; q < 3; q++) B[j][q] -= f * B[i][q]; } }
    for (int c = 0; c < 3; c++) { double t = B[3][c] / A[3][3]; for (int i = 0; i < 3; i++) { o.m[c][i] = (float)(B[i][c] / A[i][i]); t -= B[i][c] / A[i][i] * (i == 0 ? mean.r : i == 1 ? mean.g : mean.b); } o.m[c][3] = (float)t; }
    for (const ClothRgb& c : pal) o.spread.push_back(o.of(c)); return o;
}
static std::vector<u8> cloth_signal(const std::vector<ClothRgb>& g, const ClothMap& m) { std::vector<u8> o(g.size() * 3); for (size_t i = 0; i < g.size(); i++) { const ClothRgb c = m.of(g[i]); o[i * 3] = (u8)(c.r + .5f); o[i * 3 + 1] = (u8)(c.g + .5f); o[i * 3 + 2] = (u8)(c.b + .5f); } return o; }
// The same uniform drawn four times as large by the small upscaling network (upscale.inc), then cleaned: every dot becomes one of the uniform's own colours, or
// at an edge a mix of the two that meet there; then it is lit again.
static std::shared_ptr<HiData> cloth_drawn(const TexData& t, const std::vector<u8>& big /* rgb, 4w x 4h */) {
    const ClothPiece& P = s_cloth[(size_t)t.cloth - 1]; const int w = t.w, h = t.h, X = 4, W = w * X, H = h * X; const size_t N = (size_t)w * h, M = N * 16; if (big.size() < M * 3) return nullptr;
    std::vector<ClothRgb> a, g; cloth_flat(t, a, g); const std::vector<ClothRgb> pal = cloth_pal(t, g); const int K = (int)pal.size(); const std::vector<ClothRgb> sig = cloth_map(pal).spread;
    // the light that is left over (as in cloth_make)
    std::vector<float> left(N, 1.f), t0(N); for (size_t i = 0; i < N; i++) { int A, B; float f; cloth_split(g[i], pal, A, B, f); const ClothRgb &p = pal[(size_t)A], &q = pal[(size_t)B]; const float was = p.r + p.g + p.b + (q.r + q.g + q.b - p.r - p.g - p.b) * f; left[i] = std::clamp((a[i].r + a[i].g + a[i].b + 30) / (was + 30), .75f, 1.25f); }
    { std::vector<float> m(N); for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { float v[49]; int n = 0; for (int j = -3; j <= 3; j++) for (int i = -3; i <= 3; i++) v[n++] = left[(size_t)std::clamp(y + j, 0, h - 1) * w + std::clamp(x + i, 0, w - 1)]; std::nth_element(v, v + 24, v + 49); m[(size_t)y * w + x] = v[24]; }
      const int R = 6; float k[13], n = 0; for (int i = -R; i <= R; i++) n += k[i + R] = std::exp(-i * i / 10.f); for (float& e : k) e /= n; for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { float r = 0; for (int i = -R; i <= R; i++) r += k[i + R] * m[(size_t)y * w + std::clamp(x + i, 0, w - 1)]; t0[(size_t)y * w + x] = r; } for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { float r = 0; for (int i = -R; i <= R; i++) r += k[i + R] * t0[(size_t)std::clamp(y + i, 0, h - 1) * w + x]; left[(size_t)y * w + x] = r; } }
    const ClothMap mp = cloth_map(pal); float iv[3][3]; { const auto& m = mp.m; const float det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]), k = 1 / (std::fabs(det) < 1e-4f ? 1e-4f : det); for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) { const int a1 = (j + 1) % 3, a2 = (j + 2) % 3, b1 = (i + 1) % 3, b2 = (i + 2) % 3; iv[i][j] = (m[a1][b1] * m[a2][b2] - m[a1][b2] * m[a2][b1]) * k; } }
    auto r = std::make_shared<HiData>(); r->w = W; r->h = H; r->sx = r->sy = (float)X; r->replacement = r->guess = true; r->px.resize(M);
    for (int y = 0; y < H; y++) {
        const float fy = (y + .5f) / X - .5f; const int y0 = std::max(0, (int)std::floor(fy)), y1 = std::min(h - 1, y0 + 1); const float wy = std::clamp(fy - y0, 0.f, 1.f);
        for (int x = 0; x < W; x++) {
            const size_t i = (size_t)y * W + x; const float fx = (x + .5f) / X - .5f; const int x0 = std::max(0, (int)std::floor(fx)), x1 = std::min(w - 1, x0 + 1); const float wx = std::clamp(fx - x0, 0.f, 1.f); auto mix = [&](auto f) { return (f((size_t)y0 * w + x0) * (1 - wx) + f((size_t)y0 * w + x1) * wx) * (1 - wy) + (f((size_t)y1 * w + x0) * (1 - wx) + f((size_t)y1 * w + x1) * wx) * wy; };
            const ClothRgb c{(float)big[i * 3], (float)big[i * 3 + 1], (float)big[i * 3 + 2]}; int A, B; float f; cloth_split(c, sig, A, B, f); const ClothRgb &sa = sig[(size_t)A], &sb = sig[(size_t)B]; const float real = std::sqrt(rgb_d2(c, {sa.r + (sb.r - sa.r) * f, sa.g + (sb.g - sa.g) * f, sa.b + (sb.b - sa.b) * f}));
            f = std::clamp(.5f + (f - .5f) * 1.35f, 0.f, 1.f); if (A == B) f = 0; const ClothRgb &p = pal[(size_t)A], &e = pal[(size_t)B]; ClothRgb o{p.r + (e.r - p.r) * f, p.g + (e.g - p.g) * f, p.b + (e.b - p.b) * f};
            const float bad = std::clamp((real - 22) / 40, 0.f, .85f); if (bad > 0) { const float q[3] = {c.r - mp.m[0][3], c.g - mp.m[1][3], c.b - mp.m[2][3]}; auto z = [&](int k) { return std::clamp(iv[k][0] * q[0] + iv[k][1] * q[1] + iv[k][2] * q[2], 0.f, 265.f); }; o = {o.r + (z(0) - o.r) * bad, o.g + (z(1) - o.g) * bad, o.b + (z(2) - o.b) * bad}; }
            const float s = P.fine[i] * mix([&](size_t k) { return left[k]; }); auto u = [&](float c) { return (u32)std::clamp(c * s + .5f, 0.f, 255.f); }; r->px[i] = u(o.r) | u(o.g) << 8 | u(o.b) << 16 | (u32)std::clamp(mix([&](size_t k) { return (float)(t.px[k] >> 24); }) + .5f, 0.f, 255.f) << 24;
        }
    }
    return r;
}
// Uniforms drawn at eight times the size beforehand (tools/uniforms/draw.py): lettering, stripes and collar clean, the makers', conferences' and schools' marks from
// their own files. mods/x/textures/uniforms/*.dat: "UNI1", number, then for each {u64 key of the game's picture, u32 place, size, flags (1: front and back mirrored)};
// behind them PNGs without the light; where they are transparent the picture is drawn as before.
struct UniDrawn { u32 file, at, size, flags; };
static std::unordered_map<u64, UniDrawn> s_drawn; static std::vector<std::string> s_drawn_files;
static u64 cloth_key(const std::vector<u32>& px, size_t n) { u64 h = 1469598103934665603ull; for (size_t i = 0; i < n; i++) { h ^= px[i] & 0xffffff; h *= 1099511628211ull; } return h; }
static void drawn_load(const std::string& dir) {
    names_load(dir + "/names.tbl");
    std::error_code ec; std::vector<std::string> v; for (const auto& e : std::filesystem::directory_iterator(dir, ec)) if (e.path().extension() == ".dat") v.push_back(e.path().string()); std::sort(v.begin(), v.end());
    for (const std::string& p : v) { FILE* f = std::fopen(p.c_str(), "rb"); if (!f) continue; char m[4]; u32 n = 0; if (std::fread(m, 1, 4, f) == 4 && !std::memcmp(m, "UNI1", 4) && std::fread(&n, 4, 1, f) == 1 && n < 100000) { std::vector<u32> q((size_t)n * 5); if (std::fread(q.data(), 20, n, f) == n) { for (u32 i = 0; i < n; i++) { const u32* e = &q[(size_t)i * 5]; s_drawn[e[0] | (u64)e[1] << 32] = {(u32)s_drawn_files.size(), e[2], e[3], e[4]}; } s_drawn_files.push_back(p); } } std::fclose(f); }
    if (!s_drawn.empty()) rlog("tex", "%zu uniform pictures drawn beforehand", s_drawn.size());
}
static std::shared_ptr<HiData> cloth_make(const TexData& t);
bool picture_from_memory(const u8* d, size_t n, std::vector<u32>& px, int& w, int& h);      // (soundtrack.cpp)
static std::shared_ptr<HiData> cloth_beforehand(const TexData& t) {
    if (s_drawn.empty()) return nullptr; const size_t N = (size_t)t.w * t.h; u64 key = cloth_key(t.px, N); auto it = s_drawn.find(key); const char* const nm = s_cloth[(size_t)t.cloth - 1].name;
    int fx0 = 0, fx1 = 0, fy0 = 0; if (it == s_drawn.end() && t.w == 128 && t.h == 64 && (!std::strncmp(nm, "hat", 3) || !std::strncmp(nm, "hlm", 3))) {       // men who are drawn in a mirror: the game turns the emblem's part of the picture round, so that it reads right
        const bool cap = nm[1] == 'a'; fx0 = cap ? 70 : 2; fx1 = cap ? 127 : 63; fy0 = cap ? 16 : 0; std::vector<u32> q(t.px.begin(), t.px.begin() + (long)N); for (int y = fy0; y < 64; y++) std::reverse(q.begin() + y * 128 + fx0, q.begin() + y * 128 + fx1); key = cloth_key(q, N); it = s_drawn.find(key); if (it == s_drawn.end()) fx1 = 0; }
    static const bool lg = std::getenv("MVP_CLOTHLOG") != nullptr; if (lg) std::fprintf(stderr, "[cloth] %s %016llx %s\n", nm, (unsigned long long)key, it == s_drawn.end() ? "not drawn beforehand" : "drawn beforehand"); if (it == s_drawn.end()) return nullptr;
    std::vector<u8> b(it->second.size); FILE* f = std::fopen(s_drawn_files[it->second.file].c_str(), "rb"); if (!f) return nullptr; const bool ok = !std::fseek(f, (long)it->second.at, SEEK_SET) && std::fread(b.data(), 1, b.size(), f) == b.size(); std::fclose(f); if (!ok) return nullptr;
    int W = 0, H = 0; std::vector<u32> pic; if (!picture_from_memory(b.data(), b.size(), pic, W, H)) return nullptr; const int w = t.w, h = t.h, X = W / w; if (X < 1 || X > 16 || W != w * X || H != h * X) return nullptr;
    const u32* q = pic.data(); bool holes = false; for (size_t i = 0, n = (size_t)W * H; i < n && !holes; i++) holes = q[i] >> 24 < 255; const std::shared_ptr<HiData> under = holes ? cloth_make(t) : nullptr;
    const ClothPiece& P = s_cloth[(size_t)t.cloth - 1]; auto r = std::make_shared<HiData>(); r->w = W; r->h = H; r->sx = r->sy = (float)X; r->replacement = true; r->px.resize((size_t)W * H); const bool mir = it->second.flags & 1;
    std::vector<int> x0((size_t)W), x1((size_t)W); std::vector<float> wx((size_t)W); const int lw = w * 4, lh = h * 4; for (int x = 0; x < W; x++) { const float f = (x + .5f) * 4 / X - .5f; const int a = (int)std::floor(f); x0[(size_t)x] = std::clamp(a, 0, lw - 1); x1[(size_t)x] = std::clamp(a + 1, 0, lw - 1); wx[(size_t)x] = f - a; }
    std::vector<float> row((size_t)W);
    for (int y = 0; y < H; y++) {
        const float f = (y + .5f) * 4 / X - .5f; const int a = (int)std::floor(f); const float wy = f - a, *l0 = &P.fine[(size_t)std::clamp(a, 0, lh - 1) * lw], *l1 = &P.fine[(size_t)std::clamp(a + 1, 0, lh - 1) * lw]; u32* o = &r->px[(size_t)y * W];
        for (int x = 0; x < W; x++) { const int i = x0[(size_t)x], j = x1[(size_t)x]; const float k = wx[(size_t)x]; row[(size_t)x] = (l0[i] + (l0[j] - l0[i]) * k) * (1 - wy) + (l1[i] + (l1[j] - l1[i]) * k) * wy; }
        for (int x = 0; x < W; x++) {
            int sx = x; if (fx1 && y >= fy0 * X && x >= fx0 * X && x < fx1 * X) sx = (fx0 + fx1) * X - 1 - x; if (mir && y < H / 2) sx = x < W / 2 ? W / 2 - 1 - x : W + W / 2 - 1 - x; const u32 d = q[(size_t)y * W + sx]; const float s = row[(size_t)x]; auto u = [&](int sh) { return (int)std::min(255.f, (d >> sh & 255) * s + .5f); };
            int R = u(0), G = u(8), B = u(16); const int al = d >> 24; if (al < 255 && under) { const u32 e = under->px[(size_t)(y * under->h / H) * under->w + (size_t)(x * under->w / W)]; auto m = [&](int v, int sh) { return (v * al + (int)(e >> sh & 255) * (255 - al) + 127) / 255; }; R = m(R, 0); G = m(G, 8); B = m(B, 16); }
            o[x] = (u32)R | (u32)G << 8 | (u32)B << 16 | (t.px[(size_t)(y / X) * w + (size_t)(x / X)] & 0xff000000u);
        }
    }
    return r;
}
static std::shared_ptr<HiData> cloth_make(const TexData& t) {
    const ClothPiece& P = s_cloth[(size_t)t.cloth - 1]; const int w = t.w, h = t.h, X = 4, W = w * X, H = h * X; const size_t N = (size_t)w * h; const float* S = P.light.data();
    std::vector<ClothRgb> a, g; cloth_flat(t, a, g);
    std::vector<u8> cut(N); for (size_t i = 0; i < N; i++) { const u32 c = t.px[i]; cut[i] = S[i] > 1.02f && std::max({c & 255, c >> 8 & 255, c >> 16 & 255}) >= 250; }
    const std::vector<ClothRgb> pal = cloth_colours(g, w, h, cut); const int K = (int)pal.size(), C = K + 3;                       // for each dot: its colours, then the light, what is left over, the alpha
    std::vector<float> line(N, 0.f), one(N * K, 0.f), c0(N * C, 0.f), left(N), off(N), t0(N); for (size_t i = 0; i < N; i++) { int A, B; float f; const float e = cloth_split(g[i], pal, A, B, f); c0[i * C + A] += 1 - f; c0[i * C + B] += f; off[i] = std::sqrt(e); const ClothRgb &p = pal[(size_t)A], &q = pal[(size_t)B]; const float was = p.r + p.g + p.b + (q.r + q.g + q.b - p.r - p.g - p.b) * f; left[i] = std::clamp((a[i].r + a[i].g + a[i].b + 30) / (was + 30), .6f, 1.4f); c0[i * C + K] = S[i]; c0[i * C + K + 2] = (float)(t.px[i] >> 24); }
    {   // what is left over: its middle value of 25, then softly
        std::vector<float> m(N); for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { float v[25]; int n = 0; for (int j = -2; j <= 2; j++) for (int i = -2; i <= 2; i++) v[n++] = left[(size_t)std::clamp(y + j, 0, h - 1) * w + std::clamp(x + i, 0, w - 1)]; std::nth_element(v, v + 12, v + 25); m[(size_t)y * w + x] = v[12]; }
        auto soft = [&](std::vector<float>& v, float s) { const int R = (int)std::ceil(s * 2.5f); std::vector<float> k((size_t)R * 2 + 1); float n = 0; for (int i = -R; i <= R; i++) n += k[(size_t)(i + R)] = std::exp(-i * i / (2 * s * s)); for (float& e : k) e /= n; for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { float r = 0; for (int i = -R; i <= R; i++) r += k[(size_t)(i + R)] * v[(size_t)y * w + std::clamp(x + i, 0, w - 1)]; t0[(size_t)y * w + x] = r; } for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { float r = 0; for (int i = -R; i <= R; i++) r += k[(size_t)(i + R)] * t0[(size_t)std::clamp(y + i, 0, h - 1) * w + x]; v[(size_t)y * w + x] = r; } };
        // where one colour fades into the other over many dots there is no edge to draw: a light spot on the cloth, which stays as it is
        // (a thin line stands out from both its sides and is one all the same, however pale)
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { float r = 0; const int dx[4] = {2, 0, 2, 2}, dy[4] = {0, 2, 2, -2}; for (int k = 0; k < 4; k++) { const int x0 = x - dx[k], x1 = x + dx[k], y0 = y - dy[k], y1 = y + dy[k]; if (x0 < 0 || x1 >= w || std::min(y0, y1) < 0 || std::max(y0, y1) >= h) continue; for (int c = 0; c < K; c++) { const float v = c0[((size_t)y * w + x) * C + c] - std::max(c0[((size_t)y0 * w + x0) * C + c], c0[((size_t)y1 * w + x1) * C + c]); float& o = one[((size_t)y * w + x) * K + c]; o = std::max(o, v); r = std::max(r, v); } } line[(size_t)y * w + x] = r; }
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { const size_t i = (size_t)y * w + x; float most = 0; for (int c = 0; c < K; c++) most = std::max(most, c0[i * C + c]); const float imp = std::clamp((.95f - most) / .15f, 0.f, 1.f); if (imp <= 0) continue; float R = 0; for (int c = 0; c < K; c++) { float lo = 1, hi = 0; for (int j = -2; j <= 2; j++) for (int q = -2; q <= 2; q++) { const float e = c0[((size_t)std::clamp(y + j, 0, h - 1) * w + std::clamp(x + q, 0, w - 1)) * C + c]; lo = std::min(lo, e); hi = std::max(hi, e); } R = std::max(R, hi - lo); } for (int j = -1; j <= 1; j++) for (int q = -1; q <= 1; q++) R = std::max(R, 2.2f * line[(size_t)std::clamp(y + j, 0, h - 1) * w + std::clamp(x + q, 0, w - 1)]); off[i] = std::max(off[i], 60 * imp * std::clamp((.42f - R) / .14f, 0.f, 1.f)); }
        if (!std::strcmp(P.name, "llod")) for (int y = h / 2; y < h; y++) for (int x = w / 2; x < w; x++) if (y < h * 7 / 8 || x < w * 3 / 4) off[(size_t)y * w + x] = 60;      // (a catcher's gear on the far man: many small shades, nothing to draw)
        soft(m, 1.6f); soft(off, 1.2f); for (size_t i = 0; i < N; i++) c0[i * C + K + 1] = m[i];
    }
    std::vector<float> top(N * K), lin(N * K); for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) for (int c = 0; c < K; c++) { float m = 0, r = 0; for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) { const size_t e = (size_t)std::clamp(y + j, 0, h - 1) * w + std::clamp(x + i, 0, w - 1); m = std::max(m, c0[e * C + c]); r = std::max(r, one[e * K + c]); } top[((size_t)y * w + x) * K + c] = m; lin[((size_t)y * w + x) * K + c] = m < .15f || m > .97f ? 0 : std::clamp((m - .15f) * 10, 0.f, 1.f) * std::clamp((r / m - .3f) * 4, 0.f, 1.f); }
    float kn[4][8]; int kb[4]; for (int i = 0; i < 4; i++) { const float p = (i + .5f) / X - .5f; kb[i] = (int)std::floor(p) - 3; float s = 0; for (int j = 0; j < 8; j++) { float v = 0; for (int u = -12; u <= 12; u++) { const float d = u * .1f; v += cubic_w(p - (kb[i] + j) - d) * std::exp(-d * d / (2 * .46f * .46f)); } kn[i][j] = v; s += v; } for (float& e : kn[i]) e /= s; }
    auto r = std::make_shared<HiData>(); r->w = W; r->h = H; r->sx = r->sy = (float)X; r->replacement = r->guess = true; r->px.resize((size_t)W * H);
    // row by row: each source row once across, the last eight are kept
    std::vector<std::vector<float>> row((size_t)h); auto across = [&](int y) -> const std::vector<float>& { std::vector<float>& o = row[(size_t)y]; if (o.empty()) { o.assign((size_t)W * C, 0.f); const float* src = &c0[(size_t)y * w * C]; for (int x = 0; x < W; x++) { const int i = x % X, b = x / X + kb[i]; float* d = &o[(size_t)x * C]; for (int j = 0; j < 8; j++) { const float* s = src + (size_t)std::clamp(b + j, 0, w - 1) * C; const float k = kn[i][j]; for (int c = 0; c < C; c++) d[c] += k * s[c]; } } } return o; };
    std::vector<float> v((size_t)W * C);
    for (int y = 0; y < H; y++) {
        const int i = y % X, b = y / X + kb[i]; std::fill(v.begin(), v.end(), 0.f); for (int j = 0; j < 8; j++) { const std::vector<float>& s = across(std::clamp(b + j, 0, h - 1)); const float k = kn[i][j]; for (size_t n = 0; n < v.size(); n++) v[n] += k * s[n]; } if (b > 0) std::vector<float>().swap(row[(size_t)b - 1]);
        const float fy = (y + .5f) / X - .5f; const int y0 = std::max(0, (int)std::floor(fy)), y1 = std::min(h - 1, y0 + 1); const float wy = std::clamp(fy - y0, 0.f, 1.f);
        for (int x = 0; x < W; x++) {
            const float* q = &v[(size_t)x * C]; const float fx = (x + .5f) / X - .5f; const int x0 = std::max(0, (int)std::floor(fx)), x1 = std::min(w - 1, x0 + 1); const float wx = std::clamp(fx - x0, 0.f, 1.f);
            const size_t i00 = (size_t)y0 * w + x0, i01 = (size_t)y0 * w + x1, i10 = (size_t)y1 * w + x0, i11 = (size_t)y1 * w + x1; auto mix = [&](float p, float e, float s, float z) { return (p * (1 - wx) + e * wx) * (1 - wy) + (s * (1 - wx) + z * wx) * wy; };
            // a thin line covers no dot whole: it is measured by its own strongest dot, and what lies under it gives way
            int A = 0, B = -1; float va = 1, vb = -1, pale = 1, pb = 1; for (int c = 1; c < K; c++) if (q[c] > q[A]) A = c;
            if (q[A] < .985f) {
                float n[8], o_[8], g[8]; for (int c = 0; c < K; c++) { n[c] = q[c]; o_[c] = 1; g[c] = mix(lin[i00 * K + c], lin[i01 * K + c], lin[i10 * K + c], lin[i11 * K + c]); if (g[c] > .01f) { const float m = std::max(.10f, mix(top[i00 * K + c], top[i01 * K + c], top[i10 * K + c], top[i11 * K + c])); n[c] /= 1 + (m - 1) * g[c]; o_[c] = std::min(1.f, 1 + (m * 1.55f - 1) * g[c]); } }
                for (int c = 0; c < K; c++) if (g[c] > .01f && q[c] < .95f) { const float k = std::max(0.f, (1 - n[c]) / (1 - q[c])); for (int e = 0; e < K; e++) if (e != c && g[e] < g[c]) n[e] *= k; }
                va = -1; A = -1; for (int c = 0; c < K; c++) if (n[c] > va) { vb = va; B = A; pb = pale; va = n[c]; A = c; pale = o_[c]; } else if (n[c] > vb) { vb = n[c]; B = c; pb = o_[c]; }
            }
            float f = B < 0 || vb < 0 ? 1 : std::clamp(.5f + (va - vb) * 2.2f, .5f, 1.f); const float l = q[K + 1]; if (B >= 0) f = pale < pb ? f * pale : 1 - (1 - f) * pb;      /* a line that covers a third of a dot is as strong as that */ const ClothRgb &p = pal[(size_t)A], &e = pal[(size_t)(B < 0 ? A : B)]; ClothRgb o{(p.r * f + e.r * (1 - f)) * l, (p.g * f + e.g * (1 - f)) * l, (p.b * f + e.b * (1 - f)) * l};
            const float bad = std::clamp((mix(off[i00], off[i01], off[i10], off[i11]) - 26) / 22, 0.f, 1.f); if (bad > 0) { const ClothRgb m{mix(a[i00].r, a[i01].r, a[i10].r, a[i11].r), mix(a[i00].g, a[i01].g, a[i10].g, a[i11].g), mix(a[i00].b, a[i01].b, a[i10].b, a[i11].b)}; o = {o.r + (m.r - o.r) * bad, o.g + (m.g - o.g) * bad, o.b + (m.b - o.b) * bad}; }
            const float s = P.fine[(size_t)y * W + x]; auto u = [&](float c) { return (u32)std::clamp(c * s + .5f, 0.f, 255.f); }; r->px[(size_t)y * W + x] = u(o.r) | u(o.g) << 8 | u(o.b) << 16 | (u32)std::clamp(q[K + 2] + .5f, 0.f, 255.f) << 24;
        }
    }
    return r;
}
