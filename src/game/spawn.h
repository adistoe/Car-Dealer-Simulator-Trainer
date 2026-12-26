// Creates new vehicles.
#pragma once
#include <cstdint>
#include <string>

#include "game/types.h"

namespace game {

// Puts a vehicle into the photo studio, lets the studio take its pictures with the current settings and brings the
// vehicle back. ------------------------------------------------------------------ New vehicles The models of the
// game's DT_VehiclePresets: brand, name, number in E_CarModel, heavy, last year of production
struct Model {
    const wchar_t *brand, *name;
    uint8_t id;
    bool heavy;
    int year;
};

inline const Model MODELS[] = {{L"Apex Motors", L"Regent", 42, false, 1990},
                               {L"Apex Motors", L"Striker", 0, false, 1992},
                               {L"Apex Motors", L"Vanguard", 1, false, 1992},
                               {L"Ardena", L"Ignis", 19, false, 2010},
                               {L"Ardena", L"Ventus", 29, false, 1980},
                               {L"Ardena", L"Vesper", 40, false, 2010},
                               {L"Aurora", L"Highrunner", 31, false, 1981},
                               {L"Aurora", L"Outrider", 23, true, 2000},
                               {L"Aurora", L"Starfire", 45, true, 2010},
                               {L"Cargo Wise", L"P2", 18, true, 1989},
                               {L"Cargo Wise", L"P3", 11, true, 2010},
                               {L"Cargo Wise", L"P4", 12, true, 2010},
                               {L"Cavallaro", L"280G", 14, false, 1990},
                               {L"Cavallaro", L"350S", 39, false, 1980},
                               {L"Harmonia Vehicles", L"Allegretto", 8, false, 2010},
                               {L"Harmonia Vehicles", L"Andante", 6, false, 2005},
                               {L"Harmonia Vehicles", L"Largo", 7, false, 2010},
                               {L"NGD", L"Nova", 33, false, 2010},
                               {L"NGD", L"Pulse", 9, false, 2002},
                               {L"Off Rider", L"Boulder", 4, true, 1995},
                               {L"Off Rider", L"Canyon", 5, true, 1995},
                               {L"Off Rider", L"Highland", 34, false, 2010},
                               {L"Off Rider", L"Plateau", 44, true, 2010},
                               {L"Off Rider", L"Ridge", 20, true, 1986},
                               {L"Off Rider", L"Summit", 32, true, 2010},
                               {L"Off Rider", L"Trail", 26, true, 1986},
                               {L"Phantom", L"Cortega", 16, false, 1979},
                               {L"Phantom", L"Gale", 15, false, 1990},
                               {L"Phantom", L"Ravager", 38, false, 2000},
                               {L"Phantom", L"Regal", 43, false, 1989},
                               {L"Phantom", L"Tempest", 37, false, 1980},
                               {L"Phantom", L"Thunder", 3, false, 2000},
                               {L"Phantom", L"ThunderX", 21, false, 2010},
                               {L"Phantom", L"Voyager", 17, false, 1991},
                               {L"UMX", L"600C", 2, false, 1989},
                               {L"UMX", L"700R", 25, false, 2005},
                               {L"UMX", L"800C", 24, false, 2010},
                               {L"Zen Motors", L"Ascend", 28, false, 2010},
                               {L"Zen Motors", L"AscendL", 30, false, 2010},
                               {L"Zen Motors", L"Elevate", 41, false, 2010},
                               {L"Zen Motors", L"Horizon", 36, true, 2010},
                               {L"Zen Motors", L"Journey", 10, true, 2006},
                               {L"Zen Motors", L"Rapid", 35, false, 2010}};

enum { MODEL_COUNT = sizeof(MODELS) / sizeof(*MODELS) };

// Creates a vehicle the way the game does for a purchase and gives it the values of a new one. id: the new vehicle
bool Spawn(int model, int color, int zone, std::wstring& id, std::string& err);

// Once the game has set up the paint of the new vehicle: polish it, fill the tank and repair whatever is left.
Result FinishSpawn(const std::wstring& id);

}  // namespace game
