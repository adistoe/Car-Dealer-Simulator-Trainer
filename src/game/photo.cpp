#include "game/photo.h"

#include <windows.h>

#include <cmath>
#include <cstdint>
#include <string>

#include "game/parking.h"
#include "game/teleport.h"
#include "game/vehicles.h"
#include "game/world.h"

namespace game {

struct Shoot {
    Weak veh, zone;
    std::wstring id;
    FVector pos, last;
    FRotator rot, lastRot;
    int phase = 0, turn = 0, before = 0, still = 0;
    bool moved = false;
    DWORD since = 0;
};

static Shoot g_shoot;

static int PhotoCount(const std::wstring& id) {
    Call c(g_track.economy.alive() ? g_track.economy.o : nullptr, "GetPhotoCountForCar");
    c.in("CarID", FString{id.c_str(), (int)id.size() + 1, (int)id.size() + 1}).run();
    int n = c.out<int32_t>("Count");
    return c.ok ? n : -1;
}

static void DropOldPhotos(const std::wstring& id,
                          int count) {  // removes the first (= older) pictures of a vehicle from the list
    Obj eco = g_track.economy.alive() ? g_track.economy.o : nullptr,
        p = eco ? FindProp(ClassOf(eco), "PhotoInfos") : nullptr;
    if (!p || PropSize(p) != 16)
        return;
    FArray& a = *(FArray*)(eco + PropOff(p));
    Obj* d = (Obj*)a.data;
    int to = 0;
    for (int i = 0; i < a.num; i++) {
        FString s{};
        if (count > 0 && Alive(d[i]) && Get(d[i], "CarIndex", s) && Str(s) == id) {
            count--;
            continue;
        }
        d[to++] = d[i];
    }
    a.num = to;
}

static bool PlaceInStudio(const World& w, std::string& err) {
    Obj zone = g_shoot.zone.o, box = nullptr;
    FRotator zr;
    double z = 0;
    if (!Get(zone, "CarZoneBox", box) || !Alive(box) || !Rotation(zone, zr)) {
        err = "Photo studio not readable";
        return false;
    }
    Call l(box, "K2_GetComponentLocation");
    l.run();
    FVector c = l.out<FVector>("ReturnValue");
    Call e(box, "GetScaledBoxExtent");
    e.run();
    FVector x = e.out<FVector>("ReturnValue");
    if (!l.ok || !e.ok) {
        err = "Photo studio not readable";
        return false;
    }
    if (!GroundBelow(w, c, 50, 400, z)) {
        err = "The photo studio is not loaded right now. Go closer to it.";
        return false;
    }
    static const double along[3] = {0, 180, -90}, across[3] = {-90, 90, 0};
    g_shoot.moved = true;
    return Place(g_shoot.veh.o, {c.x, c.y, z + 5}, {0, zr.yaw + (x.x > x.y * 1.2 ? along : across)[g_shoot.turn], 0},
                 err);
}

static void PhotoReturn() {
    std::string e;
    if (g_shoot.moved && g_shoot.veh.alive())
        Place(g_shoot.veh.o, {g_shoot.pos.x, g_shoot.pos.y, g_shoot.pos.z + 3}, g_shoot.rot, e);
    g_shoot = Shoot();
}

void PhotoAbort() {
    if (g_shoot.phase == 1)
        PhotoReturn();
}

// Loads the full textures of a vehicle, no matter how far away the player is.
static void LoadTextures(Obj info, Obj veh) {
    Obj body = nullptr;
    Get(info, "WashableVehicle", body);
    for (Obj o : {veh, body})
        if (Alive(o))
            Call(o, "PrestreamTextures")
                .in("Seconds", 15.0f)
                .in("bEnableStreaming", true)
                .in("CinematicTextureGroups", (int32_t)0)
                .run();
}

// Has the vehicle stopped moving since the last few checks?
static bool Standing() {
    Shoot& s = g_shoot;
    FVector p{};
    FRotator q{};
    if (!Location(s.veh.o, p) || !Rotation(s.veh.o, q))
        return false;
    auto turned = [](double a, double b) { return std::fabs(std::remainder(a - b, 360.0)); };
    bool same = std::hypot(p.x - s.last.x, p.y - s.last.y) < 0.1 && std::fabs(p.z - s.last.z) < 0.1 &&
                turned(q.pitch, s.lastRot.pitch) < 0.05 && turned(q.yaw, s.lastRot.yaw) < 0.05 &&
                turned(q.roll, s.lastRot.roll) < 0.05;
    s.still = same ? s.still + 1 : 0;
    s.last = p;
    s.lastRot = q;
    return s.still >= 3;
}

// Does the same as the studio's own start, but without the two seconds of flashes and sounds before the pictures.
static bool SkipFlashes(const World& w, Obj zone, Obj veh) {
    Obj info = nullptr;
    bool busy = false;
    if (!Get(veh, "VehicleInfoObject", info) || !Alive(info) || !GetBool(zone, "isProgress", busy) || busy)
        return false;
    Call reserve(info, "AddReservation"), energy(w.gameMode, "AddUsage_Energy"), start(zone, "StartPhotoProcess");
    reserve.in("Owner", zone);
    energy.in("Value", 5.0);
    if (!reserve.ok || !energy.ok || !start.ok || !Set(zone, "ProcessVehicle", veh))
        return false;
    reserve.run();
    SetBool(zone, "isProgress", true);
    energy.run();
    start.run();
    return true;
}

static bool StartStudio(const World& w, std::string& err) {
    Obj zone = g_shoot.zone.o;
    bool busy = false;
    g_shoot.before = PhotoCount(g_shoot.id);
    if (!SkipFlashes(w, zone, g_shoot.veh.o)) {
        Call c(zone, "AutomationStartTask");
        c.run();
        GetBool(zone, "isProgress", busy);
        if (!c.ok || !busy) {
            err = "The studio did not start";
            return false;
        }
    }
    g_shoot.phase = 2;
    g_shoot.since = GetTickCount();
    Log("  studio started, %d pictures before", g_shoot.before);
    return true;
}

Result PhotoBegin(const std::wstring& id) {
    Result r;
    World w;
    Info inf{};
    r.kind = Result::FAILED;
    g_shoot = Shoot();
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
        Log("  photo: %s", e);
        return r;
    };
    if (inf.garage)
        return fail("not possible in the garage");
    Obj veh = nullptr, pawn = PlayerPawn(w);
    Get(inf.obj, "Vehicle", veh);
    if (!pawn || !w.system)
        return fail("Player not found");
    if (veh == pawn)
        return fail("You are sitting in this vehicle");
    if (!PresetBool(inf.obj, "CanBeSold"))
        return fail("The studio does not accept this vehicle");
    g_track.step(0);
    if (!g_track.economy.alive())
        return fail("Photo studio not readable");
    FVector me, p;
    Location(pawn, me);
    Obj zone = nullptr;
    double best = 1e18;
    for (auto& k : g_track.zones) {
        bool hidden = false;
        if (!k.alive() || !Location(k.o, p) || (GetBool(k.o, "bHidden", hidden) && hidden))
            continue;
        double d = std::hypot(p.x - me.x, p.y - me.y);
        if (d < best) {
            best = d;
            zone = k.o;
        }
    }
    if (!zone)
        return fail("The photo studio is not loaded right now. Go closer to it.");
    bool busy = true, reserved = true;
    Obj in = nullptr, panel = nullptr;
    if (!GetBool(zone, "isProgress", busy) || !GetBool(zone, "AutomationStationReserved", reserved) ||
        !Get(zone, "VehicleIn", in) || !Get(zone, "PhotoZoneWidget", panel))
        return fail("Photo studio not readable");
    if (busy || reserved || Alive(panel))
        return fail("The photo studio is occupied");
    g_shoot.id = id;
    g_shoot.veh.set(veh);
    g_shoot.zone.set(zone);
    g_shoot.since = GetTickCount();
    double z;
    if (!Location(veh, g_shoot.pos) || !Rotation(veh, g_shoot.rot))
        return fail("Photo studio not readable");
    if (in != veh) {
        if (const char* why = MoveObstacle(veh, pawn))
            return fail(why);
        Call c(zone, "CheckForObjectsInside");
        c.run();
        if (in || !c.ok || c.outBool("Result"))
            return fail("The photo studio is occupied");
    }
    if (in != veh) {
        if (!GroundBelow(w, g_shoot.pos, 100, 400, z))
            return fail("The vehicle is too far away. Go closer to it");
        std::string e;
        if (!PlaceInStudio(w, e)) {
            PhotoReturn();
            return fail(e.c_str());
        }
    }
    LoadTextures(inf.obj, veh);
    g_shoot.phase = 1;
    r.kind = Result::DONE;
    return r;
}

bool PhotosFirst(const std::wstring& id, int zone) {
    World w;
    Info inf{};
    Obj veh = nullptr;
    std::string err;
    FVector to{};
    double yaw = 0;
    if (!FindWorld(w, err) || !FindInfo(w, id, inf))
        return false;
    g_track.ensure();
    int n = PhotoCount(id);
    bool map = !inf.garage && Get(inf.obj, "Vehicle", veh) && Alive(veh);
    if (!map || n) {
        Log("  parked first: %s, %d pictures", inf.garage ? "in the garage" : map ? "on the map" : "not on the map", n);
        return false;
    }
    return FindSpace(w, zone, veh, PresetBool(inf.obj, "IsHeavyWeightVehicle"), to, yaw, err);
}

PhotoState PhotoStep(std::string& err, int parkIn, bool* parked) {
    Shoot& s = g_shoot;
    World w;
    DWORD age = GetTickCount() - s.since;
    auto fail = [&](const char* e) {
        err = e;
        Log("  photo: %s", e);
        PhotoReturn();
        return PHOTO_FAILED;
    };
    if (!s.phase || !FindWorld(w, err) || !s.veh.alive() || !s.zone.alive())
        return fail("The photo studio is not loaded right now. Go closer to it.");
    bool busy = false;
    Obj in = nullptr;
    GetBool(s.zone.o, "isProgress", busy);
    Get(s.zone.o, "VehicleIn", in);
    if (s.phase == 1) {
        if (busy)
            return fail("The photo studio is occupied");
        bool still = Standing();
        if (in == s.veh.o &&
            ((still && age > 1000) || age > 2500)) {  // settled, textures loaded and accepted by the studio
            Obj pawn = PlayerPawn(w);
            if (s.veh.o == pawn)
                return fail("You are sitting in this vehicle");
            if (std::string e; !StartStudio(w, e))
                return fail(e.c_str());
        } else if (age > 3500) {
            if (!s.moved || ++s.turn > 2)
                return fail("The vehicle does not fit into the studio");
            if (!PlaceInStudio(w, err))
                return fail(std::string(err).c_str());
            s.since = GetTickCount();
        }
        return PHOTO_BUSY;
    }
    if (busy)
        return age > 45000 ? fail("The studio did not finish") : PHOTO_BUSY;
    int now = PhotoCount(s.id);
    if (now <= s.before)
        return fail("The studio took no pictures");
    DropOldPhotos(s.id, s.before);
    Log("  %d new pictures", now - s.before);
    if (parkIn >= 0 && Teleport(s.id, parkIn).kind == Result::DONE) {
        g_shoot = Shoot();
        if (parked)
            *parked = true;
    } else
        PhotoReturn();
    return PHOTO_DONE;
}

}  // namespace game
