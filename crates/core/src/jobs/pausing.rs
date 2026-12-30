//! Pauses everything, or single entries of the list.

use std::time::Duration;

use super::{Job, Task};
use crate::app::run_on_main_within;
use crate::game::area_loading::release_area_later;
use crate::lang::t;
use crate::ui::{Ui, timer};

const PAUSED: &str = "AllPaused";
const ALL_PAUSED: &str = "Everything is paused.";

impl Ui {
    /// Whether a lined up job can start.
    pub fn has_next_job(&self) -> bool {
        !self.all_paused.get() && self.lineup.with(|jobs| jobs.iter().any(|job| !job.paused))
    }

    /// Starts the next job, unless one is running.
    fn start_next_soon(&self) {
        if !self.is_busy() && self.has_next_job() {
            self.main.start_timer(timer::NEXT, 50);
        }
    }

    /// Pauses or continues jobs, the sale queue and the automatic functions of the list. The
    /// vehicle in work is finished first.
    pub fn pause_all(&self, on: bool) {
        self.all_paused.set(on);
        self.settings.set_flag(PAUSED, on);
        if on {
            let is_working = self.is_busy() && !self.run.with(|run| run.on_hold);
            self.status(t(if is_working {
                "Everything pauses as soon as the current vehicle is done."
            } else {
                ALL_PAUSED
            }));
            return;
        }
        self.status(t("Everything continues."));
        if self.run.update(|run| std::mem::take(&mut run.on_hold)) {
            self.step_in(50);
        }
        self.start_next_soon();
    }

    /// Stops the running job between two vehicles if everything is paused.
    pub(super) fn holds(&self, job: &Job) -> bool {
        if !self.all_paused.get() {
            return false;
        }
        let can_hold = self.run.with(|run| {
            let has_more = matches!(job.task, Task::Spawn { .. } | Task::Fulfill { .. })
                || !run.queue.is_empty()
                || !run.photos.waiting.is_empty();
            has_more
                && run.selling.is_none()
                && run.photos.shooting.is_none()
                && run.spawned.is_none()
        });
        if !can_hold {
            return false;
        }
        self.run.update(|run| {
            run.on_hold = true;
            run.area_ready = false;
        });
        if !matches!(
            job.task,
            Task::Repair { .. } | Task::Paint(_) | Task::Wear(_) | Task::Remove
        ) {
            run_on_main_within(Duration::from_secs(2), release_area_later);
        }
        self.status(t(ALL_PAUSED));
        true
    }

    /// Pauses or continues lined up jobs.
    pub fn pause_jobs(&self, numbers: &[u32], on: bool) {
        self.lineup.update(|jobs| {
            for job in jobs.iter_mut().filter(|job| numbers.contains(&job.number)) {
                job.paused = on;
            }
        });
        self.start_next_soon();
    }

    /// Takes vehicles that come next out of the running job. They get paused jobs of their own.
    pub fn pause_next(&self, ids: &[String]) {
        let Some(job) = self.run.with(|run| run.job.clone()) else {
            return;
        };
        let (queued, photos) = self.run.update(|run| run.take_out(ids));
        self.held.update(|held| {
            held.retain(|id| !queued.contains(id) && !photos.contains(id));
        });
        let shoot = Task::Repair {
            options: None,
            photos: true,
        };
        for (ids, task) in [(photos, shoot), (queued, job.task.clone())] {
            if ids.is_empty() {
                continue;
            }
            self.last_job.set(self.last_job.get() + 1);
            let job = Job {
                number: self.last_job.get(),
                ids,
                task,
                paused: true,
            };
            self.lineup.update(|jobs| jobs.push_front(job));
        }
    }
}
