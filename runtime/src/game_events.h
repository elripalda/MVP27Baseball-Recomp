// What happens in a game, for achievements (achievements.cpp): one look at the game after the other goes in, and it finds out what has just been done. Nothing here knows where in the game's memory
// anything is, so it can be tried with made-up games (runtime/tests/events_test.cpp). Side 0 is the home side, 1 the visitors.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct GeMan { int hr = 0, rbi = 0, b1 = 0, b2 = 0, b3 = 0, k = 0, bb = 0, hbp = 0, pa = 0, sb = 0, runs = 0; int hits() const { return b1 + b2 + b3 + hr; } };       // what he has done in this game
struct GeSide { int runs = 0, line[20] = {}, errors = 0, pitchers = 0; std::vector<GeMan> man; GeMan sum() const; };       // pitchers: how many have thrown
struct GeLook {
    bool on = false; uint32_t match = 0, now = 0;                    // a game is on (no mini game, no practice), its number, the game's clock (60 a second)
    int mode = 0, school = 0, year = 0; uint32_t day = 0;            // 0 a single game, 1 a dynasty, 2 a tournament; whose dynasty, when
    int inning = 1, bottom = 0, outs = 0, phase = 0, innings = 9;    // innings: how long the game is; phase: 2 between two halves, 3 and 4 before the pitch, 5 to 8 after it, 9 three are out, 11 the game is over (10, the end of a half, is gone again within the same tick: nobody sees it)
    int human = -1, level = 0;                                       // the side the player is on (-1: the computer plays both); how hard: 0 to 2
    int thrown = 0, up = 0; float feet = 0;                          // pitches so far; who bats (another number for everybody who comes up); how far the last home run went
    int third = -1;                                                  // the man on third base, as a number in side[..].man
    int round = 0, how = 0, before = 0;                              // of the postseason: 5 the College World Series; 3 best of three; games already won against this school in it
    GeSide side[2];
};
struct GeKept { struct Game { int school, year; uint32_t day; bool won; }; struct Title { int school, year; }; std::vector<Game> games; std::vector<Title> titles; };      // of dynasties, from one day to the next

class GameEvents {
public:
    std::function<void(const char*)> fire;                          // an achievement's event, again whenever it happens
    std::function<void()> keep;                                      // kept has changed: write it down
    GeKept kept;
    void look(const GeLook& g);
private:
    GeLook was; bool any = false;
    uint32_t match = 0; bool whole = false, over = false, omaha = false; int mine = -1;       // whole: seen from the first pitch to now, nothing of it was simulated, and the same side was the player's
    struct Pa { bool open = false; int up = 0, bat = 0, inning = 0; GeSide side[2]; uint32_t ends = 0; } pa;       // the time at bat that is on: how things stood when it began; ends: he is done since then
    int half = -1, half_k = 0, half_pa = 0, half_from = 0, last_hr = 0, base_outs = 0, deficit = 0, pas = 0; bool last_pa_hr = false;
    int third = -1; GeSide set;                                      // who stood on third when the pitcher got ready, and what the player's men had done until then
    void begin(const GeLook& g); void open(const GeLook& g); void finish(const GeLook& g); void half_over(const GeLook& g); void end(const GeLook& g); void say(const char* e) { if (fire) fire(e); }
};
