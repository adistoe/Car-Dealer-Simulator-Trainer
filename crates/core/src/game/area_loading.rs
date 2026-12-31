//! Loads a distant area before something is teleported there.
//!
//! The world is loaded around "streaming sources", normally only the player. The mod adds one more
//! of the engine's own kind at the destination, waits until the ground and the spaces are there,
//! and removes it again after the teleport.

use std::time::{Duration, Instant};

use super::parking::{NOT_LOADED, find_slots, ground_below, truck_zone};
use super::timer::Throttle;
use super::tracker;
use super::types::{Info, Lock, Place, World};
use super::vehicles::find_infos;
use super::world::{find_class, location};
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, FTransform, Obj, Result, Weak};

/// Whether an area is loaded.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum AreaState {
    Ready,
    /// Ask again soon
    Loading,
}

#[derive(Clone, Copy)]
struct Stream {
    component: Weak,
    owner: Weak,
    since: Instant,
    ready: Option<Instant>,
    checked: Option<Instant>,
    release: Option<Instant>,
}

static STREAM: Shared<Option<Stream>> = Shared::new(None);

pub fn release_area() {
    let Some(stream) = STREAM.take() else {
        return;
    };
    if let Some(component) = stream.component.get() {
        let result = Call::new(component, "K2_DestroyComponent")
            .arg("Object", stream.owner.get().unwrap_or(component))
            .run();
        match result {
            Ok(_) => log!("  area released"),
            Err(error) => log!("  area released: {error}"),
        }
    }
}

/// Lets the vehicles come to rest first.
pub fn release_area_later() {
    if let Some(stream) = STREAM.lock().as_mut() {
        stream.release = Some(Instant::now() + Duration::from_secs(8));
    }
}

pub fn release_area_tick() {
    let release = STREAM.get().and_then(|stream| stream.release);
    if release.is_some_and(|release| Instant::now() > release) {
        release_area();
    }
}

fn is_area_usable(world: &World, place: Place) -> bool {
    if place.is_truck_zone() {
        return truck_zone(place)
            .and_then(location)
            .is_some_and(|at| ground_below(world, at, 200.0, 400.0).is_some());
    }
    tracker::refresh();
    find_slots(world, None).iter().any(|slot| {
        slot.place == place && ground_below(world, slot.position, 100.0, 250.0).is_some()
    })
}

/// Adds a streaming source to an object at the destination.
pub fn add_source(owner: Obj) -> Result<Obj> {
    let class = find_class("WorldPartitionStreamingSourceComponent").ok_or(NOT_LOADED)?;
    Call::new(owner, "AddComponentByClass")
        .arg("Class", class)
        .arg("bManualAttachment", false)
        .arg("RelativeTransform", FTransform::default())
        .arg("bDeferredFinish", false)
        .run()
        .and_then(|mut r| r.out::<Obj>("ReturnValue"))
        .inspect_err(|error| log!("  area: {error}"))
        .ok()
        .filter(|component| component.is_alive())
        .ok_or_else(|| NOT_LOADED.into())
}

fn start_stream(owner: Obj, place: Place) -> Result<Stream> {
    let component = add_source(owner)?;
    log!("  loading area {}", place.0);
    Ok(Stream {
        component: Weak::new(component),
        owner: Weak::new(owner),
        since: Instant::now(),
        ready: None,
        checked: None,
        release: None,
    })
}

/// Loads an area if necessary. Called again until it is ready.
pub fn prepare_area(place: Place) -> Result<AreaState> {
    if !place.is_truck_zone() && !place.is_parking_area() {
        return Ok(AreaState::Ready);
    }
    let world = World::find()?;
    let owner = truck_zone(if place == Place::WHOLESALER {
        Place::WHOLESALER
    } else {
        Place::OFFICE
    });
    let mut stream = STREAM.get();
    if stream.is_some_and(|s| s.component.get().is_some() && s.owner.get() != owner) {
        release_area();
        stream = None;
    }
    let Some(mut stream) = stream.filter(|s| s.component.get().is_some()) else {
        STREAM.set(None);
        if is_area_usable(&world, place) {
            return Ok(AreaState::Ready);
        }
        let stream = start_stream(owner.ok_or(NOT_LOADED)?, place)?;
        STREAM.set(Some(stream));
        return Ok(AreaState::Loading);
    };

    stream.release = None;
    let is_ready = stream
        .ready
        .is_some_and(|since| since.elapsed().as_millis() > 1500);
    let is_waiting = stream.ready.is_some()
        || stream
            .checked
            .is_some_and(|checked| checked.elapsed().as_millis() < 700);
    if !is_ready && !is_waiting {
        stream.checked = Some(Instant::now());
        let age = stream.since.elapsed();
        let is_complete = Call::new(stream.component.get(), "IsStreamingCompleted")
            .run()
            .and_then(|mut r| r.out("ReturnValue"))
            .unwrap_or(false);
        if (is_complete || age > Duration::from_secs(15)) && is_area_usable(&world, place) {
            stream.ready = Some(Instant::now());
            log!("  area loaded after {} ms", age.as_millis());
        } else if age.as_secs() >= 25 {
            release_area();
            return Err("The game did not load this area in time".into());
        }
    }
    STREAM.set(Some(stream));
    Ok(if is_ready {
        AreaState::Ready
    } else {
        AreaState::Loading
    })
}

/// The underground garage reserves a vehicle that the player drives in. The game's function for
/// handing it out leaves that reservation, and the vehicle would stay "in use" forever.
/// Reservations by anything else are never touched, nor those of a garage closer than `least`.
pub fn release_from_garage(info: Obj, least: f64) -> bool {
    let Some(at) = info.get_obj("Vehicle").and_then(location) else {
        return false;
    };
    let mut released = false;
    for owner in info.objects("ReservedBy") {
        let is_garage = owner.is_readable(64)
            && owner.is_alive()
            && owner
                .class()
                .is_some_and(|class| class.name().text().starts_with("BP_UndergroundGarage"));
        let is_far = || {
            least <= 0.0 || location(owner).is_some_and(|garage| at.distance_xy(garage) >= least)
        };
        if is_garage && is_far() {
            released |=
                super::world::call_logged(Call::new(info, "RemoveReservation").arg("Owner", owner));
        }
    }
    released
}

/// Frees vehicles that an earlier version left reserved.
pub fn release_tick(world: &World) {
    static NEXT: Throttle = Throttle::new();
    if !NEXT.start(Duration::from_secs(5)) {
        return;
    }
    let player = world.player();
    let is_stuck = |info: &Info| {
        info.lock() == Lock::InUse
            && info.is_owned()
            && !info.garage
            && info.obj.get::<Obj>("Vehicle") != player
    };
    for info in find_infos(world)
        .unwrap_or_default()
        .iter()
        .filter(|info| is_stuck(info))
    {
        if release_from_garage(info.obj, 3000.0) {
            log!("released from the underground garage: [{}]", info.id());
        }
    }
}
