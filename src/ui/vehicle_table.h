// The vehicle table: rows, search, filter, sorting and ticks.
#pragma once
#include <windows.h>

#include <set>
#include <string>
#include <vector>

#include "game/types.h"

inline constexpr int COLUMNS = 20;

inline const wchar_t* const FILTERS[] = {L"All vehicles",
                                         L"Editable",
                                         L"New vehicles",
                                         L"For sale",
                                         L"Locked by you",
                                         L"Not editable right now",
                                         L"In the underground garage",
                                         L"With a safe",
                                         L"Waiting for a sales space"};

// Sorting by a column title: first click ascending, second descending, third back to the usual order (free vehicles
// first, nearest on top).
// Shift+click adds a column that decides between rows that are the same so far.
struct SortKey {
    int column;
    bool down;
};

inline const wchar_t* const TITLES[COLUMNS] = {L"Vehicle", L"Safe",        L"Type",     L"Color",     L"Plates",
                                               L"No.",     L"Year",        L"Distance", L"Condition", L"Paint",
                                               L"Body",    L"Technical",   L"Parts",    L"Fuel",      L"km",
                                               L"Value",   L"Game rating", L"Photos",   L"Location",  L"Status"};

struct VehicleTable {
    game::Snapshot snapshot;
    std::vector<int> rows;  // vehicle of each table row; the search hides the others
    std::vector<SortKey> sort;
    bool filling = false;  // the program changes the table right now, not the user
};

extern VehicleTable g_table;

std::wstring NameById(const std::wstring& id);
bool InGarage(const std::wstring& id);
void ShowCurrent();
std::set<std::wstring> Chosen();

// For restoring the ticks
std::set<std::wstring> Checked();

std::wstring ZoneName(int z);
std::wstring StateText(const game::Car& c);

void ShowTicks();

// Shows g_table.snapshot. Rows are reused and only changed cells are written, so nothing flickers.
void Fill(const std::set<std::wstring>& keep);
void SetHeaders();
bool Refresh(bool quiet = false);

// New data from the running game. The order stays as it is while the mouse is over the list.
void LiveUpdate(game::Snapshot& s);

// A click sorts by one column: ascending, descending, off. Shift+click does the same for one more column.
void SortBy(int column, bool more);

// All vehicles that can be edited, or none. The tow vehicles are left out here like everywhere else where "all" is
// meant.
void TickAll(bool on);

// The vehicles of a job lose their ticks, so that the next one can be prepared.
void Untick(const std::vector<std::wstring>& ids);

void ShowForSale(const std::wstring& id, double price);

// Ticks all vehicles in the list whose condition is below the limit
void TickWorn();

LRESULT CALLBACK ListProc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR);

// Right-click on a vehicle: lock or unlock it, or all ticked ones
void LockMenu(int row);

void SaveColumns();
