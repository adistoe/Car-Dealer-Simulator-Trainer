// State of the running job and the ones lined up after it.
#pragma once
#include <windows.h>

#include <deque>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "game/sale_ads.h"
#include "game/types.h"

// Jobs started while another one is running are lined up and run one after another, before the sale queue.
struct Job {
    int n = 0;
    std::vector<std::wstring> ids;
    int zone = -1, color = -1;
    bool photo = false, repair = false;
    game::Options opt;
    bool sale = false, automatic = false, park = false, photos = false;
    int mode = 0;
    game::SaleOptions ad;  // automatic: from the sale queue
    int spawn = 0, model = 0, newColor = 0, newZone = 0;
};

enum SaleMode { SALE_NEW, SALE_EDIT, SALE_REMOVE };

// Vehicles the running job still has to do / ticks that come back after it
extern std::set<std::wstring> g_job, g_jobTicks;

extern Job g_now;                // the running job
extern std::deque<Job> g_plans;  // the ones after it
extern int g_planNo;
extern std::map<std::wstring, DWORD> g_painted;  // when a job changed the paint; the game shows it a little later
extern std::deque<std::wstring> g_queue;
extern game::Options g_opt;
extern int g_total, g_changed, g_skipped, g_failed;
extern double g_valueChange;
extern std::wstring g_autoText;  // result of the job for one vehicle from the sale queue
extern std::map<std::wstring, std::wstring> g_result;
extern bool g_filling, g_busy, g_first;
extern int g_zone;      // running teleport job: target area, otherwise -1
extern int g_color;     // running paint job: color, otherwise -1
extern bool g_closing;  // close the window as soon as the photo studio is done

// Running sales job. g_saleAuto: it comes from the queue; g_queued: vehicles it added to the queue
extern int g_saleMode;
extern bool g_saleAuto, g_salePark, g_salePhotos;
extern int g_queued;

// What was already done for the current vehicle. g_saleFirst: photos before parking
extern bool g_sale, g_saleShot, g_saleFirst, g_saleParked, g_saleStop;

extern std::wstring g_saleId;
extern game::SaleOptions g_saleOpt;
extern DWORD g_saleSince;
extern int g_spawn;  // running spawn job: 1 looking for a place, 2 waiting for the paint
extern std::wstring g_spawnId;
extern int g_spawnModel, g_spawnColor, g_spawnZone;
extern bool g_areaReady;                    // the destination of a teleport is loaded
extern bool g_photo, g_repair, g_shooting;  // running photo job; a vehicle is in the studio right now

// Vehicles to photograph and the earliest time, because the game updates the paint late
extern std::deque<std::pair<std::wstring, DWORD>> g_photos;

extern int g_shots, g_noShots;

// For sale or waiting for a space
bool HasAd(const game::Car& c);

// The running job uses it only for a moment
bool Editable(const game::Car& c);

// Vehicles for sale can be ticked too, but only for changing or removing their ads; everything else still leaves them
// alone.
bool Tickable(const game::Car& c);
int PaintWait(const std::wstring& id);
