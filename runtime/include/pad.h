// Controller state shared by the input backends (SDL window, scripted input) and the pad driver.
#pragma once
#include "ee_context.h"

enum : u16 {
    PAD_SELECT = 0x0001, PAD_L3 = 0x0002, PAD_R3 = 0x0004, PAD_START = 0x0008,
    PAD_UP = 0x0010, PAD_RIGHT = 0x0020, PAD_DOWN = 0x0040, PAD_LEFT = 0x0080,
    PAD_L2 = 0x0100, PAD_R2 = 0x0200, PAD_L1 = 0x0400, PAD_R1 = 0x0800,
    PAD_TRIANGLE = 0x1000, PAD_CIRCLE = 0x2000, PAD_CROSS = 0x4000, PAD_SQUARE = 0x8000,
};

struct PadState {
    bool connected = false;
    u16 buttons = 0;                 // PAD_* bits, 1 = pressed
    u8 lx = 0x80, ly = 0x80, rx = 0x80, ry = 0x80;
};
extern PadState g_pad[2];
extern bool g_pad_late;               // on the field: the game's own reading takes the newest state itself (hle_pad_read)
struct FieldKey { const char* what; const char* mvp = nullptr; const char* show = nullptr; const char* help = ""; };      // a row of the page "Buttons on the Field"; only what: a heading
const FieldKey* control_table(int& n);
u16 control_style(int port, u16 raw); // control_style.cpp: the player's buttons -> the game's, by the setting Control Style

u16 pad_button_from_name(const char* name);
void pad_vsync(u64 vsync);

// ---- when something was pressed, finer than a picture (pad_time.cpp; see notes/hooks.md). button: one PAD_ bit, as the game sees it (after the player's bindings and the control style)
u64 pad_press_time(u16 button, int port = 0);            // when it last went down, in host_time_ns(); 0: not yet
u64 pad_release_time(u16 button, int port = 0);
u64 pad_read_time(int port = 0);                         // when the state was taken that the game works with in this frame
float pad_press_age(u16 button, int port = 0);           // how many milliseconds before that reading the button went down (a press that is new in this frame: 0 to 16.7); -1: never
bool pad_raw_stick(int port, int right, float& x, float& y);              // a controller's stick as it stands now, without any dead zone, -1 to 1 (y grows downward); false: no controller there
bool pad_stick_at(int port, int right, u64 t, float& x, float& y);      // where a stick was at that time, -1 to 1 (y grows downward)
