#include "core/jobs.h"

#include <windows.h>
#include <commctrl.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "core/app.h"
#include "core/pending_repairs.h"
#include "core/polling.h"
#include "core/sale_job.h"
#include "core/sale_queue.h"
#include "core/spawn_job.h"
#include "game/area_loading.h"
#include "game/paint.h"
#include "game/photo.h"
#include "game/repair.h"
#include "game/sale_ads.h"
#include "game/spawn.h"
#include "game/teleport.h"
#include "game/vehicles.h"
#include "game/world.h"
#include "lang/lang.h"
#include "ui/activity.h"
#include "ui/controls.h"
#include "ui/format.h"
#include "ui/layout.h"
#include "ui/spawn_options.h"
#include "ui/status.h"
#include "ui/vehicle_table.h"
#include "ui/zone_lists.h"

void ReleaseVehicle(const std::wstring& id, bool untick) {  // untick: for good
    g_run.ids.erase(id);
    if (untick)
        g_run.ticks.erase(id);
    Fill(Checked());
}

// End of the last job: the ticks come back, unless others have been set meanwhile
static void ReleaseAll() {
    g_run.ids.clear();
    std::set<std::wstring> keep = Checked();
    if (!g_lineup.jobs.empty()) {
        Fill(keep);
        return;
    }
    Fill(keep.empty() ? g_run.ticks : keep);
    g_run.ticks.clear();
}

void DropFromJobs(const std::wstring& id) {
    auto drop = [&](auto& ids) {
        size_t n = ids.size();
        ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
        return n - ids.size();
    };
    if (size_t n = drop(g_run.queue)) {
        g_run.total -= (int)n;
        g_run.ids.erase(id);
    }
    g_photo.waiting.erase(
        std::remove_if(g_photo.waiting.begin(), g_photo.waiting.end(), [&](auto& p) { return p.first == id; }),
        g_photo.waiting.end());
    for (auto& p : g_lineup.jobs)
        drop(p.ids);
    g_lineup.jobs.erase(std::remove_if(g_lineup.jobs.begin(), g_lineup.jobs.end(),
                                       [](const Job& p) { return !p.spawn && p.ids.empty(); }),
                        g_lineup.jobs.end());
    g_run.ticks.erase(id);
}

static void Busy(bool b) {
    g_run.busy = b;
    EnableWindow(GetDlgItem(g_window.content, ID_RELOAD), !b);
    ShowWindow(g_window.cancel, b ? SW_SHOW : SW_HIDE);
    ShowWindow(g_window.progress, b ? SW_SHOW : SW_HIDE);
    BarLayout();
}

std::wstring JobName(const Job& j) {
    if (j.spawn)
        return T(L"Spawn a vehicle");
    if (j.sale)
        return T(j.automatic           ? L"Sale queue"
                 : j.mode == SALE_NEW  ? L"Put up for sale"
                 : j.mode == SALE_EDIT ? L"Change ad"
                                       : L"Take off sale");
    if (j.zone >= 0)
        return T(L"Teleport") + L": " + ZoneName(j.zone);
    if (j.color >= 0)
        return T(L"Change color") + L": " + T(game::COLORS[j.color].name);
    return T(j.repair ? L"Care and repair" : L"Take photos");
}

std::wstring JobCars(const Job& j) {
    if (j.spawn)
        return std::wstring(game::MODELS[j.model].brand) + L" " + game::MODELS[j.model].name;
    return j.ids.size() == 1 ? NameById(j.ids[0]) : T(L"{0} vehicles", {std::to_wstring(j.ids.size())});
}

// Fills ids with the vehicles chosen under "Apply to". For all vehicles, question gets the number and asks first.
static bool Collect(std::vector<std::wstring>& ids, const std::function<std::wstring(size_t)>& question,
                    bool ads = false) {
    auto fits = [&](const game::Car& c) { return ads ? HasAd(c) : Editable(c); };
    std::set<std::wstring> sel = Chosen();
    if (!Refresh(true))
        return false;
    if (g_layout.scope == CURRENT) {
        if (g_current.id.empty()) {
            Status(T(L"No vehicle known yet. Get into the vehicle once while the trainer is running."));
            return false;
        }
        const game::Car* car = nullptr;
        for (auto& c : g_table.snapshot.cars)
            if (c.id == g_current.id)
                car = &c;
        if (!car) {
            Status(T(L"The last vehicle no longer exists in this save."));
            return false;
        }
        if (ads && car->lock == game::L_FREE) {
            Status(T(L"None of the chosen vehicles is for sale."));
            return false;
        }
        if (!fits(*car)) {
            Status(T(L"This vehicle is not touched: ") + T(game::W(game::LockText(car->lock))));
            return false;
        }
        ids.push_back(g_current.id);
    } else
        for (auto& c : g_table.snapshot.cars)
            if (fits(c) && (g_layout.scope == ALL ? !c.service : sel.count(c.id) > 0))
                ids.push_back(c.id);
    if (ids.empty() && (ads || (g_layout.scope == TICKED && !sel.empty()))) {
        Status(T(
            ads ? L"None of the chosen vehicles is for sale."
                : L"The ticked vehicles are for sale or waiting for it and are not touched. Change or remove their ads under \u00ABPut up for sale\u00BB."));
        return false;
    }
    if (ids.empty()) {
        Status(T(g_layout.scope == ALL ? L"No editable vehicle found." : L"Tick at least one vehicle on the left."));
        return false;
    }
    if (g_layout.scope == ALL) {  // a running job goes on meanwhile
        int a = MessageBoxW(g_window.main, question(ids.size()).c_str(), T(L"All vehicles").c_str(),
                            MB_OKCANCEL | MB_ICONQUESTION);
        RedrawWindow(g_window.content, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        if (a != IDOK)
            return false;
    }
    return true;
}

static void Run(const Job& j, bool follows) {  // follows: comes right after another job
    g_run.job = j;
    g_run.queue.assign(j.ids.begin(), j.ids.end());
    g_photo.waiting.clear();
    g_run.autoText.clear();
    g_sale.id.clear();
    g_spawn.id.clear();
    g_run.zone = j.zone;
    g_run.color = j.color;
    g_photo.active = j.photo;
    g_run.repair = j.repair;
    g_run.options = j.opt;
    g_sale.active = j.sale;
    g_sale.automatic = j.automatic;
    g_sale.mode = j.mode;
    g_sale.options = j.ad;
    g_sale.park = j.park;
    g_sale.photos = j.photos;
    g_spawn.phase = j.spawn;
    g_spawn.model = j.model;
    g_spawn.color = j.newColor;
    g_spawn.zone = j.newZone;
    g_photo.shooting = g_sale.stop = g_run.areaReady = false;
    g_photo.done = g_photo.failed = 0;
    if (j.spawn)
        Log("Spawn: %ls %ls, color %d, area %d", game::MODELS[j.model].brand, game::MODELS[j.model].name, j.newColor,
            j.newZone);
    else if (j.automatic)
        Log("Sale queue: %d waiting", (int)g_saleQueue.places.size());
    else if (j.sale)
        Log("Sale: %d vehicles, mode %d, range %d", (int)j.ids.size(), j.mode, j.ad.range);
    else if (j.zone >= 0)
        Log("Teleport: %d vehicles to area %d", (int)j.ids.size(), j.zone);
    else if (j.color >= 0)
        Log("Paint: %d vehicles, color %d", (int)j.ids.size(), j.color);
    else
        Log("Start: %d vehicles, photos %d, parts mode %d, wash %d body %d repair %d plates %d fuel %d mileage %d",
            (int)j.ids.size(), j.photo, j.opt.parts, j.opt.wash, j.opt.body, j.opt.repair, j.opt.plates, j.opt.fuel,
            j.opt.mileage);
    g_run.total = (int)j.ids.size();
    g_run.changed = g_run.skipped = g_run.failed = g_sale.queued = 0;
    g_run.valueChange = 0;
    if (follows)
        for (auto& id : j.ids)
            g_run.results.erase(id);
    else if (!j.automatic)
        g_run.results.clear();  // the sale queue leaves the results of the last job in the table
    SendMessageW(g_window.progress, PBM_SETRANGE32, 0, j.spawn ? 3 : g_run.total * (1 + (j.photo && !j.sale)));
    SendMessageW(g_window.progress, PBM_SETPOS, 0, 0);
    g_run.ids = std::set<std::wstring>(j.ids.begin(), j.ids.end());
    if (j.automatic)
        Untick(j.ids);
    else
        Fill(Checked());
    Busy(true);
    KillTimer(g_window.main, TM_AFTER);
    SetTimer(g_window.main, TM_STEP, 50, nullptr);
}

static void Submit(Job j) {  // starts the job, or lines it up behind the others
    j.n = ++g_lineup.lastNumber;
    if (!j.spawn)
        Untick(j.ids);
    if (!g_run.busy && g_lineup.jobs.empty()) {
        Run(j, false);
        return;
    }
    g_lineup.jobs.push_back(j);
    Status(T(L"Lined up: {0}, {1}.", {JobName(j), JobCars(j)}));
    ShowActivity();
}

void NextJob() {
    if (g_run.busy || g_lineup.jobs.empty() || g_photo.closeAfter)
        return;
    Job j = g_lineup.jobs.front();
    g_lineup.jobs.pop_front();
    Run(j, true);
}

void StartRepair() {
    Job j;
    game::Options& o = j.opt;
    int mode = (int)SendMessageW(g_editControls.parts, CB_GETCURSEL, 0, 0);
    o.parts = mode < 0 ? 0 : mode;
    o.wash = IsOn(g_editControls.wash);
    o.body = IsOn(g_editControls.body);
    o.repair = IsOn(g_editControls.repair);
    o.plates = IsOn(g_editControls.plates);
    o.fuel = IsOn(g_editControls.fuel);
    o.mileage = IsOn(g_editControls.mileage);
    bool photo = IsOn(g_editControls.photos),
         repair = o.wash || o.body || o.repair || o.plates || o.fuel || o.mileage || o.parts != game::PARTS_KEEP;
    if (!photo && !repair) {
        Status(T(L"Choose at least one thing to do."));
        return;
    }
    if (o.parts >= game::PARTS_SPORT && !g_table.snapshot.dlc) {
        Status(T(L"Sport and race parts belong to the tuning DLC, which is not active here."));
        return;
    }
    if (!Collect(j.ids, [&](size_t n) {
            std::wstring t = T(
                L"Edit {0} vehicles?\n\nVehicles that are for sale are not touched. Tow truck and tow transporter are left out.",
                {std::to_wstring(n)});
            if (o.parts != game::PARTS_KEEP)
                t += T(L"\nInstalled parts are replaced and not returned to storage.");
            if (o.mileage)
                t += T(L"\nThe mileage is set to 0.");
            if (photo)
                t += T(L"\nPhotos take a few seconds per vehicle and replace the old ones.");
            return t;
        }))
        return;
    j.photo = photo;
    j.repair = repair;
    Submit(j);
}

void StartTeleport() {
    Job j;
    int i = (int)SendMessageW(g_editControls.zone, CB_GETCURSEL, 0, 0);
    j.zone = i >= 0 && i < (int)g_zones.teleport.size() ? g_zones.teleport[i] : 0;
    if (!Collect(j.ids, [&](size_t n) {
            return T(L"Teleport {0} vehicles to \u00AB{1}\u00BB?", {std::to_wstring(n), ZoneName(j.zone)});
        }))
        return;
    if (j.zone == game::ZONE_POSITION && j.ids.size() > 1) {
        Status(T(L"Only one vehicle fits at your position. Tick just one."));
        return;
    }
    Submit(j);
}

void StartPaint() {
    Job j;
    j.color = (int)SendMessageW(g_editControls.color, CB_GETCURSEL, 0, 0);
    if (j.color < 0)
        return;
    if (Collect(j.ids, [&](size_t n) {
            return T(L"Paint {0} vehicles {1}?", {std::to_wstring(n), T(game::COLORS[j.color].name)});
        }))
        Submit(j);
}

void StartSale(int mode) {
    int range = (int)SendMessageW(g_adControls.range, CB_GETCURSEL, 0, 0);
    if (range < 0)
        return;
    Job j;
    j.sale = true;
    j.mode = mode;
    j.ad.range = range;
    wchar_t own[16] = L"";
    GetWindowTextW(g_adControls.price, own, 16);
    j.ad.own = _wtof(own);
    if (mode != SALE_REMOVE && range == game::PRICE_OWN && j.ad.own < 1) {
        Status(T(L"Enter a price first"));
        SetFocus(g_adControls.price);
        return;
    }
    if (mode == SALE_NEW && range == game::PRICE_KEEP) {
        Status(T(L"A new ad needs a price"));
        return;
    }
    j.ad.fixed = IsOn(g_adControls.fixed);
    j.ad.leasing = IsOn(g_adControls.leasing);
    j.ad.online = IsOn(g_adControls.online);
    j.ad.warranty = IsOn(g_adControls.warranty);
    j.park = IsOn(g_adControls.park);
    j.photos = IsOn(g_adControls.photos);
    if (Collect(
            j.ids,
            [&](size_t n) {
                return T(mode == SALE_NEW    ? L"Put {0} vehicles up for sale?"
                         : mode == SALE_EDIT ? L"Change the ads of {0} vehicles?"
                                             : L"Take {0} vehicles off sale?",
                         {std::to_wstring(n)});
            },
            mode != SALE_NEW))
        Submit(j);
}

void StartQueued(const std::wstring& id) {
    Waiting* w = FindWaiting(id);
    if (g_run.busy || !g_lineup.jobs.empty() || !w)
        return;
    Job j;
    j.sale = j.automatic = j.park = true;
    j.mode = SALE_NEW;
    j.ad = w->opt;
    j.photos = w->photos;
    j.ids = {id};
    Run(j, false);
}

void StartSpawn() {
    Job j;
    j.model = SpawnModel();
    int i = (int)SendMessageW(g_spawnControls.zone, CB_GETCURSEL, 0, 0);
    if (j.model < 0)
        return;
    j.spawn = 1;
    j.newColor = (int)SendMessageW(g_spawnControls.color, CB_GETCURSEL, 0, 0);
    j.newZone = i >= 0 && i < (int)g_zones.spawn.size() ? g_zones.spawn[i] : 0;
    Submit(j);
}

static std::wstring FirstProblem(const wchar_t* prefix) {
    std::wstring p = T(prefix);
    for (auto& r : g_run.results)
        if (size_t at = r.second.find(p); at != r.second.npos && std::find(g_run.job.ids.begin(), g_run.job.ids.end(),
                                                                           r.first) != g_run.job.ids.end()) {
            std::wstring s = L" " + NameById(r.first) + L": " + r.second.substr(at + p.size());
            return s.back() == L'.' ? s : s + L".";
        }
    return L"";
}

void Finish(const wchar_t* head) {
    if (g_spawn.phase == 2 && !g_spawn.id.empty()) {
        Status(T(L"The vehicle is already there. It is only being finished \u2026"));
        return;
    }
    if (g_photo.shooting) {
        g_sale.stop = true;
        g_run.queue.clear();
        g_photo.waiting.clear();
        Status(T(L"Cancelled. The current pictures are finished first \u2026"));
        return;
    }
    if (!g_sale.automatic)
        g_poll.resultAt = GetTickCount() | 1;
    g_saleQueue.checkedAt = GetTickCount();  // time for everything else before the queue goes on
    if (g_run.zone >= 0 || g_sale.active || g_spawn.phase)
        RunOnMain([] { game::ReleaseAreaLater(); }, 2000);
    KillTimer(g_window.main, TM_STEP);
    g_run.queue.clear();
    Busy(false);
    if (!g_lineup.jobs.empty())
        SetTimer(g_window.main, TM_NEXT, 50, nullptr);
    ReleaseAll();
    Refresh(true);
    std::wstring shots = g_photo.active ? L" " +
                                              T(L"Photos: {0} vehicles, {1} not.",
                                                {std::to_wstring(g_photo.done), std::to_wstring(g_photo.failed)}) +
                                              (g_photo.failed ? FirstProblem(L"no photos: ") : L"")
                                        : L"";
    bool repaired = g_run.repair;
    g_photo.active = false;
    g_photo.waiting.clear();
    if (g_spawn.phase) {
        g_spawn.phase = 0;
        Status(T(head));
        SetTimer(g_window.main, TM_AFTER, 7000, nullptr);
        return;
    }
    if (g_sale.automatic) {
        if (!g_sale.id.empty() && !g_saleQueue.paused) {
            g_run.autoText = T(L"{0} stays in the sale queue: ", {NameById(g_sale.id)}) + T(head);
            Postpone(g_sale.id, T(head));
        }
        g_sale.active = g_sale.automatic = false;
        g_sale.id.clear();
        Report(g_saleQueue.paused ? T(L"The sale queue is paused.") : g_run.autoText);
        SetTimer(g_window.main, TM_AFTER, 3000, nullptr);
        return;
    }
    if (g_sale.active) {
        g_sale.active = false;
        g_sale.id.clear();
        Report(T(g_sale.mode == SALE_NEW    ? L"{0}: {1} vehicles put up for sale, {2} not."
                 : g_sale.mode == SALE_EDIT ? L"{0}: {1} ads changed, {2} not."
                                            : L"{0}: {1} vehicles taken off sale, {2} not.",
                 {T(head), std::to_wstring(g_run.changed), std::to_wstring(g_run.failed)}) +
               (g_sale.queued ? L" " + T(L"Waiting for a free space: {0}.", {std::to_wstring(g_sale.queued)}) : L"") +
               FirstProblem(g_sale.mode == SALE_NEW ? L"not for sale: " : L"failed: "));
        SetTimer(g_window.main, TM_AFTER, 3000, nullptr);
        return;
    }
    if (g_run.color >= 0) {
        Report(T(L"{0}: {1} vehicles painted {2}, {3} already had this color, {4} not possible.",
                 {T(head), std::to_wstring(g_run.changed), T(game::COLORS[g_run.color].name),
                  std::to_wstring(g_run.skipped), std::to_wstring(g_run.failed)}) +
               FirstProblem(L"not painted: "));
        g_run.color = -1;
        SetTimer(g_window.main, TM_AFTER, 3000, nullptr);
        return;
    }
    if (g_run.zone < 0 && !repaired) {
        Report(T(head) + L"." + shots);
        SetTimer(g_window.main, TM_AFTER, 3000, nullptr);
        return;
    }
    if (g_run.zone >= 0) {
        Report(T(L"{0}: {1} vehicles teleported, {2} not moved.",
                 {T(head), std::to_wstring(g_run.changed), std::to_wstring(g_run.failed + g_run.skipped)}) +
               FirstProblem(L"not moved: "));
        g_run.zone = -1;
        SetTimer(g_window.main, TM_AFTER, 3000, nullptr);
        return;
    }
    Report(T(L"{0}: {1} edited, {2} unchanged or locked, {3} with errors. Value change: {4}.",
             {T(head), std::to_wstring(g_run.changed), std::to_wstring(g_run.skipped), std::to_wstring(g_run.failed),
              Signed(g_run.valueChange)}) +
           (shots.empty() ? L" " + T(L"The game updates the paint after a few seconds.") : shots));
    SetTimer(g_window.main, TM_AFTER, 7000, nullptr);
}

std::wstring ResultText(const game::Result& r) {
    using R = game::Result;
    if (r.kind == R::LOCKED)
        return T(game::W(game::LockText(r.lock)));
    if (r.kind == R::FAILED)
        return T(L"failed: ") + game::W(r.err);
    std::wstring s =
        r.kind == R::PARTIAL ? T(L"partly done: ") + game::W(r.err) : T(r.kind == R::DONE ? L"done" : L"nothing to do");
    if (std::llround(r.after - r.before))
        s += L", " + T(L"value") + L" " + Signed(r.after - r.before);
    if (r.washLater)
        s += L", " + T(L"wash follows after driving out");
    if (r.noParts)
        s += L", " + T(L"parts not possible for this model");
    return s;
}

void Step() {
    KillTimer(g_window.main, TM_STEP);
    if (g_spawn.phase) {
        SpawnStep();
        return;
    }
    if (g_sale.active) {
        SaleStep();
        return;
    }
    std::wstring& shot = g_photo.id;
    auto photoResult = [&](bool ok, const std::wstring& why) {
        (ok ? g_photo.done : g_photo.failed)++;
        g_photo.shooting = false;
        std::wstring& text = g_run.results[shot];  // NOLINT(clang-analyzer-core.CallAndMessage): shot is set
        text += (text.empty() ? L"" : L", ") + (ok ? T(L"photographed") : T(L"no photos: ") + why);
        ReleaseVehicle(shot);
        SendMessageW(g_window.progress, PBM_SETPOS, g_run.total + g_photo.done + g_photo.failed, 0);
        SetTimer(g_window.main, TM_STEP, 300, nullptr);
    };
    if (g_photo.shooting) {
        game::PhotoState st = game::PHOTO_FAILED;
        std::string err;
        if (!RunOnMain([&] { st = game::PhotoStep(err); })) {
            SetTimer(g_window.main, TM_STEP, 1000, nullptr);
            return;
        }
        if (st == game::PHOTO_BUSY)
            SetTimer(g_window.main, TM_STEP, 100, nullptr);
        else
            photoResult(st == game::PHOTO_DONE, T(game::W(err)));
        return;
    }
    if (g_run.queue.empty() && !g_photo.waiting.empty()) {
        shot = g_photo.waiting.front().first;
        int wait = (int)(g_photo.waiting.front().second - GetTickCount());
        Status(T(L"Photographing {0} ({1} of {2}) \u2026",
                 {NameById(shot), std::to_wstring(g_photo.done + g_photo.failed + 1),
                  std::to_wstring(g_photo.done + g_photo.failed + (int)g_photo.waiting.size())}));
        if (wait > 0) {
            SetTimer(g_window.main, TM_STEP, std::min(wait, 1000), nullptr);
            return;
        }
        g_photo.waiting.pop_front();
        Log("Photo %s [%s]", game::A(NameById(shot)).c_str(), game::A(shot).c_str());
        game::Result r;
        if (!RunOnMain([&] { r = game::PhotoBegin(shot); })) {
            g_photo.failed++;
            Finish(L"Cancelled, the game is not responding");
            return;
        }
        if (r.kind == game::Result::DONE) {
            g_photo.shooting = true;
            SetTimer(g_window.main, TM_STEP, 100, nullptr);
        } else
            photoResult(false, T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err)));
        return;
    }
    if (g_run.queue.empty()) {
        Finish(L"Finished");
        return;
    }
    if (!g_run.repair && g_photo.active) {
        for (auto& q : g_run.queue)
            g_photo.waiting.push_back({q, GetTickCount() + PaintWait(q)});
        g_run.queue.clear();
        SetTimer(g_window.main, TM_STEP, 10, nullptr);
        return;
    }
    if (g_run.zone >= 0 && !g_run.areaReady) {  // the destination may have to be loaded first
        game::AreaState st = game::AREA_FAILED;
        std::string err;
        int zone = g_run.zone;
        if (!RunOnMain([&] { st = game::PrepareArea(zone, err); })) {
            g_run.failed += (int)g_run.queue.size();
            Finish(L"Cancelled, the game is not responding");
            return;
        }
        if (st == game::AREA_WAIT) {
            Status(T(L"Loading the destination \u2026"));
            SetTimer(g_window.main, TM_STEP, 250, nullptr);
            return;
        }
        if (st == game::AREA_FAILED) {
            for (auto& q : g_run.queue)
                g_run.results[q] = T(L"not moved: ") + T(game::W(err));
            g_run.failed += (int)g_run.queue.size();
            Finish(L"Finished");
            return;
        }
        g_run.areaReady = true;
    }
    std::wstring id = g_run.queue.front(), name = NameById(id);
    g_run.queue.pop_front();
    Status(T(L"Working on {0} ({1} of {2}) \u2026",
             {name, std::to_wstring(g_run.total - g_run.queue.size()), std::to_wstring(g_run.total)}));
    Log("%s [%s]", game::A(name).c_str(), game::A(id).c_str());
    game::Result r;
    if (g_run.zone >= 0) {
        int zone = g_run.zone;
        if (!RunOnMain([&] { r = game::Teleport(id, zone); })) {
            g_run.failed++;
            Finish(L"Cancelled, the game is not responding");
            return;
        }
        static std::wstring wet;
        static DWORD since;  // repaired just before: the garage has to wait for the paint
        if (r.err == "The game is still updating the paint. Try again in a few seconds" &&
            (wet != id || GetTickCount() - since < 20000)) {
            if (wet != id) {
                wet = id;
                since = GetTickCount();
            }
            g_run.queue.push_front(id);
            Status(T(L"{0}: waiting for the paint \u2026", {name}));
            SetTimer(g_window.main, TM_STEP, 3000, nullptr);
            return;
        }
        wet.clear();
        bool ok = r.kind == game::Result::DONE;
        (ok ? g_run.changed : g_run.failed)++;
        if (r.kind == game::Result::UNCHANGED) {
            g_run.failed--;
            g_run.skipped++;
        }
        g_run.results[id] =
            r.kind == game::Result::UNCHANGED ? T(L"already there")
            : ok ? T(L"teleported")
                 : T(L"not moved: ") + T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err));
        ReleaseVehicle(id);
        SendMessageW(g_window.progress, PBM_SETPOS, g_run.total - g_run.queue.size(), 0);
        SetTimer(g_window.main, TM_STEP, 700, nullptr);
        return;
    }
    if (g_run.color >= 0) {
        int color = g_run.color;
        if (!RunOnMain([&] { r = game::Repaint(id, color); })) {
            g_run.failed++;
            Finish(L"Cancelled, the game is not responding");
            return;
        }
        (r.kind == game::Result::DONE        ? g_run.changed
         : r.kind == game::Result::UNCHANGED ? g_run.skipped
                                             : g_run.failed)++;
        if (r.kind == game::Result::DONE)
            g_painted[id] = GetTickCount();
        g_run.results[id] =
            r.kind == game::Result::DONE ? T(L"painted")
            : r.kind == game::Result::UNCHANGED
                ? T(L"already has this color")
                : T(L"not painted: ") + T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err));
        ReleaseVehicle(id);
        SendMessageW(g_window.progress, PBM_SETPOS, g_run.total - g_run.queue.size(), 0);
        SetTimer(g_window.main, TM_STEP, 200, nullptr);
        return;
    }
    game::Options o = g_run.options;
    bool notify =
        g_run.total <= 3 && std::find(g_poll.scoreIds.begin(), g_poll.scoreIds.end(), id) == g_poll.scoreIds.end();
    if (!RunOnMain([&] {
            if (notify)
                game::ScoreCheck(id, true);
            r = game::Improve(id, o);
        })) {
        g_run.failed++;
        Finish(L"Cancelled, the game is not responding");
        return;
    }
    g_run.results[id] = ResultText(r);
    if (r.kind != game::Result::LOCKED && r.kind != game::Result::UNCHANGED)
        g_painted[id] = GetTickCount();
    if (g_photo.active && r.kind != game::Result::LOCKED)
        g_photo.waiting.push_back(
            {id, GetTickCount() + (r.kind == game::Result::UNCHANGED ? 0 : 3000)});  // released after the photos
    else
        ReleaseVehicle(id);
    if (r.kind == game::Result::PARTIAL || r.kind == game::Result::FAILED) {
        g_run.failed++;
        if (!r.err.empty())
            Log("  %s", r.err.c_str());
    } else if (r.kind == game::Result::DONE || r.washLater)
        g_run.changed++;
    else
        g_run.skipped++;
    g_run.valueChange += r.after - r.before;
    if (notify && r.kind == game::Result::DONE)
        g_poll.scoreIds.push_back(id);
    if (NameById(id).size() && r.kind != game::Result::LOCKED && InGarage(id))
        SetPending(id, (o.wash ? 1 : 0) | (o.body ? 2 : 0) | (o.repair ? 4 : 0));
    SendMessageW(g_window.progress, PBM_SETPOS, g_run.total - g_run.queue.size(), 0);
    SetTimer(g_window.main, TM_STEP, 400, nullptr);  // give the game some air between two vehicles
}
