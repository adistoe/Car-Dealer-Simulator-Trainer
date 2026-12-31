//! Extras: player, fuel, reputation and money.

use std::time::{Duration, Instant};

use super::area_loading::release_area;
use super::contracts::MINUTE;
use super::day::day_tick;
use super::driving::{Driving, driving_tick};
use super::employees::{repair_machine_tick, shift_tick, speed_tick};
use super::pawn_shop::force_off;
use super::safes::locks_off;
use super::shop;
use super::tracker::{self, Manager};
use super::trips::stop_trip;
use super::types::World;
use super::world::find_class;
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, FArray, Obj, Result, Weak};

/// What the player has switched on. Factor 1 means like in the game.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Extras {
    pub fuel: bool,
    pub wash: bool,
    pub acceleration: bool,
    pub speed: f64,
    pub jump: f64,
    pub reputation: f64,
    /// The reputation of the tuning DLC
    pub fame: f64,
    pub customers: f64,
    pub employees: f64,
    /// How many vehicles may be on the map
    pub vehicle_limit: i32,
    pub driving: Driving,
    /// Employees work outside of their shifts too
    pub tireless: bool,
    pub repair_machine: bool,
    /// How many times as long a day takes
    pub day: f64,
}

impl Extras {
    /// Whether it needs objects that `tracker` finds.
    pub fn needs_tracker(&self) -> bool {
        self.tireless
            || self.repair_machine
            || self.employees != 1.0
            || self.vehicle_limit != GAME_LIMIT
    }
}

impl Default for Extras {
    fn default() -> Self {
        Self {
            fuel: false,
            wash: false,
            acceleration: false,
            speed: 1.0,
            jump: 1.0,
            reputation: 1.0,
            fame: 1.0,
            customers: 1.0,
            employees: 1.0,
            vehicle_limit: GAME_LIMIT,
            driving: Driving::default(),
            tireless: false,
            repair_machine: false,
            day: 1.0,
        }
    }
}

/// A number with 4 or 8 bytes.
pub fn read_number(object: Obj, name: &str) -> Option<f64> {
    object
        .get::<f64>(name)
        .or_else(|| object.get::<f32>(name).map(f64::from))
}

fn write_number(object: Obj, name: &str, value: f64) {
    if !object.set(name, value) {
        object.set(name, value as f32);
    }
}

/// Changed values are remembered so that they can be put back when an option is switched off or the
/// mod is unloaded.
struct Tuned {
    object: Weak,
    name: &'static str,
    original: f64,
    written: f64,
}

impl Tuned {
    /// Puts the original value back, unless somebody else has changed it.
    fn restore(&self) {
        if let Some(object) = self.object.get()
            && read_number(object, self.name) == Some(self.written)
        {
            write_number(object, self.name, self.original);
        }
    }
}

static TUNED: Shared<Vec<Tuned>> = Shared::new(Vec::new());

/// Sets a value to the value of the game times a factor.
pub fn tune(object: Obj, name: &'static str, factor: f64) {
    let Some(now) = read_number(object, name) else {
        return;
    };
    let mut tuned = TUNED.lock();
    let index = tuned
        .iter()
        .position(|t| t.name == name && t.object.is(object));
    let index = index.unwrap_or_else(|| {
        tuned.push(Tuned {
            object: Weak::new(object),
            name,
            original: now,
            written: now,
        });
        tuned.len() - 1
    });
    let entry = &mut tuned[index];
    if now != entry.written {
        entry.original = now; // changed by the game or another mod in the meantime
    }
    write_number(object, name, entry.original * factor);
    entry.written = read_number(object, name).unwrap_or(now);
}

/// Puts the values of the game back.
pub fn untune(name: &str) {
    TUNED.lock().retain(|tuned| {
        if tuned.name == name {
            tuned.restore();
        }
        tuned.name != name
    });
}

/// How many vehicles the game itself allows on the map
pub const GAME_LIMIT: i32 = 50;

/// The vehicle limits that were changed: the object, the value of the game and the new one
static LIMITS: Shared<Vec<(Weak, i32, i32)>> = Shared::new(Vec::new());

/// Raises the number of vehicles that may be on the map. The game keeps it in two places.
fn limit_tick(world: &World, limit: i32) {
    const FIELD: &str = "PlayerVehicleLimit";
    let mut limits = LIMITS.lock();
    if limit == GAME_LIMIT {
        for (object, original, written) in limits.drain(..) {
            if let Some(object) = object.get()
                && object.get(FIELD) == Some(written)
            {
                object.set(FIELD, original);
            }
        }
        return;
    }
    limits.retain(|(object, ..)| object.get().is_some());
    let subsystem = tracker::manager(Manager::VehicleLimit);
    for object in subsystem.into_iter().chain([world.game_mode]) {
        let Some(now) = object.get::<i32>(FIELD) else {
            continue;
        };
        let known = limits.iter().position(|(known, ..)| known.is(object));
        let original = known
            .map(|index| limits.swap_remove(index))
            .filter(|&(_, _, written)| written == now)
            .map_or(now, |(_, original, _)| original);
        let new = original.max(limit);
        object.set(FIELD, new);
        limits.push((Weak::new(object), original, new));
    }
}

/// The economy system of the loaded save.
pub fn economy(world: &World) -> Option<Obj> {
    let of_game = || {
        let instance = Call::new(world.gameplay, "GetGameInstance")
            .arg("WorldContextObject", world.game_mode)
            .run()?
            .out::<Obj>("ReturnValue")?;
        if !instance.is_alive() {
            return Err("No game instance".into());
        }
        Call::new(instance, "GetEconomySystem")
            .run()?
            .out::<Obj>("ReturnValue")
    };
    let economy: Result<Obj> = of_game();
    economy
        .ok()
        .filter(|economy| economy.is_alive() && economy.is_a("BP_EconomySystem_C"))
        .or_else(|| tracker::manager(Manager::Economy))
}

fn is_loaded(economy: Obj) -> bool {
    economy.get("Loaded") == Some(true)
}

/// The balance of the player, if a save is loaded.
fn money(economy: Obj) -> Option<f64> {
    economy.get("PlayerMoney").filter(|_| is_loaded(economy))
}

pub fn set_money(target: f64) -> Result<()> {
    let world = World::find()?;
    let (economy, now) = economy(&world)
        .and_then(|economy| Some((economy, money(economy)?)))
        .ok_or("The balance cannot be read")?;
    // Updates the display, but no statistics or achievements
    let spent = Call::new(economy, "SpendMoney")
        .arg("MoneyToSpend", now - target)
        .run();
    let after = economy.get::<f64>("PlayerMoney").filter(|_| spent.is_ok());
    if after.is_none_or(|after| (after - target).abs() > 1.0) {
        return Err("The game did not change the balance".into());
    }
    log!("balance: {now:.0} -> {target:.0}");
    Ok(())
}

/// Something the player gains, with its names in the game.
struct Gain {
    name: &'static str,
    field: &'static str,
    add: &'static str,
    argument: &'static str,
    /// Applies the bonus of the game
    modify: &'static str,
    watch: Shared<Option<GainWatch>>,
}

#[derive(Clone, Copy)]
struct GainWatch {
    game_mode: Weak,
    owner: Weak,
    last: i32,
    since: Instant,
}

static REPUTATION: Gain = Gain {
    name: "reputation",
    field: "ReputationExperience",
    add: "AddReputation",
    argument: "Reputation",
    modify: "ModifyReputation",
    watch: Shared::new(None),
};

static FAME: Gain = Gain {
    name: "fame",
    field: "Fame",
    add: "AddFame",
    argument: "FameToAdd",
    modify: "ModifyFame",
    watch: Shared::new(None),
};

/// Holds the races and the fame.
pub fn racing(world: &World) -> Option<Obj> {
    Call::new(world.game_mode, "GetComponentByClass")
        .arg("ComponentClass", find_class("BP_RacingManagerComp_C")?)
        .run()
        .and_then(|mut r| r.out::<Obj>("ReturnValue"))
        .ok()
        .filter(|racing| racing.is_alive())
}

pub fn is_racing(world: &World) -> bool {
    racing(world).is_some_and(|racing| racing.get("RaceStarted") == Some(true))
}

/// Adds to every gain, so that it is `factor` times as high.
fn gain_tick(world: &World, economy: Option<Obj>, owner: Option<Obj>, gain: &Gain, factor: f64) {
    let economy =
        economy.filter(|&economy| factor != 1.0 && world.is_loaded() && is_loaded(economy));
    let current = economy
        .zip(owner)
        .and_then(|(economy, owner)| Some((economy, owner, owner.get::<i32>(gain.field)?)));
    let Some((economy, owner, now)) = current else {
        gain.watch.set(None);
        return;
    };
    let is_same = |watch: &GainWatch| watch.game_mode.is(world.game_mode) && watch.owner.is(owner);
    let watch = gain
        .watch
        .get()
        .filter(is_same)
        .unwrap_or_else(|| GainWatch {
            game_mode: Weak::new(world.game_mode),
            owner: Weak::new(owner),
            last: now,
            since: Instant::now(),
        });
    gain.watch.set(Some(GainWatch { last: now, ..watch }));
    let gained = now - watch.last;
    // Loading a save also changes the value.
    if gained <= 0 || watch.since.elapsed() <= Duration::from_secs(5) {
        return;
    }
    let extra = f64::from(gained) * (factor - 1.0) / bonus(economy, gain.modify);
    let extra = extra.round() as i32;
    if extra <= 0 {
        return;
    }
    let _ = Call::new(owner, gain.add).arg(gain.argument, extra).run();
    let last = owner.get(gain.field).unwrap_or(now);
    gain.watch.set(Some(GainWatch { last, ..watch }));
    log!(
        "{}: +{gained} by the game, now +{} in total",
        gain.name,
        last - now + gained
    );
}

/// The game applies its own bonus to every amount, so it has to be taken out first.
fn bonus(economy: Obj, modify: &str) -> f64 {
    let modified = || -> Result<f32> {
        let benefits = Call::new(economy, "GetBenefitSubsystem")
            .run()?
            .out::<Obj>("ReturnValue")?;
        Call::new(Some(benefits).filter(|b| b.is_alive()), modify)
            .arg("BaseValue", 1000.0_f32)
            .run()?
            .out("ReturnValue")
    };
    match modified() {
        Ok(value) if value > 100.0 && value < 100_000.0 => f64::from(value) / 1000.0,
        _ => 1.0,
    }
}

/// Customers that are still to be sent, as fractions
#[derive(Clone, Copy)]
struct CustomerWatch {
    last: i64,
    on_site: f64,
    online: f64,
}

static CUSTOMERS: Shared<Option<CustomerWatch>> = Shared::new(None);

/// The game sends one customer every 15 minutes of its clock while the office is open, up to a
/// limit, and once an hour it looks for a buyer for the online ads. This does the same more often,
/// with the same functions.
fn customer_tick(world: &World, economy: Option<Obj>, factor: f64) {
    let time = economy
        .filter(|&economy| factor > 1.0 && is_loaded(economy))
        .and_then(|economy| economy.get::<i64>("GameDateTime"));
    let Some(time) = time else {
        CUSTOMERS.set(None);
        return;
    };
    let watch = CUSTOMERS.get();
    let Some(mut watch) = watch.filter(|watch| (0..=120 * MINUTE).contains(&(time - watch.last)))
    else {
        // Just started, or the night was skipped
        let (on_site, online) = watch.map_or((0.0, 0.0), |watch| (watch.on_site, watch.online));
        CUSTOMERS.set(Some(CustomerWatch {
            last: time,
            on_site,
            online,
        }));
        return;
    };
    let passed = (time - watch.last) as f64 / MINUTE as f64;
    watch.last = time;
    watch.on_site = (watch.on_site + passed / 15.0 * (factor - 1.0)).min(factor);
    watch.online = (watch.online + passed / 60.0 * (factor - 1.0)).min(factor);
    let hour = time / (60 * MINUTE) % 24;
    let is_open = shop::is_open(world) == Some(true) && (7..=19).contains(&hour);
    if watch.on_site >= 1.0 && is_open && send_customer(world, factor) {
        watch.on_site -= 1.0;
    }
    if watch.online >= 1.0
        && let Some(negotiations) = super::negotiation::online_negotiations(world)
    {
        let _ = Call::new(negotiations, "CheckForInterestedBuyer").run();
        watch.online -= 1.0;
    }
    CUSTOMERS.set(Some(watch));
}

/// Returns false if there are already enough customers.
fn send_customer(world: &World, factor: f64) -> bool {
    let Some((system, clients)) = world
        .game_mode
        .get_obj("CustomerSystem")
        .and_then(|system| Some((system, system.get::<FArray>("CurrentClients")?)))
    else {
        return false;
    };
    let most = Call::new(system, "GetClientMaxAmount")
        .run()
        .and_then(|mut r| r.out::<i32>("Amount"))
        .map_or(0, |most| (f64::from(most) * factor).min(40.0) as i32);
    let is_missing = clients.num < most;
    if is_missing {
        let _ = Call::new(system, "SpawnClient").run();
    }
    is_missing
}

/// The vehicle whose tank is kept full.
static FUEL_CAR: Shared<Option<Weak>> = Shared::new(None);

fn fuel_off() {
    if let Some(car) = FUEL_CAR.take().and_then(Weak::get) {
        car.set("IsInfiniteFuel", false);
    }
}

fn fuel_tick(car: Option<Obj>) {
    let known = FUEL_CAR.get();
    if known.is_some_and(|known| known.get().is_none() || known.get() != car) {
        fuel_off();
    }
    let Some(car) = car.filter(|_| FUEL_CAR.get().is_none()) else {
        return;
    };
    // Vehicles for sale are left alone here as well.
    let is_own = car
        .get_obj("VehicleInfoObject")
        .is_some_and(|info| info.get::<Option<Obj>>("VehicleOffer") == Some(None));
    if is_own && car.get("IsInfiniteFuel") == Some(false) && car.set("IsInfiniteFuel", true) {
        FUEL_CAR.set(Some(Weak::new(car)));
    }
}

/// The tool whose water jets are stronger, with the strength per jet.
struct WashTool {
    tool: Weak,
    original: Vec<i32>,
    written: Vec<i32>,
}

static WASH: Shared<Option<WashTool>> = Shared::new(None);

/// The strength per water jet of a tool.
pub fn wash_strength(tool: Obj) -> Option<FArray> {
    tool.get("VectorsLenghts")
}

fn write_strength(jets: &FArray, values: &[i32]) {
    for (jet, &value) in jets.elements(size_of::<i32>()).zip(values) {
        jet.write(0, value);
    }
}

fn wash_off() {
    let Some(wash) = WASH.take() else {
        return;
    };
    if let Some(jets) = wash.tool.get().and_then(wash_strength)
        && jets.values::<i32>().eq(wash.written.iter().copied())
    {
        write_strength(&jets, &wash.original);
    }
}

fn wash_tick(tool: Option<Obj>) {
    let known = WASH.lock().as_ref().map(|wash| wash.tool.get());
    if known.is_some_and(|known| known.is_none() || known != tool) {
        wash_off();
    }
    let Some(tool) = tool.filter(|_| WASH.lock().is_none()) else {
        return;
    };
    let Some(jets) = wash_strength(tool).filter(|jets| (1..10_000).contains(&jets.num)) else {
        return;
    };
    let original: Vec<i32> = jets.values().collect();
    let written: Vec<i32> = original
        .iter()
        .map(|&strength| strength.max(64) * 10)
        .collect();
    write_strength(&jets, &written);
    WASH.set(Some(WashTool {
        tool: Weak::new(tool),
        original,
        written,
    }));
}

/// The walking speed that was applied last, and to which character.
static WALKING: Shared<Option<(Weak, f64)>> = Shared::new(None);

fn walker_tick(walker: Obj, extras: &Extras) {
    let Some(movement) = walker.get_obj("CharacterMovement") else {
        return;
    };
    if extras.speed != 1.0 {
        tune(walker, "WalkSpeed", extras.speed);
        tune(walker, "SprintSpeed", extras.speed);
        tune(movement, "MaxWalkSpeedCrouched", extras.speed);
    }
    let applied = WALKING
        .get()
        .filter(|(who, _)| who.is(walker))
        .map_or(1.0, |(_, speed)| speed);
    // The game only updates this with the next sprint.
    if applied != extras.speed
        && let Some(running) = walker.get::<bool>("Sprint")
        && let Some(speed) = read_number(walker, if running { "SprintSpeed" } else { "WalkSpeed" })
    {
        write_number(movement, "MaxWalkSpeed", speed);
        WALKING.set(Some((Weak::new(walker), extras.speed)));
    } else {
        WALKING.set(Some((Weak::new(walker), applied)));
    }
    if extras.jump != 1.0 {
        // The height grows with the square of the speed.
        tune(movement, "JumpZVelocity", extras.jump.sqrt());
    }
    if extras.acceleration {
        tune(movement, "MaxAcceleration", 50.0);
        tune(movement, "BrakingDecelerationWalking", 50.0);
    }
}

/// Applies the extras. Returns the balance of the player, if a save is loaded.
pub fn extras_tick(world: &World, pawn: Option<Obj>, extras: &Extras) -> Option<f64> {
    let economy = economy(world);
    let money = economy.and_then(money);
    let racing = racing(world).filter(|_| extras.fame != 1.0);
    gain_tick(world, economy, economy, &REPUTATION, extras.reputation);
    gain_tick(world, economy, racing, &FAME, extras.fame);
    day_tick(economy, extras.day);
    limit_tick(world, extras.vehicle_limit);
    speed_tick(extras.employees);
    shift_tick(world, extras.tireless);
    repair_machine_tick(world, extras.repair_machine);
    customer_tick(world, economy, extras.customers);

    let car = pawn.filter(|pawn| pawn.is_a("BP_VehicleBase_C"));
    fuel_tick(car.filter(|_| extras.fuel));
    driving_tick(car, extras.driving);

    if extras.speed == 1.0 {
        ["WalkSpeed", "SprintSpeed", "MaxWalkSpeedCrouched"]
            .into_iter()
            .for_each(untune);
    }
    if extras.jump == 1.0 {
        untune("JumpZVelocity");
    }
    if !extras.acceleration {
        ["MaxAcceleration", "BrakingDecelerationWalking"]
            .into_iter()
            .for_each(untune);
    }
    let walker = pawn.filter(|pawn| pawn.is_a("BP_PlayerCharacter_C"));
    if let Some(walker) = walker {
        walker_tick(walker, extras);
    }
    let tool = walker
        .and_then(|walker| walker.get_obj("CurrentTool"))
        .filter(|tool| {
            [
                "BP_WashToolWater_C",
                "BP_WashToolWax_C",
                "BP_WashToolPolish_C",
            ]
            .iter()
            .any(|class| tool.is_a(class))
        });
    wash_tick(tool.filter(|_| extras.wash));
    money
}

/// Puts everything back before the mod is unloaded.
pub fn extras_off() {
    fuel_off();
    wash_off();
    locks_off();
    force_off();
    release_area();
    stop_trip();
    if let Ok(world) = World::find() {
        extras_tick(&world, world.player(), &Extras::default());
    }
    for tuned in TUNED.take() {
        tuned.restore();
    }
}
