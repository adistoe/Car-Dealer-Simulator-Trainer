// Contracts and fleet offers.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "game/types.h"

namespace game {

// Game time is a DateTime (100 ns). The game renews dealer and B2B contracts only at the exact minute of their end
// date, so new end dates are always counted from the current game time. Its apps also fetch a new contract as soon as
// more than the usual time is left; therefore the usual time is the limit here.
inline constexpr int64_t MINUTE = 600000000LL, HOUR = 60 * MINUTE, DAY = 24 * HOUR;

enum { DEAL_WHOLESALE, DEAL_B2B, DEAL_FLEET, DEAL_JUNK, DEAL_PAWN, DEALS };

// open: can still be accepted or delivered
struct TimedOffer {
    bool found = false, unlocked = false, open = false, busy = false;
    int64_t left = 0;
};

bool GameNow(Obj eco, int64_t& now);
Obj DealObj(int k);
TimedOffer ReadDeal(int k, Obj eco, int64_t now);

// Reads all offers. With hold, the time that has passed since the last check is added to every open offer.
void DealTick(const World& w, bool hold, std::vector<TimedOffer>& out);

// what: -1 or 1 = one day less or more, 0 = new offer now
bool ChangeDeal(int k, int what, std::string& err);

}  // namespace game
