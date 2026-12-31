//! Status line and list of events.

use std::collections::VecDeque;

use windows_sys::Win32::System::SystemInformation::GetLocalTime;

use super::{NOT_RESPONDING, Ui};
use crate::lang::t;
use crate::ue::Result;

const MOST_EVENTS: usize = 100;

impl Ui {
    pub fn status(&self, text: &str) {
        self.controls.bar.status.set_text(text);
    }

    /// A status that is also kept in the list of events.
    pub fn report(&self, text: &str) {
        self.status(text);
        if self
            .events
            .with(|events| events.front().is_some_and(|last| last == text))
        {
            return;
        }
        self.events.update(|events: &mut VecDeque<String>| {
            events.push_front(text.to_owned());
            events.truncate(MOST_EVENTS);
        });
        let mut time = Default::default();
        // SAFETY: Fills the given structure.
        unsafe { GetLocalTime(&mut time) };
        let log = self.controls.activity.log;
        log.insert_row(0);
        log.set_cell(0, 0, &format!("{:02}:{:02}", time.wHour, time.wMinute));
        log.set_cell(0, 1, text);
        log.resize(self.events.with(VecDeque::len));
    }

    /// Reports what a button has done, or why that did not work.
    pub fn show_answer(&self, answer: Option<Result<()>>, done: &str) {
        match answer {
            None => self.status(t(NOT_RESPONDING)),
            Some(Ok(())) => self.report(done),
            Some(Err(error)) => self.status(t(error.as_str())),
        }
    }

    pub fn clear_events(&self) {
        self.events.update(VecDeque::clear);
        self.controls.activity.log.resize(0);
    }
}
