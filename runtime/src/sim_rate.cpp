// More than 60 pictures a second: what the game counts in steps instead of time (see also settings.cpp, game_clock).
// Players, the pitcher and the pitch meter send themselves messages "in so many steps" (0x108200: their list of ten, what, in how many, with what). The steps are shorter at a higher rate, so there have to be more of
// them. Three places work the number out from seconds and are right already (the recompiler's LUI_FPS)
#include <cmath>
#include "ee_ops.h"
#include "ee_runtime.h"
extern float g_fps_ratio;
void f_00108200_orig(EEContext* c);
void hle_message_later(EEContext* c) {
    const u32 from = c->r[31].UW[0], n = c->r[6].UW[0]; if (g_fps_ratio > 1.01f && n > 1 && n < 100000 && from != 0x1091c8 && from != 0x1092cc && from != 0x109314) c->r[6].SD[0] = (s64)std::lround(n * g_fps_ratio); f_00108200_orig(c);
}
