//! Unloads delivery trucks.
//!
//! Does the work of the storage employee at once and with the same functions: deliveries go from
//! the boxes on the truck into the storage, and the truck that buys damaged parts gets those which
//! the employee was told to sell.

use std::collections::BTreeMap;
use std::time::{Duration, Instant};

use super::rows::Rows;
use super::timer::Throttle;
use super::tracker::{self, Manager};
use super::types::World;
use super::vehicles::items_in;
use super::world::{find_class, location};
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, FArray, FTransform, FVector, Mem, Obj, Plain, Result, objects};

const SELL_TASK: &str = "Work_SellDamagedParts_C";
const ITEMS_PER_BOX: usize = 10;
const MAX_BOXES: usize = 50;

/// Items that were moved during a check.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct TruckReport {
    pub stored: usize,
    pub sold: usize,
    /// The storage has no more space
    pub full: bool,
}

/// An `FInstancedStruct`.
#[derive(Clone, Copy)]
#[repr(C)]
pub struct Instance {
    pub structure: Option<Obj>,
    pub data: Option<Mem>,
}

// SAFETY: Two nullable pointers.
unsafe impl Plain for Instance {}

/// Moves an item from one container to another. Returns false if there is no space.
pub fn move_item(item: Obj, from: Obj, to: Obj) -> bool {
    let is_added = Call::new(to, "AddItem")
        .arg("Item", item)
        .arg("ForceAdd", false)
        .run()
        .and_then(|mut r| r.out("Success"))
        .unwrap_or(false);
    if is_added {
        let _ = Call::new(from, "RemoveItem").arg("Item", item).run();
    }
    is_added
}

fn destroy(actor: Obj) {
    let _ = Call::new(actor, "K2_DestroyActor").run();
}

/// Moves the deliveries into the storage until the time is over.
fn unload(truck: Obj, spawner: Obj, storage: Obj, report: &mut TruckReport) {
    let start = Instant::now();
    for shop_box in spawner.living_objects("ShopBoxes") {
        let Some(container) = shop_box.get_obj("BC_ShopBoxContainer") else {
            continue;
        };
        let parent = Call::new(shop_box, "GetAttachParentActor")
            .run()
            .and_then(|mut r| r.out::<Obj>("ReturnValue"));
        if parent != Ok(truck) {
            continue; // already taken off the truck
        }
        for stack in container.living_objects("Items") {
            for item in stack.living_objects("ItemInstances") {
                if !move_item(item, container, storage) {
                    report.full = true;
                    break;
                }
                report.stored += 1;
                if start.elapsed() > Duration::from_millis(15) {
                    return;
                }
            }
        }
        if container.objects("Items").is_empty() {
            destroy(shop_box);
        }
    }
}

/// The condition in percent up to which an employee sells parts right now.
fn sell_threshold(employee: Obj) -> Option<i32> {
    let is_sell_task = |task: Option<Obj>| task.is_some_and(|task| task.name().is(SELL_TASK));
    let rows = |name| Rows::of(employee, name);
    let is_active = rows("TaskQueue").and_then(|queue| {
        let flag = queue.structure.find_prop("bIsActive")?;
        let row = queue
            .iter()
            .rfind(|row| is_sell_task(row.get("TaskClass").flatten()))?;
        flag.load(row.data)
    });
    if is_active == Some(false) {
        return None;
    }
    rows("TaskSettings")?
        .iter()
        .filter(|row| is_sell_task(row.get("Task").flatten()))
        .filter_map(|row| {
            let settings: Instance = row.get("TaskSettings")?;
            let percent = settings
                .structure?
                .find_prop_prefix("DurabilityThresholdPercent")?;
            percent.load::<i32>(settings.data?)
        })
        .max()
}

/// The employees who sell parts right now, and the highest condition for it.
fn sellers() -> Option<(Vec<Obj>, i32)> {
    let (sellers, percents): (Vec<Obj>, Vec<i32>) = objects(0)
        .filter_map(|(_, object)| object)
        .filter(|object| !object.is_template() && object.is_a("BP_Employer_C"))
        .filter_map(|employee| Some((employee, sell_threshold(employee)?)))
        .unzip();
    Some((sellers, percents.into_iter().max()?))
}

fn is_truck_full(truck: Obj) -> Result<bool> {
    Call::new(truck, "IsDepositFull").run()?.out("bFull")
}

fn deposit(truck: Obj, shop_box: Obj) -> Result<()> {
    let is_loaded: bool = Call::new(truck, "DepositBox")
        .arg("ShopBox", shop_box)
        .run()?
        .out("bSuccess")?;
    if is_loaded {
        Ok(())
    } else {
        Err("box not loaded".into())
    }
}

/// The game also sends the truck while one of the employees still carries a box with such parts.
/// Without this it would come again and again, because the truck is gone before they get there.
/// Fails if a box is left that they have to bring themselves.
fn load_carried(truck: Obj, sellers: &[Obj], percent: i32, report: &mut TruckReport) -> Result<()> {
    const NOT_FOR_SALE: &str = "an employee carries something else";
    let most = f64::from(percent) / 100.0 + 1e-6;
    for &employee in sellers {
        let boxes = Call::new(employee, "GetCarriedBoxes")
            .run()
            .and_then(|mut r| r.out::<FArray>("CarriedBoxes"))
            .unwrap_or_default();
        if !(1..=50).contains(&boxes.len()) {
            continue;
        }
        let boxes: Vec<Option<Obj>> = boxes.values().collect();
        let hand = employee.get_obj("CarryBoxNpcAbility").ok_or(NOT_FOR_SALE)?;
        for shop_box in boxes {
            let shop_box = shop_box.filter(|b| b.is_alive()).ok_or(NOT_FOR_SALE)?;
            let container = shop_box
                .get_obj("BC_ShopBoxContainer")
                .ok_or(NOT_FOR_SALE)?;
            let items: Vec<Obj> = items_in(container).collect();
            let is_sold = |item: &Obj| {
                item.is_a("BP_Product_CarPartBase_C")
                    && item
                        .get::<f64>("Durability")
                        .is_some_and(|value| value <= most)
            };
            if items.is_empty() || !items.iter().all(is_sold) {
                return Err(NOT_FOR_SALE.into());
            }
            if is_truck_full(truck)? {
                return Ok(());
            }
            let is_free: bool = Call::new(hand, "RemoveBoxFromHand")
                .arg("BoxActor", shop_box)
                .arg("bPlayDropSound", false)
                .run()?
                .out("ReturnValue")?;
            if !is_free {
                return Err("an employee keeps the box".into());
            }
            deposit(truck, shop_box)?;
            report.sold += items.len();
        }
    }
    Ok(())
}

/// The parts in the storage that are for sale.
fn parts_for_sale(storage: Obj, percent: i32) -> Result<Vec<Obj>> {
    const LESS_OR_EQUAL: u8 = 4;
    let mut call = Call::new(storage, "Get Items")
        .arg("Durability", f64::from(percent) / 100.0)
        .arg("Operator", LESS_OR_EQUAL);
    for option in [
        "CheckOnlyCarParts",
        "IncludeItemsWith_NoTag",
        "IncludeItemsWith_StandardTag",
        "IncludeItemsWith_SportTag",
        "IncludeItemsWith_RaceTag",
        "OnlySellableItems",
        "bExcludeLockedItems",
    ] {
        call = call.arg(option, true);
    }
    let items: FArray = call.run()?.out("Items")?;
    Ok(items.values::<Option<Obj>>().flatten().collect())
}

/// Fills the truck. Returns an error if the employee has to do it as usual.
fn load(world: &World, truck: Obj, storage: Obj, report: &mut TruckReport) -> Result<()> {
    const NOT_POSSIBLE: &str = "loading is not possible";
    let (sellers, percent) = sellers().ok_or("no employee sells parts right now")?;
    let class = find_class("BP_NPCBOX_C").or_else(|| find_class("BP_ShopBox_C"));
    let class = class.ok_or(NOT_POSSIBLE)?;
    let at = location(truck).ok_or(NOT_POSSIBLE)?;
    let transform = FTransform {
        position: FVector {
            z: at.z + 100.0,
            ..at
        },
        ..FTransform::default()
    };
    for _ in 0..MAX_BOXES {
        if is_truck_full(truck)? {
            return Ok(());
        }
        let items = parts_for_sale(storage, percent)?;
        if items.is_empty() {
            return load_carried(truck, &sellers, percent, report);
        }
        let shop_box: Obj = Call::new(world.gameplay, "BeginDeferredActorSpawnFromClass")
            .arg("WorldContextObject", world.game_mode)
            .arg("ActorClass", class)
            .arg("SpawnTransform", transform)
            .arg("CollisionHandlingOverride", 1_u8)
            .run()?
            .out("ReturnValue")?;
        shop_box.set("FInishSetup", true);
        let is_ready = Call::new(world.gameplay, "FinishSpawningActor")
            .arg("Actor", shop_box)
            .arg("SpawnTransform", transform)
            .run()
            .is_ok();
        let container = shop_box.get_obj("BC_ShopBoxContainer").filter(|_| is_ready);
        let moved = container.map_or(0, |container| {
            let items = items.iter().take(ITEMS_PER_BOX);
            items
                .filter(|&&item| move_item(item, storage, container))
                .count()
        });
        if moved == 0 {
            destroy(shop_box);
            return Err("no part fits into the box".into());
        }
        let _ = Call::new(shop_box, "AddItemToSaveSystem").run();
        deposit(truck, shop_box)?;
        report.sold += moved;
    }
    Ok(())
}

/// Serves the trucks that are waiting.
pub fn truck_tick(world: &World) -> TruckReport {
    static PAUSE: Throttle = Throttle::new();
    /// Trucks that could not be loaded
    static SKIPPED: Shared<BTreeMap<Obj, Instant>> = Shared::new(BTreeMap::new());

    let mut report = TruckReport::default();
    let Some(delivery) = tracker::manager(Manager::Delivery) else {
        tracker::step();
        return report;
    };
    let Some(storage) = world
        .game_mode
        .get_obj("BPC_PlayerStorage")
        .filter(|_| PAUSE.is_ready())
    else {
        return report;
    };
    for truck in delivery.living_objects("ActiveTrucks") {
        let flags = [
            "IsWaitingForUnpack",
            "IsWaitingForPack",
            "IsPackingFinished",
        ];
        let [Some(unpack), Some(pack), Some(done)] = flags.map(|name| truck.get::<bool>(name))
        else {
            continue;
        };
        let spawner = truck
            .get_obj("Boxes")
            .and_then(|boxes| boxes.get_obj("ChildActor"));
        if let Some(spawner) = spawner.filter(|_| unpack) {
            unload(truck, spawner, storage, &mut report);
            if report.full {
                // Try again later, maybe there is room by then.
                PAUSE.pause(Duration::from_secs(5));
            }
            if report.stored > 0 {
                let full = if report.full { ", storage full" } else { "" };
                log!("truck: {} items stored{full}", report.stored);
            }
        }
        let skipped = SKIPPED.lock().get(&truck).copied();
        if pack && !done && skipped.is_none_or(|until| Instant::now() >= until) {
            match load(world, truck, storage, &mut report) {
                Ok(()) => {
                    truck.set("IsPackingFinished", true);
                }
                Err(error) => {
                    log!("truck: {error}");
                    SKIPPED
                        .lock()
                        .insert(truck, Instant::now() + Duration::from_secs(60));
                }
            }
            log!("truck: {} parts loaded for sale", report.sold);
        }
    }
    report
}
