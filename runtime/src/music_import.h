// Your own music in the game (see music_import.cpp): files are converted once to the game's music format
// (EA "SCHl" stream, EA-XA ADPCM, 32 kHz stereo) and kept in music/. At start they are served to the game in
// place of its menu songs; the launcher plays them too.
#pragma once
#include "ee_context.h"
#include <cstdio>
#include <string>
#include <vector>

FILE* song_file(const std::string& path, const char* mode);     // fopen for a path in UTF-8, on Windows too
struct MusicTrack { std::string path, artist, title; double seconds = 0; };

std::vector<MusicTrack> music_tracks();                         // music/*.asf, sorted by name
// Converts one audio file into music/<name>.asf. Returns "" or a message for the player.
std::string music_import(const std::string& src);
std::string music_convert(const std::string& src, const std::string& dst, bool even);      // to a file of its own (soundtrack.cpp)
bool music_silence(const std::string& dst, double sec);           // a song without a sound
double music_seconds(const std::string& asf);
int  music_remove_all();                                        // deletes the converted copies in music/
bool music_is_audio_file(const std::string& path);              // by extension
// tools / tests
bool music_decode_asf(const std::string& path, std::vector<s16>& pcm, int& rate, int& ch);
bool music_write_wav(const std::string& path, const std::vector<s16>& pcm, int rate, int ch);
