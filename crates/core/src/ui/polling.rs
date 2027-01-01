//! Regular check: current vehicle, odometer, garage vehicles and automatic functions.

use std::cell::Cell;
use std::collections::BTreeSet;
use std::time::{Duration, Instant};

use windows_sys::Win32::UI::Input::KeyboardAndMouse::GetCapture;

use super::connection::Link;
use super::events::EventKind;
use super::format::number;
use super::sections::Page;
use super::state::{State, has_passed, is_due};
use super::trading::{FACTORS, TIMES};
use super::{Ui, timer};
use crate::app::{run_on_main, run_on_main_within};
use crate::game::auto_sell::SellRules;
use crate::game::car_offers::OfferRules;
use crate::game::driving::Driving;
use crate::game::extras::Extras;
use crate::game::negotiation::TalkRules;
use crate::game::poll::{PollReport, PollRequest, poll};
use crate::game::races::RaceRules;
use crate::game::repair::{Repair, improve};
use crate::game::safes::SafeRules;
use crate::game::sale_ads::{QueueReport, SaleOptions, Waiting};
use crate::game::showroom::{ShowOrder, ShowRules};
use crate::game::tuning_orders::{OrderMode, OrderRules};
use crate::game::types::{Lock, OpenMenu};
use crate::jobs::finish::repair_text;
use crate::lang::{t, tf};
use crate::log;

const TWO_SECONDS: Duration = Duration::from_secs(2);
/// How often the sale queue looks for a free space
const QUEUE_CHECK: Duration = Duration::from_millis(500);

#[derive(Default)]
pub struct PollState {
    next: Cell<Option<Instant>>,
    /// The last update of the vehicle table
    pub updated_at: Cell<Option<Instant>>,
    /// When the last job was finished, as long as its results are shown
    pub result_at: Cell<Option<Instant>>,
    /// The last change of a number that is not used yet
    pub typed_at: Cell<Option<Instant>>,
    /// Vehicles for the game's own notification about the rating
    pub score_ids: State<Vec<String>>,
    /// What the player has open in the game
    pub menu: Cell<Option<OpenMenu>>,
}

impl Ui {
    /// The vehicles of jobs, and those that nothing may change.
    fn busy_vehicles(&self) -> BTreeSet<String> {
        let mut ids: BTreeSet<String> =
            self.locks.with(|locks| locks.hard_ids().cloned().collect());
        ids.extend(self.held.get().iter().cloned());
        ids.extend(
            self.lineup
                .get()
                .iter()
                .flat_map(|job| job.ids.iter().cloned()),
        );
        ids
    }

    /// Uses the numbers in the fields, but not while one is being typed.
    fn read_numbers(&self) {
        if !has_passed(self.poll.typed_at.get(), Duration::from_millis(600)) {
            return;
        }
        self.trading.minimum.set(self.sell_minimum());
        let fields = &self.controls.extras.times;
        self.trading.times.set(std::array::from_fn(|index| {
            TIMES[index].read(fields[index].field)
        }));
        if self.poll.typed_at.take().is_some() {
            self.save_settings();
        }
    }

    /// The vehicles that wait for a sales space, if now is the time to check.
    fn waiting_vehicles(&self) -> Vec<Waiting> {
        let queue = self.queue.get();
        let is_free = !self.is_busy() && !self.all_paused.get() && !self.has_next_job();
        let is_time = has_passed(self.queue_checked.get(), QUEUE_CHECK);
        if !is_free || queue.places.is_empty() || !is_time {
            return Vec::new();
        }
        let locks = self.locks.get();
        queue
            .waiting
            .iter()
            .map(|waiting| Waiting {
                id: waiting.id.clone(),
                ready: !queue.paused
                    && !waiting.paused
                    && locks.get(&waiting.id) != Some(Lock::Hard)
                    && is_due(waiting.retry),
            })
            .collect()
    }

    fn poll_request(&self, taken: &BTreeSet<String>) -> PollRequest {
        let controls = &self.controls;
        let (trade, extras, show) = (&controls.trade, &controls.extras, &controls.show);
        let [
            reputation,
            fame,
            speed,
            jump,
            customers,
            transport,
            employees,
            vehicle_limit,
            power,
            brakes,
            grip,
            day,
        ] = self.times_in_use();
        let [reputation, fame, speed, jump] = [reputation, fame, speed, jump].map(f64::from);
        let [customers, transport, employees] = [customers, transport, employees].map(f64::from);
        let [power, brakes, grip] = [power, brakes, grip].map(f64::from);
        let is_visible = !self.main.is_minimized();
        // No sales while the limit is being typed
        let is_active = !self.all_paused.get();
        let can_sell = is_active && !trade.minimum.has_focus();
        let reads_items = self.layout.is_visible(Page::Inventory)
            && is_visible
            && has_passed(self.items.read_at.get(), Duration::from_secs(3));
        PollRequest {
            talk: TalkRules {
                factor: FACTORS[trade.talk.selected().unwrap_or(0)],
                buying: trade.buying.is_checked(),
                selling: trade.selling.is_checked(),
            },
            odometer: extras.odometer.is_checked(),
            hard_locked: self.locks.with(|locks| locks.hard_ids().cloned().collect()),
            live: is_visible && has_passed(self.poll.updated_at.get(), TWO_SECONDS),
            hold: controls.hold.is_checked(),
            force: controls.force_pawn.is_checked(),
            trucks: is_active && extras.trucks.is_checked(),
            transport,
            extras: Extras {
                fuel: extras.endless_fuel.is_checked(),
                wash: extras.strong_wash.is_checked(),
                acceleration: extras.full_speed.is_checked(),
                speed,
                jump,
                reputation,
                fame,
                customers,
                employees,
                vehicle_limit,
                driving: Driving {
                    power,
                    brakes,
                    grip,
                },
                tireless: extras.tireless.is_checked(),
                repair_machine: extras.repair_machine.is_checked(),
                day: self.day_length(day),
            },
            races: RaceRules {
                lead: extras.win_races.is_checked(),
                instant: extras.instant_win.is_checked(),
            },
            sell: SellRules {
                on_site: trade.sell_on_site.is_checked() && can_sell,
                online: trade.sell_online.is_checked() && can_sell,
                haggling: self.haggling(),
                minimum: self.trading.minimum.get(),
                locked: taken.clone(),
            },
            car_offers: OfferRules {
                accepted: [
                    (trade.buy_cars, &self.trading.models[0]),
                    (trade.exchange_cars, &self.trading.models[1]),
                ]
                .map(|(check, models)| {
                    (is_active && check.is_checked()).then(|| models.with(BTreeSet::clone))
                }),
                locked: taken.clone(),
            },
            orders: OrderRules {
                mode: if is_active {
                    self.order_mode()
                } else {
                    OrderMode::ByPlayer
                },
                locked: taken.clone(),
            },
            safes: SafeRules {
                take: is_active && extras.safes.is_checked(),
                keep: extras.lockpicks.is_checked(),
                instant: extras.unlock.is_checked(),
                locked: taken.clone(),
            },
            show: (is_active && show.keep_full.is_checked()).then(|| ShowRules {
                order: ShowOrder::ALL[show.order.selected().unwrap_or(0)],
                color: show.color.selected().and_then(|index| index.checked_sub(1)),
                model: Some(String::clone(&self.show_model.get())).filter(|m| !m.is_empty()),
                locked: taken.clone(),
            }),
            waiting: self.waiting_vehicles(),
            track: !is_visible && self.queue.with(|queue| !queue.places.is_empty()),
            items: reads_items.then(|| self.items.store.get()),
            catalog: reads_items && self.items.catalog.with(Vec::is_empty),
            pending: self
                .pending
                .with(|pending| pending.0.keys().cloned().collect()),
        }
    }

    pub fn poll(&self) {
        if !self.is_ready() {
            self.wait_for_save();
            return;
        }
        if !is_due(self.poll.next.get()) {
            return;
        }
        let busy = self.busy_vehicles();
        // The automatic functions leave all locked vehicles alone.
        let mut taken = busy.clone();
        taken.extend(self.locks.get().ids().cloned());
        self.read_numbers();
        let request = self.poll_request(&taken);
        let answer = run_on_main_within(Duration::from_millis(500), || poll(&request));
        let is_working = self.is_busy() && !self.run.with(|run| run.on_hold);
        if matches!(answer, Some(None)) && !is_working && self.is_save_loaded() == Some(false) {
            self.finish("Cancelled"); // a paused job belongs to the save
            // Back in the main menu
            self.set_link(Link::NoSave);
            self.show_waiting();
            return;
        }
        let Some(report) = answer.flatten() else {
            self.poll.menu.set(None);
            // Loading: check less often
            self.poll
                .next
                .set(Some(Instant::now() + Duration::from_secs(5)));
            return;
        };
        self.main
            .start_timer(timer::POLL, if report.talk.open { 80 } else { 300 });
        self.show_report(&request, &report);
        self.show_current_vehicle(&report);
        if !self.all_paused.get() {
            self.finish_after_garage(&report.on_map, &busy);
        }
        if let Some(queue) = report.queue {
            self.continue_queue(queue);
        }
    }

    fn show_report(&self, request: &PollRequest, report: &PollReport) {
        if report.money != self.trading.balance.get() {
            self.trading.balance.set(report.money);
            self.show_balance();
        }
        self.set_shop_open(report.shop_open);
        self.poll.menu.set(report.menu);
        self.trading.offers.set(report.offers);
        self.show_deals();
        if let Some(sale) = &report.sale {
            self.refresh(true);
            self.show_sale(sale);
        }
        if let Some(offer) = &report.car_offer {
            self.refresh(true);
            self.show_car_offer(offer);
        }
        if let Some(order) = &report.order {
            self.refresh(true);
            self.show_order(order);
        }
        self.show_trucks(&report.trucks);
        self.show_safes(&report.safes);
        if let Some(name) = &report.shown {
            self.report(EventKind::Ad, &tf("Moved into the showroom: {0}.", &[name]));
            self.refresh(true);
        }
        if let Some(race) = &report.race {
            self.show_answer(EventKind::Other, Some(race.clone()), t("The race is won."));
        }
        if request.items.is_some() {
            self.items.read_at.set(Some(Instant::now()));
            if request.items == Some(self.items.store.get()) {
                self.items.list.set(report.items.clone());
                self.fill_items();
            }
            if let Some(catalog) = &report.catalog {
                self.items.catalog.set(catalog.clone());
                self.fill_new_kinds();
            }
        }
        if report.talk.accepted > 0 {
            self.report(
                EventKind::Customer,
                &tf(
                    "Negotiation: {0} is accepted.",
                    &[&number(report.talk.price)],
                ),
            );
        }
        if let Some(snapshot) = &report.snapshot {
            self.poll.updated_at.set(Some(Instant::now()));
            self.live_update(snapshot.clone());
        }
    }

    fn show_current_vehicle(&self, report: &PollReport) {
        let old = self.current.get();
        if let Some(id) = report.current.as_ref().filter(|id| **id != old.id) {
            self.current.update(|current| current.id.clone_from(id));
            self.settings.set("LastVehicle", id);
            if self.name_by_id(id).is_empty() {
                self.refresh(true); // bought since the last refresh
            }
        }
        self.current.update(|current| {
            current.sitting = report.current.is_some();
            current.odometer = report.odometer;
        });
        self.show_current();
        if report.odometer && !old.odometer {
            self.status(t("Odometer: rollback without wear is active."));
            log!("odometer: wear disabled");
        }
    }

    /// Washes and repairs a vehicle that has left the garage, one per check.
    fn finish_after_garage(&self, on_map: &[String], busy: &BTreeSet<String>) {
        let now = Instant::now();
        let ready = self.pending.update(|pending| {
            let mut ready = None;
            for (id, repair) in &mut pending.0 {
                if !on_map.contains(id) {
                    repair.seen = None;
                    continue;
                }
                let seen = *repair.seen.get_or_insert(now);
                // The game finishes restoring the vehicle first.
                if now - seen >= Duration::from_secs(10) && !busy.contains(id) && ready.is_none() {
                    ready = Some((id.clone(), repair.options()));
                }
            }
            ready
        });
        let Some((id, options)) = ready else {
            return;
        };
        log!("after garage [{id}]");
        let result = run_on_main(|| improve(&id, &options));
        let text = match &result {
            None | Some(Ok(Repair::Locked(_))) => return,
            Some(Ok(repair)) => repair_text(repair),
            Some(Err(error)) => t("failed: ").to_owned() + error.as_str(),
        };
        self.pending
            .update(|pending| pending.remove(&self.settings, &id));
        self.results
            .update(|results| results.insert(id.clone(), text));
        self.refresh(true);
        if matches!(&result, Some(Ok(Repair::Finished(done))) if done.changed && done.error.is_none())
        {
            let name = self.name_by_id(&id);
            self.report(
                EventKind::Repair,
                &(t("Finished after leaving the garage: ").to_owned() + &name),
            );
        }
        self.main.start_timer(timer::AFTER, 7000);
    }

    fn continue_queue(&self, report: QueueReport) {
        self.queue_checked.set(Some(Instant::now()));
        self.queue
            .update(|queue| queue.front_loaded = report.loaded);
        for id in &report.posted {
            self.unqueue(id); // the player has posted the ad
        }
        // Not while a list, a menu or a question is open
        // SAFETY: Has no requirements.
        let is_mouse_held = unsafe { !GetCapture().is_null() };
        let is_free = !is_mouse_held
            && !self.items.is_editing()
            && !self.close_after.get()
            && !self.reload_after.get()
            && self.main.is_enabled();
        if let Some(id) = report.next.filter(|_| is_free) {
            self.start_queued(&id);
        }
    }

    // ---- Changes of the sale queue

    /// Stores the queue and marks its vehicles in the table data.
    pub fn queue_changed(&self) {
        self.queue.with(|queue| queue.save(&self.settings));
        self.table.snapshot.update(|snapshot| {
            self.queue.update(|queue| queue.mark(&mut snapshot.cars));
        });
    }

    pub fn enqueue(&self, id: &str, options: SaleOptions, sells: bool) {
        self.queue
            .update(|queue| queue.add(&self.settings, id, options, sells));
        self.queue_changed();
    }

    pub fn unqueue(&self, id: &str) {
        if self.queue.update(|queue| queue.remove(id)) {
            self.queue_changed();
        }
    }

    pub fn pause_queue(&self, on: bool) {
        self.queue
            .update(|queue| queue.set_paused(&self.settings, on));
    }

    pub fn save_settings(&self) {
        for (check, key, _) in self.controls.stored_checks() {
            self.settings.set_flag(key, check.is_checked());
        }
        self.settings.set("SellHaggling", self.haggling() as i32);
        self.settings.set("SellMinimum", self.sell_minimum());
        for (times, row) in TIMES.iter().zip(&self.controls.extras.times) {
            self.settings.set(times.key, times.read(row.field));
        }
        self.redraw_heads();
    }
}
