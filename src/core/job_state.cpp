#include "core/job_state.h"

#include <windows.h>

#include <algorithm>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <utility>

PhotoRun g_photo;
SpawnRun g_spawn;
SaleRun g_sale;
JobLineup g_lineup;
JobRun g_run;

bool HasAd(const game::Car& c) {
    return c.lock == game::L_FOR_SALE || c.lock == game::L_WAITING;
}

bool Editable(const game::Car& c) {
    return c.lock == game::L_FREE || (c.lock == game::L_IN_USE && g_run.ids.count(c.id));
}

bool Tickable(const game::Car& c) {
    return Editable(c) || HasAd(c);
}

std::map<std::wstring, DWORD> g_painted;

int PaintWait(const std::wstring& id) {
    auto f = g_painted.find(id);
    if (f == g_painted.end())
        return 0;
    int left = 3000 - (int)(GetTickCount() - f->second);
    if (left <= 0)
        g_painted.erase(f);
    return std::max(left, 0);
}
