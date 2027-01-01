#include "park_wall.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <unordered_map>
static const char* const kWall =
#include "wall_fs.inc"
;
std::string wall_shader(std::string fs) {
    const std::string at = "void main() {\n    u_hour = u_hour_;", use = "vec3 q = park_light(vec3(r, g, b) / 255.0, tpic) * 255.0;", pick = "        tpic = vec3(t.rgb) / 255.0;", pos = "g_at = vec2(tu, tv) / vec2(u_tsize);"; const size_t i = fs.find(at), j = fs.find(use), k = fs.find(pick), l = fs.find(pos); if (i == std::string::npos || j == std::string::npos || k == std::string::npos || l == std::string::npos) return fs;
    fs.replace(j, use.size(), "vec3 q = park_light(u_mat >= 41 && u_mat < 44 ? pads(vec3(r, g, b) / 255.0) : vec3(r, g, b) / 255.0, tpic) * 255.0;"); fs.insert(k, "        if ((u_mat == 44 || u_mat == 45) && v_li < -.5 && u_look > 0) t = crisp(t, tu, tv);\n"); fs.insert(l + pos.size(), " if (u_mat == 45) number(tu, tv);"); fs.insert(i, kWall); return fs;
}
// Pads: dark seams from top to bottom at equal distances, and next to nothing else on it. Lettering: few colours, each of them plain, with hard edges between them
static u8 look_at(int w, int h, const std::vector<u32>& px);
static const u64 STRAY = 0x760643dea2e95e81ull;
u8 park_wall(u64 hash, int w, int h, const std::vector<u32>& px) {
    if (hash == STRAY) return WALL_STRAY;
    if (w == 8 && h == 8) { u64 f = 1469598103934665603ull; for (u32 c : px) { f ^= c & 0xffffff; f *= 1099511628211ull; } if (f == 0x1da73dc854a681a2ull) return WALL_POLE; }      // the metal of the flag poles (park_fix.cpp): no sign with lamps of its own at night
    if ((w == 64 && h == 64) || (w == 128 && h == 128) || (w == 256 && h == 128)) {      // the sky (by day, and the two gray ones) and the sheet of clouds in front of it: the same four pictures in every ballpark. How far away they are can't be told from the depth, which ends before them
        u64 f = 1469598103934665603ull; for (u32 c : px) { f ^= c & 0xffffff; f *= 1099511628211ull; } if (f == 0xe25ed61d1f1bfa35ull || f == 0xcac97b4845870006ull || f == 0x898cd5d5b74ff7bdull || f == 0xe9b73af924cb3c27ull) { if (std::getenv("MVP_WALLLOG")) fprintf(stderr, "[wall] %dx%d %016llx is the sky\n", w, h, (unsigned long long)hash); return WALL_SKY; }
    }
    if (w < 32 || h < 32 || w > 512 || h > 512 || px.size() < (size_t)w * h) return 0; static std::unordered_map<u64, u8> known; if (auto k = known.find(hash); k != known.end()) return k->second; if (known.size() > 4000) known.clear(); const u8 m = known[hash] = look_at(w, h, px);
    static const bool log = std::getenv("MVP_WALLLOG") != nullptr; if (log && m) fprintf(stderr, "[wall] %dx%d %016llx is %d\n", w, h, (unsigned long long)hash, m); return m;
}
// Fresno State's sheet: "26" and "2" stand white on red in the cells (1,0) and (0,1) of two by four, blue everywhere else, black below
static bool numbers_sheet(int w, int h, const std::vector<u32>& px) {
    if (w != 128 || h != 128) return false; auto is = [&](int cx, int cy, int kind) { int n = 0; for (int y = 2; y < 30; y += 3) for (int x = 2; x < 62; x += 3) { const u32 p = px[(size_t)(cy * 32 + y) * w + cx * 64 + x]; const int r = p & 255, g = p >> 8 & 255, b = p >> 16 & 255; n += kind == 0 ? r > 90 && r > g * 2 && r > b * 2 : kind == 1 ? b > 45 && b > r + 15 && r < 90 : r + g + b < 60; } return n > 200 * (kind == 2 ? .95f : .45f); };
    return is(1, 0, 0) && is(0, 1, 0) && is(0, 0, 1) && is(1, 1, 1) && is(1, 2, 2) && is(0, 3, 2) && is(1, 3, 2);
}
// does this triangle stand on the edge of the field: upright, not higher than a wall, its foot near the ground, and looking at the infield?
static bool at_field(const GpuVtx* v, int nv) {
    extern float g_lights[GPU_LIGHTS][GPU_LIGHT_ROWS * 4]; const int li = (int)-v[0].li; if (nv != 3 || li <= 0) return false; const float* m = g_lights[(li - 1) % GPU_LIGHTS]; float P[3][3];
    for (int i = 0; i < 3; i++) { float q[4]; if (!(v[i].q > 0)) return false; for (int k = 0; k < 4; k++) q[k] = m[44 + k] * v[i].x + m[48 + k] * v[i].y + m[52 + k] * v[i].z + m[56 + k]; if (q[3] == 0) return false; for (int k = 0; k < 3; k++) P[i][k] = q[k] / q[3]; }
    float a[3], b[3], n[3], c[3]; for (int k = 0; k < 3; k++) { a[k] = P[1][k] - P[0][k]; b[k] = P[2][k] - P[0][k]; c[k] = (P[0][k] + P[1][k] + P[2][k]) / 3; } n[0] = a[1] * b[2] - a[2] * b[1]; n[1] = a[2] * b[0] - a[0] * b[2]; n[2] = a[0] * b[1] - a[1] * b[0];
    const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), low = std::min(P[0][1], std::min(P[1][1], P[2][1])), high = std::max(P[0][1], std::max(P[1][1], P[2][1])), r = std::sqrt(c[0] * c[0] + c[2] * c[2]); if (l < 1500 || std::fabs(n[1]) > l * .25f || low < -60 || low > 45 || high < 24 || high > 270 || r > 5600) return false;
    const float x = 1200 - c[0], z = 1200 - c[2], d = std::sqrt(x * x + z * z); return d > 900 && std::fabs(n[0] * x + n[2] * z) > l * d * .30f;
}
bool wall_stray(u64 hash, const GpuVtx* v, int nv) {
    static const char* const lg = std::getenv("MVP_STRAYLOG"); if (!lg && hash != STRAY) return false;
    extern float g_lights[GPU_LIGHTS][GPU_LIGHT_ROWS * 4]; const int li = (int)-v[0].li; if (nv != 3 || li <= 0) return false; const float* m = g_lights[(li - 1) % GPU_LIGHTS]; float c[3] = {};
    for (int i = 0; i < 3; i++) { float q[4]; for (int k = 0; k < 4; k++) q[k] = m[44 + k] * v[i].x + m[48 + k] * v[i].y + m[52 + k] * v[i].z + m[56 + k]; if (q[3] == 0) return false; for (int k = 0; k < 3; k++) c[k] += q[k] / q[3] / 3; }
    const bool there = c[0] > -1800 && c[0] < -1250 && c[1] > 200 && c[1] < 640 && c[2] > 4480 && c[2] < 4660; if (lg && there) std::fprintf(stderr, "[stray] %016llx %.0f %.0f %.0f\n", (unsigned long long)hash, c[0], c[1], c[2]); return there && hash == STRAY;
}
int wall_piece(u8& mat, u64 hash, const GpuVtx* v, int nv) {
    if (mat >= WALL_SKY) return mat;
    if (mat >= WALL_MAYBE1) {      // it could be one: is it seen at the edge of the field? If not after many pieces, it is something else
        static std::unordered_map<u64, int> seen; if (seen.size() > 4000) seen.clear(); int& n = seen[hash]; if (n >= 0 && at_field(v, nv)) n = -1; if (n < 0) return mat = (u8)(mat - WALL_MAYBE1 + WALL_PADS1); if (++n > 3000) mat = 0; return 0;
    }
    float s = 0, t = 0; for (int i = 0; i < nv; i++) { if (!(v[i].q > 0)) return WALL_SIGN; s += v[i].s / v[i].q / nv; t += v[i].t / v[i].q / nv; } const int x = (int)std::floor(s * 2), y = (int)std::floor(t * 4); return (x == 1 && y == 0) || (x == 0 && y == 1) ? WALL_NUMBER : WALL_SIGN;
}
static u8 look_at(int w, int h, const std::vector<u32>& px) {
    u8 out = 0; if (numbers_sheet(w, h, px)) return WALL_SHEET;
    auto lum = [&](int x, int y) { const u32 p = px[(size_t)y * w + x]; return (int)((p & 255) * 3 + (p >> 8 & 255) * 6 + (p >> 16 & 255)) / 10; }; size_t clear = 0; for (size_t i = 0; i < (size_t)w * h; i++) clear += px[i] >> 24 < 100;
    if (!clear) {
        std::vector<float> col(w); float rough = 0, tone[3] = {}; const int y0 = h * 2 / 5, y1 = h * 4 / 5; for (int x = 0; x < w; x++) { float s = 0, q = 0; for (int y = y0; y < y1; y++) { const u32 p = px[(size_t)y * w + x]; const float r = (float)(p & 255), g = (float)(p >> 8 & 255), b = (float)(p >> 16 & 255), l = (r + g + b) / 3; s += l; q += l * l; tone[0] += r; tone[1] += g; tone[2] += b; } s /= y1 - y0; col[x] = s; rough += std::sqrt(std::max(0.f, q / (y1 - y0) - s * s)) / w; }
        std::vector<float> m(col); std::nth_element(m.begin(), m.begin() + w / 2, m.end()); const float mid = m[w / 2], strong = std::max(tone[0], std::max(tone[1], tone[2])), sat = strong > 0 ? 1 - std::min(tone[0], std::min(tone[1], tone[2])) / strong : 0;
        if (mid > 6 && mid < 200) {
            for (int faint = 0; faint < 2; faint++) {      // seams that are clearly there, then such as one hardly sees
                const float k = mid * (faint ? .955f : .84f); int dark = 0; float wob = 0; for (float c : col) if (c < k) dark++; else wob += std::fabs(c - mid) / w; if (!dark || rough > std::max(2.5f, mid * (faint ? .10f : .07f)) || wob > std::max(2.f, mid * .05f)) continue;
                for (int n : {4, 2, 1}) { if (w / n < 16 || dark > n * (faint ? 4 : 3)) continue; bool all = true; for (int i = 0; i < n && all; i++) { bool seam = false; for (int d = -2; d <= 2; d++) seam |= col[(i * w / n + d + w) % w] < k; all = seam; } if (all) return n == 4 ? WALL_MAYBE4 : n == 2 ? WALL_MAYBE2 : WALL_MAYBE1; }
            }
            float wob = 0; for (float c : col) wob += std::fabs(c - mid) / w; if (rough < std::max(2.5f, mid * .06f) && wob < std::max(2.f, mid * .05f) && (sat > .28f || mid < 60)) return WALL_MAYBE1;      // one plain color
        }
    }
    if (w >= 64 && w * h >= 2048) {
        std::unordered_map<u32, int> n; size_t solid = 0, still = 0; for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { const u32 p = px[(size_t)y * w + x]; if (p >> 24 < 100) continue; solid++; n[(p >> 4 & 0x0f0f0f)]++; if (x && y) { const int l = lum(x, y); still += std::abs(l - lum(x - 1, y)) + std::abs(l - lum(x, y - 1)) < 6; } }
        std::vector<int> v; for (auto& k : n) v.push_back(k.second); std::sort(v.rbegin(), v.rend()); size_t top = 0; for (size_t i = 0; i < v.size() && i < 5; i++) top += (size_t)v[i]; if (solid > 200 && n.size() > 2 && top > solid * 3 / 4 && still > solid / 2 && still < solid * 97 / 100) out = WALL_SIGN;
    }
    return out;
}
