// Takes pictures in the photo studio.
#pragma once
#include <string>

#include "game/types.h"

namespace game {

enum PhotoState { PHOTO_BUSY, PHOTO_DONE, PHOTO_FAILED };

void PhotoAbort();
Result PhotoBegin(const std::wstring& id);

// Can the pictures be taken before the vehicle is put on a parking area? Only if it has none yet and a space is free.
bool PhotosFirst(const std::wstring& id, int zone);

// parkIn: area for the vehicle after the pictures, otherwise it goes back to where it was; parked tells if that worked
PhotoState PhotoStep(std::string& err, int parkIn = -1, bool* parked = nullptr);

}  // namespace game
