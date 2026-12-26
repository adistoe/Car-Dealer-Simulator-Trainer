// Types shared by the game modules.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "unreal/ue.h"

namespace game {
using namespace ue;

enum PartsMode { PARTS_KEEP = 0, PARTS_STOCK = 1, PARTS_SPORT = 2, PARTS_RACE = 3 };

struct Options {
    bool wash = true, body = true, repair = true, plates = true, fuel = true, mileage = false;
    int parts = PARTS_KEEP;
};

// Reason why a vehicle must not be touched
// The last two are set by the window
enum Lock {
    L_FREE,
    L_UNKNOWN,
    L_FOR_SALE,
    L_NOT_OWNED,
    L_CUSTOMER,
    L_IN_USE,
    L_NOT_ON_MAP,
    L_AUTOMATED,
    L_BY_USER,
    L_WAITING
};

struct Car {
    std::wstring id, name, type, color, state;  // color: English key for T(); state: on the license plate
    Lock lock = L_UNKNOWN;
    bool garage = false, service = false, plate = false,
         fresh = false;  // service = tow truck / transporter, fresh = new from an authorised dealership
    int year = 0, race = 0, sport = 0, slots = 0, place = -1;  // place: where it is parked, see PLACE_*
    int safes = 0;                                             // unopened safes in the trunk
    int photos = -1;                                           // pictures on the office computer; -1: not known yet
    std::string spot;                                          // number of the parking space, if it has one
    uint8_t *info = nullptr, *veh = nullptr;                   // only valid while the list is being read
    double offer = 0;                                          // price in the sales ad, and its options
    bool adFixed = false, adLeasing = false, adOnline = false, adWarranty = false;
    double rating = 0, condition = 0, paint = 0, body = 0, parts = 0, km = 0, value = 0, fuel = 0, dist = -1;
};

// Parking areas at the company; the values are those of the game's E_AutomationZoneType.
// Below 100 also from E_AutomationZoneType: 0 photos, 1 paint, 2 wash, 3 body, 4 lift, 5 air, 6 fuel
enum {
    ZONE_POSITION = 0,
    ZONE_WAREHOUSE = 7,
    ZONE_SIDE = 8,
    ZONE_FRONT = 9,
    ZONE_TUNING = 10,
    PLACE_GARAGE = 11,
    PLACE_LOADING = 12,
    PLACE_TRANSPORTER = 100,
    PLACE_TOWTRUCK,
    PLACE_TUNING,
    PLACE_SHOWROOM,
    PLACE_OTHER,
    PLACE_OFFICE,
    PLACE_WHOLESALER
};

// remote: not loaded right now, but the mod can load it
struct Area {
    int type, total = 0, free = 0;
    bool remote = false;
};

struct Snapshot {
    std::string err;
    std::vector<Car> cars;
    std::vector<Area> areas;
    bool dlc = false;
};

struct World {
    Obj gameMode = nullptr, garage = nullptr, dlcLib = nullptr, strLib = nullptr, textLib = nullptr, gameplay = nullptr,
        i18n = nullptr, system = nullptr;
};

struct Info {
    Obj obj;
    bool garage;
};

struct Result {
    enum Kind { UNCHANGED, DONE, PARTIAL, LOCKED, FAILED } kind = UNCHANGED;

    Lock lock = L_FREE;
    bool noParts = false, washLater = false;  // washLater: garage car, paint follows once it is on the map
    double before = 0, after = 0;             // vehicle value
    std::string err;
};

}  // namespace game
