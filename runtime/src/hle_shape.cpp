// The list of things that hang on a picture (its palette, its name ...): the game walks along it until it finds the name or the end. Seen once with the Bat Rack on screen: a list that led in a circle, and the
// game stood still for good. Here it has an end in any case, and the log says which picture it was.
#include "ee_runtime.h"
#include "ee_ops.h"
#include <algorithm>
#include <cstring>
#include <string>
void f_00643830_orig(EEContext* c); void rlog(const char* tag, const char* fmt, ...); std::string iso_last_file();
void hle_shape_name(EEContext* c) {
    const u32 first = c->r[4].UW[0]; u32 p = first & 0x1fffffff, steps = 0; bool bad = false;
    while (p) {
        if (p + 4 > EE_RAM_SIZE || ++steps > 64) { bad = true; break; }
        const u32 w = ee_rd<u32>(p); if ((w & 255) == 0x70) break; const s32 d = (s32)w >> 8; if (!d) break; p = (p + (u32)d) & 0x1fffffff;
    }
    if (!bad) { f_00643830_orig(c); return; }
    static int told = 0; if (told++ < 20) { char t[80]; int n = 0; for (u32 i = 0; i < 24 && first; i++) n += snprintf(t + n, sizeof t - n, "%02x", ee_rd<u8>((first & 0x1ffffff) + i)); rlog("shape", "a list without an end at %08x (%s), called from %08x, last file %s", first, t, c->r[31].UW[0], iso_last_file().c_str()); }
    c->r[2].SD[0] = 0;
}
