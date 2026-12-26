#include "game/parking.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "game/vehicles.h"

namespace game {

static bool SlotFull(Obj s) {
    bool full = true;
    Obj on = nullptr;
    return !GetBool(s, "HasLockedVehicle", full) || full || !Get(s, "ParkingSlotVehicle", on) || on;
}

Truck FindTruck(const World& w) {
    Truck t;
    Info i{};
    bool owned = false;
    Obj veh = nullptr;
    FArray a{};
    if (!FindInfo(w, L"TowTruckBig", i) || i.garage || !GetBool(i.obj, "PlayerOwned", owned) || !owned ||
        !Get(i.obj, "Vehicle", veh) || !Alive(veh) || !IsAName(veh, "BP_TowTruckBig_C"))
        return t;
    t.truck = veh;
    Get(veh, "BigDollyRef", t.dolly);
    GetBool(veh, "IsConnected", t.connected);
    if (!Alive(t.dolly)) {
        t.dolly = nullptr;
        t.connected = false;
    }
    uint8_t state = 0;
    t.busy = g_track.transport.alive() && Get(g_track.transport.o, "ManagerState", state) &&
             state != 0;  // an employee is using it
    if (t.dolly && Get(t.dolly, "VehicleSlots", a) && a.data && a.num > 0 && a.num < 100)
        for (int k = 0; k < a.num; k++)
            if (Obj s = ((Obj*)a.data)[k]; Alive(s))
                t.slots.push_back(s);
    t.all = t.slots;
    if (Get(veh, "VehicleSlots", a) && a.data && a.num > 0 && a.num < 100)
        for (int k = 0; k < a.num; k++)
            if (Obj s = ((Obj*)a.data)[k]; Alive(s))
                t.all.push_back(s);
    return t;
}

bool OnTruck(const Truck& t, Obj veh) {
    bool locked = false;
    Obj on = nullptr;
    for (Obj s : t.all)
        if (Get(s, "ParkingSlotVehicle", on) && on == veh && GetBool(s, "HasLockedVehicle", locked) && locked)
            return true;
    return false;
}

std::vector<Slot> FindSlots(const World& w, Obj ignore) {
    std::vector<Slot> r;
    std::vector<Info> infos;
    FindInfos(w, infos);
    std::vector<std::pair<Obj, FVector>> cars;
    for (auto& i : infos) {
        Obj v = nullptr;
        FVector p;
        if (!i.garage && Get(i.obj, "Vehicle", v) && Alive(v) && v != ignore && Location(v, p))
            cars.push_back({v, p});
    }
    g_track.ensure();
    for (auto& k : g_track.slots) {
        if (!k.alive())
            continue;
        Slot s{};
        s.obj = k.o;
        uint8_t zone = 0;
        bool hidden = false;
        FRotator rot;
        Obj on = nullptr, res = nullptr;
        FString id{};
        int32_t prio = 0;
        if (!Alive(s.obj) || !Get(s.obj, "ZoneType", zone) || zone < ZONE_WAREHOUSE || zone > ZONE_TUNING)
            continue;
        if (IsAName(s.obj, "BP_ParkingSlot_Indoor_C") || IsAName(s.obj, "BP_VehicleService_ParkingSlot_C") ||
            (GetBool(s.obj, "bHidden", hidden) && hidden))
            continue;
        if (!Location(s.obj, s.pos) || !Rotation(s.obj, rot))
            continue;
        s.type = zone;
        s.yaw = rot.yaw;
        Get(s.obj, "AutomationPriorityID", prio);
        s.order = prio;
        if (Get(s.obj, "ParkingID", id))
            s.id = A(Str(id));
        GetBool(s.obj, "AllowHeavyWeightVehicles", s.heavy);
        Get(s.obj, "ParkingSlotVehicle", on);
        Get(s.obj, "ReservedBy", res);
        s.taken = (on && on != ignore) || res;
        s.car = on;
        double c = std::cos(rot.yaw * RAD), n = std::sin(rot.yaw * RAD);
        for (auto& [v, p] : cars) {  // the vehicle's long side runs along the Y axis of the space
            double dx = p.x - s.pos.x, dy = p.y - s.pos.y;
            if (std::fabs(dx * c + dy * n) < 150 && std::fabs(-dx * n + dy * c) < 350 &&
                std::fabs(p.z - s.pos.z) < 300) {
                s.taken = true;
                if (!s.car)
                    s.car = v;
            }
        }
        r.push_back(s);
    }
    std::sort(r.begin(), r.end(), [](const Slot& a, const Slot& b) {
        return a.type != b.type ? a.type < b.type : a.order != b.order ? a.order < b.order : a.id < b.id;
    });
    return r;
}

Obj TruckZone(int place) {
    g_track.ensure();
    std::string home;
    if (Obj m = g_track.transport.alive() ? g_track.transport.o : nullptr) {
        Obj p = FindProp(ClassOf(m),
                         "WarehouseParkingSpot");  // soft reference: weak pointer, package, asset, path inside of it
        if (p && PropSize(p) == 40)
            home = A(Str(at<FString>(m, PropOff(p) + 24)));
    }
    if (home.empty())
        return nullptr;
    home = home.substr(home.rfind('.') + 1);
    Obj office = nullptr, other = nullptr;
    int n = 0;
    for (auto& k : g_track.truckZones)
        if (k.alive()) {
            if (!_stricmp(NameStr(NameOf(k.o)).c_str(), home.c_str()))
                office = k.o;
            else {
                other = k.o;
                n++;
            }
        }
    return place == PLACE_OFFICE ? office : office && n == 1 ? other : nullptr;
}

// The game puts the cab this far in front of the middle
static double TruckAhead(Obj veh) {
    return IsAName(veh, "BP_TowTruckBig_C") ? 1300 : 0;
}

void FindPlaces(const World& w, Snapshot& s) {
    for (int z : {ZONE_FRONT, ZONE_SIDE, ZONE_TUNING, ZONE_WAREHOUSE})
        s.areas.push_back({z});
    std::unordered_map<Obj, std::pair<int, std::string>> at;  // vehicle or vehicle data -> place
    auto near_ = [](Obj place, Obj veh) {
        FVector a, b;
        return Alive(veh) && Location(place, a) && Location(veh, b) && std::hypot(a.x - b.x, a.y - b.y) < 2000;
    };
    // Space numbers: the number in the game's own ID where every space of the area has one (front parking),
    // otherwise the order in which the game's robot fills the area.
    auto numbered = [](const std::string& id) {
        size_t u = id.rfind('_');
        std::string n = u == std::string::npos ? "" : id.substr(u + 1);
        return !n.empty() && n.size() < 4 && n.find_first_not_of("0123456789") == std::string::npos ? n : std::string();
    };
    std::vector<Slot> slots = FindSlots(w);
    std::map<int, bool> ids;
    std::map<int, int> count;
    for (auto& x : slots)
        ids[x.type] = (ids.count(x.type) ? ids[x.type] : true) && !numbered(x.id).empty();
    for (auto& x : slots) {
        for (auto& a : s.areas)
            if (a.type == x.type) {
                a.total++;
                a.free += !x.taken;
            }
        int nr = ++count[x.type];
        if (x.car)
            at[x.car] = {x.type, ids[x.type] ? numbered(x.id) : std::to_string(nr)};
    }
    {  // showroom: the turntables in the dealership
        std::vector<std::pair<std::string, Obj>> room;
        for (auto& k : g_track.slots)
            if (k.alive() && IsAName(k.o, "BP_ParkingSlot_Indoor_C")) {
                FString id{};
                Get(k.o, "ParkingID", id);
                room.push_back({A(Str(id)), k.o});
            }
        std::sort(room.begin(), room.end());
        bool own = !room.empty();
        for (auto& r : room)
            own = own && !numbered(r.first).empty();
        for (size_t i = 0; i < room.size(); i++) {
            Obj v = nullptr;
            if (Get(room[i].second, "ParkingSlotVehicle", v) && v)
                at[v] = {PLACE_SHOWROOM, own ? numbered(room[i].first) : std::to_string(i + 1)};
        }
        Area a{PLACE_SHOWROOM};
        for (auto& r : room) {
            bool hidden = false;
            Obj on = nullptr;
            if (GetBool(r.second, "bHidden", hidden) && hidden)
                continue;
            a.total++;
            a.free += Get(r.second, "ParkingSlotVehicle", on) && !Alive(on);
        }
        s.areas.push_back(a);
    }
    Truck truck = FindTruck(w);
    std::vector<Weak> all = g_track.places;
    all.insert(all.end(), g_track.zones.begin(), g_track.zones.end());
    for (auto& k : all) {  // workshops, lifts and loading spaces
        if (!k.alive())
            continue;
        Obj o = k.o, v = nullptr;
        if (IsAName(o, "BP_VehicleRepairLift_C")) {
            if (Get(o, "VehicleOnLift", v) && v)
                at[v] = {4, ""};
            continue;
        }
        if (IsAName(o, "BP_VehicleTowSlot_C")) {
            bool locked = false;
            if (!Get(o, "ParkingSlotVehicle", v) || !v || !GetBool(o, "HasLockedVehicle", locked) || !locked)
                continue;
            Call p(o, "GetParentActor");
            p.run();
            Obj on = p.out<Obj>("ReturnValue");
            bool big = p.ok && Alive(on) && (IsAName(on, "BP_TowTruckBig_C") || IsAName(on, "BP_TowDollyBig_C"));
            size_t nr = std::find(truck.all.begin(), truck.all.end(), o) - truck.all.begin();
            at[v] = {big ? PLACE_TRANSPORTER : PLACE_TOWTRUCK,
                     big && nr < truck.all.size() ? std::to_string(nr + 1) : ""};
            continue;
        }
        int type = IsAName(o, "BP_TuningZone_C") ? PLACE_TUNING : PLACE_OTHER;
        if (type == PLACE_OTHER) {
            Call z(o, "GetZoneType");
            z.run();
            uint8_t t = z.out<uint8_t>("ZoneType");
            if (z.ok && t <= PLACE_LOADING)
                type = t;
            else if (IsAName(o, "BP_InteractableZone_C"))
                continue;
        }
        for (const char* n : {"ParkingSlotVehicle", "VehicleIn", "VehicleInZone", "VehicleInAdditionalZone",
                              "VehicleBaseRef", "AnimatedVehicle"})
            if (Get(o, n, v) && v && !at.count(v) && near_(o, v))
                at[v] = {type, ""};
    }
    for (int z : {PLACE_OFFICE, PLACE_WHOLESALER}) {
        Obj o = TruckZone(z);
        FVector p, v;
        if (!o || !Location(o, p))
            continue;
        Area a{z, 1, 1};
        for (auto& c : s.cars)
            if (Alive(c.veh) && !at.count(c.veh) && !at.count(c.info) && Location(c.veh, v) &&
                std::hypot(v.x - p.x, v.y - p.y) < 500 + TruckAhead(c.veh)) {
                at[c.veh] = {z, ""};
                a.free = 0;
            }
        s.areas.push_back(a);
    }
    if (TruckZone(PLACE_OFFICE))
        for (auto& a : s.areas)
            a.remote = a.type <= ZONE_TUNING && !a.total;
    std::map<std::wstring, int> stored;  // position in the garage list of the game
    {
        FArray order{};
        if (w.garage && Get(w.garage, "CarOrder", order) && order.data && order.num > 0 && order.num < 10000)
            for (int i = 0; i < order.num; i++)
                stored[Str(((FString*)order.data)[i])] = i + 1;
    }
    for (auto& c : s.cars) {
        auto f = at.find(c.info);
        if (f == at.end() && c.veh)
            f = at.find(c.veh);
        if (c.garage) {
            c.place = PLACE_GARAGE;
            auto g = stored.find(c.id);
            if (g != stored.end())
                c.spot = std::to_string(g->second);
        } else if (f != at.end()) {
            c.place = f->second.first;
            c.spot = f->second.second;
        }
        c.info = c.veh = nullptr;
    }
    Truck& t = truck;
    int32_t limit = 0;
    if (w.garage && Get(w.garage, "StorageLimit", limit) && limit > 0) {
        MapView g(FindProp(ClassOf(w.garage), "StoredCars"), w.garage);
        if (g.ok)
            s.areas.push_back({PLACE_GARAGE, limit, std::max(0, limit - (int)g.items.size())});
    }
    if (t.truck) {
        Area a{PLACE_TRANSPORTER};
        if (t.connected)
            for (Obj x : t.slots) {
                a.total++;
                a.free += !SlotFull(x);
            }
        s.areas.push_back(a);
    }
}

bool GroundBelow(const World& w, FVector p, double up, double down, double& z) {
    Call c(w.system, "LineTraceSingle");
    c.in("WorldContextObject", w.gameMode)
        .in("Start", FVector{p.x, p.y, p.z + up})
        .in("End", FVector{p.x, p.y, p.z - down})
        .in("TraceChannel", (uint8_t)0)
        .in("bIgnoreSelf", true)
        .run();
    if (!c.ok || !c.outBool("ReturnValue"))
        return false;
    Obj hp = c.param("OutHit"), st = hp ? at<Obj>(hp, g_engine.typeData) : nullptr,
        ip = st ? FindProp(st, "ImpactPoint") : nullptr;
    if (!ip)
        return false;
    z = ((FVector*)(c.mem() + PropOff(hp) + PropOff(ip)))->z;
    return true;
}

static bool SpaceFree(const World& w, FVector center, FVector half, double yaw, std::vector<Obj> ignore) {
    Call c(w.system, "BoxTraceSingle");
    FArray ig{(uint8_t*)ignore.data(), (int)ignore.size(), (int)ignore.size()};
    c.in("WorldContextObject", w.gameMode)
        .in("Start", center)
        .in("End", FVector{center.x, center.y, center.z + 1})
        .in("HalfSize", half)
        .in("Orientation", FRotator{0, yaw, 0})
        .in("TraceChannel", (uint8_t)0)
        .in("ActorsToIgnore", ig)
        .in("bIgnoreSelf", true)
        .run();
    return c.ok && !c.outBool("ReturnValue");
}

bool SlotClear(Obj slot) {
    static uint8_t types[1] = {4};  // object type "Vehicle"
    Call c(slot, "GetBoxHitResult");
    c.in("ObjectTypes", FArray{types, 1, 1}).run();
    bool hit = c.outBool("ReturnValue");
    if (!c.ok)
        Log("  %s", c.err.c_str());
    return c.ok && !hit;
}

const char* MoveObstacle(Obj veh, Obj pawn, bool ride) {
    bool b[3] = {true, true, true};
    Obj trailer = nullptr, truck = nullptr;
    if (veh == pawn && !ride)
        return "You are sitting in this vehicle";
    if (!GetBool(veh, "IsHauled", b[0]) || !GetBool(veh, "IsOnTowdolly", b[1]) || !GetBool(veh, "IsWinched", b[2]) ||
        !Get(veh, "Trailer", trailer) || !Get(veh, "TowTruck_New", truck) || b[0] || b[1] || b[2] || trailer || truck)
        return "Vehicle is attached to a tow truck or trailer";
    return nullptr;
}

bool Place(Obj veh, FVector to, FRotator rot, std::string& err) {
    Obj move = nullptr;
    if (Get(veh, "VehicleMovementComponent", move) && Alive(move))
        Call(move, "StopMovementImmediately").run();
    Call c(veh, "K2_SetActorLocationAndRotation");
    c.in("NewLocation", to).in("NewRotation", rot).in("bSweep", false).in("bTeleport", true).run();
    if (!c.ok)
        err = c.err;
    return c.ok;
}

bool VehiclesClear(const World& w, FVector center, FVector half, double yaw, std::vector<Obj> ignore,
                   std::string& err) {
    static uint8_t types[1] = {4};  // object type "Vehicle"
    Call c(w.system, "BoxTraceSingleForObjects");
    c.in("WorldContextObject", w.gameMode)
        .in("Start", center)
        .in("End", FVector{center.x, center.y, center.z + 1})
        .in("HalfSize", half)
        .in("Orientation", FRotator{0, yaw, 0})
        .in("ObjectTypes", FArray{types, 1, 1})
        .in("ActorsToIgnore", FArray{(uint8_t*)ignore.data(), (int)ignore.size(), (int)ignore.size()})
        .in("bIgnoreSelf", true)
        .run();
    bool hit = c.outBool("ReturnValue");
    err = c.ok ? "Another vehicle is in the way" : c.err;
    return c.ok && !hit;
}

bool FindNearPlayer(const World& w, Obj pawn, Obj veh, bool heavy, FVector& to, double& yaw, std::string& err) {
    auto fail = [&](const char* e) {
        err = e;
        return false;
    };
    double z = 0;
    if (IsAName(pawn, "BP_VehicleBase_C"))
        return fail("Get out of your vehicle first");
    FVector me;
    FRotator look;
    if (!Location(pawn, me) || !Rotation(pawn, look))
        return fail("Player not found");
    // Position of the driver's door relative to the vehicle: x forward, y right
    double lx = 20, ly = -95;
    Obj door = nullptr;
    if (veh && Get(veh, "DoorBox", door) && Alive(door)) {
        Call d(door, "K2_GetComponentLocation");
        d.run();
        FVector p = d.out<FVector>("ReturnValue"), v;
        FRotator vr;
        if (d.ok && Location(veh, v) && Rotation(veh, vr)) {
            double c = std::cos(vr.yaw * RAD), s = std::sin(vr.yaw * RAD), dx = p.x - v.x, dy = p.y - v.y,
                   x = dx * c + dy * s, y = -dx * s + dy * c;
            if (std::fabs(y) > 50 && std::fabs(y) < 250 && std::fabs(x) < 300) {
                lx = x;
                ly = y;
            }
        }
    }
    yaw = look.yaw + (ly < 0 ? -90 : 90);  // the door side faces the player
    double c = std::cos(yaw * RAD), s = std::sin(yaw * RAD), gap = 110;
    to.x = me.x + std::cos(look.yaw * RAD) * gap - lx * c + ly * s;
    to.y = me.y + std::sin(look.yaw * RAD) * gap - lx * s - ly * c;
    to.z = me.z;
    if (!GroundBelow(w, to, 150, 500, z))
        return fail("Not enough space here");
    to.z = z;
    std::vector<Obj> ignore{pawn};
    if (veh)
        ignore.push_back(veh);
    if (!SpaceFree(w, {to.x, to.y, z + 110}, {heavy ? 450.0 : 240.0, heavy ? 130.0 : 95.0, 50}, yaw, ignore))
        return fail("Not enough space here");
    to.z += 5;
    return true;
}

bool FindSpace(const World& w, int zone, Obj veh, bool heavy, FVector& to, double& yaw, std::string& err) {
    auto fail = [&](const char* e) {
        err = e;
        return false;
    };
    double z = 0;
    g_track.step(0);
    const Slot* best = nullptr;
    bool any = false, loaded = false, known = false;
    auto slots = FindSlots(w, veh);
    for (auto& s : slots) {
        known |= s.type == zone;
        if (s.type != zone || s.taken || (heavy && !s.heavy))
            continue;
        any = true;
        if (!GroundBelow(w, s.pos, 100, 250, z))
            continue;
        loaded = true;
        if (SlotClear(s.obj)) {
            best = &s;
            break;
        }
    }
    if (!best)
        return fail(!known || (any && !loaded) ? "This parking area is not loaded right now. Go closer to it."
                                               : "No free space in this area");
    to = best->pos;
    yaw = best->yaw + 90;  // same orientation the game uses
    Log("  parking space %s", best->id.c_str());
    return true;
}

}  // namespace game
