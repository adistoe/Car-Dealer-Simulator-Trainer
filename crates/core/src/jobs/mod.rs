//! What the window does with vehicles: jobs, the sale queue and what is finished later.

pub mod finish;
pub mod locks;
mod pausing;
pub mod pending;
pub mod queue;
mod sale;
mod spawn;
pub mod start;
mod steps;

use std::collections::VecDeque;
use std::rc::Rc;
use std::time::{Duration, Instant};

use crate::game::deliveries::Order;
use crate::game::sale_ads::SaleOptions;
use crate::game::trophies::TrophyKind;
use crate::game::tuning::{Plan, Tuning, TuningColor};
use crate::game::types::{Options, Outcome, Place};
use crate::game::wear::Wear;
use crate::lang::t;
use crate::ue::Result;

/// The game shows a new paint only after this time.
pub const PAINT_DELAY: Duration = Duration::from_secs(3);

const NOT_RESPONDING: &str = "Cancelled, the game is not responding";
const LOADING: &str = "Loading the destination …";

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SaleMode {
    New,
    Edit,
    Remove,
    /// Posts the ad if there is none, and sells the vehicle for its price at once
    Sell,
}

impl SaleMode {
    /// Whether vehicles without an ad get one.
    pub fn posts(self) -> bool {
        matches!(self, Self::New | Self::Sell)
    }
}

#[derive(Clone, Debug, PartialEq)]
pub struct SaleTask {
    pub mode: SaleMode,
    pub options: SaleOptions,
    /// The job comes from the sale queue
    pub automatic: bool,
}

/// What a job does.
#[derive(Clone, Debug, PartialEq)]
pub enum Task {
    Repair {
        options: Option<Options>,
        photos: bool,
    },
    Teleport(Place),
    /// `None` is a random color for each vehicle
    Paint(Option<usize>),
    /// The opposite of a repair
    Wear(Wear),
    /// Adds tuning parts
    Tune(Tuning, TuningColor),
    /// Removes all tuning parts
    ResetTuning,
    /// Removes the vehicles for good
    Remove,
    /// Sends the vehicles to the junkyard: `None` for money, otherwise for a trophy
    Junk(Option<TrophyKind>),
    Sale(SaleTask),
    Spawn {
        model: usize,
        /// `None` is a random one
        color: Option<usize>,
        place: Place,
    },
    /// Hands the vehicles over for a contract
    Fulfill {
        /// The position in `Deal::ALL`
        deal: usize,
        order: Order,
    },
}

/// A task for some vehicles. Jobs that are started while another one is running are lined up and
/// run one after another, before the sale queue.
#[derive(Clone, Debug, PartialEq)]
pub struct Job {
    pub number: u32,
    pub ids: Vec<String>,
    pub task: Task,
    /// Later jobs go first
    pub paused: bool,
}

impl Job {
    pub fn is_automatic(&self) -> bool {
        matches!(&self.task, Task::Sale(sale) if sale.automatic)
    }

    /// Whether the job puts vehicles up for sale or sells them.
    pub fn sells(&self) -> bool {
        matches!(&self.task, Task::Sale(sale) if sale.mode.posts())
    }

    pub fn takes_photos(&self) -> bool {
        matches!(self.task, Task::Repair { photos: true, .. })
    }

    /// Whether the job works right where the vehicles are.
    pub fn stays_in_place(&self) -> bool {
        matches!(
            self.task,
            Task::Repair { .. }
                | Task::Paint(_)
                | Task::Wear(_)
                | Task::Tune(..)
                | Task::ResetTuning
                | Task::Remove
                | Task::Junk(_)
        )
    }

    pub fn repairs(&self) -> bool {
        matches!(
            self.task,
            Task::Repair {
                options: Some(_),
                ..
            }
        )
    }
}

/// The photos of a job.
#[derive(Clone, Debug, Default)]
pub struct PhotoRun {
    /// The vehicle in the studio
    pub shooting: Option<String>,
    /// Vehicles to photograph and the earliest time, because the game updates the paint late
    pub waiting: VecDeque<(String, Instant)>,
    pub done: usize,
    pub failed: usize,
}

/// The vehicle of a sales job and what was already done for it.
#[derive(Clone, Debug)]
pub struct Selling {
    pub id: String,
    pub options: SaleOptions,
    pub since: Instant,
    pub shot: bool,
    /// The photos are taken before parking
    pub photos_first: bool,
    pub parked: bool,
    /// It got its ad and is only being sold
    pub posted: bool,
}

/// The running job.
#[derive(Clone, Debug, Default)]
pub struct Run {
    /// `None` if nothing is running
    pub job: Option<Rc<Job>>,
    /// Vehicles that are not started yet
    pub queue: VecDeque<String>,
    pub total: usize,
    pub changed: usize,
    pub skipped: usize,
    pub failed: usize,
    /// Of all repaired vehicles, or what the sold ones have brought in
    pub value_change: f64,
    /// The destination is loaded
    pub area_ready: bool,
    /// Ends as soon as the vehicle in the studio is done
    pub stopping: bool,
    /// Waits between two vehicles because everything is paused
    pub on_hold: bool,
    /// The vehicle whose paint is still being updated, and since when
    pub wet: Option<(String, Instant)>,
    /// The vehicle that is being tuned, with what is left to do
    pub tuning: Option<(String, Plan)>,
    pub photos: PhotoRun,
    pub selling: Option<Selling>,
    /// Vehicles added to the sale queue
    pub queued: usize,
    /// The vehicle that was created
    pub spawned: Option<String>,
    /// The result of a job from the sale queue
    pub report: String,
}

impl Run {
    /// Removes vehicles that are not started yet, and those that only need photos. Returns both.
    fn take_out(&mut self, ids: &[String]) -> (Vec<String>, Vec<String>) {
        let mut queued = Vec::new();
        self.queue.retain(|id| {
            let stays = !ids.contains(id);
            if !stays {
                queued.push(id.clone());
            }
            stays
        });
        let mut photos = Vec::new();
        self.photos.waiting.retain(|(id, _)| {
            let stays = !ids.contains(id);
            if !stays {
                photos.push(id.clone());
            }
            stays
        });
        self.total -= queued.len();
        (queued, photos)
    }
}

/// Why something was not done, in the language of the window. `None` if it was done or if nothing
/// had to be done.
fn problem(result: &Result<Outcome>) -> Option<String> {
    match result {
        Ok(Outcome::Done | Outcome::Unchanged) => None,
        Ok(Outcome::Locked(lock)) => Some(t(lock.text()).to_owned()),
        Err(error) => Some(t(error.as_str()).to_owned()),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn taking_vehicles_out() {
        let ids = |ids: &[&str]| -> Vec<String> { ids.iter().map(|&id| id.to_owned()).collect() };
        let mut run = Run {
            queue: ids(&["B", "C", "D"]).into(),
            total: 5,
            ..Default::default()
        };
        run.photos
            .waiting
            .push_back(("A".to_owned(), Instant::now()));
        let taken = run.take_out(&ids(&["A", "D", "B", "X"]));
        assert_eq!(taken, (ids(&["B", "D"]), ids(&["A"])));
        assert_eq!(run.queue, ids(&["C"]));
        assert!(run.photos.waiting.is_empty());
        assert_eq!(run.total, 3);
    }
}
