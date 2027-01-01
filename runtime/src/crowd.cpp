#include "crowd.h"
#include "broadcast.h"
#include "ee_ops.h"
#include "settings.h"
#include "ee_runtime.h"
#include "park_model.h"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_map>
extern u64 g_gs_frame; extern float g_lights[GPU_LIGHTS][GPU_LIGHT_ROWS * 4]; bool gs_team_colors(int id, u32& a, u32& b);
static const char* const kFans =
#include "crowd_fs.inc"
;
std::string crowd_shader(std::string fs) {
    const std::string at = "void main() {\n    u_hour = u_hour_;", mix = "    if (u_tme != 0) {\n        float tu, tv;", light = "if (v_li < -.5 && u_look > 0 && u_tme != 0"; size_t i = fs.find(at), j = fs.find(mix), k = fs.find(light); if (i == std::string::npos || j == std::string::npos || k == std::string::npos) return fs;
    fs.insert(k + 4, "u_mat != 40 && "); fs.replace(j, 21, "    if (u_mat == 40) { vec3 q = fans(vec3(r, g, b) / 128.0); r = clamp(int(q.r * 255.0 + .5), 0, 255); g = clamp(int(q.g * 255.0 + .5), 0, 255); b = clamp(int(q.b * 255.0 + .5), 0, 255); a = clamp(int(g_cover * 128.0 + .5), 0, 128); }\n    else if (u_tme != 0) {"); const std::string al = "int oa = a & 255;"; if (const size_t o = fs.find(al); o != std::string::npos) fs.replace(o, al.size(), "int oa = u_mat == 40 ? 128 : a & 255;"); fs.insert(i, kFans); return fs;
}
bool crowd_on() {
    static const char* const f = std::getenv("MVP_CROWD"); if ((f ? std::atoi(f) : g_settings.crowd) <= 0 || g_settings.light <= 0 || g_gpu_api != GPU_API_GL) return false; extern std::string g_ground_dir;
    static int there = -1; if (there < 0 && !g_ground_dir.empty()) { there = 0; if (const char* e = std::getenv("MVP_CROWDPARK")) { std::vector<u8> b; if (pm::read_whole(e, b)) crowd_rows(b); }      // (tests: a replay doesn't know its ballpark)
        if (FILE* p = std::fopen((g_ground_dir + "crowd_form.png").c_str(), "rb")) { std::fclose(p); there = 1; } } return there > 0;
}
// ---- the picture with the people
namespace { struct Atlas { float seat[3] = {.3f, .3f, .3f}, full = 1; }; } static std::unordered_map<u64, Atlas> s_atlas; static Atlas s_now; void crowd_use(u64 hash) { static u64 last = 0; if (hash == last) return; const auto i = s_atlas.find(hash); if (i != s_atlas.end()) { s_now = i->second; last = hash; } }
bool crowd_atlas(u64 hash, int w, int h, const std::vector<u32>& px) {
    if (w != 512 || h != 512 || px.size() < 512 * 512) return false; auto a = [&](int c, int r, int x, int y) { return px[(size_t)(r * 128 + y) * 512 + c * 64 + x] >> 24; };
    static const u8 there[8][2] = {{8, 60}, {55, 60}, {20, 82}, {44, 90}, {7, 104}, {56, 104}, {30, 90}, {8, 118}}, not_[8][2] = {{1, 2}, {62, 2}, {4, 40}, {60, 40}, {2, 70}, {2, 96}, {61, 100}, {2, 120}};
    for (int r = 0; r < 4; r++) for (int c = 0; c < 8; c++) for (int i = 0; i < 8; i++) if (a(c, r, there[i][0], there[i][1]) < 90 || a(c, r, not_[i][0], not_[i][1]) > 30) return false;
    Atlas q; int full = 0; for (int c = 0; c < 8; c++) { bool head = false; for (int y = 8; y < 50; y++) head |= a(c, 0, 32, y) > 90; full += head; } q.full = full / 8.f;
    std::unordered_map<u32, std::array<float, 4>> n; for (int c = 0; c < 8; c++) for (int y = 57; y < 75; y++) for (int x = 10; x < 15; x++) { const u32 p = px[(size_t)y * 512 + c * 64 + x]; if (p >> 24 < 90) continue; auto& b = n[(p >> 4 & 15) | (p >> 12 & 15) << 4 | (p >> 20 & 15) << 8]; b[0] += (float)(p & 255); b[1] += (float)(p >> 8 & 255); b[2] += (float)(p >> 16 & 255); b[3]++; }
    float best = 0; for (auto& b : n) if (b.second[3] > best) { best = b.second[3]; for (int i = 0; i < 3; i++) q.seat[i] = b.second[i] / b.second[3] / 255; } s_atlas[hash] = q; s_now = q; if (std::getenv("MVP_CROWDLOG")) fprintf(stderr, "[crowd] picture %016llx: %.0f%% full, seats %.2f %.2f %.2f\n", (unsigned long long)hash, q.full * 100, q.seat[0], q.seat[1], q.seat[2]); return true;
}
// ---- the rows of seats. The game's corners are rounded to a sixteenth of a dot, so each row's place in the ballpark is kept as it was seen first: nobody trembles, and everybody keeps his seat
struct CrowdRow { float a[3], b[3], up; int n, id, s0; bool part; /* and what the file tells: */ bool file = false; float t0 = 0, lean[3] = {}; int e0 = 0, e1 = 0; u64 frame = ~0ull; float view[4] = {}; float col[4][3] = {}, good = 0; };      // s0: its first seat as the picture counts; part: only a piece of it has been seen so far, cut off at the edge of the picture
static std::vector<CrowdRow> s_rows; static std::unordered_map<u64, std::vector<int>> s_grid; static GpuVtx s_last[4]; static bool s_have = false;
static std::atomic<bool> s_moved{false};      // the game went to another ballpark
// Where the rows of a ballpark are is in its file (crowd.ord). They used to be worked out from the triangles alone: of a row that the edge of the picture cuts off only scraps come, a scrap was taken for a row of its own
// now and then, and two crowds sat in the same seats and flickered. file: such a row; lean: from the feet to the heads as the console draws it, some lean back; e0..e1: its seats that are drawn (some ballparks have a row twice); col: the light at its ends, foot and head, from the best piece so far
static std::vector<CrowdRow> s_model; static std::mutex s_model_mx; static std::atomic<bool> s_model_new{false}; static std::unordered_map<u64, std::vector<int>> s_line;
static u64 cell(int x, int z);
static int row_id(const float* M) { u32 h = (u32)(int)std::lround(M[0] / 20) * 73856093u ^ (u32)(int)std::lround(M[1] / 20) * 19349663u ^ (u32)(int)std::lround(M[2] / 20) * 83492791u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15; return (int)(h & 2047); }
void crowd_rows(const std::vector<u8>& big) {      // from the file of a ballpark, on any thread
    using namespace pm; std::vector<CrowdRow> r; Park P; const size_t N = read_park(P, big, {"crowd"}, 1, false) ? P.tris.size() : 0; std::vector<char> used(N, 0);
    for (int pass = 0; pass < 2; pass++) for (size_t i = 0; i < N; i++) {      // two triangles of a strip are a row; then those that are left (the two halves of some rows were sent far apart)
        if (used[i]) continue; const size_t o = pass ? i : i + 1; if (o >= N || used[o]) continue; const Tri &t = P.tris[i], &u = P.tris[o]; if (!pass && (t.pk != u.pk || t.from != u.from || u.k != t.k + 1)) continue;
        const V3 q[4] = {t.p[0], t.p[1], t.p[2], u.p[2]}; const float S[4] = {t.uv[0][0] * 8, t.uv[1][0] * 8, t.uv[2][0] * 8, u.uv[2][0] * 8}, T[4] = {t.uv[0][1] * 4, t.uv[1][1] * 4, t.uv[2][1] * 4, u.uv[2][1] * 4};
        const float tl = std::min({T[0], T[1], T[2], T[3]}), th = std::max({T[0], T[1], T[2], T[3]}), sl = std::min({S[0], S[1], S[2], S[3]}), sh = std::max({S[0], S[1], S[2], S[3]}); if (std::fabs(th - tl - 1) > .1f || sh - sl < .5f) continue;
        const float a1 = S[1] - S[0], b1 = T[1] - T[0], a2 = S[2] - S[0], b2 = T[2] - T[0], det = a1 * b2 - a2 * b1; if (std::fabs(det) < .1f) continue; float ds[3], dt[3]; const float V[3][3] = {{q[0].x, q[0].y, q[0].z}, {q[1].x, q[1].y, q[1].z}, {q[2].x, q[2].y, q[2].z}}; for (int k = 0; k < 3; k++) { const float v1 = V[1][k] - V[0][k], v2 = V[2][k] - V[0][k]; ds[k] = (v1 * b2 - v2 * b1) / det; dt[k] = (v2 * a1 - v1 * a2) / det; }
        CrowdRow x{}; x.t0 = std::round(tl); x.s0 = (int)std::lround(sl); x.n = std::max(1, (int)std::lround(sh) - x.s0); for (int k = 0; k < 3; k++) { x.a[k] = V[0][k] + ds[k] * (x.s0 - S[0]) + dt[k] * (x.t0 + 1 - T[0]); x.b[k] = x.a[k] + ds[k] * x.n; } x.up = -dt[1]; for (int k = 0; k < 3; k++) x.lean[k] = -dt[k]; x.file = true; x.e1 = x.n; const float pitch = std::hypot(ds[0], ds[2]);      // (many rows end in the middle of a seat, or slantwise at a stair)
        if (x.up < 20 || x.up > 200 || pitch < 8 || pitch > 90 || std::fabs(dt[0]) + std::fabs(dt[2]) > 45) continue; const float M[3] = {(x.a[0] + x.b[0]) / 2, (x.a[1] + x.b[1]) / 2, (x.a[2] + x.b[2]) / 2}; x.id = row_id(M); used[i] = used[o] = 1; bool have = false; if (pass) for (const CrowdRow& y : r) have |= y.n == x.n && std::fabs((y.a[0] + y.b[0]) / 2 - M[0]) + std::fabs((y.a[1] + y.b[1]) / 2 - M[1]) + std::fabs((y.a[2] + y.b[2]) / 2 - M[2]) < 9; if (!have) r.push_back(x);
    }
    // a row that lies in a longer one: only what sticks out of it is drawn
    std::vector<int> o(r.size()); for (size_t i = 0; i < o.size(); i++) o[i] = (int)i; std::stable_sort(o.begin(), o.end(), [&](int a, int b) { return r[a].n > r[b].n; }); int twice = 0;
    for (size_t i = 0; i < o.size(); i++) for (size_t j = 0; j < i; j++) {
        const CrowdRow& p = r[o[j]]; CrowdRow& q = r[o[i]]; if (q.e1 <= q.e0 || p.e1 <= p.e0) continue; const float d[3] = {p.b[0] - p.a[0], p.b[1] - p.a[1], p.b[2] - p.a[2]}, len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); float at[2]; bool in = true;
        for (int k = 0; k < 2; k++) { const float* v = k ? q.b : q.a; const float x = v[0] - p.a[0], y = v[1] - p.a[1], z = v[2] - p.a[2]; at[k] = (x * d[0] + y * d[1] + z * d[2]) / len; in &= x * x + y * y + z * z - at[k] * at[k] < 100; } if (!in) continue;
        const float lo = len * p.e0 / p.n, hi = len * p.e1 / p.n, step = (at[1] - at[0]) / q.n; if (std::fabs(step) < 1) continue; int e0 = q.e0, e1 = q.e1; while (e0 < e1) { const float m = at[0] + step * (e0 + .5f); if (m > lo - 4 && m < hi + 4) e0++; else break; } while (e1 > e0) { const float m = at[0] + step * (e1 - .5f); if (m > lo - 4 && m < hi + 4) e1--; else break; } if (e0 != q.e0 || e1 != q.e1) twice++; q.e0 = e0; q.e1 = e1;
    }
    static const bool log = std::getenv("MVP_CROWDLOG") != nullptr; if (log) fprintf(stderr, "[crowd] %zu rows in the ballpark's file, %d shortened because another one is there\n", r.size(), twice); std::lock_guard<std::mutex> l(s_model_mx); s_model.swap(r); s_model_new = true;
}
static void line_in(int i) { const CrowdRow& r = s_rows[(size_t)i]; const float len = std::hypot(r.b[0] - r.a[0], r.b[2] - r.a[2]); int lx = 1 << 30, lz = 0; for (int k = 0, n = (int)(len / 24) + 1; k <= n; k++) { const float f = (float)k / n; const int x = (int)std::floor((r.a[0] + (r.b[0] - r.a[0]) * f) / 64), z = (int)std::floor((r.a[2] + (r.b[2] - r.a[2]) * f) / 64); if (x == lx && z == lz) continue; lx = x; lz = z; s_line[cell(x, z)].push_back(i); } }
void crowd_park() { s_rows.clear(); s_grid.clear(); s_line.clear(); s_have = false; std::lock_guard<std::mutex> l(s_model_mx); s_rows = s_model; for (int i = 0; i < (int)s_rows.size(); i++) line_in(i); }
static bool where(const float* m, const GpuVtx& v, float* p) { float q[4]; for (int k = 0; k < 4; k++) q[k] = m[44 + k] * v.x + m[48 + k] * v.y + m[52 + k] * v.z + m[56 + k]; if (q[3] == 0) return false; for (int k = 0; k < 3; k++) p[k] = q[k] / q[3]; return true; }
size_t crowd_learned() { size_t n = 0; for (const CrowdRow& r : s_rows) n += !r.file; return n; }      // rows that aren't in the file (tests, log)
static u64 cell(int x, int z) { return (u64)(u32)x << 32 | (u32)z; }
// which row of the file does this triangle belong to? Its corners must lie where that row has these places of the picture: S seats, T lines. No slope is worked out of a scrap, so the smallest one finds its row
static float misfit(const CrowdRow& r, const float P[3][3], const float* S, const float* T, float* line) {
    const float tm = (T[0] + T[1] + T[2]) / 3, T0 = *line = tm > r.t0 - .05f && tm < r.t0 + 1.05f ? r.t0 : std::floor(tm); float w = 0;
    for (int i = 0; i < 3; i++) { const float k = (S[i] - r.s0) / r.n; float d = 0; for (int c = 0; c < 3; c++) { const float x = r.a[c] + (r.b[c] - r.a[c]) * k + r.lean[c] * (T0 + 1 - T[i]) - P[i][c]; d += x * x; } w = std::max(w, d); } return w;
}
static int s_near = -1; static int row_of(const float P[3][3], const float* S, const float* T, float* line) {
    if (s_near >= 0 && s_near < (int)s_rows.size() && s_rows[(size_t)s_near].file && misfit(s_rows[(size_t)s_near], P, S, T, line) < 36) return s_near;
    const int x = (int)std::floor((P[0][0] + P[1][0] + P[2][0]) / 192), z = (int)std::floor((P[0][2] + P[1][2] + P[2][2]) / 192); int best = -1; float b = 18 * 18; for (int i = -1; i <= 1; i++) for (int j = -1; j <= 1; j++) { const auto g = s_line.find(cell(x + i, z + j)); if (g == s_line.end()) continue; for (int k : g->second) { float l; if (const float w = misfit(s_rows[(size_t)k], P, S, T, &l); w < b) { b = w; best = k; *line = l; } } } if (best >= 0) s_near = best; return best;
}
static int s_cut = -1;                                                  // the last row that was drawn whole
static bool on_row(const CrowdRow& r, const float* q, float s, float pitch, const float* dir) {      // does this place (the feet of seat s) belong to that row?
    const float d[3] = {r.b[0] - r.a[0], r.b[1] - r.a[1], r.b[2] - r.a[2]}, len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), v[3] = {q[0] - r.a[0], q[1] - r.a[1], q[2] - r.a[2]}; if (len < 5 || std::fabs(v[0]) + std::fabs(v[2]) > 900) return false;
    const float at = (v[0] * d[0] + v[1] * d[1] + v[2] * d[2]) / len, off = v[0] * v[0] + v[1] * v[1] + v[2] * v[2] - at * at, cos_ = (d[0] * dir[0] + d[1] * dir[1] + d[2] * dir[2]) / (len * pitch), step = len / r.n; if (off > 49 || cos_ < .985f || std::fabs(step - pitch) > pitch * .12f) return false;
    if (std::fabs(at / step - (s - r.s0)) > .3f) return false; return r.part ? s - r.s0 > -40 && s - r.s0 < r.n + 40 : at > -step * .3f && at < len + step * .3f;
}
// The light the console has worked out for this part of the stands, from the largest piece that has come. A scrap tells little about it: with every one of them the row would get another one, and shimmer
static void row_light(CrowdRow& r, const GpuVtx* t, const float* S, const float* T, float T0) {
    const float a1 = S[1] - S[0], b1 = T[1] - T[0], a2 = S[2] - S[0], b2 = T[2] - T[0], det = a1 * b2 - a2 * b1, size = std::fabs(det); r.good *= .995f; if (r.good > 0 && size < r.good * .9f) return; r.good = std::max(size, 1e-4f);
    const float c[3][3] = {{t[0].r, t[0].g, t[0].b}, {t[1].r, t[1].g, t[1].b}, {t[2].r, t[2].g, t[2].b}}, lo = std::min(S[0], std::min(S[1], S[2])), hi = std::max(S[0], std::max(S[1], S[2]));
    for (int k = 0; k < 3; k++) { const float v1 = c[1][k] - c[0][k], v2 = c[2][k] - c[0][k], ds = size > .25f ? (v1 * b2 - v2 * b1) / det : 0, dt = size > .25f ? (v2 * a1 - v1 * a2) / det : 0, mean = (c[0][k] + c[1][k] + c[2][k]) / 3; for (int e = 0; e < 4; e++) r.col[e][k] = size > .25f ? std::clamp(c[0][k] + ds * (std::clamp((float)(r.s0 + (e & 1 ? r.n : 0)), lo, hi) - S[0]) + dt * ((e & 2 ? T0 : T0 + 1) - T[0]), 0.f, 255.f) : mean; }
}
// a row as it is drawn: upright, half a seat longer at both ends and high enough for somebody who jumps (as long as all sit: for heads, that is much less to draw). mid: a seat that is in the picture
static int row_out(CrowdRow& r, const GpuVtx* t, const float* m, float mid, GpuVtx* out, float* flat) {
    const float d[3] = {r.b[0] - r.a[0], r.b[1] - r.a[1], r.b[2] - r.a[2]}, len = std::sqrt(d[0] * d[0] + d[2] * d[2]), n = (float)r.n, high = std::max(crowd_look().v[5][0], crowd_look().v[6][0]) <= .04f ? 62.f : 104.f, hi = high * r.up / 57, first = (float)(((r.s0 % 256) + 256) % 256);
    auto point = [&](float e, bool h, float* p) { const float k = e / n, X = r.a[0] + d[0] * k, Y = r.a[1] + d[1] * k + (h ? hi : 0), Z = r.a[2] + d[2] * k; for (int l = 0; l < 4; l++) p[l] = m[60 + l * 4] * X + m[61 + l * 4] * Y + m[62 + l * 4] * Z + m[63 + l * 4]; return p[3] > 1e-6f && std::fabs(p[0]) < 30000 * p[3] && std::fabs(p[1]) < 30000 * p[3]; };
    auto fine = [&](float e) { float p[4]; return point(e, false, p) && point(e, true, p); }; float end[2] = {r.e0 - .5f, r.e1 + .5f}; mid = std::clamp(mid, end[0], end[1]);
    if (!fine(mid)) { r.frame = ~0ull; return 0; } for (float& e : end) if (!fine(e)) { float in = mid; for (int i = 0; i < 12; i++) { const float x = (in + e) / 2; if (fine(x)) in = x; else e = x; } e = in; }      // it goes on behind the camera
    GpuVtx q[4]; for (int i = 0; i < 4; i++) {
        const bool h = i & 2; const float e = end[i & 1], k = std::clamp(e / n, 0.f, 1.f); float p[4]; point(e, h, p); q[i] = t[0]; q[i].x = p[0] / p[3]; q[i].y = p[1] / p[3]; q[i].z = p[2] / p[3]; q[i].q = 1 / p[3]; q[i].s = (first + e) * q[i].q; q[i].t = (h ? high : 0.f) * q[i].q;
        const float *c0 = r.col[h ? 2 : 0], *c1 = r.col[h ? 3 : 1]; q[i].r = c0[0] + (c1[0] - c0[0]) * k; q[i].g = c0[1] + (c1[1] - c0[1]) * k; q[i].b = c0[2] + (c1[2] - c0[2]) * k;
    }
    static const int O[6] = {0, 1, 2, 1, 3, 2}; for (int i = 0; i < 6; i++) out[i] = q[O[i]]; flat[0] = 100.f + r.id; flat[1] = 1000.f + (r.e1 - r.e0) + 512 * (first + r.e0); flat[2] = len / n * 57 / r.up; flat[3] = std::atan2(d[2], d[0]); return 6;
}
int crowd_piece(const GpuVtx* t, GpuVtx* out, float* flat) {
    if (s_moved.load(std::memory_order_relaxed) || s_model_new.load(std::memory_order_relaxed)) { s_moved = false; s_model_new = false; crowd_park(); s_cut = s_near = -1; }
    if (s_have) { int same = 0; for (int i = 0; i < 3; i++) for (const GpuVtx& c : s_last) if (std::fabs(c.x - t[i].x) + std::fabs(c.y - t[i].y) < .02f && c.z == t[i].z) { same++; break; } if (same == 3) return 0; } s_have = false;
    float S[3], T[3], P[3][3]; const int li = (int)-t[0].li; if (li <= 0) return -1; const float* m = g_lights[(li - 1) % GPU_LIGHTS]; for (int i = 0; i < 3; i++) { if (!(t[i].q > 0) || !where(m, t[i], P[i])) return -1; S[i] = t[i].s / t[i].q * 8; T[i] = t[i].t / t[i].q * 4; }
    float line = 0; if (const int k = s_line.empty() ? -1 : row_of(P, S, T, &line); k >= 0) {      // one of the ballpark's rows: drawn whole with the first piece of it that comes, once in every view
        CrowdRow& r = s_rows[(size_t)k]; if (r.e1 <= r.e0 || (r.frame == g_gs_frame && !std::memcmp(r.view, m + 60, 16))) return 0; r.frame = g_gs_frame; std::memcpy(r.view, m + 60, 16); row_light(r, t, S, T, line); return row_out(r, t, m, (S[0] + S[1] + S[2]) / 3 - r.s0, out, flat);
    }
    static const bool tell = std::getenv("MVP_CROWDLOG") != nullptr; static int told = 0; if (tell && !s_line.empty() && told < 60) {      // a piece that isn't in the file: how far is it from the nearest row?
        told++; float b = 1e9f, l; int k = -1; for (size_t i = 0; i < s_rows.size(); i++) if (s_rows[i].file) if (const float w = misfit(s_rows[i], P, S, T, &l); w < b) { b = w; k = (int)i; }
        fprintf(stderr, "[crowd] no row for S %.2f %.2f %.2f T %.2f %.2f %.2f, %.0f %.0f %.0f / %.0f %.0f %.0f / %.0f %.0f %.0f, dots %.2f,%.2f %.2f,%.2f %.2f,%.2f; nearest %d, %.1f in off\n", S[0], S[1], S[2], T[0], T[1], T[2], P[0][0], P[0][1], P[0][2], P[1][0], P[1][1], P[1][2], P[2][0], P[2][1], P[2][2], t[0].x, t[0].y, t[1].x, t[1].y, t[2].x, t[2].y, k, std::sqrt(b)); }
    // place and light change evenly over the picture: how much from seat to seat, and from the head to the feet
    const float a1 = S[1] - S[0], b1 = T[1] - T[0], a2 = S[2] - S[0], b2 = T[2] - T[0], det = a1 * b2 - a2 * b1; if (std::fabs(det) < .004f) return 0; float ds[6], dt[6]; const float V[3][6] = {{P[0][0], P[0][1], P[0][2], t[0].r, t[0].g, t[0].b}, {P[1][0], P[1][1], P[1][2], t[1].r, t[1].g, t[1].b}, {P[2][0], P[2][1], P[2][2], t[2].r, t[2].g, t[2].b}};
    for (int i = 0; i < 6; i++) { const float v1 = V[1][i] - V[0][i], v2 = V[2][i] - V[0][i]; ds[i] = (v1 * b2 - v2 * b1) / det; dt[i] = (v2 * a1 - v1 * a2) / det; }
    const float lo_ = std::min(S[0], std::min(S[1], S[2])), hi_ = std::max(S[0], std::max(S[1], S[2])), tl = std::min(T[0], std::min(T[1], T[2])), th = std::max(T[0], std::max(T[1], T[2])), T0 = std::floor((tl + th) / 2), up = std::fabs(dt[1]), pitch = std::sqrt(ds[0] * ds[0] + ds[1] * ds[1] + ds[2] * ds[2]); if (tl < T0 - .1f || th > T0 + 1.1f || up < 20 || up > 200 || pitch < 8 || pitch > 90) return -1;
    auto foot = [&](float s, float* o) { for (int i = 0; i < 3; i++) o[i] = P[0][i] + ds[i] * (s - S[0]) + dt[i] * (T0 + 1 - T[0]); };
    // a whole row is two triangles with a right angle; where the game has cut something off at the edge of the picture it is anything
    int c = -1; for (int i = 0; i < 3; i++) { const int j = (i + 1) % 3, k = (i + 2) % 3; if ((std::fabs(T[i] - T[j]) < .02f && std::fabs(S[i] - S[k]) < .02f) || (std::fabs(T[i] - T[k]) < .02f && std::fabs(S[i] - S[j]) < .02f)) c = i; }
    const bool whole = c >= 0 && std::fabs(th - tl - 1) < .1f && hi_ - lo_ > .9f && std::fabs(hi_ - lo_ - std::round(hi_ - lo_)) < .06f; CrowdRow* r = nullptr; bool grew = false;
    if (!whole && !s_line.empty()) return 0;      // the rows are known and this fits none of them: a scrap whose numbers are too coarse. Its row comes with its other pieces
    if (whole) {
        const int j = (c + 1) % 3, k = 3 - c - j, side = std::fabs(T[c] - T[j]) < .02f ? j : k, over = 3 - c - side, n = std::max(1, (int)std::lround(hi_ - lo_)), s0 = (int)std::lround(lo_); float A[3], B[3]; foot(lo_, A); foot(hi_, B);
        // the four corners as they come, to know the row's other half again
        { GpuVtx& q = s_last[3]; s_last[0] = t[0]; s_last[1] = t[1]; s_last[2] = t[2]; q = t[side]; const float w1 = 1 / t[side].q, w2 = 1 / t[over].q, w0 = 1 / t[c].q, w = w1 + w2 - w0; q.x = (t[side].x * w1 + t[over].x * w2 - t[c].x * w0) / w; q.y = (t[side].y * w1 + t[over].y * w2 - t[c].y * w0) / w; q.z = (t[side].z * w1 + t[over].z * w2 - t[c].z * w0) / w; }
        const float M[3] = {(A[0] + B[0]) / 2, (A[1] + B[1]) / 2, (A[2] + B[2]) / 2}; const int gx = (int)std::floor(M[0] / 64), gz = (int)std::floor(M[2] / 64);
        for (int x = -1; x <= 1 && !r; x++) for (int z = -1; z <= 1 && !r; z++) { auto g = s_grid.find(cell(gx + x, gz + z)); if (g == s_grid.end()) continue; for (int i : g->second) { CrowdRow& q = s_rows[(size_t)i]; const float dx = (q.a[0] + q.b[0]) / 2 - M[0], dy = (q.a[1] + q.b[1]) / 2 - M[1], dz = (q.a[2] + q.b[2]) / 2 - M[2]; if (!q.part && q.n == n && dx * dx + dy * dy + dz * dz < 100) { r = &q; break; } } }
        if (!r) {
            if (s_rows.size() > s_model.size() + 6000) crowd_park(); int id = -1; for (CrowdRow& q : s_rows) if (!q.file && q.part && on_row(q, M, (lo_ + hi_) / 2, pitch, ds)) { id = q.id; q.n = 1; q.a[1] = q.b[1] = -1e6f; break; }      // a piece of it was here before: the same people
            if (id < 0) { u32 h = (u32)(int)std::lround(M[0] / 20) * 73856093u ^ (u32)(int)std::lround(M[1] / 20) * 19349663u ^ (u32)(int)std::lround(M[2] / 20) * 83492791u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15; id = (int)(h & 2047); }
            CrowdRow q{}; std::memcpy(q.a, A, 12); std::memcpy(q.b, B, 12); q.up = up; q.n = n; q.id = id; q.s0 = s0; q.part = false; s_grid[cell(gx, gz)].push_back((int)s_rows.size()); s_rows.push_back(q); r = &s_rows.back();
        }
        s_have = true;
    } else {
        float M[3]; const float sm = (S[0] + S[1] + S[2]) / 3; foot(sm, M); if (s_cut >= 0 && s_cut < (int)s_rows.size() && on_row(s_rows[(size_t)s_cut], M, sm, pitch, ds)) r = &s_rows[(size_t)s_cut]; const bool again = r != nullptr;
        if (!r) for (CrowdRow& q : s_rows) if (!q.file && on_row(q, M, sm, pitch, ds)) { r = &q; if (!q.part) break; }
        const int s0 = (int)std::floor(lo_ + .03f), s1 = std::max(s0 + 1, (int)std::ceil(hi_ - .03f));
        if (r && r->part && (s0 < r->s0 || s1 > r->s0 + r->n)) { const int e0 = std::min(s0, r->s0), e1 = std::max(s1, r->s0 + r->n); float g[3]; for (int i = 0; i < 3; i++) g[i] = (r->b[i] - r->a[i]) / r->n; for (int i = 0; i < 3; i++) { r->b[i] += g[i] * (float)(e1 - r->s0 - r->n); r->a[i] += g[i] * (float)(e0 - r->s0); } r->s0 = e0; r->n = e1 - e0; grew = true; }
        if (!r) {
            if (std::fabs(det) < .08f) return 0; if (s_rows.size() > s_model.size() + 6000) crowd_park(); CrowdRow q{}; foot((float)s0, q.a); foot((float)s1, q.b); q.up = up; q.n = s1 - s0; q.s0 = s0; q.part = true; u32 h = (u32)(int)std::lround(M[0] / 20) * 73856093u ^ (u32)(int)std::lround(M[1] / 20) * 19349663u ^ (u32)(int)std::lround(M[2] / 20) * 83492791u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15; q.id = (int)(h & 2047); s_rows.push_back(q); r = &s_rows.back(); grew = true;
        }
        if (again && !grew) return 0;
    }
    // the row as it is drawn: upright, half a seat longer at both ends and high enough for somebody who jumps
    const float d[3] = {r->b[0] - r->a[0], r->b[1] - r->a[1], r->b[2] - r->a[2]}, len = std::sqrt(d[0] * d[0] + d[2] * d[2]), n = (float)r->n; if (len < 5) return -1; const float hi = 104 * r->up / 57;
    auto point = [&](float e, bool h, float* p) { const float k = e / n, X = r->a[0] + d[0] * k, Y = r->a[1] + d[1] * k + (h ? hi : 0), Z = r->a[2] + d[2] * k; for (int l = 0; l < 4; l++) p[l] = m[60 + l * 4] * X + m[61 + l * 4] * Y + m[62 + l * 4] * Z + m[63 + l * 4]; return p[3] > 1e-6f && std::fabs(p[0]) < 30000 * p[3] && std::fabs(p[1]) < 30000 * p[3]; };
    auto fine = [&](float e) { float p[4]; return point(e, false, p) && point(e, true, p); }; float end[2] = {-.5f, n + .5f}; const float mid = std::clamp((S[0] + S[1] + S[2]) / 3 - r->s0, 0.f, n); bool cut = false;
    if (!fine(mid)) { s_have = false; return -1; } for (float& e : end) if (!fine(e)) { float in = mid; for (int i = 0; i < 12; i++) { const float x = (in + e) / 2; if (fine(x)) in = x; else e = x; } e = in; cut = true; }      // it goes on behind the camera
    const float first = (float)(((r->s0 % 256) + 256) % 256); GpuVtx q[4]; for (int i = 0; i < 4; i++) {
        const bool h = i & 2; const float e = end[i & 1]; float p[4]; point(e, h, p); q[i] = t[0]; q[i].x = p[0] / p[3]; q[i].y = p[1] / p[3]; q[i].z = p[2] / p[3]; q[i].q = 1 / p[3]; q[i].s = (first + e) * q[i].q; q[i].t = (h ? 104.f : 0.f) * q[i].q;
        const float as = std::clamp(r->s0 + e, lo_ - .5f, hi_ + .5f) - S[0], at = (h ? T0 : T0 + 1) - T[0]; q[i].r = std::clamp(V[0][3] + ds[3] * as + dt[3] * at, 0.f, 255.f); q[i].g = std::clamp(V[0][4] + ds[4] * as + dt[4] * at, 0.f, 255.f); q[i].b = std::clamp(V[0][5] + ds[5] * as + dt[5] * at, 0.f, 255.f);
    }
    s_cut = cut ? -1 : (int)(r - s_rows.data()); static const int O[6] = {0, 1, 2, 1, 3, 2}; for (int i = 0; i < 6; i++) out[i] = q[O[i]]; flat[0] = 100.f + r->id; flat[1] = 1000.f + n + 512 * first; flat[2] = len / n * 57 / r->up; flat[3] = std::atan2(d[2], d[0]); return 6;
}
// ---- how the people feel about the game. Two moods, the home side's and the visitors' block's: how many stand, clap, throw their arms up, are down. Things that happen push them up for a while, then they fall again
namespace {      // names that others may use too
struct Mood { float v[4] = {}, hold[4] = {}, peak[4] = {}, now[4] = {}; void keep(int k, float to) { now[k] = std::max(now[k], to); } void push(int k, float to, float s) { if (to >= peak[k] || hold[k] <= 0) { peak[k] = std::max(to, hold[k] > 0 ? peak[k] : 0.f); } hold[k] = std::max(hold[k], s); } };
struct State { bool on = false; int id[2] = {0, 0}, runs[2] = {0, 0}, outs = 0, strikes = 0, balls = 0, inning = 1, bottom = 0, bases = 0, phase = 0; bool play = false, between = false; u32 hit_at = 0, hr_at = 0, col[2][2] = {{0x9aa0a6, 0xd0d0d0}, {0x5a6470, 0xd0d0d0}}; float exit = 0; };
}
static std::mutex s_mx; static State s_classic; static bool s_classic_on = false;
static State state() {
    State s; const BcGame& g = g_bc;
    if (g.on) { s.on = true; for (int t = 0; t < 2; t++) { s.id[t] = g.team[t].id; s.runs[t] = g.team[t].runs; s.col[t][0] = g.team[t].c1; s.col[t][1] = g.team[t].c2; } s.outs = g.outs; s.strikes = g.strikes; s.balls = g.balls; s.inning = g.inning; s.bottom = g.bottom; s.bases = g.bases; s.phase = g.phase; s.play = g.play; s.between = g.between; s.hit_at = g.hit_at; s.hr_at = g.hr_at; s.exit = !g.thrown_to.empty() ? (float)g.thrown_to.back().exit : 0; }
    else { std::lock_guard<std::mutex> l(s_mx); s = s_classic; }
    return s;
}
std::atomic<int> g_guest_side{1};                                     // the visitors' dugout: 1 along the line of +x, -1 along that of +z
const CrowdLook& crowd_look() {
    static CrowdLook L; static u64 at = ~0ull; static bool bug = false; if (at == g_gs_frame && bug == g_bc.on) return L; bug = g_bc.on; const float dt = at == ~0ull || g_gs_frame < at || g_gs_frame - at > 600 ? 10.f : (g_gs_frame - at) / 60.f; at = g_gs_frame;
    static State was; static Mood m[2]; static float hope = 0; const State s = state(); const bool same = was.on && s.on && s.id[0] == was.id[0] && s.id[1] == was.id[1] && s.inning >= was.inning;      // 0 visitors, 1 home side
    if (!same) for (Mood& q : m) q = Mood();
    else {
        const int bat = s.bottom ? 1 : 0, had = was.bottom ? 1 : 0; const bool side = s.bottom != was.bottom || s.inning != was.inning, out = side || s.outs > was.outs; const bool late = s.inning >= 7 && std::abs(s.runs[0] - s.runs[1]) <= 2; const float more = late ? .22f : 0;
        if (s.hit_at != was.hit_at && s.hit_at) { m[bat].push(0, .34f + more, 2.5f); m[bat].push(2, .10f, 1.2f); hope = 1; }                       // the ball is in the air: they get up to see
        for (int t = 0; t < 2; t++) if (s.runs[t] > was.runs[t] && s.runs[t] - was.runs[t] < 10) { const bool gone = s.hr_at && s.hr_at != was.hr_at; m[t].push(0, .97f, gone ? 11.f : 7.f); m[t].push(1, .9f, gone ? 13.f : 9.f); m[t].push(2, gone ? .92f : .66f, gone ? 9.f : 5.f); m[1 - t].hold[0] = m[1 - t].hold[1] = m[1 - t].hold[2] = 0; m[1 - t].push(3, .30f, 6); }
        if (s.hr_at != was.hr_at && s.hr_at) { m[had].push(0, 1.f, 12); m[had].push(1, .9f, 14); m[had].push(2, .95f, 10); m[1 - had].push(3, .45f, 8); }
        if (out) {
            const int def = 1 - had; const bool k = was.strikes == 2 && !was.play && (!was.hit_at || s.hit_at == was.hit_at) && hope <= 0; const bool third = side || s.outs >= 3;
            m[def].push(1, k ? .92f : .62f, k || third ? 5.f : 3.f); m[def].push(0, (k ? .62f : third ? .40f : .16f) + more, k || third ? 4.f : 2.f); if (k || third) m[def].push(2, (k ? .38f : .12f) + more, 2.4f); m[had].hold[0] = m[had].hold[2] = 0; if (third && was.bases) m[had].push(3, .22f, 4); hope = 0;
        }
        if (was.play && !s.play && !out && hope > 0) { m[bat].push(0, .80f, 4.5f); m[bat].push(1, .88f, 6); m[bat].push(2, .45f + more, 3); hope = 0; }      // safe: a hit
        if (s.bases != was.bases && !s.play && !out && !was.play && s.runs[bat] == was.runs[bat] && s.balls < was.balls) m[bat].push(1, .5f, 3);                 // a walk
        // two strikes: the side in the field gets up and claps the third one in
        if (s.strikes == 2 && !s.play && !s.between && s.phase >= 3) { const int def = 1 - bat; m[def].keep(0, (def ? .30f : .18f) + more * 1.6f + (s.outs == 2 ? .12f : 0)); m[def].keep(1, .70f + more); }
        if (late && !s.play && !s.between) { m[bat].keep(1, .30f); m[1].keep(0, .10f + (s.inning >= 9 ? .16f : 0)); m[1].keep(1, .22f); }
        if (s.between) { m[0].keep(0, .10f); m[1].keep(0, .10f); }                                                                       // between the halves somebody always goes to get something
        if (s.phase == 1) m[1].keep(1, .25f); if (!s.play && hope > 0 && !was.play) hope -= dt * .5f;
    }
    was = s; if (const float a = dt; a > 0) for (Mood& q : m) for (int k = 0; k < 4; k++) { const float base = k == 0 ? .02f : k == 1 ? .035f : 0; float want = std::max(base, q.now[k]); q.now[k] = 0; if (q.hold[k] > 0) { q.hold[k] -= a; want = std::max(want, q.peak[k]); } else q.peak[k] = 0; const float up = k == 0 ? 1.5f : 2.4f, down = k == 0 ? .22f : k == 2 ? .55f : .30f; q.v[k] += std::clamp(want - q.v[k], -down * a, up * a); }
    auto rgb = [](u32 c, float* o) { o[0] = (float)(c >> 16 & 255) / 255; o[1] = (float)(c >> 8 & 255) / 255; o[2] = (float)(c & 255) / 255; o[3] = 1; };
    rgb(s.col[1][0], L.v[0]); rgb(s.col[1][1], L.v[1]); rgb(s.col[0][0], L.v[2]); rgb(s.col[0][1], L.v[3]); for (int i = 0; i < 3; i++) L.v[4][i] = s_now.seat[i]; L.v[4][3] = s_now.full >= .99f ? .955f : s_now.full >= .7f ? .80f : .55f;
    for (int t = 0; t < 2; t++) std::memcpy(L.v[t ? 5 : 6], m[t].v, 16); static const char* const test = std::getenv("MVP_MOOD"); if (test) { std::sscanf(test, "%f,%f,%f,%f,%f,%f,%f,%f", L.v[5], L.v[5] + 1, L.v[5] + 2, L.v[5] + 3, L.v[6], L.v[6] + 1, L.v[6] + 2, L.v[6] + 3); }      // tests
    L.v[7][0] = (float)g_guest_side.load(); L.v[7][1] = 380; L.v[7][2] = 1420; L.v[7][3] = 0; static const bool log = std::getenv("MVP_CROWDLOG") != nullptr; static u64 told = 0; if (log && g_gs_frame - told >= 60) { told = g_gs_frame; fprintf(stderr, "[crowd] frame %llu: home %.2f %.2f %.2f %.2f, visitors %.2f %.2f %.2f %.2f, %zu rows (%zu not from the file), on %d %d-%d outs %d strikes %d play %d phase %d\n", (unsigned long long)g_gs_frame, L.v[5][0], L.v[5][1], L.v[5][2], L.v[5][3], L.v[6][0], L.v[6][1], L.v[6][2], L.v[6][3], s_rows.size(), crowd_learned(), (int)s.on, s.runs[0], s.runs[1], s.outs, s.strikes, (int)s.play, s.phase); }
    return L;
}
// ---- from the game's memory, on its own thread: how the game stands when the modern score bug is off, and on which side the visitors have their dugout (the one who bats next waits in front of it)
bool bc_in_play();
void crowd_gather() {
    extern bool g_on_field, g_mini_game; static u32 last = ~0u; const u32 now = ee_rd<u32>(0x858af4); if (now == last || !crowd_on()) return; last = now;
    auto ok = [](u32 a) { return a >= 0x100000 && a < EE_RAM_SIZE && !(a & 3); }; auto rd = [&](u32 a) { return ok(a) ? ee_rd<u32>(a) : 0u; }; auto rb = [](u32 a) { return a >= 0x100000 && a < EE_RAM_SIZE ? ee_rd<u8>(a) : 0; };
    const u32 G = rd(rd(0x8599a0) + 8), S = rd(rd(G + 1732) + 20), T[2] = {rd(S + 4), rd(S)}; if (g_mini_game || !ok(G) || !ok(S) || !ok(T[0]) || !ok(T[1])) { std::lock_guard<std::mutex> l(s_mx); s_classic = State(); return; }
    static u32 game = 0; static int votes = 0; if (game != S + G) { game = S + G; votes = 0; g_guest_side = 1; s_moved = true; }
    static u32 looked = 0; if (now - looked >= 30) {                   // who sits in which dugout (the floor there is a little lower than the field)
        looked = now; const u32 c1 = rd(0x2f9d38), c2 = rd(0x2f9d54), step = c1 >> 16 == 0x2404 && !(c1 & 3) ? c1 & 0xffff : 100, tab = c2 >> 16 == 0x8c44 ? c2 & 0xffff : 1392; int sum = 0;      // (the table of the men: man_of in broadcast_ee.cpp)
        for (u32 side = 0; side < 2; side++) for (u32 k = 0; k < 9; k++) {
            const u32 i = rb(rd(T[side ? 0 : 1] + 112) + k), man = i < step / 4 ? rd(G + tab + step * side + 4 * i) : 0; if (!ok(man)) continue; const float x = ee_rd<float>(man + 80), y = ee_rd<float>(man + 84), z = ee_rd<float>(man + 88);
            if (y < -2 && y > -60 && std::min(x, z) < -250 && std::max(x, z) > 150 && x * x + z * z < 2200.f * 2200.f) sum += (x > z) == (side == 1) ? 1 : -1;
        }
        votes = std::clamp(votes + std::clamp(sum, -2, 2), -8, 8); if (std::abs(votes) >= 4) g_guest_side = votes > 0 ? 1 : -1; static const bool log = std::getenv("MVP_CROWDLOG") != nullptr; if (log && sum) fprintf(stderr, "[crowd] dugouts: %d men, votes %d\n", sum, votes);
    }
    if (g_settings.scorebug > 1) {                                        // (both presentations tell it by themselves now)
        State s; s.on = true; for (int t = 0; t < 2; t++) { s.id[t] = (rd(T[t] + 0x158) >> 1) & 0x1ff; u32 a, b; if (gs_team_colors(s.id[t], a, b)) { s.col[t][0] = a; s.col[t][1] = b; } for (int i = 0; i < 128; i++) s.runs[t] += rb(T[t] + 356 + i); }
        s.inning = rb(S + 20) + 1; s.outs = std::min<int>(rb(S + 21), 3); s.strikes = std::min<int>(rb(S + 22), 2); s.balls = std::min<int>(rb(S + 23), 3); s.bottom = rd(S + 28) ? 0 : 1; s.phase = g_on_field ? (int)rd(rd(G + 1380) + 20) : 1; s.between = s.phase == 2; s.play = bc_in_play();
        static u32 hit = 0; static bool was = false; if (s.play && !was) hit = now; was = s.play; s.hit_at = hit; std::lock_guard<std::mutex> l(s_mx); s_classic = s;
    }
}
