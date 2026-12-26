#include "game/showroom.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "game/negotiation.h"
#include "game/parking.h"
#include "game/vehicles.h"
#include "game/world.h"

namespace game {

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

void ShowroomTick(const World& w, const ShowIn& in, std::wstring& moved) {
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

}  // namespace game
