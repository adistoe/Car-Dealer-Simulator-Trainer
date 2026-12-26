#include "ui/commands.h"

#include <windows.h>
#include <commctrl.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "core/app.h"
#include "core/job_state.h"
#include "core/jobs.h"
#include "core/polling.h"
#include "core/sale_queue.h"
#include "core/settings.h"
#include "game/contracts.h"
#include "game/diagnostics.h"
#include "game/extras.h"
#include "game/spawn.h"
#include "lang/lang.h"
#include "ui/activity.h"
#include "ui/connection.h"
#include "ui/controls.h"
#include "ui/drawing.h"
#include "ui/items.h"
#include "ui/language.h"
#include "ui/layout.h"
#include "ui/sale_options.h"
#include "ui/spawn_options.h"
#include "ui/status.h"
#include "ui/trading.h"
#include "ui/vehicle_table.h"
#include "ui/zone_lists.h"
#include "win/handles.h"

static int Selected(HWND combo) {
    return (int)SendMessageW(combo, CB_GETCURSEL, 0, 0);
}

static void StoreSelection(HWND combo, const wchar_t* key) {
    IniSet(key, std::to_wstring(Selected(combo)));
}

static void StoreText(HWND edit, const wchar_t* key) {
    wchar_t t[32] = L"";
    GetWindowTextW(edit, t, 32);
    IniSet(key, t);
}

static void StoreZone(HWND combo, const std::vector<int>& zones, const wchar_t* key) {
    int i = Selected(combo);
    if (i >= 0 && i < (int)zones.size())
        IniSet(key, std::to_wstring(zones[i]));
}

// ---- Title bar and status bar

// Switches every option off, so that the game behaves as without the mod. What was already changed in the save stays.
static void ResetAll() {
    int a = MessageBoxW(
        g_window.main,
        T(L"Switch off all options, so that the game runs as without the mod?\n\nVehicles that were already repaired, painted or moved, the balance and changed contracts stay as they are.")
            .c_str(),
        T(L"Reset all").c_str(), MB_OKCANCEL | MB_ICONQUESTION);
    if (a != IDOK)
        return;
    for (HWND h :
         {g_extraControls.odometer, g_extraControls.endlessFuel, g_extraControls.strongWash, g_extraControls.fullSpeed,
          g_dealControls.hold, g_extraControls.tablet, g_extraControls.trucks, g_extraControls.safes,
          g_extraControls.lockpicks, g_extraControls.unlock, g_tradeControls.sellSite, g_tradeControls.sellOnline,
          g_showroomControls.keepFull, g_editControls.photos, g_editControls.mileage})
        SendMessageW(h, BM_SETCHECK, BST_UNCHECKED, 0);
    for (HWND h :
         {g_editControls.wash, g_editControls.body, g_editControls.repair, g_editControls.plates, g_editControls.fuel})
        SendMessageW(h, BM_SETCHECK, BST_CHECKED, 0);
    for (HWND h : {g_extraControls.reputation, g_extraControls.speed, g_extraControls.jump, g_extraControls.customers,
                   g_extraControls.trips})
        SetWindowTextW(h, L"1");
    for (int& t : g_trading.times)
        t = 1;
    g_poll.typedAt = 0;
    SendMessageW(g_tradeControls.talk, CB_SETCURSEL, 0, 0);
    IniSet(L"Negotiation", L"0");
    SendMessageW(g_editControls.parts, CB_SETCURSEL, 0, 0);
    IniSet(L"Parts", L"0");
    if (!g_saleQueue.places.empty())
        SetPaused(true);
    SaveSettings();
    bool ok = !HasGame() || RunOnMain([] { game::ExtrasOff(); });
    Log("All options reset%s", ok ? "" : " (game not responding)");
    Status(T(ok ? L"All options are off. The game runs as without the mod."
                : L"All options are off. The game is not responding right now and takes this over later."));
}

static void RunDiagnostics() {
    std::wstring p = std::wstring(g_app.loader->dir) + L"CDSTrainer-Diagnostics.txt";
    win::File f(_wfopen(p.c_str(), L"w"));
    if (!f) {
        Status(T(L"The diagnostics file cannot be written."));
        return;
    }
    fprintf(f.get(), "Car Dealer Simulator Trainer %ls\n", VERSION);
    bool ok = RunOnMain([&] { game::Diagnose(f.get()); }, 30000);
    f.reset();
    Status(T(ok ? L"Diagnostics saved: CDSTrainer-Diagnostics.txt (in the trainer folder)"
                : L"The game is not responding right now (loading?). Try again in a moment."));
}

static void OnReload() {
    Status(T(L"Reloading mod \u2026"));
    g_app.loader->RequestReload();
}

static void OnLanguage() {
    int s = Selected(g_window.language);
    IniSet(L"Language", s > 0 ? LANGS[s - 1].code : L"auto");
    ApplyLanguage();
    Refresh();
}

static void OnCancelJob() {
    if (!g_run.busy)
        return;
    if (g_sale.automatic)
        SetPaused(true);  // otherwise the queue would start again at once
    Finish(L"Cancelled");
}

static void OnSection(int k) {
    CloseCell(false);
    g_layout.open[k] = !g_layout.open[k];
    IniSet((L"Open" + std::to_wstring(k)).c_str(), std::to_wstring(g_layout.open[k]));
    Layout();
}

static void OnEnter() {
    if (GetFocus() == g_listControls.limit && Ready())
        TickWorn();
    else if (GetFocus() == g_tradeControls.money && Ready())
        ChangeBalance();
}

static void OnEscape() {
    if (GetFocus() == g_listControls.search)
        SetWindowTextW(g_listControls.search, L"");
}

static bool WindowCommand(int id, int event) {
    if (id >= ID_SECTION && id < ID_SECTION + 8) {
        OnSection(id - ID_SECTION);
        return true;
    }
    switch (id) {
    case ID_RESET:
        ResetAll();
        return true;
    case ID_DIAG:
        RunDiagnostics();
        return true;
    case ID_RELOAD:
        OnReload();
        return true;
    case ID_LANG:
        if (event == CBN_SELCHANGE)
            OnLanguage();
        return true;
    case ID_CANCEL_JOB:
        OnCancelJob();
        return true;
    case IDOK:
        OnEnter();
        return true;
    case IDCANCEL:
        OnEscape();
        return true;
    }
    return false;
}

// ---- Vehicle table

static void OnClearSearch() {
    SendMessageW(g_listControls.filter, CB_SETCURSEL, 0, 0);
    SetWindowTextW(g_listControls.search, L"");
    Fill(Checked());
    SetFocus(g_listControls.search);
}

static bool TableCommand(int id, int event) {
    switch (id) {
    case ID_WORN:
        TickWorn();
        return true;
    case ID_FILTER:
        if (event == CBN_SELCHANGE)
            Fill(Checked());
        return true;
    case ID_SEARCH:
        if (event == EN_CHANGE)
            Fill(Checked());
        return true;
    case ID_CLEAR:
        OnClearSearch();
        return true;
    case ID_TICKALL:
        TickAll(SendMessageW(g_listControls.tickAll, BM_GETCHECK, 0, 0) != BST_CHECKED);
        return true;
    }
    return false;
}

// ---- Edit vehicles

static void OnScope(int scope) {
    g_layout.scope = scope;
    IniSet(L"Scope", std::to_wstring(scope));
}

static bool EditCommand(int id, int event) {
    if (id >= ID_SCOPE && id < ID_SCOPE + 3) {
        OnScope(id - ID_SCOPE);
        return true;
    }
    switch (id) {
    case ID_SEL:
        StartRepair();
        return true;
    case ID_TELEPORT:
        StartTeleport();
        return true;
    case ID_PAINT:
        StartPaint();
        return true;
    case ID_CHECK:
        SaveSettings();
        return true;
    case ID_PARTS:
        if (event == CBN_SELCHANGE)
            StoreSelection(g_editControls.parts, L"Parts");
        return true;
    case ID_ZONE:
        if (event == CBN_SELCHANGE)
            StoreZone(g_editControls.zone, g_zones.teleport, L"TeleportTarget");
        return true;
    case ID_COLOR:
        if (event == CBN_SELCHANGE)
            StoreSelection(g_editControls.color, L"Color");
        return true;
    }
    return false;
}

// ---- Trading, balance and contracts

static void OnHaggle() {
    SaveSettings();
    ShowSellHint();
}

static bool TradeCommand(int id, int event) {
    if (id >= ID_DEAL && id < ID_DEAL + 3 * game::DEALS) {
        static const int CHANGE[3] = {-1, 1, 0};  // one day less, one day more, new
        int k = id - ID_DEAL;
        ChangeDeal(k / 3, CHANGE[k % 3]);
        return true;
    }
    switch (id) {
    case ID_TALK:
        if (event == CBN_SELCHANGE)
            StoreSelection(g_tradeControls.talk, L"Negotiation");
        return true;
    case ID_HAGGLE:
        if (event == CBN_SELCHANGE)
            OnHaggle();
        return true;
    case ID_SELLMIN:
        if (event == EN_CHANGE)
            g_poll.typedAt = GetTickCount();
        return true;
    case ID_MONEY:
        if (event == EN_KILLFOCUS)
            StoreText(g_tradeControls.money, L"Amount");
        return true;
    case ID_SETMONEY:
        ChangeBalance();
        return true;
    case ID_HOLD:
        SaveSettings();
        return true;
    }
    return false;
}

// ---- Put up for sale. ID_AUTO and ID_SALEOPT are also used by the options for selling.

// Moving an open list would disturb it: the window is arranged once it is closed.
static void OnPriceRange(int event) {
    if (event == CBN_SELCHANGE)
        StoreSelection(g_adControls.range, L"SaleRange");
    if (event == CBN_CLOSEUP || (event == CBN_SELCHANGE && !SendMessageW(g_adControls.range, CB_GETDROPPEDSTATE, 0, 0)))
        Layout();
}

static void OnAutomatic() {
    SaveSettings();
    RedrawHeads();
}

static bool SaleCommand(int id, int event) {
    switch (id) {
    case ID_SALE:
        StartSale(SALE_NEW);
        return true;
    case ID_EDITAD:
        StartSale(SALE_EDIT);
        return true;
    case ID_OFFSALE:
        StartSale(SALE_REMOVE);
        return true;
    case ID_LOADAD:
        LoadAd();
        return true;
    case ID_RANGE:
        OnPriceRange(event);
        return true;
    case ID_PRICE:
        if (event == EN_KILLFOCUS)
            StoreText(g_adControls.price, L"SalePrice");
        return true;
    case ID_SALEOPT:
        SaveSettings();
        return true;
    case ID_AUTO:
        OnAutomatic();
        return true;
    case ID_SHOWMODEL:
        if (event == CBN_DROPDOWN)
            FillShowModels();
        else if (event == CBN_SELCHANGE)
            ShowChanged();
        return true;
    case ID_SHOWBY:
    case ID_SHOWCOLOR:
        if (event == CBN_SELCHANGE)
            ShowChanged();
        return true;
    }
    return false;
}

// ---- Spawn a vehicle

static void OnModel(bool brandChanged) {
    if (brandChanged)
        FillModels(-1);
    if (int m = SpawnModel(); m >= 0)
        IniSet(L"SpawnModel", game::MODELS[m].name);
    Redraw(g_window.sections[5]);
}

static bool SpawnCommand(int id, int event) {
    switch (id) {
    case ID_SPAWN:
        StartSpawn();
        return true;
    case ID_BRAND:
    case ID_MODEL:
        if (event == CBN_SELCHANGE)
            OnModel(id == ID_BRAND);
        return true;
    case ID_NEWCOLOR:
        if (event == CBN_SELCHANGE)
            StoreSelection(g_spawnControls.color, L"SpawnColor");
        return true;
    case ID_NEWZONE:
        if (event == CBN_SELCHANGE)
            StoreZone(g_spawnControls.zone, g_zones.spawn, L"SpawnTarget");
        return true;
    }
    return false;
}

// ---- Player and extras

static void OnTimesTyped(HWND edit, int event) {
    g_poll.typedAt = GetTickCount();
    if (event != EN_KILLFOCUS)
        return;
    wchar_t t[8] = L"";
    GetWindowTextW(edit, t, 8);
    std::wstring v = std::to_wstring(Times(edit));  // an empty field or 0 becomes 1
    if (v != t)
        SetWindowTextW(edit, v.c_str());
    SaveSettings();
}

static void OnTimesStep(int k, int change) {
    HWND edit = GetDlgItem(g_window.content, ID_TIMES + k);
    SetWindowTextW(edit, std::to_wstring(std::min(std::max(Times(edit) + change, 1), 99)).c_str());
    SaveSettings();
    g_trading.times[k] = Times(edit);
}

static bool ExtraCommand(int id, int event, HWND control) {
    if (id >= ID_TIMES && id < ID_TIMES + 5) {
        OnTimesTyped(control, event);
        return true;
    }
    if (id >= ID_STEP && id < ID_STEP + 10) {
        int k = id - ID_STEP;
        OnTimesStep(k / 2, k % 2 ? 1 : -1);
        return true;
    }
    switch (id) {
    case ID_ODO:
        SaveSettings();
        return true;
    case ID_EXTRA:
        if (event == BN_CLICKED || event == CBN_SELCHANGE)
            SaveSettings();
        return true;
    }
    return false;
}

// ---- Inventory and storage

static bool ItemCommand(int id, int event) {
    switch (id) {
    case ID_WHERE:
    case ID_WHERE + 1:
        ChooseWhere(id - ID_WHERE);
        return true;
    case ID_ITEMSEARCH:
        if (event == EN_CHANGE)
            FillItems();
        return true;
    case ID_NEWKIND:
        if (event == CBN_SELCHANGE)
            FillNewItems();
        return true;
    case ID_ITEMADD:
        AddItem();
        return true;
    }
    return false;
}

// ---- Activity and sale queue

static void OnPauseQueue() {
    SetPaused(!g_saleQueue.paused);
    Status(T(g_saleQueue.paused ? L"The sale queue is paused." : L"The sale queue continues."));
}

static bool QueueCommand(int id) {
    switch (id) {
    case ID_QDROP:
        DropWaiting();
        return true;
    case ID_QFIRST:
        FirstWaiting();
        return true;
    case ID_QPAUSE:
        OnPauseQueue();
        return true;
    }
    return false;
}

static bool StartsJob(int id) {
    for (int k : {ID_SEL, ID_SALE, ID_EDITAD, ID_OFFSALE, ID_TELEPORT, ID_PAINT, ID_SPAWN})
        if (id == k)
            return true;
    return false;
}

bool OnCommand(int id, int event, HWND control) {
    if (event == BN_DOUBLECLICKED && StartsJob(id))
        return false;  // a double click starts only one job
    WindowCommand(id, event) || TableCommand(id, event) || EditCommand(id, event) || TradeCommand(id, event) ||
        SaleCommand(id, event) || SpawnCommand(id, event) || ExtraCommand(id, event, control) ||
        ItemCommand(id, event) || QueueCommand(id);
    return true;
}
