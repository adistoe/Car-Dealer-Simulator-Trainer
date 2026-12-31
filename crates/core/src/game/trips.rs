//! Teleports the player to the barn find, into the office or to a point on the map.

use std::f64::consts::FRAC_PI_4;
use std::iter;
use std::time::{Duration, Instant};

use super::area_loading::add_source;
use super::parking::{check_movable, ground_below, move_vehicle};
use super::tracker::{self, Manager};
use super::types::World;
use super::world::{call_logged, find_class, location, rotation};
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, FArray, FRotator, FTransform, FVector, Obj, Result, Weak};

const NO_BARN: &str = "There is no barn find right now. Buy a ticket in the pawn shop first";
const LONGEST: Duration = Duration::from_secs(25);
/// The same while the screen is black
const LONGEST_BLACK: Duration = Duration::from_secs(8);

/// The middle of a standing player above the ground
const STANDING: f64 = 110.0;

/// The area is certainly loaded within this distance.
const NEARBY: f64 = 5000.0;

/// Above and below everything on the map. The underground garage is deeper.
const TOP: f64 = 30_000.0;
const BOTTOM: f64 = -5000.0;

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Goal {
    Barn,
    Office,
    /// A point on the map, without a height
    Map(FVector),
}

/// A trip that waits until the area is loaded.
#[derive(Clone, Copy)]
struct Trip {
    goal: Goal,
    since: Instant,
    /// An invisible object at the destination, for loading the area
    marker: Weak,
    /// The camera while the screen is black
    camera: Weak,
}

static TRIP: Shared<Option<Trip>> = Shared::new(None);

struct Barn {
    inside: FVector,
    is_open: bool,
}

fn find_barn() -> Result<Barn> {
    tracker::ensure();
    let finds = tracker::manager(Manager::BarnFinds).ok_or(NO_BARN)?;
    if finds.get("bHasActiveBarnFind") != Some(true) {
        return Err(NO_BARN.into());
    }
    let read = || {
        let treasure = finds.prop("ActiveTreasure")?;
        let flag = |name: &str| {
            let flag = treasure.structure()?.find_prop(name)?;
            flag.load::<bool>(treasure.at(*finds))
        };
        // Empty if the barn holds boxes instead of a vehicle
        let of_vehicle = || {
            let vehicle = treasure.structure()?.find_prop("VehicleData")?;
            let data = vehicle.at(treasure.at(*finds));
            let place = vehicle.structure()?.find_prop("VehicleSpawnTransform")?;
            let position = place.load::<FTransform>(data)?.position;
            (position != FVector::default()).then_some(position)
        };
        let middle = || Some(treasure.member(*finds, "SearchAreaCenter")?.get());
        Some((
            Barn {
                inside: of_vehicle().or_else(middle)?,
                is_open: flag("bIsBarnOpened")?,
            },
            flag("bIsClaimed")?,
        ))
    };
    match read() {
        Some((_, true)) => Err("The barn find was already collected".into()),
        Some((barn, false)) => Ok(barn),
        None => Err("The barn find cannot be read".into()),
    }
}

/// A place in front of the door, away from the middle of the barn.
fn before_door(inside: FVector, door: FVector, distance: f64) -> (f64, f64) {
    let (dx, dy) = (door.x - inside.x, door.y - inside.y);
    let length = dx.hypot(dy).max(1.0);
    (
        door.x + dx / length * distance,
        door.y + dy / length * distance,
    )
}

/// Where to go and in which direction to look, `None` if the area is not loaded yet.
fn find_place(world: &World, barn: &Barn, by_car: bool) -> Option<(FVector, f64)> {
    let doors = tracker::barn_doors();
    let door = doors
        .into_iter()
        .filter_map(location)
        .filter(|door| door.distance_xy(barn.inside) < 3000.0)
        .min_by(|a, b| {
            let distance = |door: &FVector| door.distance_xy(barn.inside);
            distance(a).total_cmp(&distance(b))
        });
    let Some(door) = door else {
        // An open barn can be entered right away.
        let ground = ground_below(world, barn.inside, 100.0, 1000.0).filter(|_| barn.is_open)?;
        return Some((
            FVector {
                z: ground,
                ..barn.inside
            },
            0.0,
        ));
    };
    let (x, y) = before_door(barn.inside, door, if by_car { 900.0 } else { 250.0 });
    let ground = ground_below(world, FVector { x, y, z: door.z }, 100.0, 1500.0)?;
    let yaw = (door.y - y).atan2(door.x - x).to_degrees();
    Some((FVector { x, y, z: ground }, yaw))
}

/// Turns the player and their view.
fn look(pawn: Obj, rotation: FRotator) {
    call_logged(
        Call::new(pawn.get_obj("Controller"), "SetControlRotation").arg("NewRotation", rotation),
    );
}

fn facing(from: FVector, to: FVector) -> FRotator {
    FRotator {
        yaw: (to.y - from.y).atan2(to.x - from.x).to_degrees(),
        ..FRotator::default()
    }
}

/// Looks for enough space near this point, unlike setting the position. Returns false without it.
fn teleport(pawn: Obj, to: FVector, rotation: FRotator) -> Result<bool> {
    Call::new(pawn, "K2_TeleportTo")
        .arg("DestLocation", to)
        .arg("DestRotation", rotation)
        .run()?
        .out("ReturnValue")
}

fn has_arrived(pawn: Obj, to: FVector) -> Result<()> {
    if location(pawn).is_none_or(|at| at.distance_xy(to) > 300.0) {
        return Err("The game did not move you".into());
    }
    log!("trip: {:.0} {:.0} {:.0}", to.x, to.y, to.z);
    Ok(())
}

fn find_player(world: &World) -> Result<Obj> {
    let pawn = world
        .player()
        .filter(|_| world.system.is_some())
        .ok_or("Player not found")?;
    if pawn.is_a("BP_VehicleBase_C") || pawn.is_a("BP_PlayerCharacter_C") {
        Ok(pawn)
    } else {
        Err("Close what you are doing in the game first".into())
    }
}

/// Returns false if the area is not loaded yet.
fn try_barn(world: &World) -> Result<bool> {
    let barn = find_barn()?;
    let pawn = find_player(world)?;
    let is_car = pawn.is_a("BP_VehicleBase_C");
    let Some((mut to, yaw)) = find_place(world, &barn, is_car) else {
        return Ok(false);
    };
    let rotation = FRotator {
        yaw,
        ..FRotator::default()
    };
    if is_car {
        check_movable(pawn, pawn, true)?;
        to.z += 40.0;
        move_vehicle(pawn, to, rotation)?;
    } else {
        to.z += STANDING;
        Call::new(pawn, "K2_SetActorLocationAndRotation")
            .arg("NewLocation", to)
            .arg("NewRotation", rotation)
            .arg("bSweep", false)
            .arg("bTeleport", true)
            .run()?;
        look(pawn, rotation);
    }
    has_arrived(pawn, to)?;
    Ok(true)
}

/// The office computer and where the game puts the player who uses it. Both move with the level
/// of the office.
fn find_desk() -> Result<(FVector, FVector)> {
    tracker::ensure();
    let read = || {
        let computer = tracker::computers().into_iter().next()?;
        let at = location(computer)?;
        let levels = computer.prop("ComputerTransform")?;
        let level = levels.inner()?;
        let position = |entry, name| {
            let place = level.structure()?.find_prop_prefix(name)?;
            Some(place.load::<FTransform>(entry)?.position)
        };
        let (distance, seat) = levels
            .load::<FArray>(*computer)?
            .elements(level.size())
            .take(10)
            .filter_map(|entry| {
                let distance = position(entry, "ComputerTransform")?.distance_xy(at);
                Some((distance, position(entry, "PlayerCharacterTransform")?))
            })
            .min_by(|a, b| a.0.total_cmp(&b.0))?;
        (distance < 500.0 && seat.distance_xy(at) < 500.0).then_some((at, seat))
    };
    read().ok_or_else(|| "The office cannot be found".into())
}

/// A point further away from the desk.
fn step_back(desk: FVector, seat: FVector, distance: f64) -> FVector {
    let (dx, dy) = (seat.x - desk.x, seat.y - desk.y);
    let length = dx.hypot(dy).max(1.0);
    FVector {
        x: seat.x + dx / length * distance,
        y: seat.y + dy / length * distance,
        z: seat.z,
    }
}

/// Returns false if the office is not loaded yet.
fn try_office(world: &World) -> Result<bool> {
    let pawn = find_player(world)?;
    if pawn.is_a("BP_VehicleBase_C") {
        return Err("Get out of your vehicle first".into());
    }
    let (desk, seat) = find_desk()?;
    let is_far = location(pawn).is_none_or(|at| at.distance_xy(desk) > NEARBY);
    if is_far && !is_ready(seat) {
        return Ok(false);
    }
    let Some(ground) = ground_below(world, seat, 0.0, 250.0) else {
        return Ok(false);
    };
    for distance in [0.0, 60.0, 120.0] {
        let to = FVector {
            z: ground + STANDING,
            ..step_back(desk, seat, distance)
        };
        let rotation = facing(to, desk);
        if teleport(pawn, to, rotation)? {
            look(pawn, rotation);
            has_arrived(pawn, to)?;
            return Ok(true);
        }
    }
    Err("Not enough space here".into())
}

/// The ground at this point if nothing is above it.
fn open_ground(world: &World, at: FVector) -> Option<f64> {
    const WORLD_STATIC: u8 = 0;
    let top = ground_below(world, at, TOP, -BOTTOM)?;
    let mut result = Call::new(world.system, "LineTraceMultiForObjects")
        .arg("WorldContextObject", world.game_mode)
        .arg("Start", FVector { z: TOP, ..at })
        .arg("End", FVector { z: BOTTOM, ..at })
        .array("ObjectTypes", &[WORLD_STATIC])
        .run()
        .ok()?;
    let (hits, params) = result.param("OutHits").ok()?;
    let hit = hits.inner()?;
    let point = hit.structure()?.find_prop("ImpactPoint")?;
    let lowest = hits
        .load::<FArray>(params)?
        .elements(hit.size())
        .filter_map(|entry| point.load::<FVector>(entry))
        .map(|point| point.z)
        .min_by(f64::total_cmp)?;
    (top - lowest < 300.0).then_some(top)
}

/// Points around the middle, the nearest first.
fn around(middle: FVector) -> impl Iterator<Item = FVector> {
    let ring = move |radius: f64| {
        (0..8).map(move |i| {
            let (sin, cos) = (f64::from(i) * FRAC_PI_4).sin_cos();
            FVector {
                x: middle.x + cos * radius,
                y: middle.y + sin * radius,
                ..middle
            }
        })
    };
    iter::once(middle).chain((1..=16).flat_map(move |i| ring(f64::from(i) * 250.0)))
}

/// Whether the ground around a point is even enough for a vehicle.
fn is_even(world: &World, at: FVector) -> bool {
    around(FVector { z: 0.0, ..at })
        .skip(1)
        .take(8)
        .all(|point| {
            ground_below(world, point, TOP, -BOTTOM).is_some_and(|z| (z - at.z).abs() < 120.0)
        })
}

/// Goes to the nearest free place outdoors. Returns false if the area is not loaded yet.
fn try_map(world: &World, goal: FVector) -> Result<bool> {
    let pawn = find_player(world)?;
    let is_car = pawn.is_a("BP_VehicleBase_C");
    if is_car {
        check_movable(pawn, pawn, true)?;
    }
    let is_far = location(pawn).is_none_or(|at| at.distance_xy(goal) > NEARBY);
    if is_far && !is_ready(goal) {
        return Ok(false);
    }
    let rotation = FRotator {
        yaw: rotation(pawn).map_or(0.0, |rotation| rotation.yaw),
        ..FRotator::default()
    };
    let places = around(goal)
        .filter_map(|at| open_ground(world, at).map(|z| FVector { z, ..at }))
        .filter(|&at| !is_car || is_even(world, at));
    for at in places {
        let to = FVector {
            z: at.z + if is_car { 40.0 } else { STANDING },
            ..at
        };
        if is_car {
            move_vehicle(pawn, to, rotation)?;
        } else if !teleport(pawn, to, rotation)? {
            continue;
        }
        close_map(world);
        has_arrived(pawn, to)?;
        return Ok(true);
    }
    let is_loading = TRIP
        .get()
        .is_some_and(|trip| trip.since.elapsed() < LONGEST_BLACK);
    if is_loading {
        Ok(false)
    } else {
        Err("There is no free place at this point of the map".into())
    }
}

/// The HUD and the map of the game if it is open.
fn open_map(world: &World) -> Option<(Obj, Obj)> {
    let hud = world.controller()?.get_obj("MyHUD")?;
    let map = hud.get_obj("WorldMap").filter(|map| map.is_alive())?;
    let is_open: bool = Call::new(map, "IsInViewport")
        .run()
        .and_then(|mut result| result.out("ReturnValue"))
        .ok()?;
    is_open.then_some((hud, map))
}

fn close_map(world: &World) {
    if let Some((hud, map)) = open_map(world) {
        // Otherwise it stays draggable if it misses that the mouse button is released.
        map.set("MouseLeftDown", false);
        call_logged(Call::new(hud, "ToggleWorldMap"));
    }
}

/// Goes to where the mouse is on the map of the game and closes it. `None` if it is not open.
pub fn go_to_mouse() -> Option<(Goal, Result<bool>)> {
    let world = World::find().ok()?;
    let (_, map) = open_map(&world)?;
    let read = || -> Result<([f64; 2], FVector)> {
        let on_map = Call::new(map, "MousePositionToMapPosition")
            .run()?
            .out("MapPosition")?;
        let at = Call::new(map, "CoordsToWorldLocation")
            .arg("Coords", on_map)
            .run()?
            .out("Location")?;
        Ok((on_map, at))
    };
    let (on_map, at) = read().inspect_err(|error| log!("map: {error}")).ok()?;
    if !on_map.iter().all(|value| (0.0..=1000.0).contains(value)) {
        return None;
    }
    log!("map: {on_map:.0?} is {:.0} {:.0}", at.x, at.y);
    let goal = Goal::Map(FVector { z: 0.0, ..at });
    let result = go_to(goal);
    if result == Ok(false) {
        close_map(&world);
    }
    Some((goal, result))
}

fn try_go(world: &World, goal: Goal) -> Result<bool> {
    match goal {
        Goal::Barn => try_barn(world),
        Goal::Office => try_office(world),
        Goal::Map(at) => try_map(world, at),
    }
}

/// Asks the engine whether everything around a point is loaded.
fn is_loaded(at: FVector) -> Option<bool> {
    const ACTIVATED: u8 = 2;
    const RADIUS: f32 = 5000.0;
    const IS_SPATIAL: u64 = 1 << 8;
    tracker::ensure();
    let partition = tracker::manager(Manager::WorldPartition)?;
    // The rest stays empty: no layers, grids or shapes.
    let mut source = [0_u64; 33];
    source[..3].copy_from_slice(&[at.x.to_bits(), at.y.to_bits(), at.z.to_bits()]);
    source[3] = RADIUS.to_bits().into();
    source[6] = IS_SPATIAL;
    let function = partition.class()?.find_func("IsStreamingCompleted")?;
    let sources = function.find_prop("QuerySources")?.inner()?;
    if sources.size() != size_of_val(&source) {
        return None;
    }
    Call::with_function(partition, function)
        .arg("QueryState", ACTIVATED)
        .array("QuerySources", &[source])
        .arg("bExactState", false)
        .run()
        .and_then(|mut result| result.out("ReturnValue"))
        .ok()
}

/// Whether the player can go to a point: its area is loaded, or got enough time for it.
fn is_ready(at: FVector) -> bool {
    is_loaded(at) == Some(true)
        || TRIP
            .get()
            .is_some_and(|trip| trip.since.elapsed() > Duration::from_secs(1))
}

/// Fades the picture of the game to black or back, like the game before it moves the player.
fn fade(camera: Obj, from: f32, to: f32) -> bool {
    call_logged(
        Call::new(camera, "StartCameraFade")
            .arg("FromAlpha", from)
            .arg("ToAlpha", to)
            .arg("duration", 0.25_f32)
            .arg("Color", [0.0_f32, 0.0, 0.0, 1.0])
            .arg("bShouldFadeAudio", false)
            .arg("bHoldWhenFinished", to > 0.0),
    )
}

fn hide_screen(world: &World) -> Weak {
    let camera = world
        .controller()
        .and_then(|controller| controller.get_obj("PlayerCameraManager"));
    camera.filter(|&camera| fade(camera, 0.0, 1.0)).into()
}

/// Loads the area around the goal.
fn start_trip(world: &World, goal: Goal) -> Result<Trip> {
    let position = match goal {
        Goal::Barn => find_barn()?.inside,
        Goal::Office => find_desk()?.1,
        Goal::Map(at) => at,
    };
    let at = FTransform {
        position,
        ..FTransform::default()
    };
    let class = find_class("TargetPoint").ok_or("The area cannot be loaded")?;
    let marker: Obj = Call::new(world.gameplay, "BeginDeferredActorSpawnFromClass")
        .arg("WorldContextObject", world.game_mode)
        .arg("ActorClass", class)
        .arg("SpawnTransform", at)
        .arg("CollisionHandlingOverride", 1_u8)
        .run()?
        .out("ReturnValue")?;
    let source = Call::new(world.gameplay, "FinishSpawningActor")
        .arg("Actor", marker)
        .arg("SpawnTransform", at)
        .run()
        .and_then(|_| add_source(marker));
    match source {
        Ok(_) => Ok(Trip {
            goal,
            since: Instant::now(),
            marker: Weak::new(marker),
            // A barn can take long.
            camera: if goal == Goal::Barn {
                Weak::NONE
            } else {
                hide_screen(world)
            },
        }),
        Err(error) => {
            call_logged(Call::new(marker, "K2_DestroyActor"));
            Err(error)
        }
    }
}

/// Teleports the player. Returns false if the area is being loaded first; `trip_tick` goes on then.
pub fn go_to(goal: Goal) -> Result<bool> {
    let world = World::find()?;
    stop_trip();
    if goal == Goal::Barn {
        tracker::refresh();
    }
    if try_go(&world, goal)? {
        return Ok(true);
    }
    TRIP.set(Some(start_trip(&world, goal)?));
    Ok(false)
}

/// Ends the trip, unloads the area and shows the picture again.
pub fn stop_trip() {
    let Some(trip) = TRIP.take() else {
        return;
    };
    if let Some(marker) = trip.marker.get() {
        call_logged(Call::new(marker, "K2_DestroyActor"));
    }
    if let Some(camera) = trip.camera.get() {
        fade(camera, 1.0, 0.0);
    }
    log!("trip ended after {} ms", trip.since.elapsed().as_millis());
}

pub fn is_travelling() -> bool {
    TRIP.get().is_some()
}

/// Continues a trip. Returns the result once it has ended.
pub fn trip_tick() -> Option<(Goal, Result<()>)> {
    let trip = TRIP.get()?;
    if trip.goal == Goal::Barn {
        tracker::step(); // finds the door
    }
    let longest = if trip.goal == Goal::Barn {
        LONGEST
    } else {
        LONGEST_BLACK
    };
    let result = match World::find().and_then(|world| try_go(&world, trip.goal)) {
        Ok(true) => Ok(()),
        Ok(false) if trip.since.elapsed() < longest => return None,
        Ok(false) => Err("The game did not load this area in time".into()),
        Err(error) => Err(error),
    };
    stop_trip();
    Some((trip.goal, result))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stands_outside() {
        let at = |x, y| FVector { x, y, z: 0.0 };
        assert_eq!(
            before_door(at(0.0, 0.0), at(0.0, 400.0), 250.0),
            (0.0, 650.0)
        );
        assert_eq!(
            before_door(at(100.0, 0.0), at(-300.0, 0.0), 100.0),
            (-400.0, 0.0)
        );
    }

    #[test]
    fn searches_the_nearest_first() {
        let middle = FVector {
            x: 5.0,
            ..FVector::default()
        };
        let distances: Vec<f64> = around(middle).map(|at| at.distance_xy(middle)).collect();
        assert_eq!(distances.len(), 129);
        assert_eq!(distances[0], 0.0);
        assert!(distances.windows(2).all(|pair| pair[0] < pair[1] + 0.001));
    }

    #[test]
    fn stands_at_the_desk() {
        let at = |x, y| FVector { x, y, z: 5.0 };
        assert_eq!(
            step_back(at(0.0, 0.0), at(0.0, 100.0), 60.0),
            at(0.0, 160.0)
        );
        assert_eq!(facing(at(0.0, 100.0), at(0.0, 0.0)).yaw, -90.0);
    }
}
