// Unloads delivery trucks.
#pragma once
#include "game/types.h"

namespace game {

// Does the work of the storage employee at once and with the same functions: deliveries go from the boxes on the truck
// into the storage, and the truck that buys damaged parts gets those which the employee was told to sell.
struct TruckOut {
    int stored = 0, sold = 0;
    bool full = false;
};

bool MoveItem(Obj item, Obj from, Obj to);
void TruckTick(const World& w, TruckOut& out);

}  // namespace game
