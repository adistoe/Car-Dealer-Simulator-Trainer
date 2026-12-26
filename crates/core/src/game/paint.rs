//! Changes the color of a vehicle.

use super::types::{Lock, Outcome};
use super::vehicles::{
    COLOR_CHOICES, ColorFields, FIRST_SPECIAL_COLOR, color_of, find_target, is_service_vehicle,
};
use crate::log;
use crate::ue::{Call, FString, Obj, Result};

const NOT_READABLE: &str = "The color cannot be read";

/// Paints a vehicle the way the game's paint shop does, with the same limits: no tuned vehicles,
/// special colors only in top condition.
pub fn repaint(id: &str, color: usize) -> Result<Outcome> {
    try_repaint(id, color).inspect_err(|error| log!("  paint: {error}"))
}

fn try_repaint(id: &str, color: usize) -> Result<Outcome> {
    let (_, info, lock) = find_target(id)?;
    if lock != Lock::Free {
        return Ok(Outcome::Locked(lock));
    }
    let vehicle = info.vehicle();
    if is_service_vehicle(id, vehicle) {
        return Err("The tow vehicles have paints of their own".into());
    }
    let now = color_of(info.obj)
        .filter(|_| color < COLOR_CHOICES)
        .ok_or(NOT_READABLE)?;
    if now == color {
        return Ok(Outcome::Unchanged);
    }
    let is_tuned = if info.garage {
        info.obj
            .get::<FString>("GarageVehicleJsonData")
            .is_some_and(|json| json.text().contains("BP_VehicleTuningComponent"))
    } else {
        Call::new(vehicle, "IsTuningCar").run()?.out("IsTuned")?
    };
    if is_tuned || now >= COLOR_CHOICES {
        return Err("Tuned vehicles can only be painted in the tuning workshop".into());
    }
    if color >= FIRST_SPECIAL_COLOR && score(info.obj)? < 0.95 {
        return Err("Special colors need a condition of at least 95 %. Repair it first".into());
    }
    if info.garage {
        // Parked vehicles consist of data only; the game paints them when they drive out.
        ColorFields::new(info.obj).ok_or(NOT_READABLE)?.set(color);
    } else {
        Call::new(info.obj, "SetColor")
            .arg("Color", color as u8)
            .run()?;
    }
    if color_of(info.obj) != Some(color) {
        return Err("The game did not take over the change".into());
    }
    log!(
        "  paint: {now} -> {color}{}",
        if info.garage { " (garage)" } else { "" }
    );
    Ok(Outcome::Done)
}

/// The average of the ratings that count for special colors.
fn score(info: Obj) -> Result<f64> {
    let mut sum = 0.0;
    let ratings = [
        "GetScoreForVisuals",
        "GetScoreForBodyWork",
        "GetScoreForParts",
    ];
    for function in ratings {
        sum += Call::new(info, function).run()?.out::<f64>("Score")?;
    }
    Ok(sum / ratings.len() as f64)
}
