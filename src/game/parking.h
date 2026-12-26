// Parking spaces: finds free ones and puts vehicles there.
#pragma once
#include <string>
#include <vector>

#include "game/types.h"
#include "game/world.h"

namespace game {

struct Slot {
    Obj obj;
    int type, order;
    std::string id;
    FVector pos;
    double yaw;
    bool heavy, taken;
    Obj car;
};

// All parking spaces of the company with their area. A space is taken if the game says so or a vehicle stands on it.
// The player's transporter, with its trailer attached: the spaces are filled in the order of this list.
// slots: where the game loads vehicles, all: including the truck itself
struct Truck {
    Obj truck = nullptr, dolly = nullptr;
    bool connected = false, busy = false;
    std::vector<Obj> slots, all;
};

Truck FindTruck(const World& w);
bool OnTruck(const Truck& t, Obj veh);
std::vector<Slot> FindSlots(const World& w, Obj ignore = nullptr);

// The two places of the Tow Transporter: behind the office and at the wholesaler. The game keeps both loaded all the
// time and its transporter manager refers to the one at the office.
Obj TruckZone(int place);

// Free spaces of every area, and the place each vehicle stands on. Areas without spaces are not loaded right now.
void FindPlaces(const World& w, Snapshot& s);

// The world is streamed: finds the ground below a point, or fails if that part is not loaded.
bool GroundBelow(const World& w, FVector p, double up, double down, double& z);

// The parking space's own check for vehicles and trailers
bool SlotClear(Obj slot);

// Reason why a vehicle on the map cannot be moved, or nullptr
const char* MoveObstacle(Obj veh, Obj pawn, bool ride = false);

bool Place(Obj veh, FVector to, FRotator rot, std::string& err);

// Vehicles standing in a box around a point
bool VehiclesClear(const World& w, FVector center, FVector half, double yaw, std::vector<Obj> ignore, std::string& err);

// Next to the player, with the driver's door in front of him. veh: the vehicle to be placed, or nullptr if it does not
// exist yet
bool FindNearPlayer(const World& w, Obj pawn, Obj veh, bool heavy, FVector& to, double& yaw, std::string& err);

// The next free space of a parking area
bool FindSpace(const World& w, int zone, Obj veh, bool heavy, FVector& to, double& yaw, std::string& err);

}  // namespace game
