#include "ui/trading.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <string>
#include <utility>
#include <vector>

#include "core/app.h"
#include "game/extras.h"
#include "game/types.h"
#include "game/world.h"
#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/format.h"
#include "ui/status.h"
#include "ui/vehicle_table.h"

Trading g_trading;

int Times(HWND h) {
    wchar_t t[8] = L"";
    GetWindowTextW(h, t, 8);
    return std::min(std::max(_wtoi(t), 1), 99);
}

void ShowBalance() {
    SetWindowTextW(
        g_tradeControls.balance,
        (T(L"Balance: ") + (g_trading.balance < 0 ? std::wstring(L"\u2013") : Num(g_trading.balance))).c_str());
}

void ChangeBalance() {
    wchar_t t[32] = L"";
    GetWindowTextW(g_tradeControls.money, t, 32);
    double v = _wtof(t);
    if (!*t || v > 999999999) {
        Status(T(L"Enter an amount between 0 and 999'999'999."));
        return;
    }
    if (MessageBoxW(
            g_window.main,
            T(L"Change the balance from {0} to {1}?", {g_trading.balance < 0 ? L"?" : Num(g_trading.balance), Num(v)})
                .c_str(),
            L"Car Dealer Simulator Trainer", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    std::string err;
    bool ok = false;
    if (!RunOnMain([&] { ok = game::SetMoney(v, err); })) {
        Status(T(L"The game is not responding right now (loading?). Try again in a moment."));
        return;
    }
    Status(ok ? T(L"The balance is now {0}.", {Num(v)}) : T(game::W(err)));
}

static std::wstring DealText(const game::TimedOffer& d) {
    if (!d.found)
        return L"\u2013";
    if (!d.unlocked)
        return T(L"not unlocked");
    if (d.left <= 0)
        return T(L"about to change");
    int m = (int)(d.left / game::MINUTE);
    wchar_t t[32];
    swprintf(t, 32, L"%d:%02d", m / 60 % 24, m % 60);
    return T(d.open ? L"{0} d {1} left" : L"new in {0} d {1}", {std::to_wstring(m / 1440), t});
}

void ShowDeals() {
    for (size_t k = 0; k < g_trading.deals.size(); k++) {
        std::wstring s = DealText(g_trading.deals[k]);
        wchar_t old[80] = L"";
        GetWindowTextW(g_dealControls.times[k], old, 80);
        if (s != old)
            SetWindowTextW(g_dealControls.times[k], s.c_str());
    }
}

void ChangeDeal(int k, int what) {
    if (!what && k < (int)g_trading.deals.size() && g_trading.deals[k].open && !g_trading.deals[k].busy &&
        MessageBoxW(g_window.main, T(L"{0}: replace the open offer with a new one now?", {T(DEAL_NAMES[k])}).c_str(),
                    L"Car Dealer Simulator Trainer", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    std::string err;
    bool ok = false;
    std::vector<game::TimedOffer> d;
    if (!RunOnMain([&] {
            ok = game::ChangeDeal(k, what, err);
            game::World w;
            std::string e;
            if (game::FindWorld(w, e))
                game::DealTick(w, false, d);
        })) {
        Status(T(L"The game is not responding right now (loading?). Try again in a moment."));
        return;
    }
    if (!d.empty()) {
        g_trading.deals = std::move(d);
        ShowDeals();
    }
    if (!ok)
        Log("offer %d: %s", k, err.c_str());
    Status(T(DEAL_NAMES[k]) + L": " +
           (!ok ? T(game::W(err))
                : (what ? L"" : T(L"new offer, ")) +
                      (k < (int)g_trading.deals.size() ? DealText(g_trading.deals[k]) : L"")));
}

int SellMinimum() {
    wchar_t t[8] = L"";
    GetWindowTextW(g_tradeControls.minimum, t, 8);
    int v = _wtoi(t);
    return v < 1 ? g_trading.sellMinimum : std::min(v, 300);
}

void ShowSales(const game::PollOut& r) {
    for (auto& s : r.sales) {
        std::wstring percent = s.value > 0 ? std::to_wstring((int)std::floor(100 * s.price / s.value + 0.5)) : L"?";
        Report(T(s.sold ? s.online ? L"Sold online: {0} for {1} $ ({2} % of the value)."
                                   : L"Sold on site: {0} for {1} $ ({2} % of the value)."
                        : L"Customer turned down: {1} $ for {0} ({2} % of the value).",
                 {s.name, Num(s.price), percent}));
    }
    if (r.truck.full)
        Status(T(L"The storage is full. The rest stays on the delivery truck."));
    else if (r.truck.stored)
        Report(T(L"Delivery stored: {0} items.", {std::to_wstring(r.truck.stored)}));
    if (r.truck.sold)
        Report(T(L"{0} damaged parts loaded for sale.", {std::to_wstring(r.truck.sold)}));
}

void ShowSafes(const game::SafeOut& s) {
    static bool full;  // tell it only once
    if (s.taken) {
        Report(T(L"Safe taken into the inventory: {0}.", {s.from}));
        Refresh(true);
    }
    if (s.full && !full)
        Report(T(
            L"Not enough space for the safe from {0}: 8 slots of the inventory stay free, because the game needs them to open a safe.",
            {s.from}));
    if (s.full || s.taken)
        full = s.full;
}
