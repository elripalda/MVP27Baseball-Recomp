// The Classic Presentation (setting scorebug 1): the network's look of about 2006 to 2010, from Ripalda's layered files (tools/espn/classic_art.py cuts them into pieces: teams/bc_c*.png) with
// the movements of his recordings, read off picture by picture: glass rings turning around a panel that comes together, blue lights, gold streaks along the edges.
// A sheet is one of his files; a point p of it lies at X + p * s on 1920 x 1080. Times are seconds since the element came.
struct ClArt { const char* n; short x, y, w, h; };
static const ClArt CL_ART[] = {
#include "bc_classic_art.inc"
};
static const ClArt& cl_at(const char* n) { static const ClArt none = {"", 0, 0, 1, 1}; for (const ClArt& a : CL_ART) if (!std::strcmp(a.n, n)) return a; return none; }
int g_look = -1;                                                       // the look this start of the game has its layouts for (ee_runtime.cpp); the setting can be changed meanwhile
static bool classic() { return (g_look < 0 ? g_settings.scorebug : g_look) == 1; }
struct ClTown { std::string name, city, st; float x = -1, y = -1; }; static std::map<std::string, ClTown> s_places; static std::map<int, std::array<std::string, 2>> s_states; struct ClLand { std::string st; std::vector<float> p; }; static std::vector<ClLand> s_land;      // a ballpark by its file: name, city, state; a state by its number; the outlines of the map
static void cl_load(const std::string& dir) {
    s_places.clear(); s_states.clear(); s_land.clear(); char l[400]; 
    if (FILE* f = fopen((dir + "places.txt").c_str(), "rb")) { while (fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n")] = 0; std::vector<std::string> v; std::string s = l; for (size_t i; (i = s.find('|')) != std::string::npos; s = s.substr(i + 1)) v.push_back(s.substr(0, i)); v.push_back(s); if (v.size() >= 4) s_places[v[0]] = {v[1], v[2], v[3], v.size() > 5 ? (float)std::atof(v[4].c_str()) : -1, v.size() > 5 ? (float)std::atof(v[5].c_str()) : -1}; else if (v.size() == 3 && v[0][0] == '=') s_states[std::atoi(v[0].c_str() + 1)] = {v[1], v[2]}; } fclose(f); }
    if (FILE* f = fopen((dir + "states.txt").c_str(), "rb")) { std::string t; char b[4096]; for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0;) t.append(b, n); fclose(f); for (size_t i = 0; i + 4 < t.size();) { size_t e = t.find('\n', i); if (e == std::string::npos) e = t.size(); ClLand L; L.st = t.substr(i, 2); const char* q = t.c_str() + i + 2; const char* const z = t.c_str() + e; while (q < z) { char* w = nullptr; const float v = std::strtof(q, &w); if (w == q || w > z) break; L.p.push_back(v); q = w; } if (L.p.size() >= 6) s_land.push_back(std::move(L)); i = e + 1; } }
}
std::string bc_state(int n, bool letters) { auto i = s_states.find(n); return i == s_states.end() ? "" : i->second[letters ? 1 : 0]; }
bool bc_place(const std::string& file, BcGame& g) { std::string k = file.substr(0, 4); for (char& c : k) c = (char)std::tolower((unsigned char)c); auto i = s_places.find(k); if (i == s_places.end()) return false; const ClTown& t = i->second; g.venue = t.name; g.city = t.city; g.state = t.st; g.spot[0] = t.x; g.spot[1] = t.y; return true; }
// ---- what is painted on the sheets
static const uint32_t CLW = 0xf6f6f4, CLK = 0x0e0e10, CLY = 0xf4d634;
static void cl_art(BcCanvas& c, const char* n, float dx = 0, float dy = 0, float a = 1) { const ClArt& A = cl_at(n); c.image(kit((std::string("c") + n).c_str()), A.x + dx, A.y + dy, A.w, A.h, a); }
// a bezel made longer (or shorter): its ends keep their shape, only the middle is drawn out. cut: how much of either end stays
static void cl_wide(BcCanvas& c, const char* n, float dx, float dy, float w, float cut) {
    const ClArt& A = cl_at(n); const BcPic& p = kit((std::string("c") + n).c_str()); if (p.w < 1) return; if (std::fabs(w - A.w) < 1) { cl_art(c, n, dx, dy); return; } const float x = A.x + dx, z = (float)p.w / A.w; const int k = (int)(cut * z);
    auto part = [&](int u0, int u1) { BcPic q; q.w = u1 - u0; q.h = p.h; q.px.resize((size_t)q.w * q.h); for (int y = 0; y < q.h; y++) std::memcpy(&q.px[(size_t)y * q.w], &p.px[(size_t)y * p.w + u0], (size_t)q.w * 4); return q; };
    c.image(part(0, k), x, A.y + dy, cut, A.h); c.image(part(k, p.w - k), x + cut, A.y + dy, w - 2 * cut, A.h); c.image(part(p.w - k, p.w), x + w - cut, A.y + dy, cut, A.h);
}
// letters by the height of their capitals. One that is too wide is set narrower, then in the lighter face, as Ripalda did with S CAROLINA. at: -1 it begins at x, 0 around x, 1 it ends there. Gives how wide it became
static float cl_cap(const char* f) { static std::map<std::string, float> known; static std::mutex mx; std::lock_guard<std::mutex> l(mx); auto i = known.find(f); if (i != known.end()) return i->second; float h = 700; if (const BcFace* F = face(f)) { auto g = F->g.find('H'); if (g != F->g.end()) { h = 0; for (auto& c : g->second.c) for (size_t k = 1; k < c.size(); k += 2) h = std::max(h, c[k]); h = h / F->em * 1000; } } return known[f] = h; }
static float cl_text(BcCanvas& c, const char* f, float x, float base, float cap, const std::string& s, uint32_t rgb = CLW, float most = 1e6f, int at = -1, float aspect = 1, float shade = 1) {
    if (s.empty()) return 0; BcFont t = {f, cap / cl_cap(f) * 1000, aspect, 0, rgb}; float w = ink_of(t, s);
    if (w > most) { t.aspect = std::max(aspect * .62f, aspect * most / w); w = ink_of(t, s); } if (w > most + 3 && !std::strcmp(f, "abk")) { t = {"arial-bold", cap / cl_cap("arial-bold") * 1000, 1, 0, rgb}; w = ink_of(t, s); if (w > most) t.aspect = most / w; } else if (w > most + 3) t.aspect *= most / w;
    const BcRun r = measure(t, s); w = r.x1 - r.x0; const float X = (at < 0 ? x : at ? x - w : x - w / 2) - r.x0;
    if (shade > 0) { BcFont k = t; k.rgb = 0; static const float D[6][3] = {{0, .05f, .3f}, {.03f, .08f, .16f}, {-.03f, .08f, .16f}, {0, .12f, .16f}, {.02f, .16f, .08f}, {-.02f, .16f, .08f}}; for (auto& d : D) c.text(k, X + d[0] * cap, base + d[1] * cap, s, d[2] * shade); }
    c.text(t, X, base, s); return w;
}
static float cl_wide_of(const char* f, float cap, const std::string& s) { return ink_of({f, cap / cl_cap(f) * 1000, 1, 0, 0}, s); }
// a school's name where so much room is: in full, with ST for STATE, or the short one
static std::string cl_name(const BcTeam& t, float cap, float most) {
    const std::string n = upper(t.school); auto fits = [&](const std::string& s) { return !s.empty() && (cl_wide_of("abk", cap, s) * .62f <= most || cl_wide_of("arial-bold", cap, s) * .8f <= most); }; if (fits(n)) return n;
    std::string m = n; if (m.size() > 6 && m.compare(m.size() - 6, 6, " STATE") == 0) m.resize(m.size() - 3); if (m != n && fits(m)) return m;
    static const char* const W[][2] = {{"SOUTH ", "S "}, {"NORTH ", "N "}, {"WEST ", "W "}, {"EAST ", "E "}, {"SOUTHERN ", "S "}, {"NORTHERN ", "N "}, {"WESTERN ", "W "}, {"EASTERN ", "E "}, {"CENTRAL ", "C "}}; for (auto& w : W) if (m.compare(0, std::strlen(w[0]), w[0]) == 0) { m = w[1] + m.substr(std::strlen(w[0])); break; }
    return fits(m) || t.abbr.empty() ? m : upper(t.abbr);
}
// a school's flag: glass in its colour in the frame, its logo on it. x, y, w: the frame, whose picture is 861 x 343
static void cl_flag(BcCanvas& c, const BcTeam& t, float x, float y, float w, float lit = 1) {
    const float z = w / 861, h = 343 * z; const uint32_t rgb = clear_of_dark(t.c1); const BcPic& g = kit("cglass"); if (g.w < 1) return; BcPic q; q.w = g.w; q.h = g.h; q.px = g.px; static const float T[][3] = {{0, .70f, 0}, {.05f, .84f, 6}, {.48f, 1.02f, 42}, {.515f, 1.02f, 42}, {.53f, .84f, 0}, {.94f, 1.0f, 2}, {1, .84f, 0}};
    for (int j = 0; j < q.h; j++) { const float v = std::min(1.f, std::max(0.f, (j / (float)q.h * 343 - 61) / 218)); float k, add, o[3]; ramp(T, 7, v, k, add); tone(rgb, k * lit, add * lit, o); const uint32_t p = (uint32_t)(o[0] * 255 + .5f) | (uint32_t)(o[1] * 255 + .5f) << 8 | (uint32_t)(o[2] * 255 + .5f) << 16; for (int i = 0; i < q.w; i++) { uint32_t& d = q.px[(size_t)j * q.w + i]; d = (d & 0xff000000u) | p; } }
    c.image(kit("cflag"), x, y, w, h); c.image(q, x, y, w, h); const BcPic& L = logo_for(t, mix(rgb, .92f)); const uint32_t K = 0; for (int i = 0; i < 3; i++) { if (L.w < 1) break; float x0, y0, x1, y1; logo_box(L, x0, y0, x1, y1); const float s = std::min(400 * z / (x1 - x0), 206 * z / (y1 - y0)); c.image(L, x + 441 * z - (x0 + x1) / 2 * s + (i - 1) * 2 * z, y + 172 * z - (y0 + y1) / 2 * s + (4 + 3 * i) * z, L.w * s, L.h * s, .22f, &K); }
    put_logo(c, L, x + 441 * z, y + 170 * z, 400 * z, 206 * z, 1);
}
// ---- pieces: a part of a sheet, painted once at the size it is shown, then moved about
static double gate_ms(); static std::map<int, double> s_cl_used;           // when each was seen last (ms)
static void cl_sweep() { const double t = gate_ms(); static double last = 0; if (t - last < 2000) return; last = t; for (auto i = s_cl_used.begin(); i != s_cl_used.end();) { if (t - i->second > 12000 && i->first >= 205 && i->first < 390 && i->first != 300 && i->first != 301 && i->first != 311) { auto k = s_tex.find(i->first); if (k != s_tex.end() && !k->second.job) { if (k->second.id) gpu_tex_free(k->second.id); s_tex.erase(k); } i = s_cl_used.erase(i); } else ++i; } }      // the large ones don't stay on the graphics card for the whole game
struct ClSheet { float s, X, Y; }; struct ClPiece { const BcTex* t = nullptr; float x = 0, y = 0, w = 0, h = 0; };
template <class F> static ClPiece cl_piece(int slot, const std::string& key, const ClSheet& S, float x0, float y0, float x1, float y1, float kx, float ky, F make) {
    s_cl_used[200 + slot] = gate_ms(); const BcTex& t = picture(200 + slot, key, 1 / S.s, x0, y0, x1 - x0, y1 - y0, kx, ky, make); if (!t.now) s_late = true; ClPiece p; if (!t.id) return p; p.t = &t; p.x = std::round((S.X + x0 * S.s) * kx) / kx; p.y = std::round((S.Y + y0 * S.s) * ky) / ky; p.w = t.w / kx; p.h = t.h / ky; return p;
}
static const BcTex& cl_fx(const char* n) { static const char* const N[] = {"flare", "haze", "streak", "spark", "halo", "beam", "ghost", "bandout", "bandin", "wall"}; int k = 0; for (int i = 0; i < 10; i++) if (!std::strcmp(N[i], n)) k = i; const BcPic& p = kit((std::string("cfx") + n).c_str()); const BcTex& t = picture(400 + k, n, 1, 0, 0, (float)std::max(1, p.w), (float)std::max(1, p.h), 1, 1, [&] { const std::string f = std::string("cfx") + n; return [=](BcCanvas& c) { const BcPic& q = kit(f.c_str()); c.image(q, 0, 0, (float)q.w, (float)q.h); }; }); if (!t.now) s_late = true; return t; }
// How something stands in the room: turned around a point (yaw: its left end comes closer; pitch: its upper edge does; roll), then moved. The eye is D away from the glass, over ex, ey
struct ClM {
    float px = 960, py = 540, yaw = 0, pitch = 0, roll = 0, tx = 0, ty = 0, tz = 0, z = 1, D = 1700, ex = 960, ey = 540;
    bool at(float x, float y, float d, float* o) const {
        x = (x - px) * z; y = (y - py) * z; d *= z; const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch), cr = std::cos(roll), sr = std::sin(roll);
        float X = x * cy + d * sy, Z = -x * sy + d * cy, Y = y * cp + Z * sp; Z = Z * cp - y * sp; const float U = X * cr - Y * sr, V = X * sr + Y * cr; X = U + px + tx; Y = V + py + ty; Z += tz; if (Z > D * .86f) return false;
        const float k = D / (D - Z); o[0] = ex + (X - ex) * k; o[1] = ey + (Y - ey) * k; o[2] = k; return true;
    }
    bool flat() const { return !yaw && !pitch && !roll && z == 1 && !tz; }
};
static void cl_face(const BcTex& t, const float c[4][3], float u0, float v0, float u1, float v1, float a, uint32_t rgb = 0xffffff, int add = 0) {       // corners: upper left, upper right, lower left, lower right
    if (!t.id || a <= 0) return; BcQuad q{t.id, t.w, t.h, 0, 0, 0, 0, u0, v0, u1, v1, std::min(1.f, a)}; q.free = 1; q.add = (uint8_t)add; q.rgb = rgb; std::memcpy(q.c, c, sizeof q.c); s_q.push_back(q);
}
// a piece (or the part of it from u0 to u1, v0 to v1) as it stands
static void cl_put(const ClPiece& p, float a, const ClM& M, float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1, uint32_t rgb = 0xffffff, int add = 0) {
    if (!p.t || !p.t->id || a <= 0 || u1 <= u0 || v1 <= v0) return; const float x0 = p.x + p.w * u0, x1 = p.x + p.w * u1, y0 = p.y + p.h * v0, y1 = p.y + p.h * v1;
    if (M.flat() && !add && rgb == 0xffffff) { s_q.push_back({p.t->id, p.t->w, p.t->h, x0 + M.tx, y0 + M.ty, x1 - x0, y1 - y0, u0, v0, u1, v1, std::min(1.f, a)}); return; }
    float c[4][3]; if (!M.at(x0, y0, 0, c[0]) || !M.at(x1, y0, 0, c[1]) || !M.at(x0, y1, 0, c[2]) || !M.at(x1, y1, 0, c[3])) return; cl_face(*p.t, c, u0, v0, u1, v1, a, rgb, add);
}
static void cl_put(const ClPiece& p, float a = 1) { cl_put(p, a, ClM()); }
static ClM cl_flip(const ClPiece& p, float k, bool from_top = true) { ClM m; m.px = p.x + p.w / 2; m.py = from_top ? p.y : p.y + p.h; m.pitch = (1 - k) * 1.5f * (from_top ? 1 : -1); m.ey = m.py; m.ex = m.px; return m; }      // it folds open around its upper (or lower) edge
static void cl_light(const char* n, float x, float y, float w, float h, float a, uint32_t rgb = 0xffffff, float turn = 0) {
    if (a <= 0) return; const BcTex& t = cl_fx(n); const float k = std::cos(turn) / 2, l = std::sin(turn) / 2; float c[4][3]; for (int i = 0; i < 4; i++) { const float dx = i & 1 ? w : -w, dy = i & 2 ? h : -h; c[i][0] = x + dx * k - dy * l; c[i][1] = y + dx * l + dy * k; c[i][2] = 1; } cl_face(t, c, 0, 0, 1, 1, a, rgb, 1);
}
static float cl_in(float t, float at, float d) { return ease(ramp1(t, at, at + d)); }
static float cl_back(float t, float at, float d) { float k = ramp1(t, at, at + d) - 1; return 1 + 2.3f * k * k * k + 1.3f * k * k; }        // goes a little too far and comes back
static float cl_hump(float t, float a, float b, float c, float d) { return soft(ramp1(t, a, b)) * (1 - soft(ramp1(t, c, d))); }          // 0, from a to b up to 1, from c to d down again
static float cl_rnd(int i, int k) { uint32_t h = (uint32_t)i * 374761393u + (uint32_t)k * 668265263u; h = (h ^ h >> 13) * 1274126177u; return ((h ^ h >> 16) & 0xffff) / 65536.f; }
// a gold streak that runs along an edge, from x0 to x1
static void cl_run(float t, float at, float d, float x0, float x1, float y, float len = 900, float h = 26, float a = 1) { const float k = ramp1(t, at, at + d); if (k <= 0 || k >= 1) return; const float x = x0 + (x1 - x0) * soft(k); cl_light("streak", x, y, len * (.5f + .7f * std::sin(k * 3.14159f)), h, a * std::min(1.f, 4 * std::min(k, 1 - k))); }
// ---- the rings: glass bands around an axis along x through cx, cy. back: the far half of each, to be drawn before what they turn around, then the near half
static void cl_band(const ClM& M, float x, float cy, float cz, float r, float w, float a0, float arc, float a, bool back) {
    if (a <= 0 || arc <= .02f || r < 2) return; const BcTex &O = cl_fx("bandout"), &I = cl_fx("bandin"); const int n = std::max(3, (int)std::ceil(arc / .16f)); float p[2][3], q[2][3]; bool had = false;
    for (int i = 0; i <= n; i++) {
        const float t = a0 + arc * i / n, y = cy - r * std::sin(t), z = cz + r * std::cos(t); if (!M.at(x - w / 2, y, z, q[0]) || !M.at(x + w / 2, y, z, q[1])) { had = false; continue; }
        if (had) { const float m = t - arc / n / 2; float c[4][3]; std::memcpy(c[0], p[0], 12); std::memcpy(c[1], p[1], 12); std::memcpy(c[2], q[0], 12); std::memcpy(c[3], q[1], 12);
            const bool far_ = std::cos(m) < 0; if (far_ == back) { const float ar = (c[1][0] - c[0][0]) * (c[2][1] - c[0][1]) - (c[1][1] - c[0][1]) * (c[2][0] - c[0][0]); const bool out = !far_; const float k = out ? .74f + .5f * std::max(0.f, std::sin(m)) * std::max(0.f, std::sin(m)) + .16f * std::cos(m) : .72f + .45f * std::max(0.f, -std::sin(m)); const uint32_t g = (uint32_t)std::min(255.f, 200 * k); cl_face(out ? O : I, c, 0, 0, 1, 1, a, g << 16 | g << 8 | g); } }
        std::memcpy(p, q, sizeof p); had = true;
    }
}
struct ClRing { float x, r, w, a0, arc, a; };
// where the i-th of n rings is at a time: they come from beside the camera, become a tunnel, then each breaks open and flies off to its side. len: how long the tunnel, R: how wide, from .. to: when the breaking up begins and ends
static ClRing cl_ring(int i, int n, float t, float cx, float len, float R, float breaks) {
    const float f = (i + .5f) / n, h1 = cl_rnd(i, 1), h2 = cl_rnd(i, 2), h3 = cl_rnd(i, 3), h4 = cl_rnd(i, 4), born = .02f + .16f * std::fabs(f - .55f) + .06f * h1, s = cl_in(t, born, .26f), u = ramp1(t, breaks + .20f * h2, breaks + .20f * h2 + (i % 6 == 2 ? .52f : .36f)); ClRing g;
    g.x = cx + (f - .5f) * len * (1.35f - .35f * s) + (h1 - .5f) * len / n * .7f - 50 * t + u * u * (f < .5f ? -1 : 1) * (320 + 620 * h3); g.r = R * (.84f + .34f * h2) * (2.7f - 1.7f * s) * (1 + .28f * u); g.w = R * (.09f + .17f * h3) * (n < 9 ? 1.7f : 1) * (i % 6 == 2 ? 1 + 5.f * ease(u * 1.6f) : 1 + .5f * u);
    g.arc = 6.2831853f * (i % 4 == 1 ? .82f : 1) * (1 - .80f * ease(u * 1.15f)); g.a0 = 6.2831853f * h4 + (h1 - .5f) * 7.f * t + u * 2.2f * (h4 - .5f); g.a = std::min(1.f, s * 1.5f) * (1 - ramp1(u, .72f, 1)); if (t < born) g.a = 0; return g;
}
static void cl_rings(const ClM& M, float t, float cx, float cy, float len, float R, float breaks, bool back, int n = 15, float a = 1) { if (t < 0 || t > breaks + 1) return; for (int i = 0; i < n; i++) { const ClRing g = cl_ring(back ? i : n - 1 - i, n, t, cx, len, R, breaks); cl_band(M, g.x, cy, 0, g.r, g.w, g.a0, g.arc, g.a * a, back); } }
static void cl_sparks(float t, float x, float y, int n = 5) { for (int i = 0; i < n; i++) { const float at = .28f * cl_rnd(i, 7), k = ramp1(t, at, at + .30f); if (k <= 0 || k >= 1) continue; const float an = (cl_rnd(i, 8) - .5f) * 1.1f + (i & 1 ? 0 : 3.1416f), d = 120 + k * 900; cl_light("spark", x + std::cos(an) * d, y + std::sin(an) * d * .8f, 170 + 260 * k, 22 + 20 * k, std::min(1.f, 5 * (1 - k)), 0xffffff, an); } }
static const BcTex& cl_plain(uint32_t rgb) { char k[16]; snprintf(k, sizeof k, "%x", rgb); return picture(390 + (int)(rgb % 5), k, 1, 0, 0, 16, 16, 1, 1, [&] { return [=](BcCanvas& c) { c.rect(0, 0, 16, 16, rgb); }; }); }
static void cl_fill(const BcTex& t, float x, float y, float w, float h, float a) { if (t.id && a > 0 && w > 0 && h > 0) s_q.push_back({t.id, t.w, t.h, x, y, w, h, 0, 0, 1, 1, std::min(1.f, a)}); }
static std::string cl_ord(int n) { return upper(ordinal(n)); }
static std::string cl_event(const BcGame& g) { const std::string e = upper(g.event); return e.empty() || e == "COLLEGE BASEBALL" ? "NCAA COLLEGE BASEBALL" : e; }
static std::string cl_where(const BcGame& g) { return g.venue.empty() ? "" : upper(g.venue) + (g.city.empty() ? "" : " - " + upper(g.city) + ", " + g.state); }
static bool cl_series(const BcGame& g) { return upper(g.event).find("WORLD SERIES") != std::string::npos; }

// ---------------------------------------------------------------- the score bug
static const ClSheet CL_B = {.357f, 960 - 1926 * .357f, 98 - 259 * .357f};
struct ClBug { int was[2] = {-1, -1}; bool gun = false; int hr = 0; std::string who; };
static void cl_bug_text(BcCanvas& c, const BcGame& g, const int* runs, bool gun) {
    const BcTeam &A = g.team[0], &H = g.team[1]; const bool top = !g.bottom; cl_art(c, "brail"); cl_art(c, "bespn");
    if (top) cl_art(c, "bbat"); else cl_art(c, "bbat", 748); float x = 766;
    auto seed = [&](const BcTeam& t, float at) { if (t.rank < 1 || t.rank > 25) return at; const std::string s = std::to_string(t.rank); return at + cl_text(c, "arial-bold", at, 295, 56, s, 0xdededa) + 25; };
    x = seed(A, x); const float ra = 1150 - x; cl_text(c, "abk", x, 294, 70, cl_name(A, 70, ra), CLW, ra);
    x = seed(H, top ? 1449 : 1482); const float rh = 1900 - x; cl_text(c, "abk", x, 294, 70, cl_name(H, 70, rh), CLW, rh);
    cl_art(c, "btile"); cl_art(c, "btile2"); cl_text(c, "arial-bold", 1282, 290, 69, std::to_string(runs[0]), 0x262629, 112, 0, 1.06f, 0); cl_text(c, "arial-bold", 2031, 290, 69, std::to_string(runs[1]), 0x262629, 112, 0, 1.06f, 0);
    { const ClArt& T = cl_at("btop"); const BcPic& p = kit("cbtop"); if (top) cl_art(c, "btop"); else { BcPic q = p; for (int y = 0; y < p.h; y++) std::memcpy(&q.px[(size_t)y * p.w], &p.px[(size_t)(p.h - 1 - y) * p.w], (size_t)p.w * 4); c.image(q, T.x, T.y + 1, T.w, T.h); } }
    const std::string o = ordinal(g.inning), n = std::to_string(g.inning); float w = cl_text(c, "abk", 2246, 287, 66, n, CLW, 110); cl_text(c, "abk", 2246 + w + 14, 289, 57, upper(o.substr(n.size())), CLW, 100);
    w = cl_text(c, "abk", 2556, 287, 66, std::to_string(g.outs)); cl_text(c, "abk", 2556 + w + 24, 289, 57, g.outs == 1 ? "OUT" : "OUTS", CLW, 190);
    if (!gun && !(g.balls == 0 && g.strikes == 0 && !g.pitch_at)) cl_text(c, "abk", 3078, 288, 66, std::to_string(g.balls) + " - " + std::to_string(g.strikes), CLW, 300, 0);
    cl_art(c, "bmount"); cl_art(c, g.bases & 2 ? "bon" : "boff", g.bases & 2 ? 0 : 75, g.bases & 2 ? 0 : -53); cl_art(c, g.bases & 4 ? "bfirst" : "boff", g.bases & 4 ? -150 : 0); cl_art(c, g.bases & 1 ? "bfirst" : "boff", g.bases & 1 ? 0 : 150); cl_art(c, "bhome");
}
static void cl_bug(float a, float kx, float ky) {
    const BcGame& g = g_bc; const uint32_t now = g.clock; const float open = s_up.open ? (int)(now - s_up.open) / 60.f : 99; const float x0 = CL_B.X + 60 * CL_B.s, x1 = CL_B.X + 3790 * CL_B.s, mid = 98; if (open < -.1f) return;
    int runs[2]; float hot[2] = {-1, -1}; for (int i = 0; i < 2; i++) { runs[i] = g.team[i].runs; if (s_up.roll[i]) { const int n = (int)(now - s_up.roll[i]); if (n < 100) hot[i] = n / 60.f; if (n < 9) runs[i] = s_up.was[i]; } }
    const bool gun = g.mph > 0 && now - g.mph_at < 190; const float hr = s_up.hr ? (int)(now - s_up.hr) / 60.f : 99; char k[240]; const BcTeam &A = g.team[0], &H = g.team[1];
    snprintf(k, sizeof k, "%d %d %d %d %d %d %d %d %d %d %d %d ", runs[0], A.rank, runs[1], H.rank, g.inning, g.bottom, g.outs, g.balls, g.strikes, g.bases, gun, g.pitch_at != 0);
    const ClPiece bar = cl_piece(0, k + A.school + "/" + H.school, CL_B, 60, 118, 3790, 404, kx, ky, [&] { const BcGame q = g; const int r0 = runs[0], r1 = runs[1]; return [=](BcCanvas& c) { const int r[2] = {r0, r1}; cl_bug_text(c, q, r, gun); }; });
    // it builds up from the left: thin slats, a blue light where the network's sign comes, a red block that uncovers the names. Then the line above rises from behind it
    const float w = ramp1(open, .10f, .42f), e = w; const std::string line = g.plain ? "" : upper(g.event) + (g.kind.empty() ? "" : " - " + upper(g.kind));
    if (!line.empty()) {
        const ClPiece s = cl_piece(1, line, CL_B, 640, 70, 3460, 192, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "bstrap"); cl_text(c, "arial-bold", 2043, 163, 61, line, 0xe4e4df, 2540, 0, 1, .7f); }; });
        const float up = cl_in(open, .9f, .28f); if (up > 0) { ClM m; m.ty = std::round((1 - up) * s.h * ky) / ky; cl_put(s, a, m, 0, 0, 1, up); }
    }
    if (w < 1) {
        const BcTex& K = cl_plain(0x0a0a0b); const float s0 = x0 + (x1 - x0) * ramp1(open, 0, .16f) * .25f, s1 = x0 + (x1 - x0) * ramp1(open, 0, .26f); for (int i = 0; i < 5; i++) cl_fill(K, std::max(s0, x0 + (x1 - x0) * e), mid - 26 + i * 11.5f, s1 - std::max(s0, x0 + (x1 - x0) * e) - i * 7, 6, .85f * a);
    }
    if (e > 0) cl_put(bar, a, ClM(), 0, 0, e, 1);
    if (w > 0 && w < 1) { const float X = x0 + (x1 - x0) * e; const ClPiece r = cl_piece(2, "red", CL_B, 0, 0, 470, 190, kx, ky, [&] { return [=](BcCanvas& c) { const ClArt& V = cl_at("cvanes"); BcPic p = kit("ccvanes"); BcPic q; q.w = p.w * 34 / 100; q.h = p.h; if (p.w < 1) return; q.px.resize((size_t)q.w * q.h); for (int y = 0; y < q.h; y++) std::memcpy(&q.px[(size_t)y * q.w], &p.px[(size_t)y * p.w], (size_t)q.w * 4); (void)V; c.image(q, 0, 0, 470, 190); }; }); ClM m; m.tx = X - r.x - r.w * .8f; m.ty = mid - r.y - r.h / 2; if (X > x0 + 60) cl_put(r, a * std::min(1.f, (1 - w) * 8), m); }
    if (open < .7f) { const float f = cl_hump(open, .04f, .11f, .24f, .56f); cl_light("haze", x0 + 105, mid, 640 * (.55f + .5f * f), 230 * (.5f + .6f * f), f * a); cl_light("flare", x0 + 120, mid, 420, 420, f * a); cl_light("ghost", x0 + 180 + 900 * open, mid - 24, 46, 46, f * a * .9f); }
    if (open < 1.2f) { const float f = cl_hump(open, .55f, .68f, .74f, .95f); cl_light("flare", CL_B.X + 3478 * CL_B.s, mid, 330 * f, 200 * f, f * a); }
    // the speed of the pitch: a white tile over the count, in from the right
    if (gun || now - g.mph_at < 200) {
        const int n = (int)(now - g.mph_at); const float in = cl_in(n / 60.f, 0, .20f) * (1 - cl_in(n / 60.f, 3.0f, .16f)) * cl_in(open, .5f, .2f); const ClPiece s = cl_piece(3, std::to_string(g.mph), CL_B, 2850, 195, 3330, 325, kx, ky, [&] { const std::string v = std::to_string(g.mph); return [=](BcCanvas& c) { cl_wide(c, "btile", 2872 - 1170, 0, 420, 66); const float w1 = cl_wide_of("abk", 62, v), w2 = cl_wide_of("abk", 44, "MPH"), x = 3078 - (w1 + w2 + 16) / 2; cl_text(c, "abk", x, 290, 62, v, 0x141416, 200, -1, 1, 0); cl_text(c, "abk", x + w1 + 16, 290, 44, "MPH", 0x141416, 200, -1, 1, 0); }; });
        if (in > 0) cl_put(s, a, ClM(), 1 - in, 0, 1, 1); if (n < 24 && open > .7f) cl_light("flare", s.x + s.w * (1 - n / 30.f), mid, 190, 120, (1 - n / 24.f) * a);
    }
    for (int i = 0; i < 2; i++) if (hot[i] >= 0) { const float X = CL_B.X + (i ? 2031 : 1282) * CL_B.s, f = cl_hump(hot[i], 0, .13f, .2f, .75f); cl_light("haze", X, mid, 420 * f + 60, 150 * f + 30, f * a); cl_light("flare", X, mid, 300 * f, 220 * f, f * a); cl_run(hot[i], .15f, .8f, X - 420, X + 420, mid + 29, 500, 18, a); }
    { static int held = 0; static uint32_t at = 0; if (g.bases != held) { held = g.bases; at = now; } const float t = (int)(now - at) / 60.f; if (t < .6f && open > 1.2f) { const float f = cl_hump(t, 0, .08f, .14f, .5f); cl_light("flare", CL_B.X + 3478 * CL_B.s, mid, 260 * f, 170 * f, f * a * .9f); } }
    // a home run: red blocks run over the bug and leave the word and his name on it
    if (hr >= 0 && hr < 5.2f) {
        const std::string who = s_up.name; const ClPiece s = cl_piece(4, who, CL_B, 60, 118, 3790, 404, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "brail"); cl_art(c, "bespn"); const float w1 = cl_wide_of("abk", 78, "HOME RUN"); c.rect(745, 206, 2640, 106, 0x070708); const float w2 = std::min(1500.f, cl_wide_of("arial-bold", 64, who)), x = 2060 - (w1 + w2 + 90) / 2; cl_text(c, "abk", x, 297, 78, "HOME RUN", CLY); cl_text(c, "arial-bold", x + w1 + 90, 292, 64, who, CLW, 1500); cl_art(c, "bmount"); cl_art(c, "boff", 75, -53); cl_art(c, "boff"); cl_art(c, "boff", 150); cl_art(c, "bhome"); }; });
        const float in = ramp1(hr, 0, .30f), out = ramp1(hr, 4.8f, 5.1f); cl_put(s, a, ClM(), out, 0, in, 1); for (int i = 0; i < 2; i++) { const float q = i ? out : in; if (q > 0 && q < 1) { const float X = x0 + (x1 - x0) * q; cl_light("haze", X, mid, 420, 170, a); cl_light("flare", X, mid, 360, 260, a); } } for (int i = 0; i < 4; i++) { cl_run(hr, .4f + i * 1.05f, .9f, x0, x1, mid - 31, 800, 22, a); cl_run(hr, .7f + i * 1.05f, .9f, x1, x0, mid + 31, 800, 22, a); }
    }
    { const float t = std::fmod(now / 60.f, 14.f); if (open > 3 && hr > 6) { cl_run(t, 1, 1.3f, x0, x1, mid - 31, 620, 14, .55f * a); cl_run(t, 1.3f, 1.3f, x1, x0, mid + 31, 620, 14, .55f * a); } }       // now and then a light along its edges
}
// ---------------------------------------------------------------- the man at bat: who he is the first time up, then what he has done
static std::string cl_feet(int in) { return in > 40 && in < 100 ? std::to_string(in / 12) + "'" + std::to_string(in % 12) + "\"" : ""; }
static const char* cl_class(int y) { static const char* const N[] = {"Freshman", "Sophomore", "Junior", "Senior"}; return y >= 0 && y < 4 ? N[y] : ""; }
static std::string cl_place(const std::string& p) { static const char* const N[][2] = {{"P", "Pitcher"}, {"C", "Catcher"}, {"1B", "First Base"}, {"2B", "Second Base"}, {"3B", "Third Base"}, {"SS", "Shortstop"}, {"LF", "Left Field"}, {"CF", "Center Field"}, {"RF", "Right Field"}, {"DH", "Designated Hitter"}}; for (auto& n : N) if (p == n[0]) return n[1]; return p; }
static void cl_batter(int mode, float t, float out, const BcGame& g, const BcMan& m, float a, float kx, float ky, float rise) {       // mode 0: who he is, 1: his numbers
    const BcTeam& T = g.team[g.bottom ? 1 : 0]; const ClSheet S = {.335f, 262, 722 - 14 - rise}; char k[200]; snprintf(k, sizeof k, "%d %x %x %d ", mode, m.key, T.c1, T.id); const std::string name = upper(m.first.empty() ? m.last : m.first + " " + m.last), key = k + name; const float nw = cl_wide_of("abk", 87, name), box = std::min(1960.f, std::max(760.f, std::min(nw, 1700.f) + 196)); const bool pos = mode && !m.pos.empty();
    const ClPiece body = cl_piece(10, "body", S, 15, 113, 3790, 765, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "pbody"); }; }), flag = cl_piece(11, key, S, 160, 250, 1210, 670, kx, ky, [&] { return [=](BcCanvas& c) { cl_flag(c, T, 175, 267, 1017); }; });
    const ClPiece num = cl_piece(12, key, S, 1095, 45, 1500, 300, kx, ky, [&] { const int n = m.number; return [=](BcCanvas& c) { cl_art(c, "pnum"); if (n >= 0) cl_text(c, "abk", 1303, 214, 89, std::to_string(n), CLW, 240, 0); }; });
    const ClPiece who = cl_piece(13, key + (pos ? m.pos : ""), S, 1440, 45, 3800, 300, kx, ky, [&] { const std::string p = pos ? m.pos : ""; return [=](BcCanvas& c) { cl_wide(c, "pname", 0, 0, box, 130); cl_text(c, "abk", 1460 + box / 2, 213, 87, name, CLW, box - 190, 0); if (!p.empty()) { cl_wide(c, "pname", box + 6, 0, 330, 90); cl_text(c, "abk", 1460 + box + 6 + 165, 213, 84, p, 0xf6b22c, 220, 0); } }; });
    std::string L[4], V[4], n1, n2; float at[4] = {1290, 1905, 2480, 3130}; int cells = 0;
    if (!mode) { L[0] = cl_feet(m.inches); L[1] = m.pounds > 0 ? std::to_string(m.pounds) + " lbs" : ""; L[2] = cl_class(m.year); const std::string bats = m.bats == "R" ? "Right" : m.bats == "L" ? "Left" : m.bats == "S" ? "Switch" : ""; n1 = m.from.empty() ? cl_place(m.pos) : "Home State: " + m.from; n2 = !m.avg.empty() ? m.season : m.from.empty() ? bats.empty() ? "" : "Bats: " + bats : cl_place(m.pos) + (bats.empty() ? "" : ", Bats " + bats); }
    else if (!m.avg.empty()) { const char* const H[] = {"AVG.", "HR", "RBI"}; const std::string v[] = {m.avg, std::to_string(std::max(0, m.hr)), std::to_string(std::max(0, m.rbi))}; for (int i = 0; i < 3; i++) { L[i] = H[i]; V[i] = v[i]; } cells = 3; at[0] = 1420; at[1] = 2200; at[2] = 2960; }
    else if (m.rate[0] > 0) { const char* const H[] = {"CONTACT", "POWER", "SPEED"}; for (int i = 0; i < 3; i++) { L[i] = H[i]; V[i] = std::to_string(m.rate[i]); } cells = 3; at[0] = 1480; at[1] = 2220; at[2] = 2960; }
    const std::string all = key + L[0] + L[1] + L[2] + V[0] + V[1] + V[2] + n1 + n2;
    const ClPiece vit = cl_piece(14, all, S, 940, 200, 3790, 420, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "pglass"); if (cells) { for (int i = 0; i < cells; i++) cl_text(c, "abk", at[i], 352, 62, L[i], CLW, 600, 0); } else { cl_text(c, "abk", 1205, 353, 70, L[0]); cl_text(c, "abk", 2010, 353, 70, L[1], CLW, 700, 0); cl_text(c, "abk", 3017, 353, 70, L[2], CLW, 800, 0); } }; });
    const ClPiece note = cl_piece(15, all, S, 885, 345, 3710, 700, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "pnotes"); if (cells) for (int i = 0; i < cells; i++) cl_text(c, "abk", at[i], 588, 112, V[i], CLW, 640, 0); else { cl_text(c, "arial-bold", 1199, 505, 74, n1, CLW, 2340); cl_text(c, "arial-bold", 1199, 624, 74, n2, CLW, 2340); } }; });
    const std::string today = mode ? upper(m.today) : ""; ClPiece foot; if (!today.empty()) foot = cl_piece(16, today, S, 1180, 690, 3560, 850, kx, ky, [&] { return [=](BcCanvas& c) { const float w = std::min(2200.f, cl_wide_of("abk", 62, today) + 170); for (int i = 4; i > 0; i--) c.poly({1240.f - i * 4, 708.f - i * 2, 1240 + w + i * 4, 708.f - i * 2, 1200 + w + i * 4, 830.f + i * 4, 1200.f - i * 4, 830.f + i * 4}, 0, .10f); c.poly({1240, 706, 1240 + w, 706, 1200 + w, 828, 1200, 828}, 0xb9b9b5); c.poly({1246, 714, 1230 + w, 714, 1194 + w, 820, 1210, 820}, 0xf2f2f0); cl_text(c, "abk", 1220 + w / 2, 798, 60, today, 0x101012, w - 120, 0, 1, 0); }; });
    // two lights open up beside each other, the name falls into them, the flag comes from the left, the panels from both sides
    const float gone = out, cy = S.Y + 430 * S.s; a *= 1 - ramp1(gone, .55f, 1); ClM M; M.tx = -420 * ease(gone) * gone; M.yaw = .5f * gone; M.px = 700; M.py = cy;
    auto slide = [&](float dx, float dy) { ClM m = M; m.tx += dx; m.ty += dy; return m; };
    const float b = cl_in(t, .26f, .26f); if (b > 0) cl_put(body, a * std::min(1.f, b * 2), slide(-520 * (1 - b), 0));
    const float n = cl_in(t, .34f, .26f); if (n > 0) { cl_put(note, a * std::min(1.f, n * 2), slide(620 * (1 - n), 0)); cl_put(vit, a * std::min(1.f, n * 2), slide(760 * (1 - n), 0)); }
    const float f = cl_back(t, .22f, .32f); if (t > .22f) cl_put(flag, a, slide(-640 * (1 - f), 60 * (1 - f)));
    const float d = cl_in(t, .15f, .20f); if (d > 0) { ClM u = slide(0, -170 * (1 - d)); u.z = .8f + .2f * d; u.px = who.x + who.w * .3f; u.py = who.y + who.h / 2; cl_put(num, a * d, u); cl_put(who, a * d, u); const float w = cl_hump(t, .20f, .28f, .32f, .5f); if (w > 0) { cl_put(num, a * w, u, 0, 0, 1, 1, 0xffffff, 1); cl_put(who, a * w, u, 0, 0, 1, 1, 0xffffff, 1); } }
    if (foot.t) { const float q = cl_in(t, 1.5f, .22f); if (q > 0) { ClM u = cl_flip(foot, q); u.tx = M.tx; cl_put(foot, a * std::min(1.f, q * 3), u); } }
    if (t < 1) for (int i = 0; i < 2; i++) { const float w = cl_hump(t, .0f, .12f, .30f, .62f), X = i ? 1010 + 300 * t : 700 - 260 * t; cl_light("haze", X, cy, 1000 * w, 290 * w, .55f * w * a); cl_light("flare", X, cy, 560 * w, 560 * w, w * a, 0xffffff, .5f * t + i); cl_light("flare", i ? 1240 + 500 * t : 480 - 420 * t, cy + 6, 240 * w, 240 * w, w * a * .9f); }
    if (gone > 0) { const float w = cl_hump(gone, 0, .25f, .6f, 1); cl_light("haze", 300 + 1500 * gone * gone, cy, 1100 * w, 380 * w, w); cl_light("flare", 330 + 1500 * gone * gone, cy, 620 * w, 620 * w, w); }
    const float l = S.X + 60 * S.s, r = S.X + 3720 * S.s; for (float z : {.85f, 6.f}) { cl_run(t, z, .9f, l, r, S.Y + 228 * S.s, 900, 22, a); cl_run(t, z + .1f, .9f, r, l, S.Y + 700 * S.s, 900, 22, a); }
}
// ---------------------------------------------------------------- the pitcher's numbers
static void cl_pitcher(float t, float out, const BcGame& g, float kx, float ky, float rise) {
    const BcTeam& T = g.team[g.bottom ? 0 : 1]; const BcMan& m = g.pitcher; const ClSheet S = {.343f, 96, 386 - rise}; const std::string name = upper(m.first.empty() ? m.last : m.first + " " + m.last); char k[120]; snprintf(k, sizeof k, "%x %d %x ", m.key, T.id, T.c1); const std::string key = k + name; const float a = 1 - ramp1(out, .4f, 1); const int rows = std::min(6, (int)g.card.size());
    const ClPiece wing = cl_piece(20, "wing", S, 0, 90, 1340, 1290, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "supper"); cl_art(c, "swing"); cl_art(c, "sfoot"); }; }), flag = cl_piece(21, key, S, 255, 0, 995, 300, kx, ky, [&] { return [=](BcCanvas& c) { cl_flag(c, T, 266, 0, 717); }; });
    const float nw = cl_wide_of("abk", 87, name), box = std::min(2400.f, std::max(1601.f, nw + 290)); const ClPiece num = cl_piece(22, key, S, 300, 210, 800, 470, kx, ky, [&] { const int n = m.number; return [=](BcCanvas& c) { cl_art(c, "snum"); if (n >= 0) cl_text(c, "abk", 555, 378, 87, std::to_string(n), CLW, 300, 0); }; });
    const ClPiece who = cl_piece(23, key, S, 735, 210, 3200, 470, kx, ky, [&] { return [=](BcCanvas& c) { cl_wide(c, "sname", 0, 0, box, 130); cl_text(c, "abk", 869, 378, 87, name, CLW, box - 230); }; });
    ClM M; M.px = 0; M.py = 640; M.tx = -900 * ease(out) * out; const float cy = S.Y + 340 * S.s; auto slide = [&](float dx, float dy) { ClM q = M; q.tx += dx; q.ty += dy; return q; };
    ClM R; R.px = 120; R.py = cy; R.yaw = .42f - .2f * ramp1(t, 0, .9f); R.ex = 300; R.ey = cy; if (t < 1.5f) cl_rings(R, t, 240 + 150 * ramp1(t, 0, .4f), cy, 700, 104, .55f, true, 7);
    const float w = cl_in(t, .20f, .34f); if (w > 0) { const ClM q = slide(-520 * (1 - w), 0); if (wing.t) { const float x = wing.x + q.tx, e = .5f / std::max(1, wing.t->w); if (x > 0 && wing.t->id) s_q.push_back({wing.t->id, wing.t->w, wing.t->h, 0, wing.y + q.ty, x, wing.h, e, 0, e, 1, a}); } cl_put(wing, a, q); }
    const float f = cl_in(t, .52f, .22f); if (f > 0) cl_put(flag, a * std::min(1.f, 2 * f), slide(-80 * (1 - f), 0));
    const float o = cl_in(t, .60f, .26f); if (o > 0) { ClM q = M; q.px = who.x; q.py = who.y + who.h / 2; q.pitch = 1.45f * (1 - o); q.ex = who.x + 200; q.ey = q.py; cl_put(num, a, q); cl_put(who, a, q, 0, 0, ramp1(t, .56f, .78f), 1); }
    for (int i = 0; i < rows; i++) {
        const BcLine& L = g.card[i]; const float dy = i * 156.45f, q = cl_in(t, .74f + .07f * i, .20f); const ClPiece p = cl_piece(24 + i, key + L.label + L.value + L.top + "/" + L.bottom, S, 295, 395 + dy, 2215, 625 + dy, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "sblade", 0, dy); cl_art(c, "sinset", 0, dy); cl_text(c, "abk", 484, 548 + dy, 70, upper(L.label), CLW, 880); const std::string v = upper(L.value), fr = L.top.empty() ? "" : L.top + "/" + L.bottom; const float w1 = cl_wide_of("abk", 88, v), w2 = fr.empty() ? 0 : cl_wide_of("arial-bold", 59, fr) + 24; if (fr.empty()) cl_text(c, "abk", 1712, 552 + dy, 88, v, CLW, 400, 0); else { cl_text(c, "abk", 1712 - (w1 + w2) / 2, 552 + dy, 88, v); cl_text(c, "arial-bold", 1712 - (w1 + w2) / 2 + w1 + 24, 536 + dy, 59, fr); } }; });
        if (q > 0) { ClM u = cl_flip(p, q); u.tx = M.tx; cl_put(p, a * std::min(1.f, q * 2.5f), u); }
    }
    const std::string l1 = upper(cl_class(m.year)), l2 = cl_feet(m.inches) + (m.pounds > 0 ? "  " + std::to_string(m.pounds) + " LBS" : ""), l3 = m.from.empty() ? T.nick.empty() ? "" : upper(T.nick) : upper(m.from); if (!l1.empty() || !l2.empty()) { const float dy = (rows - 6) * 156.45f, q = cl_in(t, 1.12f, .24f);
        const ClPiece p = cl_piece(31, key + l1 + l2 + l3, S, 330, 1340 + dy, 2145, 1690 + dy, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "swhite", 0, dy); cl_text(c, "abk", 481, 1486 + dy, 69, l1, 0x090909, 700, -1, 1, 0); cl_text(c, "abk", 1238, 1486 + dy, 69, l2, 0x090909, 740, -1, 1, 0); cl_text(c, "abk", 481, 1588 + dy, 69, l3, 0x090909, 1480, -1, 1, 0); }; }); if (q > 0) cl_put(p, a * q, slide(0, 14 * (1 - q))); }
    if (t < 1.5f) cl_rings(R, t, 240 + 150 * ramp1(t, 0, .4f), cy, 700, 104, .55f, false, 7);
    if (t < 1.3f) { const float v = cl_hump(t, .02f, .12f, .2f, .42f), u = cl_hump(t, .48f, .58f, .64f, .9f); cl_light("haze", 60 + 1100 * t, cy, 760 * v, 240 * v, .6f * v); cl_light("flare", 80 + 1100 * t, cy, 520 * v, 520 * v, v); const float X = flag.x + flag.w * .5f; cl_light("flare", X, flag.y + flag.h * .5f, 620 * u, 620 * u, u); cl_light("haze", X, flag.y + flag.h * .5f, 560 * u, 200 * u, u); }
    if (out > 0) { const float v = cl_hump(out, 0, .3f, .6f, 1); cl_light("haze", 700 * (1 - out), cy, 1100 * v, 420 * v, v); }
    for (float z : {1.25f, 6.5f}) { cl_run(t, z, .9f, 0, who.x + box * S.s + 40, who.y + 26 * S.s, 760, 20, a); cl_run(t, z + .2f, .9f, who.x + box * S.s, 60, who.y + who.h - 40 * S.s, 760, 20, a); }
}
// ---------------------------------------------------------------- between the halves: the small board (middle or end of an inning), the large one (an inning begins, the game is over), and the two schools before the game
static void cl_head(BcCanvas& c, const char* art, float x, float b1, float cap1, float w1, float b2, float cap2, float w2, const std::string& l1, const std::string& l2, bool heavy) { cl_art(c, art); if (l2.empty()) { cl_text(c, "abk", x, (b1 + b2) / 2 + 4, cap1 * 1.12f, l1, CLW, w1, 0); return; } cl_text(c, "abk", x, b1, cap1, l1, CLW, w1, 0); cl_text(c, heavy ? "abk" : "arial-bold", x - 12, b2, cap2, l2, CLW, w2, 0); }
struct ClBoard { std::string tab, l1, l2; bool big = false; int due = -1; };
static std::string cl_teams(const BcGame& g) { char k[160]; const BcTeam &A = g.team[0], &B = g.team[1]; snprintf(k, sizeof k, "%d %x %d %d %d %d %d %x %d %d %d %d ", A.id, A.c1, A.rank, A.runs, A.hits, A.errors, B.id, B.c1, B.rank, B.runs, B.hits, B.errors); return k + A.school + "/" + B.school; }
static void cl_cells(BcCanvas& c, const char* art, const BcTeam& t, float x, float step, float dy, float base) { const int v[3] = {t.runs, std::max(0, t.hits), std::max(0, t.errors)}; for (int i = 0; i < 3; i++) cl_art(c, art, i * step, dy); for (int i = 0; i < 3; i++) cl_text(c, "abk", x + i * step, base + dy, 109, std::to_string(v[i]), CLW, 230, 0); }
static void cl_small(float t, float out, const BcGame& g, const ClBoard& B, float a, float kx, float ky, float rise) {
    const ClSheet S = {.325f, 112, 716 - rise}; const std::string T = cl_teams(g), H = B.l1 + "|" + B.l2; const BcGame q = g;
    const ClPiece rails = cl_piece(40, "rails", S, 0, 60, 1075, 620, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "crails"); cl_art(c, "cvanes"); }; }), core = cl_piece(41, "core", S, 40, 205, 3015, 690, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "ccore"); cl_art(c, "cspine"); }; }), disc = cl_piece(42, "disc", S, 340, 205, 840, 700, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "cdisc"); }; });
    ClPiece row[2]; for (int i = 0; i < 2; i++) row[i] = cl_piece(43 + i, T, S, 750, i ? 390 : 205, 2470, i ? 632 : 447, kx, ky, [&] { return [=](BcCanvas& c) { const BcTeam& t = q.team[i]; const float b = i ? 538 : 362; cl_art(c, i ? "crow2" : "crow"); if (t.rank > 0 && t.rank < 26) cl_text(c, "arial-bold", 980, b - 2, 61, std::to_string(t.rank), CLW, 100, 0); cl_text(c, "abk", 1078, b, 79, cl_name(t, 79, 790), CLW, 790); }; });
    const ClPiece cells = cl_piece(45, T, S, 1885, 200, 2765, 630, kx, ky, [&] { return [=](BcCanvas& c) { cl_cells(c, "ccell", q.team[0], 2051, 276, 0, 372); cl_cells(c, "ccell", q.team[1], 2051, 276, 179, 372); }; });
    const ClPiece head = cl_piece(46, H, S, 830, 20, 3030, 285, kx, ky, [&] { return [=](BcCanvas& c) { cl_head(c, "chead", 1955, 128, 64, 1760, 213, 57, 1760, B.l1, B.l2, true); }; }), tab = cl_piece(47, B.tab, S, 940, 590, 1815, 780, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "ctab"); cl_text(c, "abk", 1388, 710, 63, B.tab, CLW, 640, 0); }; });
    const float cy = S.Y + 425 * S.s, cx = 620, l = 0, r = S.X + 3000 * S.s; a *= 1 - ramp1(out, .5f, 1); ClM R; R.px = cx; R.py = cy; R.ex = 700; R.ey = cy - 60; R.yaw = -1.12f * (1 - soft(ramp1(t, .34f, .98f))); const bool ring = t < 1.75f;
    ClM M; M.px = 420; M.py = cy; M.ex = 700; M.yaw = .55f * out; M.tz = 260 * out * out; M.tx = -130 * out; auto slide = [&](float dx, float dy) { ClM m = M; m.tx += dx; m.ty += dy; return m; };
    if (t < .7f) { const float f = cl_hump(t, 0, .10f, .16f, .42f); cl_light("flare", 1120, cy - 40, 760 * f, 620 * f, f); cl_sparks(t - .10f, 1080, cy - 40); }
    if (ring) cl_rings(R, t - .30f, cx, cy, 1650, 196, .74f, true); const float T0 = .62f;
    const float w = cl_in(t, T0, .42f); if (w > 0) { const float dx = 760 * (1 - w); const ClM m = slide(dx, 0); if (rails.t && rails.t->id && rails.x + m.tx > 0 && !out) { const float e = .5f / std::max(1, rails.t->w); s_q.push_back({rails.t->id, rails.t->w, rails.t->h, 0, rails.y, rails.x + m.tx, rails.h, e, 0, e, 1, a}); } cl_put(rails, a, m); cl_put(core, a, m); cl_put(disc, a, slide(520 * (1 - w), 0)); }
    for (int i = 0; i < 2; i++) { const float d = cl_in(t, T0 + .06f + .10f * i, .46f); if (d > 0) cl_put(row[i], a, slide(1150 * (1 - d), 0)); }
    const float d = cl_in(t, T0 + .36f, .34f); if (d > 0) cl_put(cells, a, slide(620 * (1 - d), 0));
    const float h = cl_in(t, T0 + .02f, .50f), hf = cl_in(t, T0 + .12f, .30f); if (h > 0) { ClM m = slide(900 * (1 - h), 0); m.py = head.y + head.h; m.pitch = -1.35f * (1 - hf) - 1.4f * ramp1(out, .1f, .5f); m.ey = m.py - 40; cl_put(head, a, m); }
    const float b = cl_in(t, T0 + .52f, .34f); if (b > 0) { ClM m = slide(560 * (1 - b), 0); m.py = tab.y; m.pitch = 1.3f * (1 - cl_in(t, T0 + .52f, .24f)) + 1.4f * ramp1(out, 0, .4f); m.ey = m.py; cl_put(tab, a, m); }
    if (ring) cl_rings(R, t - .30f, cx, cy, 1650, 196, .74f, false);
    if (t < 1.6f) { const float f = cl_hump(t, .34f, .5f, .74f, 1.02f); cl_light("haze", 120 + 860 * (t - .34f), cy, 1050 * f, 330 * f, .62f * f); cl_light("flare", 380 + 1000 * (t - .34f), cy, 640 * f, 640 * f, f); cl_light("flare", 230 + 420 * (t - .34f), cy - 70, 420 * f, 420 * f, f); const float v = cl_hump(t, .98f, 1.10f, 1.18f, 1.42f); cl_light("haze", 380 + 560 * (t - .9f), cy, 560 * v, 170 * v, v * .9f); }
    if (out > 0) { const float f = cl_hump(out, 0, .25f, .6f, 1); cl_light("haze", 120 + 500 * out, cy, 900 * f, 420 * f, f); cl_light("flare", 160 + 500 * out, cy, 700 * f, 700 * f, f); }
    for (float z : {1.45f, 6.6f}) { cl_run(t, z, .75f, l, r + 200, S.Y + 262 * S.s, 1000, 24, a); cl_run(t, z, .75f, r + 200, l, S.Y + 668 * S.s, 1000, 24, a); }
}
static void cl_large(float t, float out, const BcGame& g, const ClBoard& B, float a, float kx, float ky, float rise) {
    const ClSheet S = {.335f, 262, 676 - rise}; const std::string T = cl_teams(g), H = B.l1 + "|" + B.l2; const BcGame q = g;
    const ClPiece wing = cl_piece(50, "wing", S, 0, 300, 3810, 960, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "iwing"); cl_art(c, "iunder"); cl_art(c, "ilower"); }; }), shield = cl_piece(51, "shield", S, 295, 350, 1530, 915, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "ishield"); }; }), disc = cl_piece(52, "disc", S, 460, 375, 1000, 920, kx, ky, [&] { return [=](BcCanvas& c) { c.image(kit("ccdisc"), 475, 391, 500, 500); }; });
    ClPiece row[2], flag[2]; for (int i = 0; i < 2; i++) { const float dy = i * 185.f; row[i] = cl_piece(53 + i, T, S, 1000, 405 + dy, 2830, 620 + dy, kx, ky, [&] { return [=](BcCanvas& c) { const BcTeam& t = q.team[i]; cl_art(c, "irow", 0, dy); if (t.rank > 0 && t.rank < 26) cl_text(c, "arial-bold", 1745, 550 + dy, 61, std::to_string(t.rank), CLW, 80, 0); cl_text(c, "abk", 1816, 552 + dy, 79, cl_name(t, 79, 955), CLW, 955); }; });
        flag[i] = cl_piece(55 + i, T, S, i ? 960 : 1050, i ? 565 : 325, i ? 1695 : 1785, i ? 870 : 630, kx, ky, [&] { return [=](BcCanvas& c) { cl_flag(c, q.team[i], i ? 975 : 1064, i ? 577 : 336, 705); }; }); }
    const ClPiece cells = cl_piece(57, T, S, 2780, 405, 3700, 840, kx, ky, [&] { return [=](BcCanvas& c) { cl_cells(c, "icell", q.team[0], 2949, 287, 0, 576); cl_cells(c, "icell", q.team[1], 2949, 287, 188, 576); }; });
    const ClPiece head = cl_piece(58, H, S, 1090, 110, 3790, 415, kx, ky, [&] { return [=](BcCanvas& c) { cl_head(c, "ihead", 2450, 237, 75, 2150, 339, 68, 2150, B.l1, B.l2, false); }; }), tab = cl_piece(59, B.tab, S, 1570, 775, 2530, 965, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "itab"); cl_text(c, "abk", 2042, 893, 63, B.tab, CLW, 720, 0); }; });
    const float cy = S.Y + 630 * S.s, cx = 860, l = S.X, r = S.X + 3800 * S.s; a *= 1 - ramp1(out, .5f, 1); const bool ring = t < 1.95f; const float T0 = .72f; ClM R; R.px = cx; R.py = cy; R.ex = 900; R.ey = cy - 60; R.yaw = 1.05f * (1 - soft(ramp1(t, .32f, 1.02f)));
    ClM M; M.px = 500; M.py = cy; M.ex = 900; M.yaw = .55f * out; M.tz = 260 * out * out; M.tx = -130 * out; auto slide = [&](float dx, float dy) { ClM m = M; m.tx += dx; m.ty += dy; return m; };
    if (t < .8f) cl_sparks(t, 900, cy, 6);
    if (ring) cl_rings(R, t - .28f, cx, cy, 1900, 205, .92f, true, 17);
    const float w = cl_in(t, T0, .46f); if (w > 0) { cl_put(wing, a, slide(820 * (1 - w), 0)); cl_put(shield, a, slide(560 * (1 - w), 0)); }
    for (int i = 0; i < 2; i++) { const float d = cl_in(t, T0 + .06f + .10f * i, .48f); if (d > 0) cl_put(row[i], a, slide(1200 * (1 - d), 0)); }
    const float d = cl_in(t, T0 + .42f, .36f); if (d > 0) cl_put(cells, a, slide(720 * (1 - d), 0));
    {   // the medallion comes first: a coin that turns past the camera and lands on the shield
        const float k = ramp1(t, .22f, 1.0f), e = 1 - (1 - k) * (1 - k); if (k > 0) { ClM m = M; const float X = disc.x + disc.w / 2, Y = disc.y + disc.h / 2; m.px = X; m.py = Y; m.z = 1 + 2.3f * (1 - e); m.yaw += 1.35f * (1 - ease(k * 1.25f)); m.tx += (900 - X) * .9f * std::sin(k * 3.14159f) * (1 - .25f * k) + 160 * (1 - e); m.ty += 130 * (1 - e); m.ex = X + m.tx; m.ey = Y + m.ty; if (disc.t) for (int i = 6; i > 0 && std::fabs(m.yaw) > .06f; i--) { ClM n = m; n.tx += (m.yaw > 0 ? 1 : -1) * i * 2.2f * m.z * std::sin(std::fabs(m.yaw)); cl_put(disc, a, n, 0, 0, 1, 1, i == 6 ? 0x3a3a3a : 0x8a8a8a); } cl_put(disc, a, m); } }
    for (int i = 0; i < 2; i++) { const float e = cl_back(t, T0 + .10f + .16f * i, .5f); if (t > T0 + .10f + .16f * i) cl_put(flag[i], a, slide(-560 * (1 - e), (i ? 260 : 150) * (1 - e))); }
    const float h = cl_in(t, T0 - .12f, .5f), hf = cl_in(t, T0 + .0f, .34f); if (h > 0) { ClM m = slide(-420 * (1 - h), 0); m.py = head.y + head.h; m.pitch = -1.4f * (1 - hf) - 1.4f * ramp1(out, .1f, .5f); m.ey = m.py - 40; cl_put(head, a, m); }
    const float b = cl_in(t, T0 + .28f, .4f); if (b > 0) { ClM m = slide(760 * (1 - b), 0); m.py = tab.y; m.pitch = 1.4f * ramp1(out, 0, .4f); m.ey = m.py; cl_put(tab, a, m); }
    if (ring) cl_rings(R, t - .28f, cx, cy, 1900, 205, .92f, false, 17);
    if (t < 1.7f) { const float f = cl_hump(t, .34f, .5f, .8f, 1.1f); cl_light("haze", 330 + 900 * (t - .34f), cy, 1250 * f, 460 * f, .75f * f); cl_light("flare", 520 + 1000 * (t - .34f), cy, 800 * f, 800 * f, f); const float v = cl_hump(t, 1.0f, 1.12f, 1.24f, 1.5f); cl_light("haze", 620 + 560 * (t - 1), cy - 20, 760 * v, 200 * v, v * .9f); }
    if (out > 0) { const float f = cl_hump(out, 0, .25f, .6f, 1); cl_light("haze", 300 + 700 * out, cy, 1000 * f, 460 * f, f); cl_light("flare", 340 + 700 * out, cy, 760 * f, 760 * f, f); }
    for (float z : {1.7f, 7.f}) { cl_run(t, z, .8f, l, r + 60, S.Y + 405 * S.s, 1100, 26, a); cl_run(t, z, .8f, r + 60, l, S.Y + 838 * S.s, 1100, 26, a); }
}
static void cl_match(float t, float out, const BcGame& g, float kx, float ky) {
    const ClSheet S = {.36f, 269, 594}; const std::string T = cl_teams(g), l1 = cl_event(g), l2 = !g.kind.empty() && !g.plain ? upper(g.kind) : !g.team[1].conf.empty() && g.team[0].conf == g.team[1].conf ? upper(g.team[1].conf) + " CONFERENCE" : "ESPN GAME OF THE DAY", ve = cl_where(g); const BcGame q = g; const float a = 1 - ramp1(out, .5f, 1);
    const ClPiece spine = cl_piece(60, "spine", S, 40, 240, 3550, 890, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "mspine"); }; }), shield = cl_piece(61, "shield", S, 1415, 290, 2510, 800, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "mshield"); }; }), disc = cl_piece(62, "disc", S, 1705, 300, 2215, 810, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "mdisc"); }; });
    ClPiece flag[2]; for (int i = 0; i < 2; i++) flag[i] = cl_piece(63 + i, T, S, i ? 2395 : 855, 225, i ? 3275 : 1735, 590, kx, ky, [&] { return [=](BcCanvas& c) { cl_flag(c, q.team[i], i ? 2405 : 865, 235, 861); }; });
    auto names = [&](int side) { return [=](BcCanvas& c) {
        cl_art(c, "mrail"); const BcTeam &A = q.team[0], &H = q.team[1]; const bool ra = A.rank > 0 && A.rank < 26, rh = H.rank > 0 && H.rank < 26; if (side == 0) { const float most = 1459 - 230 - (ra ? 110 : 0), w = cl_text(c, "abk", 1459, 697, 90, cl_name(A, 90, most), CLW, most, 1); if (ra) cl_text(c, "arial-bold", 1459 - w - 43, 696, 64, std::to_string(A.rank), CLW, 100, 1); }
        else { const float x = 2360 + (rh ? 105 : 0), most = 3560 - x; if (rh) cl_text(c, "arial-bold", 2360, 696, 64, std::to_string(H.rank), CLW, 90); cl_text(c, "abk", x, 697, 90, cl_name(H, 90, most), CLW, most); } }; };
    const ClPiece n0 = cl_piece(65, T, S, 70, 540, 1930, 785, kx, ky, [&] { return names(0); }), n1 = cl_piece(66, T, S, 1930, 540, 3800, 785, kx, ky, [&] { return names(1); });
    const ClPiece head = cl_piece(67, l1 + "|" + l2, S, 615, 50, 3375, 310, kx, ky, [&] { return [=](BcCanvas& c) { cl_head(c, "mhead", 2010, 159, 62, 2300, 245, 57, 2250, l1, l2, true); }; }); ClPiece venue; if (!ve.empty()) venue = cl_piece(68, ve, S, 440, 745, 3420, 960, kx, ky, [&] { return [=](BcCanvas& c) { const float w = std::min(2880.f, std::max(1500.f, cl_wide_of("abk", 68, ve) + 270)); cl_wide(c, "mvenue", 1925 - w / 2 - 673, 0, w, 90); cl_text(c, "abk", 1925, 876, 68, ve, CLW, w - 230, 0); }; });
    const float cy = S.Y + 520 * S.s, cx = 960, l = S.X, r = S.X + 3800 * S.s, T0 = .56f; const bool ring = t < 1.75f; ClM R; R.px = cx; R.py = cy; R.yaw = 1.05f * (1 - cl_in(t, .02f, .62f)); R.pitch = .22f * (1 - cl_in(t, .1f, .5f)); R.roll = .16f * (1 - cl_in(t, .1f, .5f)); R.ey = cy - 80;
    ClM M; M.px = 960; M.py = cy; M.yaw = R.yaw - .55f * out; M.roll = R.roll; M.pitch = R.pitch; M.tz = 240 * out * out; M.tx = 420 * (1 - cl_in(t, .10f, .5f)); M.ty = 60 * (1 - cl_in(t, .10f, .5f)); M.ey = cy - 60; auto slide = [&](float dx, float dy) { ClM m = M; m.tx += dx; m.ty += dy; return m; };
    if (t < .4f) { cl_light("spark", 1010, 210, 260, 60, cl_hump(t, 0, .05f, .08f, .2f)); cl_light("streak", 960, 220, 520, 60, cl_hump(t, 0, .05f, .06f, .16f)); cl_sparks(t, 960, cy, 5); }
    if (ring) cl_rings(R, t - .05f, cx, cy, 1900, 230, .80f, true, 17);
    // the bar it is all built on comes turning in as a cylinder: dark segments with red ones between
    const float w = cl_in(t, .10f, .34f); if (w > 0) { cl_put(spine, a * std::min(1.f, w * 2), M); cl_put(shield, a * std::min(1.f, w * 2), M); }
    for (int i = 0; i < 2; i++) { const float d = cl_in(t, T0 + .08f, .4f); if (d > 0) cl_put(i ? n1 : n0, a, slide((i ? 760 : -760) * (1 - d), 0)); }
    if (w > 0) { ClM m = M; cl_put(disc, a * std::min(1.f, w * 2), m); }
    for (int i = 0; i < 2; i++) { const float e = cl_back(t, T0 + .02f, .42f); if (t > T0 + .02f) cl_put(flag[i], a, slide((i ? 700 : -700) * (1 - e), 0)); }
    const float h = cl_in(t, .08f, .34f); if (h > 0) { ClM m = M; m.pitch -= .5f * (1 - h) + 1.4f * ramp1(out, .1f, .5f); cl_put(head, a * h, m); }
    if (venue.t) { const float b = cl_in(t, 1.05f, .30f); if (b > 0) { ClM m = cl_flip(venue, b * (1 - ramp1(out, 0, .4f))); m.tx = M.tx; cl_put(venue, a * std::min(1.f, 2.5f * b), m); } }
    if (ring) cl_rings(R, t - .05f, cx, cy, 1900, 230, .80f, false, 17);
    if (t < 1.4f) { for (int i = 0; i < 2; i++) { const float f = cl_hump(t, .42f, .56f, .74f, 1.0f), X = 960 + (i ? 1 : -1) * (120 + 260 * (t - .42f)); cl_light("haze", X, cy, 1100 * f, 260 * f, f); cl_light("flare", X, cy, 640 * f, 640 * f, f); } cl_run(t, .12f, .55f, 0, 1700, cy + 10, 1900, 46); cl_run(t, .34f, .55f, 1900, 200, cy + 90, 1900, 40); }
    if (out > 0) { const float f = cl_hump(out, 0, .25f, .6f, 1); cl_light("haze", 1300 - 700 * out, cy, 1100 * f, 460 * f, f); cl_light("flare", 1260 - 700 * out, cy, 800 * f, 800 * f, f); }
    for (float z : {1.6f, 6.4f}) { cl_run(t, z, .8f, l, r, S.Y + 300 * S.s, 1100, 26, a); cl_run(t, z + .15f, .8f, r, l, S.Y + 752 * S.s, 1100, 26, a); }
}
// ---------------------------------------------------------------- the whole picture: the batting order and the defense in the red studio
static ClPiece cl_studio(int slot, const char* n, float kx, float ky) { const std::string f = std::string("c") + n; return cl_piece(slot, n, {1, 0, 0}, 0, 0, 1920, 1080, std::min(1.334f, kx), std::min(1.334f, ky), [&] { return [=](BcCanvas& c) { c.image(kit(f.c_str()), 0, 0, 1920, 1080); }; }); }      // (soft all over: no more dots than the file has)
static void cl_cover(ClPiece& p, float kx, float ky) { (void)kx; (void)ky; p.x = p.y = 0; p.w = 1920; p.h = 1080; }
static ClPiece cl_ground(int slot, const char* n, float kx, float ky) { const ClArt& A = cl_at(n); const std::string f = n; return cl_piece(slot, n, {.5f, 0, 0}, A.x, A.y, A.x + A.w, A.y + A.h, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, f.c_str()); }; }); }
static ClPiece cl_crest(int slot, float x, float y, float s, float kx, float ky) { return cl_piece(slot, "disc", {s, x, y}, 0, 0, 290, 290, kx, ky, [&] { return [=](BcCanvas& c) { c.image(kit("ccdisc"), 14, 10, 262, 262); }; }); }
static void cl_order(int s, float t, float out, const BcGame& g, float kx, float ky) {
    const BcTeam& T = g.team[s]; ClPiece back = cl_studio(70, "sweep", kx, ky); cl_cover(back, kx, ky); const ClPiece field = cl_ground(71, "lfield", kx, ky), crest = cl_crest(72, 1341, 120, .5f, kx, ky); const ClSheet S = {.5f, 0, 0}; char k[100]; snprintf(k, sizeof k, "%d %x %d ", T.id, T.c1, T.rank); const std::string key = k + T.school;
    const float a = 1 - ramp1(out, .35f, 1), on = ramp1(t, 0, .16f), n1 = cl_wide_of("abk", 68, upper(T.school)); (void)n1; const std::string name = (T.rank > 0 && T.rank < 26 ? std::to_string(T.rank) + " " : "") + upper(T.school);
    const ClPiece bar = cl_piece(73, "bar", S, 0, 110, 2400, 500, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "lover"); }; }), head = cl_piece(74, key, S, 90, 180, 2190, 460, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "lgold"); cl_art(c, "lplaque"); const uint32_t rgb = clear_of_dark(T.c1); c.round(131, 212, 415, 101, 16, mix(rgb, .86f, 8), mix(rgb, 1.0f, 40), 1); c.round(131, 313, 415, 102, 16, mix(rgb, .82f), mix(rgb, 1.0f, 4), 1); c.rect(131, 296, 415, 17, mix(rgb, 1.0f, 40)); c.rect(131, 313, 415, 18, mix(rgb, .82f)); put_logo(c, logo_for(T, mix(rgb, .92f)), 338, 313, 380, 176, 1); cl_text(c, "abk", 639, 295, 67, name, CLW, 1330); cl_text(c, "abk", 633, 392, 67, "STARTING LINEUP", CLW, 1330); }; });
    // beside the names: what they hit this season, or in a game of its own, where nobody has numbers, his year and the state he comes from
    struct Col { const char* n; float w; }; static const Col SEASON[3] = {{"AVG", 250}, {"HR", 180}, {"RBI", 224}}, PLAIN[2] = {{"YEAR", 220}, {"HOME", 220}}; bool hits = false, home = false; for (const BcRow& r : g.order[s]) { hits |= g.season && !r.avg.empty(); home |= !r.from.empty() || (r.year >= 0 && r.year < 4); }
    const Col* const col = hits ? SEASON : PLAIN; const int cols = hits ? 3 : home ? 2 : 0; float more = 0; for (int i = 0; i < cols; i++) more += col[i].w - 18; const float down = cols ? 62 : 0;
    const ClPiece stack = cl_piece(75, "stack" + std::to_string((int)more), S, 50, 480, 1710 + more, 1900 + down, kx, ky, [&] { return [=](BcCanvas& c) { if (cols) { c.round(1524, 512, more + 115, 110, 14, 0x070708, .95f); c.round(1532, 520, more + 99, 110, 10, 0x3a3a3c, .55f); c.round(1536, 524, more + 91, 110, 8, 0x0a0a0b); float x = 1538; for (int i = 0; i < cols; i++) { cl_text(c, "abk", x + col[i].w / 2, 581, 36, col[i].n, CLY, col[i].w - 20, 0, 1, 0); x += col[i].w - 18; } } cl_wide(c, "lstack", 0, down, 1616 + more, 700); }; });
    ClM B; B.z = 1.0f + .10f * (1 - cl_in(t, 0, 1.2f)); cl_put(back, a * on, B);
    {   // over the infield first, from high above, then the whole park swings into its place and never quite stands still
        const float e = cl_in(t, .05f, 1.15f); ClM m; m.px = 1170; m.py = 690; m.z = 2.3f - 1.3f * e + .012f * std::sin(t * .4f); if (cols) { m.px = 1170 + 260 * e; m.z *= 1 - .12f * e; } m.roll = -.42f * (1 - e); m.tx = -240 * (1 - e) + (cols ? 60 * e : 0); m.ty = -170 * (1 - e) + (cols ? 46 * e : 0); cl_put(field, a * on, m); const float q = cl_in(t, .8f, .35f); if (q > 0) { ClM u; u.px = crest.x + crest.w / 2; u.py = crest.y + crest.h / 2; u.z = 1 + 1.6f * (1 - q); cl_put(crest, a * q, u); }
    }
    const float h = cl_in(t, .22f, .36f); if (h > 0) { ClM m; m.tx = -1200 * (1 - h) - 300 * ease(out) * out; cl_put(bar, a, m); m.tx = -1500 * (1 - cl_in(t, .28f, .40f)) - 300 * ease(out) * out; cl_put(head, a, m); }
    const float st = cl_in(t, .50f, .3f); { ClM m; m.tx = -300 * ease(out) * out; cl_put(stack, a * st, m); }
    for (int i = 0; i < 9; i++) {
        const BcRow& R = g.order[s][i]; const float dy = i * 134.35f + down, open = .55f + .085f * i; const std::string nm = upper(R.name.empty() ? R.last : R.name); static const char* const YEAR[] = {"FR", "SO", "JR", "SR"}; const std::string v[3] = {hits ? R.avg : R.year >= 0 && R.year < 4 ? YEAR[R.year] : "", hits ? R.hr >= 0 ? std::to_string(R.hr) : "" : R.from, hits && R.rbi >= 0 ? std::to_string(R.rbi) : ""}; const std::string v0 = v[0], v1 = v[1], v2 = v[2];
        const ClPiece p = cl_piece(76 + i, key + nm + R.pos + R.bats + "/" + v0 + "/" + v1 + "/" + v2, S, 130, 565 + dy, 1625 + more, 725 + dy, kx, ky, [&] { return [=](BcCanvas& c) { cl_wide(c, "lrow", 0, dy, 1470 + more, 700); cl_art(c, "lpos", 0, dy); cl_art(c, "lbats", 0, dy); cl_art(c, "lname", 0, dy); cl_text(c, "abk", 307, 672 + dy, 54, upper(R.pos), CLY, 170, 0); cl_text(c, "abk", 519, 672 + dy, 54, upper(R.bats), CLW, 150, 0); cl_text(c, "abk", 667, 672 + dy, 54, nm, CLW, 850); const std::string w[3] = {v0, v1, v2}; float x = 1538; for (int n = 0; n < cols; n++) { cl_wide(c, "lbats", x - 404, dy, col[n].w, 60); cl_text(c, "abk", x + col[n].w / 2, 672 + dy, 54, w[n], CLW, col[n].w - 68, 0); x += col[n].w - 18; } }; });
        const float q = cl_in(t, open, .24f), z = cl_in(t, .25f + .03f * i, .3f); if (z <= 0) continue; ClM m; m.px = p.x + p.w / 2; m.py = p.y + p.h / 2; m.pitch = 1.42f * (1 - q); m.ex = m.px; m.ey = 1500 - 960 * q; m.tx = -700 * (1 - z) - 300 * ease(out) * out; m.ty = 26 * (9 - i) * .5f * (1 - q); cl_put(p, a * z, m); const float f = cl_hump(t, open, open + .07f, open + .1f, open + .34f); if (f > 0) cl_light("haze", p.x + p.w * .4f, m.py, 640 * f, 70 * f, .55f * f * a);
    }
    for (float z : {1.7f, 6.7f, 11.7f}) { cl_run(t, z, 1.1f, 0, 1150, 88 * 1.0f, 900, 24, a); cl_run(t, z + .3f, 1.1f, 800, 60, 940, 900, 24, a); } { const float f = .5f + .5f * std::sin(t * 1.1f); cl_light("streak", 1560, 40, 1700, 90, .22f * f * a * on, 0xffc060, .10f); }
    if (t < .3f) cl_light("haze", 960, 540, 2400, 900, cl_hump(t, 0, .06f, .08f, .3f) * .5f); if (out > 0) { const float f = cl_hump(out, 0, .4f, .6f, 1); cl_light("haze", 960, 540, 2600 * f, 1000 * f, f * .8f); }
}
struct ClPost { const char* n; float x, y, w; int f; float at; };         // where a man's sign stands on the sheet (its red foot), how wide, his number in BcGame::field (P C 1B 2B 3B SS LF CF RF), when it comes
static const ClPost CL_POST[9] = {{"LF", 914, 666, 532, 6, 1.26f}, {"CF", 1668, 604, 520, 7, 1.20f}, {"RF", 2387, 686, 554, 8, 1.26f}, {"SS", 1217, 874, 594, 5, 1.02f}, {"2B", 2037, 896, 594, 3, 1.02f}, {"3B", 897, 1124, 650, 4, .78f}, {"P", 1609, 1086, 642, 0, .72f}, {"1B", 2300, 1160, 660, 2, .78f}, {"C", 1550, 1396, 720, 1, .48f}};
static std::string cl_short(const std::string& s) { std::string n = upper(s); const size_t i = n.find(' '); if (i == std::string::npos || i < 1 || n[1] == '.') return n; return n.substr(0, 1) + ". " + n.substr(i + 1); }
static void cl_defense(float t, float out, const BcGame& g, float kx, float ky) {
    const BcTeam& T = g.team[g.bottom ? 0 : 1]; ClPiece back = cl_studio(86, "back", kx, ky); cl_cover(back, kx, ky); const ClPiece field = cl_ground(87, "dfield", kx, ky), crest = cl_crest(88, 887, 44, .5f, kx, ky); const ClSheet S = {.5f, 0, 0}; char k[120]; snprintf(k, sizeof k, "%d %x ", T.id, T.c1); const std::string key = k + T.school + T.nick + T.record + T.conf + T.within; const float a = 1 - ramp1(out, .35f, 1), on = ramp1(t, 0, .18f);
    // the ring of the studio opens like a lens, the park lies down in it
    const float e = cl_in(t, 0, 1.0f); { ClM m; m.z = 1.85f - .85f * e; m.py = 520; m.roll = -.10f * (1 - e); cl_put(back, a * on, m); } { ClM m; m.px = 960; m.py = 900; m.z = .52f + .48f * cl_in(t, .05f, 1.05f) + .008f * std::sin(t * .45f); m.pitch = -.75f * (1 - cl_in(t, .05f, 1.0f)); m.ty = -170 * (1 - cl_in(t, .05f, 1.0f)); m.ey = 420; cl_put(field, a * ramp1(t, .08f, .3f), m); }
    { const float q = ramp1(t, 0, .62f), b = cl_in(t, 1.0f, .3f); ClM m; m.px = crest.x + crest.w / 2; m.py = crest.y + crest.h / 2; m.ex = m.px; m.ey = m.py; if (q < 1) { m.z = 1.6f + 5.5f * q * q * q; m.ty = 330 - 900 * q * q * q; cl_put(crest, a * std::min(1.f, 6 * q) * (1 - ramp1(q, .86f, 1)), m); } else if (b > 0) { m.z = .8f + .2f * b; m.ty = 0; cl_put(crest, a * b, m); } }
    for (int o = 0; o < 9; o++) {
        const ClPost& P = CL_POST[o]; const std::string who = P.f == 0 && !g.pitcher.last.empty() ? cl_short(g.pitcher.first + " " + g.pitcher.last) : cl_short(g.field[P.f]); const float z = P.w / 720, cx = (P.x + P.w / 2) / 2, base = (P.y + 300 * z) / 2, n = t - P.at; if (n < 0) continue; const std::string pos = P.n;
        const ClPiece s = cl_piece(89 + o, who + pos, {.5f * z, P.x / 2, P.y / 2}, -20, -10, 750, 400, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "dshade", -1550, -1396); cl_art(c, "dped", -1550, -1396); cl_art(c, "dstrip", -1550, -1396); cl_text(c, "impact", 360, 131, 71, who, 0x101010, 590, 0, 1.56f, 0); cl_text(c, "arial-bi", 360, 241, 69, pos, CLW, 200, 0, 1, .7f); }; });
        const float l = cl_hump(n, 0, .16f, .30f, .62f), q = cl_in(n, .16f, .30f); if (l > 0) { const BcTex& b = cl_fx("beam"); if (b.id) { const float w = 170 * z, h = 560; float c[4][3] = {{cx - w * .8f, base - h, 1}, {cx + w * .8f, base - h, 1}, {cx - w / 2, base, 1}, {cx + w / 2, base, 1}}; cl_face(b, c, 0, 0, 1, 1, l * a, 0xffffff, 1); } cl_light("halo", cx, base, (180 + 260 * n) * z, (80 + 120 * n) * z, l * a); }
        if (q > 0 && s.t) { ClM m; m.px = s.x + s.w / 2; m.py = base; m.ex = m.px; m.ey = m.py; m.pitch = -1.45f * (1 - q); m.yaw = .6f * (1 - q); cl_put(s, a * std::min(1.f, q * 2), m); const float f = cl_hump(n, .30f, .40f, .48f, .86f); cl_light("haze", cx, base - 30, 520 * z * f, 200 * z * f, f * a); cl_light("flare", cx, base - 34, 420 * z * f, 420 * z * f, f * a); }
    }
    std::string l2 = T.record.empty() ? "" : T.record + (T.within.empty() || T.conf.empty() ? "" : "   " + T.within + " " + upper(T.conf)); if (l2.empty() && !T.conf.empty()) l2 = upper(T.conf) + " CONFERENCE"; const std::string l1 = upper(T.school + (T.nick.empty() ? "" : " " + T.nick));
    const ClPiece foot = cl_piece(98, key, S, 480, 1715, 3310, 1985, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "dunder"); if (!l2.empty()) { cl_art(c, "dstat"); cl_text(c, "abk", 1065, 1922, 50, l2, CLW, 2100); } cl_wide(c, "dtitle", 0, 0, std::min(2300.f, std::max(900.f, cl_wide_of("abk", 53, l1) + 370)), 200); cl_text(c, "abk", 1065, 1823, 53, l1, CLW, 1950); cl_flag(c, T, 484, 1734, 560); }; });
    { const float q = cl_in(t, .30f, .5f), f = cl_hump(t, .5f, .62f, .7f, 1.0f); if (q > 0) { ClM m; m.tx = -1100 * (1 - q); cl_put(foot, a, m, 0, 0, std::max(.21f, cl_in(t, .55f, .45f)), 1); } cl_light("flare", 380, 925, 460 * f, 460 * f, f * a); }
    for (float z : {2.1f, 7.f, 12.f}) { cl_run(t, z, 1.0f, 250, 1650, 916, 1000, 24, a); cl_run(t, z + .2f, 1.0f, 1650, 300, 982, 1000, 24, a); } { const float f = .5f + .5f * std::sin(t * 1.1f); cl_light("streak", 1480, 44, 1700, 90, .2f * f * a * on, 0xffc060, .10f); }
    if (out > 0) { const float f = cl_hump(out, 0, .4f, .6f, 1); cl_light("haze", 960, 540, 2600 * f, 1000 * f, f * .8f); }
}

// ---------------------------------------------------------------- from one picture to the next: rails with the studio on them come from both sides and close, the medallion turns in on a blue light; then they part
struct ClRail { float x, w; };
static void cl_gate_warm(const BcGame& g, bool start, float kx, float ky) {
    cl_studio(100, "back", kx, ky); cl_piece(101, "disc", {1.25f, 960 - 295.f, 540 - 295.f}, 0, 0, 472, 472, kx, ky, [&] { return [=](BcCanvas& c) { c.image(kit("cmdisc"), 0, 0, 472, 471); }; }); cl_piece(111, "vanes", {.84f, 0, 0}, 590, 60, 1050, 170, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "cvanes"); }; }); for (const char* n : {"flare", "haze", "bandin", "bandout", "streak", "spark", "halo"}) cl_fx(n); (void)g; if (start) cl_fx("wall");
}
static bool cl_gate_ready(const BcGame& g, bool start, float kx, float ky) { const bool late = s_late; s_late = false; cl_gate_warm(g, start, kx, ky); const bool ok = !s_late; s_late = late; return ok; }
static float s_cl_map = -1; static bool s_cl_skip = false;                // since when the map is there (in s_gate.n); somebody pressed a button
static bool cl_mapped(const BcGame& g) { return !g.venue.empty() && !g.state.empty() && !g.city.empty() && !s_land.empty(); }
static void cl_rails(float in, float out, float kx, float ky) {           // in: 0 to 1 they close, out: 0 to 1 they part
    ClPiece b = cl_studio(100, "back", kx, ky); if (!b.t || !b.t->id) return; const BcTex& T = *b.t; const BcTex& K = cl_plain(0x050506); const ClPiece V = cl_piece(111, "vanes", {.84f, 0, 0}, 590, 60, 1050, 170, kx, ky, [&] { return [=](BcCanvas& c) { cl_art(c, "cvanes"); }; }); const int N = 12; const float H = 1080.f / N;
    for (int i = 0; i < N; i++) {
        const float s = i & 1 ? 1 : -1, d = std::fabs(i - 5.5f) / 5.5f, e = ease((in - .28f * (1 - d)) / .72f), q = ramp1(out, .30f * d, .30f * d + .70f), x = s * 2150 * (1 - e) + s * -2250 * q * q; if (std::fabs(x) > 2100) continue; const float y = i * H;
        s_q.push_back({T.id, T.w, T.h, x, y, 1920, H + .6f, 0, (float)i / N, 1, (float)(i + 1) / N, 1});
        const float edge = 1 - ramp1(in, .8f, 1) + ramp1(out, 0, .2f); if (edge > 0 && V.t && V.t->id) for (float X : {x, x + 1920}) { const float w = 470, h = H, k = 34; float c[4][3] = {{X - w / 2 + k, y - .5f, 1}, {X + w / 2 + k, y - .5f, 1}, {X - w / 2 - k, y + h + .5f, 1}, {X + w / 2 - k, y + h + .5f, 1}}; cl_face(K, c, 0, 0, 1, 1, 1); cl_put(V, 1, ClM{0, 0, 0, 0, 0, X - V.x - V.w / 2, y + 7 - V.y}); cl_light("streak", X, y + H - 3, 620, 16, .5f * std::min(1.f, edge), 0xffb060); }      // red blocks on black rails run ahead of it and behind
        if (in < 1 || out > 0) cl_fill(K, x, y - 2, 1920, 3.5f, .8f);
    }
}
// the way to the ballpark: the country, the state, the town
struct ClView { float s, fx, fy; };                                    // how large a unit of the map is, which point of it stands at 960, 540
static void cl_map(float t, float a, const BcGame& g, float kx, float ky) {
    const BcTeam& H = g.team[1]; float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f; for (const ClLand& L : s_land) if (L.st == g.state) { for (size_t i = 0; i + 1 < L.p.size(); i += 2) { bx0 = std::min(bx0, L.p[i]); bx1 = std::max(bx1, L.p[i]); by0 = std::min(by0, L.p[i + 1]); by1 = std::max(by1, L.p[i + 1]); } } if (bx1 < bx0) return;
    const float zoom = std::min(1050 / (bx1 - bx0), 760 / (by1 - by0)), S0 = 1.62f; const float q = soft(ramp1(t, 1.15f, 1.70f)), s = S0 * std::pow(zoom / S0, q) * (1 + .035f * ramp1(t, 0, 1.2f) + .02f * ramp1(t, 1.6f, 4)), fx = 487 + ((bx0 + bx1) / 2 - 40 / zoom - 487) * std::min(1.f, q * 1.02f) * (1 - std::pow(1 - q, 3.f) * 0), fy = 300 + ((by0 + by1) / 2 - 300) * q;
    const float gate = soft(ramp1(t, 1.25f, 1.6f)); ClPiece wall = cl_piece(102, "wall", {1, 0, 0}, 0, 0, 1920, 1080, .5f, .5f, [&] { return [=](BcCanvas& c) { c.image(kit("cfxwall"), 0, 0, 1920, 1080); }; }); cl_cover(wall, kx, ky); { ClM m; m.z = 1.06f + .05f * t; cl_put(wall, a, m); }
    // the land is painted twice: the whole country, and the state on its own as large as it will be
    const std::string st = g.state; const ClPiece us = cl_piece(103, "us", {S0, 960 - 487 * S0, 540 - 300 * S0}, -5, -5, 980, 615, std::min(kx, 1.5f), std::min(ky, 1.5f), [&] { return [=](BcCanvas& c) { for (const ClLand& L : s_land) if (L.st == "US" || L.st == "AK" || L.st == "HI") { std::vector<float> o = L.p; for (size_t i = 0; i < o.size(); i += 2) { o[i] += 1.6f; o[i + 1] += 2.2f; } c.poly(o, 0x1e0000, .5f); } for (const ClLand& L : s_land) if (L.st == "US" || L.st == "AK" || L.st == "HI") c.poly(L.p, 0x5e0202); for (const ClLand& L : s_land) if (L.st != "US") for (size_t i = 0; i + 1 < L.p.size(); i += 2) { const size_t j = (i + 2) % L.p.size(); const float x = L.p[i], y = L.p[i + 1], u = L.p[j] - x, v = L.p[j + 1] - y, n = std::sqrt(u * u + v * v); if (n < .05f) continue; const float ox = -v / n * .35f, oy = u / n * .35f; c.poly({x + ox, y + oy, x + u + ox, y + v + oy, x + u - ox, y + v - oy, x - ox, y - oy}, 0x7c0a08, .55f); } }; });
    const ClPiece one = cl_piece(104, st, {zoom, 0, 0}, bx0 - 6 / zoom * 8, by0 - 6 / zoom * 8, bx1 + 6 / zoom * 8, by1 + 6 / zoom * 8, kx, ky, [&] { const float z = zoom; return [=](BcCanvas& c) {
        for (const ClLand& L : s_land) if (L.st == st) { std::vector<float> o = L.p; for (int k = 5; k > 0; k--) { for (size_t i = 0; i < o.size(); i += 2) { o[i] = L.p[i] + k * 1.6f / z; o[i + 1] = L.p[i + 1] + k * 2.4f / z; } c.poly(o, 0, .14f); } }
        std::vector<float> keep = c.p; for (const ClLand& L : s_land) if (L.st == st) c.poly(L.p, 0xa06a18); for (int y = 0; y < c.h; y++) { const float Y = y / c.ky, v = std::fmod(Y * z / 26, 1.f), k = v < .5f ? 1.06f - .5f * std::fabs(v - .25f) : .80f + .1f * std::fabs(v - .75f); for (int x = 0; x < c.w; x++) { float* d = &c.p[((size_t)y * c.w + x) * 4]; const float* b = &keep[((size_t)y * c.w + x) * 4]; if (d[3] <= b[3] + .003f && d[0] <= b[0] + .003f) continue; for (int i = 0; i < 3; i++) d[i] = std::min(1.f, d[i] * k); } }
    }; });
    const ClPiece floor = cl_piece(105, "dots", {1, 0, 0}, 0, 0, 1920, 1080, std::min(kx, 1.f), std::min(ky, 1.f), [&] { return [=](BcCanvas& c) { c.rect(0, 0, 1920, 1080, [](float v, float* o) { o[0] = .30f - .10f * v; o[1] = .004f; o[2] = .006f; }); for (int y = 0; y < 62; y++) for (int x = 0; x < 108; x++) c.round(x * 18.f + 3, y * 18.f + 3, 11, 11, 3, 0x6a0304, .45f); }; });
    auto X = [&](float x) { return 960 + (x - fx) * s; }; auto Y = [&](float y) { return 540 + (y - fy) * s; }; ClM V; V.yaw = -.10f + .05f * q; V.roll = .035f - .015f * q; V.pitch = -.12f;
    auto land = [&](const ClPiece& p, float px0, float py0, float px1, float py1, float al, uint32_t rgb = 0xffffff, int add = 0) { if (!p.t || !p.t->id) return; float c[4][3]; const float x0 = X(px0), y0 = Y(py0), x1 = X(px1), y1 = Y(py1); if (V.at(x0, y0, 0, c[0]) && V.at(x1, y0, 0, c[1]) && V.at(x0, y1, 0, c[2]) && V.at(x1, y1, 0, c[3])) cl_face(*p.t, c, 0, 0, 1, 1, al, rgb, add); };
    if (gate < 1) land(us, -5, -5, 980, 615, a); if (gate > 0 && floor.t && floor.t->id) { ClPiece f = floor; cl_cover(f, kx, ky); ClM m; m.z = 1.25f; m.yaw = V.yaw; m.pitch = V.pitch; m.roll = V.roll; cl_put(f, a * gate, m); }
    const float lit = ramp1(t, .28f, .5f); const float mg = 48 / zoom; land(one, bx0 - mg, by0 - mg, bx1 + mg, by1 + mg, a * lit); { const float f = cl_hump(t, .3f, .42f, .5f, .8f); land(one, bx0 - mg, by0 - mg, bx1 + mg, by1 + mg, a * f * .9f, 0xffffff, 1); }
    // the strap over the country
    {   const std::string l = cl_event(g); const ClPiece p = cl_piece(106, l, {.40f, 250, 40}, 0, 520, 3560, 800, kx, ky, [&] { return [=](BcCanvas& c) { const float w = std::min(2300.f, cl_wide_of("abk", 86, l)), W = w + 1000; cl_wide(c, "mrail", 1700 - W / 2 - 81, 0, W, 260); const float x = 1700 - W / 2; BcPic e = kit("cbespn"); for (uint32_t& q : e.px) if ((q & 255) > 60) q = (q & 0xff000000u) | 0x1c16dc; c.image(e, x + 230, 606, 356, 108); cl_text(c, "abk", x + 760, 697, 86, l, CLW, 2300); }; });
        const float h = cl_in(t, .05f, .4f); if (gate < 1) { ClM m = V; m.tx = -900 * (1 - h); m.z = std::max(.01f, 1 + (s / S0 - 1) * .8f); m.ty = -(m.z - 1) * 240;
            const float ly0 = 540 + (by0 - 300) * S0, ly1 = 540 + (by1 - 300) * S0, lx0 = 960 + (bx0 - 487) * S0, lx1 = 960 + (bx1 - 487) * S0; auto over = [&](float y) { return std::max(0.f, std::min(ly1, y + 128) - std::max(ly0, y - 16)) * std::max(0.f, std::min(lx1, 1540.f) - std::max(lx0, 380.f)); }; if (over(248) > 900) { const float d = over(560) < over(248) * .2f ? 312 : 0; m.ty += d * m.z; }      // not over the state it is about
            cl_put(p, a * (1 - ramp1(t, 1.35f, 1.6f)), m); } }
    if (t < 1.2f) for (int i = 0; i < 7; i++) { const float at = .22f + .30f * cl_rnd(i, 21), k = ramp1(t, at, at + .42f), an = (i - 3) * .11f; if (k <= 0 || k >= 1) continue; const float d = 1500 - 2700 * k; cl_light("spark", 760 + std::cos(an) * d, 480 + std::sin(an) * d * 1.6f, 900, 44, a * std::min(1.f, 5 * std::min(k, 1 - k)), 0xffffff, an + 3.1416f); }
    // where it is: a sign that sends out rings, the school's flag, the name of the park and the town
    const float n = t - 1.62f; if (n > 0 && g.spot[0] > 0) {
        float o[3]; if (V.at(X(g.spot[0]), Y(g.spot[1]), 0, o)) { const ClPiece pin = cl_piece(107, "pin", {.5f, 0, 0}, 0, 0, 120, 120, kx, ky, [&] { return [=](BcCanvas& c) { c.round(8, 14, 104, 104, 16, 0x000000, .4f); c.round(8, 8, 104, 104, 16, 0x060606); c.round(20, 20, 80, 80, 12, 0xf2f2f0); c.round(28, 28, 64, 64, 8, 0x0c0c0d); c.circle(60, 60, 20, 0xf2f2f0); c.circle(60, 60, 12, 0x0c0c0d); }; }); const float b = cl_back(n, 0, .25f); ClM m; m.px = 30; m.py = 30; m.z = std::max(.01f, b); m.tx = o[0] - 30; m.ty = o[1] - 30; cl_put(pin, a * std::min(1.f, n * 8), m); for (int i = 0; i < 3; i++) { const float k = std::fmod(n + 1.05f - i * .35f, 1.05f) / 1.05f; if (n > i * .35f) cl_light("halo", o[0], o[1], 60 + 210 * k, 60 + 210 * k, a * (1 - k) * .8f); } }
        const std::string v = upper(g.venue), c1 = upper(g.city) + ", " + g.state; const bool cws = cl_series(g); char k[40]; snprintf(k, sizeof k, "%d %x %d", H.id, H.c1, cws); const bool right = X(g.spot[0]) < 900; const float bx = right ? 880 : 190, by = Y(g.spot[1]) > 640 ? 220 : 560; const float P = .46f;
        const ClPiece f = cl_piece(108, k, {P, bx + 50, by - (cws ? 60.f : 0.f)}, 0, 0, 870, cws ? 480 : 350, kx, ky, [&] { return [=](BcCanvas& c) { if (cws) c.image(kit("ccdisc"), 4, 4, 471, 471); else cl_flag(c, H, 0, 0, 861); }; }), nm = cl_piece(109, v, {P, bx - 40, by - 106}, 0, 530, 2900, 790, kx, ky, [&] { return [=](BcCanvas& c) { const float w = std::min(2300.f, cl_wide_of("abk", 88, v)) + 330; cl_wide(c, "mrail", -61, 0, w, 260); cl_text(c, "abk", 20 + w / 2 + 6, 697, 88, v, CLW, w - 300, 0); }; }), ct = cl_piece(110, c1, {P, bx + 14, by + 233}, 0, 0, 2400, 200, kx, ky, [&] { return [=](BcCanvas& c) { const float w = cl_wide_of("abk", 78, c1) + 300; cl_wide(c, "itab", -1582 + 10, -781 + 6, w, 170); cl_text(c, "abk", 10 + w / 2, 128, 78, c1, CLW, w - 240, 0); }; });
        const float e1 = cl_in(n, .06f, .32f), e2 = cl_in(n, .14f, .34f), e3 = cl_in(n, .24f, .34f); auto stand = [&](float e, const ClPiece& p) { ClM m; m.px = bx + 360; m.py = p.y + p.h / 2; m.yaw = .16f; m.roll = .035f; m.pitch = 1.4f * (1 - e); m.tx = 420 * (1 - e); return m; }; if (e3 > 0) cl_put(ct, a * std::min(1.f, 2 * e3), stand(e3, ct)); if (e2 > 0) cl_put(nm, a * std::min(1.f, 2 * e2), stand(e2, nm)); if (e1 > 0) cl_put(f, a * std::min(1.f, 2 * e1), stand(e1, f));
        cl_run(n, .45f, .7f, 0, 1700, by + 24, 1300, 40, a); cl_run(n, .60f, .7f, 1900, 200, by + 316, 1300, 40, a); cl_run(n, 1.6f, .8f, 0, 1700, by + 316, 1300, 30, a);
    }
}
static void cl_gate(float kx, float ky) {
    const int kind = s_gate.kind; if (!kind) return; const float t = s_gate.n / 60, u = s_gate.o < 0 ? 0 : s_gate.o / 60; const BcGame& g = g_bc; const bool start = kind == 1; static bool map = false; if (s_gate.n < 3) { map = start && !s_gate_out && g.on && cl_mapped(g); s_cl_map = -1; s_cl_skip = false; }
    if (start && s_gate.shot && t < .40f && !s_gate.o) s_q.push_back({s_gate.shot, s_gate.sw, s_gate.sh, 0, 0, 1920, 1080, 0, 0, 1, 1, 1}); if (start && s_gate.shot && t < .40f && s_gate.o < 0) s_q.push_back({s_gate.shot, s_gate.sw, s_gate.sh, 0, 0, 1920, 1080, 0, 0, 1, 1, 1});
    const float in = ramp1(t, 0, .34f); const float over = map && s_cl_map >= 0 ? ramp1(s_gate.n - s_cl_map, 0, 9) : 0, go = map ? ramp1(u, 0, .42f) : ramp1(u, 0, .52f);
    if (map && over >= 1) { }
    else cl_rails(in, map ? 0 : go, kx, ky);
    const float cy = 540, m1 = ramp1(t, .16f, .62f), e = 1 - (1 - m1) * (1 - m1) * (1 - m1);
    if (over < 1 && m1 > 0) {                                            // the medallion
        const float ring = t - .14f; ClM R; R.px = 960; R.py = cy; R.yaw = .9f * (1 - ease(ring * 1.6f)); if (ring < 1.7f) cl_rings(R, ring, 960, cy, 1900, 260, .50f, true, 15, (1 - over) * (1 - ramp1(go, .2f, .7f)));
        ClPiece d = cl_piece(101, "disc", {1.25f, 960 - 295.f, 540 - 295.f}, 0, 0, 472, 472, kx, ky, [&] { return [=](BcCanvas& c) { c.image(kit("cmdisc"), 0, 0, 472, 471); }; }); const float f0 = cl_hump(t, .14f, .26f, .40f, .8f); cl_light("haze", 960, cy, 1700 * f0, 620 * f0, f0); ClM m; m.px = 960; m.py = cy; m.z = (.25f + .75f * e) * (1 + .018f * t) * (1 + 4.5f * go * go * go); m.yaw = 7.5f * (1 - e); const float al = (1 - over) * (map ? 1 : 1 - ramp1(go, .45f, .9f));
        if (std::cos(m.yaw) < 0) m.yaw += 3.14159f; cl_put(d, al * std::min(1.f, m1 * 5), m); const float f1 = cl_hump(t, .40f, .50f, .56f, .95f); cl_light("flare", 960 + 170, cy - 190, 760 * f1, 760 * f1, .8f * f1 * al); if (ring < 1.7f) cl_rings(R, ring, 960, cy, 1900, 260, .50f, false, 15, (1 - over) * (1 - ramp1(go, .2f, .7f)));
        cl_run(t, .62f, .8f, -200, 2100, 250, 1500, 34, al); cl_run(t, .70f, .8f, 2100, -200, 830, 1500, 34, al);
    }
    if (map) {
        if (t > .62f) { const size_t n0 = s_q.size(); const bool late = s_late; s_late = false; const float mt = s_cl_map < 0 ? 0 : (s_gate.n - s_cl_map) / 60; if (s_cl_map < 0) for (float u : {1.f, 1.8f, 3.f}) { cl_map(u, .002f, g, kx, ky); s_q.resize(n0); } cl_map(mt, s_cl_map < 0 ? .002f : over * (1 - ramp1(go, .35f, 1)), g, kx, ky); if (s_late && s_cl_map < 0) s_q.resize(n0); else if (s_cl_map < 0) s_cl_map = s_gate.n; s_late = late; }
        if (go > 0) { const float f = cl_hump(go, 0, .35f, .55f, 1); cl_light("haze", 960, cy, 2600 * f, 1000 * f, f * .5f); cl_light("flare", 960, cy, 1400 * f, 1400 * f, f * .8f); }
    } else if (u > 0) { const float f = cl_hump(go, .05f, .3f, .4f, .95f); cl_light("haze", 960, cy, 2200 * f, 520 * f, f * .55f); cl_light("flare", 700 - 500 * go, cy, 900 * f, 900 * f, f * .9f); cl_light("flare", 1220 + 500 * go, cy, 900 * f, 900 * f, f * .9f); }
}
// may it open? the map wants to be seen, unless a button was pressed
static bool cl_pressed() {
#ifndef CLTEST
    static uint32_t was = ~0u; const uint32_t b = (g_pad[0].buttons | g_pad[1].buttons) & (PAD_CROSS | PAD_CIRCLE | PAD_START), n = b & ~was; was = b; return n != 0;      // cross, circle, start
#else
    return false;
#endif
}
static bool cl_gate_hold() { const bool p = cl_pressed(); if (s_gate.kind != 1 || s_gate_out || !g_bc.on || !cl_mapped(g_bc)) return false; if (p && s_cl_map >= 0) s_cl_skip = true; { std::lock_guard<std::mutex> l(s_mx); if (s_new.on && s_new.phase >= 3) return false; } if (s_cl_skip) return false; return s_cl_map < 0 ? s_gate.n < 200 : s_gate.n - s_cl_map < 210; }

// ---------------------------------------------------------------- when each of them is there
// all pictures of a card are asked for before it begins: draw(t) draws it as it is t seconds in; nothing of that is shown
template <class F> static bool cl_made(F draw) { const size_t n = s_q.size(); const bool late = s_late; s_late = false; for (float t : {0.f, .5f, 1.f, 1.6f, 2.4f, 4.f, 6.f}) draw(t); const bool ok = !s_late || g_bc_wait; s_q.resize(n); s_late = late; return ok; }
// between two halves: first the small board (the middle or the end of the inning, who is up next), then the large one with which the next half begins
static ClBoard cl_board(const BcGame& g, bool large, int inn, int bot) {
    ClBoard B; B.l1 = cl_event(g); const std::string o = ordinal(large ? inn + (bot ? 1 : 0) : inn);
    if (large) { B.tab = (bot ? "TOP " : "BOTTOM ") + upper(o); B.l2 = !g.plain && !g.kind.empty() ? upper(g.kind) : cl_where(g); return B; }
    B.tab = (bot ? "END " : "MIDDLE ") + o; const int s = bot ? 0 : 1; std::string d; for (int i = 0; i < 3; i++) { const BcRow& r = g.order[s][(g.up[s] + i) % 9]; if (!r.last.empty()) d += (d.empty() ? "" : ", ") + upper(r.last); } B.l2 = d.empty() ? cl_where(g) : "DUE UP: " + d; return B;
}
static uint32_t s_cl_large = 0;                                         // when the large one was last there
static void cl_half(float t, float out, const BcGame& g, int inn, int bot, float a, float kx, float ky) {
    static const float T1 = 3.5f; const float o = std::max(out, ramp1(t, T1 - .35f, T1)); if (o < 1) cl_small(std::min(t, 90.f), o, g, cl_board(g, false, inn, bot), a, kx, ky, lift());
    if (t > T1 - .1f) { cl_large(t - T1 + .1f, out, g, cl_board(g, true, inn, bot), a, kx, ky, lift()); if (t > T1 + 1.3f) s_cl_large = g_bc.clock; }
}
static void cl_between(float v, bool back, const BcGame& game, float a, float kx, float ky) {      // where the game has no page of its own for it
    static uint32_t from = 0, last = 0; static float was = 0; static bool large = false; static BcGame g; const uint32_t now = g_bc.clock; if (v <= 0) { was = 0; from = 0; return; } if (!from || now - last > 30 || (large != back && v >= was)) { from = now; large = back; g = game; } else if (g_bc.ahead.at && g_bc.replay) { if (now - from > 170) from += std::min(now - from - 170, now - last); for (int i = 0; i < 2; i++) if (g.team[i].runs != game.team[i].runs || g.team[i].hits != game.team[i].hits || g.team[i].errors != game.team[i].errors) g.team[i] = game.team[i]; } last = now; const bool goes = v < was; was = v; const float t = g_bc_wait ? 5 : (now - from) / 60.f, out = goes ? 1 - v : 0;
    if (large && now - s_cl_large < 1500 && s_cl_large && s_cl_large <= from) return;        // (it has been there already, before the game came back)
    const bool late = s_late; s_late = false; auto draw = [&](float u, float o) { if (large) { cl_large(u, o, g, cl_board(g, true, g.half_inn, g.half_bot), a, kx, ky, lift()); if (u > 1.3f) s_cl_large = now; } else cl_half(u, o, g, g.half_inn, g.half_bot, a, kx, ky); }; if (t < .1f) { const uint32_t w = s_cl_large; const bool made = cl_made([&](float u) { draw(u, 0); }); s_cl_large = w; if (!made) { from = now; s_late = late; return; } } draw(t, out); s_late = late;
}
// the two schools: the page of the game for them comes while the map is still there and goes after four seconds. It only says that the card is due; the card waits for the map and has its own time
static struct { bool due = false; uint32_t seen = 0, from = 0, gone = 0; BcGame g; } s_clm;
static void cl_match_due() { const uint32_t now = g_bc.clock; if (now - s_clm.seen > 240 || now < s_clm.seen) { s_clm.due = true; s_clm.from = s_clm.gone = 0; } s_clm.seen = now; }
static void cl_match_run(bool other, float a, float kx, float ky) {
    if (!s_clm.due) return; const uint32_t now = g_bc.clock; static uint32_t last = 0; const bool cut = s_clm.from && now - last > 12; last = now; if (cut || now - s_clm.seen > 900 || now < s_clm.seen || (!s_clm.from && g_bc.phase >= 3)) { s_clm.due = false; return; }      // (something else had the screen meanwhile, or the game has begun)
    if (!s_clm.from) { if (other || (s_gate.kind && s_gate.o < 22)) return; s_clm.from = now; s_clm.g = g_bc; }
    if (!s_clm.gone && (now - s_clm.from > 312 || other || g_bc.replay || g_bc.phase >= 3)) s_clm.gone = now; const float out = s_clm.gone ? ramp1((int)(now - s_clm.gone), 0, 30) : 0; if (out >= 1) { s_clm.due = false; return; }
    const bool late = s_late; s_late = false; const size_t n = s_q.size(); const float t = (now - s_clm.from) / 60.f; if (t < .1f && !cl_made([&](float u) { cl_match(u, 0, s_clm.g, kx, ky); })) { s_clm.from = now; s_late = late; return; } (void)n; cl_match(t, out, s_clm.g, kx, ky); s_late = late; (void)a;
}
// where the pitches to this man went, in the same metal and red: as large and with the same parts as the other look's (tracker in broadcast.cpp)
static void cl_tracker(BcCanvas& c, const BcGame& g) {
    static const char* const KIND[15] = {"4-SEAM", "CHANGEUP", "CURVEBALL", "KNUCKLER", "SCREWBALL", "SINKER", "SLIDER", "SPLITTER", "2-SEAM", "CUTTER", "CIRCLE CHG", "FORKBALL", "KNUCKLE CV", "PALMBALL", "SLURVE"};
    const BcTeam& t = g.team[g.bottom ? 1 : 0]; const BcMan& m = g.batter; const float H = tr_h(g), W = TR_W; auto red = [](float v, float* o) { const float k = v < .5f ? .62f - .30f * v * 2 : .36f + .10f * (v - .5f) * 2; o[0] = k; o[1] = .012f + .04f * (v < .5f ? 1 - v * 2 : 0); o[2] = .016f + .04f * (v < .5f ? 1 - v * 2 : 0); }; auto black = [](float v, float* o) { const float k = v < .5f ? .17f - .20f * v : .02f + .03f * (v - .5f); o[0] = o[1] = o[2] = k; o[2] += .008f; };
    c.round(0, 0, W, H, 34, 0xf2f2f0, 0x6e6e72, 1); c.round(12, 12, W - 24, H - 24, 26, 0x8c1013, 0x3c0406, 1); c.round(24, 24, W - 48, H - 48, 18, 0x070708);
    c.rect(24, 40, W - 48, 172, red); c.rect(24, 206, W - 48, 8, 0xe6b84a); c.rect(24, 24, W - 48, 20, 0x070708);
    std::string ps = m.pos; if (!m.bats.empty()) ps += (ps.empty() ? "" : " / ") + m.bats; float nx = 66; if (!ps.empty()) nx += cl_text(c, "abk", nx, 160, 66, ps, CLY, 330) + 44; const std::string full = upper(m.first.empty() ? m.last : m.first + " " + m.last), brief = m.first.empty() ? full : upper(m.first.substr(0, 1) + ". " + m.last); cl_text(c, "abk", nx, 164, 78, cl_wide_of("abk", 78, full) * .7f > W - 60 - nx ? brief : full, CLW, W - 66 - nx);
    // how good he is, and his school's flag
    c.rect(24, 214, W - 48, 344, black); static const char* const RA[3] = {"CON", "POW", "SPD"}; const std::string vs = m.against.empty() ? "" : " " + m.against;
    for (int i = 0; i < 3; i++) { const float Y = 262 + 102.f * i; const int v = m.rate[i]; cl_text(c, "arial-bold", 60, Y + 40, 52, RA[i] + (i < 2 ? vs : ""), CLW, 250); c.rect(322, Y - 2, 326, 42, 0x9b9b9e); c.rect(327, Y + 3, 316, 32, 0x060607); if (v > 0) { const float w = 316 * std::min(100, v) / 100.f; c.rect(327, Y + 3, w, 32, [](float q, float* o) { const float k = q < .5f ? 1 : .80f; o[0] = .86f * k; o[1] = .10f * k; o[2] = .08f * k; }); cl_text(c, "abk", 834, Y + 44, 60, std::to_string(v), CLW, 180, 1); } }
    cl_flag(c, t, 880, 262, 420); float y = 558; const BcPitch* const p = g.thrown_to.empty() ? nullptr : &g.thrown_to.back();
    if (p && tr_row(*p) && !p->word.empty() && p->came.empty()) { c.rect(24, y, W - 48, 165, black); c.rect(24, y, W - 48, 5, 0x9b9b9e); c.poly({60, y + 134, 96, y + 26, 1290, y + 26, 1254, y + 134}, p->grade == 1 ? 0xf4d634 : 0xf1f1ee); cl_text(c, "abk", 675, y + 108, 62, upper(p->word), 0x141416, 1090, 0, 1, 0); y += 165; }
    else if (p && tr_row(*p) && !p->word.empty()) { c.rect(24, y, W - 48, 165, black); c.rect(24, y, W - 48, 5, 0x9b9b9e); cl_text(c, "arial-bold", 60, y + 108, 62, upper(p->word), CLW, 740); c.poly({838, y + 134, 874, y + 26, 1296, y + 26, 1260, y + 134}, p->grade == 1 ? 0xf4d634 : 0xf1f1ee); cl_text(c, "abk", 1067, y + 108, 58, upper(p->came), 0x141416, 330, 0, 1, 0); y += 165; }
    else if (p && tr_row(*p)) { c.rect(24, y, W - 48, 165, black); c.rect(24, y, W - 48, 5, 0x9b9b9e); const bool best = !p->how; cl_text(c, "arial-bold", 60, y + 108, 62, p->bat ? "SWING TIMING" : "PITCH RELEASE", CLW, 700); c.poly({838, y + 134, 874, y + 26, 1296, y + 26, 1260, y + 134}, best ? 0xf4d634 : 0xf1f1ee); cl_text(c, "abk", 1067, y + 108, 58, p->how < 0 ? "EARLY" : p->how ? "LATE" : "PERFECT", 0x141416, 330, 0, 1, 0); y += 165; }
    // the zone
    c.rect(24, y, W - 48, 1134, [](float v, float* o) { const float k = .055f + .06f * std::max(0.f, 1 - std::fabs(v - .45f) / .55f); o[0] = k * 1.5f; o[1] = k * .72f; o[2] = k * .74f; }); c.rect(24, y, W - 48, 5, 0x9b9b9e); const float cx = 675, cy = y + 545, zw = 225, zh = 285;
    c.rect(cx - zw, cy - zh, 2 * zw, 2 * zh, 0xffffff, .08f); for (int i = 1; i < 3; i++) { c.rect(cx - zw + 2 * zw * i / 3 - 2, cy - zh, 4, 2 * zh, 0xa9a2a2, .7f); c.rect(cx - zw, cy - zh + 2 * zh * i / 3 - 2, 2 * zw, 4, 0xa9a2a2, .7f); }
    c.rect(cx - zw - 14, cy - zh - 14, 2 * zw + 28, 14, 0xf4f4f2); c.rect(cx - zw - 14, cy + zh, 2 * zw + 28, 14, 0xd2d2d0); c.rect(cx - zw - 14, cy - zh, 14, 2 * zh, 0xf4f4f2); c.rect(cx + zw, cy - zh, 14, 2 * zh, 0xf4f4f2);
    { const float py = cy + 372; auto P = [&](float d, uint32_t k) { c.poly({468 + d, py + d, 882 - d, py + d, 882 - d, py + 65 - d * .4f, 675, py + 150 - d * 1.6f, 468 + d, py + 65 - d * .4f}, k); }; P(0, 0xe4e4e2); P(9, 0x2a2224); }
    auto at = [&](const BcPitch& q, float& X, float& Y) { X = cx + std::max(-2.45f, std::min(2.45f, q.x * (g.behind ? -1 : 1))) * zw; Y = cy - std::max(-1.68f, std::min(1.58f, q.y)) * zh; };
    for (size_t i = 0; i + 1 < g.thrown_to.size(); i++) { const BcPitch& q = g.thrown_to[i]; float X, Y; at(q, X, Y); const bool ball = !pitch_strike(q); c.round(X - 64, Y - 58, 128, 128, 64, 0x000000, .45f); track_mark(c, X, Y, 58, ball, 0xf4d634, false); cl_text(c, "abk", X, Y + (ball ? 22 : 26), ball ? 44 : 52, std::to_string(i + 1), ball ? 0xf4f4f2 : 0x141416, ball ? 74 : 90, 0, 1, 0); }
    if (p) { float X, Y; at(*p, X, Y); track_mark(c, X, Y, 78, !pitch_strike(*p), 0xf4d634, true); }
    if (p && p->aimed) { BcPitch q = *p; q.x = p->aim[0]; q.y = p->aim[1]; float X, Y; at(q, X, Y); track_aim(c, X, Y, zw / 9, zh / 11, clear_of_dark(t.c1)); }
    // what it was
    y += 1134; const bool out = p && p->yours && p->call > 2 && p->exit > 0; const std::string w = out ? "EXIT VELO" : p && p->kind >= 0 && p->kind < 15 ? KIND[p->kind] : ""; const int mph = !p ? 0 : out ? p->exit : p->mph; c.rect(24, y, W - 48, 170, red); c.rect(24, y, W - 48, 7, 0xe6b84a); cl_text(c, "abk", 60, y + 120, 70, w, CLW, mph > 0 ? 730 : 1220);
    if (mph > 0) { c.poly({838, y + 146, 878, y + 30, 1300, y + 30, 1260, y + 146}, 0xf1f1ee); const std::string s = std::to_string(mph); const float a = cl_wide_of("abk", 74, s), b = cl_wide_of("abk", 46, "MPH"), X = 1069 - (a + 16 + b) / 2; cl_text(c, "abk", X, y + 125, 74, s, 0x141416, 300, -1, 1, 0); cl_text(c, "abk", X + a + 16, y + 125, 46, "MPH", 0x141416, 200, -1, 1, 0); }
}
// the pages that fill the picture stay whole above a ticker that is always there: everything but the studio behind them a little smaller (the lineup from the left edge, where its bar comes from). from: where its parts begin in s_q
static void cl_above(int element, size_t from) {
    if (s_tick <= 0 || (element != 5 && element != 6 && element != 8)) return; const float z = 1 - .095f * soft(s_tick), X = element == 8 ? 960 : 0; for (size_t i = from + 1; i < s_q.size(); i++) { BcQuad& q = s_q[i]; if (q.free) for (auto& c : q.c) { c[0] = X + (c[0] - X) * z; c[1] *= z; } else { q.x = X + (q.x - X) * z; q.y *= z; q.w *= z; q.h *= z; q.cx = X + (q.cx - X) * z; q.cy *= z; } }
}
static void cl_element(int element, float t, float out, const BcGame& g, float kx, float ky) {
    if (element == 2) { if (g.batter.key) cl_batter(g.batter.turn ? 1 : 0, t, out, g, g.batter, 1, kx, ky, lift()); }                          // the first time up who he is, later what he has done
    else if (element == 3) cl_half(t, out, g, g.inning, g.bottom, 1, kx, ky);
    else if (element == 4) { ClBoard B; B.tab = g.inning > 9 ? "FINAL / " + std::to_string(g.inning) : "FINAL"; B.l1 = cl_event(g); B.l2 = !g.plain && !g.kind.empty() ? upper(g.kind) : cl_where(g); cl_large(t, out, g, B, 1, kx, ky, lift()); }
    else if (element == 5 || element == 6) cl_order(element - 5, t, out, g, kx, ky);
    else if (element == 7) cl_pitcher(t, out, g, kx, ky, lift() * .4f);
    else if (element == 8) cl_defense(t, out, g, kx, ky);
    else if (element == 17) cl_match(t, out, g, kx, ky);                      // (only the picture test comes here)
}
