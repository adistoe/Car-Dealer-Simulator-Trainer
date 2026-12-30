//! Changes the color of a vehicle.

use std::hash::{BuildHasher, RandomState};

use super::types::{Lock, Outcome};
use super::vehicles::{
    COLOR_CHOICES, ColorFields, FIRST_SPECIAL_COLOR, color_of, find_target, is_service_vehicle,
};
use crate::log;
use crate::ue::{Call, FString, Obj, Result};

const NOT_READABLE: &str = "The color cannot be read";

/// A random position in a list, which must not be empty.
pub fn random_index(count: usize) -> usize {
    // Every `RandomState` has other keys.
    (RandomState::new().hash_one(0) % count as u64) as usize
}

/// Any color except the special ones and the one to avoid.
pub fn random_color(avoid: Option<usize>) -> usize {
    let mut colors: Vec<usize> = (0..FIRST_SPECIAL_COLOR).collect();
    colors.retain(|&color| Some(color) != avoid);
    colors[random_index(colors.len())]
}

/// Paints a vehicle the way the game's paint shop does, with the same limits: no tuned vehicles,
/// special colors only in top condition. Without a color, it gets another one at random.
pub fn repaint(id: &str, color: Option<usize>) -> Result<Outcome> {
    try_repaint(id, color).inspect_err(|error| log!("  paint: {error}"))
}

fn try_repaint(id: &str, color: Option<usize>) -> Result<Outcome> {
    let (_, info, lock) = find_target(id)?;
    if lock != Lock::Free {
        return Ok(Outcome::Locked(lock));
    }
    let vehicle = info.vehicle();
    if is_service_vehicle(id, vehicle) {
        return Err("The tow vehicles have paints of their own".into());
    }
    let now = color_of(info.obj).ok_or(NOT_READABLE)?;
    let color = color.unwrap_or_else(|| random_color(Some(now)));
    if color >= COLOR_CHOICES {
        return Err(NOT_READABLE.into());
    }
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn random_colors_vary_but_are_never_special() {
        let colors: Vec<usize> = (0..1000).map(|_| random_color(Some(3))).collect();
        assert!(colors.iter().all(|&c| c < FIRST_SPECIAL_COLOR && c != 3));
        assert!(colors.iter().any(|&color| color != colors[0]));
        assert!((0..1000).any(|_| random_color(None) == 3));
    }
}
