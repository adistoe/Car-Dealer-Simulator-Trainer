// Keeps the showroom full.
#pragma once
#include <set>
#include <string>

#include "game/types.h"

namespace game {

// Fills free spaces of the showroom with vehicles that are for sale outside, with the function behind the game's own
// dialog at the turntables. A vehicle that a customer waits for or negotiates about, also online, stays where it is.
// One that a customer is only on his way to is taken last; the game lets him look for another vehicle then.
enum { SHOW_VALUE, SHOW_CHEAP, SHOW_PRICE, SHOW_CONDITION, SHOW_YEAR, SHOW_KM, SHOW_ORDERS };

// Model and color are preferred, not required
struct ShowIn {
    bool on = false;
    int order = SHOW_VALUE, color = -1;
    std::wstring model;
    std::set<std::wstring> locked;
};

void ShowroomTick(const World& w, const ShowIn& in, std::wstring& moved);

}  // namespace game
