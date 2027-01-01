//! Starts jobs and lines them up.

use std::collections::{BTreeSet, VecDeque};
use std::rc::Rc;
use std::time::Instant;

use windows_sys::Win32::UI::Controls::{PBM_SETPOS, PBM_SETRANGE32};

use super::{Job, PAINT_DELAY, Run, SaleMode, SaleTask, Task};
use crate::game::sale_ads::{PriceRange, SaleOptions};
use crate::game::spawn::{MODELS, random_model};
use crate::game::types::{Car, Lock, Options, PartsMode, Place};
use crate::game::vehicles::COLORS;
use crate::lang::{t, tf};
use crate::log;
use crate::ui::dialog::Suggested;
use crate::ui::layout::Scope;
use crate::ui::table::is_meant;
use crate::ui::trading::DEAL_NAMES;
use crate::ui::tuning::tuning_text;
use crate::ui::{Ui, timer};

const NO_ADS: &str = "None of the chosen vehicles is for sale.";

fn is_ad(lock: Lock) -> bool {
    matches!(lock, Lock::ForSale | Lock::Waiting)
}

/// The vehicle is for sale or waits for a space.
pub fn has_ad(car: &Car) -> bool {
    is_ad(car.lock)
}

/// Locks that end by themselves.
fn is_passing(lock: Lock) -> bool {
    matches!(lock, Lock::InUse | Lock::NotOnMap)
}

impl Ui {
    pub fn is_busy(&self) -> bool {
        self.run.with(|run| run.job.is_some())
    }

    pub fn is_editable(&self, car: &Car) -> bool {
        self.fits(car, false, false)
    }

    /// Whether a job can change the vehicle, or its ad. `is_direct`: the job is meant for just this
    /// vehicle, so the simple lock of the player does not count.
    pub fn fits(&self, car: &Car, ads: bool, is_direct: bool) -> bool {
        let lock = if is_direct { car.base_lock } else { car.lock };
        if ads {
            return is_ad(lock);
        }
        // The running job uses it only for a moment.
        let is_held = || self.held.with(|held| held.contains(&car.id));
        lock == Lock::Free || (lock == Lock::InUse && is_held())
    }

    /// Vehicles for sale can be ticked too, but only for changing or removing their ads. Everything
    /// else still leaves them alone.
    pub fn is_tickable(&self, car: &Car) -> bool {
        self.is_editable(car) || has_ad(car)
    }

    /// Vehicles that the running job or a lined up one puts up for sale.
    pub fn selling_ids(&self) -> BTreeSet<String> {
        let mut ids = BTreeSet::new();
        if self
            .run
            .with(|run| run.job.as_ref().is_some_and(|job| job.sells()))
        {
            ids.extend(self.held.get().iter().cloned());
        }
        self.lineup.with(|jobs| {
            let jobs = jobs.iter().filter(|job| job.sells());
            ids.extend(jobs.flat_map(|job| job.ids.iter().cloned()));
        });
        ids
    }

    /// Whether a ticked vehicle stays ticked. While the game uses it, for example in the photo
    /// studio, it only cannot be ticked anew.
    pub fn keeps_tick(&self, car: &Car) -> bool {
        self.is_tickable(car) || is_passing(car.lock)
    }

    /// When the game shows the paint that a job has changed.
    pub fn paint_ready(&self, id: &str) -> Instant {
        self.painted
            .with(|painted| painted.get(id).map(|&at| at + PAINT_DELAY))
            .unwrap_or_else(Instant::now)
    }

    pub fn job_name(&self, job: &Job) -> String {
        match &job.task {
            Task::Spawn { .. } => t("Spawn a vehicle").to_owned(),
            Task::Sale(sale) if sale.automatic => t("Sale queue").to_owned(),
            Task::Sale(sale) => t(match sale.mode {
                SaleMode::New => "Put up for sale",
                SaleMode::Edit => "Change ad",
                SaleMode::Remove => "Take off sale",
                SaleMode::Sell => "Sell now",
            })
            .to_owned(),
            Task::Teleport(place) => format!("{}: {}", t("Teleport"), place_name(*place)),
            Task::Paint(color) => format!(
                "{}: {}",
                t("Change color"),
                t(color.map_or("Random", |color| COLORS[color].name))
            ),
            Task::Wear(wear) => t(wear.text()).to_owned(),
            Task::Tune(tuning, color) => {
                format!("{}: {}", t("Tuning"), tuning_text(*tuning, *color))
            }
            Task::ResetTuning => t("Remove tuning").to_owned(),
            Task::Remove => t("Remove for good").to_owned(),
            Task::Junk(None) => t("Sell to the junkyard").to_owned(),
            Task::Junk(Some(kind)) => format!("{}: {}", t("Junkyard"), t(kind.text())),
            Task::Repair {
                options: Some(_), ..
            } => t("Care and repair").to_owned(),
            Task::Repair { options: None, .. } => t("Take photos").to_owned(),
            Task::Fulfill { .. } => t("Fulfill").to_owned(),
        }
    }

    pub fn job_cars(&self, job: &Job) -> String {
        match (&job.task, &job.ids[..]) {
            (Task::Spawn { model, .. }, _) => model_name(*model),
            (Task::Fulfill { deal, .. }, _) => t(DEAL_NAMES[*deal]).to_owned(),
            (_, [id]) => self.name_by_id(id),
            (_, ids) => tf("{0} vehicles", &[&ids.len()]),
        }
    }

    /// The vehicles chosen under "Apply to". `ads` chooses only those with an ad. Asks first if it
    /// is for all vehicles; a running job goes on meanwhile.
    fn collect(&self, ads: bool, question: impl Fn(usize) -> String) -> Option<Vec<String>> {
        let chosen = self.chosen();
        if !self.refresh(true) {
            return None;
        }
        let snapshot = self.table.snapshot.get();
        let scope = self.layout.scope.get();
        let fits = |car: &&Car| self.fits(car, ads, scope == Scope::Current);
        let ids: Vec<String> = match scope {
            Scope::Current => {
                let Some(id) = self.current_id() else {
                    self.status(t(
                        "No vehicle known yet. Get into the vehicle once while the trainer is running.",
                    ));
                    return None;
                };
                let Some(car) = snapshot.cars.iter().find(|car| car.id == id) else {
                    self.status(t("The last vehicle no longer exists in this save."));
                    return None;
                };
                if ads && car.base_lock == Lock::Free {
                    self.status(t(NO_ADS));
                    return None;
                }
                if !fits(&car) {
                    self.status(
                        &(t("This vehicle is not touched: ").to_owned() + t(car.base_lock.text())),
                    );
                    return None;
                }
                vec![id]
            }
            Scope::All => {
                let selling = self.selling_ids();
                let cars = snapshot
                    .cars
                    .iter()
                    .filter(|car| fits(car) && !car.service && !selling.contains(&car.id));
                cars.map(|car| car.id.clone()).collect()
            }
            Scope::Ticked => {
                let cars = snapshot
                    .cars
                    .iter()
                    .filter(|car| fits(car) && chosen.contains(&car.id));
                cars.map(|car| car.id.clone()).collect()
            }
        };
        if ids.is_empty() {
            self.status(t(if ads {
                NO_ADS
            } else if scope == Scope::All {
                "No editable vehicle found."
            } else if chosen.is_empty() {
                "Tick at least one vehicle on the left."
            } else if snapshot
                .cars
                .iter()
                .any(|car| chosen.contains(&car.id) && is_passing(car.lock))
            {
                "The ticked vehicles cannot be changed right now."
            } else {
                "The ticked vehicles are for sale or waiting for it and are not touched. Change or remove their ads under «Put up for sale»."
            }));
            return None;
        }
        if scope == Scope::All {
            let is_sure = self.ask(t("All vehicles"), &question(ids.len()), Suggested::Yes);
            self.content.redraw_all(0);
            if !is_sure {
                return None;
            }
        }
        Some(ids)
    }

    /// Shows or hides what belongs to a running job.
    pub(super) fn show_busy(&self) {
        let is_busy = self.is_busy();
        self.controls.bar.cancel.set_visible(is_busy);
        self.controls.bar.progress.set_visible(is_busy);
        self.arrange_bar();
    }

    pub(super) fn set_progress(&self, position: usize) {
        self.controls
            .bar
            .progress
            .send_number(PBM_SETPOS, position, 0);
    }

    /// Continues the job after some milliseconds.
    pub(super) fn step_in(&self, milliseconds: u32) {
        self.main.start_timer(timer::STEP, milliseconds);
    }

    /// `follows`: comes right after another job.
    fn run_job(&self, job: Job, follows: bool) {
        self.log_job(&job);
        let job = Rc::new(job);
        // The vehicles of a contract are handed over together.
        let queue: VecDeque<String> = match job.task {
            Task::Fulfill { .. } => VecDeque::new(),
            _ => job.ids.iter().cloned().collect(),
        };
        let total = queue.len();
        self.run.set(Run {
            job: Some(job.clone()),
            queue,
            total,
            ..Default::default()
        });
        if follows {
            self.results
                .update(|results| results.retain(|id, _| !job.ids.contains(id)));
        } else if !job.is_automatic() {
            // The sale queue leaves the results of the last job in the table.
            self.results.update(|results| results.clear());
        }
        let steps = match job.task {
            Task::Spawn { .. } => 3,
            _ if job.takes_photos() => 2 * total,
            _ => total,
        };
        self.controls
            .bar
            .progress
            .send_number(PBM_SETRANGE32, 0, steps as isize);
        self.set_progress(0);
        self.held.set(job.ids.iter().cloned().collect());
        self.fill(&self.ticked());
        self.show_busy();
        self.main.stop_timer(timer::AFTER);
        self.step_in(50);
    }

    fn log_job(&self, job: &Job) {
        let number = job.ids.len();
        match &job.task {
            Task::Spawn {
                model,
                color,
                place,
            } => {
                log!(
                    "Spawn: {}, color {}, area {}",
                    model_name(*model),
                    color.map_or("random".to_owned(), |color| color.to_string()),
                    place.0
                );
            }
            Task::Sale(sale) if sale.automatic => {
                log!(
                    "Sale queue: {} waiting",
                    self.queue.with(|queue| queue.places.len())
                );
            }
            Task::Sale(sale) => {
                log!(
                    "Sale: {number} vehicles, {:?}, {:?}",
                    sale.mode,
                    sale.options.range
                );
            }
            Task::Teleport(place) => log!("Teleport: {number} vehicles to area {}", place.0),
            Task::Paint(color) => log!("Paint: {number} vehicles, color {color:?}"),
            Task::Tune(tuning, color) => log!("Tune: {number} vehicles, {tuning:?}, {color:?}"),
            Task::ResetTuning => log!("Remove tuning: {number} vehicles"),
            Task::Remove => log!("Remove: {number} vehicles"),
            Task::Junk(trophy) => log!("Junkyard: {number} vehicles, trophy {trophy:?}"),
            Task::Wear(wear) => log!("Wear: {number} vehicles, {wear:?}"),
            Task::Repair { options, photos } => {
                log!("Start: {number} vehicles, photos {photos}, {options:?}");
            }
            Task::Fulfill { deal, .. } => log!("Fulfill: {}", DEAL_NAMES[*deal]),
        }
    }

    /// Starts a job for those of the vehicles that it can change. Ticks and highlights stay, so
    /// that the next one can follow.
    pub fn start_for(&self, ids: &[String], task: Task) {
        if !self.refresh(true) {
            return;
        }
        let mode = match &task {
            Task::Sale(sale) => Some(sale.mode),
            _ => None,
        };
        let ads = mode.is_some_and(|mode| mode != SaleMode::New);
        let others = mode.is_none_or(SaleMode::posts);
        let leaves_service = mode.is_some_and(SaleMode::posts)
            || matches!(
                task,
                Task::Remove | Task::Junk(_) | Task::Tune(..) | Task::ResetTuning
            );
        let snapshot = self.table.snapshot.get();
        let is_direct = ids.len() == 1;
        let fits = |car: &Car| {
            (ads && self.fits(car, true, is_direct)) || (others && self.fits(car, false, is_direct))
        };
        let cars = snapshot
            .cars
            .iter()
            .filter(|car| ids.contains(&car.id) && fits(car) && !(leaves_service && car.service));
        let ids: Vec<String> = cars.map(|car| car.id.clone()).collect();
        if ids.is_empty() {
            self.status(t(if !others {
                NO_ADS
            } else {
                "No editable vehicle found."
            }));
            return;
        }
        self.line_up(ids, task);
    }

    /// Starts the job, or lines it up behind the others. Ticks stay, except for a sale.
    pub fn line_up(&self, ids: Vec<String>, task: Task) {
        self.last_job.set(self.last_job.get() + 1);
        let job = Job {
            number: self.last_job.get(),
            ids,
            task,
            paused: false,
        };
        if job.sells() {
            let mut keep = self.ticked();
            keep.retain(|id| !job.ids.contains(id));
            self.fill(&keep);
        }
        let is_paused = self.all_paused.get();
        if !self.is_busy() && !is_paused && !self.has_next_job() {
            self.run_job(job, false);
            return;
        }
        let mut text = tf(
            "Lined up: {0}, {1}.",
            &[&self.job_name(&job), &self.job_cars(&job)],
        );
        if is_paused {
            text = format!("{text} {}", t("Everything is paused."));
        }
        self.lineup.update(|jobs| jobs.push_back(job));
        self.status(&text);
        self.show_activity();
    }

    pub fn next_job(&self) {
        if self.is_busy() || self.close_after.get() || self.all_paused.get() {
            return;
        }
        let next = self.lineup.update(|jobs| {
            let index = jobs.iter().position(|job| !job.paused)?;
            jobs.remove(index)
        });
        if let Some(job) = next {
            self.run_job(job, true);
        }
    }

    pub fn start_repair(&self) {
        let edit = &self.controls.edit;
        let options = Options {
            wash: edit.wash.is_checked(),
            body: edit.body.is_checked(),
            repair: edit.repair.is_checked(),
            plates: edit.plates.is_checked(),
            fuel: edit.fuel.is_checked(),
            mileage: edit.mileage.is_checked().then_some(0),
            parts: PartsMode::ALL[edit.parts.selected().unwrap_or(0)],
        };
        let photos = edit.photos.is_checked();
        let repairs = options != Options::NOTHING;
        if !photos && !repairs {
            self.status(t("Choose at least one thing to do."));
            return;
        }
        if options.parts.needs_dlc() && !self.table.snapshot.with(|snapshot| snapshot.dlc) {
            self.status(t(
                "Sport and race parts belong to the tuning DLC, which is not active here.",
            ));
            return;
        }
        let ids = self.collect(false, |number| {
            let mut text = tf(
                "Edit {0} vehicles?\n\nVehicles that are for sale are not touched. Tow truck and tow transporter are left out.",
                &[&number],
            );
            if options.parts != PartsMode::Keep {
                text += t("\nInstalled parts are replaced and not returned to storage.");
            }
            if options.mileage.is_some() {
                text += t("\nThe mileage is set to 0.");
            }
            if photos {
                text += t("\nPhotos take a few seconds per vehicle and replace the old ones.");
            }
            text
        });
        if let Some(ids) = ids {
            self.line_up(
                ids,
                Task::Repair {
                    options: repairs.then_some(options),
                    photos,
                },
            );
        }
    }

    pub fn start_teleport(&self) {
        let place = self.places.teleport.selected(self.controls.edit.place);
        let ids = self.collect(false, |number| {
            tf(
                "Teleport {0} vehicles to «{1}»?",
                &[&number, &place_name(place)],
            )
        });
        let Some(ids) = ids else {
            return;
        };
        if place == Place::POSITION && ids.len() > 1 {
            self.status(t("Only one vehicle fits at your position. Tick just one."));
            return;
        }
        self.line_up(ids, Task::Teleport(place));
    }

    pub fn start_paint(&self) {
        let Some(color) = self.controls.edit.color.selected() else {
            return;
        };
        let color = color.checked_sub(1);
        let ids = self.collect(false, |number| match color {
            Some(color) => tf(
                "Paint {0} vehicles {1}?",
                &[&number, &t(COLORS[color].name)],
            ),
            None => tf("Paint {0} vehicles in random colors?", &[&number]),
        });
        if let Some(ids) = ids {
            self.line_up(ids, Task::Paint(color));
        }
    }

    pub fn start_tuning(&self) {
        let (tuning, color) = (self.chosen_tuning(), self.chosen_tuning_color());
        let ids = self.collect(false, |number| {
            tf(
                "Tune {0} vehicles: {1}?",
                &[&number, &tuning_text(tuning, color)],
            )
        });
        if let Some(ids) = ids {
            self.line_up(ids, Task::Tune(tuning, color));
        }
    }

    pub fn start_tuning_reset(&self) {
        let question = |number: usize| {
            tf(
                "Remove all tuning parts from {0} vehicles? You get no money for them, and this cannot be undone.",
                &[&number],
            )
        };
        let Some(ids) = self.collect(false, question) else {
            return;
        };
        // `collect` asks only before it uses all vehicles.
        let is_sure = self.layout.scope.get() == Scope::All
            || self.ask(t("Remove tuning"), &question(ids.len()), Suggested::No);
        if is_sure {
            self.line_up(ids, Task::ResetTuning);
        }
    }

    /// The sale with the price and options from the window. Says what is missing.
    pub fn sale_task(&self, mode: SaleMode) -> Option<SaleTask> {
        let ads = &self.controls.ads;
        let range = PriceRange::ALL[ads.range.selected()?];
        let own = self.controls.sale.price.text().parse().unwrap_or(0.0);
        if matches!(mode, SaleMode::New | SaleMode::Edit) && range == PriceRange::Own && own < 1.0 {
            self.status(t("Enter a price first"));
            self.controls.sale.price.focus();
            return None;
        }
        if mode == SaleMode::New && range == PriceRange::Keep {
            self.status(t("A new ad needs a price"));
            return None;
        }
        Some(SaleTask {
            mode,
            options: SaleOptions {
                range,
                own,
                fixed: ads.fixed.is_checked(),
                leasing: ads.leasing.is_checked(),
                online: ads.online.is_checked(),
                warranty: ads.warranty.is_checked(),
            },
            automatic: false,
        })
    }

    pub fn start_sale(&self, mode: SaleMode) {
        let Some(task) = self.sale_task(mode) else {
            return;
        };
        let ids = self.collect(mode != SaleMode::New, |number| {
            let question = match mode {
                SaleMode::New => "Put {0} vehicles up for sale?",
                SaleMode::Edit => "Change the ads of {0} vehicles?",
                SaleMode::Remove => "Take {0} vehicles off sale?",
                SaleMode::Sell => "Sell {0} vehicles?",
            };
            tf(question, &[&number])
        });
        if let Some(ids) = ids {
            self.line_up(ids, Task::Sale(task));
        }
    }

    /// Puts all vehicles on the front parking up for sale that have no ad yet.
    pub fn sell_front(&self) {
        let Some(task) = self.sale_task(SaleMode::New) else {
            return;
        };
        if !self.refresh(true) {
            return;
        }
        let selling = self.selling_ids();
        let ids: Vec<String> = self.table.snapshot.with(|snapshot| {
            let cars = snapshot.cars.iter();
            cars.filter(|car| car.place == Some(Place::FRONT) && is_meant(car, &selling))
                .map(|car| car.id.clone())
                .collect()
        });
        if ids.is_empty() {
            self.status(t("No vehicle on the front parking can be put up for sale."));
            return;
        }
        let question = tf("Put {0} vehicles up for sale?", &[&ids.len()]);
        let is_sure = self.ask(place_name(Place::FRONT), &question, Suggested::Yes);
        self.content.redraw_all(0);
        if is_sure {
            self.line_up(ids, Task::Sale(task));
        }
    }

    /// Puts a vehicle from the sale queue up for sale.
    pub fn start_queued(&self, id: &str) {
        if self.is_busy() || self.all_paused.get() || self.has_next_job() {
            return;
        }
        let waiting = self.queue.with(|queue| {
            queue
                .find(id)
                .map(|waiting| (waiting.options, waiting.sells))
        });
        if let Some((options, sells)) = waiting {
            let task = SaleTask {
                mode: if sells { SaleMode::Sell } else { SaleMode::New },
                options,
                automatic: true,
            };
            self.run_job(
                Job {
                    number: 0,
                    ids: vec![id.to_owned()],
                    task: Task::Sale(task),
                    paused: false,
                },
                false,
            );
        }
    }

    pub fn start_spawn(&self) {
        let spawn = &self.controls.spawn;
        let model = self
            .spawn_model()
            .unwrap_or_else(|| random_model(self.spawn_brand()));
        let place = self.places.spawn.selected(spawn.place);
        let color = spawn
            .color
            .selected()
            .and_then(|index| index.checked_sub(1));
        self.line_up(
            Vec::new(),
            Task::Spawn {
                model,
                color,
                place,
            },
        );
    }
}

pub fn model_name(model: usize) -> String {
    format!("{} {}", MODELS[model].brand, MODELS[model].name)
}

/// The name of a place where vehicles can be put.
pub fn place_name(place: Place) -> &'static str {
    t(match place {
        Place::WAREHOUSE => "Warehouse parking",
        Place::SIDE => "Side parking",
        Place::FRONT => "Front parking",
        Place::TUNING_AREA => "Tuning garage parking",
        Place::TRANSPORTER => "Tow Transporter",
        Place::GARAGE => "Underground garage",
        Place::OFFICE => "Transporter place behind the office",
        Place::WHOLESALER => "Transporter place at the wholesaler",
        Place::HAND_BACK => "Customer pickup (tuning)",
        _ => "My position (next to the driver's door)",
    })
}
