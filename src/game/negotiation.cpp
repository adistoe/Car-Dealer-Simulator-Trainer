#include "game/negotiation.h"

#include <algorithm>
#include <cstdint>

#include "game/world.h"

namespace game {

// factor 1 = like in the game, larger = that many times the usual range, 0 = every price is accepted. Offers the
// customer would turn down are placed a second time with a matching limit, so the game itself accepts them.
struct Deal {
    Weak widget;
    int attempts = 0;
    double first = 0;
};

static Deal g_deal;

static bool BuyAllowed(double offer, double initial, double minimal, double f) {
    return offer >= 1 && (f <= 0 || offer >= initial - f * std::max(initial - minimal, 0.0) - 0.5);
}

static bool SellAllowed(double offer, double first, double asked, double f) {
    return offer >= 1 && (f <= 0 || offer <= first + f * std::max(asked - first, first * 0.1) + 0.5);
}

void TalkTick(const World& w, double f, bool buying, bool selling, NegotiationOut& out) {
    Obj pawn = PlayerPawn(w), pc = nullptr, hud = nullptr;
    FArray list{};
    if (!pawn || !Get(pawn, "Controller", pc) || !Alive(pc) || !Get(pc, "MyHUD", hud) || !Alive(hud) ||
        !Get(hud, "LayeredWidgets", list))
        return;
    for (int i = 0; i < list.num && i < 64; i++) {
        Obj wd = ((Obj*)list.data)[i], comp = nullptr;
        if (!Alive(wd))
            continue;
        bool buy = IsAName(wd, "WBP_NegotiationBuyWidget_C");
        if (!buy && !IsAName(wd, "WBP_NegotiationSellWidgetNew_C") && !IsAName(wd, "WBP_NegotiationTradeWidget_C"))
            continue;
        int att = 0;
        double last = 0, npc = 0;
        if (!Get(wd, "NegotiationComp", comp) || !Alive(comp) || !Get(comp, "PlayerAttempts", att) ||
            !Get(comp, "LastPlayerOffer", last) || !Get(comp, buy ? "CurrentPrice" : "NpcOffer", npc))
            continue;
        out.open = true;
        if (g_deal.widget.o != wd || !g_deal.widget.alive()) {
            g_deal.widget.set(wd);
            g_deal.attempts = att;
            g_deal.first = npc;
            return;
        }
        bool placed = att < g_deal.attempts;
        g_deal.attempts = att;
        if (!placed || last < 1 || !(buy ? buying : selling))
            return;
        if (buy) {
            double initial = 0, minimal = 0, tol = 0;
            if (npc <= last + 0.5 || !Get(comp, "InitialPrice", initial) || !Get(comp, "MinimalPrice", minimal) ||
                !Get(comp, "TolerancePrice", tol) || !BuyAllowed(last, initial, minimal, f))
                return;
            Set(comp, "TolerancePrice", std::min(tol, last - 1));
            Set(comp, "CurrentPrice", last);
            Set(comp, "LastPlayerOffer", last - 1);
            Set(comp, "PlayerAttempts", att + 1);
            Call c(comp, "PlacePriceOffer");
            c.in("Offer", (int32_t)last).run();
            Set(comp, "TolerancePrice", tol);
        } else {
            double asked = 0, cap = 0;
            if (npc >= last - 0.5 || !Get(comp, "StartingValue", asked) || !Get(comp, "NPCmoneyCAP", cap) ||
                !SellAllowed(last, g_deal.first, asked, f))
                return;
            if (cap < last)
                Set(comp, "NPCmoneyCAP", last);
            Set(comp, "NpcOffer", last);
            Set(comp, "PlayerAttempts", att + 1);
            Call c(comp, "PlacePriceOfferSell");
            c.in("Offer", (int32_t)last).run();
        }
        Get(comp, "PlayerAttempts", g_deal.attempts);
        out.accepted++;
        out.price = last;
        Log("negotiation: %s for %.0f accepted (customer wanted %.0f)", buy ? "buying" : "selling", last, npc);
        return;
    }
}

Obj ArrayStruct(Obj prop, int& size) {
    for (int off : {0, 8}) {
        Obj in = at<Obj>(prop, g_engine.typeData + off);
        if ((uintptr_t)in < 0x10000 || ((uintptr_t)in & 7) || !Readable(in, g_engine.typeData + 8) ||
            at<uint32_t>(in, P_NAME) != at<uint32_t>(prop, P_NAME))
            continue;
        size = PropSize(in);
        return at<Obj>(in, g_engine.typeData);
    }
    return nullptr;
}

void OnlineTick(const World& w, double f, bool buying, bool selling, NegotiationOut& out) {
    Obj on = nullptr;
    if (!Get(w.gameMode, "BPC_OnlineNegotiations", on) || !Alive(on))
        return;
    for (bool buy : {true, false}) {
        if (!(buy ? buying : selling))
            continue;
        Rows r(FindProp(ClassOf(on), buy ? "OnlinePurchaseNegotiations" : "OnlineSellingNegotiations"), on);
        for (int i = 0; i < r.num; i++) {
            uint8_t* status = r.field<uint8_t>(i, "OnlineNegotiationStatus");
            if (!status || *status != 1)
                continue;  // 1 = waiting for the customer's reply
            double *client = r.field<double>(i, "ClientLastOfferPrice"),
                   *mine = r.field<double>(i, "PlayerLastOfferPrice"), *initial = r.field<double>(i, "InitialPrice"),
                   *minimal = r.field<double>(i, "MinimalPrice"), *tol = r.field<double>(i, "TolerancePrice");
            int32_t* att = r.field<int32_t>(i, "NegotiationAttemptCount");
            Rows m(FindProp(r.type, "Messages", true), r.data + (size_t)i * r.size);
            if (!client || !mine || !initial || !minimal || !tol || !att || !m.num)
                continue;
            uint8_t *who = m.field<uint8_t>(m.num - 1, "Sender"), *who0 = m.field<uint8_t>(0, "Sender");
            double *price = m.field<double>(m.num - 1, "OfferPrice"), *price0 = m.field<double>(0, "OfferPrice");
            if (!who || !who0 || !price || !price0 || *who != 0)
                continue;  // the last message has to be the player's offer
            double offer = *price, was = *client;
            if (buy) {
                if (was <= offer + 0.5 || !BuyAllowed(offer, *initial, *minimal, f))
                    continue;
                *tol = std::min(*tol, offer - 1);
                *mine = *att > 1 ? offer - 1 : offer;
            } else if (was >= offer - 0.5 || !SellAllowed(offer, *who0 == 1 ? *price0 : was, *initial, f))
                continue;
            *client = offer;
            out.accepted++;
            out.price = offer;
            Log("online negotiation: %s for %.0f will be accepted (customer wanted %.0f)", buy ? "buying" : "selling",
                offer, was);
        }
    }
}

}  // namespace game
