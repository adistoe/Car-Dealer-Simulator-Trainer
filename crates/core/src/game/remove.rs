//! Removes vehicles from the save for good.

use super::parking::{Truck, check_movable};
use super::sale_ads::check_no_quest;
use super::tracker::{self, Manager};
use super::types::{Info, Lock, Outcome, World};
use super::vehicles::{find_info, find_target, is_service_vehicle};
use crate::log;
use crate::ue::{Call, Obj, Result};

const NOT_READABLE: &str = "Vehicle not readable";

/// Removes a vehicle without paying anything for it.
pub fn remove_vehicle(id: &str) -> Result<Outcome> {
    try_remove(id).inspect_err(|error| log!("  remove: {error}"))
}

fn try_remove(id: &str) -> Result<Outcome> {
    let (world, info, lock) = find_target(id)?;
    if lock != Lock::Free {
        return Ok(Outcome::Locked(lock));
    }
    let vehicle = info.vehicle();
    if is_service_vehicle(id, vehicle) {
        return Err("Tow vehicles cannot be removed".into());
    }
    tracker::ensure();
    let economy = tracker::manager(Manager::Economy).ok_or(NOT_READABLE)?;
    check_no_quest(economy, id)?;
    if info.garage {
        remove_stored(&world, info, id, economy)?;
    } else {
        remove_from_map(&world, id, vehicle.ok_or(NOT_READABLE)?)?;
    }
    if find_info(&world, id).is_some() {
        return Err("The game did not remove the vehicle".into());
    }
    log!("  removed");
    Ok(Outcome::Done)
}

/// Like the car crusher.
fn remove_from_map(world: &World, id: &str, vehicle: Obj) -> Result<()> {
    let pawn = world.player().ok_or("Player not found")?;
    let destroy = Call::new(world.game_mode, "DestroyVehicle")
        .text("CarID", id)
        .arg("TemporaryDestroy", false)
        .arg("SkipGenericEventRemoval", false)
        .prepare()?;
    if let Some(truck) = Truck::find(world).filter(|truck| truck.carries(vehicle)) {
        if truck.busy || truck.obj == pawn {
            return Err("The transporter is in use right now".into());
        }
        Call::new(truck.obj, "ForceReleaseVehicle")
            .arg("Vehicle", vehicle)
            .run()?;
    }
    check_movable(vehicle, pawn, false)?;
    destroy.run();
    Ok(())
}

/// A garage vehicle only exists in the storage. Its paint is kept in files.
fn remove_stored(world: &World, info: Info, id: &str, economy: Obj) -> Result<()> {
    if info.obj.get("LockedInGarage") != Some(false) {
        return Err("Vehicle is locked in the garage".into());
    }
    let retrieve = Call::new(world.garage, "RetrieveCar")
        .text("CarID", id)
        .prepare()?;
    let delete_masks = Call::new(world.garage, "DeleteGarageDirtMaskFiles")
        .text("CarID", id)
        .prepare()?;
    let remove_photos = Call::new(economy, "RemovePhotos")
        .text("CarID", id)
        .prepare()?;
    retrieve.run();
    delete_masks.run();
    remove_photos.run();
    Ok(())
}
