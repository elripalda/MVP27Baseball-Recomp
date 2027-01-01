// When a picture waits for the screen, and when not (pace.cpp)
#pragma once
#include <atomic>
#include <functional>
#include "ee_context.h"
extern std::atomic<bool> g_pace_live;                     // a picture of the running game (not of a menu of ours, which wants to be held up by the screen)
bool pace_on(); bool pace_fake(); int pace_interval(); void pace_game_frame(); void pace_swap(const std::function<void()>& swap);
