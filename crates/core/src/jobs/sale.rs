//! The steps of a sales job.
//!
//! One vehicle after another: take photos, park it on a sales space, post the ad and sell it; each
//! only if needed.

use std::time::{Duration, Instant};

use super::{LOADING, SaleMode, SaleTask, Selling, problem};
use crate::app::run_on_main;
use crate::game::area_loading::{AreaState, prepare_area};
use crate::game::parking::NO_FREE_SPACE;
use crate::game::photo::{PhotoState, begin_photos, can_shoot_first, step_photos};
use crate::game::sale_ads::{Posted, PriceRange, SaleError, put_up_for_sale, take_off_sale};
use crate::game::sell_now::{Sold, sell_now};
use crate::game::spawn::LIMIT_REACHED;
use crate::game::teleport::teleport;
use crate::game::types::{Lock, Outcome, Place};
use crate::lang::{t, tf};
use crate::ui::Ui;

/// How long a sales space may need to notice the vehicle.
const NOTICE_TIME: Duration = Duration::from_secs(12);

enum Answer {
    Locked(Lock),
    Unchanged,
    /// With the price of a new ad
    Done(Option<f64>),
    /// With the price
    Sold(f64),
    Failed(SaleError),
}

impl Ui {
    fn show_sale_progress(&self) {
        self.set_progress(self.run.with(|run| run.changed + run.failed + run.queued));
    }

    /// Ends the work on a vehicle; `problem` says why it did not succeed.
    fn sale_done(&self, sale: &SaleTask, id: &str, problem: Option<&str>) {
        let name = self.name_by_id(id);
        self.run.update(|run| {
            if problem.is_none() {
                run.changed += 1;
            } else {
                run.failed += 1;
            }
            run.selling = None;
        });
        if problem.is_none() && sale.mode == SaleMode::Sell {
            self.forget(id);
        }
        match (sale.automatic, problem) {
            (true, None) => {
                let report = tf(
                    if sale.mode == SaleMode::Sell {
                        "Sold from the queue: {0}."
                    } else {
                        "Put up for sale from the queue: {0}."
                    },
                    &[&name],
                );
                self.run.update(|run| run.report = report);
                self.unqueue(id);
            }
            (true, Some(problem)) => {
                let report = tf("{0} stays in the sale queue: ", &[&name]) + problem;
                self.run.update(|run| run.report = report);
                self.queue.update(|queue| queue.postpone(id, problem));
            }
            (false, None) => {
                self.results.update(|results| results.remove(id));
            }
            (false, Some(problem)) => {
                let prefix = match sale.mode {
                    SaleMode::New => "not for sale: ",
                    SaleMode::Sell => "not sold: ",
                    SaleMode::Edit | SaleMode::Remove => "failed: ",
                };
                let text = t(prefix).to_owned() + problem;
                self.results
                    .update(|results| results.insert(id.to_owned(), text));
            }
        }
        self.release(id, problem.is_none() && sale.mode.posts());
        self.show_sale_progress();
        self.step_in(300);
    }

    /// The vehicle could not be parked. Without a free space it waits in the queue.
    fn parking_failed(
        &self,
        sale: &SaleTask,
        selling: &Selling,
        result: &crate::ue::Result<Outcome>,
    ) {
        let id = selling.id.as_str();
        let is_full = result
            .as_ref()
            .is_err_and(|error| [NO_FREE_SPACE, LIMIT_REACHED].contains(&error.as_str()));
        if sale.automatic || !is_full {
            self.sale_done(sale, id, Some(&problem(result).unwrap_or_default()));
            return;
        }
        self.enqueue(id, selling.options, sale.mode == SaleMode::Sell);
        self.run.update(|run| {
            run.queued += 1;
            run.selling = None;
        });
        self.results.update(|results| results.remove(id));
        self.release(id, true);
        self.show_sale_progress();
        self.step_in(50);
    }

    fn update_selling(&self, change: impl FnOnce(&mut Selling)) {
        self.run.update(|run| run.selling.as_mut().map(change));
    }

    /// Continues with the photos. Returns whether they are done.
    fn sale_photo_step(&self, sale: &SaleTask, id: &str, photos_first: bool) -> bool {
        // From the studio straight to the sales space
        let is_stopping = self.run.with(|run| run.stopping);
        let park_in = (photos_first && !is_stopping).then_some(Place::FRONT);
        let state = match run_on_main(move || step_photos(park_in)) {
            None => {
                self.step_in(1000);
                return false;
            }
            Some(Ok(PhotoState::Busy)) => {
                self.step_in(100);
                return false;
            }
            Some(state) => state,
        };
        self.run.update(|run| run.photos.shooting = None);
        self.update_selling(|selling| {
            selling.since = Instant::now();
            selling.parked |= matches!(state, Ok(PhotoState::Done { parked: true }));
        });
        if let Err(error) = state {
            self.sale_done(sale, id, Some(t(error.as_str())));
            return false;
        }
        true
    }

    pub(super) fn sale_step(&self, sale: &SaleTask) {
        let (selling, is_shooting) = self
            .run
            .with(|run| (run.selling.clone(), run.photos.shooting.is_some()));
        if let Some(selling) = selling.filter(|_| is_shooting)
            && !self.sale_photo_step(sale, &selling.id, selling.photos_first)
        {
            return;
        }
        if self.run.with(|run| run.stopping) {
            self.finish("Cancelled");
            return;
        }
        let selling = match self.run.with(|run| run.selling.clone()) {
            Some(selling) => selling,
            None => match self.next_for_sale(sale) {
                Some(selling) => selling,
                None => return,
            },
        };
        if sale.mode.posts() {
            // Repaired just before: the photos would show the old paint.
            let wait = self
                .paint_ready(&selling.id)
                .saturating_duration_since(Instant::now());
            if !wait.is_zero() {
                self.step_in((wait.as_millis() as u32).max(10));
                return;
            }
        }
        let (id, mode, options) = (selling.id.as_str(), sale.mode, selling.options);
        let post = |edit| match put_up_for_sale(id, &options, edit) {
            Ok(Posted::Locked(lock)) => Answer::Locked(lock),
            Ok(Posted::Done(price)) => Answer::Done((!edit).then_some(price)),
            Err(error) => Answer::Failed(error),
        };
        let answer = run_on_main(|| match mode {
            SaleMode::Sell => match sell_now(id) {
                Ok(Sold::NoAd) if selling.posted => {
                    Answer::Failed("The game did not create the ad".into())
                }
                Ok(Sold::NoAd) => post(false),
                Ok(Sold::Locked(lock)) => Answer::Locked(lock),
                Ok(Sold::Done(price)) => Answer::Sold(price),
                Err(error) => Answer::Failed(error),
            },
            SaleMode::Remove => match take_off_sale(id) {
                Ok(Outcome::Locked(lock)) => Answer::Locked(lock),
                Ok(Outcome::Unchanged) => Answer::Unchanged,
                Ok(Outcome::Done) => Answer::Done(None),
                Err(error) => Answer::Failed(error),
            },
            SaleMode::New | SaleMode::Edit => post(mode == SaleMode::Edit),
        });
        match answer {
            None => self.give_up(),
            Some(Answer::Locked(lock)) => self.sale_done(sale, id, Some(t(lock.text()))),
            Some(Answer::Unchanged) => self.sale_done(sale, id, Some("")),
            Some(Answer::Done(price)) => {
                if let Some(price) = price {
                    self.show_for_sale(id, price);
                }
                if mode == SaleMode::Sell {
                    self.update_selling(|selling| selling.posted = true);
                    self.step_in(500);
                    return;
                }
                self.sale_done(sale, id, None);
            }
            Some(Answer::Sold(price)) => {
                self.run.update(|run| run.value_change += price);
                self.sale_done(sale, id, None);
            }
            Some(Answer::Failed(error)) => self.meet_need(sale, &selling, &error),
        }
    }

    /// Takes the next vehicle. Returns `None` if there is none or if it is already done.
    fn next_for_sale(&self, sale: &SaleTask) -> Option<Selling> {
        let Some(id) = self.run.update(|run| run.queue.pop_front()) else {
            self.finish("Finished");
            return None;
        };
        // A waiting vehicle has no ad yet, but it has its options.
        let old = self.queue.with(|queue| {
            let waiting = queue.find(&id)?;
            Some((waiting.options, waiting.sells))
        });
        let selling = Selling {
            id: id.clone(),
            options: old
                .filter(|_| sale.mode == SaleMode::Sell)
                .map_or(sale.options, |(options, _)| options),
            since: Instant::now(),
            shot: false,
            photos_first: false,
            parked: false,
            posted: false,
        };
        self.run.update(|run| run.selling = Some(selling.clone()));
        self.show_working_on(&id, &self.name_by_id(&id));
        // Change or remove the place in the queue.
        let Some((old, sells)) = old.filter(|_| !sale.mode.posts()) else {
            return Some(selling);
        };
        if sale.mode == SaleMode::Remove {
            self.unqueue(&id);
        } else {
            let mut options = sale.options;
            if options.range == PriceRange::Keep {
                options.range = old.range;
                options.own = old.own;
            }
            self.enqueue(&id, options, sells);
            self.queue
                .update(|queue| queue.find_mut(&id).map(|waiting| waiting.retry = None));
        }
        self.sale_done(sale, &id, None);
        None
    }

    /// Does what an ad still needs, or ends the work on the vehicle.
    fn meet_need(&self, sale: &SaleTask, selling: &Selling, error: &SaleError) {
        let id = selling.id.as_str();
        let why = t(error.text());
        match error {
            SaleError::NeedsArea if !self.run.with(|run| run.area_ready) => {
                if self.is_front_ready(sale, id, true) {
                    self.step_in(250);
                }
            }
            SaleError::NeedsParking => self.park_for_sale(sale, selling),
            SaleError::NeedsPhotos if !selling.shot => {
                self.update_selling(|selling| selling.shot = true);
                self.status(&tf("Photographing {0} …", &[&self.name_by_id(id)]));
                match run_on_main(|| begin_photos(id)) {
                    None => self.give_up(),
                    Some(Ok(Outcome::Done)) => self.sale_photos_begun(id),
                    Some(result) => {
                        self.sale_done(sale, id, Some(&problem(&result).unwrap_or_default()));
                    }
                }
            }
            _ => self.sale_done(sale, id, Some(why)),
        }
    }

    fn sale_photos_begun(&self, id: &str) {
        self.run
            .update(|run| run.photos.shooting = Some(id.to_owned()));
        self.step_in(100);
    }

    /// Loads the area around the office if necessary. Returns whether it is ready.
    fn is_front_ready(&self, sale: &SaleTask, id: &str, tell: bool) -> bool {
        match run_on_main(|| prepare_area(Place::FRONT)) {
            None => self.give_up(),
            Some(Err(error)) => self.sale_done(sale, id, Some(t(error.as_str()))),
            Some(Ok(AreaState::Loading)) => {
                if tell {
                    self.status(t(LOADING));
                }
                self.step_in(250);
            }
            Some(Ok(AreaState::Ready)) => {
                self.run.update(|run| run.area_ready = true);
                return true;
            }
        }
        false
    }

    fn park_for_sale(&self, sale: &SaleTask, selling: &Selling) {
        let id = selling.id.as_str();
        if selling.parked || (selling.shot && !selling.photos_first) {
            // Just put there: the space needs a moment to notice it.
            if selling.since.elapsed() < NOTICE_TIME {
                self.step_in(500);
            } else {
                let text = t("The game does not accept the parking position");
                self.sale_done(sale, id, Some(text));
            }
            return;
        }
        if !self.run.with(|run| run.area_ready) && !self.is_front_ready(sale, id, false) {
            return;
        }
        if !selling.shot {
            // If this is not possible from here, the photos are taken after parking.
            let begun = run_on_main(|| {
                can_shoot_first(id, Place::FRONT) && begin_photos(id) == Ok(Outcome::Done)
            });
            match begun {
                None => return self.give_up(),
                Some(true) => {
                    self.update_selling(|selling| {
                        selling.shot = true;
                        selling.photos_first = true;
                    });
                    self.status(&tf("Photographing {0} …", &[&self.name_by_id(id)]));
                    return self.sale_photos_begun(id);
                }
                Some(false) => {}
            }
        }
        match run_on_main(|| teleport(id, Place::FRONT)) {
            None => self.give_up(),
            Some(Ok(Outcome::Done)) => {
                self.update_selling(|selling| {
                    selling.parked = true;
                    selling.since = Instant::now();
                });
                self.step_in(1500);
            }
            Some(result) => self.parking_failed(sale, selling, &result),
        }
    }
}
