// Regular check, a few times per second.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "game/auto_sell.h"
#include "game/contracts.h"
#include "game/extras.h"
#include "game/items.h"
#include "game/negotiation.h"
#include "game/safes.h"
#include "game/sale_ads.h"
#include "game/showroom.h"
#include "game/trucks.h"
#include "game/types.h"

namespace game {

struct PollIn {
    bool buying = true, selling = true, odometer = false, live = false, hold = false;
    double factor = 1;
    bool trucks = false;
    double transport = 1;
    Extras extras;
    SellIn sell;
    SafeIn safe;
    ShowIn show;
    std::vector<std::pair<std::wstring, bool>> waiting;
    bool track = false;
    int items = -1;
    bool catalog = false;
    std::vector<std::wstring> pending;
};

struct PollOut {
    bool ok = false;
    std::wstring current;
    std::vector<std::wstring> onMap;
    bool odometerActive = false, fresh = false;
    Snapshot snap;
    NegotiationOut talk;
    double money = -1;
    std::vector<TimedOffer> deals;
    std::vector<Sale> sales;
    TruckOut truck;
    SafeOut safe;
    std::wstring shown;
    QueueOut queue;
    ItemList items;
    std::vector<CatalogItem> catalog;
};

PollOut Poll(const PollIn& in);

}  // namespace game
