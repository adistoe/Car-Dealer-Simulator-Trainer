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

SaleQueue g_saleQueue;

Waiting* FindWaiting(const std::wstring& id) {
    for (auto& w : g_saleQueue.waiting)
        if (w.id == id)
            return &w;
    return nullptr;
}

static void MarkWaiting(std::vector<game::Car>& cars) {
    std::set<std::wstring> here;
    for (auto& c : cars)
        here.insert(c.id);
    g_saleQueue.places.clear();
    for (auto& w : g_saleQueue.waiting)
        if (here.count(w.id)) {
            int n = (int)g_saleQueue.places.size() + 1;
            g_saleQueue.places[w.id] = n;
        }
    for (auto& c : cars) {
        bool in = g_saleQueue.places.count(c.id);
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
    GetPrivateProfileStringW(L"SaleQueue", nullptr, L"", b.data(), (DWORD)b.size(), g_app.iniPath);
    std::vector<std::pair<int, Waiting>> list;
    for (wchar_t* k = b.data(); *k; k += wcslen(k) + 1) {
        wchar_t t[128] = L"";
        GetPrivateProfileStringW(L"SaleQueue", k, L"", t, 128, g_app.iniPath);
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
        g_saleQueue.waiting.push_back(x.second);
    g_saleQueue.paused = IniInt(L"SaleQueuePaused", 0) != 0;
}

void QueueChanged() {  // stores the queue and marks its vehicles in the table data
    WritePrivateProfileStringW(L"SaleQueue", nullptr, nullptr, g_app.iniPath);
    int n = 0;
    for (auto& w : g_saleQueue.waiting) {
        wchar_t t[128];
        swprintf(t, 128, L"%d,%d,%d,%d,%d,%d,%d,%d", ++n, w.opt.range, (int)w.opt.own, w.opt.fixed, w.opt.leasing,
                 w.opt.online, w.opt.warranty, w.photos);
        WritePrivateProfileStringW(L"SaleQueue", w.id.c_str(), t, g_app.iniPath);
    }
    MarkWaiting(g_table.snapshot.cars);
}

void SetPaused(bool on) {
    g_saleQueue.paused = on;
    IniSet(L"SaleQueuePaused", on ? L"1" : L"0");
    if (!on)
        for (auto& w : g_saleQueue.waiting)
            w.retry = 0;
}

void Enqueue(const std::wstring& id, const game::SaleOptions& opt, bool photos) {
    if (g_saleQueue.places.empty() && g_saleQueue.paused)
        SetPaused(false);  // a new queue starts running
    if (!FindWaiting(id)) {
        Waiting w;
        w.id = id;
        g_saleQueue.waiting.push_back(w);
    }
    Waiting* w = FindWaiting(id);
    w->opt = opt;
    w->photos = photos;
    QueueChanged();
}

void Unqueue(const std::wstring& id) {
    size_t n = g_saleQueue.waiting.size();
    g_saleQueue.waiting.erase(std::remove_if(g_saleQueue.waiting.begin(), g_saleQueue.waiting.end(),
                                             [&](const Waiting& w) { return w.id == id; }),
                              g_saleQueue.waiting.end());
    if (g_saleQueue.waiting.size() != n)
        QueueChanged();
}

void Postpone(const std::wstring& id, const std::wstring& why) {  // the others go first meanwhile
    if (Waiting* w = FindWaiting(id)) {
        w->tries++;
        w->why = why;
        w->retry = (GetTickCount() + std::min(w->tries, 10) * 60000) | 1;
    }
}
