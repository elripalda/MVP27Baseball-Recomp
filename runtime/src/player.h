// The music of the menus while the game runs. The game asks for songs (its Jukebox, soundtrack.cpp) and says how loud they are; what is heard comes from here: a song goes on where it was when another
// page opens, the next one comes in softly, and each of them is played once before any comes again.
#pragma once
#include "ee_context.h"
#include <string>
#include <vector>
struct PlayerSong { std::string key, path, title, artist, album; };       // path: on the disc (DATA/AUDIO/MUSIC/...)
// which song comes next: a random order in which every key comes once before one comes again. It is kept in a file, so that the launcher and the next evening go on with it
int  shuffle_next(const std::vector<std::string>& keys, const std::string& now);
void player_play(const PlayerSong& s, bool soft);                                      // soft: the one before goes away in a moment first
void player_level(float vol, float ms);                                                // as loud as the game wants it, 0..1, within that time
void player_run(bool on);                                                              // the game plays its song or not (another part of the game has begun)
bool player_ended(); const PlayerSong* player_song(); bool player_running();
void player_mix(float* lr, int n);                                                     // into 48 kHz stereo, +-32768
u32  player_news(PlayerSong& s);                                                       // counts the songs that have begun, and the last of them (any thread)
