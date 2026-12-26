#include "game/extras.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "game/area_loading.h"
#include "game/safes.h"
#include "game/world.h"

namespace game {

struct WashTool {
    Weak tool;
    std::vector<int32_t> original, written;  // strength per water jet
};

static WashTool g_wash;

// Changed values are remembered so that they can be put back when an option is switched off or the mod is unloaded
struct Tuned {
    Weak obj;
    std::string prop;
    double original, written;
};

static std::vector<Tuned> g_tuned;

bool ReadNumber(Obj o, const char* n, double& v) {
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

bool Tune(Obj o, const char* prop, double factor) {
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

void Untune(const char* prop) {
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

FArray* WashStrength(Obj tool) {
    Obj p = FindProp(ClassOf(tool), "VectorsLenghts");
    return p && PropSize(p) == 16 ? (FArray*)(tool + PropOff(p)) : nullptr;
}

static void WashOff() {
    if (g_wash.tool.alive()) {
        FArray* a = WashStrength(g_wash.tool.o);
        if (a && a->num == (int)g_wash.written.size() && a->num &&
            !memcmp(a->data, g_wash.written.data(), (size_t)a->num * 4))
            memcpy(a->data, g_wash.original.data(), (size_t)a->num * 4);
    }
    g_wash.tool = Weak();
    g_wash.original.clear();
    g_wash.written.clear();
}

Obj Economy(const World& w) {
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

bool SetMoney(double target, std::string& err) {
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

void ExtrasTick(const World& w, Obj pawn, const Extras& x, double& money) {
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
    if (g_wash.tool.o && (!washing || g_wash.tool.o != tool))
        WashOff();
    if (washing && !g_wash.tool.o) {
        FArray* a = WashStrength(tool);
        if (a && a->data && a->num > 0 && a->num < 10000) {
            int32_t* v = (int32_t*)a->data;
            g_wash.original.assign(v, v + a->num);
            g_wash.written = g_wash.original;
            for (auto& n : g_wash.written)
                n = std::max(n, 64) * 10;
            memcpy(v, g_wash.written.data(), (size_t)a->num * 4);
            g_wash.tool.set(tool);
        }
    }
}

void ExtrasOff() {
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

}  // namespace game
