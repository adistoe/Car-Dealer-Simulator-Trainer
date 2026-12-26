//! Reads all own vehicles at once.

use super::types::{Snapshot, World};
use super::vehicles::Reader;
use crate::ue::Result;

pub fn take_snapshot() -> Snapshot {
    Reader::default().step(None).unwrap_or_default()
}

/// Checks whether a save is loaded; the error says why not.
pub fn check_save() -> Result<()> {
    World::find().map(|_| ())
}
