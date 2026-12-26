#include "game/contracts.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "game/extras.h"
#include "game/negotiation.h"
#include "game/world.h"

namespace game {

static const int DEAL_DAYS[DEALS] = {7, 14, 7, 7, 7};

struct DealWatch {
    Weak eco;
    int64_t now = 0, end[DEALS] = {};
};

static DealWatch g_deals;

bool GameNow(Obj eco, int64_t& now) {
    int64_t t = 0;
    int32_t day = 0;
    bool loaded = false;
    if (!eco || !GetBool(eco, "Loaded", loaded) || !loaded || !Get(eco, "GameDateTime", t) ||
        !Get(eco, "DayCounter", day) || t < 0)
        return false;
    now = day * DAY + t % DAY;
    return true;  // same as GetGameTime_Normalized
}

template <class T>
static T* Member(Obj o, const char* prop, const char* name) {
    Obj p = FindProp(ClassOf(o), prop), st = p ? at<Obj>(p, g_engine.typeData) : nullptr,
        f = st ? FindProp(st, name, true) : nullptr;
    return f && PropSize(f) == (int)sizeof(T) ? (T*)(o + PropOff(p) + PropOff(f)) : nullptr;
}

Obj DealObj(int k) {
    const Weak& x = g_track.deals[k == DEAL_WHOLESALE || k == DEAL_B2B ? 0 : k - 1];
    return x.alive() ? x.o : nullptr;
}

static bool AskBool(Obj o, const char* fn, const char* out) {
    Call c(o, fn);
    c.run();
    Obj p = c.param(out);
    return p && BoolGet(p, c.mem());
}

// All of these write the end of the offer; the pawn shop counts in whole days and opens at 7.
static bool DealEnd(int k, Obj o, int64_t& end) {
    if (k == DEAL_JUNK) {
        int64_t t = 0;
        if (!Get(o, "LastOfferCreateTime", t))
            return false;
        end = t + 7 * DAY;
        return true;
    }
    if (k == DEAL_PAWN) {
        int32_t last = 0, step = 0;
        if (!Get(o, "LastRequestRefreshDay", last) || !Get(o, "RefreshRequestIntervalDays", step))
            return false;
        end = (last + step) * DAY + 7 * HOUR;
        return true;
    }
    int64_t* e = Member<int64_t>(o,
                                 k == DEAL_WHOLESALE ? "Current Order Wholesale"
                                 : k == DEAL_B2B     ? "CurrentB2BContract"
                                                     : "CurrentAutofleetOffer",
                                 "EndDate");
    if (!e)
        return false;
    end = *e;
    return true;
}

static bool MoveDeal(int k, Obj o, int64_t end, int64_t now) {
    if (k == DEAL_JUNK)
        return Set(o, "LastOfferCreateTime", end - 7 * DAY);
    if (k == DEAL_PAWN) {
        int32_t last = 0, step = 0;
        if (!Get(o, "LastRequestRefreshDay", last) || !Get(o, "RefreshRequestIntervalDays", step))
            return false;
        int32_t next = (int32_t)(end / DAY) - step, days = next - last;
        if (!days || next < 1)
            return days == 0;
        Rows r(FindProp(ClassOf(o), "CurrentRequests"), o);  // accepted requests have an end date of their own
        for (int i = 0; i < r.num; i++) {
            uint8_t* s = r.field<uint8_t>(i, "RequestStatus");
            int64_t* e = r.field<int64_t>(i, "EndDate");
            if (s && e && *s == 1)
                *e = std::max(*e + days * DAY, now + HOUR);
        }
        return Set(o, "LastRequestRefreshDay", next);
    }
    int64_t* e = Member<int64_t>(o,
                                 k == DEAL_WHOLESALE ? "Current Order Wholesale"
                                 : k == DEAL_B2B     ? "CurrentB2BContract"
                                                     : "CurrentAutofleetOffer",
                                 "EndDate");
    if (!e)
        return false;
    *e = end;
    return true;
}

TimedOffer ReadDeal(int k, Obj eco, int64_t now) {
    TimedOffer d;
    Obj o = DealObj(k), owner = nullptr;
    int64_t end = 0;
    if (!o || !DealEnd(k, o, end))
        return d;
    if (k != DEAL_JUNK && (!Get(o, "Economy System", owner) || owner != eco))
        return d;  // belongs to another save
    d.found = true;
    d.left = end - now;
    if (k == DEAL_WHOLESALE || k == DEAL_B2B) {
        d.unlocked = AskBool(o, k == DEAL_WHOLESALE ? "HasEnoughLevel" : "HasEnoughLevelForB2BContracts", "Unlock");
        const char* s = k == DEAL_WHOLESALE ? "Current Order Wholesale" : "CurrentB2BContract";
        FArray* cars = Member<FArray>(o, s, "OrderArray");
        uint8_t* status = Member<uint8_t>(o, s, "OrderStatus");
        d.open = cars && status && cars->num > 0 && *status != 3;  // 3 = completed
        Obj del = g_track.deals[4].alive() ? g_track.deals[4].o : nullptr;
        if (del) {
            Call c(del, "GetActiveContractType");
            c.run();
            uint8_t t = c.out<uint8_t>("ReturnValue");
            d.busy = c.ok && t == (k == DEAL_WHOLESALE ? 1 : 2);
        }
        if (status && *status == 1)
            d.busy = true;  // 1 = the reward has not been collected yet
    } else if (k == DEAL_PAWN) {
        GetBool(o, "ReceivedTonyLombardoWelcomeMail", d.unlocked);
        Rows r(FindProp(ClassOf(o), "CurrentRequests"), o);
        for (int i = 0; i < r.num; i++)
            if (uint8_t* s = r.field<uint8_t>(i, "RequestStatus")) {
                d.open |= *s < 2;
                d.busy |= *s == 1;
            }
    } else {
        d.unlocked = k == DEAL_FLEET ? AskBool(o, "CheckIfAutofleetSystemUnlocked", "Unlocked")
                                     : AskBool(o, "IsJunkAppUnlocked", "Result");
        FArray* cars =
            Member<FArray>(o, k == DEAL_FLEET ? "CurrentAutofleetOffer" : "CurrentVehicleOffer", "CarsInOffer");
        d.open = cars && cars->num > 0;
        GetBool(o, k == DEAL_FLEET ? "bIsPurchaseTransportActive" : "bIsVehicleTransportActive", d.busy);
    }
    return d;
}

void DealTick(const World& w, bool hold, std::vector<TimedOffer>& out) {
    out.assign(DEALS, TimedOffer());
    int64_t now = 0;
    Obj eco = Economy(w);
    bool loaded = false;
    if (!GetBool(w.gameMode, "Loaded", loaded) || !loaded || !GameNow(eco, now)) {
        g_deals = DealWatch();
        return;
    }
    bool same = g_deals.eco.alive() && g_deals.eco.o == eco && now >= g_deals.now && now - g_deals.now <= 2 * DAY;
    for (int k = 0; k < DEALS; k++) {
        TimedOffer d = ReadDeal(k, eco, now);
        int64_t end = d.found ? d.left + now : 0;
        if (hold && same && d.found && d.open && d.unlocked &&
            end == g_deals.end[k]) {  // a different end means a new offer or another save
            int64_t to = k == DEAL_PAWN ? end + (now / DAY - g_deals.now / DAY) * DAY : end + now - g_deals.now;
            if (to != end && end > g_deals.now && MoveDeal(k, DealObj(k), to, now)) {
                DealEnd(k, DealObj(k), end);
                d.left = end - now;
            }
        }
        g_deals.end[k] = end;
        out[k] = d;
    }
    g_deals.eco.set(eco);
    g_deals.now = now;
}

bool ChangeDeal(int k, int what, std::string& err) {
    World w;
    int64_t now = 0, end = 0;
    bool loaded = false;
    if (k < 0 || k >= DEALS || !FindWorld(w, err))
        return false;
    Obj eco = Economy(w), o = DealObj(k);
    if (!GetBool(w.gameMode, "Loaded", loaded) || !loaded || !GameNow(eco, now) || !o) {
        err = "This offer cannot be read right now";
        return false;
    }
    TimedOffer d = ReadDeal(k, eco, now);
    if (!d.found) {
        err = "This offer cannot be read right now";
        return false;
    }
    if (!d.unlocked) {
        err = "Not unlocked in the game yet";
        return false;
    }
    int64_t before = d.left + now;
    if (what) {
        int64_t left = std::max<int64_t>(d.left, 0) + what * DAY, most = DEAL_DAYS[k] * DAY;
        if (k == DEAL_PAWN) {
            if (left > most + 7 * HOUR) {
                err = "The longest possible time is already set";
                return false;
            }
            if (left < HOUR) {
                err = "Less than a day is left. Use \"New\"";
                return false;
            }
            end = now + left;
        } else {
            if (what > 0 && d.left >= most) {
                err = "The longest possible time is already set";
                return false;
            }
            if (what < 0 && d.left <= HOUR) {
                err = "Less than an hour is left. Use \"New\"";
                return false;
            }
            end = now + std::min(std::max(left, HOUR), most);
        }
        if (!MoveDeal(k, o, end, now) || !DealEnd(k, o, end) || end == before) {
            err = "The game did not take over the change";
            return false;
        }
        g_deals.end[k] = end;
        Log("offer %d: %.2f -> %.2f days left", k, (double)d.left / DAY, (double)(end - now) / DAY);
        return true;
    }
    if (d.busy) {
        err = k == DEAL_PAWN ? "You have accepted a request. Finish it first"
                             : "A delivery or reward is still pending. Finish it first";
        return false;
    }
    if (k == DEAL_PAWN) {
        Call c(o, "ForceGenerateNewEntreis");
        if (!c.run()) {
            err = c.err;
            return false;
        }
    } else {  // let the offer run out now, then the game's own check creates the next one
        Call c(o, k == DEAL_JUNK ? "CheckShouldCreateNewOffer" : "CheckTime");
        if (!c.ok || !(k == DEAL_JUNK ? Set(o, "LastOfferCreateTime", (int64_t)0) : MoveDeal(k, o, now, now))) {
            err = c.ok ? "The game did not take over the change" : c.err;
            return false;
        }
        c.run();
    }
    if (!DealEnd(k, o, end) || end <= now + DAY) {
        if (k != DEAL_PAWN)
            MoveDeal(k, o, before, now);
        err = "The game did not create a new offer";
        return false;
    }
    g_deals.end[k] = end;
    Log("offer %d: new, %.2f days left", k, (double)(end - now) / DAY);
    return true;
}

}  // namespace game
