// What the controller lets the player feel (settings pad_feel, trigger_feel, light_bar): the game's own vibration, which the port had never passed on, and on top of it the bat, the glove,
// slides and home runs; on a DualSense also the resistance of L2 and R2 while pitching and the light bar in the colors of the school.
// pad_feel.cpp reads the game and mixes (no SDL), pad_out.cpp sends it to the controllers.
#pragma once
#include "ee_context.h"
struct FeelOut { float low = 0, high = 0; u8 trigger[11] = {5}; u32 light = 0; };       // how strong the heavy and the light motor run, 0 to 1; the effect of L2 and R2 (mode, ten numbers); the light bar 0xRRGGBB, 0: as the system has it
void feel_event(u32 id, u32 a, u32 b, float when);                      // broadcast_ee.cpp: something has happened in the game
void feel_energy(float e);                                               // broadcast_ee.cpp: how fresh the man on the mound is, 0 to 1
void feel_read();                                                        // iop_pad.cpp, at every vblank, on the game's thread
FeelOut feel_mix(int port, bool full);                                   // what this player's controller does at this moment
void feel_quiet();                                                       // nothing any more (a menu, a pause)

// ---- the bytes for a DualSense: the 47 of its output report, as SDL_GameControllerSendEffect takes them
enum { DS5_BYTES = 47, DS5_RIGHT = 10, DS5_LEFT = 21 };
void ds5_trigger_off(u8 t[11]);
void ds5_trigger_zones(u8 t[11], const u8 strength[10]);                 // ten places along its way, each from 0 (free) to 8
void ds5_trigger_shake(u8 t[11], int from, int strength, int hz);        // trembles from that place on
void ds5_packet(u8 out[DS5_BYTES], const u8 right[11], const u8 left[11]);   // only the triggers: motors, lights and sound stay as they are
u32  feel_light(u32 c1, u32 c2);                                         // a school's color, bright enough for a light

// ---- pad_out.cpp (SDL)
void feel_hints();                                                       // before SDL starts
void feel_send(struct _SDL_GameController* p1, struct _SDL_GameController* p2);      // window's thread, at every vblank: never waits
void feel_rest();                                                        // everything off until the next feel_send: a menu of ours, the window in the background
void feel_panic();                                                       // the program is about to die: triggers free, motors off, but no longer than a moment
