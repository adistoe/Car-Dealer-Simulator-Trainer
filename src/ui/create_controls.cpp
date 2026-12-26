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

void CreateControls() {
    // Title bar
    hTitle = Ctl(L"STATIC", L"Car Dealer Simulator Trainer", SS_LEFT | SS_NOPREFIX, 0);
    SendMessageW(hTitle, WM_SETFONT, (WPARAM)g_fontTitle, TRUE);
    g_onBg.insert(hTitle);
    hSub = Ctl(L"STATIC", VERSION, SS_LEFT | SS_NOPREFIX, 0);
    g_onBg.insert(hSub);
    g_muted.insert(hSub);
    hLangLabel = TCtl(L"STATIC", L"Language:", SS_RIGHT, 0);
    g_onBg.insert(hLangLabel);
    hLang = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_LANG);
    g_onBg.insert(TCtl(L"BUTTON", L"Reset all", BS_OWNERDRAW | WS_TABSTOP, ID_RESET));
    g_onBg.insert(TCtl(L"BUTTON", L"Diagnostics", BS_OWNERDRAW | WS_TABSTOP, ID_DIAG));
    g_onBg.insert(TCtl(L"BUTTON", L"Reload", BS_OWNERDRAW | WS_TABSTOP, ID_RELOAD));

    // Vehicle table
    hListTitle = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0);
    g_texts.push_back({hListTitle, L"Vehicles"});
    SendMessageW(hListTitle, WM_SETFONT, (WPARAM)g_fontSec, TRUE);
    hCount = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0);
    g_muted.insert(hCount);
    hSearch = Ctl(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, ID_SEARCH, -1, WS_EX_CLIENTEDGE);
    SendMessageW(hSearch, EM_SETLIMITTEXT, 60, 0);
    Ctl(L"BUTTON", L"\u00D7", BS_OWNERDRAW | WS_TABSTOP, ID_CLEAR);
    hFilter = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_FILTER);
    TCtl(L"BUTTON", L"Tick unrepaired", BS_OWNERDRAW | WS_TABSTOP, ID_WORN);
    hLimitLabel = TCtl(L"STATIC", L"below", SS_RIGHT, 0);
    hLimitUnit = Ctl(L"STATIC", L"%", SS_LEFT, 0);
    hLimit = Ctl(L"EDIT", std::to_wstring(std::min(std::max(IniInt(L"ConditionLimit", 100), 1), 100)).c_str(),
                 ES_NUMBER | ES_CENTER | WS_TABSTOP, ID_LIMIT, -1, WS_EX_CLIENTEDGE);
    SendMessageW(hLimit, EM_SETLIMITTEXT, 3, 0);
    hList = Ctl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL | WS_TABSTOP, ID_LIST);
    pSetWindowSubclass(hList, ListProc, 3, 0);
    hLegend = Ctl(L"STATIC", L"", SS_OWNERDRAW, 0);
    hSpaces = Ctl(L"STATIC", L"", SS_OWNERDRAW, 0);
    if (pSetWindowTheme)
        pSetWindowTheme(hList, L"Explorer", nullptr);
    ListView_SetExtendedListViewStyle(hList, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER |
                                                 LVS_EX_HEADERDRAGDROP);
    static const int widths[COLUMNS] = {170, 56, 82, 86, 98, 62, 58, 74, 66,  52,
                                        74,  62, 56, 52, 62, 66, 84, 52, 176, 196};
    std::vector<int> saved;
    {
        std::wstring s = IniStr(L"ColumnWidths") + L",";
        size_t a = 0, b;
        while ((b = s.find(L',', a)) != s.npos) {
            if (b > a)
                saved.push_back(_wtoi(s.substr(a, b - a).c_str()));
            a = b + 1;
        }
    }
    if (saved.size() == 18)
        saved.insert(saved.begin() + 16, S(widths[17]));  // widths stored by 0.16.0, without the photos
    if (saved.size() == 19)
        saved.insert(saved.begin() + 1, S(widths[1]));  // ... and up to 0.25.0, without the safes
    for (int i = 0; i < COLUMNS; i++) {
        int w = saved.size() == (size_t)COLUMNS && saved[i] >= 20 && saved[i] < 2000 ? saved[i] : S(widths[i]);
        LVCOLUMNW c{};
        c.mask = LVCF_WIDTH | LVCF_TEXT;
        c.pszText = (wchar_t*)L" ";
        c.cx = w;
        ListView_InsertColumn(hList, i, &c);
    }
    HWND head = ListView_GetHeader(hList);
    SetWindowLongPtrW(head, GWL_STYLE, GetWindowLongPtrW(head, GWL_STYLE) | WS_CLIPCHILDREN);
    RECT hr;
    GetClientRect(head, &hr);
    hTick = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_3STATE, S(6),
                            std::max(0, (int)(hr.bottom - S(13)) / 2), S(13), S(13), head, (HMENU)(INT_PTR)ID_TICKALL,
                            g_self, nullptr);
    pSetWindowSubclass(head, HeaderProc, 1, 0);
    for (int k = 0; k < 8; k++)
        hSec[k] = Ctl(L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, ID_SECTION + k);

    // 0: edit vehicles
    hScopeLabel = TCtl(L"STATIC", L"Apply to:", SS_LEFT, 0, 0);
    for (int i = 0; i < 3; i++)
        hScope[i] = Ctl(L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, ID_SCOPE + i, 0);
    hHeadRepair = Head(L"Care and repair", 0);
    hHeadTele = Head(L"Teleport", 0);
    hHeadPaint = Head(L"Change color", 0);
    hWash = TCtl(L"BUTTON", L"Wash and polish", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    hRepair = TCtl(L"BUTTON", L"Repair (parts, exhaust, fluids, tires)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    hBody = TCtl(L"BUTTON", L"Bodywork and rust", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    hFuel = TCtl(L"BUTTON", L"Fill the tank", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    hPlates = TCtl(L"BUTTON", L"Replace license plates", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    hKm = TCtl(L"BUTTON", L"Set mileage to 0", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    hPartsLabel = TCtl(L"STATIC", L"Parts:", SS_LEFT, 0, 0);
    hParts = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_PARTS, 0);
    hPhoto = TCtl(L"BUTTON", L"Take photos", BS_AUTOCHECKBOX | WS_TABSTOP, ID_CHECK, 0);
    Pill(L"Repair now", ID_SEL, 0);
    hZoneLabel = Muted(L"Destination:", 0);
    hZone = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_ZONE, 0);
    Pill(L"Teleport now", ID_TELEPORT, 0);
    hColorLabel = Muted(L"New color:", 0);
    hColor = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_COLOR, 0);
    hColorNote = Muted(L"Not for tuned vehicles. Special colors need a condition of 95 %.", 0);
    Pill(L"Paint now", ID_PAINT, 0);

    // 1: trading and balance
    hTalkLabel = TCtl(L"STATIC", L"Negotiations:", SS_LEFT, 0, 1);
    hTalk = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_TALK, 1);
    hBuying = TCtl(L"BUTTON", L"Buying", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 1);
    hSelling = TCtl(L"BUTTON", L"Selling", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 1);
    hTalkHint =
        Muted(L"Also applies online. The customer agrees within the chosen range.", 1, SS_LEFT | SS_ENDELLIPSIS);
    hSellSite = TCtl(L"BUTTON", L"Sell to customers on site automatically", BS_AUTOCHECKBOX | WS_TABSTOP, ID_AUTO, 1);
    hSellOnline = TCtl(L"BUTTON", L"Sell to online customers automatically", BS_AUTOCHECKBOX | WS_TABSTOP, ID_AUTO, 1);
    hHaggleLabel = TCtl(L"STATIC", L"Haggling:", SS_LEFT, 0, 1);
    hHaggle = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_HAGGLE, 1);
    hSellMinLabel = TCtl(L"STATIC", L"Sell from", SS_LEFT, 0, 1);
    hSellMinUnit = TCtl(L"STATIC", L"% of the value", SS_LEFT | SS_NOPREFIX, 0, 1);
    g_sellMin = std::min(std::max(IniInt(L"SellMinimum", 90), 1), 300);
    hSellMin = Ctl(L"EDIT", std::to_wstring(g_sellMin).c_str(), ES_NUMBER | ES_CENTER | WS_TABSTOP, ID_SELLMIN, 1,
                   WS_EX_CLIENTEDGE);
    SendMessageW(hSellMin, EM_SETLIMITTEXT, 3, 0);
    hSellHint = Muted(
        L"Customers who pay less are turned down. Locked vehicles are not sold; leasing requests are left to you.", 1,
        SS_LEFT | SS_ENDELLIPSIS);
    hBalance = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, 1);
    hMoney = Ctl(L"EDIT", L"", ES_NUMBER | ES_RIGHT | ES_AUTOHSCROLL | WS_TABSTOP, ID_MONEY, 1, WS_EX_CLIENTEDGE);
    SendMessageW(hMoney, EM_SETLIMITTEXT, 9, 0);
    SetWindowTextW(hMoney, IniStr(L"Amount").c_str());
    TCtl(L"BUTTON", L"Set balance", BS_OWNERDRAW | WS_TABSTOP, ID_SETMONEY, 1);

    // 2: contracts and offers
    for (int k = 0; k < game::DEALS; k++) {
        hDealName[k] = TCtl(L"STATIC", DEAL_NAMES[k], SS_LEFT, 0, 2);
        hDeal[k] = Ctl(L"STATIC", L"\u2013", SS_LEFT | SS_NOPREFIX, 0, 2);
        TCtl(L"BUTTON", L"\u22121 day", BS_OWNERDRAW | WS_TABSTOP, ID_DEAL + 3 * k, 2);
        TCtl(L"BUTTON", L"+1 day", BS_OWNERDRAW | WS_TABSTOP, ID_DEAL + 3 * k + 1, 2);
        TCtl(L"BUTTON", L"New", BS_OWNERDRAW | WS_TABSTOP, ID_DEAL + 3 * k + 2, 2);
    }
    hHold = TCtl(L"BUTTON", L"Hold the time (open offers do not run out)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_HOLD, 2);

    // 3: player and extras
    hExtraHint = Muted(L"If another mod has the same option, switch it off there.", 3);
    // 4: put up for sale (shown below the first section)
    hSaleHint = Muted(
        L"For the vehicles chosen under \u00ABApply to\u00BB, like the ad on the office computer. The price is the highest one within the color range.",
        4);
    hRangeLabel = TCtl(L"STATIC", L"Price:", SS_LEFT, 0, 4);
    hRange = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_RANGE, 4);
    hFixed = TCtl(L"BUTTON", L"Non-negotiable", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    hLeasing = TCtl(L"BUTTON", L"Allow leasing (from level 12)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    hOnline =
        TCtl(L"BUTTON", L"Available for online sale (from level 10)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    hWarranty = TCtl(L"BUTTON", L"Offer warranty (not for new vehicles)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    hSalePark = TCtl(L"BUTTON", L"Move to the front parking if needed", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    hSalePhotos = TCtl(L"BUTTON", L"Take photos if there are none", BS_AUTOCHECKBOX | WS_TABSTOP, ID_SALEOPT, 4);
    hShow = TCtl(L"BUTTON", L"Keep the showroom full", BS_AUTOCHECKBOX | WS_TABSTOP, ID_AUTO, 4);
    hShowLabel[0] = TCtl(L"STATIC", L"Prefer:", SS_LEFT, 0, 4);
    hShowLabel[1] = TCtl(L"STATIC", L"Model:", SS_LEFT, 0, 4);
    hShowLabel[2] = TCtl(L"STATIC", L"Color:", SS_LEFT, 0, 4);
    hShowBy = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_SHOWBY, 4);
    hShowModel = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_SHOWMODEL, 4);
    hShowColor = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_SHOWCOLOR, 4);
    hPrice = Ctl(L"EDIT", L"", ES_NUMBER | ES_RIGHT | ES_AUTOHSCROLL | WS_TABSTOP, ID_PRICE, 4, WS_EX_CLIENTEDGE);
    SendMessageW(hPrice, EM_SETLIMITTEXT, 9, 0);
    SetWindowTextW(hPrice, IniStr(L"SalePrice").c_str());
    Pill(L"Put up for sale", ID_SALE, 4);
    Pill(L"Change ad", ID_EDITAD, 4);
    Pill(L"Take off sale", ID_OFFSALE, 4);
    Pill(L"Load ad", ID_LOADAD, 4);

    // 5: spawn a vehicle (shown below the sales section)
    hSpawnHint = Muted(
        L"The new vehicle belongs to you: condition 100 %, full tank, 0 km. Free of charge; it counts towards the vehicle limit.",
        5, SS_LEFT | SS_ENDELLIPSIS);
    hBrandLabel = TCtl(L"STATIC", L"Brand:", SS_LEFT, 0, 5);
    hModelLabel = TCtl(L"STATIC", L"Model:", SS_LEFT, 0, 5);
    hNewColorLabel = TCtl(L"STATIC", L"Color:", SS_LEFT, 0, 5);
    hNewZoneLabel = TCtl(L"STATIC", L"Destination:", SS_LEFT, 0, 5);
    for (auto& x : {std::make_pair(&hBrand, ID_BRAND), std::make_pair(&hModel, ID_MODEL),
                    std::make_pair(&hNewColor, ID_NEWCOLOR), std::make_pair(&hNewZone, ID_NEWZONE)})
        *x.first = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, x.second, 5);
    {
        std::wstring last = IniStr(L"SpawnModel");
        int select = 0;
        for (int i = 0; i < game::MODEL_COUNT; i++) {
            if (!i || wcscmp(game::MODELS[i].brand, game::MODELS[i - 1].brand))
                SendMessageW(hBrand, CB_ADDSTRING, 0, (LPARAM)game::MODELS[i].brand);
            if (last == game::MODELS[i].name)
                select = i;
        }
        SendMessageW(hBrand, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)game::MODELS[select].brand);
        FillModels(select);
    }
    Pill(L"Spawn now", ID_SPAWN, 5);

    hTrucks = TCtl(L"BUTTON", L"Load and unload delivery trucks at once", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    hTablet = TCtl(L"BUTTON", L"Computer and tablet both have all apps", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    hEndless = TCtl(L"BUTTON", L"Endless fuel (vehicle you are driving)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    hSoap = TCtl(L"BUTTON", L"Stronger washing, waxing and polishing", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    hAccel = TCtl(L"BUTTON", L"Full speed at once (on foot)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    hOdo =
        TCtl(L"BUTTON", L"Unlimited odometer rollback (needle stays at zero)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_ODO, 3);
    hSafes = TCtl(L"BUTTON", L"Take safes from vehicles into the inventory", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    hPicks = TCtl(L"BUTTON", L"Lockpicks do not break", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);
    hUnlock = TCtl(L"BUTTON", L"Pick locks at once (safes and vehicles)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_EXTRA, 3);

    const struct {
        HWND* h;
        const wchar_t *text, *key;
    } lists[] = {{&hRep, L"Reputation:", L"ReputationTimes"},
                 {&hSpeed, L"Walking speed:", L"WalkSpeedTimes"},
                 {&hJump, L"Jump height:", L"JumpHeightTimes"},
                 {&hCrowd, L"Customers:", L"CustomerTimes"},
                 {&hTrip, L"Tow Transporter:", L"TransporterTimes"}};

    for (int i = 0; i < 5; i++) {
        hTimesLabel[i] = TCtl(L"STATIC", lists[i].text, SS_LEFT, 0, 3);
        hTimesX[i] = Ctl(L"STATIC", L"\u00D7", SS_LEFT, 0, 3);
        g_muted.insert(hTimesX[i]);
        Ctl(L"BUTTON", L"\u2212", BS_OWNERDRAW | WS_TABSTOP, ID_STEP + i * 2, 3);
        *lists[i].h = Ctl(L"EDIT", L"", ES_NUMBER | ES_CENTER | WS_TABSTOP, ID_TIMES + i, 3, WS_EX_CLIENTEDGE);
        SendMessageW(*lists[i].h, EM_SETLIMITTEXT, 2, 0);
        Ctl(L"BUTTON", L"+", BS_OWNERDRAW | WS_TABSTOP, ID_STEP + i * 2 + 1, 3);
        SetWindowTextW(*lists[i].h, std::to_wstring(std::min(std::max(IniInt(lists[i].key, 1), 1), 99)).c_str());
    }

    // 6: inventory and storage
    auto edit = [](const wchar_t* text, int id, DWORD st, int most) {
        HWND h = Ctl(L"EDIT", text, st | ES_AUTOHSCROLL | WS_TABSTOP, id, 6, WS_EX_CLIENTEDGE);
        SendMessageW(h, EM_SETLIMITTEXT, most, 0);
        return h;
    };
    Pill(L"Inventory", ID_WHERE, 6);
    Pill(L"Storage", ID_WHERE + 1, 6);
    g_where = IniInt(L"ItemsIn", 0) == 1;
    hItemSearch = edit(L"", ID_ITEMSEARCH, 0, 60);
    hItemCount = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, 6);
    g_muted.insert(hItemCount);
    hItemHint = TCtl(
        L"STATIC",
        L"Click a condition or a number in the table to change it. Several rows: select them with Ctrl or Shift, then change one of them.",
        SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, 6);
    g_muted.insert(hItemHint);
    hItems =
        Ctl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP | WS_CLIPCHILDREN, ID_ITEMS, 6);
    pSetWindowSubclass(hItems, ItemsProc, 5, 0);
    if (pSetWindowTheme)
        pSetWindowTheme(hItems, L"Explorer", nullptr);
    ListView_SetExtendedListViewStyle(hItems, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    if (HMODULE cc = GetModuleHandleW(L"comctl32.dll"))
        if (auto make = (HIMAGELIST(WINAPI*)(int, int, UINT, int, int))GetProcAddress(cc, "ImageList_Create"))
            ListView_SetImageList(hItems, make(1, S(28), ILC_COLOR, 1, 1),
                                  LVSIL_SMALL);  // sets the height of the rows; the list deletes it
    for (int i = 0; i < ITEM_COLUMNS; i++) {
        LVCOLUMNW c{};
        c.mask = LVCF_WIDTH | LVCF_TEXT | LVCF_FMT;
        c.fmt = i < COL_CONDITION ? LVCFMT_LEFT : i == COL_PRICE ? LVCFMT_RIGHT : LVCFMT_CENTER;
        c.pszText = (wchar_t*)L" ";
        c.cx = S(100);
        ListView_InsertColumn(hItems, i, &c);
    }
    static const wchar_t* const words[4] = {L"New item:", L"Number:", L"Condition:", nullptr};
    for (int i = 0; i < 4; i++)
        hItemText[i] = words[i] ? TCtl(L"STATIC", words[i], SS_LEFT, 0, 6) : Ctl(L"STATIC", L"%", SS_LEFT, 0, 6);
    hNewKind = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_NEWKIND, 6);
    hNewItem = Ctl(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_NEWITEM, 6);
    hNewNum = edit(L"1", 0, ES_NUMBER | ES_CENTER, 3);
    hNewCond = edit(L"100", 0, ES_NUMBER | ES_CENTER, 3);
    Pill(L"Add", ID_ITEMADD, 6);

    // 7: activity and sale queue (shown below the table)
    hActs =
        Ctl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER | WS_BORDER | WS_TABSTOP, ID_ACTS, 7);
    hLog = Ctl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_NOSORTHEADER | WS_BORDER | WS_TABSTOP, ID_LOG, 7);
    for (HWND h : {hActs, hLog}) {
        if (pSetWindowTheme)
            pSetWindowTheme(h, L"Explorer", nullptr);
        ListView_SetExtendedListViewStyle(h, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_INFOTIP |
                                                 LVS_EX_LABELTIP);
    }
    for (int i = 0; i < 5; i++) {
        LVCOLUMNW c{};
        c.mask = LVCF_WIDTH | LVCF_TEXT;
        c.pszText = (wchar_t*)L" ";
        c.cx = S(58);
        ListView_InsertColumn(i < 3 ? hActs : hLog, i < 3 ? i : i - 3, &c);
    }
    Pill(L"Remove from the queue", ID_QDROP, 7);
    Pill(L"Put first", ID_QFIRST, 7);
    Pill(L"Pause queue", ID_QPAUSE, 7);

    // Status bar
    hStatus = Ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, -1, 0, g_bar);
    hBar = Ctl(PROGRESS_CLASSW, L"", 0, 0, -1, 0, g_bar);
    ShowWindow(hBar, SW_HIDE);
    hCancel = Ctl(L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, ID_CANCEL_JOB, -1, 0, g_bar);
    g_texts.push_back({hCancel, L"Cancel"});
    ShowWindow(hCancel, SW_HIDE);

    {
        std::wstring by = IniStr(L"SortBy") + L"|", down = IniStr(L"SortDown");
        size_t a = 0, b;
        while ((b = by.find(L'|', a)) != by.npos) {
            for (int i = 0; i < COLUMNS; i++)
                if (by.substr(a, b - a) == TITLES[i])
                    g_sort.push_back({i, g_sort.size() < down.size() && down[g_sort.size()] == L'1'});
            a = b + 1;
        }
    }
    g_scope = std::min(std::max(IniInt(L"Scope", 0), 0), 2);
    for (int k = 0; k < 8; k++)
        g_open[k] = IniInt((L"Open" + std::to_wstring(k)).c_str(), k == 0 || k == 4 || k == 7) != 0;

    const struct {
        HWND h;
        const wchar_t* key;
        int def;
    } boxes[] = {{hWash, L"Wash", 1},
                 {hBody, L"Body", 1},
                 {hRepair, L"Repair", 1},
                 {hPlates, L"Plates", 1},
                 {hFuel, L"Fuel", 1},
                 {hPhoto, L"Photos", 0},
                 {hKm, L"Mileage", 0},
                 {hOdo, L"UnlimitedOdometer", 0},
                 {hEndless, L"EndlessFuel", 0},
                 {hSoap, L"StrongWash", 0},
                 {hAccel, L"InstantAcceleration", 0},
                 {hHold, L"HoldOffers", 0},
                 {hTablet, L"TabletApps", 1},
                 {hSafes, L"TakeSafes", 0},
                 {hPicks, L"KeepLockpicks", 0},
                 {hUnlock, L"InstantUnlock", 0},
                 {hTrucks, L"UnloadTrucks", 0},
                 {hShow, L"KeepShowroomFull", 0},
                 {hSellSite, L"SellOnSite", 0},
                 {hSellOnline, L"SellOnline", 0},
                 {hBuying, L"NegotiateBuying", 1},
                 {hSelling, L"NegotiateSelling", 1},
                 {hFixed, L"SaleFixed", 0},
                 {hLeasing, L"SaleLeasing", 0},
                 {hOnline, L"SaleOnline", 0},
                 {hWarranty, L"SaleWarranty", 0},
                 {hSalePark, L"SaleParking", 1},
                 {hSalePhotos, L"SalePhotos", 1}};

    for (auto& b : boxes)
        SendMessageW(b.h, BM_SETCHECK, IniInt(b.key, b.def) ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(hLang, CB_ADDSTRING, 0, (LPARAM)L"");
    std::wstring lang = IniStr(L"Language");
    int sel = 0;
    for (int i = 0; i < LANG_COUNT; i++) {
        SendMessageW(hLang, CB_ADDSTRING, 0, (LPARAM)LANGS[i].name);
        if (lang == LANGS[i].code)
            sel = i + 1;
    }
    SendMessageW(hLang, CB_SETCURSEL, sel, 0);
    Layout();
}
