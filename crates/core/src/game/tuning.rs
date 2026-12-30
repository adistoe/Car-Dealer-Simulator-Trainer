//! Tuning of the "UP 2 YOU" DLC: adds parts to vehicles and removes all of them again.

use std::collections::HashMap;
use std::time::{Duration, Instant};

use super::paint::{random_color, random_index};
use super::parking::{Truck, check_movable};
use super::repair::{mark_wet, set_fuel};
use super::tracker;
use super::types::{Info, Lock, Outcome, World};
use super::vehicles::{
    COLOR_CHOICES, COLORS, ColorFields, FIRST_SPECIAL_COLOR, color_of, find_target,
    is_service_vehicle, preset,
};
use super::world::{call_logged, find_class, is_menu_open, location, rotation};
use crate::log;
use crate::sync::Shared;
use crate::ue::{
    Call, FArray, FName, FString, FTransform, MapView, Mem, Obj, Result, Weak, objects,
};

const COMPONENT: &str = "BP_VehicleTuningComponent_C";
const NO_DLC: &str = "The UP 2 YOU DLC is not available";
const NOT_TAKEN_OVER: &str = "The game did not take over the change";
const NOT_READABLE: &str = "Vehicle not readable";
/// How long the game may take to load the parts
const PATIENCE: Duration = Duration::from_secs(20);

/// The kinds of tuning parts.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum PartKind {
    Paint,
    Hood,
    FrontBumper,
    RearBumper,
    SideSkirts,
    Spoiler,
    Wheels,
    Headlights,
    Windows,
    WindowStickers,
    Neon,
    SteeringWheel,
    Upholstery,
    DashboardGadget,
    MirrorGadget,
    Horn,
    NitrousPurge,
}

impl PartKind {
    pub const ALL: [Self; 17] = [
        Self::Paint,
        Self::Hood,
        Self::FrontBumper,
        Self::RearBumper,
        Self::SideSkirts,
        Self::Spoiler,
        Self::Wheels,
        Self::Headlights,
        Self::Windows,
        Self::WindowStickers,
        Self::Neon,
        Self::SteeringWheel,
        Self::Upholstery,
        Self::DashboardGadget,
        Self::MirrorGadget,
        Self::Horn,
        Self::NitrousPurge,
    ];

    /// The English name for the window.
    pub fn text(self) -> &'static str {
        match self {
            Self::Paint => "Paint finish",
            Self::Hood => "Hood",
            Self::FrontBumper => "Front bumper",
            Self::RearBumper => "Rear bumper",
            Self::SideSkirts => "Side skirts",
            Self::Spoiler => "Spoiler",
            Self::Wheels => "Rims",
            Self::Headlights => "Headlight color",
            Self::Windows => "Window tint",
            Self::WindowStickers => "Window stickers",
            Self::Neon => "Neon lights",
            Self::SteeringWheel => "Steering wheel",
            Self::Upholstery => "Upholstery",
            Self::DashboardGadget => "Dashboard gadget",
            Self::MirrorGadget => "Mirror gadget",
            Self::Horn => "Horn",
            Self::NitrousPurge => "Nitrous purge",
        }
    }

    /// The kind of a requirement of the game, such as "TuningDefinition_Hood".
    pub fn from_type(name: &str) -> Option<Self> {
        let name = name.strip_prefix("TuningDefinition_")?;
        Self::ALL
            .into_iter()
            .find(|kind| format!("{kind:?}") == name)
    }

    /// What the names of the parts start with.
    fn prefix(self) -> &'static str {
        match self {
            Self::Paint => "TD_Paint_",
            Self::Hood => "TD_Hood_",
            Self::FrontBumper => "TD_FrontBumper_",
            Self::RearBumper => "TD_RearBumper_",
            Self::SideSkirts => "TD_SideSkirts_",
            Self::Spoiler => "TD_Spoiler_",
            Self::Wheels => "TD_Wheels_",
            Self::Headlights => "TD_Headlights_",
            Self::Windows => "TD_Windows_",
            Self::WindowStickers => "TD_WindowStickers_",
            Self::Neon => "TD_Neons_",
            Self::SteeringWheel => "TD_SteeringWheel_",
            Self::Upholstery => "TD_Upholstery_",
            Self::DashboardGadget => "TD_Gadget_",
            Self::MirrorGadget => "TD_MirrorGadget_",
            Self::Horn => "TD_Horn_",
            Self::NitrousPurge => "TD_NitrousPurge_",
        }
    }

    /// Where the tuning workshop installs these parts.
    fn slots(self) -> &'static [&'static str] {
        match self {
            Self::Paint => &["BasePaint"],
            Self::Hood => &["Hood"],
            Self::FrontBumper => &["FrontBumper"],
            Self::RearBumper => &["RearBumper"],
            Self::SideSkirts => &["SideSkirts"],
            Self::Spoiler => &["Spoiler"],
            Self::Wheels => &["Wheels"],
            Self::Headlights => &["TuningDefinition_Headlights"],
            Self::Windows => &["TuningDefinition_Windows"],
            Self::WindowStickers => &["TuningDefinition_WindowStickers"],
            Self::Neon => &["NeonSides", "NeonFront", "NeonBack"],
            Self::SteeringWheel => &["SteeringWheel"],
            Self::Upholstery => &["Upholstery"],
            Self::DashboardGadget => &["Gadget_1"],
            Self::MirrorGadget => &["Gadget_Mirror"],
            Self::Horn => &["TuningDefinition_Horn"],
            Self::NitrousPurge => &["TuningDefinition_NitrousPurge"],
        }
    }

    /// The parts as the game calls them, without those whose colors are mixed in the workshop.
    pub fn variants(self) -> Vec<String> {
        let numbers = |count: usize| (1..=count).map(|number| number.to_string()).collect();
        let names = |names: &[&str]| names.iter().map(|&name| name.to_owned()).collect();
        match self {
            Self::Paint => names(&["Matte", "MatteW", "Metalic", "MetalicW", "Pearl"]),
            Self::Hood => numbers(6),
            Self::FrontBumper | Self::RearBumper | Self::Spoiler | Self::MirrorGadget => numbers(5),
            Self::SideSkirts | Self::DashboardGadget => numbers(11),
            Self::Wheels => (1..=18)
                .flat_map(|number| ["O", "OT", "R", "RT"].map(|kind| format!("{number}{kind}")))
                .collect(),
            Self::Headlights => names(&[
                "Blue",
                "Claret",
                "DarkYellow",
                "Green",
                "Indigo",
                "Lime",
                "Orange",
                "Purple",
                "Red",
                "Yellow",
            ]),
            Self::Windows | Self::NitrousPurge => names(&[
                "Black", "Blue", "Claret", "Green", "Indigo", "Orange", "Purple", "Red", "White",
                "Yellow",
            ]),
            Self::WindowStickers => (1..=12).map(|number| format!("{number:02}")).collect(),
            Self::Neon => [
                "Blue", "Brown", "Claret", "Green", "Indigo", "Orange", "Purple", "Red", "White",
                "Yellow",
            ]
            .iter()
            .flat_map(|color| [(*color).to_owned(), format!("{color}Pulse")])
            .collect(),
            Self::SteeringWheel => numbers(19),
            Self::Upholstery => names(&[
                "Black", "Blue", "Brown", "Claret", "Gray", "Green", "Indigo", "Orange", "Purple",
                "Red", "Yellow",
            ]),
            Self::Horn => numbers(10),
        }
    }

    fn part_names(self) -> impl Iterator<Item = String> {
        let prefix = self.prefix();
        self.variants()
            .into_iter()
            .map(move |variant| format!("{prefix}{variant}"))
    }
}

/// What to add to a vehicle.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Tuning {
    /// A random part of every kind
    Everything,
    /// An index of `variants`, `None` is a random one
    Part(PartKind, Option<usize>),
}

/// The color of the bodywork after tuning.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum TuningColor {
    #[default]
    Keep,
    Random,
    /// An index of `COLORS`, but none of the special ones
    Fixed(usize),
}

/// The tuning component of a vehicle; only tuned vehicles have one.
fn component_of(vehicle: Obj) -> Option<Obj> {
    Call::new(vehicle, "GetComponentByClass")
        .arg("ComponentClass", find_class(COMPONENT)?)
        .run()
        .and_then(|mut r| r.out::<Obj>("ReturnValue"))
        .ok()
        .filter(|component| component.is_alive())
}

/// Prepares a vehicle like the tuning workshop does.
fn add_component(vehicle: Obj) -> Result<()> {
    let class = find_class(COMPONENT).ok_or("The tuning workshop of the game was not found")?;
    let component: Obj = Call::new(vehicle, "AddComponentByClass")
        .arg("Class", class)
        .arg("bManualAttachment", false)
        .arg("RelativeTransform", FTransform::default())
        .arg("bDeferredFinish", false)
        .run()?
        .out("ReturnValue")?;
    Call::new(component, "SetupTuningBodyParts")
        .arg("bApplyDefaultTuning", true)
        .run()?;
    Ok(())
}

/// The parts in memory, by name. The engine can unload them again.
static PARTS: Shared<Option<HashMap<String, Weak>>> = Shared::new(None);

fn known_parts(names: &[String]) -> Option<Vec<Obj>> {
    let parts = PARTS.lock();
    let parts = parts.as_ref()?;
    names.iter().map(|name| parts.get(name)?.get()).collect()
}

/// Finds parts, and lets the game load all of them first if one is missing. Parts that the game
/// does not have are left out.
fn find_parts(world: &World, model: FName, names: &[String]) -> Result<Vec<Obj>> {
    if let Some(parts) = known_parts(names) {
        return Ok(parts);
    }
    let class = find_class("BPL_TuningLibrary_C").ok_or(NO_DLC)?;
    let library = objects(0)
        .filter_map(|(_, object)| object)
        .find(|object| object.is_class_default() && object.class() == Some(class));
    Call::new(library, "GetAllTuningProductsForFameLevel")
        .arg("FameLevel", 1000_i32)
        .arg("CarModel", model)
        .arg("__WorldContext", world.game_mode)
        .run()?;
    let mut is_part = HashMap::new();
    let parts: HashMap<String, Weak> = objects(0)
        .filter_map(|(_, object)| object)
        .filter(|object| !object.is_class_default())
        .filter(|object| {
            object.class().is_some_and(|class| {
                *is_part
                    .entry(class)
                    .or_insert_with(|| object.is_a("TuningDefinition"))
            })
        })
        .map(|object| (object.name().text(), Weak::new(object)))
        .collect();
    let found = names
        .iter()
        .filter_map(|name| parts.get(name)?.get())
        .collect();
    PARTS.set(Some(parts));
    Ok(found)
}

/// The installed part of each slot.
fn installed(component: Obj) -> HashMap<String, String> {
    let map = component
        .prop("AssembledTuningIndexes")
        .and_then(|prop| MapView::new(prop, *component))
        .filter(|map| map.key.size() == 8 && map.value.size() == 16);
    let items = map.map(|map| map.items).unwrap_or_default();
    items
        .into_iter()
        .map(|(slot, part)| {
            // The type comes first.
            let name: FName = part.read(8);
            (slot.read::<FName>(0).text(), name.text())
        })
        .collect()
}

/// The paint finish of the bodywork.
fn finish_of(component: Obj) -> Option<String> {
    let map = MapView::new(component.prop("AssembledTuningObjects")?, *component)?;
    let (_, body) = map
        .items
        .into_iter()
        .find(|(slot, _)| slot.read::<FName>(0).is("Body"))?;
    let body = body.read::<Option<Obj>>(0)?;
    Some(body.get::<FName>("PaintMaterialIndex")?.text())
}

/// The painted parts. Each one has a color of its own.
fn body_parts(component: Obj) -> Vec<Obj> {
    let map = component
        .prop("AssembledTuningObjects")
        .and_then(|prop| MapView::new(prop, *component));
    let items = map.map(|map| map.items).unwrap_or_default();
    items
        .into_iter()
        .filter_map(|(_, part)| part.read::<Option<Obj>>(0))
        .filter(|part| {
            part.class()
                .is_some_and(|class| class.name().is("TuningObject_BodyPart"))
        })
        .collect()
}

fn color_field(part: Obj) -> Result<Mem> {
    let color = part.prop("Color").filter(|prop| prop.size() == 16);
    Ok(color.ok_or(NOT_READABLE)?.at(*part))
}

fn has_color(part: Obj, color: usize) -> bool {
    color_field(part).is_ok_and(|field| {
        let rgb = COLORS[color].rgb;
        (0..3).all(|i| (field.read::<f32>(4 * i) - rgb[i]).abs() < 0.001)
    })
}

/// Paints all parts of a tuned vehicle in one color.
fn set_color(component: Obj, color: usize) -> Result<()> {
    let parts = body_parts(component);
    if parts.is_empty() {
        return Err(NOT_READABLE.into());
    }
    let [r, g, b] = COLORS[color].rgb;
    for part in parts {
        let field = color_field(part)?;
        for (i, value) in [r, g, b, 1.0_f32].into_iter().enumerate() {
            field.write(4 * i, value);
        }
        Call::new(part, "RefreshPaintMaterial").run()?;
    }
    Ok(())
}

fn is_installed(component: Obj, kind: PartKind, part: &str) -> bool {
    if kind == PartKind::Paint {
        return finish_of(component).as_deref() == Some(part);
    }
    let installed = installed(component);
    kind.slots()
        .iter()
        .all(|&slot| installed.get(slot).is_some_and(|name| name == part))
}

fn is_pending(component: Obj) -> bool {
    Call::new(component, "IsTuningOperationPending")
        .run()
        .and_then(|mut r| r.out("ReturnValue"))
        .unwrap_or(false)
}

/// Adding parts takes several steps, because the game needs time in between.
#[derive(Clone, Debug)]
pub struct Plan {
    todo: Vec<(PartKind, Option<usize>)>,
    /// Kinds without a part for the model are left out
    is_optional: bool,
    applied: Vec<(PartKind, String)>,
    /// Still to be applied
    color: TuningColor,
    painted: Option<usize>,
    /// The vehicle was not tuned before
    is_new: bool,
    since: Instant,
}

impl Plan {
    fn with_parts(todo: Vec<(PartKind, Option<usize>)>, is_optional: bool) -> Self {
        Self {
            todo,
            is_optional,
            applied: Vec::new(),
            color: TuningColor::Keep,
            painted: None,
            is_new: false,
            since: Instant::now(),
        }
    }

    pub fn new(tuning: Tuning, color: TuningColor) -> Self {
        let plan = match tuning {
            Tuning::Everything => {
                Self::with_parts(PartKind::ALL.map(|kind| (kind, None)).into(), true)
            }
            Tuning::Part(kind, variant) => Self::with_parts(vec![(kind, variant)], false),
        };
        Self { color, ..plan }
    }

    /// Random parts of these kinds.
    pub fn random(kinds: &[PartKind]) -> Self {
        Self::with_parts(kinds.iter().map(|&kind| (kind, None)).collect(), false)
    }

    /// Does the next step. Returns whether the vehicle is done; otherwise call it again a little
    /// later.
    pub fn step(&mut self, world: &World, info: Info, id: &str, vehicle: Obj) -> Result<bool> {
        let result = self.try_step(world, info, vehicle);
        if result.is_err() && self.outcome() == Outcome::Done {
            if let Some(component) = component_of(vehicle) {
                let _ = update_price(info, component); // the other error matters more
            }
        } else if result.is_err() && self.is_new {
            // Otherwise the vehicle would count as tuned.
            if let Err(error) = rebuild(world, info, id, vehicle) {
                log!("  tuning not removed: {error}");
            }
        }
        result
    }

    fn try_step(&mut self, world: &World, info: Info, vehicle: Obj) -> Result<bool> {
        let Some(component) = component_of(vehicle) else {
            if self.is_new {
                return Err(NOT_TAKEN_OVER.into());
            }
            add_component(vehicle)?;
            self.is_new = true;
            return Ok(false);
        };
        if is_pending(component) {
            if self.since.elapsed() > PATIENCE {
                return Err("The game did not load the parts in time".into());
            }
            return Ok(false);
        }
        if self.todo.is_empty() {
            // The color comes after the parts, because each one has its own.
            if let Some(color) = self.next_color(component) {
                set_color(component, color)?;
                log!("  tuning: color {}", COLORS[color].name);
                self.painted = Some(color);
                return Ok(false);
            }
            self.finish(info, component)?;
            return Ok(true);
        }
        // The paint comes last, so that it covers the new parts too.
        let is_paint = |part: &(PartKind, Option<usize>)| part.0 == PartKind::Paint;
        let (paint, others): (Vec<_>, Vec<_>) = self.todo.drain(..).partition(is_paint);
        let (now, later) = if others.is_empty() {
            (paint, others)
        } else {
            (others, paint)
        };
        self.todo = later;
        for (kind, variant) in now {
            if let Some(part) = self.apply(world, component, kind, variant)? {
                log!("  tuning: {part}");
                self.applied.push((kind, part));
            }
        }
        Ok(false)
    }

    /// The color to apply now, if the vehicle does not have it yet.
    fn next_color(&mut self, component: Obj) -> Option<usize> {
        let parts = body_parts(component);
        let has = |color| parts.iter().all(|&part| has_color(part, color));
        match std::mem::take(&mut self.color) {
            TuningColor::Keep => None,
            TuningColor::Random => Some(random_color((0..FIRST_SPECIAL_COLOR).find(|&c| has(c)))),
            TuningColor::Fixed(color) => {
                (color < FIRST_SPECIAL_COLOR && !has(color)).then_some(color)
            }
        }
    }

    /// Installs one part. Returns its name, or `None` if nothing had to be done.
    fn apply(
        &self,
        world: &World,
        component: Obj,
        kind: PartKind,
        variant: Option<usize>,
    ) -> Result<Option<String>> {
        let model: FName = Call::new(component, "GetCarModel")
            .run()?
            .out("ReturnValue")?;
        let mut names: Vec<String> = kind.part_names().collect();
        if let Some(variant) = variant {
            names = names.into_iter().skip(variant).take(1).collect();
        }
        let is_available = |part: Obj| {
            Call::new(part, "IsAvailableForCarModel")
                .arg("CarModel", model)
                .run()
                .and_then(|mut r| r.out::<bool>("ReturnValue"))
                .unwrap_or(false)
        };
        let mut parts = find_parts(world, model, &names)?;
        parts.retain(|&part| is_available(part));
        if parts.is_empty() {
            if self.is_optional {
                return Ok(None);
            }
            return Err("This part does not exist for this model".into());
        }
        let is_new = |part: &Obj| !is_installed(component, kind, &part.name().text());
        let fresh: Vec<Obj> = parts.iter().copied().filter(is_new).collect();
        if fresh.is_empty() {
            return Ok(None);
        }
        let part = fresh[random_index(fresh.len())];
        for slot in kind.slots() {
            Call::new(part, "ApplyModification")
                .arg("TuningComponent", component)
                .arg(
                    "CustomSlotIndex",
                    world.make_name(slot).ok_or(NOT_TAKEN_OVER)?,
                )
                .arg("IsPreviewMode", true) // like the workshop, also for the final choice
                .run()?;
        }
        Ok(Some(part.name().text()))
    }

    /// Checks the parts and updates the value of the vehicle.
    fn finish(&self, info: Info, component: Obj) -> Result<()> {
        update_price(info, component)?;
        for (kind, part) in &self.applied {
            if !is_installed(component, *kind, part) {
                log!("  tuning: {part} is missing");
                return Err(NOT_TAKEN_OVER.into());
            }
        }
        if let Some(color) = self.painted
            && !body_parts(component)
                .into_iter()
                .all(|part| has_color(part, color))
        {
            return Err(NOT_TAKEN_OVER.into());
        }
        Ok(())
    }

    fn outcome(&self) -> Outcome {
        if self.applied.is_empty() && self.painted.is_none() {
            Outcome::Unchanged
        } else {
            Outcome::Done
        }
    }
}

/// The parts are part of the value of the vehicle.
fn update_price(info: Info, component: Obj) -> Result<()> {
    let price: f32 = Call::new(component, "GetTuningPartsPrice")
        .run()?
        .out("ReturnValue")?;
    info.obj.set("TuningPartsPrice", f64::from(price));
    Ok(())
}

/// Checks that nothing else uses the vehicle.
fn check_usable(world: &World, vehicle: Obj) -> Result<()> {
    let pawn = world.player().ok_or("Player not found")?;
    if Truck::find(world).is_some_and(|truck| truck.carries(vehicle)) {
        return Err("Take the vehicle off the transporter first".into());
    }
    check_movable(vehicle, pawn, false)?;
    let is_in_workshop = tracker::places()
        .into_iter()
        .filter(|place| place.is_a("BP_TuningZone_C"))
        .filter_map(|zone| zone.get_obj("TuningSlot")?.get_obj("ParkingSlotVehicle"))
        .any(|other| other == vehicle);
    if is_in_workshop && world.controller().is_none_or(is_menu_open) {
        return Err("The vehicle is open in the tuning workshop right now".into());
    }
    Ok(())
}

/// The vehicle for a change, or why it stays as it is.
enum Target {
    Ready(World, Info, Obj),
    Locked(Lock),
    /// In the underground garage; whether it is tuned
    Stored(bool),
}

fn find_vehicle(id: &str) -> Result<Target> {
    let (world, info, lock) = find_target(id)?;
    if !world.has_tuning_dlc() {
        return Err(NO_DLC.into());
    }
    if lock != Lock::Free {
        return Ok(Target::Locked(lock));
    }
    if info.garage {
        let json = info.obj.get::<FString>("GarageVehicleJsonData");
        let is_tuned = json.is_some_and(|json| json.text().contains("BP_VehicleTuningComponent"));
        return Ok(Target::Stored(is_tuned));
    }
    let vehicle = info.vehicle().ok_or(NOT_READABLE)?;
    if is_service_vehicle(id, Some(vehicle)) {
        return Err("Tow vehicles cannot be tuned".into());
    }
    check_usable(&world, vehicle)?;
    Ok(Target::Ready(world, info, vehicle))
}

const IN_GARAGE: &str = "Drive it out of the underground garage first";

/// Adds parts, step by step. Returns `None` if it has to be called again a little later.
pub fn tune(id: &str, plan: &mut Plan) -> Result<Option<Outcome>> {
    try_tune(id, plan).inspect_err(|error| log!("  tuning: {error}"))
}

fn try_tune(id: &str, plan: &mut Plan) -> Result<Option<Outcome>> {
    let (world, info, vehicle) = match find_vehicle(id)? {
        Target::Ready(world, info, vehicle) => (world, info, vehicle),
        Target::Locked(lock) => return Ok(Some(Outcome::Locked(lock))),
        Target::Stored(_) => return Err(IN_GARAGE.into()),
    };
    // The same limits as in the workshop
    let color = color_of(info.obj).ok_or(NOT_READABLE)?;
    if (FIRST_SPECIAL_COLOR..COLOR_CHOICES).contains(&color) {
        return Err("Vehicles in special colors cannot be tuned. Change the color first".into());
    }
    if info.obj.get("IsSpecialVehicle") != Some(false) {
        return Err("The game does not allow tuning for this vehicle".into());
    }
    let is_done = plan.step(&world, info, id, vehicle)?;
    Ok(is_done.then(|| plan.outcome()))
}

/// Removes all tuning parts, so that the vehicle is an ordinary one again.
pub fn reset_tuning(id: &str) -> Result<Outcome> {
    try_reset(id).inspect_err(|error| log!("  tuning: {error}"))
}

fn try_reset(id: &str) -> Result<Outcome> {
    let (world, info, vehicle) = match find_vehicle(id)? {
        Target::Ready(world, info, vehicle) => (world, info, vehicle),
        Target::Locked(lock) => return Ok(Outcome::Locked(lock)),
        Target::Stored(true) => return Err(IN_GARAGE.into()),
        Target::Stored(false) => return Ok(Outcome::Unchanged),
    };
    let Some(component) = component_of(vehicle) else {
        return Ok(Outcome::Unchanged);
    };
    Call::new(component, "ResetAllToDefault").run()?;
    rebuild(&world, info, id, vehicle)?;
    log!("  tuning removed");
    Ok(Outcome::Done)
}

/// The color of a vehicle without its paint from the workshop: the first one of its model.
fn standard_color(info: Obj) -> usize {
    preset::<FArray>(info, "AvailableColors")
        .and_then(|colors| colors.values::<u8>().next())
        .map(usize::from)
        .filter(|&color| color < COLOR_CHOICES)
        .unwrap_or_else(|| random_color(None))
}

/// Replaces the vehicle on the map by an ordinary one with the same data, like the workshop does
/// after all parts were removed.
fn rebuild(world: &World, info: Info, id: &str, old: Obj) -> Result<()> {
    let (at, turned) = location(old).zip(rotation(old)).ok_or(NOT_READABLE)?;
    let fuel = old.get::<f64>("Fuel");
    let create = Call::new(world.game_mode, "CreateVehicleBase")
        .arg("VehicleInfoObject", info.obj)
        .arg("Location", at)
        .arg("Rotation", turned)
        .arg("CreateWashable", true)
        .arg("SetupWashableMasks", true)
        .prepare()?;
    let destroy = Call::new(old, "K2_DestroyActor").prepare()?;
    let set_collision =
        |on: bool| Call::new(old, "SetActorEnableCollision").arg("bNewActorEnableCollision", on);
    set_collision(false).prepare()?;
    let mut color = color_of(info.obj).ok_or(NOT_READABLE)?;
    if color >= COLOR_CHOICES {
        color = standard_color(info.obj);
        ColorFields::new(info.obj).ok_or(NOT_READABLE)?.set(color);
    }

    call_logged(set_collision(false));
    create.run();
    let new = info.obj.get_obj("Vehicle").filter(|&new| new != old);
    let Some(new) = new else {
        call_logged(set_collision(true));
        return Err("The game did not create the vehicle".into());
    };
    destroy.run();
    call_logged(
        Call::new(new, "SetPaintColor")
            .arg("PaintColorEnum", color as u8)
            .arg("TMP?", false),
    );
    info.obj.set("TuningPartsPrice", 0.0);
    // The game fills in a random amount.
    if let Some(Err(error)) = fuel.map(|fuel| set_fuel(&info, fuel)) {
        log!("  fuel: {error}");
    }
    mark_wet(id);
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn kinds_of_requirements() {
        for kind in PartKind::ALL {
            let name = format!("TuningDefinition_{kind:?}");
            assert_eq!(PartKind::from_type(&name), Some(kind));
        }
        assert_eq!(PartKind::from_type("TuningDefinition_Body"), None);
        assert_eq!(PartKind::from_type("Hood"), None);
    }

    #[test]
    fn names_of_parts() {
        let names: Vec<String> = PartKind::ALL
            .into_iter()
            .flat_map(PartKind::part_names)
            .collect();
        for name in [
            "TD_Neons_BluePulse",
            "TD_Wheels_18RT",
            "TD_WindowStickers_01",
        ] {
            assert!(names.iter().any(|other| other == name), "{name}");
        }
        assert!(names.iter().all(|name| !name.contains("Custom")));
    }

    #[test]
    fn plans() {
        assert_eq!(
            Plan::new(Tuning::Everything, TuningColor::Keep).todo.len(),
            PartKind::ALL.len()
        );
        let mut plan = Plan::new(Tuning::Part(PartKind::Horn, Some(3)), TuningColor::Fixed(2));
        assert_eq!(plan.todo, [(PartKind::Horn, Some(3))]);
        assert_eq!(plan.color, TuningColor::Fixed(2));
        assert_eq!(plan.outcome(), Outcome::Unchanged);
        plan.painted = Some(2);
        assert_eq!(plan.outcome(), Outcome::Done);
    }
}
