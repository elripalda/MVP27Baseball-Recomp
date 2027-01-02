// GPU renderer for the main target (see gs_gpu.h). This file batches primitives for every backend and holds
// the OpenGL backend. The fragment shader reproduces the software rasterizer's per-pixel maths (texture wrap
// modes, integer bilinear, TFX, fog, alpha test) so the two can be compared on GS replays. GL blending uses
// dual-source blending for the GS formula ((A-B)*C>>7)+D; the cases fixed-function blending can't express
// (C = destination alpha, destination alpha test) read a copy of the target instead, one primitive at a time.
// Backends with framebuffer fetch (Metal on Apple GPUs) blend, mask and test in the shader instead.
#include "gs_gpu.h"
#include "quality_mac.h"
#include "crowd.h"
#include "park_wall.h"
#include "park_board.h"
#include "settings.h"
#include "ee_runtime.h"
#include <map>
#include <set>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <cctype>
#include "version.h"
#include <vector>

int g_gpu_api = GPU_API_GL;
const char* gpu_api_name(int api) { return api == GPU_API_METAL ? "Metal" : api == GPU_API_VULKAN ? "Vulkan" : "OpenGL"; }

// ---------------------------------------------------------------- shared batching
static GpuBackend* s_be = nullptr;
static int s_w = 0, s_h = 0, s_scale = 1, s_scale_x = 1, s_nw = 0, s_nh = 0;
static bool s_has_target = false;
// vertices of the queued batches (a vector would fill every one with zeros before it is written)
static struct VtxBuf {
    float* p = nullptr; size_t n = 0, cap = 0;
    float* add(size_t k) { if (n + k > cap) { cap = std::max<size_t>(n + k, cap ? cap * 2 : (size_t)GPU_VTX_FLOATS * 65536); p = (float*)std::realloc(p, cap * sizeof(float)); if (!p) rfatal("out of memory"); } float* r = p + n; n += k; return r; }
    float* data() { return p; } size_t size() const { return n; } void clear() { n = 0; }
} s_verts;
static bool s_more = false;                      // the last batch can take further triangles as they are (gpu_tri)
static std::vector<GpuBatch> s_batches;
static u64 s_stat_prims = 0, s_stat_batches = 0, s_stat_flushes = 0, s_stat_reads = 0, s_stat_writes = 0;
u64 g_gpu_stat_copies = 0; extern u64 g_gs_frame;
// MVP_GPU_PROF=1: every 5 s, where the time goes on the GPU side (wall clock on the emulation thread)
#include <chrono>
static const bool s_prof = true;                 // a line in the log every 10 s: what a slow PC spends its time on
static std::string often(); static u64 s_mid_n[3] = {}, s_mid_copies = 0, s_mid_copied = 0, s_win_first = 0, s_aux_n = 0, s_aux_copied = 0, s_aux_sent = 0;      // batches: solid, soft, the rest
static double s_t_exec = 0, s_t_read = 0, s_t_tex = 0, s_t0 = -1; static u64 s_n_tex = 0, s_n_read = 0;
double g_gpu_t_present = 0;                     // frontend: presenter frame() time
u64 host_time_ns(); static inline double prof_ms() { return host_time_ns() / 1e6; }
// What the game itself says: how many vblanks a picture is meant to stay (0x598d48, its vblank handler, and 4be64c), the steps of the simulation it took
// for this one, and where it is.
extern u64 g_wait_ns, g_draw_ns, g_window_ns, g_input_ns, g_iso_ns; u64 kernel_vblank_count(); extern u8* g_ram;
static u32 guest_w(u32 a) { u32 v = 0; if (g_ram) std::memcpy(&v, g_ram + (a & (EE_RAM_SIZE - 4)), 4); return v; }
static int guest_hold() { const u32 d = guest_w(0x8755bc); return d > 0x100000 && d < EE_RAM_SIZE ? (int)guest_w(d + 2208) : 0; }
bool g_test_null = std::getenv("MVP_GPU_NULL") != nullptr;
static const char* guest_state() { return guest_w(0x857cb4) ? "paused" : guest_w(0x857fe8) ? "game" : "menus"; }
// How long the graphics card itself is at it (OpenGL's timer queries, read some pictures later): the game's picture, the lighting, the way to the window.
static struct { bool tried = false, on = false; struct Q { unsigned id; int what; }; std::vector<Q> run; std::vector<unsigned> spare; int open = -1; double ms[7] = {}; bool split = false; } s_gt;      // 3 men, 4 the ballpark, 5 the rest of the picture (one picture in 64 is taken apart), 6 the blur
double g_gpu_load_ms = 0; int g_res_step = 0;          // what the graphics card had to do lately; how many steps the supersampling is below its best (settings_internal_res)
#ifdef MVP_SDL
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <type_traits>
static struct { void (*gen)(int, unsigned*); void (*begin)(unsigned, unsigned); void (*end)(unsigned); void (*ready)(unsigned, unsigned, int*); void (*get)(unsigned, unsigned, u64*); } s_gq;
void gpu_time(int what) {                        // 0 picture, 1 lighting, 2 window; -1: the end of it
    if (g_gpu_api != GPU_API_GL || !SDL_GL_GetCurrentContext()) return;
    if (!s_gt.tried) {
        s_gt.tried = true; auto f = [](auto& fn, const char* n) { fn = (std::remove_reference_t<decltype(fn)>)SDL_GL_GetProcAddress(n); return fn != nullptr; };
        s_gt.on = f(s_gq.gen, "glGenQueries") && f(s_gq.begin, "glBeginQuery") && f(s_gq.end, "glEndQuery") && f(s_gq.ready, "glGetQueryObjectiv") && f(s_gq.get, "glGetQueryObjectui64v");
    }
    if (!s_gt.on) return;
    if (what < 0) { if (s_gt.open >= 0) { s_gq.end(0x88BF); s_gt.open = -1; } return; }
    if (s_gt.open >= 0) return;
#if defined(__APPLE__)
    enum { EVERY = 4 }; extern u64 g_frames_drawn; if (what <= 2 && g_frames_drawn % EVERY != 1) return;      // (of the drawn ones: those that are left out may come in a pattern. glEndQuery alone took 3.5% of the time on a Mac: one picture in four is timed)
#else
    enum { EVERY = 1 };
#endif
    size_t k = 0; for (; k < s_gt.run.size(); k++) { int r = 0; s_gq.ready(s_gt.run[k].id, 0x8867, &r); if (!r) break; u64 ns = 0; s_gq.get(s_gt.run[k].id, 0x8866, &ns); if (ns < 1000000000u) { const int w = s_gt.run[k].what, times = w <= 2 ? EVERY : 1; s_gt.ms[w] += ns / 1e6 * times; if (w <= 2) g_gpu_load_ms += ns / 1e6 * times; } s_gt.spare.push_back(s_gt.run[k].id); }
    s_gt.run.erase(s_gt.run.begin(), s_gt.run.begin() + k); if (s_gt.run.size() > 4000) return;
    if (s_gt.spare.empty()) { unsigned id = 0; s_gq.gen(1, &id); if (!id) { s_gt.on = false; return; } s_gt.spare.push_back(id); }
    const unsigned id = s_gt.spare.back(); s_gt.spare.pop_back(); s_gq.begin(0x88BF, id); s_gt.open = what; s_gt.run.push_back({id, what});
}
#else
void gpu_time(int) {}
#endif
// Tests, MVP_COUNT_DOTS=1: how many dots of the picture the shaders are run for (GL_FRAGMENT_SHADER_INVOCATIONS, needs GL 4.6 or ARB_pipeline_statistics_query) and how many of them stay (GL_SAMPLES_PASSED). Waits for the card after every batch: never on while playing
#ifdef MVP_SDL
static const bool s_dots_on = std::getenv("MVP_COUNT_DOTS") != nullptr; static u64 s_dots[4][2] = {}; static bool s_dots_run = false;      // men, ballpark, rest, the depths drawn first
struct Dots { int what; static inline unsigned id[2] = {0, 0}; Dots(int w) : what(s_dots_on && s_gq.begin ? w : -1) { if (what < 0) return; if (!id[0]) { s_gq.gen(2, id); int n = 0; if (auto many = (void (*)(unsigned, int*))SDL_GL_GetProcAddress("glGetIntegerv")) many(0x821D, &n); auto name = (const char* (*)(unsigned, unsigned))SDL_GL_GetProcAddress("glGetStringi"); for (int i = 0; name && i < n; i++) { const char* e = name(0x1F03, (unsigned)i); s_dots_run = s_dots_run || (e && !std::strcmp(e, "GL_ARB_pipeline_statistics_query")); } } s_gq.begin(0x8914, id[0]); if (s_dots_run) s_gq.begin(0x82F4, id[1]); }
    ~Dots() { if (what < 0) return; s_gq.end(0x8914); if (s_dots_run) s_gq.end(0x82F4); u64 v = 0; s_gq.get(id[0], 0x8866, &v); s_dots[what][0] += v; if (s_dots_run) { v = 0; s_gq.get(id[1], 0x8866, &v); s_dots[what][1] += v; } } };
#endif
extern u64 g_vt_wait_ns, g_vt_ahead, g_vt_dropped;
static void prof_tick() {
    const double now = prof_ms();
    if (s_t0 < 0) s_t0 = now;
    static const double every = std::getenv("MVP_GPU_PROF") ? 5000 : 10000; static int lines = 0;
    {   // does the game's memory grow? A line every five minutes; MVP_MEMLOG=60: every minute
        extern int host_memory_mb(); extern std::string gs_memory(), host_heap(); extern void host_memory_tick(bool, double); extern std::atomic<float> g_day_run; const bool game = guest_w(0x857fe8) != 0; host_memory_tick(game, now);
        static const char* const e = std::getenv("MVP_MEMLOG"); static const double step = e && std::atof(e) > 0 ? std::max(5.0, std::atof(e)) * 1000 : 300000; static double next = now + 10000; static int first = 0;
        if (now >= next) { next = now + step; const int mb = host_memory_mb(); if (!first) first = mb; fprintf(stderr, "[mem] %d MB (%+d since the start), inning %.1f%s%s\n", mb, mb - first, game ? 1 + g_day_run.load() / 2 : 0.f, gs_memory().c_str(), host_heap().c_str()); }
    }
    if (now - s_t0 < every) return;
    extern std::string bc_made(); extern u64 g_dt_wait_ns, g_dt_busy_ns; static u64 f0 = 0, w0 = 0, g0 = 0, z0 = 0, vw0 = 0, va0 = 0, vd0 = 0, db0 = 0, dw0 = 0; const u64 f1 = g_gs_frame;
    const u64 s_perf_frames = f1 - f0; extern u64 g_frames_drawn; static u64 drawn0 = 0;
    if (lines++ < 500) fprintf(stderr, "[perf] %.1f fps, %.1f of them drawn; %.0f ms: flushes %.0f ms, read-backs %.0f ms (%llu), texture uploads %.0f ms (%llu), present %.0f ms; idle %.0f ms, 3D %.0f ms, disc %.0f ms, %s; graphics card %.0f ms, lighting %.0f, window %.0f (one picture in 64: men %.1f, ballpark %.1f, rest %.1f); waited %.0f ms for the 3D, %llu lists ahead, %llu put back; drawing thread busy %.0f ms, waited %.0f ms for it%s\n", (f1 - f0) * 1000.0 / (now - s_t0), (g_frames_drawn - drawn0) * 1000.0 / (now - s_t0), now - s_t0, s_t_exec, s_t_read,
         (unsigned long long)s_n_read, s_t_tex, (unsigned long long)s_n_tex, g_gpu_t_present, (g_wait_ns - w0) / 1e6, (g_draw_ns - g0) / 1e6, (g_iso_ns - z0) / 1e6, guest_state(), s_gt.ms[0], s_gt.ms[1], s_gt.ms[2], s_gt.ms[3], s_gt.ms[4], s_gt.ms[5], (g_vt_wait_ns - vw0) / 1e6, (unsigned long long)(g_vt_ahead - va0), (unsigned long long)(g_vt_dropped - vd0), (g_dt_busy_ns - db0) / 1e6, (g_dt_wait_ns - dw0) / 1e6, (bc_made() + often()).c_str()); db0 = g_dt_busy_ns; dw0 = g_dt_wait_ns;
    { static u64 c0 = 0, l0 = 0, b0 = 0, q0 = 0; const u64 drawn = g_frames_drawn - q0; q0 = drawn0 = g_frames_drawn; const double n = (double)std::max<u64>(1, drawn); if (lines < 500) fprintf(stderr, "[perf2] %llu of %llu pictures drawn, the others left out. A drawn one: %.1f copies of it, %.1f flushes, %.0f batches (%.0f solid, %.0f layers, %.0f the long way), %.1f copies of the depths (%.2f pictures), %dx%d\n", (unsigned long long)drawn, (unsigned long long)s_perf_frames, (g_gpu_stat_copies - c0) / n, (s_stat_flushes - l0) / n, (s_stat_batches - b0) / n, s_mid_n[0] / n, s_mid_n[1] / n, s_mid_n[2] / n, s_mid_copies / n, s_w ? s_mid_copied / n / ((double)s_w * s_h) : 0.0, s_w, s_h); s_mid_copies = s_mid_copied = 0; c0 = g_gpu_stat_copies; l0 = s_stat_flushes; b0 = s_stat_batches; s_mid_n[0] = s_mid_n[1] = s_mid_n[2] = 0; }
    fflush(stderr);                                        // (at most ten seconds of the log are lost, whatever happens)
    vw0 = g_vt_wait_ns; va0 = g_vt_ahead; vd0 = g_vt_dropped; for (double& m : s_gt.ms) m = 0;
    z0 = g_iso_ns; w0 = g_wait_ns; g0 = g_draw_ns; f0 = f1; s_t0 = now; s_t_exec = s_t_read = s_t_tex = g_gpu_t_present = 0; s_n_tex = s_n_read = 0;
}
// a frame that took much longer than the ones around it gets a line of its own: what it was busy with
static u64 s_tex_bytes_sent = 0;
u64 g_disc_reads = 0;
// Automatic quality: when the graphics card needs nearly all of the time a picture has, the picture is drawn in the next size that should fit, before pictures are missed. It gets larger
// again after twenty seconds with room to spare; both where the camera cuts or a menu is open. Is it bad and no cut comes for four seconds, then without one. quality_step.h; on a Mac quality_mac.h, and only at a cut
int settings_last_step(), settings_native_step(), settings_size(bool, int, int*, int*); double settings_dots(int); bool settings_mac_rules(), settings_can_step();
static void quality_tick() {
    static int n = 0; static QualityMac Q; static const bool mac = settings_mac_rules(), rules = [&] { if (!settings_mac_rules()) Q.pc(); Q.tests(); return true; }(); (void)rules; auto fresh = [&](int step) { if (mac) Q.mac_fresh(step); else Q.fresh(step); };
    static double last = 0, t0 = 0, since = 0; static u64 f0 = 0; extern u64 g_frames_drawn; if (!g_settings.auto_quality || !settings_can_step()) { g_res_step = 0; return; }
    const int limit = settings_last_step(); static int had[2] = {-1, 0}; if (had[0] != g_settings.aa || had[1] != g_settings.resolution) { const bool first = had[0] < 0; had[0] = g_settings.aa; had[1] = g_settings.resolution; g_res_step = first ? std::min(g_settings.auto_step, limit) : 0; fresh(g_res_step); g_settings.auto_step = Q.want; }      // (what the last game found out counts from the first picture on)
    if (g_res_step > limit) { g_res_step = limit; fresh(limit); g_settings.auto_step = limit; }      // (a smaller window)
    extern bool gs_unseen(); const double now = prof_ms(); if (Q.want == g_res_step) since = now; else if (gs_unseen() || (!mac && Q.want > g_res_step && now - since > 4000)) { g_res_step = Q.want; g_settings.auto_step = Q.want; if (mac) Q.mac_changed(); else Q.changed(); }      // the picture gets its new size where the camera cuts or a menu is open: anywhere else it would be seen
    if (mac) { extern bool bc_begun(); static bool was = false; const bool on = bc_begun(); if (on && !was) fprintf(stderr, "[quality] play begins: the next %d looks are left out\n", Q.first); if (!on || !was) Q.begin(); was = on; }
    if (++n < 60) return; n = 0; const double pictures = (double)std::max<u64>(1, g_frames_drawn - f0), ms = (g_gpu_load_ms - last) / pictures, fps = pictures * 1000.0 / std::max(1.0, now - t0); f0 = g_frames_drawn; last = g_gpu_load_ms; t0 = now;      // (for each picture that was drawn: with those left out counted too, the card looked less busy than it is)
    const bool play = guest_w(0x857fe8) && !guest_w(0x857cb4); if (!play) { if (!guest_w(0x857fe8)) Q.bad = Q.poor = Q.easy = 0; return; }
    const int step = g_res_step, go = mac ? Q.mac_look(step, limit, ms, fps, now / 1000, settings_dots, settings_fps_limit()) : Q.look_mac(step, limit, ms, fps, now / 1000, settings_dots, settings_fps_limit(), settings_native_step());
    static const bool each = std::getenv("MVP_QLOG") && std::getenv("MVP_QLOG")[0] == '1'; if (each && mac) { int o; const int d = settings_size(true, step, &o, nullptr); fprintf(stderr, "[look] %.1f s %dx%d %.2f ms %.1f drawn, %s, count %d, larger %d, wait %.0f s%s\n", now / 1000, o * 512, d * 448, ms, fps, Q.said, Q.bad, Q.easy, step > 0 && Q.fell[step - 1] ? std::max(0.0, Q.wait - (now / 1000 - Q.fell_at[step - 1])) : 0.0, go > 0 ? " smaller" : go < 0 ? " larger" : ""); }      // (tests: every look)
    if (!go) return; int o0, o1; const int d0 = settings_size(true, step, &o0, nullptr), d1 = settings_size(true, Q.want, &o1, nullptr);
    fprintf(stderr, "[quality] the graphics card needs %s%.1f ms a picture (%.0f fps): %d x %d instead of %d x %d (step %d of %d) from the next cut on\n", go < 0 ? "only " : "", ms, fps, o1 * 512, d1 * 448, o0 * 512, d0 * 448, Q.want, limit);
}
int host_core(); void gpu_hitch_tick() {
    quality_tick();
    static double last = -1, e0 = 0, r0 = 0, x0 = 0, p0 = 0; static u64 n0 = 0, b0 = 0, d0 = 0, w0 = 0, g0 = 0, v0 = 0, q0 = 0, i0 = 0, z0 = 0; static int lines = 0;
    const double now = prof_ms();
    auto d = [](double a, double b) { return a >= b ? a - b : a; };
    if (last > 0 && now - last > 30 && now - last < 3000 && lines < (guest_w(0x857fe8) ? 1200 : 200)) {
        lines++;
        fprintf(stderr, "[hitch] frame %llu: %.0f ms (flush %.1f, read-back %.1f, textures %.1f ms / %llu / %.1f MB, present %.1f, disc reads %llu in %.1f ms, idle %.1f, 3D %.1f, window %.1f, pads %.1f, vblanks %llu of %d, steps %d, %s%s)\n", (unsigned long long)g_gs_frame, now - last,
                d(s_t_exec, e0), d(s_t_read, r0), d(s_t_tex, x0), (unsigned long long)(s_n_tex >= n0 ? s_n_tex - n0 : s_n_tex), (s_tex_bytes_sent - b0) / 1048576.0, d(g_gpu_t_present, p0), (unsigned long long)(g_disc_reads - d0), (g_iso_ns - z0) / 1e6,
                (g_wait_ns - w0) / 1e6, (g_draw_ns - g0) / 1e6, (g_window_ns - q0) / 1e6, (g_input_ns - i0) / 1e6, (unsigned long long)(kernel_vblank_count() - v0), guest_hold(), (int)guest_w(0x85995c), guest_state(), host_core() == 0 ? ", on a slow processor" : "");
    }
    last = now; e0 = s_t_exec; r0 = s_t_read; x0 = s_t_tex; p0 = g_gpu_t_present; n0 = s_n_tex; b0 = s_tex_bytes_sent; d0 = g_disc_reads; w0 = g_wait_ns; g0 = g_draw_ns; q0 = g_window_ns; i0 = g_input_ns; z0 = g_iso_ns; v0 = kernel_vblank_count();
}
// MVP_FRAMELOG=file: one line per game frame: its number, processor time of this thread, wall clock, then of that VU1, the GIF
// packets of VU1, those of the other paths, texture uploads (time, number, KB), batches handed to the driver, read-backs, pictures
// in school colours, disc reads. Microseconds (VU1 and GIF only with MVP_TIMING=1: reading the clock that often costs time itself).
#include <time.h>
u64 g_prof_gif1 = 0, g_team_ns = 0; extern u64 g_prof_vu1, g_prof_gif;
static u64 thread_cpu_ns() {
#ifdef _WIN32
    return 0;
#else
    timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return (u64)t.tv_sec * 1000000000ull + t.tv_nsec;
#endif
}
double cpu_ms() { return thread_cpu_ns() / 1e6; }
void gpu_framelog(u64 frame) {
    static const char* fn = std::getenv("MVP_FRAMELOG"); static FILE* f = fn ? fopen(fn, "w") : nullptr; if (!f) return;
    static double v0[14]; static u64 fr0 = 0;
    const double v[14] = {thread_cpu_ns() / 1e3, prof_ms() * 1e3, (g_prof_vu1 - g_prof_gif1) / 1e3, g_prof_gif1 / 1e3, (g_prof_gif - g_prof_gif1) / 1e3, s_t_tex * 1e3, (double)s_n_tex, s_tex_bytes_sent / 1024.0,
        s_t_exec * 1e3, s_t_read * 1e3, g_team_ns / 1e3, (double)g_disc_reads, g_wait_ns / 1e3, g_draw_ns / 1e3};
    if (fr0) { fprintf(f, "%llu", (unsigned long long)fr0); for (int i = 0; i < 14; i++) fprintf(f, " %.0f", v[i] >= v0[i] ? v[i] - v0[i] : v[i]); fprintf(f, " %d %d %s\n", guest_hold(), (int)guest_w(0x85995c), guest_state()); if (frame % 60 == 0) fflush(f); }
    std::memcpy(v0, v, sizeof v); fr0 = frame;
}
struct ProfScope { double& acc; double t; ProfScope(double& a) : acc(a), t(s_prof ? prof_ms() : 0) {} ~ProfScope() { if (s_prof) acc += prof_ms() - t; } };

bool gpu_available() { return s_be != nullptr; }
// MVP_NULL_GPU=1 (with MVP_FORCE_GPU=1 and --headless): a renderer that draws nothing. The emulation thread does all it does on a
// player's PC, without the work of a software OpenGL: for long test runs and for measuring (MVP_FRAMELOG).
struct NullBackend : GpuBackend {
    int nw = 0, nh = 0, aw = 0, ah = 0; unsigned next = 1; std::vector<u32> sink;
    const char* name() const override { return "none"; }
    bool aux_target(const u32*, int w, int h) override { aw = w; ah = h; return true; }
    unsigned aux_snapshot() override { return 0x7ffffffe; }
    unsigned aux_tex() override { return 0x7fffffff; }
    bool aux_read(std::vector<u32>& o) override { o.assign((size_t)aw * ah, 0x80000000u); return true; }
    void set_target(int, int, int wn, int hn, int, int) override { nw = wn; nh = hn; }
    void upload_target(const u32*, int, int) override {}
    void execute(const float*, size_t, const GpuBatch*, size_t) override {}
    bool read(int, int, int w, int h, std::vector<u32>& o) override { o.assign((size_t)w * h, 0x80000000u); return true; }
    bool read_native(std::vector<u32>& c, std::vector<float>* d) override { c.assign((size_t)nw * nh, 0x80000000u); if (d) d->assign((size_t)nw * nh, 0.0f); return true; }
    void write_native(const u32*, const float*) override {}
    unsigned tex_create(const u32* px, int w, int h) override { sink.assign(px, px + (size_t)w * h); return next++; }     // (a driver copies the pixels too)
    void tex_free(unsigned) override {}
    void set_aniso(float) override {}
    uintptr_t target_handle() override { return 1; }
};
bool gpu_init() {
    if (s_be) return true;
    if (std::getenv("MVP_NO_GPU")) return false;
    if (std::getenv("MVP_NULL_GPU")) { static NullBackend nb; s_be = &nb; return true; }
    GpuBackend* b = g_gpu_api == GPU_API_METAL ? gpu_backend_metal() : g_gpu_api == GPU_API_VULKAN ? gpu_backend_vulkan() : gpu_backend_gl();
    if (!b) return false;
    s_be = b;
    rlog("gpu", "GPU renderer ready (%s)", b->name());
    return true;
}
#ifdef MVP_SDL
#define SDL_MAIN_HANDLED
#include <SDL.h>
#endif
#ifdef MVP_VULKAN
struct Presenter; Presenter* presenter_vk_create(SDL_Window* win);
#endif
bool gpu_init_offscreen() {
    if (s_be) return true;
    if (std::getenv("MVP_NULL_GPU")) return gpu_init();
#ifdef MVP_SDL
    SDL_SetMainReady();
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "[gpu] SDL video: %s\n", SDL_GetError()); return false; }
#ifdef MVP_VULKAN
    if (const char* e = std::getenv("MVP_GPU_API")) if (!std::strcmp(e, "vulkan")) {
        SDL_Window* vw = SDL_CreateWindow("gpu", 0, 0, 64, 64, SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN);
        if (!vw || !presenter_vk_create(vw)) { fprintf(stderr, "[gpu] no Vulkan: %s\n", SDL_GetError()); return false; }
        g_gpu_api = GPU_API_VULKAN; return gpu_init();
    }
#endif
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
#ifdef __APPLE__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
#endif
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_Window* w = SDL_CreateWindow("gpu", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    if (!w) { fprintf(stderr, "[gpu] window: %s\n", SDL_GetError()); return false; }
    if (!SDL_GL_CreateContext(w)) { fprintf(stderr, "[gpu] context: %s\n", SDL_GetError()); return false; }
    extern bool gl_load(void* (*)(const char*));
    if (!gl_load(SDL_GL_GetProcAddress)) return false;
    g_gpu_api = GPU_API_GL;
    return gpu_init();
#else
    return false;
#endif
}

void gpu_set_target(int wn, int hn, int scale_x, int scale) {
    if (!s_be) return;
    gpu_flush();
    s_scale = scale; s_scale_x = scale_x; s_nw = wn; s_nh = hn; s_w = wn * scale_x; s_h = hn * scale;
    s_be->set_target(s_w, s_h, wn, hn, scale_x, scale);
    s_has_target = true;
    rlog("gpu", "main target %dx%d (%dx%d, %s)", s_w, s_h, scale_x, scale, s_be->name());
}
void gpu_upload_target(const u32* px, int wn, int hn) { if (!s_be || !s_has_target) return; gpu_flush(); s_be->upload_target(px, wn, hn); }
bool gpu_read_native(std::vector<u32>& col, std::vector<float>* depth) {
    if (!s_be || !s_has_target) return false;
    gpu_flush(); s_stat_reads++;
    ProfScope ps(s_t_read); s_n_read++;
    return s_be->read_native(col, depth);
}
bool gpu_read_native_late(std::vector<u32>& col) {
    if (!s_be || !s_has_target) return false; gpu_flush(); ProfScope ps(s_t_read); if (!s_be->read_native_late(col)) return false; s_stat_reads++; s_n_read++; return true;
}
void gpu_write_native(const u32* col, const float* depth) {
    if (!s_be || !s_has_target) return;
    gpu_flush(); s_stat_writes++;
    s_be->write_native(col, depth);
}
static std::map<std::pair<int, int>, int> s_tex_sizes;           // for the log: which sizes come again and again
static std::string often() { std::string o; static const int lim = std::getenv("MVP_FRAMES") ? 5 : 40; for (auto& m : s_tex_sizes) if (m.second > lim) o += (o.empty() ? "; textures sent often:" : ",") + (" " + std::to_string(m.first.first) + "x" + std::to_string(m.first.second) + " x" + std::to_string(m.second)); s_tex_sizes.clear(); return o; }
unsigned gpu_tex_create(const u32* px, int w, int h) { if (!s_be) return 0; ProfScope ps(s_t_tex); s_n_tex++; s_tex_sizes[{w, h}]++; s_tex_bytes_sent += (u64)w * h * 4; return s_be->tex_create(px, w, h); }
void gpu_tex_free(unsigned id) { if (s_be && id) s_be->tex_free(id); }
void gpu_set_aniso(int level) { if (s_be) s_be->set_aniso(level > 1 ? (float)level : 0.0f); }
void gpu_hidden_told() { fprintf(stderr, "[hidden] solid %llu, layers %llu, the long way %llu, batches %llu; copies of the depths %llu (%.2f pictures); Windows way early %llu; bloom picture filled %llu times, %llu by a copy on the card, contents sent %llu times\n", (unsigned long long)s_mid_n[0], (unsigned long long)s_mid_n[1], (unsigned long long)s_mid_n[2], (unsigned long long)s_stat_batches, (unsigned long long)s_mid_copies, s_w ? (double)s_mid_copied / ((double)s_w * s_h) : 0.0, (unsigned long long)s_win_first, (unsigned long long)s_aux_n, (unsigned long long)s_aux_copied, (unsigned long long)s_aux_sent);
    if (s_dots_on) { const double n = (double)s_w * s_h; fprintf(stderr, "[dots] picture %dx%d = %.0f; painted (stayed), in pictures: men %.3f (%.3f), ballpark %.3f (%.3f), rest %.3f (%.3f), depths first %.3f (%.3f)%s\n", s_w, s_h, n, s_dots[0][1] / n, s_dots[0][0] / n, s_dots[1][1] / n, s_dots[1][0] / n, s_dots[2][1] / n, s_dots[2][0] / n, s_dots[3][1] / n, s_dots[3][0] / n, s_dots_run ? "" : " (this card does not count the painted ones)"); } }
uintptr_t gpu_target_handle() { return s_be && s_has_target ? s_be->target_handle() : 0; }
bool gpu_read(int x0, int y0, int w, int h, std::vector<u32>& out) {
    if (!s_be || !s_has_target || w <= 0 || h <= 0) return false;
    gpu_flush();
    ProfScope ps(s_t_read); s_n_read++;
    return s_be->read(x0, y0, w, h, out);
}
// How careful the drawing has to be with the driver. AMD's for Windows fell over in its own compiler at the first player in 3D (atio6axx.dll, a Radeon RX 6750 XT, 31 Dec 2026), so there it never gets the shader that
// makes players rounder, nor the one that draws all shadows in one go. 0: everything, 1: without these two (the shadows one after the other), 2: no shadows on the players and no depth pass either.
// 3: not OpenGL at all but Vulkan (frontend.cpp).
// A crash inside a graphics driver is written down (gpu_crashed_in, from the crash handler) and the next start is one level more careful, until the card, its driver or the game's version changes. MVP_GENTLE=0..3: tests
static const char* const GENTLE = "graphics_safe.txt"; static int s_gentle = 0;
void gpu_crashed_in(const char* module) {
    static const char* const D[] = {"atio", "atig", "amdxc", "nvogl", "ig9icd", "ig8icd", "ig11icd", "ig12icd", "ig75icd", "igxelp", "igxehp", "igc64", "libgallium", "opengl32sw"}; char m[64] = {}; for (int i = 0; i < 63 && module[i]; i++) m[i] = (char)std::tolower((unsigned char)module[i]);
    bool driver = false; for (const char* d : D) driver = driver || std::strstr(m, d) == m; if (!driver || g_gpu_api != GPU_API_GL) return; extern std::string g_card, g_card_driver;
    if (FILE* f = std::fopen(GENTLE, "w")) { std::fprintf(f, "%d\n%s | %s | " MVP_VERSION "\nThe graphics driver crashed (%s), so the game draws more carefully now. Delete this file to go back.\n", s_gentle + 1, g_card.c_str(), g_card_driver.c_str(), m); std::fclose(f); } std::fprintf(stderr, "[gpu] the graphics driver crashed: more careful from the next start on (%d)\n", s_gentle + 1);
}
bool gpu_avoid_gl() {                                      // before there is a window
    if (const char* e = std::getenv("MVP_GENTLE")) return std::atoi(e) > 2; FILE* f = std::fopen(GENTLE, "r"); if (!f) return false; int n = 0; char l[400] = {}; const bool got = std::fscanf(f, "%d\n", &n) == 1 && std::fgets(l, sizeof l, f); std::fclose(f);
    return got && n > 2 && std::strstr(l, " | " MVP_VERSION "\n");
}
static void shadows_prepare();
// People have soft edges: at an outline what is behind shines through, so the rows are drawn from the farthest to the nearest
static void crowd_sort() {
    for (const GpuBatch& b : s_batches) if (b.st.pad1 == CROWD_MAT && b.count >= 12 && b.count % 6 == 0) {
        static std::vector<std::pair<float, u32>> o; static std::vector<float> c; const size_t R = 6 * GPU_VTX_FLOATS; float* v = s_verts.data() + (size_t)b.first * GPU_VTX_FLOATS; const u32 n = b.count / 6; o.resize(n);
        for (u32 i = 0; i < n; i++) o[i] = {v[i * R + 9] + v[i * R + GPU_VTX_FLOATS + 9], i}; std::stable_sort(o.begin(), o.end(), [](const auto& x, const auto& y) { return x.first < y.first; });      // (9: q, the nearer the larger)
        c.assign(v, v + n * R); for (u32 i = 0; i < n; i++) std::memcpy(v + i * R, &c[o[i].second * R], R * 4);
    }
}
void gpu_flush() {
    if (!s_be) return;
    if (!s_batches.empty()) {
        crowd_sort();
        s_stat_flushes++; s_stat_batches += s_batches.size();
        ProfScope ps(s_t_exec); shadows_prepare(); s_gt.split = (g_gs_frame & 63) == 0; if (!s_gt.split) gpu_time(0);
        s_be->execute(s_verts.data(), s_verts.size() / GPU_VTX_FLOATS, s_batches.data(), s_batches.size()); gpu_time(-1);
        s_batches.clear(); s_verts.clear(); s_more = false;
    }
    s_be->end_flush();
    if (s_prof) prof_tick();
}
// The lights of the players: a ring of the last ones, so that a number stays good across flushes.
float g_lights[GPU_LIGHTS][GPU_LIGHT_ROWS * 4]; u32 g_lights_new = 0; static u32 s_light_n = 0;       // g_lights_new: how many the backend hasn't got yet
float gpu_light_set(const float* rows) {
    for (u32 k = 0; k < std::min<u32>(s_light_n, 8); k++) { const u32 i = (s_light_n - 1 - k) % GPU_LIGHTS; if (!std::memcmp(g_lights[i], rows, sizeof g_lights[i])) return (float)(i + 1); }
    if (g_lights_new >= GPU_LIGHTS - 8) gpu_flush(); const u32 i = s_light_n++ % GPU_LIGHTS; std::memcpy(g_lights[i], rows, sizeof g_lights[i]); g_lights_new++; return (float)(i + 1);
}
u32 gpu_light_count() { return s_light_n; }
std::atomic<bool> g_lens_on{false};      // something is out of focus in this picture
static float s_cams[24][GPU_LIGHT_ROWS * 4]; static int s_cam_n = 0; static bool s_cam_new = true;      // the ballpark's cameras of the picture that is being drawn. (They were looked for among the last lights: with many men on the field they weren't there any more, and the blur went away)
void gpu_park_camera(const float* rows) { if (s_cam_new) { s_cam_new = false; s_cam_n = 0; } if (s_cam_n < 24) std::memcpy(s_cams[s_cam_n++], rows, sizeof s_cams[0]); }
// Shadows the players throw on themselves and on each other. Before a batch is drawn: where in the ballpark every corner of theirs is, and who stands where; each of the 16 nearest the
// camera gets a square of the shadow picture of his own, seen from the light.
GpuShadows g_shadows;
static void shadows_prepare() {
    GpuShadows& g = g_shadows; g.pos.clear(); g.tiles = 0; if (!s_light_n || s_gentle > 1 || g_settings.light <= 0 && !std::getenv("MVP_LIT")) return;
    const size_t n = s_verts.size() / GPU_VTX_FLOATS; float* const v = s_verts.data(); struct Man { double x = 0, y = 0, z = 0; int n = 0; float cx, cz, lo, hi, far; int tile; }; static std::vector<Man> men; men.clear(); static std::vector<std::pair<u32, u16>> who; who.clear(); int last = -1; const float* row = nullptr; int at = -1, lit_row = 0;
    for (size_t i = 0; i < n; i++) {
        float* d = v + i * GPU_VTX_FLOATS; const int li = (int)d[20]; if (li <= 0) continue; if (li != at) { at = li; lit_row = (li - 1) % GPU_LIGHTS; row = g_lights[lit_row]; }
        const float sx = ((d[0] + 1) * s_w * .5f - .5f) / s_scale_x, sy = ((d[1] + 1) * s_h * .5f - .5f) / s_scale, sz = d[2]; float p[4]; for (int k = 0; k < 4; k++) p[k] = row[44 + k] * sx + row[48 + k] * sy + row[52 + k] * sz + row[56 + k];
        const float w = p[3] != 0 ? 1 / p[3] : 0, x = p[0] * w, y = p[1] * w, z = p[2] * w; g.pos.push_back(x); g.pos.push_back(y); g.pos.push_back(z);
        auto near = [&](const Man& m) { const float a = x - m.cx, b = z - m.cz; return a * a + b * b < g.reach * g.reach; };
        if (last < 0 || !near(men[last])) { last = -1; for (size_t m = 0; m < men.size(); m++) if (near(men[m])) { last = (int)m; break; } if (last < 0) { if (men.size() >= 200) continue; last = (int)men.size(); Man m; m.cx = x; m.cz = z; m.lo = m.hi = y; men.push_back(m); } }
        Man& m = men[last]; m.x += x; m.z += z; m.n++; m.lo = std::min(m.lo, y); m.hi = std::max(m.hi, y); if (m.n < 200 || !(m.n & 63)) { m.cx = (float)(m.x / m.n); m.cz = (float)(m.z / m.n); } who.push_back({(u32)i, (u16)last});
    }
    if (who.empty()) return; const float* r = g_lights[lit_row]; const float cam[3] = {r[52] / r[55], r[53] / r[55], r[54] / r[55]};
    std::vector<int> o(men.size()); for (size_t m = 0; m < men.size(); m++) { o[m] = (int)m; const float a = men[m].cx - cam[0], b = men[m].cz - cam[2]; men[m].far = std::sqrt(a * a + b * b) - (men[m].n > 300 ? 0 : -1e5f); men[m].tile = -1; }
    std::sort(o.begin(), o.end(), [&](int a, int b) { return men[a].far < men[b].far; }); g.tiles = std::min<int>(16, (int)o.size()); const float next = o.size() > 16 ? men[o[16]].far : 1e9f, wide = std::max(60.f, (next > 5e4f ? next - 1e5f : next) * .14f);
    for (int t = 0; t < g.tiles; t++) { Man& m = men[o[t]]; m.tile = t; g.c[t][0] = m.cx; g.c[t][1] = (m.lo + m.hi) * .5f; g.c[t][2] = m.cz; g.c[t][3] = std::clamp((next - m.far) / wide, 0.f, 1.f); }      // (with more men than squares the last ones fade out: they used to change places from picture to picture)
    for (const auto& w : who) if (const int t = men[w.second].tile; t >= 0) v[(size_t)w.first * GPU_VTX_FLOATS + 20] += 2048.f * (t + 1);
    auto lum = [&](int k) { return r[k * 4] * .299f + r[k * 4 + 1] * .587f + r[k * 4 + 2] * .114f; }; float L[3] = {lum(7), lum(8), lum(9)}; float q = std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]); if (q < 1e-4f) { L[1] = 1; q = 1; } for (float& f : L) f /= q; L[1] += .25f; q = std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]); for (float& f : L) f /= q;
    {   // every man stands in a light of his own, and which one is asked depends on who is drawn last: the sun must not turn from picture to picture for that
        static float keep[3]; static u64 at = (u64)-100; const float c = L[0] * keep[0] + L[1] * keep[1] + L[2] * keep[2]; if (at + 90 < g_gs_frame || at > g_gs_frame || c < .80f) std::memcpy(keep, L, 12); else if (at != g_gs_frame && c < .99995f) { q = 0; for (int i = 0; i < 3; i++) { keep[i] += (L[i] - keep[i]) * .04f; q += keep[i] * keep[i]; } q = std::sqrt(q); for (float& f : keep) f /= q; } at = g_gs_frame; std::memcpy(L, keep, 12);
    }
    float X[3] = {L[2], 0, -L[0]}; q = std::sqrt(X[0] * X[0] + X[2] * X[2]); if (q < .01f) { X[0] = 1; X[2] = 0; q = 1; } X[0] /= q; X[2] /= q; const float Y[3] = {L[1] * X[2] - L[2] * X[1], L[2] * X[0] - L[0] * X[2], L[0] * X[1] - L[1] * X[0]}; std::memcpy(g.L, L, 12); std::memcpy(g.X, X, 12); std::memcpy(g.Y, Y, 12);
    { static const int SIDE[4] = {256, 512, 1024, 1536}; const float dot_ = 2 * g.half / SIDE[std::clamp(g_settings.shadow_quality, 0, 3)]; for (int t = 0; t < g.tiles; t++) for (const float* A : {(const float*)X, (const float*)Y}) { const float a = g.c[t][0] * A[0] + g.c[t][1] * A[1] + g.c[t][2] * A[2], b = std::floor(a / dot_ + .5f) * dot_ - a; for (int i = 0; i < 3; i++) g.c[t][i] += A[i] * b; } }      // the squares move by whole dots of the shadow picture: the edges of the shadows stand still while a man breathes
    static const bool lg = std::getenv("MVP_LITLOG") != nullptr; if (lg) { fprintf(stderr, "[lit] frame %llu: %zu corners, %zu men, %u lights, light %.3f %.3f %.3f, camera %.0f %.0f %.0f\n", (unsigned long long)g_gs_frame, who.size(), men.size(), s_light_n, L[0], L[1], L[2], cam[0], cam[1], cam[2]); for (int t = 0; t < g.tiles; t++) { const Man& m = men[o[t]]; fprintf(stderr, "[lit]   %d: %d corners at %.0f %.0f, %.1f to %.1f high\n", t, m.n, m.cx, m.cz, m.lo, m.hi); } }
}
bool gpu_light(int look) { if (!s_be) return false; gpu_flush(); gpu_time(1); const bool ok = s_be->light(look); gpu_time(-1); return ok; }
void gpu_stats() {
    if (!s_be) return;
    fprintf(stderr, "GPU (%s): %llu primitives in %llu batches, %llu flushes, %llu target copies, %llu read-backs, %llu re-uploads\n", s_be->name(),
            (unsigned long long)s_stat_prims, (unsigned long long)s_stat_batches, (unsigned long long)s_stat_flushes,
            (unsigned long long)g_gpu_stat_copies, (unsigned long long)s_stat_reads, (unsigned long long)s_stat_writes);
}

// 0: no copy of the target needed. 1: destination alpha test, reads the alpha as it was before the batch
// (primitives in one batch don't see each other, like PCSX2's fast DATE). 2: blending that fixed-function
// hardware can't do (C = destination alpha, wrap-around colours), one primitive at a time.
static inline int needs_copy(const GpuState& st) {
    if (st.abe && ((st.alpha >> 4) & 3) == 1) return 2;
    if (st.abe && !st.colclamp) return 2;
    return 0;
}
// DATE: which stencil update keeps later primitives right. A written pixel whose new alpha bit 7 differs from
// DATM must fail the test for the rest of the batch (the GS "draw each pixel once" trick used for shadows).
// Returns 1 (alpha bit 7 stays as DATM wants), 2 (it flips), 0 (varies per pixel: one primitive per batch).
static int date_mode(const GpuState& st, const GpuVtx* v, int nv) {
    const u32 datm = (st.test >> 15) & 1;
    if ((st.fbmsk >> 24) == 0xff) return 1;                                  // alpha not written
    if (st.fba) return datm == 1 ? 1 : 2;
    if (st.tme && st.tcc) return 0;                                          // texture alpha
    u32 b = ((u32)v[0].a >> 7) & 1;
    for (int i = 1; i < nv; i++) if ((((u32)v[i].a >> 7) & 1) != b) return 0;
    return b == datm ? 1 : 2;
}
static const float kNoClamp[4] = {1, 1, 0, 0};
static const bool s_sprite_clamp = !std::getenv("MVP_NO_SPRITE_CLAMP");
static inline void push_vtx(float x, float y, float s, float t, float u, float vv, const GpuVtx& attr, float z, float f, const float* cl = kNoClamp) {
    const float S = (float)s_scale, SX = (float)s_scale_x;
    float nx = (x * SX + 0.5f) * 2.0f / (float)s_w - 1.0f, ny = (y * S + 0.5f) * 2.0f / (float)s_h - 1.0f;
    float* d = s_verts.add(GPU_VTX_FLOATS);
    d[0] = nx; d[1] = ny; d[2] = z; d[3] = attr.r; d[4] = attr.g; d[5] = attr.b; d[6] = attr.a;
    d[7] = s; d[8] = t; d[9] = attr.q; d[10] = u; d[11] = vv; d[12] = f;
    d[13] = cl[0]; d[14] = cl[1]; d[15] = cl[2]; d[16] = cl[3]; std::memcpy(d + 17, &attr.nx, 16);
}
static inline float* put_vtx(float* d, const GpuVtx& v, float SX, float S, float W, float H) {      // the same sums as push_vtx: neighbours must meet exactly
    d[0] = (v.x * SX + 0.5f) * 2.0f / W - 1.0f; d[1] = (v.y * S + 0.5f) * 2.0f / H - 1.0f; std::memcpy(d + 2, &v.z, 20);                                  // z r g b a
    std::memcpy(d + 7, &v.s, 24); d[13] = 1; d[14] = 1; d[15] = 0; d[16] = 0; std::memcpy(d + 17, &v.nx, 16); return d + GPU_VTX_FLOATS;      // s t q u v f, no clamp
}
// Two triangles with the same three corners, the upper and the lower side of a roof, have to get the very same depth, or they flicker through each other: the
// graphics card counts from the first corner, so the corners always come in one order. (Flat ones have the colour of their last corner: it goes into all.)
static inline bool before(const GpuVtx& a, const GpuVtx& b) { return a.x != b.x ? a.x < b.x : a.y < b.y; }
static inline void in_order(const GpuVtx*& a, const GpuVtx*& b, const GpuVtx*& c) { if (before(*b, *a)) std::swap(a, b); if (before(*c, *b)) { std::swap(b, c); if (before(*b, *a)) std::swap(a, b); } }
// Where the two sides are cut into triangles along different diagonals that isn't enough: the depths differ by what the corners were rounded, now one side is in
// front, now the other. Such a triangle has an edge in common with one that is there already and lies on the same side of that edge, with a corner that is there
// as well (neighbours in a surface lie on opposite sides): it comes a little nearer, so the one drawn last is seen, always.
extern u64 g_gs_frame;
// The corners, edges and whole triangles of this picture, two places for each key (with one, a corner lost its place to another now and then, in every picture another one, and the surface flickered).
struct FoldEdge { u64 key = 0; u32 frame = 0; u8 side = 0; float dx[2] = {}, dy[2] = {}; }; struct FoldKey { u64 key = 0; u32 frame = 0; float z = 0; }; static FoldEdge s_edges[1 << 15][2]; static FoldKey s_corners[1 << 14][2], s_whole[1 << 14][2];
static inline u64 fold_mix(u64 h) { h ^= h >> 31; h *= 0x9e3779b97f4a7c15ull; h ^= h >> 29; h *= 0xbf58476d1ce4e5b9ull; return h ^ h >> 32; }
static inline u64 corner_key(const GpuVtx& v) { u32 x, y, z; std::memcpy(&x, &v.x, 4); std::memcpy(&y, &v.y, 4); std::memcpy(&z, &v.z, 4); return fold_mix(((u64)x << 32 | y) + fold_mix(z + 1)) | 1; }
template <class T> static inline T& fold_at(T (&t)[2], u64 key, u32 f, bool& had) { for (T& q : t) if (q.key == key && q.frame == f) { had = true; return q; } had = false; T& q = t[0].frame != f ? t[0] : t[1].frame != f ? t[1] : t[key >> 41 & 1]; q = T{}; q.key = key; q.frame = f; return q; }
static float fold_shift(const GpuVtx& a, const GpuVtx& b, const GpuVtx& c) {              // the corners in their order
    const float ax = b.x - a.x, ay = b.y - a.y, bx = c.x - a.x, by = c.y - a.y, area = ax * by - ay * bx; if (!(std::fabs(area) > 16) || std::max(a.z, std::max(b.z, c.z)) > 16000000) return 0;
    const u32 f = (u32)g_gs_frame + 1; const GpuVtx* v[3] = {&a, &b, &c}; u64 k[3]; int seen = 0; bool had; const float dx = ((b.z - a.z) * by - (c.z - a.z) * ay) / area, dy = ((c.z - a.z) * ax - (b.z - a.z) * bx) / area, steep = std::fabs(dx) + std::fabs(dy);
    for (int i = 0; i < 3; i++) { k[i] = corner_key(*v[i]); fold_at(s_corners[k[i] & (1 << 14) - 1], k[i], f, had); seen += had; }
    const u64 w = fold_mix(k[0] * 5 + k[1] * 3 + k[2]) | 1; FoldKey& t = fold_at(s_whole[w & (1 << 14) - 1], w, f, had); if (had) return t.z;      // the same one again (a second layer, lettering): exactly where the first one is, moved or not
    bool fold = false;                                   // (only what lies in the same plane is the other side of a sheet: where a body turns away from the eye two neighbours lie on one side as well)
    for (int i = 0; i < 3; i++) { const int j = (i + 1) % 3, o = (i + 2) % 3, m = std::min(i, j), n = std::max(i, j); const float d = (v[n]->x - v[m]->x) * (v[o]->y - v[m]->y) - (v[n]->y - v[m]->y) * (v[o]->x - v[m]->x); const int s = d > 0 ? 0 : 1; const u64 e = fold_mix(k[m] * 3 + k[n]) | 1; FoldEdge& q = fold_at(s_edges[e & (1 << 15) - 1], e, f, had);
        if (q.side >> s & 1) fold |= std::fabs(q.dx[s] - dx) + std::fabs(q.dy[s] - dy) < 3 + steep * .06f; q.side |= 1 << s; q.dx[s] = dx; q.dy[s] = dy; }
    return t.z = seen < 3 || !fold ? 0 : 2 + steep * .25f;
}
static float fold_same(const GpuVtx& a, const GpuVtx& b, const GpuVtx& c) {               // a layer that leaves no depth of its own (paint, light, shadow) on a triangle that was moved goes with it
    const u32 f = (u32)g_gs_frame + 1; const u64 w = fold_mix(corner_key(a) * 5 + corner_key(b) * 3 + corner_key(c)) | 1; for (const FoldKey& q : s_whole[w & (1 << 14) - 1]) if (q.key == w && q.frame == f) return q.z; return 0;
}
// MVP_PRIMDUMP=file (replays): every triangle as it comes: 8 numbers of its state, then x y z s t q li of its corners
static void prim_dump(const GpuState& st, const GpuVtx& a, const GpuVtx& b, const GpuVtx& c) {
    static FILE* f = std::getenv("MVP_PRIMDUMP") ? fopen(std::getenv("MVP_PRIMDUMP"), "wb") : nullptr; if (!f) return; const u32 h[8] = {(u32)st.kind | st.abe << 8 | st.zmsk << 16 | st.pad1 << 24, st.tex, (u32)st.tex_w << 16 | st.tex_h, st.test, st.alpha, st.fbmsk, (u32)st.wms | st.wmt << 8 | st.hsx << 16 | st.bil << 24, (u32)g_gs_frame}; static float was = 0; if (a.li != 0 && a.li != was) { was = a.li; const u32 q[8] = {~0u}; fwrite(q, 4, 8, f); fwrite(g_lights[((int)std::fabs(was) - 1) % GPU_LIGHTS], 4, GPU_LIGHT_ROWS * 4, f); fwrite(&was, 4, 1, f); } fwrite(h, 4, 8, f);
    for (const GpuVtx* v : {&a, &b, &c}) { const float d[7] = {v->x, v->y, v->z, v->s, v->t, v->q, v->li}; fwrite(d, 4, 7, f); }
}
static const bool s_prim_dump = std::getenv("MVP_PRIMDUMP") != nullptr;
static inline bool painted(const GpuState& st) { return (st.test >> 17 & 3) == 1; }      // the field: grass, dirt, lines and paint lie on each other in the order they are drawn, whatever their depth (moved nearer it covered the shadows on it)
// The pieces of the field only nearly meet: the console puts their corners on sixteenths of a dot. Drawn at four or eight times that size there were gaps between them, in every picture at another place, and what is behind the
// field shone through: sparks along the edge of the dirt, dotted lines in the grass and in what is painted on it. So each piece reaches a little further, and all that is on it runs on evenly.
static bool widen(const GpuState& st, const GpuVtx& a, const GpuVtx& b, const GpuVtx& c, GpuVtx* o) {
    if (st.kind != 2 || !painted(st) || st.zmsk || !(a.li < -.5f) || (st.abe && (st.alpha & 255) != 0x44)) return false; const GpuVtx* v[3] = {&a, &b, &c};
    const double A = ((double)b.x - a.x) * ((double)c.y - a.y) - ((double)b.y - a.y) * ((double)c.x - a.x), D = .14; if (!(std::fabs(A) > 1)) return false; double nx[3], ny[3];
    for (int i = 0; i < 3; i++) { const double ex = (double)v[(i + 1) % 3]->x - v[i]->x, ey = (double)v[(i + 1) % 3]->y - v[i]->y, l = std::sqrt(ex * ex + ey * ey) * (A > 0 ? 1 : -1); if (std::fabs(l) < .05) return false; nx[i] = ey / l; ny[i] = -ex / l; }
    for (int i = 0; i < 3; i++) {
        const int p = (i + 2) % 3; const double det = nx[p] * ny[i] - nx[i] * ny[p]; double x = (nx[p] + nx[i]) * D, y = (ny[p] + ny[i]) * D; if (std::fabs(det) > .35) { x = D * (ny[i] - ny[p]) / det; y = D * (nx[p] - nx[i]) / det; } x += v[i]->x; y += v[i]->y;
        const double w1 = ((x - a.x) * ((double)c.y - a.y) - (y - a.y) * ((double)c.x - a.x)) / A, w2 = (((double)b.x - a.x) * (y - a.y) - ((double)b.y - a.y) * (x - a.x)) / A, w0 = 1 - w1 - w2; o[i] = *v[i]; float* q = &o[i].x; const float *f = &a.x, *g = &b.x, *h = &c.x;
        for (int k = 2; k < 13; k++) { q[k] = (float)(f[k] * w0 + g[k] * w1 + h[k] * w2); if (k < 7 || k == 12) q[k] = std::clamp(q[k], std::min(f[k], std::min(g[k], h[k])), std::max(f[k], std::max(g[k], h[k]))); } o[i].x = (float)x; o[i].y = (float)y; if (!(o[i].q * v[i]->q > 0) && v[i]->q != 0) return false;
    }
    return true;
}
static inline bool depth_counts(const GpuState& st) { return (st.test & (1 << 16)) && ((st.test >> 17 & 3) >= 2 || !st.zmsk); }
void gpu_tri(const GpuState& st, const GpuVtx& a0, const GpuVtx& b0, const GpuVtx& c0) {
    if (!s_more || st.pad1 == CROWD_MAT) { const GpuVtx v[3] = {a0, b0, c0}; gpu_prim(st, v, 3); return; } if (s_prim_dump) prim_dump(st, a0, b0, c0);
    const GpuVtx *pa = &a0, *pb = &b0, *pc = &c0; GpuVtx fa, fb;
    if (depth_counts(st)) { if (!st.iip) { fa = a0; fb = b0; for (GpuVtx* q : {&fa, &fb}) q->r = c0.r, q->g = c0.g, q->b = c0.b, q->a = c0.a; pa = &fa; pb = &fb; } in_order(pa, pb, pc); if (const float z = painted(st) ? 0 : st.zmsk ? fold_same(*pa, *pb, *pc) : fold_shift(*pa, *pb, *pc); z > 0) { const GpuVtx ta = *pa, tb = *pb, tc = *pc; static thread_local GpuVtx n[3]; n[0] = ta; n[1] = tb; n[2] = tc; for (GpuVtx& q : n) q.z += z; pa = n; pb = n + 1; pc = n + 2; } }
    GpuVtx more[3]; if (widen(st, *pa, *pb, *pc, more)) { pa = more; pb = more + 1; pc = more + 2; }
    const GpuVtx &a = *pa, &b = *pb, &c = *pc;
    s_stat_prims++;
    const float SX = (float)s_scale_x, S = (float)s_scale, W = (float)s_w, H = (float)s_h;
    float* d = s_verts.add(3 * GPU_VTX_FLOATS); d = put_vtx(d, a, SX, S, W, H); d = put_vtx(d, b, SX, S, W, H); put_vtx(d, c, SX, S, W, H);
    s_batches.back().count += 3;
    if (s_verts.size() > (size_t)GPU_VTX_FLOATS * 400000) gpu_flush();
}
void gpu_prim(const GpuState& asked, const GpuVtx* v, int nv) {
    static GpuState soft; s_more = false;
    if (!s_be || !s_has_target) return; if (s_prim_dump) prim_dump(asked, v[0], v[nv > 1], v[nv - 1]);
    GpuVtx row[6]; float place[4]; const bool crowd = asked.pad1 == CROWD_MAT && asked.kind == 2 && nv == 3;      // people in the stands: a whole row at once, or nothing if this was its other half
    if (crowd) { const int n = crowd_piece(v, row, place); if (!n) return; if (n < 0) { GpuState plain = asked; plain.pad1 = 0; gpu_prim(plain, v, nv); return; } v = row; nv = n; soft = asked; soft.abe = 1; soft.alpha = 0x44; soft.colclamp = 1; soft.test &= ~1u; }      // (blended by how much of the dot they cover: crowd_sort)
    const GpuState& st = crowd ? soft : asked;
    s_stat_prims++;
    int mode = st.kind == 0 ? 0 : st.kind == 1 ? 1 : 2;
    const bool fetch = s_be->exact_fetch();
    int copy = fetch ? 0 : needs_copy(st);
    if (!fetch && !copy && st.abe && !s_be->dual_source()) copy = 2;
    int date = (st.test & (1 << 14)) ? (fetch ? 1 : date_mode(st, v, nv)) : 0;
    const bool date_single = (st.test & (1 << 14)) && date == 0;         // unknown: its own batch
    if (date_single) date = 2;
    u32 first = (u32)(s_verts.size() / GPU_VTX_FLOATS);
    if (st.kind == 3) {                                       // sprite -> two triangles, attributes of the 2nd vertex
        const GpuVtx& a = v[0]; const GpuVtx& b = v[1];
        const float xs[2] = {a.x, b.x}, ys[2] = {a.y, b.y}, ss[2] = {a.s, b.s}, ts[2] = {a.t, b.t}, us[2] = {a.u, b.u}, vs[2] = {a.v, b.v};
        static const int ci[6][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 0}, {1, 1}, {0, 1}};
        float cl[4] = {1, 1, 0, 0};
        if (st.tme && s_scale > 1 && s_sprite_clamp) {
            float lo, hi;
            if (st.fst) {
                if (sprite_tex_range(a.x, b.x, a.u, b.u, (float)st.hsx, lo, hi)) { cl[0] = lo; cl[2] = hi; }
                if (sprite_tex_range(a.y, b.y, a.v, b.v, (float)st.hsy, lo, hi)) { cl[1] = lo; cl[3] = hi; }
            } else if (b.q != 0) {
                const float kw = (float)st.tex_w / b.q, kh = (float)st.tex_h / b.q;
                if (sprite_tex_range(a.x, b.x, a.s * kw, b.s * kw, (float)st.hsx, lo, hi)) { cl[0] = lo; cl[2] = hi; }
                if (sprite_tex_range(a.y, b.y, a.t * kh, b.t * kh, (float)st.hsy, lo, hi)) { cl[1] = lo; cl[3] = hi; }
            }
        }
        for (auto& c : ci) push_vtx(xs[c[0]], ys[c[1]], ss[c[0]], ts[c[1]], us[c[0]], vs[c[1]], b, b.z, b.f, cl);
    } else if (crowd) for (int i = 0; i < nv; i++) push_vtx(v[i].x, v[i].y, v[i].s, v[i].t, v[i].u, v[i].v, v[i], v[i].z, v[i].f, place);
    else {
        GpuVtx o[3]; if (nv == 3 && st.kind == 2 && depth_counts(st)) { const GpuVtx *a = v, *b = v + 1, *c = v + 2; in_order(a, b, c); o[0] = *a; o[1] = *b; o[2] = *c; if (!st.iip) for (GpuVtx& q : o) q.r = v[2].r, q.g = v[2].g, q.b = v[2].b, q.a = v[2].a; if (const float z = painted(st) ? 0 : st.zmsk ? fold_same(o[0], o[1], o[2]) : fold_shift(o[0], o[1], o[2]); z > 0) for (GpuVtx& q : o) q.z += z; v = o; }
        GpuVtx more[3]; if (nv == 3 && widen(st, v[0], v[1], v[2], more)) v = more;
        for (int i = 0; i < nv; i++) push_vtx(v[i].x, v[i].y, v[i].s, v[i].t, v[i].u, v[i].v, v[i], v[i].z, v[i].f);
    }
    u32 count = (u32)(s_verts.size() / GPU_VTX_FLOATS) - first;
    int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
    if (copy || (date && !fetch)) {
        float x0 = v[0].x, x1 = v[0].x, y0 = v[0].y, y1 = v[0].y;
        for (int i = 1; i < nv; i++) { x0 = std::min(x0, v[i].x); x1 = std::max(x1, v[i].x); y0 = std::min(y0, v[i].y); y1 = std::max(y1, v[i].y); }
        x0 = std::max(x0, (float)st.sx0); y0 = std::max(y0, (float)st.sy0); x1 = std::min(x1, (float)st.sx1 + 1); y1 = std::min(y1, (float)st.sy1 + 1);
        bx0 = std::max(0, (int)(x0 * s_scale_x) - 1); by0 = std::max(0, (int)(y0 * s_scale) - 1);
        bx1 = std::min(s_w, (int)(x1 * s_scale_x) + 2); by1 = std::min(s_h, (int)(y1 * s_scale) + 2);
    }
    if (copy != 2 && !date_single && !s_batches.empty()) {
        GpuBatch& b = s_batches.back();
        if (b.copy == copy && b.date == date && b.mode == mode && b.first + b.count == first && std::memcmp(&b.st, &st, sizeof st) == 0) {
            b.count += count;
            if (copy || date) { b.bx0 = std::min(b.bx0, bx0); b.by0 = std::min(b.by0, by0); b.bx1 = std::max(b.bx1, bx1); b.by1 = std::max(b.by1, by1); }
            s_more = st.kind == 2 && !copy && !date;
            return;
        }
    }
    GpuBatch b; b.st = st; b.mode = mode; b.first = first; b.count = count; b.copy = copy; b.date = date;
    b.bx0 = bx0; b.by0 = by0; b.bx1 = bx1; b.by1 = by1;
    s_batches.push_back(b);
    s_more = st.kind == 2 && !copy && !date;
    if (s_verts.size() > (size_t)GPU_VTX_FLOATS * 400000) gpu_flush();
}

// ---- the bloom buffer
static std::vector<float> s_aux_verts; static GpuBatch s_aux_batch; static int s_aux_w = 0, s_aux_h = 0; static unsigned s_aux_src = 0;
static void aux_flush() {
    if (s_aux_verts.empty()) return;
    s_be->aux_execute(s_aux_verts.data(), s_aux_verts.size() / GPU_VTX_FLOATS, s_aux_batch); s_aux_verts.clear();
}
bool gpu_aux_begin(const u32* init, int w, int h) {
    if (!s_be || !s_has_target) return false;
    gpu_flush(); s_aux_verts.clear(); s_aux_w = w; s_aux_h = h; s_aux_src = 0;      // (queued batches may use the old contents)
    return s_be->aux_target(init, w, h);
}
bool gpu_aux_prim(GpuState st, const GpuVtx* v, int nv, bool new_picture) {
    if (new_picture || !s_aux_src) { aux_flush(); gpu_flush(); s_aux_src = s_be->aux_snapshot(); if (!s_aux_src) return false; }
    st.tex = s_aux_src;
    if (!s_aux_verts.empty() && std::memcmp(&s_aux_batch.st, &st, sizeof st)) aux_flush();
    if (s_aux_verts.empty()) { std::memset(&s_aux_batch, 0, sizeof s_aux_batch); s_aux_batch.st = st; s_aux_batch.mode = 2; }
    auto push = [&](float x, float y, float s, float t, float u, float vv, const GpuVtx& a) {
        const float d[GPU_VTX_FLOATS] = {(x + 0.5f) * 2.0f / s_aux_w - 1.0f, (y + 0.5f) * 2.0f / s_aux_h - 1.0f, a.z, a.r, a.g, a.b, a.a, s, t, a.q, u, vv, a.f, 1, 1, 0, 0};
        s_aux_verts.insert(s_aux_verts.end(), d, d + GPU_VTX_FLOATS); s_aux_batch.count++;
    };
    if (st.kind == 3) {
        const GpuVtx &a = v[0], &b = v[1]; static const int ci[6][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 0}, {1, 1}, {0, 1}};
        for (auto& c : ci) push(c[0] ? b.x : a.x, c[1] ? b.y : a.y, c[0] ? b.s : a.s, c[1] ? b.t : a.t, c[0] ? b.u : a.u, c[1] ? b.v : a.v, b);
    } else for (int i = 0; i < nv; i++) push(v[i].x, v[i].y, v[i].s, v[i].t, v[i].u, v[i].v, v[i]);
    return true;
}
unsigned gpu_aux_texture() { if (!s_be) return 0; aux_flush(); return s_be->aux_tex(); }
bool gpu_aux_read(std::vector<u32>& out) { if (!s_be) return false; gpu_flush(); aux_flush(); ProfScope ps(s_t_read); s_n_read++; return s_be->aux_read(out); }

// ---------------------------------------------------------------- OpenGL backend
#ifdef MVP_SDL
#include "gl_funcs.h"
using namespace gl;

static const char* kGsVS = R"(#version 330 core
layout(location = 0) in vec3 a_pos; layout(location = 1) in vec4 a_col; layout(location = 2) in vec3 a_stq;
layout(location = 3) in vec2 a_uv; layout(location = 4) in float a_fog; layout(location = 5) in vec4 a_clamp; layout(location = 6) in vec4 a_nrm;
noperspective out vec3 v_nrm; flat out float v_li;
noperspective out vec4 v_col; flat out vec4 v_fcol; noperspective out vec3 v_stq; noperspective out vec2 v_uv;
noperspective out float v_fog; noperspective out float v_z; flat out vec4 v_clamp;
void main() {
    gl_Position = vec4(a_pos.xy, 0.0, 1.0);
    v_col = a_col; v_fcol = a_col; v_stq = a_stq; v_uv = a_uv; v_fog = a_fog; v_z = a_pos.z; v_clamp = a_clamp; v_nrm = a_nrm.xyz; v_li = a_nrm.w;
})";

// Rounder men: every triangle of a man who is near becomes nine, bent the way his normals say (Phong tessellation), so shoulders, caps and arms lose their corners. The corners themselves stay
// where they are, and two triangles that share an edge bend it the same way.
static const char* kRoundGS = R"(#version 330 core
layout(triangles) in; layout(triangle_strip, max_vertices = 15) out;
noperspective in vec3 g_nrm[]; flat in float g_li[]; noperspective in vec4 g_col[]; flat in vec4 g_fcol[]; noperspective in vec3 g_stq[]; noperspective in vec2 g_uv[]; noperspective in float g_fog[]; noperspective in float g_z[]; flat in vec4 g_clamp[];
noperspective out vec3 v_nrm; flat out float v_li; noperspective out vec4 v_col; flat out vec4 v_fcol; noperspective out vec3 v_stq; noperspective out vec2 v_uv; noperspective out float v_fog; noperspective out float v_z; flat out vec4 v_clamp;
uniform sampler2D u_lights; uniform vec4 u_scr; uniform float u_round; uniform vec4 u_men[16]; uniform int u_mat; float back = 1.0, much = 0.0; bvec3 rim = bvec3(false);
vec4 row(int k) { return texelFetch(u_lights, ivec2(k, int(abs(g_li[2])) % 2048 - 1), 0); }
vec3 P[3], N[3]; mat4 M; float iq[3]; bool st;
void flats() { v_li = g_li[2]; v_fcol = g_fcol[2]; v_clamp = g_clamp[2]; }
void corner(int i) { gl_Position = gl_in[i].gl_Position; v_nrm = g_nrm[i]; v_col = g_col[i]; v_stq = g_stq[i]; v_uv = g_uv[i]; v_fog = g_fog[i]; v_z = g_z[i] * back; flats(); EmitVertex(); }
void at(int a, int b, int c) {                            // of three parts: how many belong to each corner
    if (a == 3) { corner(0); return; } if (b == 3) { corner(1); return; } if (c == 3) { corner(2); return; }
    vec3 w = vec3(a, b, c) / 3.0, p = P[0] * w.x + P[1] * w.y + P[2] * w.z, d = N[0] * (w.x * dot(P[0] - p, N[0])) + N[1] * (w.y * dot(P[1] - p, N[1])) + N[2] * (w.z * dot(P[2] - p, N[2]));
    if ((c == 0 && rim.x && rim.y) || (a == 0 && rim.y && rim.z) || (b == 0 && rim.x && rim.z)) d = vec3(0.0);      // (where the crown of a cap meets the brim)
    vec4 q = M * vec4(p + d * much, 1.0); vec3 s = q.xyz / q.w; gl_Position = vec4((s.xy * u_scr.xy + .5) * 2.0 / u_scr.zw - 1.0, 0.0, 1.0);
    v_nrm = g_nrm[0] * w.x + g_nrm[1] * w.y + g_nrm[2] * w.z; v_col = g_col[0] * w.x + g_col[1] * w.y + g_col[2] * w.z; v_uv = g_uv[0] * w.x + g_uv[1] * w.y + g_uv[2] * w.z; v_fog = g_fog[0] * w.x + g_fog[1] * w.y + g_fog[2] * w.z;
    float k = 1.0 / (iq[0] * w.x + iq[1] * w.y + iq[2] * w.z); v_stq = vec3((g_stq[0].xy * (iq[0] * w.x) + g_stq[1].xy * (iq[1] * w.y) + g_stq[2].xy * (iq[2] * w.z)) * k, k); v_z = s.z * back; flats(); EmitVertex();
}
void main() {
    bool near = g_li[0] > 2047.5 && u_round > 0.0; vec2 a = gl_in[1].gl_Position.xy - gl_in[0].gl_Position.xy, b = gl_in[2].gl_Position.xy - gl_in[0].gl_Position.xy;
    if (near && min(g_stq[0].z, min(g_stq[1].z, g_stq[2].z)) <= 0.0) near = false;
    vec3 low = vec3(g_stq[0].y / g_stq[0].z, g_stq[1].y / g_stq[1].z, g_stq[2].y / g_stq[2].z); bool brim = near && u_mat == 3 && min(low.x, min(low.y, low.z)) > .72; if (near && u_mat == 3) rim = greaterThan(low, vec3(.70));
    if (!near) { corner(0); corner(1); corner(2); EndPrimitive(); return; } much = u_round * u_men[int(g_li[0]) / 2048 - 1].w;
    mat4 B = mat4(row(11), row(12), row(13), row(14)); M = transpose(mat4(row(15), row(16), row(17), row(18)));
    for (int i = 0; i < 3; i++) { vec4 q = B * vec4(((gl_in[i].gl_Position.xy + 1.0) * .5 * u_scr.zw - .5) / u_scr.xy, g_z[i], 1.0); P[i] = q.xyz / q.w; float l = length(g_nrm[i]); N[i] = l > 0.0 ? g_nrm[i] / l : vec3(0.0); iq[i] = 1.0 / g_stq[i].z; }
    if (brim) { vec4 e = row(13); vec3 c = (P[0] + P[1] + P[2]) / 3.0, n = N[0] + N[1] + N[2]; if (dot(n, e.xyz / e.w - c) < 0.0) back = .994; corner(0); corner(1); corner(2); EndPrimitive(); return; }      // a cap's brim is two sheets with nothing between them: they stay flat, and the one that looks away stays behind the other
    for (int r = 0; r < 3; r++) { for (int j = 0; j <= r; j++) { at(2 - r, r + 1 - j, j); at(3 - r, r - j, j); } at(2 - r, 0, r + 1); EndPrimitive(); }
}
)";

// the time of day in the ballpark: 0 day, 1 evening, 2 night
std::atomic<int> g_hour_game{0};                         // for "Mixed": this game's
std::atomic<bool> g_day_set{false};                      // this game's time and weather were chosen on the page with the ballparks, or belong to a dynasty: they count, not the settings
std::atomic<float> g_day_run{-1};                        // how far the game is: halves of innings and outs since the first pitch (broadcast_ee.cpp), -1: no game
static int hour_first() { static const char* const f = std::getenv("MVP_HOUR"); return f ? std::atoi(f) : !g_day_set && g_settings.hour < 3 ? g_settings.hour : g_hour_game.load(); }
// The day goes on while they play: a game that begins in the afternoon sees the sun go down in the middle innings and ends under the lights, one that begins in the evening ends at night. 0 day .. 1 evening .. 2 night
float light_late() {
    static const char* const t = std::getenv("MVP_LATE"); if (t) return std::clamp((float)std::atof(t), 0.f, 2.f); extern u64 g_gs_frame; bool gs_unseen(); static float now = 0; static u64 at = (u64)-1000; static int first = -1; const int h = hour_first(); const float x = g_day_run; float want = (float)h;
    if (g_settings.time_passes && x >= 0) want = h == 0 ? std::clamp((x - 5) / 10, 0.f, 1.3f) : h == 1 ? 1 + std::clamp((x - 1) / 9, 0.f, 1.f) : 2.f;
    if (at == g_gs_frame) return now; const bool jump = h != first || g_gs_frame - at > 120 || x < 0 || want < now - .2f; first = h; at = g_gs_frame; if (jump || (gs_unseen() && std::fabs(want - now) < .4f)) now = want; else now += std::clamp(want - now, -.0004f, .0004f); return now;
}
int light_hour() { const float l = light_late(); return l < .55f ? 0 : l < 1.6f ? 1 : 2; }
float light_wet() { const float x = g_day_run; return !g_settings.time_passes || x < 0 ? .9f : std::clamp(.5f + x * .09f, .5f, 1.f); }
std::atomic<int> g_sky_game{0};                          // the weather, likewise: 0 clear, 1 overcast, 2 fog, 3 rain
int light_sky() { static const char* const f = std::getenv("MVP_SKY"); return f ? std::atoi(f) : !g_day_set && g_settings.weather < 4 ? g_settings.weather : g_sky_game.load(); }
static int gentle_level() {
    if (const char* e = std::getenv("MVP_GENTLE")) return std::clamp(std::atoi(e), 0, 2); const char* const v = (const char*)glGetString(0x1F00 /*VENDOR*/), * const r = (const char*)glGetString(GL_RENDERER), * const d = (const char*)glGetString(GL_VERSION); int level = 0; (void)v;
#ifdef _WIN32
    if ((v && (std::strstr(v, "ATI") || std::strstr(v, "AMD") || std::strstr(v, "Advanced Micro"))) || (r && (std::strstr(r, "Radeon") || std::strstr(r, "AMD")))) level = 1;
#elif defined(__APPLE__)
    level = 1;                                              // (Apple's OpenGL has such shaders only as an imitation on top of Metal)
#endif
    if (FILE* f = std::fopen(GENTLE, "r")) { int n = 0; char l[400] = {}; const bool got = std::fscanf(f, "%d\n", &n) == 1 && std::fgets(l, sizeof l, f); std::fclose(f); const std::string card = std::string(r ? r : "") + " | " + (d ? d : "") + " | " MVP_VERSION "\n"; if (got && card == l) level = std::max(level, std::clamp(n, 0, 2)); else std::remove(GENTLE); }      // (another card or another driver: from the beginning)
    return level;
}
// the plain way for the shadows: one player's square after the other
static const char* kShadeOneVS = R"(#version 330 core
layout(location = 0) in vec3 a_p; uniform vec4 u_one; uniform vec3 u_sl, u_sx, u_sy; uniform vec2 u_sb;
void main() { vec3 q = a_p - u_one.xyz; gl_Position = vec4(dot(q, u_sx) / u_sb.x, dot(q, u_sy) / u_sb.x, clamp(-dot(q, u_sl) / u_sb.y, -1.0, 1.0), 1.0); })";
static const char* kShadeVS = R"(#version 330 core
layout(location = 0) in vec3 a_p; uniform vec4 u_men[16]; uniform vec3 u_sl, u_sx, u_sy; uniform vec2 u_sb; out float gl_ClipDistance[4];
void main() { vec4 m = u_men[gl_InstanceID]; vec3 q = a_p - m.xyz; vec2 a = vec2(dot(q, u_sx), dot(q, u_sy)) / u_sb.x; vec2 c = (vec2(gl_InstanceID % 4, gl_InstanceID / 4) + a * .5 + .5) / 4.0 * 2.0 - 1.0; gl_Position = vec4(c, clamp(-dot(q, u_sl) / u_sb.y, -1.0, 1.0), 1.0);
    gl_ClipDistance[0] = 1.0 - a.x; gl_ClipDistance[1] = 1.0 + a.x; gl_ClipDistance[2] = 1.0 - a.y; gl_ClipDistance[3] = 1.0 + a.y; })";
static const char* kShadeFS = "#version 330 core\nvoid main() {}";
static const char* kGsFS = R"(#version 330 core
uniform sampler2D u_tex; uniform sampler2D u_dst;
uniform int u_tme, u_fst, u_iip, u_fge, u_tfx, u_tcc, u_bil;
uniform ivec2 u_tsize; uniform ivec2 u_wrap; uniform ivec4 u_region; uniform vec2 u_hs; uniform int u_hw; uniform int u_mat; uniform int u_lied; uniform sampler2D u_lie;
uniform int u_atst, u_aref, u_apass;
uniform vec3 u_fogcol; uniform int u_fba;
uniform ivec4 u_blend; uniform int u_fix; uniform int u_bmode; uniform int u_date; uniform int u_colclamp;
uniform float u_zmax; uniform int u_no, u_new;
noperspective in vec4 v_col; flat in vec4 v_fcol; noperspective in vec3 v_stq; noperspective in vec2 v_uv;
noperspective in float v_fog; noperspective in float v_z; flat in vec4 v_clamp;
noperspective in vec3 v_nrm; flat in float v_li; uniform sampler2D u_lights; uniform vec4 u_scr; uniform int u_look, u_hour_, u_sky; uniform float u_clock; uniform vec4 u_day;      // u_day: how far it is on the way from this hour to the next, clouds in front of the sun, how wet the park is
int u_hour = 0; vec2 g_at = vec2(0.0); const float u_bump = 9.0;
layout(location = 0, index = 0) out vec4 o0;
layout(location = 0, index = 1) out vec4 o1;

int wrapc(int c, int size, int mode, int mn, int mx) {
    if (mode == 0) return c - int(floor(float(c) / float(size))) * size;      // (a mod's picture can be 3840 wide: no power of two)
    if (mode == 1) return clamp(c, 0, size - 1);
    if (mode == 2) return c < mn ? mn : (c > mx ? mx : c);
    return (c & mn) | mx;
}
ivec4 fetch(int u, int v) {
    u = wrapc(u, u_tsize.x, u_wrap.x, u_region.x, u_region.y);
    v = wrapc(v, u_tsize.y, u_wrap.y, u_region.z, u_region.w);
    if (u < 0 || v < 0 || u >= u_tsize.x || v >= u_tsize.y) return ivec4(0);
    return ivec4(texelFetch(u_tex, ivec2(u, v), 0) * 255.0 + 0.5);
}
ivec4 lerpc(ivec4 a, ivec4 b, int f) { return a + (((b - a) * f) >> 8); }
vec4 lrow(int k) { return texelFetch(u_lights, ivec2(k, int(abs(v_li)) % 2048 - 1), 0); }
uniform sampler2DShadow u_shade; uniform vec4 u_men[16]; uniform vec3 u_sl, u_sx, u_sy; uniform vec2 u_sb; uniform int u_soft, u_field;            // u_sb: how far a square reaches, across and in depth
float shaded(vec3 p, vec3 n) {                            // 1 in the light, 0 in somebody's shadow
    int m = int(v_li) / 2048 - 1; if (m < 0) return 1.0; vec3 q = p + n * .55 + u_sl * .25 - u_men[m].xyz; vec2 a = vec2(dot(q, u_sx), dot(q, u_sy)) / u_sb.x; if (max(abs(a.x), abs(a.y)) > .97) return 1.0;
    vec2 at = (vec2(m % 4, m / 4) + a * .5 + .5) / 4.0; float z = .5 - dot(q, u_sl) / u_sb.y * .5, s = 0.0, t = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715)))) * 6.2831853, R = .95 / u_sb.x * .125;
    for (int i = 0; i < u_soft; i++) { float k = sqrt((float(i) + .5) / float(u_soft)) * R, w = t + float(i) * 2.3999632; s += texture(u_shade, vec3(at + vec2(cos(w), sin(w)) * k, z)); } return mix(1.0, s / float(u_soft), u_men[m].w);
}
vec3 around(vec3 n) {                                     // what the console works out for the corners
    return (lrow(0).rgb + lrow(1).rgb * n.x * n.x + lrow(2).rgb * n.y * n.y + lrow(3).rgb * n.z * n.z + lrow(4).rgb * n.x * n.y + lrow(5).rgb * n.x * n.z + lrow(6).rgb * n.y * n.z + lrow(7).rgb * n.x + lrow(8).rgb * n.y + lrow(9).rgb * n.z) * lrow(10).rgb;
}
vec3 place() { vec4 s = vec4((gl_FragCoord.xy - 0.5) / u_scr.xy, v_z, 1.0); vec4 p = lrow(11) * s.x + lrow(12) * s.y + lrow(13) * s.z + lrow(14); return p.xyz / p.w; }      // where in the ballpark
// The players' light: the game's own one around him gives the colours and where the sun or the lamps are; from it a key light with a real edge between light and shade, cool light from
// the sky and warm from the ground, folds and seams that stand out (from the picture's own light and dark), and the shine of skin, cloth, leather and lacquer. t: the picture, 0..1
// The weather. u_sky: 0 clear, 1 overcast, 2 fog, 3 rain. The air between here and there takes its part
bool on_top() { return u_bmode != 0 && u_blend.y == 2 && u_blend.w == 1; }      // this one is added to what is there already (the field's second layer): then it brings none of the air's own light with it
vec3 haze_color() { return on_top() ? vec3(0.0) : u_hour == 2 ? vec3(.125, .137, .168) : u_hour == 1 ? vec3(.66, .52, .47) : u_sky == 3 ? vec3(.56, .59, .62) : vec3(.72, .75, .78); }
vec3 air(vec3 c, float d) { if (u_sky < 2) return c; float a = 1.0 - exp(-pow(d / (u_sky == 2 ? 5600.0 : 9500.0), 1.35)); return mix(c, haze_color(), a * (u_sky == 2 ? .94 : .80)); }
vec2 knit(vec2 q) { q.y += abs(fract(q.x) - .5) * 1.1; vec2 a = q * 6.2831853; return vec2(.5 - .5 * cos(a.x), .5 + .5 * cos(a.y)); }       // rows of small loops, as a jersey is knitted
float hash2(vec2 p) { vec3 q = fract(vec3(p.xyx) * .1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
float noise(vec2 p) { vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f); return mix(mix(hash2(i), hash2(i + vec2(1.0, 0.0)), f.x), mix(hash2(i + vec2(0.0, 1.0)), hash2(i + vec2(1.0, 1.0)), f.x), f.y); }
float skin_(vec3 t, out float sat) {
    float mx0 = max(t.r, max(t.g, t.b)), mn0 = min(t.r, min(t.g, t.b)); sat = mx0 > 0.0 ? (mx0 - mn0) / mx0 : 0.0;
    return smoothstep(.18, .32, sat) * (1.0 - smoothstep(.68, .80, sat)) * step(t.b, t.g) * step(t.g, t.r) * smoothstep(.12, .25, mx0) * smoothstep(.02, .10, (t.r - t.g) / max(mx0, .01)) * (1.0 - smoothstep(.45, .6, (t.r - t.g) / max(mx0, .01)));
}
// what is around a shiny thing, seen in it: the sky above, the bright edge of it, the field below; at night the towers
vec3 seen_in(vec3 r) {
    vec3 up = u_hour == 2 ? vec3(.05, .06, .09) : u_hour == 1 ? vec3(.52, .46, .58) : u_sky > 0 ? vec3(.74, .77, .81) : vec3(.46, .64, .92), edge = u_hour == 2 ? vec3(.30, .31, .33) : u_hour == 1 ? vec3(1.10, .74, .50) : vec3(1.0, 1.0, .98), low = u_hour == 2 ? vec3(.16, .20, .11) : u_hour == 1 ? vec3(.24, .22, .13) : vec3(.27, .33, .16);
    return r.y > 0.0 ? mix(edge, up, smoothstep(0.0, .55, r.y)) : mix(edge * .45, low, smoothstep(0.0, -.22, r.y));
}
vec3 man_light(vec3 t, vec2 uv) {
    vec2 ts = vec2(u_tsize) / u_hs; float sat, skin = skin_(t, sat); const vec3 W = vec3(.299, .587, .114); float hh = dot(t, W);
    int mt = on_top() ? 0 : u_mat; bool leg = mt == 2 || mt == 10 || mt == 11, sock = (mt == 10 && uv.y > .615) || (mt == 11 && uv.y > .87), cloth = mt == 1 || (leg && !sock), cap = mt == 3, hard = mt == 4 || mt == 5, letters = !on_top() && mt == 0 && ts.x <= 256.0 && ts.y <= 64.0 && u_hs.x > 1.5, sheet = u_hs.x > 3.5;
    float raw_ = float(u_new & 15) / 15.0, fine_ = sheet ? 1.0 - raw_ : 0.0; bool guess = (u_new & 16) != 0;      // raw_: the finer picture has only just come, everything of it grows out of the small one. guess: it was made from the small one, its edges are no seams
    if (mt == 8) skin = ts.y > 200.0 ? max(skin, .7 * smoothstep(.10, .20, hh)) : max(skin, .7); else if (mt > 0) skin = 0.0;
    vec3 n = normalize(v_nrm), p = place(), v = normalize(lrow(13).xyz / lrow(13).w - p);
    vec3 dx = dFdx(p), dy = dFdy(p); float nv0 = dot(n, v); if (nv0 < 0.0) n = normalize(n - v * nv0 * 1.02);
    float k = u_look == 1 ? .75 : 1.0;
    float weave = 0.0, wet_ = .5;
    if (u_tme != 0) {                                     // folds: how light and dark run in a softened picture, across two of its own dots
        vec2 du = dFdx(uv), dv = dFdy(uv); float det = du.x * dv.y - dv.x * du.y; vec2 dot1 = u_hs / vec2(u_tsize), px = 2.2 * dot1;
        if (abs(det) > 1e-14) {
            vec3 pu = (dx * dv.y - dy * du.y) / det, pv = (dy * du.x - dx * dv.x) / det;                       // the way across the picture, in the ballpark
            vec3 T = pu / max(dot(pu, pu), 1e-9), B = pv / max(dot(pv, pv), 1e-9), tu = normalize(T), tv = normalize(B); float inch = max(length(dx), length(dy)), dot_ = .5 * (length(pu) / ts.x + length(pv) / ts.y);
            vec2 size = leg || sock ? vec2(45.0, 48.0) : cap ? vec2(14.5, 8.9) : mt == 6 ? ts * vec2(.70, .20) : ts.x > 200.0 ? vec2(46.0, 48.0) : ts.x > 100.0 ? vec2(19.5, 25.0) : vec2(21.0, 28.0); if (cloth || sock || cap) dot_ = .5 * (size.x / ts.x + size.y / ts.y);      // how many inches the piece is wide and high: the same for all of it (worked out for every triangle, each had threads of its own size, and another one from picture to picture)
            if (u_hw != 0 && skin < .5 && mt != 9) {
                bool lied = u_lied != 0 && (cloth || sock); if (lied) {      // the cloth's own folds (nothing of what is printed on it)
                    vec2 q = vec2(texture(u_lie, uv + vec2(px.x, 0.0), 1.0).r - texture(u_lie, uv - vec2(px.x, 0.0), 1.0).r, texture(u_lie, uv + vec2(0.0, px.y), 1.0).r - texture(u_lie, uv - vec2(0.0, px.y), 1.0).r) * 2.4, g = q / (2.0 * px) * u_bump * k * .055;
                    vec3 t3 = T * g.x + B * g.y; t3 -= n * dot(t3, n); float m = length(t3); t3 *= min(1.0, .35 / max(m, 1e-6)); n = normalize(n - t3);
                    float near_ = 1.0 - smoothstep(dot_ * .35, dot_ * 1.1, inch); if (near_ > 0.0) { vec2 e = .30 * dot1; float c = textureLod(u_lie, uv, 0.0).r; vec2 f = vec2(textureLod(u_lie, uv + vec2(e.x, 0.0), 0.0).r, textureLod(u_lie, uv + vec2(0.0, e.y), 0.0).r) - c; f /= max(c, .10); f *= near_ * u_bump * k * (sock ? 3.2 : .55); vec3 t4 = tu * f.x + tv * f.y; n = normalize(n - t4 * min(1.0, .5 / max(length(t4), 1e-6))); }
                } else {
                vec2 q = vec2(dot(texture(u_tex, uv + vec2(px.x, 0.0), 1.5).rgb - texture(u_tex, uv - vec2(px.x, 0.0), 1.5).rgb, W), dot(texture(u_tex, uv + vec2(0.0, px.y), 1.5).rgb - texture(u_tex, uv - vec2(0.0, px.y), 1.5).rgb, W)), g = q / (2.0 * px);
                g *= u_bump * k * (hard ? .014 : .055) * (1.0 - smoothstep(.05, .13, length(q))) * (1.0 - smoothstep(.10, .25, sat) * (mt == 0 ? .8 : .45)); vec3 t3 = T * g.x + B * g.y; t3 -= n * dot(t3, n); float m = length(t3); t3 *= min(1.0, .35 / max(m, 1e-6)); n = normalize(n - t3);      // (letters, stripes and logos are print: flat)
                float near_ = (1.0 - smoothstep(dot_ * .35, dot_ * 1.1, inch)) * fine_;
                if (sheet && !hard && near_ > 0.0) {      // seams, buttons, stitches and ribs, which the finer picture has
                    vec2 e = (guess ? 1.1 : .30) * dot1; float lod = guess ? 2.3 : 0.0, c = dot(textureLod(u_tex, uv, lod).rgb, W); vec2 f = vec2(dot(textureLod(u_tex, uv + vec2(e.x, 0.0), lod).rgb, W), dot(textureLod(u_tex, uv + vec2(0.0, e.y), lod).rgb, W)) - c; f /= max(c, .10); f *= (1.0 - smoothstep(.12, .30, abs(f))) * near_ * u_bump * k * (sock ? 3.2 : cap ? .40 : guess ? .28 : .55); vec3 t4 = tu * f.x + tv * f.y; n = normalize(n - t4 * min(1.0, .5 / max(length(t4), 1e-6)));
                }
                }
            }
            if (letters || cap) { vec2 q = cap ? uv * size / .12 : uv * ts * .18 / .11; float w = q.x + q.y, fd = 1.0 - smoothstep(.17, .42, length(vec2(dFdx(w), dFdy(w)))); weave = sin(w * 6.2831853) * .15 * fd; if (cap) { n = normalize(n - (tu + tv) * cos(w * 6.2831853) * .16 * fd); weave *= 1.2; } }      // sewn on, or a cap: twill, which has fine slanting lines
            if (cloth) {                                  // the cloth itself: a shirt is knitted of small loops, pants have fine lines that run slanting; they fade where a pixel covers more
                vec2 q = uv * size / (leg ? .10 : .095), fw = vec2(length(vec2(dFdx(q.x), dFdy(q.x))), length(vec2(dFdx(q.y), dFdy(q.y)))); float whole = 1.0 - smoothstep(1.7, 2.9, max(length(pu) / size.x, length(pv) / size.y));      // (where the picture is pulled wide over a shoulder the loops would be as large as in a net)
                if (leg) { float f = whole * (1.0 - smoothstep(.17, .42, (fw.x + fw.y) * .8)), a = (q.x + q.y) * 6.2831853, b = (q.x - q.y) * 3.1415927; if (f > 0.0) { weave = (sin(a) * .16 + sin(b) * sin(a * .5) * .08) * f; n = normalize(n - ((tu + tv) * cos(a) * .10 + (tu - tv) * cos(b) * .04) * f); } }
                else { float f = whole * (1.0 - smoothstep(.17, .42, max(fw.x, fw.y))); if (f > 0.0) { vec2 h = knit(q); float e_ = .16; vec2 hx = knit(q + vec2(e_, 0.0)), hy = knit(q + vec2(0.0, e_)); float c0 = h.x * h.y, c1 = hx.x * hx.y, c2 = hy.x * hy.y; weave = (c0 - .25) * .62 * f; n = normalize(n - (tu * (c1 - c0) + tv * (c2 - c0)) * .42 * f); } }
                { vec2 w = uv * ts * vec2(.16, .07); float c0 = noise(w) * .7 + noise(w * 2.3 + 7.0) * .3, c1 = noise(w + vec2(.22, 0.0)) * .7 + noise((w + vec2(.22, 0.0)) * 2.3 + 7.0) * .3, c2 = noise(w + vec2(0.0, .22)) * .7 + noise((w + vec2(0.0, .22)) * 2.3 + 7.0) * .3; n = normalize(n - (tu * (c1 - c0) + tv * (c2 - c0)) * mix(.75, .30, fine_)); }
            }
            if (mt == 8) {                                // skin: pores and fine creases close up, soft muscle under it, and never one even colour
                vec2 q = uv * ts * .15; float f1 = 1.0 - smoothstep(.010, .045, inch), f2 = 1.0 - smoothstep(.12, .60, inch), face = ts.y > 200.0 ? .6 : 1.0;
                if (f1 > 0.0) { vec2 a = q * 34.0; float c0 = noise(a) * .6 + noise(a * 2.1 + 5.0) * .4, c1 = noise(a + vec2(.4, 0.0)) * .6 + noise(a * 2.1 + vec2(5.84, 5.0)) * .4, c2 = noise(a + vec2(0.0, .4)) * .6 + noise(a * 2.1 + vec2(5.0, 5.84)) * .4; n = normalize(n - (tu * (c1 - c0) + tv * (c2 - c0)) * .55 * f1 * face); weave += (c0 - .5) * .22 * f1; }
                if (f2 > 0.0) { vec2 a = q * .85; float c0 = noise(a), c1 = noise(a + vec2(.3, 0.0)), c2 = noise(a + vec2(0.0, .3)); n = normalize(n - (tu * (c1 - c0) + tv * (c2 - c0)) * .34 * f2 * face); float r = noise(q * 1.7 + 11.0) * .55 + noise(q * 4.3 + 3.0) * .45 - .5; t *= 1.0 + vec3(.06, -.10, -.12) * r * f2 * k; wet_ = noise(q * 2.4 + 21.0); }
            }
            if (sock || mt == 6) {                        // yarn: small soft knots
                float f = 1.0 - smoothstep(.035, .09, inch); if (f > 0.0) { vec2 q = uv * size / .10; float c0 = noise(q), c1 = noise(q + vec2(.35, 0.0)), c2 = noise(q + vec2(0.0, .35)); weave = (c0 - .5) * 1.1 * f; n = normalize(n - (tu * (c1 - c0) + tv * (c2 - c0)) * .9 * f); }
            }
        }
    }
    if (on_top()) t *= .35;                               // (the game's own shine on a helmet: a white spot, always the same)
    vec3 L = u_sl;
    vec3 base = clamp(around(n), 0.0, 255.0) / 128.0, mat = lrow(10).rgb / 128.0; float nl = dot(n, L), sh = shaded(p, normalize(v_nrm)), key = smoothstep(-.12, .85, nl) * sh;
    vec3 e = base * mix(vec3(.66, .69, .75), vec3(1.34, 1.30, 1.22), mix(.5, key, k));
    if (u_hour == 1) e = base * mix(vec3(.60, .60, .70), vec3(1.34, 1.13, .90), mix(.5, key, k));
    if (u_hour == 2) {                                    // the towers stand all around: one of them is the strongest and throws the shadow
        vec2 a = normalize(L.xz + vec2(1e-4)), b = vec2(-a.y, a.x); vec3 l1 = normalize(vec3(a.x, .75, a.y)), l2 = normalize(vec3(b.x, .8, b.y)), l3 = normalize(vec3(-b.x, .8, -b.y)), l4 = normalize(vec3(-a.x, .7, -a.y));
        e = mat * (vec3(.27, .30, .37) * (.62 + .38 * n.y) + vec3(1.02, 1.0, .96) * (.72 * smoothstep(-.10, .9, dot(n, l1)) * sh + .34 * smoothstep(-.05, .95, dot(n, l2)) + .34 * smoothstep(-.05, .95, dot(n, l3)) + .26 * smoothstep(0.0, 1.0, dot(n, l4))) + vec3(.05, .075, .035) * max(0.0, -n.y));
        nl = dot(n, l1); L = l1;
    }
    if (u_sky > 0 && u_hour < 2) { float soft = u_hour == 1 ? .55 : .80; vec3 g = base * mix(vec3(.74, .77, .82), vec3(1.08, 1.08, 1.06), smoothstep(-.6, .9, n.y) * .7 + .3 * smoothstep(-.4, .9, nl)) * (u_hour == 1 ? vec3(1.04, .92, .84) : vec3(1.0)); e = mix(e, g, soft); }      // clouds: light from everywhere
    e += mat * (vec3(.05, .07, .10) * (.5 + .5 * n.y) + vec3(.07, .06, .035) * max(0.0, -n.y)) * k;
    // what is it made of: skin is warm and between dark and light, lacquer and leather are dark, cloth is the rest
    if (skin > 0.0) { float l = smoothstep(-.75, .95, nl) * mix(.55, 1.0, sh); e = mix(e, base * (u_hour == 1 ? mix(vec3(.66, .62, .66), vec3(1.16, 1.02, .90), l) : u_hour == 2 ? e / max(base, .01) : mix(vec3(.72, .70, .72), vec3(1.20, 1.17, 1.13), l)), skin); }     // skin: light goes a little way into it, no hard edge
    t *= 1.0 + weave * .26;
    e += mat * skin * vec3(.045, .014, .008) * smoothstep(-.45, .15, nl) * (1.0 - smoothstep(.15, .6, nl)) * k;                    // light that comes through the skin at the edge of the shade
    vec3 h = normalize(L + v); float nh = max(dot(n, h), 0.0), nv = clamp(dot(n, v), 0.0, 1.0), fr = pow(1.0 - nv, 4.0), dark = 1.0 - smoothstep(.06, .30, hh);
    vec3 sky = vec3(.80, .92, 1.10), shine; if (cloth || cap || sock || mt == 6) dark = 0.0;
    if (hard) {                                           // lacquer: the light itself, small and bright, and all that is around
        vec3 r = reflect(-v, n); float f = .035 + .42 * pow(1.0 - nv, 5.0), up = smoothstep(-.6, .2, n.y); shine = mat * seen_in(r) * f * mix(.45, 1.0, up) * k;
        if (u_hour == 2) { vec2 a = normalize(u_sl.xz + vec2(1e-4)), b = vec2(-a.y, a.x); vec4 q = max(vec4(dot(r, normalize(vec3(a.x, .75, a.y))), dot(r, normalize(vec3(b.x, .8, b.y))), dot(r, normalize(vec3(-b.x, .8, -b.y))), dot(r, normalize(vec3(-a.x, .7, -a.y)))), 0.0); q = q * q; q = q * q; q = q * q; q = q * q; vec4 w = q * q; w = w * w; shine += mat * vec3(1.0, .99, .95) * (dot(w, vec4(1.1, .8, .8, .6)) + .06 * dot(q, vec4(1.0))) * k; }
        else shine += mat * vec3(1.10, 1.03, .92) * (.95 * pow(nh, 260.0) + .07 * pow(nh, 30.0)) * smoothstep(-.05, .2, nl) * sh * (u_sky > 0 ? .30 : 1.0) * k;
    } else if (mt == 7) {                                 // leather
        shine = mat * ((.085 * pow(nh, 26.0) + .035 * pow(nh, 7.0)) * smoothstep(-.05, .3, nl) * sh * vec3(1.8, 1.7, 1.5) + seen_in(reflect(-v, n)) * (.012 + .13 * fr)) * k;
    } else {
        float sp = mix(mix(.035 * pow(nh, 10.0), .10 * pow(nh, 34.0) + .04 * pow(nh, 8.0), dark), (.03 * pow(nh, 9.0) + .055 * pow(nh, 38.0)) * (.45 + 1.1 * wet_), skin) * smoothstep(-.05, .3, nl) * sh;
        shine = mat * (sp * vec3(1.15, 1.08, .98) * 1.6 + sky * fr * mix(mix(.05, .13, dark), .045, skin) * (.55 + .45 * n.y)) * k;
    }
    if (u_sky == 3) { float w = smoothstep(-.2, .9, n.y); t *= mix(1.0, .80, w); shine += mat * (u_hour == 2 ? vec3(.8, .85, .95) : vec3(.62, .66, .70)) * (.10 * fr + .10 * pow(nh, 40.0) * sh) * (.4 + .6 * w); }      // wet
    vec3 o = t * e * (1.0 - .24 * smoothstep(.45, .85, sat) * (1.0 - skin) * k) + shine; o = air(o, length(p - lrow(13).xyz / lrow(13).w)); o = mix(o, .55 + .43 * (1.0 - exp(-(o - .55) / .56)), step(.55, o)); return o * 255.0;                // the brightest run softly into white
}
// ---- the ballpark. Its surfaces are found by where they are and how they lie, so this is right in every park: grass gets blades and dirt gets grain, sized in inches; walls, seats and
// roofs get the sun on the side that faces it and a fine surface of their own. It all fades out where a pixel covers more than the detail.
float leaf(vec2 q, vec2 d) { vec2 b = vec2(dot(q, d), dot(q, vec2(-d.y, d.x))); return noise(vec2(b.x * 1.1, b.y * 3.4)) * .6 + noise(vec2(b.x * 2.6 + 9.0, b.y * 8.0)) * .4; }
float turf(vec2 q) { float w = smoothstep(.35, .65, noise(q * .16)), u = smoothstep(.35, .65, noise(q * .13 + 40.0)); return mix(mix(leaf(q, vec2(.96, .28)), leaf(q, vec2(-.42, .907)), w), leaf(q, vec2(.60, -.80)), u); }      // blades lie in three directions, in patches
float soil(vec2 q) { return noise(q * 2.6) * .40 + noise(q * 6.3) * .34 + noise(q * 13.7) * .26; }
// Close up the ground is made of single blades and grains: two pictures that repeat (tools/ground/make_ground.py) with their light, height and the way every bit of them faces
uniform sampler2D u_grass, u_dirt; uniform int u_ground;
vec3 facing(vec4 g) { vec2 a = (g.ba * 255.0 - 128.0) / 127.0; return vec3(a.x, sqrt(max(.04, 1.0 - dot(a, a))), a.y); }
float lit_(vec3 n) { vec3 s = normalize(u_sl); float d = max(0.0, dot(n, s)) / max(s.y, .32); return mix(1.0, d, u_hour == 2 ? .30 : mix(u_sky > 0 ? .28 : .62, .30, u_hour == 1 ? u_day.x : 0.0)); }
// A picture laid out without its pattern showing: the ground is cut into six-sided places, each takes another part of the picture, and they run into each other (after M. Mikkelsen, "Practical Real-Time Hex-Tiling")
vec2 any2(vec2 v) { return fract(sin(vec2(dot(v, vec2(127.1, 311.7)), dot(v, vec2(269.5, 183.3)))) * 43758.5453); }
void places(vec2 uv, out vec3 w, out vec2 a, out vec2 b, out vec2 c) {
    vec2 s = mat2(1.0, 0.0, -.57735027, 1.15470054) * uv * 1.9, i = floor(s); vec3 t = vec3(fract(s), 0.0); t.z = 1.0 - t.x - t.y; float e = step(0.0, -t.z), f = 2.0 * e - 1.0;
    w = vec3(-t.z * f, e - t.y * f, e - t.x * f); w = pow(max(w, 0.0), vec3(5.0)); w /= w.x + w.y + w.z; a = any2(i + e); b = any2(i + vec2(e, 1.0 - e)); c = any2(i + vec2(1.0 - e, e));
}
vec4 laid(sampler2D t, vec2 uv, vec2 dx, vec2 dy) { if (u_field == 0) return textureGrad(t, uv, dx, dy); vec3 w; vec2 a, b, c; places(uv, w, a, b, c); vec4 r = vec4(0.0); if (w.x > .02) r += w.x * textureGrad(t, uv + a, dx, dy); if (w.y > .02) r += w.y * textureGrad(t, uv + b, dx, dy); if (w.z > .02) r += w.z * textureGrad(t, uv + c, dx, dy); return r / (step(.02, w.x) * w.x + step(.02, w.y) * w.y + step(.02, w.z) * w.z); }
float patches(vec2 q) { return noise(q) * .5 + noise(q * 2.13 + 7.3) * .3 + noise(q * 4.31 + 1.9) * .2 - .5; }
// The lawn: blades from close by, tufts and patches further away, and the lines the mower leaves: they lie away from one or towards one, and look dark or light for that
vec3 lawn(vec3 c, vec3 p, vec3 v, vec2 dx, vec2 dy, float px, float k) {
    float soft_ = max(1.0, .05 / max(px, .001)); vec2 q = p.xz * .80, go = vec2(0.0); vec2 d1 = dx * .80 * soft_, d2 = dy * .80 * soft_; float pq = px * .80 * soft_,      /* (right under the lens it is soft: single blades glittered with every breath of the camera) */ near_ = u_field > 0 ? 1.0 - smoothstep(.10, u_field > 1 ? .55 : .34, pq) : 0.0;
    if (near_ > 0.0) {                                    // between the blades one sees deeper: along the line of sight down until something stands there
        vec3 w; vec2 o1, o2, o3; places(q / 16.0, w, o1, o2, o3); vec2 of = w.x > w.y && w.x > w.z ? o1 : w.y > w.z ? o2 : o3, step_ = v.xz / max(v.y, .34) * 1.15 * near_ / 16.0 / float(6 * u_field), a = q / 16.0; float h = 1.0, was = 0.0, one = 1.0 / float(6 * u_field), lod = log2(max(1.0, pq * 64.0)) + .5;
        for (int i = 0; i < 6 * u_field; i++) { float g = textureLod(u_grass, a + of, lod).g; if (g >= h) { if (i > 0) a += step_ * clamp((g - h) / max(g - h + h + one - was, .001), 0.0, 1.0); break; } was = g; a -= step_; h -= one; } q = a * 16.0;      // (the place between the last two steps: whole steps jumped to and fro with every breath of the camera, and the lawn glittered)
    }
    float blades = 1.0 - smoothstep(.25, 1.6, px), l1 = 1.0, s = 1.0; if (blades > 0.0) { vec4 g1 = laid(u_grass, q / 16.0, d1 / 16.0, d2 / 16.0); l1 = g1.r * 1.992; s = lit_(facing(g1)); }      // (further away than that no blade is left to be seen)
    float away = pow(max(0.0, dot(normalize(v.xz + 1e-4), -normalize(u_sl.xz + 1e-4))), 2.0) * (u_hour == 2 ? 0.0 : u_hour == 1 ? 1.0 - u_day.x : 1.0);
    float tufts = (1.0 - smoothstep(.9, 4.5, px)) * smoothstep(.03, .5, px), spots = 1.0 - smoothstep(5.0, 24.0, px);
    float m = mix(1.0, l1 * s, .92 * k * blades) * (1.0 + ((noise(p.xz * .62) - .5) * .20 + (noise(p.xz * .27 + 3.1) - .5) * .16) * tufts * k) * (1.0 + (patches(p.xz * .021) * .20 + patches(p.xz * .0046 + 5.7) * .18) * k * mix(.55, 1.0, spots));
    // the mower: strips of eighteen feet towards the middle of the outfield and across, the way the light falls on them depends on where one stands
    vec2 u = vec2(p.x + p.z, p.x - p.z) * .7071 / 84.0; vec2 e = fwidth(u) + .035, tri = abs(fract(u * .5) * 2.0 - 1.0), band = smoothstep(.5 - e, .5 + e, tri) * 2.0 - 1.0; vec2 to = normalize(v.xz + 1e-4); float along = dot(to, vec2(.7071)), side = dot(to, vec2(.7071, -.7071)), fade = 1.0 - smoothstep(14.0, 60.0, px);
    float lines = band.y * along * .115 + band.x * side * .115; m *= 1.0 + lines * fade * k; m *= 1.0 + .10 * away * k;
    vec3 o = c * clamp(m, .12, 2.4); float dry = clamp(patches(p.xz * .013 + 11.0) * .9 + .12, 0.0, .45); o = mix(o, o * vec3(1.13, 1.0, .80), dry * k); o = mix(o, vec3(dot(o, vec3(.299, .587, .114))) * vec3(.92, 1.06, .74), .20 * k) * mix(1.0, .93, k);      // a lawn, not a carpet: less of the game's plain green
    return mix(o, o * vec3(1.16, 1.02, .72), clamp((l1 - 1.05) * .55 * blades + away * .25, 0.0, .8) * k);
}
// The infield: crumbs from close by, further away the marks of the rake, and where it is damp
vec3 clay(vec3 c, vec3 p, vec2 dx, vec2 dy, float px, float k) {
    vec2 q = p.xz; float fine = 1.0 - smoothstep(.10, .55, px), grain = 1.0 - smoothstep(.6, 4.0, px), wide_ = 1.0 - smoothstep(6.0, 26.0, px);
    float m = 1.0; if (grain > 0.0) { vec4 g1 = laid(u_dirt, q / 32.0, dx / 32.0, dy / 32.0); m = mix(1.0, g1.r * 1.992 * lit_(facing(g1)), k * grain); } if (fine > 0.0) { vec4 g2 = laid(u_dirt, q.yx / 9.0 + .31, dx.yx / 9.0, dy.yx / 9.0); m *= mix(1.0, g2.r * 1.992 * lit_(facing(g2)), .55 * k * fine); }
    float a = length(q - vec2(290.0)) + noise(q * .06) * 9.0, rake = (noise(vec2(a * .95, atan(q.y - 290.0, q.x - 290.0) * 9.0)) - .5) * (1.0 - smoothstep(.5, 2.4, px)); m *= 1.0 + (rake * .16 + (noise(q * .34) - .5) * .10 * grain + patches(q * .030) * .22 * wide_ + patches(q * .0085 + 3.7) * .16) * k;
    vec3 o = c * clamp(m, .25, 2.0); return mix(o, o * vec3(.90, .84, .80), clamp(patches(q * .017 + 9.0) * 1.6, 0.0, .55) * k);
}
bool heaven(vec3 p) { return length(p) > 9000.0 || length(p.xz - 1450.0) > 6300.0 || p.y > 1900.0; }      // the sky, the hills and the town: outside of any ballpark, or higher than its towers
float fbm(vec2 p) { float s = 0.0, a = .5; for (int i = 0; i < 5; i++) { s += a * noise(p); p = p * 2.03 + 17.1; a *= .5; } return s; }
vec3 park_day(vec3 c, vec3 t) {                         // c: as the game has it, t: its picture alone
    vec3 p = place(), dx = dFdx(p), dy = dFdy(p), n = normalize(cross(dx, dy)), v = normalize(lrow(13).xyz / lrow(13).w - p); if (dot(n, v) < 0.0) n = -n; float pa = length(dx), pb = length(dy), px = mix(min(pa, pb), max(pa, pb), .22), k = u_look == 1 ? .7 : 1.0, up = abs(n.y); const vec3 W = vec3(.299, .587, .114);
    vec3 cam = lrow(13).xyz / lrow(13).w; vec3 on = cam + (p - cam) * (cam.y / max(cam.y - p.y, .01)), ox = dFdx(on), oy = dFdy(on); if (up > .93 && p.y < -.5 && cam.y > 2.0) { p = on; dx = ox; dy = oy; pa = length(dx); pb = length(dy); px = mix(min(pa, pb), max(pa, pb), .22); }      // (the game keeps the field a little further back than it is, for the lines and shadows on it)
    if (up > .93 && p.y < 40.0) {
        float cm = max(c.r, max(c.g, c.b)) + .02, green = smoothstep(.03, .14, min(c.g - c.r, c.g - c.b * .94) / cm), red = smoothstep(.12, .28, (c.r - c.b) / cm) * (1.0 - green), pale = 1.0 - max(green, red);
        vec2 q = p.xz, s2 = u_sl.xz / max(length(u_sl.xz), .001); float low = clamp(length(u_sl.xz) / max(abs(u_sl.y), .25), .6, 1.8);              // relief: a place is dark where something higher stands between it and the light
        if (green > 0.0) {
vec3 g; if (u_ground != 0) g = lawn(c, p, v, dx.xz, dy.xz, px, k); else {
            float f1 = 1.0 - smoothstep(.12, .55, px), f2 = 1.0 - smoothstep(.5, 2.6, px), f3 = 1.0 - smoothstep(4.0, 24.0, px);
            float h0 = f1 > 0.0 ? turf(q * 2.9) : .5, h1 = f1 > 0.0 ? turf(q * 2.9 + s2 * .55) : .5, tuft = noise(q * .34) - noise(q * .34 + s2 * .45), patchy = noise(q * .085) * .55 + noise(q * .019) * .45 - .5;
            float m = 1.0 + ((h0 - h1) * .20 * low + (h0 - .5) * .16) * f1 * k + (tuft * .05 + noise(q * .9) * .06 - .03) * f2 * k + patchy * .07 * f3 * k; g = c * clamp(m, .35, 1.9); }
            g = mix(g, vec3(g.r * .80 + g.g * .06, g.g * .93, g.b * .64 + g.g * .03), .85 * k); float gl = dot(g, W), neon = smoothstep(.34, .56, gl) * k; g *= mix(1.0, .40 / max(gl, .1), neon * .85); g = mix(g, vec3(max(g.r, g.g * .62), g.g, min(g.b, g.g * .42)), max(neon, smoothstep(.45, .70, (max(g.g, .02) - max(g.r, g.b)) / max(g.g, .02))) * .8);      // (some parks have grass that shines)
            c = mix(c, g, green);
        }
        if (red > 0.0) {
vec3 g; if (u_ground != 0) g = clay(c, p, dx.xz, dy.xz, px, k); else {
            float f1 = 1.0 - smoothstep(.08, .40, px), f2 = 1.0 - smoothstep(.4, 2.2, px), f3 = 1.0 - smoothstep(4.0, 22.0, px);
            float h0 = f1 > 0.0 ? soil(q) : .5, h1 = f1 > 0.0 ? soil(q + s2 * .30) : .5, w0 = noise(q * .42) - noise(q * .42 + s2 * .5), s = noise(q * .05) * .6 + noise(q * .013) * .4 - .5;
            float m = 1.0 + ((h0 - h1) * .22 * low + (h0 - .5) * .14) * f1 * k + (w0 * .04 + noise(q * 1.3) * .06 - .03) * f2 * k + s * .08 * f3 * k; g = c * clamp(m, .4, 1.8); } g = mix(g, vec3(dot(g, W)) * vec3(1.16, .95, .80), .35 * k) * .93; c = mix(c, g, red);
        }
        c *= 1.0 + pale * (noise(p.xz * 2.4) - .5) * .16 * (1.0 - smoothstep(.4, 2.0, px)) * k;
        return c;
    }
    if (p.y < 5.0 && length(p.xz - 1450.0) < 2300.0) { float l = dot(c, W), gr = smoothstep(.02, .10, min(c.g - c.r, c.g - c.b * .94) / (max(c.r, max(c.g, c.b)) + .02)); return mix(mix(c, vec3(l) * vec3(1.16, .97, .82), .75) * .74, vec3(c.r * .86, c.g * .93, c.b * .67), gr); }       // the small step where the grass ends: earth, not a wall in the sun; grass stays grass
    vec3 ray = -v; if (heaven(p) || pa > 90.0) {                                             // the sky and the hills
        if (ray.y > .02 && c.b >= c.g * .93 && c.g >= c.r * .80) { vec2 q = ray.xz / (ray.y + .16) * 1.15 + vec2(u_clock * .006, u_clock * .0022); float d = fbm(q), e = fbm(q + u_sl.xz * .10); float in_ = smoothstep(.50, .74, d) * smoothstep(.02, .22, ray.y); float l = max(c.r, max(c.g, c.b));
            vec3 cl = mix(vec3(l) * vec3(.80, .83, .90), min(vec3(1.0), vec3(l) * 1.18 + .16 * l) * vec3(1.03, 1.0, .97), clamp(.55 + (d - e) * 3.2, 0.0, 1.0)); c = mix(c, cl, in_ * .72 * k); } return c; }
    float sun = dot(n, u_sl); vec2 q = up > .6 ? p.xz : vec2(dot(p.xz, normalize(vec2(-n.z, n.x) + 1e-5)), p.y); float f1 = 1.0 - smoothstep(.15, 1.0, px), f2 = 1.0 - smoothstep(1.0, 7.0, px), f3 = 1.0 - smoothstep(8.0, 40.0, px);
    float m = 1.0 + ((noise(q * 2.7) - .5) * .13 * f1 + (noise(q * .45) - .5) * .12 * f2 + (noise(q * vec2(.05, .012)) - .5) * .16 * f3 * (1.0 - smoothstep(.55, .8, dot(t, W)))) * k;
    c *= m * mix(vec3(.88, .91, .97), vec3(1.10, 1.07, 1.02), mix(.5, smoothstep(-.1, .7, sun), k));
    if (up < .3) c *= mix(1.0, .82 + .18 * smoothstep(0.0, 26.0, p.y), k);                             // the foot of a wall is darker
    float hh = dot(t, W), sat = max(t.r, max(t.g, t.b)) - min(t.r, min(t.g, t.b)); c += vec3(.16, .17, .18) * pow(max(dot(n, normalize(u_sl + v)), 0.0), 24.0) * (1.0 - smoothstep(.05, .2, sat)) * smoothstep(.25, .6, hh) * k;      // bare metal
    return c;
}
// Evening and night, for every ballpark (they come with a picture for the day only): another sky, and the light of the towers around the infield. u_hour: 1 evening, 2 night
vec3 night_sky(vec3 ray, vec3 day) {
    float h = clamp(ray.y, 0.0, 1.0); vec2 q = ray.xz / (h + .16) * 1.15 + vec2(u_clock * .006, u_clock * .0022); float d = smoothstep(.46, .76, fbm(q)) * smoothstep(.02, .22, h);
    if (u_hour == 1) {
        vec3 s = normalize(vec3(u_sl.x, .06, u_sl.z)); float a = max(dot(normalize(ray * vec3(1.0, .6, 1.0)), s), 0.0);
        vec3 g = mix(vec3(1.0, .66, .34), vec3(.80, .54, .46), smoothstep(.0, .13, h)); g = mix(g, vec3(.40, .42, .58), smoothstep(.07, .30, h)); g = mix(g, vec3(.14, .20, .38), smoothstep(.24, .85, h)); g += vec3(.34, .18, .05) * pow(a, 6.0) * (1.0 - smoothstep(.1, .5, h));
        vec3 cl = mix(vec3(.42, .34, .44), vec3(1.0, .64, .46), clamp(.5 + (fbm(q) - fbm(q + u_sl.xz * .12)) * 3.0 - h * .4, 0.0, 1.0)); return mix(g, cl, d * .75);
    }
    vec3 g = mix(vec3(.105, .115, .155), vec3(.030, .042, .082), smoothstep(.0, .30, h)); g = mix(g, vec3(.012, .018, .042), smoothstep(.25, 1.0, h));
    vec2 st = ray.xz / (1.0 + h) * 260.0; float w = hash2(floor(st)); vec2 f = fract(st) - .5; g += vec3(.75, .82, 1.0) * smoothstep(.988, 1.0, w) * smoothstep(.22, .0, length(f)) * smoothstep(.10, .4, h) * (1.0 - d) * (.45 + .55 * hash2(floor(st) + 7.0));
    return mix(g, vec3(.085, .092, .118) * (1.25 - h * .6), d * .7);
}
vec3 sight() { vec4 e = lrow(13), a = lrow(11) * ((gl_FragCoord.x - .5) / u_scr.x) + lrow(12) * ((gl_FragCoord.y - .5) / u_scr.y) + lrow(14); vec3 r = a.xyz - e.xyz / e.w * a.w; return normalize(dot(r, lrow(0).xyz) < 0.0 ? -r : r); }      // which way this pixel looks; right for the far strip of the sky too, which lies beyond everything
// the shadows of the clouds: large, soft, and slowly on their way over the field, the stands and the players
float clouds(vec3 p) { if (u_day.y <= 0.0) return 1.0; vec2 q = p.xz * .00042 + u_clock * vec2(.034, .013); float n = noise(q) * .56 + noise(q * 2.1 + 4.7) * .28 + noise(q * 4.3 + 9.1) * .16; return 1.0 - u_day.y * smoothstep(.46, .66, n); }
// a lamp and not a pale house: bright dots with dark between them
bool lamp_(vec3 p, float up, float hh, float sat) {
    if (p.y < 640.0 || hh < .50 || sat > .22 || up > .9) return false; float n = 0.0; for (int i = 0; i < 8; i++) { float a = float(i) * .7853982 + .3, q = i % 2 == 0 ? .055 : .13; n += step(.46, dot(textureLod(u_tex, g_at + vec2(cos(a), sin(a)) * q, 0.0).rgb, vec3(.299, .587, .114))); } return n < 7.0;
}
vec3 park_hour(vec3 c, vec3 t, vec3 day) {
    if (u_hour == 0) return day;
    vec3 p = place(), n = normalize(cross(dFdx(p), dFdy(p))), eye = lrow(13).xyz / lrow(13).w, v = normalize(eye - p); if (dot(n, v) < 0.0) n = -n; vec3 ray = sight(); float up = abs(n.y); if (p.y < 5.0 && length(p.xz - 1450.0) < 2300.0) up = 1.0; float hh = dot(t, vec3(.299, .587, .114)), sat = max(t.r, max(t.g, t.b)) - min(t.r, min(t.g, t.b));
    if (u_mat == 52 || heaven(p) || dot(ray, v) > 0.0) {
        float lum = dot(c, vec3(.333)), leaf_ = smoothstep(.06, .16, (t.g - t.b) / max(t.g, .02)) * (1.0 - smoothstep(.50, .62, lum)), dark = 1.0 - smoothstep(.28, .40, lum), land = max(leaf_, dark * (1.0 - smoothstep(.06, .18, (t.b - t.r) / max(t.b, .02)))); land = max(land, smoothstep(-.004, -.02, ray.y)); if (u_mat == 52) land = smoothstep(-.004, -.02, ray.y); else if (length(p - eye) < 15300.0) land = 1.0;      /* (52: the sky itself, WALL_SKY: its distance can't be told) */ land *= 1.0 - smoothstep(.24, .34, ray.y);      /* (so high up there is only sky) */ vec3 ns = night_sky(ray, day);
        return mix(ns, u_hour == 1 ? mix(day * vec3(.62, .47, .46), vec3(.62, .40, .36), .22) : day * vec3(.075, .09, .13), land);
    }
    if (lamp_(p, up, hh, sat)) return min(vec3(1.0), u_hour == 1 ? vec3(.86, .78, .66) + t * .2 : vec3(.80, .84, .90) + t * .4);           // the lamps
    vec2 mid = vec2(1450.0) - p.xz; float d = length(mid), in_ = dot(n.xz, mid / max(d, 1.0));
    if (u_hour == 1) {
        float sun = dot(n, normalize(vec3(u_sl.x, .35, u_sl.z))); vec3 k = up > .93 && p.y < 40.0 ? vec3(.98, .89, .80) : mix(vec3(.60, .58, .72), vec3(1.16, .92, .68), smoothstep(-.15, .7, sun)); return day * mix(k, vec3(.55, .45, .48), smoothstep(5200.0, 8200.0, d));
    }
    float far = 1.0 - smoothstep(3300.0, 6400.0, d), low = 1.0 - smoothstep(420.0, 1100.0, p.y); vec3 cold = vec3(.92, .97, 1.04);
    if (up > .93 && p.y < 40.0) { float pool = 1.0 + .10 * (noise(p.xz * .0021 + 3.0) - .5) - .16 * smoothstep(1500.0, 3400.0, d); return day * vec3(1.02, .96, .84) * mix(.10, .90 * pool, far); }
    if (u_mat != 53 && up < .35 && p.y > 110.0 && p.y < 760.0 && d > 2700.0 && in_ > .35 && max(hh, sat) > .30) return day * mix(vec3(1.0), cold, .5) * mix(.35, 1.0, far);      // boards and signs have lamps of their own
    float face = up > .6 ? (p.y > 260.0 ? .30 : .74) : .30 + .62 * smoothstep(-.25, .75, in_); return day * cold * mix(.085, face, far * mix(.22, 1.0, low));
}
vec3 park_then(vec3 c, vec3 t, vec3 day) {
    vec3 o = park_hour(c, t, day); if (u_sky == 0) return o;
    vec3 p = place(), eye = lrow(13).xyz / lrow(13).w, ray = sight(), W = vec3(.299, .587, .114); bool far = u_mat == 52 || heaven(p) || dot(ray, eye - p) > 0.0; float lum = dot(c, vec3(.333));
    if (far) {
        float leaf_ = smoothstep(.06, .16, (t.g - t.b) / max(t.g, .02)) * (1.0 - smoothstep(.50, .62, lum)), dark = 1.0 - smoothstep(.28, .40, lum), land = max(max(leaf_, dark * (1.0 - smoothstep(.06, .18, (t.b - t.r) / max(t.b, .02)))), smoothstep(-.004, -.02, ray.y)); if (u_mat == 52) land = smoothstep(-.004, -.02, ray.y); else if (length(p - eye) < 15300.0) land = 1.0; land *= 1.0 - smoothstep(.24, .34, ray.y);      /* (so high up there is only sky) */
        float h = clamp(ray.y, 0.0, 1.0); vec2 q = ray.xz / (h + .22) * .8 + vec2(u_clock * .010, u_clock * .004); float d = fbm(q), e = fbm(q * 2.1 + 5.0);
        vec3 lo = haze_color(), g = u_hour == 2 ? vec3(.050, .056, .074) : u_hour == 1 ? vec3(.42, .37, .42) : u_sky == 3 ? vec3(.40, .43, .47) : vec3(.60, .63, .67); g *= .78 + .30 * d + .16 * e; if (u_hour == 1) g += vec3(.22, .10, .02) * (1.0 - smoothstep(.0, .3, h)) * d;
        vec3 sky = mix(lo, g, smoothstep(.0, u_sky == 2 ? .75 : .28, h)); return mix(sky, mix(o * (u_hour == 0 ? .80 : .95), lo, u_sky == 2 ? .93 : u_sky == 3 ? .62 : .22), land);
    }
    if (u_hour < 2) { float l = dot(o, W); o = mix(vec3(l), o, .88) * (u_hour == 1 ? vec3(.86, .88, .95) : u_sky == 3 ? vec3(.78, .80, .83) : vec3(.88, .90, .93)); }
    float dist = length(p - eye); vec3 n = normalize(cross(dFdx(p), dFdy(p))); float up = abs(n.y);
    if (u_sky == 3 && up > .6) {                          // wet: darker, and the sky lies in it, more the flatter one looks
        float soil_ = smoothstep(.02, .14, (c.r - c.g) / (max(c.r, max(c.g, c.b)) + .02)), wet = u_day.z, pn = noise(p.xz * .0125) * .52 + noise(p.xz * .034 + 5.0) * .30 + noise(p.xz * .11 + 2.0) * .18, low_ = soil_ * step(p.y, 40.0), pool = smoothstep(.70, .77, pn + .10 * wet - .06) * low_ * smoothstep(.45, .9, wet), rim = smoothstep(.56, .72, pn + .10 * wet - .06) * low_, fr = pow(1.0 - abs(ray.y), 5.0);
        o *= mix(1.0, mix(.86, .60, soil_), wet) * (1.0 - .26 * rim * wet); vec3 m = on_top() ? vec3(0.0) : u_hour == 2 ? vec3(.34, .37, .43) : haze_color() * .95; float rip = .80 + .4 * noise(p.xz * .5 + u_clock * 5.0); o = mix(o, m * .82, clamp(wet * fr * mix(.22, .34, soil_) + pool * (.03 + .80 * fr) * rip, 0.0, .80));
    }
    float lamp = u_hour > 0 && p.y > 640.0 && dot(t, W) > .50 && up < .9 ? .3 : 1.0; return air(o, dist * lamp);
}
vec3 park_light(vec3 c, vec3 t) {      // this hour, and as much of the next one as is already there
    vec3 day = park_day(c, t); if (u_day.y > 0.0) { vec3 p = place(); if (!heaven(p)) day *= clouds(p); } vec3 o = park_then(c, t, day); if (u_day.x <= 0.0 || u_hour > 1) return o; u_hour++; vec3 q = park_then(c, t, day); u_hour--; return mix(o, q, u_day.x);
}
vec3 man_now(vec3 t, vec2 uv) { vec3 o = man_light(t, uv); if (u_day.x > 0.0 && u_hour < 2) { u_hour++; vec3 q = man_light(t, uv); u_hour--; o = mix(o, q, u_day.x); } return u_day.y > 0.0 && !on_top() ? o * mix(1.0, clouds(place()), .85) : o; }
// A small picture drawn large: curves instead of the squares its dots make, and the edge of what is cut out of it (hills, trees) as sharp as the screen can show
vec4 smooth_(float tu, float tv) {
    vec2 q = vec2(tu, tv) - .5, i = floor(q), f = q - i; vec4 c = vec4(0.0); vec2 w[4]; vec2 f2 = f * f, f3 = f2 * f; w[0] = (1.0 - 3.0 * f + 3.0 * f2 - f3) / 6.0; w[1] = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0; w[2] = (1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3) / 6.0; w[3] = f3 / 6.0;
    int U[4], V[4]; for (int n = 0; n < 4; n++) { U[n] = wrapc(int(i.x) + n - 1, u_tsize.x, u_wrap.x, u_region.x, u_region.y); V[n] = wrapc(int(i.y) + n - 1, u_tsize.y, u_wrap.y, u_region.z, u_region.w); }      // (where the picture goes on at its edges: once for each row and column, not for each of the sixteen dots)
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) { if (U[x] < 0 || V[y] < 0 || U[x] >= u_tsize.x || V[y] >= u_tsize.y) continue; vec4 t = texelFetch(u_tex, ivec2(U[x], V[y]), 0) * 255.0; float k = w[x].x * w[y].y; c += vec4(t.rgb * max(t.a, .5), t.a) * k; } return vec4(c.rgb / max(c.a, .5), c.a);
}
int blendsel(int sel, int cs, int cd) { return sel == 0 ? cs : (sel == 1 ? cd : 0); }

void main() {
    u_hour = u_hour_;
    ivec4 c = ivec4(u_iip != 0 ? v_col : v_fcol);
    bool man = v_li > 0.5 && u_look > 0; vec3 tpic = vec3(1.0);
    int r = c.r, g = c.g, b = c.b, a = c.a;
    if (u_tme != 0) {
        float tu, tv;
        // u_tsize is the size of the bound texture (HD textures: native size * u_hs), so STQ coordinates land
        // on its grid directly; UV coordinates are native texels and are scaled
        if (u_fst != 0) { tu = v_uv.x * u_hs.x; tv = v_uv.y * u_hs.y; }
        else { float iq = v_stq.z != 0.0 ? 1.0 / v_stq.z : 0.0; tu = v_stq.x * iq * float(u_tsize.x); tv = v_stq.y * iq * float(u_tsize.y); }
        // sprites: stay inside what the console sampled (sprite_tex_range; native texels, lo > hi = off)
        if (v_clamp.x <= v_clamp.z) tu = clamp(tu, v_clamp.x * u_hs.x, v_clamp.z * u_hs.x);
        if (v_clamp.y <= v_clamp.w) tv = clamp(tv, v_clamp.y * u_hs.y, v_clamp.w * u_hs.y);
        g_at = vec2(tu, tv) / vec2(u_tsize); ivec4 t; float big = max(fwidth(tu), fwidth(tv)); bool soft = v_li < -.5 && u_look > 0 && u_fst == 0 && u_hs.x < 1.5 && big < .5;
        if (soft) {
            vec4 q = smooth_(tu, tv); if (u_tcc != 0) { float a0 = q.a / 128.0, wd = max(fwidth(a0), .004); vec3 p = place(); if (length(p - lrow(13).xyz / lrow(13).w) > 5000.0) q.a = 128.0 * clamp((a0 - .5) / wd + .5, 0.0, 1.0); }
            t = ivec4(q + .5);
        } else if (u_hw != 0) {
            // anisotropic filtering: hardware trilinear/anisotropic sampling (not for region repeat). HD pictures and letters always, smaller than they
            // were drawn they would flicker and have holes otherwise
            if (u_wrap.x == 2) tu = clamp(tu, float(u_region.x) + 0.5, float(u_region.y) + 0.5);
            if (u_wrap.y == 2) tv = clamp(tv, float(u_region.z) + 0.5, float(u_region.w) + 0.5);
            t = ivec4(texture(u_tex, vec2(tu, tv) / vec2(u_tsize), u_hs.x > 1.5 ? (u_new & 15) != 0 ? mix(-0.5, max(0.0, log2(u_hs.x) - log2(max(big, 1.0))), float(u_new & 15) / 15.0) : -0.5 : 0.0) * 255.0 + 0.5);
        } else if (u_bil != 0) {
            tu -= 0.5; tv -= 0.5;
            float fu = floor(tu), fv = floor(tv);
            int iu = int(fu), iv = int(fv);
            int wu = int((tu - fu) * 256.0), wv = int((tv - fv) * 256.0);
            t = lerpc(lerpc(fetch(iu, iv), fetch(iu + 1, iv), wu), lerpc(fetch(iu, iv + 1), fetch(iu + 1, iv + 1), wu), wv);
        } else t = fetch(int(floor(tu)), int(floor(tv)));
        tpic = vec3(t.rgb) / 255.0;
        if (man && u_tfx != 1) { vec3 q = man_now(vec3(t.rgb) / 255.0, vec2(tu, tv) / vec2(u_tsize)) + (u_tfx > 1 ? float(a) : 0.0); r = int(q.r + .5); g = int(q.g + .5); b = int(q.b + .5); if (u_tcc != 0) a = u_tfx == 0 ? (t.a * a) >> 7 : u_tfx == 2 ? t.a + a : t.a; }
        else if (u_tfx == 0) { r = (t.r * r) >> 7; g = (t.g * g) >> 7; b = (t.b * b) >> 7; if (u_tcc != 0) a = (t.a * a) >> 7; }
        else if (u_tfx == 1) { r = t.r; g = t.g; b = t.b; if (u_tcc != 0) a = t.a; }
        else if (u_tfx == 2) { r = ((t.r * r) >> 7) + a; g = ((t.g * g) >> 7) + a; b = ((t.b * b) >> 7) + a; if (u_tcc != 0) a = t.a + a; }
        else { r = ((t.r * r) >> 7) + a; g = ((t.g * g) >> 7) + a; b = ((t.b * b) >> 7) + a; if (u_tcc != 0) a = t.a; }
        r = clamp(r, 0, 255); g = clamp(g, 0, 255); b = clamp(b, 0, 255); a = clamp(a, 0, 255);
    }
    if (v_li < -.5 && u_look > 0 && u_tme != 0 && u_fst == 0 && v_z < 16000000.0) { vec3 q = park_light(vec3(r, g, b) / 255.0, tpic) * 255.0; r = clamp(int(q.r + .5), 0, 255); g = clamp(int(q.g + .5), 0, 255); b = clamp(int(q.b + .5), 0, 255); }
    if (u_look == 12) { if (man) { vec2 q = vec2(u_tsize) / u_hs; r = int(q.x / 6.0); g = int(q.y / 6.0); b = 100; } else if (v_li < -.5) { vec3 p = place(); float q = length(p - lrow(13).xyz / lrow(13).w); r = int(clamp(q / 200.0, 0.0, 200.0)); g = int(clamp(log2(q) * 8.0, 0.0, 255.0)); b = dot(sight(), p - lrow(13).xyz / lrow(13).w) < 0.0 ? 200 : 0; } }
    if (u_look == 13) { int q = u_no * 7919 + 13; r = (q >> 3) & 255; g = (q >> 7) & 255; b = (q * 31 >> 5) & 255; }      // tests: every batch another colour (what lies on top of what)
    if (u_look == 11 && v_li < -.5) { vec3 p = place(); r = p.y < 40.0 ? 200 : 0; g = u_fst != 0 ? 200 : 0; b = v_z < 16000000.0 && u_tme != 0 ? 200 : 0; }
    if (u_look == 10 && v_li > -.5) { r = g = b = 0; } else if (u_look == 10) { int q = int(v_z); r = q >> 16; g = (q >> 8) & 255; b = q & 255; } else if (u_look == 9) { vec3 p = place(), n = normalize(cross(dFdx(p), dFdy(p))); r = int(abs(n.y) * 255.0); g = int(clamp(p.y * 2.0 + 100.0, 0.0, 255.0)); b = v_li < -.5 ? 255 : v_li > .5 ? 128 : 0; }
    if (u_fge != 0) {
        int f = int(v_fog); ivec3 fc = ivec3(u_fogcol);
        r = (r * f + fc.r * (255 - f)) >> 8; g = (g * f + fc.g * (255 - f)) >> 8; b = (b * f + fc.b * (255 - f)) >> 8;
    }
    if (u_atst >= 0) {
        bool pass;
        if (u_atst == 0) pass = false; else if (u_atst == 1) pass = true;
        else if (u_atst == 2) pass = a < u_aref; else if (u_atst == 3) pass = a <= u_aref;
        else if (u_atst == 4) pass = a == u_aref; else if (u_atst == 5) pass = a >= u_aref;
        else if (u_atst == 6) pass = a > u_aref; else pass = a != u_aref;
        if (pass != (u_apass != 0)) discard;
    }
    float z = min(floor(max(v_z, 0.0)), u_zmax);
    gl_FragDepth = z * (1.0 / 4294967296.0);
    ivec4 dst = ivec4(0);
    if (u_bmode == 2 || u_date != 0) dst = ivec4(texelFetch(u_dst, ivec2(gl_FragCoord.xy), 0) * 255.0 + 0.5);
    if (u_date != 0 && ((dst.a >> 7) & 1) != u_date - 1) discard;
    int oa = a & 255;
    if (u_fba != 0) oa |= 128;
    if (u_bmode == 1) {                                   // dual-source: o0 = Cs * |kS|, o1 = |kD|
        float f = min(float(u_blend.z == 0 ? a : u_fix) / 128.0, 1.0);
        float ks = (u_blend.x == 0 ? f : 0.0) - (u_blend.y == 0 ? f : 0.0) + (u_blend.w == 0 ? 1.0 : 0.0);
        float kd = (u_blend.x == 1 ? f : 0.0) - (u_blend.y == 1 ? f : 0.0) + (u_blend.w == 1 ? 1.0 : 0.0);
        o0 = vec4(vec3(r, g, b) / 255.0 * abs(ks), float(oa) / 255.0);
        o1 = vec4(vec3(abs(kd)), 0.0);
        return;
    }
    if (u_bmode == 2) {                                   // exact integer blend against the target copy
        int cc = u_blend.z == 0 ? a : (u_blend.z == 1 ? dst.a : u_fix);
        ivec3 cs = ivec3(r, g, b), cd = dst.rgb, o;
        for (int k = 0; k < 3; k++) {
            int va = blendsel(u_blend.x, cs[k], cd[k]), vb = blendsel(u_blend.y, cs[k], cd[k]), vd = blendsel(u_blend.w, cs[k], cd[k]);
            o[k] = (((va - vb) * cc) >> 7) + vd;
        }
        if (u_colclamp != 0) o = clamp(o, 0, 255); else o = o & 255;
        r = o.r; g = o.g; b = o.b;
    }
    o0 = vec4(vec3(r, g, b) / 255.0, float(oa) / 255.0);
    o1 = vec4(0.0);
})";

// The light: shade where things stand close together (from the depth of the picture itself: under caps, between bodies, where feet stand on the grass), glow around what is bright, more
// depth in the middle tones, and colours in three moods. u_near: the picture small and soft
static const char* kLightFS = R"(#version 330 core
in vec2 v_uv; out vec4 o; uniform sampler2D u_tex, u_z, u_near; uniform vec2 u_px; uniform int u_taps, u_real; uniform vec4 u_a, u_b; uniform vec3 u_dark, u_lit; uniform int u_show; uniform float u_far; uniform vec4 u_rain; uniform vec4 u_film; uniform int u_style; uniform sampler2D u_lamp; uniform vec3 u_glow; uniform int u_spread;
float hash(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
float h1(vec2 p) { vec3 q = fract(vec3(p.xyx) * .1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
uniform vec4 u_wb[4]; uniform vec3 u_eye; uniform vec2 u_win;
// The rain falls in the ballpark, not on the lens: sheets of it stand every fifteen feet, across and along, and every drop has its place there. The camera moves through them, what stands in front hides what is behind it
vec3 ray_(vec2 uv) { vec2 at = uv * u_win; vec4 n = u_wb[0] * at.x + u_wb[1] * at.y + u_wb[3] + u_wb[2] * 1.0e9; return normalize(n.xyz / n.w - u_eye); }
float rain(vec2 uv) {
    vec2 at = uv * u_win; vec4 a = u_wb[0] * at.x + u_wb[1] * at.y + u_wb[3], n = a + u_wb[2] * 1.0e9; vec3 r = normalize(n.xyz / n.w - u_eye); float z = texture(u_z, uv).r * 4294967296.0, stop = 1.0e6; vec3 hit = vec3(0.0); if (z > 0.0 && z < 4294900000.0) { vec4 b = a + u_wb[2] * z; hit = b.xyz / b.w; stop = length(hit - u_eye); }
    float F = length(ray_(vec2(.5, .6)) - ray_(vec2(.5, .5))) * 10.0, Z = exp2(clamp(floor(log2(.80 / max(F, .02)) + .5), 0.0, 4.0)), S = 72.0 * Z, sum = 0.0, wide_ = F * u_px.y;      // (through a long lens: the drops further away, not wide smears of the nearest ones)
    for (int k = 0; k < 2; k++) {
        float ra = k == 0 ? r.x : r.z, e = k == 0 ? u_eye.x : u_eye.z, w = smoothstep(.22, .62, abs(ra)), dir = sign(ra); if (w <= 0.0) continue; float first = dir > 0.0 ? floor(e / S) + 1.0 : ceil(e / S) - 1.0, last = 7.0 * S / abs(ra);
        for (int i = 0; i < 7; i++) {
            float X = (first + dir * float(i)) * S, t = (X - e) / ra; if (t > stop || t < 14.0 * Z) continue; vec3 P = u_eye + r * t; vec2 q = vec2(k == 0 ? P.z : P.x, P.y); if (q.y < -4.0) continue; float h = h1(vec2(X * .137, float(k) * 7.0 + 1.0)); q.x += q.y * .055;
            float col = q.x / 5.5 + h * 977.0, c = floor(col), v = h1(vec2(c, h * 63.0)), y = (q.y + u_rain.z * (330.0 + 90.0 * v)) / 64.0 + v * 17.0, row = floor(y), f = fract(y), on = step(.30, h1(vec2(c + h * 311.0, row))), x = abs(fract(col) - .15 - .7 * h1(vec2(row, c))) * 5.5, px = t * wide_, th = .075;
            sum += on * smoothstep(th + px, 0.0, x) * min(1.0, (th * 2.2) / (th + px)) * smoothstep(0.0, .05, f) * smoothstep(.36, .16, f) * smoothstep(14.0, 60.0, t / Z) * smoothstep(6.0, 2.5, th / px) * smoothstep(last, last * .55, t) * w;
        }
    }
    if (stop < 900.0 && hit.y < 6.0) { vec2 g = hit.xz / 7.0, c = floor(g); float when = u_rain.z * 2.6 + h1(c) * 9.0, turn = floor(when), f = fract(when); vec2 m = c + .25 + .5 * vec2(h1(c + turn), h1(c.yx + turn * 1.7)); float d = length(g - m) * 7.0, live = step(.55, h1(c * 1.3 + turn)); sum += live * smoothstep(.55, .0, abs(d - f * 2.4)) * (1.0 - f) * .55 * smoothstep(900.0, 250.0, stop); }      // and where it hits the ground
    return min(sum, 1.4);
}
float shade(vec2 uv) {
    float z = texture(u_z, uv).r; if (z <= 0.0) return 0.0; float a = hash(gl_FragCoord.xy) * 6.2831853, s = 0.0, n = 0.0, R = u_a.x;
    vec2 dx = vec2(u_px.x * 2.0, 0.0), dy = vec2(0.0, u_px.y * 2.0); float l = texture(u_z, uv - dx).r, r = texture(u_z, uv + dx).r, u = texture(u_z, uv - dy).r, d = texture(u_z, uv + dy).r;
    vec2 g = vec2(abs(r - z) < abs(z - l) ? r - z : z - l, abs(d - z) < abs(z - u) ? d - z : z - u) / 2.0;                 // how the surface itself runs
    float ground = smoothstep(0.35, 0.75, g.y / z / u_px.y); if (ground >= 1.0) return 0.0;        // the field: what lies on it (lines, shadows, the edge of the grass) floats a little above it and would get an outline
    for (int i = 0; i < u_taps; i++) { float k = (float(i) + 0.5) / float(u_taps), q = R * sqrt(k), t = a + float(i) * 2.3999632; vec2 off = vec2(cos(t), sin(t)) * q; float zi = texture(u_z, uv + off * u_px).r, want = z + dot(g, off), e = (zi - want) / z; if (zi > 0.0) { s += smoothstep(0.0055, 0.017, e) * (1.0 - smoothstep(0.035, 0.11, e)); n += 1.0; } }
    return n > 0.0 ? s / n * (1.0 - ground) : 0.0;
}
// a lamp seen through a lens: a bright core, a wide halo, a long thin streak to both sides and a faint second picture of it on the other side of the middle
vec3 wide_(vec2 uv, float lod) { vec2 e = u_px * exp2(lod + 1.0); return (textureLod(u_lamp, uv + e * vec2(.5, .25), lod).rgb + textureLod(u_lamp, uv + e * vec2(-.25, .5), lod).rgb + textureLod(u_lamp, uv + e * vec2(-.5, -.25), lod).rgb + textureLod(u_lamp, uv + e * vec2(.25, -.5), lod).rgb) * .25; }
float board(vec2 uv, float lod) { vec2 e = u_px * exp2(lod + 2.0); return (textureLod(u_lamp, uv + e * vec2(.5, .25), lod).a + textureLod(u_lamp, uv + e * vec2(-.25, .5), lod).a + textureLod(u_lamp, uv + e * vec2(-.5, -.25), lod).a + textureLod(u_lamp, uv + e * vec2(.25, -.5), lod).a) * .25; }
vec3 near_(vec2 uv, float lod) { vec2 e = u_px * exp2(lod + 2.0); return (textureLod(u_near, uv + e * vec2(.5, .25), lod).rgb + textureLod(u_near, uv + e * vec2(-.25, .5), lod).rgb + textureLod(u_near, uv + e * vec2(-.5, -.25), lod).rgb + textureLod(u_near, uv + e * vec2(.25, -.5), lod).rgb) * .25; }      // (four places instead of one: the dots of the small picture are large, and what is bright jumped from one to the next)
vec3 lamps(vec2 uv) {
    vec3 g = wide_(uv, 1.0) * .30 + wide_(uv, 2.0) * .34 + wide_(uv, 3.0) * .42 + wide_(uv, 4.0) * .60 + wide_(uv, 5.0) * .95 + wide_(uv, 6.0) * 1.25; float j = hash(gl_FragCoord.xy) - .5;
    vec3 s = vec3(0.0); for (int i = -9; i <= 9; i++) { float x = (float(i) + j) * .011; s += textureLod(u_lamp, uv + vec2(x, 0.0), 2.0).rgb * exp(-abs(x) * 26.0); }
    vec2 m = 1.0 - uv; vec3 b = wide_(m, 3.0) * vec3(.05, .075, .12) + wide_(.5 + (m - .5) * .55, 4.0) * vec3(.10, .06, .03);
    float a = board(uv, 1.0) * .30 + board(uv, 2.0) * .34 + board(uv, 3.0) * .36 + board(uv, 4.0) * .30; vec3 of = a > .002 ? near_(uv, 3.0) : vec3(0.0); of = mix(vec3(1.0), of / max(max(of.r, max(of.g, of.b)), .05), .45);
    return (g * u_glow.y + s * vec3(.80, .88, 1.0) * .10 + b + of * a * .26 * u_glow.y) * u_glow.x;
}
// the looks: what film and old television do to a picture
vec3 style(vec3 q) {
    const vec3 W = vec3(.299, .587, .114); float l = dot(q, W); vec3 s = q * q * (3.0 - 2.0 * q);
    if (u_style == 1) { q = mix(q, s, .35); l = dot(q, W); q = mix(vec3(l), q, .92) + mix(vec3(-.010, .012, .030), vec3(.038, .012, -.030), smoothstep(.15, .75, l)); q = .022 + q * .962; }
    else if (u_style == 2) { q = mix(q, s, .22); l = dot(q, W); float m = max(q.r, max(q.g, q.b)) - min(q.r, min(q.g, q.b)); q = mix(vec3(l), q, 1.0 + .42 * (1.0 - m)); }
    else if (u_style == 3) { q = mix(vec3(l), q, .84); q = .055 + q * .895; q *= vec3(1.035, 1.0, .925); q = mix(q, q * q * (3.0 - 2.0 * q), .12); }
    else if (u_style == 4) { q = mix(q, s, .18); q *= mix(vec3(.96, .95, 1.02), vec3(1.10, 1.01, .84), smoothstep(.05, .7, l)); l = dot(q, W); q = mix(vec3(l), q, 1.06); }
    else if (u_style == 5) { q = mix(q, s, .28); q *= mix(vec3(.90, .98, 1.12), vec3(.97, 1.0, 1.045), smoothstep(.1, .8, l)); l = dot(q, W); q = mix(vec3(l), q, .90); }
    else { l = dot(q, vec3(.35, .53, .12)); q = vec3(mix(l, l * l * (3.0 - 2.0 * l), .5)); }
    return clamp(q, 0.0, 1.0);
}
void main() {
    if (u_spread != 0) { o = vec4(lamps(v_uv), 1.0); return; }
    vec4 c = texture(u_tex, v_uv); vec3 q = c.rgb; float ao = u_a.y > 0.0 ? shade(v_uv) : 0.0; if (u_far > 0.0) ao *= smoothstep(u_far * .9, u_far * 1.3, texture(u_z, v_uv).r); vec3 soft4 = near_(v_uv, 2.0), wide = near_(v_uv, 4.0); const vec3 W = vec3(.299, .587, .114);
    q *= 1.0 - u_a.y * min(1.0, ao * 1.7) * (1.0 - .45 * smoothstep(.5, 1.0, dot(q, W)));
    float l = dot(q, W); q += (l - dot(wide, W)) * u_a.z * (1.0 - abs(l * 2.0 - 1.0) * .6);                                                                 // more depth between light and dark of a whole region
    vec3 glow = max(vec3(0.0), soft4 - .86) * .7 + max(vec3(0.0), wide - .82) * .6; q = 1.0 - (1.0 - clamp(q, 0.0, 1.0)) * (1.0 - clamp(glow * u_a.w, 0.0, 1.0));
    q = mix(q, q * q * (3.0 - 2.0 * q), u_b.x); l = dot(q, W); q *= mix(u_dark, u_lit, smoothstep(.05, .8, l)); float mx = max(q.r, max(q.g, q.b)), mn = min(q.r, min(q.g, q.b)); q = mix(vec3(dot(q, W)), q, 1.0 + u_b.y * (1.0 - (mx - mn)));
    q = pow(clamp(q, 0.0, 1.4), vec3(u_b.z)); q = mix(q, .74 + .26 * (1.0 - exp(-(q - .74) / .26)), step(.74, q)); if (u_rain.x > .5) q += (vec3(.72, .77, .84) - q * .5) * min(1.0, rain(v_uv)) * u_rain.w; if (u_glow.x > 0.0) { vec3 g = texture(u_lamp, v_uv).rgb; g += (hash(gl_FragCoord.xy + 7.0) - .5) * .008; q = 1.0 - (1.0 - clamp(q, 0.0, 1.0)) * (1.0 - clamp(g, 0.0, .96)); }
    if (u_real != 0) {      // as a camera sees it: the green of a lawn is mostly yellow and grey, clay is brown and not orange, strong colours give way in bright light, black is never quite black
        q = clamp(q, 0.0, 1.0); l = dot(q, W); float big = max(q.r, max(q.g, q.b)), lo = min(q.r, min(q.g, q.b)), sat = (big - lo) / max(big, .001);
        float green = clamp((q.g - max(q.r, q.b)) / max(big, .001) * 3.2, 0.0, 1.0), warm = clamp((q.r - q.g) / max(big, .001) * 2.2, 0.0, 1.0) * clamp((q.g - q.b) / max(big, .001) * 4.0, 0.0, 1.0), sky = clamp((q.b - q.r) / max(big, .001) * 2.4, 0.0, 1.0) * smoothstep(.35, .7, l);
        vec3 g = q; g = mix(g, vec3(l) + (g - l) * vec3(.66, .70, .78) + vec3(.022, .002, -.014), green * .80); g = mix(g, vec3(l) + (g - l) * .80, warm * .55); g = mix(g, vec3(l) + (g - l) * .74, sky * .8); g = mix(g, vec3(l) + (g - l) * .86, smoothstep(.45, .9, sat) * (1.0 - green)); q = max(vec3(0.0), g) * (l / max(dot(g, W), .001));
        q *= .955; q = mix(q, q * q * (3.0 - 2.0 * q), .30); q = mix(q, .70 + .30 * (1.0 - exp(-(q - .70) / .30)), step(.70, q)); l = dot(q, W); q = mix(q, vec3(l), .30 * smoothstep(.62, 1.0, l)); q = .012 + q * .978;      // a little less light than the console gave it, a soft shoulder so that uniforms keep their folds, whites without colour
    }
    if (u_style > 0) q = mix(q, style(clamp(q, 0.0, 1.0)), u_film.x);
    if (u_film.y > 0.0) { vec2 e = (v_uv - .5) * vec2(1.0, .86); q *= 1.0 - u_film.y * .85 * smoothstep(.10, .62, dot(e, e) * 1.55); }
    if (u_film.z > 0.0) { vec2 g = floor(v_uv / u_px / max(1.0, .00093 / u_px.y)) + u_film.w * vec2(37.0, 17.0); float n = h1(g) + h1(g + 71.3) - 1.0, l_ = dot(q, W); q += n * u_film.z * .17 * (.35 + .65 * (1.0 - abs(l_ * 2.0 - .9))); }
    if (u_show == 1) q = vec3(1.0 - ao); if (u_show == 2) q = texture(u_lamp, v_uv).rgb;  o = vec4(q, c.a);
})";
// The camera's depth of field while somebody bats, as television has it: everything behind the infield goes out of focus and its lights become discs, the field and the men stay sharp.
// Only lamps and the sky, as far out of focus as anything can be, grow into bright discs (glow). The white letters of a scoreboard did too, and the ball got lost in front of that bright smear: what is nearer and white is toned down a little instead.
// First the picture at half the size with how far each place is out of focus (nothing in front takes part), then discs, then over the sharp one.
// The lamps on the towers, alone: what is bright and stands high above the field. Their light spreads in the lens (kLightFS)
static const char* kLampFS = R"(#version 330 core
in vec2 v_uv; out vec4 o; uniform sampler2D u_tex, u_z; uniform vec2 u_px; uniform vec4 u_wb[4]; uniform vec2 u_win; uniform vec4 u_board[8]; uniform int u_boards;
void main() {
    vec3 c = vec3(0.0); float board = 0.0; for (int i = 0; i < 4; i++) { vec2 q = v_uv + (vec2(i & 1, i >> 1) - .5) * 2.0 * u_px; float z = texture(u_z, q).r * 4294967296.0; vec2 s = q * u_win; if (z >= 4294900000.0 || s.y > 446.0) continue; vec4 p = u_wb[0] * s.x + u_wb[1] * s.y + u_wb[2] * z + u_wb[3]; vec3 w = p.xyz / p.w;
        bool on = false; for (int k = 0; k < u_boards; k++) on = on || (abs(dot(w, u_board[k * 2].xyz) - u_board[k * 2].w) < 9.0 && length(w - u_board[k * 2 + 1].xyz) < u_board[k * 2 + 1].w); if (z > 0.0 && on) { vec3 b = texture(u_tex, q).rgb; board += smoothstep(.22, .80, max(b.r, max(b.g, b.b))); }      // (the video board: a small soft glow, no star)
        if (z > 0.0 && length(w.xz - 1450.0) < 6300.0) continue; vec3 t = texture(u_tex, q).rgb; c += vec3(1.0, .965, .90) * smoothstep(.60, .84, min(t.r, min(t.g, t.b))); }      // (they leave no trace in the depth: what is bright white where only the sky is)
    o = vec4(c * .25, board * .25);
})";
static const char* kLensFS = R"(#version 330 core
in vec2 v_uv; out vec4 o; uniform sampler2D u_tex, u_z, u_half; uniform vec2 u_px; uniform vec4 u_wb[4]; uniform vec3 u_eye; uniform vec4 u_f; uniform vec2 u_win; uniform vec3 u_d; uniform float u_size; uniform int u_step; uniform vec2 u_ph;      // the photo mode: how far away it is sharp, how fast it gets out of focus from there on
float focus(vec2 uv) {                                    // 0 sharp .. 1
    float z = texture(u_z, uv).r * 4294967296.0; if (z >= 4294900000.0) return 0.0; vec2 s = uv * u_win; vec4 p = u_wb[0] * s.x + u_wb[1] * s.y + u_wb[2] * z + u_wb[3]; vec3 d = p.xyz / p.w - u_eye;
    float l = length(d); if (dot(d, u_f.xyz) < 0.0 || z <= 0.0) l = 30000.0; if (u_ph.x > 0.0) { float k = u_ph.y * (1.0 / u_ph.x - 1.0 / max(l, 1.0)); return clamp(k > 0.0 ? k - .03 : (-k - .06) * .6, 0.0, 1.0); } return u_f.w * (.42 * smoothstep(u_d.x, u_d.y, l) + .58 * smoothstep(u_d.y, u_d.z, l));
}
void main() {
    if (u_step == 0) { vec3 c = vec3(0.0); float w = 0.0; for (int i = 0; i < 4; i++) { vec2 q = v_uv + (vec2(i & 1, i >> 1) - .5) * u_px; float f = focus(q); c += texture(u_tex, q).rgb * f; w += f; } o = vec4(w > 0.0 ? c / w : vec3(0.0), w * .25); return; }
    if (u_step == 1) {
        float R = u_size; vec2 asp = vec2(9.0 / 16.0, 1.0); vec4 s = vec4(0.0); float full = 0.0;
        for (int i = 0; i < 84; i++) { float k = sqrt((float(i) + .5) / 84.0), a = float(i) * 2.3999632; vec4 t = texture(u_half, v_uv + vec2(cos(a), sin(a)) * k * R * asp); float in_ = smoothstep(k - .12, k + .02, t.a); float l = dot(t.rgb, vec3(.3, .59, .11)), glow = u_ph.x > 0.0 ? 1.0 : smoothstep(.90, .99, t.a / max(u_f.w, .01)), w = in_ * t.a * (1.0 + 16.0 * l * l * l * l * glow) * mix(.75, 1.3, k * k); s += vec4(t.rgb * (1.0 - .38 * (1.0 - glow) * smoothstep(.45, .85, l)) * w, w); }
        o = s.a > 0.0 ? vec4(s.rgb / s.a, 1.0) : vec4(0.0); return;
    }
    vec4 c = texture(u_tex, v_uv); float f = focus(v_uv); vec4 b = texture(u_half, v_uv) * .28; float bs = max(1.0, u_size * 110.0); for (int i = 0; i < 8; i++) { float a = float(i) * .7853982; b += texture(u_half, v_uv + vec2(cos(a), sin(a)) / vec2(textureSize(u_half, 0)) * bs * (i % 2 == 0 ? 1.0 : 1.8)) * .09; } b.rgb /= max(b.a, .01); o = vec4(mix(c.rgb, b.rgb, smoothstep(.02, .22, f) * step(.01, b.a)), c.a);
})";
static const char* kCopyVS = R"(#version 330 core
uniform vec4 u_rect;
out vec2 v_uv;
void main() { vec2 c = vec2(gl_VertexID & 1, gl_VertexID >> 1); gl_Position = vec4(c * 2.0 - 1.0, 0.0, 1.0); v_uv = c; })";
static const char* kCopyFS = R"(#version 330 core
uniform sampler2D u_tex; uniform float u_depth;
in vec2 v_uv; out vec4 o;
void main() { o = texture(u_tex, v_uv); gl_FragDepth = u_depth; })";
static const char* kDateFS = R"(#version 330 core
uniform sampler2D u_tex; uniform int u_datm;
out vec4 o;
void main() { int a = int(texelFetch(u_tex, ivec2(gl_FragCoord.xy), 0).a * 255.0 + 0.5); if (((a >> 7) & 1) != u_datm) discard; o = vec4(0.0); })";
static const char* kDepthFS = R"(#version 330 core
uniform sampler2D u_tex;
in vec2 v_uv; out vec4 o;
void main() { o = vec4(0.0); gl_FragDepth = texture(u_tex, v_uv).r; })";

enum { U_TEX, U_DST, U_TME, U_FST, U_IIP, U_FGE, U_TFX, U_TCC, U_BIL, U_TSIZE, U_WRAP, U_REGION, U_HS, U_HW, U_ATST, U_AREF, U_APASS,
       U_FOGCOL, U_FBA, U_BLEND, U_FIX, U_BMODE, U_DATE, U_COLCLAMP, U_ZMAX, U_MAT, U_NEW, U_LIED, U_COUNT };
static const char* kUniNames[U_COUNT] = {"u_tex", "u_dst", "u_tme", "u_fst", "u_iip", "u_fge", "u_tfx", "u_tcc", "u_bil", "u_tsize", "u_wrap",
    "u_region", "u_hs", "u_hw", "u_atst", "u_aref", "u_apass", "u_fogcol", "u_fba", "u_blend", "u_fix", "u_bmode", "u_date", "u_colclamp", "u_zmax", "u_mat", "u_new", "u_lied"};
#include <unordered_map>
#include <unordered_set>

static GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[4096]; glGetShaderInfoLog(s, sizeof log, nullptr, log); fprintf(stderr, "[gpu] shader error: %s\n", log); return 0; }
    return s;
}
static bool s_making = false;                                             // this is the second start that only makes the programs (gpu_programs)
static GLuint link_(const char* vs, const char* fs, const char* gs) {
    GLuint v = compile(GL_VERTEX_SHADER, vs), f = compile(GL_FRAGMENT_SHADER, fs), g = gs ? compile(0x8DD9 /*GEOMETRY_SHADER*/, gs) : 0;
    if (!v || !f || (gs && !g)) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, v); glAttachShader(p, f); if (g) glAttachShader(p, g); if (s_making) if (const auto hint = (void (*)(GLuint, GLenum, GLint))SDL_GL_GetProcAddress("glProgramParameteri")) hint(p, 0x8257 /*PROGRAM_BINARY_RETRIEVABLE_HINT*/, 1); glLinkProgram(p);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[4096]; glGetProgramInfoLog(p, sizeof log, nullptr, log); fprintf(stderr, "[gpu] link error: %s\n", log); return 0; }
    return p;
}
// The finished programs, as this driver wrote them down (graphics_programs.bin, made by gpu_programs): good for this card, this driver and this build alone. What the driver doesn't take is made from its text
static const char* const MADE = "graphics_programs.bin"; struct Made { u32 kind = 0; std::vector<char> code; }; static std::map<u64, Made> s_made; static std::vector<std::pair<u64, GLuint>> s_to_keep;
static std::string made_for() { const char* const r = (const char*)glGetString(GL_RENDERER), * const d = (const char*)glGetString(GL_VERSION); return std::string(r ? r : "") + " | " + (d ? d : "") + " | " MVP_VERSION " " __DATE__ " " __TIME__ "\n"; }
static u64 text_key(const char* vs, const char* fs, const char* gs) { u64 h = 1469598103934665603ull; for (const char* p : {vs, fs, gs ? gs : ""}) { for (; *p; p++) h = (h ^ (u8)*p) * 1099511628211ull; h = (h ^ 1) * 1099511628211ull; } return h; }
static bool made_read(bool whole) {                                       // is there one that fits? whole: and take it into the memory
    FILE* f = std::fopen(MADE, "rb"); if (!f) return false; char l[600] = {}; bool ok = std::fgets(l, sizeof l, f) && made_for() == l; u32 n = 0; ok = ok && std::fread(&n, 4, 1, f) == 1 && n && n < 64;
    for (u32 i = 0; whole && ok && i < n; i++) { struct { u64 key; u32 kind, size; } h{}; Made m; ok = std::fread(&h, sizeof h, 1, f) == 1 && h.size && h.size < (64u << 20); if (!ok) break; m.kind = h.kind; m.code.resize(h.size); ok = std::fread(m.code.data(), 1, h.size, f) == h.size; if (ok) s_made[h.key] = std::move(m); }
    std::fclose(f); return ok;
}
static bool made_write() {
    const auto get = (void (*)(GLuint, GLsizei, GLsizei*, GLenum*, void*))SDL_GL_GetProcAddress("glGetProgramBinary"); if (!get) return false; const std::string tmp = std::string(MADE) + ".new"; FILE* f = std::fopen(tmp.c_str(), "wb"); if (!f) return false;
    const std::string l = made_for(); const u32 n = (u32)s_to_keep.size(); bool ok = n && std::fwrite(l.data(), 1, l.size(), f) == l.size() && std::fwrite(&n, 4, 1, f) == 1;
    for (auto& p : s_to_keep) { GLint len = 0; glGetProgramiv(p.second, 0x8741 /*PROGRAM_BINARY_LENGTH*/, &len); std::vector<char> b((size_t)std::max(len, 0)); GLsizei got = 0; GLenum kind = 0; if (len > 0) get(p.second, len, &got, &kind, b.data()); struct { u64 key; u32 kind, size; } h{p.first, (u32)kind, (u32)got}; ok = ok && got > 0 && std::fwrite(&h, sizeof h, 1, f) == 1 && std::fwrite(b.data(), 1, (size_t)got, f) == (size_t)got; }
    ok = !std::fclose(f) && ok; std::remove(MADE); return ok && !std::rename(tmp.c_str(), MADE);
}
static GLuint made_take(u64 key) {
    static bool read = false; if (!read) { read = true; made_read(true); } const auto i = s_made.find(key); if (i == s_made.end()) return 0; const Made m = std::move(i->second); s_made.erase(i);
    const auto set = (void (*)(GLuint, GLenum, const void*, GLsizei))SDL_GL_GetProcAddress("glProgramBinary"); if (!set) return 0; const GLuint p = glCreateProgram(); set(p, m.kind, m.code.data(), (GLsizei)m.code.size());
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok); while (glGetError() != GL_NO_ERROR) {} static int told = 0; if (!ok && !told++) rlog("gpu", "the driver does not take the finished programs"); return ok ? p : 0;
}
static GLuint link_prog(const char* vs, const char* fs, const char* gs = nullptr) {      // (what a driver refuses once it is not asked for again: that would be tried with every picture)
    static std::set<std::pair<const void*, const void*>> bad; const std::pair<const void*, const void*> k{vs, fs}; if (bad.count(k)) return 0; const u64 key = text_key(vs, fs, gs); if (!s_making) if (const GLuint p = made_take(key)) return p; const GLuint p = link_(vs, fs, gs); if (!p) bad.insert(k); else if (s_making) s_to_keep.push_back({key, p}); return p;
}
static void tex_nearest(GLuint t) {
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

// Where a program keeps a number: asked for once. The driver of a graphics card has to stop its own thread to answer such a question, and there were seventy of them in every picture (name: always a literal)
static GLint uloc(GLuint prog, const char* name) { static std::unordered_map<u64, GLint> known; const u64 k = (u64)(uintptr_t)name << 16 ^ prog; auto i = known.find(k); if (i != known.end()) return i->second; return known[k] = glGetUniformLocation(prog, name); }
// Grass, dirt and the people in the stands are four large pictures (115 MB), and all of them were read, unpacked and given to the graphics card for the very first picture of the game: the title stood still for
// up to a second. Now they are unpacked on the thread that reads the disc, and the card gets them in pieces behind the title, 4 MB with each picture of the game. (A recording that is played back has no
// title, and a mod may have other pictures: read when they are needed, as before)
bool png_load(const std::string&, std::vector<u32>&, int&, int&); struct Unpacked { std::vector<u32> px; int w = 0, h = 0, row = 0; GLuint t = 0; }; static std::map<std::string, Unpacked> s_unpacked; static std::mutex s_unpacked_mx;
static bool picture_whole(Unpacked& u, int rows) {                          // some more rows of it. True: that was all
    const int n = std::min(rows, u.h - u.row); if (!u.t) { glGenTextures(1, &u.t); glBindTexture(GL_TEXTURE_2D, u.t); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, u.w, u.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); } else glBindTexture(GL_TEXTURE_2D, u.t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, u.row, u.w, n, GL_RGBA, GL_UNSIGNED_BYTE, u.px.data() + (size_t)u.row * u.w); u.row += n; if (u.row < u.h) return false; u.px = {}; glGenerateMipmap(GL_TEXTURE_2D); return true;
}
static int picture_get(const std::string& f, GLuint& t) {                   // the texture, bound, with smaller copies of itself. 0: not yet, 1: here it is, -1: there is none
    extern u64 g_gs_frame; static u64 last = 0; std::lock_guard<std::mutex> l(s_unpacked_mx); auto i = s_unpacked.find(f);
    if (i == s_unpacked.end()) { Unpacked u; if (!png_load(f, u.px, u.w, u.h)) return -1; picture_whole(u, u.h); t = u.t; return 1; }
    Unpacked& u = i->second; const bool title = g_gs_frame < 400; if (title && (g_gs_frame < 30 || g_gs_frame == last)) return 0; last = g_gs_frame;
    if (!picture_whole(u, title ? std::max(1, (1 << 20) / std::max(1, u.w)) : u.h)) return 0; t = u.t; s_unpacked.erase(i); return 1;
}
void gpu_pictures_ahead() {
    extern std::string g_ground_dir; if (g_gpu_api != GPU_API_GL || g_ground_dir.empty() || std::getenv("MVP_OLDGROUND")) return; std::vector<std::thread> v;
    for (const char* n : {"ground_grass.png", "ground_dirt.png", "crowd_mask.png", "crowd_form.png"}) { if (n[0] == 'c' && !crowd_on()) continue; v.emplace_back([f = g_ground_dir + n] { Unpacked u; if (!png_load(f, u.px, u.w, u.h)) return; std::lock_guard<std::mutex> l(s_unpacked_mx); s_unpacked[f] = std::move(u); }); }
    for (auto& t : v) t.join();
}
struct GLBackend : GpuBackend {
    GLuint date_prog = 0, depth_prog = 0, nfbo = 0, ncol = 0, ndepth = 0, nw_alloc = 0, nh_alloc = 0;
    GLuint prog = 0, copy_prog = 0, vao = 0, vbo = 0, fbo = 0, col = 0, depth = 0, dst = 0, empty_tex = 0;
    int w = 0, h = 0, scale = 1, scx = 1, nw = 0, nh = 0;
    std::vector<GLuint> free_later;
    // Pictures that change all the time (the ticker, the bug's animations): a new texture each time and the old one deleted made NVIDIA's driver wait for the graphics card, 7 ms of every such
    // picture in a player's logs. So a texture given back is kept for a while and takes the next picture of its size, its pixels go through a buffer the driver may read later
    static constexpr GLenum GL_UNPACK_BUF = 0x88EC;      // GL_PIXEL_UNPACK_BUFFER
    struct Kept { GLuint t; int w, h; u64 at; }; std::vector<Kept> pool; std::unordered_map<GLuint, std::pair<int, int>> made; GLuint unpack[3] = {0, 0, 0}; int unpack_n = 0;
    struct Prog { GLuint p = 0; GLint u[U_COUNT], ul[8], um[5]; } P[6]; int cur = 0; GLint u[U_COUNT];      // 0 as it comes, 1 for the men: with rounder bodies
    void pick(int i) { cur = i; prog = P[i].p; std::memcpy(u, P[i].u, sizeof u); std::memcpy(ul, P[i].ul, sizeof ul); std::memcpy(um[1], P[i].um, sizeof um[1]); }
    float aniso = 0;
    std::unordered_map<GLuint, int> mipped;   // textures whose mipmaps / filter state are set up, and how each goes on at its edges
    // What a batch needs is told to the driver only where it differs from the batch before: there are hundreds of them in a picture and twenty numbers for each
    struct Told { u32 v[4] = {}; int n = 0; } told[6][U_COUNT];
    bool news(int k, int n, const void* v) { Told& t = told[cur][k]; if (t.n == n && !std::memcmp(t.v, v, (size_t)n * 4)) return false; t.n = n; std::memcpy(t.v, v, (size_t)n * 4); return true; }
    void set_1i(int k, int a) { if (news(k, 1, &a)) glUniform1i(u[k], a); } void set_2i(int k, int a, int b) { const int v[2] = {a, b}; if (news(k, 2, v)) glUniform2i(u[k], a, b); } void set_4i(int k, int a, int b, int c, int d) { const int v[4] = {a, b, c, d}; if (news(k, 4, v)) glUniform4i(u[k], a, b, c, d); }
    void set_1f(int k, float a) { if (news(k, 1, &a)) glUniform1f(u[k], a); } void set_2f(int k, float a, float b) { const float v[2] = {a, b}; if (news(k, 2, v)) glUniform2f(u[k], a, b); } void set_3f(int k, float a, float b, float c) { const float v[3] = {a, b, c}; if (news(k, 3, v)) glUniform3f(u[k], a, b, c); }

    const char* name() const override { return "OpenGL"; }
    bool init() {
        if (!gl::glCreateShader) return false;               // no GL loaded (SDL renderer fallback)
        {   GLint n = 0; glGetIntegerv(0x821D, &n); bool has = false; const char* (*name)(unsigned, unsigned) = (const char* (*)(unsigned, unsigned))SDL_GL_GetProcAddress("glGetStringi"); if (name) for (GLint i = 0; i < n; i++) { const char* e = name(0x1F03, (unsigned)i); has = has || (e && !std::strcmp(e, "GL_ARB_conservative_depth")); }
            clip_control = (void (*)(unsigned, unsigned))SDL_GL_GetProcAddress("glClipControl"); early = has && clip_control && !std::getenv("MVP_NO_EARLYZ"); s_gentle = gentle_level(); if (s_gentle > 1) early = false; mid_init(); if (s_gentle) rlog("gpu", "careful with the driver (%d)", s_gentle); }
        std::string gvs = kGsVS, gfs = board_shader(wall_shader(crowd_shader(kGsFS))), ggs = kRoundGS;
        if (early) {
            gvs = swapped(gvs, "vec4(a_pos.xy, 0.0, 1.0)", "vec4(a_pos.xy, (a_pos.z + 16.0) / 4294967296.0, 1.0)"); ggs = swapped(ggs, "* 2.0 / u_scr.zw - 1.0, 0.0, 1.0);", "* 2.0 / u_scr.zw - 1.0, (s.z * back + 16.0) / 4294967296.0, 1.0);");
            gfs = swapped(gfs, "#version 330 core\n", "#version 330 core\n#extension GL_ARB_conservative_depth : enable\nlayout(depth_less) out float gl_FragDepth;\n");
            z_prog = link_prog(gvs.c_str(), "#version 330 core\n#extension GL_ARB_conservative_depth : enable\nlayout(depth_less) out float gl_FragDepth; noperspective in float v_z; void main() { gl_FragDepth = floor(max(0.0, v_z - 6.0 - v_z * 5e-7)) / 4294967296.0; }"); if (!z_prog) early = false;
            if (!early) { gvs = kGsVS; gfs = board_shader(wall_shader(crowd_shader(kGsFS))); ggs = kRoundGS; }
        }
        if (const char* own = std::getenv("MVP_FS")) { if (FILE* f = fopen(own, "rb")) { gfs.clear(); char b[4096]; for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0;) gfs.append(b, n); fclose(f); } else if (FILE* o = fopen(own, "wb")) { fwrite(gfs.data(), 1, gfs.size(), o); fclose(o); } }      // tests: the big shader from this file (written there first if there is none), to try what a part of it costs
        prog = link_prog(gvs.c_str(), gfs.c_str()); copy_prog = link_prog(kCopyVS, kCopyFS); depth_prog = link_prog(kCopyVS, kDepthFS); date_prog = link_prog(kCopyVS, kDateFS);
        if (!prog || !copy_prog || !depth_prog || !date_prog) return false;
        std::string vs = gvs; for (size_t k = 0; (k = vs.find("v_", k)) != std::string::npos; k += 2) vs[k] = 'g';       // (its results go through the other shader first)
        P[0].p = prog; P[1].p = s_gentle ? 0 : link_prog(vs.c_str(), gfs.c_str(), ggs.c_str());
        if (mid) mid_programs(gfs);
        if (early && win_z) { alpha_fs = swapped(alpha_only(gfs), "gl_FragDepth = z * (1.0 / 4294967296.0);", "gl_FragDepth = floor(max(0.0, z - 6.0 - z * 5e-7)) * (1.0 / 4294967296.0);"); P[5].p = alpha_fs.empty() ? 0 : link_prog(gvs.c_str(), alpha_fs.c_str()); rlog("gpu", "early depths with the test of the alpha: %s", P[5].p ? "on" : "OFF, no shader"); win_z = P[5].p != 0; }
        rlog("gpu", "hidden parts %s", early ? "are left out early" : mid ? "are left out early (the plain way)" : "are painted too");
        for (int j = 0; j < 6; j++) if (P[j].p) { Prog& q = P[j]; for (int i = 0; i < U_COUNT; i++) q.u[i] = uloc(q.p, kUniNames[i]); static const char* const A[8] = {"u_lights", "u_scr", "u_look", "u_clock", "u_hour_", "u_shade", "u_round", "u_sky"}, * const C[5] = {"u_men", "u_sl", "u_sx", "u_sy", "u_sb"}; for (int i = 0; i < 8; i++) q.ul[i] = uloc(q.p, A[i]); for (int i = 0; i < 5; i++) q.um[i] = uloc(q.p, C[i]); glUseProgram(q.p); glUniform1i(uloc(q.p, "u_grass"), 4); glUniform1i(uloc(q.p, "u_dirt"), 5); glUniform1i(uloc(q.p, "u_zt"), 7); glUniform1i(q.ul[5], 3); glUseProgram(0); }
        pick(0);
        glGenVertexArrays(1, &vao); glGenBuffers(1, &vbo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        const GLsizei st = GPU_VTX_FLOATS * sizeof(float);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, 0, st, (void*)0);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 4, GL_FLOAT, 0, st, (void*)(3 * sizeof(float)));
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 3, GL_FLOAT, 0, st, (void*)(7 * sizeof(float)));
        glEnableVertexAttribArray(3); glVertexAttribPointer(3, 2, GL_FLOAT, 0, st, (void*)(10 * sizeof(float)));
        glEnableVertexAttribArray(4); glVertexAttribPointer(4, 1, GL_FLOAT, 0, st, (void*)(12 * sizeof(float)));
        glEnableVertexAttribArray(5); glVertexAttribPointer(5, 4, GL_FLOAT, 0, st, (void*)(13 * sizeof(float)));
        glEnableVertexAttribArray(6); glVertexAttribPointer(6, 4, GL_FLOAT, 0, st, (void*)(17 * sizeof(float)));
        glBindVertexArray(0);
        u32 zero = 0;
        glGenTextures(1, &empty_tex);
        glBindTexture(GL_TEXTURE_2D, empty_tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &zero);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindTexture(GL_TEXTURE_2D, 0);
        return glGetError() == GL_NO_ERROR;
    }
    void set_target(int tw, int th, int wn, int hn, int sx, int sc) override {
        scale = sc; scx = sx; nw = wn; nh = hn; w = tw; h = th;
        if (!fbo) { glGenFramebuffers(1, &fbo); glGenTextures(1, &col); glGenTextures(1, &depth); glGenTextures(1, &dst); }
        glBindTexture(GL_TEXTURE_2D, col);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); tex_nearest(col);
        glBindTexture(GL_TEXTURE_2D, depth);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH32F_STENCIL8, w, h, 0, GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV, nullptr); tex_nearest(depth);
        glBindTexture(GL_TEXTURE_2D, dst);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); tex_nearest(dst);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, col, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) fprintf(stderr, "[gpu] target framebuffer incomplete\n");
        glViewport(0, 0, w, h);
        glDisable(GL_SCISSOR_TEST);
        glColorMask(1, 1, 1, 1); glDepthMask(1);
        glClearColor(0, 0, 0, 0); glClearDepth(0.0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glClearDepth(1.0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    void upload_target(const u32* px, int wn, int hn) override {
        GLuint t; glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, wn, hn, 0, GL_RGBA, GL_UNSIGNED_BYTE, px); tex_nearest(t);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glDisable(GL_SCISSOR_TEST); glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST);
        glColorMask(1, 1, 1, 1);
        glUseProgram(copy_prog);
        glUniform1i(uloc(copy_prog, "u_tex"), 0);
        glUniform1f(uloc(copy_prog, "u_depth"), 0.0f);
        glActiveTexture(GL_TEXTURE0);
        glBindVertexArray(vao);
        glViewport(0, 0, wn * scx, hn * scale);
        glBindTexture(GL_TEXTURE_2D, t);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glBindVertexArray(0); glUseProgram(0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteTextures(1, &t);
    }
    // native-size framebuffer for read-backs (the target is blitted down with nearest sampling)
    void native_fbo() {
        if (nfbo && (int)nw_alloc == nw && (int)nh_alloc == nh) return;
        if (!nfbo) { glGenFramebuffers(1, &nfbo); glGenTextures(1, &ncol); glGenTextures(1, &ndepth); }
        glBindTexture(GL_TEXTURE_2D, ncol);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, nw, nh, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); tex_nearest(ncol);
        glBindTexture(GL_TEXTURE_2D, ndepth);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH32F_STENCIL8, nw, nh, 0, GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV, nullptr); tex_nearest(ndepth);
        glBindTexture(GL_TEXTURE_2D, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, nfbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ncol, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, ndepth, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        nw_alloc = nw; nh_alloc = nh;
    }
    bool read_native(std::vector<u32>& c, std::vector<float>* d) override {
        GLuint src = fbo;
        if (scale > 1 || scx > 1) {
            native_fbo();
            glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, nfbo);
            glBlitFramebuffer(0, 0, w, h, 0, 0, nw, nh, GL_COLOR_BUFFER_BIT | (d ? GL_DEPTH_BUFFER_BIT : 0), GL_NEAREST);
            src = nfbo;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, src);
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        c.resize((size_t)nw * nh);
        glReadPixels(0, 0, nw, nh, GL_RGBA, GL_UNSIGNED_BYTE, c.data());
        if (d) { d->resize((size_t)nw * nh); glReadPixels(0, 0, nw, nh, GL_DEPTH_COMPONENT, GL_FLOAT, d->data()); }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return true;
    }
    // Reading a picture back at once makes the processor wait until the graphics card has drawn all of it: 9 to 18 ms on a Radeon RX 7900 XT, in the scenes where the game uses its finished picture as a texture in every frame.
    // Here the card copies it into a buffer when it gets there, and what is handed out is the copy from the picture before
    struct Late { GLuint buf = 0; u64 frame = 0; int w = 0, h = 0; } late[2]; int late_n = 0;
    bool read_native_late(std::vector<u32>& c) override {
        static const int P = 0x88EB /*GL_PIXEL_PACK_BUFFER*/; static const auto map = (void* (*)(unsigned, std::ptrdiff_t, std::ptrdiff_t, unsigned))SDL_GL_GetProcAddress("glMapBufferRange"); static const auto unmap = (unsigned char (*)(unsigned))SDL_GL_GetProcAddress("glUnmapBuffer"); if (!map || !unmap) return false;
        GLuint src = fbo; const std::ptrdiff_t n = (std::ptrdiff_t)nw * nh * 4;
        if (scale > 1 || scx > 1) { native_fbo(); glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, nfbo); glBlitFramebuffer(0, 0, w, h, 0, 0, nw, nh, GL_COLOR_BUFFER_BIT, GL_NEAREST); src = nfbo; }
        glBindFramebuffer(GL_FRAMEBUFFER, src); glPixelStorei(GL_PACK_ALIGNMENT, 4);
        Late& now = late[late_n]; late_n ^= 1; Late& old = late[late_n]; if (!now.buf) glGenBuffers(1, &now.buf);
        glBindBuffer(P, now.buf); glBufferData(P, n, nullptr, 0x88E1 /*GL_STREAM_READ*/); glReadPixels(0, 0, nw, nh, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); now.frame = g_gs_frame; now.w = nw; now.h = nh; glBindFramebuffer(GL_FRAMEBUFFER, 0);
        bool ok = old.buf && old.frame < g_gs_frame && g_gs_frame - old.frame <= 3 && old.w == nw && old.h == nh;
        if (ok) { glBindBuffer(P, old.buf); const void* p = map(P, 0, n, 1 /*GL_MAP_READ_BIT*/); ok = p != nullptr; if (p) { c.resize((size_t)nw * nh); std::memcpy(c.data(), p, (size_t)n); unmap(P); } }
        glBindBuffer(P, 0); return ok;
    }
    void write_native(const u32* c, const float* d) override {
        upload_target(c, nw, nh);
        if (!d) return;
        GLuint t; glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexImage2D(GL_TEXTURE_2D, 0, 0x822E /*GL_R32F*/, nw, nh, 0, GL_RED, GL_FLOAT, d); tex_nearest(t);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, w, h);
        glDisable(GL_SCISSOR_TEST); glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST); glDepthFunc(GL_ALWAYS); glDepthMask(1);
        glColorMask(0, 0, 0, 0);
        glUseProgram(depth_prog);
        glUniform1i(uloc(depth_prog, "u_tex"), 0);
        glActiveTexture(GL_TEXTURE0);
        glBindVertexArray(vao);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glBindVertexArray(0); glUseProgram(0);
        glColorMask(1, 1, 1, 1); glDisable(GL_DEPTH_TEST);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteTextures(1, &t);
    }
    unsigned tex_create(const u32* px, int tw, int th) override {
        extern u64 g_gs_frame; const bool small = px && (size_t)tw * th <= (1u << 20);
        if (small) for (size_t i = 0; i < pool.size(); i++) if (pool[i].w == tw && pool[i].h == th && g_gs_frame - pool[i].at >= 3) {
            const GLuint t = pool[i].t; pool.erase(pool.begin() + (long)i); if (!unpack[0]) glGenBuffers(3, unpack); const GLsizeiptr size = (GLsizeiptr)tw * th * 4;
            glBindBuffer(GL_UNPACK_BUF, unpack[unpack_n]); unpack_n = (unpack_n + 1) % 3; glBufferData(GL_UNPACK_BUF, size, nullptr, GL_STREAM_DRAW); glBufferData(GL_UNPACK_BUF, size, px, GL_STREAM_DRAW);
            glBindTexture(GL_TEXTURE_2D, t); glPixelStorei(GL_UNPACK_ALIGNMENT, 4); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, tw, th, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); glBindBuffer(GL_UNPACK_BUF, 0);
            tex_nearest(t); glBindTexture(GL_TEXTURE_2D, 0); return t;
        }
        GLuint t; glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        if (!small) while (glGetError() != GL_NO_ERROR) {}
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        tex_nearest(t); if (!small) if (const GLenum e = glGetError(); e != GL_NO_ERROR) { static int said = 0; if (said++ < 20) fprintf(stderr, "[art] the graphics driver didn't take a picture of %d x %d (texture %u): error %x\n", tw, th, t, (unsigned)e); }
        glBindTexture(GL_TEXTURE_2D, 0); if (small) made[t] = {tw, th};
        return t;
    }
    // Forgotten when it is really deleted, not when it is given back: batches still waiting may draw with it once more and note it down
    // again. The next texture then got the same number and was taken for one that has its mipmaps and filter: it was drawn without
    // any (broken, crawling lines on fences, seats and signs, more and more of them the longer the game ran).
    GLuint lamp_prog = 0, lamp_fbo = 0, lamp_tex = 0, glow_fbo = 0, glow_tex = 0; int lamp_w = 0, lamp_h = 0;
    float lamps_up(int qw, int qh) {                      // at night and in the evening: a small picture of the lamps alone; how strong they are, 0: none
        extern u64 g_gs_frame; int light_sky(), light_hour(); const float late = light_late(); const int hour = late > .3f ? std::max(1, light_hour()) : 0; if (hour == 0 || !g_settings.flares) return 0; const float* r = nullptr; for (int k = 0; k < s_cam_n && !r; k++) if (s_cams[k][GPU_PARK_MARK] == 1.f && std::fabs(s_cams[k][55]) > 1e-12f) r = s_cams[k];
        static float last[GPU_LIGHT_ROWS * 4]; static u64 at = 0; if (r) { std::memcpy(last, r, sizeof last); at = g_gs_frame; } else if (g_gs_frame - at > 2) return 0; r = last;
        if (!lamp_prog) { lamp_prog = link_prog(kCopyVS, kLampFS); glGenFramebuffers(1, &lamp_fbo); glGenTextures(1, &lamp_tex); glGenFramebuffers(1, &glow_fbo); glGenTextures(1, &glow_tex); } if (!lamp_prog) return 0; glActiveTexture(GL_TEXTURE0);
        if (lamp_w != qw || lamp_h != qh) { glBindTexture(GL_TEXTURE_2D, lamp_tex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, qw, qh, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, 0x2703); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); glBindFramebuffer(GL_FRAMEBUFFER, lamp_fbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, lamp_tex, 0); glBindTexture(GL_TEXTURE_2D, glow_tex); glTexImage2D(GL_TEXTURE_2D, 0, 0x881A /*RGBA16F*/, qw, qh, 0, GL_RGBA, GL_FLOAT, nullptr); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); glBindFramebuffer(GL_FRAMEBUFFER, glow_fbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, glow_tex, 0); lamp_w = qw; lamp_h = qh; }
        glBindFramebuffer(GL_FRAMEBUFFER, lamp_fbo); glViewport(0, 0, qw, qh); glUseProgram(lamp_prog); auto at_ = [&](const char* n) { return uloc(lamp_prog, n); }; glUniform1i(at_("u_tex"), 0); glUniform1i(at_("u_z"), 1); glUniform2f(at_("u_px"), 1.f / w, 1.f / h); glUniform2f(at_("u_win"), (float)w / scx, (float)h / scale); glUniform4fv(at_("u_wb"), 4, r + 44); { float q[8][4] = {}; const int n = board_planes(q); glUniform1i(at_("u_boards"), n); glUniform4fv(at_("u_board"), 8, q[0]); }
        glActiveTexture(GL_TEXTURE0 + 1); glBindTexture(GL_TEXTURE_2D, depth); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, dst); glBindVertexArray(vao); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4); glBindTexture(GL_TEXTURE_2D, lamp_tex); glGenerateMipmap(GL_TEXTURE_2D);
        if (std::getenv("MVP_LITLOG")) { std::vector<u32> px((size_t)qw * qh); glReadPixels(0, 0, qw, qh, GL_RGBA, GL_UNSIGNED_BYTE, px.data()); size_t n = 0; for (u32 c : px) n += (c & 255) > 60; fprintf(stderr, "[lamps] %zu of %zu dots\n", n, px.size()); }
        const float strong = (late < 1 ? .8f * std::clamp((late - .3f) / .7f, 0.f, 1.f) : .8f + .7f * (late - 1)) * g_settings.flares * .01f; auto lt = [&](const char* n) { return uloc(light_prog, n); };      // spread in the small picture: the large one reads it once
        glBindFramebuffer(GL_FRAMEBUFFER, glow_fbo); glUseProgram(light_prog); glUniform1i(lt("u_spread"), 1); glUniform1i(lt("u_lamp"), 6); glUniform1i(lt("u_near"), 2); glActiveTexture(GL_TEXTURE0 + 2); glBindTexture(GL_TEXTURE_2D, near_tex); glUniform2f(lt("u_px"), 1.f / w, 1.f / h); glUniform3f(lt("u_glow"), strong, light_sky() == 2 ? 2.1f : light_sky() == 3 ? 1.5f : 1.f, 0);
        glActiveTexture(GL_TEXTURE0 + 6); glBindTexture(GL_TEXTURE_2D, lamp_tex); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4); glBindTexture(GL_TEXTURE_2D, glow_tex); glActiveTexture(GL_TEXTURE0); glUniform1i(lt("u_spread"), 0); return strong;
    }
    GLuint light_prog = 0, light_fbo = 0, near_fbo = 0, near_tex = 0; int near_w = 0, near_h = 0;
    GLuint lens_prog = 0, half_tex[2] = {}, half_fbo[2] = {}; int half_w = 0, half_h = 0; float lens_now = 0, rain_cam[GPU_LIGHT_ROWS * 4] = {}, lens_cam[GPU_LIGHT_ROWS * 4] = {}, lens_e[3] = {}; bool lens_back = false; float lens_z = 0;
    float photo_far(const float* r, const float* e) {       // how far away it is to what stands in the middle of the picture (0: nothing, the sky)
        float best = 0; glBindFramebuffer(GL_FRAMEBUFFER, fbo); glPixelStorei(GL_PACK_ALIGNMENT, 4); for (int i = 0; i < 9; i++) {
            const int x = w / 2 + (i % 3 - 1) * w / 90, y = h / 2 + (i / 3 - 1) * h / 50; float z = 0; glReadPixels(x, y, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &z); z *= 4294967296.f; if (z <= 0 || z >= 4294900000.f) continue; const float sx = (x + .5f) / scx, sy = (y + .5f) / scale; float p[4]; for (int k = 0; k < 4; k++) p[k] = r[44 + k] * sx + r[48 + k] * sy + r[52 + k] * z + r[56 + k];
            const float d = std::sqrt((p[0] / p[3] - e[0]) * (p[0] / p[3] - e[0]) + (p[1] / p[3] - e[1]) * (p[1] / p[3] - e[1]) + (p[2] / p[3] - e[2]) * (p[2] / p[3] - e[2])); if (d > 12 && d < 6000 && (i == 4 || best <= 0 || d < best)) best = d; if (i == 4 && d > 12 && d < 6000) break; }
        glBindFramebuffer(GL_FRAMEBUFFER, 0); while (glGetError() != GL_NO_ERROR) {} return best;
    }
    // how much of the blur this frame gets: the camera stands low behind the plate and looks at the mound (or, for the pitcher, behind the mound at the plate). It comes and goes within a few frames
    void lens() { struct Tell { const float& now; ~Tell() { g_lens_on = now > 0; } } tell{lens_now};
        for (int k = 0; k < s_cam_n; k++) { const float* q = s_cams[k]; if (q[GPU_PARK_MARK] != 1.f || std::fabs(q[55]) < 1e-12f) continue; const float c[3] = {q[52] / q[55], q[53] / q[55], q[54] / q[55]}; extern void gs_camera(const float*, const float*); gs_camera(c, q); std::memcpy(rain_cam, q, sizeof rain_cam); break; }
        extern std::atomic<bool> g_photo; extern std::atomic<float> g_photo_focus; const bool photo = g_photo; float photo_d = 0; const int want = photo ? 1 : std::getenv("MVP_BLUR") ? std::atoi(std::getenv("MVP_BLUR")) : g_settings.background_blur; if (!want) { lens_now = 0; return; } const float* r = nullptr; bool bat = false, pitch = false; float e[3] = {}, d = 0; s_cam_new = true;
        for (int k = 0; k < s_cam_n && !bat && !pitch; k++) { const float* q = s_cams[k]; if (q[GPU_PARK_MARK] != 1.f || std::fabs(q[55]) < 1e-12f) continue; const float c[3] = {q[52] / q[55], q[53] / q[55], q[54] / q[55]}, f = (q[0] + q[2]) * .7071f, along = c[0] + c[2];
            bat = c[1] < 130 && along < 60 && along > -900 && std::fabs(c[0] - c[2]) < 260 && f > .93f; pitch = want > 1 && c[1] < 170 && along > 1050 && along < 1900 && std::fabs(c[0] - c[2]) < 260 && f < -.93f; if (bat || pitch || !r) { r = q; std::memcpy(e, c, sizeof e); d = f; } }
        if (photo) {                                          // the player's own camera: sharp where he wants it to be
            lens_now = 0; if (!r) return; bat = pitch = false; for (int k = 0; k < s_cam_n; k++) if (const float* q = s_cams[k]; q[GPU_PARK_MARK] == 1.f && std::fabs(q[55]) > 1e-12f) { r = q; for (int i = 0; i < 3; i++) e[i] = q[52 + i] / q[55]; break; }
            if (extern std::atomic<int> g_photo_auto; g_photo_auto.exchange(0)) g_photo_focus = photo_far(r, e); photo_d = g_photo_focus; if (photo_d <= 0) return;
        } else if (!r) { r = lens_cam; if (lens_now <= 0) return; bat = !lens_back; pitch = lens_back; std::memcpy(e, lens_e, sizeof e); } else if (bat || pitch) { std::memcpy(lens_cam, r, sizeof lens_cam); std::memcpy(lens_e, e, sizeof e); r = lens_cam; }      // (a picture without the ballpark's own camera: the last one still counts)
        extern std::atomic<bool> g_ball_live; const bool here = bat || pitch, live = g_ball_live; if (here) lens_back = pitch; lens_now = photo ? 1.f : !here ? 0.f : std::clamp(lens_now + (live ? -.2f : .12f), 0.f, 1.f);      // only while somebody is at bat: a ball in play has everything in focus, whatever the camera does then
        static const bool lg = std::getenv("MVP_LITLOG") != nullptr; if (lg) fprintf(stderr, "[lens] camera %.0f %.0f %.0f looks %.2f, blur %.2f\n", e[0], e[1], e[2], d, lens_now); if (lens_now <= 0) return; if (std::getenv("MVP_BLUR")) lens_now = 1;
        { const float q = photo ? photo_d * 1.6f : lens_back ? 1300.f : 3000.f, p[4] = {e[0] + r[0] * q, e[1] + r[1] * q, e[2] + r[2] * q, 1}; float z = 0, v = 0; for (int i = 0; i < 4; i++) { z += r[(15 + 2) * 4 + i] * p[i]; v += r[(15 + 3) * 4 + i] * p[i]; } lens_z = v > 0 ? z / v / 4294967296.f : 0; }      // no dark seams where it is out of focus
        if (!lens_prog) lens_prog = link_prog(kCopyVS, kLensFS); if (!lens_prog) return; const int part = h > 2000 ? 3 : 2, hw = std::max(1, w / part), hh = std::max(1, h / part);
        if (half_w != hw || half_h != hh) for (int i = 0; i < 2; i++) { if (!half_tex[i]) { glGenTextures(1, &half_tex[i]); glGenFramebuffers(1, &half_fbo[i]); } glBindTexture(GL_TEXTURE_2D, half_tex[i]); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, hw, hh, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); glBindFramebuffer(GL_FRAMEBUFFER, half_fbo[i]); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, half_tex[i], 0); half_w = hw; half_h = hh; }
        glDisable(GL_SCISSOR_TEST); glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDepthMask(0); glColorMask(1, 1, 1, 1); if (!light_fbo) { glGenFramebuffers(1, &light_fbo); glGenFramebuffers(1, &near_fbo); glGenTextures(1, &near_tex); }
        glActiveTexture(GL_TEXTURE0); glBindFramebuffer(GL_FRAMEBUFFER, light_fbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dst, 0); glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, light_fbo); glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glUseProgram(lens_prog); auto at = [&](const char* s) { return uloc(lens_prog, s); }; glUniform1i(at("u_tex"), 0); glUniform1i(at("u_z"), 1); glUniform1i(at("u_half"), 2); glUniform2f(at("u_px"), 1.f / w, 1.f / h); glUniform2f(at("u_win"), (float)w / scx, (float)h / scale); glUniform4fv(at("u_wb"), 4, r + 44); glUniform3f(at("u_eye"), e[0], e[1], e[2]); static const float size[4] = {.0085f, .0145f, .022f, .032f}; glUniform1f(at("u_size"), size[std::clamp(std::getenv("MVP_BOKEH") ? std::atoi(std::getenv("MVP_BOKEH")) : g_settings.bokeh, 0, 3)]); glUniform3f(at("u_d"), lens_back ? 1150.f : 2350.f, lens_back ? 1450.f : 4700.f, lens_back ? 2000.f : 5500.f); glUniform4f(at("u_f"), r[0], r[1], r[2], lens_now); { extern float photo_angle(); glUniform2f(at("u_ph"), photo_d, photo ? 190 * .4142f / std::tan(photo_angle() * .0087266f) : 0.f); }
        glBindVertexArray(vao); auto go = [&](int step, GLuint to, GLuint half, int tw, int th) { glBindFramebuffer(GL_FRAMEBUFFER, to); if (to == light_fbo) glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, col, 0); glViewport(0, 0, tw, th); glUniform1i(at("u_step"), step); glActiveTexture(GL_TEXTURE0 + 2); glBindTexture(GL_TEXTURE_2D, half); glActiveTexture(GL_TEXTURE0 + 1); glBindTexture(GL_TEXTURE_2D, depth); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, dst); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4); };
        go(0, half_fbo[0], 0, hw, hh); go(1, half_fbo[1], half_tex[0], hw, hh); go(2, light_fbo, half_tex[1], w, h);
        glBindVertexArray(0); glUseProgram(0); for (int i = 2; i >= 0; i--) { glActiveTexture(GL_TEXTURE0 + i); glBindTexture(GL_TEXTURE_2D, 0); } glDepthMask(1); glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    // Supersampled, several dots of this picture become one on the screen, and each looks for shade in directions of its own: together they need no more of them than one dot would alone
    int ao_taps(int n) const { extern int g_out_lines; const float drawn = (float)w * h, seen = (float)g_out_lines * g_out_lines * 16 / 9; return seen > 0 && drawn > seen * 1.3f ? std::max(4, (int)std::lround(n * std::max(.4f, seen / drawn * 1.15f))) : n; }
    bool light(int look) override {
        if (fbo) lens();
        if (!fbo || look < 1 || look > 4) return false; if (!light_prog) light_prog = link_prog(kCopyVS, kLightFS); if (!light_prog) return false;
        if (!light_fbo) { glGenFramebuffers(1, &light_fbo); glGenFramebuffers(1, &near_fbo); glGenTextures(1, &near_tex); }
        const int qw = std::max(1, w / 4), qh = std::max(1, h / 4); glDisable(GL_SCISSOR_TEST); glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDepthMask(0); glColorMask(1, 1, 1, 1); glActiveTexture(GL_TEXTURE0);
        if (near_w != qw || near_h != qh) { glBindTexture(GL_TEXTURE_2D, near_tex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, qw, qh, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, 0x2703); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); near_w = qw; near_h = qh; glBindFramebuffer(GL_FRAMEBUFFER, near_fbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, near_tex, 0); }
        glBindFramebuffer(GL_FRAMEBUFFER, light_fbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dst, 0);        // a copy to read from
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, light_fbo); glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, near_fbo); glBlitFramebuffer(0, 0, w, h, 0, 0, qw, qh, GL_COLOR_BUFFER_BIT, GL_LINEAR); glBindTexture(GL_TEXTURE_2D, near_tex); glGenerateMipmap(GL_TEXTURE_2D); const float lamp = lamps_up(qw, qh);
        glBindFramebuffer(GL_FRAMEBUFFER, light_fbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, col, 0); glViewport(0, 0, w, h); glUseProgram(light_prog); auto at = [&](const char* n) { return uloc(light_prog, n); };
        static const float A[4][3] = {{.62f, .12f, .30f}, {.66f, .17f, .42f}, {.72f, .16f, .55f}, {.70f, .14f, .14f}}, B[4][3] = {{.14f, .14f, 1.0f}, {.20f, .32f, .99f}, {.34f, .02f, 1.03f}, {.04f, 0, 1.0f}}, D[4][3] = {{.985f, 1, 1.03f}, {1, .99f, 1.01f}, {.90f, .98f, 1.10f}, {.985f, 1, 1.035f}}, L[4][3] = {{1.015f, 1.005f, .985f}, {1.05f, 1.01f, .95f}, {1.05f, 1, .93f}, {1.008f, 1, .985f}}; static const int TAPS[4] = {1, 8, 14, 28}; const int sq = std::clamp(g_settings.shade_quality, 0, 3); glUniform1i(at("u_real"), look == 4); glUniform1i(at("u_taps"), ao_taps(TAPS[sq])); const int k = look - 1;
        static const int show = std::getenv("MVP_LIGHTSHOW") ? std::atoi(std::getenv("MVP_LIGHTSHOW")) : 0; glUniform1i(at("u_show"), show); glUniform1f(at("u_far"), lens_now > 0 ? lens_z : 0.f); glUniform1i(at("u_tex"), 0); glUniform1i(at("u_z"), 1); glUniform1i(at("u_near"), 2); glUniform2f(at("u_px"), 1.f / w, 1.f / h); { extern u64 g_gs_frame; int light_sky(), light_hour(); static const int fl = std::getenv("MVP_FILM") ? std::atoi(std::getenv("MVP_FILM")) : -1; const Settings& S = g_settings; const int st = fl >= 0 ? fl % 10 : S.film_look; glUniform1i(at("u_style"), st); glUniform1i(at("u_lamp"), 6); glUniform3f(at("u_glow"), lamp, light_sky() == 2 ? 2.1f : light_sky() == 3 ? 1.5f : 1.f, 0); glUniform4f(at("u_film"), fl >= 0 ? 1.f : S.film_amount * .01f, fl >= 10 ? .5f : S.vignette * .01f, fl >= 100 ? .5f : S.grain * .01f, (float)(g_gs_frame % 24)); glUniform4f(at("u_rain"), light_sky() == 3 ? 1.f : 0.f, 16.f / 9, (float)(g_gs_frame % 36000) / 60.f, light_hour() == 2 ? .30f : .34f); if (const float* q = rain_cam; q[55] != 0) { glUniform4fv(at("u_wb"), 4, q + 44); glUniform3f(at("u_eye"), q[52] / q[55], q[53] / q[55], q[54] / q[55]); glUniform2f(at("u_win"), (float)w / scx, (float)h / scale); } } glUniform4f(at("u_a"), h * .011f, sq ? A[k][0] : 0.f, A[k][1], A[k][2]); glUniform4f(at("u_b"), B[k][0], B[k][1], B[k][2], 0); glUniform3f(at("u_dark"), D[k][0], D[k][1], D[k][2]); glUniform3f(at("u_lit"), L[k][0], L[k][1], L[k][2]);
        glActiveTexture(GL_TEXTURE0 + 1); glBindTexture(GL_TEXTURE_2D, depth); glActiveTexture(GL_TEXTURE0 + 2); glBindTexture(GL_TEXTURE_2D, near_tex); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, dst); glBindVertexArray(vao); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glBindVertexArray(0); glUseProgram(0); for (int i = 2; i >= 0; i--) { glActiveTexture(GL_TEXTURE0 + i); glBindTexture(GL_TEXTURE_2D, 0); } glDepthMask(1); glBindFramebuffer(GL_FRAMEBUFFER, 0); return true;
    }
    void tex_free(unsigned id) override { free_later.push_back(id); }
    void end_flush() override {
        extern u64 g_gs_frame; for (GLuint t : free_later) {
            mipped.erase(t); const auto m = made.find(t); if (m != made.end() && pool.size() < 24) pool.push_back({t, m->second.first, m->second.second, g_gs_frame}); else { if (m != made.end()) made.erase(m); glDeleteTextures(1, &t); }
        }
        free_later.clear(); if (!pool.empty() && g_gs_frame - pool.front().at > 240) { made.erase(pool.front().t); glDeleteTextures(1, &pool.front().t); pool.erase(pool.begin()); }        // (nothing of its size came for four seconds)
    }
    void set_aniso(float want) override {
        if (want > 0) {
            static float maxa = -1;
            if (maxa < 0) { maxa = 0; glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &maxa); while (glGetError() != GL_NO_ERROR) {} }
            if (maxa >= 1.0f) want = std::min(want, maxa);
        }
        if (want != aniso) { aniso = want; mipped.clear(); }   // re-apply sampler state to every texture
    }
    uintptr_t target_handle() override { return fbo; }
    // What the buffer begins with comes from the console's memory. Written straight into the texture, which the card has drawn into before, Apple's driver first waits until the card is through with everything
    // (8 ms of a picture's 17 on an M6). So it goes into a texture that only the processor writes, and the card copies it over, dot for dot; and it is only sent when none of the last ones is the same.
    enum { AUX_KEPT = 8 }; struct AuxInit { GLuint tex = 0, fbo = 0; int w = 0, h = 0; u64 last = 0; std::vector<u32> px; }; AuxInit aux_init[AUX_KEPT]; u64 aux_n = 0, aux_sent = 0;
    static bool aux_copy() {      // MVP_AUXCOPY=0 / 1: tests. 2: the contents are sent every time
        static const char* const e = std::getenv("MVP_AUXCOPY");
#if defined(__APPLE__)
        static const bool on = !e || e[0] != '0';
#else
        static const bool on = e && e[0] != '0';
#endif
        static const bool told = (fprintf(stderr, "[gpu] bloom buffer: %s\n", on ? "copied on the card (MVP_AUXCOPY=0: written directly)" : "written directly"), true); (void)told; return on;
    }
    bool aux_fill(const u32* init, int w_, int h_) {
        const size_t n = (size_t)w_ * h_; AuxInit* k = nullptr; static const bool always = std::getenv("MVP_AUXCOPY") && std::getenv("MVP_AUXCOPY")[0] == '2'; if (!always) for (AuxInit& a : aux_init) if (a.tex && a.w == w_ && a.h == h_ && !std::memcmp(a.px.data(), init, n * 4)) { k = &a; break; }
        if (!k) {
            k = &aux_init[0]; for (AuxInit& a : aux_init) if (a.last < k->last) k = &a;      // the one that hasn't been used for the longest time
            const bool fresh = !k->tex; if (fresh) { glGenTextures(1, &k->tex); glGenFramebuffers(1, &k->fbo); } glBindTexture(GL_TEXTURE_2D, k->tex); glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            if (!fresh && k->w == w_ && k->h == h_) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w_, h_, GL_RGBA, GL_UNSIGNED_BYTE, init);
            else { glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w_, h_, 0, GL_RGBA, GL_UNSIGNED_BYTE, init); tex_nearest(k->tex); glBindFramebuffer(GL_FRAMEBUFFER, k->fbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, k->tex, 0); }
            glBindTexture(GL_TEXTURE_2D, 0); k->w = w_; k->h = h_; k->px.assign(init, init + n); aux_sent++;
        }
        k->last = ++aux_n; glDisable(GL_SCISSOR_TEST); glBindFramebuffer(GL_READ_FRAMEBUFFER, k->fbo);
        if (glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { glBindFramebuffer(GL_FRAMEBUFFER, 0); k->w = k->h = 0; return false; }
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, afbo); glBlitFramebuffer(0, 0, w_, h_, 0, 0, w_, h_, GL_COLOR_BUFFER_BIT, GL_NEAREST); glBindFramebuffer(GL_FRAMEBUFFER, 0);
        s_aux_copied++; s_aux_sent = aux_sent; return true;
    }
    // ---- the bloom buffer: a plain colour target at native size
    GLuint afbo = 0, acol = 0; int aw = 0, ah = 0;
    bool aux_target(const u32* init, int w_, int h_) override {
        if (++s_aux_n == 600 || s_aux_n % 36000 == 0) fprintf(stderr, "[gpu] bloom buffer: filled %llu times, %llu of them by a copy on the card; contents sent for those %llu times\n", (unsigned long long)s_aux_n, (unsigned long long)s_aux_copied, (unsigned long long)s_aux_sent);
        if (afbo && aw == w_ && ah == h_ && aux_copy() && aux_fill(init, w_, h_)) return true;
        if (!afbo) { glGenFramebuffers(1, &afbo); glGenTextures(1, &acol); }
        glBindTexture(GL_TEXTURE_2D, acol); glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        if (aw == w_ && ah == h_) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w_, h_, GL_RGBA, GL_UNSIGNED_BYTE, init);
        else { glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w_, h_, 0, GL_RGBA, GL_UNSIGNED_BYTE, init); tex_nearest(acol); aw = w_; ah = h_;
               glBindFramebuffer(GL_FRAMEBUFFER, afbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, acol, 0);
               const bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE; glBindFramebuffer(GL_FRAMEBUFFER, 0);
               if (!ok) { aw = ah = 0; glBindTexture(GL_TEXTURE_2D, 0); return false; } }
        glBindTexture(GL_TEXTURE_2D, 0); return true;
    }
    unsigned aux_snapshot() override {
        native_fbo();
        glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, nfbo);
        glBlitFramebuffer(0, 0, w, h, 0, 0, nw, nh, GL_COLOR_BUFFER_BIT, scale == 1 && scx == 1 ? GL_NEAREST : GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return ncol;
    }
    void aux_execute(const float* verts, size_t nverts, const GpuBatch& b) override {
        const GLuint f = fbo; const int sw = w, sh = h, ss = scale, sx = scx;
        fbo = afbo; w = aw; h = ah; scale = scx = 1; execute(verts, nverts, &b, 1); fbo = f; w = sw; h = sh; scale = ss; scx = sx;
    }
    unsigned aux_tex() override { return acol; }
    bool aux_read(std::vector<u32>& out) override {
        out.resize((size_t)aw * ah); glBindFramebuffer(GL_FRAMEBUFFER, afbo); glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadPixels(0, 0, aw, ah, GL_RGBA, GL_UNSIGNED_BYTE, out.data()); glBindFramebuffer(GL_FRAMEBUFFER, 0); return true;
    }
    bool read(int x0, int y0, int rw, int rh, std::vector<u32>& out) override {
        out.resize((size_t)rw * rh);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadPixels(x0, y0, rw, rh, GL_RGBA, GL_UNSIGNED_BYTE, out.data());   // row 0 = top (GS y), like our textures
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return true;
    }

    // how the cloth of a uniform lies: its folds and seams alone, so that what is printed on it (pinstripes, letters) stays flat in the light
    GLuint lie_tex[17] = {}; bool lie_asked[17] = {}; int lie_now = 0;
    void lie_make(int k, const float* q, int w_, int h_) {
        std::vector<u16> px((size_t)w_ * h_, 21845); if (q) for (size_t i = 0; i < px.size(); i++) px[i] = (u16)std::clamp(q[i] * 21845.f, 0.f, 65535.f);
        glGenTextures(1, &lie_tex[k]); glActiveTexture(GL_TEXTURE0 + 9); glBindTexture(GL_TEXTURE_2D, lie_tex[k]); lie_now = k; glPixelStorei(GL_UNPACK_ALIGNMENT, 2); glTexImage2D(GL_TEXTURE_2D, 0, 0x822A /*R16*/, w_, h_, 0, 0x1903 /*RED*/, 0x1403 /*UNSIGNED_SHORT*/, px.data()); glPixelStorei(GL_UNPACK_ALIGNMENT, 4); glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); while (glGetError() != GL_NO_ERROR) {} glActiveTexture(GL_TEXTURE0);
    }
    void lie_begin() { if (!lie_tex[0]) lie_make(0, nullptr, 64, 64); lie_now = 0; glActiveTexture(GL_TEXTURE0 + 9); glBindTexture(GL_TEXTURE_2D, lie_tex[0]); glActiveTexture(GL_TEXTURE0); }        // (never an empty place: some drivers make the program anew for it)
    bool lie_up(int piece) {
        extern const float* cloth_lie(int, int&, int&); if (piece < 1 || piece > 16) return false;
        if (!lie_asked[piece]) { lie_asked[piece] = true; int w_ = 0, h_ = 0; if (const float* q = cloth_lie(piece, w_, h_)) lie_make(piece, q, w_, h_); }
        if (!lie_tex[piece]) return false; if (lie_now != piece) { lie_now = piece; glActiveTexture(GL_TEXTURE0 + 9); glBindTexture(GL_TEXTURE_2D, lie_tex[piece]); glActiveTexture(GL_TEXTURE0); } return true;
    }
    void apply_uniforms(const GpuState& st) {
        set_1i(U_TME, st.tme); set_1i(U_FST, st.fst); set_1i(U_IIP, st.iip || st.kind == 3 ? 1 : 0);
        set_1i(U_FGE, st.fge); set_1i(U_TFX, st.tfx); set_1i(U_TCC, st.tcc); set_1i(U_BIL, st.bil);
        const int hx = std::max<int>(st.hsx, 1), hy = std::max<int>(st.hsy, 1);
        set_2i(U_TSIZE, std::max<int>(st.tex_w, 1) * hx, std::max<int>(st.tex_h, 1) * hy);
        set_2i(U_WRAP, st.wms, st.wmt);
        set_2f(U_HS, (float)hx, (float)hy); set_1i(U_MAT, st.pad1); set_1i(U_NEW, st.pad2); set_1i(U_LIED, lie_up(st.pad0) ? 1 : 0);
        // region clamp in the HD grid: whole native texels [min, max] cover [min*s, max*s + s-1]
        if (st.wms == 2 || st.wmt == 2)
            set_4i(U_REGION, st.wms == 2 ? st.minu * hx : st.minu, st.wms == 2 ? st.maxu * hx + hx - 1 : st.maxu,
                                     st.wmt == 2 ? st.minv * hy : st.minv, st.wmt == 2 ? st.maxv * hy + hy - 1 : st.maxv);
        else set_4i(U_REGION, st.minu, st.maxu, st.minv, st.maxv);
        set_3f(U_FOGCOL, (float)(st.fogcol & 0xff), (float)((st.fogcol >> 8) & 0xff), (float)((st.fogcol >> 16) & 0xff));
        set_1i(U_FBA, st.fba);
        set_4i(U_BLEND, st.alpha & 3, (st.alpha >> 2) & 3, (st.alpha >> 4) & 3, (st.alpha >> 6) & 3);
        set_1i(U_FIX, (st.alpha >> 8) & 0xff);
        set_1i(U_COLCLAMP, st.colclamp);
        const bool z16 = st.zpsm == 0x32 || st.zpsm == 0x3a;
        set_1f(U_ZMAX, z16 ? 65535.0f : st.zpsm == 0x31 ? 16777215.0f : 4294967295.0f);
        set_1i(U_DATE, (st.test & (1 << 14)) ? (int)((st.test >> 15) & 1) + 1 : 0);
    }
    // colour write mask from FBMSK (only whole bytes can be expressed)
    static void color_mask(const GpuState& st, bool alpha) {
        u32 m = st.fbmsk;
        glColorMask((m & 0xff) != 0xff, (m & 0xff00) != 0xff00, (m & 0xff0000) != 0xff0000, alpha && (m & 0xff000000u) != 0xff000000u);
    }
    // blend mode: 0 none, 1 dual-source, 2 shader (target copy)
    static int setup_blend(const GpuState& st, bool copy) {
        if (!st.abe) { glDisable(GL_BLEND); return 0; }
        if (copy) { glDisable(GL_BLEND); return 2; }
        u32 A = st.alpha & 3, B = (st.alpha >> 2) & 3, D = (st.alpha >> 6) & 3;
        bool neg_s = (B == 0 && A != 0 && D != 0), neg_d = (B == 1 && A != 1 && D != 1);
        GLenum eq = GL_FUNC_ADD;
        if (neg_s && !neg_d) eq = GL_FUNC_REVERSE_SUBTRACT;
        else if (!neg_s && neg_d) eq = GL_FUNC_SUBTRACT;
        glEnable(GL_BLEND);
        glBlendEquationSeparate(eq, GL_FUNC_ADD);
        if (neg_s && neg_d) glBlendFuncSeparate(GL_ZERO, GL_ZERO, GL_ONE, GL_ZERO);          // everything negative: 0
        else glBlendFuncSeparate(GL_ONE, GL_SRC1_COLOR, GL_ONE, GL_ZERO);
        return 1;
    }
    // the pictures of the ground: read once, when the first ballpark is drawn
    GLuint ground_tex[2] = {}; int ground_at = 0; bool ground_asked = false;
    void ground_up(GLuint p) {
        extern std::string g_ground_dir; static const char* const N[2] = {"ground_grass.png", "ground_dirt.png"};
        for (; !ground_asked && !g_ground_dir.empty(); ) {
            const int i = ground_at, k = std::getenv("MVP_OLDGROUND") ? -1 : picture_get(g_ground_dir + N[i], ground_tex[i]); if (!k) break; if (k < 0) { ground_asked = true; break; } ground_at++; ground_asked = ground_at > 1;
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY, 4.f); while (glGetError() != GL_NO_ERROR) {}
        }
        glUniform1i(uloc(p, "u_field"), std::clamp(g_settings.field_detail, 0, 2)); glUniform1i(uloc(p, "u_ground"), ground_tex[1] ? 1 : 0); if (!ground_tex[1]) return;
        for (int i = 0; i < 2; i++) { glActiveTexture(GL_TEXTURE0 + 4 + i); glBindTexture(GL_TEXTURE_2D, ground_tex[i]); } glActiveTexture(GL_TEXTURE0);
    }
    // the pictures of the people in the stands, the first time they are seen
    GLuint fan_tex[2] = {}; bool fans_asked = false; int fans_at = 0;
    void fans_up(GLuint p) {
        if (!crowd_on()) return; extern std::string g_ground_dir;
        static const char* const N[2] = {"crowd_mask.png", "crowd_form.png"}; if (!fans_asked && !fan_tex[0]) glGenTextures(2, fan_tex);
        while (!fans_asked) {
            GLuint t = 0; const int k = picture_get(g_ground_dir + N[fans_at], t); if (!k) break; if (k > 0) { glDeleteTextures(1, &fan_tex[fans_at]); fan_tex[fans_at] = t; } fans_at++; fans_asked = fans_at > 1; if (k < 0) continue;
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); while (glGetError() != GL_NO_ERROR) {}
        }
        glUniform4fv(uloc(p, "u_fan"), 8, crowd_look().v[0]); for (int i = 0; i < 2; i++) { glUniform1i(uloc(p, i ? "u_fanf" : "u_fanm"), 10 + i); glActiveTexture(GL_TEXTURE0 + 10 + i); glBindTexture(GL_TEXTURE_2D, fan_tex[i]); } glActiveTexture(GL_TEXTURE0);
    }
    int shade_side = 0; GLuint lights_tex = 0; GLint ul[8]; GLuint shade_prog = 0, shade_tex = 0, shade_fbo = 0, shade_vao = 0, shade_vbo = 0; GLint um[2][5];
    void shadows_draw() {                                  // (before the batch: leaves its own framebuffer bound)
        const GpuShadows& g = g_shadows; static const int SIDE[4] = {1024, 2048, 4096, 6144}; const int side = SIDE[std::clamp(g_settings.shadow_quality, 0, 3)]; if (!shade_prog) {
            shade_prog = link_prog(s_gentle ? kShadeOneVS : kShadeVS, kShadeFS); static const char* const N[5] = {"u_men", "u_sl", "u_sx", "u_sy", "u_sb"}; for (int k = 0; k < 5; k++) um[0][k] = uloc(shade_prog, N[k]);
            glGenTextures(1, &shade_tex); glBindTexture(GL_TEXTURE_2D, shade_tex); glTexImage2D(GL_TEXTURE_2D, 0, 0x81A6 /*DEPTH_COMPONENT24*/, side, side, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr); shade_side = side; glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, 0x884C /*COMPARE_MODE*/, 0x884E); glTexParameteri(GL_TEXTURE_2D, 0x884D, 0x0203 /*LEQUAL*/);
            glGenFramebuffers(1, &shade_fbo); glBindFramebuffer(GL_FRAMEBUFFER, shade_fbo); glFramebufferTexture2D(GL_FRAMEBUFFER, 0x8D00 /*DEPTH_ATTACHMENT*/, GL_TEXTURE_2D, shade_tex, 0); glDrawBuffer(GL_NONE); glReadBuffer(GL_NONE);
            glGenVertexArrays(1, &shade_vao); glGenBuffers(1, &shade_vbo); glBindVertexArray(shade_vao); glBindBuffer(GL_ARRAY_BUFFER, shade_vbo); glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, 0, 12, (void*)0);
        }
        if (shade_side != side && shade_tex) { shade_side = side; glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, shade_tex); glTexImage2D(GL_TEXTURE_2D, 0, 0x81A6, side, side, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr); }
        pick(0); auto put = [&](int w) { glUniform4fv(um[w][0], 16, g.c[0]); glUniform3f(um[w][1], g.L[0], g.L[1], g.L[2]); glUniform3f(um[w][2], g.X[0], g.X[1], g.X[2]); glUniform3f(um[w][3], g.Y[0], g.Y[1], g.Y[2]); glUniform2f(um[w][4], g.half, g.deep); };
        if (g.tiles && shade_prog) {
            glBindFramebuffer(GL_FRAMEBUFFER, shade_fbo); glViewport(0, 0, side, side); glDisable(GL_SCISSOR_TEST); glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST); glDepthMask(1); glDepthFunc(GL_LESS); glClearDepth(1.0); glClear(GL_DEPTH_BUFFER_BIT); glDisable(GL_STENCIL_TEST); glDisable(GL_CULL_FACE); if (!s_gentle) for (int k = 0; k < 4; k++) glEnable(0x3000 + k);
            glBindVertexArray(shade_vao); glBindBuffer(GL_ARRAY_BUFFER, shade_vbo); glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(g.pos.size() * 4), g.pos.data(), GL_STREAM_DRAW); glUseProgram(shade_prog);
            if (!s_gentle) { put(0); glDrawArraysInstanced(GL_TRIANGLES, 0, (GLsizei)(g.pos.size() / 3), g.tiles); for (int k = 0; k < 4; k++) glDisable(0x3000 + k); }
            else {
                static const GLint one = uloc(shade_prog, "u_one"); const int q = side / 4; glUniform3f(um[0][1], g.L[0], g.L[1], g.L[2]); glUniform3f(um[0][2], g.X[0], g.X[1], g.X[2]); glUniform3f(um[0][3], g.Y[0], g.Y[1], g.Y[2]); glUniform2f(um[0][4], g.half, g.deep); glEnable(GL_SCISSOR_TEST);
                for (int t = 0; t < g.tiles; t++) { glViewport(t % 4 * q, t / 4 * q, q, q); glScissor(t % 4 * q, t / 4 * q, q, q); glUniform4fv(one, 1, g.c[t]); glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(g.pos.size() / 3)); } glDisable(GL_SCISSOR_TEST);
            }
            { static bool first = true; if (first) { first = false; glFinish(); rlog("gpu", "the first shadows are drawn"); } }
        }
        for (int j = 5; j >= 0; j--) if (P[j].p) { pick(j); glUseProgram(prog); put(1); glUniform1i(ul[5], 3); static const int TAPS[4] = {5, 8, 12, 24}; glUniform1i(uloc(prog, "u_soft"), TAPS[std::clamp(g_settings.shadow_quality, 0, 3)]); }
        glActiveTexture(GL_TEXTURE0 + 3); glBindTexture(GL_TEXTURE_2D, shade_tex); glActiveTexture(GL_TEXTURE0);
    }
    void lights_up() {
        extern u32 g_lights_new; extern float g_lights[GPU_LIGHTS][GPU_LIGHT_ROWS * 4]; u32 gpu_light_count(); extern u64 g_gs_frame; glUniform1f(ul[3], (float)(g_gs_frame % 360000) / 60.f);
        ground_up(prog); fans_up(prog); glUniform1i(uloc(prog, "u_lie"), 9); lie_begin(); glUniform1i(ul[0], 2); glUniform4f(ul[1], (float)scx, (float)scale, (float)w, (float)h); if (cur) { static const char* const fr = std::getenv("MVP_ROUND"); glUniform1f(ul[6], fr ? (float)std::atof(fr) : g_settings.round ? .66f : 0.f); } static const char* const force = std::getenv("MVP_LIT"); { const float late = light_late(); const int hour = std::min(2, (int)late); glUniform4f(uloc(prog, "u_day"), hour > 1 ? 0.f : late - hour, g_settings.cloud_shadows && light_sky() == 0 ? .17f * std::clamp(1 - late * 1.4f, 0.f, 1.f) : 0.f, light_wet(), 0.f); glUniform1i(ul[2], force ? std::atoi(force) : g_settings.light); glUniform1i(ul[4], hour); glUniform1i(ul[7], light_sky()); } glActiveTexture(GL_TEXTURE0 + 2);
        if (!lights_tex) { glGenTextures(1, &lights_tex); glBindTexture(GL_TEXTURE_2D, lights_tex); glTexImage2D(GL_TEXTURE_2D, 0, 0x8814 /*RGBA32F*/, GPU_LIGHT_ROWS, GPU_LIGHTS, 0, GL_RGBA, GL_FLOAT, nullptr); tex_nearest(lights_tex); }
        glBindTexture(GL_TEXTURE_2D, lights_tex); u32 n = std::min<u32>(g_lights_new, GPU_LIGHTS); u32 at = (gpu_light_count() - n) % GPU_LIGHTS; g_lights_new = 0;
        while (n) { const u32 k = std::min<u32>(n, GPU_LIGHTS - at); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, at, GPU_LIGHT_ROWS, k, GL_RGBA, GL_FLOAT, g_lights[at]); at = 0; n -= k; }
        glActiveTexture(GL_TEXTURE0);
    }
    // The console draws the ballpark in the order it lies in its memory, so much of it is painted and then covered. With depths the card can test before it paints (each dot says beforehand that
    // it will not lie nearer than its triangle), the solid parts of the ballpark go through the depth buffer once by themselves first: then only what is seen gets its light, grass and dirt.
    bool early = false; GLuint z_prog = 0; GLint z_max = -1; void (*clip_control)(unsigned, unsigned) = nullptr;
    static std::string swapped(std::string s, const std::string& a, const std::string& b) { for (size_t i = 0; (i = s.find(a, i)) != std::string::npos; i += b.size()) s.replace(i, a.size(), b); return s; }
    // What an early depth can stand for: opaque, whole colours (the game keeps the alpha of the picture, fbmsk ff000000, in everything the ballpark has), and a test of the alpha that leaves nothing behind where it fails
    static bool plain(const GpuBatch& b) {
        const GpuState& st = b.st; if (b.mode != 2 || b.count < 3 || b.date || b.copy || st.abe || (st.fbmsk && st.fbmsk != 0xff000000u) || st.zmsk || st.pad1 == WALL_NUMBER || st.pad1 == CROWD_MAT || ((st.test >> 16) & 7) != 5) return false;
        if (!(st.test & 1)) return true; const u32 t = (st.test >> 1) & 7; return t == 1 || ((t == 5 || t == 6) && ((st.test >> 12) & 3) == 0);
    }
    static bool tested(const GpuState& st) { return (st.test & 1) && ((st.test >> 1) & 7) != 1; }
    // the large shader up to its test of the alpha, without the light: the same lines, so the same dots
    std::string alpha_fs; static std::string alpha_only(const std::string& fs) {
        const size_t a = fs.find("    if (u_mat != 40 && v_li < -.5 && u_look > 0 && u_tme"), b = fs.find("    if (u_atst >= 0) {"), c = fs.find("gl_FragDepth = z * (1.0 / 4294967296.0);"); if (a == std::string::npos || b == std::string::npos || c == std::string::npos || a > b || b > c) return ""; return fs.substr(0, a) + fs.substr(b, c - b) + "gl_FragDepth = z * (1.0 / 4294967296.0);\n}\n";
    }
    bool win_z = std::getenv("MVP_WINZ") && std::atoi(std::getenv("MVP_WINZ"));      // the Windows way's early depths for the parts with a test of the alpha, too (they are all of the ballpark)
    bool solid(const GpuState& st, const GpuBatch& b, const float* v) const {
        if (win_z) return plain(b) && v[(size_t)b.first * GPU_VTX_FLOATS + 20] <= -.5f;
        if (b.mode != 2 || b.count < 3 || b.date || b.copy || st.abe || st.fbmsk || st.zmsk || st.pad1 == WALL_NUMBER || v[(size_t)b.first * GPU_VTX_FLOATS + 20] > -.5f) return false;
        if (((st.test >> 16) & 7) != 5 || ((st.test & 1) && ((st.test >> 1) & 7) != 1)) return false; return true;
    }
    static bool bound(const GpuState& st) { return ((st.test >> 16) & 1) && ((st.test >> 17) & 3) == 1 && !st.zmsk; }      // writes depths without looking: what comes after it is another scene
    // The same without those two extensions (Apple's OpenGL stops at 4.1 and has neither: every covered dot of a picture got its light, grass and cloth there). The solid parts write their exact depths first with a tiny
    // shader; the large one then comes without depths of its own, so the card can test before it paints. A depth here is z / 2^32 and the ballpark's z stay below 2^24, so glDepthRange(0, 1/256) keeps all their digits
    // although z has to go through -1 .. 1. What can't be done that way (depth and a test of the alpha in one, pictures in front of everything) goes through the large shader as before.
    // P: 2 the solid parts of the ballpark, 3 solid men, 4 what leaves no depth of its own (layers, letters, shadows). MVP_MIDZ=1: on any card, 0: nowhere (tests)
    bool mid = false, near_range = false; void (*depth_range)(double, double) = nullptr; struct Span { float z0, z1, l0, l1; }; std::vector<Span> spans; std::vector<u8> ready; 
    void mid_init() {
        const char* const e = std::getenv("MVP_MIDZ"); bool want = false;
#if defined(__APPLE__)
        want = s_gentle < 2;
#endif
        if (e) want = std::atoi(e) != 0; if (!want) return; if (e) early = false; if (early) return;
        depth_range = (void (*)(double, double))SDL_GL_GetProcAddress("glDepthRange"); mid = depth_range != nullptr;
    }
    void mid_programs(const std::string& fs) {
        const std::string vs = swapped(kGsVS, "vec4(a_pos.xy, 0.0, 1.0)", "vec4(a_pos.xy, clamp((a_pos.z + 3.0 + a_pos.z * 4e-7) / 8388608.0 - 1.0, -1.0, 1.0), 1.0)");      // (a little nearer than it is: it must not lose against itself)
        const std::string leaves = "gl_FragDepth = z * (1.0 / 4294967296.0);"; std::string why; auto cut = [&](std::string s, const char* a, const char* b) { if (s.find(a) == std::string::npos) why = a; return swapped(s, a, b); };
        // the card's own test is a little generous; who is right by less than that, a copy of the exact depths says
        std::string soft = cut(fs, leaves.c_str(), ""), park = cut(cut(fs, leaves.c_str(), mid_copy ? "if (z < texelFetch(u_zt, ivec2(gl_FragCoord.xy), 0).r * 4294967296.0) discard;" : ""), "#version 330 core\n", "#version 330 core\nuniform sampler2D u_zt;\n");
        park = cut(park, "uniform int u_bmode; uniform int u_date;", "const int u_bmode = 0; const int u_date = 0;");      // (nothing more: without the crowd or the question whose it is the driver adds the light up in another order, and a few dots come out one step off)
        alpha_fs = alpha_only(fs); if (alpha_fs.empty()) why = "the test of the alpha";
        if (!why.empty()) { mid = false; rlog("gpu", "the plain way for hidden parts is OFF, the large shader has changed: %s", why.c_str()); return; }      // (as before)
        z_prog = link_prog(kGsVS, "#version 330 core\nnoperspective in float v_z; void main() { gl_FragDepth = floor(max(v_z, 0.0)) * (1.0 / 4294967296.0); }");
        mid_keep[0] = park; mid_keep[2] = soft;
        P[2].p = link_prog(vs.c_str(), mid_keep[0].c_str()); P[3].p = P[1].p ? 0 : P[2].p; P[4].p = link_prog(vs.c_str(), mid_keep[2].c_str()); P[5].p = link_prog(kGsVS, alpha_fs.c_str());
        if (!z_prog || !P[2].p || !P[4].p || !P[5].p) { rlog("gpu", "the plain way for hidden parts is OFF, a shader was refused: depths %d, ballpark %d, layers %d, alpha %d", z_prog != 0, P[2].p != 0, P[4].p != 0, P[5].p != 0); for (int i = 2; i < 6; i++) P[i].p = 0; mid = false; }
    }
    bool mid_copy = !std::getenv("MVP_MIDCOPY") || std::atoi(std::getenv("MVP_MIDCOPY")) != 0; GLuint ztex = 0; int ztw = 0, zth = 0; bool zdirty = true;
    void depths_copy(const GpuBatch* b, size_t from, size_t to, const float* v) {      // the depths as they are now, where the solid parts still to come are
        float x0 = 1, y0 = 1, x1 = -1, y1 = -1; for (size_t i = from; i < to; i++) if (ready[i]) { const float* d = v + (size_t)b[i].first * GPU_VTX_FLOATS; for (u32 k = 0; k < b[i].count; k++, d += GPU_VTX_FLOATS) { x0 = std::min(x0, d[0]); x1 = std::max(x1, d[0]); y0 = std::min(y0, d[1]); y1 = std::max(y1, d[1]); } }
        const int ax = std::clamp((int)((x0 * .5f + .5f) * w) - 2, 0, w), ay = std::clamp((int)((y0 * .5f + .5f) * h) - 2, 0, h), bx = std::clamp((int)((x1 * .5f + .5f) * w) + 3, 0, w), by = std::clamp((int)((y1 * .5f + .5f) * h) + 3, 0, h);
        glActiveTexture(GL_TEXTURE0 + 7); if (!ztex) glGenTextures(1, &ztex); glBindTexture(GL_TEXTURE_2D, ztex); if (ztw != w || zth != h) { glTexImage2D(GL_TEXTURE_2D, 0, 0x8CAC /*DEPTH_COMPONENT32F*/, w, h, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr); tex_nearest(ztex); ztw = w; zth = h; }
        if (bx > ax && by > ay) { static bool told = false; if (!told) while (glGetError() != GL_NO_ERROR) {} glCopyTexSubImage2D(GL_TEXTURE_2D, 0, ax, ay, ax, ay, bx - ax, by - ay); if (!told) { told = true; const GLenum e = glGetError(); if (e != GL_NO_ERROR) rlog("gpu", "the copy of the depths DOESN'T WORK here: error %x", (unsigned)e); else rlog("gpu", "the copy of the depths works"); } s_mid_copies++; s_mid_copied += (u64)(bx - ax) * (by - ay); } glActiveTexture(GL_TEXTURE0); zdirty = false;
    }
    std::string mid_keep[3];      // (link_prog remembers what failed by its address)
    static Span span(const GpuBatch& b, const float* v) { Span s{1e30f, -1e30f, 1e30f, -1e30f}; const float* d = v + (size_t)b.first * GPU_VTX_FLOATS; for (u32 i = 0; i < b.count; i++, d += GPU_VTX_FLOATS) { s.z0 = std::min(s.z0, d[2]); s.z1 = std::max(s.z1, d[2]); s.l0 = std::min(s.l0, d[20]); s.l1 = std::max(s.l1, d[20]); } return s; }
    static constexpr float MID_Z = 16777216.f - 64;
    bool mid_solid(const GpuBatch& b, const Span& s) const {
        const GpuState& st = b.st; if (!plain(b)) return false;
        return s.z0 >= 0 && s.z1 < (st.zpsm == 0x32 || st.zpsm == 0x3a ? 65535.f : MID_Z) && (s.l1 < -.5f || (P[3].p && s.l0 > .5f));
    }
    static bool mid_soft(const GpuBatch& b, const Span& s) {      // leaves no depth, and its own only has to be right by a hair
        const GpuState& st = b.st; const u32 zt = (st.test >> 17) & 3; if (!((st.test >> 16) & 1) || (st.zmsk && zt == 1)) return true; return false;      // (a layer that compares depths needs its own to the last digit: the long way)
    }
    void range(bool near_) { if (near_ != near_range) { near_range = near_; depth_range(0.0, near_ ? 1.0 / 256 : 1.0); } }
    void bind_picture(const GpuState& st) {
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, st.tme && st.tex ? st.tex : empty_tex);
        {   // anisotropic filtering for bilinear-filtered textures with plain repeat/clamp addressing
            const bool hd = st.hsx > 1 && st.wms < 3 && st.wmt < 3;
            const bool hw = (hd || gpu_net(st) || (aniso > 1.0f && st.kind == 2 && st.bil && st.wms < 2 && st.wmt < 2)) && st.tme && st.tex && st.tex != acol && st.tex != ncol;      // (those two change every frame)
            set_1i(U_HW, hw ? 1 : 0);
            if (hw) {
                const auto known = mipped.insert({st.tex, -1}); if (known.second) {
                    const bool large = (size_t)st.tex_w * st.tex_h > (1u << 20); if (large) while (glGetError() != GL_NO_ERROR) {}
                    glGenerateMipmap(GL_TEXTURE_2D); if (large) if (const GLenum e = glGetError(); e != GL_NO_ERROR) { static int said = 0; if (said++ < 20) fprintf(stderr, "[art] no smaller copies of texture %u (%d x %d): error %x\n", (unsigned)st.tex, (int)st.tex_w, (int)st.tex_h, (unsigned)e); }
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                    if (aniso > 1.0f) glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY, aniso);
                }
                if (const int edge = st.wms * 4 + st.wmt; known.first->second != edge) { known.first->second = edge; glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, st.wms == 0 ? GL_REPEAT : GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, st.wmt == 0 ? GL_REPEAT : GL_CLAMP_TO_EDGE); }
            }
        }
    }
    void early_depths(const GpuBatch& b) {      // (colours, blending, stencil are off, the depths on)
        const GpuState& st = b.st; const int x0 = st.sx0 * scx, y0 = st.sy0 * scale, x1 = std::min((st.sx1 + 1) * scx, w), y1 = std::min((st.sy1 + 1) * scale, h); if (x1 <= x0 || y1 <= y0) return; glScissor(x0, y0, x1 - x0, y1 - y0);
        if (tested(st)) { if (cur != 5) { pick(5); glUseProgram(prog); } apply_uniforms(st); bind_picture(st); set_1i(U_ATST, (int)((st.test >> 1) & 7)); set_1i(U_AREF, (int)((st.test >> 4) & 0xff)); set_1i(U_APASS, 1); } else { cur = -1; glUseProgram(z_prog); }
        glDrawArrays(GL_TRIANGLES, (GLint)b.first, (GLsizei)b.count);
    }
    void early_state() { glColorMask(0, 0, 0, 0); glDepthMask(1); glDisable(GL_BLEND); glDisable(GL_STENCIL_TEST); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_GEQUAL); }
    void mid_first(const GpuBatch* b, size_t n, size_t at) {      // the exact depths of the solid parts of this scene
        size_t k = 0; for (size_t i = 0; i < n; i++) k += ready[at + i] = mid_solid(b[i], spans[at + i]); if (!k) return; range(false); early_state();
        for (size_t i = 0; i < n; i++) if (ready[at + i]) early_depths(b[i]);
        pick(0); glUseProgram(prog); glColorMask(1, 1, 1, 1); zdirty = true;
    }
    float cut[4] = {0, 0, 1, 1}; bool cut_on = std::getenv("MVP_CUT") && std::sscanf(std::getenv("MVP_CUT"), "%f,%f,%f,%f", cut, cut + 1, cut + 2, cut + 3) == 4;      // tests: only this part of the picture is drawn (0 to 1), much faster without a graphics card
    void depth_first(const GpuBatch* b, size_t n, const float* verts) {
        size_t k = 0; for (size_t i = 0; i < n; i++) k += solid(b[i].st, b[i], verts); if (k < (win_z ? 1u : 8u)) return; early_state(); s_win_first += k;
        for (size_t i = 0; i < n; i++) if (solid(b[i].st, b[i], verts)) early_depths(b[i]);
        pick(0); glUseProgram(prog); glColorMask(1, 1, 1, 1);
    }
    bool men_seen = false;
    void warm() {                                                         // a small triangle in each way the title is drawn: for some of them a driver makes its program anew (without mixing of colours: 3 seconds at the first picture). Not every way there is, that would take a minute
        ground_asked = fans_asked = true; set_target(64, 64, 64, 64, 1, 1); std::vector<float> v(3 * GPU_VTX_FLOATS, 0.f); v[GPU_VTX_FLOATS] = v[2 * GPU_VTX_FLOATS + 1] = .1f;
        static const struct { u8 tme, abe, zmsk; u32 test, alpha, fbmsk; } W[] = {{0, 0, 0, 0x30000, 0, 0}, {1, 1, 1, 0, 0x44, 0}, {1, 1, 0, 0x5010c, 0x8044, 0xff000000u}};
        for (auto& q : W) { GpuBatch b; std::memset(&b, 0, sizeof b); b.mode = 2; b.count = 3; b.st.kind = 2; b.st.tme = q.tme; b.st.abe = q.abe; b.st.zmsk = q.zmsk; b.st.test = q.test; b.st.alpha = q.alpha; b.st.fbmsk = q.fbmsk; b.st.tex_w = b.st.tex_h = 1; b.st.hsx = b.st.hsy = 1; b.st.sx1 = b.st.sy1 = 63; execute(v.data(), 3, &b, 1); glFinish(); }
    }
    void execute(const float* verts, size_t nverts, const GpuBatch* batches, size_t nb) override {
        shadows_draw(); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, w, h);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(nverts * GPU_VTX_FLOATS * sizeof(float)), verts, GL_STREAM_DRAW);
        for (int j = 5; j >= 0; j--) if (P[j].p) { pick(j); glUseProgram(prog); set_1i(U_TEX, 0); set_1i(U_DST, 1); lights_up(); }
        glEnable(GL_SCISSOR_TEST);
        glDisable(GL_CULL_FACE);
        static const GLenum kModes[3] = {GL_POINTS, GL_LINES, GL_TRIANGLES};
        if (early) { clip_control(0x8CA1, 0x935F); glEnable(0x864F); }
        size_t scene = 0; if (mid) { spans.resize(nb); ready.assign(nb, 0); for (size_t i = 0; i < nb; i++) spans[i] = span(batches[i], verts); }
        for (size_t bi = 0; bi < nb; bi++) {
            const GpuBatch& b = batches[bi];
            const GpuState& st = b.st;
            if (early && win_z && bi >= scene && bound(st)) scene = bi + 1; if (early && bi >= scene) { size_t e = bi + 1; while (e < nb && !bound(batches[e].st)) e++; if (!g_test_null) { Dots d(3); depth_first(batches + bi, e - bi, verts); } scene = e; }
            if (mid && bi >= scene) { if (bound(st)) scene = bi + 1; else { size_t e = bi + 1; while (e < nb && !bound(batches[e].st)) e++; if (!g_test_null) { Dots d(3); mid_first(batches + bi, e - bi, bi); } scene = e; } }      // (what begins a scene wipes the depths of the one before: theirs come after it)
            const GLenum mode = kModes[b.mode]; const bool man = !men_seen && b.mode == 2 && b.count && std::fabs(verts[(size_t)b.first * GPU_VTX_FLOATS + 20]) > 2047.5f;
            struct Men { Men(bool& s, bool m, int c) : seen(s), man(m), how(c) {} ~Men() { if (man) { seen = true; glFinish(); rlog("gpu", "the first players are drawn%s", how ? " (rounder)" : ""); } } bool& seen; bool man; int how; } men(men_seen, man, P[1].p != 0);      // (in the log of a crash: did the driver get past this?)
            if (const int want = P[1].p && b.mode == 2 && b.count && verts[(size_t)b.first * GPU_VTX_FLOATS + 20] > 2047.5f ? 1 : mid ? (ready[bi] ? (spans[bi].l1 < -.5f ? 2 : 3) : mid_soft(b, spans[bi]) ? 4 : 0) : 0; want != cur) { pick(want); glUseProgram(prog); }
            if (mid) { range(cur >= 2); s_mid_n[cur == 4 ? 1 : cur >= 2 ? 0 : 2]++; }
            if (s_gt.split) { const float li = b.count ? verts[(size_t)b.first * GPU_VTX_FLOATS + 20] : 0; const int what = li > .5f ? 3 : li < -.5f ? 4 : 5; if (s_gt.open != what) { gpu_time(-1); gpu_time(what); } }
            apply_uniforms(st); static const bool number = std::getenv("MVP_LIT") && std::atoi(std::getenv("MVP_LIT")) == 13; if (number) glUniform1i(uloc(prog, "u_no"), (int)bi);
            bind_picture(st);
            const bool bbox_ok = b.bx1 > b.bx0 && b.by1 > b.by0;
            if ((b.copy || b.date) && bbox_ok) {
                glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, dst);
                glCopyTexSubImage2D(GL_TEXTURE_2D, 0, b.bx0, b.by0, b.bx0, b.by0, b.bx1 - b.bx0, b.by1 - b.by0);
                glActiveTexture(GL_TEXTURE0);
                g_gpu_stat_copies++;
            }
            glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, dst); glActiveTexture(GL_TEXTURE0);
            int x0 = st.sx0 * scx, y0 = st.sy0 * scale;
            int x1 = std::min((st.sx1 + 1) * scx, w), y1 = std::min((st.sy1 + 1) * scale, h);
            if (cut_on) { x0 = std::max(x0, (int)(cut[0] * w)); y0 = std::max(y0, (int)(cut[1] * h)); x1 = std::min(x1, (int)(cut[2] * w)); y1 = std::min(y1, (int)(cut[3] * h)); }
            if (x1 <= x0 || y1 <= y0) continue;
            if (b.date) {
                if (!bbox_ok) continue;
                // stencil = 1 where the destination alpha passes the test (from the copy taken above)
                glScissor(b.bx0, b.by0, b.bx1 - b.bx0, b.by1 - b.by0);
                glEnable(GL_STENCIL_TEST); glStencilMask(0xff);
                glClear(GL_STENCIL_BUFFER_BIT);
                glStencilFunc(GL_ALWAYS, 1, 0xff); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
                glColorMask(0, 0, 0, 0); glDepthMask(0); glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND);
                glUseProgram(date_prog);
                glUniform1i(uloc(date_prog, "u_tex"), 1);
                glUniform1i(uloc(date_prog, "u_datm"), (int)((st.test >> 15) & 1));
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                glUseProgram(prog);
                glStencilFunc(GL_EQUAL, 1, 0xff);
                set_1i(U_DATE, 0);
            } else glDisable(GL_STENCIL_TEST);
            // pixels written with alpha: with DATE mode 2 they must fail from now on
            auto stencil_op = [&](bool writes_alpha) { if (b.date) glStencilOp(GL_KEEP, GL_KEEP, b.date == 2 && writes_alpha ? GL_ZERO : GL_KEEP); };
            const float whose = b.count ? verts[(size_t)b.first * GPU_VTX_FLOATS + 20] : 0; Dots dots(whose > .5f ? 0 : whose < -.5f ? 1 : 2);
            glScissor(x0, y0, x1 - x0, y1 - y0);
            set_1i(U_BMODE, setup_blend(st, b.copy == 2));
            const bool zte = (st.test >> 16) & 1;
            if (zte) {
                static const GLenum zf[4] = {GL_NEVER, GL_ALWAYS, GL_GEQUAL, GL_GREATER};
                glEnable(GL_DEPTH_TEST); glDepthFunc(zf[(st.test >> 17) & 3]);
            } else glDisable(GL_DEPTH_TEST);
            const bool no_draw = g_test_null;      // tests: what the processor alone needs
            const bool zw = zte && !st.zmsk && !(mid && ready[bi]);      // (they have left their depths already)
            if (mid) { if (ready[bi]) { if (zdirty && mid_copy) depths_copy(batches, bi, scene, verts); } else if (zw) zdirty = true; }
            const bool ate = (st.test & 1) != 0;
            const u32 atst = (st.test >> 1) & 7, afail = (st.test >> 12) & 3;
            if (!ate || atst == 1 || gpu_net(st)) {
                set_1i(U_ATST, -1);
                color_mask(st, true); glDepthMask(zw); stencil_op(true);
                if (!no_draw) glDrawArrays(mode, (GLint)b.first, (GLsizei)b.count);
                continue;
            }
            set_1i(U_ATST, (int)atst); set_1i(U_AREF, (int)((st.test >> 4) & 0xff));
            if (atst != 0) {                                    // pixels that pass
                set_1i(U_APASS, 1);
                color_mask(st, true); glDepthMask(zw); stencil_op(true);
                if (!no_draw) glDrawArrays(mode, (GLint)b.first, (GLsizei)b.count);
            }
            if (afail != 0) {                                   // pixels that fail: partial writes
                set_1i(U_APASS, 0);
                if (afail == 1) { color_mask(st, true); glDepthMask(0); stencil_op(true); }
                else if (afail == 2) { glColorMask(0, 0, 0, 0); glDepthMask(zw); stencil_op(false); }
                else { color_mask(st, false); glDepthMask(0); stencil_op(false); }
                if (!no_draw) glDrawArrays(mode, (GLint)b.first, (GLsizei)b.count);
            }
        }
        if (early) { clip_control(0x8CA1, 0x935E); glDisable(0x864F); } if (mid) range(false);
        pick(0);
        // leave GL as the presenter expects it
        glDisable(GL_STENCIL_TEST); glStencilMask(0xff);
        glColorMask(1, 1, 1, 1); glDepthMask(1);
        glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST);
        glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, 0);
        glBindVertexArray(0); glUseProgram(0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
};
GpuBackend* gpu_backend_gl() {
    static GLBackend* b = nullptr;
    if (b) return b;
    GLBackend* n = new GLBackend();
    if (!n->init()) { delete n; return nullptr; }
    return b = n;
}
// The first start with a new version or a new driver: the driver turns the big programs into its own code, which takes 10 to 20 seconds even on a fast PC (after that it remembers them, by the program's file). That
// happened on the thread that draws, when the game asked for its first picture, and the title stood still all that time. Now this program is started a second time from Play Ball on, without a window, and has the
// driver make them while the intro runs and the disc is read (gpu_programs); the renderer takes them from a file. Not on a thread of the game: the driver then held up the window for three seconds.
// If it can't be started everything goes as before. MVP_AHEAD=0: not, for tests
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
static HANDLE s_ahead = nullptr; static u64 s_ahead_t = 0; bool gpu_first_start() { return s_ahead_t != 0; }      // (a few seconds are left for the first picture even so: the title says what it is, until the game has its own)
void gpu_prepare() {
    if (g_gpu_api != GPU_API_GL || s_be || s_ahead || (std::getenv("MVP_AHEAD") && std::getenv("MVP_AHEAD")[0] == '0') || made_read(false)) return;
    std::wstring me(32768, L'\0'); const DWORD n = GetModuleFileNameW(nullptr, &me[0], (DWORD)me.size()); if (!n || n >= me.size()) return; me.resize(n); std::wstring line = L"\"" + me + L"\" --gpu-programs";
    STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{}; if (!CreateProcessW(me.c_str(), &line[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return;
    CloseHandle(pi.hThread); s_ahead = pi.hProcess; s_ahead_t = host_time_ns();
}
bool gpu_preparing() {                                                    // (waited for 45 seconds at the most. It goes on by itself then, and the next start has them)
    if (!s_ahead) return false; const bool done = WaitForSingleObject(s_ahead, 0) != WAIT_TIMEOUT; const double t = (host_time_ns() - s_ahead_t) / 1e9; if (!done && t < 45) return true; DWORD c = 1; if (done) GetExitCodeProcess(s_ahead, &c);
    rlog("gpu", "the programs for the graphics card: %s, %.1f s", !c ? "ready" : "not ready", t); CloseHandle(s_ahead); s_ahead = nullptr; return false;
}
#else
void gpu_prepare() {} bool gpu_preparing() { return false; } bool gpu_first_start() { return false; }
#endif
int gpu_programs() {                                                      // that second start: 0 when they are made
    if (SDL_InitSubSystem(SDL_INIT_VIDEO)) return 2; SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_Window* const w = SDL_CreateWindow("MVP 27", 0, 0, 16, 16, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN); extern bool gl_load(void* (*)(const char*)); if (!w || !SDL_GL_CreateContext(w) || !gl_load(SDL_GL_GetProcAddress)) return 3;
    extern std::string g_card, g_card_driver; g_card = (const char*)glGetString(GL_RENDERER); g_card_driver = (const char*)glGetString(GL_VERSION); g_gpu_api = GPU_API_GL;      // (should the driver crash here, that is written down, and the game itself draws more carefully at once)
    s_making = true; auto* b = new GLBackend(); if (!b->init()) return 4; b->warm(); return made_write() ? 0 : 5;
}
#else
GpuBackend* gpu_backend_gl() { return nullptr; } void gpu_pictures_ahead() {} void gpu_prepare() {} bool gpu_preparing() { return false; } bool gpu_first_start() { return false; } int gpu_programs() { return 1; }
#endif
#if !defined(MVP_METAL)
GpuBackend* gpu_backend_metal() { return nullptr; }
#endif
#if !defined(MVP_VULKAN)
GpuBackend* gpu_backend_vulkan() { return nullptr; }
#endif
