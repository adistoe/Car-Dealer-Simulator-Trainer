// Invented vehicles instead of the ones from the game.
#include "game/snapshot.h"

#include <algorithm>

namespace game {
bool SaveLoaded(std::string&) {
    return true;
}

Snapshot TakeSnapshot() {
    Snapshot s;
    s.dlc = true;

    struct D {
        const wchar_t *id, *name, *type, *color, *state;
        Lock lock;
        int place;
        const char* spot;
        double dist;
        bool garage, service, fresh;
        double cond;
    };

    const D d[] = {
        {L"A10000", L"Kestrel Nova", L"Sedan", L"Black", L"Ohio", L_FREE, -1, "", 32, false, false, false, .40},
        {L"A80000", L"Vesper Gale", L"Sedan", L"Green", L"NY", L_FREE, ZONE_SIDE, "1", 85, false, false, false, .62},
        {L"G10000", L"Orion Regal", L"Bus", L"Gray", L"", L_FREE, PLACE_GARAGE, "", -1, true, false, true, .55},
        {L"T10000", L"Tow Truck", L"", L"White", L"Minnesota", L_FREE, -1, "", 67, false, true, false, .81},
        {L"T20000", L"Tow Transporter", L"", L"Gold", L"Ohio", L_FREE, -1, "", 76, false, true, false, .77},
        {L"A20000", L"Kestrel Regent", L"SUV", L"Silver", L"NY", L_FOR_SALE, PLACE_SHOWROOM, "2", 30, false, false,
         false, 1},
        {L"A30000", L"Orion Pulse", L"Coupe", L"Red", L"Minnesota", L_IN_USE, -1, "", 42, false, false, false, .48},
        {L"A40000", L"Orion Summit", L"Muscle Car", L"Navy blue", L"", L_CUSTOMER, -1, "", 50, false, false, false,
         .35},
        {L"A60000", L"Alder Wagon", L"Wagon", L"White", L"NY", L_NOT_ON_MAP, -1, "", -1, false, false, false, .44}};
    int n = 0;
    for (auto& x : d) {
        Car c;
        c.id = x.id;
        c.name = x.name;
        c.type = x.type;
        c.color = x.color;
        c.state = x.state;
        c.lock = x.lock;
        c.place = x.place;
        c.spot = x.spot;
        c.dist = x.dist;
        c.garage = x.garage;
        c.service = x.service;
        c.fresh = x.fresh;
        c.condition = x.cond;
        c.paint = std::min(1.0, x.cond * .9 + .1);
        c.body = std::min(1.0, x.cond * 1.1);
        c.parts = std::min(1.0, x.cond * .95 + .05);
        c.rating = x.cond * .9;
        c.fuel = .16 + .07 * n;
        c.year = 1994 + 2 * n;
        c.km = x.fresh ? 0 : 123456 - 9870 * n;
        c.value = 2540 + 1830 * n;
        c.photos = x.lock == L_FOR_SALE ? 6 : 0;
        c.plate = false;
        c.slots = 23;
        n++;
        s.cars.push_back(c);
    }
    s.areas = {{ZONE_FRONT, 14, 5},      {ZONE_SIDE, 8, 6},      {ZONE_TUNING, 6, 0},
               {ZONE_WAREHOUSE, 10, 7},  {PLACE_SHOWROOM, 5, 4}, {PLACE_OFFICE, 1, 1},
               {PLACE_WHOLESALER, 1, 0}, {PLACE_GARAGE, 50, 49}, {PLACE_TRANSPORTER, 7, 7}};
    return s;
}
}  // namespace game
