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
    g_job.erase(id);
    if (untick)
        g_jobTicks.erase(id);
    Fill(Checked());
}

// End of the last job: the ticks come back, unless others have been set meanwhile
static void ReleaseAll() {
    g_job.clear();
    std::set<std::wstring> keep = Checked();
    if (!g_plans.empty()) {
        Fill(keep);
        return;
    }
    Fill(keep.empty() ? g_jobTicks : keep);
    g_jobTicks.clear();
}

void DropFromJobs(const std::wstring& id) {
    auto drop = [&](auto& ids) {
        size_t n = ids.size();
        ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
        return n - ids.size();
    };
    if (size_t n = drop(g_queue)) {
        g_total -= (int)n;
        g_job.erase(id);
    }
    g_photos.erase(std::remove_if(g_photos.begin(), g_photos.end(), [&](auto& p) { return p.first == id; }),
                   g_photos.end());
    for (auto& p : g_plans)
        drop(p.ids);
    g_plans.erase(
        std::remove_if(g_plans.begin(), g_plans.end(), [](const Job& p) { return !p.spawn && p.ids.empty(); }),
        g_plans.end());
    g_jobTicks.erase(id);
}

static void Busy(bool b) {
    g_busy = b;
    EnableWindow(GetDlgItem(g_content, ID_RELOAD), !b);
    ShowWindow(hCancel, b ? SW_SHOW : SW_HIDE);
    ShowWindow(hBar, b ? SW_SHOW : SW_HIDE);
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
static bool Collect(std::vector<std::wstring>& ids, std::function<std::wstring(size_t)> question, bool ads = false) {
    auto fits = [&](const game::Car& c) { return ads ? HasAd(c) : Editable(c); };
    std::set<std::wstring> sel = Chosen();
    if (!Refresh(true))
        return false;
    if (g_scope == CURRENT) {
        if (g_lastId.empty()) {
            Status(T(L"No vehicle known yet. Get into the vehicle once while the trainer is running."));
            return false;
        }
        const game::Car* car = nullptr;
        for (auto& c : g_snap.cars)
            if (c.id == g_lastId)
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
        ids.push_back(g_lastId);
    } else
        for (auto& c : g_snap.cars)
            if (fits(c) && (g_scope == ALL ? !c.service : sel.count(c.id) > 0))
                ids.push_back(c.id);
    if (ids.empty() && (ads || (g_scope == TICKED && !sel.empty()))) {
        Status(T(
            ads ? L"None of the chosen vehicles is for sale."
                : L"The ticked vehicles are for sale or waiting for it and are not touched. Change or remove their ads under \u00ABPut up for sale\u00BB."));
        return false;
    }
    if (ids.empty()) {
        Status(T(g_scope == ALL ? L"No editable vehicle found." : L"Tick at least one vehicle on the left."));
        return false;
    }
    if (g_scope == ALL) {  // a running job goes on meanwhile
        int a =
            MessageBoxW(g_wnd, question(ids.size()).c_str(), T(L"All vehicles").c_str(), MB_OKCANCEL | MB_ICONQUESTION);
        RedrawWindow(g_content, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        if (a != IDOK)
            return false;
    }
    return true;
}

static void Run(const Job& j, bool follows) {  // follows: comes right after another job
    g_now = j;
    g_queue.assign(j.ids.begin(), j.ids.end());
    g_photos.clear();
    g_autoText.clear();
    g_saleId.clear();
    g_spawnId.clear();
    g_zone = j.zone;
    g_color = j.color;
    g_photo = j.photo;
    g_repair = j.repair;
    g_opt = j.opt;
    g_sale = j.sale;
    g_saleAuto = j.automatic;
    g_saleMode = j.mode;
    g_saleOpt = j.ad;
    g_salePark = j.park;
    g_salePhotos = j.photos;
    g_spawn = j.spawn;
    g_spawnModel = j.model;
    g_spawnColor = j.newColor;
    g_spawnZone = j.newZone;
    g_shooting = g_saleStop = g_areaReady = false;
    g_shots = g_noShots = 0;
    if (j.spawn)
        Log("Spawn: %ls %ls, color %d, area %d", game::MODELS[j.model].brand, game::MODELS[j.model].name, j.newColor,
            j.newZone);
    else if (j.automatic)
        Log("Sale queue: %d waiting", (int)g_places.size());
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
    g_total = (int)j.ids.size();
    g_changed = g_skipped = g_failed = g_queued = 0;
    g_valueChange = 0;
    if (follows)
        for (auto& id : j.ids)
            g_result.erase(id);
    else if (!j.automatic)
        g_result.clear();  // the sale queue leaves the results of the last job in the table
    SendMessageW(hBar, PBM_SETRANGE32, 0, j.spawn ? 3 : g_total * (1 + (j.photo && !j.sale)));
    SendMessageW(hBar, PBM_SETPOS, 0, 0);
    g_job = std::set<std::wstring>(j.ids.begin(), j.ids.end());
    if (j.automatic)
        Untick(j.ids);
    else
        Fill(Checked());
    Busy(true);
    KillTimer(g_wnd, TM_AFTER);
    SetTimer(g_wnd, TM_STEP, 50, nullptr);
}

static void Submit(Job j) {  // starts the job, or lines it up behind the others
    j.n = ++g_planNo;
    if (!j.spawn)
        Untick(j.ids);
    if (!g_busy && g_plans.empty()) {
        Run(j, false);
        return;
    }
    g_plans.push_back(j);
    Status(T(L"Lined up: {0}, {1}.", {JobName(j), JobCars(j)}));
    ShowActivity();
}

void NextJob() {
    if (g_busy || g_plans.empty() || g_closing)
        return;
    Job j = g_plans.front();
    g_plans.pop_front();
    Run(j, true);
}

void StartRepair() {
    Job j;
    game::Options& o = j.opt;
    int mode = (int)SendMessageW(hParts, CB_GETCURSEL, 0, 0);
    o.parts = mode < 0 ? 0 : mode;
    o.wash = IsOn(hWash);
    o.body = IsOn(hBody);
    o.repair = IsOn(hRepair);
    o.plates = IsOn(hPlates);
    o.fuel = IsOn(hFuel);
    o.mileage = IsOn(hKm);
    bool photo = IsOn(hPhoto),
         repair = o.wash || o.body || o.repair || o.plates || o.fuel || o.mileage || o.parts != game::PARTS_KEEP;
    if (!photo && !repair) {
        Status(T(L"Choose at least one thing to do."));
        return;
    }
    if (o.parts >= game::PARTS_SPORT && !g_snap.dlc) {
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
    int i = (int)SendMessageW(hZone, CB_GETCURSEL, 0, 0);
    j.zone = i >= 0 && i < (int)g_zones.size() ? g_zones[i] : 0;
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
    j.color = (int)SendMessageW(hColor, CB_GETCURSEL, 0, 0);
    if (j.color < 0)
        return;
    if (Collect(j.ids, [&](size_t n) {
            return T(L"Paint {0} vehicles {1}?", {std::to_wstring(n), T(game::COLORS[j.color].name)});
        }))
        Submit(j);
}

void StartSale(int mode) {
    int range = (int)SendMessageW(hRange, CB_GETCURSEL, 0, 0);
    if (range < 0)
        return;
    Job j;
    j.sale = true;
    j.mode = mode;
    j.ad.range = range;
    wchar_t own[16] = L"";
    GetWindowTextW(hPrice, own, 16);
    j.ad.own = _wtof(own);
    if (mode != SALE_REMOVE && range == game::PRICE_OWN && j.ad.own < 1) {
        Status(T(L"Enter a price first"));
        SetFocus(hPrice);
        return;
    }
    if (mode == SALE_NEW && range == game::PRICE_KEEP) {
        Status(T(L"A new ad needs a price"));
        return;
    }
    j.ad.fixed = IsOn(hFixed);
    j.ad.leasing = IsOn(hLeasing);
    j.ad.online = IsOn(hOnline);
    j.ad.warranty = IsOn(hWarranty);
    j.park = IsOn(hSalePark);
    j.photos = IsOn(hSalePhotos);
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
    if (g_busy || !g_plans.empty() || !w)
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
    int i = (int)SendMessageW(hNewZone, CB_GETCURSEL, 0, 0);
    if (j.model < 0)
        return;
    j.spawn = 1;
    j.newColor = (int)SendMessageW(hNewColor, CB_GETCURSEL, 0, 0);
    j.newZone = i >= 0 && i < (int)g_newZones.size() ? g_newZones[i] : 0;
    Submit(j);
}

static std::wstring FirstProblem(const wchar_t* prefix) {
    std::wstring p = T(prefix);
    for (auto& r : g_result)
        if (size_t at = r.second.find(p);
            at != r.second.npos && std::find(g_now.ids.begin(), g_now.ids.end(), r.first) != g_now.ids.end()) {
            std::wstring s = L" " + NameById(r.first) + L": " + r.second.substr(at + p.size());
            return s.back() == L'.' ? s : s + L".";
        }
    return L"";
}

void Finish(const wchar_t* head) {
    if (g_spawn == 2 && !g_spawnId.empty()) {
        Status(T(L"The vehicle is already there. It is only being finished \u2026"));
        return;
    }
    if (g_shooting) {
        g_saleStop = true;
        g_queue.clear();
        g_photos.clear();
        Status(T(L"Cancelled. The current pictures are finished first \u2026"));
        return;
    }
    if (!g_saleAuto)
        g_resultAt = GetTickCount() | 1;
    g_queueAt = GetTickCount();  // time for everything else before the queue goes on
    if (g_zone >= 0 || g_sale || g_spawn)
        RunOnMain([] { game::ReleaseAreaLater(); }, 2000);
    KillTimer(g_wnd, TM_STEP);
    g_queue.clear();
    Busy(false);
    if (!g_plans.empty())
        SetTimer(g_wnd, TM_NEXT, 50, nullptr);
    ReleaseAll();
    Refresh(true);
    std::wstring shots =
        g_photo ? L" " + T(L"Photos: {0} vehicles, {1} not.", {std::to_wstring(g_shots), std::to_wstring(g_noShots)}) +
                      (g_noShots ? FirstProblem(L"no photos: ") : L"")
                : L"";
    bool repaired = g_repair;
    g_photo = false;
    g_photos.clear();
    if (g_spawn) {
        g_spawn = 0;
        Status(T(head));
        SetTimer(g_wnd, TM_AFTER, 7000, nullptr);
        return;
    }
    if (g_saleAuto) {
        if (!g_saleId.empty() && !g_paused) {
            g_autoText = T(L"{0} stays in the sale queue: ", {NameById(g_saleId)}) + T(head);
            Postpone(g_saleId, T(head));
        }
        g_sale = g_saleAuto = false;
        g_saleId.clear();
        Report(g_paused ? T(L"The sale queue is paused.") : g_autoText);
        SetTimer(g_wnd, TM_AFTER, 3000, nullptr);
        return;
    }
    if (g_sale) {
        g_sale = false;
        g_saleId.clear();
        Report(T(g_saleMode == SALE_NEW    ? L"{0}: {1} vehicles put up for sale, {2} not."
                 : g_saleMode == SALE_EDIT ? L"{0}: {1} ads changed, {2} not."
                                           : L"{0}: {1} vehicles taken off sale, {2} not.",
                 {T(head), std::to_wstring(g_changed), std::to_wstring(g_failed)}) +
               (g_queued ? L" " + T(L"Waiting for a free space: {0}.", {std::to_wstring(g_queued)}) : L"") +
               FirstProblem(g_saleMode == SALE_NEW ? L"not for sale: " : L"failed: "));
        SetTimer(g_wnd, TM_AFTER, 3000, nullptr);
        return;
    }
    if (g_color >= 0) {
        Report(T(L"{0}: {1} vehicles painted {2}, {3} already had this color, {4} not possible.",
                 {T(head), std::to_wstring(g_changed), T(game::COLORS[g_color].name), std::to_wstring(g_skipped),
                  std::to_wstring(g_failed)}) +
               FirstProblem(L"not painted: "));
        g_color = -1;
        SetTimer(g_wnd, TM_AFTER, 3000, nullptr);
        return;
    }
    if (g_zone < 0 && !repaired) {
        Report(T(head) + L"." + shots);
        SetTimer(g_wnd, TM_AFTER, 3000, nullptr);
        return;
    }
    if (g_zone >= 0) {
        Report(T(L"{0}: {1} vehicles teleported, {2} not moved.",
                 {T(head), std::to_wstring(g_changed), std::to_wstring(g_failed + g_skipped)}) +
               FirstProblem(L"not moved: "));
        g_zone = -1;
        SetTimer(g_wnd, TM_AFTER, 3000, nullptr);
        return;
    }
    Report(T(L"{0}: {1} edited, {2} unchanged or locked, {3} with errors. Value change: {4}.",
             {T(head), std::to_wstring(g_changed), std::to_wstring(g_skipped), std::to_wstring(g_failed),
              Signed(g_valueChange)}) +
           (shots.empty() ? L" " + T(L"The game updates the paint after a few seconds.") : shots));
    SetTimer(g_wnd, TM_AFTER, 7000, nullptr);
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

std::wstring g_shot;

void Step() {
    KillTimer(g_wnd, TM_STEP);
    if (g_spawn) {
        SpawnStep();
        return;
    }
    if (g_sale) {
        SaleStep();
        return;
    }
    std::wstring& shot = g_shot;
    auto photoResult = [&](bool ok, const std::wstring& why) {
        (ok ? g_shots : g_noShots)++;
        g_shooting = false;
        std::wstring& text = g_result[shot];
        text += (text.empty() ? L"" : L", ") + (ok ? T(L"photographed") : T(L"no photos: ") + why);
        ReleaseVehicle(shot);
        SendMessageW(hBar, PBM_SETPOS, g_total + g_shots + g_noShots, 0);
        SetTimer(g_wnd, TM_STEP, 300, nullptr);
    };
    if (g_shooting) {
        game::PhotoState st = game::PHOTO_FAILED;
        std::string err;
        if (!RunOnMain([&] { st = game::PhotoStep(err); })) {
            SetTimer(g_wnd, TM_STEP, 1000, nullptr);
            return;
        }
        if (st == game::PHOTO_BUSY)
            SetTimer(g_wnd, TM_STEP, 100, nullptr);
        else
            photoResult(st == game::PHOTO_DONE, T(game::W(err)));
        return;
    }
    if (g_queue.empty() && !g_photos.empty()) {
        shot = g_photos.front().first;
        int wait = (int)(g_photos.front().second - GetTickCount());
        Status(
            T(L"Photographing {0} ({1} of {2}) \u2026", {NameById(shot), std::to_wstring(g_shots + g_noShots + 1),
                                                         std::to_wstring(g_shots + g_noShots + (int)g_photos.size())}));
        if (wait > 0) {
            SetTimer(g_wnd, TM_STEP, std::min(wait, 1000), nullptr);
            return;
        }
        g_photos.pop_front();
        Log("Photo %s [%s]", game::A(NameById(shot)).c_str(), game::A(shot).c_str());
        game::Result r;
        if (!RunOnMain([&] { r = game::PhotoBegin(shot); })) {
            g_noShots++;
            Finish(L"Cancelled, the game is not responding");
            return;
        }
        if (r.kind == game::Result::DONE) {
            g_shooting = true;
            SetTimer(g_wnd, TM_STEP, 100, nullptr);
        } else
            photoResult(false, T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err)));
        return;
    }
    if (g_queue.empty()) {
        Finish(L"Finished");
        return;
    }
    if (!g_repair && g_photo) {
        for (auto& q : g_queue)
            g_photos.push_back({q, GetTickCount() + PaintWait(q)});
        g_queue.clear();
        SetTimer(g_wnd, TM_STEP, 10, nullptr);
        return;
    }
    if (g_zone >= 0 && !g_areaReady) {  // the destination may have to be loaded first
        game::AreaState st = game::AREA_FAILED;
        std::string err;
        int zone = g_zone;
        if (!RunOnMain([&] { st = game::PrepareArea(zone, err); })) {
            g_failed += (int)g_queue.size();
            Finish(L"Cancelled, the game is not responding");
            return;
        }
        if (st == game::AREA_WAIT) {
            Status(T(L"Loading the destination \u2026"));
            SetTimer(g_wnd, TM_STEP, 250, nullptr);
            return;
        }
        if (st == game::AREA_FAILED) {
            for (auto& q : g_queue)
                g_result[q] = T(L"not moved: ") + T(game::W(err));
            g_failed += (int)g_queue.size();
            Finish(L"Finished");
            return;
        }
        g_areaReady = true;
    }
    std::wstring id = g_queue.front(), name = NameById(id);
    g_queue.pop_front();
    Status(T(L"Working on {0} ({1} of {2}) \u2026",
             {name, std::to_wstring(g_total - g_queue.size()), std::to_wstring(g_total)}));
    Log("%s [%s]", game::A(name).c_str(), game::A(id).c_str());
    game::Result r;
    if (g_zone >= 0) {
        int zone = g_zone;
        if (!RunOnMain([&] { r = game::Teleport(id, zone); })) {
            g_failed++;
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
            g_queue.push_front(id);
            Status(T(L"{0}: waiting for the paint \u2026", {name}));
            SetTimer(g_wnd, TM_STEP, 3000, nullptr);
            return;
        }
        wet.clear();
        bool ok = r.kind == game::Result::DONE;
        (ok ? g_changed : g_failed)++;
        if (r.kind == game::Result::UNCHANGED) {
            g_failed--;
            g_skipped++;
        }
        g_result[id] =
            r.kind == game::Result::UNCHANGED ? T(L"already there")
            : ok ? T(L"teleported")
                 : T(L"not moved: ") + T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err));
        ReleaseVehicle(id);
        SendMessageW(hBar, PBM_SETPOS, g_total - g_queue.size(), 0);
        SetTimer(g_wnd, TM_STEP, 700, nullptr);
        return;
    }
    if (g_color >= 0) {
        int color = g_color;
        if (!RunOnMain([&] { r = game::Repaint(id, color); })) {
            g_failed++;
            Finish(L"Cancelled, the game is not responding");
            return;
        }
        (r.kind == game::Result::DONE ? g_changed : r.kind == game::Result::UNCHANGED ? g_skipped : g_failed)++;
        if (r.kind == game::Result::DONE)
            g_painted[id] = GetTickCount();
        g_result[id] =
            r.kind == game::Result::DONE ? T(L"painted")
            : r.kind == game::Result::UNCHANGED
                ? T(L"already has this color")
                : T(L"not painted: ") + T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err));
        ReleaseVehicle(id);
        SendMessageW(hBar, PBM_SETPOS, g_total - g_queue.size(), 0);
        SetTimer(g_wnd, TM_STEP, 200, nullptr);
        return;
    }
    game::Options o = g_opt;
    bool notify = g_total <= 3 && std::find(g_scoreIds.begin(), g_scoreIds.end(), id) == g_scoreIds.end();
    if (!RunOnMain([&] {
            if (notify)
                game::ScoreCheck(id, true);
            r = game::Improve(id, o);
        })) {
        g_failed++;
        Finish(L"Cancelled, the game is not responding");
        return;
    }
    g_result[id] = ResultText(r);
    if (r.kind != game::Result::LOCKED && r.kind != game::Result::UNCHANGED)
        g_painted[id] = GetTickCount();
    if (g_photo && r.kind != game::Result::LOCKED)
        g_photos.push_back(
            {id, GetTickCount() + (r.kind == game::Result::UNCHANGED ? 0 : 3000)});  // released after the photos
    else
        ReleaseVehicle(id);
    if (r.kind == game::Result::PARTIAL || r.kind == game::Result::FAILED) {
        g_failed++;
        if (!r.err.empty())
            Log("  %s", r.err.c_str());
    } else if (r.kind == game::Result::DONE || r.washLater)
        g_changed++;
    else
        g_skipped++;
    g_valueChange += r.after - r.before;
    if (notify && r.kind == game::Result::DONE)
        g_scoreIds.push_back(id);
    if (NameById(id).size() && r.kind != game::Result::LOCKED && InGarage(id))
        SetPending(id, (o.wash ? 1 : 0) | (o.body ? 2 : 0) | (o.repair ? 4 : 0));
    SendMessageW(hBar, PBM_SETPOS, g_total - g_queue.size(), 0);
    SetTimer(g_wnd, TM_STEP, 400, nullptr);  // give the game some air between two vehicles
}
