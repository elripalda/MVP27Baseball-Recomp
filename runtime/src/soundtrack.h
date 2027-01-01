// Soundtracks. Every folder in Soundtrack/ is one: whatever songs are in it (MP3, FLAC, OGG, WAV) play in the menus of the launcher and of the game, and stand in the game's Jukebox
// with their own names and covers, before the schools' fight songs. Nothing has to be imported: a file that is there is there.
#pragma once
#include "ee_context.h"
#include <string>
#include <vector>
struct SoundSong { std::string file, asf, title, artist, album, set, key; double seconds = 0; int order = 0; bool ready = false; };       // asf: the copy in the game's format (made once, music/cache)
std::vector<std::string> soundtrack_sets();                     // the folders' names
void soundtrack_scan();                                          // look what is there (again); what is new is made ready by threads of their own
const std::vector<SoundSong>& soundtrack_songs();                     // those of the chosen soundtrack, in order
void soundtrack_progress(int& done, int& all);
void soundtrack_wait(double most_s);
bool soundtrack_fight_songs();                                   // do the schools' songs play too
bool soundtrack_cover(const SoundSong& s, std::vector<u32>& px, int& w, int& h);      // the picture in the file, RGBA; false: none
void soundtrack_begin();                                         // the game starts: its files, its jukebox
const SoundSong* soundtrack_shown();                             // the Jukebox page: the song its bar stands on; null: one of the game's
