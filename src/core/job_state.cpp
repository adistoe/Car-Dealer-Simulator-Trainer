#include "core/job_state.h"

#include <windows.h>

#include <algorithm>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <utility>

std::set<std::wstring> g_job, g_jobTicks;

bool HasAd(const game::Car& c) {
    return c.lock == game::L_FOR_SALE || c.lock == game::L_WAITING;
}

bool Editable(const game::Car& c) {
    return c.lock == game::L_FREE || (c.lock == game::L_IN_USE && g_job.count(c.id));
}

bool Tickable(const game::Car& c) {
    return Editable(c) || HasAd(c);
}

Job g_now;
std::deque<Job> g_plans;
int g_planNo;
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

std::deque<std::wstring> g_queue;
game::Options g_opt;
int g_total, g_changed, g_skipped, g_failed;
double g_valueChange;
std::wstring g_autoText;
std::map<std::wstring, std::wstring> g_result;
bool g_filling, g_busy, g_first = true;
int g_zone = -1;
int g_color = -1;
bool g_closing;
int g_saleMode;
bool g_saleAuto, g_salePark, g_salePhotos;
int g_queued;
bool g_sale, g_saleShot, g_saleFirst, g_saleParked, g_saleStop;
std::wstring g_saleId;
game::SaleOptions g_saleOpt;
DWORD g_saleSince;
int g_spawn;
std::wstring g_spawnId;
int g_spawnModel, g_spawnColor, g_spawnZone;
bool g_areaReady;
bool g_photo, g_repair, g_shooting;
std::deque<std::pair<std::wstring, DWORD>> g_photos;
int g_shots, g_noShots;
