#include "game/poll.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "game/area_loading.h"
#include "game/tow_transporter.h"
#include "game/vehicles.h"
#include "game/world.h"

namespace game {

static Reader g_reader;

PollOut Poll(const PollIn& in) {
    PollOut r;
    World w;
    std::string err;
    if (!FindWorld(w, err))
        return r;
    r.ok = true;
    if (in.factor != 1 && (in.buying || in.selling)) {
        TalkTick(w, in.factor, in.buying, in.selling, r.talk);
        OnlineTick(w, in.factor, in.buying, in.selling, r.talk);
    }
    if (in.live && !r.talk.open) {  // keep the window up to date, at most a few milliseconds per check
        g_track.step(2000);
        if (g_reader.step(4000)) {
            r.fresh = true;
            r.snap = g_reader.snap;
        }
    }
    if (in.track && !in.live)
        g_track.step(2000);  // finds the parking spaces again after the player was away
    if ((in.sell.onsite || in.sell.online) && !r.talk.open)
        SellTick(w, in.sell, r.sales);
    if (in.show.on && !r.talk.open)
        ShowroomTick(w, in.show, r.shown);
    if (!in.waiting.empty() && !r.talk.open && !Negotiating(w))
        NextForSale(w, in.waiting, r.queue);
    if (in.trucks)
        TruckTick(w, r.truck);
    TransportTick(w, in.transport);
    Obj pawn = PlayerPawn(w), pc = nullptr;
    if (pawn && Get(pawn, "Controller", pc) && Alive(pc)) {
        LockTick(pc, in.safe.keep, in.safe.instant);
        if (in.safe.take)
            SafeTick(w, pc, in.safe.locked, r.safe);
    }
    if (in.items >= 0)
        r.items = ReadItems(w, in.items);
    if (in.catalog && r.items.ok)
        ReadCatalog(w, r.catalog);
    ReleaseAreaTick();
    ReleaseTick(w);
    ExtrasTick(w, pawn, in.extras, r.money);
    DealTick(w, in.hold, r.deals);
    if (pawn && IsAName(pawn, "BP_VehicleBase_C")) {  // the player is sitting in a vehicle
        Obj info = nullptr;
        if (Get(pawn, "VehicleInfoObject", info) && Alive(info))
            r.current = CarId(info);
    } else if (pawn && in.odometer && IsAName(pawn, "BP_OdometerFraud_C")) {
        // Odometer mini game. Wear is log10(resistance), and the resistance only builds up below the mileage
        // limit. A limit above the current mileage means no resistance and therefore no wear at all.
        const int32_t LIMIT = 2000000000;
        Obj info = nullptr, offer = nullptr, widget = nullptr;
        int32_t limit = 0;
        double wear = 0;
        if (Get(pawn, "VehicleObject", info) && Alive(info) && Get(info, "VehicleOffer", offer) && !offer &&
            Get(pawn, "CurrentOdometerMileageLimit", limit) && Get(pawn, "CurrentOdometerDurability", wear)) {
            r.odometerActive = true;
            if (limit != LIMIT || wear != 0) {
                Set(pawn, "CurrentOdometerMileageLimit", LIMIT);
                Set(pawn, "CurrentOdometerDurability", 0.0);
                if (Get(pawn, "WidgetInstance", widget) && Alive(widget))
                    Call(widget, "SetDuration").in("Duration", 0.0).run();
            }
        }
    }
    if (!in.pending.empty()) {  // garage cars waiting for their wash
        std::vector<Info> v;
        FindInfos(w, v);
        for (auto& i : v) {
            if (i.garage || LockReason(i) != L_FREE)
                continue;
            std::wstring id = CarId(i.obj);
            if (std::find(in.pending.begin(), in.pending.end(), id) == in.pending.end())
                continue;
            r.onMap.push_back(id);
        }
    }
    return r;
}

}  // namespace game
