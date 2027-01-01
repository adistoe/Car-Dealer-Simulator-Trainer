//! Creates new vehicles.

use super::paint::{random_color, random_index};
use super::parking::{Spot, find_near_player, find_space};
use super::repair::{Repair, improve, mark_wet, polish, restore_body};
use super::types::{Lock, Options, Place, World};
use super::vehicles::{COLOR_CHOICES, ColorFields, car_id, find_target, model_of};
use super::world::call_logged;
use crate::log;
use crate::ue::{Call, FRotator, Obj, Result};

/// A model of the game's `DT_VehiclePresets`.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Model {
    pub brand: &'static str,
    pub name: &'static str,
    /// Number in `E_CarModel`
    pub id: u8,
    /// Number in `E_CarBodyType`
    pub kind: u8,
    pub heavy: bool,
    /// The last year of production
    pub year: i32,
}

const fn model(
    brand: &'static str,
    name: &'static str,
    id: u8,
    kind: u8,
    heavy: bool,
    year: i32,
) -> Model {
    Model {
        brand,
        name,
        id,
        kind,
        heavy,
        year,
    }
}

pub const LIMIT_REACHED: &str = "The vehicle limit is reached";

pub const MODELS: [Model; 43] = [
    model("Apex Motors", "Regent", 42, 1, false, 1990),
    model("Apex Motors", "Striker", 0, 0, false, 1992),
    model("Apex Motors", "Vanguard", 1, 1, false, 1992),
    model("Ardena", "Ignis", 19, 3, false, 2010),
    model("Ardena", "Ventus", 29, 3, false, 1980),
    model("Ardena", "Vesper", 40, 3, false, 2010),
    model("Aurora", "Highrunner", 31, 3, false, 1981),
    model("Aurora", "Outrider", 23, 2, true, 2000),
    model("Aurora", "Starfire", 45, 3, true, 2010),
    model("Cargo Wise", "P2", 18, 7, true, 1989),
    model("Cargo Wise", "P3", 11, 7, true, 2010),
    model("Cargo Wise", "P4", 12, 7, true, 2010),
    model("Cavallaro", "280G", 14, 3, false, 1990),
    model("Cavallaro", "350S", 39, 3, false, 1980),
    model("Harmonia Vehicles", "Allegretto", 8, 6, false, 2010),
    model("Harmonia Vehicles", "Andante", 6, 1, false, 2005),
    model("Harmonia Vehicles", "Largo", 7, 1, false, 2010),
    model("NGD", "Nova", 33, 0, false, 2010),
    model("NGD", "Pulse", 9, 0, false, 2002),
    model("Off Rider", "Boulder", 4, 2, true, 1995),
    model("Off Rider", "Canyon", 5, 5, true, 1995),
    model("Off Rider", "Highland", 34, 2, false, 2010),
    model("Off Rider", "Plateau", 44, 5, true, 2010),
    model("Off Rider", "Ridge", 20, 5, true, 1986),
    model("Off Rider", "Summit", 32, 5, true, 2010),
    model("Off Rider", "Trail", 26, 2, true, 1986),
    model("Phantom", "Cortega", 16, 4, false, 1979),
    model("Phantom", "Gale", 15, 4, false, 1990),
    model("Phantom", "Ravager", 38, 4, false, 2000),
    model("Phantom", "Regal", 43, 3, false, 1989),
    model("Phantom", "Tempest", 37, 4, false, 1980),
    model("Phantom", "Thunder", 3, 4, false, 2000),
    model("Phantom", "ThunderX", 21, 4, false, 2010),
    model("Phantom", "Voyager", 17, 6, false, 1991),
    model("UMX", "600C", 2, 3, false, 1989),
    model("UMX", "700R", 25, 3, false, 2005),
    model("UMX", "800C", 24, 3, false, 2010),
    model("Zen Motors", "Ascend", 28, 1, false, 2010),
    model("Zen Motors", "AscendL", 30, 6, false, 2010),
    model("Zen Motors", "Elevate", 41, 1, false, 2010),
    model("Zen Motors", "Horizon", 36, 2, true, 2010),
    model("Zen Motors", "Journey", 10, 2, true, 2006),
    model("Zen Motors", "Rapid", 35, 1, false, 2010),
];

/// All brands in the order of `MODELS`.
pub fn brands() -> Vec<&'static str> {
    let mut brands: Vec<&str> = MODELS.iter().map(|model| model.brand).collect();
    brands.dedup();
    brands
}

/// The positions in `MODELS` of all models of a brand, without a brand of all models.
pub fn models_of(brand: Option<&str>) -> Vec<usize> {
    (0..MODELS.len())
        .filter(|&model| brand.is_none_or(|brand| MODELS[model].brand == brand))
        .collect()
}

/// A random model of a brand, without a brand one of all models.
pub fn random_model(brand: Option<&str>) -> usize {
    let models = models_of(brand);
    models[random_index(models.len())]
}

const NOT_CREATED: &str = "The game did not create the vehicle";

/// Creates a vehicle the way the game does for a purchase and gives it the values of a new one.
/// Without a color, it gets a random one. Returns the ID of the new vehicle.
pub fn spawn(model: usize, color: Option<usize>, place: Place) -> Result<String> {
    try_spawn(model, color, place).inspect_err(|error| log!("  spawn: {error}"))
}

fn try_spawn(model: usize, color: Option<usize>, place: Place) -> Result<String> {
    let color = color.unwrap_or_else(|| random_color(None));
    let world = World::find()?;
    let model = MODELS
        .get(model)
        .filter(|_| color < COLOR_CHOICES)
        .ok_or("Choose a model and a color")?;
    let pawn = world
        .player()
        .filter(|_| world.system.is_some())
        .ok_or("Player not found")?;
    if world.is_vehicle_limit_reached() {
        return Err(LIMIT_REACHED.into());
    }
    let create = Call::new(world.game_mode, "CreateVehicleInfo")
        .arg("ModelName", model.id)
        .arg("ForceUndamagedCondition", true)
        .prepare()?;
    for function in ["CreateVehicleBase", "DestroyVehicle"] {
        Call::new(world.game_mode, function).prepare()?;
    }
    // Look for the place first, so that nothing has to be undone.
    let spot = if place == Place::POSITION {
        find_near_player(&world, pawn, None, model.heavy)?
    } else {
        find_space(&world, place, None, model.heavy)?
    };

    let info = create
        .run()
        .out::<Obj>("VehicleInfoObject")
        .ok()
        .filter(|info| info.is_alive());
    let (info, id) = info
        .map(|info| (info, car_id(info)))
        .filter(|(_, id)| !id.is_empty())
        .ok_or(NOT_CREATED)?;
    if let Err(error) = build(&world, info, model, color, spot) {
        // The other error matters more.
        let _ = Call::new(world.game_mode, "DestroyVehicle")
            .text("CarID", &id)
            .arg("TemporaryDestroy", false)
            .arg("SkipGenericEventRemoval", true)
            .run();
        return Err(error);
    }
    mark_wet(&id);
    let at = spot.position;
    log!(
        "  spawned {} {} (model {}, color {color}) at {:.0} {:.0} {:.0}, id {id}",
        model.brand,
        model.name,
        model.id,
        at.x,
        at.y,
        at.z
    );
    Ok(id)
}

/// Puts a vehicle on the map, with the same values as one from the authorized dealer, but as an
/// ordinary one that can be negotiated.
fn build(world: &World, info: Obj, model: &Model, color: usize, spot: Spot) -> Result<()> {
    if model_of(info) != Some(model.id) {
        return Err("The game created another model".into());
    }
    info.set("ProductionYear", model.year);
    let values = [
        ("InitMileage", 0.0),
        ("CurrentMileage", 0.0),
        ("OdometerMileageOrigin", 0.0),
        ("OdometerMileageLimit", 0.0),
        ("BuyingPlayerPrice", 0.0),
        ("InitialDirtValue", 1.0),
        ("CurrentDirtValue", 1.0),
        ("InitialRustValue", 1.0),
        ("CurrentRustValue", 1.0),
        ("CurPolishValue", 0.5),
        ("CurWashValue", 0.5),
    ];
    for (name, value) in values {
        info.set(name, value);
    }
    info.set("CarplateCleaned", true);
    // The game paints the vehicle with it.
    ColorFields::new(info)
        .ok_or("The color cannot be read")?
        .set(color);

    Call::new(world.game_mode, "CreateVehicleBase")
        .arg("VehicleInfoObject", info)
        .arg("Location", spot.position)
        .arg(
            "Rotation",
            FRotator {
                yaw: spot.yaw,
                ..FRotator::default()
            },
        )
        .arg("CreateWashable", true)
        .arg("SetupWashableMasks", true)
        .run()?;
    let vehicle = info.get_obj("Vehicle").ok_or(NOT_CREATED)?;
    Call::new(vehicle, "SetPlayerOwned")
        .arg("PlayerOwned", true)
        .run()?;
    Ok(())
}

/// Once the game has set up the paint of the new vehicle: restores the bodywork, polishes it,
/// fills the tank and repairs whatever is left.
pub fn finish_spawn(id: &str) -> Result<Repair> {
    let (_, info, lock) = find_target(id)?;
    if lock != Lock::Free {
        return Ok(Repair::Locked(lock));
    }
    if !info.garage {
        // Always: the game measures the bodywork later and gets slightly less than 100 %.
        call_logged(restore_body(info.obj));
        mark_wet(id);
        call_logged(polish(info.obj));
    }
    improve(
        id,
        &Options {
            mileage: Some(0),
            ..Options::default()
        },
    )
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn random_models_are_of_the_brand() {
        for brand in brands() {
            let models = models_of(Some(brand));
            assert!(!models.is_empty());
            for _ in 0..50 {
                let model = random_model(Some(brand));
                assert!(models.contains(&model));
                assert_eq!(MODELS[model].brand, brand);
            }
        }
    }

    #[test]
    fn without_a_brand_all_models_are_possible() {
        assert_eq!(models_of(None).len(), MODELS.len());
        let first = random_model(None);
        assert!((0..1000).any(|_| MODELS[random_model(None)].brand != MODELS[first].brand));
    }
}
