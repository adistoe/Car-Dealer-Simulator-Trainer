// Changes the color of a vehicle.
#pragma once
#include <string>

#include "game/types.h"

namespace game {

// Paints a vehicle the way the game's paint shop does, with the same limits: no tuned vehicles, special colors only in
// top condition.
Result Repaint(const std::wstring& id, int color);

}  // namespace game
