//! Wins races.

use std::time::{Duration, Instant};

use super::extras::racing;
use super::types::World;
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, FArray, Obj, Result};

/// The time in seconds that counts at most for a drag race. The best opponents need 20.
const DRAG_TIME: f64 = 15.0;
/// Seconds that always stay in an off-road race
const SPARE: f64 = 5.0;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Kind {
    /// Against others on a track, also for pink slips
    Track,
    OffRoad,
    Drag,
}

/// The running race, in the same order in which the game checks it.
fn running(racing: Obj) -> Option<Kind> {
    if racing.get("RaceStarted") != Some(true) {
        return None;
    }
    [
        ("Track", Kind::Track),
        ("RaceUIoffRoad", Kind::OffRoad),
        ("RaceDragUI", Kind::Drag),
    ]
    .into_iter()
    .find(|(field, _)| {
        racing
            .get_obj(field)
            .is_some_and(|object| object.is_alive())
    })
    .map(|(_, kind)| kind)
}

/// The laps count first for the order, and the race ends for the others after their last one. So
/// they start their first lap again and again.
fn hold_opponents(racing: Obj) {
    if let Some(laps) = racing.get::<FArray>("CurrentLaps") {
        laps.elements(size_of::<i32>())
            .for_each(|lap| lap.write(0, 0_i32));
    }
}

fn limit_time(racing: Obj, most: f64) {
    if racing
        .get::<f64>("TimeElapsed")
        .is_some_and(|time| time > most)
    {
        racing.set("TimeElapsed", most);
    }
}

/// How to win races.
#[derive(Clone, Copy, Debug, Default)]
pub struct RaceRules {
    /// The player cannot lose, but drives to the finish
    pub lead: bool,
    /// Every race ends as a victory right after the start
    pub instant: bool,
}

/// When the running race was noticed, `None` in it once the mod has tried to end it
static STARTED: Shared<Option<Option<Instant>>> = Shared::new(None);

/// Returns the result if a race was ended.
pub fn race_tick(world: &World, rules: RaceRules) -> Option<Result<()>> {
    let race = racing(world)
        .filter(|_| rules.lead || rules.instant)
        .and_then(|racing| Some((racing, running(racing)?)));
    let Some((racing, kind)) = race else {
        STARTED.set(None);
        return None;
    };
    if rules.instant {
        let started = STARTED.get().unwrap_or_else(|| Some(Instant::now()));
        STARTED.set(Some(started));
        // The game finishes its own start first.
        if started.is_some_and(|started| started.elapsed() >= Duration::from_secs(1)) {
            STARTED.set(Some(None));
            return Some(win(racing, kind).inspect_err(|error| log!("race: {error}")));
        }
    }
    keep_lead(racing, kind);
    None
}

/// Keeps the player in the lead.
fn keep_lead(racing: Obj, kind: Kind) {
    match kind {
        Kind::Track => hold_opponents(racing),
        Kind::OffRoad => {
            if let Some(limit) = racing.get::<f64>("TimeMax").filter(|&limit| limit > 0.0) {
                limit_time(racing, (limit - SPARE).max(0.0));
            }
        }
        Kind::Drag => limit_time(racing, DRAG_TIME),
    }
}

/// Ends the race as a victory, with the functions of the game.
fn win(racing: Obj, kind: Kind) -> Result<()> {
    match kind {
        Kind::Track => {
            let finish = Call::new(racing, "FinishRace").prepare()?;
            hold_opponents(racing);
            let last = racing.get::<i32>("MaxLap").unwrap_or(1).max(1);
            racing.set("CurrentLap", last);
            Call::new(racing, "CalculateOrder").run()?;
            finish.run();
        }
        Kind::OffRoad => {
            Call::new(racing, "FinishRaceOffRoad")
                .arg("Success", true)
                .run()?;
        }
        Kind::Drag => {
            limit_time(racing, DRAG_TIME);
            Call::new(racing, "FinishRaceDrag")
                .arg("Success", true)
                .run()?;
        }
    }
    if racing.get("RaceStarted") == Some(true) {
        return Err("The game did not end the race".into());
    }
    log!("race won: {kind:?}");
    Ok(())
}
