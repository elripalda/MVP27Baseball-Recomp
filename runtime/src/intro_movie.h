#pragma once
#include <functional>
#include <string>
// Plays an MPEG-1 file (picture and sound). show() gets every picture when it is due (RGBA, top-down); it returns false to stop, and is also
// called with nullptr between pictures so that a key can stop the movie at once. False: there is no such movie.
bool movie_play(const std::string& path, float volume, const std::function<bool(const unsigned*, int, int)>& show);
