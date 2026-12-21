// CDTrainer.exe - haengt den Mod an das laufende Spiel an bzw. laedt ihn neu.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <cwchar>

static const wchar_t* GAME = L"CarDealerSimulator-Win64-Shipping.exe";
static const wchar_t* LOADER_DLL = L"CDTrainerLoader.dll";
static const wchar_t* CORE_DLL = L"CDTrainerCore.dll";

static int Msg(const wchar_t* t, UINT icon) { MessageBoxW(nullptr, t, L"Car Dealer Trainer", icon | MB_TOPMOST); return 1; }

static DWORD FindGame() {
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W e{}; e.dwSize = sizeof(e);
    DWORD pid = 0;
    if (Process32FirstW(s, &e)) do { if (!_wcsicmp(e.szExeFile, GAME)) { pid = e.th32ProcessID; break; } } while (Process32NextW(s, &e));
    CloseHandle(s);
    return pid;
}

static bool HasModule(DWORD pid, const wchar_t* dll) {
    HANDLE s = INVALID_HANDLE_VALUE;
    for (int i = 0; i < 20 && s == INVALID_HANDLE_VALUE; i++) {
        s = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
        if (s == INVALID_HANDLE_VALUE) Sleep(50);
    }
    if (s == INVALID_HANDLE_VALUE) return false;
    MODULEENTRY32W m{}; m.dwSize = sizeof(m);
    bool r = false;
    if (Module32FirstW(s, &m)) do { if (!_wcsicmp(m.szModule, dll)) { r = true; break; } } while (Module32NextW(s, &m));
    CloseHandle(s);
    return r;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    DWORD pid = FindGame();
    if (!pid) return Msg(L"Car Dealer Simulator l\u00E4uft nicht.\n\nStarte zuerst das Spiel, lade deinen Spielstand und starte dann den Trainer.", MB_ICONINFORMATION);

    if (HasModule(pid, LOADER_DLL)) {      // schon im Spiel: Mod neu laden
        wchar_t name[64];
        swprintf(name, 64, L"Local\\CDTrainerReload_%lu", pid);
        HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
        if (ev) { SetEvent(ev); CloseHandle(ev); return 0; }
        return Msg(L"Der Mod ist geladen, reagiert aber nicht. Starte das Spiel neu, falls das so bleibt.", MB_ICONWARNING);
    }

    wchar_t path[MAX_PATH + 32];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    wchar_t* slash = wcsrchr(path, L'\\');
    if (!slash) return 1;
    wcscpy(slash + 1, CORE_DLL);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
        return Msg(L"CDTrainerCore.dll fehlt. Sie muss im selben Ordner liegen wie CDTrainer.exe.", MB_ICONERROR);
    wcscpy(slash + 1, LOADER_DLL);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
        return Msg(L"CDTrainerLoader.dll fehlt. Sie muss im selben Ordner liegen wie CDTrainer.exe.", MB_ICONERROR);

    HANDLE p = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid);
    if (!p) return Msg(L"Kein Zugriff auf das Spiel. L\u00E4uft das Spiel als Administrator? Dann starte auch CDTrainer.exe als Administrator.", MB_ICONERROR);
    SIZE_T len = (wcslen(path) + 1) * sizeof(wchar_t);
    void* mem = VirtualAllocEx(p, nullptr, len, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    HANDLE t = nullptr;
    if (mem && WriteProcessMemory(p, mem, path, len, nullptr))
        t = CreateRemoteThread(p, nullptr, 0, (LPTHREAD_START_ROUTINE)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"), mem, 0, nullptr);
    DWORD wait = t ? WaitForSingleObject(t, 20000) : WAIT_FAILED;
    if (t) CloseHandle(t);
    if (mem && wait == WAIT_OBJECT_0) VirtualFreeEx(p, mem, 0, MEM_RELEASE);
    CloseHandle(p);
    if (wait != WAIT_OBJECT_0 || !HasModule(pid, LOADER_DLL))
        return Msg(L"Der Mod konnte nicht ins Spiel geladen werden. M\u00F6glicherweise blockiert ihn der Virenscanner.", MB_ICONERROR);
    return 0;
}
