// The main window and its thread.
#pragma once
#include <windows.h>

// The game may not use the modern look for its own windows. An activation context gives this thread version 6 of the
// common controls, which draws buttons, check boxes and lists like current Windows; the manifest is a resource of this
// DLL.
DWORD WINAPI UiThread(LPVOID ready);
