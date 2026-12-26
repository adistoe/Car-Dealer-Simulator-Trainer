#include "game/auto_sell.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "game/negotiation.h"
#include "game/vehicles.h"
#include "game/world.h"

namespace game {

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

bool MenuOpen(Obj pc) {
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

void SellTick(const World& w, const SellIn& in, std::vector<Sale>& out) {
    Obj pawn = PlayerPawn(w), pc = nullptr;
    if (!pawn || !Get(pawn, "Controller", pc) || !Alive(pc) || MenuOpen(pc))
        return;  // not while the player uses a menu, the tablet or the computer
    if (in.onsite && SellOnSite(w, pc, pawn, in, out))
        return;
    if (in.online)
        SellOnline(w, pawn, in, out);
}

}  // namespace game
