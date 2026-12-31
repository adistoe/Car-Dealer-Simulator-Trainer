//! The steps of a job: one vehicle after another, with some air for the game in between.

use std::time::{Duration, Instant};

use super::{Job, LOADING, NOT_RESPONDING, PAINT_DELAY, Task, problem};
use crate::app::run_on_main;
use crate::game::area_loading::{AreaState, prepare_area};
use crate::game::junkyard::scrap;
use crate::game::paint::repaint;
use crate::game::photo::{PhotoState, begin_photos, step_photos};
use crate::game::remove::remove_vehicle;
use crate::game::repair::{Repair, check_score, improve};
use crate::game::teleport::{PAINT_NOT_READY, teleport};
use crate::game::trophies::TrophyKind;
use crate::game::tuning::{Plan, Tuning, TuningColor, reset_tuning, tune};
use crate::game::types::{Options, Outcome, Place};
use crate::game::wear::{Wear, wear_down};
use crate::jobs::finish::repair_text;
use crate::lang::{t, tf};
use crate::log;
use crate::ui::Ui;

impl Ui {
    /// Continues the running job.
    pub fn step(&self) {
        self.main.stop_timer(crate::ui::timer::STEP);
        let Some(job) = self.run.with(|run| run.job.clone()) else {
            return;
        };
        if self.holds(&job) {
            return;
        }
        match &job.task {
            Task::Spawn {
                model,
                color,
                place,
            } => self.spawn_step(*model, *color, *place),
            Task::Sale(sale) => self.sale_step(sale),
            Task::Teleport(place) => self.teleport_step(*place),
            Task::Paint(color) => self.paint_step(*color),
            Task::Wear(wear) => self.wear_step(*wear),
            Task::Tune(tuning, color) => self.tune_step(*tuning, *color),
            Task::ResetTuning => self.reset_tuning_step(),
            Task::Remove => self.remove_step(),
            Task::Junk(trophy) => self.junk_step(*trophy),
            Task::Repair { options, photos } => self.repair_step(&job, options.as_ref(), *photos),
            Task::Fulfill { deal, order } => self.fulfill_step(*deal, order, &job.ids),
        }
    }

    /// The game does not respond, so the job ends.
    pub(super) fn give_up(&self) {
        self.run.update(|run| run.failed += 1);
        self.finish(NOT_RESPONDING);
    }

    /// Takes the next vehicle, or ends the job.
    fn next_vehicle(&self) -> Option<(String, String)> {
        let Some(id) = self.run.update(|run| run.queue.pop_front()) else {
            self.finish("Finished");
            return None;
        };
        let name = self.name_by_id(&id);
        self.show_working_on(&id, &name);
        Some((id, name))
    }

    pub(super) fn show_working_on(&self, id: &str, name: &str) {
        let (total, left) = self.run.with(|run| (run.total, run.queue.len()));
        self.status(&tf(
            "Working on {0} ({1} of {2}) …",
            &[&name, &(total - left), &total],
        ));
        log!("{name} [{id}]");
    }

    /// Stores the result of a vehicle and continues with the next one.
    fn vehicle_done(&self, id: &str, result: String, pause: u32) {
        self.results
            .update(|results| results.insert(id.to_owned(), result));
        self.release(id, false);
        self.show_done();
        self.step_in(pause);
    }

    fn show_done(&self) {
        self.set_progress(self.run.with(|run| run.total - run.queue.len()));
    }

    /// Counts what was done with a vehicle.
    fn count(&self, result: &crate::ue::Result<Outcome>) {
        self.run.update(|run| match result {
            Ok(Outcome::Done) => run.changed += 1,
            Ok(Outcome::Unchanged) => run.skipped += 1,
            _ => run.failed += 1,
        });
    }

    /// Loads the destination first if necessary. Returns whether it is there.
    fn is_destination_ready(&self, place: Place) -> bool {
        let state = match run_on_main(move || prepare_area(place)) {
            None => {
                self.run.update(|run| run.failed += run.queue.len());
                self.finish(NOT_RESPONDING);
                return false;
            }
            Some(state) => state,
        };
        match state {
            Ok(AreaState::Ready) => {
                self.run.update(|run| run.area_ready = true);
                true
            }
            Ok(AreaState::Loading) => {
                self.status(t(LOADING));
                self.step_in(250);
                false
            }
            Err(error) => {
                let text = t("not moved: ").to_owned() + t(error.as_str());
                let ids = self.run.with(|run| run.queue.clone());
                self.run.update(|run| run.failed += run.queue.len());
                self.results.update(|results| {
                    results.extend(ids.into_iter().map(|id| (id, text.clone())));
                });
                self.finish("Finished");
                false
            }
        }
    }

    fn teleport_step(&self, place: Place) {
        let (is_empty, is_ready) = self.run.with(|run| (run.queue.is_empty(), run.area_ready));
        if !is_empty && !is_ready && !self.is_destination_ready(place) {
            return;
        }
        let Some((id, name)) = self.next_vehicle() else {
            return;
        };
        let Some(result) = run_on_main(|| teleport(&id, place)) else {
            self.give_up();
            return;
        };
        // Repaired just before: the garage has to wait for the paint.
        if result
            .as_ref()
            .is_err_and(|error| error.as_str() == PAINT_NOT_READY)
            && self.can_wait_for_paint(&id)
        {
            self.run.update(|run| run.queue.push_front(id));
            self.status(&tf("{0}: waiting for the paint …", &[&name]));
            self.step_in(3000);
            return;
        }
        self.run.update(|run| run.wet = None);
        self.count(&result);
        let text = match (&result, problem(&result)) {
            (_, Some(problem)) => t("not moved: ").to_owned() + &problem,
            (Ok(Outcome::Unchanged), _) => t("already there").to_owned(),
            _ => t("teleported").to_owned(),
        };
        self.vehicle_done(&id, text, 700);
    }

    /// The paint gets 20 seconds.
    fn can_wait_for_paint(&self, id: &str) -> bool {
        self.run.update(|run| match &run.wet {
            Some((wet, since)) if wet == id => since.elapsed() < Duration::from_secs(20),
            _ => {
                run.wet = Some((id.to_owned(), Instant::now()));
                true
            }
        })
    }

    fn paint_step(&self, color: Option<usize>) {
        let Some((id, _)) = self.next_vehicle() else {
            return;
        };
        let Some(result) = run_on_main(|| repaint(&id, color)) else {
            self.give_up();
            return;
        };
        self.count(&result);
        if result == Ok(Outcome::Done) {
            self.painted
                .update(|painted| painted.insert(id.clone(), Instant::now()));
        }
        let text = match (&result, problem(&result)) {
            (_, Some(problem)) => t("not painted: ").to_owned() + &problem,
            (Ok(Outcome::Unchanged), _) => t("already has this color").to_owned(),
            _ => t("painted").to_owned(),
        };
        self.vehicle_done(&id, text, 200);
    }

    fn wear_step(&self, wear: Wear) {
        let Some((id, _)) = self.next_vehicle() else {
            return;
        };
        let Some(result) = run_on_main(|| wear_down(&id, wear)) else {
            self.give_up();
            return;
        };
        self.count(&result);
        if result == Ok(Outcome::Done) {
            if wear.is_paint() {
                self.painted
                    .update(|painted| painted.insert(id.clone(), Instant::now()));
            }
            self.pending
                .update(|pending| pending.undo(&self.settings, &id, wear));
        }
        let text = match (&result, problem(&result)) {
            (_, Some(problem)) => t("not changed: ").to_owned() + &problem,
            (Ok(Outcome::Unchanged), _) => t("nothing to do").to_owned(),
            _ => t("done").to_owned(),
        };
        self.vehicle_done(&id, text, 400);
    }

    /// Tunes a vehicle a bit further, because the game needs time in between.
    fn tune_step(&self, tuning: Tuning, color: TuningColor) {
        let current = self.run.update(|run| run.tuning.take());
        let current = current.or_else(|| Some((self.next_vehicle()?.0, Plan::new(tuning, color))));
        let Some((id, mut plan)) = current else {
            return;
        };
        let Some(result) = run_on_main(|| tune(&id, &mut plan)) else {
            self.give_up();
            return;
        };
        let result = match result {
            Ok(None) => {
                self.run.update(|run| run.tuning = Some((id, plan)));
                self.step_in(150);
                return;
            }
            Ok(Some(outcome)) => Ok(outcome),
            Err(error) => Err(error),
        };
        self.count(&result);
        let text = match (&result, problem(&result)) {
            (_, Some(problem)) => t("not tuned: ").to_owned() + &problem,
            (Ok(Outcome::Unchanged), _) => t("nothing to do").to_owned(),
            _ => t("tuned").to_owned(),
        };
        self.vehicle_done(&id, text, 200);
    }

    fn reset_tuning_step(&self) {
        let Some((id, _)) = self.next_vehicle() else {
            return;
        };
        let Some(result) = run_on_main(|| reset_tuning(&id)) else {
            self.give_up();
            return;
        };
        self.count(&result);
        if result == Ok(Outcome::Done) {
            self.painted
                .update(|painted| painted.insert(id.clone(), Instant::now()));
        }
        let text = match (&result, problem(&result)) {
            (_, Some(problem)) => t("not changed: ").to_owned() + &problem,
            (Ok(Outcome::Unchanged), _) => t("not tuned").to_owned(),
            _ => t("tuning removed").to_owned(),
        };
        self.vehicle_done(&id, text, 400);
    }

    fn remove_step(&self) {
        let Some((id, _)) = self.next_vehicle() else {
            return;
        };
        let Some(result) = run_on_main(|| remove_vehicle(&id)) else {
            self.give_up();
            return;
        };
        self.count(&result);
        let text = match problem(&result) {
            Some(problem) => t("not removed: ").to_owned() + &problem,
            None => {
                self.forget(&id);
                t("removed").to_owned()
            }
        };
        self.vehicle_done(&id, text, 300);
    }

    fn junk_step(&self, trophy: Option<TrophyKind>) {
        let Some((id, _)) = self.next_vehicle() else {
            return;
        };
        let Some(result) = run_on_main(|| scrap(&id, trophy)) else {
            self.give_up();
            return;
        };
        let price = result.as_ref().map_or(0.0, |(_, price)| *price);
        let result = result.map(|(outcome, _)| outcome);
        self.count(&result);
        self.run.update(|run| run.value_change += price);
        let text = match problem(&result) {
            Some(problem) => t("not scrapped: ").to_owned() + &problem,
            None => {
                self.forget(&id);
                t(if trophy.is_some() {
                    "made into a trophy"
                } else {
                    "sold to the junkyard"
                })
                .to_owned()
            }
        };
        self.vehicle_done(&id, text, 300);
    }

    /// Drops everything the mod has stored about a vehicle that no longer exists.
    pub(super) fn forget(&self, id: &str) {
        self.unqueue(id);
        self.locks
            .update(|locks| locks.set(&self.settings, id, None));
        self.pending
            .update(|pending| pending.remove(&self.settings, id));
        self.drop_from_jobs(id);
        // The rows of the table refer to the snapshot.
        let mut keep = self.ticked();
        keep.remove(id);
        self.table
            .snapshot
            .update(|snapshot| snapshot.cars.retain(|car| car.id != id));
        self.fill(&keep);
    }

    fn repair_step(&self, job: &Job, options: Option<&Options>, photos: bool) {
        if self.photo_step() {
            return;
        }
        let Some(options) = options else {
            // Only photos
            let ids = self.run.update(|run| std::mem::take(&mut run.queue));
            if ids.is_empty() {
                self.finish("Finished");
                return;
            }
            let waiting: Vec<_> = ids
                .into_iter()
                .map(|id| (self.paint_ready(&id), id))
                .map(|(at, id)| (id, at))
                .collect();
            self.run.update(|run| run.photos.waiting.extend(waiting));
            self.step_in(10);
            return;
        };
        let Some((id, _)) = self.next_vehicle() else {
            return;
        };
        // The game's own notification about the rating, only for a few vehicles
        let notify = job.ids.len() <= 3
            && !self
                .poll
                .score_ids
                .with(|score_ids| score_ids.contains(&id));
        let result = run_on_main(|| {
            if notify {
                check_score(&id, true);
            }
            improve(&id, options)
        });
        match result {
            None => self.give_up(),
            Some(result) => self.repaired(&id, options, photos, notify, result),
        }
    }

    fn repaired(
        &self,
        id: &str,
        options: &Options,
        photos: bool,
        notify: bool,
        result: crate::ue::Result<Repair>,
    ) {
        let text = match &result {
            Ok(repair) => repair_text(repair),
            Err(error) => t("failed: ").to_owned() + error.as_str(),
        };
        self.results
            .update(|results| results.insert(id.to_owned(), text));
        let is_locked = matches!(result, Ok(Repair::Locked(_)));
        let is_unchanged =
            matches!(&result, Ok(Repair::Finished(done)) if !done.changed && done.error.is_none());
        if !is_locked && !is_unchanged {
            self.painted
                .update(|painted| painted.insert(id.to_owned(), Instant::now()));
        }
        if photos && !is_locked {
            // Released after the photos
            let delay = if is_unchanged {
                Duration::ZERO
            } else {
                PAINT_DELAY
            };
            let entry = (id.to_owned(), Instant::now() + delay);
            self.run.update(|run| run.photos.waiting.push_back(entry));
        } else {
            self.release(id, false);
        }
        self.run.update(|run| match &result {
            Ok(Repair::Finished(done)) => {
                run.value_change += done.after - done.before;
                match &done.error {
                    Some(_) => run.failed += 1,
                    None if done.changed || done.wash_later => run.changed += 1,
                    None => run.skipped += 1,
                }
            }
            Ok(Repair::Locked(_)) => run.skipped += 1,
            Err(_) => run.failed += 1,
        });
        let error = match &result {
            Ok(Repair::Finished(done)) => done.error.as_ref(),
            Ok(Repair::Locked(_)) => None,
            Err(error) => Some(error),
        };
        if let Some(error) = error {
            log!("  {error}");
        }
        if notify
            && matches!(&result, Ok(Repair::Finished(done)) if done.changed && done.error.is_none())
        {
            self.poll.score_ids.update(|ids| ids.push(id.to_owned()));
        }
        if !is_locked && self.is_in_garage(id) {
            self.pending
                .update(|pending| pending.add(&self.settings, id, options));
        }
        self.show_done();
        self.step_in(400);
    }

    /// Continues with the photos of a repair job. Returns false if other work comes first.
    fn photo_step(&self) -> bool {
        let photos = self.run.with(|run| run.photos.clone());
        if let Some(id) = photos.shooting {
            match run_on_main(|| step_photos(None)) {
                None => self.step_in(1000),
                Some(Ok(PhotoState::Busy)) => self.step_in(100),
                Some(Ok(PhotoState::Done { .. })) => self.photos_done(&id, None),
                Some(Err(error)) => self.photos_done(&id, Some(t(error.as_str()))),
            }
            return true;
        }
        if self.run.with(|run| !run.queue.is_empty()) {
            return false;
        }
        let Some((id, at)) = photos.waiting.front().cloned() else {
            return false;
        };
        let name = self.name_by_id(&id);
        let done = photos.done + photos.failed;
        self.status(&tf(
            "Photographing {0} ({1} of {2}) …",
            &[&name, &(done + 1), &(done + photos.waiting.len())],
        ));
        let wait = at.saturating_duration_since(Instant::now());
        if !wait.is_zero() {
            self.step_in((wait.as_millis() as u32).clamp(10, 1000));
            return true;
        }
        self.run.update(|run| run.photos.waiting.pop_front());
        log!("Photo {name} [{id}]");
        let Some(result) = run_on_main(|| begin_photos(&id)) else {
            self.run.update(|run| run.photos.failed += 1);
            self.finish(NOT_RESPONDING);
            return true;
        };
        if result == Ok(Outcome::Done) {
            self.run.update(|run| run.photos.shooting = Some(id));
            self.step_in(100);
        } else {
            self.photos_done(&id, Some(&problem(&result).unwrap_or_default()));
        }
        true
    }

    fn photos_done(&self, id: &str, problem: Option<&str>) {
        self.run.update(|run| {
            run.photos.shooting = None;
            if problem.is_none() {
                run.photos.done += 1;
            } else {
                run.photos.failed += 1;
            }
        });
        let result = match problem {
            None => t("photographed").to_owned(),
            Some(problem) => t("no photos: ").to_owned() + problem,
        };
        self.results.update(|results| {
            let text = results.entry(id.to_owned()).or_default();
            if !text.is_empty() {
                text.push_str(", ");
            }
            text.push_str(&result);
        });
        self.release(id, false);
        self.set_progress(
            self.run
                .with(|run| run.total + run.photos.done + run.photos.failed),
        );
        self.step_in(300);
    }
}
