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

extern game::ItemList g_items;
extern std::vector<game::CatalogItem> g_catalog;
extern int g_itemSort, g_where;
extern bool g_itemDown;
extern DWORD g_itemsAt;

int Where();
void ItemHeaders();
void FillItems();
void FillNewItems();
std::vector<game::Item> ChosenItems();
void DeleteItems(const std::vector<game::Item>& rows);
void CloseCell(bool take);
LRESULT CALLBACK ItemsProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR);

LRESULT
DrawItemCell(NMLVCUSTOMDRAW* d);

void ItemWidths(int w);
void ChooseWhere(int k);
void AddItem();
