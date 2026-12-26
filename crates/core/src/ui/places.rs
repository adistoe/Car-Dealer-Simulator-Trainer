//! The drop-down lists with the parking areas.

use super::Ui;
use super::state::State;
use crate::game::types::{Area, Place};
use crate::jobs::start::place_name;
use crate::lang::{t, tf};
use crate::win::Combo;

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
    fn fill_places(&self, list: &PlaceList, combo: Combo, key: &str, only_parking: bool) {
        if combo.is_open() {
            return;
        }
        let keep = list
            .try_selected(combo)
            .unwrap_or_else(|| Place(self.settings.int(key, 0)));
        let mut places = vec![Place::POSITION];
        let mut names = vec![place_name(Place::POSITION).to_owned()];
        for area in &self.table.snapshot.get().areas {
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
