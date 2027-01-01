// "Add Mod From Disc": the player's own disc image of a mod of this game (made for emulators, with its own version of the
// game program) is read once; what it changes is copied into mods/mvp27/ and added to the port at the next start.
//
// For the launcher (everything here can be called before a game runs):
//
//   std::string err; ModIsoInfo info;
//   if (!modiso_check(path, err, &info)) show(err);                 // under a second; err is a finished sentence for the player
//   modiso_import_start(path);                                      // copies on a thread of its own (a few hundred MB)
//   ModIsoProgress p = modiso_import_progress();                    // every frame: p.running, p.fraction 0..1, p.step, p.error
//   modiso_import_cancel();                                         // nothing is left behind, an earlier import stays
//   modiso_import(path, progress, err)                              // the same in one blocking call
//
//   ModIsoInfo m = modiso_state();                                  // m.installed: show name, schools, ballparks, size
//   g_settings.mod_iso = true / false;                              // on or off, takes effect at the next start of the game
//   modiso_remove();                                                // deletes mods/mvp27/ (the saves stay)
//
// The original disc image has to be imported first (g_settings.iso). The mod's image isn't needed after the import: it can
// be moved or deleted. Settings (mvp07.ini): mod_iso 0/1. Saves of the two are kept apart (memcards/mvp27/), because a
// dynasty with other schools cannot be loaded by the other game. An import turns the setting on.
// Command line, for tests: --mod-iso PATH imports PATH if that has not been done yet, and plays with it; --no-mod-iso.
#pragma once
#include "ee_context.h"
#include <functional>
#include <string>
#include <vector>

struct ModIsoInfo {
    bool installed = false;                    // (modiso_state) mods/mvp27/ is there and complete
    std::string name;                           // from the image's file name
    std::string source;                         // the image it came from
    int schools = 0, new_schools = 0;          // all schools; those the original disc doesn't have
    int conferences = 0, ballparks = 0, new_ballparks = 0;
    int divisions = 1, division = 1;            // how many games the disc holds (Division I, II, III); of modiso_state and modiso_check the numbers are those of all together
    u64 bytes = 0;                              // what is (or will be) copied
    std::string problem;                        // installed, but it can't be used: why
};
struct ModIsoProgress { bool running = false, done = false; float fraction = 0; std::string step, error; };

bool modiso_check(const std::string& path, std::string& err, ModIsoInfo* info = nullptr);
bool modiso_import(const std::string& path, const std::function<bool(float, const char*)>& progress, std::string& err);   // progress returns false to stop
void modiso_import_start(const std::string& path);
ModIsoProgress modiso_import_progress();
void modiso_import_cancel();
ModIsoInfo modiso_state();
ModIsoInfo modiso_info(int division);           // of one division
bool modiso_remove();
// the mod as a part of the release (mod_pack.inc): mods/mvp27.pack has its differences to the original, the player's own disc gives the rest
bool modiso_pack_waits();                       // there is one, and its folders are not there yet or are older
void modiso_unpack_start(const std::string& disc);      // the same progress as an import
bool modiso_unpack_now(const std::string& disc, std::string& err, const std::function<bool(float, const char*)>& progress = nullptr);
void modiso_tidy();                              // what a run that was cut off left behind
std::string modiso_make_pack(const std::string& disc);  // for a release
std::string layouts_make(const std::string& disc, const std::string& mod, const std::string& to);              // for a release: layouts.pack of mods/espn (mod_layouts.inc)
std::string layouts_ready(const std::string& mod, const std::string& disc, std::string& why);                  // the folder with a mod's layouts, put together if need be; "" if the mod has no pack
int modiso_division();                          // the one that is played: g_settings.division, 1 if there is only one

// ---- for the start of the game (ee_runtime.cpp), in this order
bool modiso_folder(const std::string& dir);     // this folder in mods/ is ours: not one of the plain ones
bool modiso_begin();                            // after iso_open: its files go over the disc's. False when it is off or not there
void modiso_strings();                          // after the other mods: its new names go into their string tables
void modiso_program();                          // after elf_load: its program
bool modiso_active();
bool modiso_menus();                            // its menus have fewer entries than the original's (College Baseball 27 from V1.0 on)
