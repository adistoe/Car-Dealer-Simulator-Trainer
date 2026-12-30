//! Garage vehicles that are finished once they are outside.

use std::collections::BTreeMap;
use std::time::Instant;

use crate::game::types::Options;
use crate::game::wear::Wear;
use crate::settings::Settings;

const SECTION: &str = "FinishAfterGarage";
const WASH: i32 = 1;
const BODY: i32 = 2;
const REPAIR: i32 = 4;

#[derive(Clone, Copy, Debug, Default)]
pub struct Pending {
    flags: i32,
    /// Since when the vehicle is outside
    pub seen: Option<Instant>,
}

impl Pending {
    /// What is left to do.
    pub fn options(self) -> Options {
        Options {
            wash: self.flags & WASH != 0,
            body: self.flags & BODY != 0,
            repair: self.flags & REPAIR != 0,
            plates: false,
            fuel: false,
            ..Options::default()
        }
    }
}

#[derive(Clone, Debug, Default)]
pub struct PendingRepairs(pub BTreeMap<String, Pending>);

impl PendingRepairs {
    pub fn load(settings: &Settings) -> Self {
        let flags = |id: &String| settings.value(SECTION, id).parse().unwrap_or(0);
        let entries = settings
            .keys(SECTION)
            .into_iter()
            .map(|id| (flags(&id), id));
        Self(
            entries
                .filter(|&(flags, _)| flags != 0)
                .map(|(flags, id)| (id, Pending { flags, seen: None }))
                .collect(),
        )
    }

    /// Remembers a vehicle after a repair in the garage.
    pub fn add(&mut self, settings: &Settings, id: &str, options: &Options) {
        let flag = |on: bool, flag: i32| if on { flag } else { 0 };
        let flags =
            flag(options.wash, WASH) | flag(options.body, BODY) | flag(options.repair, REPAIR);
        if flags == 0 {
            self.remove(settings, id);
            return;
        }
        self.0.insert(id.to_owned(), Pending { flags, seen: None });
        settings.set_value(SECTION, id, Some(&flags.to_string()));
    }

    /// The player has just undone this on purpose.
    pub fn undo(&mut self, settings: &Settings, id: &str, wear: Wear) {
        let undone = match wear {
            Wear::Dirt => WASH,
            Wear::Rust => BODY,
            Wear::Wreck => WASH | BODY,
            Wear::Parts => REPAIR,
            Wear::Plates | Wear::Fuel => 0,
        };
        let Some(pending) = self.0.get_mut(id) else {
            return;
        };
        pending.flags &= !undone;
        let flags = pending.flags;
        if flags == 0 {
            self.remove(settings, id);
        } else {
            settings.set_value(SECTION, id, Some(&flags.to_string()));
        }
    }

    pub fn remove(&mut self, settings: &Settings, id: &str) {
        self.0.remove(id);
        settings.set_value(SECTION, id, None);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::settings::testing::TempSettings;

    #[test]
    fn survive_a_restart() {
        let settings = TempSettings::new();
        let wash = Options {
            body: false,
            repair: false,
            ..Options::default()
        };
        let nothing = Options {
            wash: false,
            ..wash
        };
        let mut pending = PendingRepairs::default();
        pending.add(&settings, "A1", &Options { body: true, ..wash });
        pending.add(&settings, "B2", &wash);
        pending.add(&settings, "B2", &nothing);
        pending.add(&settings, "C3", &wash);
        pending.remove(&settings, "C3");
        let pending = PendingRepairs::load(&settings);
        assert!(pending.0.keys().eq(["A1"]));
        let options = pending.0["A1"].options();
        assert!(options.wash && options.body && !options.repair && !options.plates);
    }

    #[test]
    fn undone_repairs_do_not_come_back() {
        let settings = TempSettings::new();
        let mut pending = PendingRepairs::default();
        pending.add(&settings, "A1", &Options::default());
        pending.undo(&settings, "A1", Wear::Dirt);
        pending.undo(&settings, "A1", Wear::Fuel);
        pending.undo(&settings, "B2", Wear::Dirt);
        let options = PendingRepairs::load(&settings).0["A1"].options();
        assert!(!options.wash && options.body && options.repair);
        pending.undo(&settings, "A1", Wear::Rust);
        pending.undo(&settings, "A1", Wear::Parts);
        assert!(PendingRepairs::load(&settings).0.is_empty());
    }
}
