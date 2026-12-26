#include "game/snapshot.h"

#include "game/vehicles.h"

namespace game {

Snapshot TakeSnapshot() {
    Reader r;
    r.step(0);
    return r.snap;
}

}  // namespace game
