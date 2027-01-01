//! The drop-down lists with the parking areas and the teleports of the player.

use std::time::{Duration, Instant};

use windows_sys::Win32::UI::Input::KeyboardAndMouse::VK_MBUTTON;

use super::Ui;
use super::events::EventKind;
use super::format::compare;
use super::state::State;
use crate::app::{game_window, run_on_main, run_on_main_within};
use crate::game::trips::{Goal, go_to, go_to_mouse, is_travelling, trip_tick};
use crate::game::types::{Area, Lock, Place};
use crate::jobs::start::place_name;
use crate::lang::{t, tf};
use crate::ue::Result;
use crate::win::window::{cursor, key_state};
use crate::win::{Combo, Window};

/// The areas in a drop-down list, in its order.
#[derive(Default)]
pub struct PlaceList {
    places: State<Vec<Place>>,
    shown: State<Vec<String>>,
}

impl PlaceList {
    /// The chosen area.
    pub fn selected(&self, combo: Combo) -> Place {
        self.try_selected(combo).unwrap_or(Place::POSITION)
    }

    /// The areas with their texts.
    pub fn entries(&self) -> Vec<(Place, String)> {
        self.places
            .get()
            .iter()
            .copied()
            .zip(self.shown.get().iter().cloned())
            .collect()
    }

    fn try_selected(&self, combo: Combo) -> Option<Place> {
        self.places
            .with(|places| places.get(combo.selected()?).copied())
    }
}

#[derive(Default)]
pub struct PlaceLists {
    pub teleport: PlaceList,
    pub spawn: PlaceList,
}

/// First next to the player, then the own places by name, then the transporter and the places for
/// it, and the one of the DLC last.
fn sort_places(areas: &mut [Area]) {
    let group = |place: Place| match place {
        Place::POSITION => 0,
        Place::TRANSPORTER => 2,
        Place::HAND_BACK => 4,
        _ if place.is_truck_zone() => 3,
        _ => 1,
    };
    areas.sort_by(|a, b| {
        let order = group(a.place).cmp(&group(b.place));
        order.then_with(|| compare(place_name(a.place), place_name(b.place)))
    });
}

fn space_text(area: &Area) -> String {
    if area.place.is_truck_zone() {
        t(if area.free > 0 { "free" } else { "occupied" }).to_owned()
    } else if area.total > 0 {
        tf("{0} of {1} free", &[&area.free, &area.total])
    } else if area.place == Place::TRANSPORTER {
        t("without trailer").to_owned()
    } else {
        t(if area.remote {
            "far away, is loaded first"
        } else {
            "too far away"
        })
        .to_owned()
    }
}

impl Ui {
    fn is_in_locked_vehicle(&self) -> bool {
        let is_sitting = self.current.with(|current| current.sitting);
        let is_locked = is_sitting && self.current_lock() == Some(Lock::Hard);
        if is_locked {
            self.status(t("Hard-locked by you, cannot be changed"));
        }
        is_locked
    }

    pub fn teleport_player(&self, goal: Goal) {
        if !self.is_in_locked_vehicle() {
            self.show_start(goal, run_on_main(move || go_to(goal)));
        }
    }

    /// Whether the middle mouse button was clicked and not used for dragging. Counts when it is
    /// released, so that the game notices that too.
    fn is_middle_clicked(&self) -> bool {
        const TOLERANCE: i32 = 8;
        let (is_down, was_pressed) = key_state(VK_MBUTTON);
        let at = cursor();
        match self.middle_down.get() {
            None if is_down => {
                self.middle_down.set(Some((at.x, at.y)));
                false
            }
            None => was_pressed,
            Some(_) if is_down => false,
            Some((x, y)) => {
                self.middle_down.set(None);
                (at.x - x).abs() <= TOLERANCE && (at.y - y).abs() <= TOLERANCE
            }
        }
    }

    /// Teleports the player after a middle click on the map of the game.
    pub fn watch_map(&self) {
        if !self.is_middle_clicked()
            || !self.controls.extras.map_click.is_checked()
            || !game_window().is_some_and(|window| Window(window).is_foreground())
            || self.is_in_locked_vehicle()
        {
            return;
        }
        if let Some((goal, answer)) = run_on_main(go_to_mouse).flatten() {
            self.show_start(goal, Some(answer));
        }
    }

    /// Goes on with a teleport that waits for its area.
    pub fn continue_trip(&self) {
        if self.trip_check.get().is_none_or(|at| Instant::now() < at) {
            return;
        }
        // No answer while the game is loading: just look again.
        match run_on_main_within(Duration::from_millis(500), || {
            (trip_tick(), is_travelling())
        }) {
            Some((Some((goal, result)), _)) => {
                self.trip_check.set(None);
                self.show_trip(goal, Some(result));
            }
            Some((None, false)) => self.trip_check.set(None),
            _ => self.check_trip_soon(),
        }
    }

    fn check_trip_soon(&self) {
        self.trip_check
            .set(Some(Instant::now() + Duration::from_millis(200)));
    }

    fn show_start(&self, goal: Goal, answer: Option<Result<bool>>) {
        match answer {
            Some(Ok(false)) => {
                self.check_trip_soon();
                self.status(t(match goal {
                    Goal::Barn => "Loading the area around the barn …",
                    Goal::Office => "Loading the area around the office …",
                    Goal::Map(_) => "Loading the area …",
                }));
            }
            answer => self.show_trip(goal, answer.map(|result| result.map(|_| ()))),
        }
    }

    /// The end of a teleport of the player.
    pub fn show_trip(&self, goal: Goal, answer: Option<Result<()>>) {
        let done = match goal {
            Goal::Barn => "You are at the barn find.",
            Goal::Office => "You are in the office.",
            Goal::Map(_) => "You are at the chosen point of the map.",
        };
        self.show_answer(EventKind::Teleport, answer, t(done));
    }

    fn fill_places(&self, list: &PlaceList, combo: Combo, key: &str, only_parking: bool) {
        if combo.is_open() {
            return;
        }
        let keep = list
            .try_selected(combo)
            .unwrap_or_else(|| Place(self.settings.int(key, 0)));
        let mut places = vec![Place::POSITION];
        let mut names = vec![place_name(Place::POSITION).to_owned()];
        let mut areas = self.table.snapshot.get().areas.clone();
        sort_places(&mut areas);
        for area in &areas {
            let is_parking = area.place <= Place::TUNING_AREA;
            if area.place != Place::SHOWROOM && (is_parking || !only_parking) {
                places.push(area.place);
                names.push(format!("{} – {}", place_name(area.place), space_text(area)));
            }
        }
        if combo.selected().is_some() && *list.shown.get() == names {
            return;
        }
        let selected = places.iter().position(|&place| place == keep).unwrap_or(0);
        combo.fill(&names, selected);
        list.places.set(places);
        list.shown.set(names);
    }

    pub fn show_places(&self) {
        self.show_spaces();
        let (edit, spawn) = (&self.controls.edit, &self.controls.spawn);
        self.fill_places(&self.places.teleport, edit.place, "TeleportTarget", false);
        self.fill_places(&self.places.spawn, spawn.place, "SpawnTarget", true);
    }

    /// Remembers the chosen area.
    pub fn store_place(&self, list: &PlaceList, combo: Combo, key: &str) {
        if let Some(place) = list.try_selected(combo) {
            self.settings.set(key, place.0);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn order_of_the_places() {
        let mut areas = [
            Place::HAND_BACK,
            Place::WHOLESALER,
            Place::TRANSPORTER,
            Place::WAREHOUSE,
            Place::OFFICE,
            Place::GARAGE,
            Place::SIDE,
            Place::FRONT,
            Place::TUNING_AREA,
        ]
        .map(|place| Area::new(place, 1, 1));
        sort_places(&mut areas);
        let places = areas.map(|area| area.place);
        let expected = [
            Place::FRONT,
            Place::SIDE,
            Place::TUNING_AREA,
            Place::GARAGE,
            Place::WAREHOUSE,
            Place::TRANSPORTER,
            Place::WHOLESALER,
            Place::OFFICE,
            Place::HAND_BACK,
        ];
        assert_eq!(places, expected);
    }
}
