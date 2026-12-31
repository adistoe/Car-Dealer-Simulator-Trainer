//! The sections that can be folded, with the summaries in their title rows.

use super::Ui;
use super::activity::ActKind;
use super::controls::ExtraControls;
use super::layout::Scope;
use super::trading::{NO_TIMES, times_of};
use crate::game::types::Lock;
use crate::jobs::start::model_name;
use crate::lang::{t, tf};
use crate::win::Window;

/// The numbers are part of the settings.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Section {
    Edit,
    Trade,
    Deals,
    Extras,
    Sale,
    Spawn,
    Items,
    Activity,
    Tuning,
    Time,
    Driving,
    Business,
}

impl Section {
    pub const COUNT: usize = 12;
    pub const ALL: [Self; Self::COUNT] = [
        Self::Edit,
        Self::Trade,
        Self::Deals,
        Self::Extras,
        Self::Sale,
        Self::Spawn,
        Self::Items,
        Self::Activity,
        Self::Tuning,
        Self::Time,
        Self::Driving,
        Self::Business,
    ];

    pub fn title(self) -> &'static str {
        match self {
            Self::Edit => "Edit vehicles",
            Self::Trade => "Trading and balance",
            Self::Deals => "Contracts and offers",
            Self::Extras => "Player and tools",
            Self::Sale => "Put up for sale",
            Self::Spawn => "Spawn a vehicle",
            Self::Items => "Inventory and storage",
            Self::Activity => "Activity and sale queue",
            Self::Tuning => "Tuning (UP 2 YOU DLC)",
            Self::Time => "Time",
            Self::Driving => "Driving and races",
            Self::Business => "Employees and business",
        }
    }

    /// The key in the settings that tells whether it is open.
    pub fn key(self) -> String {
        format!("Open{}", self as usize)
    }

    /// Whether it is open the first time.
    pub fn starts_open(self) -> bool {
        matches!(self, Self::Edit | Self::Sale | Self::Activity)
    }
}

impl ExtraControls {
    /// The switches of a section, in their order.
    pub fn checks(&self, section: Section) -> Vec<Window> {
        match section {
            Section::Extras => vec![
                self.tablet,
                self.strong_wash,
                self.full_speed,
                self.odometer,
                self.safes,
                self.lockpicks,
                self.unlock,
                self.map_click,
            ],
            Section::Business => vec![self.trucks, self.tireless, self.repair_machine],
            Section::Driving => vec![self.endless_fuel, self.win_races, self.instant_win],
            Section::Time => vec![self.freeze],
            _ => Vec::new(),
        }
    }
}

impl Ui {
    pub fn section_summary(&self, section: Section) -> String {
        let controls = &self.controls;
        match section {
            Section::Edit => self.scope_text(self.layout.scope.get()),
            Section::Trade => self.trade_summary(),
            Section::Deals if controls.hold.is_checked() => t("time is held").to_owned(),
            Section::Deals | Section::Items => String::new(),
            Section::Extras | Section::Business | Section::Driving | Section::Time => {
                self.options_summary(section)
            }
            Section::Sale => {
                let mut text = self.scope_text(self.layout.scope.get());
                if controls.show.keep_full.is_checked() {
                    text += " · ";
                    text += t("showroom");
                }
                text
            }
            Section::Spawn => controls
                .spawn
                .model
                .selected_data()
                .map(model_name)
                .unwrap_or_default(),
            Section::Activity => self.activity_summary(),
            Section::Tuning => self.tuning_summary(),
        }
    }

    /// Whether the content is shown. The tuning section needs the DLC.
    pub fn is_section_open(&self, section: Section) -> bool {
        self.layout.is_open(section) && (section != Section::Tuning || self.has_dlc())
    }

    /// How many options of a section are in use.
    fn options_summary(&self, section: Section) -> String {
        let checks = self.controls.extras.checks(section);
        let checked = checks.iter().filter(|check| check.is_checked()).count();
        let times = &self.times_in_use()[times_of(section)];
        let unchanged = &NO_TIMES[times_of(section)];
        let times = times.iter().zip(unchanged).filter(|(a, b)| a != b).count();
        match checked + times {
            0 => String::new(),
            number => tf("{0} active", &[&number]),
        }
    }

    fn trade_summary(&self) -> String {
        let trade = &self.controls.trade;
        let mut parts = Vec::new();
        let (buying, selling) = (trade.buying.is_checked(), trade.selling.is_checked());
        if trade.talk.selected().is_some_and(|index| index > 0) && (buying || selling) {
            let range = trade.talk.selected_text().unwrap_or_default();
            let mut text = format!("{} {range}", t("Negotiations:"));
            if buying != selling {
                text += &format!(" ({})", t(if buying { "Buying" } else { "Selling" }));
            }
            parts.push(text);
        }
        if trade.sell_on_site.is_checked() || trade.sell_online.is_checked() {
            parts.push(t("automatic sale").to_owned());
        }
        if trade.buy_cars.is_checked() {
            parts.push(t("automatic purchase").to_owned());
        }
        if trade.exchange_cars.is_checked() {
            parts.push(t("automatic exchange").to_owned());
        }
        parts.join(" · ")
    }

    fn activity_summary(&self) -> String {
        let mut parts = Vec::new();
        if self.all_paused.get() {
            parts.push(t("everything paused").to_owned());
        }
        if let Some(act) = self
            .activity
            .acts
            .get()
            .first()
            .filter(|act| act.kind == ActKind::Now)
        {
            parts.push(format!("{}: {}", act.task, act.car));
        }
        let (waiting, is_paused) = self.queue.with(|queue| (queue.places.len(), queue.paused));
        if waiting > 0 {
            let mut text = tf("{0} in the sale queue", &[&waiting]);
            if is_paused {
                text += &format!(" ({})", t("paused"));
            }
            parts.push(text);
        }
        parts.join(" · ")
    }

    /// Chooses which vehicles the buttons use.
    pub fn set_scope(&self, scope: Scope) {
        if self.layout.scope.replace(scope) == scope {
            return;
        }
        let index = Scope::ALL.iter().position(|&other| other == scope);
        self.settings.set("Scope", index.unwrap_or(0));
        self.redraw_heads();
    }

    pub fn scope_text(&self, scope: Scope) -> String {
        match scope {
            Scope::Ticked => tf("Ticked ({0})", &[&self.chosen().len()]),
            Scope::All => {
                let number = self.table.snapshot.with(|snapshot| {
                    let cars = snapshot.cars.iter();
                    cars.filter(|car| car.lock == Lock::Free && !car.service)
                        .count()
                });
                tf("All ({0})", &[&number])
            }
            Scope::Current => {
                let current = self.current.get();
                let name = self.name_by_id(&current.id);
                if name.is_empty() {
                    t("Current/last vehicle: unknown").to_owned()
                } else {
                    let text = tf(
                        if current.sitting {
                            "Current: {0}"
                        } else {
                            "Last: {0}"
                        },
                        &[&name],
                    );
                    match self.current_lock() {
                        Some(Lock::Hard) => format!("{text} – {}", t("hard-locked by you")),
                        Some(_) => format!("{text} – {}", t("locked by you")),
                        None => text,
                    }
                }
            }
        }
    }
}
