//! Vehicles that the player has locked.
//!
//! `Lock::ByUser` keeps a vehicle out of everything that is meant for several ones. With
//! `Lock::Hard`, nothing changes it at all.

use std::collections::BTreeMap;

use crate::game::types::Lock;
use crate::settings::Settings;

const SECTION: &str = "LockedVehicles";
const HARD: &str = "2";

#[derive(Clone, Debug, Default)]
pub struct PlayerLocks(BTreeMap<String, Lock>);

impl PlayerLocks {
    pub fn load(settings: &Settings) -> Self {
        let lock = |id: String| {
            let is_hard = settings.value(SECTION, &id) == HARD;
            (id, if is_hard { Lock::Hard } else { Lock::ByUser })
        };
        Self(settings.keys(SECTION).into_iter().map(lock).collect())
    }

    pub fn ids(&self) -> impl ExactSizeIterator<Item = &String> {
        self.0.keys()
    }

    pub fn hard_ids(&self) -> impl Iterator<Item = &String> {
        let hard = self.0.iter().filter(|(_, lock)| **lock == Lock::Hard);
        hard.map(|(id, _)| id)
    }

    /// `Lock::ByUser`, `Lock::Hard` or nothing.
    pub fn get(&self, id: &str) -> Option<Lock> {
        self.0.get(id).copied()
    }

    pub fn set(&mut self, settings: &Settings, id: &str, lock: Option<Lock>) {
        if let Some(lock) = lock {
            self.0.insert(id.to_owned(), lock);
        } else {
            self.0.remove(id);
        }
        let value = lock.map(|lock| if lock == Lock::Hard { HARD } else { "1" });
        settings.set_value(SECTION, id, value);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::settings::testing::TempSettings;

    #[test]
    fn survive_a_restart() {
        let settings = TempSettings::new();
        let mut locks = PlayerLocks::default();
        locks.set(&settings, "A1", Some(Lock::ByUser));
        locks.set(&settings, "B2", Some(Lock::ByUser));
        locks.set(&settings, "C3", Some(Lock::Hard));
        locks.set(&settings, "A1", None);
        let locks = PlayerLocks::load(&settings);
        assert!(locks.ids().eq(["B2", "C3"]));
        assert!(locks.hard_ids().eq(["C3"]));
        assert_eq!(locks.get("B2"), Some(Lock::ByUser));
        assert_eq!(locks.get("A1"), None);
    }
}
