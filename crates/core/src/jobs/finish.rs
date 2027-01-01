//! Ends jobs and reports what they have done.

use std::collections::BTreeSet;
use std::time::{Duration, Instant};

use super::{Job, SaleMode, Task};
use crate::app::run_on_main_within;
use crate::game::area_loading::release_area_later;
use crate::game::repair::{Repair, Repaired};
use crate::game::vehicles::COLORS;
use crate::lang::{t, tf};
use crate::ui::events::EventKind;
use crate::ui::format::{number, signed};
use crate::ui::{Ui, timer};

/// What a repair has done, for the table.
pub fn repair_text(repair: &Repair) -> String {
    let done = match repair {
        Repair::Locked(lock) => return t(lock.text()).to_owned(),
        Repair::Finished(done) => done,
    };
    let Repaired {
        changed,
        no_parts,
        wash_later,
        before,
        after,
        error,
    } = done;
    let mut text = match error {
        Some(error) => t("partly done: ").to_owned() + error.as_str(),
        None => t(if *changed { "done" } else { "nothing to do" }).to_owned(),
    };
    if (after - before).round() != 0.0 {
        text += &format!(", {} {}", t("value"), signed(after - before));
    }
    if *wash_later {
        text += &format!(", {}", t("wash follows after driving out"));
    }
    if *no_parts {
        text += &format!(", {}", t("parts not possible for this model"));
    }
    text
}

impl Ui {
    /// The job is done with a vehicle. `untick`: it loses its tick.
    pub(super) fn release(&self, id: &str, untick: bool) {
        self.held.update(|held| held.remove(id));
        let mut keep = self.ticked();
        if untick {
            keep.remove(id);
        }
        self.fill(&keep);
    }

    /// Takes a vehicle out of all jobs, except for what is being done with it right now.
    pub fn drop_from_jobs(&self, id: &str) {
        let was_queued = self.run.update(|run| {
            let before = run.queue.len();
            run.queue.retain(|queued| queued != id);
            run.photos.waiting.retain(|(waiting, _)| waiting != id);
            run.total -= before - run.queue.len();
            before != run.queue.len()
        });
        if was_queued {
            self.held.update(|held| held.remove(id));
        }
        self.lineup.update(|jobs| {
            jobs.iter_mut()
                .for_each(|job| job.ids.retain(|other| other != id));
            jobs.retain(|job| {
                matches!(job.task, Task::Spawn { .. } | Task::Fulfill { .. }) || !job.ids.is_empty()
            });
        });
    }

    /// The first vehicle of the job with this kind of problem.
    fn first_problem(&self, job: &Job, prefix: &str) -> String {
        let prefix = t(prefix);
        let found = self.results.with(|results| {
            results
                .iter()
                .filter(|(id, _)| job.ids.contains(id))
                .find_map(|(id, text)| {
                    text.split_once(prefix)
                        .map(|(_, problem)| (id.clone(), problem.to_owned()))
                })
        });
        let Some((id, problem)) = found else {
            return String::new();
        };
        let end = if problem.ends_with('.') { "" } else { "." };
        format!(" {}: {problem}{end}", self.name_by_id(&id))
    }

    /// Ends the running job. `head` says how.
    pub fn finish(&self, head: &str) {
        let run = self.run.get();
        let Some(job) = run.job.clone() else {
            return;
        };
        if run.spawned.is_some() {
            self.status(t(
                "The vehicle is already there. It is only being finished …",
            ));
            return;
        }
        if run.photos.shooting.is_some() {
            self.run.update(|run| {
                run.stopping = true;
                run.queue.clear();
                run.photos.waiting.clear();
            });
            self.status(t("Cancelled. The current pictures are finished first …"));
            return;
        }
        if !job.is_automatic() {
            self.poll.result_at.set(Some(Instant::now()));
        }
        // Time for everything else before the queue goes on
        self.queue_checked.set(Some(Instant::now()));
        if !job.stays_in_place() {
            run_on_main_within(Duration::from_secs(2), release_area_later);
        }
        self.main.stop_timer(timer::STEP);
        self.run.update(|run| {
            run.job = None;
            run.on_hold = false;
            run.queue.clear();
            run.photos.waiting.clear();
            run.selling = None;
            run.tuning = None;
        });
        self.show_busy();
        if self.has_next_job() {
            self.main.start_timer(timer::NEXT, 50);
        }
        self.held.update(BTreeSet::clear);
        self.fill(&self.ticked());
        self.refresh(true);
        let head = t(head);
        let (changed, skipped, failed) = (run.changed, run.skipped, run.failed);
        // The game updates the paint of repaired and new vehicles late.
        let mut read_again = 3000;
        match &job.task {
            Task::Spawn { .. } => {
                read_again = 7000;
                self.status(head);
            }
            Task::Fulfill { .. } => {
                // Otherwise the result is already shown.
                if changed == 0 {
                    self.status(head);
                }
            }
            Task::Sale(sale) if sale.automatic => {
                let is_paused = self.queue.with(|queue| queue.paused);
                let mut report = run.report.clone();
                let is_sold = sale.mode == SaleMode::Sell
                    && changed > 0
                    && run.selling.is_none()
                    && !is_paused;
                let kind = if is_sold {
                    EventKind::Sale
                } else {
                    EventKind::Ad
                };
                if let Some(selling) = run.selling.as_ref().filter(|_| !is_paused) {
                    let name = self.name_by_id(&selling.id);
                    report = tf("{0} stays in the sale queue: ", &[&name]) + head;
                    self.queue.update(|queue| queue.postpone(&selling.id, head));
                }
                self.report(
                    kind,
                    if is_paused {
                        t("The sale queue is paused.")
                    } else {
                        &report
                    },
                );
            }
            Task::Sale(sale) if sale.mode == SaleMode::Sell => {
                let mut text = tf(
                    "{0}: {1} vehicles sold for {2} $, {3} not.",
                    &[&head, &changed, &number(run.value_change), &failed],
                );
                if run.queued > 0 {
                    text += " ";
                    text += &tf("Waiting for a free space: {0}.", &[&run.queued]);
                }
                self.report(
                    EventKind::Sale,
                    &(text + &self.first_problem(&job, "not sold: ")),
                );
            }
            Task::Remove => {
                let text = tf(
                    "{0}: {1} vehicles removed, {2} not.",
                    &[&head, &changed, &failed],
                );
                self.report(
                    EventKind::Other,
                    &(text + &self.first_problem(&job, "not removed: ")),
                );
            }
            Task::Junk(trophy) => {
                let kind = match trophy {
                    None => EventKind::Sale,
                    Some(_) => EventKind::Other,
                };
                let text = match trophy {
                    None => tf(
                        "{0}: {1} vehicles sold to the junkyard for {2} $, {3} not.",
                        &[&head, &changed, &number(run.value_change), &failed],
                    ),
                    Some(_) => tf(
                        "{0}: {1} vehicles made into trophies, {2} not.",
                        &[&head, &changed, &failed],
                    ),
                };
                self.report(kind, &(text + &self.first_problem(&job, "not scrapped: ")));
            }
            Task::Sale(sale) => {
                let (text, prefix) = match sale.mode {
                    SaleMode::New | SaleMode::Sell => (
                        "{0}: {1} vehicles put up for sale, {2} not.",
                        "not for sale: ",
                    ),
                    SaleMode::Edit => ("{0}: {1} ads changed, {2} not.", "failed: "),
                    SaleMode::Remove => ("{0}: {1} vehicles taken off sale, {2} not.", "failed: "),
                };
                let mut text = tf(text, &[&head, &changed, &failed]);
                if run.queued > 0 {
                    text += " ";
                    text += &tf("Waiting for a free space: {0}.", &[&run.queued]);
                }
                self.report(EventKind::Ad, &(text + &self.first_problem(&job, prefix)));
            }
            Task::Paint(color) => {
                let text = match color {
                    Some(color) => tf(
                        "{0}: {1} vehicles painted {2}, {3} already had this color, {4} not possible.",
                        &[&head, &changed, &t(COLORS[*color].name), &skipped, &failed],
                    ),
                    None => tf(
                        "{0}: {1} vehicles painted in random colors, {2} not possible.",
                        &[&head, &changed, &failed],
                    ),
                };
                self.report(
                    EventKind::Paint,
                    &(text + &self.first_problem(&job, "not painted: ")),
                );
            }
            Task::Wear(wear) => {
                read_again = 7000;
                let text = tf(
                    "{0}: {1}. {2} vehicles changed, {3} already like this, {4} not possible.",
                    &[&head, &t(wear.text()), &changed, &skipped, &failed],
                );
                self.report(
                    EventKind::Other,
                    &(text + &self.first_problem(&job, "not changed: ")),
                );
            }
            Task::Tune(..) => {
                let text = tf(
                    "{0}: {1} vehicles tuned, {2} already like this, {3} not possible.",
                    &[&head, &changed, &skipped, &failed],
                );
                self.report(
                    EventKind::Tuning,
                    &(text + &self.first_problem(&job, "not tuned: ")),
                );
            }
            Task::ResetTuning => {
                read_again = 7000;
                let text = tf(
                    "{0}: tuning removed from {1} vehicles, {2} had none, {3} not possible.",
                    &[&head, &changed, &skipped, &failed],
                );
                self.report(
                    EventKind::Tuning,
                    &(text + &self.first_problem(&job, "not changed: ")),
                );
            }
            Task::Teleport(_) => {
                let text = tf(
                    "{0}: {1} vehicles teleported, {2} not moved.",
                    &[&head, &changed, &(failed + skipped)],
                );
                self.report(
                    EventKind::Teleport,
                    &(text + &self.first_problem(&job, "not moved: ")),
                );
            }
            Task::Repair { options, photos } => {
                let mut shots = String::new();
                if *photos {
                    let (done, failed) = (run.photos.done, run.photos.failed);
                    shots = format!(
                        " {}",
                        tf("Photos: {0} vehicles, {1} not.", &[&done, &failed])
                    );
                    if failed > 0 {
                        shots += &self.first_problem(&job, "no photos: ");
                    }
                }
                if options.is_none() {
                    self.report(EventKind::Repair, &format!("{head}.{shots}"));
                } else {
                    read_again = 7000;
                    let text = tf(
                        "{0}: {1} edited, {2} unchanged or locked, {3} with errors. Value change: {4}.",
                        &[
                            &head,
                            &changed,
                            &skipped,
                            &failed,
                            &signed(run.value_change),
                        ],
                    );
                    if shots.is_empty() {
                        shots =
                            format!(" {}", t("The game updates the paint after a few seconds."));
                    }
                    self.report(EventKind::Repair, &(text + &shots));
                }
            }
        }
        self.main.start_timer(timer::AFTER, read_again);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::game::types::Lock;
    use crate::lang;

    #[test]
    fn repair_results() {
        lang::select("en");
        assert_eq!(
            repair_text(&Repair::Locked(Lock::Customer)),
            "customer vehicle - locked"
        );
        let mut done = Repaired::default();
        assert_eq!(
            repair_text(&Repair::Finished(done.clone())),
            "nothing to do"
        );
        done = Repaired {
            changed: true,
            before: 1000.0,
            after: 2500.0,
            ..done
        };
        assert_eq!(
            repair_text(&Repair::Finished(done.clone())),
            "done, value +1'500"
        );
        done = Repaired {
            after: 1000.2,
            error: Some("no reason".into()),
            ..done
        };
        assert_eq!(
            repair_text(&Repair::Finished(done)),
            "partly done: no reason"
        );
    }
}
