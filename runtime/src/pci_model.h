// Zone hitting (Beta), the mathematics only: from where the player held the reticle, when he swung and who bats against whom to what the ball does. No game in here, so that
// tools/pci_test.cpp can try it with thousands of swings. All numbers stand in one table, pci_tuning.txt in the game's folder changes them without a new build.
#pragma once
#include <string>
// Inches and milliseconds. dx: ball beside the reticle, + away from the batter. dy: ball above the reticle's middle. ms: + too early
struct PciTune {
#define PCI_NUMBERS(N) \
    N(in_x, 3.9f, "inner region, half its width in inches (an average hitter against an average pitcher, All-Star)") \
    N(in_y, 1.8f, "inner region, how far it goes beyond the upper and the lower sweet spot") \
    N(out_x, 7.7f, "outer region, half its width") \
    N(out_y, 5.6f, "outer region, half its height") \
    N(sweet_gap, 1.75f, "how far the upper and lower sweet spot are from the middle one") \
    N(sweet_x, 1.6f, "a sweet spot, half its width") \
    N(sweet_y, 0.70f, "a sweet spot, half its height") \
    N(contact_size, 0.40f, "how much contact against the pitcher's stuff changes the inner region (0.4: 40 % from worst to average)") \
    N(vision_size, 0.32f, "the same for vision against strikeout stuff and the outer region") \
    N(clutch_size, 0.06f, "runners on second or third: how much clutch changes both") \
    N(size_min, 0.62f, "neither region gets smaller than this, whatever comes together") \
    N(size_max, 1.42f, "nor larger") \
    N(diff_size0, 1.45f, "difficulty: size of the regions, Rookie") N(diff_size1, 1.25f, "Pro") N(diff_size2, 1.04f, "All-Star") N(diff_size3, 0.85f, "MVP") \
    N(diff_time0, 1.45f, "difficulty: timing windows, Rookie") N(diff_time1, 1.25f, "Pro") N(diff_time2, 1.00f, "All-Star") N(diff_time3, 0.85f, "MVP") \
    N(help0, 0.50f, "hitting help: how much of the way to the ball is made up for him when the ball is beside the reticle, Rookie") N(help1, 0.32f, "Pro") N(help2, 0.12f, "All-Star") N(help3, 0.f, "MVP") \
    N(help_full0, 9.f, "up to this many inches from its middle, Rookie") N(help_full1, 7.5f, "Pro") N(help_full2, 5.f, "All-Star") N(help_full3, 1.f, "MVP") \
    N(help_end0, 15.f, "and from here on nobody helps him, Rookie") N(help_end1, 12.f, "Pro") N(help_end2, 8.f, "All-Star") N(help_end3, 2.f, "MVP") \
    N(help_free, 2.7f, "what is nearer than this he has done on his own: no help there") \
    N(t_perfect, 14.f, "perfect up to here, milliseconds either way on All-Star") \
    N(t_good, 30.f, "good up to here") \
    N(t_slight, 48.f, "slightly early or late") \
    N(t_bad, 72.f, "early or late") \
    N(t_very, 100.f, "very early or late; beyond it the bat finds nothing") \
    N(t_side, 10.f, "an inside pitch wants the swing this much earlier, an outside one later") \
    N(con_inner, 1.10f, "contact swing: inner region") N(con_outer, 1.22f, "outer region") N(con_time, 1.18f, "timing") N(con_exit, 0.91f, "exit speed") N(con_foul, 0.12f, "more fouls out of bad contact") \
    N(pow_inner, 0.86f, "power swing: inner region") N(pow_outer, 0.84f, "outer region") N(pow_time, 0.86f, "timing") N(pow_exit, 1.06f, "exit speed") N(pow_lift, 3.f, "degrees more launch") \
    N(two_outer, 1.06f, "two strikes: outer region") N(two_exit, 0.98f, "exit speed") \
    N(exit_base, 97.f, "the hardest he can hit it, mph, with no power at all") \
    N(exit_power, 13.5f, "and this much more with the most") \
    N(exit_pitch, 0.10f, "mph more for each mph of the pitch above 85") \
    N(exit_floor, 0.40f, "the share of it that the worst contact still has") \
    N(exit_noise, 0.022f, "luck in the exit speed") \
    N(launch_mid, 12.f, "launch angle out of the middle sweet spot") \
    N(launch_inch, 9.2f, "degrees for each inch the ball is above the reticle's middle") \
    N(launch_early, 0.05f, "degrees less for each millisecond too early (rolls over)") \
    N(launch_noise, 4.f, "luck in the launch angle, degrees") \
    N(spray_ms, 0.62f, "degrees towards the pull side for each millisecond too early") \
    N(spray_side, 7.f, "degrees towards the pull side for a pitch on the inside edge") \
    N(spray_noise, 7.f, "luck in the direction, degrees") \
    N(foul_near, 0.24f, "how often solid contact still goes foul off the bat") \
    N(foul_far, 0.80f, "the same at the rim of the outer region") \
    N(foul_time, 0.45f, "more of them the worse the timing") \
    N(miss_from0, 0.95f, "outer region: from this share of the way to its rim on he may miss, Rookie") N(miss_from1, 0.80f, "Pro") N(miss_from2, 0.52f, "All-Star") N(miss_from3, 0.42f, "MVP") \
    N(miss_to0, 1.70f, "and from here on he always does, Rookie") N(miss_to1, 1.65f, "Pro") N(miss_to2, 1.58f, "All-Star") N(miss_to3, 1.55f, "MVP") \
    N(perfect_exit, 0.985f, "Perfect-Perfect: at least this share of his best") \
    N(perfect_ground, 1.f, "its launch angle, ground ball") N(perfect_line, 14.f, "line drive") N(perfect_fly, 27.5f, "fly ball") \
    N(check_swing, 0.f, "0: every press is a full swing. 1: a swing that finds nothing becomes a check swing when the button is let go at once, as in Classic")
#define N(name, value, text) float name = value;
    PCI_NUMBERS(N)
#undef N
    bool read(const std::string& path);                               // lines "name value"; what isn't there keeps its number
    bool write(const std::string& path) const;
};
extern PciTune g_pci_tune;
enum { PCI_NORMAL, PCI_CONTACT, PCI_POWER };
struct PciMan { float contact = .5f, power = .5f, vision = .5f, clutch = .5f, fly = .29f, line = .25f, ground = .46f; bool left = false; };      // ratings 0 to 1 (36 to 99 on the card), what he usually hits
struct PciArm { float hits = .5f, strikeouts = .5f, energy = 1, clutch = .5f; };      // how well he keeps hits away, how well he strikes men out, what is left of his strength
struct PciShape { float in_x, in_y, out_x, out_y, up, down, sx[3], sy[3], show[3], time, miss_from, miss_to; };      // the regions now. up, down: where the outer sweet spots are; [0] upper, [1] middle, [2] lower one; show: how prominent
struct PciOut { int what = 0, grade = 0, perfect = 0, foul = 4; float exit = 0, launch = 0, spray = 0, q = 0, qp = 0, qt = 0, dist = 0; const char* timing = "", *contact = ""; };
// what: 0 missed, 1 off the bat and foul (foul: which way, as the game numbers it), 2 a hit ball (spray: degrees from the middle, + pull side; beyond 45 it is foul too). grade: -4 very late .. 0 perfect .. 4 very early
// perfect: 1 ground ball, 2 line drive, 3 fly ball. q: all together, qp place, qt timing, 0 to 1. dist: how far from the middle of the reticle, inches
PciShape pci_shape(const PciMan& m, const PciArm& a, int type, int difficulty, int strikes, bool scoring);
void pci_help(int difficulty, float& dx, float& dy);                    // the point that counts goes a part of the way to the ball (not between two people)
PciOut pci_swing(const PciShape& s, const PciMan& m, int type, int strikes, float dx, float dy, float side, float ms, float mph, float (*luck)(bool normal));      // side: where the pitch is, -1 inside edge, 1 outside edge; luck: a number, normal or 0 to 1
// ---- the reticle's movement. In halves of the strike zone from its middle: x towards first base, y up
static const float PCI_REACH_X = 1.33f, PCI_REACH_Y = 1.30f;            // how far it goes, the same with every setting
struct PciStick { int mode = 0, sens = 50, sens_x = 50, sens_y = 50, dead = 8, curve = 1, smooth = 10; };      // the player's settings (settings.h, pci_...)
void pci_move(float& x, float& y, float ax, float ay, float sx, float sy, bool keys, float dt, const PciStick& s, float ox = 0, float oy = 0);      // ox oy: so far beside it (pci.cpp, a place that was just set with L3). ax ay: where it starts from; sx sy: the stick, -1 to 1, + right and up; keys: a keyboard, all or nothing; dt: seconds since the last time
float pci_speed(float exit, float launch);                             // the speed the game is given for it. Its air is thin: a ball at 100 mph and 30 degrees flies 443 ft in it and 395 in the real one, so a high ball starts slower and comes down where it should
float pci_ideal(float side);                                          // what an inside or outside pitch adds to the best moment, ms
