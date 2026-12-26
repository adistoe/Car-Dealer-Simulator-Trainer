// Teleports vehicles.
#pragma once
#include <string>

#include "game/types.h"

namespace game {

Result Teleport(const std::wstring& id, int zone);

}  // namespace game
