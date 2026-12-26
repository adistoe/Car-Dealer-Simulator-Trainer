// CDSTrainer.exe - attaches the mod to the running game or reloads it.
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <cwchar>
#include "win/handles.h"

static const wchar_t* GAME = L"CarDealerSimulator-Win64-Shipping.exe";
static const wchar_t* LOADER_DLL = L"CDSTrainerLoader.dll";
static const wchar_t* CORE_DLL = L"CDSTrainerCore.dll";
static const wchar_t* OLD_LOADER_DLL = L"CDTrainerLoader.dll";  // its name up to 0.26.0

static int Msg(const wchar_t* t, UINT icon) {
    MessageBoxW(nullptr, t, L"Car Dealer Simulator Trainer", icon | MB_TOPMOST);
    return 1;
}

static DWORD FindGame() {
    win::Handle s = win::Valid(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!s)
        return 0;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof(e);
    DWORD pid = 0;
    if (Process32FirstW(s.get(), &e))
        do {
            if (!_wcsicmp(e.szExeFile, GAME)) {
                pid = e.th32ProcessID;
                break;
            }
        } while (Process32NextW(s.get(), &e));
    return pid;
}

static bool HasModule(DWORD pid, const wchar_t* dll) {
    win::Handle s;
    for (int i = 0; i < 20 && !s; i++) {
        s = win::Valid(CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid));
        if (!s)
            Sleep(50);
    }
    if (!s)
        return false;
    MODULEENTRY32W m{};
    m.dwSize = sizeof(m);
    bool r = false;
    if (Module32FirstW(s.get(), &m))
        do {
            if (!_wcsicmp(m.szModule, dll)) {
                r = true;
                break;
            }
        } while (Module32NextW(s.get(), &m));
    return r;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    DWORD pid = FindGame();
    if (!pid)
        return Msg(
            L"Car Dealer Simulator is not running.\n\nStart the game first, load your save and then start the trainer.",
            MB_ICONINFORMATION);

    if (HasModule(pid, OLD_LOADER_DLL))
        return Msg(
            L"An older version of the trainer is still loaded in the game.\n\nRestart the game once, then start the trainer again.",
            MB_ICONINFORMATION);
    if (HasModule(pid, LOADER_DLL)) {  // already in the game: reload the mod
        wchar_t name[64];
        swprintf(name, 64, L"Local\\CDSTrainerReload_%lu", pid);
        win::Handle ev(OpenEventW(EVENT_MODIFY_STATE, FALSE, name));
        if (ev) {
            SetEvent(ev.get());
            return 0;
        }
        return Msg(L"The mod is loaded but does not respond. Restart the game if this persists.", MB_ICONWARNING);
    }

    wchar_t path[MAX_PATH + 32];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    wchar_t* slash = wcsrchr(path, L'\\');
    if (!slash)
        return 1;
    wcscpy(slash + 1, CORE_DLL);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
        return Msg(L"CDSTrainerCore.dll is missing. It must be in the same folder as CDSTrainer.exe.", MB_ICONERROR);
    wcscpy(slash + 1, LOADER_DLL);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
        return Msg(L"CDSTrainerLoader.dll is missing. It must be in the same folder as CDSTrainer.exe.", MB_ICONERROR);

    win::Handle p(OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
                                  PROCESS_VM_WRITE | PROCESS_VM_READ,
                              FALSE, pid));
    if (!p)
        return Msg(
            L"No access to the game. If the game runs as administrator, start CDSTrainer.exe as administrator too.",
            MB_ICONERROR);
    SIZE_T len = (wcslen(path) + 1) * sizeof(wchar_t);
    void* mem = VirtualAllocEx(p.get(), nullptr, len, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    win::Handle t;
    if (mem && WriteProcessMemory(p.get(), mem, path, len, nullptr))
        t.reset(CreateRemoteThread(
            p.get(), nullptr, 0,
            (LPTHREAD_START_ROUTINE)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"), mem, 0,
            nullptr));
    DWORD wait = t ? WaitForSingleObject(t.get(), 20000) : WAIT_FAILED;
    if (mem && wait == WAIT_OBJECT_0)
        VirtualFreeEx(p.get(), mem, 0, MEM_RELEASE);
    if (wait != WAIT_OBJECT_0 || !HasModule(pid, LOADER_DLL))
        return Msg(L"The mod could not be loaded into the game. An antivirus program may be blocking it.",
                   MB_ICONERROR);
    return 0;
}
