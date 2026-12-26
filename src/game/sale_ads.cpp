#include "game/sale_ads.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "game/parking.h"
#include "game/vehicles.h"
#include "game/world.h"

namespace game {

static const double RANGE_MIN[RANGES] = {0.6, 0.4, 0.25,
                                         0.01};  // where the bar in the ad changes its color; at 0 nobody is interested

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

bool Negotiating(const World& w) {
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
        g_engine.processEvent(who, f, buf.data());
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

Result PutUpForSale(const std::wstring& id, const SaleOptions& o, bool edit, SaleNeed& need, double& price) {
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
    list.reserve(paths.size());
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

Result TakeOffSale(const std::wstring& id, SaleNeed& need) {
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

void NextForSale(const World& w, const std::vector<std::pair<std::wstring, bool>>& ids,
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

}  // namespace game
