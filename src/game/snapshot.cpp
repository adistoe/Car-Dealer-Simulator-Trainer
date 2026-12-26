#include "game/snapshot.h"

#include "game/vehicles.h"
#include "game/world.h"

namespace game {

Snapshot TakeSnapshot() {
    Reader r;
    r.step(0);
    return r.snap;
}

bool SaveLoaded(std::string& err) {
    World w;
    return FindWorld(w, err);
}

}  // namespace game
