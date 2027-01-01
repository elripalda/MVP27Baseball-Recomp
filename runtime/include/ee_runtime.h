#pragma once
#include "ee_context.h"
#include <cstdio>
#include <string>
#include <vector>

// Logging with per-key throttling so hot paths don't flood stdout.
void rlog(const char* key, const char* fmt, ...);
[[noreturn]] void rfatal(const char* fmt, ...);

// Memory
extern u8* g_ram;
extern u8 g_spr[0x4000];
void mem_init();

// ELF loader
bool elf_load(const char* path);

// Function table
EEFunc ee_find_func(u32 addr);
struct EEModPatch { u32 addr, word; };          // patches.txt, option mod27: instructions of the known mod, compiled in
extern const EEModPatch g_ee_mod_patches[]; extern const size_t g_ee_mod_patches_count;
struct EEModFn { u32 start, end; u64 hash; void (*fn)(EEContext*); void (*at)(EEContext*, u32); const u32* labels; };      // generated/modtable.cpp: a mod's version of a function, compiled (tools/recomp/mod_native.py)
extern const EEModFn g_ee_mod_fns[]; extern const size_t g_ee_mod_fns_count;

// Kernel / threads (ee_kernel.cpp)
void kernel_init(EEContext* boot);
void kernel_run_main(u32 entry);
EEContext* kernel_current();
void kernel_yield(EEContext* c);          // called from polling loops / syscalls
u64 host_time_ns();
// timers around the hottest calls (per VU1 program, per GIF packet, per primitive): only with MVP_TIMING=1,
// reading the clock that often is 2% of the main thread
extern bool g_host_timing;
static inline u64 prof_time_ns() { return g_host_timing ? host_time_ns() : 0; }

// Hardware (ee_hw.cpp)
void hw_init();
void hw_tick(EEContext* c);               // periodic: vblank, timers

// Config
struct RuntimeConfig {
    std::string elf_path = "game/SLUS_215.82";
    std::string iso_path;                 // optional, for cdrom0: file access
    std::vector<std::string> mods;        // --mod dir: extra disc overlays (see iso_add_overlay)
    bool trace_calls = false;
    int  log_limit = 20;                  // max prints per log key
};
extern RuntimeConfig g_cfg;
