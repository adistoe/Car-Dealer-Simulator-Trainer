// CDSTrainerLoader.dll - stays in the game and loads the actual mod
// (CDSTrainerCore.dll) from a copy, so the mod can be replaced while the game is
// running ("Reload" or start CDSTrainer.exe again).
#include <windows.h>
#include <cstdio>
#include <cwchar>
#include <memory>
#include "loader/loader_api.h"
#include "win/handles.h"

static LoaderApi g_api;
static WNDPROC g_origProc;
static HANDLE g_reloadEvent;
static HMODULE g_core;
static wchar_t g_corePath[MAX_PATH];
static const UINT WM_TRAINER_RUN = WM_APP + 0x3A7;
static const WPARAM RUN_MAGIC = 0x4344;

// State: 0 = waiting, 1 = running, 2 = cancelled, 3 = done
struct MainRequest {
    void (*fn)(void*);
    void* ctx;
    volatile LONG state;
    win::Handle done;
};

static LRESULT CALLBACK GameWndHook(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_TRAINER_RUN && wp == RUN_MAGIC) {
        MainRequest* r = (MainRequest*)lp;
        if (InterlockedCompareExchange(&r->state, 1, 0) == 0) {
            r->fn(r->ctx);
            InterlockedExchange(&r->state, 3);
            SetEvent(r->done.get());
        } else {  // The caller gave up; clean up here.
            std::unique_ptr<MainRequest> abandoned(r);
        }
        return 1;
    }
    return CallWindowProcW(g_origProc, h, msg, wp, lp);
}

static bool RunOnMain(void (*fn)(void*), void* ctx, uint32_t timeoutMs) {
    std::unique_ptr<MainRequest> r(
        new MainRequest{fn, ctx, 0, win::Handle(CreateEventW(nullptr, TRUE, FALSE, nullptr))});
    if (!r->done || !PostMessageW(g_api.gameWnd, WM_TRAINER_RUN, RUN_MAGIC, (LPARAM)r.get()))
        return false;
    if (WaitForSingleObject(r->done.get(), timeoutMs) != WAIT_OBJECT_0) {
        if (InterlockedCompareExchange(&r->state, 2, 0) == 0) {
            (void)r.release();  // the hook frees it
            return false;
        }
        WaitForSingleObject(r->done.get(), INFINITE);  // already running: wait
    }
    return true;
}

static void RequestReload() {
    SetEvent(g_reloadEvent);
}

static void UnloadCore() {
    if (!g_core)
        return;
    auto stop = (CoreStop_t)(void*)GetProcAddress(g_core, "CoreStop");
    if (stop && stop()) {
        win::Module(g_core).reset();
        DeleteFileW(g_corePath);
    }  // otherwise keep the old version in memory instead of risking a crash
    g_core = nullptr;
}

static void LoadCore() {
    wchar_t src[MAX_PATH + 32];
    swprintf(src, MAX_PATH + 32, L"%lsCDSTrainerCore.dll", g_api.dir);
    wchar_t tmpDir[MAX_PATH];
    GetTempPathW(MAX_PATH - 16, tmpDir);
    wcscat(tmpDir, L"CDSTrainer");
    CreateDirectoryW(tmpDir, nullptr);
    swprintf(g_corePath, MAX_PATH, L"%ls\\core_%lu_%lu.dll", tmpDir, GetCurrentProcessId(), GetTickCount());
    if (!CopyFileW(src, g_corePath, FALSE)) {
        MessageBoxW(nullptr,
                    L"CDSTrainerCore.dll was not found or is locked.\nIt must be in the same folder as CDSTrainer.exe.",
                    L"Car Dealer Simulator Trainer", MB_ICONERROR | MB_TOPMOST);
        return;
    }
    win::Module core(LoadLibraryW(g_corePath));
    auto start = core ? (CoreStart_t)(void*)GetProcAddress(core.get(), "CoreStart") : nullptr;
    if (!start || !start(&g_api)) {
        core.reset();
        DeleteFileW(g_corePath);
        MessageBoxW(nullptr,
                    L"The mod could not be started (see CDSTrainer.log; an antivirus program may also block it).",
                    L"Car Dealer Simulator Trainer", MB_ICONERROR | MB_TOPMOST);
        return;
    }
    g_core = core.release();
}

struct FindCtx {
    HWND best;
    long area;
};

static BOOL CALLBACK FindGameWnd(HWND h, LPARAM lp) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(h) || GetWindow(h, GW_OWNER))
        return TRUE;
    wchar_t cls[64];
    GetClassNameW(h, cls, 64);
    if (wcscmp(cls, L"UnrealWindow") != 0)
        return TRUE;
    RECT r;
    GetWindowRect(h, &r);
    long a = (r.right - r.left) * (r.bottom - r.top);
    FindCtx* c = (FindCtx*)lp;
    if (!c->best || a > c->area) {
        c->best = h;
        c->area = a;
    }
    return TRUE;
}

static DWORD WINAPI LoaderThread(LPVOID) {
    FindCtx c{};
    for (int i = 0; i < 600 && !c.best; i++) {
        EnumWindows(FindGameWnd, (LPARAM)&c);
        if (!c.best)
            Sleep(100);
    }
    if (!c.best) {
        MessageBoxW(nullptr, L"The game window was not found.", L"Car Dealer Simulator Trainer",
                    MB_ICONERROR | MB_TOPMOST);
        return 0;
    }
    g_api.gameWnd = c.best;
    g_origProc = (WNDPROC)GetWindowLongPtrW(g_api.gameWnd, GWLP_WNDPROC);
    SetWindowLongPtrW(g_api.gameWnd, GWLP_WNDPROC, (LONG_PTR)GameWndHook);
    LoadCore();
    for (;;) {
        WaitForSingleObject(g_reloadEvent, INFINITE);
        UnloadCore();
        LoadCore();
    }
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        g_api.version = CDSTRAINER_LOADER_API_VERSION;
        g_api.RunOnMain = RunOnMain;
        g_api.RequestReload = RequestReload;
        g_api.winX = 80;
        g_api.winY = 80;
        GetModuleFileNameW(inst, g_api.dir, MAX_PATH);
        wchar_t* slash = wcsrchr(g_api.dir, L'\\');
        if (slash)
            slash[1] = 0;
        wchar_t name[64];
        swprintf(name, 64, L"Local\\CDSTrainerReload_%lu", GetCurrentProcessId());
        g_reloadEvent = CreateEventW(nullptr, FALSE, FALSE, name);  // auto-reset
        win::Handle(CreateThread(nullptr, 0, LoaderThread, nullptr, 0, nullptr));
    }
    return TRUE;
}
