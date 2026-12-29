//! Fulfills dealer and B2B contracts from anywhere.
//!
//! The wholesaler checks the vehicles on the transporter, completes the contract and then deletes
//! them. This does the same with fitting vehicles, wherever they are parked. Only the check needs all
//! vehicles: without it, the game completes the contract with those it gets and pays only for them.

use std::collections::BTreeSet;

use super::contracts::{
    COMPLETED, Deal, NOT_COLLECTED, NOT_READABLE, NOT_UNLOCKED, STILL_PENDING, game_now, read_deal,
};
use super::extras::economy;
use super::parking::{Truck, check_movable};
use super::rows::Row;
use super::tracker::{self, Manager};
use super::types::{Info, Lock, World};
use super::vehicles::{
    COLORS, body_type, car_name, color_of, find_infos, is_service_vehicle, preset, safes_in,
    vehicle_value,
};
use crate::log;
use crate::ue::{Call, Obj, Result};

/// What a dealer contract asks for; B2B contracts have their own limits
const DEALER_CONDITION: f64 = 0.95;

/// The game accepts a condition that is this close to the limit
const TOLERANCE: f64 = 0.001;

/// A vehicle with this color fits every B2B contract
const ANY_COLOR: usize = 19;

/// A vehicle that a contract asks for.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Wanted {
    kind: u8,
    color: usize,
    /// Only B2B contracts ask for a brand
    brand: Option<u8>,
    body: f64,
    parts: f64,
}

impl Wanted {
    fn read(deal: Deal, row: Row) -> Option<Self> {
        let is_b2b = deal == Deal::B2b;
        let condition = |name| {
            if is_b2b {
                row.get::<f64>(name)
            } else {
                Some(DEALER_CONDITION)
            }
        };
        Some(Self {
            kind: row.get("VehicleType")?,
            color: row.get::<u8>("RequiredColor")?.into(),
            brand: if is_b2b {
                Some(row.get("RequiredCarBrand")?)
            } else {
                None
            },
            body: condition("MinBodyCondition")?,
            parts: condition("MinMechCondition")?,
        })
    }

    /// The same rules as `CompareCarToOrder` in the game.
    fn fits(&self, car: &Traits) -> bool {
        let has_color = car.color == self.color || (self.brand.is_some() && car.color == ANY_COLOR);
        car.kind == self.kind
            && has_color
            && self.brand.is_none_or(|brand| brand == car.brand)
            && car.body >= self.body - TOLERANCE
            && car.parts >= self.parts - TOLERANCE
    }
}

/// What a contract looks at.
#[derive(Clone, Copy, Debug)]
struct Traits {
    kind: u8,
    color: usize,
    brand: u8,
    body: f64,
    parts: f64,
}

impl Traits {
    fn read(info: Obj) -> Option<Self> {
        let score = |function| {
            Call::new(info, function)
                .run()
                .and_then(|mut r| r.out::<f64>("Score"))
                .ok()
        };
        Some(Self {
            kind: preset(info, "BodyType")?,
            color: color_of(info)?,
            brand: preset(info, "Brand")?,
            body: score("GetScoreForBodyWork")?,
            parts: score("GetScoreForParts")?,
        })
    }
}

/// An own vehicle that may be handed over.
struct Candidate {
    info: Info,
    vehicle: Obj,
    id: String,
    traits: Traits,
    is_loaded: bool,
    has_safe: bool,
    value: f64,
}

/// Finds a vehicle for each entry of a contract. Vehicles at the front are preferred.
fn assign(wanted: &[Wanted], cars: &[Traits]) -> Vec<Option<usize>> {
    /// Finds a place for the vehicle; others move to another entry if they have to.
    fn place(
        car: usize,
        wanted: &[Wanted],
        cars: &[Traits],
        chosen: &mut [Option<usize>],
        tried: &mut [bool],
    ) -> bool {
        for entry in 0..wanted.len() {
            if tried[entry] || !wanted[entry].fits(&cars[car]) {
                continue;
            }
            tried[entry] = true;
            if chosen[entry].is_none_or(|other| place(other, wanted, cars, chosen, tried)) {
                chosen[entry] = Some(car);
                return true;
            }
        }
        false
    }

    let mut chosen = vec![None; wanted.len()];
    for car in 0..cars.len() {
        place(
            car,
            wanted,
            cars,
            &mut chosen,
            &mut vec![false; wanted.len()],
        );
    }
    chosen
}

/// A vehicle that would be handed over.
#[derive(Clone, Debug, PartialEq)]
pub struct Delivery {
    pub id: String,
    pub name: String,
    pub color: &'static str,
    pub value: f64,
}

pub const CHANGED: &str = "The contract or a vehicle has changed. Try again";

/// What the player has agreed to.
#[derive(Clone, Debug, PartialEq)]
pub struct Order {
    /// What the contract asked for at that time
    pub wanted: Vec<Wanted>,
    /// How many vehicles may be missing
    pub missing: usize,
}

impl Order {
    /// Whether it still applies to a contract if `found` of `chosen` vehicles fit.
    fn allows(&self, wanted: &[Wanted], chosen: usize, found: usize) -> bool {
        self.wanted == wanted && found == chosen && found + self.missing == wanted.len()
    }
}

/// The vehicles found for a contract.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Selection {
    pub wanted: Vec<Wanted>,
    pub cars: Vec<Delivery>,
    /// Body type and color of those that were not found
    pub missing: Vec<(&'static str, &'static str)>,
}

/// An open contract with everything needed to fulfill it.
struct Contract {
    deal: Deal,
    world: World,
    manager: Obj,
    delivery: Obj,
    wanted: Vec<Wanted>,
}

impl Contract {
    fn open(deal: Deal) -> Result<Self> {
        let world = World::find()?;
        let economy = economy(&world)
            .filter(|_| world.is_loaded())
            .ok_or(NOT_READABLE)?;
        let now = game_now(economy).ok_or(NOT_READABLE)?;
        let manager = deal.object().ok_or(NOT_READABLE)?;
        let delivery = tracker::manager(Manager::WholesalerDelivery).ok_or(NOT_READABLE)?;
        let offer = read_deal(deal, Some(economy), now);
        if !offer.found {
            return Err(NOT_READABLE.into());
        }
        if !offer.unlocked {
            return Err(NOT_UNLOCKED.into());
        }
        if !offer.open {
            return Err("There is no open contract right now".into());
        }
        if deal.status(manager) == Some(NOT_COLLECTED) {
            return Err(STILL_PENDING.into());
        }
        let wanted = deal
            .rows(manager, "OrderArray")
            .and_then(|rows| {
                rows.iter()
                    .map(|row| Wanted::read(deal, row))
                    .collect::<Option<Vec<_>>>()
            })
            .filter(|wanted| !wanted.is_empty())
            .ok_or(NOT_READABLE)?;
        Ok(Self {
            deal,
            world,
            manager,
            delivery,
            wanted,
        })
    }

    /// The game's `EWholesalerContractType`.
    fn kind(&self) -> u8 {
        if self.deal == Deal::B2b { 2 } else { 1 }
    }

    /// The vehicles that may be handed over: first those on the transporter, then those without a
    /// safe in the trunk, the cheapest first.
    fn candidates(&self, may_use: impl Fn(&str) -> bool) -> Result<Vec<Candidate>> {
        let pawn = self.world.player().ok_or("Player not found")?;
        let truck = Truck::find(&self.world);
        let read = |info: Info| {
            let id = info.id();
            let vehicle = info.vehicle()?;
            if !may_use(&id)
                || info.lock() != Lock::Free
                || is_service_vehicle(&id, Some(vehicle))
                || vehicle == pawn
            {
                return None;
            }
            let carrier = truck.as_ref().filter(|truck| truck.carries(vehicle));
            let is_free = match carrier {
                Some(truck) => !truck.busy,
                None => check_movable(vehicle, pawn, false).is_ok(),
            };
            let traits = Traits::read(info.obj)?;
            let is_wanted = self.wanted.iter().any(|wanted| wanted.fits(&traits));
            (is_free && is_wanted).then(|| Candidate {
                info,
                vehicle,
                id,
                traits,
                is_loaded: carrier.is_some(),
                has_safe: !safes_in(vehicle).is_empty(),
                value: vehicle_value(info.obj),
            })
        };
        let infos = find_infos(&self.world).ok_or(NOT_READABLE)?;
        let mut cars: Vec<Candidate> = infos.into_iter().filter_map(read).collect();
        cars.sort_by(|a, b| {
            (!a.is_loaded, a.has_safe)
                .cmp(&(!b.is_loaded, b.has_safe))
                .then(a.value.total_cmp(&b.value))
        });
        Ok(cars)
    }

    fn assign(&self, cars: &[Candidate]) -> Vec<Option<usize>> {
        let traits: Vec<Traits> = cars.iter().map(|car| car.traits).collect();
        assign(&self.wanted, &traits)
    }

    fn is_completed(&self) -> bool {
        self.deal.status(self.manager) == Some(COMPLETED)
    }
}

/// Looks for vehicles that fulfill the contract, without those in `keep`.
pub fn select_cars(deal: Deal, keep: &BTreeSet<String>) -> Result<Selection> {
    let contract = Contract::open(deal)?;
    let cars = contract.candidates(|id| !keep.contains(id))?;
    let mut selection = Selection {
        wanted: contract.wanted.clone(),
        ..Selection::default()
    };
    let color_name = |color: usize| COLORS.get(color).map_or("?", |color| color.name);
    for (chosen, wanted) in contract.assign(&cars).into_iter().zip(&contract.wanted) {
        match chosen.map(|index| &cars[index]) {
            Some(car) => selection.cars.push(Delivery {
                id: car.id.clone(),
                name: car_name(&contract.world, car.info.obj, &car.id),
                color: color_name(car.traits.color),
                value: car.value,
            }),
            None => selection
                .missing
                .push((body_type(wanted.kind), color_name(wanted.color))),
        }
    }
    Ok(selection)
}

/// Hands over these vehicles and completes the contract. Returns what the game pays.
pub fn fulfill(deal: Deal, order: &Order, ids: &[String]) -> Result<f64> {
    let contract = Contract::open(deal)?;
    let mut cars = contract.candidates(|id| ids.iter().any(|chosen| chosen == id))?;
    let found = contract.assign(&cars).iter().flatten().count();
    if cars.len() != found || !order.allows(&contract.wanted, ids.len(), found) {
        return Err(CHANGED.into());
    }
    // The game takes the first entry that fits, so vehicles with the least choice go first.
    cars.sort_by_key(|car| {
        let fitting = contract.wanted.iter().filter(|w| w.fits(&car.traits));
        fitting.count()
    });
    let vehicles: Vec<Option<Obj>> = cars.iter().map(|car| Some(car.vehicle)).collect();
    let missing = order.missing;
    if missing == 0
        && !Call::new(contract.delivery, "VerifyContractRequirements")
            .arg("ContractType", contract.kind())
            .array("LoadedVehicles", &vehicles)
            .run()?
            .out::<bool>("ReturnValue")?
    {
        return Err("The game does not accept these vehicles".into());
    }

    // Nothing may be missing once the game has paid.
    let complete = Call::new(contract.delivery, "CompleteContractAndGrantReward")
        .arg("ContractType", contract.kind())
        .array("DeliveredVehicles", &vehicles)
        .prepare()?;
    let truck = Truck::find(&contract.world).map(|truck| truck.obj);
    let mut removals = Vec::new();
    for car in &cars {
        if car.is_loaded {
            let release = Call::new(truck, "ForceReleaseVehicle").arg("Vehicle", car.vehicle);
            removals.push(release.prepare()?);
        }
        let destroy = Call::new(contract.world.game_mode, "DestroyVehicle")
            .text("CarID", &car.id)
            .arg("TemporaryDestroy", false)
            .arg("SkipGenericEventRemoval", false);
        removals.push(destroy.prepare()?);
    }
    complete.run();
    if !contract.is_completed() {
        return Err("The game did not complete the contract".into());
    }
    for removal in removals {
        removal.run();
    }

    // The player may have announced this delivery on the computer.
    let active = Call::new(contract.delivery, "GetActiveContractType")
        .run()
        .and_then(|mut r| r.out::<u8>("ReturnValue"));
    if active == Ok(contract.kind())
        && let Err(error) = Call::new(contract.delivery, "CancelContractDelivery").run()
    {
        log!("contract {deal:?}: {error}");
    }
    let value = cars.iter().map(|car| car.value).sum();
    log!("contract {deal:?}: fulfilled for {value:.0} with {ids:?}, {missing} missing");
    Ok(value)
}

#[cfg(test)]
mod tests {
    use super::*;

    const WANTED: Wanted = Wanted {
        kind: 1,
        color: 3,
        brand: None,
        body: DEALER_CONDITION,
        parts: DEALER_CONDITION,
    };

    const CAR: Traits = Traits {
        kind: 1,
        color: 3,
        brand: 7,
        body: 1.0,
        parts: 1.0,
    };

    #[test]
    fn dealers_do_not_ask_for_a_brand() {
        assert!(WANTED.fits(&CAR));
        assert!(!WANTED.fits(&Traits { kind: 2, ..CAR }));
        assert!(!WANTED.fits(&Traits { color: 4, ..CAR }));
        let any = Traits {
            color: ANY_COLOR,
            ..CAR
        };
        assert!(!WANTED.fits(&any));
    }

    #[test]
    fn b2b_contracts_ask_for_a_brand() {
        let wanted = Wanted {
            brand: Some(7),
            ..WANTED
        };
        assert!(wanted.fits(&CAR));
        assert!(!wanted.fits(&Traits { brand: 8, ..CAR }));
        assert!(wanted.fits(&Traits {
            color: ANY_COLOR,
            ..CAR
        }));
    }

    #[test]
    fn the_condition_may_be_just_below_the_limit() {
        assert!(WANTED.fits(&Traits {
            body: 0.9495,
            ..CAR
        }));
        assert!(!WANTED.fits(&Traits { body: 0.94, ..CAR }));
        assert!(!WANTED.fits(&Traits { parts: 0.94, ..CAR }));
    }

    #[test]
    fn the_first_vehicles_are_preferred() {
        let mut chosen = assign(&[WANTED; 2], &[CAR; 3]);
        chosen.sort_unstable();
        assert_eq!(chosen, [Some(0), Some(1)]);
        assert_eq!(assign(&[WANTED; 2], &[CAR]), [Some(0), None]);
    }

    #[test]
    fn only_the_agreed_number_may_be_missing() {
        let order = |missing| Order {
            wanted: vec![WANTED; 2],
            missing,
        };
        assert!(order(0).allows(&[WANTED; 2], 2, 2));
        assert!(!order(0).allows(&[WANTED; 2], 1, 1));
        assert!(order(1).allows(&[WANTED; 2], 1, 1));
        assert!(order(2).allows(&[WANTED; 2], 0, 0));
        // A chosen vehicle no longer fits or was taken out
        assert!(!order(0).allows(&[WANTED; 2], 2, 1));
        assert!(!order(1).allows(&[WANTED; 2], 0, 0));
        // Another contract
        let other = Wanted { color: 4, ..WANTED };
        assert!(!order(2).allows(&[WANTED, other], 0, 0));
    }

    #[test]
    fn vehicles_make_room_for_others() {
        let red = Wanted {
            brand: Some(7),
            ..WANTED
        };
        let blue = Wanted { color: 4, ..red };
        let any = Traits {
            color: ANY_COLOR,
            ..CAR
        };
        assert_eq!(assign(&[red, blue], &[any, CAR]), [Some(1), Some(0)]);
    }
}
