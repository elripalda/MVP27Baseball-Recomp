// Menu music while the launcher is open: the game's songs from the user's disc image and/or the player's own
// imported songs (see menu_music.cpp, music_import.cpp).
#pragma once
#include "ee_context.h"
#include <string>
#include <vector>
// The chosen soundtrack's songs (soundtrack.h), the disc's too if they are wanted or there are no others. Disc songs need the disc open through game_art_open().
// volume 0..1. Returns false when there is no audio device or nothing to play.
bool menu_music_start(const char* iso_path, float volume);
void menu_music_update(float volume);     // every frame: keeps about half a second decoded ahead
void menu_music_change(const char* iso_path);      // the list of songs is another one now; what plays goes on if it is still among them
void menu_music_stop();
void menu_music_skip();                    // the next one: this one fades away first
u32 menu_music_song(std::string& title, std::string& artist, std::string& file);      // what is playing, and how many have begun so far
bool menu_music_playing();
std::vector<std::string> menu_music_files();   // the disc files of the game's menu songs
std::string menu_music_label();           // what is playing, "" when silent
