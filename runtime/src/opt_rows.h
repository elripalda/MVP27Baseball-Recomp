// The lines of Options in the main menu (drawn in scorebook.inc, chosen in frontend_opts.inc): pages of our settings, and pages of the game's own by their line in its list
#pragma once
struct OptRow { const char* label; const char* page; int native; };
static const OptRow kOptRows[] = {{"DISPLAY", "Display", -1}, {"GRAPHICS", "Graphics", -1}, {"AUDIO", "Audio", -1}, {"CONTROLS", "Controls", -1},
    {"GAMEPLAY OPTIONS", "", 1}, {"GAMEPLAY TUNING", "", 2}, {"SYSTEM", "System", -1}, {"RESET TO DEFAULTS", "!reset", -1}};
enum { OPT_ROWS = sizeof kOptRows / sizeof *kOptRows, OPT_NATIVE = 9, OPT_AUDIO = 0, OPT_ONLINE = 3, OPT_SAVE = 4, OPT_LOAD = 5, OPT_DELETE = 6, OPT_DEFAULTS = 7, OPT_JUKEBOX = 8 };
enum { PAUSE_VIDEO_AFTER = 3 };      // the pause menu: "Video Settings" comes after the game's line with this number (Game Options)
