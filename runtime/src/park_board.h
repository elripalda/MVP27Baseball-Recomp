// The big video board behind the outfield: which pictures are on it, and what it looks like (a wall of small lamps that shines by itself, board_fs.inc)
#pragma once
#include "gs_gpu.h"
#include <string>
#include <vector>
enum { BOARD_MAT = 46 };                                              // GpuState.pad1 (park_wall.h has the ones before)
bool board_like(int w, int h, const std::vector<u32>& px, u8& white);  // a dark picture with something bright on it, no holes. white: how much of it is, 0..7
bool board_place(const GpuVtx* v, int nv);                            // it stands upright, high above the field, behind the outfield (and is remembered: where the glow comes from)
int board_planes(float out[8][4]);                                    // for each of up to four: the plane it lies in (n, d), its middle and how far it reaches from there
std::string board_shader(std::string fs);
