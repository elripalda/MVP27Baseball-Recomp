// Where things are (paths.cpp). The current directory is the game folder: everything the game writes is below it. What came with the program can be somewhere else.
#pragma once
#include <string>
#include <system_error>
#include <vector>

const std::string& program_folder();
std::string log_file();                                  // where this run writes its log ("" on a console)
std::string shipped(const std::string& rel);              // a file of the release: in the game folder if there is one of that name, else next to the program
struct ModFolder { std::string path, id; bool on, shipped; };       // shipped: next to the program, and the game folder is another one
std::vector<ModFolder> mod_folders(bool off_too);          // the folders in mods/, those of the release first (later ones win), by name
bool mod_switch(const ModFolder& m, bool on, std::string& why);

// RecompLauncher (recomplauncher.com) has started the game: docs/DEVELOPERS.md there. Everything below is off without it.
bool rl_on();                                             // RECOMPLAUNCHER=1
bool rl_big_picture();                                    // from its Big Picture mode: full screen
int  rl_pad();                                            // the controller it sees: 0 none, 1 PlayStation, 2 Xbox (as button_icons)
void rl_begin(int argc, char** argv);                     // the first thing in main
int  rl_prepare(const std::string& game);                 // --prepare: the setup step, without a window; gives back the exit code
int  rl_check(const std::string& game);                   // before the game starts straight from an image: 0, or the exit code (what is wrong has been written)
extern bool g_rl_prepare;
enum { RL_NO_COPY = 20, RL_WRONG_COPY = 21, RL_NO_SPACE = 22, RL_NO_WRITE = 23, RL_BAD_RELEASE = 24, RL_NO_WINDOW = 25, RL_NOT_READY = 26 };      // exit codes; recomplauncher.json says them in words
