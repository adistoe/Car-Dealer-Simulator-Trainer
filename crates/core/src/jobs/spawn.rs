//! The steps of creating a vehicle.

use std::time::Duration;

use super::LOADING;
use super::start::{model_name, place_name};
use crate::app::{run_on_main, run_on_main_within};
use crate::game::area_loading::{AreaState, prepare_area};
use crate::game::repair::Repair;
use crate::game::spawn::{finish_spawn, spawn};
use crate::game::types::Place;
use crate::lang::{t, tf};
use crate::ui::Ui;
use crate::ui::events::EventKind;

const NOT_RESPONDING: &str = "The game is not responding";

impl Ui {
    fn spawn_done(&self, text: &str) {
        self.run.update(|run| run.spawned = None);
        self.finish("Finished");
        self.report(EventKind::Other, text);
    }

    /// Loads the area, creates the vehicle and finishes it, one after another.
    pub(super) fn spawn_step(&self, model: usize, color: Option<usize>, place: Place) {
        let name = model_name(model);
        let failed = |error: &str| {
            self.spawn_done(&(tf("{0} was not created: ", &[&name]) + t(error)));
        };
        let (is_ready, spawned) = self.run.with(|run| (run.area_ready, run.spawned.clone()));
        if let Some(id) = spawned {
            self.spawn_finish_step(&id, &name, place);
            return;
        }
        if !is_ready {
            match run_on_main(move || prepare_area(place)) {
                None => failed(NOT_RESPONDING),
                Some(Err(error)) => failed(error.as_str()),
                Some(Ok(AreaState::Loading)) => {
                    self.status(t(LOADING));
                    self.step_in(250);
                }
                Some(Ok(AreaState::Ready)) => {
                    self.run.update(|run| run.area_ready = true);
                    self.set_progress(1);
                    self.status(&tf("Creating {0} …", &[&name]));
                    self.step_in(10);
                }
            }
            return;
        }
        match run_on_main_within(Duration::from_secs(60), move || spawn(model, color, place)) {
            None => failed(NOT_RESPONDING),
            Some(Err(error)) => failed(error.as_str()),
            Some(Ok(id)) => {
                self.run.update(|run| run.spawned = Some(id));
                self.set_progress(2);
                self.step_in(4000); // until the game has set up the paint
            }
        }
    }

    fn spawn_finish_step(&self, id: &str, name: &str, place: Place) {
        let error = match run_on_main(|| finish_spawn(id)) {
            None => {
                self.spawn_done(&tf(
                    "{0} was created, but the game is not responding right now.",
                    &[&name],
                ));
                return;
            }
            Some(Ok(Repair::Locked(lock))) => Some(t(lock.text()).to_owned()),
            Some(Ok(Repair::Finished(done))) => {
                done.error.map(|error| t(error.as_str()).to_owned())
            }
            Some(Err(error)) => Some(t(error.as_str()).to_owned()),
        };
        self.spawn_done(&match error {
            None => tf("{0} is ready: {1}.", &[&name, &place_name(place)]),
            Some(error) => tf("{0} was created, but not finished: ", &[&name]) + &error,
        });
    }
}
