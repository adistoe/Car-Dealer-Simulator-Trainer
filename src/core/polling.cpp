#include "core/polling.h"

#include <windows.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "core/app.h"
#include "core/job_state.h"
#include "core/jobs.h"
#include "core/pending_repairs.h"
#include "core/sale_queue.h"
#include "core/settings.h"
#include "core/vehicle_locks.h"
#include "game/poll.h"
#include "game/repair.h"
#include "game/types.h"
#include "game/world.h"
#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/format.h"
#include "ui/items.h"
#include "ui/layout.h"
#include "ui/sale_options.h"
#include "ui/status.h"
#include "ui/trading.h"
#include "ui/vehicle_table.h"

DWORD g_live, g_resultAt;
DWORD g_typed;
std::wstring g_lastId;
bool g_sitting, g_odoActive;
std::vector<std::wstring> g_scoreIds;
static DWORD g_nextPoll;

void Poll() {
    DWORD now = GetTickCount();
    if ((int)(now - g_nextPoll) < 0)
        return;
    std::set<std::wstring> hands = g_own;
    hands.insert(g_job.begin(), g_job.end());
    for (auto& p : g_plans)
        hands.insert(p.ids.begin(), p.ids.end());  // the automatic functions leave these vehicles alone
    game::PollIn in;
    in.odometer = IsOn(hOdo);
    for (auto& p : g_pending)
        in.pending.push_back(p.first);
    int f = (int)SendMessageW(hTalk, CB_GETCURSEL, 0, 0);
    in.factor = f >= 0 && f < 7 ? FACTORS[f] : 1;
    in.buying = IsOn(hBuying);
    in.selling = IsOn(hSelling);
    if (now - g_typed > 600) {
        g_sellMin = SellMinimum();
        HWND h[5] = {hRep, hSpeed, hJump, hCrowd, hTrip};
        for (int i = 0; i < 5; i++)
            g_times[i] = Times(h[i]);
        if (g_typed) {
            g_typed = 0;
            SaveSettings();
        }
    }  // not while a number is being typed
    in.extras.fuel = IsOn(hEndless);
    in.extras.wash = IsOn(hSoap);
    in.extras.accel = IsOn(hAccel);
    in.extras.reputation = g_times[0];
    in.extras.speed = g_times[1];
    in.extras.jump = g_times[2];
    in.extras.customers = g_times[3];
    in.transport = g_times[4];
    in.hold = IsOn(hHold);
    in.trucks = IsOn(hTrucks);
    in.safe.take = IsOn(hSafes);
    in.safe.keep = IsOn(hPicks);
    in.safe.instant = IsOn(hUnlock);
    in.safe.locked = hands;
    bool typing = GetFocus() == hSellMin;  // no sales while the limit is being typed
    in.sell.onsite = IsOn(hSellSite) && !typing;
    in.sell.online = IsOn(hSellOnline) && !typing;
    in.sell.haggling = Haggling();
    in.sell.minimum = g_sellMin;
    in.sell.locked = hands;
    in.show.on = IsOn(hShow);
    in.show.order = std::max(0, (int)SendMessageW(hShowBy, CB_GETCURSEL, 0, 0));
    in.show.color = (int)SendMessageW(hShowColor, CB_GETCURSEL, 0, 0) - 1;
    in.show.model = g_showModel;
    in.show.locked = hands;
    in.track = !g_places.empty() && IsIconic(g_wnd);
    if (!g_busy && g_plans.empty() && !g_places.empty() && now - g_queueAt > 2000)
        for (auto& x : g_waiting)
            in.waiting.push_back({x.id, !g_paused && !g_own.count(x.id) && (!x.retry || (int)(now - x.retry) >= 0)});
    in.live = !IsIconic(g_wnd) && now - g_live > 2000;
    if (g_open[6] && !IsIconic(g_wnd) && now - g_itemsAt > 3000) {
        in.items = Where();
        in.catalog = g_catalog.empty();
    }
    game::PollOut r;
    if (!RunOnMain([&] { r = game::Poll(in); }, 500) || !r.ok) {
        g_nextPoll = GetTickCount() + 5000;
        return;
    }  // main menu or loading: check less often
    SetTimer(g_wnd, TM_POLL, r.talk.open ? 80 : 300, nullptr);
    if (r.money != g_balance) {
        g_balance = r.money;
        ShowBalance();
    }
    g_deals = r.deals;
    ShowDeals();
    if (!r.sales.empty())
        Refresh(true);
    ShowSales(r);
    ShowSafes(r.safe);
    if (!r.shown.empty()) {
        Report(T(L"Moved into the showroom: {0}.", {r.shown}));
        Refresh(true);
    }
    if (in.items >= 0) {
        g_itemsAt = GetTickCount();
        if (in.items == Where()) {
            g_items = r.items;
            FillItems();
        }
        if (!r.catalog.empty()) {
            g_catalog = r.catalog;
            FillNewItems();
        }
    }
    if (r.talk.accepted)
        Report(T(L"Negotiation: {0} is accepted.", {Num(r.talk.price)}));
    if (r.fresh) {
        g_live = GetTickCount();
        LiveUpdate(r.snap);
    }
    bool sitting = !r.current.empty();
    if (sitting && r.current != g_lastId) {
        g_lastId = r.current;
        IniSet(L"LastVehicle", g_lastId);
        if (NameById(g_lastId).empty())
            Refresh(true);  // bought since the last refresh
    }
    g_sitting = sitting;
    ShowCurrent();
    if (r.odometerActive != g_odoActive) {
        g_odoActive = r.odometerActive;
        if (g_odoActive) {
            Status(T(L"Odometer: rollback without wear is active."));
            Log("odometer: wear disabled");
        }
    }
    for (auto& p : g_pending)
        if (std::find(r.onMap.begin(), r.onMap.end(), p.first) == r.onMap.end())
            p.second.seen = 0;
    for (auto& id : r.onMap) {
        Pending& p = g_pending[id];
        if (!p.seen) {
            p.seen = now | 1;
            continue;
        }
        if (now - p.seen < 10000 || hands.count(id))
            continue;  // let the game finish restoring the vehicle first
        game::Options o;
        o.wash = p.flags & 1;
        o.body = p.flags & 2;
        o.repair = p.flags & 4;
        o.plates = o.fuel = false;
        game::Result res;
        Log("after garage [%s]", game::A(id).c_str());
        if (RunOnMain([&] { res = game::Improve(id, o); }) && res.kind != game::Result::LOCKED) {
            SetPending(id, 0);
            g_result[id] = ResultText(res);
            Refresh(true);
            if (res.kind == game::Result::DONE)
                Report(T(L"Finished after leaving the garage: ") + NameById(id));
            SetTimer(g_wnd, TM_AFTER, 7000, nullptr);
        }
        break;  // one vehicle per check; g_pending may have changed
    }
    if (!r.queue.checked)
        return;
    g_queueAt = now;
    g_frontLoaded = r.queue.loaded;
    for (auto& id : r.queue.posted)
        Unqueue(id);  // the player has posted the ad
    if (!r.queue.next.empty() && !GetCapture() && !hCell && !g_closing && IsWindowEnabled(g_wnd))
        StartQueued(r.queue.next);  // not while a list, a menu or a question is open
}
