//! Adds trophies without a vehicle.

use super::Ui;
use crate::app::run_on_main;
use crate::game::spawn::MODELS;
use crate::game::trophies::{Trophy, TrophyKind, add_trophy};
use crate::game::vehicles::COLORS;
use crate::jobs::start::model_name;
use crate::lang::{t, tf};

impl Ui {
    pub fn add_chosen_trophy(&self) {
        let trophy = &self.controls.trophy;
        let chosen = || {
            let model = trophy.model.selected().filter(|&m| m < MODELS.len())?;
            let color = trophy.color.selected()?;
            let kind = *TrophyKind::ALL.get(trophy.kind.selected()?)?;
            let trophy = Trophy::of_model(&MODELS[model], color, kind)?;
            Some((trophy, model, color, kind))
        };
        let Some((trophy, model, color, kind)) = chosen() else {
            self.status(t("Choose a model and a color"));
            return;
        };
        let done = tf(
            "{0} added: {1} ({2}).",
            &[&t(kind.text()), &model_name(model), &t(COLORS[color].name)],
        );
        self.show_answer(run_on_main(move || add_trophy(trophy)), &done);
    }
}
