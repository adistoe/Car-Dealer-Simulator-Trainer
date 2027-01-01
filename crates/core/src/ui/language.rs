//! Shows all texts in the chosen language.

use std::collections::BTreeMap;
use std::time::Duration;

use windows_sys::Win32::Graphics::Gdi::{RDW_FRAME, RDW_UPDATENOW};

use super::table_info::legend;
use super::{TITLE, Ui};
use crate::app::{VERSION, run_on_main_within};
use crate::game::spawn::MODELS;
use crate::game::trophies::TrophyKind;
use crate::game::tuning::PartKind;
use crate::game::tuning_orders::OrderMode;
use crate::game::vehicles::{COLOR_CHOICES, COLORS, FIRST_SPECIAL_COLOR};
use crate::game::world::game_language;
use crate::jobs::start::model_name;
use crate::lang::{self, LANGUAGES, t, tf};
use crate::win::Combo;

const PARTS: [&str; 4] = [
    "Keep existing parts",
    "Stock parts",
    "Sport parts",
    "Race parts",
];
const PRICES: [&str; 6] = [
    "Blue range (great interest)",
    "Green range (good interest)",
    "Yellow range (moderate interest)",
    "Red range (little interest)",
    "Own price",
    "Keep the price (when changing an ad)",
];
const SHOW_ORDERS: [&str; 6] = [
    "Highest value",
    "Lowest value",
    "Highest price in the ad",
    "Best condition",
    "Newest model year",
    "Lowest mileage",
];
const HAGGLING: [&str; 4] = [
    "Get the best price",
    "Accept the first offer",
    "I negotiate myself",
    "Enforce the ad price",
];

/// In the order of `OrderMode::ALL`
const TUNING_ORDERS: [&str; OrderMode::ALL.len()] = [
    "Leave them to me",
    "Turn all down",
    "Accept all",
    "Accept, tune and hand back",
];

impl Ui {
    fn language_code(&self, selected: usize) -> String {
        if let Some(language) = selected
            .checked_sub(1)
            .and_then(|index| LANGUAGES.get(index))
        {
            return language.code.to_owned();
        }
        let timeout = Duration::from_millis(if self.is_ready() { 5000 } else { 500 });
        match run_on_main_within(timeout, game_language).flatten() {
            Some(code) => {
                self.settings.set("GameLanguage", &code);
                code
            }
            None => self.settings.text("GameLanguage"), // the last known one
        }
    }

    /// Fills a list with translated entries.
    fn translate_list(&self, combo: Combo, entries: &[&'static str], key: &str, default: usize) {
        let entries: Vec<&str> = entries.iter().map(|entry| t(entry)).collect();
        self.refill(combo, &entries, key, default);
    }

    fn translate_lists(&self) {
        let controls = &self.controls;
        let colors: Vec<&str> = COLORS[..COLOR_CHOICES]
            .iter()
            .map(|color| color.name)
            .collect();
        let colors_after = |first| -> Vec<&str> {
            std::iter::once(first)
                .chain(colors.iter().copied())
                .collect()
        };
        self.translate_list(controls.edit.parts, &PARTS, "Parts", 0);
        // Up to version 2.2.0 the list had no "Random".
        let color = self.settings.index("Color", 0, COLOR_CHOICES) + 1;
        self.translate_list(
            controls.edit.color,
            &colors_after("Random"),
            "PaintColor",
            color,
        );
        self.translate_list(
            controls.spawn.color,
            &colors_after("Random"),
            "SpawnPaint",
            0,
        );
        self.translate_list(controls.ads.range, &PRICES, "SaleRange", 1);
        self.translate_list(controls.show.order, &SHOW_ORDERS, "ShowroomOrder", 0);
        self.translate_list(
            controls.show.color,
            &colors_after("Any"),
            "ShowroomColor",
            0,
        );
        self.translate_list(controls.trade.haggling, &HAGGLING, "SellHaggling", 0);
        let kinds: Vec<&str> = std::iter::once("Random parts of every kind")
            .chain(PartKind::ALL.map(PartKind::text))
            .collect();
        self.translate_list(controls.tuning.kind, &kinds, "TuningKind", 0);
        self.fill_tuning_parts();
        let tuning_colors: Vec<&str> = ["Keep the color", "Random color"]
            .into_iter()
            .chain(colors[..FIRST_SPECIAL_COLOR].iter().copied())
            .collect();
        self.translate_list(controls.tuning.color, &tuning_colors, "TuningColor", 0);
        self.translate_list(controls.tuning.orders, &TUNING_ORDERS, "TuningOrders", 0);
        let models: Vec<String> = std::iter::once(t("All missing").to_owned())
            .chain((0..MODELS.len()).map(model_name))
            .collect();
        // Up to version 3.0.0 the list had no "All missing".
        let model = self.settings.index("TrophyModel", 0, MODELS.len()) + 1;
        self.refill(controls.trophy.model, &models, "TrophyChoice", model);
        self.translate_list(controls.trophy.color, &colors, "TrophyColor", 0);
        let trophies = TrophyKind::ALL.map(TrophyKind::text);
        self.translate_list(controls.trophy.kind, &trophies, "TrophyKind", 0);
        let ranges = ["1.5", "2", "3", "5", "10"].map(|range| tf("Range × {0}", &[&range]));
        let mut talk = vec![t("As in game").to_owned()];
        talk.extend(ranges);
        talk.push(t("Every price is accepted").to_owned());
        self.refill(controls.trade.talk, &talk, "Negotiation", 0);
        self.fill_filters();
        self.fill_event_filters();
        self.fill_show_models();
        self.fill_models(controls.spawn.model.selected_data());
    }

    pub fn apply_language(&self) {
        let controls = &self.controls;
        let language = controls.title.language;
        let selected = language.selected().unwrap_or(0);
        lang::select(&self.language_code(selected));
        self.main.set_text(&format!("{TITLE} ({VERSION})"));
        for (control, text) in &controls.groups.translated {
            // Texts of rows need no colon.
            control.set_text(t(text).trim_end_matches(':'));
        }
        controls.list.legend.set_text(&legend());
        self.show_headers();
        controls.list.table.redraw_all(RDW_FRAME | RDW_UPDATENOW);
        self.translate_lists();
        for search in [
            controls.list.search,
            controls.items.search,
            controls.activity.search,
        ] {
            search.set_hint(t("Search …"));
        }
        self.show_item_headers();
        self.fill_items();
        self.fill_new_kinds();
        let names = LANGUAGES.iter().map(|language| language.name);
        language.fill(std::iter::once(t("As in game")).chain(names), selected);
        self.show_sell_hint();
        self.show_model_counts();
        self.show_balance();
        self.show_shop();
        self.show_reload(self.reload_after.get());
        self.results.update(BTreeMap::clear);
        self.arrange();
        self.redraw_heads();
    }
}
