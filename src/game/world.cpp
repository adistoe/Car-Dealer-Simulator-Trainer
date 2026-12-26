#include "game/world.h"

#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>

namespace game {

const char* LockText(Lock l) {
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

void (*Log)(const char* fmt, ...);
static std::map<std::string, FName> g_nameCache;
std::map<std::wstring, std::wstring> g_carNames;

std::wstring W(const std::string& s) {
    return std::wstring(s.begin(), s.end());
}

std::string A(const std::wstring& s) {
    std::string r;
    for (wchar_t c : s)
        r += c < 128 ? (char)c : '?';
    return r;
}

std::wstring Str(const FString& s) {
    return s.data && s.num > 1 ? std::wstring(s.data, s.num - 1) : L"";
}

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

bool FindWorld(World& w, std::string& err) {
    if (!g_engine.processEvent && !Init(err))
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
        if (!g_engine.typeData) {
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

bool MakeName(const World& w, const std::string& s, FName& out) {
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
    if (!c.ok || _stricmp(NameStr(out).c_str(), s.c_str()) != 0)
        return false;
    g_nameCache[s] = out;
    return true;
}

bool HasDlc(const World& w, uint8_t type) {
    if (!w.dlcLib)
        return false;
    Call c(w.dlcLib, "IsDLCavailable_EDLCType");
    c.in("DLC", type).in("__WorldContext", w.gameMode).run();
    return c.ok && c.outBool("result") && c.ok;
}

bool HasTuningDlc(const World& w) {
    return HasDlc(w, 1);
}

std::wstring GameLanguage() {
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

Tracker g_track;

bool Location(Obj actor, FVector& v) {
    Call c(actor, "K2_GetActorLocation");
    c.run();
    v = c.out<FVector>("ReturnValue");
    return c.ok;
}

Obj PlayerPawn(const World& w) {
    if (!w.gameplay)
        return nullptr;
    Call c(w.gameplay, "GetPlayerPawn");
    c.in("WorldContextObject", w.gameMode).in("PlayerIndex", (int32_t)0).run();
    Obj pawn = c.out<Obj>("ReturnValue");
    return c.ok && Alive(pawn) ? pawn : nullptr;
}

bool Rotation(Obj actor, FRotator& r) {
    Call c(actor, "K2_GetActorRotation");
    c.run();
    r = c.out<FRotator>("ReturnValue");
    return c.ok;
}

Obj FindClass(const char* name) {  // also finds the classes of blueprints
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

}  // namespace game
