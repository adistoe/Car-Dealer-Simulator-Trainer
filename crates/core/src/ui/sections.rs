//! The pages of the sidebar with their sections, and the summaries next to their titles.

use super::Ui;
use super::activity::ActKind;
use super::controls::ExtraControls;
use super::layout::Scope;
use super::trading::{NO_TIMES, times_of};
use crate::game::tuning_orders::OrderMode;
use crate::game::types::Lock;
use crate::lang::{t, tf};
use crate::win::Window;

/// The numbers are part of the settings.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Page {
    Vehicles,
    Spawn,
    Trading,
    Business,
    Player,
    Inventory,
    Activity,
    Settings,
}

impl Page {
    pub const COUNT: usize = 8;
    /// In the order of the sidebar
    pub const ALL: [Self; Self::COUNT] = [
        Self::Vehicles,
        Self::Spawn,
        Self::Trading,
        Self::Business,
        Self::Player,
        Self::Inventory,
        Self::Activity,
        Self::Settings,
    ];

    pub fn title(self) -> &'static str {
        match self {
            Self::Vehicles => "Vehicles",
            Self::Spawn => "Spawn",
            Self::Trading => "Trading",
            Self::Business => "Business",
            Self::Player => "Player",
            Self::Inventory => "Inventory",
            Self::Activity => "Activity",
            Self::Settings => "Settings",
        }
    }

    /// A character of the icon font.
    pub fn icon(self) -> &'static str {
        match self {
            Self::Vehicles => "\u{E804}",
            Self::Spawn => "\u{E710}",
            Self::Trading => "\u{E8C7}",
            Self::Business => "\u{E716}",
            Self::Player => "\u{E77B}",
            Self::Inventory => "\u{E7B8}",
            Self::Activity => "\u{E81C}",
            Self::Settings => "\u{E713}",
        }
    }

    pub fn sections(self) -> &'static [Section] {
        match self {
            Self::Vehicles => &[
                Section::Table,
                Section::Repair,
                Section::Teleport,
                Section::Paint,
                Section::Tuning,
                Section::Sale,
            ],
            Self::Spawn => &[Section::Spawn],
            Self::Trading => &[
                Section::Negotiation,
                Section::AutoSale,
                Section::AutoPurchase,
                Section::Deals,
                Section::Showroom,
                Section::Orders,
                Section::Balance,
            ],
            Self::Business => &[Section::Business, Section::Time],
            Self::Player => &[Section::Player, Section::Tools, Section::Driving],
            Self::Inventory => &[Section::Items, Section::NewItem, Section::NewTrophy],
            Self::Activity => &[Section::Activity],
            Self::Settings => &[Section::Settings],
        }
    }

    /// Whether it needs the whole width because of its table.
    pub fn is_wide(self) -> bool {
        matches!(self, Self::Vehicles | Self::Inventory)
    }

    /// The key in the settings that tells whether it is pinned.
    pub fn key(self) -> String {
        format!("Pinned{}", self as usize)
    }
}

/// The controls of a card.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Section {
    Table,
    Repair,
    Teleport,
    Paint,
    Tuning,
    Sale,
    Spawn,
    Negotiation,
    AutoSale,
    AutoPurchase,
    Deals,
    Showroom,
    Orders,
    Balance,
    Business,
    Time,
    Player,
    Tools,
    Driving,
    Items,
    NewItem,
    NewTrophy,
    Activity,
    Settings,
}

impl Section {
    pub const COUNT: usize = 24;

    /// The title above the card, empty if that of the page is enough.
    pub fn title(self) -> &'static str {
        match self {
            Self::Negotiation => "Negotiations",
            Self::AutoSale => "Automatic sale",
            Self::AutoPurchase => "Automatic purchase",
            Self::Deals => "Contracts and offers",
            Self::Showroom => "Showroom",
            Self::Orders => "Tuning customers",
            Self::Balance => "Balance",
            Self::Business => "Employees and customers",
            Self::Time => "Time",
            Self::Player => "Movement and progress",
            Self::Tools => "Tools",
            Self::Driving => "Driving and races",
            Self::NewItem => "New item",
            Self::NewTrophy => "New trophy",
            _ => {
                let tab = TABS.iter().find(|&&(tab, _)| tab == self);
                tab.map_or("", |&(_, name)| name)
            }
        }
    }
}

/// The key in the settings that tells whether a tab is pinned.
pub fn tab_key(index: usize) -> String {
    format!("PinnedTab{index}")
}

/// The tabs below the vehicle table with their names.
pub const TABS: [(Section, &str); 5] = [
    (Section::Repair, "Repair"),
    (Section::Teleport, "Teleport"),
    (Section::Paint, "Change color"),
    (Section::Tuning, "Tuning"),
    (Section::Sale, "Sale"),
];

impl ExtraControls {
    /// The switches of a section, in their order.
    pub fn checks(&self, section: Section) -> Vec<Window> {
        match section {
            Section::Player => vec![self.full_speed, self.map_click],
            Section::Tools => vec![
                self.tablet,
                self.strong_wash,
                self.odometer,
                self.safes,
                self.lockpicks,
                self.unlock,
            ],
            Section::Business => vec![self.trucks, self.tireless, self.repair_machine],
            Section::Driving => vec![self.endless_fuel, self.win_races, self.instant_win],
            Section::Time => vec![self.freeze],
            _ => Vec::new(),
        }
    }
}

impl Ui {
    /// What is switched on or running on a page.
    pub fn page_summary(&self, page: Page) -> String {
        match page {
            Page::Trading => self.trade_summary(),
            Page::Business | Page::Player => self.options_summary(page),
            Page::Activity => self.activity_summary(),
            _ => String::new(),
        }
    }

    /// The open tabs, at least one. Tuning needs the DLC.
    pub fn open_tabs(&self) -> Vec<Section> {
        let has_dlc = self.has_dlc();
        let mut open: Vec<Section> = TABS
            .iter()
            .enumerate()
            .filter(|&(index, &(tab, _))| {
                let is_open = self.layout.tab.get() == tab || self.layout.pinned_tabs[index].get();
                is_open && (tab != Section::Tuning || has_dlc)
            })
            .map(|(_, &(tab, _))| tab)
            .collect();
        if open.is_empty() {
            open.push(Section::Repair);
        }
        open
    }

    pub fn is_section_visible(&self, page: Page, section: Section) -> bool {
        let is_tab = TABS.iter().any(|&(tab, _)| tab == section);
        self.layout.is_visible(page)
            && (!is_tab || self.open_tabs().contains(&section))
            && (section != Section::Orders || self.has_dlc())
    }

    /// How many options of a page are in use.
    fn options_summary(&self, page: Page) -> String {
        let number: usize = page
            .sections()
            .iter()
            .map(|&section| {
                let checks = self.controls.extras.checks(section);
                let checked = checks.iter().filter(|check| check.is_checked()).count();
                let times = &self.times_in_use()[times_of(section)];
                let unchanged = &NO_TIMES[times_of(section)];
                checked + times.iter().zip(unchanged).filter(|(a, b)| a != b).count()
            })
            .sum();
        match number {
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
        if self.controls.hold.is_checked() {
            parts.push(t("time is held").to_owned());
        }
        if self.controls.show.keep_full.is_checked() {
            parts.push(t("showroom").to_owned());
        }
        if self.order_mode() != OrderMode::ByPlayer {
            parts.push(t("tuning customers").to_owned());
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_section_is_on_one_page() {
        let sections = Page::ALL.iter().flat_map(|page| page.sections());
        let numbers: Vec<usize> = sections.map(|&section| section as usize).collect();
        // The titles are stored in this order.
        assert_eq!(numbers, (0..Section::COUNT).collect::<Vec<_>>());
    }

    #[test]
    fn pages_are_in_order() {
        assert!(
            Page::ALL
                .iter()
                .enumerate()
                .all(|(i, &page)| i == page as usize)
        );
    }
}
