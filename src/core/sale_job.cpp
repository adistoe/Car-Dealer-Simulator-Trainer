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
    auto next = [](int ms) { SetTimer(g_wnd, TM_STEP, ms, nullptr); };
    auto done = [&](bool ok, const std::wstring& text) {
        (ok ? g_changed : g_failed)++;
        if (g_saleAuto) {
            g_autoText = ok ? T(L"Put up for sale from the queue: {0}.", {NameById(g_saleId)})
                            : T(L"{0} stays in the sale queue: ", {NameById(g_saleId)}) + text;
            if (ok)
                Unqueue(g_saleId);
            else
                Postpone(g_saleId, text);
        } else if (!ok)
            g_result[g_saleId] = T(g_saleMode == SALE_NEW ? L"not for sale: " : L"failed: ") + text;
        else
            g_result.erase(g_saleId);
        ReleaseVehicle(g_saleId, ok && g_saleMode == SALE_NEW);
        g_saleId.clear();
        SendMessageW(hBar, PBM_SETPOS, g_changed + g_failed + g_queued, 0);
        next(300);
    };
    auto park = [&](const game::Result& r) {  // could not be parked: without a free space, it waits in the queue
        std::wstring why = T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err));
        if (g_saleAuto || (r.err != "No free space in this area" && r.err != "The vehicle limit is reached")) {
            done(false, why);
            return;
        }
        Enqueue(g_saleId, g_saleOpt, g_salePhotos);
        g_queued++;
        g_result.erase(g_saleId);
        ReleaseVehicle(g_saleId, true);
        g_saleId.clear();
        SendMessageW(hBar, PBM_SETPOS, g_changed + g_failed + g_queued, 0);
        next(50);
    };
    if (g_shooting) {
        game::PhotoState st = game::PHOTO_FAILED;
        std::string err;
        int zone = g_saleFirst && !g_saleStop ? game::ZONE_FRONT : -1;
        bool parked = false;  // from the studio straight to the sales space
        if (!RunOnMain([&] { st = game::PhotoStep(err, zone, &parked); })) {
            next(1000);
            return;
        }
        if (st == game::PHOTO_BUSY) {
            next(100);
            return;
        }
        g_saleParked |= parked;
        g_shooting = false;
        g_saleSince = GetTickCount();
        if (st == game::PHOTO_FAILED) {
            done(false, T(game::W(err)));
            return;
        }
    }
    if (g_saleStop) {
        Finish(L"Cancelled");
        return;
    }
    if (g_saleId.empty()) {
        if (g_queue.empty()) {
            Finish(L"Finished");
            return;
        }
        g_saleId = g_queue.front();
        g_queue.pop_front();
        g_saleShot = g_saleFirst = g_saleParked = false;
        g_saleSince = GetTickCount();
        Log("%s [%s]", game::A(NameById(g_saleId)).c_str(), game::A(g_saleId).c_str());
        Status(T(L"Working on {0} ({1} of {2}) \u2026",
                 {NameById(g_saleId), std::to_wstring(g_total - g_queue.size()), std::to_wstring(g_total)}));
        if (Waiting* w = g_saleMode == SALE_NEW
                             ? nullptr
                             : FindWaiting(g_saleId)) {  // has no ad yet: change or remove its place in the queue
            if (g_saleMode == SALE_REMOVE)
                Unqueue(g_saleId);
            else {
                game::SaleOptions o = g_saleOpt;
                if (o.range == game::PRICE_KEEP) {
                    o.range = w->opt.range;
                    o.own = w->opt.own;
                }
                Enqueue(g_saleId, o, g_salePhotos);
                w->retry = 0;
            }
            done(true, L"");
            return;
        }
    }
    if (int wait = g_saleMode == SALE_NEW ? PaintWait(g_saleId) : 0) {
        next(wait);
        return;
    }  // repaired just before: the photos would show the old paint
    std::wstring id = g_saleId;
    game::Result r;
    game::SaleNeed need = game::SALE_OK;
    double price = 0;
    std::string err;
    if (!RunOnMain([&] {
            r = g_saleMode == SALE_REMOVE ? game::TakeOffSale(id, need)
                                          : game::PutUpForSale(id, g_saleOpt, g_saleMode == SALE_EDIT, need, price);
        })) {
        g_failed++;
        Finish(gone);
        return;
    }
    if (r.kind == game::Result::DONE) {
        if (g_saleMode == SALE_NEW)
            ShowForSale(id, price);
        done(true, L"");
        return;
    }
    std::wstring why = T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err));
    if (need == game::SALE_AREA) {  // far away: load the area around the office first
        if (g_areaReady) {
            done(false, why);
            return;
        }
        game::AreaState st = game::AREA_FAILED;
        if (!RunOnMain([&] { st = game::PrepareArea(game::ZONE_FRONT, err); })) {
            g_failed++;
            Finish(gone);
            return;
        }
        if (st == game::AREA_FAILED) {
            done(false, T(game::W(err)));
            return;
        }
        if (st == game::AREA_READY)
            g_areaReady = true;
        else
            Status(T(L"Loading the destination \u2026"));
        next(250);
        return;
    }
    if (need == game::SALE_PARKING) {
        if (g_saleParked || (g_saleShot && !g_saleFirst)) {  // just put there: the space needs a moment to notice it
            if (GetTickCount() - g_saleSince < 12000)
                next(500);
            else
                done(false, T(L"The game does not accept the parking position"));
            return;
        }
        if (!g_salePark) {
            done(false, why);
            return;
        }
        if (!g_areaReady) {
            game::AreaState st = game::AREA_FAILED;
            if (!RunOnMain([&] { st = game::PrepareArea(game::ZONE_FRONT, err); })) {
                g_failed++;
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
            g_areaReady = true;
        }
        if (g_salePhotos && !g_saleShot) {  // if this is not possible from here, the photos are taken after parking
            bool begun = false;
            if (!RunOnMain([&] {
                    begun = game::PhotosFirst(id, game::ZONE_FRONT) && game::PhotoBegin(id).kind == game::Result::DONE;
                })) {
                g_failed++;
                Finish(gone);
                return;
            }
            if (begun) {
                g_saleShot = g_saleFirst = g_shooting = true;
                Status(T(L"Photographing {0} \u2026", {NameById(id)}));
                next(100);
                return;
            }
        }
        if (!RunOnMain([&] { r = game::Teleport(id, game::ZONE_FRONT); })) {
            g_failed++;
            Finish(gone);
            return;
        }
        if (r.kind != game::Result::DONE) {
            park(r);
            return;
        }
        g_saleParked = true;
        g_saleSince = GetTickCount();
        next(1500);
        return;
    }
    if (need == game::SALE_PHOTOS && g_salePhotos && !g_saleShot) {
        g_saleShot = true;
        Status(T(L"Photographing {0} \u2026", {NameById(id)}));
        if (!RunOnMain([&] { r = game::PhotoBegin(id); })) {
            g_failed++;
            Finish(gone);
            return;
        }
        if (r.kind != game::Result::DONE) {
            done(false, T(game::W(r.kind == game::Result::LOCKED ? game::LockText(r.lock) : r.err)));
            return;
        }
        g_shooting = true;
        next(100);
        return;
    }
    done(false, why);
}
