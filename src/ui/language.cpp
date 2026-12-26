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
#include "ui/controls.h"
#include "ui/drawing.h"
#include "ui/items.h"
#include "ui/layout.h"
#include "ui/sale_options.h"
#include "ui/trading.h"
#include "ui/vehicle_table.h"

void ApplyLanguage() {
    int sel = (int)SendMessageW(hLang, CB_GETCURSEL, 0, 0);
    std::wstring code;
    if (sel > 0)
        code = LANGS[sel - 1].code;
    else
        RunOnMain([&] { code = game::GameLanguage(); }, 5000);
    SelectLanguage(code);
    SetWindowTextW(g_wnd, (std::wstring(L"Car Dealer Simulator Trainer (") + VERSION + L")").c_str());
    for (auto& t : g_texts)
        SetWindowTextW(t.first, T(t.second).c_str());
    SetHeaders();
    RedrawWindow(hList, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
    int p = (int)SendMessageW(hParts, CB_GETCURSEL, 0, 0);
    SendMessageW(hParts, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : {L"Keep existing parts", L"Stock parts", L"Sport parts", L"Race parts"})
        SendMessageW(hParts, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(hParts, CB_SETCURSEL, p < 0 ? std::min(std::max(IniInt(L"Parts", 0), 0), 3) : p, 0);
    p = (int)SendMessageW(hColor, CB_GETCURSEL, 0, 0);
    SendMessageW(hColor, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < game::COLOR_CHOICES; i++)
        SendMessageW(hColor, CB_ADDSTRING, 0, (LPARAM)T(game::COLORS[i].name).c_str());
    SendMessageW(hColor, CB_SETCURSEL, p < 0 ? std::min(std::max(IniInt(L"Color", 0), 0), game::COLOR_CHOICES - 1) : p,
                 0);
    p = (int)SendMessageW(hNewColor, CB_GETCURSEL, 0, 0);
    SendMessageW(hNewColor, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < game::COLOR_CHOICES; i++)
        SendMessageW(hNewColor, CB_ADDSTRING, 0, (LPARAM)T(game::COLORS[i].name).c_str());
    SendMessageW(hNewColor, CB_SETCURSEL,
                 p < 0 ? std::min(std::max(IniInt(L"SpawnColor", 0), 0), game::COLOR_CHOICES - 1) : p, 0);
    p = (int)SendMessageW(hRange, CB_GETCURSEL, 0, 0);
    SendMessageW(hRange, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t :
         {L"Blue range (great interest)", L"Green range (good interest)", L"Yellow range (moderate interest)",
          L"Red range (little interest)", L"Own price", L"Keep the price (when changing an ad)"})
        SendMessageW(hRange, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(hRange, CB_SETCURSEL, p < 0 ? std::min(std::max(IniInt(L"SaleRange", 1), 0), 5) : p, 0);
    p = (int)SendMessageW(hFilter, CB_GETCURSEL, 0, 0);
    SendMessageW(hFilter, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : FILTERS)
        SendMessageW(hFilter, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(hFilter, CB_SETCURSEL, std::max(p, 0), 0);
    SendMessageW(hSearch, 0x1501 /* EM_SETCUEBANNER */, TRUE, (LPARAM)T(L"Search \u2026").c_str());
    p = (int)SendMessageW(hShowBy, CB_GETCURSEL, 0, 0);
    SendMessageW(hShowBy, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : {L"Highest value", L"Lowest value", L"Highest price in the ad", L"Best condition",
                             L"Newest model year", L"Lowest mileage"})
        SendMessageW(hShowBy, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(hShowBy, CB_SETCURSEL,
                 p < 0 ? std::min(std::max(IniInt(L"ShowroomOrder", 0), 0), game::SHOW_ORDERS - 1) : p, 0);
    p = (int)SendMessageW(hShowColor, CB_GETCURSEL, 0, 0);
    SendMessageW(hShowColor, CB_RESETCONTENT, 0, 0);
    SendMessageW(hShowColor, CB_ADDSTRING, 0, (LPARAM)T(L"Any").c_str());
    for (int i = 0; i < game::COLOR_CHOICES; i++)
        SendMessageW(hShowColor, CB_ADDSTRING, 0, (LPARAM)T(game::COLORS[i].name).c_str());
    SendMessageW(hShowColor, CB_SETCURSEL,
                 p < 0 ? std::min(std::max(IniInt(L"ShowroomColor", 0), 0), (int)game::COLOR_CHOICES) : p, 0);
    if (p < 0)
        g_showModel = IniStr(L"ShowroomModel");
    FillShowModels();
    p = (int)SendMessageW(hNewKind, CB_GETCURSEL, 0, 0);
    SendMessageW(hNewKind, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* t : KIND_NAMES)
        SendMessageW(hNewKind, CB_ADDSTRING, 0, (LPARAM)T(t).c_str());
    SendMessageW(hNewKind, CB_SETCURSEL, std::max(p, 0), 0);
    ItemHeaders();
    FillItems();
    FillNewItems();
    SendMessageW(hItemSearch, 0x1501, TRUE, (LPARAM)T(L"Search \u2026").c_str());
    SendMessageW(hLang, CB_RESETCONTENT, 0, 0);
    SendMessageW(hLang, CB_ADDSTRING, 0, (LPARAM)T(L"As in game").c_str());
    for (auto& l : LANGS)
        SendMessageW(hLang, CB_ADDSTRING, 0, (LPARAM)l.name);
    SendMessageW(hLang, CB_SETCURSEL, sel < 0 ? 0 : sel, 0);
    int f = (int)SendMessageW(hTalk, CB_GETCURSEL, 0, 0);
    if (f < 0)
        f = std::min(std::max(IniInt(L"Negotiation", 0), 0), 6);
    SendMessageW(hTalk, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* x : {L"", L"1.5", L"2", L"3", L"5", L"10"})
        SendMessageW(hTalk, CB_ADDSTRING, 0, (LPARAM)(*x ? T(L"Range \u00D7 {0}", {x}) : T(L"As in game")).c_str());
    SendMessageW(hTalk, CB_ADDSTRING, 0, (LPARAM)T(L"Every price is accepted").c_str());
    SendMessageW(hTalk, CB_SETCURSEL, f, 0);
    f = (int)SendMessageW(hHaggle, CB_GETCURSEL, 0, 0);
    if (f < 0)
        f = std::min(std::max(IniInt(L"SellHaggling", 0), 0), 3);
    SendMessageW(hHaggle, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* x :
         {L"Get the best price", L"Accept the first offer", L"I negotiate myself", L"Enforce the ad price"})
        SendMessageW(hHaggle, CB_ADDSTRING, 0, (LPARAM)T(x).c_str());
    SendMessageW(hHaggle, CB_SETCURSEL, f, 0);
    ShowSellHint();
    ShowBalance();
    g_result.clear();
    if (g_content) {
        Layout();
        RedrawHeads();
    }
}
