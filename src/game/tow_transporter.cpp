#include "game/tow_transporter.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "game/world.h"

namespace game {

// For all trips of the employee (own vehicles, new vehicles, car fleets, junkyard), the game counts
// LeftDeliveryDuration down once per second. At every multiple of SecondsPerVehicle it loads one vehicle, at 0 the
// transporter is back. This skips only the waiting in between, so that the game still loads every vehicle itself. It
// acts only after the game has counted, because after loading a save the game looks for a countdown that stands still.
static double SkipWaiting(double left, double perVehicle, double extra) {
    int now = (int)std::floor(left + 0.5), step = (int)std::floor(perVehicle + 0.5);
    if (now < 2 || step < 1)
        return left;
    int load = (now - 1) / step * step;  // the next count at which a vehicle is loaded or the trip ends
    return left - std::min((int)extra, now - 1 - load);
}

void TransportTick(const World& w, double factor) {
    static Weak trip;
    static float last;
    static double leaving = -1;
    if (factor <= 1) {
        trip = Weak();
        leaving = -1;
        return;
    }
    if (!g_track.transport.alive()) {
        g_track.step(2000);
        return;
    }
    Obj m = g_track.transport.o;
    uint8_t state = 0;
    float left = 0, per = 0, limit = 0;
    bool loaded = false, driving = false;
    if (!GetBool(w.gameMode, "Loaded", loaded) || !loaded || !Get(m, "ManagerState", state) ||
        !Get(m, "LeftDeliveryDuration", left) || !Get(m, "SecondsPerVehicle", per)) {
        trip = Weak();
        leaving = -1;
        return;
    }
    if (state == 2 && trip.o == m && left < last && left > 0) {  // 2 = on the way
        float to = (float)SkipWaiting(left, per, factor - 1);
        if (to < left) {
            Call(m, "SetLeftDeliveryDuration").in("NewLeftDuration", to).run();
            Get(m, "LeftDeliveryDuration", left);
        }
    }
    if (state == 2) {
        trip.set(m);
        last = left;
    } else
        trip = Weak();
    // The drive to the exit: after TransporterLeaveTimeout seconds the game treats the transporter as gone. This
    // happens earlier here, but not before the trailer had time to get attached.
    if (state != 1 || !GetBool(m, "IsTruckLeaving", driving) || !driving || !Get(m, "TransporterLeaveTimeout", limit)) {
        leaving = -1;
        return;
    }
    Call t(w.gameplay, "GetTimeSeconds");
    t.in("WorldContextObject", w.gameMode).run();
    double now = t.out<double>("ReturnValue");
    if (!t.ok)
        return;
    if (leaving < 0 || now < leaving)
        leaving = now;
    if (now - leaving >= std::max(5.0, limit / factor)) {
        Call(m, "OnTruckLeftTImeLimitReached").run();
        leaving = now;
        Log("transporter: left");
    }
}

}  // namespace game
