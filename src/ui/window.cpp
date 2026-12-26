#include "ui/window.h"

#include <windows.h>
#include <commctrl.h>

#include <algorithm>
#include <cwchar>
#include <string>
#include <vector>

#include "core/app.h"
#include "core/job_state.h"
#include "core/jobs.h"
#include "core/polling.h"
#include "core/settings.h"
#include "game/device_apps.h"
#include "game/extras.h"
#include "game/photo.h"
#include "game/repair.h"
#include "lang/lang.h"
#include "ui/activity.h"
#include "ui/commands.h"
#include "ui/connection.h"
#include "ui/controls.h"
#include "ui/create_controls.h"
#include "ui/drawing.h"
#include "ui/language.h"
#include "ui/layout.h"
#include "ui/notifications.h"
#include "ui/panel.h"
#include "ui/status.h"
#include "ui/table_info.h"
#include "ui/theme.h"
#include "ui/vehicle_table.h"
#include "win/gdi.h"
#include "win/handles.h"

static bool g_first = true;  // the vehicles were not read yet

static HWND CreatePanel(HWND parent, DWORD style) {
    return CreateWindowExW(WS_EX_CONTROLPARENT, L"CDSTrainerPanel", L"",
                           WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | style, 0, 0, 10, 10, parent, nullptr,
                           g_app.instance, nullptr);
}

static void OnCreate(HWND h) {
    g_window.main = h;
    g_window.content = CreatePanel(h, WS_VSCROLL);
    g_window.bar = CreatePanel(h, 0);
    CreateControls();
    SetTimer(h, TM_AFTER, 100, nullptr);
    SetTimer(h, TM_POLL, 300, nullptr);
    SetTimer(h, TM_APPS, 100, nullptr);
}

// The smallest size of the window, but never larger than the screen
static void OnMinMaxInfo(HWND h, MINMAXINFO* mm) {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    int w = S(970), ht = S(520);
    if (GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) {
        w = std::min(w, (int)(mi.rcWork.right - mi.rcWork.left));
        ht = std::min(ht, (int)(mi.rcWork.bottom - mi.rcWork.top));
    }
    mm->ptMinTrackSize = {w, ht};
}

static void OnDrawItem(DRAWITEMSTRUCT* d) {
    if (d->hwndItem != g_listControls.legend && d->hwndItem != g_listControls.spaces) {
        DrawButton(d);
        return;
    }
    FillRect(d->hDC, &d->rcItem, g_theme.card);
    if (d->hwndItem == g_listControls.spaces)
        Spaces(d->hDC, d->rcItem.right, true);
    else
        Legend(d->hDC, d->rcItem.right, true);
}

// Independent of running jobs
static void UpdateApps() {
    static DWORD next;
    if (!Ready() || !IsOn(g_extraControls.tablet) || (int)(GetTickCount() - next) < 0)
        return;
    if (!RunOnMain([] { game::AppsTick(); }, 300))
        next = GetTickCount() + 3000;  // main menu or loading: check less often
}

static void ReadFirstTime() {
    g_first = false;
    SetLink(HasGame() ? Link::NO_SAVE : Link::NO_GAME);
    bool loaded = HasGame() && SaveIsLoaded().value_or(false);
    ApplyLanguage();
    if (!loaded) {
        ShowWaiting();
        return;
    }
    Status(T(L"Reading vehicles \u2026"));
    Refresh();
}

// After a job: the game's own rating notification and the new data of the vehicles
static void ReadAgain() {
    std::vector<std::wstring> ids;
    ids.swap(g_poll.scoreIds);
    if (!ids.empty())
        RunOnMain([&] {
            for (auto& i : ids)
                game::ScoreCheck(i, false);
        });
    Refresh(true);
}

static void OnTimer(HWND h, WPARAM timer) {
    if (g_photo.closeAfter && !g_photo.shooting) {
        g_photo.closeAfter = false;
        PostMessageW(h, WM_CLOSE, 0, 0);
        return;
    }
    switch (timer) {
    case TM_STEP:
        Step();
        break;
    case TM_NEXT:
        KillTimer(h, TM_NEXT);
        NextJob();
        break;
    case TM_POLL:
        if (!g_first)
            Poll();
        break;
    case TM_APPS:
        UpdateApps();
        return;
    case TM_AFTER:
        KillTimer(h, TM_AFTER);
        if (g_run.busy)
            return;
        if (g_first) {
            ReadFirstTime();
            return;
        }
        ReadAgain();
        break;
    }
    if (!g_first)
        ShowActivity();
}

static void Shutdown(HWND h) {
    SaveSettings();
    SaveColumns();
    if (g_photo.shooting)
        RunOnMain([] { game::PhotoAbort(); }, 2000);
    RunOnMain([] { game::ExtrasOff(); }, 2000);
    RECT r;
    if (!IsIconic(h) && !IsZoomed(h) && GetWindowRect(h, &r)) {
        g_app.loader->winX = r.left;
        g_app.loader->winY = r.top;
    }
    DestroyWindow(h);
}

// CDSTrainer.exe waits for the next game only if the player did not close the window.
static void TellClosed() {
    wchar_t name[64];
    swprintf(name, 64, CLOSED_EVENT, GetCurrentProcessId());
    if (win::Handle ev{OpenEventW(EVENT_MODIFY_STATE, FALSE, name)})
        SetEvent(ev.get());
}

// Closing the window ends the mod; the loader stays in the game, and starting CDSTrainer.exe again loads the mod anew.
static void OnClose(HWND h) {
    g_lineup.jobs.clear();
    if (g_photo.shooting) {  // the vehicle returns from the studio first, see OnTimer()
        g_photo.closeAfter = true;
        Finish(L"Cancelled");
        return;
    }
    Log("Window closed");
    TellClosed();
    Shutdown(h);
}

static void StorePosition(HWND h) {
    RECT r;
    if (!IsIconic(h) && !IsZoomed(h) && GetWindowRect(h, &r)) {
        IniSet(L"WindowX", std::to_wstring(r.left));
        IniSet(L"WindowY", std::to_wstring(r.top));
        IniSet(L"WindowW", std::to_wstring(r.right - r.left));
        IniSet(L"WindowH", std::to_wstring(r.bottom - r.top));
    }
}

// The window in the game continues where the waiting one stopped: time and whether it was minimized
static void StoreHandover(HWND h) {
    IniSet(L"Handover", std::to_wstring(GetTickCount()) + (IsIconic(h) ? L",1" : L",0"));
}

// Shows the window. After a handover it does not cover the game, which is just starting.
static void ShowFirst(HWND h) {
    DWORD at = 0;
    int minimized = 0;
    bool handover = HasGame() && swscanf(IniStr(L"Handover").c_str(), L"%lu,%d", &at, &minimized) == 2 &&
                    GetTickCount() - at < 60000;
    if (HasGame())
        WritePrivateProfileStringW(L"Settings", L"Handover", nullptr, g_app.iniPath);
    if (!handover) {
        ShowWindow(h, SW_SHOW);
        SetForegroundWindow(h);
        return;
    }
    if (minimized) {
        ShowWindow(h, SW_SHOWMINNOACTIVE);
        return;
    }
    HWND front = GetForegroundWindow();
    SetWindowPos(h, front == g_app.loader->gameWnd ? front : HWND_TOP, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static void OnDestroy(HWND h) {
    for (int t : {TM_STEP, TM_AFTER, TM_POLL, TM_APPS, TM_NEXT})
        KillTimer(h, t);
    PostQuitMessage(0);
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_CREATE:
        OnCreate(h);
        return 0;
    case WM_SIZE:
        Layout();
        return 0;
    case WM_GETMINMAXINFO:
        OnMinMaxInfo(h, (MINMAXINFO*)lp);
        return 0;
    case WM_DRAWITEM:
        OnDrawItem((DRAWITEMSTRUCT*)lp);
        return TRUE;
    case WM_TIMER:
        OnTimer(h, wp);
        return 0;
    case WM_NOTIFY:
        if (auto result = OnNotify((NMHDR*)lp))
            return *result;
        break;
    case WM_COMMAND:
        if (OnCommand(LOWORD(wp), HIWORD(wp), (HWND)lp)) {
            RedrawHeads();
            if (!g_first)
                ShowActivity();
        }
        return 0;
    case WM_CLOSE:
        OnClose(h);
        return 0;
    case WM_TRAINER_STOP:
        if (!HasGame())
            StoreHandover(h);
        Shutdown(h);
        return 0;
    case WM_EXITSIZEMOVE:  // the window was moved or resized
        StorePosition(h);
        return 0;
    case WM_DESTROY:
        OnDestroy(h);
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

DWORD WINAPI UiThread(LPVOID ready) {
    wchar_t self[MAX_PATH] = L"";
    GetModuleFileNameW(g_app.instance, self, MAX_PATH);
    ACTCTXW ac{};
    ac.cbSize = sizeof(ac);
    ac.dwFlags = ACTCTX_FLAG_HMODULE_VALID | ACTCTX_FLAG_RESOURCE_NAME_VALID;
    ac.hModule = g_app.instance;
    ac.lpSource = self;
    ac.lpResourceName = MAKEINTRESOURCEW(2);
    HANDLE actx = CreateActCtxW(&ac);
    ULONG_PTR cookie = 0;
    if (actx != INVALID_HANDLE_VALUE)
        ActivateActCtx(actx, &cookie);
    else
        Log("modern look not available (%lu)", GetLastError());
    HMODULE cc = LoadLibraryW(L"comctl32.dll"), ux = LoadLibraryW(L"uxtheme.dll");
    auto icc = (BOOL(WINAPI*)(const INITCOMMONCONTROLSEX*))GetProcAddress(cc, "InitCommonControlsEx");
    g_comctl.setSubclass = (decltype(g_comctl.setSubclass))GetProcAddress(cc, "SetWindowSubclass");
    g_comctl.removeSubclass = (decltype(g_comctl.removeSubclass))GetProcAddress(cc, "RemoveWindowSubclass");
    g_comctl.defSubclassProc = (decltype(g_comctl.defSubclassProc))GetProcAddress(cc, "DefSubclassProc");
    if (ux)
        g_comctl.setTheme = (decltype(g_comctl.setTheme))GetProcAddress(ux, "SetWindowTheme");
    INITCOMMONCONTROLSEX ic{sizeof(ic), ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
    if (icc)
        icc(&ic);
    g_theme.dpi = GetDeviceCaps(win::WindowDc(nullptr).get(), LOGPIXELSY);
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    g_theme.font = CreateFontIndirectW(&lf);
    lf.lfWeight = FW_SEMIBOLD;
    g_theme.fontBold = CreateFontIndirectW(&lf);
    lf.lfHeight = lf.lfHeight * 5 / 4;
    g_theme.fontSection = CreateFontIndirectW(&lf);
    lf.lfHeight = ncm.lfMessageFont.lfHeight * 2;
    g_theme.fontTitle = CreateFontIndirectW(&lf);
    g_theme.background = CreateSolidBrush(C_BG);
    g_theme.card = CreateSolidBrush(C_CARD);
    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = g_app.instance;
    wc.lpszClassName = L"CDSTrainerWnd";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = g_theme.background;
    RegisterClassW(&wc);
    WNDCLASSW pc{};
    pc.lpfnWndProc = PanelProc;
    pc.hInstance = g_app.instance;
    pc.lpszClassName = L"CDSTrainerPanel";
    pc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&pc);
    DWORD st = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    int cw = std::max(IniInt(L"WindowW", S(1480)), S(880)), ch = std::max(IniInt(L"WindowH", S(1000)), S(520));
    if (!IniStr(L"WindowX").empty()) {  // last position, unless that screen is gone
        int x = IniInt(L"WindowX", 80), y = IniInt(L"WindowY", 80);
        RECT bar{x, y, x + cw, y + 40};
        if (MonitorFromRect(&bar, MONITOR_DEFAULTTONULL)) {
            g_app.loader->winX = x;
            g_app.loader->winY = y;
        }
    }
    {  // never larger than the screen, and the whole window on it
        RECT at{g_app.loader->winX, g_app.loader->winY, g_app.loader->winX + cw, g_app.loader->winY + ch};
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(MonitorFromRect(&at, MONITOR_DEFAULTTONEAREST), &mi)) {
            RECT& w = mi.rcWork;
            cw = std::min(cw, (int)(w.right - w.left));
            ch = std::min(ch, (int)(w.bottom - w.top));
            g_app.loader->winX = std::max((int)w.left, std::min((int)g_app.loader->winX, (int)w.right - cw));
            g_app.loader->winY = std::max((int)w.top, std::min((int)g_app.loader->winY, (int)w.bottom - ch));
        }
    }
    HWND w = CreateWindowExW(0, L"CDSTrainerWnd", L"Car Dealer Simulator Trainer", st, g_app.loader->winX,
                             g_app.loader->winY, cw, ch, nullptr, nullptr, g_app.instance, nullptr);
    ShowFirst(w);
    SetEvent((HANDLE)ready);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0)
        if (m.message == WM_KEYDOWN && m.wParam == L'F' && GetKeyState(VK_CONTROL) < 0) {
            SetFocus(g_listControls.search);
            SendMessageW(g_listControls.search, EM_SETSEL, 0, -1);
        } else if (!IsDialogMessageW(w, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    UnregisterClassW(L"CDSTrainerWnd", g_app.instance);
    UnregisterClassW(L"CDSTrainerPanel", g_app.instance);
    for (HGDIOBJ o : {(HGDIOBJ)g_theme.font, (HGDIOBJ)g_theme.fontBold, (HGDIOBJ)g_theme.fontSection,
                      (HGDIOBJ)g_theme.fontTitle, (HGDIOBJ)g_theme.background, (HGDIOBJ)g_theme.card})
        DeleteObject(o);
    if (actx != INVALID_HANDLE_VALUE) {
        DeactivateActCtx(0, cookie);
        ReleaseActCtx(actx);
    }
    return 0;
}
