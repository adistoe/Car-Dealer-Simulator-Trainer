//! Options for ads, automatic selling, the showroom and new vehicles.

use std::collections::BTreeSet;

use super::Ui;
use super::format::number;
use super::layout::Scope;
use crate::game::auto_sell::Haggling;
use crate::game::sale_ads::PriceRange;
use crate::game::spawn::MODELS;
use crate::game::types::Lock;
use crate::game::vehicles::body_type;
use crate::lang::{t, tf};

impl Ui {
    pub fn haggling(&self) -> Haggling {
        Haggling::ALL[self.controls.trade.haggling.selected().unwrap_or(0)]
    }

    pub fn show_sell_hint(&self) {
        self.controls.trade.sell_hint.set_text(t(match self.haggling() {
            Haggling::BestPrice => {
                "Haggling usually ends 5 to 15 % below the ad price. Customers who then pay less than your limit are turned down."
            }
            Haggling::ByPlayer => {
                "Sold are only ads with a fixed price and online offers at the full price. Everyone who wants to negotiate is left to you."
            }
            _ => {
                "Customers who pay less are turned down. Locked vehicles are not sold; leasing requests are left to you."
            }
        }));
        self.show_hints();
    }

    /// The models of the player's own vehicles.
    pub fn fill_show_models(&self) {
        let snapshot = self.table.snapshot.get();
        let chosen = self.show_model.get();
        let is_own = |lock| !matches!(lock, Lock::Customer | Lock::NotOwned);
        let mut names: BTreeSet<&str> = snapshot
            .cars
            .iter()
            .filter(|car| !car.service && is_own(car.lock))
            .map(|car| car.name.as_str())
            .collect();
        if !chosen.is_empty() {
            names.insert(&chosen);
        }
        let selected = names
            .iter()
            .position(|name| *name == *chosen)
            .map_or(0, |index| index + 1);
        let entries = std::iter::once(t("Any")).chain(names);
        self.controls.show.model.fill(entries, selected);
    }

    pub fn store_show_options(&self) {
        let show = &self.controls.show;
        let is_chosen = show.model.selected().is_some_and(|index| index > 0);
        let model = show
            .model
            .selected_text()
            .filter(|_| is_chosen)
            .unwrap_or_default();
        self.settings.set("ShowroomModel", &model);
        self.settings
            .set("ShowroomOrder", show.order.selected().unwrap_or(0));
        self.settings
            .set("ShowroomColor", show.color.selected().unwrap_or(0));
        self.show_model.set(model);
    }

    /// Shows the ad of a vehicle, so that it can be changed.
    pub fn load_ad(&self) {
        let chosen = self.chosen();
        let current = self.current_id();
        let snapshot = self.table.snapshot.get();
        let mut cars = snapshot.cars.iter().filter(|car| {
            let is_meant = match self.layout.scope.get() {
                Scope::Current => Some(&car.id) == current.as_ref(),
                _ => chosen.contains(&car.id),
            };
            let lock = match self.layout.scope.get() {
                Scope::Current => car.base_lock,
                _ => car.lock,
            };
            lock == Lock::ForSale && is_meant
        });
        let (Some(car), None) = (cars.next(), cars.next()) else {
            self.status(t("Choose exactly one vehicle that is for sale."));
            return;
        };
        let (ads, ad) = (&self.controls.ads, &car.ad);
        for (check, on) in [
            (ads.fixed, ad.fixed),
            (ads.leasing, ad.leasing),
            (ads.online, ad.online),
            (ads.warranty, ad.warranty),
        ] {
            check.set_checked(on);
        }
        self.controls
            .sale
            .price
            .set_text(&(ad.price as i64).to_string());
        let own = PriceRange::ALL
            .iter()
            .position(|&range| range == PriceRange::Own)
            .unwrap_or(0);
        ads.range.select(own);
        self.settings.set("SaleRange", own);
        self.save_settings();
        self.arrange();
        self.status(&tf(
            "Ad of {0} loaded: {1} $. Change it and click «Change ad».",
            &[&car.name, &number(ad.price)],
        ));
    }

    /// Shows the brands and chooses the last model.
    pub fn fill_brands(&self) {
        let last = self.settings.text("SpawnModel");
        let model = MODELS
            .iter()
            .position(|model| model.name == last)
            .unwrap_or(0);
        let mut brands: Vec<&str> = MODELS.iter().map(|model| model.brand).collect();
        brands.dedup();
        let selected = brands
            .iter()
            .position(|brand| *brand == MODELS[model].brand)
            .unwrap_or(0);
        self.controls.spawn.brand.fill(brands, selected);
        self.fill_models(Some(model));
    }

    /// Shows the models of the chosen brand with their body types.
    pub fn fill_models(&self, selected: Option<usize>) {
        let spawn = &self.controls.spawn;
        let brand = spawn.brand.selected_text().unwrap_or_default();
        spawn.model.clear();
        let models = MODELS
            .iter()
            .enumerate()
            .filter(|(_, model)| model.brand == brand);
        let mut row = 0;
        for (at, (index, model)) in models.enumerate() {
            let text = format!("{} · {}", model.name, t(body_type(model.kind)));
            spawn.model.add(&text, index);
            if Some(index) == selected {
                row = at;
            }
        }
        spawn.model.select(row);
    }
}
