//! Vehicles that the player has locked: nothing in the window changes or ticks them.

use std::collections::BTreeSet;

use crate::settings::Settings;

const SECTION: &str = "LockedVehicles";

#[derive(Clone, Debug, Default)]
pub struct PlayerLocks(BTreeSet<String>);

impl PlayerLocks {
    pub fn load(settings: &Settings) -> Self {
        Self(settings.keys(SECTION).into_iter().collect())
    }

    pub fn ids(&self) -> &BTreeSet<String> {
        &self.0
    }

    pub fn contains(&self, id: &str) -> bool {
        self.0.contains(id)
    }

    pub fn set(&mut self, settings: &Settings, id: &str, on: bool) {
        if on {
            self.0.insert(id.to_owned());
        } else {
            self.0.remove(id);
        }
        settings.set_value(SECTION, id, on.then_some("1"));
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
        locks.set(&settings, "A1", true);
        locks.set(&settings, "B2", true);
        locks.set(&settings, "A1", false);
        let locks = PlayerLocks::load(&settings);
        assert!(locks.ids().iter().eq(["B2"]));
    }
}
