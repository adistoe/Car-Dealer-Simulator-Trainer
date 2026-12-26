#include "game/repair.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "game/png.h"
#include "game/vehicles.h"
#include "game/world.h"
#include "win/handles.h"

namespace game {

// The dirt of a parked garage vehicle only exists as image files. Replaces them with the masks the game
// itself stores for a clean vehicle: mask 1 = dirt and polish (all zero), mask 2 = rust (only alpha set).
static bool WriteMask(const std::wstring& path, uint8_t alpha) {
    static std::string clean[2];
    std::string& data = clean[alpha != 0];
    if (data.empty())
        data = png::Uniform(2048, 0, 0, 0, alpha);
    std::wstring tmp = path + L".tmp";
    win::File f(_wfopen(tmp.c_str(), L"wb"));
    if (!f)
        return false;
    bool ok = fwrite(data.data(), 1, data.size(), f.get()) == data.size();
    ok = fclose(f.release()) == 0 && ok;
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

std::map<std::wstring, ULONGLONG> g_wet;

bool PaintSettled(const std::wstring& id) {
    auto f = g_wet.find(id);
    return f == g_wet.end() || GetTickCount64() - f->second > 12000;
}

Result Improve(const std::wstring& id, const Options& o) {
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
                    bool replaced =
                        !p.installed || p.durability < 1 - 1e-9 || _stricmp(p.id.c_str(), want.c_str()) != 0;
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

void ScoreCheck(const std::wstring& id, bool start) {
    World w;
    std::string err;
    Info i{};
    if (FindWorld(w, err) && FindInfo(w, id, i) && !i.garage && LockReason(i) == L_FREE)
        Call(i.obj, start ? "StartVehicleScoreCheck" : "EndVehicleScoreCheck").run();
}

}  // namespace game
