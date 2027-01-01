#include <exception>
#include <filesystem>
// Memory map, ELF loading, call dispatch, logging, entry point.
#include "ee_ops.h"
#include "ee_runtime.h"
#include "iop.h"
#include "settings.h"
#include "music_import.h"
#include "paths.h"
#include "soundtrack.h"
#include "loc_patch.h"
#include "mod_iso.h"
#include <atomic>
#include <thread>
#include <algorithm>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <map>
#include <fstream>
#include <sstream>
#include <mutex>
#include <string>
#include <vector>
#include <csignal>
#if !defined(_WIN32)
#include <sys/resource.h>
#endif

RuntimeConfig g_cfg;
extern int g_year_shift;                     // hle.cpp: the calendar's first year - 2005
bool g_opt_nodh = false;                     // no DH in either league (era packs before 1973)
bool g_opt_dh = false;                       // CPU play "2026 rules": the DH in every park (tools/recomp/patches.txt)
float g_sim_drain = -1.0f, g_sim_pull = -1.0f;      // patches.txt: tiring and pitching changes in simulated games (-1: the game's)
bool g_opt_hook = false;                     // ... pitchers taken out earlier in simulated games
float g_sim_steal = -1.0f;                 // patches.txt: steal attempts in simulated games (-1: the game's 0.3728)
bool g_opt_steal = false;                    // ... and stolen-base attempts in simulated games at today's rate
static bool g_era_pack = false; int g_era_year = 0;   // a league pack of a past season (tools/eras)
bool g_opt_fastboot = std::getenv("MVP_SLOWBOOT") == nullptr;   // no 4 s black wait at boot (tools/recomp/patches.txt)
bool g_opt_widescreen = false;               // --widescreen: EA's hidden 16:9 mode (tools/recomp/patches.txt)
u8* g_ram = nullptr;
u8 g_spr[0x4000];

// ---------------------------------------------------------------- the end of the program
// Once the window is there the program always ends by this way. On Windows none of the libraries' own endings run (TerminateProcess): the graphics driver, with a recorder's hook in it, fell over in its own
// ending while our other threads were still drawing, after the player had left; and the last lines of the log were lost with it
#ifdef _WIN32
extern "C" __declspec(dllimport) void* __stdcall GetCurrentProcess(void); extern "C" __declspec(dllimport) int __stdcall TerminateProcess(void*, unsigned);      // (windows.h comes further down)
#endif
[[noreturn]] void host_kill(int rc) {
    std::fflush(nullptr);
#ifdef _WIN32
    TerminateProcess(GetCurrentProcess(), (unsigned)rc);
#endif
    std::_Exit(rc);
}
[[noreturn]] void host_end(const char* why) {
    static std::atomic<int> once{0}; extern void host_sleep_ns(u64); if (once.exchange(1)) for (;;) host_sleep_ns(100000000);
    std::fprintf(stderr, "%s\n", why); std::fflush(stderr);
    std::thread([] { for (int i = 0; i < 80; i++) host_sleep_ns(100000000); std::fprintf(stderr, "(something did not come to an end)\n"); std::fflush(stderr);
#ifdef _WIN32
        TerminateProcess(GetCurrentProcess(), 0);
#endif
        std::_Exit(0); }).detach();                       // whatever hangs: gone after eight seconds
    extern void feel_end(), pad_time_end(), snd_audio_shutdown(), features_end(), backup_wait();
    pad_time_end(); feel_end(); snd_audio_shutdown(); features_end(); backup_wait(); std::fprintf(stderr, "ended\n"); host_kill(0);
}

// ---------------------------------------------------------------- logging
static std::map<std::string, int> s_logcount;
static std::recursive_mutex s_log_mx;   // recursive: the crash/SIGINT handler logs from inside rlog too
std::string g_roster_status = "Original (2007)";
// MVP_TITLELOG: from the intro to "Press Start", what is seen and heard and when (tests)
bool title_logs() { static const bool on = std::getenv("MVP_TITLELOG") != nullptr; return on; }
void title_log(const char* fmt, ...) { if (!title_logs()) return; u64 host_time_ns(); char b[400]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a); fprintf(stderr, "[title] %.0f ms: %s\n", host_time_ns() / 1e6, b); }
std::atomic<int> g_title_ring{0}; bool title_logs();      // the ring's place, as it was drawn last
void title_seen() {                                                    // a picture goes into the window: does the ring stand where it stood?
    if (!title_logs()) return; u64 host_time_ns(); static int ring = 0; static u64 at = 0; static double most = 0; const int r = g_title_ring; if (r == ring) return; const u64 now = host_time_ns(); const double ms = (now - at) / 1e6; if (at && ms > 50 && ms < 60000) title_log("the ring stood still for %.0f ms", ms); ring = r; at = now; (void)most;
}
void rlog(const char* key, const char* fmt, ...) {
    std::lock_guard<std::recursive_mutex> lk(s_log_mx);  // the graphics / raster threads log too
    int& n = s_logcount[key];
    static const char* unlimited = std::getenv("MVP_LOG_ALL");    // MVP_LOG_ALL=key1,key2: no print limit for these keys
    if (unlimited && n >= 0) { const char* p = std::strstr(unlimited, key); size_t kl = std::strlen(key);
        if (p && (p == unlimited || p[-1] == ',') && (p[kl] == 0 || p[kl] == ',')) n = -1000000000; }
    if (++n > g_cfg.log_limit) { if (n == g_cfg.log_limit + 1) fprintf(stderr, "[%s] (further messages suppressed)\n", key); return; }
    va_list ap; va_start(ap, fmt);
    static const bool with_frame = std::getenv("MVP_LOG_FRAMES") != nullptr;   // prefix lines with the game frame
    if (with_frame) { extern u64 g_game_frames; fprintf(stderr, "f%llu ", (unsigned long long)g_game_frames); }
    fprintf(stderr, "[%s] ", key); vfprintf(stderr, fmt, ap); fputc('\n', stderr);
    va_end(ap);
}
u32 g_trace_ring[4096]; u32 g_trace_pos; u32 g_hits[0x200000];
u32 g_watch_lo = 0xffffffff, g_watch_hi = 0xffffffff;
u32 g_rwatch_lo = 0xffffffff, g_rwatch_hi = 0xffffffff;       // MVP_RWATCH=lo-hi: log reads
void ee_rwatch_hit(u32 a, int size) {
    EEContext* c = kernel_current();
    rlog("rwatch", "read %08x (%d bytes) in fn %08x ra=%08x", a, size, g_trace_ring[(g_trace_pos - 1) & 4095], c ? c->r[31].UW[0] : 0);
}
u32 g_logcall = 0xffffffff;                                   // MVP_LOGCALL=addr: log args/return of one function
static u32 s_lc_pos = 0, s_lc_a0 = 0;
static std::string lc_str(u32 a) {            // printable guest string at a, or ""
    std::string o; if (a < 0x100000 || a >= EE_RAM_SIZE) return o;
    for (u32 i = 0; i < 80; i++) { u8 ch = g_ram[a + i]; if (!ch) break; if (ch < 32 || ch > 126) return ""; o += (char)ch; }
    return o.size() >= 2 ? o : "";
}
static bool s_lc_on = true;
void ee_logcall_enter(EEContext* c, u32 a) {
    static const int every = std::getenv("MVP_LOGCALL_EVERY") ? std::atoi(std::getenv("MVP_LOGCALL_EVERY")) : 1;   // sample one call in n
    static u64 nth = 0; if (every > 1 && (nth++ % every) != 0) { s_lc_on = false; return; }
    s_lc_on = true;
    // MVP_LOGCALL_IF="a2:0=170": only calls where the word at register + offset has that value
    static const char* cond = std::getenv("MVP_LOGCALL_IF");
    if (cond) {
        u32 v = c->r[4 + (cond[1] - '0')].UW[0];
        if (cond[2] == '=') { s_lc_on = v == (u32)std::strtoul(cond + 3, nullptr, 0); if (!s_lc_on) return; goto on; }   // "a3=684": the register itself
        char* q; u32 off = (u32)std::strtoul(cond + 3, &q, 0); u32 want = (u32)std::strtoul(q + 1, nullptr, 0);
        s_lc_on = v >= 0x10000 && v < EE_RAM_SIZE - off && ee_rd<u32>(v + off) == want;
        if (!s_lc_on) return;
    }
    on:
    fprintf(stderr, "[logcall] %08x(a0=%08x a1=%08x a2=%08x a3=%08x) ra=%08x t=%.3f\n", a, c->r[4].UW[0], c->r[5].UW[0], c->r[6].UW[0], c->r[7].UW[0], c->r[31].UW[0], host_time_ns() / 1e9);
    if (false) rlog("logcall", "%08x(a0=%08x a1=%08x a2=%08x a3=%08x) ra=%08x t=%.3f", a, c->r[4].UW[0], c->r[5].UW[0], c->r[6].UW[0], c->r[7].UW[0], c->r[31].UW[0], host_time_ns() / 1e9);
    for (int k = 4; k < 8; k++) { std::string t = lc_str(c->r[k].UW[0]); if (!t.empty()) fprintf(stderr, "   a%d = \"%s\"\n", k - 4, t.c_str()); }
    // MVP_LOGCALL_PEEK="a0:0:1020:1780:20,a0:0:1740": follow pointers from a register (a0-a3) through those offsets
    static const char* peek = std::getenv("MVP_LOGCALL_PEEK");
    if (peek) {
        fprintf(stderr, "   peek:");
        for (const char* p = peek; *p;) {
            u32 v = c->r[4 + (p[1] - '0')].UW[0]; p += 2; fprintf(stderr, " [%08x", v);
            while (*p == ':') { u32 off = (u32)std::strtoul(p + 1, (char**)&p, 0); v = (v >= 0x10000 && v < EE_RAM_SIZE - off) ? ee_rd<u32>(v + off) : 0xdeadbeef; fprintf(stderr, " +%u=%08x", off, v); }
            fprintf(stderr, "]"); if (*p == ',') p++;
        }
        fprintf(stderr, "\n");
    }
    static const bool hex = std::getenv("MVP_LOGCALL_HEX") != nullptr;      // first bytes behind a1 (short or unprintable names)
    if (hex) { u32 a1 = c->r[5].UW[0]; if (a1 >= 0x100000 && a1 < EE_RAM_SIZE - 16) { fprintf(stderr, "   a1 bytes:"); for (int k = 0; k < 12; k++) fprintf(stderr, " %02x", g_ram[a1 + k]); fprintf(stderr, "\n"); } }
    static const int hist = std::getenv("MVP_LOGCALL_HIST") ? std::atoi(std::getenv("MVP_LOGCALL_HIST")) : 0;   // the calls before this one
    if (hist > 0) { fprintf(stderr, "   before:"); for (int k = hist; k >= 1; k--) fprintf(stderr, " %08x", g_trace_ring[(g_trace_pos - k) & 4095]); fprintf(stderr, "\n"); }
    static int shown = 0; static const bool all_stacks = std::getenv("MVP_LOGCALL_STACK") != nullptr;
    s_lc_a0 = c->r[4].UW[0];
    if (shown++ < 3 || all_stacks) { fprintf(stderr, "   stack:"); for (int k = 0; k < c->shadow_n && k < 64; k++) fprintf(stderr, " %08x", c->shadow[k]); fprintf(stderr, "\n"); }
    s_lc_pos = g_trace_pos;
}
void ee_logcall_leave(EEContext* c, u32 a) {
    if (!s_lc_on) return;
    fprintf(stderr, "[logcall] %08x -> v0=%08x\n", a, c->r[2].UW[0]);
    static const int soff = std::getenv("MVP_LOGCALL_STROFF") ? std::atoi(std::getenv("MVP_LOGCALL_STROFF")) : -1;   // string at a0 + n after the call
    if (soff >= 0) fprintf(stderr, "   [a0+%d] = \"%s\"\n", soff, lc_str(s_lc_a0 + (u32)soff).c_str());
    static const bool tree = std::getenv("MVP_LOGCALL_TREE") != nullptr; static int shown = 0;
    if (tree && shown++ < 40) { fprintf(stderr, "   called:"); for (u32 p = s_lc_pos; p != g_trace_pos && p - s_lc_pos < 400; p++) fprintf(stderr, " %08x", g_trace_ring[p & 4095]); fprintf(stderr, "\n"); }
}
// MVP_DBG_SYMTAB=1 (trace builds): watches the game's symbol table (object at 0x8f3980: count, size, slots; the
// run-time linker's name -> value map). Reports every write to the slot array that does not come from the table's
// own insert/remove code, and the first vblank at which a slot holds something that is not a pointer into RAM.
static bool s_dbg_symtab = false; static u32 s_symtab_slots = 0, s_symtab_size = 0;
void dbg_symtab_check(u64 vblank) {
    static int init = 0; if (!init) { init = 1; s_dbg_symtab = std::getenv("MVP_DBG_SYMTAB") != nullptr; }
    if (!s_dbg_symtab) return;
    u32 size = ee_rd<u32>(0x8f3984), slots = ee_rd<u32>(0x8f3988);
    if (slots != s_symtab_slots || size != s_symtab_size) {
        fprintf(stderr, "[symtab] vblank %llu: slots %08x size %u count %u\n", (unsigned long long)vblank, slots, size, ee_rd<u32>(0x8f3980));
        s_symtab_slots = slots; s_symtab_size = size;
#ifdef EE_TRACE
        g_watch_lo = slots & 0x1fffffff; g_watch_hi = g_watch_lo + size * 4;
#endif
    }
    static int reported = 0;
    for (u32 i = 0; slots && i < size && reported < 20; i++) {
        u32 v = ee_rd<u32>(slots + 4 * i);
        if (v && ((v & 0x1fffffff) < 0x00100000 || (v & 0x1fffffff) >= EE_RAM_SIZE || (v & 3))) {
            reported++; fprintf(stderr, "[symtab] vblank %llu: slot %u of %u holds %08x; around:", (unsigned long long)vblank, i, size, v);
            for (int k = -4; k < 12; k++) fprintf(stderr, " %08x", ee_rd<u32>(slots + 4 * (i + k)));
            fprintf(stderr, "\n");
        }
    }
}
bool g_abi_check = false;
void ee_abi_violation(EEContext* c, u32 fn, const u64* sv) {
    u32 first = ee_rd<u32>(fn);
    if ((first >> 16) != 0x27bd || !(first & 0x8000)) return;    // not a function with its own frame: a fragment that
                                                                 // was entered in the middle (jump tables, shared tails)
    static std::map<u32, int> seen; int& n = seen[fn];
    if (n++ >= 3 || seen.size() > 60) return;                    // each function three times, 60 functions
    { extern u64 kernel_vblank_count(); fprintf(stderr, "v%llu ", (unsigned long long)kernel_vblank_count()); }
    static const char* nm[10] = {"s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "sp", "fp"};
    fprintf(stderr, "[abi] %08x returned with", fn);
    for (int i = 0; i < 10; i++) { u64 now = c->r[i < 8 ? 16 + i : i == 8 ? 29 : 30].UD[0]; if (now != sv[i]) fprintf(stderr, " %s %08x->%08x", nm[i], (u32)sv[i], (u32)now); }
    fprintf(stderr, "  called from:");
    for (int k = c->shadow_n > 8 ? c->shadow_n - 8 : 0; k < c->shadow_n; k++) fprintf(stderr, " %08x", c->shadow[k]);
    fprintf(stderr, "\n");
}
void ee_watch_hit(u32 a, u64 v, int size) {
    EEContext* c = kernel_current();
    if (s_dbg_symtab) {
        u32 fn = g_trace_ring[(g_trace_pos - 1) & 4095];
        if (fn == 0x0055d868 || fn == 0x0055da60) return;            // the table's own insert (and growth) and remove
        static int n = 0; if (n++ > 40) return;
        fprintf(stderr, "[symtab] foreign write %08x <- %llx (%d bytes) ra=%08x fn=%08x stack:", a, (unsigned long long)v, size, c ? c->r[31].UW[0] : 0, fn);
        if (c) for (int k = c->shadow_n > 12 ? c->shadow_n - 12 : 0; k < c->shadow_n; k++) fprintf(stderr, " %08x", c->shadow[k]);
        fprintf(stderr, "\n"); return;
    }
    static int nw = 0; if (nw++ > 3000) return;
    fprintf(stderr, "[watch] write %08x <- %llx (%d bytes) ra=%08x stack:", a, (unsigned long long)v, size, c ? c->r[31].UW[0] : 0);
    if (c) for (int k = c->shadow_n > 16 ? c->shadow_n - 16 : 0; k < c->shadow_n; k++) fprintf(stderr, " %08x", c->shadow[k]);
    fprintf(stderr, "\n");
}
void ee_dump_trace() {
    // most recent distinct functions, newest last
    std::vector<u32> seen;
    for (u32 i = 0; i < 4096 && seen.size() < 48; i++) {
        u32 a = g_trace_ring[(g_trace_pos - 1 - i) & 4095];
        if (!a) break;
        if (std::find(seen.begin(), seen.end(), a) == seen.end()) seen.push_back(a);
    }
    fprintf(stderr, "recent distinct guest functions (newest last):\n");
    for (size_t i = seen.size(); i-- > 0;) fprintf(stderr, " %08x", seen[i]);
    fprintf(stderr, "\n");
}
void rfatal(const char* fmt, ...) {
    va_list ap; va_start(ap, fmt);
    fprintf(stderr, "[FATAL] "); vfprintf(stderr, fmt, ap); fputc('\n', stderr);
    va_end(ap);
    ee_dump_trace();
    { extern void kernel_dump(); extern EEContext* kernel_active_ctx(); kernel_dump();
      EEContext* c = kernel_active_ctx();
      if (c && c->shadow_n > 0) { fprintf(stderr, "active stack:"); for (int k = 0; k < c->shadow_n && k < 1024; k++) fprintf(stderr, " %08x", c->shadow[k]); fprintf(stderr, "\n"); } }
    // (what the game's memory looked like, for whoever has to find out: the part of it that is in use)
    if (g_ram) if (FILE* f = fopen(std::getenv("MVP_HOME") ? (std::string(std::getenv("MVP_HOME")) + "/crash_memory.bin").c_str() : "crash_memory.bin", "wb")) { size_t n = 64u << 20; while (n > (1u << 20) && std::all_of(g_ram + n - (1 << 20), g_ram + n, [](u8 b) { return !b; })) n -= 1u << 20; fwrite(g_ram, 1, n, f); fclose(f); fprintf(stderr, "memory: crash_memory.bin, %d MB\n", (int)(n >> 20)); }
    fflush(stderr); fflush(stdout); { extern void feel_panic(); feel_panic(); }
    host_kill(1);          // not exit(): static destructors can wait for ever on the graphics and audio threads
}

// ---------------------------------------------------------------- memory
void mem_init() {
    g_ram = (u8*)std::calloc(1, EE_RAM_SIZE + 64);
    if (!g_ram) rfatal("out of memory");
    std::memset(g_spr, 0, sizeof g_spr);
}

u8* ee_ptr_slow(u32 a) {
    switch (a >> 28) {
        case 0x0: case 0x2: case 0x3: case 0x8: case 0x9: case 0xA: case 0xB: {
            u32 p = a & 0x0fffffff;
            if (p < EE_RAM_SIZE) return g_ram + p;
            if ((a >> 28) == 0 || p >= 0x10000000) break;
            break;
        }
        case 0x7:
            if ((a & 0x0fffffff) < 0x4000) return g_spr + (a & 0x3fff);
            break;
        default: break;
    }
    if ((a & 0x0fffffff) >= 0x10000000 || (a & 0xf0000000) == 0x10000000 || (a & 0xf0000000) == 0x12000000) return nullptr;
    if ((a & 0xfff00000) == 0x1fc00000 || (a & 0xfff00000) == 0xbfc00000) return nullptr;   // BIOS
    return nullptr;
}

u64 ee_rd_far(u32 a, int size) {
    if (const u8* p = ee_ptr_slow(a)) { u64 v = 0; std::memcpy(&v, p, (size_t)size); return v; }
    return ee_hw_read(a, size);
}
void ee_wr_far(u32 a, u64 v, int size) { if (u8* p = ee_ptr_slow(a)) std::memcpy(p, &v, (size_t)size); else ee_hw_write(a, v, size); }
void ee_rd128_far(u32 a, GPR128* o) { if (const u8* p = ee_ptr_slow(a)) std::memcpy(o, p, 16); else ee_hw_read128(a, o); }
void ee_wr128_far(u32 a, const GPR128* v) { if (u8* p = ee_ptr_slow(a)) std::memcpy(p, v, 16); else ee_hw_write128(a, v); }

// ---------------------------------------------------------------- ELF
bool elf_load(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    std::vector<u8> d;
    fseek(f, 0, SEEK_END); d.resize(ftell(f)); fseek(f, 0, SEEK_SET);
    if (fread(d.data(), 1, d.size(), f) != d.size()) { fclose(f); return false; }
    fclose(f);
    if (d.size() < 52 || std::memcmp(d.data(), "\x7f" "ELF", 4) != 0) return false;
    u32 phoff; u16 phnum;
    std::memcpy(&phoff, &d[28], 4); std::memcpy(&phnum, &d[44], 2);
    for (int i = 0; i < phnum; i++) {
        u32 ph[8]; std::memcpy(ph, &d[phoff + 32 * i], 32);
        if (ph[0] != 1) continue;
        u32 off = ph[1], va = ph[2], fsz = ph[4], msz = ph[5];
        std::memcpy(g_ram + (va & 0x01ffffff), &d[off], fsz);
        std::memset(g_ram + (va & 0x01ffffff) + fsz, 0, msz - fsz);
        rlog("elf", "loaded segment va=%08x filesz=%x memsz=%x", va, fsz, msz);
    }
    return true;
}

// ---------------------------------------------------------------- dispatch
// Indirect calls (virtual methods, jump tables, function pointers) were a binary search over the 30 000 functions
// on every call: 6 % of the main thread in a simulated season. A flat table over the executable's code range answers
// in one load (built once; 16 MB of pointers).
static EEFunc* s_func_flat = nullptr; static u32 s_flat_lo = 0, s_flat_hi = 0;
static void build_func_flat() {
    if (!g_ee_funcs_count) return;
    s_flat_lo = g_ee_funcs[0].start & ~3u; s_flat_hi = (g_ee_funcs[g_ee_funcs_count - 1].start & ~3u) + 4;
    s_func_flat = (EEFunc*)calloc((s_flat_hi - s_flat_lo) / 4, sizeof(EEFunc));
    if (!s_func_flat) return;
    for (size_t i = 0; i < g_ee_funcs_count; i++) if ((g_ee_funcs[i].start & 3) == 0) s_func_flat[(g_ee_funcs[i].start - s_flat_lo) / 4] = g_ee_funcs[i].fn;
    extern void hle_view_pitching(EEContext*); if (0x463018 - s_flat_lo < s_flat_hi - s_flat_lo) s_func_flat[(0x463018 - s_flat_lo) / 4] = hle_view_pitching;      // (only ever called through a table of the game's: camera.cpp)
}
EEFunc ee_find_func(u32 addr) {
    if (!s_func_flat) build_func_flat();
    if (s_func_flat) return (addr - s_flat_lo < s_flat_hi - s_flat_lo && (addr & 3) == 0) ? s_func_flat[(addr - s_flat_lo) / 4] : nullptr;
    size_t lo = 0, hi = g_ee_funcs_count;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (g_ee_funcs[mid].start < addr) lo = mid + 1; else hi = mid;
    }
    if (lo < g_ee_funcs_count && g_ee_funcs[lo].start == addr) return g_ee_funcs[lo].fn;
    return nullptr;
}

static EEFuncAt find_label(u32 addr) {
    size_t lo = 0, hi = g_ee_labels_count;                 // table is sorted by address
    while (lo < hi) { size_t mid = (lo + hi) / 2; if (g_ee_labels[mid].addr < addr) lo = mid + 1; else hi = mid; }
    return (lo < g_ee_labels_count && g_ee_labels[lo].addr == addr) ? g_ee_labels[lo].fn : nullptr;
}

static const bool s_strict_calls = std::getenv("MVP_STRICT") != nullptr;   // file scope: no guarded statics (coroutines!)
void ee_call(EEContext* c, u32 addr) {
    addr &= 0x1fffffff;                    // kseg mirrors of code
    if (g_cfg.trace_calls) fprintf(stderr, "call %08x\n", addr);
    if (EEFunc fn = ee_find_func(addr)) { fn(c); return; }
    if (EEFuncAt fa = find_label(addr)) { fa(c, addr); return; }
    if (g_mod_code && addr >= 0x00100000 && addr < 0x008542a4) { ee_interpret(c, addr); return; }        // a mod's own code
    { extern bool ee_ram_code_at(u32);       // code the game loaded into RAM
      if (ee_ram_code_at(addr)) { ee_interpret(c, addr); return; } }
    // A call into data means state already diverged from real hardware. Log it and carry on (returning 0)
    // instead of dying; set MVP_STRICT=1 to stop here while debugging.
    const bool strict = s_strict_calls;
    if (!strict && addr != 0) {
        // inside the program's code: the recompiler has no entry point there. That is a hole in the recompiler, not
        // a wild pointer - the caller's frame is lost if this was a fall-through (see findings, session 20).
        if (addr >= 0x00100000 && addr < 0x008542a4) rlog("no-entry", "jump to %08x: no entry point there (ra=%08x), skipped", addr, c->r[31].UW[0]);
        else {
            rlog("bad-call", "call to non-code address %08x (ra=%08x) skipped; it holds %08x %08x %08x %08x %08x %08x", addr, c->r[31].UW[0],
                 ee_rd<u32>(addr), ee_rd<u32>(addr + 4), ee_rd<u32>(addr + 8), ee_rd<u32>(addr + 12), ee_rd<u32>(addr + 16), ee_rd<u32>(addr + 20));
            if (const char* dir = std::getenv("MVP_DUMP_BADCALL")) {            // the memory around the first few targets, to look at
                static int n = 0;
                if (n++ < 6 && addr >= 0x00110000 && addr < 0x01ff0000) {
                    char fn[512]; std::snprintf(fn, sizeof fn, "%s/badcall_%08x.bin", dir, addr);
                    if (FILE* f = std::fopen(fn, "wb")) { std::fwrite(g_ram + addr - 0x10000, 1, 0x20000, f); std::fclose(f); }
                }
            }
        }
        c->r[2].UD[0] = 0;
        return;
    }
    fprintf(stderr, "regs: v0=%08x v1=%08x a0=%08x a1=%08x a2=%08x a3=%08x s0=%08x s1=%08x s2=%08x s3=%08x sp=%08x\n",
            c->r[2].UW[0], c->r[3].UW[0], c->r[4].UW[0], c->r[5].UW[0], c->r[6].UW[0], c->r[7].UW[0],
            c->r[16].UW[0], c->r[17].UW[0], c->r[18].UW[0], c->r[19].UW[0], c->r[29].UW[0]);
    rfatal("indirect call to unknown address %08x (ra=%08x)", addr, c->r[31].UW[0]);
}

static void on_signal(int sig);
// ---------------------------------------------------------------- sampling profiler (Linux, MVP_PROF=file)
#if defined(__linux__)
#include <sys/time.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <ucontext.h>
#include <execinfo.h>
#include <dlfcn.h>
static uintptr_t s_prof_pc[1 << 20]; static volatile u32 s_prof_n = 0;
extern u64 g_game_frames;
static const u64 s_prof_from = std::getenv("MVP_PROF_FROM") ? std::strtoull(std::getenv("MVP_PROF_FROM"), nullptr, 10) : 0;
static uintptr_t s_prof_caller[1u << 20]; static void on_segv_marker() {}
static void on_prof(int, siginfo_t*, void* uc) {
    if (syscall(SYS_gettid) != getpid()) return;          // the emulation thread only
    u32 n = s_prof_n; if (n >= (1u << 20) || g_game_frames < s_prof_from) return;
#if defined(__aarch64__)
    s_prof_pc[n] = (uintptr_t)((ucontext_t*)uc)->uc_mcontext.pc;
#elif defined(__x86_64__)
    s_prof_pc[n] = (uintptr_t)((ucontext_t*)uc)->uc_mcontext.gregs[REG_RIP];
#endif
    static const uintptr_t exe0 = [] { Dl_info di; return dladdr((void*)&on_segv_marker, &di) ? (uintptr_t)di.dli_fbase : 0; }(), exe1 = exe0 + 0x4000000;
    static const bool callers = std::getenv("MVP_PROF_CALLERS") != nullptr;        // (unwinding from inside a signal can crash)
    s_prof_caller[n] = callers ? 0 : (uintptr_t)g_game_frames;                      // (without callers: the frame, to look at single slow ones)
    if (callers && (s_prof_pc[n] < exe0 || s_prof_pc[n] >= exe1)) {                  // in a library: note our own function that called it as well
        void* bt[14]; const int k = backtrace(bt, 14);
        for (int i = 2; i < k; i++) if ((uintptr_t)bt[i] >= exe0 && (uintptr_t)bt[i] < exe1) { s_prof_caller[n] = (uintptr_t)bt[i]; break; }
    }
    s_prof_n = n + 1;
}
static void on_segv(int sig, siginfo_t* si, void* uc) {
    uintptr_t pc = 0;
#if defined(__aarch64__)
    pc = (uintptr_t)((ucontext_t*)uc)->uc_mcontext.pc;
#elif defined(__x86_64__)
    pc = (uintptr_t)((ucontext_t*)uc)->uc_mcontext.gregs[REG_RIP];
#endif
    fprintf(stderr, "\n[crash] signal %d at host pc=%lx, fault address %p\n", sig, (unsigned long)pc, si->si_addr);
    void* bt[32]; int n = backtrace(bt, 32); backtrace_symbols_fd(bt, n, 2);
    on_signal(sig);
}
static void crash_handler_install() {
    struct sigaction sa = {}; sa.sa_sigaction = on_segv; sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    static char altstack[1 << 16]; stack_t st = {}; st.ss_sp = altstack; st.ss_size = sizeof altstack; sigaltstack(&st, nullptr);
    sigaction(SIGSEGV, &sa, nullptr); sigaction(SIGBUS, &sa, nullptr);
}
static void prof_start() {
    struct sigaction sa = {}; sa.sa_sigaction = on_prof; sa.sa_flags = SA_SIGINFO | SA_RESTART; sigaction(SIGPROF, &sa, nullptr);
    itimerval t = {{0, 1000}, {0, 1000}}; setitimer(ITIMER_PROF, &t, nullptr);
}
static void prof_dump() {
    const char* f = std::getenv("MVP_PROF"); if (!f) return;
    Dl_info di; uintptr_t base = 0; if (dladdr((void*)&prof_start, &di)) base = (uintptr_t)di.dli_fbase;
    if (FILE* o = fopen(f, "w")) { fprintf(o, "base %lx\n", (unsigned long)base); for (u32 i = 0; i < s_prof_n; i++) fprintf(o, "%lx %lx\n", (unsigned long)s_prof_pc[i], (unsigned long)s_prof_caller[i]); fclose(o); }
    // the memory map next to it, to put names on samples in shared libraries
    if (FILE* m = fopen("/proc/self/maps", "r")) {
        if (FILE* o = fopen((std::string(f) + ".maps").c_str(), "w")) { char buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof buf, m)) > 0) fwrite(buf, 1, n, o); fclose(o); }
        fclose(m);
    }
}
#elif defined(_WIN32)
// The same on Windows: a second thread looks a thousand times a second where the first one is. MVP_PROF, or "profile = 1" in mvp07.ini: mvp07.prof, renewed every 20 seconds:
// "x <address in the program> <times>", "m <library> <times>", and how the time went on (frames).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <timeapi.h>
#include <map>
#include <thread>
#include <unordered_map>
extern u64 g_game_frames;
// What goes wrong for good leaves a line in the log: which error, where (library and offset; the program's own offsets can be looked up in the build that was given out) and how it got there
static LPTOP_LEVEL_EXCEPTION_FILTER s_filter_before = nullptr;
void gpu_crashed_in(const char* module); static bool s_crash_told = false;
static void crash_place(const char* what, DWORD64 at) {
    HMODULE m = nullptr; char name[MAX_PATH] = "?"; if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)at, &m) && m) GetModuleFileNameA(m, name, sizeof name); const char* e = std::strrchr(name, '\\'); fprintf(stderr, "[crash] %s %s+%llx\n", what, e ? e + 1 : name, (unsigned long long)(m ? at - (DWORD64)m : at)); if (!s_crash_told) { s_crash_told = true; gpu_crashed_in(e ? e + 1 : name); }      // (the first place alone: where it happened)
}
static LONG WINAPI on_crash(EXCEPTION_POINTERS* x) {
    static LONG once = 0; if (InterlockedExchange(&once, 1)) return s_filter_before ? s_filter_before(x) : EXCEPTION_CONTINUE_SEARCH;
    const EXCEPTION_RECORD& r = *x->ExceptionRecord; fprintf(stderr, "\n[crash] error %08lx", r.ExceptionCode); if (r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r.NumberParameters > 1) fprintf(stderr, " (%s %llx)", r.ExceptionInformation[0] ? "writing" : "reading", (unsigned long long)r.ExceptionInformation[1]); fputc('\n', stderr);
    crash_place("at", (DWORD64)r.ExceptionAddress); CONTEXT c = *x->ContextRecord;
    for (int i = 0; i < 32 && c.Rip; i++) { DWORD64 base = 0, frame = 0; void* data = nullptr; if (const PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &base, nullptr)) RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &data, &frame, nullptr); else { if (IsBadReadPtr((void*)c.Rsp, 8)) break; c.Rip = *(DWORD64*)c.Rsp; c.Rsp += 8; } if (c.Rip) crash_place("  from", c.Rip); }
    fflush(stderr); return s_filter_before ? s_filter_before(x) : EXCEPTION_CONTINUE_SEARCH;
}
static void crash_handler_install() {
    s_filter_before = SetUnhandledExceptionFilter(on_crash);
    std::set_terminate([] { static LONG once = 0; if (!InterlockedExchange(&once, 1)) { const char* why = "?"; std::string w; if (std::current_exception()) try { throw; } catch (const std::exception& e) { w = e.what(); why = w.c_str(); } catch (...) {} fprintf(stderr, "\n[crash] nobody caught this: %s\n", why); fflush(stderr); } TerminateProcess(GetCurrentProcess(), 3); });
}
static void prof_dump() {}
static void prof_start() {
    HANDLE me = nullptr; DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &me, 0, FALSE, DUPLICATE_SAME_ACCESS); if (!me) return;
    std::thread([me] {
        if (const char* e = std::getenv("MVP_PROF")) Sleep((DWORD)std::max(0, std::atoi(e)) * 1000);      // (a number: so many seconds after the start)
        const uintptr_t base = (uintptr_t)GetModuleHandleW(nullptr); const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew); const uintptr_t size = nt->OptionalHeader.SizeOfImage;
        std::unordered_map<uintptr_t, u32> in, out, by; u64 n = 0, idle = 0; const DWORD t0 = GetTickCount(); DWORD last = t0; const u64 f0 = g_game_frames; timeBeginPeriod(1);
        for (;;) {
            Sleep(1); CONTEXT c; c.ContextFlags = CONTEXT_FULL; if (SuspendThread(me) == (DWORD)-1) return; const bool ok = GetThreadContext(me, &c); uintptr_t via = 0; if (ok && c.Rip - base >= size) { CONTEXT w = c; for (int i = 0; i < 40 && w.Rip; i++) { DWORD64 b = 0, fr = 0; void* d = nullptr; if (const PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(w.Rip, &b, nullptr)) RtlVirtualUnwind(UNW_FLAG_NHANDLER, b, w.Rip, f, &w, &d, &fr, nullptr); else { w.Rip = *(DWORD64*)w.Rsp; w.Rsp += 8; } if (w.Rip - base < size) { via = w.Rip - base; break; } } } ResumeThread(me); if (!ok) continue; if (via) by[via]++;
            n++; if (c.Rip - base < size) in[c.Rip - base]++; else out[c.Rip]++;
            if (GetTickCount() - last < (std::getenv("MVP_PROF_EVERY") ? (DWORD)std::atoi(std::getenv("MVP_PROF_EVERY")) : 20000)) continue; last = GetTickCount();
            if (FILE* f = fopen("mvp07.prof", "w")) {
                fprintf(f, "samples %llu, %lu ms, %llu frames\n", (unsigned long long)n, (unsigned long)(last - t0), (unsigned long long)(g_game_frames - f0)); std::map<std::string, u32> lib;
                for (auto& k : out) { HMODULE h = nullptr; char name[MAX_PATH] = "?"; if (GetModuleHandleExA(6, (LPCSTR)k.first, &h) && h) GetModuleFileNameA(h, name, sizeof name); const char* e = std::strrchr(name, '\\'); FARPROC near_ = nullptr; (void)near_; char at[40]; snprintf(at, sizeof at, "+%llx", (unsigned long long)(h ? k.first - (uintptr_t)h : 0) & ~0xffull); lib[std::string(e ? e + 1 : name) + at] += k.second; }
                for (auto& k : lib) fprintf(f, "m %s %u\n", k.first.c_str(), k.second); for (auto& k : by) fprintf(f, "b %llx %u\n", (unsigned long long)k.first, k.second); for (auto& k : in) fprintf(f, "x %llx %u\n", (unsigned long long)k.first, k.second); fclose(f);
            }
        }
    }).detach();
}
#else
#if defined(__APPLE__)
#include <dlfcn.h>
#include <execinfo.h>
#include <signal.h>
#include <sys/ucontext.h>
// where it happened goes into the log (offsets, to be looked up in the build that was given out); then the system writes its own report
static void on_segv(int sig, siginfo_t* si, void* uc) {
    signal(sig, SIG_DFL); uintptr_t pc = 0;
#if defined(__arm64__)
    pc = (uintptr_t)((ucontext_t*)uc)->uc_mcontext->__ss.__pc;
#elif defined(__x86_64__)
    pc = (uintptr_t)((ucontext_t*)uc)->uc_mcontext->__ss.__rip;
#endif
    auto place = [](const char* what, uintptr_t at) { Dl_info d{}; const bool ok = dladdr((void*)at, &d) && d.dli_fname; const char* e = ok ? std::strrchr(d.dli_fname, '/') : nullptr; fprintf(stderr, "[crash] %s %s+%lx %s\n", what, e ? e + 1 : "?", (unsigned long)(ok ? at - (uintptr_t)d.dli_fbase : at), ok && d.dli_sname ? d.dli_sname : ""); };
    fprintf(stderr, "\n[crash] signal %d, address %p\n", sig, si->si_addr); place("at", pc); void* bt[40]; const int n = backtrace(bt, 40); for (int i = 0; i < n; i++) place("  from", (uintptr_t)bt[i]); fflush(stderr); raise(sig);
}
static void crash_handler_install() {
    struct sigaction sa = {}; sa.sa_sigaction = on_segv; sa.sa_flags = SA_SIGINFO | SA_ONSTACK; static char altstack[1 << 17]; stack_t st = {}; st.ss_sp = altstack; st.ss_size = sizeof altstack; sigaltstack(&st, nullptr);
    for (int g : {SIGSEGV, SIGBUS, SIGILL, SIGABRT, SIGTRAP}) sigaction(g, &sa, nullptr);
}
#else
static void crash_handler_install() {}
#endif
static void prof_start() {}
static void prof_dump() {}
#endif

void prof_thread(const char* who) { const char* e = std::getenv("MVP_PROF"); if (e && !std::strcmp(e, who)) prof_start(); }          // MVP_PROF=3d, MVP_PROF=draw: the other two threads instead of the game's

// ---------------------------------------------------------------- main
static void on_signal(int sig) {
    { extern void feel_panic(); feel_panic(); }
    prof_dump(); { extern void ee_interp_stats(); ee_interp_stats(); }
    fprintf(stderr, "\n[signal %d]\n", sig);
    ee_dump_trace();
    extern void kernel_dump(); kernel_dump();
    extern void gs_dma_stats(); gs_dma_stats(); extern void ipu_stats(); ipu_stats(); extern void snd_stats(); snd_stats(); extern void vu1_block_stats(); vu1_block_stats();
    { extern u64 g_xfer_bytes_psm[64]; for (int i = 0; i < 64; i++) if (g_xfer_bytes_psm[i]) fprintf(stderr, "xfer psm %02x: %llu bytes\n", i, (unsigned long long)g_xfer_bytes_psm[i]); }
    if (const char* rd = std::getenv("MVP_RAMDUMP")) {      // MVP_RAMDUMP=file : the 32 MB of main memory at exit
        if (FILE* f = fopen(rd, "wb")) { fwrite(g_ram, 1, EE_RAM_SIZE, f); fclose(f); }
    }
    if (const char* hd = std::getenv("MVP_HITDUMP")) {      // MVP_HITDUMP=file : all function call counts
        if (FILE* f = fopen(hd, "w")) {
            for (u32 i = 0; i < 0x200000; i++) if (g_hits[i]) fprintf(f, "%08x %u\n", i << 2, g_hits[i]);
            fclose(f);
        }
    }
    if (const char* h = std::getenv("MVP_HITS")) {         // MVP_HITS=func[,func...] : call counts (EE_TRACE builds)
        std::string s(h); size_t p = 0;
        while (p < s.size()) { size_t q = s.find(',', p); if (q == std::string::npos) q = s.size();
            u32 a = (u32)std::strtoul(s.substr(p, q - p).c_str(), nullptr, 16);
            fprintf(stderr, "  calls to %08x: %u\n", a, g_hits[(a >> 2) & 0x1fffff]);
            p = q + 1; }
    }
    if (const char* dbg = std::getenv("MVP_DUMP")) {       // MVP_DUMP=addr[,addr...] : print words at exit
        std::string s(dbg); size_t p = 0;
        while (p < s.size()) { size_t q = s.find(',', p); if (q == std::string::npos) q = s.size();
            u32 a = (u32)std::strtoul(s.substr(p, q - p).c_str(), nullptr, 16);
            fprintf(stderr, "  [%08x] = %08x %08x %08x %08x\n", a, ee_rd<u32>(a), ee_rd<u32>(a + 4), ee_rd<u32>(a + 8), ee_rd<u32>(a + 12));
            p = q + 1; }
    }
    { extern void snd_audio_shutdown(); snd_audio_shutdown(); }
    host_kill(128 + sig);
}

// A mod's numbers.txt changes whole numbers in the game's own tables, for places that are not in its layout files:
//   <address in hex> <number> <number> ...        # comment
static void mod_numbers(const std::string& dir) {
    FILE* f = fopen((dir + "/numbers.txt").c_str(), "r"); if (!f) return;
    char l[512];
    while (fgets(l, sizeof l, f)) {
        if (char* h = std::strchr(l, '#')) *h = 0;
        char* e; u32 a = (u32)std::strtoul(l, &e, 16) & ~3u; if (e == l) continue;
        for (;;) { char* q = e; const long v = std::strtol(q, &e, 10); if (e == q) break; if (a >= 0x700000 && a < 0xb00000) { const s32 n = (s32)v; std::memcpy(g_ram + a, &n, 4); } a += 4; }
    }
    fclose(f);
}

bool g_launch_on = false;                               // the launcher's window only shows how the mod is put together, then the game starts by itself
int main(int argc, char** argv) {
    if (argc == 2 && !std::strcmp(argv[1], "--gpu-programs")) { extern int gpu_programs(); crash_handler_install(); std::_Exit(gpu_programs()); }      // (gs_gpu.cpp, gpu_prepare)
    rl_begin(argc, argv);
    { extern void data_dir_init(const char*); data_dir_init(argc ? argv[0] : nullptr); }   // the game folder becomes the current directory
#if !defined(_WIN32)
    {   // how many files may be open at once: 256 for an app on a Mac, which is not much with the disc, the songs, the mods and the graphics driver. (Apple's system takes no more than 10240 here)
        rlimit r{}; if (!getrlimit(RLIMIT_NOFILE, &r)) { const rlim_t was = r.rlim_cur, want = std::min<rlim_t>(r.rlim_max, 10240); if (was < want) { r.rlim_cur = want; if (setrlimit(RLIMIT_NOFILE, &r)) getrlimit(RLIMIT_NOFILE, &r); } fprintf(stderr, "open files: %llu at most (%llu before)\n", (unsigned long long)r.rlim_cur, (unsigned long long)was); }
    }
#endif
    std::signal(SIGTERM, on_signal);
    if (const char* w = std::getenv("MVP_RWATCH")) {
        g_rwatch_lo = (u32)std::strtoul(w, nullptr, 16);
        const char* d = std::strchr(w, '-'); g_rwatch_hi = d ? (u32)std::strtoul(d + 1, nullptr, 16) : g_rwatch_lo + 4;
    }
    if (const char* lc = std::getenv("MVP_LOGCALL")) g_logcall = (u32)std::strtoul(lc, nullptr, 16);
    g_abi_check = std::getenv("MVP_DBG_ABI") != nullptr;
    if (const char* w = std::getenv("MVP_WATCH")) {        // MVP_WATCH=lo-hi (hex): log guest writes to that range
        g_watch_lo = (u32)std::strtoul(w, nullptr, 16);
        const char* d = std::strchr(w, '-'); g_watch_hi = d ? (u32)std::strtoul(d + 1, nullptr, 16) : g_watch_lo + 4;
    }
    { extern void host_full_speed(); host_full_speed(); }
    std::signal(SIGINT, on_signal);
    std::signal(SIGSEGV, on_signal);
    crash_handler_install();
    if (const char* e = std::getenv("MVP_PROF")) { if (std::strcmp(e, "3d") && std::strcmp(e, "draw")) prof_start(); }
#ifdef _WIN32
    else if (FILE* f = fopen("mvp07.ini", "r")) { char l[200]; while (fgets(l, sizeof l, f)) if (!std::strncmp(l, "profile = 1", 11)) { prof_start(); break; } fclose(f); }
#endif
    if (argc >= 4 && std::string(argv[1]) == "--vu1-gen") { extern int vu1_gen(const char*, const char*); int rc = vu1_gen(argv[2], argv[3]); fflush(stderr); std::_Exit(rc); }
    if (argc >= 3 && std::string(argv[1]) == "--vu1-bench") { extern int vu1_bench(const char*, int); int rc = vu1_bench(argv[2], argc > 3 ? atoi(argv[3]) : 10); prof_dump(); fflush(stderr); std::_Exit(rc); }
    if (argc >= 4 && std::string(argv[1]) == "--gs-replay") { extern int gs_replay(const char*, const char*); int rc = gs_replay(argv[2], argv[3]); prof_dump(); if (std::getenv("MVP_REPLAY_LOOPS")) { extern void gs_stats(); gs_stats(); } fflush(stderr); std::_Exit(rc); }
    if (argc >= 5 && std::string(argv[1]) == "--make-layouts") { const std::string e = layouts_make(argv[2], argv[3], argv[4]); fprintf(stderr, "%s\n", e.empty() ? "the layouts are packed" : e.c_str()); fflush(stderr); std::_Exit(e.empty() ? 0 : 1); }
    if (argc >= 3 && std::string(argv[1]) == "--make-mod-pack") { const std::string e = modiso_make_pack(argv[2]); fprintf(stderr, "%s\n", e.empty() ? "mods/mvp27.pack is made" : e.c_str()); fflush(stderr); std::_Exit(e.empty() ? 0 : 1); }
    if (argc >= 3 && std::string(argv[1]) == "--unpack-mod") { std::string e; const bool ok = modiso_unpack_now(argv[2], e); fprintf(stderr, "%s\n", ok ? "the mod is ready" : e.c_str()); fflush(stderr); std::_Exit(ok ? 0 : 1); }
    if (argc >= 3 && std::string(argv[1]) == "--music-import") {       // convert songs into music/ without the launcher
        int bad = 0;
        for (int i = 2; i < argc; i++) { std::string e = music_import(argv[i]); if (!e.empty()) bad++; fprintf(stderr, "%s: %s\n", argv[i], e.empty() ? "imported" : e.c_str()); }
        for (const MusicTrack& t : music_tracks()) fprintf(stderr, "  %s  (%s - %s, %d:%02d)\n", t.path.c_str(), t.artist.c_str(), t.title.c_str(), (int)t.seconds / 60, (int)t.seconds % 60);
        fflush(stderr); std::_Exit(bad ? 1 : 0);
    }
    if (argc >= 4 && std::string(argv[1]) == "--music-export") {       // music/x.asf (or a song copied off the disc) -> WAV, for checking
        std::vector<s16> pcm; int rate = 0, ch = 0;
        bool ok = music_decode_asf(argv[2], pcm, rate, ch) && music_write_wav(argv[3], pcm, rate, ch);
        fprintf(stderr, ok ? "wrote %s (%d Hz, %d ch, %.1f s)\n" : "could not decode %s\n", ok ? argv[3] : argv[2], rate, ch, ch ? pcm.size() / (double)ch / rate : 0.0);
        fflush(stderr); std::_Exit(ok ? 0 : 1);
    }
    for (int i = 1; i < argc; i++) if (std::string(argv[i]) == "--config" && i + 1 < argc) settings_set_path(argv[i + 1]);
    if (settings_load(settings_path())) fprintf(stderr, "settings: %s\n", settings_path().c_str());
    if (argc >= 2 && std::string(argv[1]) == "--features") {          // list / install / remove features without the launcher
        extern int features_cli(int, char**); int rc = features_cli(argc - 2, argv + 2); fflush(stderr); std::_Exit(rc);
    }
    bool force_launcher = false, skip_launcher = false; std::string mod_iso; bool no_mod_iso = false, given = false;      // given: --game
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--trace-calls") g_cfg.trace_calls = true;
        else if (a == "--config" && i + 1 < argc) i++;
        else if (a == "--fps" && i + 1 < argc) g_settings.fps_limit = std::atoi(argv[++i]);
        else if (a == "--res" && i + 1 < argc) g_settings.internal_res = std::atoi(argv[++i]);
        else if (a == "--frameskip" && i + 1 < argc) g_settings.frameskip = std::atoi(argv[++i]);
        else if (a == "--fullscreen") g_settings.fullscreen = true;
        else if (a == "--windowed") g_settings.fullscreen = false;
        else if (a == "--4:3") g_settings.aspect = 0;
        else if ((a == "--iso" || a == "--game") && i + 1 < argc) { given = a == "--game"; g_cfg.iso_path = argv[++i]; }
        else if (a.rfind("--game=", 0) == 0) { given = true; g_cfg.iso_path = a.substr(7); }
        else if (a == "--prepare") {}
        else if (a == "--elf" && i + 1 < argc) g_cfg.elf_path = argv[++i];
        else if (a == "--mod" && i + 1 < argc) g_cfg.mods.push_back(argv[++i]);
        else if (a == "--mod-iso" && i + 1 < argc) mod_iso = argv[++i];
        else if (a == "--no-mod-iso") no_mod_iso = true;
        else if (a == "--log-limit" && i + 1 < argc) g_cfg.log_limit = std::atoi(argv[++i]);
        else if (a == "--widescreen") g_settings.aspect = 1;
        else if (a == "--aspect" && i + 1 < argc) g_settings.aspect = std::max(0, std::min(5, std::atoi(argv[++i])));
        else if (a == "--headless") { extern bool g_headless; g_headless = true; }
        else if (a == "--launcher") force_launcher = true;
        else if (a == "--play") skip_launcher = true;
        else {
            fprintf(stderr, "usage: %s [--iso game.iso] [--elf game/SLUS_215.82] [--config file.ini]\n"
                            "          [--widescreen | --4:3] [--fullscreen | --windowed] [--fps N (0 = unlimited)] [--frameskip 0-4] [--res 1-4]\n"
                            "          [--game disc.iso|disc.chd --play | --prepare --game disc.iso|disc.chd]\n"
                            "          [--launcher | --play] [--headless] [--trace-calls] [--mod-iso mod.iso | --no-mod-iso]\n", argv[0]);
            return 1;
        }
    }
    if (g_rl_prepare) { const int r = rl_prepare(g_cfg.iso_path); fflush(stderr); std::_Exit(r); }
    // straight into the game: an image was given, or RecompLauncher has started it and the disc is known. What is missing for that is shown in the launcher's window
    if ((given && skip_launcher) || (rl_on() && !force_launcher && !skip_launcher && g_cfg.iso_path.empty() && !g_settings.iso.empty())) {
        const std::string disc = given ? g_cfg.iso_path : g_settings.iso; const int r = rl_check(disc); if (r && given && rl_on()) { fflush(stderr); std::_Exit(r); }
        if (!r) { g_cfg.iso_path = disc; g_settings.mod_iso = g_settings.mod_iso || modiso_pack_waits(); skip_launcher = !modiso_pack_waits(); g_launch_on = !skip_launcher; } else skip_launcher = false;
    }
    if (rl_big_picture()) { extern bool g_full_for_now; g_full_for_now = !g_settings.fullscreen; g_settings.fullscreen = true; }
    if (std::getenv("MVP_WIDESCREEN")) g_settings.aspect = 1;
    if (const char* a = std::getenv("MVP_ASPECT")) g_settings.aspect = std::max(0, std::min(5, std::atoi(a)));
    if (const char* h = std::getenv("MVP_HUD169")) g_settings.hud_169 = std::atoi(h) != 0;
    settings_apply();
    fprintf(stderr, "MVP 07 NCAA Baseball recomp — %zu recompiled functions\n", g_ee_funcs_count);
    // window first: the launcher (settings + importing the disc) runs before anything of the game is loaded
    { extern void frontend_init(); frontend_init(); }
    if (!skip_launcher) {
        extern bool frontend_launcher(std::string& iso_path, const std::string& elf_path, bool force);
        if (!frontend_launcher(g_cfg.iso_path, g_cfg.elf_path, force_launcher)) return 0;
    }
    if (g_cfg.iso_path.empty() && !g_settings.iso.empty()) g_cfg.iso_path = g_settings.iso;
    settings_apply();
    // The disc, the mods and the songs are read while the intro runs; what is left of it stands behind the title picture. Nothing here draws or plays.
    std::atomic<bool> ready{false}; extern void frontend_intro(); extern void frontend_wait(const std::atomic<bool>& ready);
    { extern void gpu_prepare(); gpu_prepare(); }
    std::thread loading([&] {
    struct Done { std::atomic<bool>& r; ~Done() { r = true; } } done{ready};
    mem_init();
    if (!elf_load(g_cfg.elf_path.c_str())) rfatal("cannot load %s (start the game without --play and import your disc in the launcher)", g_cfg.elf_path.c_str());
    hw_init();
    if (g_cfg.iso_path.empty()) {
        // default: first .iso in game/
        const char* guesses[] = {"game/MVP 07 NCAA Baseball (USA).iso", "game/game.iso", "game/mvp07.iso"};
        for (const char* g : guesses) if (FILE* f = fopen(g, "rb")) { fclose(f); g_cfg.iso_path = g; break; }
    }
    if (g_cfg.iso_path.empty() || !iso_open(g_cfg.iso_path.c_str()))
        fprintf(stderr, "warning: no disc image (use --iso <path to your MVP 07 NCAA Baseball ISO>); file access will fail\n");
    else {
        if (!mod_iso.empty()) {                                       // (the launcher does this with a progress bar)
            const ModIsoInfo m = modiso_state(); std::string e; int pc = -1;
            if (m.installed && m.problem.empty() && m.source == mod_iso) g_settings.mod_iso = true;
            else if (!modiso_import(mod_iso, [&](float f, const char* s) { if ((int)(f * 10) != pc) { pc = (int)(f * 10); fprintf(stderr, "mod: %d %% %s\n", pc * 10, s); } return true; }, e)) fprintf(stderr, "mod: %s\n", e.c_str());
        }
        if (no_mod_iso) g_settings.mod_iso = false;
        modiso_begin();
        // mods: every folder in mods/ laid out like the disc replaces its files, then any --mod folders (later ones win)
        std::error_code ec; std::vector<std::string> dirs;
        for (const ModFolder& f : mod_folders(false)) if (!modiso_folder(f.path)) dirs.push_back(f.path);        // (sorted; those of the release first)
        for (const std::string& m : g_cfg.mods) dirs.push_back(m);
        for (const std::string& m : dirs) {
            std::string why; const std::string lay = layouts_ready(m, g_cfg.iso_path, why); if (!why.empty()) { rlog("mod", "%s: %s", m.c_str(), why.c_str()); fprintf(stderr, "mod: %s\n", why.c_str()); }       // (a release has the layouts as differences to the disc)
            auto over = [&](const char* sub) { for (const std::string& r : {m, lay}) if (!r.empty() && std::filesystem::is_directory(r + sub, ec)) iso_add_overlay((r + sub).c_str()); };
            over(""); loc_apply_strings(m.c_str());
            if (g_settings.renderer) over("/modern");        // the layouts for the broadcast graphics (tools/espn/broadcast.py)
            { extern int g_look; g_look = g_settings.scorebug; } if (g_settings.renderer && g_settings.scorebug == 1) over("/classic");
            if (modiso_menus()) over("/disc10");
            extern void gs_add_replace_dir(const char*); const std::string t = m + "/textures/replace"; if (std::filesystem::is_directory(t, ec)) gs_add_replace_dir(t.c_str());
            extern int modiso_division(); if (const int n = g_settings.mod_iso ? modiso_division() : 1; n > 1) if (const std::string p = t + "-d" + std::to_string(n); std::filesystem::is_directory(p, ec)) gs_add_replace_dir(p.c_str());         // the logos of the other divisions' schools
        }
        modiso_strings(); modiso_program();
        for (const std::string& m : dirs) mod_numbers(m);
    }
    soundtrack_begin();
    { extern void gs_art_begin(), gpu_pictures_ahead(); gs_art_begin(); gpu_pictures_ahead(); }
    { extern void iso_warm(); iso_warm(); }
    });
    frontend_intro(); frontend_wait(ready); loading.join();
    { extern void snd_audio_init(); extern void snd_audio_shutdown(); snd_audio_init(); std::atexit(snd_audio_shutdown); }
    if (std::getenv("MVP_ISOTEST")) { extern int iso_selftest(); return iso_selftest(); }
    kernel_run_main(g_ee_entry);
    host_end("guest program returned");
}
