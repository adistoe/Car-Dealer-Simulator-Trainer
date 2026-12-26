// Restores vehicles to 100 %, through the game's own functions wherever one exists.
#pragma once
#include <windows.h>

#include <map>
#include <string>

#include "game/types.h"

namespace game {

// The paint of a vehicle is stored as an image when it goes into the garage. After driving out or washing, the game
// needs some time until that image is right.
extern std::map<std::wstring, ULONGLONG> g_wet;

bool PaintSettled(const std::wstring& id);
Result Improve(const std::wstring& id, const Options& o);

// The game compares the rating between these two calls and shows its own notification if it went up.
void ScoreCheck(const std::wstring& id, bool start);

}  // namespace game
