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
#include "ui/connection.h"
#include "ui/controls.h"
#include "ui/format.h"
#include "ui/items.h"
#include "ui/layout.h"
#include "ui/sale_options.h"
#include "ui/status.h"
#include "ui/trading.h"
#include "ui/vehicle_table.h"

PollState g_poll;
CurrentVehicle g_current;
static DWORD g_nextPoll;

void Poll() {
    if (!Ready()) {
        WaitForSave();
        return;
    }
    DWORD now = GetTickCount();
    if ((int)(now - g_nextPoll) < 0)
        return;
    std::set<std::wstring> hands = g_own;
    hands.insert(g_run.ids.begin(), g_run.ids.end());
    for (auto& p : g_lineup.jobs)
        hands.insert(p.ids.begin(), p.ids.end());  // the automatic functions leave these vehicles alone
    game::PollIn in;
    in.odometer = IsOn(g_extraControls.odometer);
    for (auto& p : g_pending)
        in.pending.push_back(p.first);
    int f = (int)SendMessageW(g_tradeControls.talk, CB_GETCURSEL, 0, 0);
    in.factor = f >= 0 && f < 7 ? FACTORS[f] : 1;
    in.buying = IsOn(g_tradeControls.buying);
    in.selling = IsOn(g_tradeControls.selling);
    if (now - g_poll.typedAt > 600) {
        g_trading.sellMinimum = SellMinimum();
        HWND h[5] = {g_extraControls.reputation, g_extraControls.speed, g_extraControls.jump, g_extraControls.customers,
                     g_extraControls.trips};
        for (int i = 0; i < 5; i++)
            g_trading.times[i] = Times(h[i]);
        if (g_poll.typedAt) {
            g_poll.typedAt = 0;
            SaveSettings();
        }
    }  // not while a number is being typed
    in.extras.fuel = IsOn(g_extraControls.endlessFuel);
    in.extras.wash = IsOn(g_extraControls.strongWash);
    in.extras.accel = IsOn(g_extraControls.fullSpeed);
    in.extras.reputation = g_trading.times[0];
    in.extras.speed = g_trading.times[1];
    in.extras.jump = g_trading.times[2];
    in.extras.customers = g_trading.times[3];
    in.transport = g_trading.times[4];
    in.hold = IsOn(g_dealControls.hold);
    in.trucks = IsOn(g_extraControls.trucks);
    in.safe.take = IsOn(g_extraControls.safes);
    in.safe.keep = IsOn(g_extraControls.lockpicks);
    in.safe.instant = IsOn(g_extraControls.unlock);
    in.safe.locked = hands;
    bool typing = GetFocus() == g_tradeControls.minimum;  // no sales while the limit is being typed
    in.sell.onsite = IsOn(g_tradeControls.sellSite) && !typing;
    in.sell.online = IsOn(g_tradeControls.sellOnline) && !typing;
    in.sell.haggling = Haggling();
    in.sell.minimum = g_trading.sellMinimum;
    in.sell.locked = hands;
    in.show.on = IsOn(g_showroomControls.keepFull);
    in.show.order = std::max(0, (int)SendMessageW(g_showroomControls.order, CB_GETCURSEL, 0, 0));
    in.show.color = (int)SendMessageW(g_showroomControls.color, CB_GETCURSEL, 0, 0) - 1;
    in.show.model = g_showModel;
    in.show.locked = hands;
    in.track = !g_saleQueue.places.empty() && IsIconic(g_window.main);
    if (!g_run.busy && g_lineup.jobs.empty() && !g_saleQueue.places.empty() && now - g_saleQueue.checkedAt > 2000)
        for (auto& x : g_saleQueue.waiting)
            in.waiting.push_back(
                {x.id, !g_saleQueue.paused && !g_own.count(x.id) && (!x.retry || (int)(now - x.retry) >= 0)});
    in.live = !IsIconic(g_window.main) && now - g_poll.updatedAt > 2000;
    if (g_layout.open[6] && !IsIconic(g_window.main) && now - g_items.readAt > 3000) {
        in.items = Where();
        in.catalog = g_items.catalog.empty();
    }
    game::PollOut r;
    bool answered = RunOnMain([&] { r = game::Poll(in); }, 500);
    if (answered && !r.ok && !g_run.busy && SaveIsLoaded() == false) {  // back in the main menu
        SetLink(Link::NO_SAVE);
        ShowWaiting();
        return;
    }
    if (!answered || !r.ok) {
        g_nextPoll = GetTickCount() + 5000;
        return;
    }  // loading: check less often
    SetTimer(g_window.main, TM_POLL, r.talk.open ? 80 : 300, nullptr);
    if (r.money != g_trading.balance) {
        g_trading.balance = r.money;
        ShowBalance();
    }
    g_trading.deals = r.deals;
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
        g_items.readAt = GetTickCount();
        if (in.items == Where()) {
            g_items.list = r.items;
            FillItems();
        }
        if (!r.catalog.empty()) {
            g_items.catalog = r.catalog;
            FillNewItems();
        }
    }
    if (r.talk.accepted)
        Report(T(L"Negotiation: {0} is accepted.", {Num(r.talk.price)}));
    if (r.fresh) {
        g_poll.updatedAt = GetTickCount();
        LiveUpdate(r.snap);
    }
    bool sitting = !r.current.empty();
    if (sitting && r.current != g_current.id) {
        g_current.id = r.current;
        IniSet(L"LastVehicle", g_current.id);
        if (NameById(g_current.id).empty())
            Refresh(true);  // bought since the last refresh
    }
    g_current.sitting = sitting;
    ShowCurrent();
    if (r.odometerActive != g_current.odometerActive) {
        g_current.odometerActive = r.odometerActive;
        if (g_current.odometerActive) {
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
            g_run.results[id] = ResultText(res);
            Refresh(true);
            if (res.kind == game::Result::DONE)
                Report(T(L"Finished after leaving the garage: ") + NameById(id));
            SetTimer(g_window.main, TM_AFTER, 7000, nullptr);
        }
        break;  // one vehicle per check; g_pending may have changed
    }
    if (!r.queue.checked)
        return;
    g_saleQueue.checkedAt = now;
    g_saleQueue.frontLoaded = r.queue.loaded;
    for (auto& id : r.queue.posted)
        Unqueue(id);  // the player has posted the ad
    if (!r.queue.next.empty() && !GetCapture() && !g_itemControls.cell && !g_photo.closeAfter &&
        IsWindowEnabled(g_window.main))
        StartQueued(r.queue.next);  // not while a list, a menu or a question is open
}
