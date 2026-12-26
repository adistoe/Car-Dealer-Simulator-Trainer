// Finds the central game objects and reads basic data from them.
#pragma once
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "game/types.h"

namespace game {

// Parking spaces, the photo studio and the economy system are found by walking through the engine's object list. The
// world is streamed, so this is repeated in small portions while the game is running.
struct Tracker {
    std::vector<Weak> slots, zones, places, truckZones, computers;
    Weak economy, deals[5], robots, transport, dealership, warranty,
        delivery;  // places: all other places a vehicle can stand on
                   // deals: wholesaler, car fleets, junkyard, pawn shop, wholesaler delivery
    std::unordered_map<Obj, int> kinds;
    int next = 0;
    bool complete = false;

    static void add(std::vector<Weak>& v, Obj o) {
        for (auto& x : v)
            if (x.o == o && x.alive())
                return;
        Weak k;
        k.set(o);
        v.push_back(k);
    }

    static void prune(std::vector<Weak>& v) {
        v.erase(std::remove_if(v.begin(), v.end(), [](const Weak& x) { return !x.alive(); }), v.end());
    }

    void step(ULONGLONG budgetUs) {  // 0 = the whole list at once
        LARGE_INTEGER f, t0, t;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&t0);
        if (!budgetUs)
            next = 0;
        if (!next) {
            kinds.clear();
            prune(slots);
            prune(zones);
            prune(places);
            prune(truckZones);
            prune(computers);
        }
        int n = NumObjs();
        for (; next < n; next++) {
            if (budgetUs && !(next & 1023)) {
                QueryPerformanceCounter(&t);
                if ((ULONGLONG)(t.QuadPart - t0.QuadPart) * 1000000 / f.QuadPart > budgetUs) {
                    next++;
                    return;
                }
            }
            uint8_t* it = ItemAt(next);
            if (!ItemAlive(it))
                continue;
            Obj o = *(Obj*)it, c = ClassOf(o);
            if (!c || (at<uint32_t>(o, O_FLAGS) & 0x30))
                continue;  // class default objects and templates
            auto k = kinds.find(c);
            int kind = k != kinds.end()
                           ? k->second
                           : (kinds[c] = IsAName(o, "BP_ParkingSlot_Automation_C")          ? 1
                                         : IsAName(o, "BP_PhotoZone_C")                     ? 2
                                         : IsAName(o, "BP_EconomySystem_C")                 ? 3
                                         : IsAName(o, "BPS_Wholesale_Subsystem_C")          ? 4
                                         : IsAName(o, "BPS_Autofleet_Subsystem_C")          ? 5
                                         : IsAName(o, "BP_JunkAppSubsystem_C")              ? 6
                                         : IsAName(o, "BPS_PawnShop_Subsystem_C")           ? 7
                                         : IsAName(o, "BPS_WholesalerDelivery_Subsystem_C") ? 8
                                         : IsAName(o, "BP_AutomationRoboticManager_C")      ? 9
                                         : IsAName(o, "BP_TransporterVehicleManager_C")     ? 10
                                         : IsAName(o, "BP_TransporterZone_C")               ? 12
                                         : IsAName(o, "BP_DealerShipSubsystem_C")           ? 13
                                         : IsAName(o, "BPS_Warranty_Subsystem_C")           ? 14
                                         : IsAName(o, "BP_OfficeComputer_C")                ? 15
                                         : IsAName(o, "BP_DeliveryManager_C")               ? 16
                                         : IsAName(o, "BP_ParkingSlot_Base_C") || IsAName(o, "BP_InteractableZone_C") ||
                                                 IsAName(o, "BP_PaintZone_C") || IsAName(o, "BP_VehicleRepairLift_C") ||
                                                 IsAName(o, "BP_TuningZone_C") || IsAName(o, "BP_UndergroundGarage_C")
                                             ? 11
                                             : 0);
            if (kind == 1)
                add(slots, o);
            else if (kind == 2)
                add(zones, o);
            else if (kind == 3)
                economy.set(o);
            else if (kind == 9)
                robots.set(o);
            else if (kind == 10)
                transport.set(o);
            else if (kind == 11)
                add(places, o);
            else if (kind == 12)
                add(truckZones, o);
            else if (kind == 13)
                dealership.set(o);
            else if (kind == 14)
                warranty.set(o);
            else if (kind == 15)
                add(computers, o);
            else if (kind == 16)
                delivery.set(o);
            else if (kind > 3)
                deals[kind - 4].set(o);
        }
        next = 0;
        complete = true;
    }

    void ensure() {
        if (!complete)
            step(0);
    }
};

struct FRotator {
    double pitch, yaw, roll;
};

inline constexpr double RAD = 3.14159265358979323846 / 180;

struct FTransform {
    double qx = 0, qy = 0, qz = 0, qw = 1, x = 0, y = 0, z = 0, p0 = 0, sx = 1, sy = 1, sz = 1, p1 = 0;
};

extern void (*Log)(const char* fmt, ...);
extern std::map<std::wstring, std::wstring> g_carNames;
extern Tracker g_track;

const char* LockText(Lock l);
std::wstring W(const std::string& s);
std::string A(const std::wstring& s);
std::wstring Str(const FString& s);
inline const char* const NO_SAVE_LOADED = "No save loaded. Load your save first.";
bool FindWorld(World& w, std::string& err);
bool MakeName(const World& w, const std::string& s, FName& out);

// Sport and race parts belong to the tuning DLC; ask the game whether it is active.
bool HasDlc(const World& w, uint8_t type);

bool HasTuningDlc(const World& w);

// Language the game is running in, e.g. "de" or "en-US"
std::wstring GameLanguage();

bool Location(Obj actor, FVector& v);
Obj PlayerPawn(const World& w);
bool Rotation(Obj actor, FRotator& r);

Obj FindClass(const char* name);

}  // namespace game
