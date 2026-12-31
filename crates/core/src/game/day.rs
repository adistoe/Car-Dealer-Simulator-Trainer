//! The clock of the game: how fast a day passes, and jumps to another time.

use super::contracts::HOUR;
use super::extras::{economy, is_racing};
use super::types::World;
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, Obj, Result, Weak};

const DAY: i64 = 24 * HOUR;
/// The hour at which the office opens
const OPENING: i64 = 8;

/// The length of a day that never passes
pub const FROZEN: f64 = 1e9;

/// The time between two steps of the clock, which was changed by the mod.
#[derive(Clone, Copy)]
struct Cycle {
    economy: Weak,
    original: f64,
    written: f64,
    length: f64,
}

static CYCLE: Shared<Option<Cycle>> = Shared::new(None);

/// The argument of `SetCycleDuration` for a duration: the game divides its default by `1 + m`, or
/// multiplies it with `1 - m` if `m` is negative.
fn multiplier(default: f64, wanted: f64) -> f64 {
    if wanted > default {
        1.0 - wanted / default
    } else {
        default / wanted - 1.0
    }
}

fn set_cycle(economy: Obj, wanted: f64) -> Option<f64> {
    let default = economy
        .get::<f64>("DefaultCycleDuration")
        .filter(|&default| default > 0.0 && wanted > 0.0)?;
    Call::new(economy, "SetCycleDuration")
        .arg("Multiplier", multiplier(default, wanted))
        .run()
        .inspect_err(|error| log!("day: {error}"))
        .ok()?;
    economy.get("Cycle")
}

/// Makes every day `length` times as long.
pub fn day_tick(economy: Option<Obj>, length: f64) {
    let Some((economy, now)) = economy.and_then(|economy| Some((economy, economy.get("Cycle")?)))
    else {
        return;
    };
    let known = CYCLE
        .get()
        // Otherwise the game has set another duration in the meantime.
        .filter(|cycle| cycle.economy.is(economy) && cycle.written == now);
    if length == 1.0 {
        CYCLE.set(None);
        if let Some(cycle) = known {
            set_cycle(economy, cycle.original);
        }
        return;
    }
    if known.is_some_and(|cycle| cycle.length == length) {
        return;
    }
    let original = known.map_or(now, |cycle| cycle.original);
    if let Some(written) = set_cycle(economy, original * length) {
        CYCLE.set(Some(Cycle {
            economy: Weak::new(economy),
            original,
            written,
            length,
        }));
    }
}

/// Where to put the clock.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Jump {
    Back,
    Forward,
    /// To the next time the office opens
    Opening,
}

/// The new time for a jump, `None` if it would lead to the day before.
fn target(now: i64, jump: Jump) -> Option<i64> {
    let midnight = now - now.rem_euclid(DAY);
    match jump {
        Jump::Back => Some(now - HOUR).filter(|&time| time >= midnight),
        Jump::Forward => Some(now + HOUR),
        Jump::Opening => {
            let today = midnight + OPENING * HOUR;
            Some(if today > now { today } else { today + DAY })
        }
    }
}

pub fn jump(jump: Jump) -> Result<()> {
    const NOT_CHANGED: &str = "The game did not change the time";
    let world = World::find()?;
    let economy = economy(&world)
        .filter(|_| world.is_loaded())
        .ok_or("The time cannot be read")?;
    if is_racing(&world) {
        return Err("Not during a race".into());
    }
    let now: i64 = economy
        .get("GameDateTime")
        .ok_or("The time cannot be read")?;
    let time = target(now, jump).ok_or("The clock cannot go back to the day before")?;
    if jump == Jump::Back {
        // The game itself can only skip ahead.
        economy.set("GameDateTime", time);
    } else {
        Call::new(economy, "SkipTillSelectedTime")
            .arg("NewDateTime", time)
            .run()?;
    }
    if economy.get("GameDateTime") == Some(now) {
        return Err(NOT_CHANGED.into());
    }
    log!("clock: {jump:?}");
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn duration_of_a_step() {
        let duration = |m: f64| {
            if m < 0.0 {
                2.5 * (1.0 - m)
            } else {
                2.5 / (1.0 + m)
            }
        };
        for wanted in [0.5, 2.5, 5.0, 25.0] {
            assert!((duration(multiplier(2.5, wanted)) - wanted).abs() < 1e-9);
        }
    }

    #[test]
    fn jumps() {
        let at = |day: i64, hour: i64| day * DAY + hour * HOUR;
        assert_eq!(target(at(3, 10), Jump::Back), Some(at(3, 9)));
        assert_eq!(target(at(3, 0), Jump::Back), None);
        assert_eq!(target(at(3, 23), Jump::Forward), Some(at(4, 0)));
        assert_eq!(target(at(3, 6), Jump::Opening), Some(at(3, 8)));
        assert_eq!(target(at(3, 8), Jump::Opening), Some(at(4, 8)));
    }
}
