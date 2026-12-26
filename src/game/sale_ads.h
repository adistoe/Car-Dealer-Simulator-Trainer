// Puts vehicles up for sale and takes them off again.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "game/types.h"

namespace game {

// Does the same as "Post your advertisement" on the computer, with the same conditions: photos, properly parked on a
// sales space, not needed for a quest. New vehicles from the authorized dealer have a fixed price and no warranty
// option.
enum PriceRange { RANGE_BLUE, RANGE_GREEN, RANGE_YELLOW, RANGE_RED, RANGES, PRICE_OWN = RANGES, PRICE_KEEP };

struct SaleOptions {
    int range = RANGE_GREEN;
    double own = 0;
    bool fixed = false, leasing = false, online = false, warranty = false;
};

enum SaleNeed { SALE_OK, SALE_PARKING, SALE_PHOTOS, SALE_AREA };

// Looks for the first waiting vehicle that can be put up for sale now: it stands on a sales space or fits on a free
// one. Changes nothing.
// loaded: the front parking is; posted: already for sale
struct QueueOut {
    bool checked = false, loaded = false;
    std::wstring next;
    std::vector<std::wstring> posted;
};

// Is a negotiation window open? Ads are left alone while a customer is talking about one.
bool Negotiating(const World& w);

Result PutUpForSale(const std::wstring& id, const SaleOptions& o, bool edit, SaleNeed& need, double& price);

// Takes a vehicle off sale with the function the game itself uses when a dealer licence expires. It informs the
// customers, moves a vehicle from the showroom to a free outside space and removes the sign.
Result TakeOffSale(const std::wstring& id, SaleNeed& need);

void NextForSale(const World& w, const std::vector<std::pair<std::wstring, bool>>& ids, QueueOut& out);

}  // namespace game
