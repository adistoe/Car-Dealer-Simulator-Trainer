// Garage vehicles that are finished once they are outside.
#pragma once
#include <windows.h>

#include <map>
#include <string>

// Garage cars to finish outside; flags: 1 wash, 2 body, 4 repair
struct Pending {
    int flags;
    DWORD seen;
};

extern std::map<std::wstring, Pending> g_pending;

void SetPending(const std::wstring& id, int flags);
void LoadPending();
