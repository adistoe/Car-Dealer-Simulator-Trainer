// Drop-down lists with the parking areas.
#pragma once
#include <vector>

// Areas in the order of the drop-down lists
struct ZoneLists {
    std::vector<int> teleport;
    std::vector<int> spawn;
};

extern ZoneLists g_zones;

void FillZones();
