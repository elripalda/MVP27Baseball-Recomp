// The photo mode: while the game stands still in its pause menu, the player walks through the ballpark with a camera of his own and takes pictures.
// photo.cpp: the camera, and the picture file. frontend_photo.inc: buttons, the help line, saving. gs.cpp and gs_gpu.cpp ask it what not to draw and what is out of focus.
#pragma once
#include "ee_context.h"
#include <atomic>
#include <string>
#include <vector>
struct PhotoPad { u16 held = 0, pressed = 0; float lx = 0, ly = 0, rx = 0, ry = 0, l2 = 0, r2 = 0, dt = 0; };      // sticks -1 to 1 (down and right are positive), triggers 0 to 1, dt seconds
extern std::atomic<bool> g_photo;                        // it is on: the pause menu, the score and everything else of the screen's own layer stay away
extern std::atomic<float> g_photo_focus;                 // how far away the camera is sharp, in inches; 0: everywhere
extern std::atomic<bool> g_photo_wait;                   // F9 in the middle of a game: the pause menu that comes up is only the way there, and isn't shown
extern std::atomic<int> g_photo_auto;                    // 1: find out how far it is to what stands in the middle of the picture; gs_gpu.cpp answers by g_photo_focus
bool photo_can();                                        // the game is paused, on the field, and its camera is known
bool photo_paused();                                     // the game still has its pause menu open
bool photo_open(); void photo_close();                   // game's thread
void photo_move(const PhotoPad& p);
float photo_angle();                                     // how wide the camera sees (degrees), for the help line
float photo_tilt();                                      // how far it leans, in degrees
int  photo_look(int by);                                 // the next look of the picture (settings: lighting), while the photo mode is on; returns it
bool photo_write(std::vector<u32>&& px, int w, int h, int W, int H, const std::string& path);      // brought to W x H and written by a thread of its own; false: the one before isn't done yet
bool photo_compress(const u8* d, size_t n, std::string& out);                                       // zlib format (also for the test)
