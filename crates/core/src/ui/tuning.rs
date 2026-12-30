//! The section for the "UP 2 YOU" DLC.

use super::Ui;
use super::sections::Section;
use crate::game::tuning::{PartKind, Tuning};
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
pub fn tuning_text(tuning: Tuning) -> String {
    match tuning {
        Tuning::Everything => t("Random parts of every kind").to_owned(),
        Tuning::Part(kind, part) => {
            let part = part.and_then(|part| kind.variants().into_iter().nth(part));
            let part = part.map_or_else(|| t("Random").to_owned(), |part| part_text(&part));
            format!("{} ({part})", t(kind.text()))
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
        self.scope_text(self.layout.scope.get())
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
}
