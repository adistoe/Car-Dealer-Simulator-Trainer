//! Adds trophies to the shelf, the way the car crusher makes them.

use std::collections::BTreeSet;

use super::spawn::{MODELS, Model};
use super::tracker::{self, Manager};
use super::trucks::Instance;
use super::types::World;
use super::vehicles::{color_of, items_in, model_of, preset};
use super::world::find_class;
use crate::log;
use crate::ue::{Call, Error, FName, Mem, Obj, Result, objects};

/// In the order of `E_TrophyType`.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum TrophyKind {
    Common,
    Silver,
    Gold,
    Diamond,
    Rust,
}

impl TrophyKind {
    pub const ALL: [Self; 5] = [
        Self::Common,
        Self::Silver,
        Self::Gold,
        Self::Diamond,
        Self::Rust,
    ];

    pub fn text(self) -> &'static str {
        match self {
            Self::Common => "Common trophy",
            Self::Silver => "Silver trophy",
            Self::Gold => "Gold trophy",
            Self::Diamond => "Diamond trophy",
            Self::Rust => "Rust trophy",
        }
    }
}

/// The vehicle of a trophy.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Trophy {
    /// Number in `E_CarBrand`
    brand: u8,
    /// Number in `E_CarModel`
    model: u8,
    year: i32,
    color: u8,
    kind: TrophyKind,
}

/// The number of a brand in `E_CarBrand`.
fn brand_id(brand: &str) -> Option<u8> {
    Some(match brand {
        "Apex Motors" => 0,
        "UMX" => 1,
        "Off Rider" => 2,
        "Phantom" => 3,
        "Harmonia Vehicles" => 4,
        "NGD" => 5,
        "Zen Motors" => 6,
        "Cargo Wise" => 7,
        "Cavallaro" => 9,
        "Ardena" => 10,
        "Aurora" => 11,
        _ => return None,
    })
}

impl Trophy {
    /// For any model, without a vehicle.
    pub fn of_model(model: &Model, color: usize, kind: TrophyKind) -> Option<Self> {
        Some(Self {
            brand: brand_id(model.brand)?,
            model: model.id,
            year: model.year,
            color: color as u8,
            kind,
        })
    }

    /// For a vehicle of the save.
    pub fn of_vehicle(info: Obj, kind: TrophyKind) -> Option<Self> {
        Some(Self {
            brand: preset(info, "Brand")?,
            model: model_of(info)?,
            year: info.get("ProductionYear")?,
            color: color_of(info)? as u8,
            kind,
        })
    }
}

/// The first part of the shelf with a free place.
pub fn free_shelf() -> Result<Obj> {
    tracker::ensure();
    let shelf = tracker::manager(Manager::TrophyShelf)
        .ok_or("The trophy shelf is not loaded right now. Go closer to it.")?;
    let mut most = 0;
    for name in [
        "BC_TrophyShelfContainer",
        "BC_TrophyShelfContainer_Additional",
    ] {
        let Some(container) = shelf.get_obj(name).filter(|c| c.is_alive()) else {
            continue;
        };
        let capacity: i32 = Call::new(container, "GetCapacity").run()?.out("Capacity")?;
        most = most.max(capacity);
        if items_in(container).count() < usize::try_from(capacity).unwrap_or(0) {
            return Ok(container);
        }
    }
    Err(if most > 0 {
        "The trophy shelf is full"
    } else {
        "You have no trophy shelf yet. It comes with an upgrade in the game."
    }
    .into())
}

fn structure(name: &str) -> Option<Obj> {
    objects(0)
        .filter_map(|(_, object)| object)
        .find(|object| object.name().is(name) && object.is_a("UserDefinedStruct"))
}

/// Puts a trophy on the shelf and counts it.
pub fn add_to_shelf(collection: &Collection, container: Obj, trophy: Trophy) -> Result<()> {
    const NOT_ADDED: &str = "The game did not add the trophy";
    let class = find_class("BP_ProductData_Trophy_C").ok_or(NOT_ADDED)?;
    let layout = collection.layout.ok_or(NOT_ADDED)?;
    // Large enough for all members
    let mut buffer = [0_u64; 8];
    let data = Mem::of(&mut buffer);
    let bytes = [
        ("Brand", trophy.brand),
        ("Model", trophy.model),
        ("PaintColor", trophy.color),
        ("TrophyType", trophy.kind as u8),
    ];
    let place = |name: &str, size: usize| {
        layout
            .find_prop_prefix(name)
            .filter(|p| p.size() == size && p.offset() + size <= 64)
            .map(|p| p.at(data))
            .ok_or(NOT_ADDED)
    };
    for (name, value) in bytes {
        place(name, 1)?.write(0, value);
    }
    place("ProductionYear", 4)?.write(0, trophy.year);

    let before: BTreeSet<Obj> = items_in(container).collect();
    Call::new(container, "AddItemByClass")
        .arg("ItemClass", class)
        .arg("ForceAdd", false)
        .run()?;
    let item = items_in(container)
        .find(|item| !before.contains(item))
        .ok_or(NOT_ADDED)?;
    let described = Call::new(item, "SetCustomData")
        .arg(
            "CustomData",
            Instance {
                structure: Some(layout),
                data: Some(data),
            },
        )
        .run();
    if let Err(error) = described {
        let _ = Call::new(container, "RemoveItem").arg("Item", item).run();
        return Err(error);
    }
    if let Err(error) = collection.count(trophy) {
        log!("  trophy not counted: {error}");
        return Err("The trophy is on the shelf, but the game did not count it".into());
    }
    log!("  trophy added: {trophy:?}");
    Ok(())
}

/// The statistics, which the collection of the game uses, and the layout of a trophy. Finding them
/// is slow, so several trophies share them.
pub struct Collection {
    game_mode: Obj,
    layout: Option<Obj>,
    library: Option<Obj>,
    statistics: Option<Obj>,
}

impl Collection {
    pub fn new(world: &World) -> Self {
        Self {
            game_mode: world.game_mode,
            layout: structure("S_Trophy_CustomData"),
            library: objects(0)
                .filter_map(|(_, object)| object)
                .find(|object| object.name().is("Default__BLF_Utils_C")),
            statistics: world.game_mode.get_obj("BPC_PlayerStatistics"),
        }
    }

    fn of_loaded_save() -> Result<Self> {
        let world = World::find()?;
        if !world.is_loaded() {
            return Err(super::world::NO_SAVE_LOADED.into());
        }
        Ok(Self::new(&world))
    }

    fn index(&self, trophy: Trophy) -> Result<FName> {
        Call::new(self.library, "CreateStatisticIndex")
            .arg("Brand", trophy.brand)
            .arg("Model", trophy.model)
            .text("Prefix", &format!("Trophy{}", trophy.kind as u8))
            .arg("__WorldContext", self.game_mode)
            .run()?
            .out("StatIndex")
    }

    fn read(&self, index: FName) -> Result<i32> {
        Call::new(self.statistics, "GetStatisticIntegerValue")
            .arg("Index", index)
            .run()?
            .out("IntegerValue")
    }

    fn count(&self, trophy: Trophy) -> Result<()> {
        let index = self.index(trophy)?;
        let now = self.read(index)?;
        Call::new(self.statistics, "SetStatisticIntegerValue")
            .arg("Index", index)
            .arg("IntegerValue", now + 1)
            .run()?;
        if self.read(index)? != now + 1 {
            return Err("value unchanged".into());
        }
        Ok(())
    }

    fn is_missing(&self, trophy: Trophy) -> Result<bool> {
        Ok(self.read(self.index(trophy)?)? <= 0)
    }
}

pub fn add_trophy(trophy: Trophy) -> Result<()> {
    add_to_shelf(&Collection::of_loaded_save()?, free_shelf()?, trophy)
}

/// What came of adding all missing trophies.
pub struct Added {
    pub missing: usize,
    pub added: usize,
    /// Why it stopped early
    pub error: Option<Error>,
}

/// Adds a trophy of each model that the collection does not have in this kind.
pub fn add_missing_trophies(color: usize, kind: TrophyKind) -> Result<Added> {
    let collection = Collection::of_loaded_save()?;
    let mut missing = Vec::new();
    for model in &MODELS {
        let trophy = Trophy::of_model(model, color, kind).ok_or("Choose a model and a color")?;
        if collection.is_missing(trophy)? {
            missing.push(trophy);
        }
    }
    log!("Missing trophies ({kind:?}): {}", missing.len());
    let mut result = Added {
        missing: missing.len(),
        added: 0,
        error: None,
    };
    for trophy in missing {
        let added = free_shelf().and_then(|shelf| add_to_shelf(&collection, shelf, trophy));
        if let Err(error) = added {
            log!("  stopped: {error}");
            result.error = Some(error);
            break;
        }
        result.added += 1;
    }
    Ok(result)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_model_has_a_brand() {
        for model in &MODELS {
            assert!(
                Trophy::of_model(model, 0, TrophyKind::Gold).is_some(),
                "{}",
                model.brand
            );
        }
    }
}
