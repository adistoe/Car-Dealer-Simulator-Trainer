#include "core/sale_queue.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/app.h"
#include "core/settings.h"
#include "core/vehicle_locks.h"
#include "ui/vehicle_table.h"

std::vector<Waiting> g_waiting;
std::map<std::wstring, int> g_places;
bool g_paused, g_frontLoaded = true;
DWORD g_queueAt;

Waiting* FindWaiting(const std::wstring& id) {
    for (auto& w : g_waiting)
        if (w.id == id)
            return &w;
    return nullptr;
}

static void MarkWaiting(std::vector<game::Car>& cars) {
    std::set<std::wstring> here;
    for (auto& c : cars)
        here.insert(c.id);
    g_places.clear();
    for (auto& w : g_waiting)
        if (here.count(w.id)) {
            int n = (int)g_places.size() + 1;
            g_places[w.id] = n;
        }
    for (auto& c : cars) {
        bool in = g_places.count(c.id);
        if (in && c.lock == game::L_FREE)
            c.lock = game::L_WAITING;
        else if (!in && c.lock == game::L_WAITING)
            c.lock = game::L_FREE;
    }
}

void MarkOwn(std::vector<game::Car>& cars) {
    for (auto& c : cars)
        if (g_own.count(c.id))
            c.lock = game::L_BY_USER;
    MarkWaiting(cars);
}

void LoadQueue() {
    std::vector<wchar_t> b(65536);
    GetPrivateProfileStringW(L"SaleQueue", nullptr, L"", b.data(), (DWORD)b.size(), g_iniPath);
    std::vector<std::pair<int, Waiting>> list;
    for (wchar_t* k = b.data(); *k; k += wcslen(k) + 1) {
        wchar_t t[128] = L"";
        GetPrivateProfileStringW(L"SaleQueue", k, L"", t, 128, g_iniPath);
        int at, range, own, fixed, leasing, online, warranty, photos;
        if (swscanf(t, L"%d,%d,%d,%d,%d,%d,%d,%d", &at, &range, &own, &fixed, &leasing, &online, &warranty, &photos) !=
                8 ||
            range < 0 || range > game::PRICE_OWN)
            continue;
        Waiting w;
        w.id = k;
        w.opt.range = range;
        w.opt.own = own;
        w.opt.fixed = fixed;
        w.opt.leasing = leasing;
        w.opt.online = online;
        w.opt.warranty = warranty;
        w.photos = photos;
        list.push_back({at, w});
    }
    std::stable_sort(list.begin(), list.end(), [](auto& a, auto& b) { return a.first < b.first; });
    for (auto& x : list)
        g_waiting.push_back(x.second);
    g_paused = IniInt(L"SaleQueuePaused", 0) != 0;
}

void QueueChanged() {  // stores the queue and marks its vehicles in the table data
    WritePrivateProfileStringW(L"SaleQueue", nullptr, nullptr, g_iniPath);
    int n = 0;
    for (auto& w : g_waiting) {
        wchar_t t[128];
        swprintf(t, 128, L"%d,%d,%d,%d,%d,%d,%d,%d", ++n, w.opt.range, (int)w.opt.own, w.opt.fixed, w.opt.leasing,
                 w.opt.online, w.opt.warranty, w.photos);
        WritePrivateProfileStringW(L"SaleQueue", w.id.c_str(), t, g_iniPath);
    }
    MarkWaiting(g_snap.cars);
}

void SetPaused(bool on) {
    g_paused = on;
    IniSet(L"SaleQueuePaused", on ? L"1" : L"0");
    if (!on)
        for (auto& w : g_waiting)
            w.retry = 0;
}

void Enqueue(const std::wstring& id, const game::SaleOptions& opt, bool photos) {
    if (g_places.empty() && g_paused)
        SetPaused(false);  // a new queue starts running
    if (!FindWaiting(id)) {
        Waiting w;
        w.id = id;
        g_waiting.push_back(w);
    }
    Waiting* w = FindWaiting(id);
    w->opt = opt;
    w->photos = photos;
    QueueChanged();
}

void Unqueue(const std::wstring& id) {
    size_t n = g_waiting.size();
    g_waiting.erase(std::remove_if(g_waiting.begin(), g_waiting.end(), [&](const Waiting& w) { return w.id == id; }),
                    g_waiting.end());
    if (g_waiting.size() != n)
        QueueChanged();
}

void Postpone(const std::wstring& id, const std::wstring& why) {  // the others go first meanwhile
    if (Waiting* w = FindWaiting(id)) {
        w->tries++;
        w->why = why;
        w->retry = (GetTickCount() + std::min(w->tries, 10) * 60000) | 1;
    }
}
