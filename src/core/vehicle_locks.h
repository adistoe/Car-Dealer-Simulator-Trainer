// Vehicles the user has locked.
#pragma once
#include <set>
#include <string>

// Vehicles the user has locked: nothing in this window changes or ticks them.
extern std::set<std::wstring> g_own;

void LoadOwn();
void SetOwn(const std::wstring& id, bool on);
