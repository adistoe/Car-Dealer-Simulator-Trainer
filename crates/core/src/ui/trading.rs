//! Balance, contracts, sales and safes.

use std::cell::Cell;
use std::collections::BTreeSet;
use std::ops::Range;

use super::dialog::Suggested;
use super::events::EventKind;
use super::format::number;
use super::model_menu::MODEL_KEYS;
use super::sections::Section;
use super::state::State;
use super::{NOT_RESPONDING, TITLE, Ui};
use crate::app::run_on_main;
use crate::game::auto_sell::Sale;
use crate::game::car_offers::{Answer, CarOffer, OfferKind, models_from};
use crate::game::contracts::{
    Deal, DealChange, MINUTE, Offers, TimedOffer, change_deal, deal_tick,
};
use crate::game::deliveries::{CHANGED, Order, Selection, fulfill, select_cars};
use crate::game::extras::{GAME_LIMIT, set_money};
use crate::game::safes::SafeReport;
use crate::game::trucks::TruckReport;
use crate::game::types::{Lock, World};
use crate::jobs::{Job, Task};
use crate::lang::{t, tf};
use crate::log;
use crate::settings::Settings;
use crate::ue::Error;
use crate::win::Window;

/// The factors for the negotiation range, in the order of the list
pub const FACTORS: [f64; 7] = [1.0, 1.5, 2.0, 3.0, 5.0, 10.0, 0.0];

/// In the order of `Deal::ALL`
pub const DEAL_NAMES: [&str; Deal::COUNT] = [
    "Dealer contract",
    "B2B contract",
    "Car fleet",
    "Junkyard fleet",
    "Pawn shop requests",
];

/// A number field. Its lowest number is that of the game.
pub struct NumberField {
    pub label: &'static str,
    /// In the settings
    pub key: &'static str,
    pub least: i32,
    pub most: i32,
    /// What minus and plus change
    pub step: i32,
}

impl NumberField {
    const fn times(label: &'static str, key: &'static str) -> Self {
        Self {
            label,
            key,
            least: 1,
            most: 99,
            step: 1,
        }
    }

    pub fn is_multiplier(&self) -> bool {
        self.least == 1
    }

    /// The number in the field, the lowest one if it is empty.
    pub fn read(&self, field: Window) -> i32 {
        let number = field.text().parse().unwrap_or(self.least);
        number.clamp(self.least, self.most)
    }
}

/// The number fields. Those of a section stand together, see `times_of`.
pub const TIMES: [NumberField; 12] = [
    NumberField::times("Reputation:", "ReputationTimes"),
    NumberField::times("Fame (DLC):", "FameTimes"),
    NumberField::times("Walking speed:", "WalkSpeedTimes"),
    NumberField::times("Jump height:", "JumpHeightTimes"),
    NumberField::times("Number of customers:", "CustomerTimes"),
    NumberField::times("Tow Transporter speed:", "TransporterTimes"),
    NumberField::times("Employee work speed:", "EmployeeTimes"),
    NumberField {
        label: "Max. vehicles on map:",
        key: "VehicleLimit",
        least: GAME_LIMIT,
        most: 999,
        step: 10,
    },
    NumberField::times("Engine power:", "EnginePowerTimes"),
    NumberField::times("Brakes:", "BrakeTimes"),
    NumberField::times("Grip:", "GripTimes"),
    NumberField::times("Day length:", "DayLengthTimes"),
];

/// The lowest number of each field, which changes nothing.
pub const NO_TIMES: [i32; TIMES.len()] = {
    let mut numbers = [1; TIMES.len()];
    let mut index = 0;
    while index < numbers.len() {
        numbers[index] = TIMES[index].least;
        index += 1;
    }
    numbers
};

/// The number fields of a section, as a part of `TIMES`.
pub fn times_of(section: Section) -> Range<usize> {
    match section {
        Section::Player => 0..4,
        Section::Business => 4..8,
        Section::Driving => 8..11,
        Section::Time => 11..TIMES.len(),
        _ => 0..0,
    }
}

/// The index of the fame in `TIMES`
pub const FAME: usize = 1;

pub struct Trading {
    /// The numbers in use, in the order of `TIMES`
    pub times: Cell<[i32; TIMES.len()]>,
    pub balance: Cell<Option<f64>>,
    pub offers: Cell<Offers>,
    /// The lowest price in percent of the vehicle value
    pub minimum: Cell<i32>,
    /// The models to accept from customers, in the order of `OfferKind::ALL`
    pub models: [State<BTreeSet<u8>>; OfferKind::ALL.len()],
    /// The player knows that there is no space for safes
    told_full: Cell<bool>,
}

impl Trading {
    pub fn load(settings: &Settings) -> Self {
        Self {
            times: Cell::new(NO_TIMES),
            balance: Cell::new(None),
            offers: Cell::default(),
            minimum: Cell::new(settings.int("SellMinimum", 90).clamp(1, 300)),
            models: MODEL_KEYS.map(|key| State::new(models_from(&settings.text(key)))),
            told_full: Cell::new(false),
        }
    }
}

fn offer_text(offer: &TimedOffer) -> String {
    if !offer.found {
        return "–".to_owned();
    }
    if !offer.unlocked {
        return t("not unlocked").to_owned();
    }
    if offer.left <= 0 {
        return t("about to change").to_owned();
    }
    let minutes = offer.left / MINUTE;
    let time = format!("{}:{:02}", minutes / 60 % 24, minutes % 60);
    let text = if offer.open {
        "{0} d {1} left"
    } else {
        "new in {0} d {1}"
    };
    tf(text, &[&(minutes / 1440), &time])
}

fn missing_cars(selection: &Selection) -> String {
    let names = selection
        .missing
        .iter()
        .map(|(kind, color)| format!("{} ({})", t(kind), t(color)));
    names.collect::<Vec<_>>().join(", ")
}

fn missing_text(name: &str, selection: &Selection) -> String {
    tf(
        "{0}: only {1} of {2} vehicles found. Missing: {3}",
        &[
            &name,
            &selection.cars.len(),
            &selection.wanted.len(),
            &missing_cars(selection),
        ],
    )
}

/// The question before a contract is completed although vehicles are missing.
fn force_text(name: &str, selection: &Selection) -> String {
    let missing = tf(
        "Missing: {0}\n\nThe game pays nothing for missing vehicles.",
        &[&missing_cars(selection)],
    );
    let question = if selection.cars.is_empty() {
        tf("{0}: fulfill it without any vehicles?", &[&name])
    } else {
        handover_text(name, selection)
    };
    format!("{question}\n\n{missing}")
}

fn handover_text(name: &str, selection: &Selection) -> String {
    let cars: Vec<String> = selection
        .cars
        .iter()
        .map(|car| {
            format!(
                "•  {} ({}), {} $",
                car.name,
                t(car.color),
                number(car.value)
            )
        })
        .collect();
    let value: f64 = selection.cars.iter().map(|car| car.value).sum();
    tf(
        "{0}: hand over these {1} vehicles for {2} $?\n\n{3}\n\nThey are gone afterwards. To keep one of them, lock it in the vehicle table.",
        &[&name, &cars.len(), &number(value), &cars.join("\n")],
    )
}

impl Ui {
    pub fn show_balance(&self) {
        let balance = self.trading.balance.get().map_or("–".to_owned(), number);
        self.controls
            .trade
            .balance
            .set_text(&(t("Balance: ").to_owned() + &balance));
    }

    pub fn change_balance(&self) {
        let amount = self.controls.trade.money.text().parse::<f64>().ok();
        let Some(amount) = amount.filter(|amount| (0.0..=999_999_999.0).contains(amount)) else {
            self.status(t("Enter an amount between 0 and 999'999'999."));
            return;
        };
        let old = self.trading.balance.get().map_or("?".to_owned(), number);
        let question = tf(
            "Change the balance from {0} to {1}?",
            &[&old, &number(amount)],
        );
        if !self.ask(TITLE, &question, Suggested::Yes) {
            return;
        }
        match run_on_main(move || set_money(amount)) {
            None => self.status(t(NOT_RESPONDING)),
            Some(Ok(())) => self.status(&tf("The balance is now {0}.", &[&number(amount)])),
            Some(Err(error)) => self.status(t(error.as_str())),
        }
    }

    pub fn show_deals(&self) {
        for (deal, offer) in self.controls.deals.iter().zip(self.trading.offers.get()) {
            deal.time.update_text(&offer_text(&offer));
        }
    }

    pub fn change_deal(&self, index: usize, change: DealChange) {
        let (deal, name) = (Deal::ALL[index], t(DEAL_NAMES[index]));
        let offer = self.trading.offers.get()[index];
        if change == DealChange::New && offer.open && !offer.busy {
            let question = tf("{0}: replace the open offer with a new one now?", &[&name]);
            if !self.ask(TITLE, &question, Suggested::Yes) {
                return;
            }
        }
        let answer = run_on_main(move || {
            let result = change_deal(deal, change);
            (
                result,
                World::find().ok().map(|world| deal_tick(&world, false)),
            )
        });
        let Some((result, offers)) = answer else {
            self.status(t(NOT_RESPONDING));
            return;
        };
        if let Some(offers) = offers {
            self.trading.offers.set(offers);
            self.show_deals();
        }
        let text = match result {
            Err(error) => {
                log!("offer {deal:?}: {error}");
                t(error.as_str()).to_owned()
            }
            Ok(()) => {
                let new = if change == DealChange::New {
                    t("new offer, ")
                } else {
                    ""
                };
                new.to_owned() + &offer_text(&self.trading.offers.get()[index])
            }
        };
        self.status(&format!("{name}: {text}"));
    }

    /// Vehicles that stay out of contracts because of their lock.
    fn kept_cars(&self) -> BTreeSet<String> {
        self.table.snapshot.with(|snapshot| {
            let kept = |lock| matches!(lock, Lock::ByUser | Lock::Hard | Lock::Waiting);
            let cars = snapshot.cars.iter().filter(|car| kept(car.lock));
            cars.map(|car| car.id.clone()).collect()
        })
    }

    /// Vehicles that will not fit a contract any more once the jobs are done.
    fn cars_taken_by_jobs(&self) -> BTreeSet<String> {
        let takes = |job: &Job| {
            matches!(
                job.task,
                Task::Sale(_)
                    | Task::Paint(_)
                    | Task::Wear(_)
                    | Task::Tune(..)
                    | Task::ResetTuning
                    | Task::Remove
                    | Task::Junk(_)
                    | Task::Fulfill { .. }
            )
        };
        let lineup = self.lineup.get();
        let jobs = lineup.iter().filter(|job| takes(job));
        let mut ids: BTreeSet<String> = jobs.flat_map(|job| job.ids.iter().cloned()).collect();
        if self.run.with(|run| run.job.as_deref().is_some_and(takes)) {
            ids.extend(self.held.get().iter().cloned());
        }
        ids
    }

    /// Hands over fitting vehicles for a dealer or B2B contract, after a confirmation and after the
    /// running and lined up jobs.
    pub fn fulfill_contract(&self, index: usize) {
        let (deal, name) = (Deal::ALL[index], t(DEAL_NAMES[index]));
        let is_same = |job: &Job| matches!(job.task, Task::Fulfill { deal, .. } if deal == index);
        let is_known = self.lineup.with(|jobs| jobs.iter().any(is_same))
            || self.run.with(|run| run.job.as_deref().is_some_and(is_same));
        if is_known {
            self.status(&tf("Lined up: {0}, {1}.", &[&t("Fulfill"), &name]));
            return;
        }
        if !self.refresh(true) {
            return;
        }
        let mut keep = self.kept_cars();
        keep.extend(self.cars_taken_by_jobs());
        let selection = match run_on_main(move || select_cars(deal, &keep)) {
            None => return self.status(t(NOT_RESPONDING)),
            Some(Err(error)) => return self.refuse_contract(deal, &error),
            Some(Ok(selection)) => selection,
        };
        let missing = selection.missing.len();
        if missing > 0 && !self.controls.force.is_checked() {
            self.report(EventKind::Contract, &missing_text(name, &selection));
            return;
        }
        let question = if missing > 0 {
            force_text(name, &selection)
        } else {
            handover_text(name, &selection)
        };
        if !self.ask(TITLE, &question, Suggested::Yes) {
            return;
        }
        let order = Order {
            wanted: selection.wanted,
            missing,
        };
        let ids: Vec<String> = selection.cars.into_iter().map(|car| car.id).collect();
        if self.is_busy() || self.has_next_job() {
            self.line_up(ids, Task::Fulfill { deal: index, order });
        } else {
            self.hand_over(index, &order, &ids);
        }
    }

    /// The turn of a lined up contract. The player has already confirmed the vehicles.
    pub fn fulfill_step(&self, index: usize, order: &Order, ids: &[String]) {
        self.run.update(|run| run.changed = 1);
        if self.refresh(true) {
            let keep = self.kept_cars();
            if ids.iter().any(|id| keep.contains(id)) {
                self.refuse_contract(Deal::ALL[index], &CHANGED.into());
            } else {
                self.hand_over(index, order, ids);
            }
        }
        self.finish("Finished");
    }

    fn hand_over(&self, index: usize, order: &Order, ids: &[String]) {
        let (deal, name) = (Deal::ALL[index], t(DEAL_NAMES[index]));
        let (order, chosen) = (order.clone(), ids.to_vec());
        let answer = run_on_main(move || {
            let result = fulfill(deal, &order, &chosen);
            (
                result,
                World::find().ok().map(|world| deal_tick(&world, false)),
            )
        });
        let Some((result, offers)) = answer else {
            self.status(t(NOT_RESPONDING));
            return;
        };
        if let Some(offers) = offers {
            self.trading.offers.set(offers);
            self.show_deals();
        }
        match result {
            Err(error) => self.refuse_contract(deal, &error),
            Ok(paid) => {
                let mut ticked = self.ticked();
                ticked.retain(|id| !ids.contains(id));
                self.fill(&ticked);
                ids.iter().for_each(|id| self.drop_from_jobs(id));
                self.refresh(true);
                self.report(
                    EventKind::Contract,
                    &tf(
                        "{0} fulfilled: {1} vehicles for {2} $.",
                        &[&name, &ids.len(), &number(paid)],
                    ),
                );
            }
        }
    }

    fn refuse_contract(&self, deal: Deal, error: &Error) {
        log!("contract {deal:?}: {error}");
        let name = t(DEAL_NAMES[deal as usize]);
        self.report(
            EventKind::Contract,
            &format!("{name}: {}", t(error.as_str())),
        );
    }

    /// The lowest price for selling. An empty field keeps the last one.
    pub fn sell_minimum(&self) -> i32 {
        let typed = self.controls.trade.minimum.text().parse().unwrap_or(0);
        if typed < 1 {
            self.trading.minimum.get()
        } else {
            typed.min(300)
        }
    }

    pub fn show_sale(&self, sale: &Sale) {
        let percent = if sale.value > 0.0 {
            format!("{}", (100.0 * sale.price / sale.value).round())
        } else {
            "?".to_owned()
        };
        let text = match (sale.sold, sale.online) {
            (true, true) => "Sold online: {0} for {1} $ ({2} % of the value).",
            (true, false) => "Sold on site: {0} for {1} $ ({2} % of the value).",
            (false, _) => "Customer turned down: {1} $ for {0} ({2} % of the value).",
        };
        let kind = if sale.sold {
            EventKind::Sale
        } else {
            EventKind::Customer
        };
        self.report(
            kind,
            &tf(text, &[&sale.name, &number(sale.price), &percent]),
        );
    }

    pub fn show_car_offer(&self, offer: &CarOffer) {
        let CarOffer { name, own, .. } = offer;
        let price = number(offer.price);
        let kind = if matches!(offer.answer, Answer::Accepted) {
            EventKind::Purchase
        } else {
            EventKind::Customer
        };
        self.report(
            kind,
            &match (offer.kind, offer.answer) {
                (OfferKind::Sale, Answer::Accepted) => {
                    tf("Bought from a customer: {0} for {1} $.", &[name, &price])
                }
                (OfferKind::Sale, Answer::TurnedDown) => tf(
                    "Customer turned down: wanted to sell {0} for {1} $.",
                    &[name, &price],
                ),
                (OfferKind::Exchange, Answer::Accepted) => tf(
                    "Exchanged with a customer: {0} for {1} and {2} $.",
                    &[own, name, &price],
                ),
                (OfferKind::Exchange, Answer::TurnedDown) => {
                    tf("Customer turned down: wanted to exchange {0}.", &[name])
                }
                (_, Answer::Left(reason)) => tf(
                    "A customer with {0} is left to you: {1}.",
                    &[name, &t(reason)],
                ),
            },
        );
    }

    pub fn show_trucks(&self, trucks: &TruckReport) {
        if trucks.full {
            self.status(t(
                "The storage is full. The rest stays on the delivery truck.",
            ));
        } else if trucks.stored > 0 {
            self.report(
                EventKind::Other,
                &tf("Delivery stored: {0} items.", &[&trucks.stored]),
            );
        }
        if trucks.sold > 0 {
            self.report(
                EventKind::Other,
                &tf("{0} damaged parts loaded for sale.", &[&trucks.sold]),
            );
        }
    }

    pub fn show_safes(&self, safes: &SafeReport) {
        if safes.taken > 0 {
            self.report(
                EventKind::Other,
                &tf("Safe taken into the inventory: {0}.", &[&safes.from]),
            );
            self.refresh(true);
        }
        if safes.full && !self.trading.told_full.get() {
            self.report(EventKind::Other, &tf(
                "Not enough space for the safe from {0}: 8 slots of the inventory stay free, because the game needs them to open a safe.",
                &[&safes.from],
            ));
        }
        if safes.full || safes.taken > 0 {
            self.trading.told_full.set(safes.full);
        }
    }
}
