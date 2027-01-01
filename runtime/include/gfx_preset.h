// The graphics presets (Low, Medium, High, Ultra, Handheld) and which of them suits a graphics card: gfx_preset.cpp
#pragma once
#include <string>
int  gfx_preset_get();                                         // 1 Low .. 4 Ultra, 5 Handheld, 0: something else is set
void gfx_preset_set(int preset);
int  gfx_recommended(const std::string& card, int mb);         // which one for this card (the name its driver gives) with this much memory (MB, 0: not known)
void gfx_card_found(const std::string& card, int mb);          // the window is open: the first time the game runs on a PC the recommended preset is set
int  gfx_recommended_now(); void gfx_use_recommended();        // for the card in this PC
