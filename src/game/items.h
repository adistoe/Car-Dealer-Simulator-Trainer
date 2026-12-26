// Items in the inventory and in the storage.
#pragma once
#include <string>
#include <vector>

#include "game/types.h"

namespace game {

enum { KIND_OTHER = 3, KIND_TUNING = 8, KINDS };  // 0 to 7 are the values of the game's E_ProductType

// Count items that look the same
struct Item {
    std::string id;
    std::wstring name;
    int kind = KIND_OTHER, percent = 0, count = 0;
    double price = 0;
};

struct ItemList {
    bool ok = false;
    int used = 0, capacity = 0;
    std::vector<Item> rows;
};

struct CatalogItem {
    std::string id;
    std::wstring name;
    int kind;
};

ItemList ReadItems(const World& w, int where);

// The inventory or storage window of the game, if it is open, shows the items again
void RefreshItemWindows();

// Changes or deletes up to limit items; picks[].count is how many of a row are still to do. Called again until nothing
// is left.
bool EditItems(int where, std::vector<Item>& picks, bool remove, int percent, int limit, int& done, int& failed,
               std::string& err);

bool AddItems(int where, const std::string& id, int number, int percent, int& done, std::string& err);

// All items the game can load from a save, from its table DT_Items. Left out are those that are not items but do
// something when they are added: upgrades, packs that are unpacked at once, and items that need further data.
bool ReadCatalog(const World& w, std::vector<CatalogItem>& out);

}  // namespace game
