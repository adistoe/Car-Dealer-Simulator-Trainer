// Vehicles waiting for a free sales space.
#pragma once
#include <windows.h>

#include <map>
#include <string>
#include <vector>

#include "game/sale_ads.h"
#include "game/types.h"

// Vehicles waiting for a free sales space, in this order, each with the options of its future ad. They are kept in the
// settings; those of another save are ignored. retry, why: after a failed attempt
struct Waiting {
    std::wstring id;
    game::SaleOptions opt;
    bool photos = true;
    int tries = 0;
    DWORD retry = 0;
    std::wstring why;
};

extern std::vector<Waiting> g_waiting;
extern std::map<std::wstring, int> g_places;  // position in the queue, only vehicles of this save
extern bool g_paused, g_frontLoaded;
extern DWORD g_queueAt;

Waiting* FindWaiting(const std::wstring& id);
void MarkOwn(std::vector<game::Car>& cars);
void LoadQueue();
void QueueChanged();
void SetPaused(bool on);
void Enqueue(const std::wstring& id, const game::SaleOptions& opt, bool photos);
void Unqueue(const std::wstring& id);
void Postpone(const std::wstring& id, const std::wstring& why);
