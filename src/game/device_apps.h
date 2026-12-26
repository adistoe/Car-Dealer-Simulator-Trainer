// Offers the same apps on the tablet and the office computer.
#pragma once
#include "game/types.h"

namespace game {

// Called ten times per second, so that the icons are there practically as soon as a device opens.
void AppsTick();

}  // namespace game
