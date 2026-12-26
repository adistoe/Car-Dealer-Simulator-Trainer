//! Finds the central game objects and reads basic data from them.

use std::collections::{BTreeMap, HashMap};

use super::types::World;
use crate::log;
use crate::sync::Shared;
use crate::ue::{
    self, Call, Error, FName, FRotator, FText, FVector, MapView, Obj, Result, Weak, objects,
};

pub const NO_SAVE_LOADED: &str = "No save loaded. Load your save first.";

/// The last result. It is reused as long as the objects are still alive.
#[derive(Clone, Copy, Default)]
struct Cache {
    game_mode: Weak,
    strings: Weak,
    garage: Weak,
    dlcs: Weak,
    texts: Weak,
    gameplay: Weak,
    system: Weak,
}

static CACHE: Shared<Option<Cache>> = Shared::new(None);
static LANGUAGES: Shared<Option<Weak>> = Shared::new(None);
static NAMES: Shared<BTreeMap<String, FName>> = Shared::new(BTreeMap::new());
static CLASSES: Shared<BTreeMap<String, Weak>> = Shared::new(BTreeMap::new());

impl Cache {
    fn world(self) -> Option<World> {
        Some(World {
            game_mode: self.game_mode.get()?,
            strings: self.strings.get()?,
            garage: self.garage.get(),
            dlcs: self.dlcs.get(),
            texts: self.texts.get(),
            gameplay: self.gameplay.get(),
            system: self.system.get(),
        })
    }
}

/// How many vehicles a game mode knows. Also finds out the layout of the fields at the first time.
fn vehicle_count(game_mode: Obj, class: Obj) -> Result<usize> {
    if !ue::is_calibrated() {
        class
            .find_prop("IsActiveUpdateVehicleConditionSettings")
            .filter(|&p| ue::calibrate(p))
            .ok_or("Unknown field layout (game update?)")?;
    }
    let vehicles = class
        .find_prop("VehicleInfoObjects")
        .and_then(|p| MapView::new(p, *game_mode))
        .ok_or("Vehicle list not readable (game update?)")?;
    Ok(vehicles.items.len())
}

impl World {
    /// Finds the objects of the loaded save.
    pub fn find() -> Result<Self> {
        if !ue::is_ready() {
            ue::init()?;
        }
        if let Some(world) = CACHE.get().and_then(Cache::world) {
            return Ok(world);
        }
        let mut cache = Cache::default();
        let mut is_game_mode = HashMap::new();
        let mut best: Option<(usize, Obj)> = None;
        for object in objects(0).filter_map(|(_, object)| object) {
            let Some(class) = object.class() else {
                continue;
            };
            if object.is_class_default() {
                let library = match object.name() {
                    n if n.is("Default__BFL_DLC_C") => &mut cache.dlcs,
                    n if n.is("Default__KismetStringLibrary") => &mut cache.strings,
                    n if n.is("Default__KismetTextLibrary") => &mut cache.texts,
                    n if n.is("Default__GameplayStatics") => &mut cache.gameplay,
                    n if n.is("Default__KismetSystemLibrary") => &mut cache.system,
                    n if n.is("Default__KismetInternationalizationLibrary") => {
                        LANGUAGES.set(Some(Weak::new(object)));
                        continue;
                    }
                    _ => continue,
                };
                *library = Weak::new(object);
                continue;
            }
            if !*is_game_mode
                .entry(class)
                .or_insert_with(|| object.is_a("BP_GameMode_C"))
            {
                continue;
            }
            let count = vehicle_count(object, class)?;
            if best.is_none_or(|(most, _)| count > most) {
                best = Some((count, object));
            }
        }
        let (_, game_mode) = best.ok_or(NO_SAVE_LOADED)?;
        cache.game_mode = Weak::new(game_mode);
        cache.garage = game_mode.get_obj("BPC_UndergroundGarageCarStorage").into();
        let world = cache.world().ok_or("KismetStringLibrary is missing")?;
        CACHE.set(Some(cache));
        Ok(world)
    }

    /// Whether the game has finished loading the save.
    pub fn is_loaded(&self) -> bool {
        self.game_mode.get("Loaded") == Some(true)
    }

    /// Turns a text into a name of the engine.
    pub fn make_name(&self, text: &str) -> Option<FName> {
        if let Some(&name) = NAMES.lock().get(text) {
            return Some(name);
        }
        let name: FName = Call::new(self.strings, "Conv_StringToName")
            .text("InString", text)
            .run()
            .and_then(|mut r| r.out("ReturnValue"))
            .ok()
            .filter(|name: &FName| name.text().eq_ignore_ascii_case(text))?;
        NAMES.lock().insert(text.to_owned(), name);
        Some(name)
    }

    /// Reads a localized text, `None` if it is empty.
    pub fn read_text(&self, text: FText) -> Option<String> {
        let string: ue::FString = Call::new(self.texts, "Conv_TextToString")
            .arg("InText", text)
            .run()
            .and_then(|mut r| r.out("ReturnValue"))
            .ok()?;
        Some(string.text()).filter(|text| !text.is_empty())
    }

    /// Asks the game whether a DLC is active.
    pub fn has_dlc(&self, kind: u8) -> bool {
        Call::new(self.dlcs, "IsDLCavailable_EDLCType")
            .arg("DLC", kind)
            .arg("__WorldContext", self.game_mode)
            .run()
            .and_then(|mut r| r.out("result"))
            .unwrap_or(false)
    }

    /// Sport and race parts belong to the tuning DLC.
    pub fn has_tuning_dlc(&self) -> bool {
        self.has_dlc(1)
    }

    /// The character or the vehicle that the player controls.
    pub fn player(&self) -> Option<Obj> {
        Call::new(self.gameplay, "GetPlayerPawn")
            .arg("WorldContextObject", self.game_mode)
            .arg("PlayerIndex", 0_i32)
            .run()
            .and_then(|mut r| r.out::<Obj>("ReturnValue"))
            .ok()
            .filter(|pawn| pawn.is_alive())
    }

    pub fn controller(&self) -> Option<Obj> {
        self.player()?.get_obj("Controller")
    }

    /// The windows of the game that are open, `None` if they cannot be read.
    pub fn open_widgets(&self) -> Option<Vec<Obj>> {
        open_widgets(self.controller()?)
    }

    /// Whether the game reached its limit for vehicles on the map; also if that is not readable.
    pub fn is_vehicle_limit_reached(&self) -> bool {
        Call::new(self.game_mode, "IsVehicleLimitReached")
            .run()
            .and_then(|mut r| r.out("Result"))
            .unwrap_or(true)
    }
}

fn open_widgets(controller: Obj) -> Option<Vec<Obj>> {
    let hud = controller.get_obj("MyHUD")?;
    hud.prop("LayeredWidgets")
        .map(|_| hud.living_objects("LayeredWidgets"))
}

/// Whether the player uses a menu, the tablet or the computer.
pub fn is_menu_open(controller: Obj) -> bool {
    controller
        .get_obj("MyHUD")
        .and_then(|hud| hud.get::<ue::FArray>("LayeredWidgets"))
        .is_none_or(|widgets| widgets.num > 0)
}

/// The language the game is running in, for example "de" or "en-US". Works without a save too.
pub fn game_language() -> Option<String> {
    let _ = World::find(); // finds the library even if no save is loaded
    let library = LANGUAGES.get()?.get()?;
    let language: ue::FString = Call::new(library, "GetCurrentLanguage")
        .run()
        .and_then(|mut r| r.out("ReturnValue"))
        .ok()?;
    Some(language.text())
}

/// Where an actor is.
pub fn location(actor: Obj) -> Option<FVector> {
    Call::new(actor, "K2_GetActorLocation")
        .run()
        .and_then(|mut r| r.out("ReturnValue"))
        .ok()
}

/// How an actor is turned.
pub fn rotation(actor: Obj) -> Option<FRotator> {
    Call::new(actor, "K2_GetActorRotation")
        .run()
        .and_then(|mut r| r.out("ReturnValue"))
        .ok()
}

/// Where a part of an actor is.
pub fn component_location(component: Obj) -> Result<FVector> {
    Call::new(component, "K2_GetComponentLocation")
        .run()?
        .out("ReturnValue")
}

/// Finds a class, also those of Blueprints.
pub fn find_class(name: &str) -> Option<Obj> {
    if let Some(class) = CLASSES.lock().get(name).and_then(|class| class.get()) {
        return Some(class);
    }
    let class = objects(0)
        .filter_map(|(_, object)| object)
        .find(|object| object.name().is(name) && object.is_a("Class"))?;
    CLASSES.lock().insert(name.to_owned(), Weak::new(class));
    Some(class)
}

/// Calls a function without parameters or results that matter, and logs if that did not work.
pub fn call_logged(call: Call) -> bool {
    call.run()
        .inspect_err(|error: &Error| log!("  {error}"))
        .is_ok()
}
