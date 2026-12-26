// Reads the vehicles and why some of them must not be touched.
#pragma once
#include <windows.h>

#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "game/parking.h"
#include "game/types.h"
#include "game/world.h"

namespace game {

struct PartField {
    int durability = -1, id = -1, initial = -1;
    Obj installed = nullptr;
    bool ok = false;
};

struct Part {
    std::string map, slot, id, initial;
    FName slotName;
    bool installed;
    double durability;
};

// Paint colors: the game's E_VehiclePaintColor in its order, with the values of DT_VehiclePaintColors.
// The last two cannot be chosen: "Custom" belongs to the tuning workshop, "Wholesaler" to the transporter.
struct PaintColor {
    const wchar_t* name;
    float r, g, b;
};

inline const PaintColor COLORS[] = {{L"Black", 0.002125f, 0.002125f, 0.002125f},
                                    {L"Silver", 0.520996f, 0.520996f, 0.520996f},
                                    {L"Red", 0.723055f, 0.005605f, 0.01096f},
                                    {L"Blue", 0.002428f, 0.07036f, 0.318547f},
                                    {L"Purple", 0.138432f, 0.021219f, 0.116971f},
                                    {L"Navy blue", 0.000607f, 0.002428f, 0.165132f},
                                    {L"White", 0.887923f, 0.904661f, 0.913099f},
                                    {L"Gray", 0.291771f, 0.291771f, 0.291771f},
                                    {L"Gold", 0.665387f, 0.40724f, 0.068478f},
                                    {L"Green", 0.076185f, 0.246201f, 0.020289f},
                                    {L"Brown", 0.158961f, 0.036889f, 0.013702f},
                                    {L"Orange", 1.0f, 0.107023f, 0.0f},
                                    {L"Yellow", 1.0f, 0.617207f, 0.0f},
                                    {L"Graphite", 0.03434f, 0.031896f, 0.031896f},
                                    {L"Light blue", 0.250158f, 0.502886f, 0.62396f},
                                    {L"Olive green", 0.191202f, 0.258183f, 0.124772f},
                                    {L"Lunar Silver", 0.520996f, 0.520996f, 0.520996f},
                                    {L"Royal Gold", 0.665387f, 0.40724f, 0.068478f},
                                    {L"Celestial Diamond", 0.380392f, 0.541176f, 0.65098f},
                                    {L"Custom", 0, 0, 0},
                                    {L"Wholesaler", 0, 0, 0}};

enum { COLOR_SUPER = 16, COLOR_CHOICES = 19, COLOR_ALL = 21 };

// Vehicles with an automation job, on the map or in the underground garage. The flag on the vehicle alone is not
// enough: jobs that are still waiting and jobs for garage vehicles only exist in the lists of the robot.
extern std::set<std::wstring> g_jobs;

Lock LockReason(const Info& i);
PartField PartLayout(Obj valProp);
bool ReadParts(Obj info, std::vector<Part>& out, std::string& err);
const char* StockPart(const std::string& slot);

// All vehicles known to the game: those on the map and those stored in the underground garage
bool FindInfos(const World& w, std::vector<Info>& out);

std::wstring CarId(Obj info);
bool FindInfo(const World& w, const std::wstring& id, Info& out);
std::wstring CarName(const World& w, Obj info, const std::wstring& id);
double VehicleValue(Obj info);

// Member of the vehicle's model data (ModelPresetInfo)
Obj PresetField(Obj info, const char* name, uint8_t*& base);

bool PresetBool(Obj info, const char* name);
double TankCapacity(Obj info);
uint8_t* ColorField(Obj info, const char* name, int size);
int ColorOf(Obj info);

// Tow truck and tow transporter
bool IsServiceVehicle(const std::wstring& id, Obj veh);

std::vector<Obj> Objects(Obj o, const char* name);
std::vector<Obj> Safes(Obj veh, Obj& trunk);
Car Describe(const World& w, const Info& i, const FVector* player);

// Counts the pictures of every vehicle in one pass through the game's list.
void CountPhotos(Snapshot& s);

void SortCars(std::vector<Car>& cars);

// Reads all own vehicles. With a time budget only a part is done per call, so the game does not stutter; done tells
// when it is complete.
struct Reader {
    Snapshot snap;
    std::vector<std::pair<Weak, bool>> todo;
    size_t next = 0;
    bool running = false;

    bool step(ULONGLONG budgetUs) {
        World w;
        LARGE_INTEGER f, t0, t;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&t0);
        if (!FindWorld(w, snap.err)) {
            std::string e = snap.err;
            snap = Snapshot();
            snap.err = e;
            running = false;
            return true;
        }
        if (!running) {
            snap = Snapshot();
            todo.clear();
            next = 0;
            running = true;
            snap.dlc = HasTuningDlc(w);
            std::vector<Info> infos;
            if (!FindInfos(w, infos)) {
                snap.err = "Vehicle list not readable";
                running = false;
                return true;
            }
            for (auto& i : infos) {  // market offers are not listed at all
                bool owned = false;
                GetBool(i.obj, "PlayerOwned", owned);
                if (owned) {
                    Weak k;
                    k.set(i.obj);
                    todo.push_back({k, i.garage});
                }
            }
        }
        FVector pos;
        Obj pawn = PlayerPawn(w);
        bool havePos = pawn && Location(pawn, pos);
        for (; next < todo.size(); next++) {
            QueryPerformanceCounter(&t);
            if (budgetUs && (ULONGLONG)(t.QuadPart - t0.QuadPart) * 1000000 / f.QuadPart > budgetUs)
                return false;
            if (todo[next].first.alive())
                snap.cars.push_back(Describe(w, {todo[next].first.o, todo[next].second}, havePos ? &pos : nullptr));
        }
        FindPlaces(w, snap);
        CountPhotos(snap);
        SortCars(snap.cars);
        running = false;
        return true;
    }
};

}  // namespace game
