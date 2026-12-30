//! Vehicles that wait for a free sales space.

use std::collections::{BTreeMap, BTreeSet};
use std::time::{Duration, Instant};

use crate::game::sale_ads::{PriceRange, SaleOptions};
use crate::game::types::{Car, Lock};
use crate::settings::Settings;

const SECTION: &str = "SaleQueue";
const PAUSED: &str = "SaleQueuePaused";
const MOST_MINUTES: u32 = 10;

/// A waiting vehicle with the options of its future ad.
#[derive(Clone, Debug, Default)]
pub struct Waiting {
    pub id: String,
    pub options: SaleOptions,
    /// Sells the vehicle as soon as it has an ad
    pub sells: bool,
    /// The others go first until the player continues it
    pub paused: bool,
    tries: u32,
    /// Not before, after a failed attempt
    pub retry: Option<Instant>,
    /// Why the last attempt has failed
    pub why: String,
}

/// The waiting vehicles in their order. They are kept in the settings; those of another save are
/// ignored.
#[derive(Clone, Debug)]
pub struct SaleQueue {
    pub waiting: Vec<Waiting>,
    /// Positions in the queue, only for vehicles of this save
    pub places: BTreeMap<String, usize>,
    pub paused: bool,
    /// The area of the front parking is loaded
    pub front_loaded: bool,
}

impl SaleQueue {
    /// The position of a vehicle and the number of all, like 1/20.
    pub fn position(&self, id: &str) -> Option<String> {
        let place = self.places.get(id)?;
        Some(format!("{place}/{}", self.places.len()))
    }
}

impl Default for SaleQueue {
    fn default() -> Self {
        Self {
            waiting: Vec::new(),
            places: BTreeMap::new(),
            paused: false,
            front_loaded: true,
        }
    }
}

/// Reads an entry such as "1,4,12500,1,0,1,0,1": position, price range and price, then fixed,
/// leasing, online, warranty, a 1 that older versions need, paused and to be sold at once. The last two
/// can be missing.
fn parse(id: &str, entry: &str) -> Option<(i32, Waiting)> {
    let numbers: Vec<i32> = entry
        .split(',')
        .map_while(|n| n.trim().parse().ok())
        .collect();
    let [at, range, own, fixed, leasing, online, warranty, _, ..] = numbers[..] else {
        return None;
    };
    let range = *PriceRange::ALL.get(usize::try_from(range).ok()?)?;
    if range == PriceRange::Keep {
        return None;
    }
    let is_on = |index: usize| numbers.get(index).is_some_and(|&flag| flag != 0);
    let options = SaleOptions {
        range,
        own: own.into(),
        fixed: fixed != 0,
        leasing: leasing != 0,
        online: online != 0,
        warranty: warranty != 0,
    };
    let waiting = Waiting {
        id: id.to_owned(),
        options,
        sells: is_on(9),
        paused: is_on(8),
        ..Default::default()
    };
    Some((at, waiting))
}

impl SaleQueue {
    pub fn load(settings: &Settings) -> Self {
        let entry = |id: String| parse(&id, &settings.value(SECTION, &id));
        let mut entries: Vec<_> = settings
            .keys(SECTION)
            .into_iter()
            .filter_map(entry)
            .collect();
        entries.sort_by_key(|(at, _)| *at);
        Self {
            waiting: entries.into_iter().map(|(_, waiting)| waiting).collect(),
            paused: settings.flag(PAUSED, false),
            ..Default::default()
        }
    }

    pub fn save(&self, settings: &Settings) {
        settings.clear_section(SECTION);
        for (index, waiting) in self.waiting.iter().enumerate() {
            let options = &waiting.options;
            let range = PriceRange::ALL
                .iter()
                .position(|&range| range == options.range);
            let flags = [
                options.fixed,
                options.leasing,
                options.online,
                options.warranty,
                true,
                waiting.paused,
                waiting.sells,
            ];
            let flags = flags.map(|on| if on { "1" } else { "0" }).join(",");
            let entry = format!(
                "{},{},{},{flags}",
                index + 1,
                range.unwrap_or(0),
                options.own as i32
            );
            settings.set_value(SECTION, &waiting.id, Some(&entry));
        }
    }

    pub fn find(&self, id: &str) -> Option<&Waiting> {
        self.waiting.iter().find(|waiting| waiting.id == id)
    }

    pub fn find_mut(&mut self, id: &str) -> Option<&mut Waiting> {
        self.waiting.iter_mut().find(|waiting| waiting.id == id)
    }

    /// Finds the positions and marks the waiting vehicles.
    pub fn mark(&mut self, cars: &mut [Car]) {
        let here: BTreeSet<&str> = cars.iter().map(|car| car.id.as_str()).collect();
        let waiting = self
            .waiting
            .iter()
            .filter(|waiting| here.contains(waiting.id.as_str()));
        self.places = waiting
            .zip(1..)
            .map(|(waiting, at)| (waiting.id.clone(), at))
            .collect();
        for car in cars {
            let is_waiting = self.places.contains_key(&car.id);
            for lock in [&mut car.lock, &mut car.base_lock] {
                *lock = match (is_waiting, *lock) {
                    (true, Lock::Free) => Lock::Waiting,
                    (false, Lock::Waiting) => Lock::Free,
                    (_, lock) => lock,
                };
            }
        }
    }

    pub fn set_paused(&mut self, settings: &Settings, on: bool) {
        self.paused = on;
        settings.set_flag(PAUSED, on);
        if !on {
            self.waiting
                .iter_mut()
                .for_each(|waiting| waiting.retry = None);
        }
    }

    /// Adds a vehicle or changes the options of its ad. Those to be sold at once go before the
    /// others. A new queue starts running.
    pub fn add(&mut self, settings: &Settings, id: &str, options: SaleOptions, sells: bool) {
        if self.places.is_empty() && self.paused {
            self.set_paused(settings, false);
        }
        let mut added = Waiting {
            id: id.to_owned(),
            ..Default::default()
        };
        let mut at = self.waiting.len();
        if let Some(old) = self.waiting.iter().position(|waiting| waiting.id == id) {
            added = self.waiting.remove(old);
            at = old;
        }
        if sells && !added.sells {
            let first = self.waiting.iter().position(|waiting| !waiting.sells);
            at = first.map_or(at, |first| first.min(at));
            added.retry = None;
        }
        added.options = options;
        added.sells = sells;
        self.waiting.insert(at, added);
    }

    /// Returns whether the vehicle was in the queue.
    pub fn remove(&mut self, id: &str) -> bool {
        let before = self.waiting.len();
        self.waiting.retain(|waiting| waiting.id != id);
        self.waiting.len() != before
    }

    /// Lets the others go first for a while.
    pub fn postpone(&mut self, id: &str, why: &str) {
        if let Some(waiting) = self.find_mut(id) {
            waiting.tries += 1;
            why.clone_into(&mut waiting.why);
            let minutes = waiting.tries.min(MOST_MINUTES);
            waiting.retry = Some(Instant::now() + Duration::from_secs(60) * minutes);
        }
    }

    /// Pauses or continues single vehicles.
    pub fn pause(&mut self, ids: &[String], on: bool) {
        for waiting in &mut self.waiting {
            if ids.contains(&waiting.id) {
                waiting.paused = on;
                waiting.retry = None;
            }
        }
    }

    /// Puts vehicles at the front.
    pub fn put_first(&mut self, ids: &[String]) {
        let is_chosen = |waiting: &Waiting| ids.contains(&waiting.id);
        for waiting in self.waiting.iter_mut().filter(|waiting| is_chosen(waiting)) {
            waiting.retry = None;
        }
        self.waiting.sort_by_key(|waiting| !is_chosen(waiting));
    }

    /// Puts vehicles at the end.
    pub fn put_last(&mut self, ids: &[String]) {
        self.waiting
            .sort_by_key(|waiting| ids.contains(&waiting.id));
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::settings::testing::TempSettings;

    fn car(id: &str, lock: Lock) -> Car {
        Car {
            id: id.to_owned(),
            lock,
            ..Default::default()
        }
    }

    fn queue(settings: &Settings, ids: &[&str]) -> SaleQueue {
        let mut queue = SaleQueue::default();
        for id in ids {
            queue.add(settings, id, SaleOptions::default(), false);
        }
        queue
    }

    fn ids(queue: &SaleQueue) -> Vec<&str> {
        queue
            .waiting
            .iter()
            .map(|waiting| waiting.id.as_str())
            .collect()
    }

    #[test]
    fn survives_a_restart() {
        let settings = TempSettings::new();
        let options = SaleOptions {
            range: PriceRange::Own,
            own: 12500.0,
            fixed: true,
            leasing: false,
            online: true,
            warranty: false,
        };
        let mut queue = SaleQueue::default();
        queue.add(&settings, "B2", options, true);
        queue.add(&settings, "A1", SaleOptions::default(), false);
        queue.save(&settings);
        let queue = SaleQueue::load(&settings);
        assert_eq!(ids(&queue), ["B2", "A1"]); // order of adding, not of the names
        assert_eq!(queue.waiting[0].options, options);
        assert!(queue.waiting[0].sells);
        assert!(!queue.waiting[1].sells);
        assert!(!queue.waiting[1].paused);
    }

    #[test]
    fn ignores_damaged_entries() {
        let settings = TempSettings::new();
        settings.set_value(SECTION, "SHORT", Some("1,0,0"));
        settings.set_value(SECTION, "RANGE", Some("1,99,0,0,0,0,0,0"));
        settings.set_value(SECTION, "GOOD", Some("2,0,0,0,0,0,0,1"));
        assert_eq!(ids(&SaleQueue::load(&settings)), ["GOOD"]);
    }

    #[test]
    fn reads_entries_of_older_versions() {
        let read = |entry| parse("A1", entry).map(|(_, waiting)| (waiting.paused, waiting.sells));
        assert_eq!(read("1,1,0,0,0,0,0,0"), Some((false, false)));
        assert_eq!(read("1,1,0,0,0,0,0,1,1"), Some((true, false)));
        assert_eq!(read("1,1,0,0,0,0,0,1,0,1"), Some((false, true)));
    }

    #[test]
    fn adding_twice_updates() {
        let settings = TempSettings::new();
        let mut queue = queue(&settings, &["A1"]);
        queue.add(
            &settings,
            "A1",
            SaleOptions {
                own: 900.0,
                ..Default::default()
            },
            true,
        );
        assert_eq!(ids(&queue), ["A1"]);
        assert_eq!(queue.waiting[0].options.own, 900.0);
        assert!(queue.waiting[0].sells);
    }

    #[test]
    fn selling_goes_before_the_others() {
        let settings = TempSettings::new();
        let mut queue = queue(&settings, &["A", "B", "C"]);
        let mut add = |id, sells| {
            queue.add(&settings, id, SaleOptions::default(), sells);
            ids(&queue).concat()
        };
        assert_eq!(add("D", true), "DABC");
        assert_eq!(add("E", true), "DEABC");
        assert_eq!(add("C", true), "DECAB");
        assert_eq!(add("C", true), "DECAB");
        assert_eq!(add("A", false), "DECAB");
    }

    #[test]
    fn removing() {
        let settings = TempSettings::new();
        let mut queue = queue(&settings, &["A1", "B2"]);
        queue.save(&settings);
        assert!(queue.remove("A1"));
        assert!(!queue.remove("UNKNOWN"));
        queue.save(&settings);
        assert_eq!(ids(&SaleQueue::load(&settings)), ["B2"]);
    }

    #[test]
    fn marks_vehicles() {
        let settings = TempSettings::new();
        let mut queue = queue(&settings, &["OTHER SAVE", "A1", "SOLD"]);
        let mut cars = [
            car("A1", Lock::Free),
            car("SOLD", Lock::ForSale),
            car("MINE", Lock::ByUser),
            car("LEFT", Lock::Waiting),
        ];
        queue.mark(&mut cars);
        let locks = cars.map(|car| car.lock);
        assert_eq!(
            locks,
            [Lock::Waiting, Lock::ForSale, Lock::ByUser, Lock::Free]
        );
        // Vehicles of another save do not count.
        assert_eq!(queue.places.len(), 2);
        assert_eq!(queue.places["A1"], 1);
        assert_eq!(queue.position("A1").as_deref(), Some("1/2"));
        assert_eq!(queue.position("unknown"), None);
    }

    #[test]
    fn marks_locked_vehicles_below_the_lock() {
        let settings = TempSettings::new();
        let mut queue = queue(&settings, &["A1"]);
        let mut cars = [Car {
            base_lock: Lock::Free,
            ..car("A1", Lock::ByUser)
        }];
        queue.mark(&mut cars);
        assert_eq!(cars[0].lock, Lock::ByUser);
        assert_eq!(cars[0].base_lock, Lock::Waiting);
    }

    #[test]
    fn new_queue_resumes() {
        let settings = TempSettings::new();
        let mut queue = SaleQueue::default();
        queue.set_paused(&settings, true);
        assert!(settings.flag(PAUSED, false));
        queue.add(&settings, "A1", SaleOptions::default(), true);
        assert!(!queue.paused);
        assert!(!settings.flag(PAUSED, true));
    }

    #[test]
    fn pausing_single_vehicles() {
        let settings = TempSettings::new();
        let mut queue = queue(&settings, &["A", "B"]);
        queue.pause(&["B".to_owned()], true);
        queue.save(&settings);
        let mut queue = SaleQueue::load(&settings);
        assert!(!queue.waiting[0].paused);
        assert!(queue.waiting[1].paused);
        queue.pause(&["B".to_owned()], false);
        queue.save(&settings);
        assert!(!SaleQueue::load(&settings).waiting[1].paused);
    }

    #[test]
    fn postponing() {
        let settings = TempSettings::new();
        let mut queue = queue(&settings, &["A1"]);
        let left = |queue: &SaleQueue| (queue.waiting[0].retry.unwrap() - Instant::now()).as_secs();
        queue.postpone("A1", "no space");
        assert!((50..=60).contains(&left(&queue)));
        for _ in 0..20 {
            queue.postpone("A1", "no space");
        }
        assert!((590..=600).contains(&left(&queue)));
        assert_eq!(queue.waiting[0].why, "no space");
        queue.set_paused(&settings, false);
        assert!(queue.waiting[0].retry.is_none());
    }

    #[test]
    fn putting_first_keeps_the_order() {
        let settings = TempSettings::new();
        let mut queue = queue(&settings, &["A", "B", "C", "D"]);
        queue.put_first(&["D".to_owned(), "B".to_owned()]);
        assert_eq!(ids(&queue), ["B", "D", "A", "C"]);
    }

    #[test]
    fn putting_last_keeps_the_order() {
        let settings = TempSettings::new();
        let mut queue = queue(&settings, &["A", "B", "C", "D"]);
        queue.put_last(&["C".to_owned(), "A".to_owned()]);
        assert_eq!(ids(&queue), ["B", "D", "A", "C"]);
    }
}
