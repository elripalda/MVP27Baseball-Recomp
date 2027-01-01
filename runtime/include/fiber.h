// Coroutines on 64-bit ARM (Mac, Android, Linux): the registers that a call keeps go onto the stack, the stack pointer changes. Android has no ucontext, and Apple's asks the system at every switch
#pragma once
#if defined(__aarch64__) && !defined(_WIN32)
#define MVP_FIBER 1
#include <cstddef>
#include <cstdint>
#include <cstring>
extern "C" void mvp_fiber_swap(void** from, void* to);          // from: where the own stack pointer is kept
inline void* mvp_fiber_make(void* stack, size_t size, void (*start)()) {      // start must never return
    uintptr_t top = ((uintptr_t)stack + size) & ~(uintptr_t)15; uint64_t* f = (uint64_t*)(top - 176); std::memset(f, 0, 176); f[11] = (uint64_t)(uintptr_t)start; return f;      // (11: x30, where the swap returns to)
}
#endif
