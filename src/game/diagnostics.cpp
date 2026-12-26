#include "game/diagnostics.h"

#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "game/contracts.h"
#include "game/extras.h"
#include "game/negotiation.h"
#include "game/parking.h"
#include "game/snapshot.h"
#include "game/vehicles.h"
#include "game/world.h"

namespace game {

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
    if (size != 8 || a.num < 0 || a.num > 100 || !Readable(a.data, (size_t)a.num * 8))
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

void Diagnose(FILE* f) {
    World w;
    std::string err;
    bool ok = FindWorld(w, err);
    fprintf(f, "Module %p  objects %p  names %p  ProcessEvent %p  layout 0x%x\n", (void*)GetModuleHandleW(nullptr),
            (void*)g_engine.objects, (void*)g_engine.names, (void*)g_engine.processEvent, (unsigned)g_engine.typeData);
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
