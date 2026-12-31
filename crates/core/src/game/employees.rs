//! Faster employees who also work outside of their shifts, and the machine that repairs parts.

use std::collections::HashMap;
use std::time::Duration;

use super::extras::{tune, untune};
use super::timer::Throttle;
use super::tracker;
use super::types::World;
use super::vehicles::items_in;
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, FName, FString, Obj, Weak};

const WORKING: u8 = 1;
/// Waits for the player, for example because of unpaid wages
const HAS_ISSUE: u8 = 3;
/// The game ends the work itself once its countdown is over.
const LEAST_LEFT: f64 = 0.05;

/// Employees who can start the next vehicle themselves
const REPEATING: [&str; 3] = [
    "BP_Worker_CarWash_C",
    "BP_Worker_BodyWorkshop_C",
    "BP_Worker_UTS_C",
];

/// What is left to do for each employee, during the last check
static LEFT: Shared<Vec<(Weak, f64)>> = Shared::new(Vec::new());

/// Employees who were called in outside of their shift
static CALLED_IN: Shared<Vec<Weak>> = Shared::new(Vec::new());

/// Employees who only repeat their work because of the mod
static REPEATED: Shared<Vec<Weak>> = Shared::new(Vec::new());

fn status(worker: Obj) -> Option<u8> {
    worker.get("CurrentWorkerStatus")
}

/// The game has counted from `last` to `now`. Counts the rest for a factor.
fn count_down(last: f64, now: f64, factor: f64) -> f64 {
    let passed = last - now;
    if passed <= 0.0 || now <= LEAST_LEFT {
        return now;
    }
    (now - passed * (factor - 1.0)).max(LEAST_LEFT)
}

/// Lets the employees work `factor` times as fast.
pub fn speed_tick(factor: f64) {
    if factor <= 1.0 {
        LEFT.take();
        return;
    }
    let mut known = LEFT.lock();
    let mut current = Vec::new();
    for worker in tracker::workers() {
        if status(worker) != Some(WORKING) {
            continue;
        }
        let Some(now) = worker.get::<f64>("WorkDuration") else {
            continue;
        };
        let last = known.iter().find(|(known, _)| known.is(worker));
        let left = last.map_or(now, |&(_, last)| count_down(last, now, factor));
        if left != now {
            worker.set("WorkDuration", left);
        }
        current.push((Weak::new(worker), left));
    }
    *known = current;
}

fn asks(worker: Obj, function: &str, output: &str) -> bool {
    Call::new(worker, function)
        .run()
        .and_then(|mut r| r.out(output))
        .unwrap_or(false)
}

fn is_work_time(worker: Obj) -> bool {
    asks(worker, "IsWorkTime", "Result")
}

fn is_present(worker: Obj) -> bool {
    worker.get("bIsStandingAtStation") == Some(true)
}

fn change_shift(worker: Obj, function: &str) -> bool {
    Call::new(worker, function)
        .arg("bForceExecute", false)
        .run()
        .and_then(|mut r| r.out("bExecuted"))
        .unwrap_or(false)
}

/// The station an employee is assigned to.
fn station_of(workers: Obj, worker: Obj) -> Option<FName> {
    let index = worker.get::<FString>("WorkerIndex")?.text();
    let mut answer = Call::new(workers, "GetStationByWorkerIndex")
        .text("Worker Index", &index)
        .run()
        .ok()?;
    let is_assigned: bool = answer.out("bWorkerAssigned").ok()?;
    answer.out("AssignedStation").ok().filter(|_| is_assigned)
}

/// Sends an employee home, unless there is work to finish or the shift has begun by now. Returns
/// false if that has to wait.
fn send_home(worker: Obj) -> bool {
    if is_work_time(worker) || !is_present(worker) {
        return true;
    }
    // The game sends them home itself after the work.
    status(worker) == Some(WORKING) || change_shift(worker, "EndWorkShift")
}

fn shifts_off() {
    CALLED_IN.lock().retain(|worker| {
        let worker = worker.get();
        worker.is_some_and(|worker| !send_home(worker))
    });
}

fn repeat_off() {
    for worker in REPEATED.take().into_iter().filter_map(Weak::get) {
        worker.set("IsAutomaticJob", false);
    }
}

/// Keeps one employee at every station, and lets them start the next vehicle themselves.
pub fn shift_tick(world: &World, on: bool) {
    static NEXT: Throttle = Throttle::new();
    if !on {
        shifts_off();
        repeat_off();
        return;
    }
    if !world.is_loaded() || !NEXT.start(Duration::from_secs(3)) {
        return;
    }
    let Some(workers) = world.game_mode.get_obj("BPC_Workers") else {
        return;
    };
    let mut stations: HashMap<FName, Vec<Obj>> = HashMap::new();
    for worker in tracker::workers() {
        if REPEATING.iter().any(|class| worker.is_a(class))
            && worker.get("IsAutomaticJob") == Some(false)
            && worker.set("IsAutomaticJob", true)
        {
            REPEATED.lock().push(Weak::new(worker));
        }
        if let Some(station) = station_of(workers, worker) {
            stations.entry(station).or_default().push(worker);
        }
    }
    for staff in stations.values() {
        let present = staff.iter().filter(|&&worker| is_present(worker)).count();
        if present > 1 {
            // The next shift has arrived.
            let done = staff.iter().filter(|&&worker| !is_work_time(worker));
            done.for_each(|&worker| {
                send_home(worker);
            });
        } else if present == 0
            && let Some(&worker) = staff
                .iter()
                .filter(|&&worker| status(worker) != Some(HAS_ISSUE))
                .max_by_key(|&&worker| is_work_time(worker))
            && change_shift(worker, "StartWorkShift")
        {
            log!("employee called in: {}", worker.name().text());
            let mut called = CALLED_IN.lock();
            if !called.iter().any(|known| known.is(worker)) {
                called.push(Weak::new(worker));
            }
        }
    }
}

/// Lets the machine finish the parts in one step instead of 0.25 % per second.
pub fn repair_machine_tick(world: &World, on: bool) {
    const STEP: &str = "RepairDurabilityPerTick";
    if !on {
        untune(STEP);
        return;
    }
    let most = Call::new(world.gameplay, "GetGameState")
        .arg("WorldContextObject", world.game_mode)
        .run()
        .and_then(|mut r| r.out::<Obj>("ReturnValue"))
        .ok()
        .and_then(|state| state.get::<f32>("CarPartsRepairMachineTargetDuration"))
        .map_or(1.0, f64::from);
    for machine in tracker::repair_machines() {
        tune(machine, STEP, 400.0);
        let parts = machine.get_obj("BPC_CarPartsRepairMachineContainer");
        for part in parts.into_iter().flat_map(items_in) {
            // One step can go too far.
            if part.get::<f64>("Durability").is_some_and(|now| now > most) {
                part.set("Durability", most);
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn countdown() {
        assert_eq!(count_down(100.0, 99.0, 3.0), 97.0);
        assert_eq!(count_down(100.0, 100.0, 3.0), 100.0, "the game is paused");
        assert_eq!(count_down(10.0, 120.0, 3.0), 120.0, "the next vehicle");
        assert_eq!(count_down(2.0, 1.0, 9.0), LEAST_LEFT);
        assert_eq!(count_down(0.1, -0.01, 9.0), -0.01);
    }
}
