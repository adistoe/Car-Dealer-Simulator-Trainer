//! Adds trophies without a vehicle.

use super::Ui;
use super::events::EventKind;
use crate::app::run_on_main;
use crate::game::spawn::MODELS;
use crate::game::trophies::{Added, Trophy, TrophyKind, add_missing_trophies, add_trophy};
use crate::game::vehicles::COLORS;
use crate::jobs::start::model_name;
use crate::lang::{t, tf};

impl Ui {
    pub fn add_chosen_trophy(&self) {
        let trophy = &self.controls.trophy;
        let chosen = || {
            let model = trophy.model.selected().filter(|&m| m <= MODELS.len())?;
            let color = trophy.color.selected()?;
            let kind = *TrophyKind::ALL.get(trophy.kind.selected()?)?;
            Some((model.checked_sub(1), color, kind))
        };
        match chosen() {
            None => self.status(t("Choose a model and a color")),
            Some((None, color, kind)) => self.add_missing(color, kind),
            Some((Some(model), color, kind)) => self.add_one(model, color, kind),
        }
    }

    fn add_one(&self, model: usize, color: usize, kind: TrophyKind) {
        let Some(trophy) = Trophy::of_model(&MODELS[model], color, kind) else {
            return;
        };
        let done = tf(
            "{0} added: {1} ({2}).",
            &[&t(kind.text()), &model_name(model), &t(COLORS[color].name)],
        );
        self.show_answer(
            EventKind::Other,
            run_on_main(move || add_trophy(trophy)),
            &done,
        );
    }

    fn add_missing(&self, color: usize, kind: TrophyKind) {
        let answer = run_on_main(move || add_missing_trophies(color, kind));
        let name = t(kind.text());
        let done = match &answer {
            Some(Ok(Added { missing: 0, .. })) => {
                self.status(&tf(
                    "No trophy is missing in your collection ({0}).",
                    &[&name],
                ));
                return;
            }
            Some(Ok(Added {
                missing,
                added,
                error: Some(error),
            })) if *added > 0 => tf(
                "Only {1} of {2} missing trophies added ({0}): {3}",
                &[&name, added, missing, &t(error.as_str())],
            ),
            Some(Ok(Added { added, .. })) => {
                tf("Missing trophies added: {1} ({0}).", &[&name, added])
            }
            _ => String::new(),
        };
        let answer = answer.map(|result| {
            result.and_then(|result| match result.error {
                Some(error) if result.added == 0 => Err(error),
                _ => Ok(()),
            })
        });
        self.show_answer(EventKind::Other, answer, &done);
    }
}
