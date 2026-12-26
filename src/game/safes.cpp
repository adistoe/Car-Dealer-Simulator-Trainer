#include "game/safes.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "game/auto_sell.h"
#include "game/extras.h"
#include "game/trucks.h"
#include "game/vehicles.h"
#include "game/world.h"

namespace game {

struct Lockpick {
    Weak handler;
    std::vector<double> odds;  // the values of the game
};

static Lockpick g_lockpick;

void SafeTick(const World& w, Obj pc, const std::set<std::wstring>& locked, SafeOut& out) {
    static Weak mode;
    static ULONGLONG since, next;
    bool loaded = false;
    const ULONGLONG now = GetTickCount64();
    if (!GetBool(w.gameMode, "Loaded", loaded) || !loaded) {
        mode = Weak();
        return;
    }
    if (mode.o != w.gameMode || !mode.alive()) {
        mode.set(w.gameMode);
        since = now;
    }
    if (now - since < 10000 || now < next || MenuOpen(pc))
        return;  // the inventory is filled while a save is loading
    next = now + 1000;
    Obj inv = nullptr;
    if (!Get(pc, "BP_InventoryComp", inv) || !Alive(inv))
        return;
    std::vector<Info> all;
    FindInfos(w, all);
    for (auto& i : all) {
        Obj veh = nullptr, trunk = nullptr;
        if (i.garage || !Get(i.obj, "Vehicle", veh))
            continue;
        auto safes = Safes(veh, trunk);
        if (safes.empty() || LockReason(i) != L_FREE)
            continue;
        std::wstring id = CarId(i.obj);
        if (locked.count(id))
            continue;
        for (Obj safe : safes) {
            Call f(inv, "GetFreeSpaceLeft");
            f.run();
            if (!f.ok)
                return;
            out.from = CarName(w, i.obj, id);
            if (f.out<int32_t>("NumberOfFreeSpace") < 9) {
                out.full = true;
                return;
            }  // the game opens a safe only with 8 free slots
            if (!MoveItem(safe, trunk, inv)) {
                out.full = true;
                return;
            }
            auto left = Safes(veh, trunk);
            if (std::find(left.begin(), left.end(), safe) != left.end()) {
                Log("safe: not removed from the trunk");
                next = ~0ull;
                return;
            }
            out.taken++;
            Log("safe taken from [%s]", A(id).c_str());
        }
    }
}

// Picking a lock takes LootTime seconds. The result is one roll: up to "Success" the lock opens, up to "Fail" nothing
// happens, above that the lockpick breaks. With "Fail" at 1 it never breaks.
static const char* const ODDS[] = {"CommonSuccessMap", "UncommonSuccessMap", "RareSuccessMap"};

template <class F>
static void EachOdds(Obj picker, F f) {
    size_t n = 0;
    for (const char* m : ODDS) {
        MapView v(FindProp(ClassOf(picker), m), picker);
        Obj st = v.ok ? at<Obj>(v.valProp, g_engine.typeData) : nullptr, p = st ? FindProp(st, "Fail", true) : nullptr;
        if (p && PropSize(p) == 8)
            for (auto& kv : v.items)
                f(n++, *(double*)(kv.second + PropOff(p)));
    }
}

static void OddsOff() {
    if (g_lockpick.handler.alive())
        EachOdds(g_lockpick.handler.o, [](size_t n, double& v) {
            if (v == 1 && n < g_lockpick.odds.size())
                v = g_lockpick.odds[n];
        });
    g_lockpick.handler = Weak();
    g_lockpick.odds.clear();
}

void LocksOff() {
    OddsOff();
    Untune("LootTime");
}

void LockTick(Obj pc, bool keep, bool instant) {
    Obj h = nullptr;
    if (!Get(pc, "BPC_LootHandler", h) || !Alive(h))
        return;
    if (!instant)
        Untune("LootTime");
    else
        Tune(h, "LootTime", 0.01);
    if (!keep) {
        OddsOff();
        return;
    }
    if (g_lockpick.handler.o != h || !g_lockpick.handler.alive()) {
        g_lockpick.handler.set(h);
        g_lockpick.odds.clear();
        EachOdds(h, [](size_t, double& v) { g_lockpick.odds.push_back(v); });
    }
    EachOdds(h, [](size_t, double& v) { v = 1; });
}

}  // namespace game
