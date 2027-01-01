// "Report a Bug" (report_bug.cpp)
#pragma once
#include <string>
bool report_bug(std::string& folder);                  // saves the logs into a folder of their own and opens the browser on a new issue; false: the browser didn't open. The caller opens the folder
std::string report_link();
std::string report_without_names(std::string s);       // a text without the player's name and home folder
