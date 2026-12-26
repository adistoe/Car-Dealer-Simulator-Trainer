#include "game/paint.h"

#include <cstdint>
#include <cstring>
#include <string>

#include "game/vehicles.h"
#include "game/world.h"

namespace game {

Result Repaint(const std::wstring& id, int color) {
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
        Log("  paint: %s", e);
        return r;
    };
    Obj info = inf.obj, veh = nullptr;
    if (!inf.garage)
        Get(info, "Vehicle", veh);
    if (IsServiceVehicle(id, veh))
        return fail("The tow vehicles have paints of their own");
    int now = ColorOf(info);
    if (now < 0 || color < 0 || color >= COLOR_CHOICES)
        return fail("The color cannot be read");
    if (now == color) {
        r.kind = Result::UNCHANGED;
        return r;
    }
    bool tuned = false;
    if (inf.garage) {
        FString js{};
        if (Get(info, "GarageVehicleJsonData", js) && js.data && js.num > 0)
            tuned = std::wstring(js.data, js.num - 1).find(L"BP_VehicleTuningComponent") != std::wstring::npos;
    } else {
        Call c(veh, "IsTuningCar");
        c.run();
        Obj p = c.param("IsTuned");
        if (!p)
            return fail(c.err.c_str());
        tuned = BoolGet(p, c.mem());
    }
    if (tuned || now >= COLOR_CHOICES)
        return fail("Tuned vehicles can only be painted in the tuning workshop");
    if (color >= COLOR_SUPER) {
        double sum = 0;
        for (const char* f : {"GetScoreForVisuals", "GetScoreForBodyWork", "GetScoreForParts"}) {
            Call c(info, f);
            c.run();
            double v = c.out<double>("Score");
            if (!c.ok)
                return fail(c.err.c_str());
            sum += v;
        }
        if (sum / 3 < 0.95)
            return fail("Special colors need a condition of at least 95 %. Repair it first");
    }
    if (inf.garage) {  // parked vehicles consist of data only; the game paints them when they drive out
        uint8_t *name = ColorField(info, "ColorName", 1), *rgb = ColorField(info, "Color", 16);
        if (!name || !rgb)
            return fail("The color cannot be read");
        float v[4] = {COLORS[color].r, COLORS[color].g, COLORS[color].b, 1.0f};
        memcpy(rgb, v, 16);
        *name = (uint8_t)color;
    } else {
        Call c(info, "SetColor");
        c.in("Color", (uint8_t)color).run();
        if (!c.ok)
            return fail(c.err.c_str());
    }
    if (ColorOf(info) != color)
        return fail("The game did not take over the change");
    Log("  paint: %d -> %d%s", now, color, inf.garage ? " (garage)" : "");
    r.kind = Result::DONE;
    return r;
}

}  // namespace game
