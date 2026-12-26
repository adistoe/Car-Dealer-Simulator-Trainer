// CDSTrainer.exe - attaches the mod to the running game or reloads it. Without the game, it shows the window itself and
// waits, also after the game was closed.
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <cwchar>
#include "loader/loader_api.h"
#include "win/game_window.h"
#include "win/handles.h"

static const wchar_t* GAME = L"CarDealerSimulator-Win64-Shipping.exe";
static const wchar_t* LOADER_DLL = L"CDSTrainerLoader.dll";
static const wchar_t* CORE_DLL = L"CDSTrainerCore.dll";
static const wchar_t* WINDOW = L"CDSTrainerWnd";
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

static const size_t PATH_SIZE = MAX_PATH + 32;

// The path of a file next to CDSTrainer.exe
static void PathOf(const wchar_t* file, wchar_t (&path)[PATH_SIZE]) {
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    wchar_t* slash = wcsrchr(path, L'\\');
    wcscpy(slash ? slash + 1 : path, file);
}

static int CheckFiles() {  // 0 = complete
    wchar_t path[PATH_SIZE];
    PathOf(CORE_DLL, path);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
        return Msg(L"CDSTrainerCore.dll is missing. It must be in the same folder as CDSTrainer.exe.", MB_ICONERROR);
    PathOf(LOADER_DLL, path);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
        return Msg(L"CDSTrainerLoader.dll is missing. It must be in the same folder as CDSTrainer.exe.", MB_ICONERROR);
    return 0;
}

static HWND TrainerWindow(DWORD process) {
    HWND h = nullptr;
    while ((h = FindWindowExW(nullptr, h, WINDOW, nullptr))) {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid == process)
            break;
    }
    return h;
}

// Shows the trainer window until the game is there. Returns 0 if there is nothing more to do.
static DWORD WaitForGame(bool minimized) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE);  // like the game
    wchar_t path[PATH_SIZE];
    PathOf(CORE_DLL, path);
    win::Module core(LoadLibraryW(path));
    auto start = core ? (CoreStart_t)(void*)GetProcAddress(core.get(), "CoreStart") : nullptr;
    auto stop = core ? (CoreStop_t)(void*)GetProcAddress(core.get(), "CoreStop") : nullptr;
    static LoaderApi api{};  // RunOnMain stays null: no game
    api.version = CDSTRAINER_LOADER_API_VERSION;
    api.winX = 80;
    api.winY = 80;
    PathOf(L"", path);
    if (wcslen(path) < MAX_PATH)
        wcscpy(api.dir, path);
    if (!start || !stop || !start(&api)) {
        Msg(L"The trainer could not be started. An antivirus program may be blocking it.", MB_ICONERROR);
        return 0;
    }

    HWND window = TrainerWindow(GetCurrentProcessId());
    if (minimized)
        ShowWindow(window, SW_SHOWMINNOACTIVE);
    DWORD pid = 0;
    while (IsWindow(window)) {
        pid = FindGame();
        if (pid && win::GameWindow(pid))
            break;
        pid = 0;
        Sleep(500);
    }
    if (!stop())  // saves the settings, the window in the game reads them
        (void)core.release();
    return pid;
}

// Loads the mod into the game or reloads it. Returns 0 if that worked.
static int Attach(DWORD pid) {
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

    if (int error = CheckFiles())
        return error;
    wchar_t path[PATH_SIZE];
    PathOf(LOADER_DLL, path);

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

// Waits until the game ends. Returns false if the player closed the trainer before.
static bool WaitForEnd(DWORD pid, HANDLE closed, bool& minimized) {
    win::Handle game(OpenProcess(SYNCHRONIZE, FALSE, pid));
    if (!game)
        return false;
    HANDLE both[] = {closed, game.get()};
    for (;;) {
        DWORD wait = WaitForMultipleObjects(2, both, FALSE, 1000);
        if (wait != WAIT_TIMEOUT)
            return wait == WAIT_OBJECT_0 + 1;
        if (HWND h = TrainerWindow(pid))
            minimized = IsIconic(h);
    }
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    win::Handle single(CreateMutexW(nullptr, FALSE, L"Local\\CDSTrainerRunning"));
    bool first = GetLastError() != ERROR_ALREADY_EXISTS;
    DWORD pid = FindGame();
    if (!first) {  // the other one keeps watching the game
        if (pid && HasModule(pid, LOADER_DLL))
            return Attach(pid);
        if (HWND h = FindWindowW(WINDOW, nullptr)) {
            if (IsIconic(h))
                ShowWindow(h, SW_RESTORE);
            SetForegroundWindow(h);
        }
        return 0;
    }
    for (bool minimized = false;; pid = FindGame()) {
        if (!pid || (!win::GameWindow(pid) && !HasModule(pid, LOADER_DLL))) {
            if (int error = CheckFiles())
                return error;
            pid = WaitForGame(minimized);
            if (!pid)
                return 0;
        }
        wchar_t name[64];
        swprintf(name, 64, CLOSED_EVENT, pid);
        win::Handle closed(CreateEventW(nullptr, TRUE, FALSE, name));
        if (int error = Attach(pid))
            return error;
        if (!closed || !WaitForEnd(pid, closed.get(), minimized))
            return 0;
    }
}
