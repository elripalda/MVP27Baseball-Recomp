// The pictures of the buttons, as outlines: a PlayStation's, an Xbox controller's, or the keys the player has bound (setting button_icons). Every place that shows a button gets it from here,
// and makes its picture again when pad_pics_serial() has changed.
#pragma once
#include "icons.inc"
#include "ui.h"
#include <atomic>
enum { PIC_PS, PIC_XBOX, PIC_KEYS };
int pad_pics();                                      // whose are shown now
unsigned pad_pics_serial();                          // goes up whenever a picture looks different from now on
void pad_pics_tick(bool pad_used, int kind, bool menus);      // window's thread, at every look for events: a controller was used last, whose it is (PIC_PS, PIC_XBOX), one of the game's menus is open
float pad_pic_aspect(int ic);                        // its width by its height
// draws IC_... as large as fits into the box, in its middle: solid, the sign on it left out. Units times ax, ay are the mask's pixels. whole: with the sign filled in, for what lies behind it
void pad_pic(UiMask& m, int ic, float x, float y, float w, float h, float ax = 1, float ay = 1, bool whole = false);
void pad_pic_of(UiMask& m, int set, int ic, float x, float y, float h); float pad_pic_width(int set, int ic, float h);      // a controller's, whatever is shown elsewhere; h high
void pad_box(UiMask& m, float x, float y, float w, float h, float r);
std::string pad_key_label(int key);                  // the short name on a key; "<", ">", "^", "v": an arrow
void pad_key_cap(UiMask& m, const std::string& label, float x, float y, float w, float h, float ax = 1, float ay = 1, bool whole = false); float pad_key_aspect(const std::string& label);
int pad_key_of(int ic);                              // the key for that button, as things are now
// the buttons in the mod's pictures (its own are PlayStation's): the others are painted over them when such a picture is loaded
bool pad_pic_patch(uint64_t hash, std::vector<uint32_t>& px, int w, int h); int pad_pic_ic(uint64_t hash, bool& lit);      // which button a picture shows (IC_..., -1: none), and whether it is the pressed one
const std::vector<uint64_t>& pad_pic_textures(); std::string pad_pic_file(uint64_t hash, const std::string& file);      // the controllers of Select Teams have files of their own
