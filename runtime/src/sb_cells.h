// The texts in the lists of a dynasty's pages, and the schools they name (sb_cells.cpp)
#pragma once
#include <cstdint>
#include <string>
#include <vector>
struct SbSchool { int id = 0, rank = 0; std::string name, abbr, conf; };      // id: the number of its logo
void sb_cell_text(uint32_t node, uint32_t str);       // from the game's own "set this text" (hle.cpp)
std::string sb_cell(int column, int line);            // what stands there on the page that is open
int sb_row(int line);                                // which line of the whole list stands in that line of the page now (a long list scrolls), -1: none
std::string sb_hint_text();                           // the mod's sentence about more buttons on that page, or nothing
struct SbMan { std::string pos, name, hand, rest; }; std::vector<SbMan> sb_lineup();      // the page with batting order, defensive alignment and pitching rotation: the men of the list on the left, all of them
bool sb_school_of(const std::string& name, SbSchool& s);      // by its name or its short one
