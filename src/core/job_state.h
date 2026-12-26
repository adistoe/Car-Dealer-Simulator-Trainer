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

// The running job, whatever its kind
struct JobRun {
    Job job;
    bool busy = false;
    std::set<std::wstring> ids;      // vehicles it still has to do; it holds them even while the game uses them
    std::set<std::wstring> ticks;    // ticks that come back after it
    std::deque<std::wstring> queue;  // vehicles not started yet
    game::Options options;
    bool repair = false;
    int zone = -1;           // teleport job: target area, otherwise -1
    int color = -1;          // paint job: color, otherwise -1
    bool areaReady = false;  // the destination of a teleport is loaded

    int total = 0;
    int changed = 0;
    int skipped = 0;
    int failed = 0;
    double valueChange = 0;
    std::map<std::wstring, std::wstring> results;  // by vehicle, shown in the table
    std::wstring autoText;                         // result of the job for one vehicle from the sale queue
};

extern JobRun g_run;

// Jobs that start one after another once the running one is finished
struct JobLineup {
    std::deque<Job> jobs;
    int lastNumber = 0;
};

extern JobLineup g_lineup;

// The running sales job
struct SaleRun {
    bool active = false;
    int mode = SALE_NEW;
    bool automatic = false;  // it comes from the sale queue
    bool park = false;
    bool photos = false;
    game::SaleOptions options;
    int queued = 0;  // vehicles it added to the sale queue
    bool stop = false;

    // The current vehicle and what was already done for it
    std::wstring id;
    DWORD since = 0;
    bool shot = false;
    bool photosFirst = false;  // photos before parking
    bool parked = false;
};

extern SaleRun g_sale;

// The running spawn job
struct SpawnRun {
    int phase = 0;  // 1 looking for a place, 2 waiting for the paint
    std::wstring id;
    int model = 0;
    int color = 0;
    int zone = 0;
};

extern SpawnRun g_spawn;

// The running photo job
struct PhotoRun {
    bool active = false;
    bool shooting = false;  // a vehicle is in the studio right now
    std::wstring id;        // that vehicle
    // Vehicles to photograph and the earliest time, because the game updates the paint late
    std::deque<std::pair<std::wstring, DWORD>> waiting;
    int done = 0;
    int failed = 0;
    bool closeAfter = false;  // close the window as soon as the photo studio is done
};

extern PhotoRun g_photo;

extern std::map<std::wstring, DWORD> g_painted;  // when a job changed the paint; the game shows it a little later

// For sale or waiting for a space
bool HasAd(const game::Car& c);

// The running job uses it only for a moment
bool Editable(const game::Car& c);

// Vehicles for sale can be ticked too, but only for changing or removing their ads; everything else still leaves them
// alone.
bool Tickable(const game::Car& c);
int PaintWait(const std::wstring& id);
