#include "park_board.h"
#include <algorithm>
#include <cmath>
static const char* const kBoard =
#include "board_fs.inc"
;
extern float g_lights[GPU_LIGHTS][GPU_LIGHT_ROWS * 4];
std::string board_shader(std::string fs) {
    const std::string at = "vec3 park_light(vec3 c, vec3 t) {", sign = "(u_mat == 44"; const size_t i = fs.find(at); if (i == std::string::npos) return fs;
    fs.replace(i, at.size(), kBoard + at + " if (u_mat == 46) { vec3 p = place(), n = normalize(cross(dFdx(p), dFdy(p))), eye = lrow(13).xyz / lrow(13).w; if (dot(n, eye - p) < 0.0) n = -n; if (board_here(p, n)) return air(board_(t), length(p - eye)); }");
    if (const size_t j = fs.find(sign); j != std::string::npos) fs.replace(j, sign.size(), "(u_mat == 46 || u_mat == 44"); return fs;
}
bool board_like(int w, int h, const std::vector<u32>& px, u8& white) {
    white = 0; if (w < 64 || h < 32 || px.size() < (size_t)w * h) return false; size_t dark = 0, bright = 0, clear = 0; const size_t n = (size_t)w * h;
    for (size_t i = 0; i < n; i++) { const u32 p = px[i]; const int l = (int)((p & 255) * 3 + (p >> 8 & 255) * 6 + (p >> 16 & 255)) / 10; dark += l < 76; bright += l > 140; clear += p >> 24 < 100; }
    white = (u8)(bright * 7 / n); return clear * 50 < n && dark * 100 > n * 35 && bright * 100 > n * 2 && bright * 100 < n * 55;
}
extern u64 g_gs_frame; struct Plane { float n[4], c[4]; u64 at = 0; }; static Plane s_planes[4];
int board_planes(float out[8][4]) { int n = 0; for (const Plane& p : s_planes) if (p.at && g_gs_frame + 1 - p.at < 600) { std::copy_n(p.n, 4, out[n * 2]); std::copy_n(p.c, 4, out[n * 2 + 1]); n++; } return n; }
static void remember(const float* n, float d, const float* c, float r) {
    Plane* to = nullptr; for (Plane& p : s_planes) if (p.at && g_gs_frame + 1 - p.at < 600 && std::fabs(p.n[0] * n[0] + p.n[1] * n[1] + p.n[2] * n[2]) > .999f && std::fabs(p.n[0] * c[0] + p.n[1] * c[1] + p.n[2] * c[2] - p.n[3]) < 12) to = &p;
    if (to) { to->at = g_gs_frame + 1; if (r > to->c[3]) { std::copy_n(c, 3, to->c); to->c[3] = r; } return; }
    to = &s_planes[0]; for (Plane& p : s_planes) if (p.at < to->at) to = &p; std::copy_n(n, 3, to->n); to->n[3] = d; std::copy_n(c, 3, to->c); to->c[3] = r; to->at = g_gs_frame + 1;
}
bool board_place(const GpuVtx* v, int nv) {
    if (nv != 3 || !(v[0].li < -.5f)) return false; const float* r = g_lights[((int)std::fabs(v[0].li) - 1) % GPU_LIGHTS]; float p[3][3];
    for (int i = 0; i < 3; i++) { float q[4]; for (int k = 0; k < 4; k++) q[k] = r[44 + k] * v[i].x + r[48 + k] * v[i].y + r[52 + k] * v[i].z + r[56 + k]; if (std::fabs(q[3]) < 1e-12f) return false; for (int k = 0; k < 3; k++) p[i][k] = q[k] / q[3]; }
    const float a[3] = {p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2]}, b[3] = {p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2]}, n[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}, l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (!(l > 8000) || std::fabs(n[1]) > l * .3f) return false; const float x = (p[0][0] + p[1][0] + p[2][0]) / 3 - 1450, y = (p[0][1] + p[1][1] + p[2][1]) / 3, z = (p[0][2] + p[1][2] + p[2][2]) / 3 - 1450, d = std::sqrt(x * x + z * z);
    if (!(y > 230 && y < 1400 && d > 2500 && d < 5600 && std::fabs(n[0] * x + n[2] * z) > l * d * .3f)) return false;
    const float u[3] = {n[0] / l, n[1] / l, n[2] / l}, c[3] = {x + 1450, y, z + 1450}; float far_ = 0; for (const auto& q : p) far_ = std::max(far_, std::sqrt((q[0] - c[0]) * (q[0] - c[0]) + (q[1] - c[1]) * (q[1] - c[1]) + (q[2] - c[2]) * (q[2] - c[2])));
    remember(u, u[0] * c[0] + u[1] * c[1] + u[2] * c[2], c, far_ * 1.7f); return true;
}
