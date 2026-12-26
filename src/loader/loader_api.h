// Interface between CDSTrainerLoader.dll (stays in the game) and CDSTrainerCore.dll (replaceable).
#pragma once
#include <windows.h>
#include <cstdint>

#define CDSTRAINER_LOADER_API_VERSION 1

// Event with the process ID of the game: the player has closed the window
inline const wchar_t* const CLOSED_EVENT = L"Local\\CDSTrainerClosed_%lu";

struct LoaderApi {
    uint32_t version;
    // Runs fn(ctx) on the game's main thread and waits for it.
    // Returns false on timeout; fn is then guaranteed not to run anymore.
    // Null while CDSTrainer.exe shows the window and waits for the game.
    bool (*RunOnMain)(void (*fn)(void*), void* ctx, uint32_t timeoutMs);
    // Asks the loader to unload the mod and load the current CDSTrainerCore.dll again.
    void (*RequestReload)();
    HWND gameWnd;
    wchar_t dir[MAX_PATH];  // folder of CDSTrainer.exe / core / log, with trailing backslash
    int winX, winY;         // window position, survives a reload
};

// Exports of the core DLL
typedef bool (*CoreStart_t)(LoaderApi* api);  // starts the mod window (own UI thread)
typedef bool (*CoreStop_t)();                 // closes the window; false = hangs, do not unload
