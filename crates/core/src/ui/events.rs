//! The list of events with its search and filter.

use std::collections::VecDeque;

use windows_sys::Win32::System::SystemInformation::GetLocalTime;

use super::Ui;
use crate::lang::t;

const MOST_EVENTS: usize = 100;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum EventKind {
    Sale,
    Ad,
    Customer,
    Purchase,
    Contract,
    Repair,
    Paint,
    Tuning,
    Teleport,
    Other,
}

/// The entries of the filter; the first one shows everything.
const FILTERS: [(Option<EventKind>, &str); 11] = [
    (None, "All events"),
    (Some(EventKind::Sale), "Sales"),
    (Some(EventKind::Ad), "Sales ads"),
    (Some(EventKind::Customer), "Customers"),
    (Some(EventKind::Purchase), "Purchases"),
    (Some(EventKind::Contract), "Contracts"),
    (Some(EventKind::Repair), "Repairs and photos"),
    (Some(EventKind::Paint), "Painting"),
    (Some(EventKind::Tuning), "Tuning"),
    (Some(EventKind::Teleport), "Teleports"),
    (Some(EventKind::Other), "Other"),
];

#[derive(Clone, Debug)]
pub struct Event {
    kind: EventKind,
    time: String,
    text: String,
}

impl Event {
    /// Every word of the search, which is in lowercase, has to occur in the text.
    fn matches(&self, kind: Option<EventKind>, search: &str) -> bool {
        let text = self.text.to_lowercase();
        kind.is_none_or(|kind| kind == self.kind)
            && search.split_whitespace().all(|word| text.contains(word))
    }
}

impl Ui {
    /// A status that is also kept in the list of events.
    pub fn report(&self, kind: EventKind, text: &str) {
        self.status(text);
        if self
            .events
            .with(|events| events.front().is_some_and(|last| last.text == text))
        {
            return;
        }
        let mut time = Default::default();
        // SAFETY: Fills the given structure.
        unsafe { GetLocalTime(&mut time) };
        let event = Event {
            kind,
            time: format!("{:02}:{:02}", time.wHour, time.wMinute),
            text: text.to_owned(),
        };
        let (filter, search) = self.event_filter();
        // A new row at the top keeps the scroll position.
        if event.matches(filter, &search) {
            self.controls.activity.log.insert_row(0);
        }
        self.events.update(|events: &mut VecDeque<Event>| {
            events.push_front(event);
            events.truncate(MOST_EVENTS);
        });
        self.fill_events();
    }

    /// The chosen kind and the search in lowercase.
    fn event_filter(&self) -> (Option<EventKind>, String) {
        let activity = &self.controls.activity;
        let kind = FILTERS[activity.filter.selected().unwrap_or(0)].0;
        (kind, activity.search.text().to_lowercase())
    }

    /// Shows the events that match the search and the filter.
    pub fn fill_events(&self) {
        let (kind, search) = self.event_filter();
        let events = self.events.get();
        let found: Vec<&Event> = events
            .iter()
            .filter(|event| event.matches(kind, &search))
            .collect();
        let log = self.controls.activity.log;
        log.resize(found.len());
        for (row, event) in found.into_iter().enumerate() {
            log.set_cell(row, 0, &event.time);
            log.set_cell(row, 1, &event.text);
        }
    }

    /// The names of the filters.
    pub fn fill_event_filters(&self) {
        let filter = self.controls.activity.filter;
        let selected = filter.selected().unwrap_or(0);
        filter.fill(FILTERS.map(|(_, name)| t(name)), selected);
    }

    /// Shows all events again, without the search and the filter.
    pub fn show_all_events(&self) {
        let activity = &self.controls.activity;
        activity.filter.select(0);
        activity.search.set_text("");
        self.fill_events();
        activity.search.focus();
    }

    pub fn clear_events(&self) {
        self.events.update(VecDeque::clear);
        self.fill_events();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn searching_events() {
        let event = Event {
            kind: EventKind::Sale,
            time: "12:00".to_owned(),
            text: "Sold online: NGD Pulse for 2'000 $.".to_owned(),
        };
        assert!(event.matches(None, ""));
        assert!(event.matches(Some(EventKind::Sale), "pulse sold"));
        assert!(!event.matches(Some(EventKind::Teleport), ""));
        assert!(!event.matches(None, "pulse site"));
    }
}
