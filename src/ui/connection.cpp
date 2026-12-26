#include "ui/connection.h"

#include <windows.h>

#include <optional>
#include <string>

#include "core/app.h"
#include "core/job_state.h"
#include "core/polling.h"
#include "game/snapshot.h"
#include "game/world.h"
#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/items.h"
#include "ui/language.h"
#include "ui/status.h"
#include "ui/trading.h"
#include "ui/vehicle_table.h"

static const DWORD SETTLE_MS = 5000;  // the game restores the vehicles first
static const DWORD ERROR_MS = 30000;  // errors while the game starts are normal

static Link g_link = Link::NO_SAVE;
static std::string g_error;     // why no save was found
static DWORD g_errorSince;      // 0 = no error
static DWORD g_loadedSince;     // 0 = no save loaded
static std::wstring g_waiting;  // the last status text

bool HasGame() {
    return g_app.loader->RunOnMain != nullptr;
}

bool Ready() {
    return g_link == Link::READY;
}

static void Enable(int id, bool on) {
    HWND h = GetDlgItem(g_window.content, id);
    if (h && !!IsWindowEnabled(h) != on)
        EnableWindow(h, on);
}

// Nothing of the last save stays in the window.
static void ForgetSave() {
    g_lineup.jobs.clear();
    g_current.sitting = false;
    g_table.snapshot = {};
    Fill({});
    ShowCurrent();
    g_trading.balance = -1;
    ShowBalance();
    for (auto& d : g_trading.deals)
        d = {};
    ShowDeals();
    CloseCell(false);
    g_items.list = {};
    FillItems();
}

void SetLink(Link link) {
    if (g_link == Link::READY && link != Link::READY)
        ForgetSave();
    g_link = link;
    g_loadedSince = 0;
    if (link == Link::READY) {
        g_errorSince = 0;
        g_waiting.clear();
    }
    for (int id : {ID_SEL, ID_TELEPORT, ID_PAINT, ID_SALE, ID_EDITAD, ID_OFFSALE, ID_LOADAD, ID_SPAWN, ID_SETMONEY,
                   ID_ITEMADD, ID_WORN})
        Enable(id, link == Link::READY);
    for (int i = 0; i < 3 * game::DEALS; i++)
        Enable(ID_DEAL + i, link == Link::READY);
    EnableWindow(g_listControls.tickAll, link == Link::READY);
    if (link == Link::NO_GAME)
        for (int id : {ID_DIAG, ID_RELOAD})
            Enable(id, false);
}

static std::wstring WaitingText() {
    if (!HasGame())
        return T(L"Waiting for Car Dealer Simulator. Start the game and the trainer connects by itself.");
    if (g_loadedSince)
        return T(L"Reading vehicles \u2026");
    if (g_errorSince && GetTickCount() - g_errorSince > ERROR_MS)
        return T(game::W(g_error));
    return T(L"Connected to the game. Load your save and the trainer continues by itself.");
}

void ShowWaiting() {
    g_waiting = WaitingText();
    Status(g_waiting);
}

std::optional<bool> SaveIsLoaded() {
    bool loaded = false;
    std::string err;
    if (!RunOnMain([&] { loaded = game::SaveLoaded(err); }, 500))
        return std::nullopt;  // the game is loading
    if (loaded || err == game::NO_SAVE_LOADED)
        g_errorSince = 0;
    else if (!g_errorSince || err != g_error) {
        g_error = err;
        g_errorSince = GetTickCount() | 1;
        Log("%s", err.c_str());
    }
    return loaded;
}

void WaitForSave() {
    static DWORD next;
    DWORD now = GetTickCount();
    if (!HasGame() || (int)(now - next) < 0)
        return;
    next = now + 3000;
    bool loaded = SaveIsLoaded().value_or(false);
    if (loaded && g_loadedSince && now - g_loadedSince >= SETTLE_MS) {
        ApplyLanguage();
        Refresh();
        return;
    }
    if (!loaded)
        g_loadedSince = 0;
    else if (!g_loadedSince)
        g_loadedSince = now | 1;
    if (loaded)
        next = now + 1000;
    if (WaitingText() != g_waiting)
        ShowWaiting();
}
