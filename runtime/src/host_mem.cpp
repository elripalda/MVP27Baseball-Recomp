// How much memory the game itself takes on this PC, in MB (0: not known)
#include <cstdio>
#include <cstdlib>
#include <string>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <malloc.h>
int host_ram_mb() { MEMORYSTATUSEX m{}; m.dwLength = sizeof m; return GlobalMemoryStatusEx(&m) ? (int)(m.ullTotalPhys >> 20) : 0; }      // how much the PC has
int host_memory_mb() {
    using Get = BOOL(WINAPI*)(HANDLE, PROCESS_MEMORY_COUNTERS*, DWORD); static const Get get = (Get)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "K32GetProcessMemoryInfo"); PROCESS_MEMORY_COUNTERS m{}; m.cb = sizeof m; return get && get(GetCurrentProcess(), &m, sizeof m) ? (int)(m.PagefileUsage >> 20) : 0;
}
#elif defined(__linux__)
#include <unistd.h>
int host_ram_mb() { if (const char* e = std::getenv("MVP_RAM")) return std::atoi(e); return (int)((long long)sysconf(_SC_PHYS_PAGES) * sysconf(_SC_PAGESIZE) >> 20); }      // (MVP_RAM=8000: tests)
int host_memory_mb() { long all = 0, here = 0; if (FILE* f = std::fopen("/proc/self/statm", "r")) { if (std::fscanf(f, "%ld %ld", &all, &here) != 2) here = 0; std::fclose(f); } return (int)(here / 256); }
#else
int host_ram_mb() { return 0; }
int host_memory_mb() { return 0; }
#endif
#if defined(__GLIBC__) && (__GLIBC__ > 2 || __GLIBC_MINOR__ >= 33)
#include <malloc.h>
#include <chrono>
#include <future>
// Loading a game and the menus leave some hundred MB that are free but that the C library keeps. They go back to the system a little after the change (on a thread of its own: it can take a while). in_game: a game is on; now: milliseconds
void host_memory_tick(bool in_game, double now) {
    static bool was = false; static int left = 0; static double next = 0; static std::future<void> work; static const bool off = std::getenv("MVP_NOTRIM") != nullptr; if (off) return;
    if (in_game != was) { was = in_game; left = 3; next = now + 4000; } if (!left || now < next) return; if (work.valid() && work.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    left--; next = now + 20000; work = std::async(std::launch::async, [in_game] { const auto t = std::chrono::steady_clock::now(); const int a = host_memory_mb(); malloc_trim(0); const int b = host_memory_mb(); std::fprintf(stderr, "[mem] %s: %d MB given back in %.0f ms, %d MB now\n", in_game ? "game loaded" : "menus", a - b, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(), b); });
}
std::string host_heap() { const struct mallinfo2 m = mallinfo2(); char s[96]; std::snprintf(s, sizeof s, ", heap %zu MB in use + %zu MB in large pieces, %zu MB given back but kept", m.uordblks >> 20, m.hblkhd >> 20, m.fordblks >> 20); return s; }      // (tests on Linux)
#else
void host_memory_tick(bool, double) {}
#ifdef _WIN32
// What the C library's heap has of it, and all the heaps together (the graphics driver has its own): the rest of the number before it is large pieces and what the driver keeps for its textures
std::string host_heap() {
    struct Sum { DWORD cb; SIZE_T used, committed, reserved, most; }; using Get = BOOL(WINAPI*)(HANDLE, DWORD, Sum*); static const Get get = (Get)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "HeapSummary"); if (!get || GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version")) return "";      // (Wine and Proton have only an empty place for it, and calling that ends the program)
    HANDLE h[256]; const DWORD n = GetProcessHeaps(256, h); const HANDLE own = (HANDLE)_get_heap_handle(); SIZE_T used = 0, there = 0, my = 0, mine = 0; for (DWORD i = 0; i < n && i < 256; i++) { Sum s{}; s.cb = sizeof s; if (!get(h[i], 0, &s)) continue; used += s.used; there += s.committed; if (h[i] == own) my = s.used, mine = s.committed; }
    char b[160]; std::snprintf(b, sizeof b, ", heap %u MB in use of %u MB, all %u heaps %u of %u MB", (unsigned)(my >> 20), (unsigned)(mine >> 20), (unsigned)n, (unsigned)(used >> 20), (unsigned)(there >> 20)); return b;
}
#else
std::string host_heap() { return ""; }
#endif
#endif
