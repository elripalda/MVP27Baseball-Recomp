// Automatic quality: what the time of the graphics card says about the size of the picture (gs_gpu.cpp, quality_tick; tried without a game by runtime/tests/quality_test.cpp)
#pragma once
#include <algorithm>
struct QualityStep {
    enum { MOST = 24 }; int high = 0, low = 0, want = 0; bool fell[MOST] = {};
    void fresh(int step) { seen = 0; usual = 0; want = step; high = low = 0; std::fill(fell, fell + MOST, false); bad = poor = easy = 0; std::fill(tries, tries + MOST, 0); }
    // one look, about once a second. 1: smaller, -1: larger, both from the next cut on, 0: as it is. next(step, ms): how far down it has to go
    template<class F> int look(int step, int last, double ms, double fps, F next) {
        if (ms > 13.6 || (ms > 12.2 && fps < 57 && fps > 20)) high++; else high = 0;
        // room to spare for a good while: one step up again at the next cut (a step costs a third more at most). Not back to a step that was too much for the card in this session
        if (ms < 9.2 && fps > 57) low++; else low = 0;
        if (low >= 20 && step > 0 && want == step && !fell[step - 1]) { want = step - 1; low = 0; return -1; }
        if (high >= 2 && step < last && want == step) { fell[step] = true; want = next(step, ms); high = low = 0; return 1; }
        return 0;
    }
    // ---- in one jump to the size that fits (every card). Sizes lie far apart (1536 x 1344, then 1536 x 896), and a game that is drawn in full needs no smaller one: what counts is whether pictures are missing. fps: pictures that were really drawn.
    // dots(step): how large the picture is there; now: seconds; limit: the player's frame rate limit, 0: none. Under 60 everything is measured against it: at 30 a picture may take twice as long
    double full = 15.5, much = 13.6, some = 12.2, whole = 58, rest = 180; int looks = 4, looks_low = 4, again = 2, seen = 0; double usual = 0, peak = 0;      // (these are a Mac's) too much: more than full in any case; more than much, or some, when fewer than whole pictures come
    double jump = 14.5, back = 14;      // a jump goes to the first size that should need no more than this; one size up again when that should need no more than this (MVP_QJUMP, MVP_QUP: tests)
    int bad = 0, poor = 0, easy = 0, tries[MOST] = {}; double fell_at[MOST] = {};
    // A PC, to hold 60: one and the same size needs 10 ms in one scene and 16 in the next (an RTX 4060 Ti, 1 Jan 2027), so the usual scene has to leave the card a third of its time
    void pc() { full = 16.2; much = some = 11.5; whole = 58.2; looks = 2; looks_low = 8; jump = 11; back = 10.5; rest = 60; again = 3; peak = 15.5; }      // (as fine as the window shows it gives in at once; a picture coarser than that is only for a card that is too slow for good, not for one scene of some seconds)
    void changed() { seen = -2; usual = 0; high = -2; bad = poor = -2; easy = 0; }      // (the first looks after a change still tell about the size before)
    template<class F> int look_mac(int step, int last, double ms, double fps, double now, F dots, int limit = 0, int native = MOST) {
        if (limit > 0 && limit < 60) { ms *= limit / 60.0; fps *= 60.0 / limit; }
        if (++seen > 0) usual += (ms - usual) / std::min(seen, 20);
        const bool over = ms > full || (fps < whole && (ms > much || (ms > some && fps > 20)));
        if (over) bad++; else bad = std::min(bad, 0) < 0 ? bad + 1 : 0;
        if (over && fps < 45) poor++; else poor = poor < 0 ? poor + 1 : 0;
        if (over && want < step) want = step;      // (a larger size was to come at the next cut: not now)
        if (step > 0 && fps >= whole && ms * dots(step - 1) / dots(step) <= back) easy++; else easy = 0;
        if (want != step) return 0;
        if (step < last && (bad >= (step >= native ? looks_low : looks) || poor >= (step >= native ? looks_low : std::min(looks, 3)))) {      // not past the first size that should need little enough
            const int to = step < native ? std::min(last, native) : last; int k = step + 1; const bool known = peak > 0 && seen >= 10;      // (one heavy scene says little about all the others: then the usual one has to fit well, and this one just so)
            while (k < to && (known ? usual * dots(k) / dots(step) > jump || ms * dots(k) / dots(step) > peak : ms * dots(k) / dots(step) > jump)) k++;
            fell[step] = true; fell_at[step] = now; want = k; bad = poor = easy = 0; return 1;
        }
        if (easy >= 20 && (!fell[step - 1] || (now - fell_at[step - 1] >= rest && tries[step - 1] < again))) { if (fell[step - 1]) tries[step - 1]++; want = step - 1; easy = 0; return -1; }
        return 0;
    }
};
