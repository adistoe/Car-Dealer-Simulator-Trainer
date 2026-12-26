// Sells to customers without the player.
#pragma once
#include <set>
#include <string>
#include <vector>

#include "game/types.h"

namespace game {

// Customers bargain by fixed rules: they never pay more than the asking price minus a small hidden tolerance. An offer
// below that limit moves them towards it, by a quarter of the difference on average (5 to 55 %); a higher offer does
// not move them at all. In the last round they also accept anything less than 100 above their own offer. With three
// offers they end at about 87 to 93 % of the asking price. BEST_PRICE stays within these rules, AD_PRICE does not.
struct Sale {
    std::wstring id, name;
    double price = 0, value = 0;
    bool online = false, sold = false;
};

enum { BEST_PRICE, FIRST_OFFER, BY_PLAYER, AD_PRICE };  // who negotiates, and how

// minimum: percent of the vehicle value
struct SellIn {
    bool onsite = false, online = false;
    int haggling = BEST_PRICE, minimum = 100;
    std::set<std::wstring> locked;
};

bool MenuOpen(Obj pc);
void SellTick(const World& w, const SellIn& in, std::vector<Sale>& out);

}  // namespace game
