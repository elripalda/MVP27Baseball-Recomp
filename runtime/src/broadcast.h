// The broadcast graphics of the MVP 27 mod (setting scorebug 0): score bug, batter report and so on, drawn by the runtime itself.
// What is on them is read from the game's memory once a frame (broadcast_ee.cpp); they are composed here, at exactly the size in pixels at which they
// are shown, and only when something on them changes; gs.cpp puts them into the picture where the mod's layouts have a small mark (textures/teams/menus.txt, kind 5).
// All measures are those of the design: 1920 x 1080 times 8.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
struct BcTeam { int id = 0, rank = 0, runs = 0, hits = -1, errors = -1; uint32_t c1 = 0x444444, c2 = 0x888888; std::string school, abbr, nick, conf, record, within; };       // letters: Latin-1
struct BcMan { uint32_t key = 0, at = 0; int number = -1, order = 0, turn = 0; std::string first, last, pos, bats, today, season, avg, against; int hr = -1, rbi = -1, rate[3] = {-1, -1, -1}; int inches = 0, pounds = 0, year = -1; std::string from; };       // turn: how often he has batted; rate: contact, power, speed, against: the hand of the pitcher they are for
struct BcRow { std::string pos, bats, name, last; int con = 0; std::string avg, from; int hr = -1, rbi = -1, year = -1; };      // avg, hr, rbi: his season, if there is one; from: the two letters of his home state; con: how well he hits
struct BcScore { int id[2] = {0, 0}, rank[2] = {0, 0}, runs[2] = {-1, -1}; std::string name[2], abbr[2], when, who, note; };      // note: what there is to say about it (the second line), who: about whom
//       // a game of a dynasty's day: visitors, home side; runs -1: not played yet
struct BcFeed { std::vector<BcScore> games; std::vector<int> logo; std::vector<std::string> of; /* the schools of the men on a list, in short */ int kind = 0; std::string league, a, b, status, tag, line; int s1 = 0, s2 = 0; std::vector<std::array<std::string, 4>> list; std::string right; /* the Modern look: a headline's word on the right */ std::string key() const { std::string k = std::to_string(kind) + "|" + league + "|" + a + "|" + b + "|" + status + "|" + tag + "|" + line + "|" + std::to_string(s1) + "," + std::to_string(s2); for (auto& e : list) for (auto& w : e) k += "|" + w; for (int e : logo) k += "~" + std::to_string(e); for (auto& e : games) k += "|" + std::to_string(e.id[0]) + "," + std::to_string(e.id[1]) + "," + std::to_string(e.runs[0]) + "," + std::to_string(e.runs[1]) + "," + std::to_string(e.rank[0]) + "," + std::to_string(e.rank[1]) + e.name[0] + e.name[1] + e.when + e.who + e.note; return k; } };       // one page of the ticker: 0 a game, 1 a headline, 2 how a conference stands (place, school, record, not empty: one of the two that play), 9 a card for the right side of the Modern ticker (league: its small line, a: when; one game)
struct BcLine { std::string label, value, top, bottom; };             // a line of the pitcher's card; top/bottom: a fraction behind the value
struct BcPitch { float x = 0, y = 0; int kind = -1, mph = 0, call = 0, how = -9, exit = 0; bool swing = false, bat = false, yours = false; int grade = 0, aimed = 0; float aim[2] = {0, 0}; std::string word, came; };       // where it crossed the plate: 1 is the edge of the strike zone; call: 0 not yet, 1 ball, 2 strike, 3 foul, 4 in play; how: -1 early, 0 perfect, 1 late, of the pitch or (bat) the swing; swing: he swung at it; yours: a player bats, not the computer (only then the card says how the swing was: who pitches wants to know about his pitch)
                                                                    // word, came: how the player's swing was timed and what came of it, grade 1 perfect, 2 good, 3 worse; aimed: where his reticle was when he swung, in the zone as x and y are (2; 0: he let it go)
struct BcTrack { uint32_t key = 0, crossed = 0, hit_at = 0, known = 0; int bottom = 0; bool behind = false; BcMan man; std::vector<BcPitch> list; };       // the card with the strike zone: a turn at bat with all its pitches. It is kept until the next man's first pitch, however soon the game has him at the plate; known: since when it is known what came of the last pitch, 0 while that is on its way
struct BcSlot { int kind = -1, lo = 0, hi = 0; float conf = 0; };       // one of the pitches he can choose from: which, how fast, how sure he is of it (0 to 1)
struct BcGame {
    bool on = false; uint32_t clock = 0;                            // clock: the game's own, 60 a second
    BcTeam team[2];                                                 // 0 away, 1 home
    int inning = 1, bottom = 0, outs = 0, balls = 0, strikes = 0, bases = 0, pitches = -1, thrown = 0;       // bases: 1 first, 2 second, 4 third; thrown: all pitches of the game
    int mph = 0; uint32_t mph_at = 0; bool timeout = false; float exit_mph = 0; int feet = 0;       // exit_mph, feet: how fast and how far the last home run went, 0 if the game doesn't say
    bool plain = false; int net = 0;                                // plain: no game of a postseason; net: whose sign stands on the bug (0 ESPN, 1 SEC Network, 2 ACC Network)
    bool league = false, season = false; std::string event, kind; BcMan batter, pitcher; int due = 0;      // season: a game of a dynasty or a tournament, where the men have numbers; due: number of the next one to bat for the side that comes up
    float plate[2] = {0, 0};                                         // from where to where the men at the plate are, seen by the pitcher (0 to 1 across the screen)
    uint32_t match = 0; uint32_t half_at = 0; int half_inn = 0, half_bot = 0; int line[2][16] = {}; std::string next[3]; struct { uint32_t at = 0; int inn = 0, bot = 0; } ahead;       // when the last half inning was over, which one; runs by inning. ahead: the third out is made and its replay runs, so the board comes over that from this tick on, for this half
    std::vector<BcPitch> thrown_to; uint32_t crossed = 0, hit_at = 0; bool behind = false, done = false; BcTrack track;       // the pitches to this batter; since when the last one is over the plate; seen from behind the pitcher; done: his turn is over and the picture has cut away
    bool live = false, play = false, replay = false, paused = false, flying = false, versus = false, between = false; bool over = false; std::vector<std::array<float, 2>> runs; uint32_t lead = 0;       // play: the ball is in play; live: the diamond is to be seen, with where the runners are (0 to 1 towards third, towards first); lead: who is on the picture in it. replay: one is shown, or the wipe into or out of it
    std::vector<BcFeed> feed; int fast[3] = {0, 0, 0};                   // the ticker; how fast the men on first, second, third are
    int phase = 0; BcSlot slot[5]; int slots = 0, chosen = -1; float energy = 1; bool ask = false, pick_off = false;       // the pitches on cross, circle, square, triangle, R1; which one he has chosen
    std::string venue, city, state; float spot[2] = {-1, -1};            // the ballpark, where it is, and where that lies on the map (bc_classic.inc)
    std::string field[9];                                           // who plays where for the side in the field: P C 1B 2B 3B SS LF CF RF
    BcRow order[2][9]; int up[2] = {0, 0};                              // up: who of the nine bats, or will when his side comes up
    std::string note[2][2]; std::vector<BcLine> card; std::string games;
    float zone_at[4] = {0, 0, 0, 0}, mark_at[3] = {0, 0, 0}; int mark = 0; uint32_t mark_on = 0;       // the strike zone on the screen (left, top, right, bottom, 0 to 1); where the last pitch crossed it and how large the ball is there (by the width), 1 a ball, 2 a strike, 0 none; since when
    uint32_t pitch_at = 0, hr_at = 0;                                  // when the first pitch to this batter was thrown, the last home run (at in BcMan: since when he bats)
};
extern BcGame g_bc;                                                 // of the graphics thread
void bc_publish(const BcGame& g);                                   // from the game's thread: this is how it stands now
void bc_save(const std::string& path); bool bc_restore(const std::string& path);           // beside a recorded frame (gs.cpp), so that it can be drawn again
bool bc_load(const std::string& dir);                               // the letters: faces.bin
struct BcQuad { unsigned tex; int tw, th; float x, y, w, h, u0, v0, u1, v1, a, turn = 0, cx = 0, cy = 0; float c[4][3] = {}; uint32_t rgb = 0xffffff; uint8_t free = 0, add = 0; };       // the picture and its size, where on 1920 x 1080, which part of it, how solid; turned by that much around cx, cy. free: its corners stand at c instead (x, y, how near: upper left, upper right, lower left, lower right); rgb: its colours by that; add: light, added to what is there
// element: 0 the game shows its own score bug now, 1 something of the game is on the screen (this is where the bug, the batter's report and a home run are drawn), 2 the plate of the man at bat (first time up), 3 middle or end of an inning, 4 final, 5 6 the visitors' and the home side's batting order,
// 7 the pitcher. a: how solid the game draws its own one. kx, ky: pixels of the target for one of 1920 x 1080
const std::vector<BcQuad>& bc_frame(int element, float a, float kx, float ky);
bool bc_wants();                                                    // something has to be seen now, whatever the game shows: a home run, the line score
std::string gs_team_picture(int id);                                // team_art.inc: the file with a school's logo
void bc_swing_feedback(int kind, const char* text, float exit_mph);  // bc_zone.inc: how a swing was, in the row above the strike zone on the pitch card. "Very Late, Missed": the first part left, the other right; without a comma it fills the row. kind: 0 plain, 1 perfect, 2 good, 3 early, late or worse. For a way of hitting that grades by itself: the usual one is quiet then
bool bc_swing_said(int& kind, std::string& text);                    // it, once (broadcast_ee.cpp)
void bc_fielder(uint32_t node, uint32_t text);                       // broadcast_ee.cpp: a name goes into the game's own page with the fielders
void bc_gather(struct EEContext* c);                                // broadcast_ee.cpp
// the menus (scorebook.inc). mat: what a mark in a layout stands for, 100 and up; x, y, w, h: where, on 1920 x 1080
struct SbInk { float x0, y0, x1, y1; int mat; }; struct SbMove { float dx, dy, a; };
const std::vector<BcQuad>& sb_mark(int mat, float x, float y, float w, float h, float a, uint64_t frame, float ms, uint64_t page, float kx, float ky);
const std::vector<SbInk>& sb_inks();                                 // what has been painted by the last mark
bool sb_on(uint64_t frame), sb_front_on(uint64_t frame); SbMove sb_move(float cx, float cy);      // how far what stands there is from its place just now, and how solid it is
void sb_pressed(); void sb_hint(int mat, uint32_t rgb);           // for the next mark: what is under it, the colour of its school
struct SbSeason { int id = 0, rank = 0, roster = 0, oid = 0; bool home = false; std::string name, nick, conf, year, date, record, within, sub, oname, osub, kind, when; };      // the player's school and its next game (o...)
void sb_season(const SbSeason& s);
