//! The section for the "UP 2 YOU" DLC.

use super::Ui;
use super::format::number;
use super::sections::Section;
use super::trading::{FAME, TIMES};
use crate::game::tuning::{PartKind, Tuning, TuningColor};
use crate::game::tuning_orders::{OrderEvent, OrderMode, OrderReport};
use crate::game::vehicles::COLORS;
use crate::lang::{t, tf};

/// The name of a part, which is a number or a color in the game.
fn part_text(name: &str) -> String {
    match name {
        "Metalic" => t("Metallic").to_owned(),
        "MetalicW" => format!("{} W", t("Metallic")),
        "Matte" | "Pearl" => t(name).to_owned(),
        "MatteW" => format!("{} W", t("Matte")),
        "DarkYellow" => t("Dark yellow").to_owned(),
        _ => match name.strip_suffix("Pulse") {
            Some(color) => tf("{0}, pulsing", &[&t(color)]),
            None => t(name).to_owned(),
        },
    }
}

/// What is added, for questions and the activity.
pub fn tuning_text(tuning: Tuning, color: TuningColor) -> String {
    let parts = match tuning {
        Tuning::Everything => t("Random parts of every kind").to_owned(),
        Tuning::Part(kind, part) => {
            let part = part.and_then(|part| kind.variants().into_iter().nth(part));
            let part = part.map_or_else(|| t("Random").to_owned(), |part| part_text(&part));
            format!("{} ({part})", t(kind.text()))
        }
    };
    match color {
        TuningColor::Keep => parts,
        TuningColor::Random => format!("{parts}, {}", t("Random color")),
        TuningColor::Fixed(color) => {
            format!("{parts}, {}", tf("Color: {0}", &[&t(COLORS[color].name)]))
        }
    }
}

impl Ui {
    pub fn has_dlc(&self) -> bool {
        self.table.snapshot.with(|snapshot| snapshot.dlc)
    }

    /// Grays out the whole section without the DLC.
    pub fn show_tuning(&self) {
        let has_dlc = self.has_dlc();
        let head = self.controls.heads[Section::Tuning as usize];
        if head.is_enabled() != has_dlc {
            head.enable(has_dlc);
            if self.layout.is_open(Section::Tuning) {
                self.arrange();
            }
        }
        head.invalidate();
        let fame = &self.controls.extras.times[FAME];
        for control in [fame.minus, fame.field, fame.plus] {
            control.enable(has_dlc);
        }
    }

    pub fn tuning_summary(&self) -> String {
        if !self.has_dlc() {
            let text = if self.is_ready() {
                "DLC not available"
            } else {
                ""
            };
            return t(text).to_owned();
        }
        let mut text = self.scope_text(self.layout.scope.get());
        if self.order_mode() != OrderMode::ByPlayer {
            let orders = self.controls.tuning.orders.selected_text();
            text += &format!(
                " · {} {}",
                t("Tuning customers:"),
                orders.unwrap_or_default()
            );
        }
        text
    }

    fn chosen_kind(&self) -> Option<PartKind> {
        let index = self.controls.tuning.kind.selected()?.checked_sub(1)?;
        PartKind::ALL.get(index).copied()
    }

    /// Fills the list with the parts of the chosen kind.
    pub fn fill_tuning_parts(&self) {
        let parts = self.chosen_kind().map(PartKind::variants);
        let parts = parts.unwrap_or_default();
        let mut names = vec![t("Random").to_owned()];
        names.extend(parts.iter().map(|part| part_text(part)));
        self.refill(self.controls.tuning.part, &names, "TuningPart", 0);
    }

    pub fn chosen_tuning(&self) -> Tuning {
        match self.chosen_kind() {
            Some(kind) => {
                let part = self.controls.tuning.part.selected();
                Tuning::Part(kind, part.and_then(|part| part.checked_sub(1)))
            }
            None => Tuning::Everything,
        }
    }

    pub fn chosen_tuning_color(&self) -> TuningColor {
        match self.controls.tuning.color.selected() {
            None | Some(0) => TuningColor::Keep,
            Some(1) => TuningColor::Random,
            Some(index) => TuningColor::Fixed(index - 2),
        }
    }

    /// The numbers in use, in the order of `TIMES`. The fame needs the DLC.
    pub fn times_in_use(&self) -> [i32; TIMES.len()] {
        let mut times = self.trading.times.get();
        if !self.has_dlc() {
            times[FAME] = 1;
        }
        times
    }

    /// What to do with customers, nothing without the DLC.
    pub fn order_mode(&self) -> OrderMode {
        let selected = self.controls.tuning.orders.selected();
        selected
            .filter(|_| self.has_dlc())
            .and_then(|index| OrderMode::ALL.get(index).copied())
            .unwrap_or_default()
    }

    pub fn show_order(&self, order: &OrderReport) {
        let name = &order.name;
        self.report(&match &order.event {
            OrderEvent::Accepted => tf("Tuning order accepted: {0}.", &[name]),
            OrderEvent::TurnedDown => tf("Tuning customer turned down: {0}.", &[name]),
            OrderEvent::Tuned => tf("Tuned for a customer: {0}.", &[name]),
            OrderEvent::HandedBack(price) => tf(
                "Handed back to the customer: {0} for {1} $.",
                &[name, &number(*price)],
            ),
            OrderEvent::Left(reason) => tf(
                "The tuning order for {0} is left to you: {1}.",
                &[name, &t(reason)],
            ),
        });
    }
}
