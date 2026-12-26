#include "game/vehicles.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace game {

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

std::set<std::wstring> g_jobs;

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

Lock LockReason(const Info& i) {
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

PartField PartLayout(Obj valProp) {
    PartField f;
    Obj st = at<Obj>(valProp, g_engine.typeData);  // FStructProperty::Struct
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

bool ReadParts(Obj info, std::vector<Part>& out, std::string& err) {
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

const char* StockPart(const std::string& slot) {
    for (auto& s : SLOTS)
        if (!_stricmp(s.slot, slot.c_str()))
            return s.part;
    return nullptr;
}

static bool EndsWith(const std::string& s, const char* e) {
    size_t n = strlen(e);
    return s.size() >= n && !_stricmp(s.c_str() + s.size() - n, e);
}

bool FindInfos(const World& w, std::vector<Info>& out) {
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

std::wstring CarId(Obj info) {
    FString s{};
    return Get(info, "CarID", s) ? Str(s) : L"";
}

bool FindInfo(const World& w, const std::wstring& id, Info& out) {
    std::vector<Info> v;
    FindInfos(w, v);
    for (auto& i : v)
        if (CarId(i.obj) == id) {
            out = i;
            return true;
        }
    return false;
}

std::wstring CarName(const World& w, Obj info, const std::wstring& id) {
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

double VehicleValue(Obj info) {
    Call c(info, "GetVehicleAdjustedPrice");
    c.run();
    double v = c.out<double>("Value");
    return c.ok ? v : 0;
}

Obj PresetField(Obj info, const char* name, uint8_t*& base) {
    Obj p = FindProp(ClassOf(info), "ModelPresetInfo"), st = p ? at<Obj>(p, g_engine.typeData) : nullptr;
    base = p ? info + PropOff(p) : nullptr;
    return st ? FindProp(st, name, true) : nullptr;
}

bool PresetBool(Obj info, const char* name) {
    uint8_t* b;
    Obj p = PresetField(info, name, b);
    return p && BoolGet(p, b);
}

double TankCapacity(Obj info) {
    uint8_t* b;
    Obj p = PresetField(info, "FuelTankCapacity", b);
    return p && PropSize(p) == 8 ? *(double*)(b + PropOff(p)) : 0;
}

uint8_t* ColorField(Obj info, const char* name, int size) {
    Obj p = FindProp(ClassOf(info), "Color"), st = p ? at<Obj>(p, g_engine.typeData) : nullptr,
        f = st ? FindProp(st, name, true) : nullptr;
    return f && PropSize(f) == size ? info + PropOff(p) + PropOff(f) : nullptr;
}

int ColorOf(Obj info) {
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

bool IsServiceVehicle(const std::wstring& id, Obj veh) {
    return id == L"TowTruckBig" ||
           (Alive(veh) && (IsAName(veh, "BP_NewVehicleTowTruckBase_C") || IsAName(veh, "BP_VehicleTowTruck_C")));
}

// Safes in the trunk. For a vehicle in the underground garage the game keeps the trunk as text only.
static bool IsSafe(Obj item) {
    return IsAName(item, "BP_ProductData_Lock_FirstTier_C") || IsAName(item, "BP_ProductData_Lock_SecondTier_C") ||
           IsAName(item, "BP_ProductData_Lock_ThirdTier_C");
}

std::vector<Obj> Objects(Obj o, const char* name) {  // copy of an array of objects
    std::vector<Obj> r;
    FArray a{};
    if (Get(o, name, a) && a.data && a.num > 0 && a.num < 10000)
        r.assign((Obj*)a.data, (Obj*)a.data + a.num);
    return r;
}

std::vector<Obj> Safes(Obj veh, Obj& trunk) {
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

Car Describe(const World& w, const Info& i, const FVector* player) {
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

void CountPhotos(Snapshot& s) {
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

void SortCars(std::vector<Car>& cars) {
    auto rank = [](const Car& c) { return c.lock != L_FREE ? 3 : c.service ? 2 : c.garage ? 1 : 0; };
    std::stable_sort(cars.begin(), cars.end(), [&](const Car& a, const Car& b) {
        if (rank(a) != rank(b))
            return rank(a) < rank(b);
        double x = a.dist < 0 ? 1e18 : a.dist, y = b.dist < 0 ? 1e18 : b.dist;
        return x < y;
    });
}

}  // namespace game
