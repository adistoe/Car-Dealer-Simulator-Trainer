// Spiellogik: Fahrzeuge auflisten und auf 100 % bringen.
// Aendert Fahrzeuge ausschliesslich ueber die eigenen Funktionen des Spiels.
#pragma once
#include "ue.h"
#include <cmath>
#include <algorithm>

namespace game {
using namespace ue;

enum PartsMode { PARTS_KEEP = 0, PARTS_BASE = 1, PARTS_SPORT = 2, PARTS_RACE = 3 };
struct Options { bool wash = true, body = true, repair = true, plates = true, mileage = false; int parts = PARTS_KEEP; };

struct Car {
    std::wstring id, name, lock;          // lock leer = darf bearbeitet werden
    int year = 0, race = 0, sport = 0, slots = 0;
    double score = 0, paint = 0, body = 0, parts = 0, km = 0, dist = -1;
    bool plate = false;
};
struct Snapshot { std::string err; std::vector<Car> cars; bool dlc = false; };

struct World { Obj gameMode = nullptr, dlcLib = nullptr, strLib = nullptr, textLib = nullptr, gameplay = nullptr; };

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
static const int NSLOTS = sizeof(SLOTS) / sizeof(SLOTS[0]);
static const char* PART_MAPS[] = {"EngineParts", "ClutchParts", "RadiatorParts", "ElectricParts", "ExhaustParts", "BrakesParts", "SuspentionParts", "MiscParts"};

static std::wstring W(const std::string& s) { return std::wstring(s.begin(), s.end()); }
static std::string A(const std::wstring& s) { std::string r; for (wchar_t c : s) r += c < 128 ? (char)c : '?'; return r; }
static std::wstring Str(const FString& s) { return s.data && s.num > 1 ? std::wstring(s.data, s.num - 1) : L""; }

static bool FindWorld(World& w, std::string& err) {
    if (!g_processEvent && !Init(err)) return false;
    static const struct { const char* n; Obj World::*m; } want[] = {
        {"Default__BFL_DLC_C", &World::dlcLib}, {"Default__KismetStringLibrary", &World::strLib},
        {"Default__KismetTextLibrary", &World::textLib}, {"Default__GameplayStatics", &World::gameplay}};
    std::unordered_map<Obj, bool> isGM;
    int n = NumObjs(), best = -1;
    for (int i = 0; i < n; i++) {
        uint8_t* it = ItemAt(i);
        if (!ItemAlive(it)) continue;
        Obj o = *(Obj*)it, c = ClassOf(o);
        if (!c) continue;
        if (at<uint32_t>(o, O_FLAGS) & 0x10) {                         // RF_ClassDefaultObject
            for (auto& x : want) if (NameIs(NameOf(o), x.n)) w.*(x.m) = o;
            continue;
        }
        auto f = isGM.find(c);
        bool gm = f != isGM.end() ? f->second : (isGM[c] = IsAName(o, "BP_GameMode_C"));
        if (!gm) continue;
        if (!g_ext) {
            Obj bp = FindProp(c, "IsActiveUpdateVehicleConditionSettings");
            if (!bp || !Calibrate(bp)) { err = "Feldlayout unbekannt (Spiel-Update?)"; return false; }
        }
        MapView mv(FindProp(c, "VehicleInfoObjects"), o);
        if (!mv.ok) { err = "Fahrzeugliste nicht lesbar (Spiel-Update?)"; return false; }
        if ((int)mv.items.size() > best) { best = (int)mv.items.size(); w.gameMode = o; }
    }
    if (!w.gameMode) { err = "Kein Spielstand geladen. Lade zuerst deinen Spielstand."; return false; }
    if (!w.strLib) { err = "KismetStringLibrary fehlt"; return false; }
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

static bool HasTuningDlc(const World& w) {
    if (!w.dlcLib) return false;
    Call c(w.dlcLib, "IsDLCavailable_EDLCType");
    c.in("DLC", (uint8_t)1).in("__WorldContext", w.gameMode).run();
    return c.ok && c.outBool("result") && c.ok;
}

// Warum ein Fahrzeug NICHT angeruehrt werden darf. Leer = erlaubt.
// Laesst sich eine Angabe nicht lesen, gilt das Fahrzeug als gesperrt.
static std::wstring LockReason(Obj info) {
    bool owned, svc, autom; Obj offer, veh, wash; FArray res;
    if (!GetBool(info, "PlayerOwned", owned) || !Get(info, "VehicleOffer", offer) || !Get(info, "ReservedBy", res) ||
        !Get(info, "Vehicle", veh) || !Get(info, "WashableVehicle", wash) || !GetBool(info, "Has Service Request", svc))
        return L"gesperrt: Status nicht lesbar";
    if (offer) return L"ZUM VERKAUF \u2013 gesperrt";
    if (!owned) return L"geh\u00F6rt dir nicht";
    if (svc) return L"Kundenfahrzeug \u2013 gesperrt";
    if (res.num != 0) return L"in Benutzung (Hebeb\u00FChne, Werkstatt \u2026)";
    if (!Alive(veh) || !Alive(wash)) return L"nicht auf der Karte (z. B. Garage)";
    if (!GetBool(veh, "VehicleAutomationIsAutomated", autom)) return L"gesperrt: Status nicht lesbar";
    if (autom) return L"wird gerade automatisch bewegt";
    return L"";
}

struct PartField { int durability = -1, id = -1, initial = -1; Obj installedProp = nullptr; bool ok = false; };
static PartField PartLayout(Obj valProp) {
    PartField f; Obj st = at<Obj>(valProp, g_ext);                     // FStructProperty::Struct
    if (!st) return f;
    Obj i = FindProp(st, "Installed", true), d = FindProp(st, "Durability", true), p = FindProp(st, "PartID", true), q = FindProp(st, "InitialPartID", true);
    if (!i || !d || !p || !q || PropSize(d) != 8 || PropSize(p) != 8) return f;
    f.installedProp = i; f.durability = PropOff(d); f.id = PropOff(p); f.initial = PropOff(q); f.ok = true;
    return f;
}
struct Part { std::string map, slot, id, initial; FName slotName; bool installed; double durability; };
static bool ReadParts(Obj info, std::vector<Part>& out, std::string& err) {
    for (const char* m : PART_MAPS) {
        MapView mv(FindProp(ClassOf(info), m), info);
        if (!mv.ok || PropSize(mv.keyProp) != 8) { err = std::string("Teileliste nicht lesbar: ") + m; return false; }
        PartField f = PartLayout(mv.valProp);
        if (!f.ok) { err = std::string("Teileaufbau unbekannt: ") + m; return false; }
        for (auto& kv : mv.items) {
            Part p; p.map = m; p.slotName = *(FName*)kv.first; p.slot = NameStr(p.slotName);
            p.id = NameStr(*(FName*)(kv.second + f.id)); p.initial = NameStr(*(FName*)(kv.second + f.initial));
            p.installed = BoolGet(f.installedProp, kv.second); p.durability = *(double*)(kv.second + f.durability);
            out.push_back(p);
        }
    }
    return true;
}
static const char* BasePart(const std::string& slot) {
    for (auto& s : SLOTS) if (!_stricmp(s.slot, slot.c_str())) return s.part;
    return nullptr;
}
static bool EndsWith(const std::string& s, const char* e) { size_t n = strlen(e); return s.size() >= n && !_stricmp(s.c_str() + s.size() - n, e); }

static bool FindInfos(const World& w, std::vector<Obj>& out) {
    MapView mv(FindProp(ClassOf(w.gameMode), "VehicleInfoObjects"), w.gameMode);
    for (auto& kv : mv.items) { Obj o = *(Obj*)kv.second; if (Alive(o)) out.push_back(o); }
    return mv.ok;
}
static std::wstring CarId(Obj info) { FString s{}; return Get(info, "CarID", s) ? Str(s) : L""; }

static std::wstring CarName(const World& w, Obj info, const std::wstring& id) {
    auto f = g_carNames.find(id);
    if (f != g_carNames.end()) return f->second;
    std::wstring r = L"Fahrzeug";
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

static Car Describe(const World& w, Obj info, const FVector* player) {
    Car c; c.id = CarId(info); c.name = CarName(w, info, c.id); c.lock = LockReason(info);
    Get(info, "ProductionYear", c.year); Get(info, "CurrentMileage", c.km);
    Get(info, "CurrentDirtValue", c.paint); Get(info, "CurrentRustValue", c.body);
    GetBool(info, "CarplateCleaned", c.plate);
    Call s(info, "GetVehicleScore"); s.run(); c.score = s.out<double>("Score");
    std::vector<Part> parts; std::string err; double sum = 0;
    if (ReadParts(info, parts, err)) {
        for (auto& p : parts) {
            sum += p.installed ? p.durability : 0;
            if (BasePart(p.slot)) { c.slots++; if (p.installed) { c.race += EndsWith(p.id, "Race"); c.sport += EndsWith(p.id, "Sport"); } }
        }
        c.parts = parts.empty() ? 0 : sum / parts.size();
    }
    Obj veh = nullptr; FVector v;
    if (player && Get(info, "Vehicle", veh) && Alive(veh) && Location(veh, v))
        c.dist = std::sqrt((v.x - player->x) * (v.x - player->x) + (v.y - player->y) * (v.y - player->y) + (v.z - player->z) * (v.z - player->z)) / 100.0;
    return c;
}

static Snapshot TakeSnapshot() {
    Snapshot r; World w;
    if (!FindWorld(w, r.err)) return r;
    r.dlc = HasTuningDlc(w);
    FVector pos; bool havePos = false;
    if (w.gameplay) {
        Call c(w.gameplay, "GetPlayerPawn");
        c.in("WorldContextObject", w.gameMode).in("PlayerIndex", (int32_t)0).run();
        Obj pawn = c.out<Obj>("ReturnValue");
        havePos = c.ok && Alive(pawn) && Location(pawn, pos);
    }
    std::vector<Obj> infos;
    if (!FindInfos(w, infos)) { r.err = "Fahrzeugliste nicht lesbar"; return r; }
    for (Obj i : infos) {
        bool owned = false; GetBool(i, "PlayerOwned", owned);
        if (owned) r.cars.push_back(Describe(w, i, havePos ? &pos : nullptr));   // Marktangebote gar nicht erst zeigen
    }
    std::stable_sort(r.cars.begin(), r.cars.end(), [](const Car& a, const Car& b) {
        if (a.lock.empty() != b.lock.empty()) return a.lock.empty();
        double x = a.dist < 0 ? 1e18 : a.dist, y = b.dist < 0 ? 1e18 : b.dist; return x < y; });
    return r;
}

struct Result { bool changed = false; std::wstring text; };

static Result Improve(const std::wstring& id, const Options& o) {
    Result r; World w; std::string err;
    if (!FindWorld(w, err)) { r.text = W(err); return r; }
    std::vector<Obj> infos; FindInfos(w, infos);
    Obj info = nullptr;
    for (Obj i : infos) if (CarId(i) == id) { info = i; break; }
    if (!info) { r.text = L"Fahrzeug nicht mehr vorhanden"; return r; }
    std::wstring lock = LockReason(info);                               // direkt vor der Aenderung pruefen
    if (!lock.empty()) { r.text = lock; Log("  uebersprungen: %s", A(lock).c_str()); return r; }
    if (o.parts >= PARTS_SPORT && !HasTuningDlc(w)) { r.text = L"Sport-/Race-Teile brauchen das Tuning-DLC"; return r; }

    std::vector<std::string> errs; bool noParts = false;
    auto run = [&](Call&& c) { if (!c.run()) { errs.push_back(c.err); Log("  FEHLER %s", c.err.c_str()); return false; } r.changed = true; return true; };
    Obj veh = nullptr, wash = nullptr;
    Get(info, "Vehicle", veh); Get(info, "WashableVehicle", wash);

    // --- Teile
    if (o.repair || o.parts != PARTS_KEEP) {
        bool can = false;
        Obj preset = FindProp(ClassOf(info), "ModelPresetInfo");
        if (preset) { Obj st = at<Obj>(preset, g_ext); Obj b = st ? FindProp(st, "CanBeRepaired", true) : nullptr; if (b) can = BoolGet(b, info + PropOff(preset)); }
        std::vector<Part> parts;
        if (!can) { noParts = true; Log("  Teile: dieses Modell kann laut Spiel nicht repariert werden"); }
        else if (!ReadParts(info, parts, err)) { errs.push_back(err); Log("  FEHLER %s", err.c_str()); }
        else {
            FName none{0, 0};
            for (auto& p : parts) {
                const char* base = BasePart(p.slot);
                bool shield = !_stricmp(p.slot.c_str(), "Windshield");
                if (base || shield) {
                    std::string want;
                    if (shield || o.parts == PARTS_KEEP) want = p.id != "None" ? p.id : p.initial != "None" ? p.initial : shield ? "Windshield" : base;
                    else want = std::string(base) + (o.parts == PARTS_SPORT ? "Sport" : o.parts == PARTS_RACE ? "Race" : "");
                    if (!o.repair && shield) continue;
                    FName pid = none;
                    if (!MakeName(w, want, pid)) { errs.push_back("Teil unbekannt: " + want); Log("  FEHLER Teil unbekannt: %s", want.c_str()); continue; }
                    if (!run(std::move(Call(info, "InstallPartInSlot").in("PartName", p.slotName).in("PartId", pid).in("Installed", true)
                            .in("Durability", 1.0).in("ServiceInstallation", false).in("AssignInitialPartID", false)))) break;
                } else if (!o.repair) continue;                         // Kleinteile nur beim Reparieren
                if (!run(std::move(Call(info, "SetPartDurability").in("PartName", p.slotName).in("Durability", 1.0).in("Installed", true)))) break;
            }
            if (o.repair) {
                run(std::move(Call(info, "SetupFuses").in("AllowBrokenFuses", false)));
                run(std::move(Call(info, "SetupTirePressure").in("AllowLowTirePressure", false)));
                run(Call(info, "ClearExhaustHoles"));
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
    // --- Kennzeichen (wie der Kennzeichen-Satz im Spiel, nur ohne Verbrauch)
    if (o.plates && !IsAName(veh, "BP_NewVehicleTowTruckBase_C")) {
        bool clean = false;
        if (GetBool(info, "CarplateCleaned", clean) && !clean) {
            SetBool(info, "CarplateCleaned", true);
            run(Call(veh, "SetCarPlates"));
            run(Call(wash, "SetCarPlates"));
        }
    }
    // --- Karosserie zuerst, dann waschen und polieren (so arbeiten auch die Mitarbeiter im Spiel)
    double v = 0;
    if (o.body && Get(info, "CurrentRustValue", v) && v < 0.999) run(std::move(Call(info, "SetRustValue").in("RustValue", 1.0)));
    if (o.wash && Get(info, "CurrentDirtValue", v) && v < 0.999) run(std::move(Call(info, "SetDirtValue").in("DirtValue", 1.0).in("WaxAndPolish", true)));
    if (o.mileage && Set(info, "CurrentMileage", 0.0)) r.changed = true;

    if (errs.empty()) r.text = std::wstring(r.changed ? L"fertig" : L"war schon fertig") + (noParts ? L" (Teile bei diesem Modell nicht m\u00F6glich)" : L"");
    else { r.text = L"teilweise: " + W(errs[0]); }
    Log("  Ergebnis: %s", A(r.text).c_str());
    return r;
}

// Diagnose: nur lesen
static void Diagnose(FILE* f) {
    World w; std::string err;
    bool ok = FindWorld(w, err);
    fprintf(f, "Modul %p  Objekte %p  Namen %p  ProcessEvent %p  Layout 0x%x\n", (void*)GetModuleHandleW(nullptr), (void*)g_objs, (void*)g_names, (void*)g_processEvent, (unsigned)g_ext);
    if (!ok) { fprintf(f, "FEHLER: %s\n", err.c_str()); fflush(f); return; }
    fprintf(f, "Anzahl Objekte %d, GameMode %s, Tuning-DLC %d\n", NumObjs(), NameStr(NameOf(w.gameMode)).c_str(), HasTuningDlc(w)); fflush(f);
    std::vector<Obj> infos; FindInfos(w, infos);
    fprintf(f, "Fahrzeuge gesamt %d\n", (int)infos.size()); fflush(f);
    bool checked = false;
    for (Obj i : infos) {
        bool owned = false; GetBool(i, "PlayerOwned", owned); if (!owned) continue;
        Car c = Describe(w, i, nullptr);
        fprintf(f, "\n%s | %s | Sperre: %s | Zustand %.3f Lack %.3f Karosserie %.3f Teile %.3f Kennzeichen %d km %.0f\n", A(c.id).c_str(), A(c.name).c_str(),
                c.lock.empty() ? "-" : A(c.lock).c_str(), c.score, c.paint, c.body, c.parts, c.plate, c.km);
        std::vector<Part> parts; if (!ReadParts(i, parts, err)) fprintf(f, "  %s\n", err.c_str());
        for (auto& p : parts) fprintf(f, "  %-16s %-22s %-32s urspr. %-28s eingebaut %d  %.2f\n", p.map.c_str(), p.slot.c_str(), p.id.c_str(), p.initial.c_str(), p.installed, p.durability);
        Obj veh = nullptr; Get(i, "Vehicle", veh); Obj comp = nullptr;
        if (!checked && Alive(veh)) {
            checked = true; Obj wash = nullptr; Get(i, "WashableVehicle", wash); Get(veh, "BP_CarPartAndVehicleComponent", comp);
            const struct { Obj o; const char* n; } fn[] = {{i, "InstallPartInSlot"}, {i, "SetPartDurability"}, {i, "SetupFuses"}, {i, "SetupTirePressure"}, {i, "ClearExhaustHoles"},
                {i, "SetRustValue"}, {i, "SetDirtValue"}, {veh, "SetCarPlates"}, {wash, "SetCarPlates"}, {comp, "SetFluidDurability"}, {veh, "SetEngineIssue"}, {veh, "SetRadiatorIssue"}};
            for (auto& x : fn) { Call t(x.o, x.n); fprintf(f, "  Funktion %-22s %s\n", x.n, t.ok ? "ok" : t.err.c_str()); }
        }
        fflush(f);
    }
}
}  // namespace game
