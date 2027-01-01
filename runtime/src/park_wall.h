// The walls of the ballparks: which picture is a padded wall and which one is lettering, by what is on it; gs_gpu.cpp's shader makes them of vinyl and earth, and the letters crisp (wall_fs.inc)
#pragma once
#include "gs_gpu.h"
#include <string>
#include <vector>
enum { WALL_PADS1 = 41, WALL_PADS2 = 42, WALL_PADS4 = 43, WALL_SIGN = 44, WALL_NUMBER = 45, WALL_SHEET = 47, WALL_MAYBE1 = 48, WALL_MAYBE2 = 49, WALL_MAYBE4 = 50, WALL_STRAY = 51, WALL_SKY = 52, WALL_POLE = 53 };       // GpuState.pad1; pads: how many of them lie side by side on the picture. Number: drawn as a smaller board. Sheet: a picture with several signs, wall_piece() says for each triangle what it is. Maybe: like pads, but they are only pads at the edge of the field
u8 park_wall(u64 hash, int w, int h, const std::vector<u32>& px);        // 0: something else
bool wall_stray(u64 hash, const GpuVtx* v, int nv);                    // two pieces of a tree that were left hanging in the air over the netting of one of the added disc's ballparks
int wall_piece(u8& mat, u64 hash, const GpuVtx* v, int nv);              // of a sheet and of a maybe (mat of the picture, it changes once that is clear): pad1 for this triangle
std::string wall_shader(std::string fs);
