#include "ui/language.h"

#include <windows.h>
#include <commctrl.h>

#include <algorithm>
#include <string>

#include "core/app.h"
#include "core/job_state.h"
#include "core/settings.h"
#include "game/showroom.h"
#include "game/vehicles.h"
#include "game/world.h"
#include "lang/lang.h"
#include "ui/connection.h"
#include "ui/controls.h"
#include "ui/drawing.h"
#include "ui/items.h"
#include "ui/layout.h"
#include "ui/sale_options.h"
#include "ui/trading.h"
#include "ui/vehicle_table.h"

void ApplyLanguage() {
    int sel = (int)SendMessageW(g_window.language, CB_GETCURSEL, 0, 0);
    std::wstring code;
    if (sel > 0)
        code = LANGS[sel - 1].code;
    else {
        RunOnMain([&] { code = game::GameLanguage(); }, Ready() ? 5000 : 500);
        if (code.empty())
            code = IniStr(L"GameLanguage");  // the last known one
        else
            IniSet(L"GameLanguage", code);
    }
    SelectLanguage(code);
    SetWindowTextW(g_window.main, (std::wstring(L"Car Dealer Simulator Trainer (") + VERSION + L")").c_str());
    for (auto& t : g_controlGroups.translated)
        SetWindowTextW(t.first, T(t.second).c_str());
    SetHeaders();
    RedrawWindow(g_listControls.table, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
    int p = (int)SendMessageW(g_editControls.parts, CB_GETCURSEL, 0, 0);
    SendMessageW(g_editControls.parts, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : {L"Keep existing parts", L"Stock parts", L"Sport parts", L"Race parts"})
        SendMessageW(g_editControls.parts, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(g_editControls.parts, CB_SETCURSEL, p < 0 ? std::min(std::max(IniInt(L"Parts", 0), 0), 3) : p, 0);
    p = (int)SendMessageW(g_editControls.color, CB_GETCURSEL, 0, 0);
    SendMessageW(g_editControls.color, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < game::COLOR_CHOICES; i++)
        SendMessageW(g_editControls.color, CB_ADDSTRING, 0, (LPARAM)T(game::COLORS[i].name).c_str());
    SendMessageW(g_editControls.color, CB_SETCURSEL,
                 p < 0 ? std::min(std::max(IniInt(L"Color", 0), 0), game::COLOR_CHOICES - 1) : p, 0);
    p = (int)SendMessageW(g_spawnControls.color, CB_GETCURSEL, 0, 0);
    SendMessageW(g_spawnControls.color, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < game::COLOR_CHOICES; i++)
        SendMessageW(g_spawnControls.color, CB_ADDSTRING, 0, (LPARAM)T(game::COLORS[i].name).c_str());
    SendMessageW(g_spawnControls.color, CB_SETCURSEL,
                 p < 0 ? std::min(std::max(IniInt(L"SpawnColor", 0), 0), game::COLOR_CHOICES - 1) : p, 0);
    p = (int)SendMessageW(g_adControls.range, CB_GETCURSEL, 0, 0);
    SendMessageW(g_adControls.range, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t :
         {L"Blue range (great interest)", L"Green range (good interest)", L"Yellow range (moderate interest)",
          L"Red range (little interest)", L"Own price", L"Keep the price (when changing an ad)"})
        SendMessageW(g_adControls.range, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(g_adControls.range, CB_SETCURSEL, p < 0 ? std::min(std::max(IniInt(L"SaleRange", 1), 0), 5) : p, 0);
    p = (int)SendMessageW(g_listControls.filter, CB_GETCURSEL, 0, 0);
    SendMessageW(g_listControls.filter, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : FILTERS)
        SendMessageW(g_listControls.filter, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(g_listControls.filter, CB_SETCURSEL, std::max(p, 0), 0);
    SendMessageW(g_listControls.search, 0x1501 /* EM_SETCUEBANNER */, TRUE, (LPARAM)T(L"Search \u2026").c_str());
    p = (int)SendMessageW(g_showroomControls.order, CB_GETCURSEL, 0, 0);
    SendMessageW(g_showroomControls.order, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : {L"Highest value", L"Lowest value", L"Highest price in the ad", L"Best condition",
                             L"Newest model year", L"Lowest mileage"})
        SendMessageW(g_showroomControls.order, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(g_showroomControls.order, CB_SETCURSEL,
                 p < 0 ? std::min(std::max(IniInt(L"ShowroomOrder", 0), 0), game::SHOW_ORDERS - 1) : p, 0);
    p = (int)SendMessageW(g_showroomControls.color, CB_GETCURSEL, 0, 0);
    SendMessageW(g_showroomControls.color, CB_RESETCONTENT, 0, 0);
    SendMessageW(g_showroomControls.color, CB_ADDSTRING, 0, (LPARAM)T(L"Any").c_str());
    for (int i = 0; i < game::COLOR_CHOICES; i++)
        SendMessageW(g_showroomControls.color, CB_ADDSTRING, 0, (LPARAM)T(game::COLORS[i].name).c_str());
    SendMessageW(g_showroomControls.color, CB_SETCURSEL,
                 p < 0 ? std::min(std::max(IniInt(L"ShowroomColor", 0), 0), (int)game::COLOR_CHOICES) : p, 0);
    if (p < 0)
        g_showModel = IniStr(L"ShowroomModel");
    FillShowModels();
    p = (int)SendMessageW(g_itemControls.newKind, CB_GETCURSEL, 0, 0);
    SendMessageW(g_itemControls.newKind, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : KIND_NAMES)
        SendMessageW(g_itemControls.newKind, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(g_itemControls.newKind, CB_SETCURSEL, std::max(p, 0), 0);
    ItemHeaders();
    FillItems();
    FillNewItems();
    SendMessageW(g_itemControls.search, 0x1501, TRUE, (LPARAM)T(L"Search \u2026").c_str());
    SendMessageW(g_window.language, CB_RESETCONTENT, 0, 0);
    SendMessageW(g_window.language, CB_ADDSTRING, 0, (LPARAM)T(L"As in game").c_str());
    for (auto& l : LANGS)
        SendMessageW(g_window.language, CB_ADDSTRING, 0, (LPARAM)l.name);
    SendMessageW(g_window.language, CB_SETCURSEL, sel < 0 ? 0 : sel, 0);
    int f = (int)SendMessageW(g_tradeControls.talk, CB_GETCURSEL, 0, 0);
    if (f < 0)
        f = std::min(std::max(IniInt(L"Negotiation", 0), 0), 6);
    SendMessageW(g_tradeControls.talk, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* x : {L"", L"1.5", L"2", L"3", L"5", L"10"})
        SendMessageW(g_tradeControls.talk, CB_ADDSTRING, 0,
                     (LPARAM)(*x ? T(L"Range \u00D7 {0}", {x}) : T(L"As in game")).c_str());
    SendMessageW(g_tradeControls.talk, CB_ADDSTRING, 0, (LPARAM)T(L"Every price is accepted").c_str());
    SendMessageW(g_tradeControls.talk, CB_SETCURSEL, f, 0);
    f = (int)SendMessageW(g_tradeControls.haggle, CB_GETCURSEL, 0, 0);
    if (f < 0)
        f = std::min(std::max(IniInt(L"SellHaggling", 0), 0), 3);
    SendMessageW(g_tradeControls.haggle, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* x :
         {L"Get the best price", L"Accept the first offer", L"I negotiate myself", L"Enforce the ad price"})
        SendMessageW(g_tradeControls.haggle, CB_ADDSTRING, 0, (LPARAM)T(x).c_str());
    SendMessageW(g_tradeControls.haggle, CB_SETCURSEL, f, 0);
    ShowSellHint();
    ShowBalance();
    g_run.results.clear();
    if (g_window.content) {
        Layout();
        RedrawHeads();
    }
}
