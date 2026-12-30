//! The opposite of a repair: makes vehicles dirty, rusty or worn, as some pawn shop requests want.

use super::repair::{mark_wet, set_fuel, set_plates};
use super::types::{Info, Lock, Outcome, World};
use super::vehicles::{
    PartLayout, find_target, is_service_vehicle, preset_bool, read_parts, tank_capacity,
};
use crate::log;
use crate::ue::{Call, MapView, Obj, Result};

/// The game picks one of four dirt images by this value. This is the dirtiest one.
const DIRTY: f64 = 0.0;
/// The third of four rust images. With the last one, the bodywork would be at 0 %, which no longer
/// counts as "rusty".
const RUSTY: f64 = 0.33;
/// Damaged, but the vehicle still drives; the game stops it at 0
const WORN: f64 = 0.3;
/// What is left in the tank, so that the vehicle still gets to a pump
const FUEL_LEFT: f64 = 0.05;

/// What to undo on a vehicle.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Wear {
    Dirt,
    Rust,
    /// Completely rusty and dirty, like the wrecks in the game
    Wreck,
    Parts,
    Plates,
    Fuel,
}

impl Wear {
    pub const ALL: [Self; 6] = [
        Self::Dirt,
        Self::Rust,
        Self::Wreck,
        Self::Parts,
        Self::Plates,
        Self::Fuel,
    ];

    /// The English text for the menu.
    pub fn text(self) -> &'static str {
        match self {
            Self::Dirt => "Make dirty",
            Self::Rust => "Make rusty",
            Self::Wreck => "Make completely rusty (wreck)",
            Self::Parts => "Damage parts, exhaust, fluids and tires",
            Self::Plates => "Put on old license plates",
            Self::Fuel => "Drain the tank to 5 %",
        }
    }

    /// Whether it changes the paint, which garage vehicles only have as image files.
    pub fn is_paint(self) -> bool {
        matches!(self, Self::Dirt | Self::Rust | Self::Wreck)
    }
}

/// Undoes one kind of care or repair.
pub fn wear_down(id: &str, wear: Wear) -> Result<Outcome> {
    let result = try_wear_down(id, wear);
    match &result {
        Ok(outcome) => log!("  {wear:?}: {outcome:?}"),
        Err(error) => log!("  {wear:?}: {error}"),
    }
    result
}

fn try_wear_down(id: &str, wear: Wear) -> Result<Outcome> {
    let (world, info, lock) = find_target(id)?;
    if lock != Lock::Free {
        return Ok(Outcome::Locked(lock));
    }
    if is_service_vehicle(id, info.vehicle()) && wear != Wear::Fuel {
        return Err("Not possible for the tow vehicles".into());
    }
    let is_changed = match wear {
        Wear::Parts => damage_parts(&info)?,
        Wear::Plates => set_plates(&info, false)?,
        Wear::Fuel => drain(&info)?,
        Wear::Dirt | Wear::Rust | Wear::Wreck => {
            if info.garage {
                return Err("Not possible in the underground garage. Teleport it out first".into());
            }
            change_paint(&world, info.obj, wear)?;
            mark_wet(id);
            true
        }
    };
    Ok(if is_changed {
        Outcome::Done
    } else {
        Outcome::Unchanged
    })
}

/// The game measures the new condition by itself a moment later.
fn change_paint(world: &World, info: Obj, wear: Wear) -> Result<()> {
    let washable = info
        .get_obj("WashableVehicle")
        .ok_or("The paint cannot be read")?;
    // Without this, the game would not save the new paint.
    let index = washable
        .prop("WashableUniqueIndex")
        .ok_or("The paint cannot be read")?;
    let save = Call::new(world.game_mode, "SetMaskStatusAsDirty")
        .structure("WashableIndex", index.at(*washable), index.size())
        .prepare()?;
    match wear {
        Wear::Rust => Call::new(info, "SetRustValue").arg("RustValue", RUSTY),
        Wear::Wreck => Call::new(washable, "SetupMasksForWreck"),
        _ => Call::new(info, "SetDirtValue")
            .arg("DirtValue", DIRTY)
            .arg("WaxAndPolish", false),
    }
    .run()?;
    save.run();
    // "Completely rusty" asks for this too.
    if wear == Wear::Wreck && !info.set("WasWreck", true) {
        return Err("The game did not take over the change".into());
    }
    Ok(())
}

/// Damages everything that a repair restores, except for the windshield and the fuses. Whatever is
/// already worse stays as it is.
fn damage_parts(info: &Info) -> Result<bool> {
    let obj = info.obj;
    if !preset_bool(obj, "CanBeRepaired") {
        return Err("The game does not allow repairs for this model".into());
    }
    let mut is_changed = false;
    for part in read_parts(obj)? {
        let is_windshield = part.slot.eq_ignore_ascii_case("Windshield");
        if is_windshield || !part.installed || part.durability <= WORN {
            continue;
        }
        Call::new(obj, "SetPartDurability")
            .arg("PartName", part.slot_name)
            .arg("Durability", WORN)
            .arg("Installed", true)
            .run()?;
        is_changed = true;
    }
    is_changed |= drain_fluids(info)?;
    if is_changed {
        // The game decides by the condition of the parts how bad these get.
        Call::new(obj, "SetupExhaustHoles")
            .arg("AllowExhaustHoles", true)
            .run()?;
        Call::new(obj, "SetupTirePressure")
            .arg("AllowLowTirePressure", true)
            .run()?;
    }
    Ok(is_changed)
}

/// Lowers the oil, the coolant and the brake fluid.
fn drain_fluids(info: &Info) -> Result<bool> {
    let fluids = info
        .obj
        .prop("FluidsVehicleData")
        .and_then(|p| MapView::new(p, *info.obj))
        .ok_or("The fluids cannot be read")?;
    let layout = PartLayout::new(fluids.value).ok_or("The fluids cannot be read")?;
    let mut is_changed = false;
    for (_, fluid) in &fluids.items {
        let level = layout.durability.at(*fluid);
        if level.read::<f64>(0) > WORN {
            level.write(0, WORN);
            is_changed = true;
        }
    }
    let component = info
        .vehicle()
        .and_then(|vehicle| vehicle.get_obj("BP_CarPartAndVehicleComponent"));
    if let Some(component) = component.filter(|_| is_changed) {
        for fluid in 0..3_u8 {
            Call::new(component, "SetFluidDurability")
                .arg("FluidType", fluid)
                .arg("NewDurability", WORN as f32)
                .run()?;
        }
    }
    Ok(is_changed)
}

fn drain(info: &Info) -> Result<bool> {
    let wanted = tank_capacity(info.obj) * FUEL_LEFT;
    let fuel: Option<f64> = match info.vehicle() {
        Some(vehicle) => vehicle.get("Fuel"),
        None => info.obj.get("GarageEntryFuel"),
    };
    let fuel = fuel
        .filter(|_| wanted > 0.0)
        .ok_or("The fuel level cannot be read")?;
    if fuel <= wanted {
        return Ok(false);
    }
    set_fuel(info, wanted)?;
    Ok(true)
}
