// Game logic: lists vehicles and restores them to 100 %.
// Vehicles are changed through the game's own functions wherever one exists.
#pragma once
#include "ue.h"
#include "png.h"
#include <algorithm>
#include <cmath>

namespace game {
using namespace ue;

enum PartsMode { PARTS_KEEP = 0, PARTS_STOCK = 1, PARTS_SPORT = 2, PARTS_RACE = 3 };
struct Options { bool wash = true, body = true, repair = true, plates = true, fuel = true, mileage = false; int parts = PARTS_KEEP; };

// Reason why a vehicle must not be touched
enum Lock { L_FREE, L_UNKNOWN, L_FOR_SALE, L_NOT_OWNED, L_CUSTOMER, L_IN_USE, L_NOT_ON_MAP, L_AUTOMATED };
static const char* LockText(Lock l) {
    static const char* t[] = {"ready", "locked: status not readable", "FOR SALE - locked", "not owned by you", "customer vehicle - locked",
                              "in use (lift, workshop ...)", "not on the map", "currently moved automatically"};
    return t[l];
}

struct Car {
    std::wstring id, name;
    Lock lock = L_UNKNOWN;
    bool garage = false, service = false, plate = false;      // service = tow truck / transporter
    int year = 0, race = 0, sport = 0, slots = 0;
    double rating = 0, condition = 0, paint = 0, body = 0, parts = 0, km = 0, value = 0, fuel = 0, dist = -1;
};
struct Snapshot { std::string err; std::vector<Car> cars; bool dlc = false; };

struct World { Obj gameMode = nullptr, garage = nullptr, dlcLib = nullptr, strLib = nullptr, textLib = nullptr, gameplay = nullptr, i18n = nullptr, system = nullptr; };
struct Info { Obj obj; bool garage; };

static void (*Log)(const char* fmt, ...);
static std::map<std::string, FName> g_nameCache;
static std::map<std::wstring, std::wstring> g_carNames;

static const struct { const char *slot, *part; } SLOTS[] = {
    {"Engine", "Engine"}, {"ClutchDisk", "Clutch"}, {"Radiator", "Intercooler"}, {"Battery", "Battery"},
    {"MainFold", "ExhaustMainfold"}, {"Catalytic", "ExhaustCatalyticConverter"}, {"Resonator", "ExhaustResonator"},
    {"Muffler", "ExhaustMuffler"}, {"TailPipe", "ExhaustTailPipe"},
    {"FrontBrakeDiscL", "BrakeDisc"}, {"FrontBrakeDiscR", "BrakeDisc"}, {"RearBrakeDiscL", "BrakeDisc"}, {"RearBrakeDiscR", "BrakeDisc"},
    {"FrontBrakeClipL", "BrakeClips"}, {"FrontBrakeClipR", "BrakeClips"}, {"RearBrakeClipL", "BrakeClips"}, {"RearBrakeClipR", "BrakeClips"},
    {"FrontShockAbsorberL", "FrontShockAbsorber"}, {"FrontShockAbsorberR", "FrontShockAbsorber"},
    {"RearShockAbsorberL", "RearShockAbsorber"}, {"RearShockAbsorberR", "RearShockAbsorber"},
    {"LeftSuspentionPin", "SuspensionArmPin"}, {"RightSuspentionPin", "SuspensionArmPin"},
};
static const char* PART_MAPS[] = {"EngineParts", "ClutchParts", "RadiatorParts", "ElectricParts", "ExhaustParts", "BrakesParts", "SuspentionParts", "MiscParts"};

static std::wstring W(const std::string& s) { return std::wstring(s.begin(), s.end()); }
static std::string A(const std::wstring& s) { std::string r; for (wchar_t c : s) r += c < 128 ? (char)c : '?'; return r; }
static std::wstring Str(const FString& s) { return s.data && s.num > 1 ? std::wstring(s.data, s.num - 1) : L""; }

// ------------------------------------------------------------------ Finding the game objects
// The last result is kept and reused as long as all objects are still alive.
static Weak g_cached[7];
static bool CachedWorld(World& w) {
    if (!g_cached[0].alive() || !g_cached[2].alive()) return false;          // game mode and string library are required
    auto get = [](int i) { return g_cached[i].alive() ? g_cached[i].o : nullptr; };
    w.gameMode = get(0); w.garage = get(1); w.strLib = get(2); w.dlcLib = get(3); w.textLib = get(4); w.gameplay = get(5); w.system = get(6);
    return true;
}
static Weak g_i18n;
static bool FindWorld(World& w, std::string& err) {
    if (!g_processEvent && !Init(err)) return false;
    if (CachedWorld(w)) { w.i18n = g_i18n.alive() ? g_i18n.o : nullptr; return true; }
    static const struct { const char* n; Obj World::*m; } want[] = {
        {"Default__BFL_DLC_C", &World::dlcLib}, {"Default__KismetStringLibrary", &World::strLib}, {"Default__KismetTextLibrary", &World::textLib},
        {"Default__GameplayStatics", &World::gameplay}, {"Default__KismetInternationalizationLibrary", &World::i18n}, {"Default__KismetSystemLibrary", &World::system}};
    std::unordered_map<Obj, bool> isGameMode;
    int n = NumObjs(), best = -1;
    for (int i = 0; i < n; i++) {
        uint8_t* it = ItemAt(i);
        if (!ItemAlive(it)) continue;
        Obj o = *(Obj*)it, c = ClassOf(o);
        if (!c) continue;
        if (at<uint32_t>(o, O_FLAGS) & 0x10) {                               // RF_ClassDefaultObject
            for (auto& x : want) if (NameIs(NameOf(o), x.n)) w.*(x.m) = o;
            continue;
        }
        auto f = isGameMode.find(c);
        bool gm = f != isGameMode.end() ? f->second : (isGameMode[c] = IsAName(o, "BP_GameMode_C"));
        if (!gm) continue;
        if (!g_ext) {
            Obj bp = FindProp(c, "IsActiveUpdateVehicleConditionSettings");
            if (!bp || !Calibrate(bp)) { err = "Unknown field layout (game update?)"; return false; }
        }
        MapView mv(FindProp(c, "VehicleInfoObjects"), o);
        if (!mv.ok) { err = "Vehicle list not readable (game update?)"; return false; }
        if ((int)mv.items.size() > best) { best = (int)mv.items.size(); w.gameMode = o; }
    }
    if (w.i18n) g_i18n.set(w.i18n);
    if (!w.gameMode) { err = "No save loaded. Load your save first."; return false; }
    if (!w.strLib) { err = "KismetStringLibrary is missing"; return false; }
    Obj g = nullptr;
    if (Get(w.gameMode, "BPC_UndergroundGarageCarStorage", g) && Alive(g)) w.garage = g;
    Obj all[7] = {w.gameMode, w.garage, w.strLib, w.dlcLib, w.textLib, w.gameplay, w.system};
    for (int i = 0; i < 7; i++) g_cached[i].set(all[i]);
    return true;
}

static bool MakeName(const World& w, const std::string& s, FName& out) {
    auto f = g_nameCache.find(s);
    if (f != g_nameCache.end()) { out = f->second; return true; }
    std::wstring ws = W(s); FString fs{ws.c_str(), (int)ws.size() + 1, (int)ws.size() + 1};
    Call c(w.strLib, "Conv_StringToName");
    c.in("InString", fs).run();
    out = c.out<FName>("ReturnValue");
    if (!c.ok || _stricmp(NameStr(out).c_str(), s.c_str())) return false;
    g_nameCache[s] = out; return true;
}

// Sport and race parts belong to the tuning DLC; ask the game whether it is active.
static bool HasTuningDlc(const World& w) {
    if (!w.dlcLib) return false;
    Call c(w.dlcLib, "IsDLCavailable_EDLCType");
    c.in("DLC", (uint8_t)1).in("__WorldContext", w.gameMode).run();
    return c.ok && c.outBool("result") && c.ok;
}

// Language the game is running in, e.g. "de" or "en-US"
static std::wstring GameLanguage() {
    World w; std::string err; FindWorld(w, err);
    if (!w.i18n) return L"";
    Call c(w.i18n, "GetCurrentLanguage"); c.run();
    FString s = c.out<FString>("ReturnValue");
    return c.ok ? Str(s) : L"";
}

// ------------------------------------------------------------------ Reading vehicles
// Decides whether a vehicle may be touched. If anything cannot be read, it counts as locked.
static Lock LockReason(const Info& i) {
    Obj o = i.obj; bool owned, svc, autom; Obj offer, veh, wash; FArray res;
    if (!GetBool(o, "PlayerOwned", owned) || !Get(o, "VehicleOffer", offer) || !Get(o, "ReservedBy", res) ||
        !Get(o, "Vehicle", veh) || !Get(o, "WashableVehicle", wash) || !GetBool(o, "Has Service Request", svc)) return L_UNKNOWN;
    if (offer) return L_FOR_SALE;
    if (!owned) return L_NOT_OWNED;
    if (svc) return L_CUSTOMER;
    if (i.garage) return L_FREE;                                             // parked data only, there is no vehicle on the map
    if (res.num != 0) return L_IN_USE;
    if (!Alive(veh) || !Alive(wash)) return L_NOT_ON_MAP;
    if (!GetBool(veh, "VehicleAutomationIsAutomated", autom)) return L_UNKNOWN;
    return autom ? L_AUTOMATED : L_FREE;
}

struct PartField { int durability = -1, id = -1, initial = -1; Obj installed = nullptr; bool ok = false; };
static PartField PartLayout(Obj valProp) {
    PartField f; Obj st = at<Obj>(valProp, g_ext);                           // FStructProperty::Struct
    if (!st) return f;
    Obj i = FindProp(st, "Installed", true), d = FindProp(st, "Durability", true), p = FindProp(st, "PartID", true), q = FindProp(st, "InitialPartID", true);
    if (!i || !d || !p || !q || PropSize(d) != 8 || PropSize(p) != 8) return f;
    f.installed = i; f.durability = PropOff(d); f.id = PropOff(p); f.initial = PropOff(q); f.ok = true;
    return f;
}
struct Part { std::string map, slot, id, initial; FName slotName; bool installed; double durability; };
static bool ReadParts(Obj info, std::vector<Part>& out, std::string& err) {
    for (const char* m : PART_MAPS) {
        MapView mv(FindProp(ClassOf(info), m), info);
        if (!mv.ok || PropSize(mv.keyProp) != 8) { err = std::string("Part list not readable: ") + m; return false; }
        PartField f = PartLayout(mv.valProp);
        if (!f.ok) { err = std::string("Unknown part layout: ") + m; return false; }
        for (auto& kv : mv.items) {
            Part p; p.map = m; p.slotName = *(FName*)kv.first; p.slot = NameStr(p.slotName);
            p.id = NameStr(*(FName*)(kv.second + f.id)); p.initial = NameStr(*(FName*)(kv.second + f.initial));
            p.installed = BoolGet(f.installed, kv.second); p.durability = *(double*)(kv.second + f.durability);
            out.push_back(p);
        }
    }
    return true;
}
static const char* StockPart(const std::string& slot) {
    for (auto& s : SLOTS) if (!_stricmp(s.slot, slot.c_str())) return s.part;
    return nullptr;
}
static bool EndsWith(const std::string& s, const char* e) { size_t n = strlen(e); return s.size() >= n && !_stricmp(s.c_str() + s.size() - n, e); }

// All vehicles known to the game: those on the map and those stored in the underground garage
static bool FindInfos(const World& w, std::vector<Info>& out) {
    MapView mv(FindProp(ClassOf(w.gameMode), "VehicleInfoObjects"), w.gameMode);
    for (auto& kv : mv.items) { Obj o = *(Obj*)kv.second; if (Alive(o)) out.push_back({o, false}); }
    if (w.garage) {
        MapView g(FindProp(ClassOf(w.garage), "StoredCars"), w.garage);
        for (auto& kv : g.items) {
            Obj o = *(Obj*)kv.second;
            if (Alive(o) && std::none_of(out.begin(), out.end(), [&](const Info& i) { return i.obj == o; })) out.push_back({o, true});
        }
    }
    return mv.ok;
}
static std::wstring CarId(Obj info) { FString s{}; return Get(info, "CarID", s) ? Str(s) : L""; }
static bool FindInfo(const World& w, const std::wstring& id, Info& out) {
    std::vector<Info> v; FindInfos(w, v);
    for (auto& i : v) if (CarId(i.obj) == id) { out = i; return true; }
    return false;
}

static std::wstring CarName(const World& w, Obj info, const std::wstring& id) {
    auto f = g_carNames.find(id);
    if (f != g_carNames.end()) return f->second;
    std::wstring r = id;
    static wchar_t sep[] = L" ";
    Call c(info, "GetVehicleDisplayName");
    c.in("Separator", FString{sep, 2, 2}).run();
    struct Text16 { uint64_t a, b; };
    Text16 t = c.out<Text16>("ReturnValue");
    if (c.ok && w.textLib) {
        Call s(w.textLib, "Conv_TextToString");
        s.in("InText", t).run();
        FString fs = s.out<FString>("ReturnValue");
        if (s.ok && fs.num > 1) r = Str(fs);
    }
    return g_carNames[id] = r;
}
static bool Location(Obj actor, FVector& v) {
    Call c(actor, "K2_GetActorLocation"); c.run(); v = c.out<FVector>("ReturnValue"); return c.ok;
}
static double VehicleValue(Obj info) {
    Call c(info, "GetVehicleAdjustedPrice"); c.run(); double v = c.out<double>("Value"); return c.ok ? v : 0;
}
// Member of the vehicle's model data (ModelPresetInfo)
static Obj PresetField(Obj info, const char* name, uint8_t*& base) {
    Obj p = FindProp(ClassOf(info), "ModelPresetInfo"), st = p ? at<Obj>(p, g_ext) : nullptr;
    base = p ? info + PropOff(p) : nullptr;
    return st ? FindProp(st, name, true) : nullptr;
}
static bool PresetBool(Obj info, const char* name) { uint8_t* b; Obj p = PresetField(info, name, b); return p && BoolGet(p, b); }
static double TankCapacity(Obj info) { uint8_t* b; Obj p = PresetField(info, "FuelTankCapacity", b); return p && PropSize(p) == 8 ? *(double*)(b + PropOff(p)) : 0; }

// Tow truck and tow transporter
static bool IsServiceVehicle(const std::wstring& id, Obj veh) {
    return id == L"TowTruckBig" || (Alive(veh) && (IsAName(veh, "BP_NewVehicleTowTruckBase_C") || IsAName(veh, "BP_VehicleTowTruck_C")));
}

static Car Describe(const World& w, const Info& i, const FVector* player) {
    Obj info = i.obj, veh = nullptr; Car c;
    c.id = CarId(info); c.name = CarName(w, info, c.id); c.lock = LockReason(i); c.garage = i.garage;
    Get(info, "Vehicle", veh);
    c.service = IsServiceVehicle(c.id, veh);
    Get(info, "ProductionYear", c.year); Get(info, "CurrentMileage", c.km);
    Get(info, "CurrentDirtValue", c.paint); Get(info, "CurrentRustValue", c.body);
    GetBool(info, "CarplateCleaned", c.plate);
    Call s(info, "GetVehicleScore"); s.run(); c.rating = s.out<double>("Score");
    c.value = VehicleValue(info);
    double cap = TankCapacity(info), fuel = 0;
    if (i.garage) Get(info, "GarageEntryFuel", fuel); else if (Alive(veh)) Get(veh, "Fuel", fuel);
    c.fuel = cap > 0 ? std::min(1.0, fuel / cap) : 0;
    std::vector<Part> parts; std::string err; double sum = 0;
    if (ReadParts(info, parts, err)) {
        for (auto& p : parts) {
            sum += p.installed ? p.durability : 0;
            if (StockPart(p.slot)) { c.slots++; if (p.installed) { c.race += EndsWith(p.id, "Race"); c.sport += EndsWith(p.id, "Sport"); } }
        }
        c.parts = parts.empty() ? 0 : sum / parts.size();
    }
    // Same weights as the game's rating, but without mileage and photos, which no repair can change.
    // Service vehicles keep their plates, so plates do not count for them.
    double plates = c.service ? 0 : 0.3;
    c.condition = (c.paint + 2 * c.body + 4 * c.parts + (c.plate ? plates : 0)) / (7 + plates);
    FVector v;
    if (player && !i.garage && Alive(veh) && Location(veh, v))
        c.dist = std::sqrt((v.x - player->x) * (v.x - player->x) + (v.y - player->y) * (v.y - player->y) + (v.z - player->z) * (v.z - player->z)) / 100.0;
    return c;
}

static Obj PlayerPawn(const World& w) {
    if (!w.gameplay) return nullptr;
    Call c(w.gameplay, "GetPlayerPawn");
    c.in("WorldContextObject", w.gameMode).in("PlayerIndex", (int32_t)0).run();
    Obj pawn = c.out<Obj>("ReturnValue");
    return c.ok && Alive(pawn) ? pawn : nullptr;
}

static Snapshot TakeSnapshot() {
    Snapshot r; World w;
    if (!FindWorld(w, r.err)) return r;
    r.dlc = HasTuningDlc(w);
    FVector pos; Obj pawn = PlayerPawn(w); bool havePos = pawn && Location(pawn, pos);
    std::vector<Info> infos;
    if (!FindInfos(w, infos)) { r.err = "Vehicle list not readable"; return r; }
    for (auto& i : infos) {
        bool owned = false; GetBool(i.obj, "PlayerOwned", owned);
        if (owned) r.cars.push_back(Describe(w, i, havePos ? &pos : nullptr));      // market offers are not listed at all
    }
    auto rank = [](const Car& c) { return c.lock != L_FREE ? 3 : c.service ? 2 : c.garage ? 1 : 0; };
    std::stable_sort(r.cars.begin(), r.cars.end(), [&](const Car& a, const Car& b) {
        if (rank(a) != rank(b)) return rank(a) < rank(b);
        double x = a.dist < 0 ? 1e18 : a.dist, y = b.dist < 0 ? 1e18 : b.dist; return x < y; });
    return r;
}

// ------------------------------------------------------------------ Changing vehicles
struct Result {
    enum Kind { UNCHANGED, DONE, PARTIAL, LOCKED, FAILED } kind = UNCHANGED;
    Lock lock = L_FREE;
    bool noParts = false, washLater = false;      // washLater: garage car, paint follows once it is on the map
    double before = 0, after = 0;                 // vehicle value
    std::string err;
};

// The dirt of a parked garage vehicle only exists as image files. Replaces them with the masks the game
// itself stores for a clean vehicle: mask 1 = dirt and polish (all zero), mask 2 = rust (only alpha set).
static bool WriteMask(const std::wstring& path, uint8_t alpha) {
    static std::string clean[2]; std::string& data = clean[alpha != 0];
    if (data.empty()) data = png::Uniform(2048, 0, 0, 0, alpha);
    std::wstring tmp = path + L".tmp";
    FILE* f = _wfopen(tmp.c_str(), L"wb"); if (!f) return false;
    bool ok = fwrite(data.data(), 1, data.size(), f) == data.size(); ok = fclose(f) == 0 && ok;
    return ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}
static bool CleanGarageMasks(const World& w, const std::wstring& id, bool wash, bool body) {
    Call c(w.garage, "GetFilepathForMaskSave");
    c.in("CarID", FString{id.c_str(), (int)id.size() + 1, (int)id.size() + 1}).run();
    FString s = c.out<FString>("Path");
    if (!c.ok) { Log("  ERROR %s", c.err.c_str()); return false; }
    std::vector<std::wstring> tries{Str(s)};                                 // may be relative to the game's program folder
    wchar_t b[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, b, MAX_PATH);
    std::wstring exe(b, n); tries.push_back(exe.substr(0, exe.find_last_of(L'\\') + 1) + Str(s));
    n = GetEnvironmentVariableW(L"LOCALAPPDATA", b, MAX_PATH);
    std::wstring file = Str(s); size_t cut = file.find_last_of(L"/\\"); if (cut != std::wstring::npos) file = file.substr(cut + 1);
    tries.push_back(std::wstring(b, n) + L"\\CarDealerSimulator\\Saved\\WashableMasks\\" + file);
    for (auto& p : tries) {
        if (GetFileAttributesW((p + L"1.png").c_str()) == INVALID_FILE_ATTRIBUTES) continue;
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
    FString s{}; if (!Get(info, "GarageVehicleJsonData", s) || !s.data) return false;
    wchar_t* t = (wchar_t*)s.data; int depth = 0;
    for (int i = 0; i < s.num - 1; i++) {
        if (t[i] == L'{' || t[i] == L'[') depth++;
        else if (t[i] == L'}' || t[i] == L']') depth--;
        else if (t[i] == L'"') {
            int k = i + 1; while (k < s.num - 1 && t[k] != L'"') k += t[k] == L'\\' ? 2 : 1;
            if (depth == 1 && k - i == 5 && !_wcsnicmp(t + i, L"\"fuel\":", 7)) {
                int a = i + 7, e = a; while (e < s.num - 1 && wcschr(L"0123456789.+-eE", t[e])) e++;
                std::wstring v = std::to_wstring((int)cap); if ((int)v.size() > e - a) v.assign(e - a, L'9');
                if (e == a) return false;
                for (int j = 0; j < e - a; j++) t[a + j] = j < (int)v.size() ? v[j] : L' ';
                Set(info, "GarageEntryFuel", cap); return true;
            }
            i = k;
        }
    }
    return false;
}

static Result Improve(const std::wstring& id, const Options& o) {
    Result r; World w; Info inf{};
    if (!FindWorld(w, r.err)) { r.kind = Result::FAILED; return r; }
    if (!FindInfo(w, id, inf)) { r.kind = Result::FAILED; r.err = "Vehicle no longer exists"; return r; }
    Obj info = inf.obj;
    r.lock = LockReason(inf);                                                // checked right before every change
    if (r.lock != L_FREE) { r.kind = Result::LOCKED; Log("  skipped: %s", LockText(r.lock)); return r; }
    if (o.parts >= PARTS_SPORT && !HasTuningDlc(w)) { r.kind = Result::FAILED; r.err = "Sport and race parts need the tuning DLC"; return r; }

    std::vector<std::string> errs; bool changed = false;
    auto run = [&](Call&& c) { if (!c.run()) { errs.push_back(c.err); Log("  ERROR %s", c.err.c_str()); return false; } changed = true; return true; };
    Obj veh = nullptr, wash = nullptr;
    if (!inf.garage) { Get(info, "Vehicle", veh); Get(info, "WashableVehicle", wash); }
    r.before = VehicleValue(info);

    // --- Parts
    if (o.repair || o.parts != PARTS_KEEP) {
        bool can = PresetBool(info, "CanBeRepaired"); std::string err;
        std::vector<Part> parts;
        if (!can) { r.noParts = true; Log("  parts: the game does not allow repairs for this model"); }
        else if (!ReadParts(info, parts, err)) { errs.push_back(err); Log("  ERROR %s", err.c_str()); }
        else {
            for (auto& p : parts) {
                const char* stock = StockPart(p.slot);
                bool shield = !_stricmp(p.slot.c_str(), "Windshield");
                if (!o.repair && !stock) continue;                           // windshield and small parts only when repairing
                if (stock || shield) {
                    std::string want;
                    if (shield || o.parts == PARTS_KEEP) want = p.id != "None" ? p.id : p.initial != "None" ? p.initial : shield ? "Windshield" : stock;
                    else want = std::string(stock) + (o.parts == PARTS_SPORT ? "Sport" : o.parts == PARTS_RACE ? "Race" : "");
                    FName pid{0, 0};
                    if (!MakeName(w, want, pid)) { errs.push_back("Unknown part: " + want); Log("  ERROR unknown part: %s", want.c_str()); continue; }
                    // ServiceInstallation books the replacement into the vehicle value, exactly like a repair in the game.
                    bool replaced = !p.installed || p.durability < 0.999 || _stricmp(p.id.c_str(), want.c_str());
                    if (!run(std::move(Call(info, "InstallPartInSlot").in("PartName", p.slotName).in("PartId", pid).in("Installed", true)
                            .in("Durability", 1.0).in("ServiceInstallation", replaced).in("AssignInitialPartID", false)))) break;
                }
                if (!run(std::move(Call(info, "SetPartDurability").in("PartName", p.slotName).in("Durability", 1.0).in("Installed", true)))) break;
            }
            if (o.repair) {
                run(std::move(Call(info, "SetupFuses").in("AllowBrokenFuses", false)));
                run(std::move(Call(info, "SetupTirePressure").in("AllowLowTirePressure", false)));
                run(Call(info, "ClearExhaustHoles"));
                if (inf.garage) {                                            // no vehicle component here: refill the stored fluid levels
                    MapView fl(FindProp(ClassOf(info), "FluidsVehicleData"), info);
                    PartField f; if (fl.ok) f = PartLayout(fl.valProp);
                    if (f.ok) for (auto& kv : fl.items) *(double*)(kv.second + f.durability) = 1.0;
                } else {
                    Obj comp = nullptr;
                    if (Get(veh, "BP_CarPartAndVehicleComponent", comp) && Alive(comp))
                        for (uint8_t f = 0; f < 3; f++) run(std::move(Call(comp, "SetFluidDurability").in("FluidType", f).in("NewDurability", 1.0f)));
                    Call e(veh, "IsEngineIssue"); e.run();
                    if (e.ok && e.outBool("ReturnValue")) run(std::move(Call(veh, "SetEngineIssue").in("bNewState", false).in("bForceUpdate", true)));
                    Call h(veh, "HasRadiatorIssue"); h.run();
                    if (h.ok && h.outBool("ReturnValue")) run(std::move(Call(veh, "SetRadiatorIssue").in("NewIssue", false)));
                }
            }
        }
    }
    // --- License plates (like the plate kit in the game, but without using one up)
    bool clean = false;
    if (o.plates && !IsServiceVehicle(id, veh) && GetBool(info, "CarplateCleaned", clean) && !clean) {
        changed |= SetBool(info, "CarplateCleaned", true);
        if (!inf.garage) { run(Call(veh, "SetCarPlates")); run(Call(wash, "SetCarPlates")); }
    }
    // --- Bodywork first, then wash and polish
    double v = 0;
    bool rusty = o.body && Get(info, "CurrentRustValue", v) && v < 0.999, dirty = o.wash && Get(info, "CurrentDirtValue", v) && v < 0.999;
    if (inf.garage && (rusty || dirty)) {
        if (CleanGarageMasks(w, id, dirty, rusty)) {                         // same values the game sets for a new vehicle
            changed = true;
            if (dirty) { Set(info, "CurrentDirtValue", 1.0); Set(info, "CurWashValue", 0.5); Set(info, "CurPolishValue", 0.5); }
            if (rusty) Set(info, "CurrentRustValue", 1.0);
        } else r.washLater = true;
    }
    if (!inf.garage) {
        if (rusty) run(std::move(Call(info, "SetRustValue").in("RustValue", 1.0)));
        if (dirty) run(std::move(Call(info, "SetDirtValue").in("DirtValue", 1.0).in("WaxAndPolish", true)));
    }
    if (o.mileage && Get(info, "CurrentMileage", v) && v != 0) changed |= Set(info, "CurrentMileage", 0.0);

    // --- Fuel
    double cap = TankCapacity(info), fuel = 0;
    if (o.fuel && cap > 0) {
        if (inf.garage) { if (Get(info, "GarageEntryFuel", fuel) && fuel < cap - 0.5) { if (SetGarageFuel(info, cap)) changed = true; else Log("  garage fuel level not found"); } }
        else if (Get(veh, "Fuel", fuel) && fuel < cap - 0.5) run(std::move(Call(veh, "SetFuel").in("Fuel", cap).in("Index", (int32_t)0)));
    }

    r.after = VehicleValue(info);
    r.kind = !errs.empty() ? Result::PARTIAL : changed ? Result::DONE : Result::UNCHANGED;
    if (!errs.empty()) r.err = errs[0];
    Log("  %s, value %.0f -> %.0f%s", r.kind == Result::PARTIAL ? "partial" : changed ? "done" : "unchanged", r.before, r.after, r.washLater ? ", paint follows after leaving the garage" : "");
    return r;
}

// The game compares the rating between these two calls and shows its own notification if it went up.
static void ScoreCheck(const std::wstring& id, bool start) {
    World w; std::string err; Info i{};
    if (FindWorld(w, err) && FindInfo(w, id, i) && !i.garage && LockReason(i) == L_FREE) Call(i.obj, start ? "StartVehicleScoreCheck" : "EndVehicleScoreCheck").run();
}

// ------------------------------------------------------------------ Regular check (a few times per second)
struct PollIn { bool odometer = false; std::vector<std::wstring> pending; };
struct PollOut { bool ok = false; std::wstring current; std::vector<std::wstring> onMap; bool odometerActive = false; };

static PollOut Poll(const PollIn& in) {
    PollOut r; World w; std::string err;
    if (!FindWorld(w, err)) return r;
    r.ok = true;
    Obj pawn = PlayerPawn(w);
    if (pawn && IsAName(pawn, "BP_VehicleBase_C")) {                         // the player is sitting in a vehicle
        Obj info = nullptr; if (Get(pawn, "VehicleInfoObject", info) && Alive(info)) r.current = CarId(info);
    } else if (pawn && in.odometer && IsAName(pawn, "BP_OdometerFraud_C")) {
        // Odometer mini game. Wear is log10(resistance), and the resistance only builds up below the mileage
        // limit. A limit above the current mileage means no resistance and therefore no wear at all.
        const int32_t LIMIT = 2000000000;
        Obj info = nullptr, offer = nullptr, widget = nullptr; int32_t limit = 0; double wear = 0;
        if (Get(pawn, "VehicleObject", info) && Alive(info) && Get(info, "VehicleOffer", offer) && !offer &&
            Get(pawn, "CurrentOdometerMileageLimit", limit) && Get(pawn, "CurrentOdometerDurability", wear)) {
            r.odometerActive = true;
            if (limit != LIMIT || wear != 0) {
                Set(pawn, "CurrentOdometerMileageLimit", LIMIT); Set(pawn, "CurrentOdometerDurability", 0.0);
                if (Get(pawn, "WidgetInstance", widget) && Alive(widget)) Call(widget, "SetDuration").in("Duration", 0.0).run();
            }
        }
    }
    if (!in.pending.empty()) {                                               // garage cars waiting for their wash
        std::vector<Info> v; FindInfos(w, v);
        for (auto& i : v) {
            if (i.garage || LockReason(i) != L_FREE) continue;
            std::wstring id = CarId(i.obj);
            if (std::find(in.pending.begin(), in.pending.end(), id) == in.pending.end()) continue;
            Obj wash = nullptr, act = nullptr; bool loaded = false;
            if (Get(i.obj, "WashableVehicle", wash) && Get(wash, "ActorWashing", act) && Alive(act) && GetBool(act, "MaskLoaded", loaded) && loaded) r.onMap.push_back(id);
        }
    }
    return r;
}

// ------------------------------------------------------------------ Diagnostics (read-only)
static void Diagnose(FILE* f) {
    World w; std::string err;
    bool ok = FindWorld(w, err);
    fprintf(f, "Module %p  objects %p  names %p  ProcessEvent %p  layout 0x%x\n", (void*)GetModuleHandleW(nullptr), (void*)g_objs, (void*)g_names, (void*)g_processEvent, (unsigned)g_ext);
    if (!ok) { fprintf(f, "ERROR: %s\n", err.c_str()); fflush(f); return; }
    Obj pawn = PlayerPawn(w);
    fprintf(f, "Objects %d, game mode %s, garage %d, tuning DLC %d, language %s, player %s\n", NumObjs(), NameStr(NameOf(w.gameMode)).c_str(), w.garage != nullptr,
            HasTuningDlc(w), A(GameLanguage()).c_str(), pawn ? NameStr(NameOf(ClassOf(pawn))).c_str() : "-"); fflush(f);
    std::vector<Info> infos; FindInfos(w, infos);
    fprintf(f, "Vehicles in total %d\n", (int)infos.size()); fflush(f);
    bool checked = false;
    for (auto& i : infos) {
        bool owned = false; GetBool(i.obj, "PlayerOwned", owned); if (!owned) continue;
        Car c = Describe(w, i, nullptr);
        fprintf(f, "\n%s | %s | %s%s%s | condition %.3f rating %.3f paint %.3f body %.3f parts %.3f plates %d km %.0f value %.0f\n", A(c.id).c_str(), A(c.name).c_str(),
                LockText(c.lock), c.garage ? ", garage" : "", c.service ? ", service vehicle" : "", c.condition, c.rating, c.paint, c.body, c.parts, c.plate, c.km, c.value);
        double lim = 0, wear = 0; Get(i.obj, "OdometerMileageLimit", lim); Get(i.obj, "OdometerDurability", wear);
        fprintf(f, "  odometer limit %.0f wear %.3f\n", lim, wear);
        std::vector<Part> parts; if (!ReadParts(i.obj, parts, err)) fprintf(f, "  %s\n", err.c_str());
        for (auto& p : parts) if (StockPart(p.slot) || !p.installed || p.durability < 0.999)
            fprintf(f, "  %-16s %-26s %-32s initial %-28s installed %d  %.2f\n", p.map.c_str(), p.slot.c_str(), p.id.c_str(), p.initial.c_str(), p.installed, p.durability);
        Obj veh = nullptr, comp = nullptr, wash = nullptr; Get(i.obj, "Vehicle", veh);
        if (!checked && Alive(veh)) {
            checked = true; Get(i.obj, "WashableVehicle", wash); Get(veh, "BP_CarPartAndVehicleComponent", comp);
            const struct { Obj o; const char* n; } fn[] = {{i.obj, "InstallPartInSlot"}, {i.obj, "SetPartDurability"}, {i.obj, "SetupFuses"}, {i.obj, "SetupTirePressure"}, {i.obj, "ClearExhaustHoles"},
                {i.obj, "SetRustValue"}, {i.obj, "SetDirtValue"}, {i.obj, "GetVehicleAdjustedPrice"}, {i.obj, "StartVehicleScoreCheck"}, {i.obj, "EndVehicleScoreCheck"}, {veh, "SetCarPlates"},
                {wash, "SetCarPlates"}, {comp, "SetFluidDurability"}, {veh, "SetEngineIssue"}, {veh, "SetRadiatorIssue"}};
            for (auto& x : fn) { Call t(x.o, x.n); fprintf(f, "  function %-26s %s\n", x.n, t.ok ? "ok" : t.err.c_str()); }
        }
        fflush(f);
    }
}
}  // namespace game
