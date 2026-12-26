// Loads a distant area before something is teleported there.
#pragma once
#include <string>

#include "game/types.h"

namespace game {

enum AreaState { AREA_READY, AREA_WAIT, AREA_FAILED };

void ReleaseArea();

// Let the vehicles come to rest first
void ReleaseAreaLater();

void ReleaseAreaTick();
AreaState PrepareArea(int zone, std::string& err);

// The underground garage reserves a vehicle that the player drives in. The game's function for handing it out leaves
// that reservation, and the vehicle would stay "in use" forever. Reservations by anything else are never touched.
bool ReleaseFromGarage(Obj info, double least = 0);

// Frees vehicles that an earlier version left reserved
void ReleaseTick(const World& w);

}  // namespace game
