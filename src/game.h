// Game logic: lists vehicles and restores them to 100 %.
// Vehicles are changed through the game's own functions wherever one exists.
#pragma once
#include "ue.h"
#include "png.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <set>
#include <unordered_map>

namespace game {
using namespace ue;

enum PartsMode { PARTS_KEEP = 0, PARTS_STOCK = 1, PARTS_SPORT = 2, PARTS_RACE = 3 };

struct Options {
    bool wash = true, body = true, repair = true, plates = true, fuel = true, mileage = false;
    int parts = PARTS_KEEP;
};

// Reason why a vehicle must not be touched
// The last two are set by the window
enum Lock {
    L_FREE,
    L_UNKNOWN,
    L_FOR_SALE,
    L_NOT_OWNED,
    L_CUSTOMER,
    L_IN_USE,
    L_NOT_ON_MAP,
    L_AUTOMATED,
    L_BY_USER,
    L_WAITING
};

static const char* LockText(Lock l) {
    static const char* t[] = {"ready",
                              "locked: status not readable",
                              "FOR SALE - locked",
                              "not owned by you",
                              "customer vehicle - locked",
                              "in use (lift, workshop ...)",
                              "not on the map",
                              "automation active - locked",
                              "locked by you (right-click to unlock)",
                              "in the sale queue"};
    return t[l];
}

struct Car {
    std::wstring id, name, type, color, state;  // color: English key for T(); state: on the license plate
    Lock lock = L_UNKNOWN;
    bool garage = false, service = false, plate = false,
         fresh = false;  // service = tow truck / transporter, fresh = new from an authorised dealership
    int year = 0, race = 0, sport = 0, slots = 0, place = -1;  // place: where it is parked, see PLACE_*
    int safes = 0;                                             // unopened safes in the trunk
    int photos = -1;                                           // pictures on the office computer; -1: not known yet
    std::string spot;                                          // number of the parking space, if it has one
    uint8_t *info = nullptr, *veh = nullptr;                   // only valid while the list is being read
    double offer = 0;                                          // price in the sales ad, and its options
    bool adFixed = false, adLeasing = false, adOnline = false, adWarranty = false;
    double rating = 0, condition = 0, paint = 0, body = 0, parts = 0, km = 0, value = 0, fuel = 0, dist = -1;
};

// Parking areas at the company; the values are those of the game's E_AutomationZoneType.
// Below 100 also from E_AutomationZoneType: 0 photos, 1 paint, 2 wash, 3 body, 4 lift, 5 air, 6 fuel
enum {
    ZONE_POSITION = 0,
    ZONE_WAREHOUSE = 7,
    ZONE_SIDE = 8,
    ZONE_FRONT = 9,
    ZONE_TUNING = 10,
    PLACE_GARAGE = 11,
    PLACE_LOADING = 12,
    PLACE_TRANSPORTER = 100,
    PLACE_TOWTRUCK,
    PLACE_TUNING,
    PLACE_SHOWROOM,
    PLACE_OTHER,
    PLACE_OFFICE,
    PLACE_WHOLESALER
};

// Remote: not loaded right now, but the mod can load it
struct Area {
    int type, total = 0, free = 0;
    bool remote = false;
};

struct Snapshot {
    std::string err;
    std::vector<Car> cars;
    std::vector<Area> areas;
    bool dlc = false;
};

struct World {
    Obj gameMode = nullptr, garage = nullptr, dlcLib = nullptr, strLib = nullptr, textLib = nullptr, gameplay = nullptr,
        i18n = nullptr, system = nullptr;
};

struct Info {
    Obj obj;
    bool garage;
};

static void (*Log)(const char* fmt, ...);
static std::map<std::string, FName> g_nameCache;
static std::map<std::wstring, std::wstring> g_carNames;

static const struct {
    const char *slot, *part;
} SLOTS[] = {
    {"Engine", "Engine"},
    {"ClutchDisk", "Clutch"},
    {"Radiator", "Intercooler"},
    {"Battery", "Battery"},
    {"MainFold", "ExhaustMainfold"},
    {"Catalytic", "ExhaustCatalyticConverter"},
    {"Resonator", "ExhaustResonator"},
    {"Muffler", "ExhaustMuffler"},
    {"TailPipe", "ExhaustTailPipe"},
    {"FrontBrakeDiscL", "BrakeDisc"},
    {"FrontBrakeDiscR", "BrakeDisc"},
    {"RearBrakeDiscL", "BrakeDisc"},
    {"RearBrakeDiscR", "BrakeDisc"},
    {"FrontBrakeClipL", "BrakeClips"},
    {"FrontBrakeClipR", "BrakeClips"},
    {"RearBrakeClipL", "BrakeClips"},
    {"RearBrakeClipR", "BrakeClips"},
    {"FrontShockAbsorberL", "FrontShockAbsorber"},
    {"FrontShockAbsorberR", "FrontShockAbsorber"},
    {"RearShockAbsorberL", "RearShockAbsorber"},
    {"RearShockAbsorberR", "RearShockAbsorber"},
    {"LeftSuspentionPin", "SuspensionArmPin"},
    {"RightSuspentionPin", "SuspensionArmPin"},
};

static const char* PART_MAPS[] = {"EngineParts",  "ClutchParts", "RadiatorParts",   "ElectricParts",
                                  "ExhaustParts", "BrakesParts", "SuspentionParts", "MiscParts"};

static std::wstring W(const std::string& s) {
    return std::wstring(s.begin(), s.end());
}

static std::string A(const std::wstring& s) {
    std::string r;
    for (wchar_t c : s)
        r += c < 128 ? (char)c : '?';
    return r;
}

static std::wstring Str(const FString& s) {
    return s.data && s.num > 1 ? std::wstring(s.data, s.num - 1) : L"";
}

// ------------------------------------------------------------------ Finding the game objects
// The last result is kept and reused as long as all objects are still alive.
static Weak g_cached[7];

static bool CachedWorld(World& w) {
    if (!g_cached[0].alive() || !g_cached[2].alive())
        return false;  // game mode and string library are required
    auto get = [](int i) { return g_cached[i].alive() ? g_cached[i].o : nullptr; };
    w.gameMode = get(0);
    w.garage = get(1);
    w.strLib = get(2);
    w.dlcLib = get(3);
    w.textLib = get(4);
    w.gameplay = get(5);
    w.system = get(6);
    return true;
}

static Weak g_i18n;

static bool FindWorld(World& w, std::string& err) {
    if (!g_processEvent && !Init(err))
        return false;
    if (CachedWorld(w)) {
        w.i18n = g_i18n.alive() ? g_i18n.o : nullptr;
        return true;
    }

    static const struct {
        const char* n;
        Obj World::* m;
    } want[] = {{"Default__BFL_DLC_C", &World::dlcLib},
                {"Default__KismetStringLibrary", &World::strLib},
                {"Default__KismetTextLibrary", &World::textLib},
                {"Default__GameplayStatics", &World::gameplay},
                {"Default__KismetInternationalizationLibrary", &World::i18n},
                {"Default__KismetSystemLibrary", &World::system}};

    std::unordered_map<Obj, bool> isGameMode;
    int n = NumObjs(), best = -1;
    for (int i = 0; i < n; i++) {
        uint8_t* it = ItemAt(i);
        if (!ItemAlive(it))
            continue;
        Obj o = *(Obj*)it, c = ClassOf(o);
        if (!c)
            continue;
        if (at<uint32_t>(o, O_FLAGS) & 0x10) {  // RF_ClassDefaultObject
            for (auto& x : want)
                if (NameIs(NameOf(o), x.n))
                    w.*(x.m) = o;
            continue;
        }
        auto f = isGameMode.find(c);
        bool gm = f != isGameMode.end() ? f->second : (isGameMode[c] = IsAName(o, "BP_GameMode_C"));
        if (!gm)
            continue;
        if (!g_ext) {
            Obj bp = FindProp(c, "IsActiveUpdateVehicleConditionSettings");
            if (!bp || !Calibrate(bp)) {
                err = "Unknown field layout (game update?)";
                return false;
            }
        }
        MapView mv(FindProp(c, "VehicleInfoObjects"), o);
        if (!mv.ok) {
            err = "Vehicle list not readable (game update?)";
            return false;
        }
        if ((int)mv.items.size() > best) {
            best = (int)mv.items.size();
            w.gameMode = o;
        }
    }
    if (w.i18n)
        g_i18n.set(w.i18n);
    if (!w.gameMode) {
        err = "No save loaded. Load your save first.";
        return false;
    }
    if (!w.strLib) {
        err = "KismetStringLibrary is missing";
        return false;
    }
    Obj g = nullptr;
    if (Get(w.gameMode, "BPC_UndergroundGarageCarStorage", g) && Alive(g))
        w.garage = g;
    Obj all[7] = {w.gameMode, w.garage, w.strLib, w.dlcLib, w.textLib, w.gameplay, w.system};
    for (int i = 0; i < 7; i++)
        g_cached[i].set(all[i]);
    return true;
}

static bool MakeName(const World& w, const std::string& s, FName& out) {
    auto f = g_nameCache.find(s);
    if (f != g_nameCache.end()) {
        out = f->second;
        return true;
    }
    std::wstring ws = W(s);
    FString fs{ws.c_str(), (int)ws.size() + 1, (int)ws.size() + 1};
    Call c(w.strLib, "Conv_StringToName");
    c.in("InString", fs).run();
    out = c.out<FName>("ReturnValue");
    if (!c.ok || _stricmp(NameStr(out).c_str(), s.c_str()))
        return false;
    g_nameCache[s] = out;
    return true;
}

// Sport and race parts belong to the tuning DLC; ask the game whether it is active.
static bool HasDlc(const World& w, uint8_t type) {
    if (!w.dlcLib)
        return false;
    Call c(w.dlcLib, "IsDLCavailable_EDLCType");
    c.in("DLC", type).in("__WorldContext", w.gameMode).run();
    return c.ok && c.outBool("result") && c.ok;
}

static bool HasTuningDlc(const World& w) {
    return HasDlc(w, 1);
}

// Language the game is running in, e.g. "de" or "en-US"
static std::wstring GameLanguage() {
    World w;
    std::string err;
    FindWorld(w, err);
    if (!w.i18n)
        return L"";
    Call c(w.i18n, "GetCurrentLanguage");
    c.run();
    FString s = c.out<FString>("ReturnValue");
    return c.ok ? Str(s) : L"";
}

// ------------------------------------------------------------------ Objects that are not reachable through the game
// mode Parking spaces, the photo studio and the economy system are found by walking through the engine's object list.
// The world is streamed, so this is repeated in small portions while the game is running.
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

static Tracker g_track;

// ------------------------------------------------------------------ Reading vehicles
// Decides whether a vehicle may be touched. If anything cannot be read, it counts as locked.
static std::wstring CarId(Obj info);
// Vehicles with an automation job, on the map or in the underground garage. The flag on the vehicle alone is not
// enough: jobs that are still waiting and jobs for garage vehicles only exist in the lists of the robot.
static std::set<std::wstring> g_jobs;

static void ReadJobs() {
    g_jobs.clear();
    g_track.ensure();
    if (!g_track.robots.alive())
        return;
    Obj m = g_track.robots.o;
    for (const char* n : {"AUTOMATION TASKS MAP", "UndergroundAutomationTasks"}) {
        MapView v(FindProp(ClassOf(m), n), m);
        if (!v.ok || PropSize(v.keyProp) != sizeof(FString))
            continue;
        for (auto& kv : v.items)
            g_jobs.insert(Str(*(FString*)kv.first));
    }
    FArray order{};
    if (Get(m, "UndergroundAutomationOrder", order) && order.data && order.num > 0 && order.num < 10000)
        for (int i = 0; i < order.num; i++)
            g_jobs.insert(Str(((FString*)order.data)[i]));
}

static Lock LockReason(const Info& i) {
    Obj o = i.obj;
    bool owned, svc, autom;
    Obj offer, veh, wash;
    FArray res;
    if (!GetBool(o, "PlayerOwned", owned) || !Get(o, "VehicleOffer", offer) || !Get(o, "ReservedBy", res) ||
        !Get(o, "Vehicle", veh) || !Get(o, "WashableVehicle", wash) || !GetBool(o, "Has Service Request", svc))
        return L_UNKNOWN;
    if (offer)
        return L_FOR_SALE;
    if (!owned)
        return L_NOT_OWNED;
    if (svc)
        return L_CUSTOMER;
    if (g_jobs.count(CarId(o)))
        return L_AUTOMATED;
    if (i.garage)
        return L_FREE;  // parked data only, there is no vehicle on the map
    if (res.num != 0)
        return L_IN_USE;
    if (!Alive(veh) || !Alive(wash))
        return L_NOT_ON_MAP;
    if (!GetBool(veh, "VehicleAutomationIsAutomated", autom))
        return L_UNKNOWN;
    return autom ? L_AUTOMATED : L_FREE;
}

struct PartField {
    int durability = -1, id = -1, initial = -1;
    Obj installed = nullptr;
    bool ok = false;
};

static PartField PartLayout(Obj valProp) {
    PartField f;
    Obj st = at<Obj>(valProp, g_ext);  // FStructProperty::Struct
    if (!st)
        return f;
    Obj i = FindProp(st, "Installed", true), d = FindProp(st, "Durability", true), p = FindProp(st, "PartID", true),
        q = FindProp(st, "InitialPartID", true);
    if (!i || !d || !p || !q || PropSize(d) != 8 || PropSize(p) != 8)
        return f;
    f.installed = i;
    f.durability = PropOff(d);
    f.id = PropOff(p);
    f.initial = PropOff(q);
    f.ok = true;
    return f;
}

struct Part {
    std::string map, slot, id, initial;
    FName slotName;
    bool installed;
    double durability;
};

static bool ReadParts(Obj info, std::vector<Part>& out, std::string& err) {
    for (const char* m : PART_MAPS) {
        MapView mv(FindProp(ClassOf(info), m), info);
        if (!mv.ok || PropSize(mv.keyProp) != 8) {
            err = std::string("Part list not readable: ") + m;
            return false;
        }
        PartField f = PartLayout(mv.valProp);
        if (!f.ok) {
            err = std::string("Unknown part layout: ") + m;
            return false;
        }
        for (auto& kv : mv.items) {
            Part p;
            p.map = m;
            p.slotName = *(FName*)kv.first;
            p.slot = NameStr(p.slotName);
            p.id = NameStr(*(FName*)(kv.second + f.id));
            p.initial = NameStr(*(FName*)(kv.second + f.initial));
            p.installed = BoolGet(f.installed, kv.second);
            p.durability = *(double*)(kv.second + f.durability);
            out.push_back(p);
        }
    }
    return true;
}

static const char* StockPart(const std::string& slot) {
    for (auto& s : SLOTS)
        if (!_stricmp(s.slot, slot.c_str()))
            return s.part;
    return nullptr;
}

static bool EndsWith(const std::string& s, const char* e) {
    size_t n = strlen(e);
    return s.size() >= n && !_stricmp(s.c_str() + s.size() - n, e);
}

// All vehicles known to the game: those on the map and those stored in the underground garage
static bool FindInfos(const World& w, std::vector<Info>& out) {
    ReadJobs();
    MapView mv(FindProp(ClassOf(w.gameMode), "VehicleInfoObjects"), w.gameMode);
    for (auto& kv : mv.items) {
        Obj o = *(Obj*)kv.second;
        if (Alive(o))
            out.push_back({o, false});
    }
    if (w.garage) {
        MapView g(FindProp(ClassOf(w.garage), "StoredCars"), w.garage);
        for (auto& kv : g.items) {
            Obj o = *(Obj*)kv.second;
            if (Alive(o) && std::none_of(out.begin(), out.end(), [&](const Info& i) { return i.obj == o; }))
                out.push_back({o, true});
        }
    }
    return mv.ok;
}

static std::wstring CarId(Obj info) {
    FString s{};
    return Get(info, "CarID", s) ? Str(s) : L"";
}

static bool FindInfo(const World& w, const std::wstring& id, Info& out) {
    std::vector<Info> v;
    FindInfos(w, v);
    for (auto& i : v)
        if (CarId(i.obj) == id) {
            out = i;
            return true;
        }
    return false;
}

static std::wstring CarName(const World& w, Obj info, const std::wstring& id) {
    auto f = g_carNames.find(id);
    if (f != g_carNames.end())
        return f->second;
    std::wstring r = id;
    static wchar_t sep[] = L" ";
    Call c(info, "GetVehicleDisplayName");
    c.in("Separator", FString{sep, 2, 2}).run();

    struct Text16 {
        uint64_t a, b;
    };

    Text16 t = c.out<Text16>("ReturnValue");
    if (c.ok && w.textLib) {
        Call s(w.textLib, "Conv_TextToString");
        s.in("InText", t).run();
        FString fs = s.out<FString>("ReturnValue");
        if (s.ok && fs.num > 1)
            r = Str(fs);
    }
    return g_carNames[id] = r;
}

static bool Location(Obj actor, FVector& v) {
    Call c(actor, "K2_GetActorLocation");
    c.run();
    v = c.out<FVector>("ReturnValue");
    return c.ok;
}

static double VehicleValue(Obj info) {
    Call c(info, "GetVehicleAdjustedPrice");
    c.run();
    double v = c.out<double>("Value");
    return c.ok ? v : 0;
}

// Member of the vehicle's model data (ModelPresetInfo)
static Obj PresetField(Obj info, const char* name, uint8_t*& base) {
    Obj p = FindProp(ClassOf(info), "ModelPresetInfo"), st = p ? at<Obj>(p, g_ext) : nullptr;
    base = p ? info + PropOff(p) : nullptr;
    return st ? FindProp(st, name, true) : nullptr;
}

static bool PresetBool(Obj info, const char* name) {
    uint8_t* b;
    Obj p = PresetField(info, name, b);
    return p && BoolGet(p, b);
}

static double TankCapacity(Obj info) {
    uint8_t* b;
    Obj p = PresetField(info, "FuelTankCapacity", b);
    return p && PropSize(p) == 8 ? *(double*)(b + PropOff(p)) : 0;
}

// Paint colors: the game's E_VehiclePaintColor in its order, with the values of DT_VehiclePaintColors.
// The last two cannot be chosen: "Custom" belongs to the tuning workshop, "Wholesaler" to the transporter.
struct PaintColor {
    const wchar_t* name;
    float r, g, b;
};

static const PaintColor COLORS[] = {{L"Black", 0.002125f, 0.002125f, 0.002125f},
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

static uint8_t* ColorField(Obj info, const char* name, int size) {
    Obj p = FindProp(ClassOf(info), "Color"), st = p ? at<Obj>(p, g_ext) : nullptr,
        f = st ? FindProp(st, name, true) : nullptr;
    return f && PropSize(f) == size ? info + PropOff(p) + PropOff(f) : nullptr;
}

static int ColorOf(Obj info) {
    uint8_t* v = ColorField(info, "ColorName", 1);
    return v && *v < COLOR_ALL ? *v : -1;
}

static std::wstring ColorName(Obj info) {
    int c = ColorOf(info);
    return c < 0 ? L"?" : COLORS[c].name;
}

// The game stores only the state of a license plate; the number is part of the picture.
static std::wstring PlateState(Obj info) {
    FName n{};
    if (!Get(info, "CarplateID", n))
        return L"";
    std::string s = NameStr(n);
    return s == "None" ? L"" : W(s.c_str());
}

// Body type; the names are those of the game's E_CarBodyType, in its order.
static std::wstring BodyType(Obj info) {
    static const wchar_t* names[] = {L"Hatchback", L"Sedan", L"SUV", L"Coupe", L"Muscle Car",
                                     L"Pickup",    L"Wagon", L"Van", L"Bus"};
    uint8_t* b;
    Obj p = PresetField(info, "BodyType", b);
    if (!p || PropSize(p) != 1)
        return L"?";
    uint8_t v = b[PropOff(p)];
    return v < sizeof(names) / sizeof(*names) ? names[v] : L"?";
}

// Tow truck and tow transporter
static bool IsServiceVehicle(const std::wstring& id, Obj veh) {
    return id == L"TowTruckBig" ||
           (Alive(veh) && (IsAName(veh, "BP_NewVehicleTowTruckBase_C") || IsAName(veh, "BP_VehicleTowTruck_C")));
}

// Safes in the trunk. For a vehicle in the underground garage the game keeps the trunk as text only.
static bool IsSafe(Obj item) {
    return IsAName(item, "BP_ProductData_Lock_FirstTier_C") || IsAName(item, "BP_ProductData_Lock_SecondTier_C") ||
           IsAName(item, "BP_ProductData_Lock_ThirdTier_C");
}

static std::vector<Obj> Objects(Obj o, const char* name) {  // copy of an array of objects
    std::vector<Obj> r;
    FArray a{};
    if (Get(o, name, a) && a.data && a.num > 0 && a.num < 10000)
        r.assign((Obj*)a.data, (Obj*)a.data + a.num);
    return r;
}

static std::vector<Obj> Safes(Obj veh, Obj& trunk) {
    std::vector<Obj> r;
    trunk = nullptr;
    if (!Alive(veh) || !Get(veh, "BC_VehicleContainer", trunk) || !Alive(trunk))
        return r;
    for (Obj stack : Objects(trunk, "Items"))
        if (Alive(stack))
            for (Obj item : Objects(stack, "ItemInstances"))
                if (Alive(item) && IsSafe(item))
                    r.push_back(item);
    return r;
}

static int GarageSafes(Obj info, const std::wstring& id) {
    static std::map<std::wstring, std::pair<int, int>> known;
    FString s{};  // the text can be over a million characters long, so read it only once
    if (!Get(info, "GarageVehicleJsonData", s) || !s.data || s.num < 100)
        return 0;
    auto f = known.find(id);
    if (f != known.end() && f->second.first == s.num)
        return f->second.second;
    int n = 0;
    for (const wchar_t* t : {L"LockFirstTier", L"LockSecondTier", L"LockThirdTier"})
        for (const wchar_t* p = s.data; (p = wcsstr(p, t)); p++)
            n++;
    known[id] = {s.num, n};
    return n;
}

static Car Describe(const World& w, const Info& i, const FVector* player) {
    Obj info = i.obj, veh = nullptr;
    Car c;
    c.id = CarId(info);
    c.name = CarName(w, info, c.id);
    c.lock = LockReason(i);
    c.garage = i.garage;
    if (Obj ad = nullptr; Get(info, "VehicleOffer", ad) && Alive(ad)) {
        Get(ad, "OfferPrice", c.offer);
        bool open = true;
        GetBool(ad, "Negotiable", open);
        c.adFixed = !open;
        GetBool(ad, "AllowLeasing", c.adLeasing);
        GetBool(ad, "CanSellOnline", c.adOnline);
        GetBool(ad, "IsOnWarranty", c.adWarranty);
    }
    Get(info, "Vehicle", veh);
    c.service = IsServiceVehicle(c.id, veh);
    c.info = info;
    c.veh = i.garage || !Alive(veh) ? nullptr : veh;
    Get(info, "ProductionYear", c.year);
    Get(info, "CurrentMileage", c.km);
    Get(info, "CurrentDirtValue", c.paint);
    Get(info, "CurrentRustValue", c.body);
    GetBool(info, "CarplateCleaned", c.plate);
    GetBool(info, "IsSpecialVehicle", c.fresh);
    c.type = BodyType(info);
    c.color = ColorName(info);
    c.state = PlateState(info);
    Call s(info, "GetVehicleScore");
    s.run();
    c.rating = s.out<double>("Score");
    c.value = VehicleValue(info);
    if (Obj trunk; i.garage)
        c.safes = GarageSafes(info, c.id);
    else
        c.safes = (int)Safes(c.veh, trunk).size();
    double cap = TankCapacity(info), fuel = 0;
    if (i.garage)
        Get(info, "GarageEntryFuel", fuel);
    else if (Alive(veh))
        Get(veh, "Fuel", fuel);
    c.fuel = cap > 0 ? std::min(1.0, fuel / cap) : 0;
    std::vector<Part> parts;
    std::string err;
    double sum = 0;
    if (ReadParts(info, parts, err)) {
        for (auto& p : parts) {
            sum += p.installed ? p.durability : 0;
            if (StockPart(p.slot)) {
                c.slots++;
                if (p.installed) {
                    c.race += EndsWith(p.id, "Race");
                    c.sport += EndsWith(p.id, "Sport");
                }
            }
        }
        c.parts = parts.empty() ? 0 : sum / parts.size();
    }
    // Same weights as the game's rating, but without mileage and photos, which no repair can change.
    // Service vehicles keep their plates, so plates do not count for them.
    double plates = c.service ? 0 : 0.3;
    c.condition = (c.paint + 2 * c.body + 4 * c.parts + (c.plate ? plates : 0)) / (7 + plates);
    FVector v;
    if (player && !i.garage && Alive(veh) && Location(veh, v))
        c.dist = std::sqrt((v.x - player->x) * (v.x - player->x) + (v.y - player->y) * (v.y - player->y) +
                           (v.z - player->z) * (v.z - player->z)) /
                 100.0;
    return c;
}

static Obj PlayerPawn(const World& w) {
    if (!w.gameplay)
        return nullptr;
    Call c(w.gameplay, "GetPlayerPawn");
    c.in("WorldContextObject", w.gameMode).in("PlayerIndex", (int32_t)0).run();
    Obj pawn = c.out<Obj>("ReturnValue");
    return c.ok && Alive(pawn) ? pawn : nullptr;
}

static void FindPlaces(const World& w, Snapshot& s);

// Counts the pictures of every vehicle in one pass through the game's list.
static void CountPhotos(Snapshot& s) {
    Obj eco = g_track.economy.alive() ? g_track.economy.o : nullptr,
        p = eco ? FindProp(ClassOf(eco), "PhotoInfos") : nullptr;
    if (!p || PropSize(p) != 16)
        return;
    FArray& a = *(FArray*)(eco + PropOff(p));
    Obj* d = (Obj*)a.data;
    std::map<std::wstring, int> n;
    for (int i = 0; d && i < a.num; i++) {
        FString id{};
        if (Alive(d[i]) && Get(d[i], "CarIndex", id))
            n[Str(id)]++;
    }
    for (auto& c : s.cars) {
        auto f = n.find(c.id);
        c.photos = f == n.end() ? 0 : f->second;
    }
}

static void SortCars(std::vector<Car>& cars) {
    auto rank = [](const Car& c) { return c.lock != L_FREE ? 3 : c.service ? 2 : c.garage ? 1 : 0; };
    std::stable_sort(cars.begin(), cars.end(), [&](const Car& a, const Car& b) {
        if (rank(a) != rank(b))
            return rank(a) < rank(b);
        double x = a.dist < 0 ? 1e18 : a.dist, y = b.dist < 0 ? 1e18 : b.dist;
        return x < y;
    });
}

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

static Snapshot TakeSnapshot() {
    Reader r;
    r.step(0);
    return r.snap;
}

// ------------------------------------------------------------------ Changing vehicles
struct Result {
    enum Kind { UNCHANGED, DONE, PARTIAL, LOCKED, FAILED } kind = UNCHANGED;

    Lock lock = L_FREE;
    bool noParts = false, washLater = false;  // washLater: garage car, paint follows once it is on the map
    double before = 0, after = 0;             // vehicle value
    std::string err;
};

// The dirt of a parked garage vehicle only exists as image files. Replaces them with the masks the game
// itself stores for a clean vehicle: mask 1 = dirt and polish (all zero), mask 2 = rust (only alpha set).
static bool WriteMask(const std::wstring& path, uint8_t alpha) {
    static std::string clean[2];
    std::string& data = clean[alpha != 0];
    if (data.empty())
        data = png::Uniform(2048, 0, 0, 0, alpha);
    std::wstring tmp = path + L".tmp";
    FILE* f = _wfopen(tmp.c_str(), L"wb");
    if (!f)
        return false;
    bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = fclose(f) == 0 && ok;
    return ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

static bool CleanGarageMasks(const World& w, const std::wstring& id, bool wash, bool body) {
    Call c(w.garage, "GetFilepathForMaskSave");
    c.in("CarID", FString{id.c_str(), (int)id.size() + 1, (int)id.size() + 1}).run();
    FString s = c.out<FString>("Path");
    if (!c.ok) {
        Log("  ERROR %s", c.err.c_str());
        return false;
    }
    std::vector<std::wstring> tries{Str(s)};  // may be relative to the game's program folder
    wchar_t b[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, b, MAX_PATH);
    std::wstring exe(b, n);
    tries.push_back(exe.substr(0, exe.find_last_of(L'\\') + 1) + Str(s));
    n = GetEnvironmentVariableW(L"LOCALAPPDATA", b, MAX_PATH);
    std::wstring file = Str(s);
    size_t cut = file.find_last_of(L"/\\");
    if (cut != std::wstring::npos)
        file = file.substr(cut + 1);
    tries.push_back(std::wstring(b, n) + L"\\CarDealerSimulator\\Saved\\WashableMasks\\" + file);
    for (auto& p : tries) {
        if (GetFileAttributesW((p + L"1.png").c_str()) == INVALID_FILE_ATTRIBUTES)
            continue;
        bool ok = (!wash || WriteMask(p + L"1.png", 0)) && (!body || WriteMask(p + L"2.png", 255));
        Log("  garage masks %s: %s", ok ? "cleaned" : "NOT writable", A(p).c_str());
        return ok;
    }
    Log("  garage masks not found: %s", A(tries[0]).c_str());
    return false;
}

// The fuel level of a garage vehicle is a number in its stored JSON text. It is overwritten in place,
// padded with spaces, so the size of the text does not change.
static bool SetGarageFuel(Obj info, double cap) {
    FString s{};
    if (!Get(info, "GarageVehicleJsonData", s) || !s.data)
        return false;
    wchar_t* t = (wchar_t*)s.data;
    int depth = 0;
    for (int i = 0; i < s.num - 1; i++) {
        if (t[i] == L'{' || t[i] == L'[')
            depth++;
        else if (t[i] == L'}' || t[i] == L']')
            depth--;
        else if (t[i] == L'"') {
            int k = i + 1;
            while (k < s.num - 1 && t[k] != L'"')
                k += t[k] == L'\\' ? 2 : 1;
            if (depth == 1 && k - i == 5 && !_wcsnicmp(t + i, L"\"fuel\":", 7)) {
                int a = i + 7, e = a;
                while (e < s.num - 1 && wcschr(L"0123456789.+-eE", t[e]))
                    e++;
                std::wstring v = std::to_wstring((int)cap);
                if ((int)v.size() > e - a)
                    v.assign(e - a, L'9');
                if (e == a)
                    return false;
                for (int j = 0; j < e - a; j++)
                    t[a + j] = j < (int)v.size() ? v[j] : L' ';
                Set(info, "GarageEntryFuel", cap);
                return true;
            }
            i = k;
        }
    }
    return false;
}

// The paint of a vehicle is stored as an image when it goes into the garage. After driving out or washing, the game
// needs some time until that image is right.
static std::map<std::wstring, ULONGLONG> g_wet;

static bool PaintSettled(const std::wstring& id) {
    auto f = g_wet.find(id);
    return f == g_wet.end() || GetTickCount64() - f->second > 12000;
}

static Result Improve(const std::wstring& id, const Options& o) {
    Result r;
    World w;
    Info inf{};
    if (!FindWorld(w, r.err)) {
        r.kind = Result::FAILED;
        return r;
    }
    if (!FindInfo(w, id, inf)) {
        r.kind = Result::FAILED;
        r.err = "Vehicle no longer exists";
        return r;
    }
    Obj info = inf.obj;
    r.lock = LockReason(inf);  // checked right before every change
    if (r.lock != L_FREE) {
        r.kind = Result::LOCKED;
        Log("  skipped: %s", LockText(r.lock));
        return r;
    }
    if (o.parts >= PARTS_SPORT && !HasTuningDlc(w)) {
        r.kind = Result::FAILED;
        r.err = "Sport and race parts need the tuning DLC";
        return r;
    }

    std::vector<std::string> errs;
    bool changed = false;
    auto run = [&](Call&& c) {
        if (!c.run()) {
            errs.push_back(c.err);
            Log("  ERROR %s", c.err.c_str());
            return false;
        }
        changed = true;
        return true;
    };
    Obj veh = nullptr, wash = nullptr;
    if (!inf.garage) {
        Get(info, "Vehicle", veh);
        Get(info, "WashableVehicle", wash);
    }
    r.before = VehicleValue(info);

    // --- Parts
    if (o.repair || o.parts != PARTS_KEEP) {
        bool can = PresetBool(info, "CanBeRepaired");
        std::string err;
        std::vector<Part> parts;
        if (!can) {
            r.noParts = true;
            Log("  parts: the game does not allow repairs for this model");
        } else if (!ReadParts(info, parts, err)) {
            errs.push_back(err);
            Log("  ERROR %s", err.c_str());
        } else {
            for (auto& p : parts) {
                const char* stock = StockPart(p.slot);
                bool shield = !_stricmp(p.slot.c_str(), "Windshield");
                if (!o.repair && !stock)
                    continue;  // windshield and small parts only when repairing
                if (stock || shield) {
                    std::string want;
                    if (shield || o.parts == PARTS_KEEP)
                        want = p.id != "None" ? p.id : p.initial != "None" ? p.initial : shield ? "Windshield" : stock;
                    else
                        want = std::string(stock) + (o.parts == PARTS_SPORT  ? "Sport"
                                                     : o.parts == PARTS_RACE ? "Race"
                                                                             : "");
                    FName pid{0, 0};
                    if (!MakeName(w, want, pid)) {
                        errs.push_back("Unknown part: " + want);
                        Log("  ERROR unknown part: %s", want.c_str());
                        continue;
                    }
                    // ServiceInstallation books the replacement into the vehicle value, exactly like a repair in the
                    // game.
                    bool replaced = !p.installed || p.durability < 1 - 1e-9 || _stricmp(p.id.c_str(), want.c_str());
                    if (!run(std::move(Call(info, "InstallPartInSlot")
                                           .in("PartName", p.slotName)
                                           .in("PartId", pid)
                                           .in("Installed", true)
                                           .in("Durability", 1.0)
                                           .in("ServiceInstallation", replaced)
                                           .in("AssignInitialPartID", false))))
                        break;
                }
                if (!run(std::move(Call(info, "SetPartDurability")
                                       .in("PartName", p.slotName)
                                       .in("Durability", 1.0)
                                       .in("Installed", true))))
                    break;
            }
            if (o.repair) {
                run(std::move(Call(info, "SetupFuses").in("AllowBrokenFuses", false)));
                run(std::move(Call(info, "SetupTirePressure").in("AllowLowTirePressure", false)));
                run(Call(info, "ClearExhaustHoles"));
                if (inf.garage) {  // no vehicle component here: refill the stored fluid levels
                    MapView fl(FindProp(ClassOf(info), "FluidsVehicleData"), info);
                    PartField f;
                    if (fl.ok)
                        f = PartLayout(fl.valProp);
                    if (f.ok)
                        for (auto& kv : fl.items)
                            *(double*)(kv.second + f.durability) = 1.0;
                } else {
                    Obj comp = nullptr;
                    if (Get(veh, "BP_CarPartAndVehicleComponent", comp) && Alive(comp))
                        for (uint8_t f = 0; f < 3; f++)
                            run(std::move(
                                Call(comp, "SetFluidDurability").in("FluidType", f).in("NewDurability", 1.0f)));
                    Call e(veh, "IsEngineIssue");
                    e.run();
                    if (e.ok && e.outBool("ReturnValue"))
                        run(std::move(Call(veh, "SetEngineIssue").in("bNewState", false).in("bForceUpdate", true)));
                    Call h(veh, "HasRadiatorIssue");
                    h.run();
                    if (h.ok && h.outBool("ReturnValue"))
                        run(std::move(Call(veh, "SetRadiatorIssue").in("NewIssue", false)));
                }
            }
        }
    }
    // --- License plates (like the plate kit in the game, but without using one up)
    bool clean = false;
    if (o.plates && !IsServiceVehicle(id, veh) && GetBool(info, "CarplateCleaned", clean) && !clean) {
        changed |= SetBool(info, "CarplateCleaned", true);
        if (!inf.garage) {
            run(Call(veh, "SetCarPlates"));
            run(Call(wash, "SetCarPlates"));
        }
    }
    // --- Bodywork first, then wash and polish
    double v = 0;
    bool rusty = o.body && Get(info, "CurrentRustValue", v) && v < 1 - 1e-9,
         dirty = o.wash && Get(info, "CurrentDirtValue", v) && v < 1 - 1e-9;
    if (inf.garage && (rusty || dirty)) {
        if (CleanGarageMasks(w, id, dirty, rusty)) {  // same values the game sets for a new vehicle
            changed = true;
            if (dirty) {
                Set(info, "CurrentDirtValue", 1.0);
                Set(info, "CurWashValue", 0.5);
                Set(info, "CurPolishValue", 0.5);
            }
            if (rusty)
                Set(info, "CurrentRustValue", 1.0);
        } else
            r.washLater = true;
    }
    if (!inf.garage) {
        if (rusty || dirty)
            g_wet[id] = GetTickCount64();
        if (rusty)
            run(std::move(Call(info, "SetRustValue").in("RustValue", 1.0)));
        if (dirty)
            run(std::move(Call(info, "SetDirtValue").in("DirtValue", 1.0).in("WaxAndPolish", true)));
    }
    if (o.mileage && Get(info, "CurrentMileage", v) && v != 0)
        changed |= Set(info, "CurrentMileage", 0.0);

    // --- Fuel
    double cap = TankCapacity(info), fuel = 0;
    if (o.fuel && cap > 0) {
        if (inf.garage) {
            if (Get(info, "GarageEntryFuel", fuel) && fuel < cap - 0.5) {
                if (SetGarageFuel(info, cap))
                    changed = true;
                else
                    Log("  garage fuel level not found");
            }
        } else if (Get(veh, "Fuel", fuel) && fuel < cap - 0.5)
            run(std::move(Call(veh, "SetFuel").in("Fuel", cap).in("Index", (int32_t)0)));
    }

    r.after = VehicleValue(info);
    r.kind = !errs.empty() ? Result::PARTIAL : changed ? Result::DONE : Result::UNCHANGED;
    if (!errs.empty())
        r.err = errs[0];
    Log("  %s, value %.0f -> %.0f%s",
        r.kind == Result::PARTIAL ? "partial"
        : changed                 ? "done"
                                  : "unchanged",
        r.before, r.after, r.washLater ? ", paint follows after leaving the garage" : "");
    return r;
}

// The game compares the rating between these two calls and shows its own notification if it went up.
static void ScoreCheck(const std::wstring& id, bool start) {
    World w;
    std::string err;
    Info i{};
    if (FindWorld(w, err) && FindInfo(w, id, i) && !i.garage && LockReason(i) == L_FREE)
        Call(i.obj, start ? "StartVehicleScoreCheck" : "EndVehicleScoreCheck").run();
}

// ------------------------------------------------------------------ Teleporting
struct FRotator {
    double pitch, yaw, roll;
};

static const double RAD = 3.14159265358979323846 / 180;

struct Slot {
    Obj obj;
    int type, order;
    std::string id;
    FVector pos;
    double yaw;
    bool heavy, taken;
    Obj car;
};

static bool Rotation(Obj actor, FRotator& r) {
    Call c(actor, "K2_GetActorRotation");
    c.run();
    r = c.out<FRotator>("ReturnValue");
    return c.ok;
}

// All parking spaces of the company with their area. A space is taken if the game says so or a vehicle stands on it.
// The player's transporter, with its trailer attached: the spaces are filled in the order of this list.
// Slots: where the game loads vehicles, all: including the truck itself
struct Truck {
    Obj truck = nullptr, dolly = nullptr;
    bool connected = false, busy = false;
    std::vector<Obj> slots, all;
};

static bool SlotFull(Obj s) {
    bool full = true;
    Obj on = nullptr;
    return !GetBool(s, "HasLockedVehicle", full) || full || !Get(s, "ParkingSlotVehicle", on) || on;
}

static Truck FindTruck(const World& w) {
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

static bool OnTruck(const Truck& t, Obj veh) {
    bool locked = false;
    Obj on = nullptr;
    for (Obj s : t.all)
        if (Get(s, "ParkingSlotVehicle", on) && on == veh && GetBool(s, "HasLockedVehicle", locked) && locked)
            return true;
    return false;
}

static std::vector<Slot> FindSlots(const World& w, Obj ignore = nullptr) {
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

// The two places of the Tow Transporter: behind the office and at the wholesaler. The game keeps both loaded all the
// time and its transporter manager refers to the one at the office.
static Obj TruckZone(int place) {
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

// Free spaces of every area, and the place each vehicle stands on. Areas without spaces are not loaded right now.
static void FindPlaces(const World& w, Snapshot& s) {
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

// The world is streamed: finds the ground below a point, or fails if that part is not loaded.
static bool GroundBelow(const World& w, FVector p, double up, double down, double& z) {
    Call c(w.system, "LineTraceSingle");
    c.in("WorldContextObject", w.gameMode)
        .in("Start", FVector{p.x, p.y, p.z + up})
        .in("End", FVector{p.x, p.y, p.z - down})
        .in("TraceChannel", (uint8_t)0)
        .in("bIgnoreSelf", true)
        .run();
    if (!c.ok || !c.outBool("ReturnValue"))
        return false;
    Obj hp = c.param("OutHit"), st = hp ? at<Obj>(hp, g_ext) : nullptr, ip = st ? FindProp(st, "ImpactPoint") : nullptr;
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

// The parking space's own check for vehicles and trailers
static bool SlotClear(Obj slot) {
    static uint8_t types[1] = {4};  // object type "Vehicle"
    Call c(slot, "GetBoxHitResult");
    c.in("ObjectTypes", FArray{types, 1, 1}).run();
    bool hit = c.outBool("ReturnValue");
    if (!c.ok)
        Log("  %s", c.err.c_str());
    return c.ok && !hit;
}

// Reason why a vehicle on the map cannot be moved, or nullptr
static const char* MoveObstacle(Obj veh, Obj pawn, bool ride = false) {
    bool b[3] = {true, true, true};
    Obj trailer = nullptr, truck = nullptr;
    if (veh == pawn && !ride)
        return "You are sitting in this vehicle";
    if (!GetBool(veh, "IsHauled", b[0]) || !GetBool(veh, "IsOnTowdolly", b[1]) || !GetBool(veh, "IsWinched", b[2]) ||
        !Get(veh, "Trailer", trailer) || !Get(veh, "TowTruck_New", truck) || b[0] || b[1] || b[2] || trailer || truck)
        return "Vehicle is attached to a tow truck or trailer";
    return nullptr;
}

static bool Place(Obj veh, FVector to, FRotator rot, std::string& err) {
    Obj move = nullptr;
    if (Get(veh, "VehicleMovementComponent", move) && Alive(move))
        Call(move, "StopMovementImmediately").run();
    Call c(veh, "K2_SetActorLocationAndRotation");
    c.in("NewLocation", to).in("NewRotation", rot).in("bSweep", false).in("bTeleport", true).run();
    if (!c.ok)
        err = c.err;
    return c.ok;
}

// Paints a vehicle the way the game's paint shop does, with the same limits: no tuned vehicles, special colors only in
// top condition.
static Result Repaint(const std::wstring& id, int color) {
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

// ------------------------------------------------------------------ Loading a distant area before something is
// teleported there The world is loaded around "streaming sources", normally only the player. The mod adds one more of
// the engine's own kind at the destination, waits until the ground and the spaces are there, and removes it again after
// the teleport.
static Obj FindClass(const char* name) {  // also finds the classes of blueprints
    static std::map<std::string, Weak> cache;
    auto f = cache.find(name);
    if (f != cache.end() && f->second.alive())
        return f->second.o;
    for (int i = 0, n = NumObjs(); i < n; i++) {
        uint8_t* it = ItemAt(i);
        if (!ItemAlive(it))
            continue;
        Obj o = *(Obj*)it;
        if (NameIs(NameOf(o), name) && ClassOf(o) && IsAName(o, "Class")) {
            cache[name].set(o);
            return o;
        }
    }
    return nullptr;
}

struct FTransform {
    double qx = 0, qy = 0, qz = 0, qw = 1, x = 0, y = 0, z = 0, p0 = 0, sx = 1, sy = 1, sz = 1, p1 = 0;
};

struct Stream {
    Weak comp, owner;
    ULONGLONG since = 0, ready = 0, checked = 0, release = 0;
};

static Stream g_stream;

enum AreaState { AREA_READY, AREA_WAIT, AREA_FAILED };

static void ReleaseArea() {
    if (g_stream.comp.alive()) {
        Call c(g_stream.comp.o, "K2_DestroyComponent");
        c.in("Object", g_stream.owner.alive() ? g_stream.owner.o : g_stream.comp.o).run();
        Log("  area released%s%s", c.ok ? "" : ": ", c.err.c_str());
    }
    g_stream = Stream();
}

// Let the vehicles come to rest first
static void ReleaseAreaLater() {
    if (g_stream.comp.o)
        g_stream.release = GetTickCount64() + 8000;
}

static void ReleaseAreaTick() {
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

static AreaState PrepareArea(int zone, std::string& err) {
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

// Vehicles standing in a box around a point
static bool VehiclesClear(const World& w, FVector center, FVector half, double yaw, std::vector<Obj> ignore,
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

// Next to the player, with the driver's door in front of him. veh: the vehicle to be placed, or nullptr if it does not
// exist yet
static bool FindNearPlayer(const World& w, Obj pawn, Obj veh, bool heavy, FVector& to, double& yaw, std::string& err) {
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

// The next free space of a parking area
static bool FindSpace(const World& w, int zone, Obj veh, bool heavy, FVector& to, double& yaw, std::string& err) {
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

// The underground garage reserves a vehicle that the player drives in. The game's function for handing it out leaves
// that reservation, and the vehicle would stay "in use" forever. Reservations by anything else are never touched.
static bool ReleaseFromGarage(Obj info, double least = 0) {  // least: only if the garage is at least this far away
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

// Frees vehicles that an earlier version left reserved
static void ReleaseTick(const World& w) {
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

static Result Teleport(const std::wstring& id, int zone) {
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

// ------------------------------------------------------------------ Photo studio
// Puts a vehicle into the photo studio, lets the studio take its pictures with the current settings and brings the
// vehicle back.
// ------------------------------------------------------------------ New vehicles
// The models of the game's DT_VehiclePresets: brand, name, number in E_CarModel, heavy, last year of production
struct Model {
    const wchar_t *brand, *name;
    uint8_t id;
    bool heavy;
    int year;
};

static const Model MODELS[] = {{L"Apex Motors", L"Regent", 42, false, 1990},
                               {L"Apex Motors", L"Striker", 0, false, 1992},
                               {L"Apex Motors", L"Vanguard", 1, false, 1992},
                               {L"Ardena", L"Ignis", 19, false, 2010},
                               {L"Ardena", L"Ventus", 29, false, 1980},
                               {L"Ardena", L"Vesper", 40, false, 2010},
                               {L"Aurora", L"Highrunner", 31, false, 1981},
                               {L"Aurora", L"Outrider", 23, true, 2000},
                               {L"Aurora", L"Starfire", 45, true, 2010},
                               {L"Cargo Wise", L"P2", 18, true, 1989},
                               {L"Cargo Wise", L"P3", 11, true, 2010},
                               {L"Cargo Wise", L"P4", 12, true, 2010},
                               {L"Cavallaro", L"280G", 14, false, 1990},
                               {L"Cavallaro", L"350S", 39, false, 1980},
                               {L"Harmonia Vehicles", L"Allegretto", 8, false, 2010},
                               {L"Harmonia Vehicles", L"Andante", 6, false, 2005},
                               {L"Harmonia Vehicles", L"Largo", 7, false, 2010},
                               {L"NGD", L"Nova", 33, false, 2010},
                               {L"NGD", L"Pulse", 9, false, 2002},
                               {L"Off Rider", L"Boulder", 4, true, 1995},
                               {L"Off Rider", L"Canyon", 5, true, 1995},
                               {L"Off Rider", L"Highland", 34, false, 2010},
                               {L"Off Rider", L"Plateau", 44, true, 2010},
                               {L"Off Rider", L"Ridge", 20, true, 1986},
                               {L"Off Rider", L"Summit", 32, true, 2010},
                               {L"Off Rider", L"Trail", 26, true, 1986},
                               {L"Phantom", L"Cortega", 16, false, 1979},
                               {L"Phantom", L"Gale", 15, false, 1990},
                               {L"Phantom", L"Ravager", 38, false, 2000},
                               {L"Phantom", L"Regal", 43, false, 1989},
                               {L"Phantom", L"Tempest", 37, false, 1980},
                               {L"Phantom", L"Thunder", 3, false, 2000},
                               {L"Phantom", L"ThunderX", 21, false, 2010},
                               {L"Phantom", L"Voyager", 17, false, 1991},
                               {L"UMX", L"600C", 2, false, 1989},
                               {L"UMX", L"700R", 25, false, 2005},
                               {L"UMX", L"800C", 24, false, 2010},
                               {L"Zen Motors", L"Ascend", 28, false, 2010},
                               {L"Zen Motors", L"AscendL", 30, false, 2010},
                               {L"Zen Motors", L"Elevate", 41, false, 2010},
                               {L"Zen Motors", L"Horizon", 36, true, 2010},
                               {L"Zen Motors", L"Journey", 10, true, 2006},
                               {L"Zen Motors", L"Rapid", 35, false, 2010}};

enum { MODEL_COUNT = sizeof(MODELS) / sizeof(*MODELS) };

// Creates a vehicle the way the game does for a purchase and gives it the values of a new one. id: the new vehicle
static bool Spawn(int model, int color, int zone, std::wstring& id, std::string& err) {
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

// Once the game has set up the paint of the new vehicle: polish it, fill the tank and repair whatever is left.
static Result FinishSpawn(const std::wstring& id) {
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

enum PhotoState { PHOTO_BUSY, PHOTO_DONE, PHOTO_FAILED };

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

static void PhotoAbort() {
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

static Result PhotoBegin(const std::wstring& id) {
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

// Can the pictures be taken before the vehicle is put on a parking area? Only if it has none yet and a space is free.
static bool PhotosFirst(const std::wstring& id, int zone) {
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

// parkIn: area for the vehicle after the pictures, otherwise it goes back to where it was; parked tells if that worked
static PhotoState PhotoStep(std::string& err, int parkIn = -1, bool* parked = nullptr) {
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

// ------------------------------------------------------------------ Negotiations
// factor 1 = like in the game, larger = that many times the usual range, 0 = every price is accepted.
// Offers the customer would turn down are placed a second time with a matching limit, so the game itself accepts them.
struct Deal {
    Weak widget;
    int attempts = 0;
    double first = 0;
};

static Deal g_deal;

struct NegotiationOut {
    bool open = false;
    int accepted = 0;
    double price = 0;
};

static bool BuyAllowed(double offer, double initial, double minimal, double f) {
    return offer >= 1 && (f <= 0 || offer >= initial - f * std::max(initial - minimal, 0.0) - 0.5);
}

static bool SellAllowed(double offer, double first, double asked, double f) {
    return offer >= 1 && (f <= 0 || offer <= first + f * std::max(asked - first, first * 0.1) + 0.5);
}

static void TalkTick(const World& w, double f, bool buying, bool selling, NegotiationOut& out) {
    Obj pawn = PlayerPawn(w), pc = nullptr, hud = nullptr;
    FArray list{};
    if (!pawn || !Get(pawn, "Controller", pc) || !Alive(pc) || !Get(pc, "MyHUD", hud) || !Alive(hud) ||
        !Get(hud, "LayeredWidgets", list))
        return;
    for (int i = 0; i < list.num && i < 64; i++) {
        Obj wd = ((Obj*)list.data)[i], comp = nullptr;
        if (!Alive(wd))
            continue;
        bool buy = IsAName(wd, "WBP_NegotiationBuyWidget_C");
        if (!buy && !IsAName(wd, "WBP_NegotiationSellWidgetNew_C") && !IsAName(wd, "WBP_NegotiationTradeWidget_C"))
            continue;
        int att = 0;
        double last = 0, npc = 0;
        if (!Get(wd, "NegotiationComp", comp) || !Alive(comp) || !Get(comp, "PlayerAttempts", att) ||
            !Get(comp, "LastPlayerOffer", last) || !Get(comp, buy ? "CurrentPrice" : "NpcOffer", npc))
            continue;
        out.open = true;
        if (g_deal.widget.o != wd || !g_deal.widget.alive()) {
            g_deal.widget.set(wd);
            g_deal.attempts = att;
            g_deal.first = npc;
            return;
        }
        bool placed = att < g_deal.attempts;
        g_deal.attempts = att;
        if (!placed || last < 1 || !(buy ? buying : selling))
            return;
        if (buy) {
            double initial = 0, minimal = 0, tol = 0;
            if (npc <= last + 0.5 || !Get(comp, "InitialPrice", initial) || !Get(comp, "MinimalPrice", minimal) ||
                !Get(comp, "TolerancePrice", tol) || !BuyAllowed(last, initial, minimal, f))
                return;
            Set(comp, "TolerancePrice", std::min(tol, last - 1));
            Set(comp, "CurrentPrice", last);
            Set(comp, "LastPlayerOffer", last - 1);
            Set(comp, "PlayerAttempts", att + 1);
            Call c(comp, "PlacePriceOffer");
            c.in("Offer", (int32_t)last).run();
            Set(comp, "TolerancePrice", tol);
        } else {
            double asked = 0, cap = 0;
            if (npc >= last - 0.5 || !Get(comp, "StartingValue", asked) || !Get(comp, "NPCmoneyCAP", cap) ||
                !SellAllowed(last, g_deal.first, asked, f))
                return;
            if (cap < last)
                Set(comp, "NPCmoneyCAP", last);
            Set(comp, "NpcOffer", last);
            Set(comp, "PlayerAttempts", att + 1);
            Call c(comp, "PlacePriceOfferSell");
            c.in("Offer", (int32_t)last).run();
        }
        Get(comp, "PlayerAttempts", g_deal.attempts);
        out.accepted++;
        out.price = last;
        Log("negotiation: %s for %.0f accepted (customer wanted %.0f)", buy ? "buying" : "selling", last, npc);
        return;
    }
}

// Elements of a TArray of structs; the position of FArrayProperty::Inner differs between engine builds
static Obj ArrayStruct(Obj prop, int& size) {
    for (int off : {0, 8}) {
        Obj in = at<Obj>(prop, g_ext + off);
        if ((uintptr_t)in < 0x10000 || ((uintptr_t)in & 7) || !Readable(in, g_ext + 8) ||
            at<uint32_t>(in, P_NAME) != at<uint32_t>(prop, P_NAME))
            continue;
        size = PropSize(in);
        return at<Obj>(in, g_ext);
    }
    return nullptr;
}

struct Rows {
    uint8_t* data = nullptr;
    int num = 0, size = 0;
    Obj type = nullptr;

    Rows(Obj prop, uint8_t* base) {
        if (!prop || PropSize(prop) != 16)
            return;
        type = ArrayStruct(prop, size);
        FArray& a = *(FArray*)(base + PropOff(prop));
        if (type && size > 0 && a.data && a.num < 10000) {
            data = a.data;
            num = a.num;
        }
    }

    template <class T>
    T* field(int row, const char* name) {
        Obj p = FindProp(type, name, true);
        return p && PropSize(p) == (int)sizeof(T) ? (T*)(data + (size_t)row * size + PropOff(p)) : nullptr;
    }
};

static void OnlineTick(const World& w, double f, bool buying, bool selling, NegotiationOut& out) {
    Obj on = nullptr;
    if (!Get(w.gameMode, "BPC_OnlineNegotiations", on) || !Alive(on))
        return;
    for (bool buy : {true, false}) {
        if (!(buy ? buying : selling))
            continue;
        Rows r(FindProp(ClassOf(on), buy ? "OnlinePurchaseNegotiations" : "OnlineSellingNegotiations"), on);
        for (int i = 0; i < r.num; i++) {
            uint8_t* status = r.field<uint8_t>(i, "OnlineNegotiationStatus");
            if (!status || *status != 1)
                continue;  // 1 = waiting for the customer's reply
            double *client = r.field<double>(i, "ClientLastOfferPrice"),
                   *mine = r.field<double>(i, "PlayerLastOfferPrice"), *initial = r.field<double>(i, "InitialPrice"),
                   *minimal = r.field<double>(i, "MinimalPrice"), *tol = r.field<double>(i, "TolerancePrice");
            int32_t* att = r.field<int32_t>(i, "NegotiationAttemptCount");
            Rows m(FindProp(r.type, "Messages", true), r.data + (size_t)i * r.size);
            if (!client || !mine || !initial || !minimal || !tol || !att || !m.num)
                continue;
            uint8_t *who = m.field<uint8_t>(m.num - 1, "Sender"), *who0 = m.field<uint8_t>(0, "Sender");
            double *price = m.field<double>(m.num - 1, "OfferPrice"), *price0 = m.field<double>(0, "OfferPrice");
            if (!who || !price || *who != 0)
                continue;  // the last message has to be the player's offer
            double offer = *price, was = *client;
            if (buy) {
                if (was <= offer + 0.5 || !BuyAllowed(offer, *initial, *minimal, f))
                    continue;
                *tol = std::min(*tol, offer - 1);
                *mine = *att > 1 ? offer - 1 : offer;
            } else if (was >= offer - 0.5 || !SellAllowed(offer, *who0 == 1 ? *price0 : was, *initial, f))
                continue;
            *client = offer;
            out.accepted++;
            out.price = offer;
            Log("online negotiation: %s for %.0f will be accepted (customer wanted %.0f)", buy ? "buying" : "selling",
                offer, was);
        }
    }
}

// ------------------------------------------------------------------ Extras (player, fuel, reputation, money)
struct Extras {
    bool fuel = false, wash = false, accel = false;
    double speed = 1, jump = 1, reputation = 1, customers = 1;
};

// Changed values are remembered so that they can be put back when an option is switched off or the mod is unloaded
struct Tuned {
    Weak obj;
    std::string prop;
    double original, written;
};

static std::vector<Tuned> g_tuned;

static bool ReadNumber(Obj o, const char* n, double& v) {
    Obj p = FindProp(ClassOf(o), n);
    if (!p)
        return false;
    if (PropSize(p) == 8)
        v = at<double>(o, PropOff(p));
    else if (PropSize(p) == 4)
        v = at<float>(o, PropOff(p));
    else
        return false;
    return true;
}

static double WriteNumber(Obj o, const char* n, double v) {
    Obj p = FindProp(ClassOf(o), n);
    if (PropSize(p) == 8)
        at<double>(o, PropOff(p)) = v;
    else {
        at<float>(o, PropOff(p)) = (float)v;
        v = (float)v;
    }
    return v;
}

// Sets a value to (value of the game) * factor; returns true if something was changed
static bool Tune(Obj o, const char* prop, double factor) {
    double now = 0;
    if (!Alive(o) || !ReadNumber(o, prop, now))
        return false;
    auto t = std::find_if(g_tuned.begin(), g_tuned.end(),
                          [&](const Tuned& x) { return x.obj.o == o && x.prop == prop && x.obj.alive(); });
    if (t == g_tuned.end()) {
        if (factor == 1)
            return false;
        Tuned n;
        n.obj.set(o);
        n.prop = prop;
        n.original = n.written = now;
        t = g_tuned.insert(g_tuned.end(), n);
    }
    if (now != t->written)
        t->original = now;  // changed by the game or another mod in the meantime
    if (factor == 1) {
        if (now == t->written)
            WriteNumber(o, prop, t->original);
        g_tuned.erase(t);
        return true;
    }
    double want = t->original * factor, before = now;
    Obj p = FindProp(ClassOf(o), prop);
    if (PropSize(p) == 4)
        want = (float)want;
    if (want != before)
        WriteNumber(o, prop, want);
    t->written = want;
    return want != before;
}

static void Untune(const char* prop) {
    for (size_t i = 0; i < g_tuned.size();) {
        Tuned t = g_tuned[i];
        double now;
        if (t.prop != prop) {
            i++;
            continue;
        }
        if (t.obj.alive() && ReadNumber(t.obj.o, prop, now) && now == t.written)
            WriteNumber(t.obj.o, prop, t.original);
        g_tuned.erase(g_tuned.begin() + i);
    }
}

static Weak g_fuelCar;  // vehicle whose tank is kept full

static void FuelOff() {
    if (g_fuelCar.alive())
        SetBool(g_fuelCar.o, "IsInfiniteFuel", false);
    g_fuelCar = Weak();
}

static Weak g_washTool;
static std::vector<int32_t> g_washOld, g_washNew;  // strength per water jet

static FArray* WashStrength(Obj tool) {
    Obj p = FindProp(ClassOf(tool), "VectorsLenghts");
    return p && PropSize(p) == 16 ? (FArray*)(tool + PropOff(p)) : nullptr;
}

static void WashOff() {
    if (g_washTool.alive()) {
        FArray* a = WashStrength(g_washTool.o);
        if (a && a->num == (int)g_washNew.size() && a->num && !memcmp(a->data, g_washNew.data(), a->num * 4))
            memcpy(a->data, g_washOld.data(), a->num * 4);
    }
    g_washTool = Weak();
    g_washOld.clear();
    g_washNew.clear();
}

static Obj Economy(const World& w) {
    Call g(w.gameplay, "GetGameInstance");
    g.in("WorldContextObject", w.gameMode).run();
    Obj gi = g.ok ? g.out<Obj>("ReturnValue") : nullptr;
    if (Alive(gi)) {
        Call e(gi, "GetEconomySystem");
        e.run();
        Obj o = e.ok ? e.out<Obj>("ReturnValue") : nullptr;
        if (Alive(o) && IsAName(o, "BP_EconomySystem_C"))
            return o;
    }
    return g_track.economy.alive() ? g_track.economy.o : nullptr;
}

struct RepWatch {
    Weak mode, eco;
    int last = 0;
    DWORD since = 0;
};

static RepWatch g_rep;

static void ReputationTick(const World& w, Obj eco, double factor) {
    bool loaded = false, modeLoaded = false;
    int now = 0;
    if (factor == 1 || !eco || !GetBool(w.gameMode, "Loaded", modeLoaded) || !GetBool(eco, "Loaded", loaded) ||
        !loaded || !modeLoaded || !Get(eco, "ReputationExperience", now)) {
        g_rep = RepWatch();
        return;
    }
    if (!g_rep.mode.alive() || g_rep.mode.o != w.gameMode || !g_rep.eco.alive() || g_rep.eco.o != eco) {
        g_rep.mode.set(w.gameMode);
        g_rep.eco.set(eco);
        g_rep.since = GetTickCount();
    }
    int gained = now - g_rep.last;
    bool settled = GetTickCount() - g_rep.since > 5000;  // loading a save also changes the value
    g_rep.last = now;
    if (!settled || gained <= 0)
        return;
    double bonus = 1;
    Obj benefit = nullptr;  // the game applies its own bonus to every amount, so take it out first
    Call b(eco, "GetBenefitSubsystem");
    b.run();
    if (b.ok)
        benefit = b.out<Obj>("ReturnValue");
    if (Alive(benefit)) {
        Call m(benefit, "ModifyReputation");
        m.in("BaseValue", 1000.0f).run();
        float v = m.ok ? m.out<float>("ReturnValue") : 0;
        if (v > 100 && v < 100000)
            bonus = v / 1000.0;
    }
    int extra = (int)std::lround(gained * (factor - 1) / bonus);
    if (extra <= 0)
        return;
    Call c(eco, "AddReputation");
    c.in("Reputation", (int32_t)extra).run();
    Get(eco, "ReputationExperience", g_rep.last);
    Log("reputation: +%d by the game, now +%d in total", gained, g_rep.last - now + gained);
}

static bool SetMoney(double target, std::string& err) {
    World w;
    if (!FindWorld(w, err))
        return false;
    Obj eco = Economy(w);
    double now = 0, after = 0;
    bool loaded = false;
    if (!eco || !Get(eco, "PlayerMoney", now) || !GetBool(eco, "Loaded", loaded) || !loaded) {
        err = "The balance cannot be read";
        return false;
    }
    Call c(eco, "SpendMoney");
    c.in("MoneyToSpend", now - target).run();  // updates the display, but no statistics or achievements
    if (!c.ok || !Get(eco, "PlayerMoney", after) || std::fabs(after - target) > 1) {
        err = "The game did not change the balance";
        return false;
    }
    Log("balance: %.0f -> %.0f", now, after);
    return true;
}

// The game sends one customer every 15 minutes of its clock while the office is open, up to a limit, and once an hour
// it looks for a buyer for the online ads. This does the same more often, with the same functions.
static void CustomerTick(const World& w, Obj eco, double factor) {
    static int64_t last = -1;
    static double onsite, online;
    int64_t t = 0;
    bool loaded = false, open = false;
    const int64_t minute = 600000000;
    if (factor <= 1 || !eco || !GetBool(eco, "Loaded", loaded) || !loaded || !Get(eco, "GameDateTime", t)) {
        last = -1;
        onsite = online = 0;
        return;
    }
    if (last < 0 || t < last || t - last > 120 * minute) {
        last = t;
        return;
    }  // just started, or the night was skipped
    double passed = (double)(t - last) / minute;
    last = t;
    onsite = std::min(onsite + passed / 15 * (factor - 1), factor);
    online = std::min(online + passed / 60 * (factor - 1), factor);
    Obj cs = nullptr, on = nullptr;
    int hour = (int)(t / (60 * minute) % 24);
    FArray now{};
    if (onsite >= 1 && GetBool(w.gameMode, "IsOfficeOpen", open) && open && hour >= 7 && hour <= 19 &&
        Get(w.gameMode, "CustomerSystem", cs) && Alive(cs) && Get(cs, "CurrentClients", now)) {
        Call m(cs, "GetClientMaxAmount");
        m.run();
        int most = m.ok ? (int)std::min(40.0, m.out<int32_t>("Amount") * factor) : 0;
        if (now.num < most) {
            Call(cs, "SpawnClient").run();
            onsite -= 1;
        }
    }
    if (online >= 1 && Get(w.gameMode, "BPC_OnlineNegotiations", on) && Alive(on)) {
        Call(on, "CheckForInterestedBuyer").run();
        online -= 1;
    }
}

static void ExtrasTick(const World& w, Obj pawn, const Extras& x, double& money) {
    Obj eco = Economy(w);
    money = -1;
    bool loaded = false;
    if (eco && GetBool(eco, "Loaded", loaded) && loaded)
        Get(eco, "PlayerMoney", money);
    ReputationTick(w, eco, x.reputation);
    CustomerTick(w, eco, x.customers);

    bool car = pawn && IsAName(pawn, "BP_VehicleBase_C"), walker = pawn && IsAName(pawn, "BP_PlayerCharacter_C");
    if (g_fuelCar.o && (!x.fuel || !car || g_fuelCar.o != pawn || !g_fuelCar.alive()))
        FuelOff();
    if (x.fuel && car && !g_fuelCar.o) {
        bool on = true;
        Obj info = nullptr, offer = nullptr;  // vehicles for sale are left alone here as well
        if (GetBool(pawn, "IsInfiniteFuel", on) && !on && Get(pawn, "VehicleInfoObject", info) && Alive(info) &&
            Get(info, "VehicleOffer", offer) && !offer && SetBool(pawn, "IsInfiniteFuel", true))
            g_fuelCar.set(pawn);
    }

    if (x.speed == 1) {
        Untune("WalkSpeed");
        Untune("SprintSpeed");
        Untune("MaxWalkSpeedCrouched");
    }
    if (x.jump == 1)
        Untune("JumpZVelocity");
    if (!x.accel) {
        Untune("MaxAcceleration");
        Untune("BrakingDecelerationWalking");
    }
    if (walker) {
        Obj move = nullptr;
        double walk = 0, sprint = 0;
        bool running = false;
        static double applied = 1;
        static Weak who;
        if (Get(pawn, "CharacterMovement", move) && Alive(move)) {
            if (x.speed != 1) {
                Tune(pawn, "WalkSpeed", x.speed);
                Tune(pawn, "SprintSpeed", x.speed);
                Tune(move, "MaxWalkSpeedCrouched", x.speed);
            }
            if (who.o != pawn || !who.alive()) {
                who.set(pawn);
                applied = 1;
            }
            if (applied != x.speed && GetBool(pawn, "Sprint", running) && ReadNumber(pawn, "WalkSpeed", walk) &&
                ReadNumber(pawn, "SprintSpeed", sprint) && FindProp(ClassOf(move), "MaxWalkSpeed")) {
                WriteNumber(move, "MaxWalkSpeed", running ? sprint : walk);
                applied = x.speed;  // otherwise only updated with the next sprint
            }
            if (x.jump != 1)
                Tune(move, "JumpZVelocity", std::sqrt(x.jump));  // height grows with the square of the speed
            if (x.accel) {
                Tune(move, "MaxAcceleration", 50);
                Tune(move, "BrakingDecelerationWalking", 50);
            }
        }
    }

    Obj tool = nullptr;
    if (walker)
        Get(pawn, "CurrentTool", tool);
    bool washing = x.wash && Alive(tool) &&
                   (IsAName(tool, "BP_WashToolWater_C") || IsAName(tool, "BP_WashToolWax_C") ||
                    IsAName(tool, "BP_WashToolPolish_C"));
    if (g_washTool.o && (!washing || g_washTool.o != tool))
        WashOff();
    if (washing && !g_washTool.o) {
        FArray* a = WashStrength(tool);
        if (a && a->data && a->num > 0 && a->num < 10000) {
            int32_t* v = (int32_t*)a->data;
            g_washOld.assign(v, v + a->num);
            g_washNew = g_washOld;
            for (auto& n : g_washNew)
                n = std::max(n, 64) * 10;
            memcpy(v, g_washNew.data(), a->num * 4);
            g_washTool.set(tool);
        }
    }
}

static void LocksOff();

static void ExtrasOff() {
    World w;
    std::string e;
    double m;
    FuelOff();
    WashOff();
    LocksOff();
    ReleaseArea();
    if (FindWorld(w, e))
        ExtrasTick(w, PlayerPawn(w), Extras(), m);
    for (auto& t : std::vector<Tuned>(g_tuned))
        Untune(t.prop.c_str());
}

// ------------------------------------------------------------------ Contracts and fleet offers
// Game time is a DateTime (100 ns). The game renews dealer and B2B contracts only at the exact minute of their end
// date, so new end dates are always counted from the current game time. Its apps also fetch a new contract as soon as
// more than the usual time is left; therefore the usual time is the limit here.
static const int64_t MINUTE = 600000000LL, HOUR = 60 * MINUTE, DAY = 24 * HOUR;

enum { DEAL_WHOLESALE, DEAL_B2B, DEAL_FLEET, DEAL_JUNK, DEAL_PAWN, DEALS };

static const int DEAL_DAYS[DEALS] = {7, 14, 7, 7, 7};

// Open: can still be accepted or delivered
struct TimedOffer {
    bool found = false, unlocked = false, open = false, busy = false;
    int64_t left = 0;
};

struct DealWatch {
    Weak eco;
    int64_t now = 0, end[DEALS] = {};
};

static DealWatch g_deals;

static bool GameNow(Obj eco, int64_t& now) {
    int64_t t = 0;
    int32_t day = 0;
    bool loaded = false;
    if (!eco || !GetBool(eco, "Loaded", loaded) || !loaded || !Get(eco, "GameDateTime", t) ||
        !Get(eco, "DayCounter", day) || t < 0)
        return false;
    now = day * DAY + t % DAY;
    return true;  // same as GetGameTime_Normalized
}

template <class T>
static T* Member(Obj o, const char* prop, const char* name) {
    Obj p = FindProp(ClassOf(o), prop), st = p ? at<Obj>(p, g_ext) : nullptr,
        f = st ? FindProp(st, name, true) : nullptr;
    return f && PropSize(f) == (int)sizeof(T) ? (T*)(o + PropOff(p) + PropOff(f)) : nullptr;
}

static Obj DealObj(int k) {
    const Weak& x = g_track.deals[k == DEAL_WHOLESALE || k == DEAL_B2B ? 0 : k - 1];
    return x.alive() ? x.o : nullptr;
}

static bool AskBool(Obj o, const char* fn, const char* out) {
    Call c(o, fn);
    c.run();
    Obj p = c.param(out);
    return p && BoolGet(p, c.mem());
}

// All of these write the end of the offer; the pawn shop counts in whole days and opens at 7.
static bool DealEnd(int k, Obj o, int64_t& end) {
    if (k == DEAL_JUNK) {
        int64_t t = 0;
        if (!Get(o, "LastOfferCreateTime", t))
            return false;
        end = t + 7 * DAY;
        return true;
    }
    if (k == DEAL_PAWN) {
        int32_t last = 0, step = 0;
        if (!Get(o, "LastRequestRefreshDay", last) || !Get(o, "RefreshRequestIntervalDays", step))
            return false;
        end = (last + step) * DAY + 7 * HOUR;
        return true;
    }
    int64_t* e = Member<int64_t>(o,
                                 k == DEAL_WHOLESALE ? "Current Order Wholesale"
                                 : k == DEAL_B2B     ? "CurrentB2BContract"
                                                     : "CurrentAutofleetOffer",
                                 "EndDate");
    if (!e)
        return false;
    end = *e;
    return true;
}

static bool MoveDeal(int k, Obj o, int64_t end, int64_t now) {
    if (k == DEAL_JUNK)
        return Set(o, "LastOfferCreateTime", end - 7 * DAY);
    if (k == DEAL_PAWN) {
        int32_t last = 0, step = 0;
        if (!Get(o, "LastRequestRefreshDay", last) || !Get(o, "RefreshRequestIntervalDays", step))
            return false;
        int32_t next = (int32_t)(end / DAY) - step, days = next - last;
        if (!days || next < 1)
            return days == 0;
        Rows r(FindProp(ClassOf(o), "CurrentRequests"), o);  // accepted requests have an end date of their own
        for (int i = 0; i < r.num; i++) {
            uint8_t* s = r.field<uint8_t>(i, "RequestStatus");
            int64_t* e = r.field<int64_t>(i, "EndDate");
            if (s && e && *s == 1)
                *e = std::max(*e + days * DAY, now + HOUR);
        }
        return Set(o, "LastRequestRefreshDay", next);
    }
    int64_t* e = Member<int64_t>(o,
                                 k == DEAL_WHOLESALE ? "Current Order Wholesale"
                                 : k == DEAL_B2B     ? "CurrentB2BContract"
                                                     : "CurrentAutofleetOffer",
                                 "EndDate");
    if (!e)
        return false;
    *e = end;
    return true;
}

static TimedOffer ReadDeal(int k, Obj eco, int64_t now) {
    TimedOffer d;
    Obj o = DealObj(k), owner = nullptr;
    int64_t end = 0;
    if (!o || !DealEnd(k, o, end))
        return d;
    if (k != DEAL_JUNK && (!Get(o, "Economy System", owner) || owner != eco))
        return d;  // belongs to another save
    d.found = true;
    d.left = end - now;
    if (k == DEAL_WHOLESALE || k == DEAL_B2B) {
        d.unlocked = AskBool(o, k == DEAL_WHOLESALE ? "HasEnoughLevel" : "HasEnoughLevelForB2BContracts", "Unlock");
        const char* s = k == DEAL_WHOLESALE ? "Current Order Wholesale" : "CurrentB2BContract";
        FArray* cars = Member<FArray>(o, s, "OrderArray");
        uint8_t* status = Member<uint8_t>(o, s, "OrderStatus");
        d.open = cars && status && cars->num > 0 && *status != 3;  // 3 = completed
        Obj del = g_track.deals[4].alive() ? g_track.deals[4].o : nullptr;
        if (del) {
            Call c(del, "GetActiveContractType");
            c.run();
            uint8_t t = c.out<uint8_t>("ReturnValue");
            d.busy = c.ok && t == (k == DEAL_WHOLESALE ? 1 : 2);
        }
        if (status && *status == 1)
            d.busy = true;  // 1 = the reward has not been collected yet
    } else if (k == DEAL_PAWN) {
        GetBool(o, "ReceivedTonyLombardoWelcomeMail", d.unlocked);
        Rows r(FindProp(ClassOf(o), "CurrentRequests"), o);
        for (int i = 0; i < r.num; i++)
            if (uint8_t* s = r.field<uint8_t>(i, "RequestStatus")) {
                d.open |= *s < 2;
                d.busy |= *s == 1;
            }
    } else {
        d.unlocked = k == DEAL_FLEET ? AskBool(o, "CheckIfAutofleetSystemUnlocked", "Unlocked")
                                     : AskBool(o, "IsJunkAppUnlocked", "Result");
        FArray* cars =
            Member<FArray>(o, k == DEAL_FLEET ? "CurrentAutofleetOffer" : "CurrentVehicleOffer", "CarsInOffer");
        d.open = cars && cars->num > 0;
        GetBool(o, k == DEAL_FLEET ? "bIsPurchaseTransportActive" : "bIsVehicleTransportActive", d.busy);
    }
    return d;
}

// Reads all offers. With hold, the time that has passed since the last check is added to every open offer.
static void DealTick(const World& w, bool hold, std::vector<TimedOffer>& out) {
    out.assign(DEALS, TimedOffer());
    int64_t now = 0;
    Obj eco = Economy(w);
    bool loaded = false;
    if (!GetBool(w.gameMode, "Loaded", loaded) || !loaded || !GameNow(eco, now)) {
        g_deals = DealWatch();
        return;
    }
    bool same = g_deals.eco.alive() && g_deals.eco.o == eco && now >= g_deals.now && now - g_deals.now <= 2 * DAY;
    for (int k = 0; k < DEALS; k++) {
        TimedOffer d = ReadDeal(k, eco, now);
        int64_t end = d.found ? d.left + now : 0;
        if (hold && same && d.found && d.open && d.unlocked &&
            end == g_deals.end[k]) {  // a different end means a new offer or another save
            int64_t to = k == DEAL_PAWN ? end + (now / DAY - g_deals.now / DAY) * DAY : end + now - g_deals.now;
            if (to != end && end > g_deals.now && MoveDeal(k, DealObj(k), to, now)) {
                DealEnd(k, DealObj(k), end);
                d.left = end - now;
            }
        }
        g_deals.end[k] = end;
        out[k] = d;
    }
    g_deals.eco.set(eco);
    g_deals.now = now;
}

// what: -1 or 1 = one day less or more, 0 = new offer now
static bool ChangeDeal(int k, int what, std::string& err) {
    World w;
    int64_t now = 0, end = 0;
    bool loaded = false;
    if (!FindWorld(w, err))
        return false;
    Obj eco = Economy(w), o = DealObj(k);
    if (!GetBool(w.gameMode, "Loaded", loaded) || !loaded || !GameNow(eco, now) || !o) {
        err = "This offer cannot be read right now";
        return false;
    }
    TimedOffer d = ReadDeal(k, eco, now);
    if (!d.found) {
        err = "This offer cannot be read right now";
        return false;
    }
    if (!d.unlocked) {
        err = "Not unlocked in the game yet";
        return false;
    }
    int64_t before = d.left + now;
    if (what) {
        int64_t left = std::max<int64_t>(d.left, 0) + what * DAY, most = DEAL_DAYS[k] * DAY;
        if (k == DEAL_PAWN) {
            if (left > most + 7 * HOUR) {
                err = "The longest possible time is already set";
                return false;
            }
            if (left < HOUR) {
                err = "Less than a day is left. Use \"New\"";
                return false;
            }
            end = now + left;
        } else {
            if (what > 0 && d.left >= most) {
                err = "The longest possible time is already set";
                return false;
            }
            if (what < 0 && d.left <= HOUR) {
                err = "Less than an hour is left. Use \"New\"";
                return false;
            }
            end = now + std::min(std::max(left, HOUR), most);
        }
        if (!MoveDeal(k, o, end, now) || !DealEnd(k, o, end) || end == before) {
            err = "The game did not take over the change";
            return false;
        }
        g_deals.end[k] = end;
        Log("offer %d: %.2f -> %.2f days left", k, (double)d.left / DAY, (double)(end - now) / DAY);
        return true;
    }
    if (d.busy) {
        err = k == DEAL_PAWN ? "You have accepted a request. Finish it first"
                             : "A delivery or reward is still pending. Finish it first";
        return false;
    }
    if (k == DEAL_PAWN) {
        Call c(o, "ForceGenerateNewEntreis");
        if (!c.run()) {
            err = c.err;
            return false;
        }
    } else {  // let the offer run out now, then the game's own check creates the next one
        Call c(o, k == DEAL_JUNK ? "CheckShouldCreateNewOffer" : "CheckTime");
        if (!c.ok || !(k == DEAL_JUNK ? Set(o, "LastOfferCreateTime", (int64_t)0) : MoveDeal(k, o, now, now))) {
            err = c.ok ? "The game did not take over the change" : c.err;
            return false;
        }
        c.run();
    }
    if (!DealEnd(k, o, end) || end <= now + DAY) {
        if (k != DEAL_PAWN)
            MoveDeal(k, o, before, now);
        err = "The game did not create a new offer";
        return false;
    }
    g_deals.end[k] = end;
    Log("offer %d: new, %.2f days left", k, (double)(end - now) / DAY);
    return true;
}

// ------------------------------------------------------------------ Putting vehicles up for sale
// Does the same as "Post your advertisement" on the computer, with the same conditions: photos, properly parked on a
// sales space, not needed for a quest. New vehicles from the authorized dealer have a fixed price and no warranty
// option.
enum PriceRange { RANGE_BLUE, RANGE_GREEN, RANGE_YELLOW, RANGE_RED, RANGES, PRICE_OWN = RANGES, PRICE_KEEP };

static const double RANGE_MIN[RANGES] = {0.6, 0.4, 0.25,
                                         0.01};  // where the bar in the ad changes its color; at 0 nobody is interested

struct SaleOptions {
    int range = RANGE_GREEN;
    double own = 0;
    bool fixed = false, leasing = false, online = false, warranty = false;
};

enum SaleNeed { SALE_OK, SALE_PARKING, SALE_PHOTOS, SALE_AREA };

static Obj SalesSpace(const World& w, Obj veh) {  // the space a vehicle is properly parked on, if it can be sold there
    Obj cs = nullptr;
    if (!Get(w.gameMode, "CustomerSystem", cs) || !Alive(cs))
        return nullptr;
    MapView m(FindProp(ClassOf(cs), "ParkingSlots"), cs);
    if (!m.ok || PropSize(m.valProp) != 8)
        return nullptr;
    for (auto& i : m.items) {
        Obj slot = *(Obj*)i.second, on = nullptr;
        bool ok = false;
        if (Alive(slot) && Get(slot, "ParkingSlotVehicle", on) && on == veh && GetBool(slot, "ProperlyParked", ok) &&
            ok)
            return slot;
    }
    return nullptr;
}

// The space an ad belongs to; null if that part of the map is not loaded
static Obj AdSpace(const World& w, Obj ad) {
    Obj cs = nullptr;
    FString want{};
    if (!Get(ad, "ParkingSlotID", want) || !Get(w.gameMode, "CustomerSystem", cs) || !Alive(cs))
        return nullptr;
    MapView m(FindProp(ClassOf(cs), "ParkingSlots"), cs);
    if (!m.ok || PropSize(m.keyProp) != 16 || PropSize(m.valProp) != 8)
        return nullptr;
    for (auto& i : m.items)
        if (Str(*(FString*)i.first) == Str(want) && Alive(*(Obj*)i.second))
            return *(Obj*)i.second;
    return nullptr;
}

// Is a negotiation window open? Ads are left alone while a customer is talking about one.
static bool Negotiating(const World& w) {
    Obj pawn = PlayerPawn(w), pc = nullptr, hud = nullptr;
    FArray list{};
    if (!pawn || !Get(pawn, "Controller", pc) || !Alive(pc) || !Get(pc, "MyHUD", hud) || !Alive(hud) ||
        !Get(hud, "LayeredWidgets", list))
        return false;
    for (int i = 0; i < list.num && i < 64; i++)
        if (Obj wd = ((Obj*)list.data)[i]; Alive(wd))
            for (const char* n :
                 {"WBP_NegotiationBuyWidget_C", "WBP_NegotiationSellWidgetNew_C", "WBP_NegotiationTradeWidget_C"})
                if (IsAName(wd, n))
                    return true;
    return false;
}

// Triggers an event of the game (a multicast delegate) with one object as its parameter, so that customers and online
// negotiations hear about a changed ad. Listeners: object (index, serial number) and function name.
static bool Announce(Obj o, const char* event, Obj arg) {
    struct Listener {
        int32_t index, serial;
        FName fn;
    };

    Obj p = FindProp(ClassOf(o), event);
    if (!p || PropSize(p) != 16)
        return false;
    FArray a = *(FArray*)(o + PropOff(p));
    if (!a.data || a.num <= 0)
        return true;
    if (a.num > 10000)
        return false;
    std::vector<Listener> list((Listener*)a.data, (Listener*)a.data + a.num);
    for (auto& l : list) {
        if (l.index < 0 || l.index >= NumObjs())
            continue;
        uint8_t* it = ItemAt(l.index);
        if (!ItemAlive(it) || *(int32_t*)(it + 16) != l.serial)
            continue;
        Obj who = *(Obj*)it, f = nullptr;
        for (Obj c = ClassOf(who); c && !f; c = at<Obj>(c, S_SUPER))
            for (Obj k = at<Obj>(c, S_CHILDREN); k; k = at<Obj>(k, F_NEXT))
                if (NameOf(k).id == l.fn.id && NameOf(k).num == l.fn.num) {
                    f = k;
                    break;
                }
        Obj q = f ? FindProp(f, "VehicleOffer") : nullptr;
        if (!q || PropSize(q) != 8)
            continue;
        std::vector<uint64_t> buf(at<uint16_t>(f, FN_PARMSIZE) / 8 + 4, 0);
        *(Obj*)((uint8_t*)buf.data() + PropOff(q)) = arg;
        g_processEvent(who, f, buf.data());
    }
    return true;
}

static std::wstring
PhotoPath(const World& w,
          const std::wstring& file) {  // the photo folder of the save that is being played, like the game's ad form
    Call c(w.gameMode, "ChangePhotoPathToCurrentSaveFile");
    c.in("OldPath", FString{file.c_str(), (int)file.size() + 1, (int)file.size() + 1}).run();
    FString n = c.out<FString>("NewPath");
    Call d(w.system, "GetProjectSavedDirectory");
    d.run();
    FString dir = d.out<FString>("ReturnValue");
    if (!c.ok || !d.ok)
        return L"";
    std::wstring p = Str(n), low = p;
    for (auto& x : low)
        x = (wchar_t)towlower(x);
    size_t at_ = low.find(L"saved");
    return at_ == std::wstring::npos ? p : Str(dir) + p.substr(at_ + 5);
}

static Result PutUpForSale(const std::wstring& id, const SaleOptions& o, bool edit, SaleNeed& need, double& price) {
    Result r;
    World w;
    Info inf{};
    r.kind = Result::FAILED;
    need = SALE_OK;
    price = 0;
    if (!FindWorld(w, r.err))
        return r;
    if (!FindInfo(w, id, inf)) {
        r.err = "Vehicle no longer exists";
        return r;
    }
    r.lock = LockReason(inf);
    if (edit && r.lock == L_FREE) {
        r.err = "This vehicle is not for sale";
        return r;
    }
    if (r.lock != (edit ? L_FOR_SALE : L_FREE)) {
        r.kind = Result::LOCKED;
        return r;
    }
    auto fail = [&](const std::string& e) {
        r.err = e;
        Log("  sale: %s", e.c_str());
        return r;
    };
    g_track.ensure();
    Obj info = inf.obj, veh = nullptr, eco = g_track.economy.alive() ? g_track.economy.o : nullptr,
        deal = g_track.dealership.alive() ? g_track.dealership.o : nullptr;
    if (!inf.garage)
        Get(info, "Vehicle", veh);
    if (IsServiceVehicle(id, veh))
        return fail("The tow vehicles cannot be sold here");
    if (veh && veh == PlayerPawn(w))
        return fail("You are sitting in this vehicle");
    bool can = false;
    FArray no{};
    if (!eco || !deal || !w.system || !GetBool(info, "CanCreateOffer", can) || !Get(eco, "CarsExcludedFromSelling", no))
        return fail("The sales data is not readable");
    if (!can || !PresetBool(info, "CanBeSold"))
        return fail("The game does not allow selling this vehicle");
    for (int i = 0; no.data && i < no.num; i++)
        if (Str(((FString*)no.data)[i]) == id)
            return fail("This vehicle is needed for a quest");
    Obj old = nullptr, slot = nullptr;
    double oldPrice = 0;
    FArray oldPaths{}, oldPictures{};
    if (edit) {
        FString sid{};
        if (!Get(info, "VehicleOffer", old) || !Alive(old) || !Get(old, "ParkingSlotID", sid) ||
            !Get(old, "OfferPrice", oldPrice) || !Get(old, "PlayerPhotoPaths", oldPaths) ||
            !Get(old, "Photos", oldPictures))
            return fail("The sales data is not readable");
        if (Str(sid).rfind(L"AutomotiveMeet", 0) == 0)
            return fail("This vehicle is offered at a car meet");
        if (Negotiating(w))
            return fail("A customer is negotiating right now");
        slot = AdSpace(w, old);
        if (!slot || !Alive(veh)) {
            need = SALE_AREA;
            r.err = "The sales space is not loaded right now. Go closer to it";
            return r;
        }
    } else
        slot = veh ? SalesSpace(w, veh) : nullptr;
    if (!slot) {
        need = SALE_PARKING;
        r.err = "It is not on a sales space (front parking or showroom)";
        return r;
    }
    // Photos of the vehicle; the first one becomes the main picture
    std::vector<std::wstring> paths;
    std::vector<Obj> pictures;
    std::set<uint64_t> views;
    bool studio = false;
    FArray all{};
    if (!Get(eco, "PhotoInfos", all))
        return fail("The sales data is not readable");
    for (int i = 0; !edit && all.data && i < all.num; i++) {  // an existing ad keeps its photos
        Obj p = ((Obj*)all.data)[i], tex = nullptr;
        FString car{}, file{};
        FArray tags{};
        bool st = false;
        if (!Alive(p) || !Get(p, "CarIndex", car) || Str(car) != id || !Get(p, "FilePath", file) ||
            !Get(p, "Texture", tex) || !Get(p, "CapturedTags", tags))
            continue;
        std::wstring path = PhotoPath(w, Str(file));
        if (path.empty())
            return fail("The sales data is not readable");
        paths.push_back(path);
        pictures.push_back(tex);
        GetBool(p, "MadeByPhotoStudio", st);
        studio |= st;
        for (int k = 0; tags.data && k < tags.num; k++)
            views.insert(((uint64_t*)tags.data)[k]);
    }
    if (!edit && paths.empty()) {
        need = SALE_PHOTOS;
        r.err = "It has no photos";
        return r;
    }
    // What the game offers for this vehicle and reputation level
    Call sp(deal, "Is Vehicle Special");
    sp.in("NewParam1", info).in("CheckOnlyVisuals", false).run();
    bool special = sp.outBool("NewParam"), dealer = false;
    if (!sp.ok)
        return fail(sp.err);
    GetBool(info, "IsSpecialVehicle", dealer);
    Call lv(eco, "GetReputationLevel");
    lv.run();
    int level = lv.out<int32_t>("ReputationLevel");
    if (!lv.ok)
        return fail(lv.err);
    bool guarantee = false;
    if (o.warranty && !dealer && g_track.warranty.alive()) {
        Call h(g_track.warranty.o, "HasEnoughLevel");
        h.run();
        guarantee = h.outBool("Unlock");
    }
    bool leasing = o.leasing && level >= 12, online = o.online && level >= 10, fixed = special || o.fixed;
    // The price range depends on the photos in the ad and on the warranty, so the game has to know them first
    int32_t oldViews = 0;
    bool oldStudio = false, oldWarranty = false;
    if (!Get(info, "CapturedPointsInOffer", oldViews) || !GetBool(info, "PhotoMadeByPhotoStudio", oldStudio) ||
        !GetBool(info, "IsOnWarranty", oldWarranty))
        return fail("The sales data is not readable");
    if (!edit) {
        Set(info, "CapturedPointsInOffer", (int32_t)views.size());
        SetBool(info, "PhotoMadeByPhotoStudio", studio);
    }
    SetBool(info, "IsOnWarranty", guarantee);
    auto undo = [&](const std::string& e) {
        Set(info, "CapturedPointsInOffer", oldViews);
        SetBool(info, "PhotoMadeByPhotoStudio", oldStudio);
        SetBool(info, "IsOnWarranty", oldWarranty);
        return fail(e);
    };
    double value = VehicleValue(info);
    if (value < 1)
        return undo("The game reports no value for this vehicle");
    if (special)
        price = edit ? oldPrice : std::round(1.4 * value);  // the price the game sets for new vehicles
    else if (o.range == PRICE_KEEP) {
        if (!edit)
            return undo("A new ad needs a price");
        price = oldPrice;
    } else if (o.range == PRICE_OWN) {
        price = std::floor(o.own);
        if (price < 1 || price > 999999999)
            return undo("Enter a price first");
    } else {
        std::string err;
        auto interest = [&](double p) {
            if (fixed)
                return std::min(1.0, std::max(0.0, (1.3 - p / value) / 0.5));
            Call c(info, "OfferCompetitiveness");
            c.in("OfferPrice", p).run();
            double v = c.out<double>("FinalValue");
            if (!c.ok)
                err = c.err;
            return v;
        };
        double goal = RANGE_MIN[std::min(std::max(o.range, 0), RANGES - 1)] + 1e-6;
        int64_t lo = 1, hi = (int64_t)(value * 3) + 1;
        if (interest(1) < goal || !err.empty())
            return undo(err.empty() ? "This price range cannot be reached" : err);
        while (hi - lo > 1) {
            int64_t mid = (lo + hi) / 2;
            (interest((double)mid) >= goal ? lo : hi) = mid;
        }
        if (!err.empty())
            return undo(err);
        price = (double)lo;
    }
    std::vector<FString> list;
    for (auto& p : paths)
        list.push_back({p.c_str(), (int)p.size() + 1, (int)p.size() + 1});
    Call c(w.gameMode, "CreatePlayerVehicleOffer");
    if (edit && c.ok && !Announce(w.gameMode, "OnPlayerOfferEdited", old))
        return undo("The sales data is not readable");  // ends talks about the old ad
    c.in("VehicleInfoObject", info)
        .in("Price", price)
        .in("PlayerPhotos", edit ? oldPaths : FArray{(uint8_t*)list.data(), (int)list.size(), (int)list.size()})
        .in("Textures",
            edit ? oldPictures : FArray{(uint8_t*)pictures.data(), (int)pictures.size(), (int)pictures.size()})
        .in("ParkingSlot", slot)
        .in("Negotiable", !fixed)
        .in("AllowLeasing", leasing)
        .in("CanSellOnline", online)
        .in("IsOnWarranty", guarantee)
        .run();
    Obj ad = nullptr;
    if (!c.ok)
        return undo(c.err);
    if (!Get(info, "VehicleOffer", ad) || !Alive(ad) || ad == old)
        return undo("The game did not create the ad");
    if (special)
        SetBool(info, "IsSetAsNewVehicle", true);
    Log("  %s: %.0f (value %.0f), %d photos with %d views, new %d fixed %d leasing %d online %d warranty %d, level %d",
        edit ? "ad changed" : "for sale", price, value, edit ? oldPaths.num : (int)paths.size(), (int)views.size(),
        special, fixed, leasing, online, guarantee, level);
    r.kind = Result::DONE;
    return r;
}

// Takes a vehicle off sale with the function the game itself uses when a dealer licence expires. It informs the
// customers, moves a vehicle from the showroom to a free outside space and removes the sign.
static Result TakeOffSale(const std::wstring& id, SaleNeed& need) {
    Result r;
    World w;
    Info inf{};
    r.kind = Result::FAILED;
    need = SALE_OK;
    if (!FindWorld(w, r.err))
        return r;
    if (!FindInfo(w, id, inf)) {
        r.err = "Vehicle no longer exists";
        return r;
    }
    r.lock = LockReason(inf);
    if (r.lock == L_FREE) {
        r.err = "This vehicle is not for sale";
        return r;
    }
    if (r.lock != L_FOR_SALE) {
        r.kind = Result::LOCKED;
        return r;
    }
    auto fail = [&](const std::string& e) {
        r.err = e;
        Log("  sale: %s", e.c_str());
        return r;
    };
    g_track.ensure();
    Obj info = inf.obj, veh = nullptr, ad = nullptr, deal = g_track.dealership.alive() ? g_track.dealership.o : nullptr;
    bool owned = false;
    FString sid{};
    if (!deal || !GetBool(info, "PlayerOwned", owned) || !Get(info, "Vehicle", veh) || !Get(info, "VehicleOffer", ad) ||
        !Alive(ad) || !Get(ad, "ParkingSlotID", sid))
        return fail("The sales data is not readable");
    if (!owned) {
        r.kind = Result::LOCKED;
        r.lock = L_NOT_OWNED;
        return r;
    }
    if (Str(sid).rfind(L"AutomotiveMeet", 0) == 0)
        return fail("This vehicle is offered at a car meet");
    if (Negotiating(w))
        return fail("A customer is negotiating right now");
    Obj slot = AdSpace(w, ad);
    if (!slot || !Alive(veh)) {
        need = SALE_AREA;
        r.err = "The sales space is not loaded right now. Go closer to it";
        return r;
    }
    if (IsAName(slot, "BP_ParkingSlot_Indoor_C")) {
        bool room = false;
        for (auto& x : FindSlots(w))
            room |= x.type == ZONE_FRONT && !x.taken && SlotClear(x.obj);
        if (!room)
            return fail("A vehicle from the showroom needs a free space on the front parking");
    }
    Call c(deal, "ExpireLicensedOffer");
    c.in("VehicleOffer", ad).run();
    if (!c.ok)
        return fail(c.err);
    Obj now = nullptr;
    if (!Get(info, "VehicleOffer", now) || now)
        return fail("The game did not remove the ad");
    SetBool(info, "IsOnWarranty", false);
    Log("  taken off sale");
    r.kind = Result::DONE;
    return r;
}

// Looks for the first waiting vehicle that can be put up for sale now: it stands on a sales space or fits on a free
// one. Changes nothing.
// Loaded: the front parking is; posted: already for sale
struct QueueOut {
    bool checked = false, loaded = false;
    std::wstring next;
    std::vector<std::wstring> posted;
};

static void NextForSale(const World& w, const std::vector<std::pair<std::wstring, bool>>& ids,
                        QueueOut& out) {  // id, may be chosen now
    g_track.ensure();
    std::vector<Info> infos;
    if (!FindInfos(w, infos))
        return;
    std::map<std::wstring, Info> known;
    for (auto& i : infos)
        known[CarId(i.obj)] = i;
    bool light = false, heavy = false;
    double z = 0;
    Obj pawn = PlayerPawn(w);
    for (auto& s : FindSlots(w)) {
        if (s.type != ZONE_FRONT || (s.taken && out.loaded) || !GroundBelow(w, s.pos, 100, 250, z))
            continue;
        out.loaded = true;
        if (!s.taken && SlotClear(s.obj)) {
            light = true;
            heavy |= s.heavy;
        }
    }
    out.checked = true;
    for (auto& [id, may] : ids) {
        auto f = known.find(id);
        if (f == known.end())
            continue;
        Lock lock = LockReason(f->second);
        if (lock == L_FOR_SALE)
            out.posted.push_back(id);
        if (!may || lock != L_FREE || !out.next.empty())
            continue;
        Obj veh = nullptr;
        if (!f->second.garage)
            Get(f->second.obj, "Vehicle", veh);
        if (veh && veh == pawn)
            continue;
        if (veh && SalesSpace(w, veh)) {
            out.next = id;
            continue;
        }
        if (!(PresetBool(f->second.obj, "IsHeavyWeightVehicle") ? heavy : light))
            continue;
        if (f->second.garage) {
            Call l(w.gameMode, "IsVehicleLimitReached");
            l.run();
            if (!l.ok || l.outBool("Result"))
                continue;
        }
        out.next = id;
    }
}

// ------------------------------------------------------------------ The same apps on the tablet and the office
// computer Both can show additional apps, which the game itself uses for its DLC. For the apps that one of them lacks,
// the mod hands it such an entry; the game then creates the icon and opens the app itself. The game builds the icons
// anew each time a device is opened, so the mod looks at what is there instead of remembering what it did. Then it puts
// the icons of both devices into the same order. Map, camera and emergency refuel are actions of the player rather than
// apps, so they stay on the tablet.
static const struct {
    const wchar_t *path, *name, *title, *plain;
    wchar_t icon;
    float color[4];
    const wchar_t *image, *imageName;
} EXTRA_APPS[] = {{L"/Game/CarDealerSim/UI/InGame/CarShop/WBP_CarShopApplicationWidget",
                   L"WBP_CarShopApplicationWidget_C",
                   L"TOOLTIP_CARSHOP",
                   L"Car Shop",
                   0xF1B9,
                   {0.1384f, 0.2831f, 0.0343f, 1},
                   nullptr,
                   nullptr},
                  {L"/Game/CarDealerSim/UI/InGame/UpgradeApp/WBP_UpgradeApplicationWidget",
                   L"WBP_UpgradeApplicationWidget_C",
                   L"UPGRADES_TITLE",
                   L"Upgrades",
                   0xF35B,
                   {0.0168f, 0.0319f, 0.3231f, 1},
                   nullptr,
                   nullptr},
                  {L"/Game/CarDealerSim/UI/InGame/AutomationApp/WBP_AutomationApp",
                   L"WBP_AutomationApp_C",
                   L"AUTOMATIONAPP_UI_TITLE",
                   L"Automation",
                   0,
                   {0.0448f, 0.0448f, 0.0448f, 1},
                   L"/Game/CarDealerSim/Mechanics/Workers/UI/Textures/DIAL_Automation_icn",
                   L"DIAL_Automation_icn"}};

enum { APP_CARS, APP_UPGRADES, APP_AUTOMATION };

struct FText {
    uint64_t v[2];
};

static FString Wide(const wchar_t* s) {
    int n = (int)wcslen(s) + 1;
    return {s, n, n};
}

// The same order on both devices, row by row: the names of the icons on the tablet and the computer, or one of
// EXTRA_APPS. Icons that only one device has come last in their row, so that they do not shift the others.
static const struct {
    int row;
    const char *tablet, *computer;
    int tabletApp, computerApp;
} APP_ORDER[] = {{0, "Icon_Mails", "Icon_Mail", -1, -1},
                 {0, nullptr, "Icon_CarShop", APP_CARS, -1},
                 {0, nullptr, "Icon_Upgrades", APP_UPGRADES, -1},
                 {0, "Icon_Bank", "Icon_Bank", -1, -1},
                 {0, "Icon_OnlineShop", "Icon_ShopOnline", -1, -1},
                 {0, "Icon_Autofleet", "Icon_Autofleet", -1, -1},
                 {0, "Icon_JunkApp", "Icon_JunkApp", -1, -1},
                 {0, "Icon_MissionLog", "Icon_MissionLog", -1, -1},
                 {0, "Icon_Automation", nullptr, -1, APP_AUTOMATION},
                 {0, "Icon_Camera", nullptr, -1, -1},
                 {0, "Icon_Map", nullptr, -1, -1},
                 {1, "Icon_Wholesale", "Icon_Wholesale", -1, -1},
                 {1, "Icon_Workers", "Icon_Workers", -1, -1},
                 {1, "Icon_ResetCars", "Icon_ListOfCars", -1, -1},
                 {1, "Icon_Tutorials", "Icon_Tutorials", -1, -1},
                 {1, "Icon_CarStatistics", "Icon_CarStatistics", -1, -1},
                 {1, "Icon_ShoppingList", "Icon_ShoppingList", -1, -1},
                 {1, "Icon_Dealership", "Icon_Dealership", -1, -1},
                 {1, "Icon_Marketing", "Icon_Marketing", -1, -1},
                 {1, "Icon_Refuel", nullptr, -1, -1},
                 {1, nullptr, "Icon_Brand", -1, -1}};

static Obj FindApp(Obj icons, const wchar_t* cls) {  // the icon of an additional app
    MapView m(FindProp(ClassOf(icons), "DlcApplications"), icons);
    if (!m.ok || PropSize(m.valProp) != 40)
        return nullptr;
    for (auto& i : m.items)
        if (NameStr(*(FName*)(i.second + 16)) == A(cls))
            return *(Obj*)i.first;
    return nullptr;
}

static bool Children(Obj box, std::vector<Obj>& r) {
    Obj p = FindProp(ClassOf(box), "Slots");
    if (!p || PropSize(p) != 16)
        return false;
    FArray& a = *(FArray*)(box + PropOff(p));
    r.clear();
    if (a.num < 0 || a.num > 64)
        return false;
    for (int i = 0; i < a.num; i++) {
        Obj slot = ((Obj*)a.data)[i], c = nullptr;
        if (!Alive(slot) || !Get(slot, "Content", c) || !Alive(c))
            return false;
        r.push_back(c);
    }
    return true;
}

// Returns false if the icons had to be moved or are not known; the caller limits how often that is tried.
static bool SortApps(Obj icons, bool computer) {
    Obj box[2] = {};
    std::vector<Obj> now[2], want[2], last[2];  // upper and lower row
    if (!Get(icons, "HorizontalBox_1", box[0]) || !Get(icons, "HorizontalBox", box[1]) || !Alive(box[0]) ||
        !Alive(box[1]) || !Children(box[0], now[0]) || !Children(box[1], now[1])) {
        Log("apps: icons of the %s not readable, order unchanged", computer ? "computer" : "tablet");
        return false;
    }
    auto shown = [&](Obj o) {
        return std::count(now[0].begin(), now[0].end(), o) || std::count(now[1].begin(), now[1].end(), o);
    };
    auto placed = [&](Obj o) {
        for (auto* l : {&want[0], &want[1], &last[0], &last[1]})
            if (std::count(l->begin(), l->end(), o))
                return true;
        return false;
    };
    for (auto& a : APP_ORDER) {
        const char* name = computer ? a.computer : a.tablet;
        int extra = computer ? a.computerApp : a.tabletApp;
        Obj o = nullptr;
        if (name) {
            if (!Get(icons, name, o))
                for (auto& row : now)
                    for (Obj i : row)
                        if (NameStr(NameOf(i)) == name)
                            o = i;  // not every icon is a variable of the widget
        } else if (extra >= 0)
            o = FindApp(icons, EXTRA_APPS[extra].name);
        bool both = (a.tablet || a.tabletApp >= 0) && (a.computer || a.computerApp >= 0);
        if (o && shown(o) && !placed(o))
            (both ? want : last)[a.row].push_back(o);
    }
    if (want[0].size() + want[1].size() < 6) {
        Log("apps: icons of the %s unknown, order unchanged", computer ? "computer" : "tablet");
        return false;
    }
    for (int r = 0; r < 2; r++)
        for (Obj o : now[r])
            if (!placed(o))
                want[r].push_back(o);  // apps of other DLCs stay in their row
    for (int r = 0; r < 2; r++)
        want[r].insert(want[r].end(), last[r].begin(), last[r].end());
    if (want[0] == now[0] && want[1] == now[1])
        return true;
    for (int r = 0; r < 2; r++)
        if (!Call(box[r], "AddChild").ok)
            return false;

    struct Icon {
        Obj o;
        bool enabled = true, focus = false;
        uint8_t news = 1;
    };

    std::vector<Icon> all;  // adding an icon again resets these
    for (int r = 0; r < 2; r++)
        for (Obj o : want[r]) {
            Icon i;
            i.o = o;
            Obj button = nullptr, box2 = nullptr;
            if (Get(o, "WidgetButton", button) && Alive(button)) {
                Call c(button, "GetIsEnabled");
                c.run();
                if (c.ok)
                    i.enabled = c.outBool("ReturnValue");
            }
            if (Get(o, "NewsBox", box2) && Alive(box2)) {
                Call c(box2, "GetVisibility");
                c.run();
                if (c.ok)
                    i.news = c.out<uint8_t>("ReturnValue");
            }
            Call f(o, "HasAnyUserFocus");
            if (f.ok) {
                f.run();
                i.focus = f.ok && f.outBool("ReturnValue");
            }
            all.push_back(i);
        }
    for (auto& i : all)
        Call(i.o, "RemoveFromParent").run();
    for (int r = 0; r < 2; r++)
        for (Obj o : want[r]) {
            Call c(box[r], "AddChild");
            c.in("Content", o).run();
            if (!c.ok)
                Log("apps: %s", c.err.c_str());
        }
    for (auto& i : all) {
        Obj box2 = nullptr;
        if (!i.enabled)
            Call(i.o, "SetInteractable").in("IsEnabled", false).run();
        if (Get(i.o, "NewsBox", box2) && Alive(box2))
            Call(box2, "SetVisibility").in("InVisibility", i.news).run();
        if (i.focus)
            Call(i.o, "SetFocus").run();
    }
    Log("apps: icons of the %s sorted", computer ? "computer" : "tablet");
    return false;
}

static void AddApp(const World& w, Obj icons, int k) {
    auto& a = EXTRA_APPS[k];
    auto fail = [&](const std::string& e) { Log("apps: %ls not added: %s", a.plain, e.c_str()); };
    FName path{}, name{}, table{};
    if (!MakeName(w, A(a.path), path) || !MakeName(w, A(a.name), name) ||
        !MakeName(w, "/Game/CarDealerSim/Core/LOCKIT_KEYS.LOCKIT_KEYS", table))
        return fail("names");
    MapView have(FindProp(ClassOf(icons), "DlcApplications"), icons);
    if (!have.ok || PropSize(have.valProp) != 40)
        return fail("app list not readable");
    Obj cls = FindClass("DLCComputerApplicationSupportDataAsset");
    if (!cls || !w.gameplay || !w.textLib)
        return fail("class not found");
    Call mk(w.gameplay, "SpawnObject");
    mk.in("ObjectClass", cls).in("Outer", icons).run();
    Obj d = mk.out<Obj>("ReturnValue");
    if (!mk.ok || !Alive(d))
        return fail(mk.err);
    // Texts are moved over as they are; the reference the game counted for the result now belongs to the entry.
    wchar_t sign[2] = {a.icon, 0};
    Call ic(w.textLib, "Conv_StringToText");
    ic.in("InString", FString{sign, a.icon ? 2 : 1, 2}).run();
    FText icon = ic.out<FText>("ReturnValue");
    if (!ic.ok)
        return fail(ic.err);
    Call ti(w.textLib, "TextFromStringTable");
    ti.in("TableId", table).in("Key", Wide(a.title)).run();
    FText title = ti.out<FText>("ReturnValue");
    if (!ti.ok) {
        Call p(w.textLib, "Conv_StringToText");
        p.in("InString", Wide(a.plain)).run();
        title = p.out<FText>("ReturnValue");
        if (!p.ok)
            return fail(p.err);
    }

    struct SoftClass {
        int32_t weak[2];
        FName path, name;
        FString sub;
    } app{{-1, 0}, path, name, {}};

    if (a.image) {
        FName ip{}, in_{};
        if (!MakeName(w, A(a.image), ip) || !MakeName(w, A(a.imageName), in_) ||
            !Set(d, "IconTexture", SoftClass{{-1, 0}, ip, in_, {}}))
            return fail("icon");
    }

    struct Color {
        float v[4];
    } color;

    memcpy(&color, a.color, sizeof(color));
    if (!Set(d, "ApplicationWidget", app) || !Set(d, "IconText", icon) || !Set(d, "ApplicationName", title) ||
        !Set(d, "BackgroundColor", color) || !Set(d, "IconSize", 62.0f) || !SetBool(d, "bDisplayOnTablet", true) ||
        !SetBool(d, "bDisplayOnComputer", true))
        return fail("entry has a different layout");
    Call add(icons, "AddDlcAppIcon");
    add.in("DLCApplication", d).run();
    if (!add.ok)
        return fail(add.err);
    Log("apps: %ls added", a.plain);
}

// One open device. tries: how often in a row something was missing or in the wrong place, so that a game version in
// which this does not work is left alone.
struct Device {
    Obj widget = nullptr;
    int tries = 0;
};

static void DeviceTick(const World& w, Device& d, Obj widget, const char* iconsName, bool computer,
                       const std::vector<int>& apps) {
    Obj icons = nullptr;
    if (!widget || !Alive(widget)) {
        d = {};
        return;
    }
    if (d.widget != widget)
        d = {widget, 0};
    if (d.tries >= 8 || !Get(widget, iconsName, icons) || !Alive(icons))
        return;
    bool complete = true;
    for (int k : apps)
        if (!FindApp(icons, EXTRA_APPS[k].name)) {
            complete = false;
            AddApp(w, icons, k);
        }
    if (!SortApps(icons, computer))
        complete = false;
    if (complete)
        d.tries = 0;
    else
        d.tries++;
}

// Called ten times per second, so that the icons are there practically as soon as a device opens.
static void AppsTick() {
    static Device tablet;
    static std::map<Obj, Device> computers;
    World w;
    std::string err;
    if (!FindWorld(w, err))
        return;
    Obj pawn = PlayerPawn(w), tab = nullptr;
    if (pawn)
        Get(pawn, "TabletWidget", tab);
    DeviceTick(w, tablet, tab, "WBP_TabletIcons", false, {APP_CARS, APP_UPGRADES});
    bool robots = false;
    if (g_track.economy.alive())
        GetBool(g_track.economy.o, "HasAutomationRobtics", robots);
    std::vector<int> apps;
    if (robots)
        apps.push_back(APP_AUTOMATION);  // the tablet shows it only then, too
    for (auto& k : g_track.computers)
        if (k.alive()) {
            Obj desk = nullptr;
            Get(k.o, "WidgetInstance", desk);
            DeviceTick(w, computers[k.o], desk, "WBP_TaskbarWidget", true, apps);
        }
}

// ------------------------------------------------------------------ Selling without the player
// Customers bargain by fixed rules: they never pay more than the asking price minus a small hidden tolerance. An offer
// below that limit moves them towards it, by a quarter of the difference on average (5 to 55 %); a higher offer does
// not move them at all. In the last round they also accept anything less than 100 above their own offer. With three
// offers they end at about 87 to 93 % of the asking price. BEST_PRICE stays within these rules, AD_PRICE does not.
struct Sale {
    std::wstring id, name;
    double price = 0, value = 0;
    bool online = false, sold = false;
};

enum { BEST_PRICE, FIRST_OFFER, BY_PLAYER, AD_PRICE };  // who negotiates, and how

// Minimum: percent of the vehicle value
struct SellIn {
    bool onsite = false, online = false;
    int haggling = BEST_PRICE, minimum = 100;
    std::set<std::wstring> locked;
};

static void Haggle(double asked, double tolerance, double last, double& npc, int attempts, bool falling,
                   const std::function<bool(int32_t, bool, double&)>& place) {
    for (; attempts > 0; attempts--) {
        double limit = asked * (1 - tolerance);
        if (falling)
            limit =
                std::min(limit, last * (1 - tolerance / 3));  // on site every offer has to be below the previous one
        double offer = std::ceil(limit) - 1;
        if (attempts == 1 && offer - npc < 200)
            offer = std::floor(npc) + 99;  // a sure step instead of a small random one
        offer = std::min(std::max(offer, std::floor(npc) + 2),
                         std::floor(asked));  // above the customer's offer, but never above the ad
        if (offer <= npc || offer > 2e9 || !place((int32_t)offer, attempts == 1, npc))
            return;
        last = offer;
    }
}

static bool MenuOpen(Obj pc) {
    Obj hud = nullptr;
    FArray list{};
    return !pc || !Get(pc, "MyHUD", hud) || !Alive(hud) || !Get(hud, "LayeredWidgets", list) || list.num > 0;
}

static bool MaySell(Obj info, Obj pawn, const SellIn& in, std::wstring& id) {
    Obj veh = nullptr;
    bool own = false;
    if (!Alive(info) || !GetBool(info, "PlayerOwned", own) || !own || !Get(info, "Vehicle", veh) ||
        (veh && veh == pawn))
        return false;
    id = CarId(info);
    return !id.empty() && !in.locked.count(id);
}

static void SaleDone(const World& w, Sale& s, std::vector<Sale>& out) {
    Info left{};
    s.sold = s.sold && !FindInfo(w, s.id, left);
    Log("%s customer: %s for %.0f, %.0f %% of the value", s.online ? "online" : "on-site",
        s.sold ? "sold" : "turned down", s.price, s.value > 0 ? 100 * s.price / s.value : 0);
    out.push_back(s);
}

// Customers waiting next to a vehicle, one per check. The negotiation window opens and closes within the same frame.
static bool SellOnSite(const World& w, Obj pc, Obj pawn, const SellIn& in, std::vector<Sale>& out) {
    static Obj failed;
    static ULONGLONG retry;
    Obj cs = nullptr;  // a customer who could not be served is left alone for a minute
    if (!Get(w.gameMode, "CustomerSystem", cs) || !Alive(cs))
        return false;
    for (const char* list : {"CurrentClients", "OtherClients"}) {
        FArray a{};
        if (!Get(cs, list, a) || !a.data)
            continue;
        for (int i = 0; i < a.num && i < 500; i++) {
            Obj c = ((Obj*)a.data)[i], ad = nullptr, info = nullptr, comp = nullptr, wd = nullptr;
            uint8_t type = 255, type2 = 255;
            bool waiting = false, can = false, busy = true;
            if (!Alive(c) || (failed == c && GetTickCount64() < retry) || !IsAName(c, "BP_ClientBase_C") ||
                !GetBool(c, "isWaitignForNegotiation", waiting) || !waiting || !GetBool(c, "CanInteract", can) ||
                !can || !GetBool(c, "IsInNegotiation", busy) || busy || !Get(c, "VehicleSaleType", type) || type != 0 ||
                !Get(c, "SelectedOffer", ad) || !Alive(ad) || !Get(ad, "VehicleInfoObject", info) ||
                !Get(c, "BP_NegatiationComp", comp) || !Alive(comp) || !Get(comp, "VehicleSaleType", type2) ||
                type2 != 0)
                continue;  // 0: buys; leasing, trades and services are left to the player
            bool open = true;
            if (in.haggling == BY_PLAYER && (!GetBool(ad, "Negotiable", open) || open))
                continue;  // a talk cannot be left again, so only ads with a fixed price
            Sale s;
            if (!MaySell(info, pawn, in, s.id))
                continue;
            s.name = CarName(w, info, s.id);
            s.value = VehicleValue(info);
            Call v(pc, "GetViewTarget");
            v.run();
            Obj view = v.out<Obj>("ReturnValue");
            failed = c;
            retry = GetTickCount64() + 60000;
            Call(c, "SetIsWaiting").in("Set", false).run();
            Obj hud = nullptr, none = nullptr;
            Get(pc, "MyHUD", hud);  // without the HUD the window does not take over the input; otherwise the game would
                                    // forget all pressed keys
            Set(pc, "MyHUD", none);
            Call(c, "Interact").run();
            Set(pc, "MyHUD", hud);
            double asked = 0, tol = 0, last = 0, npc = 0;
            int32_t att = 0;
            open =
                GetBool(c, "IsInNegotiation", busy) && busy && Get(comp, "NegotiationsSellWidgetNEW", wd) && Alive(wd);
            if (!open || !Get(comp, "StartingValue", asked) || !Get(comp, "TolerancePrice", tol) ||
                !Get(comp, "LastPlayerOffer", last) || !Get(comp, "NpcOffer", npc) ||
                !Get(comp, "PlayerAttempts", att)) {
                Log("on-site customer: negotiation not readable");
                if (open)
                    Call(comp, "ButtonRejectNew").run();
                return true;
            }
            double first = npc;
            if (in.haggling == BEST_PRICE && att <= 5)
                Haggle(asked, tol, last, npc, att, true, [&](int32_t offer, bool, double& now) {
                    Call p(comp, "PlacePriceOfferSell");
                    p.in("Offer", offer).run();
                    return p.ok && Get(comp, "NpcOffer", now);
                });
            if (in.haggling == AD_PRICE && asked > npc && Set(comp, "NpcOffer", std::floor(asked)))
                npc = std::floor(asked);
            s.price = npc;
            s.sold = npc >= 1 && npc >= s.value * in.minimum / 100 - 0.5;
            Log("on-site customer: asked %.0f, first offer %.0f, now %.0f", asked, first, npc);
            bool quiet = !MenuOpen(pc) && Set(comp, "NegotiationsSellWidgetNEW",
                                              none);  // the window is closed here instead of by the game
            Call(comp, s.sold ? "ButtonAcceptNew" : "ButtonRejectNew").run();
            if (quiet && Alive(wd)) {
                Obj hints = nullptr;
                if (Get(wd, "HintsToHideWidget", hints) && Alive(hints))
                    Call(hints, "SetVisibility").in("InVisibility", (uint8_t)3).run();
                Call(wd, "RemoveFromParent").run();
            }
            Call v2(pc, "GetViewTarget");
            v2.run();  // the game always returns to the walking player
            if (view && Alive(view) && v2.out<Obj>("ReturnValue") != view)
                Call(pc, "SetViewTargetWithBlend").in("NewViewTarget", view).run();
            SaleDone(w, s, out);
            failed = nullptr;
            return true;
        }
    }
    return false;
}

static bool SellOnline(const World& w, Obj pawn, const SellIn& in, std::vector<Sale>& out) {
    Obj on = nullptr;
    double fee = 0;
    if (!Get(w.gameMode, "BPC_OnlineNegotiations", on) || !Alive(on))
        return false;
    Get(on, "UsedCarsServiceFeePercent", fee);
    static std::set<std::wstring> failed;  // not readable: left to the player
    auto rows = [&] { return Rows(FindProp(ClassOf(on), "OnlineSellingNegotiations"), on); };
    Rows r = rows();
    for (int i = 0; i < r.num; i++) {
        uint8_t *status = r.field<uint8_t>(i, "OnlineNegotiationStatus"), *type = r.field<uint8_t>(i, "SaleType");
        FString *car = r.field<FString>(i, "CarID"), *neg = r.field<FString>(i, "NegotiationID");
        if (!status || !type || !car || !neg || *status != 0 || *type != 0)
            continue;  // it is our turn, and the customer wants to buy
        Info inf{};
        Obj ad = nullptr;
        Sale s;
        s.online = true;
        std::wstring key = Str(*neg);
        if (key.empty() || failed.count(key) || !FindInfo(w, Str(*car), inf) || inf.garage ||
            !Get(inf.obj, "VehicleOffer", ad) || !Alive(ad) || !MaySell(inf.obj, pawn, in, s.id))
            continue;
        s.name = CarName(w, inf.obj, s.id);
        s.value = VehicleValue(inf.obj);
        auto find = [&](Rows& q) {
            q = rows();
            for (int k = 0; k < q.num; k++)
                if (FString* n = q.field<FString>(k, "NegotiationID"); n && Str(*n) == key)
                    return k;
            return -1;
        };
        double *client = r.field<double>(i, "ClientLastOfferPrice"), *asked = r.field<double>(i, "InitialPrice"),
               *tol = r.field<double>(i, "TolerancePrice");
        int32_t *used = r.field<int32_t>(i, "NegotiationAttemptCount"),
                *most = r.field<int32_t>(i, "MaxNegotiationAttempts");
        if (!client || !asked || !tol || !used || !most) {
            failed.insert(key);
            Log("online customer: negotiation not readable, left to the player");
            return true;
        }
        if (in.haggling == BY_PLAYER && *client < *asked - 0.5)
            continue;  // wants to negotiate
        double npc = *client, first = npc, want = *asked;
        if (in.haggling == AD_PRICE && want > npc)
            *client = npc = std::floor(want);
        int left = std::max(0, *most - *used);
        if (in.haggling == BEST_PRICE && left && left <= 5)
            Haggle(want, *tol, want, npc, left, false, [&](int32_t offer, bool end, double& now) {
                Call p(on, end ? "HandleBuyerLastResponseToOffer" : "HandleBuyerResponseToOffer");
                p.in("PlayerOffer", (double)offer)
                    .in("NegotationID", FString{key.c_str(), (int)key.size() + 1, (int)key.size() + 1})
                    .run();
                Rows q = rows();
                int k = p.ok ? find(q) : -1;
                double* v = k < 0 ? nullptr : q.field<double>(k, "ClientLastOfferPrice");
                if (v)
                    now = *v;
                return v != nullptr;
            });
        Rows q = rows();
        int k = find(q);
        if (k < 0)
            return true;
        s.price = npc * (1 - fee);
        s.sold = npc >= 1 && s.price >= s.value * in.minimum / 100 - 0.5;  // what is left after the fee of the website
        Log("online customer: asked %.0f, first offer %.0f, now %.0f, fee %.1f %%", want, first, npc, 100 * fee);
        Call c(on, s.sold ? "AcceptOnlineNegotiation" : "RejectOnlineNegotiation");
        Obj p = c.param("NegotiationData");
        if (!p || PropSize(p) != q.size) {
            failed.insert(key);
            Log("online customer: %s", c.ok ? "unknown data layout" : c.err.c_str());
            return true;
        }
        memcpy(c.mem() + PropOff(p), q.data + (size_t)k * q.size, q.size);
        c.in("VehicleOffer", ad).run();
        if (!c.ok) {
            failed.insert(key);
            Log("online customer: %s", c.err.c_str());
            return true;
        }
        if (g_track.economy.alive())
            Call(g_track.economy.o, "UpdateOnlineNegotiationUnreadCount").run();
        SaleDone(w, s, out);
        if (!s.sold) {
            Rows z = rows();
            if (find(z) >= 0)
                failed.insert(key);
        }
        return true;
    }
    return false;
}

static void SellTick(const World& w, const SellIn& in, std::vector<Sale>& out) {
    Obj pawn = PlayerPawn(w), pc = nullptr;
    if (!pawn || !Get(pawn, "Controller", pc) || !Alive(pc) || MenuOpen(pc))
        return;  // not while the player uses a menu, the tablet or the computer
    if (in.onsite && SellOnSite(w, pc, pawn, in, out))
        return;
    if (in.online)
        SellOnline(w, pawn, in, out);
}

// ------------------------------------------------------------------ Showroom
// Fills free spaces of the showroom with vehicles that are for sale outside, with the function behind the game's own
// dialog at the turntables. A vehicle that a customer waits for or negotiates about, also online, stays where it is.
// One that a customer is only on his way to is taken last; the game lets him look for another vehicle then.
enum { SHOW_VALUE, SHOW_CHEAP, SHOW_PRICE, SHOW_CONDITION, SHOW_YEAR, SHOW_KM, SHOW_ORDERS };

// Model and color are preferred, not required
struct ShowIn {
    bool on = false;
    int order = SHOW_VALUE, color = -1;
    std::wstring model;
    std::set<std::wstring> locked;
};

static Obj Library(const char* name) {
    static std::map<std::string, Weak> cache;
    auto& c = cache[name];
    if (c.alive())
        return c.o;
    for (int i = 0, n = NumObjs(); i < n; i++) {
        uint8_t* it = ItemAt(i);
        if (ItemAlive(it) && NameIs(NameOf(*(Obj*)it), name)) {
            c.set(*(Obj*)it);
            return c.o;
        }
    }
    return nullptr;
}

static bool BusyAds(const World& w, Obj cs, std::set<Obj>& ads, std::set<Obj>& wanted,
                    std::set<std::wstring>& ids) {  // false if it cannot be read
    for (const char* list : {"CurrentClients", "OtherClients"}) {
        FArray a{};
        if (!Get(cs, list, a) || a.num < 0 || a.num > 500)
            return false;
        for (int i = 0; a.data && i < a.num; i++) {
            Obj c = ((Obj*)a.data)[i], ad = nullptr;
            if (!Alive(c))
                continue;
            bool waits = true, talks = true;
            if (!Get(c, "SelectedOffer", ad) || !GetBool(c, "isWaitignForNegotiation", waits) ||
                !GetBool(c, "IsInNegotiation", talks))
                return false;
            if (ad)
                (waits || talks ? ads : wanted).insert(ad);
        }
    }
    Obj on = nullptr;
    if (!Get(w.gameMode, "BPC_OnlineNegotiations", on) || !Alive(on))
        return false;
    Rows r(FindProp(ClassOf(on), "OnlineSellingNegotiations"), on);
    for (int i = 0; i < r.num; i++) {
        FString* id = r.field<FString>(i, "CarID");
        if (!id)
            return false;
        ids.insert(Str(*id));
    }
    return true;
}

static void ShowroomTick(const World& w, const ShowIn& in, std::wstring& moved) {
    static ULONGLONG next;

    struct Last {
        std::wstring id;
        ULONGLONG at;
    };

    static std::map<std::wstring, ULONGLONG> free;
    static std::map<std::wstring, Last> last;
    ULONGLONG now = GetTickCount64();  // space -> free since, last vehicle
    if (now < next)
        return;
    next = now + 250;
    Obj cs = nullptr, pawn = PlayerPawn(w), pc = nullptr, hud = nullptr;
    FVector me;
    if (!pawn || !Get(pawn, "Controller", pc) || !Alive(pc) || !Location(pawn, me) ||
        !Get(w.gameMode, "CustomerSystem", cs) || !Alive(cs))
        return;
    if (Get(pc, "MyHUD", hud) && Alive(hud))
        for (Obj wd : Objects(hud, "LayeredWidgets"))
            if (Alive(wd) && IsAName(wd, "WBP_ManageExpositionPopup_C"))
                return;  // the player is choosing himself
    MapView m(FindProp(ClassOf(cs), "ParkingSlots"), cs);
    if (!m.ok || PropSize(m.valProp) != 8)
        return;

    struct Car_ {
        Obj slot = nullptr, veh = nullptr, info = nullptr, ad = nullptr;
        std::wstring id;
    };

    std::vector<Obj> room;
    std::vector<Car_> cars;
    for (auto& i : m.items) {
        Obj slot = *(Obj*)i.second;
        if (!Alive(slot))
            continue;
        if (IsAName(slot, "BP_ParkingSlot_Indoor_C")) {
            room.push_back(slot);
            continue;
        }
        if (IsAName(slot, "BP_VehicleService_ParkingSlot_C"))
            continue;
        Car_ c;
        c.slot = slot;
        bool parked = false, own = false, can = false;
        FString here{}, sid{};
        if (!Get(slot, "ParkingSlotVehicle", c.veh) || !Alive(c.veh) || !GetBool(slot, "ProperlyParked", parked) ||
            !parked || !Get(c.veh, "VehicleInfoObject", c.info) || !Alive(c.info) ||
            !GetBool(c.info, "PlayerOwned", own) || !own || !GetBool(c.info, "CanCreateOffer", can) || !can ||
            !PresetBool(c.info, "CanBeSold") || !Get(c.info, "VehicleOffer", c.ad) || !Alive(c.ad) ||
            !Get(slot, "ParkingID", here) || !Get(c.ad, "ParkingSlotID", sid) || Str(here) != Str(sid))
            continue;
        c.id = CarId(c.info);
        if (!c.id.empty())
            cars.push_back(c);
    }
    std::vector<Obj> open;
    std::map<std::wstring, ULONGLONG> still;
    if (cars.empty() || room.empty()) {
        free.clear();
        return;
    }
    for (Obj slot : room) {  // a sold vehicle is deleted at once, but the space refers to it until the engine cleans up
        FString id{};
        Obj on = nullptr;
        FVector p;
        bool hidden = true;
        if (!Get(slot, "ParkingID", id) || !Get(slot, "ParkingSlotVehicle", on) || Alive(on) ||
            !GetBool(slot, "bHidden", hidden) || hidden || !Location(slot, p))
            continue;
        std::wstring key = Str(id);
        if (key.empty() || !SlotClear(slot))
            continue;
        still[key] = free.count(key) ? free[key] : now;
        bool near_ = std::hypot(p.x - me.x, p.y - me.y) < 300 && std::fabs(p.z - me.z) < 400;
        if (now - still[key] < 400 || near_)
            continue;
        auto l = last.find(key);
        if (l != last.end() && now - l->second.at < 60000 &&
            std::any_of(cars.begin(), cars.end(), [&](const Car_& c) { return c.id == l->second.id; }))
            continue;  // the game did not keep it there
        open.push_back(slot);
    }
    free.swap(still);
    if (open.empty())
        return;
    std::set<Obj> ads, wanted;
    std::set<std::wstring> ids;
    if (!BusyAds(w, cs, ads, wanted, ids))
        return;

    struct Best {
        Car_ c;
        int fits;
        double rank;
    };

    std::vector<Best> list;
    for (auto& c : cars) {
        bool robot = true;
        if (ads.count(c.ad) || ids.count(c.id) || in.locked.count(c.id) || g_jobs.count(c.id) ||
            !GetBool(c.veh, "VehicleAutomationIsAutomated", robot) || robot || IsServiceVehicle(c.id, c.veh) ||
            MoveObstacle(c.veh, pawn))
            continue;
        double v = 0;
        int32_t year = 0;
        if (in.order == SHOW_PRICE)
            Get(c.ad, "OfferPrice", v);
        else if (in.order == SHOW_YEAR) {
            Get(c.info, "ProductionYear", year);
            v = year;
        } else if (in.order == SHOW_KM)
            v = -Describe(w, {c.info, false}, nullptr).km;
        else if (in.order == SHOW_CONDITION)
            v = Describe(w, {c.info, false}, nullptr).condition;
        else
            v = VehicleValue(c.info) * (in.order == SHOW_CHEAP ? -1 : 1);
        list.push_back({c,
                        4 * !wanted.count(c.ad) + 2 * (!in.model.empty() && CarName(w, c.info, c.id) == in.model) +
                            (in.color >= 0 && ColorOf(c.info) == in.color),
                        v});
    }
    std::stable_sort(list.begin(), list.end(),
                     [](const Best& a, const Best& b) { return a.fits != b.fits ? a.fits > b.fits : a.rank > b.rank; });
    Obj lib = Library("Default__BLF_Utils_C");
    if (!lib)
        return;
    for (auto& b : list)
        for (Obj slot : open) {  // one vehicle per check
            bool heavy = PresetBool(b.c.info, "IsHeavyWeightVehicle"), ok = false;
            if (!GetBool(slot, heavy ? "AllowHeavyWeightVehicles" : "AllowLightWeightVehicles", ok) || !ok)
                continue;
            Call t(slot, "IsVehicleTypeAllowedForSlot");
            t.in("VehicleInfo", b.c.info).run();
            if (!t.ok || !t.outBool("Result"))
                continue;
            FString id{}, sid{};
            Obj on = nullptr;
            Get(slot, "ParkingID", id);
            std::wstring name = CarName(w, b.c.info, b.c.id);
            Call c(lib, "SwapVehicleBetweenParkingSlots");
            c.in("ParkingSlotA", b.c.slot).in("ParkingSlotB", slot).in("__WorldContext", w.gameMode).run();
            bool done = c.ok && Get(slot, "ParkingSlotVehicle", on) && on == b.c.veh &&
                        Get(b.c.ad, "ParkingSlotID", sid) && Str(sid) == Str(id);
            last[Str(id)] = {b.c.id, now};
            free.erase(Str(id));
            Log("showroom: %ls to %ls%s %s", name.c_str(), Str(id).c_str(), done ? "" : " failed", c.err.c_str());
            if (done)
                moved = name;
            return;
        }
}

// ------------------------------------------------------------------ Delivery trucks
// Does the work of the storage employee at once and with the same functions: deliveries go from the boxes on the truck
// into the storage, and the truck that buys damaged parts gets those which the employee was told to sell.
struct TruckOut {
    int stored = 0, sold = 0;
    bool full = false;
};

static bool MoveItem(Obj item, Obj from, Obj to) {
    Call add(to, "AddItem");
    add.in("Item", item).in("ForceAdd", false).run();
    if (!add.ok || !add.outBool("Success"))
        return false;
    Call(from, "RemoveItem").in("Item", item).run();
    return true;
}

static void Unload(Obj truck, Obj spawner, Obj storage, TruckOut& out, ULONGLONG until) {
    for (Obj box : Objects(spawner, "ShopBoxes")) {
        Obj c = nullptr;
        if (!Alive(box) || !Get(box, "BC_ShopBoxContainer", c) || !Alive(c))
            continue;
        Call p(box, "GetAttachParentActor");
        p.run();
        if (!p.ok || p.out<Obj>("ReturnValue") != truck)
            continue;  // already taken off the truck
        for (Obj stack : Objects(c, "Items")) {
            if (!Alive(stack))
                continue;
            for (Obj item : Objects(stack, "ItemInstances")) {
                if (!Alive(item))
                    continue;
                if (!MoveItem(item, c, storage)) {
                    out.full = true;
                    break;
                }
                out.stored++;
                if (GetTickCount64() > until)
                    return;
            }
        }
        if (Objects(c, "Items").empty())
            Call(box, "K2_DestroyActor").run();
    }
}

// The employees who sell parts right now, and the condition in percent up to which they do; -1: nobody does
static int SellThreshold(std::vector<Obj>& who) {
    int best = -1;
    for (int i = 0, n = NumObjs(); i < n; i++) {
        uint8_t* it = ItemAt(i);
        if (!ItemAlive(it))
            continue;
        Obj o = *(Obj*)it;
        if (!ClassOf(o) || (at<uint32_t>(o, O_FLAGS) & 0x30) || !IsAName(o, "BP_Employer_C"))
            continue;
        bool active = true;
        Rows q(FindProp(ClassOf(o), "TaskQueue"), o);
        for (int k = 0; k < q.num; k++)
            if (Obj* task = q.field<Obj>(k, "TaskClass"), p = FindProp(q.type, "bIsActive");
                task && *task && p && NameIs(NameOf(*task), "Work_SellDamagedParts_C"))
                active = BoolGet(p, q.data + (size_t)k * q.size);
        Rows r(FindProp(ClassOf(o), "TaskSettings"), o);
        for (int k = 0; active && k < r.num; k++) {
            Obj* task = r.field<Obj>(k, "Task");

            struct Inst {
                Obj type;
                uint8_t* data;
            }* v = r.field<Inst>(k, "TaskSettings");

            if (!task || !*task || !v || !v->type || !v->data || !NameIs(NameOf(*task), "Work_SellDamagedParts_C"))
                continue;
            Obj p = FindProp(v->type, "DurabilityThresholdPercent", true);
            if (p && PropSize(p) == 4) {
                best = std::max(best, *(int32_t*)(v->data + PropOff(p)));
                who.push_back(o);
            }
        }
    }
    return best;
}

// The game also sends the truck while one of them still carries a box with such parts. Without this it would come again
// and again, because the truck is gone before he gets there. Returns false if a box is left that he has to bring
// himself.
static bool LoadCarried(Obj truck, const std::vector<Obj>& who, int percent, TruckOut& out) {
    for (Obj o : who) {
        Call g(o, "GetCarriedBoxes");
        g.run();
        FArray a = g.out<FArray>("CarriedBoxes");
        if (!g.ok || !a.data || a.num < 1 || a.num > 50)
            continue;
        std::vector<Obj> boxes((Obj*)a.data, (Obj*)a.data + a.num);
        Obj hand = nullptr;
        if (!Get(o, "CarryBoxNpcAbility", hand) || !Alive(hand))
            return false;
        for (Obj box : boxes) {
            Obj c = nullptr;
            if (!Alive(box) || !Get(box, "BC_ShopBoxContainer", c) || !Alive(c))
                return false;
            int n = 0;
            bool sell = true;
            double v = 0;
            for (Obj stack : Objects(c, "Items"))
                if (Alive(stack))
                    for (Obj item : Objects(stack, "ItemInstances"))
                        if (Alive(item)) {
                            n++;
                            sell = sell && IsAName(item, "BP_Product_CarPartBase_C") && Get(item, "Durability", v) &&
                                   v <= percent / 100.0 + 1e-6;
                        }
            if (!sell || !n)
                return false;  // something else, for example a delivery for the storage
            Call full(truck, "IsDepositFull");
            full.run();
            if (!full.ok)
                return false;
            if (full.outBool("bFull"))
                return true;
            Call r(hand, "RemoveBoxFromHand");
            r.in("BoxActor", box).in("bPlayDropSound", false).run();
            if (!r.ok || !r.outBool("ReturnValue"))
                return false;
            Call d(truck, "DepositBox");
            d.in("ShopBox", box).run();
            if (!d.ok || !d.outBool("bSuccess"))
                return false;
            out.sold += n;
        }
    }
    return true;
}

static bool Load(const World& w, Obj truck, Obj storage, TruckOut& out) {
    std::vector<Obj> who;
    int percent = SellThreshold(who);
    Obj cls = FindClass("BP_NPCBOX_C");
    if (!cls)
        cls = FindClass("BP_ShopBox_C");
    FTransform at_;
    FVector pos;
    if (percent < 0 || !cls || !w.gameplay || !Location(truck, pos)) {
        Log("truck: %s", percent < 0 ? "no employee sells parts right now" : "loading is not possible");
        return false;
    }
    at_.x = pos.x;
    at_.y = pos.y;
    at_.z = pos.z + 100;
    for (int n = 0; n < 50; n++) {
        Call full(truck, "IsDepositFull");
        full.run();
        if (!full.ok)
            return false;
        if (full.outBool("bFull"))
            return true;
        Call g(storage, "Get Items");
        g.in("Durability", percent / 100.0).in("Operator", (uint8_t)4);  // 4: less or equal
        for (const char* p :
             {"CheckOnlyCarParts", "IncludeItemsWith_NoTag", "IncludeItemsWith_StandardTag",
              "IncludeItemsWith_SportTag", "IncludeItemsWith_RaceTag", "OnlySellableItems", "bExcludeLockedItems"})
            g.in(p, true);
        g.run();
        FArray items = g.out<FArray>("Items");
        if (!g.ok) {
            Log("truck: %s", g.err.c_str());
            return false;
        }
        if (!items.data || items.num < 1)
            return LoadCarried(truck, who, percent, out);
        Call b(w.gameplay, "BeginDeferredActorSpawnFromClass");
        b.in("WorldContextObject", w.gameMode)
            .in("ActorClass", cls)
            .in("SpawnTransform", at_)
            .in("CollisionHandlingOverride", (uint8_t)1)
            .run();
        Obj box = b.out<Obj>("ReturnValue"), c = nullptr;
        if (!b.ok || !box) {
            Log("truck: no box %s", b.err.c_str());
            return false;
        }
        SetBool(box, "FInishSetup", true);
        Call f(w.gameplay, "FinishSpawningActor");
        f.in("Actor", box).in("SpawnTransform", at_).run();
        int moved = 0;
        if (f.ok && Get(box, "BC_ShopBoxContainer", c) && Alive(c))
            for (int i = 0; i < items.num && i < 10; i++)
                moved += MoveItem(((Obj*)items.data)[i], storage, c);
        if (!moved) {
            Call(box, "K2_DestroyActor").run();
            return false;
        }
        Call(box, "AddItemToSaveSystem").run();
        Call d(truck, "DepositBox");
        d.in("ShopBox", box).run();
        if (!d.ok || !d.outBool("bSuccess")) {
            Log("truck: box not loaded %s", d.err.c_str());
            return false;
        }
        out.sold += moved;
    }
    return true;
}

static void TruckTick(const World& w, TruckOut& out) {
    static std::map<Obj, ULONGLONG> skip;
    static ULONGLONG pause;
    Obj storage = nullptr;
    if (!g_track.delivery.alive()) {
        g_track.step(2000);
        return;
    }
    if (GetTickCount64() < pause || !Get(w.gameMode, "BPC_PlayerStorage", storage) || !Alive(storage))
        return;
    for (Obj t : Objects(g_track.delivery.o, "ActiveTrucks")) {
        bool unpack = false, pack = false, done = true;
        Obj boxes = nullptr, spawner = nullptr;
        if (!Alive(t) || !GetBool(t, "IsWaitingForUnpack", unpack) || !GetBool(t, "IsWaitingForPack", pack) ||
            !GetBool(t, "IsPackingFinished", done))
            continue;
        if (unpack && Get(t, "Boxes", boxes) && Alive(boxes) && Get(boxes, "ChildActor", spawner) && Alive(spawner)) {
            Unload(t, spawner, storage, out, GetTickCount64() + 15);
            if (out.full)
                pause = GetTickCount64() + 5000;  // try again later, maybe there is room by then
            if (out.stored)
                Log("truck: %d items stored%s", out.stored, out.full ? ", storage full" : "");
        }
        if (pack && !done && !(skip.count(t) && GetTickCount64() < skip[t])) {
            if (Load(w, t, storage, out))
                SetBool(t, "IsPackingFinished", true);
            else
                skip[t] = GetTickCount64() + 60000;  // the employee does it as usual
            Log("truck: %d parts loaded for sale", out.sold);
        }
    }
}

// ------------------------------------------------------------------ Trips of the tow transporter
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

static void TransportTick(const World& w, double factor) {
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

// ------------------------------------------------------------------ Safes and locks
struct SafeIn {
    bool take = false, keep = false, instant = false;
    std::set<std::wstring> locked;
};

struct SafeOut {
    int taken = 0;
    bool full = false;
    std::wstring from;
};

// Moves safes from the trunks of own vehicles into the inventory. Only what the mod may edit is touched.
static void SafeTick(const World& w, Obj pc, const std::set<std::wstring>& locked, SafeOut& out) {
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
static Weak g_picker;
static std::vector<double> g_odds;  // the values of the game

template <class F>
static void EachOdds(Obj picker, F f) {
    size_t n = 0;
    for (const char* m : ODDS) {
        MapView v(FindProp(ClassOf(picker), m), picker);
        Obj st = v.ok ? at<Obj>(v.valProp, g_ext) : nullptr, p = st ? FindProp(st, "Fail", true) : nullptr;
        if (p && PropSize(p) == 8)
            for (auto& kv : v.items)
                f(n++, *(double*)(kv.second + PropOff(p)));
    }
}

static void OddsOff() {
    if (g_picker.alive())
        EachOdds(g_picker.o, [](size_t n, double& v) {
            if (v == 1 && n < g_odds.size())
                v = g_odds[n];
        });
    g_picker = Weak();
    g_odds.clear();
}

static void LocksOff() {
    OddsOff();
    Untune("LootTime");
}

static void LockTick(Obj pc, bool keep, bool instant) {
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
    if (g_picker.o != h || !g_picker.alive()) {
        g_picker.set(h);
        g_odds.clear();
        EachOdds(h, [](size_t, double& v) { g_odds.push_back(v); });
    }
    EachOdds(h, [](size_t, double& v) { v = 1; });
}

// ------------------------------------------------------------------ Items in the inventory and in the storage
enum { IN_INVENTORY, IN_STORAGE };

enum { KIND_OTHER = 3, KIND_TUNING = 8, KINDS };  // 0 to 7 are the values of the game's E_ProductType

// Count items that look the same
struct Item {
    std::string id;
    std::wstring name;
    int kind = KIND_OTHER, percent = 0, count = 0;
    double price = 0;
};

struct ItemList {
    bool ok = false;
    int used = 0, capacity = 0;
    std::vector<Item> rows;
};

struct CatalogItem {
    std::string id;
    std::wstring name;
    int kind;
};

static Obj ItemContainer(const World& w, int where, std::string& err) {
    bool loaded = false;
    Obj c = nullptr, pawn = PlayerPawn(w), pc = nullptr;
    if (!GetBool(w.gameMode, "Loaded", loaded) || !loaded) {
        err = "No save loaded. Load your save first.";
        return nullptr;
    }
    if (where == IN_STORAGE)
        Get(w.gameMode, "BPC_PlayerStorage", c);
    else if (pawn && Get(pawn, "Controller", pc) && Alive(pc))
        Get(pc, "BP_InventoryComp", c);
    if (!Alive(c)) {
        err = "The items cannot be read right now";
        return nullptr;
    }
    return c;
}

static std::wstring ItemName(const World& w, Obj item) {
    struct Text16 {
        uint64_t a, b;
    } t;

    if (!w.textLib || !Get(item, "DisplayName", t))
        return L"";
    Call s(w.textLib, "Conv_TextToString");
    s.in("InText", t).run();
    FString f = s.out<FString>("ReturnValue");
    return s.ok && f.num > 1 ? Str(f) : L"";
}

static int ItemKind(Obj item) {
    uint8_t k = KIND_OTHER;
    if (IsAName(item, "BP_ProductData_TuningPart_C"))
        return KIND_TUNING;
    Get(item, "ProductType", k);
    return k < KIND_TUNING ? k : (int)KIND_OTHER;
}

// Items of the same kind and condition are one row. f gets every single item with its row.
template <class F>
static void EachItem(const World& w, Obj container, std::vector<Item>& rows, F f) {
    static std::map<std::string, Item> known;
    std::map<std::pair<std::string, int>, int> seen;
    Obj idProp = nullptr, conditionProp = nullptr;
    for (Obj stack : Objects(container, "Items"))
        if (Alive(stack))
            for (Obj o : Objects(stack, "ItemInstances")) {
                if (!Alive(o))
                    continue;
                if (!idProp) {
                    idProp = FindProp(ClassOf(o), "ProductID");
                    conditionProp = FindProp(ClassOf(o), "Durability");
                    if (!idProp || !conditionProp)
                        return;
                }  // of the common base class, so valid for all
                std::string id = NameStr(at<FName>(o, PropOff(idProp)));
                int percent = (int)std::lround(at<double>(o, PropOff(conditionProp)) * 100);
                Item& k = known[id];
                if (k.id.empty()) {
                    k.id = id;
                    k.name = ItemName(w, o);
                    if (k.name.empty())
                        k.name = W(id.c_str());
                    k.kind = ItemKind(o);
                    Get(o, "BasePrice", k.price);
                }
                std::string key = id;
                std::wstring name = k.name;
                if (id == "VehicleTrophy" || id == "VehicleKey") {
                    name = ItemName(w, o);
                    key += A(name);
                }  // every one has its own name
                auto p = seen.emplace(std::make_pair(key, percent), (int)rows.size());
                if (p.second) {
                    Item r = k;
                    r.name = name;
                    r.percent = percent;
                    rows.push_back(r);
                }
                rows[p.first->second].count++;
                f(o, rows[p.first->second]);
            }
}

static ItemList ReadItems(const World& w, int where) {
    ItemList r;
    std::string err;
    Obj c = ItemContainer(w, where, err);
    if (!c)
        return r;
    EachItem(w, c, r.rows, [](Obj, const Item&) {});
    Call n(c, "GetItemCount"), m(c, "GetCapacity");
    n.run();
    m.run();
    r.used = n.out<int32_t>("Count");
    r.capacity = m.out<int32_t>("Capacity");
    r.ok = n.ok && m.ok;
    return r;
}

static bool SetCondition(Obj item, double v) {
    auto done = [&] {
        double now = -1;
        return Get(item, "Durability", now) && std::fabs(now - v) < 0.005;
    };
    Call(item, "SetDurability").in("InDurability", v).run();
    if (done())
        return true;

    struct Inst {
        Obj type;
        uint8_t* data;
    } c{};

    if (!Get(item, "CustomData", c) || !c.type || !c.data)
        return false;  // the canister works it out from the fuel inside
    Obj fuel = FindProp(c.type, "CurrentFuel", true), most = FindProp(c.type, "MaxFuel", true);
    if (!fuel || !most || PropSize(fuel) != 8 || PropSize(most) != 8)
        return false;
    *(double*)(c.data + PropOff(fuel)) = *(double*)(c.data + PropOff(most)) * v;
    Call(item, "SetDurability").in("InDurability", v).run();
    return done();
}

// The inventory or storage window of the game, if it is open, shows the items again
static void RefreshItemWindows() {
    World w;
    std::string e;
    if (!FindWorld(w, e))
        return;
    Obj pawn = PlayerPawn(w), pc = nullptr, hud = nullptr;
    if (!pawn || !Get(pawn, "Controller", pc) || !Alive(pc) || !Get(pc, "MyHUD", hud) || !Alive(hud))
        return;
    for (Obj wd : Objects(hud, "LayeredWidgets"))
        if (Alive(wd)) {
            if (IsAName(wd, "WBP_InventoryWidget_C"))
                Call(wd, "RefreshItemsView").run();
            else if (IsAName(wd, "WBP_Storage_C"))
                Call(wd, "RefreshTileViews").run();
        }
}

// Changes or deletes up to limit items; picks[].count is how many of a row are still to do. Called again until nothing
// is left.
static bool EditItems(int where, std::vector<Item>& picks, bool remove, int percent, int limit, int& done, int& failed,
                      std::string& err) {
    World w;
    if (!FindWorld(w, err))
        return false;
    Obj c = ItemContainer(w, where, err);
    if (!c)
        return false;
    std::vector<Item> rows;
    std::vector<std::pair<Obj, Item*>> todo;
    EachItem(w, c, rows, [&](Obj o, const Item& r) {
        for (auto& p : picks)
            if (p.count > 0 && (int)todo.size() < limit && p.id == r.id && p.percent == r.percent && p.name == r.name) {
                p.count--;
                todo.push_back({o, &p});
                break;
            }
    });
    for (auto& t : todo) {
        bool ok;
        if (remove) {
            Call x(c, "RemoveItem");
            x.in("Item", t.first).run();
            ok = x.ok && x.outBool("Success");
        } else
            ok = SetCondition(t.first, percent / 100.0);
        (ok ? done : failed)++;
        if (!ok)
            t.second->count = 0;
    }
    if (todo.empty())
        for (auto& p : picks)
            p.count = 0;  // gone in the meantime
    return true;
}

static std::map<std::string, Weak> g_itemClass;

static bool AddItems(int where, const std::string& id, int number, int percent, int& done, std::string& err) {
    World w;
    if (!FindWorld(w, err))
        return false;
    Obj c = ItemContainer(w, where, err);
    if (!c)
        return false;
    auto k = g_itemClass.find(id);
    if (k == g_itemClass.end() || !k->second.alive()) {
        err = "Items of this kind cannot be added";
        return false;
    }
    std::set<Obj> before;
    std::vector<Item> rows;
    EachItem(w, c, rows, [&](Obj o, const Item&) { before.insert(o); });
    bool full = false;
    for (int i = 0; i < number && !full; i++) {
        Call a(c, "AddItemByClass");
        a.in("ItemClass", k->second.o).in("ForceAdd", false).run();
        if (!a.ok) {
            err = a.err;
            return false;
        }
        if (a.outBool("Success"))
            done++;
        else
            full = true;
    }
    rows.clear();
    EachItem(w, c, rows, [&](Obj o, const Item& r) {
        if (r.id == id && !before.count(o))
            SetCondition(o, percent / 100.0);
    });
    if (full)
        err = "There is no more space";
    return !full;
}

// All items the game can load from a save, from its table DT_Items. Left out are those that are not items but do
// something when they are added: upgrades, packs that are unpacked at once, and items that need further data.
static bool ReadCatalog(const World& w, std::vector<CatalogItem>& out) {
    static const char* skip[] = {"ElectricTools",        "RepairMachine", "PhotoStudioUpgrade", "AutomationRobot",
                                 "StorageUpgrade",       "TowTruck",      "VehicleTrophy",      "BarnFinds",
                                 "CustomWallpaperFrame", "Fusepack",      "Cigarettes",         "Candy"};
    Obj table = nullptr, st = nullptr;
    std::map<Obj, Obj> defaults;  // class -> its default object
    for (int i = 0, n = NumObjs(); i < n; i++) {
        uint8_t* it = ItemAt(i);
        if (!ItemAlive(it))
            continue;
        Obj o = *(Obj*)it;
        if (!ClassOf(o))
            continue;
        if (at<uint32_t>(o, O_FLAGS) & 0x10) {
            if (IsAName(o, "BP_ProductDataBase_C"))
                defaults[ClassOf(o)] = o;
        } else if (NameIs(NameOf(o), "DT_Items") && IsAName(o, "DataTable"))
            table = o;
    }
    Obj rs = table ? FindProp(ClassOf(table), "RowStruct") : nullptr;
    if (!rs || !Get(table, "RowStruct", st) || !st) {
        Log("items: table not found");
        return false;
    }
    Obj cp = FindProp(st, "ProductClass", true), dp = FindProp(st, "DLCType", true);
    uint8_t* map = table + PropOff(rs) + 8;  // RowMap: TMap<FName, uint8*>, right after RowStruct
    FArray& d = *(FArray*)map;
    const int stride = 24;
    uint32_t* more = *(uint32_t**)(map + 0x20);
    int bits = *(int32_t*)(map + 0x28);
    if (!cp || !dp || PropSize(cp) != 8 || !d.data || d.num < 1 || d.num > 5000 || bits < d.num ||
        !Readable(d.data, (size_t)d.num * stride)) {
        Log("items: table not readable");
        return false;
    }
    std::map<int, bool> dlc;
    std::map<std::wstring, int> names;
    g_itemClass.clear();
    for (int i = 0; i < d.num; i++) {
        if (!((more ? more : (uint32_t*)(map + 0x10))[i >> 5] >> (i& 31) & 1))
            continue;
        uint8_t* e = (uint8_t*)d.data + (size_t)i * stride;
        uint8_t* row = *(uint8_t**)(e + 8);
        if (!Readable(row, PropOff(cp) + 8) || !Readable(row, PropOff(dp) + 1))
            continue;
        CatalogItem c;
        c.id = NameStr(*(FName*)e);
        Obj cls = *(Obj*)(row + PropOff(cp));
        auto def = defaults.find(cls);
        if (def == defaults.end())
            continue;
        if (std::any_of(std::begin(skip), std::end(skip),
                        [&](const char* s) { return !strncmp(c.id.c_str(), s, strlen(s)) && c.id != "CandyOne"; }))
            continue;
        int need = row[PropOff(dp)];
        if (!dlc.count(need))
            dlc[need] = HasDlc(w, (uint8_t)need);
        if (!dlc[need])
            continue;  // the game would drop it when loading
        c.name = ItemName(w, def->second);
        if (c.name.empty())
            c.name = W(c.id.c_str());
        c.kind = ItemKind(def->second);
        names[c.name]++;
        g_itemClass[c.id].set(cls);
        out.push_back(c);
    }
    for (auto& c : out)
        if (names[c.name] > 1)
            c.name += L" (" + W(c.id.c_str()) + L")";
    Log("items: %d in the catalog", (int)out.size());
    return !out.empty();
}

// ------------------------------------------------------------------ Regular check (a few times per second)
struct PollIn {
    bool buying = true, selling = true, odometer = false, live = false, hold = false;
    double factor = 1;
    bool trucks = false;
    double transport = 1;
    Extras extras;
    SellIn sell;
    SafeIn safe;
    ShowIn show;
    std::vector<std::pair<std::wstring, bool>> waiting;
    bool track = false;
    int items = -1;
    bool catalog = false;
    std::vector<std::wstring> pending;
};

struct PollOut {
    bool ok = false;
    std::wstring current;
    std::vector<std::wstring> onMap;
    bool odometerActive = false, fresh = false;
    Snapshot snap;
    NegotiationOut talk;
    double money = -1;
    std::vector<TimedOffer> deals;
    std::vector<Sale> sales;
    TruckOut truck;
    SafeOut safe;
    std::wstring shown;
    QueueOut queue;
    ItemList items;
    std::vector<CatalogItem> catalog;
};

static Reader g_reader;

static PollOut Poll(const PollIn& in) {
    PollOut r;
    World w;
    std::string err;
    if (!FindWorld(w, err))
        return r;
    r.ok = true;
    if (in.factor != 1 && (in.buying || in.selling)) {
        TalkTick(w, in.factor, in.buying, in.selling, r.talk);
        OnlineTick(w, in.factor, in.buying, in.selling, r.talk);
    }
    if (in.live && !r.talk.open) {  // keep the window up to date, at most a few milliseconds per check
        g_track.step(2000);
        if (g_reader.step(4000)) {
            r.fresh = true;
            r.snap = g_reader.snap;
        }
    }
    if (in.track && !in.live)
        g_track.step(2000);  // finds the parking spaces again after the player was away
    if ((in.sell.onsite || in.sell.online) && !r.talk.open)
        SellTick(w, in.sell, r.sales);
    if (in.show.on && !r.talk.open)
        ShowroomTick(w, in.show, r.shown);
    if (!in.waiting.empty() && !r.talk.open && !Negotiating(w))
        NextForSale(w, in.waiting, r.queue);
    if (in.trucks)
        TruckTick(w, r.truck);
    TransportTick(w, in.transport);
    Obj pawn = PlayerPawn(w), pc = nullptr;
    if (pawn && Get(pawn, "Controller", pc) && Alive(pc)) {
        LockTick(pc, in.safe.keep, in.safe.instant);
        if (in.safe.take)
            SafeTick(w, pc, in.safe.locked, r.safe);
    }
    if (in.items >= 0)
        r.items = ReadItems(w, in.items);
    if (in.catalog && r.items.ok)
        ReadCatalog(w, r.catalog);
    ReleaseAreaTick();
    ReleaseTick(w);
    ExtrasTick(w, pawn, in.extras, r.money);
    DealTick(w, in.hold, r.deals);
    if (pawn && IsAName(pawn, "BP_VehicleBase_C")) {  // the player is sitting in a vehicle
        Obj info = nullptr;
        if (Get(pawn, "VehicleInfoObject", info) && Alive(info))
            r.current = CarId(info);
    } else if (pawn && in.odometer && IsAName(pawn, "BP_OdometerFraud_C")) {
        // Odometer mini game. Wear is log10(resistance), and the resistance only builds up below the mileage
        // limit. A limit above the current mileage means no resistance and therefore no wear at all.
        const int32_t LIMIT = 2000000000;
        Obj info = nullptr, offer = nullptr, widget = nullptr;
        int32_t limit = 0;
        double wear = 0;
        if (Get(pawn, "VehicleObject", info) && Alive(info) && Get(info, "VehicleOffer", offer) && !offer &&
            Get(pawn, "CurrentOdometerMileageLimit", limit) && Get(pawn, "CurrentOdometerDurability", wear)) {
            r.odometerActive = true;
            if (limit != LIMIT || wear != 0) {
                Set(pawn, "CurrentOdometerMileageLimit", LIMIT);
                Set(pawn, "CurrentOdometerDurability", 0.0);
                if (Get(pawn, "WidgetInstance", widget) && Alive(widget))
                    Call(widget, "SetDuration").in("Duration", 0.0).run();
            }
        }
    }
    if (!in.pending.empty()) {  // garage cars waiting for their wash
        std::vector<Info> v;
        FindInfos(w, v);
        for (auto& i : v) {
            if (i.garage || LockReason(i) != L_FREE)
                continue;
            std::wstring id = CarId(i.obj);
            if (std::find(in.pending.begin(), in.pending.end(), id) == in.pending.end())
                continue;
            r.onMap.push_back(id);
        }
    }
    return r;
}

// ------------------------------------------------------------------ Diagnostics (read-only)
// What a vehicle in use is reserved by, and where both are
static void DiagnoseUse(FILE* f, Obj info) {
    Obj veh = nullptr, p = FindProp(ClassOf(info), "ReservedBy");
    FVector at_{}, q{};
    Get(info, "Vehicle", veh);
    bool here = Alive(veh) && Location(veh, at_);
    fprintf(f, "  in use: vehicle %s at %.0f %.0f %.0f\n", here ? NameStr(NameOf(veh)).c_str() : "-", at_.x, at_.y,
            at_.z);
    if (here)
        for (const char* n : {"IsHauled", "IsOnTowdolly", "IsWinched", "VehicleAutomationIsAutomated"}) {
            bool b = false;
            bool ok = GetBool(veh, n, b);
            fprintf(f, "  %s %s\n", n, ok ? b ? "yes" : "no" : "missing");
        }
    int size = 0;
    FArray a{};
    if (!p || !Get(info, "ReservedBy", a))
        return;
    ArrayStruct(p, size);
    fprintf(f, "  reserved by %d, element size %d\n", a.num, size);
    if (size != 8 || a.num < 0 || a.num > 100 || !Readable(a.data, a.num * 8))
        return;
    for (int i = 0; i < a.num; i++) {
        Obj o = ((Obj*)a.data)[i], on = nullptr;
        if (!o || !Readable(o, 64) || !Alive(o)) {
            fprintf(f, "  - %s\n", o ? "no longer exists" : "empty");
            continue;
        }
        bool place = Location(o, q);
        FString id{};
        Get(o, "ParkingID", id);
        Get(o, "ParkingSlotVehicle", on);
        fprintf(f, "  - %s (%s) at %.0f %.0f %.0f, %.0f m away, space %s, holds %s\n", NameStr(NameOf(o)).c_str(),
                NameStr(NameOf(ClassOf(o))).c_str(), q.x, q.y, q.z,
                place && here ? std::hypot(q.x - at_.x, q.y - at_.y) / 100 : -1, A(Str(id)).c_str(),
                !on         ? "nothing"
                : on == veh ? "this vehicle"
                            : "another vehicle");
    }
}

static void Diagnose(FILE* f) {
    World w;
    std::string err;
    bool ok = FindWorld(w, err);
    fprintf(f, "Module %p  objects %p  names %p  ProcessEvent %p  layout 0x%x\n", (void*)GetModuleHandleW(nullptr),
            (void*)g_objs, (void*)g_names, (void*)g_processEvent, (unsigned)g_ext);
    if (!ok) {
        fprintf(f, "ERROR: %s\n", err.c_str());
        fflush(f);
        return;
    }
    Obj pawn = PlayerPawn(w);
    g_track.step(0);
    fprintf(f, "Objects %d, game mode %s, garage %d, tuning DLC %d, language %s, player %s\n", NumObjs(),
            NameStr(NameOf(w.gameMode)).c_str(), w.garage != nullptr, HasTuningDlc(w), A(GameLanguage()).c_str(),
            pawn ? NameStr(NameOf(ClassOf(pawn))).c_str() : "-");
    fflush(f);
    for (auto& s : FindSlots(w))
        fprintf(f, "Parking area %d order %d id %s at %.0f %.0f %.0f yaw %.0f heavy %d taken %d\n", s.type, s.order,
                s.id.c_str(), s.pos.x, s.pos.y, s.pos.z, s.yaw, s.heavy, s.taken);
    for (auto& k : g_track.zones) {
        bool busy = false, res = false;
        Obj in = nullptr, box = nullptr;
        FVector p;
        FRotator q;
        GetBool(k.o, "isProgress", busy);
        GetBool(k.o, "AutomationStationReserved", res);
        Get(k.o, "VehicleIn", in);
        Location(k.o, p);
        Rotation(k.o, q);
        Get(k.o, "CarZoneBox", box);
        Call e(box, "GetScaledBoxExtent");
        e.run();
        FVector x = e.out<FVector>("ReturnValue");
        Call s(k.o, "AutomationStartTask");
        fprintf(f,
                "Photo studio at %.0f %.0f %.0f yaw %.0f box %.0f %.0f %.0f busy %d reserved %d vehicle %d start %s\n",
                p.x, p.y, p.z, q.yaw, x.x, x.y, x.z, busy, res, in != nullptr, s.ok ? "ok" : s.err.c_str());
    }
    Obj on = nullptr;
    Get(w.gameMode, "BPC_OnlineNegotiations", on);
    if (Alive(on))
        for (const char* n : {"OnlinePurchaseNegotiations", "OnlineSellingNegotiations"}) {
            Rows q(FindProp(ClassOf(on), n), on);
            fprintf(f, "%s: %d, layout %s\n", n, q.num, q.type ? "ok" : "unknown");
        }
    {
        Obj eco = Economy(w);
        int64_t now = 0;
        bool t = GameNow(eco, now);
        fprintf(f, "Game time %s, day %.3f\n", t ? "ok" : "not readable", (double)now / DAY);
        for (int k = 0; k < DEALS; k++) {
            TimedOffer d = ReadDeal(k, eco, now);
            fprintf(f, "Offer %d object %d found %d unlocked %d open %d busy %d left %.3f days\n", k,
                    DealObj(k) != nullptr, d.found, d.unlocked, d.open, d.busy, (double)d.left / DAY);
        }
    }
    {
        Obj eco = Economy(w), move = nullptr, tool = nullptr;
        double money = 0;
        int xp = 0;
        bool l1 = false, l2 = false;
        if (eco) {
            Get(eco, "PlayerMoney", money);
            Get(eco, "ReputationExperience", xp);
            GetBool(eco, "Loaded", l1);
        }
        GetBool(w.gameMode, "Loaded", l2);
        Call a(eco, "AddReputation"), b(eco, "SpendMoney"), c(eco, "GetBenefitSubsystem");
        fprintf(f, "Economy %d loaded %d/%d balance %.0f reputation %d functions %d %d %d\n", eco != nullptr, l1, l2,
                money, xp, a.ok, b.ok, c.ok);
        if (pawn && Get(pawn, "CharacterMovement", move) && Alive(move)) {
            for (const char* n : {"WalkSpeed", "SprintSpeed"}) {
                double v = 0;
                bool ok = ReadNumber(pawn, n, v);
                fprintf(f, "%s %s %.1f\n", n, ok ? "ok" : "missing", v);
            }
            for (const char* n : {"MaxWalkSpeed", "MaxWalkSpeedCrouched", "JumpZVelocity", "MaxAcceleration",
                                  "BrakingDecelerationWalking"}) {
                double v = 0;
                bool ok = ReadNumber(move, n, v);
                fprintf(f, "%s %s %.1f\n", n, ok ? "ok" : "missing", v);
            }
            if (Get(pawn, "CurrentTool", tool) && Alive(tool)) {
                FArray* s = IsAName(tool, "BP_WashTool_C") ? WashStrength(tool) : nullptr;
                fprintf(f, "Tool %s, jets %d\n", NameStr(NameOf(ClassOf(tool))).c_str(), s ? s->num : -1);
            }
        }
        bool inf = false;
        if (pawn && IsAName(pawn, "BP_VehicleBase_C"))
            fprintf(f, "Endless fuel flag %s, %d\n", GetBool(pawn, "IsInfiniteFuel", inf) ? "ok" : "missing", inf);
    }
    fflush(f);
    std::vector<Info> infos;
    FindInfos(w, infos);
    fprintf(f, "Vehicles in total %d\n", (int)infos.size());
    fflush(f);
    {
        Snapshot s = TakeSnapshot();
        Truck t = FindTruck(w);
        fprintf(f, "\nAutomation manager %d, vehicles with jobs %d, transporter %d connected %d busy %d spaces %d\n",
                g_track.robots.alive(), (int)g_jobs.size(), t.truck != nullptr, t.connected, t.busy,
                (int)t.slots.size());
        for (auto& c : s.cars)
            if (c.place >= 0 && c.place != PLACE_GARAGE)
                fprintf(f, "Place %d number %s: %s\n", c.place, c.spot.c_str(), A(c.name).c_str());
    }
    bool checked = false;
    for (auto& i : infos) {
        bool owned = false;
        GetBool(i.obj, "PlayerOwned", owned);
        if (!owned)
            continue;
        Car c = Describe(w, i, nullptr);
        fprintf(
            f,
            "\n%s | %s | %s%s%s | condition %.3f rating %.3f paint %.3f body %.3f parts %.3f plates %d fuel %.2f km %.0f value %.0f color %s state %s type %s\n",
            A(c.id).c_str(), A(c.name).c_str(), LockText(c.lock), c.garage ? ", garage" : "",
            c.service ? ", service vehicle" : "", c.condition, c.rating, c.paint, c.body, c.parts, c.plate, c.fuel,
            c.km, c.value, A(c.color).c_str(), A(c.state).c_str(), A(c.type).c_str());
        if (c.lock == L_IN_USE) {
            DiagnoseUse(f, i.obj);
            fflush(f);
        }
        double lim = 0, wear = 0;
        Get(i.obj, "OdometerMileageLimit", lim);
        Get(i.obj, "OdometerDurability", wear);
        fprintf(f, "  odometer limit %.0f wear %.3f\n", lim, wear);
        std::vector<Part> parts;
        if (!ReadParts(i.obj, parts, err))
            fprintf(f, "  %s\n", err.c_str());
        for (auto& p : parts)
            if (StockPart(p.slot) || !p.installed || p.durability < 0.999)
                fprintf(f, "  %-16s %-26s %-32s initial %-28s installed %d  %.2f\n", p.map.c_str(), p.slot.c_str(),
                        p.id.c_str(), p.initial.c_str(), p.installed, p.durability);
        Obj veh = nullptr, comp = nullptr, wash = nullptr;
        Get(i.obj, "Vehicle", veh);
        if (!checked && Alive(veh)) {
            checked = true;
            Get(i.obj, "WashableVehicle", wash);
            Get(veh, "BP_CarPartAndVehicleComponent", comp);

            const struct {
                Obj o;
                const char* n;
            } fn[] = {{i.obj, "InstallPartInSlot"},
                      {i.obj, "SetPartDurability"},
                      {i.obj, "SetupFuses"},
                      {i.obj, "SetupTirePressure"},
                      {i.obj, "ClearExhaustHoles"},
                      {i.obj, "SetRustValue"},
                      {i.obj, "SetDirtValue"},
                      {i.obj, "GetVehicleAdjustedPrice"},
                      {i.obj, "StartVehicleScoreCheck"},
                      {i.obj, "EndVehicleScoreCheck"},
                      {veh, "SetCarPlates"},
                      {wash, "SetCarPlates"},
                      {comp, "SetFluidDurability"},
                      {veh, "SetEngineIssue"},
                      {veh, "SetRadiatorIssue"},
                      {veh, "SetFuel"},
                      {veh, "K2_SetActorLocationAndRotation"},
                      {w.system, "LineTraceSingle"},
                      {w.system, "BoxTraceSingle"},
                      {w.gameMode, "SpawnCarFromUndergroundGarage"},
                      {w.gameMode, "IsVehicleLimitReached"},
                      {w.garage, "GetFilepathForMaskSave"}};

            for (auto& x : fn) {
                Call t(x.o, x.n);
                fprintf(f, "  function %-26s %s\n", x.n, t.ok ? "ok" : t.err.c_str());
            }
        }
        fflush(f);
    }
}
}  // namespace game
