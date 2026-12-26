// Inventory and storage.
#pragma once
#include <windows.h>
#include <commctrl.h>

#include <vector>

#include "game/items.h"

enum { COL_NAME, COL_KIND, COL_CONDITION, COL_NUMBER, COL_PRICE, COL_DELETE, ITEM_COLUMNS };

inline const wchar_t* const KIND_NAMES[game::KINDS] = {L"Car parts", L"Components", L"Consumables",
                                                       L"Other",     L"Decoration", L"Valuables",
                                                       L"Safes",     L"Lockpicks",  L"Tuning"};

struct ItemTable {
    game::ItemList list;
    std::vector<game::CatalogItem> catalog;
    int where = 0;  // inventory or storage
    int sort = 0;   // column
    bool sortDown = false;
    DWORD readAt = 0;
};

extern ItemTable g_items;

int Where();
void ItemHeaders();
void FillItems();
void FillNewItems();
std::vector<game::Item> ChosenItems();
void DeleteItems(const std::vector<game::Item>& rows);
void CloseCell(bool take);
LRESULT CALLBACK ItemsProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR);

// The cells that can be edited look like fields, the last one is a button
LRESULT DrawItemCell(NMLVCUSTOMDRAW* d);

void ItemWidths(int w);
void ChooseWhere(int k);
void AddItem();
