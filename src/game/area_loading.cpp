#include "game/area_loading.h"

#include <windows.h>

#include <cmath>
#include <string>
#include <vector>

#include "game/parking.h"
#include "game/vehicles.h"
#include "game/world.h"

namespace game {

// The world is loaded around "streaming sources", normally only the player. The mod adds one more of the engine's own
// kind at the destination, waits until the ground and the spaces are there, and removes it again after the teleport.
struct Stream {
    Weak comp, owner;
    ULONGLONG since = 0, ready = 0, checked = 0, release = 0;
};

static Stream g_stream;

void ReleaseArea() {
    if (g_stream.comp.alive()) {
        Call c(g_stream.comp.o, "K2_DestroyComponent");
        c.in("Object", g_stream.owner.alive() ? g_stream.owner.o : g_stream.comp.o).run();
        Log("  area released%s%s", c.ok ? "" : ": ", c.err.c_str());
    }
    g_stream = Stream();
}

void ReleaseAreaLater() {
    if (g_stream.comp.o)
        g_stream.release = GetTickCount64() + 8000;
}

void ReleaseAreaTick() {
    if (g_stream.release && GetTickCount64() > g_stream.release)
        ReleaseArea();
}

static bool AreaUsable(const World& w, int zone) {
    double z;
    if (zone == PLACE_OFFICE || zone == PLACE_WHOLESALER) {
        Obj o = TruckZone(zone);
        FVector p;
        return o && Location(o, p) && GroundBelow(w, p, 200, 400, z);
    }
    g_track.step(0);
    for (auto& s : FindSlots(w))
        if (s.type == zone && GroundBelow(w, s.pos, 100, 250, z))
            return true;
    return false;
}

AreaState PrepareArea(int zone, std::string& err) {
    bool truck = zone == PLACE_OFFICE || zone == PLACE_WHOLESALER;
    if (!truck && (zone < ZONE_WAREHOUSE || zone > ZONE_TUNING))
        return AREA_READY;
    World w;
    if (!FindWorld(w, err))
        return AREA_FAILED;
    ULONGLONG now = GetTickCount64();
    Obj at_ = TruckZone(zone == PLACE_WHOLESALER ? PLACE_WHOLESALER : PLACE_OFFICE);
    if (g_stream.comp.alive() && g_stream.owner.o != at_)
        ReleaseArea();
    if (!g_stream.comp.alive()) {
        g_stream = Stream();
        if (AreaUsable(w, zone))
            return AREA_READY;
        err = "This parking area is not loaded right now. Go closer to it.";
        Obj cls = FindClass("WorldPartitionStreamingSourceComponent");
        if (!at_ || !cls)
            return AREA_FAILED;
        Call c(at_, "AddComponentByClass");
        c.in("Class", cls)
            .in("bManualAttachment", false)
            .in("RelativeTransform", FTransform())
            .in("bDeferredFinish", false)
            .run();
        Obj comp = c.out<Obj>("ReturnValue");
        if (!c.ok || !Alive(comp)) {
            Log("  area: %s", c.err.c_str());
            return AREA_FAILED;
        }
        g_stream.comp.set(comp);
        g_stream.owner.set(at_);
        g_stream.since = now;
        Log("  loading area %d", zone);
        return AREA_WAIT;
    }
    g_stream.release = 0;
    if (g_stream.ready)
        return now - g_stream.ready > 1500 ? AREA_READY : AREA_WAIT;
    if (now - g_stream.checked < 700)
        return AREA_WAIT;
    g_stream.checked = now;
    Call done(g_stream.comp.o, "IsStreamingCompleted");
    done.run();
    bool complete = done.outBool("ReturnValue");
    if ((complete || now - g_stream.since > 15000) && AreaUsable(w, zone)) {
        g_stream.ready = now;
        Log("  area loaded after %d ms", (int)(now - g_stream.since));
        return AREA_WAIT;
    }
    if (now - g_stream.since < 25000)
        return AREA_WAIT;
    ReleaseArea();
    err = "The game did not load this area in time";
    return AREA_FAILED;
}

bool ReleaseFromGarage(Obj info, double least) {  // least: only if the garage is at least this far away
    Obj veh = nullptr;
    FVector a, b;
    bool any = false;
    if (!Get(info, "Vehicle", veh) || !Alive(veh) || !Location(veh, a))
        return false;
    for (Obj o : Objects(info, "ReservedBy")) {
        if (!o || !Readable(o, 64) || !Alive(o) || NameStr(NameOf(ClassOf(o))).rfind("BP_UndergroundGarage", 0) != 0)
            continue;
        if (least > 0 && (!Location(o, b) || std::hypot(a.x - b.x, a.y - b.y) < least))
            continue;
        Call c(info, "RemoveReservation");
        c.in("Owner", o).run();
        if (!c.ok)
            Log("  %s", c.err.c_str());
        any |= c.ok;
    }
    return any;
}

void ReleaseTick(const World& w) {
    static ULONGLONG next;
    ULONGLONG now = GetTickCount64();
    if (now < next)
        return;
    next = now + 5000;
    Obj pawn = PlayerPawn(w);
    std::vector<Info> infos;
    if (!FindInfos(w, infos))
        return;
    for (auto& i : infos) {
        bool owned = false;
        Obj veh = nullptr;
        if (i.garage || LockReason(i) != L_IN_USE || !GetBool(i.obj, "PlayerOwned", owned) || !owned ||
            !Get(i.obj, "Vehicle", veh) || veh == pawn)
            continue;
        if (ReleaseFromGarage(i.obj, 3000))
            Log("released from the underground garage: [%s]", A(CarId(i.obj)).c_str());
    }
}

}  // namespace game
