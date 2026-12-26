#include "core/sale_job.h"

#include <windows.h>
#include <commctrl.h>

#include <string>

#include "core/app.h"
#include "core/job_state.h"
#include "core/jobs.h"
#include "core/sale_queue.h"
#include "game/area_loading.h"
#include "game/photo.h"
#include "game/sale_ads.h"
#include "game/teleport.h"
#include "game/types.h"
#include "game/world.h"
#include "lang/lang.h"
#include "ui/controls.h"
#include "ui/status.h"
#include "ui/vehicle_table.h"

void SaleStep() {
    const wchar_t* gone = L"Cancelled, the game is not responding";
    auto next = [](int ms) { SetTimer(g_window.main, TM_STEP, ms, nullptr); };
    auto done = [&](bool ok, const std::wstring& text) {
        (ok ? g_run.changed : g_run.failed)++;
        if (g_sale.automatic) {
            g_run.autoText = ok ? T(L"Put up for sale from the queue: {0}.", {NameById(g_sale.id)})
                                : T(L"{0} stays in the sale queue: ", {NameById(g_sale.id)}) + text;
            if (ok)
                Unqueue(g_sale.id);
            else
                Postpone(g_sale.id, text);
        } else if (!ok)
            g_run.results[g_sale.id] = T(g_sale.mode == SALE_NEW ? L"not for sale: " : L"failed: ") + text;
        else
            g_run.results.erase(g_sale.id);
        ReleaseVehicle(g_sale.id, ok && g_sale.mode == SALE_NEW);
        g_sale.id.clear();
        SendMessageW(g_window.progress, PBM_SETPOS, g_run.changed + g_run.failed + g_sale.queued, 0);
        next(300);
    };
    auto park = [&](const game::Result& r) {  // could not be parked: without a free space, it waits in the queue
        std::wstring why = T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err));
        if (g_sale.automatic || (r.err != "No free space in this area" && r.err != "The vehicle limit is reached")) {
            done(false, why);
            return;
        }
        Enqueue(g_sale.id, g_sale.options, g_sale.photos);
        g_sale.queued++;
        g_run.results.erase(g_sale.id);
        ReleaseVehicle(g_sale.id, true);
        g_sale.id.clear();
        SendMessageW(g_window.progress, PBM_SETPOS, g_run.changed + g_run.failed + g_sale.queued, 0);
        next(50);
    };
    if (g_photo.shooting) {
        game::PhotoState st = game::PHOTO_FAILED;
        std::string err;
        int zone = g_sale.photosFirst && !g_sale.stop ? game::ZONE_FRONT : -1;
        bool parked = false;  // from the studio straight to the sales space
        if (!RunOnMain([&] { st = game::PhotoStep(err, zone, &parked); })) {
            next(1000);
            return;
        }
        if (st == game::PHOTO_BUSY) {
            next(100);
            return;
        }
        g_sale.parked |= parked;
        g_photo.shooting = false;
        g_sale.since = GetTickCount();
        if (st == game::PHOTO_FAILED) {
            done(false, T(game::W(err)));
            return;
        }
    }
    if (g_sale.stop) {
        Finish(L"Cancelled");
        return;
    }
    if (g_sale.id.empty()) {
        if (g_run.queue.empty()) {
            Finish(L"Finished");
            return;
        }
        g_sale.id = g_run.queue.front();
        g_run.queue.pop_front();
        g_sale.shot = g_sale.photosFirst = g_sale.parked = false;
        g_sale.since = GetTickCount();
        Log("%s [%s]", game::A(NameById(g_sale.id)).c_str(), game::A(g_sale.id).c_str());
        Status(
            T(L"Working on {0} ({1} of {2}) \u2026",
              {NameById(g_sale.id), std::to_wstring(g_run.total - g_run.queue.size()), std::to_wstring(g_run.total)}));
        if (Waiting* w = g_sale.mode == SALE_NEW
                             ? nullptr
                             : FindWaiting(g_sale.id)) {  // has no ad yet: change or remove its place in the queue
            if (g_sale.mode == SALE_REMOVE)
                Unqueue(g_sale.id);
            else {
                game::SaleOptions o = g_sale.options;
                if (o.range == game::PRICE_KEEP) {
                    o.range = w->opt.range;
                    o.own = w->opt.own;
                }
                Enqueue(g_sale.id, o, g_sale.photos);
                w->retry = 0;
            }
            done(true, L"");
            return;
        }
    }
    if (int wait = g_sale.mode == SALE_NEW ? PaintWait(g_sale.id) : 0) {
        next(wait);
        return;
    }  // repaired just before: the photos would show the old paint
    std::wstring id = g_sale.id;
    game::Result r;
    game::SaleNeed need = game::SALE_OK;
    double price = 0;
    std::string err;
    if (!RunOnMain([&] {
            r = g_sale.mode == SALE_REMOVE
                    ? game::TakeOffSale(id, need)
                    : game::PutUpForSale(id, g_sale.options, g_sale.mode == SALE_EDIT, need, price);
        })) {
        g_run.failed++;
        Finish(gone);
        return;
    }
    if (r.kind == game::Result::DONE) {
        if (g_sale.mode == SALE_NEW)
            ShowForSale(id, price);
        done(true, L"");
        return;
    }
    std::wstring why = T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err));
    if (need == game::SALE_AREA) {  // far away: load the area around the office first
        if (g_run.areaReady) {
            done(false, why);
            return;
        }
        game::AreaState st = game::AREA_FAILED;
        if (!RunOnMain([&] { st = game::PrepareArea(game::ZONE_FRONT, err); })) {
            g_run.failed++;
            Finish(gone);
            return;
        }
        if (st == game::AREA_FAILED) {
            done(false, T(game::W(err)));
            return;
        }
        if (st == game::AREA_READY)
            g_run.areaReady = true;
        else
            Status(T(L"Loading the destination \u2026"));
        next(250);
        return;
    }
    if (need == game::SALE_PARKING) {
        if (g_sale.parked ||
            (g_sale.shot && !g_sale.photosFirst)) {  // just put there: the space needs a moment to notice it
            if (GetTickCount() - g_sale.since < 12000)
                next(500);
            else
                done(false, T(L"The game does not accept the parking position"));
            return;
        }
        if (!g_sale.park) {
            done(false, why);
            return;
        }
        if (!g_run.areaReady) {
            game::AreaState st = game::AREA_FAILED;
            if (!RunOnMain([&] { st = game::PrepareArea(game::ZONE_FRONT, err); })) {
                g_run.failed++;
                Finish(gone);
                return;
            }
            if (st == game::AREA_WAIT) {
                next(250);
                return;
            }
            if (st == game::AREA_FAILED) {
                done(false, T(game::W(err)));
                return;
            }
            g_run.areaReady = true;
        }
        if (g_sale.photos && !g_sale.shot) {  // if this is not possible from here, the photos are taken after parking
            bool begun = false;
            if (!RunOnMain([&] {
                    begun = game::PhotosFirst(id, game::ZONE_FRONT) && game::PhotoBegin(id).kind == game::Result::DONE;
                })) {
                g_run.failed++;
                Finish(gone);
                return;
            }
            if (begun) {
                g_sale.shot = g_sale.photosFirst = g_photo.shooting = true;
                Status(T(L"Photographing {0} \u2026", {NameById(id)}));
                next(100);
                return;
            }
        }
        if (!RunOnMain([&] { r = game::Teleport(id, game::ZONE_FRONT); })) {
            g_run.failed++;
            Finish(gone);
            return;
        }
        if (r.kind != game::Result::DONE) {
            park(r);
            return;
        }
        g_sale.parked = true;
        g_sale.since = GetTickCount();
        next(1500);
        return;
    }
    if (need == game::SALE_PHOTOS && g_sale.photos && !g_sale.shot) {
        g_sale.shot = true;
        Status(T(L"Photographing {0} \u2026", {NameById(id)}));
        if (!RunOnMain([&] { r = game::PhotoBegin(id); })) {
            g_run.failed++;
            Finish(gone);
            return;
        }
        if (r.kind != game::Result::DONE) {
            done(false, T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err)));
            return;
        }
        g_photo.shooting = true;
        next(100);
        return;
    }
    done(false, why);
}
