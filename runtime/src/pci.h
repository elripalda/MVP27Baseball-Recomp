// Zone hitting (Beta): the player puts a reticle where he expects the ball and swings in time (setting hit_style 1). The game's own hitting stays as it is (0).
#pragma once
#include "pci_model.h"
#include <string>
struct EEContext;
struct PciView {                                                       // what is to be drawn, in points of 1920 x 1080
    bool on = false; float a = 0, x = 0, y = 0;                        // a: how solid, x y: the reticle's middle
    float ux = 0, uy = 0, vx = 0, vy = 0;                              // one inch away from the third base side, one inch up
    PciShape shape = {}; bool left = false, swung = false; PciOut out;               // swung: it stands where the swing found it; out: what came of it
    float since = 0; std::string test;                                                  // the lines of the test overlay, empty without it
};
PciView pci_view();                                                    // graphics thread, once a picture
void pci_tick(EEContext* c);                                           // the game's thread, once a frame
bool pci_on();                                                         // the player bats with it just now
