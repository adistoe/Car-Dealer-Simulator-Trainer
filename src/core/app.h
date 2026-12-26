// Basics of the mod: loader, log and access to the game's main thread.
#pragma once
#include <windows.h>

#include <functional>

#include "loader/loader_api.h"

inline const wchar_t* const VERSION = L"v1.0.0";
inline constexpr UINT WM_TRAINER_STOP = WM_APP + 0x3B0;

extern LoaderApi* g_api;
extern HINSTANCE g_self;
extern wchar_t g_logPath[MAX_PATH + 32], g_iniPath[MAX_PATH + 32];

void Log(const char* fmt, ...);
bool RunOnMain(std::function<void()> fn, UINT ms = 15000);
