//! Shortens the trips of the tow transporter.

use super::tracker::{self, Manager};
use super::types::World;
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, Obj, Weak};

/// The employee drives the transporter out
const LEAVING: u8 = 1;
const ON_THE_WAY: u8 = 2;

/// The least time in seconds for attaching the trailer
const LEAST_DRIVE: f64 = 5.0;

struct Trip {
    /// The manager and its countdown during the last check
    counting: Option<(Weak, f32)>,
    /// When the drive to the exit has started, in the time of the game
    leaving: Option<f64>,
}

static TRIP: Shared<Trip> = Shared::new(Trip::new());

impl Trip {
    const fn new() -> Self {
        Self {
            counting: None,
            leaving: None,
        }
    }
}

/// For all trips of the employee (own vehicles, new vehicles, car fleets, junkyard), the game
/// counts `LeftDeliveryDuration` down once per second. At every multiple of `SecondsPerVehicle` it
/// loads one vehicle, at 0 the transporter is back. This skips only the waiting in between, so that
/// the game still loads every vehicle itself. It acts only after the game has counted, because
/// after loading a save the game looks for a countdown that stands still.
fn skip_waiting(left: f64, per_vehicle: f64, extra: f64) -> f64 {
    let now = (left + 0.5).floor() as i32;
    let step = (per_vehicle + 0.5).floor() as i32;
    if now < 2 || step < 1 {
        return left;
    }
    // The next count at which a vehicle is loaded or the trip ends
    let load = (now - 1) / step * step;
    left - f64::from((extra as i32).min(now - 1 - load))
}

/// Continues a running trip, `factor` times as fast.
pub fn transport_tick(world: &World, factor: f64) {
    if factor <= 1.0 {
        TRIP.set(Trip::new());
        return;
    }
    let Some(manager) = tracker::manager(Manager::Transport) else {
        tracker::step();
        return;
    };
    if tick(world, manager, factor).is_none() {
        TRIP.set(Trip::new());
    }
}

fn tick(world: &World, manager: Obj, factor: f64) -> Option<()> {
    let state = manager
        .get::<u8>("ManagerState")
        .filter(|_| world.is_loaded())?;
    let mut left = manager.get::<f32>("LeftDeliveryDuration")?;
    let per_vehicle = manager.get::<f32>("SecondsPerVehicle")?;
    if state == ON_THE_WAY {
        let last = TRIP
            .lock()
            .counting
            .filter(|(trip, _)| trip.is(manager))
            .map(|(_, last)| last);
        if last.is_some_and(|last| left < last) && left > 0.0 {
            let to = skip_waiting(left.into(), per_vehicle.into(), factor - 1.0) as f32;
            if to < left {
                // If this fails, the trip only takes longer.
                let _ = Call::new(manager, "SetLeftDeliveryDuration")
                    .arg("NewLeftDuration", to)
                    .run();
                left = manager.get("LeftDeliveryDuration").unwrap_or(left);
            }
        }
        TRIP.lock().counting = Some((Weak::new(manager), left));
    } else {
        TRIP.lock().counting = None;
    }
    shorten_drive(world, manager, factor, state);
    Some(())
}

/// The drive to the exit: after `TransporterLeaveTimeout` seconds the game treats the transporter
/// as gone. This happens earlier here, but not before the trailer had time to get attached.
fn shorten_drive(world: &World, manager: Obj, factor: f64, state: u8) {
    let is_driving = state == LEAVING && manager.get("IsTruckLeaving") == Some(true);
    let limit = manager
        .get::<f32>("TransporterLeaveTimeout")
        .filter(|_| is_driving);
    let Some(limit) = limit else {
        TRIP.lock().leaving = None;
        return;
    };
    let now = Call::new(world.gameplay, "GetTimeSeconds")
        .arg("WorldContextObject", world.game_mode)
        .run()
        .and_then(|mut r| r.out::<f64>("ReturnValue"));
    let Ok(now) = now else {
        return;
    };
    let since = TRIP
        .lock()
        .leaving
        .filter(|&since| now >= since)
        .unwrap_or(now);
    let is_over = now - since >= LEAST_DRIVE.max(f64::from(limit) / factor);
    TRIP.lock().leaving = Some(if is_over { now } else { since });
    if is_over {
        let _ = Call::new(manager, "OnTruckLeftTImeLimitReached").run();
        log!("transporter: left");
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stops_at_every_loading() {
        assert_eq!(skip_waiting(100.0, 30.0, 4.0), 96.0);
        assert_eq!(skip_waiting(92.0, 30.0, 9.0), 91.0, "one count before 90");
        assert_eq!(skip_waiting(91.0, 30.0, 9.0), 91.0, "the game loads next");
        assert_eq!(skip_waiting(5.0, 30.0, 9.0), 1.0);
        assert_eq!(skip_waiting(1.0, 30.0, 9.0), 1.0);
    }
}
