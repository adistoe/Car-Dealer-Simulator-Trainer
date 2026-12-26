// Regular check: current vehicle, odometer, garage vehicles and automatic functions.
#pragma once
#include <windows.h>

#include <string>
#include <vector>

// The vehicle the player sits in or sat in last
struct CurrentVehicle {
    std::wstring id;
    bool sitting = false;
    bool odometerActive = false;
};

extern CurrentVehicle g_current;

struct PollState {
    DWORD updatedAt = 0;                 // last automatic update of the table
    DWORD resultAt = 0;                  // last finished job; 0: its results are not shown anymore
    DWORD typedAt = 0;                   // last change of a number field; 0: already used
    std::vector<std::wstring> scoreIds;  // vehicles for the game's own rating notification
};

extern PollState g_poll;

void Poll();
