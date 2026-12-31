//! Safes and locks.

use std::collections::BTreeSet;
use std::time::{Duration, Instant};

use super::extras::{tune, untune};
use super::timer::Throttle;
use super::tracker;
use super::trucks::move_item;
use super::types::{Lock, World};
use super::vehicles::{car_name, find_infos, safes_in, trunk_of};
use super::world::{is_menu_open, location};
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, MapView, Obj, Var, Weak};

/// What the player has switched on.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct SafeRules {
    /// Move safes into the inventory
    pub take: bool,
    /// Lockpicks never break, and barn doors always open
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

/// Picking a lock is one roll: up to `Success` the lock opens, up to `Fail` nothing happens, above
/// that the lockpick breaks.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Limit {
    Success,
    Fail,
}

/// Limits that were raised to 1, with those of the game.
struct Raised {
    limit: Limit,
    handler: Weak,
    originals: Vec<f64>,
}

static RAISED: Shared<Vec<Raised>> = Shared::new(Vec::new());

/// The limits for all locks and lockpicks.
fn odds_of(handler: Obj, limit: Limit) -> Vec<Var<f64>> {
    let name = match limit {
        Limit::Success => "Success",
        Limit::Fail => "Fail",
    };
    ["CommonSuccessMap", "UncommonSuccessMap", "RareSuccessMap"]
        .iter()
        .filter_map(|map| {
            let map = MapView::new(handler.prop(map)?, *handler)?;
            let odds = map
                .value
                .structure()?
                .find_prop_prefix(name)
                .filter(|p| p.size() == 8)?;
            Some(
                map.items
                    .into_iter()
                    .map(move |(_, value)| Var::new(odds.at(value))),
            )
        })
        .flatten()
        .collect()
}

/// Raises a limit to 1, so that no roll is above it.
fn raise(handler: Obj, limit: Limit) {
    let odds = odds_of(handler, limit);
    let mut raised = RAISED.lock();
    if !raised
        .iter()
        .any(|r| r.limit == limit && r.handler.is(handler))
    {
        raised.retain(|r| r.limit != limit);
        raised.push(Raised {
            limit,
            handler: Weak::new(handler),
            originals: odds.iter().map(|odds| odds.get()).collect(),
        });
    }
    for odds in odds {
        odds.set(1.0);
    }
}

/// Puts a limit of the game back.
fn restore(limit: Limit) {
    RAISED.lock().retain(|raised| {
        if raised.limit != limit {
            return true;
        }
        if let Some(handler) = raised.handler.get() {
            for (odds, &original) in odds_of(handler, limit).into_iter().zip(&raised.originals) {
                if odds.get() == 1.0 {
                    odds.set(original);
                }
            }
        }
        false
    });
}

/// Puts the values of the game back.
pub fn locks_off() {
    restore(Limit::Success);
    restore(Limit::Fail);
    untune("LootTime");
}

/// Whether the player stands at the locked door of a barn.
fn is_at_barn(player: Obj) -> bool {
    const REACH: f64 = 1000.0;
    let mut doors = tracker::barn_doors()
        .into_iter()
        .filter(|door| door.get("bIsUnlocked") == Some(false))
        .peekable();
    if doors.peek().is_none() {
        return false;
    }
    location(player).is_some_and(|player| {
        doors
            .filter_map(location)
            .any(|door| door.distance(player) < REACH)
    })
}

pub fn lock_tick(player: Obj, controller: Obj, keep: bool, instant: bool) {
    let Some(handler) = controller.get_obj("BPC_LootHandler") else {
        return;
    };
    // Picking a lock takes `LootTime` seconds.
    if instant {
        tune(handler, "LootTime", 0.01);
    } else {
        untune("LootTime");
    }
    if keep {
        raise(handler, Limit::Fail);
    } else {
        restore(Limit::Fail);
    }
    // A barn takes the lockpick before the roll, so there the attempt must not fail.
    if keep && is_at_barn(player) {
        raise(handler, Limit::Success);
    } else {
        restore(Limit::Success);
    }
}
