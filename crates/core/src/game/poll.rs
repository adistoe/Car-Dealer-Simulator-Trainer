//! Regular check, a few times per second.

use std::collections::BTreeSet;
use std::time::Duration;

use super::area_loading::{release_area_tick, release_tick};
use super::auto_sell::{Sale, SellRules, sell_tick};
use super::car_offers::{CarOffer, OfferRules, offer_tick};
use super::contracts::{Offers, deal_tick};
use super::driving::Driving;
use super::extras::{Extras, extras_tick};
use super::items::{CatalogItem, ItemList, Store, read_catalog, read_items};
use super::negotiation::{
    TalkReport, TalkRules, is_negotiating, online_tick, open_menu, talk_tick,
};
use super::pawn_shop::force_tick;
use super::races::{RaceRules, race_tick};
use super::safes::{SafeReport, SafeRules, lock_tick, safe_tick};
use super::sale_ads::{QueueReport, Waiting, next_for_sale};
use super::shop;
use super::showroom::{ShowRules, showroom_tick};
use super::tow_transporter::transport_tick;
use super::tracker;
use super::trucks::{TruckReport, truck_tick};
use super::tuning_orders::{OrderReport, OrderRules, order_tick};
use super::types::{Lock, OpenMenu, Snapshot, World};
use super::vehicles::{Reader, car_id, find_infos};
use crate::sync::Shared;
use crate::ue::{Call, Obj, Result};

/// What to do during a check.
#[derive(Clone, Debug)]
pub struct PollRequest {
    pub talk: TalkRules,
    /// Help with the odometer mini game
    pub odometer: bool,
    /// Vehicles that not even the extras for driving may change
    pub hard_locked: BTreeSet<String>,
    /// Keep the vehicle list up to date
    pub live: bool,
    /// Offers do not run out
    pub hold: bool,
    /// The pawn shop accepts everything
    pub force: bool,
    pub trucks: bool,
    /// How many times as fast the transporter is
    pub transport: f64,
    pub extras: Extras,
    pub races: RaceRules,
    pub sell: SellRules,
    /// Customers who sell or exchange their vehicle
    pub car_offers: OfferRules,
    /// Customers who want their vehicle tuned
    pub orders: OrderRules,
    pub safes: SafeRules,
    pub show: Option<ShowRules>,
    /// Vehicles waiting to be put up for sale
    pub waiting: Vec<Waiting>,
    /// Keep looking for the parking spaces
    pub track: bool,
    /// Which items to read
    pub items: Option<Store>,
    pub catalog: bool,
    /// Garage vehicles waiting for their wash
    pub pending: Vec<String>,
}

/// What was found and done during a check.
#[derive(Clone, Debug, Default)]
pub struct PollReport {
    /// The vehicle the player is sitting in
    pub current: Option<String>,
    /// The pending vehicles that are on the map now
    pub on_map: Vec<String>,
    /// The odometer mini game is open
    pub odometer: bool,
    /// The new vehicle list, if it is complete
    pub snapshot: Option<Snapshot>,
    pub talk: TalkReport,
    /// The balance of the player
    pub money: Option<f64>,
    /// Whether the shop is open
    pub shop_open: Option<bool>,
    /// What the player has open
    pub menu: Option<OpenMenu>,
    pub offers: Offers,
    pub sale: Option<Sale>,
    pub car_offer: Option<CarOffer>,
    pub order: Option<OrderReport>,
    pub trucks: TruckReport,
    pub safes: SafeReport,
    /// The vehicle that was put into the showroom
    pub shown: Option<String>,
    /// The result if a race was ended
    pub race: Option<Result<()>>,
    pub queue: Option<QueueReport>,
    pub items: Option<ItemList>,
    pub catalog: Option<Vec<CatalogItem>>,
}

static READER: Shared<Option<Reader>> = Shared::new(None);

fn read_live() -> Option<Snapshot> {
    let mut reader = READER.take().unwrap_or_default();
    let snapshot = reader.step(Some(Duration::from_millis(4)));
    READER.set(Some(reader));
    snapshot
}

/// Checks everything. Returns `None` if no save is loaded.
pub fn poll(request: &PollRequest) -> Option<PollReport> {
    let world = World::find().ok()?;
    let mut report = PollReport::default();
    let talk = &request.talk;
    if talk.factor != 1.0 && (talk.buying || talk.selling) {
        talk_tick(&world, talk, &mut report.talk);
        online_tick(&world, talk, &mut report.talk);
    }
    let is_quiet = !report.talk.open;
    // At most a few milliseconds per check
    if request.live && is_quiet {
        tracker::step();
        report.snapshot = read_live();
    }
    let needs_tracker = request.track || request.safes.keep || request.extras.needs_tracker();
    if needs_tracker && !request.live {
        tracker::step(); // finds the parking spaces again after the player was away
    }
    if is_quiet {
        if request.sell.on_site || request.sell.online {
            report.sale = sell_tick(&world, &request.sell);
        }
        if request.car_offers.is_active() && report.sale.is_none() {
            report.car_offer = offer_tick(&world, &request.car_offers);
        }
        if report.sale.is_none() && report.car_offer.is_none() {
            report.order = order_tick(&world, &request.orders);
        }
        report.shown = request
            .show
            .as_ref()
            .and_then(|show| showroom_tick(&world, show));
        if !request.waiting.is_empty() && !is_negotiating(&world) {
            report.queue = next_for_sale(&world, &request.waiting);
        }
    }
    if request.trucks {
        report.trucks = truck_tick(&world);
    }
    transport_tick(&world, request.transport);
    let pawn = world.player();
    if let Some((pawn, controller)) =
        pawn.and_then(|pawn| Some((pawn, pawn.get_obj("Controller")?)))
    {
        lock_tick(pawn, controller, request.safes.keep, request.safes.instant);
        if request.safes.take {
            report.safes = safe_tick(&world, controller, &request.safes.locked);
        }
    }
    report.items = request.items.and_then(|store| read_items(&world, store));
    if request.catalog && report.items.is_some() {
        report.catalog = read_catalog(&world);
    }
    report.race = race_tick(&world, request.races);
    release_area_tick();
    release_tick(&world);
    let is_hard_locked = |holder: Obj, name: &str| {
        let info = holder.get_obj(name);
        info.is_some_and(|info| request.hard_locked.contains(&car_id(info)))
    };
    let mut extras = request.extras;
    if pawn.is_some_and(|pawn| {
        pawn.is_a("BP_VehicleBase_C") && is_hard_locked(pawn, "VehicleInfoObject")
    }) {
        extras.fuel = false;
        extras.driving = Driving::default();
    }
    report.money = extras_tick(&world, pawn, &extras);
    report.shop_open = shop::is_open(&world);
    report.menu = open_menu(&world);
    force_tick(request.force);
    report.offers = deal_tick(&world, request.hold);
    if let Some(pawn) = pawn {
        if pawn.is_a("BP_VehicleBase_C") {
            report.current = pawn.get_obj("VehicleInfoObject").map(car_id);
        } else if request.odometer
            && pawn.is_a("BP_OdometerFraud_C")
            && !is_hard_locked(pawn, "VehicleObject")
        {
            report.odometer = help_with_odometer(pawn).is_some();
        }
    }
    if !request.pending.is_empty() {
        report.on_map = find_infos(&world)
            .unwrap_or_default()
            .iter()
            .filter(|info| !info.garage && info.lock() == Lock::Free)
            .map(|info| info.id())
            .filter(|id| request.pending.contains(id))
            .collect();
    }
    Some(report)
}

/// Wear is log10(resistance), and the resistance only builds up below the mileage limit. A limit
/// above the current mileage means no resistance and therefore no wear at all.
fn help_with_odometer(game: Obj) -> Option<()> {
    const LIMIT: i32 = 2_000_000_000;
    let info = game.get_obj("VehicleObject")?;
    let is_for_sale = info.get::<Option<Obj>>("VehicleOffer")?.is_some();
    let limit: i32 = game.get("CurrentOdometerMileageLimit")?;
    let wear: f64 = game.get("CurrentOdometerDurability")?;
    if is_for_sale {
        return None;
    }
    if limit != LIMIT || wear != 0.0 {
        game.set("CurrentOdometerMileageLimit", LIMIT);
        game.set("CurrentOdometerDurability", 0.0);
        if let Some(widget) = game.get_obj("WidgetInstance") {
            let _ = Call::new(widget, "SetDuration").arg("Duration", 0.0).run();
        }
    }
    Some(())
}
