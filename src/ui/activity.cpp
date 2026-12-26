#include "ui/activity.h"

#include <windows.h>
#include <commctrl.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "core/job_state.h"
#include "core/jobs.h"
#include "core/pending_repairs.h"
#include "core/sale_queue.h"
#include "game/types.h"
#include "game/world.h"
#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/status.h"
#include "ui/theme.h"
#include "ui/vehicle_table.h"

void ActWidths(int w, int log) {
    int rest = w - GetSystemMetrics(SM_CXVSCROLL) - S(4), a = rest * 32 / 100, b = rest * 25 / 100;
    int to[3] = {a, b, rest - a - b};
    for (int i = 0; i < 3; i++)
        if (ListView_GetColumnWidth(g_activityControls.table, i) != to[i])
            ListView_SetColumnWidth(g_activityControls.table, i, to[i]);
    int t = std::max(S(100), log - S(58) - GetSystemMetrics(SM_CXVSCROLL) - S(4));
    if (ListView_GetColumnWidth(g_activityControls.log, 1) != t)
        ListView_SetColumnWidth(g_activityControls.log, 1, t);
}

std::vector<Act> g_acts;

static std::wstring PlanId(const Job& j) {
    return L"#" + std::to_wstring(j.n);
}

static const wchar_t* NowText() {  // what the running job is doing with its vehicle
    const Job& j = g_run.job;
    if (g_photo.shooting || (g_photo.active && (!g_run.repair || (g_run.queue.empty() && !g_photo.waiting.empty()))))
        return L"photos are being taken";
    if (j.spawn)
        return L"being created";
    if (j.sale)
        return j.mode == SALE_NEW    ? L"being put up for sale"
               : j.mode == SALE_EDIT ? L"ad is being changed"
                                     : L"being taken off sale";
    return j.zone >= 0 ? L"being teleported" : j.color >= 0 ? L"being painted" : L"being repaired";
}

static std::vector<Act> Activities() {
    std::vector<Act> r;
    const std::wstring job = g_run.busy ? JobName(g_run.job) : L"";
    if (g_run.busy && g_spawn.phase)
        r.push_back({ACT_NOW, L"", job, JobCars(g_run.job), T(NowText())});
    else if (g_run.busy) {
        std::wstring now = g_sale.active ? g_sale.id : g_photo.shooting ? g_photo.id : L"";
        auto add = [&](const std::wstring& id, const wchar_t* state) {
            r.push_back({r.empty() ? ACT_NOW : ACT_NEXT, id, job, NameById(id), T(r.empty() ? NowText() : state)});
        };
        if (!now.empty())
            add(now, L"");
        for (auto& id : g_run.queue)
            add(id, L"comes next");
        for (auto& p : g_photo.waiting)
            add(p.first, L"photos follow");
        if (r.empty())
            r.push_back({ACT_NOW, L"", job, JobCars(g_run.job), T(NowText())});  // the last vehicle
    }
    for (auto& p : g_lineup.jobs)
        r.push_back({ACT_PLAN, PlanId(p), JobName(p), JobCars(p), T(L"lined up")});
    std::vector<std::pair<int, const Waiting*>> queue;
    for (auto& w : g_saleQueue.waiting)
        if (auto p = g_saleQueue.places.find(w.id); p != g_saleQueue.places.end() && !g_run.ids.count(w.id))
            queue.push_back({p->second, &w});
    for (auto& [n, w] : queue) {
        game::Lock lock = game::L_WAITING;
        for (auto& c : g_table.snapshot.cars)
            if (c.id == w->id)
                lock = c.lock;
        int left = w->retry ? (int)(w->retry - GetTickCount()) : 0;
        r.push_back({ACT_WAITING, w->id, T(L"Sale queue") + L" " + std::to_wstring(n), NameById(w->id),
                     g_saleQueue.paused        ? T(L"paused")
                     : lock != game::L_WAITING ? T(game::W(game::LockText(lock)))
                     : left > 0 ? w->why + L" \u2013 " +
                                      T(L"next attempt in {0} min", {std::to_wstring((left + 59999) / 60000)})
                                : T(g_saleQueue.frontLoaded ? L"waiting for a free space"
                                                            : L"waiting until you are closer to the front parking")});
    }
    int stored = 0;
    std::wstring name;
    for (auto& c : g_table.snapshot.cars)
        if (c.garage && g_pending.count(c.id)) {
            stored++;
            name = c.name;
        }
    if (stored)
        r.push_back({ACT_READY, L"", T(L"Check the paint after the garage"),
                     stored == 1 ? name : T(L"{0} repaired vehicles", {std::to_wstring(stored)}),
                     T(L"waiting until they are driven out")});

    const struct {
        HWND h;
        const wchar_t *task, *state;
    } extras[] = {{g_tradeControls.sellSite, L"Sell to customers on site automatically", L"waiting for customers"},
                  {g_tradeControls.sellOnline, L"Sell to online customers automatically", L"waiting for customers"},
                  {g_showroomControls.keepFull, L"Keep the showroom full", L"waiting for a free space"},
                  {g_extraControls.trucks, L"Load and unload delivery trucks at once", L"waiting for a truck"},
                  {g_extraControls.safes, L"Take safes from vehicles into the inventory", L"waiting for a safe"}};

    for (auto& x : extras)
        if (IsOn(x.h))
            r.push_back({ACT_READY, L"", T(x.task), L"", T(x.state)});
    if (r.empty())
        r.push_back({ACT_READY, L"", T(L"Nothing to do"), L"", L""});
    return r;
}

static std::vector<std::wstring> ChosenActs(int kind) {  // the selected vehicles of the sale queue or lined up jobs
    std::vector<std::wstring> r;
    for (int i = -1;
         (i = ListView_GetNextItem(g_activityControls.table, i, LVNI_SELECTED)) >= 0 && i < (int)g_acts.size();)
        if (g_acts[i].kind == kind)
            r.push_back(g_acts[i].id);
    return r;
}

void ShowActButtons() {
    auto enable = [](int id, bool on) {
        HWND h = GetDlgItem(g_window.content, id);
        if (!!IsWindowEnabled(h) != on)
            EnableWindow(h, on);
    };
    bool chosen = !ChosenActs(ACT_WAITING).empty() || !ChosenActs(ACT_PLAN).empty();
    enable(ID_QDROP, chosen);
    enable(ID_QFIRST, chosen);
    enable(ID_QPAUSE, !g_saleQueue.places.empty());
    std::wstring t = T(g_saleQueue.paused && !g_saleQueue.places.empty() ? L"Continue queue" : L"Pause queue");
    wchar_t old[64] = L"";
    HWND h = GetDlgItem(g_window.content, ID_QPAUSE);
    GetWindowTextW(h, old, 64);
    if (t != old) {
        SetWindowTextW(h, t.c_str());
        InvalidateRect(h, nullptr, FALSE);
    }
}

void ShowActivity() {
    static bool inside;
    if (inside || !g_activityControls.table)
        return;
    std::vector<Act> now = Activities();
    if (!std::equal(now.begin(), now.end(), g_acts.begin(), g_acts.end(), [](const Act& a, const Act& b) {
            return a.kind == b.kind && a.id == b.id && a.task == b.task && a.car == b.car && a.state == b.state;
        })) {
        inside = true;
        std::vector<std::wstring> chosen = ChosenActs(ACT_WAITING), plans = ChosenActs(ACT_PLAN);
        chosen.insert(chosen.end(), plans.begin(), plans.end());
        g_acts = now;
        int have = ListView_GetItemCount(g_activityControls.table), n = (int)now.size();
        while (have > n)
            ListView_DeleteItem(g_activityControls.table, --have);
        for (int i = 0; i < n; i++) {
            if (i >= have) {
                LVITEMW it{};
                it.mask = LVIF_TEXT;
                it.iItem = i;
                it.pszText = (wchar_t*)L"";
                ListView_InsertItem(g_activityControls.table, &it);
            }
            SetCell(g_activityControls.table, i, 0, now[i].task);
            SetCell(g_activityControls.table, i, 1, now[i].car);
            SetCell(g_activityControls.table, i, 2, now[i].state);
            bool on = (now[i].kind == ACT_WAITING || now[i].kind == ACT_PLAN) &&
                      std::find(chosen.begin(), chosen.end(), now[i].id) != chosen.end();
            ListView_SetItemState(g_activityControls.table, i, on ? LVIS_SELECTED : 0, LVIS_SELECTED);
        }
        InvalidateRect(g_activityControls.table, nullptr, FALSE);
        InvalidateRect(g_window.sections[7], nullptr, FALSE);
        inside = false;
    }
    ShowActButtons();
}

void DropWaiting() {
    std::vector<std::wstring> ids = ChosenActs(ACT_WAITING), plans = ChosenActs(ACT_PLAN);
    std::wstring gone;
    for (auto& id : plans)
        for (size_t i = 0; i < g_lineup.jobs.size(); i++)
            if (PlanId(g_lineup.jobs[i]) == id) {
                gone += (gone.empty() ? L"" : L", ") + JobName(g_lineup.jobs[i]);
                g_lineup.jobs.erase(g_lineup.jobs.begin() + i);
                break;
            }
    if (!gone.empty())
        Status(T(L"No longer lined up: {0}.", {gone}));
    if (ids.empty())
        return;
    std::wstring name = NameById(ids[0]);
    for (auto& id : ids)
        Unqueue(id);
    Fill(Checked());
    Status(ids.size() == 1 ? T(L"{0} is no longer in the sale queue.", {name})
                           : T(L"{0} vehicles removed from the sale queue.", {std::to_wstring(ids.size())}));
}

void FirstWaiting() {
    std::vector<std::wstring> plans = ChosenActs(ACT_PLAN);
    std::stable_partition(g_lineup.jobs.begin(), g_lineup.jobs.end(), [&](const Job& j) {
        return std::find(plans.begin(), plans.end(), PlanId(j)) != plans.end();
    });
    std::vector<std::wstring> ids = ChosenActs(ACT_WAITING);
    if (ids.empty())
        return;
    auto chosen = [&](const Waiting& w) { return std::find(ids.begin(), ids.end(), w.id) != ids.end(); };
    for (auto& w : g_saleQueue.waiting)
        if (chosen(w))
            w.retry = 0;
    std::stable_partition(g_saleQueue.waiting.begin(), g_saleQueue.waiting.end(), chosen);
    QueueChanged();
    Fill(Checked());
}
