//! Keeps the showroom full.

use std::collections::{BTreeMap, BTreeSet};
use std::time::{Duration, Instant};

use super::negotiation::online_vehicles;
use super::parking::{check_movable, is_slot_clear};
use super::sale_ads::sales_slots;
use super::timer::Throttle;
use super::types::{Info, World};
use super::vehicles::{
    car_id, car_name, color_of, describe, has_job, is_service_vehicle, preset_bool, vehicle_value,
};
use super::world::location;
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, FArray, FString, FVector, Obj, Weak, objects};

/// Which vehicle comes first.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum ShowOrder {
    #[default]
    Value,
    Cheap,
    Price,
    Condition,
    Year,
    Mileage,
}

impl ShowOrder {
    pub const ALL: [Self; 6] = [
        Self::Value,
        Self::Cheap,
        Self::Price,
        Self::Condition,
        Self::Year,
        Self::Mileage,
    ];
}

/// What to put into the showroom. Model and color are preferred, not required.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct ShowRules {
    pub order: ShowOrder,
    pub color: Option<usize>,
    pub model: Option<String>,
    /// Vehicles that stay where they are
    pub locked: BTreeSet<String>,
}

/// A vehicle that is for sale outside.
struct Candidate {
    slot: Obj,
    vehicle: Obj,
    info: Obj,
    ad: Obj,
    id: String,
}

impl Candidate {
    fn read(slot: Obj) -> Option<Self> {
        let vehicle = slot.get_obj("ParkingSlotVehicle")?;
        let info = vehicle.get_obj("VehicleInfoObject")?;
        let ad = info.get_obj("VehicleOffer")?;
        let is_ready = slot.get("ProperlyParked") == Some(true)
            && info.get("PlayerOwned") == Some(true)
            && info.get("CanCreateOffer") == Some(true)
            && preset_bool(info, "CanBeSold")
            && slot.get::<FString>("ParkingID")?.text()
                == ad.get::<FString>("ParkingSlotID")?.text();
        let id = car_id(info);
        (is_ready && !id.is_empty()).then_some(Self {
            slot,
            vehicle,
            info,
            ad,
            id,
        })
    }

    fn rank(&self, world: &World, order: ShowOrder) -> f64 {
        let describe = || {
            describe(
                world,
                &Info {
                    obj: self.info,
                    garage: false,
                },
                None,
            )
        };
        match order {
            ShowOrder::Value => vehicle_value(self.info),
            ShowOrder::Cheap => -vehicle_value(self.info),
            ShowOrder::Price => self.ad.get("OfferPrice").unwrap_or(0.0),
            ShowOrder::Condition => describe().condition,
            ShowOrder::Year => self.info.get::<i32>("ProductionYear").unwrap_or(0).into(),
            ShowOrder::Mileage => -describe().km,
        }
    }
}

/// The library of the game with the function behind its dialog at the turntables.
fn swap_library() -> Option<Obj> {
    static LIBRARY: Shared<Weak> = Shared::new(Weak::NONE);

    if let Some(library) = LIBRARY.get().get() {
        return Some(library);
    }
    let library = objects(0)
        .filter_map(|(_, object)| object)
        .find(|object| object.name().is("Default__BLF_Utils_C"))?;
    LIBRARY.set(Weak::new(library));
    Some(library)
}

/// The ads that customers are interested in.
#[derive(Default)]
struct BusyAds {
    /// A customer waits for the vehicle or negotiates about it
    talks: BTreeSet<Obj>,
    /// A customer is on the way to it
    wanted: BTreeSet<Obj>,
    online: Vec<String>,
}

impl BusyAds {
    /// `None` if they cannot be read.
    fn read(world: &World, customers: Obj) -> Option<Self> {
        let mut busy = Self::default();
        for list in ["CurrentClients", "OtherClients"] {
            let clients: FArray = customers.get(list)?;
            if !(0..=500).contains(&clients.num) {
                return None;
            }
            let clients = clients.values::<Option<Obj>>().flatten();
            for client in clients.filter(|client| client.is_alive()) {
                let ad: Option<Obj> = client.get("SelectedOffer")?;
                let waits: bool = client.get("isWaitignForNegotiation")?;
                let talks: bool = client.get("IsInNegotiation")?;
                if let Some(ad) = ad {
                    let ads = if waits || talks {
                        &mut busy.talks
                    } else {
                        &mut busy.wanted
                    };
                    ads.insert(ad);
                }
            }
        }
        busy.online = online_vehicles(world)?;
        Some(busy)
    }
}

#[derive(Default)]
struct Room {
    /// Since when each space is free
    free: BTreeMap<String, Instant>,
    /// The last vehicle that was put on each space
    last: BTreeMap<String, (String, Instant)>,
}

static ROOM: Shared<Option<Room>> = Shared::new(None);

/// Finds the spaces that have been free for a moment.
fn open_spaces(spaces: &[Obj], cars: &[Candidate], player: FVector) -> Vec<(Obj, String)> {
    let mut room = ROOM.take().unwrap_or_default();
    let now = Instant::now();
    let mut free = BTreeMap::new();
    let mut open = Vec::new();
    for &space in spaces {
        // A sold vehicle is deleted at once, but the space refers to it until the engine cleans up.
        let is_empty = space
            .get::<Option<Obj>>("ParkingSlotVehicle")
            .is_some_and(|on| on.is_none_or(|vehicle| !vehicle.is_alive()));
        let id = space
            .get::<FString>("ParkingID")
            .map(|id| id.text())
            .unwrap_or_default();
        if !is_empty || id.is_empty() || space.get("bHidden") != Some(false) {
            continue;
        }
        let Some(at) = location(space).filter(|_| is_slot_clear(space)) else {
            continue;
        };
        let since = room.free.get(&id).copied().unwrap_or(now);
        free.insert(id.clone(), since);
        let is_player_near = at.distance_xy(player) < 300.0 && (at.z - player.z).abs() < 400.0;
        // The game did not keep it there.
        let is_rejected = room.last.get(&id).is_some_and(|(car, at)| {
            now - *at < Duration::from_secs(60) && cars.iter().any(|c| c.id == *car)
        });
        if now - since >= Duration::from_millis(400) && !is_player_near && !is_rejected {
            open.push((space, id));
        }
    }
    room.free = free;
    ROOM.set(Some(room));
    open
}

/// The vehicles that may be moved, the best one first.
fn sort_candidates(
    world: &World,
    rules: &ShowRules,
    cars: Vec<Candidate>,
    busy: &BusyAds,
    pawn: Obj,
) -> Vec<Candidate> {
    let is_movable = |car: &Candidate| {
        !busy.talks.contains(&car.ad)
            && !busy.online.contains(&car.id)
            && !rules.locked.contains(&car.id)
            && !has_job(&car.id)
            && car.vehicle.get("VehicleAutomationIsAutomated") == Some(false)
            && !is_service_vehicle(&car.id, Some(car.vehicle))
            && check_movable(car.vehicle, pawn, false).is_ok()
    };
    let mut list: Vec<(u8, f64, Candidate)> = cars
        .into_iter()
        .filter(is_movable)
        .map(|car| {
            let is_model = rules
                .model
                .as_ref()
                .is_some_and(|m| *m == car_name(world, car.info, &car.id));
            let is_color = rules.color.is_some() && color_of(car.info) == rules.color;
            let fits = 4 * u8::from(!busy.wanted.contains(&car.ad))
                + 2 * u8::from(is_model)
                + u8::from(is_color);
            (fits, car.rank(world, rules.order), car)
        })
        .collect();
    list.sort_by(|a, b| b.0.cmp(&a.0).then_with(|| b.1.total_cmp(&a.1)));
    list.into_iter().map(|(_, _, car)| car).collect()
}

fn is_allowed(space: Obj, car: &Candidate) -> bool {
    let is_heavy = preset_bool(car.info, "IsHeavyWeightVehicle");
    let flag = if is_heavy {
        "AllowHeavyWeightVehicles"
    } else {
        "AllowLightWeightVehicles"
    };
    space.get(flag) == Some(true)
        && Call::new(space, "IsVehicleTypeAllowedForSlot")
            .arg("VehicleInfo", car.info)
            .run()
            .and_then(|mut r| r.out("Result"))
            .unwrap_or(false)
}

/// Fills a free space of the showroom with a vehicle that is for sale outside. Returns its name.
///
/// A vehicle that a customer waits for or negotiates about, also online, stays where it is. One
/// that a customer is only on the way to is taken last; the game lets them look for another
/// vehicle then.
pub fn showroom_tick(world: &World, rules: &ShowRules) -> Option<String> {
    static NEXT: Throttle = Throttle::new();
    if !NEXT.start(Duration::from_millis(250)) {
        return None;
    }
    let pawn = world.player()?;
    pawn.get_obj("Controller")?;
    let player = location(pawn)?;
    let customers = world.game_mode.get_obj("CustomerSystem")?;
    let widgets = world.open_widgets().unwrap_or_default();
    if widgets
        .iter()
        .any(|widget| widget.is_a("WBP_ManageExpositionPopup_C"))
    {
        return None; // the player is choosing a vehicle
    }
    let (spaces, outside): (Vec<Obj>, Vec<Obj>) = sales_slots(world)?
        .into_iter()
        .map(|(_, slot)| slot)
        .partition(|slot| slot.is_a("BP_ParkingSlot_Indoor_C"));
    let cars: Vec<Candidate> = outside
        .into_iter()
        .filter(|slot| !slot.is_a("BP_VehicleService_ParkingSlot_C"))
        .filter_map(Candidate::read)
        .collect();
    if cars.is_empty() || spaces.is_empty() {
        if let Some(room) = ROOM.lock().as_mut() {
            room.free.clear();
        }
        return None;
    }
    let open = open_spaces(&spaces, &cars, player);
    if open.is_empty() {
        return None;
    }
    let busy = BusyAds::read(world, customers)?;
    let cars = sort_candidates(world, rules, cars, &busy, pawn);
    let library = swap_library()?;
    // One vehicle per check
    let (car, (space, id)) = cars
        .iter()
        .find_map(|car| Some((car, open.iter().find(|(space, _)| is_allowed(*space, car))?)))?;
    let name = car_name(world, car.info, &car.id);
    let result = Call::new(library, "SwapVehicleBetweenParkingSlots")
        .arg("ParkingSlotA", car.slot)
        .arg("ParkingSlotB", *space)
        .arg("__WorldContext", world.game_mode)
        .run();
    let is_done = result.is_ok()
        && space.get::<Obj>("ParkingSlotVehicle") == Some(car.vehicle)
        && car
            .ad
            .get::<FString>("ParkingSlotID")
            .is_some_and(|now| now.text() == *id);
    if let Some(room) = ROOM.lock().as_mut() {
        room.last
            .insert(id.clone(), (car.id.clone(), Instant::now()));
        room.free.remove(id);
    }
    let failed = if is_done { "" } else { " failed" };
    let error = result
        .err()
        .map(|error| format!(" {error}"))
        .unwrap_or_default();
    log!("showroom: {name} to {id}{failed}{error}");
    is_done.then_some(name)
}
