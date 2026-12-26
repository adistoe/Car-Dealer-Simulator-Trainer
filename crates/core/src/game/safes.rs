//! Safes and locks.

use std::collections::BTreeSet;
use std::time::{Duration, Instant};

use super::extras::{tune, untune};
use super::timer::Throttle;
use super::trucks::move_item;
use super::types::{Lock, World};
use super::vehicles::{car_name, find_infos, safes_in, trunk_of};
use super::world::is_menu_open;
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, MapView, Obj, Var, Weak};

/// What the player has switched on.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct SafeRules {
    /// Move safes into the inventory
    pub take: bool,
    /// Lockpicks never break
    pub keep: bool,
    /// Picking a lock takes no time
    pub instant: bool,
    /// Vehicles that are left alone
    pub locked: BTreeSet<String>,
}

/// Safes that were moved during a check.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct SafeReport {
    pub taken: u32,
    /// The inventory has no more space
    pub full: bool,
    /// Name of the last vehicle
    pub from: String,
}

/// The game opens a safe only with 8 free slots.
const FREE_SLOTS: i32 = 9;

static NEXT: Throttle = Throttle::new();

/// Moves safes from the trunks of own vehicles into the inventory. Only what the mod may edit is
/// touched.
pub fn safe_tick(world: &World, controller: Obj, locked: &BTreeSet<String>) -> SafeReport {
    /// Since when this save is loaded
    static LOADED: Shared<Option<(Weak, Instant)>> = Shared::new(None);

    let mut report = SafeReport::default();
    if !world.is_loaded() {
        LOADED.set(None);
        return report;
    }
    let (game_mode, since) = LOADED
        .get()
        .filter(|(game_mode, _)| game_mode.is(world.game_mode))
        .unwrap_or_else(|| (Weak::new(world.game_mode), Instant::now()));
    LOADED.set(Some((game_mode, since)));
    // The inventory is filled while a save is loading.
    if since.elapsed() < Duration::from_secs(10) || !NEXT.is_ready() || is_menu_open(controller) {
        return report;
    }
    NEXT.pause(Duration::from_secs(1));
    if let Some(inventory) = controller.get_obj("BP_InventoryComp") {
        take_safes(world, inventory, locked, &mut report);
    }
    report
}

/// Moves safes until none is left. Returns `None` if that had to be stopped.
fn take_safes(
    world: &World,
    inventory: Obj,
    locked: &BTreeSet<String>,
    report: &mut SafeReport,
) -> Option<()> {
    for info in find_infos(world)? {
        let Some((vehicle, trunk)) = info.vehicle().and_then(|v| Some((v, trunk_of(v)?))) else {
            continue;
        };
        let safes = safes_in(vehicle);
        if safes.is_empty() || info.lock() != Lock::Free || locked.contains(&info.id()) {
            continue;
        }
        let id = info.id();
        for safe in safes {
            let free: i32 = Call::new(inventory, "GetFreeSpaceLeft")
                .run()
                .and_then(|mut r| r.out("NumberOfFreeSpace"))
                .ok()?;
            report.from = car_name(world, info.obj, &id);
            if free < FREE_SLOTS || !move_item(safe, trunk, inventory) {
                report.full = true;
                return None;
            }
            if safes_in(vehicle).contains(&safe) {
                log!("safe: not removed from the trunk");
                NEXT.pause(Duration::from_secs(365 * 24 * 60 * 60));
                return None;
            }
            report.taken += 1;
            log!("safe taken from [{id}]");
        }
    }
    Some(())
}

/// The lockpick tool with the odds of the game.
struct Lockpick {
    handler: Weak,
    odds: Vec<f64>,
}

static LOCKPICK: Shared<Option<Lockpick>> = Shared::new(None);

/// Picking a lock takes `LootTime` seconds. The result is one roll: up to "Success" the lock opens,
/// up to "Fail" nothing happens, above that the lockpick breaks. With "Fail" at 1 it never breaks.
fn odds_of(handler: Obj) -> Vec<Var<f64>> {
    ["CommonSuccessMap", "UncommonSuccessMap", "RareSuccessMap"]
        .iter()
        .filter_map(|name| {
            let map = MapView::new(handler.prop(name)?, *handler)?;
            let fail = map
                .value
                .structure()?
                .find_prop_prefix("Fail")
                .filter(|p| p.size() == 8)?;
            Some(
                map.items
                    .into_iter()
                    .map(move |(_, value)| Var::new(fail.at(value))),
            )
        })
        .flatten()
        .collect()
}

fn odds_off() {
    let Some(lockpick) = LOCKPICK.take() else {
        return;
    };
    if let Some(handler) = lockpick.handler.get() {
        for (odds, original) in odds_of(handler).into_iter().zip(lockpick.odds) {
            if odds.get() == 1.0 {
                odds.set(original);
            }
        }
    }
}

/// Puts the values of the game back.
pub fn locks_off() {
    odds_off();
    untune("LootTime");
}

pub fn lock_tick(controller: Obj, keep: bool, instant: bool) {
    let Some(handler) = controller.get_obj("BPC_LootHandler") else {
        return;
    };
    if instant {
        tune(handler, "LootTime", 0.01);
    } else {
        untune("LootTime");
    }
    if !keep {
        odds_off();
        return;
    }
    let odds = odds_of(handler);
    let is_known = LOCKPICK
        .lock()
        .as_ref()
        .is_some_and(|l| l.handler.is(handler));
    if !is_known {
        let original = odds.iter().map(|odds| odds.get()).collect();
        LOCKPICK.set(Some(Lockpick {
            handler: Weak::new(handler),
            odds: original,
        }));
    }
    for odds in odds {
        odds.set(1.0);
    }
}
