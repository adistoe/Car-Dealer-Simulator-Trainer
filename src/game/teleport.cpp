#include "game/teleport.h"

#include <windows.h>

#include <cmath>
#include <string>
#include <vector>

#include "game/area_loading.h"
#include "game/parking.h"
#include "game/repair.h"
#include "game/vehicles.h"
#include "game/world.h"

namespace game {

Result Teleport(const std::wstring& id, int zone) {
    Result r;
    World w;
    Info inf{};
    r.kind = Result::FAILED;
    if (!FindWorld(w, r.err))
        return r;
    if (!FindInfo(w, id, inf)) {
        r.err = "Vehicle no longer exists";
        return r;
    }
    r.lock = LockReason(inf);
    if (r.lock != L_FREE) {
        r.kind = Result::LOCKED;
        return r;
    }
    auto fail = [&](const char* e) {
        r.err = e;
        Log("  teleport: %s", e);
        return r;
    };
    Obj info = inf.obj, veh = nullptr, pawn = PlayerPawn(w);
    if (!pawn || !w.system)
        return fail("Player not found");
    bool heavy = PresetBool(info, "IsHeavyWeightVehicle");
    if (inf.garage && zone == PLACE_GARAGE) {
        r.kind = Result::UNCHANGED;
        return r;
    }
    if (inf.garage) {
        bool locked = true, full = true;
        if (!GetBool(info, "LockedInGarage", locked) || locked)
            return fail("Vehicle is locked in the garage");
        Call l(w.gameMode, "IsVehicleLimitReached");
        l.run();
        full = !l.ok || l.outBool("Result");
        if (full)
            return fail("The vehicle limit is reached");
    } else
        Get(info, "Vehicle", veh);
    Truck truck = FindTruck(w);
    bool loaded = veh && OnTruck(truck, veh);  // loaded vehicles are released first, once the new place is known
    if (loaded && zone == PLACE_TRANSPORTER) {
        r.kind = Result::UNCHANGED;
        return r;
    }
    if (loaded && (truck.busy || truck.truck == pawn))
        return fail("The transporter is in use right now");
    bool ride = veh && veh == pawn,
         place = zone == PLACE_OFFICE || zone == PLACE_WHOLESALER;  // ride: the player sits in it and comes along
    FVector to{};
    double yaw = 0, z = 0;
    if (place) {
        Obj spot = TruckZone(zone);
        FRotator q;
        FVector mid;
        if (!spot || !Location(spot, mid) || !Rotation(spot, q))
            return fail("This place was not found");
        yaw = q.yaw;
        bool rig = veh && veh == truck.truck;
        double ahead = rig ? 1300 : 0;
        to = {mid.x + std::cos(yaw * RAD) * ahead, mid.y + std::sin(yaw * RAD) * ahead, mid.z};
        if (!GroundBelow(w, mid, 200, 400, z))
            return fail("This parking area is not loaded right now. Go closer to it.");
        if (FVector v; veh && Location(veh, v) && std::hypot(v.x - to.x, v.y - to.y) < 300) {
            r.kind = Result::UNCHANGED;
            return r;
        }
        std::vector<Obj> ignore{pawn};
        if (veh)
            ignore.push_back(veh);
        if (rig) {
            bool winch = true;
            if (!GetBool(veh, "IsDuringWinching", winch) || winch)
                return fail("The transporter is in use right now");
            if (truck.busy)
                return fail("The transporter is in use right now");
            if (truck.connected)
                ignore.push_back(truck.dolly);
            for (Obj s : truck.all)
                if (Obj on = nullptr; Get(s, "ParkingSlotVehicle", on) && on)
                    ignore.push_back(on);
        }
        std::string e;
        if (!VehiclesClear(w, {mid.x, mid.y, z + 150}, {rig ? 1300.0 : heavy ? 500.0 : 300.0, 150, 90}, yaw, ignore, e))
            return fail(e.c_str());
        if (rig && truck.connected) {  // the way the game moves it: unhook, move, hook up again together with the load
            Obj m = g_track.transport.alive() ? g_track.transport.o : nullptr;
            Call before(m, "OnBeforeTruckTeleport"), after(m, "OnAfterTruckTeleport");
            before.in("Vehicle", veh);
            after.in("Vehicle", veh);
            if (!before.ok || !after.ok)
                return fail((before.ok ? after : before).err.c_str());
            before.run();
            bool moved = Place(veh, to, FRotator{0, yaw, 0}, e);
            after.run();
            if (!moved)
                return fail(e.c_str());
            Truck now = FindTruck(w);
            FVector v;
            if (!Location(veh, v) || std::hypot(v.x - to.x, v.y - to.y) > 300)
                return fail("The game did not move the vehicle");
            if (!now.connected)
                Log("  the trailer is not reported as attached yet");
            r.kind = Result::DONE;
            Log("  transporter teleported to %.0f %.0f %.0f%s", v.x, v.y, v.z, ride ? " with the player" : "");
            return r;
        }
        if (!rig)
            to.z = z + 10;
    }
    if (veh && !loaded)
        if (const char* why = MoveObstacle(veh, pawn, zone != PLACE_GARAGE && zone != PLACE_TRANSPORTER))
            return fail(why);
    if (place) {
    } else if (zone == ZONE_POSITION) {
        std::string e;
        if (!FindNearPlayer(w, pawn, veh, heavy, to, yaw, e))
            return fail(e.c_str());
    } else if (zone == PLACE_GARAGE) {
        if (IsServiceVehicle(id, veh))
            return fail("Tow vehicles cannot go into the garage");
        if (!w.garage || !Alive(veh))
            return fail("The underground garage is not available");
        Call room(w.garage, "CanStoreMoreCars");
        room.run();
        if (!room.ok)
            return fail(room.err.c_str());
        if (!room.outBool("CanStoreMoreCars"))
            return fail("The underground garage is full");
        if (!PaintSettled(id))
            return fail("The game is still updating the paint. Try again in a few seconds");
        Call c(w.gameMode, "StoreCarInUndergroundGarage");
        if (!c.ok)
            return fail(c.err.c_str());
        if (loaded) {
            Call l(truck.truck, "ForceReleaseVehicle");
            l.in("Vehicle", veh).run();
            if (!l.ok)
                return fail(l.err.c_str());
            if (const char* why = MoveObstacle(veh, pawn))
                return fail(why);
        }
        c.in("VehicleInfo", info).run();
        if (!c.ok)
            return fail(c.err.c_str());
        Info now{};
        if (!FindInfo(w, id, now) || !now.garage)
            return fail("The game did not store the vehicle");
        r.kind = Result::DONE;
        Log("  stored in the underground garage");
        return r;
    } else if (zone == PLACE_TRANSPORTER) {
        if (IsServiceVehicle(id, veh))
            return fail("Tow vehicles cannot be loaded");
        if (!truck.truck)
            return fail("Your transporter is not on the map");
        if (truck.busy || truck.truck == pawn)
            return fail("The transporter is in use right now");
        if (!truck.connected || truck.slots.empty())
            return fail("The trailer is not attached to the transporter");
        Obj slot = nullptr, on = nullptr, place = nullptr;
        bool full = true, big = false;
        for (Obj s : truck.slots)
            if (!GetBool(s, "HasLockedVehicle", full) || !full) {
                slot = s;
                break;
            }  // the game picks the same one
        if (!slot || !Get(slot, "ParkingSlotVehicle", on))
            return fail("The transporter is full");
        if (on && on != veh)
            return fail("A vehicle on the transporter is not secured");
        if (heavy && (!GetBool(slot, "AllowHeavyWeightVehicles", big) || !big))
            return fail("This vehicle is too heavy for the transporter");
        if (inf.garage) {  // drive it out right at the free space, then load it
            if (!Get(slot, "CarTransformComponent", place) || !Alive(place))
                return fail("The transporter is not readable");
            Call l(place, "K2_GetComponentLocation");
            l.run();
            to = l.out<FVector>("ReturnValue");
            FRotator q;
            if (!l.ok || !Rotation(truck.dolly, q))
                return fail("The transporter is not readable");
            Call c(w.gameMode, "SpawnCarFromUndergroundGarage");
            c.in("CarID", FString{id.c_str(), (int)id.size() + 1, (int)id.size() + 1})
                .in("Location", to)
                .in("Rotation", FRotator{0, q.yaw, 0})
                .run();
            if (!c.ok)
                return fail(c.err.c_str());
            veh = c.out<Obj>("SpawnedVehicle");
            if (!Alive(veh))
                return fail("The game did not hand out the vehicle");
            g_wet[id] = GetTickCount64();
            ReleaseFromGarage(info);
        }
        Call c(truck.truck, "ForceAddCarSequence");
        c.in("Car", veh).run();
        if (!c.ok)
            return fail(c.err.c_str());
        if (!c.outBool("Success") || !OnTruck(truck, veh))
            return fail("The game did not load the vehicle");
        r.kind = Result::DONE;
        Log("  loaded onto the transporter");
        return r;
    } else {
        std::string e;
        if (!FindSpace(w, zone, veh, heavy, to, yaw, e))
            return fail(e.c_str());
    }
    if (inf.garage) {
        Call c(w.gameMode, "SpawnCarFromUndergroundGarage");
        c.in("CarID", FString{id.c_str(), (int)id.size() + 1, (int)id.size() + 1})
            .in("Location", to)
            .in("Rotation", FRotator{0, yaw, 0})
            .run();
        if (!c.ok)
            return fail(c.err.c_str());
        veh = c.out<Obj>("SpawnedVehicle");
        if (!Alive(veh))
            return fail("The game did not hand out the vehicle");
        g_wet[id] = GetTickCount64();
        ReleaseFromGarage(info);
    } else {
        if (loaded) {
            Call c(truck.truck, "ForceReleaseVehicle");
            c.in("Vehicle", veh).run();
            if (!c.ok)
                return fail(c.err.c_str());
            if (const char* why = MoveObstacle(veh, pawn))
                return fail(why);
        }
        if (std::string e; !Place(veh, to, FRotator{0, yaw, 0}, e))
            return fail(e.c_str());
    }
    FVector now;
    if (!Location(veh, now) || std::hypot(now.x - to.x, now.y - to.y) > 300)
        return fail("The game did not move the vehicle");
    r.kind = Result::DONE;
    Log("  teleported to %.0f %.0f %.0f%s", now.x, now.y, now.z, ride ? " with the player" : "");
    return r;
}

}  // namespace game
