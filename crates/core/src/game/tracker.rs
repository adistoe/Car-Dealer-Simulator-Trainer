//! Finds parking spaces, the photo studio and the managers of the game.
//!
//! They are found by walking through the object list of the engine. The world is streamed, so this
//! is repeated in small portions while the game is running.

use std::collections::HashMap;
use std::time::{Duration, Instant};

use crate::sync::Shared;
use crate::ue::{Obj, Weak, objects};

/// Time for a portion of the search during a regular check.
pub const PORTION: Duration = Duration::from_millis(2);

#[derive(Clone, Copy, PartialEq, Eq)]
enum Kind {
    Slot,
    PhotoZone,
    Place,
    TruckZone,
    Computer,
    Worker,
    RepairMachine,
    BarnDoor,
    Manager(Manager),
    /// The class of a widget
    WidgetClass,
}

/// Objects that exist only once.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Manager {
    Economy,
    Wholesaler,
    Fleet,
    Junkyard,
    PawnShop,
    /// The class of the card with a request, not an object of it
    PawnShopCard,
    WholesalerDelivery,
    Robots,
    Transport,
    Dealership,
    Warranty,
    Delivery,
    /// The customers who want their vehicle tuned
    TuningCustomers,
    VehicleLimit,
    BarnFinds,
    TrophyShelf,
    /// Loads the areas of the map
    WorldPartition,
}

const CLASSES: [(&str, Kind); 30] = [
    (
        "WorldPartitionSubsystem",
        Kind::Manager(Manager::WorldPartition),
    ),
    ("BP_ParkingSlot_Automation_C", Kind::Slot),
    ("BP_PhotoZone_C", Kind::PhotoZone),
    ("BP_EconomySystem_C", Kind::Manager(Manager::Economy)),
    (
        "BPS_Wholesale_Subsystem_C",
        Kind::Manager(Manager::Wholesaler),
    ),
    ("BPS_Autofleet_Subsystem_C", Kind::Manager(Manager::Fleet)),
    ("BP_JunkAppSubsystem_C", Kind::Manager(Manager::Junkyard)),
    ("BPS_PawnShop_Subsystem_C", Kind::Manager(Manager::PawnShop)),
    (
        "BPS_WholesalerDelivery_Subsystem_C",
        Kind::Manager(Manager::WholesalerDelivery),
    ),
    (
        "BP_AutomationRoboticManager_C",
        Kind::Manager(Manager::Robots),
    ),
    (
        "BP_TransporterVehicleManager_C",
        Kind::Manager(Manager::Transport),
    ),
    ("BP_TransporterZone_C", Kind::TruckZone),
    (
        "BP_DealerShipSubsystem_C",
        Kind::Manager(Manager::Dealership),
    ),
    ("BPS_Warranty_Subsystem_C", Kind::Manager(Manager::Warranty)),
    ("BP_OfficeComputer_C", Kind::Computer),
    ("BP_DeliveryManager_C", Kind::Manager(Manager::Delivery)),
    (
        "BP_HotDealDrivingClientManager_C",
        Kind::Manager(Manager::TuningCustomers),
    ),
    (
        "BP_VehicleLimitSubsystem_C",
        Kind::Manager(Manager::VehicleLimit),
    ),
    ("BP_BarnFindsSubsystem_C", Kind::Manager(Manager::BarnFinds)),
    ("BP_TrophyShelf_C", Kind::Manager(Manager::TrophyShelf)),
    ("BP_Worker_Base_C", Kind::Worker),
    ("BP_CarPartsRepairMachine_C", Kind::RepairMachine),
    ("BP_BarnLock_Interactive_Base_C", Kind::BarnDoor),
    ("BP_ParkingSlot_Base_C", Kind::Place),
    ("BP_InteractableZone_C", Kind::Place),
    ("BP_PaintZone_C", Kind::Place),
    ("BP_VehicleRepairLift_C", Kind::Place),
    ("BP_TuningZone_C", Kind::Place),
    ("BP_UndergroundGarage_C", Kind::Place),
    ("WidgetBlueprintGeneratedClass", Kind::WidgetClass),
];

#[derive(Default)]
struct Tracker {
    slots: Vec<Weak>,
    photo_zones: Vec<Weak>,
    /// All other places a vehicle can stand on
    places: Vec<Weak>,
    truck_zones: Vec<Weak>,
    computers: Vec<Weak>,
    workers: Vec<Weak>,
    repair_machines: Vec<Weak>,
    barn_doors: Vec<Weak>,
    managers: HashMap<Manager, Weak>,
    /// What each class is
    kinds: HashMap<Obj, Option<Kind>>,
    next: usize,
    is_complete: bool,
}

static TRACKER: Shared<Option<Tracker>> = Shared::new(None);

fn kind_of(object: Obj) -> Option<Kind> {
    CLASSES
        .iter()
        .find(|(class, _)| object.is_a(class))
        .map(|&(_, kind)| kind)
}

impl Tracker {
    fn lists(&mut self) -> [&mut Vec<Weak>; 8] {
        [
            &mut self.slots,
            &mut self.photo_zones,
            &mut self.places,
            &mut self.truck_zones,
            &mut self.computers,
            &mut self.workers,
            &mut self.repair_machines,
            &mut self.barn_doors,
        ]
    }

    fn add(&mut self, kind: Kind, object: Obj) {
        let list = match kind {
            Kind::Slot => &mut self.slots,
            Kind::PhotoZone => &mut self.photo_zones,
            Kind::Place => &mut self.places,
            Kind::TruckZone => &mut self.truck_zones,
            Kind::Computer => &mut self.computers,
            Kind::Worker => &mut self.workers,
            Kind::RepairMachine => &mut self.repair_machines,
            Kind::BarnDoor => &mut self.barn_doors,
            Kind::Manager(manager) => {
                self.managers.insert(manager, Weak::new(object));
                return;
            }
            Kind::WidgetClass => {
                if object.name().is("WBP_PawnShopWidget_Card_C") {
                    self.managers
                        .insert(Manager::PawnShopCard, Weak::new(object));
                }
                return;
            }
        };
        if !list.iter().any(|known| known.is(object)) {
            list.push(Weak::new(object));
        }
    }

    /// Continues the search until the time is over; without a limit it does the whole list at once.
    fn step(&mut self, budget: Option<Duration>) {
        let start = Instant::now();
        if budget.is_none() {
            self.next = 0;
        }
        if self.next == 0 {
            self.kinds.clear();
            for list in self.lists() {
                list.retain(|known| known.get().is_some());
            }
        }
        for (index, object) in objects(self.next) {
            self.next = index + 1;
            if let Some(object) = object.filter(|o| !o.is_template())
                && let Some(class) = object.class()
                && let Some(kind) = *self.kinds.entry(class).or_insert_with(|| kind_of(object))
            {
                self.add(kind, object);
            }
            if self.next.is_multiple_of(1024) && budget.is_some_and(|b| start.elapsed() > b) {
                return;
            }
        }
        self.next = 0;
        self.is_complete = true;
    }
}

/// Continues the search for a short time.
pub fn step() {
    TRACKER.lock().get_or_insert_default().step(Some(PORTION));
}

/// Searches the whole list at once.
pub fn refresh() {
    TRACKER.lock().get_or_insert_default().step(None);
}

/// Searches the whole list if that never happened before.
pub fn ensure() {
    let mut tracker = TRACKER.lock();
    let tracker = tracker.get_or_insert_default();
    if !tracker.is_complete {
        tracker.step(None);
    }
}

fn living(list: impl FnOnce(&Tracker) -> &Vec<Weak>) -> Vec<Obj> {
    let tracker = TRACKER.lock();
    tracker
        .as_ref()
        .map(list)
        .into_iter()
        .flatten()
        .filter_map(|weak| weak.get())
        .collect()
}

/// The parking spaces that the game's robot knows.
pub fn slots() -> Vec<Obj> {
    living(|t| &t.slots)
}

pub fn photo_zones() -> Vec<Obj> {
    living(|t| &t.photo_zones)
}

/// Workshops, lifts and loading spaces.
pub fn places() -> Vec<Obj> {
    living(|t| &t.places)
}

pub fn truck_zones() -> Vec<Obj> {
    living(|t| &t.truck_zones)
}

pub fn computers() -> Vec<Obj> {
    living(|t| &t.computers)
}

/// The employees on the map.
pub fn workers() -> Vec<Obj> {
    living(|t| &t.workers)
}

/// The machines for damaged parts.
pub fn repair_machines() -> Vec<Obj> {
    living(|t| &t.repair_machines)
}

/// The locks of the barns.
pub fn barn_doors() -> Vec<Obj> {
    living(|t| &t.barn_doors)
}

/// An object that exists only once, if it was found and is still alive.
pub fn manager(manager: Manager) -> Option<Obj> {
    TRACKER.lock().as_ref()?.managers.get(&manager)?.get()
}
