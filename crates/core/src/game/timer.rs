//! Limits how often something happens.

use std::time::{Duration, Instant};

use crate::sync::Shared;

/// Says when the next check is due.
pub struct Throttle(Shared<Option<Instant>>);

impl Throttle {
    pub const fn new() -> Self {
        Self(Shared::new(None))
    }

    pub fn is_ready(&self) -> bool {
        self.0.get().is_none_or(|next| Instant::now() >= next)
    }

    pub fn pause(&self, time: Duration) {
        self.0.set(Some(Instant::now() + time));
    }

    /// If a check is due, plans the next one.
    pub fn start(&self, interval: Duration) -> bool {
        let is_ready = self.is_ready();
        if is_ready {
            self.pause(interval);
        }
        is_ready
    }
}
