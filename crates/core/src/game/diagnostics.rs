//! Writes the diagnostics file (read-only).

use std::io::{self, Write};

use super::contracts::{DAY, Deal, game_now, read_deal};
use super::extras::{economy, read_number, wash_strength};
use super::negotiation::online_negotiations;
use super::parking::{Truck, find_slots};
use super::rows::{Rows, array_structure};
use super::snapshot::take_snapshot;
use super::tracker::{self, Manager};
use super::types::{Info, Lock, Place, World};
use super::vehicles::{describe, find_infos, job_count, read_parts, stock_part};
use super::world::{game_language, location, rotation};
use crate::ue::{self, Call, FArray, FString, FVector, Mem, Obj};

pub(super) fn class_name(object: Obj) -> String {
    object
        .class()
        .map(|class| class.name().text())
        .unwrap_or_default()
}

fn yes_no(value: bool) -> &'static str {
    if value { "yes" } else { "no" }
}

fn point(at: Option<FVector>) -> String {
    let at = at.unwrap_or_default();
    format!("{:.0} {:.0} {:.0}", at.x, at.y, at.z)
}

/// "ok" or why a function cannot be called.
fn check(object: Option<Obj>, function: &str) -> String {
    let call = Call::new(object, function).prepare();
    call.err()
        .map_or_else(|| "ok".to_owned(), |error| error.to_string())
}

pub fn diagnose(f: &mut dyn Write) -> io::Result<()> {
    let world = World::find();
    writeln!(f, "{}", ue::describe())?;
    let world = match world {
        Ok(world) => world,
        Err(error) => {
            writeln!(f, "ERROR: {error}")?;
            return f.flush();
        }
    };
    let pawn = world.player();
    tracker::refresh();
    writeln!(
        f,
        "Game mode {}, garage {}, tuning DLC {}, language {}, player {}",
        world.game_mode.name().text(),
        yes_no(world.garage.is_some()),
        yes_no(world.has_tuning_dlc()),
        game_language().unwrap_or_default(),
        pawn.map_or_else(|| "-".to_owned(), class_name),
    )?;
    f.flush()?;
    write_places(f, &world)?;
    write_offers(f, &world)?;
    write_player(f, &world, pawn)?;
    f.flush()?;
    let infos = find_infos(&world).unwrap_or_default();
    writeln!(f, "Vehicles in total {}", infos.len())?;
    f.flush()?;
    write_vehicle_places(f, &world)?;
    let mut has_functions = false;
    for info in infos.iter().filter(|info| info.is_owned()) {
        write_vehicle(f, &world, info)?;
        if let Some(vehicle) = info.vehicle().filter(|_| !has_functions) {
            has_functions = true;
            write_functions(f, &world, info.obj, vehicle)?;
        }
        f.flush()?;
    }
    Ok(())
}

fn write_places(f: &mut dyn Write, world: &World) -> io::Result<()> {
    for slot in find_slots(world, None) {
        writeln!(
            f,
            "Parking area {} order {} id {} at {} yaw {:.0} heavy {} taken {}",
            slot.place.0,
            slot.order,
            slot.id,
            point(Some(slot.position)),
            slot.yaw,
            yes_no(slot.heavy),
            yes_no(slot.taken)
        )?;
    }
    for zone in tracker::photo_zones() {
        let flag = |name| yes_no(zone.get(name).unwrap_or(false));
        let extent = Call::new(zone.get_obj("CarZoneBox"), "GetScaledBoxExtent")
            .run()
            .and_then(|mut r| r.out("ReturnValue"));
        writeln!(
            f,
            "Photo studio at {} yaw {:.0} box {} busy {} reserved {} vehicle {} start {}",
            point(location(zone)),
            rotation(zone).unwrap_or_default().yaw,
            point(extent.ok()),
            flag("isProgress"),
            flag("AutomationStationReserved"),
            yes_no(zone.get::<Obj>("VehicleIn").is_some()),
            check(Some(zone), "AutomationStartTask")
        )?;
    }
    if let Some(negotiations) = online_negotiations(world) {
        for name in ["OnlinePurchaseNegotiations", "OnlineSellingNegotiations"] {
            match Rows::of(negotiations, name) {
                Some(rows) => writeln!(f, "{name}: {}, layout ok", rows.len())?,
                None => writeln!(f, "{name}: layout unknown")?,
            }
        }
    }
    Ok(())
}

fn write_offers(f: &mut dyn Write, world: &World) -> io::Result<()> {
    let days = |time: i64| time as f64 / DAY as f64;
    let economy = economy(world);
    let now = economy.and_then(game_now);
    let state = if now.is_some() { "ok" } else { "not readable" };
    let now = now.unwrap_or(0);
    writeln!(f, "Game time {state}, day {:.3}", days(now))?;
    let delivery = tracker::manager(Manager::WholesalerDelivery);
    for function in [
        "VerifyContractRequirements",
        "CompleteContractAndGrantReward",
        "CancelContractDelivery",
    ] {
        writeln!(f, "  function {function:<30} {}", check(delivery, function))?;
    }
    for deal in Deal::ALL {
        let offer = read_deal(deal, economy, now);
        writeln!(
            f,
            "Offer {deal:?} object {} found {} unlocked {} open {} busy {} left {:.3} days",
            yes_no(deal.object().is_some()),
            yes_no(offer.found),
            yes_no(offer.unlocked),
            yes_no(offer.open),
            yes_no(offer.busy),
            days(offer.left)
        )?;
    }
    Ok(())
}

fn write_player(f: &mut dyn Write, world: &World, pawn: Option<Obj>) -> io::Result<()> {
    let economy = economy(world);
    let is_loaded = |object: Option<Obj>| {
        yes_no(object.is_some_and(|object| object.get("Loaded") == Some(true)))
    };
    writeln!(
        f,
        "Economy {} loaded {}/{} balance {:.0} reputation {}",
        yes_no(economy.is_some()),
        is_loaded(economy),
        is_loaded(Some(world.game_mode)),
        economy
            .and_then(|e| e.get::<f64>("PlayerMoney"))
            .unwrap_or(0.0),
        economy
            .and_then(|e| e.get::<i32>("ReputationExperience"))
            .unwrap_or(0)
    )?;
    for function in ["AddReputation", "SpendMoney", "GetBenefitSubsystem"] {
        writeln!(f, "  function {function:<26} {}", check(economy, function))?;
    }
    let Some(pawn) = pawn else {
        return Ok(());
    };
    if let Some(movement) = pawn.get_obj("CharacterMovement") {
        let numbers = [
            (pawn, "WalkSpeed"),
            (pawn, "SprintSpeed"),
            (movement, "MaxWalkSpeed"),
            (movement, "MaxWalkSpeedCrouched"),
            (movement, "JumpZVelocity"),
            (movement, "MaxAcceleration"),
            (movement, "BrakingDecelerationWalking"),
        ];
        for (object, name) in numbers {
            match read_number(object, name) {
                Some(value) => writeln!(f, "{name} ok {value:.1}")?,
                None => writeln!(f, "{name} missing")?,
            }
        }
        if let Some(tool) = pawn.get_obj("CurrentTool") {
            let jets = wash_strength(tool).filter(|_| tool.is_a("BP_WashTool_C"));
            let jets = jets.map_or_else(|| "none".to_owned(), |jets| jets.num.to_string());
            writeln!(f, "Tool {}, jets {jets}", class_name(tool))?;
        }
    }
    if pawn.is_a("BP_VehicleBase_C") {
        let state = pawn.get::<bool>("IsInfiniteFuel").map_or("missing", yes_no);
        writeln!(f, "Endless fuel flag {state}")?;
    }
    Ok(())
}

fn write_vehicle_places(f: &mut dyn Write, world: &World) -> io::Result<()> {
    let snapshot = take_snapshot();
    let truck = Truck::find(world);
    writeln!(
        f,
        "\nAutomation manager {}, vehicles with jobs {}, transporter {} connected {} busy {} \
         spaces {}",
        yes_no(tracker::manager(Manager::Robots).is_some()),
        job_count(),
        yes_no(truck.is_some()),
        yes_no(truck.as_ref().is_some_and(|truck| truck.connected)),
        yes_no(truck.as_ref().is_some_and(|truck| truck.busy)),
        truck.map_or(0, |truck| truck.slots.len())
    )?;
    for car in &snapshot.cars {
        if let Some(place) = car.place.filter(|&place| place != Place::GARAGE) {
            writeln!(f, "Place {} number {}: {}", place.0, car.spot, car.name)?;
        }
    }
    Ok(())
}

fn write_vehicle(f: &mut dyn Write, world: &World, info: &Info) -> io::Result<()> {
    let car = describe(world, info, None);
    writeln!(
        f,
        "\n{} | {} | {}{}{} | condition {:.3} rating {:.3} paint {:.3} body {:.3} parts {:.3} \
         plates {} fuel {:.2} km {:.0} value {:.0} color {} state {} type {}",
        car.id,
        car.name,
        car.lock.text(),
        if car.garage { ", garage" } else { "" },
        if car.service { ", service vehicle" } else { "" },
        car.condition,
        car.rating,
        car.paint,
        car.body,
        car.parts,
        yes_no(car.plate),
        car.fuel,
        car.km,
        car.value,
        car.color,
        car.state,
        car.kind
    )?;
    if car.lock == Lock::InUse {
        write_use(f, info.obj)?;
        f.flush()?;
    }
    let number = |name| info.obj.get::<f64>(name).unwrap_or(0.0);
    writeln!(
        f,
        "  odometer limit {:.0} wear {:.3}",
        number("OdometerMileageLimit"),
        number("OdometerDurability")
    )?;
    let parts = match read_parts(info.obj) {
        Ok(parts) => parts,
        Err(error) => return writeln!(f, "  {error}"),
    };
    for part in parts {
        if stock_part(&part.slot).is_some() || !part.installed || part.durability < 0.999 {
            writeln!(
                f,
                "  {:<16} {:<26} {:<32} initial {:<28} installed {}  {:.2}",
                part.map,
                part.slot,
                part.id,
                part.initial,
                yes_no(part.installed),
                part.durability
            )?;
        }
    }
    Ok(())
}

/// What a vehicle in use is reserved by, and where both are.
fn write_use(f: &mut dyn Write, info: Obj) -> io::Result<()> {
    let vehicle = info.get_obj("Vehicle");
    let at = vehicle.and_then(location);
    let name = vehicle.map_or_else(|| "-".to_owned(), |vehicle| vehicle.name().text());
    writeln!(f, "  in use: vehicle {name} at {}", point(at))?;
    if let Some(vehicle) = vehicle {
        for name in [
            "IsHauled",
            "IsOnTowdolly",
            "IsWinched",
            "VehicleAutomationIsAutomated",
        ] {
            let state = vehicle.get::<bool>(name).map_or("missing", yes_no);
            writeln!(f, "  {name} {state}")?;
        }
    }
    let reserved = info
        .prop("ReservedBy")
        .and_then(|prop| Some((prop, info.get::<FArray>("ReservedBy")?)));
    let Some((prop, owners)) = reserved else {
        return Ok(());
    };
    let size = array_structure(prop).map_or(0, |(_, size)| size);
    writeln!(f, "  reserved by {}, element size {size}", owners.num)?;
    let bytes = owners.len() * size_of::<Option<Mem>>();
    let is_readable =
        size == 8 && owners.num <= 100 && owners.data.is_some_and(|data| data.is_readable(bytes));
    if !is_readable {
        return Ok(());
    }
    for owner in owners.values::<Option<Obj>>() {
        let Some(owner) = owner else {
            writeln!(f, "  - empty")?;
            continue;
        };
        if !owner.is_readable(64) || !owner.is_alive() {
            writeln!(f, "  - no longer exists")?;
            continue;
        }
        let place = location(owner);
        let distance = at
            .zip(place)
            .map_or(-1.0, |(a, b)| a.distance_xy(b) / 100.0);
        let holds = match owner.get::<Option<Obj>>("ParkingSlotVehicle").flatten() {
            None => "nothing",
            on if on == vehicle => "this vehicle",
            Some(_) => "another vehicle",
        };
        writeln!(
            f,
            "  - {} ({}) at {}, {distance:.0} m away, space {}, holds {holds}",
            owner.name().text(),
            class_name(owner),
            point(place),
            owner
                .get::<FString>("ParkingID")
                .map(|id| id.text())
                .unwrap_or_default()
        )?;
    }
    Ok(())
}

fn write_functions(f: &mut dyn Write, world: &World, info: Obj, vehicle: Obj) -> io::Result<()> {
    let washable = info.get_obj("WashableVehicle");
    let component = vehicle.get_obj("BP_CarPartAndVehicleComponent");
    let functions = [
        (Some(info), "InstallPartInSlot"),
        (Some(info), "SetPartDurability"),
        (Some(info), "SetupFuses"),
        (Some(info), "SetupTirePressure"),
        (Some(info), "ClearExhaustHoles"),
        (Some(info), "SetRustValue"),
        (Some(info), "SetDirtValue"),
        (Some(info), "GetVehicleAdjustedPrice"),
        (Some(info), "StartVehicleScoreCheck"),
        (Some(info), "EndVehicleScoreCheck"),
        (Some(vehicle), "SetCarPlates"),
        (washable, "SetCarPlates"),
        (component, "SetFluidDurability"),
        (Some(vehicle), "SetEngineIssue"),
        (Some(vehicle), "SetRadiatorIssue"),
        (Some(vehicle), "SetFuel"),
        (Some(vehicle), "K2_SetActorLocationAndRotation"),
        (world.system, "LineTraceSingle"),
        (world.system, "BoxTraceSingle"),
        (Some(world.game_mode), "SpawnCarFromUndergroundGarage"),
        (Some(world.game_mode), "IsVehicleLimitReached"),
        (world.garage, "GetFilepathForMaskSave"),
    ];
    for (object, function) in functions {
        writeln!(f, "  function {function:<26} {}", check(object, function))?;
    }
    Ok(())
}
