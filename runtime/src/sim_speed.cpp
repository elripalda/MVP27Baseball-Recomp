// A simulated season, faster. The game does a fixed amount of it for every picture, so the processor waited four fifths of the time: while days are being simulated the vblanks come as fast as they can
// (as between two pitches, g_skipping). Then one search took a quarter of what was left: a list that was asked entry by entry through a function. MVP_OLDSIM=1: both as before
#include "ee_runtime.h"
#include "ee_ops.h"
#include <atomic>
#include <cstdlib>
#include <cstring>
extern u64 g_gs_frame; extern bool g_on_field; void f_0072b408_orig(EEContext* c); void f_0019c8c8_orig(EEContext* c);
static const bool s_old = std::getenv("MVP_OLDSIM") != nullptr; static std::atomic<bool> s_sims{false}; static std::atomic<u64> s_seen{0}, s_seen_ns{0}; u64 host_time_ns();
// 0x72b408 (wraps.txt): the page "Simulating up to ...", once a picture while it is open. +1652 what it is at: 1 games are simulated (SIMSTATE_SIMMING), 5 a new day begins; 2 and 3 what is to be done
// after a game and before a day (the player may be asked something there), 4 something is read. Only 1 and 5 are made faster. +36 bit 1: it is active; not while a question lies on top of it, then it does nothing
void hle_sim_page(EEContext* c) {                                      // (there are two such pages, a short and a long one, and both are asked: the one that is at work counts)
    const u32 me = c->r[4].UW[0]; f_0072b408_orig(c); const u32 at = me >= 0x80000 && me < EE_RAM_SIZE - 2048 && (ee_rd<u32>(me + 36) & 2) ? ee_rd<u32>(me + 1652) : 0; const bool on = at == 1 || at == 5; static u32 who = 0; if (!on && me != who) return;
    static const bool lg = std::getenv("MVP_SIMLOG") != nullptr; if (lg) { static u32 was = 99; static u64 f = 0; if (at != was) { std::fprintf(stderr, "[sim] page %x: state %u after %llu pictures, picture %llu\n", me, at, (unsigned long long)(g_gs_frame - f), (unsigned long long)g_gs_frame); was = at; f = g_gs_frame; } }
    who = me; s_seen = g_gs_frame; s_seen_ns = host_time_ns(); s_sims = on;
}
// (the page is closed: it is not asked any more, and two pictures later this is over. By the clock, too, should no picture come for a while: two seconds, a day takes a slow phone more than one picture's time)
bool sim_fast() { return s_sims && !s_old && !g_on_field && g_gs_frame - s_seen <= 2 && host_time_ns() - s_seen_ns < 2000000000ull; }
// A button that is held would be repeated as fast as the pictures come: it counts for a thirtieth of a second and until the game has made two pictures (it looks once in each), then not again before it was let go, also when the simulation has ended meanwhile
u16 sim_hold(u16 now) {
    static u16 was = 0, gone = 0; static u64 at[16] = {}, pic[16] = {}; const u64 t = host_time_ns(); const bool fast = sim_fast();
    for (int i = 0; i < 16; i++) { const u16 b = (u16)(1u << i); if (!(now & b)) { gone &= (u16)~b; continue; } if (!(was & b)) at[i] = t, pic[i] = g_gs_frame; if (fast && t - at[i] > 33000000ull && g_gs_frame - pic[i] > 2) gone |= b; }
    was = now; return gone;
}
// 0x19c8c8 (wraps.txt): a list of {value, number, other number}, 12 bytes each; what stands with this number (or the other one), 0 when it isn't there. Anything that looks strange goes to the game's own code
void hle_sim_find(EEContext* c) {
    const auto ok = [](u32 p) { return p >= 0x80000 && p < EE_RAM_SIZE - 16 && !(p & 3); };
    const u32 list = c->r[4].UW[0], key = c->r[5].UW[0], at = !s_old && ok(list) ? ee_rd<u32>(list) : 0; if (!ok(at) || c->r[5].SD[0] != (s64)(s32)key) { f_0019c8c8_orig(c); return; }
    const u32 n = ee_rd<u32>(at + 4), first = ee_rd<u32>(at); if (n && (!ok(first) || n > 200000 || first + (u64)n * 12 > EE_RAM_SIZE - 16)) { f_0019c8c8_orig(c); return; }
    const u8* p = g_ram + first + (c->r[6].UD[0] ? 8 : 4); u32 v = 0;
    for (u32 i = 0; i < n; i++, p += 12) { u32 w; std::memcpy(&w, p, 4); if (w == key) { v = ee_rd<u32>(first + 12 * i); break; } }
    c->r[2].SD[0] = (s64)(s32)v;
}
