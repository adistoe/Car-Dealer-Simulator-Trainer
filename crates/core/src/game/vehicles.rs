//! Reads the vehicles and why some of them must not be touched.

use std::collections::{BTreeMap, BTreeSet, HashMap};
use std::time::{Duration, Instant};

use super::parking::find_places;
use super::tracker::{self, Manager};
use super::types::{Ad, Area, Car, Info, Lock, Snapshot, World};
use super::world::location;
use crate::sync::Shared;
use crate::ue::{
    Call, Error, FArray, FName, FString, FText, FVector, MapView, Mem, Obj, Prop, Result, Var, Weak,
};

/// A paint color with the values of the game's `DT_VehiclePaintColors`.
pub struct PaintColor {
    pub name: &'static str,
    pub rgb: [f32; 3],
}

const fn color(name: &'static str, r: f32, g: f32, b: f32) -> PaintColor {
    PaintColor {
        name,
        rgb: [r, g, b],
    }
}

/// The game's `E_VehiclePaintColor` in its order. The last two cannot be chosen: "Custom" belongs
/// to the tuning workshop, "Wholesaler" to the transporter.
pub const COLORS: [PaintColor; 21] = [
    color("Black", 0.002125, 0.002125, 0.002125),
    color("Silver", 0.520996, 0.520996, 0.520996),
    color("Red", 0.723055, 0.005605, 0.01096),
    color("Blue", 0.002428, 0.07036, 0.318547),
    color("Purple", 0.138432, 0.021219, 0.116971),
    color("Navy blue", 0.000607, 0.002428, 0.165132),
    color("White", 0.887923, 0.904661, 0.913099),
    color("Gray", 0.291771, 0.291771, 0.291771),
    color("Gold", 0.665387, 0.40724, 0.068478),
    color("Green", 0.076185, 0.246201, 0.020289),
    color("Brown", 0.158961, 0.036889, 0.013702),
    color("Orange", 1.0, 0.107023, 0.0),
    color("Yellow", 1.0, 0.617207, 0.0),
    color("Graphite", 0.03434, 0.031896, 0.031896),
    color("Light blue", 0.250158, 0.502886, 0.62396),
    color("Olive green", 0.191202, 0.258183, 0.124772),
    color("Lunar Silver", 0.520996, 0.520996, 0.520996),
    color("Royal Gold", 0.665387, 0.40724, 0.068478),
    color("Celestial Diamond", 0.380392, 0.541176, 0.65098),
    color("Custom", 0.0, 0.0, 0.0),
    color("Wholesaler", 0.0, 0.0, 0.0),
];
/// The first of the special colors
pub const FIRST_SPECIAL_COLOR: usize = 16;
/// How many colors can be chosen
pub const COLOR_CHOICES: usize = 19;

/// The slots that tuning parts exist for, and the parts of a new vehicle.
const STOCK_PARTS: [(&str, &str); 23] = [
    ("Engine", "Engine"),
    ("ClutchDisk", "Clutch"),
    ("Radiator", "Intercooler"),
    ("Battery", "Battery"),
    ("MainFold", "ExhaustMainfold"),
    ("Catalytic", "ExhaustCatalyticConverter"),
    ("Resonator", "ExhaustResonator"),
    ("Muffler", "ExhaustMuffler"),
    ("TailPipe", "ExhaustTailPipe"),
    ("FrontBrakeDiscL", "BrakeDisc"),
    ("FrontBrakeDiscR", "BrakeDisc"),
    ("RearBrakeDiscL", "BrakeDisc"),
    ("RearBrakeDiscR", "BrakeDisc"),
    ("FrontBrakeClipL", "BrakeClips"),
    ("FrontBrakeClipR", "BrakeClips"),
    ("RearBrakeClipL", "BrakeClips"),
    ("RearBrakeClipR", "BrakeClips"),
    ("FrontShockAbsorberL", "FrontShockAbsorber"),
    ("FrontShockAbsorberR", "FrontShockAbsorber"),
    ("RearShockAbsorberL", "RearShockAbsorber"),
    ("RearShockAbsorberR", "RearShockAbsorber"),
    ("LeftSuspentionPin", "SuspensionArmPin"),
    ("RightSuspentionPin", "SuspensionArmPin"),
];

const PART_MAPS: [&str; 8] = [
    "EngineParts",
    "ClutchParts",
    "RadiatorParts",
    "ElectricParts",
    "ExhaustParts",
    "BrakesParts",
    "SuspentionParts",
    "MiscParts",
];

/// The names of the game's `E_CarBodyType`, in its order.
const BODY_TYPES: [&str; 9] = [
    "Hatchback",
    "Sedan",
    "SUV",
    "Coupe",
    "Muscle Car",
    "Pickup",
    "Wagon",
    "Van",
    "Bus",
];

const SAFE_CLASSES: [&str; 3] = [
    "BP_ProductData_Lock_FirstTier_C",
    "BP_ProductData_Lock_SecondTier_C",
    "BP_ProductData_Lock_ThirdTier_C",
];

/// Vehicles with an automation job, on the map or in the underground garage. The flag on the
/// vehicle alone is not enough: jobs that are still waiting and jobs for garage vehicles only exist
/// in the lists of the robot.
static JOBS: Shared<BTreeSet<String>> = Shared::new(BTreeSet::new());

static NAMES: Shared<BTreeMap<String, String>> = Shared::new(BTreeMap::new());

/// For each garage vehicle the length of its stored text and the safes in it
static GARAGE_SAFES: Shared<BTreeMap<String, (i32, usize)>> = Shared::new(BTreeMap::new());

fn read_jobs() {
    tracker::ensure();
    let mut jobs = BTreeSet::new();
    if let Some(robots) = tracker::manager(Manager::Robots) {
        for name in ["AUTOMATION TASKS MAP", "UndergroundAutomationTasks"] {
            let map = robots.prop(name).and_then(|p| MapView::new(p, *robots));
            if let Some(map) = map.filter(|m| m.key.size() == size_of::<FString>()) {
                jobs.extend(
                    map.items
                        .iter()
                        .map(|(key, _)| key.read::<FString>(0).text()),
                );
            }
        }
        jobs.extend(texts(robots, "UndergroundAutomationOrder"));
    }
    JOBS.set(jobs);
}

/// Copies an array of texts.
pub fn texts(object: Obj, name: &str) -> Vec<String> {
    object
        .get::<FArray>(name)
        .filter(|array| array.num < 10_000)
        .map(|array| array.values::<FString>().map(|text| text.text()).collect())
        .unwrap_or_default()
}

pub fn has_job(id: &str) -> bool {
    JOBS.lock().contains(id)
}

pub fn job_count() -> usize {
    JOBS.lock().len()
}

impl Info {
    /// The vehicle on the map.
    pub fn vehicle(&self) -> Option<Obj> {
        if self.garage {
            None
        } else {
            self.obj.get_obj("Vehicle")
        }
    }

    pub fn id(&self) -> String {
        car_id(self.obj)
    }

    pub fn is_owned(&self) -> bool {
        self.obj.get("PlayerOwned") == Some(true)
    }

    /// Why the vehicle must not be touched. The jobs are those of the last `find_infos`.
    pub fn lock(&self) -> Lock {
        self.read_lock().unwrap_or(Lock::Unknown)
    }

    fn read_lock(&self) -> Option<Lock> {
        let obj = self.obj;
        let owned: bool = obj.get("PlayerOwned")?;
        let ad: Option<Obj> = obj.get("VehicleOffer")?;
        let reserved: FArray = obj.get("ReservedBy")?;
        let vehicle: Option<Obj> = obj.get("Vehicle")?;
        let washable: Option<Obj> = obj.get("WashableVehicle")?;
        let service: bool = obj.get("Has Service Request")?;
        let is_alive = |o: Option<Obj>| o.filter(|o| o.is_alive());
        Some(if ad.is_some() {
            Lock::ForSale
        } else if !owned {
            Lock::NotOwned
        } else if service {
            Lock::Customer
        } else if has_job(&self.id()) {
            Lock::Automated
        } else if self.garage {
            Lock::Free // parked data only, there is no vehicle on the map
        } else if reserved.num != 0 {
            Lock::InUse
        } else if let (Some(vehicle), Some(_)) = (is_alive(vehicle), is_alive(washable)) {
            if vehicle.get("VehicleAutomationIsAutomated")? {
                Lock::Automated
            } else {
                Lock::Free
            }
        } else {
            Lock::NotOnMap
        })
    }
}

/// Where the values of a part are in its structure.
pub struct PartLayout {
    installed: Prop,
    pub durability: Prop,
    id: Prop,
    initial: Prop,
}

impl PartLayout {
    pub fn new(value: Prop) -> Option<Self> {
        let structure = value.structure()?;
        let layout = Self {
            installed: structure.find_prop_prefix("Installed")?,
            durability: structure.find_prop_prefix("Durability")?,
            id: structure.find_prop_prefix("PartID")?,
            initial: structure.find_prop_prefix("InitialPartID")?,
        };
        (layout.durability.size() == 8 && layout.id.size() == 8).then_some(layout)
    }
}

/// A part of a vehicle.
pub struct Part {
    /// The list it belongs to
    pub map: &'static str,
    pub slot: String,
    pub slot_name: FName,
    pub id: String,
    /// What the vehicle had from the beginning
    pub initial: String,
    pub installed: bool,
    pub durability: f64,
}

impl Part {
    fn read(map: &'static str, layout: &PartLayout, key: Mem, value: Mem) -> Self {
        let name = |prop: Prop| prop.at(value).read::<FName>(0).text();
        let slot_name: FName = key.read(0);
        Self {
            map,
            slot: slot_name.text(),
            slot_name,
            id: name(layout.id),
            initial: name(layout.initial),
            installed: layout.installed.load(value).unwrap_or(false),
            durability: layout.durability.at(value).read(0),
        }
    }
}

/// Reads all parts of a vehicle.
pub fn read_parts(info: Obj) -> Result<Vec<Part>> {
    let mut parts = Vec::new();
    for name in PART_MAPS {
        let map = info
            .prop(name)
            .and_then(|p| MapView::new(p, *info))
            .filter(|map| map.key.size() == 8)
            .ok_or_else(|| Error::from(format!("Part list not readable: {name}")))?;
        let layout = PartLayout::new(map.value)
            .ok_or_else(|| Error::from(format!("Unknown part layout: {name}")))?;
        parts.extend(
            map.items
                .iter()
                .map(|&(key, value)| Part::read(name, &layout, key, value)),
        );
    }
    Ok(parts)
}

/// The standard part for a slot, `None` for windows and small parts.
pub fn stock_part(slot: &str) -> Option<&'static str> {
    STOCK_PARTS
        .iter()
        .find(|(name, _)| name.eq_ignore_ascii_case(slot))
        .map(|&(_, part)| part)
}

/// All vehicles known to the game: those on the map and those stored in the underground garage.
pub fn find_infos(world: &World) -> Option<Vec<Info>> {
    read_jobs();
    let living = |object: Obj, name: &str| -> Option<Vec<Obj>> {
        let map = MapView::new(object.prop(name)?, *object)?;
        let values = map
            .items
            .iter()
            .filter_map(|(_, value)| value.read::<Option<Obj>>(0));
        Some(values.filter(|o| o.is_alive()).collect())
    };
    let on_map = living(world.game_mode, "VehicleInfoObjects")?;
    let stored = world
        .garage
        .and_then(|garage| living(garage, "StoredCars"))
        .unwrap_or_default();
    let mut infos: Vec<Info> = on_map
        .into_iter()
        .map(|obj| Info { obj, garage: false })
        .collect();
    for obj in stored {
        if infos.iter().all(|info| info.obj != obj) {
            infos.push(Info { obj, garage: true });
        }
    }
    Some(infos)
}

pub fn car_id(info: Obj) -> String {
    info.get::<FString>("CarID")
        .map(|id| id.text())
        .unwrap_or_default()
}

pub fn find_info(world: &World, id: &str) -> Option<Info> {
    find_infos(world)?.into_iter().find(|info| info.id() == id)
}

/// Finds a vehicle for an action, with the reason why it must not be touched.
pub fn find_target(id: &str) -> Result<(World, Info, Lock)> {
    let world = World::find()?;
    let info = find_info(&world, id).ok_or("Vehicle no longer exists")?;
    Ok((world, info, info.lock()))
}

/// The name that the game shows, or the ID if there is none.
pub fn car_name(world: &World, info: Obj, id: &str) -> String {
    if let Some(name) = NAMES.lock().get(id) {
        return name.clone();
    }
    let name = Call::new(info, "GetVehicleDisplayName")
        .text("Separator", " ")
        .run()
        .and_then(|mut r| r.out::<FText>("ReturnValue"))
        .ok()
        .and_then(|text| world.read_text(text))
        .unwrap_or_else(|| id.to_owned());
    NAMES.lock().insert(id.to_owned(), name.clone());
    name
}

pub fn vehicle_value(info: Obj) -> f64 {
    Call::new(info, "GetVehicleAdjustedPrice")
        .run()
        .and_then(|mut r| r.out("Value"))
        .unwrap_or(0.0)
}

/// Reads a member of the vehicle's model data.
pub(super) fn preset<T: crate::ue::Value>(info: Obj, name: &str) -> Option<T> {
    let data = info.prop("ModelPresetInfo")?;
    data.structure()?
        .find_prop_prefix(name)?
        .load(data.at(*info))
}

/// The name of a body type in English.
pub fn body_type(kind: u8) -> &'static str {
    BODY_TYPES.get(usize::from(kind)).unwrap_or(&"?")
}

pub fn preset_bool(info: Obj, name: &str) -> bool {
    preset(info, name).unwrap_or(false)
}

pub fn model_of(info: Obj) -> Option<u8> {
    preset(info, "Model")
}

pub fn tank_capacity(info: Obj) -> f64 {
    preset(info, "FuelTankCapacity").unwrap_or(0.0)
}

/// The two fields that together are the color of a vehicle.
pub struct ColorFields {
    name: Var<u8>,
    rgba: Mem,
}

impl ColorFields {
    pub fn new(info: Obj) -> Option<Self> {
        let color = info.prop("Color")?;
        let rgba = color
            .structure()?
            .find_prop_prefix("Color")
            .filter(|p| p.size() == 16)?;
        Some(Self {
            name: color.member(*info, "ColorName")?,
            rgba: rgba.at(color.at(*info)),
        })
    }

    pub fn set(&self, color: usize) {
        let [r, g, b] = COLORS[color].rgb;
        for (i, value) in [r, g, b, 1.0].into_iter().enumerate() {
            self.rgba.write(4 * i, value);
        }
        self.name.set(color as u8);
    }
}

/// The color of a vehicle as an index of `COLORS`.
pub fn color_of(info: Obj) -> Option<usize> {
    let color: Var<u8> = info.prop("Color")?.member(*info, "ColorName")?;
    Some(usize::from(color.get())).filter(|&color| color < COLORS.len())
}

/// The game stores only the state of a license plate; the number is part of the picture.
fn plate_state(info: Obj) -> String {
    info.get::<FName>("CarplateID")
        .map(FName::text)
        .filter(|s| s != "None")
        .unwrap_or_default()
}

/// Whether it is the tow truck or the tow transporter.
pub fn is_service_vehicle(id: &str, vehicle: Option<Obj>) -> bool {
    id == "TowTruckBig"
        || vehicle.is_some_and(|v| {
            v.is_a("BP_NewVehicleTowTruckBase_C") || v.is_a("BP_VehicleTowTruck_C")
        })
}

/// The container in the trunk of a vehicle.
pub fn trunk_of(vehicle: Obj) -> Option<Obj> {
    vehicle.get_obj("BC_VehicleContainer")
}

/// All single items in a container.
pub fn items_in(container: Obj) -> impl Iterator<Item = Obj> {
    container
        .living_objects("Items")
        .into_iter()
        .flat_map(|stack| stack.living_objects("ItemInstances"))
}

/// The unopened safes in the trunk.
pub fn safes_in(vehicle: Obj) -> Vec<Obj> {
    let items = trunk_of(vehicle).into_iter().flat_map(items_in);
    items
        .filter(|item| SAFE_CLASSES.iter().any(|class| item.is_a(class)))
        .collect()
}

/// For a vehicle in the underground garage the game keeps the trunk as text only. That can be over
/// a million characters long, so it is read only once.
fn garage_safes(info: Obj, id: &str) -> usize {
    let Some(json) = info
        .get::<FString>("GarageVehicleJsonData")
        .filter(|s| s.0.num >= 100)
    else {
        return 0;
    };
    if let Some(&(len, count)) = GARAGE_SAFES.lock().get(id)
        && len == json.0.num
    {
        return count;
    }
    let text = json.text();
    let count = ["LockFirstTier", "LockSecondTier", "LockThirdTier"]
        .iter()
        .map(|tier| text.matches(tier).count())
        .sum();
    GARAGE_SAFES
        .lock()
        .insert(id.to_owned(), (json.0.num, count));
    count
}

fn read_ad(info: Obj) -> Ad {
    let Some(ad) = info.get_obj("VehicleOffer") else {
        return Ad::default();
    };
    let flag = |name| ad.get(name).unwrap_or(false);
    Ad {
        price: ad.get("OfferPrice").unwrap_or(0.0),
        fixed: ad.get("Negotiable") == Some(false),
        leasing: flag("AllowLeasing"),
        online: flag("CanSellOnline"),
        warranty: flag("IsOnWarranty"),
    }
}

/// Reads everything about a vehicle except its place and its pictures.
pub fn describe(world: &World, info: &Info, player: Option<FVector>) -> Car {
    let obj = info.obj;
    let id = info.id();
    let vehicle = info.vehicle();
    let number = |name| obj.get::<f64>(name).unwrap_or(0.0);
    let mut car = Car {
        name: car_name(world, obj, &id),
        kind: preset(obj, "BodyType").map_or("?", body_type),
        color: color_of(obj).map_or("?", |color| COLORS[color].name),
        state: plate_state(obj),
        lock: info.lock(),
        garage: info.garage,
        service: is_service_vehicle(&id, vehicle),
        plate: obj.get("CarplateCleaned").unwrap_or(false),
        fresh: obj.get("IsSpecialVehicle").unwrap_or(false),
        year: obj.get("ProductionYear").unwrap_or(0),
        safes: if info.garage {
            garage_safes(obj, &id)
        } else {
            vehicle.map_or(0, |vehicle| safes_in(vehicle).len())
        },
        ad: read_ad(obj),
        rating: Call::new(obj, "GetVehicleScore")
            .run()
            .and_then(|mut r| r.out("Score"))
            .unwrap_or(0.0),
        paint: number("CurrentDirtValue"),
        body: number("CurrentRustValue"),
        km: number("CurrentMileage"),
        value: vehicle_value(obj),
        id,
        ..Car::default()
    };
    let capacity = tank_capacity(obj);
    let fuel: f64 = if info.garage {
        number("GarageEntryFuel")
    } else {
        vehicle.and_then(|v| v.get("Fuel")).unwrap_or(0.0)
    };
    car.fuel = if capacity > 0.0 {
        (fuel / capacity).min(1.0)
    } else {
        0.0
    };
    if let Ok(parts) = read_parts(obj) {
        count_parts(&mut car, &parts);
    }
    // Same weights as the game's rating, but without mileage and photos, which no repair can
    // change. Service vehicles keep their plates, so plates do not count for them.
    let plates = if car.service { 0.0 } else { 0.3 };
    car.condition =
        (car.paint + 2.0 * car.body + 4.0 * car.parts + if car.plate { plates } else { 0.0 })
            / (7.0 + plates);
    car.distance = player
        .zip(vehicle.and_then(location))
        .map(|(player, vehicle)| player.distance(vehicle) / 100.0);
    car
}

fn count_parts(car: &mut Car, parts: &[Part]) {
    let is_kind = |part: &Part, kind: &str| {
        let start = part.id.len().checked_sub(kind.len());
        start.is_some_and(|i| part.id.as_bytes()[i..].eq_ignore_ascii_case(kind.as_bytes()))
    };
    for part in parts.iter().filter(|part| stock_part(&part.slot).is_some()) {
        car.slots += 1;
        car.race += usize::from(part.installed && is_kind(part, "Race"));
        car.sport += usize::from(part.installed && is_kind(part, "Sport"));
    }
    let sum: f64 = parts
        .iter()
        .filter(|part| part.installed)
        .map(|part| part.durability)
        .sum();
    car.parts = if parts.is_empty() {
        0.0
    } else {
        sum / parts.len() as f64
    };
}

/// Counts the pictures of every vehicle in one pass through the game's list.
fn count_photos(cars: &mut [Car]) {
    let Some(photos) =
        tracker::manager(Manager::Economy).and_then(|economy| economy.get::<FArray>("PhotoInfos"))
    else {
        return;
    };
    let mut counts = HashMap::<String, usize>::new();
    for photo in photos
        .values::<Option<Obj>>()
        .flatten()
        .filter(|photo| photo.is_alive())
    {
        if let Some(id) = photo.get::<FString>("CarIndex") {
            *counts.entry(id.text()).or_default() += 1;
        }
    }
    for car in cars {
        car.photos = Some(counts.get(&car.id).copied().unwrap_or(0));
    }
}

/// Vehicles locked by the player first, then the ready ones, the nearest ones at the top. The result
/// does not depend on the order before.
pub fn sort_cars(cars: &mut [Car]) {
    let rank = |car: &Car| match car {
        car if car.is_for_sale() => 5,
        car if matches!(car.lock, Lock::ByUser | Lock::Hard) => 0,
        car if car.lock != Lock::Free => 4,
        Car { service: true, .. } => 3,
        Car { garage: true, .. } => 2,
        _ => 1,
    };
    let distance = |car: &Car| car.distance.unwrap_or(1e18);
    cars.sort_by(|a, b| {
        rank(a)
            .cmp(&rank(b))
            .then_with(|| distance(a).total_cmp(&distance(b)))
            .then_with(|| a.name.cmp(&b.name))
            .then_with(|| a.id.cmp(&b.id))
    });
}

/// A vehicle while the list is being read.
pub struct Entry {
    pub car: Car,
    pub info: Weak,
    pub vehicle: Weak,
}

/// Reads all own vehicles. With a time budget only a part is done per call, so the game does not
/// stutter.
#[derive(Default)]
pub struct Reader(Option<Pass>);

struct Pass {
    dlc: bool,
    /// The vehicles that are left, in reverse order
    todo: Vec<(Weak, bool)>,
    entries: Vec<Entry>,
}

impl Pass {
    fn new(world: &World) -> Result<Self> {
        let infos = find_infos(world).ok_or("Vehicle list not readable")?;
        // Market offers are not listed at all.
        let owned = infos.iter().rev().filter(|info| info.is_owned());
        Ok(Self {
            dlc: world.has_tuning_dlc(),
            todo: owned
                .map(|info| (Weak::new(info.obj), info.garage))
                .collect(),
            entries: Vec::new(),
        })
    }

    /// Reads vehicles until the time is over. Returns false if some are left.
    fn read(&mut self, world: &World, budget: Option<Duration>) -> bool {
        let start = Instant::now();
        let player = world.player().and_then(location);
        while let Some(&(info, garage)) = self.todo.last() {
            if budget.is_some_and(|budget| start.elapsed() > budget) {
                return false;
            }
            self.todo.pop();
            if let Some(obj) = info.get() {
                let data = Info { obj, garage };
                let car = describe(world, &data, player);
                self.entries.push(Entry {
                    car,
                    info,
                    vehicle: data.vehicle().into(),
                });
            }
        }
        true
    }

    fn finish(mut self, world: &World) -> Snapshot {
        let areas: Vec<Area> = find_places(world, self.dlc, &mut self.entries);
        let mut cars: Vec<Car> = self.entries.into_iter().map(|entry| entry.car).collect();
        count_photos(&mut cars);
        sort_cars(&mut cars);
        Snapshot {
            error: None,
            cars,
            areas,
            dlc: self.dlc,
        }
    }
}

impl Reader {
    /// Continues reading. Returns the result once it is complete.
    pub fn step(&mut self, budget: Option<Duration>) -> Option<Snapshot> {
        let mut read = || -> Result<Option<Snapshot>> {
            let world = World::find()?;
            let mut pass = match self.0.take() {
                Some(pass) => pass,
                None => Pass::new(&world)?,
            };
            if pass.read(&world, budget) {
                return Ok(Some(pass.finish(&world)));
            }
            self.0 = Some(pass);
            Ok(None)
        };
        let result = read();
        result.unwrap_or_else(|error| {
            self.0 = None;
            Some(Snapshot {
                error: Some(error),
                ..Snapshot::default()
            })
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn part(slot: &str, id: &str, installed: bool, durability: f64) -> Part {
        Part {
            map: "EngineParts",
            slot: slot.to_owned(),
            slot_name: FName::NONE,
            id: id.to_owned(),
            initial: String::new(),
            installed,
            durability,
        }
    }

    #[test]
    fn parts_are_counted_by_kind() {
        let mut car = Car::default();
        let parts = [
            part("Engine", "EngineRace", true, 1.0),
            part("Battery", "BatterySport", true, 0.5),
            part("Radiator", "IntercoolerRace", false, 1.0),
            part("Windshield", "Windshield", true, 0.5),
        ];
        count_parts(&mut car, &parts);
        assert_eq!((car.slots, car.race, car.sport), (3, 1, 1));
        assert_eq!(car.parts, 0.5);
    }

    #[test]
    fn locked_then_ready_and_near_cars_come_first() {
        let car = |id: &str, lock, distance| Car {
            id: id.to_owned(),
            lock,
            distance,
            ..Car::default()
        };
        let mut cars = [
            car("sale", Lock::ForSale, Some(1.0)),
            car("unknown", Lock::Free, None),
            car("far", Lock::Free, Some(50.0)),
            car("near", Lock::Free, Some(5.0)),
            car("locked", Lock::ByUser, Some(90.0)),
            car("hard", Lock::Hard, Some(80.0)),
            car("in use", Lock::InUse, Some(70.0)),
            Car {
                ad: Ad {
                    price: 9000.0,
                    ..Ad::default()
                },
                ..car("locked sale", Lock::ByUser, Some(2.0))
            },
        ];
        sort_cars(&mut cars);
        assert_eq!(
            cars.map(|car| car.id),
            [
                "hard",
                "locked",
                "near",
                "far",
                "unknown",
                "in use",
                "sale",
                "locked sale"
            ]
        );
    }

    #[test]
    fn order_does_not_depend_on_the_order_before() {
        let car = |name: &str, id: &str, lock| Car {
            name: name.to_owned(),
            id: id.to_owned(),
            lock,
            garage: true,
            ..Car::default()
        };
        let mut cars = [
            car("Alpha", "3", Lock::ByUser),
            car("Beta", "2", Lock::Free),
            car("Alpha", "4", Lock::Free),
            car("Alpha", "1", Lock::Free),
            car("Alpha", "0", Lock::Waiting),
        ];
        for _ in 0..cars.len() {
            cars.rotate_left(1);
            let mut sorted = cars.clone();
            sort_cars(&mut sorted);
            assert_eq!(sorted.map(|car| car.id), ["3", "1", "4", "2", "0"]);
        }
    }
}
