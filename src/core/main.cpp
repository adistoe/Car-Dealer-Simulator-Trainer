// CDSTrainerCore.dll - the mod window. Runs inside the game; the loader attaches and detaches it.
#include <windows.h>

#include <cstdio>
#include <cwchar>

#include "core/app.h"
#include "core/pending_repairs.h"
#include "core/polling.h"
#include "core/sale_queue.h"
#include "core/settings.h"
#include "core/vehicle_locks.h"
#include "game/world.h"
#include "loader/loader_api.h"
#include "ui/controls.h"
#include "ui/window.h"
#include "win/handles.h"

static HANDLE g_uiThread;

extern "C" __declspec(dllexport) bool CoreStart(LoaderApi* api) {
    if (!api || api->version != CDSTRAINER_LOADER_API_VERSION)
        return false;
    g_app.loader = api;
    game::Log = Log;
    swprintf(g_app.logPath, MAX_PATH + 32, L"%lsCDSTrainer.log", api->dir);
    FindSettings(api->dir);
    g_current.id = IniStr(L"LastVehicle");
    LoadPending();
    LoadOwn();
    LoadQueue();
    Log("Mod %ls started", VERSION);
    win::Handle ready(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    g_uiThread = CreateThread(nullptr, 0, UiThread, ready.get(), 0, nullptr);
    WaitForSingleObject(ready.get(), 10000);
    return g_uiThread != nullptr;
}

extern "C" __declspec(dllexport) bool CoreStop() {
    if (!g_uiThread)
        return true;
    PostMessageW(g_window.main, WM_TRAINER_STOP, 0, 0);
    if (WaitForSingleObject(g_uiThread, 30000) != WAIT_OBJECT_0) {
        Log("Mod does not respond, the old version stays in memory");
        return false;
    }
    CloseHandle(g_uiThread);
    g_uiThread = nullptr;
    Log("Mod unloaded");
    return true;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_app.instance = inst;
        DisableThreadLibraryCalls(inst);
    }
    return TRUE;
}
