#include "ui/sale_options.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>

#include "core/jobs.h"
#include "core/polling.h"
#include "core/settings.h"
#include "game/auto_sell.h"
#include "game/sale_ads.h"
#include "game/types.h"
#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/format.h"
#include "ui/layout.h"
#include "ui/status.h"
#include "ui/vehicle_table.h"

int Haggling() {
    return std::max(0, (int)SendMessageW(g_tradeControls.haggle, CB_GETCURSEL, 0, 0));
}

void ShowSellHint() {
    int h = Haggling();
    SetWindowTextW(
        g_tradeControls.sellHint,
        T(h == game::BEST_PRICE
              ? L"Haggling usually ends 5 to 15 % below the ad price. Customers who then pay less than your limit are turned down."
          : h == game::BY_PLAYER
              ? L"Sold are only ads with a fixed price and online offers at the full price. Everyone who wants to negotiate is left to you."
              : L"Customers who pay less are turned down. Locked vehicles are not sold; leasing requests are left to you.")
            .c_str());
}

std::wstring g_showModel;

void FillShowModels() {  // the models of the own vehicles
    std::set<std::wstring> names;
    for (auto& c : g_table.snapshot.cars)
        if (!c.service && c.lock != game::L_CUSTOMER && c.lock != game::L_NOT_OWNED)
            names.insert(c.name);
    if (!g_showModel.empty())
        names.insert(g_showModel);
    SendMessageW(g_showroomControls.model, CB_RESETCONTENT, 0, 0);
    SendMessageW(g_showroomControls.model, CB_ADDSTRING, 0, (LPARAM)T(L"Any").c_str());
    int at = 0, i = 0;
    for (auto& n : names) {
        SendMessageW(g_showroomControls.model, CB_ADDSTRING, 0, (LPARAM)n.c_str());
        i++;
        if (n == g_showModel)
            at = i;
    }
    SendMessageW(g_showroomControls.model, CB_SETCURSEL, at, 0);
}

void ShowChanged() {
    int i = (int)SendMessageW(g_showroomControls.model, CB_GETCURSEL, 0, 0);
    g_showModel.clear();
    if (i > 0) {
        std::wstring t((size_t)SendMessageW(g_showroomControls.model, CB_GETLBTEXTLEN, i, 0) + 1, 0);
        SendMessageW(g_showroomControls.model, CB_GETLBTEXT, i, (LPARAM)&t[0]);
        g_showModel = t.c_str();
    }
    IniSet(L"ShowroomModel", g_showModel);
    IniSet(L"ShowroomOrder", std::to_wstring((int)SendMessageW(g_showroomControls.order, CB_GETCURSEL, 0, 0)));
    IniSet(L"ShowroomColor", std::to_wstring((int)SendMessageW(g_showroomControls.color, CB_GETCURSEL, 0, 0)));
}

void LoadAd() {
    const game::Car* car = nullptr;
    int n = 0;
    std::set<std::wstring> sel = Chosen();
    for (auto& c : g_table.snapshot.cars)
        if (c.lock == game::L_FOR_SALE && (g_layout.scope == CURRENT ? c.id == g_current.id : sel.count(c.id) > 0)) {
            car = &c;
            n++;
        }
    if (n != 1) {
        Status(T(L"Choose exactly one vehicle that is for sale."));
        return;
    }

    const struct {
        HWND h;
        bool on;
    } set[] = {{g_adControls.fixed, car->adFixed},
               {g_adControls.leasing, car->adLeasing},
               {g_adControls.online, car->adOnline},
               {g_adControls.warranty, car->adWarranty}};

    for (auto& x : set)
        SendMessageW(x.h, BM_SETCHECK, x.on ? BST_CHECKED : BST_UNCHECKED, 0);
    SetWindowTextW(g_adControls.price, std::to_wstring((int64_t)car->offer).c_str());
    SendMessageW(g_adControls.range, CB_SETCURSEL, game::PRICE_OWN, 0);
    IniSet(L"SaleRange", std::to_wstring((int)game::PRICE_OWN));
    SaveSettings();
    Layout();
    Status(T(L"Ad of {0} loaded: {1} $. Change it and click \u00ABChange ad\u00BB.", {car->name, Num(car->offer)}));
}
