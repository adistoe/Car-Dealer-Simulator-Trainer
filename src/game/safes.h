// Safes and locks.
#pragma once
#include <set>
#include <string>

#include "game/types.h"

namespace game {

struct SafeIn {
    bool take = false, keep = false, instant = false;
    std::set<std::wstring> locked;
};

struct SafeOut {
    int taken = 0;
    bool full = false;
    std::wstring from;
};

// Moves safes from the trunks of own vehicles into the inventory. Only what the mod may edit is touched.
void SafeTick(const World& w, Obj pc, const std::set<std::wstring>& locked, SafeOut& out);

void LocksOff();
void LockTick(Obj pc, bool keep, bool instant);

}  // namespace game
