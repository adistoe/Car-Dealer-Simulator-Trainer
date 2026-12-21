// Schnittstelle zwischen CDTrainerLoader.dll (bleibt im Spiel) und CDTrainerCore.dll (austauschbar).
#pragma once
#include <windows.h>
#include <cstdint>

#define CDTRAINER_LOADER_API_VERSION 1

struct LoaderApi {
    uint32_t version;
    // Fuehrt fn(ctx) auf dem Haupt-Thread des Spiels aus und wartet darauf.
    // Liefert false bei Zeitueberschreitung; fn wird dann garantiert nicht mehr ausgefuehrt.
    bool (*RunOnMain)(void (*fn)(void*), void* ctx, uint32_t timeoutMs);
    // Bittet den Lader, den Mod zu entladen und die aktuelle CDTrainerCore.dll neu zu laden.
    void (*RequestReload)();
    HWND gameWnd;
    wchar_t dir[MAX_PATH];   // Ordner mit CDTrainer.exe / Core / Log, mit abschliessendem '\'
    int winX, winY;          // Fensterposition, bleibt ueber Neuladen erhalten
};

// Exporte der Core-DLL
typedef bool (*CoreStart_t)(LoaderApi* api);   // startet das Mod-Fenster (eigener UI-Thread)
typedef bool (*CoreStop_t)();                  // schliesst das Fenster; false = haengt, nicht entladen
