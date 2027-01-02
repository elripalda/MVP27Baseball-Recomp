// Automatic quality on a Mac. Its rules come from two whole games on an M6 (1 Jan 2027): 2048 x 1344 drew 55 to 57 pictures at only 12 ms, 1536 x 1344 drew 59 at 11, and 1536 x 896 hardly more at 8 to 9. So 1536 x 1344 is
// where a game belongs, and the size below it is for a Mac that is too slow for good. The card slows itself down when it has little to do: its time alone says little. What counts is whether pictures are missing.
// "Large" is a size above 1536 x 1344. Every PC keeps the rules of quality_step.h. Tried without a game by runtime/tests/quality_test.cpp
#pragma once
#include "quality_step.h"
#include <cstdio>
#include <cstdlib>
struct QualityMac : QualityStep {
    static constexpr double BIG = 1536.0 * 1344;
    // large sizes: too much from big_full ms on, or from big_some on with fewer than big_whole drawn. Up to one only when it should need no more than room, a jump ends at one that should need no more than land. MVP_QBIG=big_full,big_some,big_whole,room,land
    double big_full = 13.5, big_some = 12, big_whole = 58.5, room = 12, land = 12;
    // the others: too much with fewer than small_whole drawn and more than small_some ms, both together. Smaller at the count need (a look with fewer than 45 drawn counts twice, a good one takes one back); up again after ups good ones and
    // wait0 seconds, twice as long each time it did not last three minutes, at most wait_most. after: so many looks say nothing after a change of the size. MVP_QSMALL=small_whole,small_some,need,after,ups,wait0,wait_most
    double small_whole = 56, small_some = 12.5, wait0 = 60, wait_most = 960; int need = 14, after = 10, ups = 15;
    int first = 8;      // so many looks are left out when play begins (MVP_QWAIT): the card has other work then. Not those with fewer than 30 drawn
    int leave = 0, settle = 0; double up_at = -1e9, wait = 60; const char* said = "";
    void tests() {
        if (const char* e = std::getenv("MVP_QJUMP")) jump = std::atof(e); if (const char* e = std::getenv("MVP_QUP")) back = std::atof(e); if (const char* e = std::getenv("MVP_QWAIT")) first = std::max(0, std::atoi(e));
        if (const char* e = std::getenv("MVP_QBIG")) std::sscanf(e, "%lf,%lf,%lf,%lf,%lf", &big_full, &big_some, &big_whole, &room, &land);
        if (const char* e = std::getenv("MVP_QSMALL")) std::sscanf(e, "%lf,%lf,%d,%d,%d,%lf,%lf", &small_whole, &small_some, &need, &after, &ups, &wait0, &wait_most);
        wait = wait0;
    }
    void mac_fresh(int step) { fresh(step); settle = 0; up_at = -1e9; wait = wait0; }
    void mac_changed() { bad = poor = easy = 0; settle = after; }
    void begin() { leave = first; }
    // one look, about once a second. 1: smaller, -1: larger, both from the next cut on, 0: as it is. The rest as in look_mac
    template<class F> int mac_look(int step, int last, double ms, double fps, double now, F dots, int limit = 0) {
        if (limit > 0 && limit < 60) { ms *= limit / 60.0; fps *= 60.0 / limit; }
        const bool changed_now = settle > 0, begins = leave > 0; if (changed_now) settle--; if (begins) leave--;
        if (changed_now || (begins && fps >= 30)) { said = changed_now ? "left out (new size)" : "left out (play begins)"; bad = poor = easy = 0; return 0; }
        auto large = [&](int k) { return dots(k) > BIG; }; const bool big = large(step);
        const bool slow = big ? ms > big_some && fps < big_whole : ms > small_some && fps < small_whole, over = slow || (big && ms > big_full);
        said = !over ? "good" : slow ? "bad (pictures missing)" : "bad (card time)";
        if (over) bad += big || fps >= 45 ? 1 : 2; else bad = std::max(0, bad - 1);
        if (over && fps < 45) poor++; else poor = 0;
        if (over && want < step) want = step;      // (a larger size was to come at the next cut: not now)
        if (step > 0) {
            const bool fits = fps >= 58 && ms * dots(step - 1) / dots(step) <= (large(step - 1) ? room : back);
            if (fits) easy++; else easy = large(step - 1) ? 0 : std::max(0, easy - 1);
        }
        if (want != step) return 0;
        if (step < last && (big ? bad >= 4 || poor >= 3 : bad >= need)) {
            int to = last; if (big) { to = step + 1; while (to < last && large(to)) to++; }      // (never past the first size that isn't large: there it is judged anew)
            int k = step + 1; while (k < to && ms * dots(k) / dots(step) > (large(k) ? land : jump)) k++;
            if (!big) wait = now - up_at < 180 ? std::min(wait_most, wait * 2) : wait0;
            fell[step] = true; fell_at[step] = now; want = k; bad = poor = easy = 0; return 1;
        }
        if (step > 0) {
            const bool fallen = fell[step - 1]; const double since = now - fell_at[step - 1];
            if (large(step - 1) ? easy >= 20 && (!fallen || (since >= 180 && tries[step - 1] < 2)) : easy >= ups && (!fallen || since >= wait)) {
                if (fallen) tries[step - 1]++; if (!large(step - 1)) up_at = now; want = step - 1; easy = 0; return -1;
            }
        }
        return 0;
    }
};
