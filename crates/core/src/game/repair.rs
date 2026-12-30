//! Restores vehicles to 100 %, through the game's own functions wherever one exists.

use std::collections::BTreeMap;
use std::env;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::OnceLock;
use std::time::{Duration, Instant};

use super::png;
use super::types::{Info, Lock, Options, PartsMode, World};
use super::vehicles::{
    Part, PartLayout, find_info, find_target, is_service_vehicle, preset_bool, read_parts,
    stock_part, tank_capacity, vehicle_value,
};
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, Error, FString, MapView, Obj, Result};

const MASK_SIZE: u32 = 2048;
/// So that rounding errors do not count as damage
const FULL: f64 = 1.0 - 1e-9;

/// The paint of a vehicle is stored as an image when it goes into the garage. After driving out or
/// washing, the game needs some time until that image is right.
static WET: Shared<BTreeMap<String, Instant>> = Shared::new(BTreeMap::new());

pub fn mark_wet(id: &str) {
    WET.lock().insert(id.to_owned(), Instant::now());
}

pub fn is_paint_settled(id: &str) -> bool {
    WET.lock()
        .get(id)
        .is_none_or(|since| since.elapsed() > Duration::from_secs(12))
}

/// What a repair has done.
#[derive(Clone, Debug, PartialEq)]
pub enum Repair {
    Locked(Lock),
    Finished(Repaired),
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Repaired {
    pub changed: bool,
    /// The game does not allow repairs for this model
    pub no_parts: bool,
    /// Garage vehicle: the paint follows once it is on the map
    pub wash_later: bool,
    /// The vehicle value
    pub before: f64,
    pub after: f64,
    /// The first thing that did not work
    pub error: Option<Error>,
}

/// The dirt of a parked garage vehicle only exists as image files. Replaces one with the mask that
/// the game itself stores for a clean vehicle.
fn write_mask(path: &Path, mask: &'static OnceLock<Vec<u8>>, alpha: u8) -> bool {
    let image = mask.get_or_init(|| png::uniform(MASK_SIZE, [0, 0, 0, alpha]));
    let mut temporary = path.as_os_str().to_owned();
    temporary.push(".tmp");
    fs::write(&temporary, image)
        .and_then(|()| fs::rename(&temporary, path))
        .is_ok()
}

fn clean_garage_masks(world: &World, id: &str, wash: bool, body: bool) -> bool {
    /// Dirt and polish: everything zero
    static WASHED: OnceLock<Vec<u8>> = OnceLock::new();
    /// Rust: only alpha set
    static SMOOTH: OnceLock<Vec<u8>> = OnceLock::new();

    let path = Call::new(world.garage, "GetFilepathForMaskSave")
        .text("CarID", id)
        .run()
        .and_then(|mut r| r.out::<FString>("Path"))
        .inspect_err(|error| log!("  ERROR {error}"));
    let Ok(path) = path.map(|path| path.text()) else {
        return false;
    };
    // It may be relative to the program folder of the game.
    let program = env::current_exe().unwrap_or_default().with_file_name(&path);
    let name = path.rsplit(['/', '\\']).next().unwrap_or(&path);
    let saved = PathBuf::from(env::var_os("LOCALAPPDATA").unwrap_or_default())
        .join(r"CarDealerSimulator\Saved\WashableMasks")
        .join(name);
    for start in [PathBuf::from(&path), program, saved] {
        let mask = |number: &str| {
            let mut file = start.clone().into_os_string();
            file.push(number);
            PathBuf::from(file)
        };
        if !mask("1.png").exists() {
            continue;
        }
        let ok = (!wash || write_mask(&mask("1.png"), &WASHED, 0))
            && (!body || write_mask(&mask("2.png"), &SMOOTH, 255));
        let result = if ok { "cleaned" } else { "NOT writable" };
        log!("  garage masks {result}: {}", start.display());
        return ok;
    }
    log!("  garage masks not found: {path}");
    false
}

/// Finds the number behind "fuel" at the top level of a JSON text: its start and length.
fn find_fuel(text: &[u16]) -> Option<(usize, usize)> {
    let is = |i: usize, c: u8| text.get(i) == Some(&u16::from(c));
    let mut depth = 0;
    let mut i = 0;
    while i < text.len() {
        if is(i, b'{') || is(i, b'[') {
            depth += 1;
        } else if is(i, b'}') || is(i, b']') {
            depth -= 1;
        } else if is(i, b'"') {
            let mut end = i + 1;
            while end < text.len() && !is(end, b'"') {
                end += if is(end, b'\\') { 2 } else { 1 };
            }
            let key = text
                .get(i + 1..end)
                .map(String::from_utf16_lossy)
                .unwrap_or_default();
            if depth == 1 && key.eq_ignore_ascii_case("fuel") && is(end + 1, b':') {
                let start = end + 2;
                let len = text[start..]
                    .iter()
                    .take_while(|&&c| {
                        u8::try_from(c).is_ok_and(|c| b"0123456789.+-eE".contains(&c))
                    })
                    .count();
                return (len > 0).then_some((start, len));
            }
            i = end;
        }
        i += 1;
    }
    None
}

/// The fuel level of a garage vehicle is a number in its stored JSON text. It is overwritten in
/// place, padded with spaces, so the size of the text does not change.
fn set_garage_fuel(info: Obj, fuel: f64) -> bool {
    let Some(json) = info.get::<FString>("GarageVehicleJsonData") else {
        return false;
    };
    let text: Vec<u16> = json
        .0
        .values()
        .take(json.0.len().saturating_sub(1))
        .collect();
    let Some(((start, len), data)) = find_fuel(&text).zip(json.0.data) else {
        return false;
    };
    let mut number = (fuel as i32).to_string();
    if number.len() > len {
        number = "9".repeat(len);
    }
    for (i, digit) in format!("{number:len$}").bytes().enumerate() {
        data.write(2 * (start + i), u16::from(digit));
    }
    info.set("GarageEntryFuel", fuel);
    true
}

/// Sets the fuel level of a vehicle on the map or in the garage.
pub fn set_fuel(info: &Info, fuel: f64) -> Result<()> {
    let Some(vehicle) = info.vehicle() else {
        return if set_garage_fuel(info.obj, fuel) {
            Ok(())
        } else {
            Err("The fuel level cannot be read".into())
        };
    };
    Call::new(vehicle, "SetFuel")
        .arg("Fuel", fuel)
        .arg("Index", 0_i32)
        .run()?;
    Ok(())
}

/// Puts on new or old license plates. Returns false if the vehicle already has such plates.
pub fn set_plates(info: &Info, is_new: bool) -> Result<bool> {
    let obj = info.obj;
    if obj.get("CarplateCleaned") != Some(!is_new) {
        return Ok(false);
    }
    obj.set("CarplateCleaned", is_new);
    if !info.garage {
        Call::new(info.vehicle(), "SetCarPlates").run()?;
        Call::new(obj.get::<Obj>("WashableVehicle"), "SetCarPlates").run()?;
    }
    Ok(true)
}

/// Restores a vehicle.
pub fn improve(id: &str, options: &Options) -> Result<Repair> {
    let (world, info, lock) = find_target(id)?;
    // Checked right before every change
    if lock != Lock::Free {
        log!("  skipped: {}", lock.text());
        return Ok(Repair::Locked(lock));
    }
    if options.parts.needs_dlc() && !world.has_tuning_dlc() {
        return Err("Sport and race parts need the tuning DLC".into());
    }
    let mut work = Work {
        id,
        vehicle: info.vehicle(),
        world,
        info,
        options,
        result: Repaired {
            before: vehicle_value(info.obj),
            ..Repaired::default()
        },
    };
    if options.repair || options.parts != PartsMode::Keep {
        work.repair_parts();
    }
    if options.plates {
        work.clean_plates();
    }
    work.clean_body();
    if let Some(mileage) = options.mileage.map(f64::from)
        && info
            .obj
            .get::<f64>("CurrentMileage")
            .is_some_and(|km| km != mileage)
    {
        work.result.changed |= info.obj.set("CurrentMileage", mileage);
    }
    if options.fuel {
        work.fill_tank();
    }

    let mut result = work.result;
    result.after = vehicle_value(info.obj);
    let kind = match &result {
        Repaired { error: Some(_), .. } => "partial",
        Repaired { changed: true, .. } => "done",
        _ => "unchanged",
    };
    let later = if result.wash_later {
        ", paint follows after leaving the garage"
    } else {
        ""
    };
    log!(
        "  {kind}, value {:.0} -> {:.0}{later}",
        result.before,
        result.after
    );
    Ok(Repair::Finished(result))
}

struct Work<'a> {
    id: &'a str,
    world: World,
    info: Info,
    vehicle: Option<Obj>,
    options: &'a Options,
    result: Repaired,
}

impl Work<'_> {
    fn fail(&mut self, error: Error) {
        log!("  ERROR {error}");
        self.result.error.get_or_insert(error);
    }

    fn run(&mut self, call: Call) -> bool {
        match call.run() {
            Ok(_) => {
                self.result.changed = true;
                true
            }
            Err(error) => {
                self.fail(error);
                false
            }
        }
    }

    fn repair_parts(&mut self) {
        if !preset_bool(self.info.obj, "CanBeRepaired") {
            self.result.no_parts = true;
            log!("  parts: the game does not allow repairs for this model");
            return;
        }
        let parts = match read_parts(self.info.obj) {
            Ok(parts) => parts,
            Err(error) => return self.fail(error),
        };
        for part in &parts {
            if !self.repair_part(part) {
                break;
            }
        }
        if self.options.repair {
            self.repair_rest();
        }
    }

    /// Returns false if the game lacks a function, so the other parts will not work either.
    fn repair_part(&mut self, part: &Part) -> bool {
        let info = self.info.obj;
        let stock = stock_part(&part.slot);
        let is_windshield = part.slot.eq_ignore_ascii_case("Windshield");
        if !self.options.repair && stock.is_none() {
            return true; // windshield and small parts only when repairing
        }
        if let Some(stock) = stock.or(is_windshield.then_some("Windshield")) {
            let wanted = match self.options.parts {
                mode if is_windshield || mode == PartsMode::Keep => {
                    let known = [&part.id, &part.initial]
                        .into_iter()
                        .find(|id| *id != "None");
                    known.map_or(stock, String::as_str).to_owned()
                }
                PartsMode::Sport => format!("{stock}Sport"),
                PartsMode::Race => format!("{stock}Race"),
                PartsMode::Keep | PartsMode::Stock => stock.to_owned(),
            };
            let Some(name) = self.world.make_name(&wanted) else {
                self.fail(format!("Unknown part: {wanted}").into());
                return true;
            };
            // `ServiceInstallation` books the replacement into the vehicle value, exactly like a
            // repair in the game.
            let is_replaced =
                !part.installed || part.durability < FULL || !part.id.eq_ignore_ascii_case(&wanted);
            let install = Call::new(info, "InstallPartInSlot")
                .arg("PartName", part.slot_name)
                .arg("PartId", name)
                .arg("Installed", true)
                .arg("Durability", 1.0)
                .arg("ServiceInstallation", is_replaced)
                .arg("AssignInitialPartID", false);
            if !self.run(install) {
                return false;
            }
        }
        self.run(
            Call::new(info, "SetPartDurability")
                .arg("PartName", part.slot_name)
                .arg("Durability", 1.0)
                .arg("Installed", true),
        )
    }

    /// Fuses, tires, exhaust, fluids and warnings.
    fn repair_rest(&mut self) {
        let info = self.info.obj;
        self.run(Call::new(info, "SetupFuses").arg("AllowBrokenFuses", false));
        self.run(Call::new(info, "SetupTirePressure").arg("AllowLowTirePressure", false));
        self.run(Call::new(info, "ClearExhaustHoles"));
        let Some(vehicle) = self.vehicle else {
            // There is no vehicle component here: refill the stored fluid levels.
            let fluids = info
                .prop("FluidsVehicleData")
                .and_then(|p| MapView::new(p, *info));
            if let Some(fluids) = fluids
                && let Some(layout) = PartLayout::new(fluids.value)
            {
                for (_, fluid) in &fluids.items {
                    layout.durability.at(*fluid).write(0, 1.0_f64);
                }
            }
            return;
        };
        if let Some(component) = vehicle.get_obj("BP_CarPartAndVehicleComponent") {
            for fluid in 0..3_u8 {
                self.run(
                    Call::new(component, "SetFluidDurability")
                        .arg("FluidType", fluid)
                        .arg("NewDurability", 1.0_f32),
                );
            }
        }
        let has_issue = |function| {
            Call::new(vehicle, function)
                .run()
                .and_then(|mut r| r.out("ReturnValue"))
                .unwrap_or(false)
        };
        if has_issue("IsEngineIssue") {
            self.run(
                Call::new(vehicle, "SetEngineIssue")
                    .arg("bNewState", false)
                    .arg("bForceUpdate", true),
            );
        }
        if has_issue("HasRadiatorIssue") {
            self.run(Call::new(vehicle, "SetRadiatorIssue").arg("NewIssue", false));
        }
    }

    /// Like the plate kit in the game, but without using one up.
    fn clean_plates(&mut self) {
        if is_service_vehicle(self.id, self.vehicle) {
            return;
        }
        match set_plates(&self.info, true) {
            Ok(is_changed) => self.result.changed |= is_changed,
            Err(error) => {
                self.result.changed = true;
                self.fail(error);
            }
        }
    }

    /// Bodywork first, then wash and polish.
    fn clean_body(&mut self) {
        let info = self.info.obj;
        let is_low = |name| info.get::<f64>(name).is_some_and(|value| value < FULL);
        let rusty = self.options.body && is_low("CurrentRustValue");
        let dirty = self.options.wash && is_low("CurrentDirtValue");
        if !rusty && !dirty {
            return;
        }
        if !self.info.garage {
            mark_wet(self.id);
            if rusty {
                self.run(restore_body(info));
            }
            if dirty {
                self.run(polish(info));
            }
            return;
        }
        if !clean_garage_masks(&self.world, self.id, dirty, rusty) {
            self.result.wash_later = true;
            return;
        }
        // The same values that the game sets for a new vehicle
        self.result.changed = true;
        if dirty {
            info.set("CurrentDirtValue", 1.0);
            info.set("CurWashValue", 0.5);
            info.set("CurPolishValue", 0.5);
        }
        if rusty {
            info.set("CurrentRustValue", 1.0);
        }
    }

    fn fill_tank(&mut self) {
        let info = self.info.obj;
        let capacity = tank_capacity(info);
        let is_low = |fuel: Option<f64>| fuel.is_some_and(|fuel| fuel < capacity - 0.5);
        if capacity <= 0.0 {
            return;
        }
        let Some(vehicle) = self.vehicle else {
            if is_low(info.get("GarageEntryFuel")) {
                if set_garage_fuel(info, capacity) {
                    self.result.changed = true;
                } else {
                    log!("  garage fuel level not found");
                }
            }
            return;
        };
        if is_low(vehicle.get("Fuel")) {
            match set_fuel(&self.info, capacity) {
                Ok(()) => self.result.changed = true,
                Err(error) => self.fail(error),
            }
        }
    }
}

/// Restores the bodywork of a vehicle on the map.
pub fn restore_body(info: Obj) -> Call {
    Call::new(info, "SetRustValue").arg("RustValue", 1.0)
}

/// Washes and polishes a vehicle on the map.
pub fn polish(info: Obj) -> Call {
    Call::new(info, "SetDirtValue")
        .arg("DirtValue", 1.0)
        .arg("WaxAndPolish", true)
}

/// The game compares the rating between two such calls and shows its own notification if it went
/// up.
pub fn check_score(id: &str, start: bool) {
    let info = World::find().ok().and_then(|world| find_info(&world, id));
    if let Some(info) = info.filter(|info| !info.garage && info.lock() == Lock::Free) {
        let function = if start {
            "StartVehicleScoreCheck"
        } else {
            "EndVehicleScoreCheck"
        };
        // Without it only the notification is missing.
        let _ = Call::new(info.obj, function).run();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn fuel(json: &str) -> Option<String> {
        let text: Vec<u16> = json.encode_utf16().collect();
        find_fuel(&text).map(|(start, len)| String::from_utf16_lossy(&text[start..start + len]))
    }

    #[test]
    fn fuel_at_the_top_level() {
        assert_eq!(
            fuel(r#"{"a":[1],"Fuel":12.5,"b":2}"#).as_deref(),
            Some("12.5")
        );
        assert_eq!(fuel(r#"{"a":{"fuel":1},"fuel":7}"#).as_deref(), Some("7"));
    }

    #[test]
    fn fuel_only_as_a_key() {
        assert_eq!(fuel(r#"{"a":"\"fuel\":3"}"#), None);
        assert_eq!(fuel(r#"{"fuel":"x"}"#), None);
        assert_eq!(fuel(r#"{"fuel"#), None);
    }
}
