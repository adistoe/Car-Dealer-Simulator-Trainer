//! Takes pictures in the photo studio.

use std::time::{Duration, Instant};

use super::parking::{check_movable, find_space, ground_below, move_vehicle};
use super::sale_ads::needs_photos;
use super::teleport::teleport;
use super::tracker::{self, Manager};
use super::types::{Lock, Outcome, Place, World};
use super::vehicles::{find_info, find_target, preset_bool};
use super::world::{component_location, location, rotation};
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, FRotator, FString, FVector, Mem, Obj, Result, Weak};

const NOT_LOADED: &str = "The photo studio is not loaded right now. Go closer to it.";
const NOT_READABLE: &str = "Photo studio not readable";
const OCCUPIED: &str = "The photo studio is occupied";
const SITTING: &str = "You are sitting in this vehicle";

/// How often the vehicle is turned if the studio does not accept it
const TURNS: usize = 3;

/// How far the pictures are.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum PhotoState {
    Busy,
    /// `parked` tells whether the vehicle was put on the wanted area
    Done {
        parked: bool,
    },
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum Phase {
    /// The vehicle comes to rest in the studio
    Settling,
    Shooting,
}

#[derive(Clone)]
struct Shoot {
    vehicle: Weak,
    zone: Weak,
    id: String,
    /// Where the vehicle was before
    home: (FVector, FRotator),
    last: Option<(FVector, FRotator)>,
    phase: Phase,
    turn: usize,
    photos_before: i32,
    /// Checks in a row without a movement
    still: u32,
    is_moved: bool,
    since: Instant,
}

static SHOOT: Shared<Option<Shoot>> = Shared::new(None);

fn photo_count(id: &str) -> Option<i32> {
    Call::new(tracker::manager(Manager::Economy), "GetPhotoCountForCar")
        .text("CarID", id)
        .run()
        .and_then(|mut r| r.out("Count"))
        .ok()
}

/// Removes the first (= older) pictures of a vehicle from the list.
fn drop_old_photos(id: &str, mut count: i32) {
    let Some((economy, list)) = tracker::manager(Manager::Economy)
        .and_then(|economy| Some((economy, economy.prop("PhotoInfos")?)))
        .filter(|(_, list)| list.size() == 16)
    else {
        return;
    };
    let memory = list.at(*economy);
    let photos: crate::ue::FArray = memory.read(0);
    let Some(data) = photos.data else {
        return;
    };
    let mut kept = 0;
    for photo in photos.values::<Option<Obj>>().collect::<Vec<_>>() {
        let is_old = count > 0
            && photo.filter(|photo| photo.is_alive()).is_some_and(|photo| {
                photo
                    .get::<FString>("CarIndex")
                    .is_some_and(|car| car.text() == id)
            });
        if is_old {
            count -= 1;
        } else {
            data.write(kept * size_of::<Option<Mem>>(), photo);
            kept += 1;
        }
    }
    memory.write(size_of::<Option<Mem>>(), kept as i32);
}

/// Loads the full textures of a vehicle, no matter how far away the player is.
fn load_textures(info: Obj, vehicle: Obj) {
    for object in [Some(vehicle), info.get_obj("WashableVehicle")]
        .into_iter()
        .flatten()
    {
        let _ = Call::new(object, "PrestreamTextures")
            .arg("Seconds", 15.0_f32)
            .arg("bEnableStreaming", true)
            .arg("CinematicTextureGroups", 0_i32)
            .run();
    }
}

/// Does the same as the studio's own start, but without the two seconds of flashes and sounds
/// before the pictures.
fn skip_flashes(world: &World, zone: Obj, vehicle: Obj) -> Result<()> {
    const NOT_POSSIBLE: &str = "The studio did not start";
    let info = vehicle.get_obj("VehicleInfoObject").ok_or(NOT_POSSIBLE)?;
    if zone.get("isProgress") != Some(false) {
        return Err(NOT_POSSIBLE.into());
    }
    let reserve = Call::new(info, "AddReservation")
        .arg("Owner", zone)
        .prepare()?;
    let energy = Call::new(world.game_mode, "AddUsage_Energy")
        .arg("Value", 5.0)
        .prepare()?;
    let start = Call::new(zone, "StartPhotoProcess").prepare()?;
    if !zone.set("ProcessVehicle", vehicle) {
        return Err(NOT_POSSIBLE.into());
    }
    reserve.run();
    zone.set("isProgress", true);
    energy.run();
    start.run();
    Ok(())
}

impl Shoot {
    fn objects(&self) -> Result<(Obj, Obj)> {
        self.vehicle
            .get()
            .zip(self.zone.get())
            .ok_or_else(|| NOT_LOADED.into())
    }

    fn place_in_studio(&mut self, world: &World) -> Result<()> {
        /// How the vehicle is turned at each attempt, for a long and for a wide studio
        const ALONG: [f64; TURNS] = [0.0, 180.0, -90.0];
        const ACROSS: [f64; TURNS] = [-90.0, 90.0, 0.0];
        let (vehicle, zone) = self.objects()?;
        let area = zone.get_obj("CarZoneBox").ok_or(NOT_READABLE)?;
        let zone_yaw = rotation(zone).ok_or(NOT_READABLE)?.yaw;
        let center = component_location(area).map_err(|_| NOT_READABLE)?;
        let extent: FVector = Call::new(area, "GetScaledBoxExtent")
            .run()
            .and_then(|mut r| r.out("ReturnValue"))
            .map_err(|_| NOT_READABLE)?;
        let ground = ground_below(world, center, 50.0, 400.0).ok_or(NOT_LOADED)?;
        self.is_moved = true;
        let turns = if extent.x > extent.y * 1.2 {
            ALONG
        } else {
            ACROSS
        };
        let to = FVector {
            z: ground + 5.0,
            ..center
        };
        let rotation = FRotator {
            yaw: zone_yaw + turns[self.turn],
            ..FRotator::default()
        };
        move_vehicle(vehicle, to, rotation)
    }

    /// Puts the vehicle back to where it was.
    fn bring_back(&self) {
        if let Some(vehicle) = self.vehicle.get().filter(|_| self.is_moved) {
            let (position, rotation) = self.home;
            let to = FVector {
                z: position.z + 3.0,
                ..position
            };
            let _ = move_vehicle(vehicle, to, rotation);
        }
    }

    /// Whether the vehicle has not moved since the last few checks.
    fn is_standing(&mut self, vehicle: Obj) -> bool {
        let Some(now) = location(vehicle).zip(rotation(vehicle)) else {
            return false;
        };
        let turned = |a: f64, b: f64| {
            let turn = (a - b).rem_euclid(360.0);
            turn.min(360.0 - turn)
        };
        let is_same = self.last.is_some_and(|(position, rotation)| {
            now.0.distance_xy(position) < 0.1
                && (now.0.z - position.z).abs() < 0.1
                && turned(now.1.pitch, rotation.pitch) < 0.05
                && turned(now.1.yaw, rotation.yaw) < 0.05
                && turned(now.1.roll, rotation.roll) < 0.05
        });
        self.still = if is_same { self.still + 1 } else { 0 };
        self.last = Some(now);
        self.still >= 3
    }

    fn start_studio(&mut self, world: &World) -> Result<()> {
        let (vehicle, zone) = self.objects()?;
        self.photos_before = photo_count(&self.id).unwrap_or(-1);
        if skip_flashes(world, zone, vehicle).is_err() {
            let started = Call::new(zone, "AutomationStartTask").run();
            if started.is_err() || zone.get("isProgress") != Some(true) {
                return Err("The studio did not start".into());
            }
        }
        self.phase = Phase::Shooting;
        self.since = Instant::now();
        log!("  studio started, {} pictures before", self.photos_before);
        Ok(())
    }

    /// Continues. Returns true once the pictures are there.
    fn step(&mut self, world: &World) -> Result<bool> {
        let (vehicle, zone) = self.objects()?;
        let is_busy = zone.get("isProgress") == Some(true);
        let age = self.since.elapsed();
        if self.phase == Phase::Shooting {
            if is_busy {
                if age > Duration::from_secs(45) {
                    return Err("The studio did not finish".into());
                }
                return Ok(false);
            }
            let new = photo_count(&self.id).unwrap_or(-1) - self.photos_before;
            if new <= 0 {
                return Err("The studio took no pictures".into());
            }
            drop_old_photos(&self.id, self.photos_before);
            log!("  {new} new pictures");
            return Ok(true);
        }
        if is_busy {
            return Err(OCCUPIED.into());
        }
        let is_accepted = zone.get::<Obj>("VehicleIn") == Some(vehicle);
        let is_settled = (self.is_standing(vehicle) && age > Duration::from_millis(1000))
            || age > Duration::from_millis(2500);
        if is_accepted && is_settled {
            if world.player() == Some(vehicle) {
                return Err(SITTING.into());
            }
            self.start_studio(world)?;
        } else if age > Duration::from_millis(3500) {
            self.turn += 1;
            if !self.is_moved || self.turn >= TURNS {
                return Err("The vehicle does not fit into the studio".into());
            }
            self.place_in_studio(world)?;
            self.since = Instant::now();
        }
        Ok(false)
    }
}

/// Stops and brings the vehicle back, unless the studio is already taking pictures.
pub fn abort_photos() {
    let is_settling = SHOOT
        .lock()
        .as_ref()
        .is_some_and(|shoot| shoot.phase == Phase::Settling);
    if is_settling && let Some(shoot) = SHOOT.take() {
        shoot.bring_back();
    }
}

/// Puts a vehicle into the photo studio. `step_photos` does the rest.
pub fn begin_photos(id: &str) -> Result<Outcome> {
    SHOOT.set(None);
    try_begin(id).inspect_err(|error| log!("  photo: {error}"))
}

/// The studio closest to the player.
fn nearest_studio(player: FVector) -> Option<Obj> {
    tracker::photo_zones()
        .into_iter()
        .filter(|zone| zone.get("bHidden") != Some(true))
        .filter_map(|zone| Some((zone, location(zone)?.distance_xy(player))))
        .min_by(|(_, a), (_, b)| a.total_cmp(b))
        .map(|(zone, _)| zone)
}

fn try_begin(id: &str) -> Result<Outcome> {
    let (world, info, lock) = find_target(id)?;
    if lock != Lock::Free {
        return Ok(Outcome::Locked(lock));
    }
    if info.garage {
        return Err("not possible in the garage".into());
    }
    let vehicle = info.vehicle().ok_or(NOT_READABLE)?;
    let pawn = world
        .player()
        .filter(|_| world.system.is_some())
        .ok_or("Player not found")?;
    if vehicle == pawn {
        return Err(SITTING.into());
    }
    if !preset_bool(info.obj, "CanBeSold") {
        return Err("The studio does not accept this vehicle".into());
    }
    tracker::refresh();
    if tracker::manager(Manager::Economy).is_none() {
        return Err(NOT_READABLE.into());
    }
    let zone = nearest_studio(location(pawn).unwrap_or_default()).ok_or(NOT_LOADED)?;
    let is_busy: bool = zone.get("isProgress").ok_or(NOT_READABLE)?;
    let is_reserved: bool = zone.get("AutomationStationReserved").ok_or(NOT_READABLE)?;
    let inside: Option<Obj> = zone.get("VehicleIn").ok_or(NOT_READABLE)?;
    if is_busy || is_reserved || zone.get_obj("PhotoZoneWidget").is_some() {
        return Err(OCCUPIED.into());
    }
    let home = location(vehicle)
        .zip(rotation(vehicle))
        .ok_or(NOT_READABLE)?;
    let mut shoot = Shoot {
        vehicle: Weak::new(vehicle),
        zone: Weak::new(zone),
        id: id.to_owned(),
        home,
        last: None,
        phase: Phase::Settling,
        turn: 0,
        photos_before: 0,
        still: 0,
        is_moved: false,
        since: Instant::now(),
    };
    if inside != Some(vehicle) {
        check_movable(vehicle, pawn, false)?;
        let is_blocked: bool = Call::new(zone, "CheckForObjectsInside")
            .run()
            .and_then(|mut r| r.out("Result"))
            .unwrap_or(true);
        if inside.is_some() || is_blocked {
            return Err(OCCUPIED.into());
        }
        if ground_below(&world, home.0, 100.0, 400.0).is_none() {
            return Err("The vehicle is too far away. Go closer to it".into());
        }
        shoot
            .place_in_studio(&world)
            .inspect_err(|_| shoot.bring_back())?;
    }
    load_textures(info.obj, vehicle);
    SHOOT.set(Some(shoot));
    Ok(Outcome::Done)
}

/// Whether the pictures can be taken before the vehicle is put on a parking area: only if it
/// needs some and a space is free.
pub fn can_shoot_first(id: &str, place: Place) -> bool {
    let Some((world, info)) = World::find()
        .ok()
        .and_then(|world| Some((world, find_info(&world, id)?)))
    else {
        return false;
    };
    tracker::ensure();
    let needs_photos = needs_photos(&world, info.obj, id).unwrap_or(false);
    let vehicle = info.vehicle();
    if vehicle.is_none() || !needs_photos {
        let place = match vehicle {
            _ if info.garage => "in the garage",
            Some(_) => "on the map",
            None => "not on the map",
        };
        log!("  parked first: {place}, needs pictures: {needs_photos}");
        return false;
    }
    find_space(
        &world,
        place,
        vehicle,
        preset_bool(info.obj, "IsHeavyWeightVehicle"),
    )
    .is_ok()
}

/// Continues with the pictures. Afterwards the vehicle goes to the area `park_in`, otherwise back
/// to where it was.
pub fn step_photos(park_in: Option<Place>) -> Result<PhotoState> {
    let Some(mut shoot) = SHOOT.take() else {
        return Err(NOT_LOADED.into());
    };
    match World::find().and_then(|world| shoot.step(&world)) {
        Ok(false) => {
            SHOOT.set(Some(shoot));
            Ok(PhotoState::Busy)
        }
        Ok(true) => {
            let parked =
                park_in.is_some_and(|place| teleport(&shoot.id, place) == Ok(Outcome::Done));
            if !parked {
                shoot.bring_back();
            }
            Ok(PhotoState::Done { parked })
        }
        Err(error) => {
            log!("  photo: {error}");
            shoot.bring_back();
            Err(error)
        }
    }
}
