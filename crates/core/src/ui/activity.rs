//! Activity: what the trainer is doing, what comes next and what it waits for.

use std::cell::Cell;
use std::time::Instant;

use windows_sys::Win32::UI::WindowsAndMessaging::{GetSystemMetrics, SM_CXVSCROLL};

use super::Ui;
use super::sections::Section;
use super::state::State;
use super::vehicle_menu::Entry;
use crate::game::types::Lock;
use crate::jobs::{Job, Run, SaleMode, Task};
use crate::lang::{t, tf};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ActKind {
    Now,
    Next,
    Plan,
    Waiting,
    Ready,
}

/// What the right-click menu does with the selected rows.
#[derive(Clone, Copy)]
enum RowChoice {
    PutFirst,
    PutLast,
    Remove,
}

/// A row of the table.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Act {
    pub kind: ActKind,
    /// A vehicle, or the number of a job
    id: String,
    pub task: String,
    pub car: String,
    state: String,
}

#[derive(Default)]
pub struct Activity {
    pub acts: State<Vec<Act>>,
    is_filling: Cell<bool>,
}

fn plan_id(job: &Job) -> String {
    format!("#{}", job.number)
}

/// What the running job is doing with its vehicle.
fn now_text(run: &Run, job: &Job) -> &'static str {
    let shoots_now = !job.repairs() || (run.queue.is_empty() && !run.photos.waiting.is_empty());
    if run.photos.shooting.is_some() || (job.takes_photos() && shoots_now) {
        return "photos are being taken";
    }
    match &job.task {
        Task::Spawn { .. } => "being created",
        Task::Sale(sale) => match sale.mode {
            SaleMode::New => "being put up for sale",
            SaleMode::Edit => "ad is being changed",
            SaleMode::Remove => "being taken off sale",
        },
        Task::Teleport(_) => "being teleported",
        Task::Paint(_) => "being painted",
        Task::Repair { .. } => "being repaired",
    }
}

impl Ui {
    pub fn size_activity_columns(&self, table: i32, log: i32) {
        // SAFETY: Has no requirements.
        let bar = unsafe { GetSystemMetrics(SM_CXVSCROLL) } + self.s(4);
        let activity = &self.controls.activity;
        let rest = table - bar;
        let (task, car) = (rest * 32 / 100, rest * 25 / 100);
        for (index, width) in [task, car, rest - task - car].into_iter().enumerate() {
            activity.table.set_column_width(index, width);
        }
        activity
            .log
            .set_column_width(1, (log - self.s(58) - bar).max(self.s(100)));
    }

    fn running_acts(&self, acts: &mut Vec<Act>) {
        let run = self.run.get();
        let Some(job) = &run.job else {
            return;
        };
        let task = self.job_name(job);
        let now = t(now_text(&run, job)).to_owned();
        let current = run.selling.as_ref().map(|selling| &selling.id);
        let current = current.or(run.photos.shooting.as_ref()).map(|id| (id, ""));
        let queue = run.queue.iter().map(|id| (id, "comes next"));
        let photos = run
            .photos
            .waiting
            .iter()
            .map(|(id, _)| (id, "photos follow"));
        for (index, (id, state)) in current.into_iter().chain(queue).chain(photos).enumerate() {
            acts.push(Act {
                kind: if index == 0 {
                    ActKind::Now
                } else {
                    ActKind::Next
                },
                id: id.clone(),
                task: task.clone(),
                car: self.name_by_id(id),
                state: if index == 0 {
                    now.clone()
                } else {
                    t(state).to_owned()
                },
            });
        }
        if acts.is_empty() {
            // A new vehicle, or the last one
            let car = self.job_cars(job);
            acts.push(Act {
                kind: ActKind::Now,
                id: String::new(),
                task,
                car,
                state: now,
            });
        }
    }

    fn waiting_acts(&self, acts: &mut Vec<Act>) {
        let queue = self.queue.get();
        let snapshot = self.table.snapshot.get();
        for waiting in &queue.waiting {
            let id = &waiting.id;
            let Some(place) = queue.position(id) else {
                continue;
            };
            if self.held.with(|held| held.contains(id)) {
                continue;
            }
            let car = snapshot.cars.iter().find(|car| car.id == *id);
            let lock = car.map_or(Lock::Waiting, |car| car.base_lock);
            let left = waiting
                .retry
                .map(|at| at.saturating_duration_since(Instant::now()));
            let state = if queue.paused {
                t("paused").to_owned()
            } else if lock != Lock::Waiting {
                t(lock.text()).to_owned()
            } else if let Some(left) = left.filter(|left| !left.is_zero()) {
                let minutes = left.as_millis().div_ceil(60_000);
                format!(
                    "{} – {}",
                    waiting.why,
                    tf("next attempt in {0} min", &[&minutes])
                )
            } else if queue.front_loaded {
                t("waiting for a free space").to_owned()
            } else {
                t("waiting until you are closer to the front parking").to_owned()
            };
            acts.push(Act {
                kind: ActKind::Waiting,
                id: id.clone(),
                task: format!("{} {place}", t("Sale queue")),
                car: self.name_by_id(id),
                state,
            });
        }
    }

    /// What is done as soon as it is possible.
    fn ready_acts(&self, acts: &mut Vec<Act>) {
        let mut add = |task: &str, car: String, state: &str| {
            let (task, state) = (t(task).to_owned(), t(state).to_owned());
            acts.push(Act {
                kind: ActKind::Ready,
                id: String::new(),
                task,
                car,
                state,
            });
        };
        let snapshot = self.table.snapshot.get();
        let pending = self.pending.get();
        let stored = snapshot
            .cars
            .iter()
            .filter(|car| car.garage && pending.0.contains_key(&car.id));
        let stored: Vec<_> = stored.collect();
        if let Some(car) = stored.first() {
            let cars = if stored.len() == 1 {
                car.name.clone()
            } else {
                tf("{0} repaired vehicles", &[&stored.len()])
            };
            add(
                "Check the paint after the garage",
                cars,
                "waiting until they are driven out",
            );
        }
        let (trade, extras) = (&self.controls.trade, &self.controls.extras);
        for (check, task, state) in [
            (
                trade.sell_on_site,
                "Sell to customers on site automatically",
                "waiting for customers",
            ),
            (
                trade.sell_online,
                "Sell to online customers automatically",
                "waiting for customers",
            ),
            (
                self.controls.show.keep_full,
                "Keep the showroom full",
                "waiting for a free space",
            ),
            (
                extras.trucks,
                "Load and unload delivery trucks at once",
                "waiting for a truck",
            ),
            (
                extras.safes,
                "Take safes from vehicles into the inventory",
                "waiting for a safe",
            ),
        ] {
            if check.is_checked() {
                add(task, String::new(), state);
            }
        }
    }

    fn activities(&self) -> Vec<Act> {
        let mut acts = Vec::new();
        self.running_acts(&mut acts);
        for job in self.lineup.get().iter() {
            acts.push(Act {
                kind: ActKind::Plan,
                id: plan_id(job),
                task: self.job_name(job),
                car: self.job_cars(job),
                state: t("lined up").to_owned(),
            });
        }
        self.waiting_acts(&mut acts);
        self.ready_acts(&mut acts);
        if acts.is_empty() {
            acts.push(Act {
                kind: ActKind::Ready,
                id: String::new(),
                task: t("Nothing to do").to_owned(),
                car: String::new(),
                state: String::new(),
            });
        }
        acts
    }

    /// The selected vehicles of the sale queue, or the selected jobs.
    fn chosen_acts(&self, kind: ActKind) -> Vec<String> {
        let acts = self.activity.acts.get();
        let rows = self.controls.activity.table.selected_rows();
        let chosen = rows.into_iter().filter_map(|row| acts.get(row));
        chosen
            .filter(|act| act.kind == kind)
            .map(|act| act.id.clone())
            .collect()
    }

    /// Right-click on the table: changes the selected jobs and vehicles.
    pub fn activity_menu(&self) {
        let title = {
            let acts = self.activity.acts.get();
            let rows = self.controls.activity.table.selected_rows();
            let chosen: Vec<&Act> = rows
                .into_iter()
                .filter_map(|row| acts.get(row))
                .filter(|act| matches!(act.kind, ActKind::Waiting | ActKind::Plan))
                .collect();
            match chosen[..] {
                [] => return,
                [act] => format!("{}: {}", act.task, act.car),
                _ => tf("{0} selected", &[&chosen.len()]),
            }
        };
        let choice = self.show_menu(&[
            Entry::Title(title),
            Entry::Line,
            Entry::new(t("Put first"), RowChoice::PutFirst, true),
            Entry::new(t("Put last"), RowChoice::PutLast, true),
            Entry::new(t("Remove from the queue"), RowChoice::Remove, true),
        ]);
        match choice {
            Some(RowChoice::PutFirst) => self.move_waiting(true),
            Some(RowChoice::PutLast) => self.move_waiting(false),
            Some(RowChoice::Remove) => self.drop_waiting(),
            None => return,
        }
        self.show_activity();
    }

    /// Right-click on the list of events.
    pub fn log_menu(&self) {
        let has_events = self.events.with(|events| !events.is_empty());
        let entries = [Entry::new(t("Clear list"), (), has_events)];
        if self.show_menu(&entries).is_some() {
            self.clear_events();
        }
    }

    fn show_pause_button(&self) {
        let pause = self.controls.activity.pause;
        let (has_queue, is_paused) = self
            .queue
            .with(|queue| (!queue.places.is_empty(), queue.paused));
        pause.enable(has_queue);
        let is_paused = is_paused && has_queue;
        if pause.update_text(t(if is_paused {
            "Continue queue"
        } else {
            "Pause queue"
        })) {
            pause.invalidate();
        }
    }

    pub fn show_activity(&self) {
        if self.activity.is_filling.get() {
            return;
        }
        let acts = self.activities();
        if acts != *self.activity.acts.get() {
            self.activity.is_filling.set(true);
            let mut chosen = self.chosen_acts(ActKind::Waiting);
            chosen.extend(self.chosen_acts(ActKind::Plan));
            self.activity.acts.set(acts.clone());
            let table = self.controls.activity.table;
            table.resize(acts.len());
            for (row, act) in acts.iter().enumerate() {
                for (column, text) in [&act.task, &act.car, &act.state].into_iter().enumerate() {
                    table.set_cell(row, column, text);
                }
                let can_be_chosen = matches!(act.kind, ActKind::Waiting | ActKind::Plan);
                table.select(row, can_be_chosen && chosen.contains(&act.id));
            }
            table.invalidate();
            self.controls.heads[Section::Activity as usize].invalidate();
            self.activity.is_filling.set(false);
        }
        self.show_pause_button();
    }

    /// Removes the selected jobs and vehicles.
    pub fn drop_waiting(&self) {
        let ids = self.chosen_acts(ActKind::Waiting);
        let plans = self.chosen_acts(ActKind::Plan);
        let is_chosen = |job: &Job| plans.contains(&plan_id(job));
        let gone: Vec<String> = self
            .lineup
            .get()
            .iter()
            .filter(|job| is_chosen(job))
            .map(|job| self.job_name(job))
            .collect();
        self.lineup
            .update(|jobs| jobs.retain(|job| !is_chosen(job)));
        if !gone.is_empty() {
            self.status(&tf("No longer lined up: {0}.", &[&gone.join(", ")]));
        }
        let Some(first) = ids.first() else {
            return;
        };
        let name = self.name_by_id(first);
        ids.iter().for_each(|id| self.unqueue(id));
        self.fill(&self.ticked());
        self.status(&if ids.len() == 1 {
            tf("{0} is no longer in the sale queue.", &[&name])
        } else {
            tf("{0} vehicles removed from the sale queue.", &[&ids.len()])
        });
    }

    /// Puts the selected jobs and vehicles first or last.
    fn move_waiting(&self, is_first: bool) {
        let plans = self.chosen_acts(ActKind::Plan);
        self.lineup.update(|jobs| {
            jobs.make_contiguous()
                .sort_by_key(|job| plans.contains(&plan_id(job)) != is_first);
        });
        let ids = self.chosen_acts(ActKind::Waiting);
        if ids.is_empty() {
            return;
        }
        self.queue.update(|queue| {
            if is_first {
                queue.put_first(&ids);
            } else {
                queue.put_last(&ids);
            }
        });
        self.queue_changed();
        self.fill(&self.ticked());
    }
}
