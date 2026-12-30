//! Parking spaces: finds free ones and puts vehicles there.

use std::collections::HashMap;

use super::tracker::{self, Manager};
use super::types::{Area, Info, Place, World};
use super::vehicles::{Entry, find_info, find_infos, texts};
use super::world::{component_location, location, rotation};
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, FRotator, FString, FVector, MapView, Obj, Result, Weak};

pub const NOT_LOADED: &str = "This parking area is not loaded right now. Go closer to it.";
pub const NO_FREE_SPACE: &str = "No free space in this area";
const NO_SPACE_HERE: &str = "Not enough space here";

/// The object type "Vehicle" for collision checks
const VEHICLE_TYPE: u8 = 4;

/// The game puts the cab of the transporter this far in front of the middle
pub const CAB_AHEAD: f64 = 1300.0;

/// A parking space.
#[derive(Clone)]
pub struct Slot {
    pub obj: Obj,
    pub place: Place,
    pub order: i32,
    pub id: String,
    pub position: FVector,
    pub yaw: f64,
    pub heavy: bool,
    /// The game says so or a vehicle stands on it
    pub taken: bool,
    pub car: Option<Obj>,
}

/// Where to put a vehicle.
#[derive(Clone, Copy, Debug)]
pub struct Spot {
    pub position: FVector,
    pub yaw: f64,
}

impl Slot {
    /// How the game parks a vehicle here.
    pub fn spot(&self) -> Spot {
        Spot {
            position: self.position,
            yaw: self.yaw + 90.0,
        }
    }
}

/// The player's transporter, with its trailer if that is attached.
pub struct Truck {
    pub obj: Obj,
    pub dolly: Option<Obj>,
    pub connected: bool,
    /// An employee is using it
    pub busy: bool,
    /// Where the game loads vehicles, in the order they are filled
    pub slots: Vec<Obj>,
    /// Also the ones on the truck itself
    pub all_slots: Vec<Obj>,
}

/// The vehicle that the game has assigned to a space.
///
/// A sold vehicle is deleted at once, but the space refers to it until the engine cleans up.
fn slot_vehicle(slot: Obj) -> Option<Obj> {
    slot.get_obj("ParkingSlotVehicle")
}

/// What is known about a space whose vehicle may be deleted, for example when it is sold.
#[derive(Clone, Copy, Default)]
struct Watch {
    /// The last vehicle, until it is deleted
    vehicle: Option<Weak>,
    /// Had the space reserved when the vehicle was deleted, such as the customer
    left_over: Weak,
}

/// Whether the reservation of a space only remains from a deleted vehicle. The game keeps it until
/// the customer has left.
fn is_left_over(slot: Obj, vehicle: Option<Obj>, owner: Option<Obj>) -> bool {
    static WATCHED: Shared<Option<HashMap<Obj, Watch>>> = Shared::new(None);

    let mut watched = WATCHED.lock();
    let watch = watched.get_or_insert_default().entry(slot).or_default();
    if let Some(vehicle) = vehicle {
        *watch = Watch {
            vehicle: Some(Weak::new(vehicle)),
            ..Watch::default()
        };
        return false;
    }
    let is_deleted = watch.vehicle.is_some_and(|vehicle| vehicle.get().is_none());
    if is_deleted {
        *watch = Watch {
            vehicle: None,
            left_over: owner.into(),
        };
    }
    let is_left_over = owner.is_some_and(|owner| watch.left_over.is(owner));
    drop(watched);
    if is_deleted {
        let id = slot.get::<FString>("ParkingID").map(|id| id.text());
        let owner = owner.and_then(Obj::class).map(|class| class.name().text());
        log!(
            "parking space {}: vehicle is gone, reserved by {}",
            id.unwrap_or_default(),
            owner.as_deref().unwrap_or("nobody")
        );
    }
    is_left_over
}

/// Removes what a deleted vehicle has left on a free space.
fn clear_slot(slot: Obj) {
    if slot_vehicle(slot).is_none() {
        slot.set("ParkingSlotVehicle", None::<Obj>);
    }
    slot.set("ReservedBy", None::<Obj>);
}

fn is_slot_locked(slot: Obj) -> bool {
    slot.get("HasLockedVehicle") == Some(true)
}

fn is_transporter(vehicle: Obj) -> bool {
    vehicle.is_a("BP_TowTruckBig_C")
}

impl Truck {
    pub fn find(world: &World) -> Option<Self> {
        let info = find_info(world, "TowTruckBig").filter(Info::is_owned)?;
        let obj = info.vehicle().filter(|&v| is_transporter(v))?;
        let dolly = obj.get_obj("BigDollyRef");
        let slots = dolly
            .map(|d| d.living_objects("VehicleSlots"))
            .unwrap_or_default();
        let mut all_slots = slots.clone();
        all_slots.extend(obj.living_objects("VehicleSlots"));
        Some(Self {
            obj,
            dolly,
            connected: dolly.is_some() && obj.get("IsConnected") == Some(true),
            busy: tracker::manager(Manager::Transport)
                .and_then(|manager| manager.get::<u8>("ManagerState"))
                .is_some_and(|state| state != 0),
            slots,
            all_slots,
        })
    }

    /// Whether a vehicle is loaded and secured.
    pub fn carries(&self, vehicle: Obj) -> bool {
        self.all_slots
            .iter()
            .any(|&s| slot_vehicle(s) == Some(vehicle) && is_slot_locked(s))
    }

    /// The vehicles on it, secured or not.
    pub fn load(&self) -> impl Iterator<Item = Obj> {
        self.all_slots.iter().filter_map(|&slot| slot_vehicle(slot))
    }

    fn free_slots(&self) -> usize {
        let is_free = |slot: Obj| {
            slot.get("HasLockedVehicle") == Some(false)
                && slot.get::<Option<Obj>>("ParkingSlotVehicle") == Some(None)
        };
        self.slots.iter().filter(|&&slot| is_free(slot)).count()
    }
}

fn read_slot(obj: Obj, ignore: Option<Obj>, cars: &[(Obj, FVector)]) -> Option<Slot> {
    let place = if obj.is_a("BP_VehicleService_ParkingSlot_C") {
        Place::HAND_BACK
    } else {
        Place(obj.get::<u8>("ZoneType")?.into())
    };
    if !place.is_parking_area()
        || obj.is_a("BP_ParkingSlot_Indoor_C")
        || obj.get("bHidden") == Some(true)
    {
        return None;
    }
    let position = location(obj)?;
    let yaw = rotation(obj)?.yaw;
    let assigned = slot_vehicle(obj);
    // The long side of a vehicle runs along the Y axis of the space.
    let (sin, cos) = yaw.to_radians().sin_cos();
    let stands_here = |at: &FVector| {
        let (dx, dy) = (at.x - position.x, at.y - position.y);
        (dx * cos + dy * sin).abs() < 150.0
            && (dy * cos - dx * sin).abs() < 350.0
            && (at.z - position.z).abs() < 300.0
    };
    let standing = cars
        .iter()
        .find(|(_, at)| stands_here(at))
        .map(|&(vehicle, _)| vehicle);
    let owner = obj.get_obj("ReservedBy");
    let is_reserved = !is_left_over(obj, assigned, owner) && owner.is_some();
    Some(Slot {
        obj,
        place,
        order: obj.get("AutomationPriorityID").unwrap_or(0),
        id: obj
            .get::<FString>("ParkingID")
            .map(|id| id.text())
            .unwrap_or_default(),
        position,
        yaw,
        heavy: obj.get("AllowHeavyWeightVehicles").unwrap_or(false),
        taken: assigned.is_some_and(|v| Some(v) != ignore) || is_reserved || standing.is_some(),
        car: assigned.or(standing),
    })
}

/// All parking spaces of the company, sorted by area. A vehicle can be ignored.
pub fn find_slots(world: &World, ignore: Option<Obj>) -> Vec<Slot> {
    let infos = find_infos(world).unwrap_or_default();
    let cars: Vec<(Obj, FVector)> = infos
        .iter()
        .filter_map(Info::vehicle)
        .filter(|&vehicle| Some(vehicle) != ignore)
        .filter_map(|vehicle| Some((vehicle, location(vehicle)?)))
        .collect();
    tracker::ensure();
    let mut slots: Vec<Slot> = tracker::slots()
        .into_iter()
        .filter_map(|slot| read_slot(slot, ignore, &cars))
        .collect();
    slots.sort_by(|a, b| (a.place, a.order, &a.id).cmp(&(b.place, b.order, &b.id)));
    slots
}

/// The spaces where customers pick up their tuned vehicles.
pub fn hand_back_slots(world: &World) -> Vec<Slot> {
    let mut slots = find_slots(world, None);
    slots.retain(|slot| slot.place == Place::HAND_BACK);
    slots
}

/// The two places of the Tow Transporter: behind the office and at the wholesaler. The game keeps
/// both loaded all the time and its transporter manager refers to the one at the office.
pub fn truck_zone(place: Place) -> Option<Obj> {
    tracker::ensure();
    let manager = tracker::manager(Manager::Transport)?;
    // Soft reference: weak pointer, package, asset, path inside of it
    let reference = manager
        .prop("WarehouseParkingSpot")
        .filter(|p| p.size() == 40)?;
    let path = reference.at(*manager).read::<FString>(24).text();
    let home = path.rsplit('.').next().filter(|name| !name.is_empty())?;
    let (office, others): (Vec<Obj>, Vec<Obj>) = tracker::truck_zones()
        .into_iter()
        .partition(|zone| zone.name().text().eq_ignore_ascii_case(home));
    let office = office.last().copied();
    match (place, &others[..]) {
        (Place::OFFICE, _) => office,
        (_, &[other]) => office.and(Some(other)),
        _ => None,
    }
}

/// The number at the end of the game's own ID for a space.
fn own_number(id: &str) -> Option<&str> {
    let (_, number) = id.rsplit_once('_')?;
    let is_number =
        (1..4).contains(&number.len()) && number.bytes().all(|digit| digit.is_ascii_digit());
    is_number.then_some(number)
}

/// Where each vehicle or its data is, with the number of the space.
type Places = HashMap<Obj, (Place, String)>;

/// Numbers the spaces: with the number in the game's own ID where every space of the area has one
/// (front parking), otherwise in the order in which the game's robot fills the area.
fn number_spaces(ids: &[&str]) -> Vec<String> {
    let own: Option<Vec<String>> = ids
        .iter()
        .map(|id| own_number(id).map(str::to_owned))
        .collect();
    own.unwrap_or_else(|| (1..=ids.len()).map(|number| number.to_string()).collect())
}

fn find_in_areas(world: &World, dlc: bool, places: &mut Places) -> Vec<Area> {
    let slots = find_slots(world, None);
    let areas = [
        Place::FRONT,
        Place::SIDE,
        Place::TUNING_AREA,
        Place::WAREHOUSE,
    ];
    areas
        .into_iter()
        .chain(dlc.then_some(Place::HAND_BACK))
        .map(|place| {
            let slots: Vec<&Slot> = slots.iter().filter(|slot| slot.place == place).collect();
            let ids: Vec<&str> = slots.iter().map(|slot| slot.id.as_str()).collect();
            for (slot, number) in slots.iter().zip(number_spaces(&ids)) {
                if let Some(car) = slot.car {
                    places.insert(car, (place, number));
                }
            }
            Area::new(
                place,
                slots.len(),
                slots.iter().filter(|slot| !slot.taken).count(),
            )
        })
        .collect()
}

/// The turntables in the dealership.
fn find_in_showroom(places: &mut Places) -> Area {
    let mut room: Vec<(String, Obj)> = tracker::slots()
        .into_iter()
        .filter(|slot| slot.is_a("BP_ParkingSlot_Indoor_C"))
        .map(|slot| {
            (
                slot.get::<FString>("ParkingID")
                    .map(|id| id.text())
                    .unwrap_or_default(),
                slot,
            )
        })
        .collect();
    room.sort();
    let ids: Vec<&str> = room.iter().map(|(id, _)| id.as_str()).collect();
    for (&(_, slot), number) in room.iter().zip(number_spaces(&ids)) {
        if let Some(vehicle) = slot_vehicle(slot) {
            places.insert(vehicle, (Place::SHOWROOM, number));
        }
    }
    let visible: Vec<Obj> = room
        .iter()
        .map(|&(_, slot)| slot)
        .filter(|s| s.get("bHidden") != Some(true))
        .collect();
    let is_free = |slot: &&Obj| {
        slot.get::<Option<Obj>>("ParkingSlotVehicle")
            .is_some_and(|vehicle| vehicle.is_none_or(|v| !v.is_alive()))
    };
    Area::new(
        Place::SHOWROOM,
        visible.len(),
        visible.iter().filter(is_free).count(),
    )
}

/// Where a vehicle on a tow truck or transporter is.
fn find_on_tow_slot(slot: Obj, truck: Option<&Truck>) -> Option<(Obj, (Place, String))> {
    let vehicle = slot_vehicle(slot).filter(|_| is_slot_locked(slot))?;
    let is_big = Call::new(slot, "GetParentActor")
        .run()
        .and_then(|mut r| r.out::<Obj>("ReturnValue"))
        .is_ok_and(|on| on.is_alive() && (is_transporter(on) || on.is_a("BP_TowDollyBig_C")));
    if !is_big {
        return Some((vehicle, (Place::TOW_TRUCK, String::new())));
    }
    let index = truck.and_then(|truck| truck.all_slots.iter().position(|&s| s == slot));
    let number = index.map(|i| (i + 1).to_string()).unwrap_or_default();
    Some((vehicle, (Place::TRANSPORTER, number)))
}

/// Workshops, lifts and loading spaces.
fn find_in_workshops(truck: Option<&Truck>, places: &mut Places) {
    for place in tracker::places().into_iter().chain(tracker::photo_zones()) {
        if place.is_a("BP_VehicleRepairLift_C") {
            if let Some(vehicle) = place.get::<Obj>("VehicleOnLift") {
                places.insert(vehicle, (Place::LIFT, String::new()));
            }
            continue;
        }
        if place.is_a("BP_VehicleTowSlot_C") {
            places.extend(find_on_tow_slot(place, truck));
            continue;
        }
        let kind = if place.is_a("BP_TuningZone_C") {
            Place::TUNING
        } else {
            let kind = Call::new(place, "GetZoneType")
                .run()
                .and_then(|mut r| r.out::<u8>("ZoneType"))
                .map(|kind| Place(kind.into()));
            match kind {
                Ok(kind) if kind <= Place::LOADING => kind,
                _ if place.is_a("BP_InteractableZone_C") => continue,
                _ => Place::OTHER,
            }
        };
        let is_near = |vehicle: Obj| {
            vehicle.is_alive()
                && location(place)
                    .zip(location(vehicle))
                    .is_some_and(|(a, b)| a.distance_xy(b) < 2000.0)
        };
        for name in [
            "ParkingSlotVehicle",
            "VehicleIn",
            "VehicleInZone",
            "VehicleInAdditionalZone",
            "VehicleBaseRef",
            "AnimatedVehicle",
        ] {
            if let Some(vehicle) = place.get::<Obj>(name)
                && !places.contains_key(&vehicle)
                && is_near(vehicle)
            {
                places.insert(vehicle, (kind, String::new()));
            }
        }
    }
}

/// The places of the transporter, if no vehicle was found somewhere else before.
fn find_at_truck_zone(place: Place, entries: &[Entry], places: &mut Places) -> Option<Area> {
    let middle = location(truck_zone(place)?)?;
    let mut area = Area::new(place, 1, 1);
    for entry in entries {
        let Some(vehicle) = entry.vehicle.get() else {
            continue;
        };
        let is_known = places.contains_key(&vehicle)
            || entry
                .info
                .get()
                .is_some_and(|info| places.contains_key(&info));
        let reach = 500.0
            + if is_transporter(vehicle) {
                CAB_AHEAD
            } else {
                0.0
            };
        if !is_known && location(vehicle).is_some_and(|at| at.distance_xy(middle) < reach) {
            places.insert(vehicle, (place, String::new()));
            area.free = 0;
        }
    }
    Some(area)
}

fn garage_area(garage: Obj) -> Option<Area> {
    let limit = usize::try_from(garage.get::<i32>("StorageLimit")?)
        .ok()
        .filter(|&n| n > 0)?;
    let stored = MapView::new(garage.prop("StoredCars")?, *garage)?
        .items
        .len();
    Some(Area::new(
        Place::GARAGE,
        limit,
        limit.saturating_sub(stored),
    ))
}

/// Finds the place each vehicle stands on. Returns the free spaces of every area; areas without
/// spaces are not loaded right now. `dlc`: the UP 2 YOU DLC is there.
pub fn find_places(world: &World, dlc: bool, entries: &mut [Entry]) -> Vec<Area> {
    let mut places = Places::new();
    let mut areas = find_in_areas(world, dlc, &mut places);
    areas.push(find_in_showroom(&mut places));
    let truck = Truck::find(world);
    find_in_workshops(truck.as_ref(), &mut places);
    for place in [Place::OFFICE, Place::WHOLESALER] {
        areas.extend(find_at_truck_zone(place, entries, &mut places));
    }
    if truck_zone(Place::OFFICE).is_some() {
        for area in &mut areas {
            area.remote = area.place.is_parking_area() && area.total == 0;
        }
    }

    let stored = world
        .garage
        .map(|garage| texts(garage, "CarOrder"))
        .unwrap_or_default();
    for entry in entries {
        let car = &mut entry.car;
        if car.garage {
            car.place = Some(Place::GARAGE);
            let index = stored.iter().rposition(|id| *id == car.id);
            car.spot = index.map(|i| (i + 1).to_string()).unwrap_or_default();
        } else if let Some((place, spot)) = [entry.info, entry.vehicle]
            .iter()
            .find_map(|key| places.get(&key.get()?))
        {
            car.place = Some(*place);
            car.spot.clone_from(spot);
        }
    }
    areas.extend(world.garage.and_then(garage_area));
    areas.extend(truck.map(|truck| {
        if truck.connected {
            Area::new(Place::TRANSPORTER, truck.slots.len(), truck.free_slots())
        } else {
            Area::new(Place::TRANSPORTER, 0, 0)
        }
    }));
    areas
}

/// The world is streamed: finds the height of the ground below a point, `None` if that part is not
/// loaded.
pub fn ground_below(world: &World, point: FVector, up: f64, down: f64) -> Option<f64> {
    let mut result = Call::new(world.system, "LineTraceSingle")
        .arg("WorldContextObject", world.game_mode)
        .arg(
            "Start",
            FVector {
                z: point.z + up,
                ..point
            },
        )
        .arg(
            "End",
            FVector {
                z: point.z - down,
                ..point
            },
        )
        .arg("TraceChannel", 0_u8)
        .arg("bIgnoreSelf", true)
        .run()
        .ok()?;
    if !result.out::<bool>("ReturnValue").ok()? {
        return None;
    }
    let (hit, params) = result.param("OutHit").ok()?;
    let impact: FVector = hit
        .structure()?
        .find_prop("ImpactPoint")?
        .load(hit.at(params))?;
    Some(impact.z)
}

/// A box for collision checks.
#[derive(Clone, Copy)]
pub struct Block {
    pub center: FVector,
    pub half: FVector,
    pub yaw: f64,
}

/// Prepares a check of the block, which reports whether something is in the way.
fn trace_block(world: &World, function: &str, block: Block, ignore: &[Obj]) -> Call {
    let ignore: Vec<Option<Obj>> = ignore.iter().copied().map(Some).collect();
    Call::new(world.system, function)
        .arg("WorldContextObject", world.game_mode)
        .arg("Start", block.center)
        .arg(
            "End",
            FVector {
                z: block.center.z + 1.0,
                ..block.center
            },
        )
        .arg("HalfSize", block.half)
        .arg(
            "Orientation",
            FRotator {
                yaw: block.yaw,
                ..FRotator::default()
            },
        )
        .array("ActorsToIgnore", &ignore)
        .arg("bIgnoreSelf", true)
}

fn is_space_free(world: &World, block: Block, ignore: &[Obj]) -> bool {
    trace_block(world, "BoxTraceSingle", block, ignore)
        .arg("TraceChannel", 0_u8)
        .run()
        .and_then(|mut r| r.out("ReturnValue"))
        .is_ok_and(|hit: bool| !hit)
}

/// Checks that no vehicle stands in the block.
pub fn check_vehicles_clear(world: &World, block: Block, ignore: &[Obj]) -> Result<()> {
    let hit: bool = trace_block(world, "BoxTraceSingleForObjects", block, ignore)
        .array("ObjectTypes", &[VEHICLE_TYPE])
        .run()?
        .out("ReturnValue")?;
    if hit {
        Err("Another vehicle is in the way".into())
    } else {
        Ok(())
    }
}

/// The parking space's own check for vehicles and trailers.
pub fn is_slot_clear(slot: Obj) -> bool {
    Call::new(slot, "GetBoxHitResult")
        .array("ObjectTypes", &[VEHICLE_TYPE])
        .run()
        .and_then(|mut r| r.out("ReturnValue"))
        .inspect_err(|error| log!("  {error}"))
        .is_ok_and(|hit: bool| !hit)
}

/// Checks whether a vehicle on the map can be moved. With `ride` the player may sit in it.
pub fn check_movable(vehicle: Obj, pawn: Obj, ride: bool) -> Result<()> {
    if vehicle == pawn && !ride {
        return Err("You are sitting in this vehicle".into());
    }
    let is_loose = ["IsHauled", "IsOnTowdolly", "IsWinched"]
        .iter()
        .all(|name| vehicle.get(name) == Some(false))
        && ["Trailer", "TowTruck_New"]
            .iter()
            .all(|name| vehicle.get::<Option<Obj>>(name) == Some(None));
    if is_loose {
        Ok(())
    } else {
        Err("Vehicle is attached to a tow truck or trailer".into())
    }
}

/// Moves a vehicle at once.
pub fn move_vehicle(vehicle: Obj, to: FVector, rotation: FRotator) -> Result<()> {
    if let Some(movement) = vehicle.get_obj("VehicleMovementComponent") {
        // Not every vehicle is moving.
        let _ = Call::new(movement, "StopMovementImmediately").run();
    }
    Call::new(vehicle, "K2_SetActorLocationAndRotation")
        .arg("NewLocation", to)
        .arg("NewRotation", rotation)
        .arg("bSweep", false)
        .arg("bTeleport", true)
        .run()
        .map(|_| ())
}

/// The position of the driver's door relative to the vehicle: forward and to the right.
fn door_offset(vehicle: Obj) -> Option<(f64, f64)> {
    let door = component_location(vehicle.get_obj("DoorBox")?).ok()?;
    let at = location(vehicle)?;
    let (sin, cos) = rotation(vehicle)?.yaw.to_radians().sin_cos();
    let (dx, dy) = (door.x - at.x, door.y - at.y);
    let (forward, right) = (dx * cos + dy * sin, dy * cos - dx * sin);
    let is_plausible = right.abs() > 50.0 && right.abs() < 250.0 && forward.abs() < 300.0;
    is_plausible.then_some((forward, right))
}

/// A place next to the player, with the driver's door in front of them. `vehicle` is `None` if it
/// does not exist yet.
pub fn find_near_player(
    world: &World,
    pawn: Obj,
    vehicle: Option<Obj>,
    heavy: bool,
) -> Result<Spot> {
    const GAP: f64 = 110.0;
    if pawn.is_a("BP_VehicleBase_C") {
        return Err("Get out of your vehicle first".into());
    }
    let (me, look) = location(pawn)
        .zip(rotation(pawn))
        .ok_or("Player not found")?;
    let (forward, right) = vehicle.and_then(door_offset).unwrap_or((20.0, -95.0));
    // The side with the door faces the player.
    let yaw = look.yaw + if right < 0.0 { -90.0 } else { 90.0 };
    let (sin, cos) = yaw.to_radians().sin_cos();
    let (look_sin, look_cos) = look.yaw.to_radians().sin_cos();
    let position = FVector {
        x: me.x + look_cos * GAP - forward * cos + right * sin,
        y: me.y + look_sin * GAP - forward * sin - right * cos,
        z: me.z,
    };
    let ground = ground_below(world, position, 150.0, 500.0).ok_or(NO_SPACE_HERE)?;
    let (length, width) = if heavy { (450.0, 130.0) } else { (240.0, 95.0) };
    let block = Block {
        center: FVector {
            z: ground + 110.0,
            ..position
        },
        half: FVector {
            x: length,
            y: width,
            z: 50.0,
        },
        yaw,
    };
    let ignore: Vec<Obj> = [Some(pawn), vehicle].into_iter().flatten().collect();
    if !is_space_free(world, block, &ignore) {
        return Err(NO_SPACE_HERE.into());
    }
    Ok(Spot {
        position: FVector {
            z: ground + 5.0,
            ..position
        },
        yaw,
    })
}

/// The next free space of a parking area.
pub fn find_space(world: &World, place: Place, vehicle: Option<Obj>, heavy: bool) -> Result<Spot> {
    tracker::refresh();
    let mut slots = find_slots(world, vehicle);
    slots.retain(|slot| slot.place == place);
    let is_known = !slots.is_empty();
    slots.retain(|slot| !slot.taken && (slot.heavy || !heavy));
    let has_free = !slots.is_empty();
    slots.retain(|slot| ground_below(world, slot.position, 100.0, 250.0).is_some());
    let is_loaded = !slots.is_empty();
    let slot = slots.iter().find(|slot| is_slot_clear(slot.obj)).ok_or(
        if !is_known || (has_free && !is_loaded) {
            NOT_LOADED
        } else {
            NO_FREE_SPACE
        },
    )?;
    clear_slot(slot.obj);
    log!("  parking space {}", slot.id);
    Ok(slot.spot())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn spaces_keep_their_own_numbers() {
        assert_eq!(number_spaces(&["Front_1", "Front_12"]), ["1", "12"]);
    }

    #[test]
    fn spaces_are_counted_if_one_has_no_number() {
        assert_eq!(
            number_spaces(&["Side_7", "Side_A", "Side_1234"]),
            ["1", "2", "3"]
        );
        assert_eq!(number_spaces(&["Side", "Side_"]), ["1", "2"]);
    }
}
