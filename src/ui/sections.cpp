#include "ui/sections.h"

#include <windows.h>

#include <string>

#include "core/polling.h"
#include "core/sale_queue.h"
#include "game/spawn.h"
#include "game/types.h"
#include "lang/lang.h"
#include "ui/activity.h"
#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/spawn_options.h"
#include "ui/trading.h"
#include "ui/vehicle_table.h"

std::wstring SectionSummary(int k) {
    if (k == 7) {
        std::wstring r;
        if (!g_acts.empty() && g_acts[0].kind == ACT_NOW)
            r = g_acts[0].task + L": " + g_acts[0].car;
        if (!g_places.empty())
            r += (r.empty() ? L"" : L" \u00B7 ") + T(L"{0} in the sale queue", {std::to_wstring(g_places.size())}) +
                 (g_paused ? L" (" + T(L"paused") + L")" : L"");
        return r;
    }
    if (k == 0) {
        size_t n = Chosen().size();
        return n ? T(L"{0} ticked", {std::to_wstring(n)}) : L"";
    }
    if (k == 1) {
        std::wstring r;
        int f = (int)SendMessageW(hTalk, CB_GETCURSEL, 0, 0);
        if (f > 0 && (IsOn(hBuying) || IsOn(hSelling))) {
            wchar_t t[128] = L"";
            SendMessageW(hTalk, CB_GETLBTEXT, f, (LPARAM)t);
            r = T(L"Negotiations:") + L" " + t +
                (IsOn(hBuying) && IsOn(hSelling) ? L"" : L" (" + T(IsOn(hBuying) ? L"Buying" : L"Selling") + L")");
        }
        if (IsOn(hSellSite) || IsOn(hSellOnline))
            r += (r.empty() ? L"" : L" \u00B7 ") + T(L"automatic sale");
        return r;
    }
    if (k == 4)
        return ScopeText(g_scope) + (IsOn(hShow) ? L" \u00B7 " + T(L"showroom") : L"");
    if (k == 5) {
        int m = SpawnModel();
        return m < 0 ? L"" : std::wstring(game::MODELS[m].brand) + L" " + game::MODELS[m].name;
    }
    if (k == 6)
        return L"";
    if (k == 2)
        return IsOn(hHold) ? T(L"time is held") : L"";
    int n = IsOn(hTablet) + IsOn(hTrucks) + IsOn(hEndless) + IsOn(hSoap) + IsOn(hAccel) + IsOn(hOdo) + IsOn(hSafes) +
            IsOn(hPicks) + IsOn(hUnlock) + (g_times[0] > 1) + (g_times[1] > 1) + (g_times[2] > 1) + (g_times[3] > 1) +
            (g_times[4] > 1);
    return n ? T(L"{0} active", {std::to_wstring(n)}) : L"";
}

std::wstring ScopeText(int i) {
    if (i == 0)
        return T(L"Ticked ({0})", {std::to_wstring(Chosen().size())});
    if (i == 1) {
        int n = 0;
        for (auto& c : g_snap.cars)
            n += c.lock == game::L_FREE && !c.service;
        return T(L"All ({0})", {std::to_wstring(n)});
    }
    std::wstring n = g_lastId.empty() ? L"" : NameById(g_lastId);
    return n.empty() ? T(L"Current/last vehicle: unknown") : T(g_sitting ? L"Current: {0}" : L"Last: {0}", {n});
}
