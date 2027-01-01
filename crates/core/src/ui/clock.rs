//! The section for the clock of the game.

use super::Ui;
use super::events::EventKind;
use crate::app::run_on_main;
use crate::game::day::{FROZEN, Jump, jump};
use crate::lang::t;

impl Ui {
    /// How many times as long a day takes.
    pub fn day_length(&self, times: i32) -> f64 {
        if self.controls.extras.freeze.is_checked() {
            FROZEN
        } else {
            f64::from(times)
        }
    }

    pub fn change_time(&self, to: Jump) {
        let done = match to {
            Jump::Back => "The clock was put back by one hour.",
            Jump::Forward => "The clock was put forward by one hour.",
            Jump::Opening => "Skipped to the opening time.",
        };
        self.show_answer(EventKind::Other, run_on_main(move || jump(to)), t(done));
    }
}
