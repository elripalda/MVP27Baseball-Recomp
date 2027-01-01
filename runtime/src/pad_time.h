// The controllers' states with their times (pad_time.cpp). What other parts of the program ask is in pad.h (pad_press_time and the like).
#pragma once
#include "pad.h"
struct PadSnap { u64 t = 0; u16 buttons = 0, raw = 0; u8 stick[4] = {128, 128, 128, 128}; };       // the PS2's buttons after the player's bindings; left x y, right x y
u16 pad_bind_bit(int bind);
void pad_source(int port, int from, const PadSnap& s);
PadSnap pad_look(int port);                                          // for the window's thread: held now, or tapped since the game has read last
PadSnap pad_take(int port, u16 (*as_game)(int port, u16 raw), u16 fixed, bool late);      // for the game's own reading
void pad_mark(int port, u16 button, u64 when);
void pad_pump();
void pad_forget();
int pad_last_used(); bool pad_key_held(int bind);
void pad_key_tap(int scancode);
void pad_devices(struct _SDL_GameController* a, struct _SDL_GameController* b, bool front);
bool pad_keys_by_thread();
void pad_pump_events();
void pad_hold(struct EEContext* c);
bool pad_late_off();
void pad_log_read(u64 vblank);
void pad_log_step(u64 frame, int what);
