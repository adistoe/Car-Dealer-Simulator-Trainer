#include "game/spawn.h"

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <string>

#include "game/parking.h"
#include "game/repair.h"
#include "game/vehicles.h"
#include "game/world.h"

namespace game {

bool Spawn(int model, int color, int zone, std::wstring& id, std::string& err) {
    World w;
    if (!FindWorld(w, err))
        return false;
    auto fail = [&](const char* e) {
        err = e;
        Log("  spawn: %s", e);
        return false;
    };
    if (model < 0 || model >= MODEL_COUNT || color < 0 || color >= COLOR_CHOICES)
        return fail("Choose a model and a color");
    const Model& m = MODELS[model];
    Obj pawn = PlayerPawn(w);
    if (!pawn || !w.system)
        return fail("Player not found");
    Call l(w.gameMode, "IsVehicleLimitReached");
    l.run();
    if (!l.ok || l.outBool("Result"))
        return fail("The vehicle limit is reached");
    Call make(w.gameMode, "CreateVehicleInfo"), build(w.gameMode, "CreateVehicleBase"),
        drop(w.gameMode, "DestroyVehicle");
    for (Call* c : {&make, &build, &drop})
        if (!c->ok)
            return fail(c->err.c_str());
    FVector to{};
    double yaw = 0;  // look for the place first, so that nothing has to be undone
    if (zone == ZONE_POSITION ? !FindNearPlayer(w, pawn, nullptr, m.heavy, to, yaw, err)
                              : !FindSpace(w, zone, nullptr, m.heavy, to, yaw, err)) {
        std::string e = err;
        return fail(e.c_str());
    }

    make.in("ModelName", m.id).in("NewCarID", FString{nullptr, 0, 0}).in("ForceUndamagedCondition", true).run();
    if (!make.ok)
        return fail(make.err.c_str());
    Obj info = make.out<Obj>("VehicleInfoObject");
    if (!Alive(info) || (id = CarId(info)).empty())
        return fail("The game did not create the vehicle");
    auto undo = [&](const char* e) {
        drop.in("CarID", FString{id.c_str(), (int)id.size() + 1, (int)id.size() + 1})
            .in("TemporaryDestroy", false)
            .in("SkipGenericEventRemoval", true)
            .run();
        return fail(e);
    };
    uint8_t* b;
    Obj p = PresetField(info, "Model", b), veh = nullptr;
    if (!p || PropSize(p) != 1 || b[PropOff(p)] != m.id)
        return undo("The game created another model");
    // The same values as for a vehicle from the authorized dealer, but as an ordinary one that can be negotiated
    Set(info, "ProductionYear", m.year);
    for (const char* n :
         {"InitMileage", "CurrentMileage", "OdometerMileageOrigin", "OdometerMileageLimit", "BuyingPlayerPrice"})
        Set(info, n, 0.0);
    for (const char* n : {"InitialDirtValue", "CurrentDirtValue", "InitialRustValue", "CurrentRustValue"})
        Set(info, n, 1.0);
    Set(info, "CurPolishValue", 0.5);
    Set(info, "CurWashValue", 0.5);
    SetBool(info, "CarplateCleaned", true);
    uint8_t *name = ColorField(info, "ColorName", 1), *rgb = ColorField(info, "Color", 16);
    if (!name || !rgb)
        return undo("The color cannot be read");
    float v[4] = {COLORS[color].r, COLORS[color].g, COLORS[color].b, 1.0f};
    memcpy(rgb, v, 16);
    *name = (uint8_t)color;  // the game paints the vehicle with it

    build.in("VehicleInfoObject", info)
        .in("Location", to)
        .in("Rotation", FRotator{0, yaw, 0})
        .in("CreateWashable", true)
        .in("SetupWashableMasks", true)
        .run();
    if (!build.ok)
        return undo(build.err.c_str());
    if (!Get(info, "Vehicle", veh) || !Alive(veh))
        return undo("The game did not create the vehicle");
    Call own(veh, "SetPlayerOwned");
    own.in("PlayerOwned", true).run();
    if (!own.ok)
        return undo(own.err.c_str());
    g_wet[id] = GetTickCount64();
    Log("  spawned %ls %ls (model %d, color %d) at %.0f %.0f %.0f, id %ls", m.brand, m.name, m.id, color, to.x, to.y,
        to.z, id.c_str());
    return true;
}

Result FinishSpawn(const std::wstring& id) {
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
    if ((r.lock = LockReason(inf)) != L_FREE) {
        r.kind = Result::LOCKED;
        return r;
    }
    if (!inf.garage) {
        Call c(inf.obj, "SetDirtValue");
        c.in("DirtValue", 1.0).in("WaxAndPolish", true).run();
        if (!c.ok)
            Log("  ERROR %s", c.err.c_str());
    }
    Options o;
    o.mileage = true;
    return Improve(id, o);
}

}  // namespace game
