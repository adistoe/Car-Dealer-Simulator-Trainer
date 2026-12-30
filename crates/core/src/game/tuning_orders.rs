//! Customers who want their vehicle tuned: answers them, tunes the vehicles and hands them back.

use std::collections::{BTreeMap, BTreeSet};
use std::time::{Duration, Instant};

use super::auto_sell::{close_talk, is_waiting, open_talk, restore_view, view_target};
use super::extras;
use super::parking::{
    NO_FREE_SPACE, NOT_LOADED, Slot, Spot, check_movable, find_space, hand_back_slots,
    is_slot_clear, move_vehicle,
};
use super::timer::Throttle;
use super::tracker::{self, Manager};
use super::tuning::{PartKind, Plan};
use super::types::{Info, Place, World};
use super::vehicles::{car_id, car_name};
use super::world::{call_logged, is_menu_open};
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, FArray, FName, FRotator, MapView, Obj, Result, Weak};

/// The type of these customers in the game
const WANTS_TUNING: u8 = 4;
/// Where the game keeps the open window
const WIDGET: &str = "ServiceCarWidget";
/// How long a problem is left alone
const PAUSE: Duration = Duration::from_secs(60);

/// What to do with customers who want their vehicle tuned.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum OrderMode {
    #[default]
    ByPlayer,
    Reject,
    Accept,
    /// Also tunes the vehicles and hands them back
    Tune,
}

impl OrderMode {
    pub const ALL: [Self; 4] = [Self::ByPlayer, Self::Reject, Self::Accept, Self::Tune];
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct OrderRules {
    pub mode: OrderMode,
    /// Vehicles that are not touched
    pub locked: BTreeSet<String>,
}

#[derive(Clone, Debug, PartialEq)]
pub enum OrderEvent {
    Accepted,
    TurnedDown,
    Tuned,
    /// With the payment
    HandedBack(f64),
    /// Left to the player, with the reason
    Left(String),
}

/// What was done for a customer.
#[derive(Clone, Debug, PartialEq)]
pub struct OrderReport {
    pub name: String,
    pub event: OrderEvent,
}

/// The vehicles that cannot be finished right now, until when and why
static FAILED: Shared<BTreeMap<String, (Instant, String)>> = Shared::new(BTreeMap::new());

fn flag(order: Obj, function: &str, result: &str) -> bool {
    Call::new(order, function)
        .run()
        .and_then(|mut r| r.out(result))
        .unwrap_or(false)
}

fn is_completed(order: Obj) -> bool {
    flag(order, "IsCompleted", "IsCompleted")
}

fn is_canceled(order: Obj) -> bool {
    flag(order, "IsCanceled", "ReturnValue")
}

/// The orders in work.
fn orders(manager: Obj) -> Vec<Obj> {
    manager
        .prop("VehiclesInService")
        .and_then(|prop| MapView::new(prop, *manager))
        .map(|map| {
            let orders = map.items.iter();
            orders
                .filter_map(|(_, order)| order.read::<Option<Obj>>(0))
                .filter(|order| order.is_alive())
                .collect()
        })
        .unwrap_or_default()
}

/// Everything needed to serve the customers.
struct Service<'a> {
    world: &'a World,
    controller: Obj,
    pawn: Obj,
    manager: Obj,
    clients: Vec<Obj>,
    rules: &'a OrderRules,
}

impl Service<'_> {
    fn report(&self, info: Obj, event: OrderEvent) -> OrderReport {
        let name = car_name(self.world, info, &car_id(info));
        log!("tuning customer, {name}: {event:?}");
        OrderReport { name, event }
    }

    /// Answers a new customer. Opens the window of the game and closes it within the same frame.
    fn answer(&self) -> Option<OrderReport> {
        /// A customer who could not be answered is left alone for a while.
        static TRIED: Shared<Option<(Weak, Instant)>> = Shared::new(None);
        /// The customer the player was told about
        static LEFT: Shared<Option<Weak>> = Shared::new(None);

        let tried = TRIED.get().filter(|(_, until)| Instant::now() < *until);
        let client = self.clients.iter().copied().find(|&client| {
            is_waiting(client, WANTS_TUNING)
                && client.get("IsCarPickupCustomer") == Some(false)
                && !tried.is_some_and(|(tried, _)| tried.is(client))
        })?;
        let talk = client.get_obj("BP_NegatiationComp")?;
        let info = client
            .get_obj("CurrentVehicle")?
            .get_obj("VehicleInfoObject")?;
        let accept = self.rules.mode != OrderMode::Reject;
        if accept && self.world.is_vehicle_limit_reached() {
            if LEFT.get().is_some_and(|left| left.is(client)) {
                return None;
            }
            LEFT.set(Some(Weak::new(client)));
            let reason = "the vehicle limit is reached".to_owned();
            return Some(self.report(info, OrderEvent::Left(reason)));
        }
        TRIED.set(Some((Weak::new(client), Instant::now() + PAUSE)));
        let view = view_target(self.controller);
        open_talk(self.controller, client);
        let widget = talk
            .get_obj(WIDGET)
            .filter(|_| client.get("IsInNegotiation") == Some(true));
        let Some(widget) = widget else {
            log!("tuning customer: the talk did not work");
            return None;
        };
        close_talk(self.controller, talk, WIDGET, widget, accept);
        restore_view(self.controller, view);
        // The talk hides the player.
        if self.pawn.get("bHidden") == Some(true) {
            call_logged(Call::new(self.pawn, "SetActorHiddenInGame").arg("bNewHidden", false));
        }
        if accept && info.get("PlayerOwned") != Some(true) {
            log!("tuning customer: the order was not accepted");
            return None;
        }
        TRIED.set(None);
        Some(self.report(
            info,
            if accept {
                OrderEvent::Accepted
            } else {
                OrderEvent::TurnedDown
            },
        ))
    }

    /// The customer who waits for this vehicle.
    fn pickup_client(&self, order: Obj) -> Option<Obj> {
        self.clients.iter().copied().find(|&client| {
            client.get("IsCarPickupCustomer") == Some(true)
                && client.get_obj("ServiceData") == Some(order)
                && is_waiting(client, WANTS_TUNING)
        })
    }

    /// Continues with the vehicles of the customers, until something is worth a report.
    fn work(&self) -> Option<OrderReport> {
        let orders = orders(self.manager);
        if orders.is_empty() {
            return None;
        }
        let slots = hand_back_slots(self.world);
        for order in orders {
            let vehicle = order
                .get_obj("Vehicle")
                .and_then(|info| Some((info, info.get_obj("Vehicle")?)));
            let Some((info, vehicle)) = vehicle else {
                continue; // not loaded yet
            };
            let id = car_id(info);
            let is_paused = FAILED
                .lock()
                .get(&id)
                .is_some_and(|(until, _)| Instant::now() < *until);
            // The player drives it, or a job uses it.
            if is_paused || vehicle == self.pawn || self.rules.locked.contains(&id) {
                continue;
            }
            match self.serve(order, info, &id, vehicle, &slots) {
                Ok(Some(event)) => {
                    FAILED.lock().remove(&id);
                    return Some(self.report(info, event));
                }
                Ok(None) => {}
                Err(error) => {
                    let why = error.as_str().to_owned();
                    let old = FAILED
                        .lock()
                        .insert(id, (Instant::now() + PAUSE, why.clone()));
                    // The player is told only once about the same problem.
                    if old.is_none_or(|(_, old)| old != why) {
                        return Some(self.report(info, OrderEvent::Left(why)));
                    }
                }
            }
        }
        None
    }

    /// Does the next step for one vehicle.
    fn serve(
        &self,
        order: Obj,
        info: Obj,
        id: &str,
        vehicle: Obj,
        slots: &[Slot],
    ) -> Result<Option<OrderEvent>> {
        let is_canceled = is_canceled(order);
        let is_completed = is_completed(order);
        if !is_canceled && !is_completed {
            return self.tune(order, info, id, vehicle);
        }
        let parked = slots
            .iter()
            .find(|slot| slot.obj.get_obj("ParkingSlotVehicle") == Some(vehicle));
        if let Some(client) = self.pickup_client(order) {
            let wanted = client.get_obj("SelectedParking");
            if parked.is_some_and(|slot| Some(slot.obj) == wanted) {
                let reward = match (is_completed, is_canceled) {
                    (true, false) => 1.0,
                    (true, true) => 0.5,
                    (false, _) => 0.0,
                };
                return self.hand_back(client, order, reward).map(Some);
            }
            let slot = slots.iter().find(|slot| Some(slot.obj) == wanted);
            let Some(slot) = slot.filter(|slot| is_slot_clear(slot.obj)) else {
                return Ok(None);
            };
            self.park(info, id, vehicle, || Ok(slot.spot()))?;
        } else if !is_canceled && parked.is_none() {
            self.park(info, id, vehicle, || {
                find_space(self.world, Place::HAND_BACK, Some(vehicle), false)
            })?;
        }
        Ok(None) // the customer comes on their own
    }

    /// Installs what is missing, over several checks.
    fn tune(&self, order: Obj, info: Obj, id: &str, vehicle: Obj) -> Result<Option<OrderEvent>> {
        static PLAN: Shared<Option<(String, Plan)>> = Shared::new(None);

        check_free(info, vehicle, self.pawn)?;
        let plan = PLAN.take().filter(|(other, _)| other == id);
        let mut plan = match plan {
            Some((_, plan)) => plan,
            None => Plan::random(&missing_kinds(order)?),
        };
        let data = Info {
            obj: info,
            garage: false,
        };
        if !plan.step(self.world, data, id, vehicle)? {
            PLAN.set(Some((id.to_owned(), plan)));
            return Ok(None);
        }
        if is_completed(order) {
            Ok(Some(OrderEvent::Tuned))
        } else {
            Err("the game does not accept the parts".into())
        }
    }

    /// Puts the vehicle on a space for the customer. The space notices it a little later.
    fn park(
        &self,
        info: Obj,
        id: &str,
        vehicle: Obj,
        find: impl FnOnce() -> Result<Spot>,
    ) -> Result<()> {
        static MOVED: Shared<Option<(String, Instant)>> = Shared::new(None);
        static NEXT: Throttle = Throttle::new();

        let moved = MOVED.get().filter(|(other, _)| other == id);
        if let Some((_, since)) = moved {
            if since.elapsed() < Duration::from_secs(6) {
                return Ok(());
            }
            MOVED.set(None);
            return Err("the hand-back space does not accept the vehicle".into());
        }
        check_free(info, vehicle, self.pawn)?;
        if !NEXT.start(Duration::from_secs(5)) {
            return Ok(());
        }
        let spot = match find() {
            Ok(spot) => spot,
            Err(error) if [NO_FREE_SPACE, NOT_LOADED].contains(&error.as_str()) => return Ok(()),
            Err(error) => return Err(error),
        };
        let level = FRotator {
            yaw: spot.yaw,
            ..FRotator::default()
        };
        move_vehicle(vehicle, spot.position, level)?;
        MOVED.set(Some((id.to_owned(), Instant::now())));
        log!("tuning customer: [{id}] parked for the hand-back");
        Ok(())
    }

    fn hand_back(&self, client: Obj, order: Obj, reward: f64) -> Result<OrderEvent> {
        let money = || {
            extras::economy(self.world)
                .and_then(|economy| economy.get::<f64>("PlayerMoney"))
                .unwrap_or(0.0)
        };
        let before = money();
        let view = view_target(self.controller);
        Call::new(
            client.get_obj("BP_NegatiationComp"),
            "ReturnServicedVehicleToCustomer",
        )
        .arg("RewardPercent", reward)
        .run()?;
        restore_view(self.controller, view);
        if orders(self.manager).contains(&order) {
            return Err("the customer did not take the vehicle back".into());
        }
        Ok(OrderEvent::HandedBack(money() - before))
    }
}

/// Checks that no workshop, lift or tow truck uses the vehicle.
fn check_free(info: Obj, vehicle: Obj, pawn: Obj) -> Result<()> {
    if info
        .get::<FArray>("ReservedBy")
        .is_none_or(|by| by.num != 0)
    {
        return Err("the vehicle is in use".into());
    }
    check_movable(vehicle, pawn, false)
}

/// The kinds of parts that the customer still waits for.
fn missing_kinds(order: Obj) -> Result<Vec<PartKind>> {
    let missing = order
        .living_objects("Requirements")
        .into_iter()
        .filter(|&wish| !flag(wish, "IsValid", "IsValid"));
    missing
        .map(|wish| {
            wish.get::<FName>("PrimaryAssetType")
                .and_then(|kind| PartKind::from_type(&kind.text()))
                .ok_or_else(|| "the wish of the customer is unknown".into())
        })
        .collect()
}

/// Serves the customers, one step per check. Does nothing while the player uses a menu, the tablet
/// or the computer.
pub fn order_tick(world: &World, rules: &OrderRules) -> Option<OrderReport> {
    static NEXT: Throttle = Throttle::new();
    static DLC: Shared<Option<(Instant, bool)>> = Shared::new(None);

    if rules.mode == OrderMode::ByPlayer || !NEXT.start(Duration::from_millis(500)) {
        return None;
    }
    let known = DLC
        .get()
        .filter(|(at, _)| at.elapsed() < Duration::from_secs(30));
    let has_dlc = known.map_or_else(|| world.has_tuning_dlc(), |(_, has_dlc)| has_dlc);
    if known.is_none() {
        DLC.set(Some((Instant::now(), has_dlc)));
    }
    if !has_dlc {
        return None;
    }
    let pawn = world.player()?;
    let controller = pawn.get_obj("Controller").filter(|&pc| !is_menu_open(pc))?;
    let system = world.game_mode.get_obj("CustomerSystem")?;
    tracker::ensure();
    let service = Service {
        world,
        controller,
        pawn,
        manager: tracker::manager(Manager::TuningCustomers)?,
        clients: system.living_objects("OtherClients"),
        rules,
    };
    let report = service.answer();
    if report.is_some() || rules.mode != OrderMode::Tune {
        return report;
    }
    service.work()
}
