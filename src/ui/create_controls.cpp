#include "ui/create_controls.h"

#include <windows.h>
#include <commctrl.h>

#include <algorithm>
#include <cwchar>
#include <string>
#include <vector>

#include "core/app.h"
#include "core/settings.h"
#include "game/contracts.h"
#include "game/spawn.h"
#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/drawing.h"
#include "ui/items.h"
#include "ui/layout.h"
#include "ui/spawn_options.h"
#include "ui/theme.h"
#include "ui/trading.h"
#include "ui/vehicle_table.h"

static void CreateTitleBar() {
    g_window.title = Ctl(L"STATIC", L"Car Dealer Simulator Trainer", SS_LEFT | SS_NOPREFIX, 0);
    SendMessageW(g_window.title, WM_SETFONT, (WPARAM)g_theme.fontTitle, TRUE);
    g_controlGroups.onBackground.insert(g_window.title);
    g_window.version = Ctl(L"STATIC", VERSION, SS_LEFT | SS_NOPREFIX, 0);
    g_controlGroups.onBackground.insert(g_window.version);
    g_controlGroups.muted.insert(g_window.version);
    g_window.languageLabel = TCtl(L"STATIC", L"Language:", SS_RIGHT, 0);
    g_controlGroups.onBackground.insert(g_window.languageLabel);
    g_window.language = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_LANG);
    g_controlGroups.onBackground.insert(TCtl(L"BUTTON", L"Reset all", BS_OWNERDRAW | WS_TABSTOP, ID_RESET));
    g_controlGroups.onBackground.insert(TCtl(L"BUTTON", L"Diagnostics", BS_OWNERDRAW | WS_TABSTOP, ID_DIAG));
    g_controlGroups.onBackground.insert(TCtl(L"BUTTON", L"Reload", BS_OWNERDRAW | WS_TABSTOP, ID_RELOAD));
}

static const int WIDTHS[COLUMNS] = {170, 56, 82, 86, 98, 62, 58, 74, 66, 52, 74, 62, 56, 52, 62, 66, 84, 52, 176, 196};

// The widths of the last time, empty if there are none
static std::vector<int> SavedWidths() {
    std::vector<int> saved;
    std::wstring s = IniStr(L"ColumnWidths") + L",";
    size_t a = 0, b;
    while ((b = s.find(L',', a)) != s.npos) {
        if (b > a)
            saved.push_back(_wtoi(s.substr(a, b - a).c_str()));
        a = b + 1;
    }
    if (saved.size() == 18)
        saved.insert(saved.begin() + 16, S(WIDTHS[17]));  // widths stored by 0.16.0, without the photos
    if (saved.size() == 19)
        saved.insert(saved.begin() + 1, S(WIDTHS[1]));  // ... and up to 0.25.0, without the safes
    return saved;
}

static void AddColumns() {
    std::vector<int> saved = SavedWidths();
    for (int i = 0; i < COLUMNS; i++) {
        int w = saved.size() == (size_t)COLUMNS && saved[i] >= 20 && saved[i] < 2000 ? saved[i] : S(WIDTHS[i]);
        LVCOLUMNW c{};
        c.mask = LVCF_WIDTH | LVCF_TEXT;
        c.pszText = (wchar_t*)L" ";
        c.cx = w;
        ListView_InsertColumn(g_listControls.table, i, &c);
    }
}

// The box in the header that ticks all vehicles
static void CreateTickAll() {
    HWND head = ListView_GetHeader(g_listControls.table);
    SetWindowLongPtrW(head, GWL_STYLE, GetWindowLongPtrW(head, GWL_STYLE) | WS_CLIPCHILDREN);
    RECT hr;
    GetClientRect(head, &hr);
    g_listControls.tickAll = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_3STATE, S(6),
                                             std::max(0, (int)(hr.bottom - S(13)) / 2), S(13), S(13), head,
                                             (HMENU)(INT_PTR)ID_TICKALL, g_app.instance, nullptr);
    g_comctl.setSubclass(head, HeaderProc, 1, 0);
}

static void CreateVehicleTable() {
    g_listControls.title = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0);
    g_controlGroups.translated.push_back({g_listControls.title, L"Vehicles"});
    SendMessageW(g_listControls.title, WM_SETFONT, (WPARAM)g_theme.fontSection, TRUE);
    g_listControls.count = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0);
    g_controlGroups.muted.insert(g_listControls.count);
    g_listControls.search = Ctl(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, ID_SEARCH, -1, WS_EX_CLIENTEDGE);
    SendMessageW(g_listControls.search, EM_SETLIMITTEXT, 60, 0);
    Ctl(L"BUTTON", L"\u00D7", BS_OWNERDRAW | WS_TABSTOP, ID_CLEAR);
    g_listControls.filter = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_FILTER);
    TCtl(L"BUTTON", L"Tick unrepaired", BS_OWNERDRAW | WS_TABSTOP, ID_WORN);
    g_listControls.limitLabel = TCtl(L"STATIC", L"below", SS_RIGHT, 0);
    g_listControls.limitUnit = Ctl(L"STATIC", L"%", SS_LEFT, 0);
    g_listControls.limit =
        Ctl(L"EDIT", std::to_wstring(std::min(std::max(IniInt(L"ConditionLimit", 100), 1), 100)).c_str(),
            ES_NUMBER | ES_CENTER | WS_TABSTOP, ID_LIMIT, -1, WS_EX_CLIENTEDGE);
    SendMessageW(g_listControls.limit, EM_SETLIMITTEXT, 3, 0);
    g_listControls.table = Ctl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL | WS_TABSTOP, ID_LIST);
    g_comctl.setSubclass(g_listControls.table, ListProc, 3, 0);
    g_listControls.legend = Ctl(L"STATIC", L"", SS_OWNERDRAW, 0);
    g_listControls.spaces = Ctl(L"STATIC", L"", SS_OWNERDRAW, 0);
    if (g_comctl.setTheme)
        g_comctl.setTheme(g_listControls.table, L"Explorer", nullptr);
    ListView_SetExtendedListViewStyle(g_listControls.table, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT |
                                                                LVS_EX_DOUBLEBUFFER | LVS_EX_HEADERDRAGDROP);
    AddColumns();
    CreateTickAll();
}

static void CreateSectionHeads() {
    for (int k = 0; k < 8; k++)
        g_window.sections[k] = Ctl(L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, ID_SECTION + k);
}

// Section 0: edit vehicles
static void CreateEditControls() {
    g_editControls.scopeLabel = TCtl(L"STATIC", L"Apply to:", SS_LEFT, 0, 0);
    for (int i = 0; i < 3; i++)
        g_editControls.scope[i] = Ctl(L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, ID_SCOPE + i, 0);
    g_editControls.repairTitle = Head(L"Care and repair", 0);
    g_editControls.teleportTitle = Head(L"Teleport", 0);
    g_editControls.paintTitle = Head(L"Change color", 0);
    g_editControls.wash = TCtl(L"BUTTON", L"Wash and polish", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    g_editControls.repair =
        TCtl(L"BUTTON", L"Repair (parts, exhaust, fluids, tires)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    g_editControls.body = TCtl(L"BUTTON", L"Bodywork and rust", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    g_editControls.fuel = TCtl(L"BUTTON", L"Fill the tank", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    g_editControls.plates = TCtl(L"BUTTON", L"Replace license plates", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    g_editControls.mileage = TCtl(L"BUTTON", L"Set mileage to 0", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    g_editControls.partsLabel = TCtl(L"STATIC", L"Parts:", SS_LEFT, 0, 0);
    g_editControls.parts = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_PARTS, 0);
    g_editControls.photos = TCtl(L"BUTTON", L"Take photos", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    Pill(L"Repair now", ID_SEL, 0);
    g_editControls.zoneLabel = Muted(L"Destination:", 0);
    g_editControls.zone = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_ZONE, 0);
    Pill(L"Teleport now", ID_TELEPORT, 0);
    g_editControls.colorLabel = Muted(L"New color:", 0);
    g_editControls.color = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_COLOR, 0);
    g_editControls.colorNote = Muted(L"Not for tuned vehicles. Special colors need a condition of 95 %.", 0);
    Pill(L"Paint now", ID_PAINT, 0);
}

// Section 1: trading and balance
static void CreateTradeControls() {
    g_tradeControls.talkLabel = TCtl(L"STATIC", L"Negotiations:", SS_LEFT, 0, 1);
    g_tradeControls.talk = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_TALK, 1);
    g_tradeControls.buying = TCtl(L"BUTTON", L"Buying", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 1);
    g_tradeControls.selling = TCtl(L"BUTTON", L"Selling", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 1);
    g_tradeControls.talkHint =
        Muted(L"Also applies online. The customer agrees within the chosen range.", 1, SS_LEFT | SS_ENDELLIPSIS);
    g_tradeControls.sellSite =
        TCtl(L"BUTTON", L"Sell to customers on site automatically", BS_AUTOCHECKBOX | WS_TABSTOP, ID_AUTO, 1);
    g_tradeControls.sellOnline =
        TCtl(L"BUTTON", L"Sell to online customers automatically", BS_AUTOCHECKBOX | WS_TABSTOP, ID_AUTO, 1);
    g_tradeControls.haggleLabel = TCtl(L"STATIC", L"Haggling:", SS_LEFT, 0, 1);
    g_tradeControls.haggle = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_HAGGLE, 1);
    g_tradeControls.minimumLabel = TCtl(L"STATIC", L"Sell from", SS_LEFT, 0, 1);
    g_tradeControls.minimumUnit = TCtl(L"STATIC", L"% of the value", SS_LEFT | SS_NOPREFIX, 0, 1);
    g_trading.sellMinimum = std::min(std::max(IniInt(L"SellMinimum", 90), 1), 300);
    g_tradeControls.minimum = Ctl(L"EDIT", std::to_wstring(g_trading.sellMinimum).c_str(),
                                  ES_NUMBER | ES_CENTER | WS_TABSTOP, ID_SELLMIN, 1, WS_EX_CLIENTEDGE);
    SendMessageW(g_tradeControls.minimum, EM_SETLIMITTEXT, 3, 0);
    g_tradeControls.sellHint = Muted(
        L"Customers who pay less are turned down. Locked vehicles are not sold; leasing requests are left to you.", 1,
        SS_LEFT | SS_ENDELLIPSIS);
    g_tradeControls.balance = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, 1);
    g_tradeControls.money =
        Ctl(L"EDIT", L"", ES_NUMBER | ES_RIGHT | ES_AUTOHSCROLL | WS_TABSTOP, ID_MONEY, 1, WS_EX_CLIENTEDGE);
    SendMessageW(g_tradeControls.money, EM_SETLIMITTEXT, 9, 0);
    SetWindowTextW(g_tradeControls.money, IniStr(L"Amount").c_str());
    TCtl(L"BUTTON", L"Set balance", BS_OWNERDRAW | WS_TABSTOP, ID_SETMONEY, 1);
}

// Section 2: contracts and offers
static void CreateDealControls() {
    for (int k = 0; k < game::DEALS; k++) {
        g_dealControls.names[k] = TCtl(L"STATIC", DEAL_NAMES[k], SS_LEFT, 0, 2);
        g_dealControls.times[k] = Ctl(L"STATIC", L"\u2013", SS_LEFT | SS_NOPREFIX, 0, 2);
        TCtl(L"BUTTON", L"\u22121 day", BS_OWNERDRAW | WS_TABSTOP, ID_DEAL + 3 * k, 2);
        TCtl(L"BUTTON", L"+1 day", BS_OWNERDRAW | WS_TABSTOP, ID_DEAL + 3 * k + 1, 2);
        TCtl(L"BUTTON", L"New", BS_OWNERDRAW | WS_TABSTOP, ID_DEAL + 3 * k + 2, 2);
    }
    g_dealControls.hold =
        TCtl(L"BUTTON", L"Hold the time (open offers do not run out)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_HOLD, 2);
}

// The number fields with minus and plus
static void CreateTimesFields() {
    const struct {
        HWND* h;
        const wchar_t *text, *key;
    } lists[] = {{&g_extraControls.reputation, L"Reputation:", L"ReputationTimes"},
                 {&g_extraControls.speed, L"Walking speed:", L"WalkSpeedTimes"},
                 {&g_extraControls.jump, L"Jump height:", L"JumpHeightTimes"},
                 {&g_extraControls.customers, L"Customers:", L"CustomerTimes"},
                 {&g_extraControls.trips, L"Tow Transporter:", L"TransporterTimes"}};

    for (int i = 0; i < 5; i++) {
        g_extraControls.timesLabels[i] = TCtl(L"STATIC", lists[i].text, SS_LEFT, 0, 3);
        g_extraControls.timesSigns[i] = Ctl(L"STATIC", L"\u00D7", SS_LEFT, 0, 3);
        g_controlGroups.muted.insert(g_extraControls.timesSigns[i]);
        Ctl(L"BUTTON", L"\u2212", BS_OWNERDRAW | WS_TABSTOP, ID_STEP + i * 2, 3);
        *lists[i].h = Ctl(L"EDIT", L"", ES_NUMBER | ES_CENTER | WS_TABSTOP, ID_TIMES + i, 3, WS_EX_CLIENTEDGE);
        SendMessageW(*lists[i].h, EM_SETLIMITTEXT, 2, 0);
        Ctl(L"BUTTON", L"+", BS_OWNERDRAW | WS_TABSTOP, ID_STEP + i * 2 + 1, 3);
        SetWindowTextW(*lists[i].h, std::to_wstring(std::min(std::max(IniInt(lists[i].key, 1), 1), 99)).c_str());
    }
}

// Section 3: player and extras
static void CreateExtraControls() {
    g_extraControls.hint = Muted(L"If another mod has the same option, switch it off there.", 3);
    g_extraControls.trucks =
        TCtl(L"BUTTON", L"Load and unload delivery trucks at once", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    g_extraControls.tablet =
        TCtl(L"BUTTON", L"Computer and tablet both have all apps", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    g_extraControls.endlessFuel =
        TCtl(L"BUTTON", L"Endless fuel (vehicle you are driving)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    g_extraControls.strongWash =
        TCtl(L"BUTTON", L"Stronger washing, waxing and polishing", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    g_extraControls.fullSpeed =
        TCtl(L"BUTTON", L"Full speed at once (on foot)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    g_extraControls.odometer =
        TCtl(L"BUTTON", L"Unlimited odometer rollback (needle stays at zero)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_ODO, 3);
    g_extraControls.safes =
        TCtl(L"BUTTON", L"Take safes from vehicles into the inventory", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    g_extraControls.lockpicks = TCtl(L"BUTTON", L"Lockpicks do not break", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    g_extraControls.unlock =
        TCtl(L"BUTTON", L"Pick locks at once (safes and vehicles)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    CreateTimesFields();
}

static void CreateShowroomControls() {
    g_showroomControls.keepFull = TCtl(L"BUTTON", L"Keep the showroom full", BS_AUTOCHECKBOX | WS_TABSTOP, ID_AUTO, 4);
    g_showroomControls.labels[0] = TCtl(L"STATIC", L"Prefer:", SS_LEFT, 0, 4);
    g_showroomControls.labels[1] = TCtl(L"STATIC", L"Model:", SS_LEFT, 0, 4);
    g_showroomControls.labels[2] = TCtl(L"STATIC", L"Color:", SS_LEFT, 0, 4);
    g_showroomControls.order = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_SHOWBY, 4);
    g_showroomControls.model = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_SHOWMODEL, 4);
    g_showroomControls.color = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_SHOWCOLOR, 4);
}

// Section 4: put up for sale
static void CreateSaleControls() {
    g_adControls.hint = Muted(
        L"For the vehicles chosen under \u00ABApply to\u00BB, like the ad on the office computer. The price is the highest one within the color range.",
        4);
    g_adControls.rangeLabel = TCtl(L"STATIC", L"Price:", SS_LEFT, 0, 4);
    g_adControls.range = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_RANGE, 4);
    g_adControls.fixed = TCtl(L"BUTTON", L"Non-negotiable", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    g_adControls.leasing =
        TCtl(L"BUTTON", L"Allow leasing (from level 12)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    g_adControls.online =
        TCtl(L"BUTTON", L"Available for online sale (from level 10)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    g_adControls.warranty =
        TCtl(L"BUTTON", L"Offer warranty (not for new vehicles)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    g_adControls.park =
        TCtl(L"BUTTON", L"Move to the front parking if needed", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    g_adControls.photos =
        TCtl(L"BUTTON", L"Take photos if there are none", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    CreateShowroomControls();
    g_adControls.price =
        Ctl(L"EDIT", L"", ES_NUMBER | ES_RIGHT | ES_AUTOHSCROLL | WS_TABSTOP, ID_PRICE, 4, WS_EX_CLIENTEDGE);
    SendMessageW(g_adControls.price, EM_SETLIMITTEXT, 9, 0);
    SetWindowTextW(g_adControls.price, IniStr(L"SalePrice").c_str());
    Pill(L"Put up for sale", ID_SALE, 4);
    Pill(L"Change ad", ID_EDITAD, 4);
    Pill(L"Take off sale", ID_OFFSALE, 4);
    Pill(L"Load ad", ID_LOADAD, 4);
}

static void FillBrands() {
    std::wstring last = IniStr(L"SpawnModel");
    int select = 0;
    for (int i = 0; i < game::MODEL_COUNT; i++) {
        if (!i || wcscmp(game::MODELS[i].brand, game::MODELS[i - 1].brand) != 0)
            SendMessageW(g_spawnControls.brand, CB_ADDSTRING, 0, (LPARAM)game::MODELS[i].brand);
        if (last == game::MODELS[i].name)
            select = i;
    }
    SendMessageW(g_spawnControls.brand, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)game::MODELS[select].brand);
    FillModels(select);
}

// Section 5: spawn a vehicle
static void CreateSpawnControls() {
    g_spawnControls.hint = Muted(
        L"The new vehicle belongs to you: condition 100 %, full tank, 0 km. Free of charge; it counts towards the vehicle limit.",
        5, SS_LEFT | SS_ENDELLIPSIS);
    g_spawnControls.brandLabel = TCtl(L"STATIC", L"Brand:", SS_LEFT, 0, 5);
    g_spawnControls.modelLabel = TCtl(L"STATIC", L"Model:", SS_LEFT, 0, 5);
    g_spawnControls.colorLabel = TCtl(L"STATIC", L"Color:", SS_LEFT, 0, 5);
    g_spawnControls.zoneLabel = TCtl(L"STATIC", L"Destination:", SS_LEFT, 0, 5);
    for (auto& x :
         {std::make_pair(&g_spawnControls.brand, ID_BRAND), std::make_pair(&g_spawnControls.model, ID_MODEL),
          std::make_pair(&g_spawnControls.color, ID_NEWCOLOR), std::make_pair(&g_spawnControls.zone, ID_NEWZONE)})
        *x.first = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, x.second, 5);
    FillBrands();
    Pill(L"Spawn now", ID_SPAWN, 5);
}

static HWND ItemField(const wchar_t* text, int id, DWORD style, int most) {
    HWND h = Ctl(L"EDIT", text, style | ES_AUTOHSCROLL | WS_TABSTOP, id, 6, WS_EX_CLIENTEDGE);
    SendMessageW(h, EM_SETLIMITTEXT, most, 0);
    return h;
}

static void CreateItemTable() {
    g_itemControls.table =
        Ctl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP | WS_CLIPCHILDREN, ID_ITEMS, 6);
    g_comctl.setSubclass(g_itemControls.table, ItemsProc, 5, 0);
    if (g_comctl.setTheme)
        g_comctl.setTheme(g_itemControls.table, L"Explorer", nullptr);
    ListView_SetExtendedListViewStyle(g_itemControls.table, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    if (HMODULE cc = GetModuleHandleW(L"comctl32.dll"))
        if (auto make = (HIMAGELIST(WINAPI*)(int, int, UINT, int, int))GetProcAddress(cc, "ImageList_Create"))
            ListView_SetImageList(g_itemControls.table, make(1, S(28), ILC_COLOR, 1, 1),
                                  LVSIL_SMALL);  // sets the height of the rows; the list deletes it
    for (int i = 0; i < ITEM_COLUMNS; i++) {
        LVCOLUMNW c{};
        c.mask = LVCF_WIDTH | LVCF_TEXT | LVCF_FMT;
        c.fmt = i < COL_CONDITION ? LVCFMT_LEFT : i == COL_PRICE ? LVCFMT_RIGHT : LVCFMT_CENTER;
        c.pszText = (wchar_t*)L" ";
        c.cx = S(100);
        ListView_InsertColumn(g_itemControls.table, i, &c);
    }
}

static void CreateNewItemRow() {
    static const wchar_t* const words[4] = {L"New item:", L"Number:", L"Condition:", nullptr};
    for (int i = 0; i < 4; i++)
        g_itemControls.labels[i] =
            words[i] ? TCtl(L"STATIC", words[i], SS_LEFT, 0, 6) : Ctl(L"STATIC", L"%", SS_LEFT, 0, 6);
    g_itemControls.newKind = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_NEWKIND, 6);
    g_itemControls.newItem = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_NEWITEM, 6);
    g_itemControls.newNumber = ItemField(L"1", 0, ES_NUMBER | ES_CENTER, 3);
    g_itemControls.newCondition = ItemField(L"100", 0, ES_NUMBER | ES_CENTER, 3);
    Pill(L"Add", ID_ITEMADD, 6);
}

// Section 6: inventory and storage
static void CreateItemControls() {
    Pill(L"Inventory", ID_WHERE, 6);
    Pill(L"Storage", ID_WHERE + 1, 6);
    g_items.where = IniInt(L"ItemsIn", 0) == 1;
    g_itemControls.search = ItemField(L"", ID_ITEMSEARCH, 0, 60);
    g_itemControls.count = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, 6);
    g_controlGroups.muted.insert(g_itemControls.count);
    g_itemControls.hint = TCtl(
        L"STATIC",
        L"Click a condition or a number in the table to change it. Several rows: select them with Ctrl or Shift, then change one of them.",
        SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, 6);
    g_controlGroups.muted.insert(g_itemControls.hint);
    CreateItemTable();
    CreateNewItemRow();
}

// Section 7: activity and sale queue
static void CreateActivityControls() {
    g_activityControls.table =
        Ctl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER | WS_BORDER | WS_TABSTOP, ID_ACTS, 7);
    g_activityControls.log =
        Ctl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_NOSORTHEADER | WS_BORDER | WS_TABSTOP, ID_LOG, 7);
    for (HWND h : {g_activityControls.table, g_activityControls.log}) {
        if (g_comctl.setTheme)
            g_comctl.setTheme(h, L"Explorer", nullptr);
        ListView_SetExtendedListViewStyle(h, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_INFOTIP |
                                                 LVS_EX_LABELTIP);
    }
    for (int i = 0; i < 5; i++) {
        LVCOLUMNW c{};
        c.mask = LVCF_WIDTH | LVCF_TEXT;
        c.pszText = (wchar_t*)L" ";
        c.cx = S(58);
        ListView_InsertColumn(i < 3 ? g_activityControls.table : g_activityControls.log, i < 3 ? i : i - 3, &c);
    }
    Pill(L"Remove from the queue", ID_QDROP, 7);
    Pill(L"Put first", ID_QFIRST, 7);
    Pill(L"Pause queue", ID_QPAUSE, 7);
}

static void CreateStatusBar() {
    g_window.status = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, -1, 0, g_window.bar);
    g_window.progress = Ctl(PROGRESS_CLASSW, L"", 0, 0, -1, 0, g_window.bar);
    ShowWindow(g_window.progress, SW_HIDE);
    g_window.cancel = Ctl(L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, ID_CANCEL_JOB, -1, 0, g_window.bar);
    g_controlGroups.translated.push_back({g_window.cancel, L"Cancel"});
    ShowWindow(g_window.cancel, SW_HIDE);
}

static void LoadSortOrder() {
    std::wstring by = IniStr(L"SortBy") + L"|", down = IniStr(L"SortDown");
    size_t a = 0, b;
    while ((b = by.find(L'|', a)) != by.npos) {
        for (int i = 0; i < COLUMNS; i++)
            if (by.substr(a, b - a) == TITLES[i])
                g_table.sort.push_back({i, g_table.sort.size() < down.size() && down[g_table.sort.size()] == L'1'});
        a = b + 1;
    }
}

static void LoadLayout() {
    g_layout.scope = std::min(std::max(IniInt(L"Scope", 0), 0), 2);
    for (int k = 0; k < 8; k++)
        g_layout.open[k] = IniInt((L"Open" + std::to_wstring(k)).c_str(), k == 0 || k == 4 || k == 7) != 0;
}

static void LoadCheckBoxes() {
    const struct {
        HWND h;
        const wchar_t* key;
        int def;
    } boxes[] = {{g_editControls.wash, L"Wash", 1},
                 {g_editControls.body, L"Body", 1},
                 {g_editControls.repair, L"Repair", 1},
                 {g_editControls.plates, L"Plates", 1},
                 {g_editControls.fuel, L"Fuel", 1},
                 {g_editControls.photos, L"Photos", 0},
                 {g_editControls.mileage, L"Mileage", 0},
                 {g_extraControls.odometer, L"UnlimitedOdometer", 0},
                 {g_extraControls.endlessFuel, L"EndlessFuel", 0},
                 {g_extraControls.strongWash, L"StrongWash", 0},
                 {g_extraControls.fullSpeed, L"InstantAcceleration", 0},
                 {g_dealControls.hold, L"HoldOffers", 0},
                 {g_extraControls.tablet, L"TabletApps", 1},
                 {g_extraControls.safes, L"TakeSafes", 0},
                 {g_extraControls.lockpicks, L"KeepLockpicks", 0},
                 {g_extraControls.unlock, L"InstantUnlock", 0},
                 {g_extraControls.trucks, L"UnloadTrucks", 0},
                 {g_showroomControls.keepFull, L"KeepShowroomFull", 0},
                 {g_tradeControls.sellSite, L"SellOnSite", 0},
                 {g_tradeControls.sellOnline, L"SellOnline", 0},
                 {g_tradeControls.buying, L"NegotiateBuying", 1},
                 {g_tradeControls.selling, L"NegotiateSelling", 1},
                 {g_adControls.fixed, L"SaleFixed", 0},
                 {g_adControls.leasing, L"SaleLeasing", 0},
                 {g_adControls.online, L"SaleOnline", 0},
                 {g_adControls.warranty, L"SaleWarranty", 0},
                 {g_adControls.park, L"SaleParking", 1},
                 {g_adControls.photos, L"SalePhotos", 1}};

    for (auto& b : boxes)
        SendMessageW(b.h, BM_SETCHECK, IniInt(b.key, b.def) ? BST_CHECKED : BST_UNCHECKED, 0);
}

static void FillLanguages() {
    SendMessageW(g_window.language, CB_ADDSTRING, 0, (LPARAM)L"");
    std::wstring lang = IniStr(L"Language");
    int sel = 0;
    for (int i = 0; i < LANG_COUNT; i++) {
        SendMessageW(g_window.language, CB_ADDSTRING, 0, (LPARAM)LANGS[i].name);
        if (lang == LANGS[i].code)
            sel = i + 1;
    }
    SendMessageW(g_window.language, CB_SETCURSEL, sel, 0);
}

// The order decides where the Tab key goes next.
void CreateControls() {
    CreateTitleBar();
    CreateVehicleTable();
    CreateSectionHeads();
    CreateEditControls();
    CreateTradeControls();
    CreateDealControls();
    CreateSaleControls();
    CreateSpawnControls();
    CreateExtraControls();
    CreateItemControls();
    CreateActivityControls();
    CreateStatusBar();
    LoadSortOrder();
    LoadLayout();
    LoadCheckBoxes();
    FillLanguages();
    Layout();
}
