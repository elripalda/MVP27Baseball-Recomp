// The people in the stands (setting crowd 1). The console draws them as long pictures, one for a dozen seats: the same eight photos over and over. Here every seat gets somebody of his own:
// drawn by gs_gpu.cpp's shader from two pictures made beforehand (tools/crowd), dressed in the colours of the two schools, and following the game.
#pragma once
#include "gs_gpu.h"
#include <string>
enum { CROWD_MAT = 40 };                                             // GpuState.pad1 of a piece of the stands
bool crowd_atlas(u64 hash, int w, int h, const std::vector<u32>& px);  // is this the picture with the people? (then its seats' colour is remembered)
void crowd_use(u64 hash);                                             // that one is drawn now
bool crowd_on();                                                      // the setting, and a renderer that can do it
// one triangle of a row of seats, as the game sends it: 0 nothing to draw (it was part of the last one), else the corners of the whole row (6), flat: four numbers for all of it. -1: draw it as it is
int crowd_piece(const GpuVtx* tri, GpuVtx* out, float* flat);
struct CrowdLook { float v[12][4]; };                               // see fans() in crowd_fs.inc
const CrowdLook& crowd_look();                                       // for this picture
std::string crowd_shader(std::string fs);                             // puts fans() into the shader of the ballpark
void crowd_rows(const std::vector<u8>& big);                          // the file of the ballpark: where its rows are (on any thread)
void crowd_park();                                                    // another ballpark: the places are forgotten
void crowd_gather();                                                  // from the game's thread, once a frame, with the classic score bug (with the modern one g_bc says how the game stands)
