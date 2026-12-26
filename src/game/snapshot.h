// Reads all own vehicles at once.
#pragma once
#include <string>

#include "game/types.h"

namespace game {

Snapshot TakeSnapshot();
bool SaveLoaded(std::string& err);  // err: why not

}  // namespace game
