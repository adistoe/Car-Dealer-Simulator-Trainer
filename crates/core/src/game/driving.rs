//! More engine power, brakes and grip for the vehicle the player drives.

use std::time::Duration;

use super::timer::Throttle;
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, Obj, Result, Weak};

/// How many times as strong it is, 1 is like in the game.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Driving {
    pub power: f64,
    pub brakes: f64,
    pub grip: f64,
}

impl Default for Driving {
    fn default() -> Self {
        Self {
            power: 1.0,
            brakes: 1.0,
            grip: 1.0,
        }
    }
}

/// The changed vehicle
static CAR: Shared<Option<(Weak, Driving)>> = Shared::new(None);

/// Changes only the running physics. The settings of the vehicle keep the values of the game, so
/// they are always known. `last` tells what was changed before.
fn apply(car: Obj, driving: Driving, last: Driving) -> Result<()> {
    let movement = car
        .get_obj("VehicleMovementComponent")
        .ok_or("no wheels found")?;
    if driving.power != 1.0 || last.power != 1.0 {
        let torque = movement
            .prop("EngineSetup")
            .and_then(|setup| setup.member::<f32>(*movement, "MaxTorque"))
            .ok_or("engine not readable")?;
        Call::new(movement, "SetMaxEngineTorque")
            .arg("Torque", (f64::from(torque.get()) * driving.power) as f32)
            .run()?;
    }
    for (index, wheel) in (0_i32..).zip(movement.living_objects("Wheels")) {
        let set = |function: &str, argument: &str, field: &str, factor: f64| -> Result<()> {
            let value: f32 = wheel.get(field).ok_or("wheel not readable")?;
            Call::new(movement, function)
                .arg("WheelIndex", index)
                .arg(argument, (f64::from(value) * factor) as f32)
                .run()
                .map(|_| ())
        };
        if driving.brakes != 1.0 || last.brakes != 1.0 {
            set(
                "SetWheelMaxBrakeTorque",
                "Torque",
                "MaxBrakeTorque",
                driving.brakes,
            )?;
        }
        if driving.grip != 1.0 || last.grip != 1.0 {
            set(
                "SetWheelFrictionMultiplier",
                "Friction",
                "FrictionForceMultiplier",
                driving.grip,
            )?;
        }
    }
    Ok(())
}

fn apply_logged(car: Obj, driving: Driving, last: Driving) {
    if let Err(error) = apply(car, driving, last) {
        log!("driving: {error}");
    }
}

/// Applies the factors to the vehicle, and puts the last one back.
pub fn driving_tick(car: Option<Obj>, driving: Driving) {
    static NEXT: Throttle = Throttle::new();
    let is_on = driving != Driving::default();
    let known = CAR.get();
    let is_same = known.is_some_and(|(known, _)| car.is_some_and(|car| known.is(car)));
    if let Some((old, last)) = known
        && !(is_same && is_on)
    {
        if let Some(old) = old.get() {
            apply_logged(old, Driving::default(), last);
        }
        CAR.set(None);
    }
    let Some(car) = car.filter(|_| is_on) else {
        return;
    };
    let last = known.filter(|_| is_same).map(|(_, last)| last);
    // Again from time to time, because the game sets the grip with the tire pressure.
    if last != Some(driving) || NEXT.is_ready() {
        NEXT.pause(Duration::from_secs(2));
        apply_logged(car, driving, last.unwrap_or_default());
        CAR.set(Some((Weak::new(car), driving)));
    }
}
