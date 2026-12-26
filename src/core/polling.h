// Regular check: current vehicle, odometer, garage vehicles and automatic functions.
#pragma once
#include <windows.h>

#include <string>
#include <vector>

extern DWORD g_live, g_resultAt;  // time of the last automatic update / last finished job
extern DWORD g_typed;             // last change of a number field
extern std::wstring g_lastId;     // vehicle the player sits in or sat in last
extern bool g_sitting, g_odoActive;
extern std::vector<std::wstring> g_scoreIds;  // vehicles for the game's own rating notification

void Poll();
