//! Teleports vehicles.

use super::area_loading::release_from_garage;
use super::parking::{
    Block, CAB_AHEAD, NOT_LOADED, Spot, Truck, check_movable, check_vehicles_clear,
    find_near_player, find_space, ground_below, move_vehicle, truck_zone,
};
use super::repair::{is_paint_settled, mark_wet};
use super::spawn::LIMIT_REACHED;
use super::tracker::{self, Manager};
use super::types::{Info, Lock, Outcome, Place, World};
use super::vehicles::{find_info, find_target, is_service_vehicle, preset_bool};
use super::world::{component_location, location, rotation};
use crate::log;
use crate::ue::{Call, FRotator, FVector, Obj, Result};

pub const PAINT_NOT_READY: &str =
    "The game is still updating the paint. Try again in a few seconds";
const NOT_MOVED: &str = "The game did not move the vehicle";
const TRUCK_IN_USE: &str = "The transporter is in use right now";
const TRUCK_NOT_READABLE: &str = "The transporter is not readable";

/// A vehicle counts as moved if it is this close to its destination
const TOLERANCE: f64 = 300.0;

/// Moves a vehicle to a parking area or another place.
pub fn teleport(id: &str, place: Place) -> Result<Outcome> {
    try_teleport(id, place).inspect_err(|error| log!("  teleport: {error}"))
}

fn try_teleport(id: &str, place: Place) -> Result<Outcome> {
    let (world, info, lock) = find_target(id)?;
    if lock != Lock::Free {
        return Ok(Outcome::Locked(lock));
    }
    let pawn = world
        .player()
        .filter(|_| world.system.is_some())
        .ok_or("Player not found")?;
    if info.garage {
        if place == Place::GARAGE {
            return Ok(Outcome::Unchanged);
        }
        if info.obj.get("LockedInGarage") != Some(false) {
            return Err("Vehicle is locked in the garage".into());
        }
        if world.is_vehicle_limit_reached() {
            return Err(LIMIT_REACHED.into());
        }
    }
    let vehicle = info.vehicle();
    let truck = Truck::find(&world);
    let is_loaded =
        vehicle.is_some_and(|vehicle| truck.as_ref().is_some_and(|truck| truck.carries(vehicle)));
    if is_loaded && place == Place::TRANSPORTER {
        return Ok(Outcome::Unchanged);
    }
    let trip = Trip {
        id,
        heavy: preset_bool(info.obj, "IsHeavyWeightVehicle"),
        world,
        info,
        vehicle,
        pawn,
        truck,
        is_loaded,
    };
    if is_loaded {
        trip.check_truck_free()?;
    }

    let spot = if place.is_truck_zone() {
        match trip.find_truck_zone(place)? {
            ZoneSpot::Here => return Ok(Outcome::Unchanged),
            ZoneSpot::Rig(spot) => return trip.move_rig(spot),
            ZoneSpot::Free(spot) => Some(spot),
        }
    } else {
        None
    };
    if let Some(vehicle) = vehicle.filter(|_| !is_loaded) {
        // On the way to a parking area the player can sit in the vehicle and comes along.
        let ride = place != Place::GARAGE && place != Place::TRANSPORTER;
        check_movable(vehicle, pawn, ride)?;
    }
    let spot = match (spot, place) {
        (Some(spot), _) => spot,
        (None, Place::GARAGE) => return trip.store_in_garage(),
        (None, Place::TRANSPORTER) => return trip.load_onto_truck(),
        (None, Place::POSITION) => find_near_player(&trip.world, pawn, vehicle, trip.heavy)?,
        (None, area) => find_space(&trip.world, area, vehicle, trip.heavy)?,
    };
    trip.move_to(spot)
}

/// What was found at a place of the transporter.
enum ZoneSpot {
    /// The vehicle is there already
    Here,
    /// For the transporter with its trailer
    Rig(Spot),
    Free(Spot),
}

struct Trip<'a> {
    id: &'a str,
    world: World,
    info: Info,
    /// `None` in the underground garage
    vehicle: Option<Obj>,
    pawn: Obj,
    heavy: bool,
    truck: Option<Truck>,
    /// The vehicle is on the transporter. It is released once the new place is known.
    is_loaded: bool,
}

fn level(yaw: f64) -> FRotator {
    FRotator {
        yaw,
        ..FRotator::default()
    }
}

impl Trip<'_> {
    fn check_truck_free(&self) -> Result<()> {
        match &self.truck {
            Some(truck) if truck.busy || truck.obj == self.pawn => Err(TRUCK_IN_USE.into()),
            _ => Ok(()),
        }
    }

    fn find_truck_zone(&self, place: Place) -> Result<ZoneSpot> {
        let (middle, yaw) = truck_zone(place)
            .and_then(|zone| Some((location(zone)?, rotation(zone)?.yaw)))
            .ok_or("This place was not found")?;
        let rig = self
            .truck
            .as_ref()
            .filter(|truck| Some(truck.obj) == self.vehicle);
        let (sin, cos) = yaw.to_radians().sin_cos();
        let ahead = if rig.is_some() { CAB_AHEAD } else { 0.0 };
        let mut position = FVector {
            x: middle.x + cos * ahead,
            y: middle.y + sin * ahead,
            z: middle.z,
        };
        let ground = ground_below(&self.world, middle, 200.0, 400.0).ok_or(NOT_LOADED)?;
        if self.is_near(position) {
            return Ok(ZoneSpot::Here);
        }
        let mut ignore: Vec<Obj> = [Some(self.pawn), self.vehicle]
            .into_iter()
            .flatten()
            .collect();
        if let Some(rig) = rig {
            if rig.obj.get("IsDuringWinching") != Some(false) || rig.busy {
                return Err(TRUCK_IN_USE.into());
            }
            ignore.extend(rig.dolly.filter(|_| rig.connected));
            ignore.extend(rig.load());
        }
        let length = match rig {
            Some(_) => 1300.0,
            None if self.heavy => 500.0,
            None => 300.0,
        };
        let block = Block {
            center: FVector {
                z: ground + 150.0,
                ..middle
            },
            half: FVector {
                x: length,
                y: 150.0,
                z: 90.0,
            },
            yaw,
        };
        check_vehicles_clear(&self.world, block, &ignore)?;
        if rig.is_some_and(|rig| rig.connected) {
            return Ok(ZoneSpot::Rig(Spot { position, yaw }));
        }
        if rig.is_none() {
            position.z = ground + 10.0;
        }
        Ok(ZoneSpot::Free(Spot { position, yaw }))
    }

    fn is_near(&self, position: FVector) -> bool {
        self.vehicle
            .and_then(location)
            .is_some_and(|at| at.distance_xy(position) < TOLERANCE)
    }

    /// Moves the transporter the way the game does: unhook, move, hook up again together with the
    /// load.
    fn move_rig(&self, spot: Spot) -> Result<Outcome> {
        let vehicle = self.vehicle.ok_or(NOT_MOVED)?;
        let manager = tracker::manager(Manager::Transport);
        let before = Call::new(manager, "OnBeforeTruckTeleport")
            .arg("Vehicle", vehicle)
            .prepare()?;
        let after = Call::new(manager, "OnAfterTruckTeleport")
            .arg("Vehicle", vehicle)
            .prepare()?;
        before.run();
        let moved = move_vehicle(vehicle, spot.position, level(spot.yaw));
        after.run();
        moved?;
        let now = check_arrived(vehicle, spot)?;
        if !Truck::find(&self.world).is_some_and(|truck| truck.connected) {
            log!("  the trailer is not reported as attached yet");
        }
        log!("  transporter teleported to {}", self.describe(now));
        Ok(Outcome::Done)
    }

    fn describe(&self, at: FVector) -> String {
        let ride = if self.vehicle == Some(self.pawn) {
            " with the player"
        } else {
            ""
        };
        format!("{:.0} {:.0} {:.0}{ride}", at.x, at.y, at.z)
    }

    /// Takes the vehicle off the transporter.
    fn unload(&self, vehicle: Obj) -> Result<()> {
        if self.is_loaded {
            Call::new(
                self.truck.as_ref().map(|truck| truck.obj),
                "ForceReleaseVehicle",
            )
            .arg("Vehicle", vehicle)
            .run()?;
            check_movable(vehicle, self.pawn, false)?;
        }
        Ok(())
    }

    fn store_in_garage(&self) -> Result<Outcome> {
        const NOT_AVAILABLE: &str = "The underground garage is not available";
        if is_service_vehicle(self.id, self.vehicle) {
            return Err("Tow vehicles cannot go into the garage".into());
        }
        let garage = self.world.garage.ok_or(NOT_AVAILABLE)?;
        let vehicle = self.vehicle.ok_or(NOT_AVAILABLE)?;
        if !Call::new(garage, "CanStoreMoreCars")
            .run()?
            .out::<bool>("CanStoreMoreCars")?
        {
            return Err("The underground garage is full".into());
        }
        if !is_paint_settled(self.id) {
            return Err(PAINT_NOT_READY.into());
        }
        let store = Call::new(self.world.game_mode, "StoreCarInUndergroundGarage")
            .arg("VehicleInfo", self.info.obj)
            .prepare()?;
        self.unload(vehicle)?;
        store.run();
        if !find_info(&self.world, self.id).is_some_and(|info| info.garage) {
            return Err("The game did not store the vehicle".into());
        }
        log!("  stored in the underground garage");
        Ok(Outcome::Done)
    }

    fn load_onto_truck(&self) -> Result<Outcome> {
        if is_service_vehicle(self.id, self.vehicle) {
            return Err("Tow vehicles cannot be loaded".into());
        }
        let truck = self
            .truck
            .as_ref()
            .ok_or("Your transporter is not on the map")?;
        self.check_truck_free()?;
        if !truck.connected || truck.slots.is_empty() {
            return Err("The trailer is not attached to the transporter".into());
        }
        // The game picks the same one.
        let (slot, on) = truck
            .slots
            .iter()
            .find(|slot| slot.get("HasLockedVehicle") != Some(true))
            .and_then(|&slot| Some((slot, slot.get::<Option<Obj>>("ParkingSlotVehicle")?)))
            .ok_or("The transporter is full")?;
        if on.is_some() && on != self.vehicle {
            return Err("A vehicle on the transporter is not secured".into());
        }
        if self.heavy && slot.get("AllowHeavyWeightVehicles") != Some(true) {
            return Err("This vehicle is too heavy for the transporter".into());
        }
        let vehicle = match self.vehicle {
            Some(vehicle) => vehicle,
            None => {
                // Drive it out right at the free space, then load it.
                let place = slot
                    .get_obj("CarTransformComponent")
                    .ok_or(TRUCK_NOT_READABLE)?;
                let position = component_location(place).map_err(|_| TRUCK_NOT_READABLE)?;
                let yaw = truck
                    .dolly
                    .and_then(rotation)
                    .ok_or(TRUCK_NOT_READABLE)?
                    .yaw;
                self.hand_out(Spot { position, yaw })?
            }
        };
        let success: bool = Call::new(truck.obj, "ForceAddCarSequence")
            .arg("Car", vehicle)
            .run()?
            .out("Success")?;
        if !success || !truck.carries(vehicle) {
            return Err("The game did not load the vehicle".into());
        }
        log!("  loaded onto the transporter");
        Ok(Outcome::Done)
    }

    /// Drives the vehicle out of the underground garage.
    fn hand_out(&self, spot: Spot) -> Result<Obj> {
        let vehicle = Call::new(self.world.game_mode, "SpawnCarFromUndergroundGarage")
            .text("CarID", self.id)
            .arg("Location", spot.position)
            .arg("Rotation", level(spot.yaw))
            .run()?
            .out::<Obj>("SpawnedVehicle")
            .ok()
            .filter(|vehicle| vehicle.is_alive())
            .ok_or("The game did not hand out the vehicle")?;
        mark_wet(self.id);
        release_from_garage(self.info.obj, 0.0);
        Ok(vehicle)
    }

    fn move_to(&self, spot: Spot) -> Result<Outcome> {
        let vehicle = match self.vehicle {
            Some(vehicle) => {
                self.unload(vehicle)?;
                move_vehicle(vehicle, spot.position, level(spot.yaw))?;
                vehicle
            }
            None => self.hand_out(spot)?,
        };
        let now = check_arrived(vehicle, spot)?;
        log!("  teleported to {}", self.describe(now));
        Ok(Outcome::Done)
    }
}

fn check_arrived(vehicle: Obj, spot: Spot) -> Result<FVector> {
    let at = location(vehicle).filter(|at| at.distance_xy(spot.position) <= TOLERANCE);
    at.ok_or_else(|| NOT_MOVED.into())
}
