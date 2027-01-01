//! Status line.

use super::events::EventKind;
use super::{NOT_RESPONDING, Ui};
use crate::lang::t;
use crate::ue::Result;

impl Ui {
    pub fn status(&self, text: &str) {
        self.controls.bar.status.set_text(text);
    }

    /// Reports what a button has done, or why that did not work.
    pub fn show_answer(&self, kind: EventKind, answer: Option<Result<()>>, done: &str) {
        match answer {
            None => self.status(t(NOT_RESPONDING)),
            Some(Ok(())) => self.report(kind, done),
            Some(Err(error)) => self.status(t(error.as_str())),
        }
    }
}
