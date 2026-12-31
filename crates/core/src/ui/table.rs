//! The vehicle table: rows, search, filter, sorting and ticks.

use std::cell::{Cell, RefCell};
use std::cmp::Ordering;
use std::collections::{BTreeMap, BTreeSet};
use std::time::{Duration, Instant};

use windows_sys::Win32::Foundation::{LRESULT, RECT};
use windows_sys::Win32::Graphics::Gdi::PtInRect;
use windows_sys::Win32::System::SystemServices::MK_SHIFT;
use windows_sys::Win32::UI::Controls::{
    BST_CHECKED, BST_INDETERMINATE, BST_UNCHECKED, HDI_WIDTH, HDN_ITEMCHANGINGW, NMHDR, NMHEADERW,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    BM_GETCHECK, BM_SETCHECK, WM_LBUTTONDBLCLK, WM_LBUTTONDOWN, WM_MOUSEMOVE, WM_NOTIFY,
};

use super::connection::Link;
use super::format::{compare, number, percent};
use super::layout::Scope;
use super::rows::LABEL_SPACE;
use super::state::State;
use super::theme::Theme;
use super::vehicle_menu::Entry;
use super::{NOT_RESPONDING, Ui, with_ui};
use crate::app::run_on_main;
use crate::game::types::{Car, Lock, Place, Snapshot};
use crate::game::vehicles::sort_cars;
use crate::jobs::start::{has_ad, place_name};
use crate::lang::{t, tf};
use crate::log;
use crate::settings::Settings;
use crate::win::common_controls::Message;
use crate::win::gdi::WindowCanvas;
use crate::win::window::cursor;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Column {
    Name,
    Safes,
    Kind,
    Color,
    Plates,
    Id,
    Year,
    Distance,
    Condition,
    Paint,
    Body,
    Technical,
    Parts,
    Fuel,
    Mileage,
    Value,
    Rating,
    Photos,
    Place,
    Status,
}

impl Column {
    pub const ALL: [Self; 20] = [
        Self::Name,
        Self::Safes,
        Self::Kind,
        Self::Color,
        Self::Plates,
        Self::Id,
        Self::Year,
        Self::Distance,
        Self::Condition,
        Self::Paint,
        Self::Body,
        Self::Technical,
        Self::Parts,
        Self::Fuel,
        Self::Mileage,
        Self::Value,
        Self::Rating,
        Self::Photos,
        Self::Place,
        Self::Status,
    ];

    /// The columns with text for the search
    const SEARCHED: [Self; 9] = [
        Self::Name,
        Self::Kind,
        Self::Color,
        Self::Plates,
        Self::Id,
        Self::Year,
        Self::Parts,
        Self::Place,
        Self::Status,
    ];

    /// Numbers are easier to compare at the right.
    pub fn is_number(self) -> bool {
        matches!(
            self,
            Self::Year
                | Self::Distance
                | Self::Paint
                | Self::Body
                | Self::Technical
                | Self::Fuel
                | Self::Mileage
                | Self::Value
                | Self::Rating
        )
    }

    /// The English title, also used in the settings.
    pub fn title(self) -> &'static str {
        self.info().0
    }

    /// The first width at 100 % display scaling.
    pub fn width(self) -> i32 {
        self.info().1
    }

    fn info(self) -> (&'static str, i32) {
        match self {
            Self::Name => ("Vehicle", 134),
            Self::Safes => ("Safe", 44),
            Self::Kind => ("Type", 80),
            Self::Color => ("Color", 74),
            Self::Plates => ("Plates", 94),
            Self::Id => ("No.", 58),
            Self::Year => ("Year", 58),
            Self::Distance => ("Distance", 78),
            Self::Condition => ("Condition", 104),
            Self::Paint => ("Paint", 48),
            Self::Body => ("Body", 72),
            Self::Technical => ("Technical", 62),
            Self::Parts => ("Parts", 46),
            Self::Fuel => ("Fuel", 44),
            Self::Mileage => ("km", 58),
            Self::Value => ("Value", 52),
            Self::Rating => ("Game rating", 88),
            Self::Photos => ("Photos", 52),
            Self::Place => ("Location", 132),
            Self::Status => ("Status", 146),
        }
    }
}

/// Which vehicles the table shows.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Filter {
    All,
    Editable,
    New,
    ForSale,
    ByUser,
    Locked,
    InGarage,
    WithSafe,
    Waiting,
}

const FILTERS: [(Filter, &str); 9] = [
    (Filter::All, "All vehicles"),
    (Filter::Editable, "Editable"),
    (Filter::New, "New vehicles"),
    (Filter::ForSale, "For sale"),
    (Filter::ByUser, "Locked by you"),
    (Filter::Locked, "Not editable right now"),
    (Filter::InGarage, "In the underground garage"),
    (Filter::WithSafe, "With a safe"),
    (Filter::Waiting, "Waiting for a sales space"),
];

/// Sorting by a column title: the first click is ascending, the second descending, the third back
/// to the usual order (free vehicles first, nearest on top). Shift+click adds a column that decides
/// between rows that are the same so far. Vehicles for sale always stay at the end.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct SortKey {
    column: Column,
    down: bool,
}

/// The row of the last click on a check box with the state that it got.
#[derive(Clone, Debug, Default)]
struct Anchor {
    id: String,
    on: bool,
}

pub struct VehicleTable {
    pub snapshot: State<Snapshot>,
    /// The vehicle of each row; the search hides the others
    pub rows: State<Vec<usize>>,
    sort: State<Vec<SortKey>>,
    /// The program changes the table right now, not the player
    pub filling: Cell<bool>,
    /// The hidden columns and their widths
    hidden: State<BTreeMap<usize, i32>>,
    /// Ticks of vehicles that the search or the filter hides. They come back with them, but nothing
    /// is done to them.
    hidden_ticks: State<BTreeSet<String>>,
    /// The vehicles of the highlighted rows, because the rows are reused for others
    highlighted: State<BTreeSet<String>>,
    anchor: RefCell<Anchor>,
    /// What the third choice of "Apply to" shows
    shown_current: RefCell<(bool, String, Option<Lock>)>,
}

impl VehicleTable {
    pub fn load(settings: &Settings) -> Self {
        let columns = settings.text("SortBy");
        let columns = columns.split('|').filter_map(|title| {
            Column::ALL
                .into_iter()
                .find(|column| column.title() == title)
        });
        let down = settings.text("SortDown");
        let down = down
            .chars()
            .map(|c| c == '1')
            .chain(std::iter::repeat(false));
        let sort = columns
            .zip(down)
            .map(|(column, down)| SortKey { column, down })
            .collect();
        Self {
            snapshot: State::default(),
            rows: State::default(),
            hidden: State::default(),
            sort: State::new(sort),
            filling: Cell::new(false),
            hidden_ticks: State::default(),
            highlighted: State::default(),
            anchor: RefCell::new(Anchor {
                on: true,
                ..Default::default()
            }),
            shown_current: RefCell::default(),
        }
    }

    /// The vehicle of a row.
    pub fn car(&self, row: usize) -> Option<Car> {
        let index = self.rows.with(|rows| rows.get(row).copied())?;
        self.snapshot
            .with(|snapshot| snapshot.cars.get(index).cloned())
    }
}

/// Details that the condition already sums up, so that the status fits into the window
const HIDDEN_AT_FIRST: &str = "Paint|Body|Technical|Parts|Photos";

/// Set once the condition column was made wide enough for its bar
const GAUGE_SHOWN: &str = "ConditionGauge";

/// The widths of the last time, those of missing columns are 0.
pub fn saved_widths(settings: &Settings, theme: &Theme) -> Vec<i32> {
    let mut widths: Vec<i32> = settings
        .text("ColumnWidths")
        .split(',')
        .filter_map(|width| width.parse().ok())
        .collect();
    let mut add = |count: usize, index: usize, column: Column| {
        if widths.len() == count {
            widths.insert(index, theme.scale(column.width()));
        }
    };
    add(18, 16, Column::Photos); // stored by 0.16.0
    add(19, 1, Column::Safes); // stored up to 0.25.0
    if widths.len() != Column::ALL.len() {
        widths = vec![0; Column::ALL.len()];
    }
    if !settings.flag(GAUGE_SHOWN, false) {
        let width = &mut widths[Column::Condition as usize];
        *width = (*width).max(theme.scale(Column::Condition.width()));
    }
    widths
}

fn place_text(car: &Car) -> String {
    let Some(place) = car.place else {
        return "–".to_owned();
    };
    const ZONES: [&str; 7] = [
        "photo studio",
        "paint booth",
        "car wash",
        "body workshop",
        "lift",
        "air compressor",
        "fuel dispenser",
    ];
    let zone = usize::try_from(place.0)
        .ok()
        .and_then(|index| ZONES.get(index));
    let name = match (zone, place) {
        (Some(zone), _) => t(zone),
        (_, Place::HAND_BACK) => t("customer pickup (tuning)"),
        _ if place.is_parking_area() || place.is_truck_zone() => place_name(place),
        (_, Place::GARAGE) => t("underground garage"),
        (_, Place::LOADING) => t("loading space for the transporter"),
        (_, Place::TRANSPORTER) => t("Tow Transporter"),
        (_, Place::TOW_TRUCK) => t("tow truck"),
        (_, Place::TUNING) => t("tuning workshop"),
        (_, Place::SHOWROOM) => t("showroom"),
        _ => t("parking space"),
    };
    if car.spot.is_empty() {
        name.to_owned()
    } else {
        format!("{name}, {}", tf("no. {0}", &[&car.spot]))
    }
}

/// The number that a column is sorted by, if it is not the text.
fn sort_number(car: &Car, column: Column) -> Option<f64> {
    Some(match column {
        // First click: vehicles with a safe on top
        Column::Safes => -(car.safes as f64),
        Column::Year => car.year.into(),
        Column::Distance => car.distance.unwrap_or(-1.0),
        Column::Condition => car.condition,
        Column::Paint => car.paint,
        Column::Body => car.body,
        Column::Technical => car.parts,
        Column::Fuel => car.fuel,
        Column::Mileage => car.km,
        Column::Value => car.value,
        Column::Rating => car.rating,
        Column::Photos => car.photos.map_or(-1.0, |photos| photos as f64),
        _ => return None,
    })
}

/// Whether buttons that tick several vehicles mean this one: not the tow vehicles, and none that
/// is being put up for sale.
pub fn is_meant(car: &Car, selling: &BTreeSet<String>) -> bool {
    car.lock == Lock::Free && !car.service && !selling.contains(&car.id)
}

impl Ui {
    pub fn name_by_id(&self, id: &str) -> String {
        self.table.snapshot.with(|snapshot| {
            let car = snapshot.cars.iter().find(|car| car.id == id);
            car.map(|car| car.name.clone()).unwrap_or_default()
        })
    }

    pub fn is_in_garage(&self, id: &str) -> bool {
        self.table
            .snapshot
            .with(|snapshot| snapshot.cars.iter().any(|car| car.id == id && car.garage))
    }

    /// Shows the current vehicle on the third choice of "Apply to".
    pub fn show_current(&self) {
        let current = self.current.get();
        let shown = (
            current.sitting,
            self.name_by_id(&current.id) + &current.id,
            self.current_lock(),
        );
        if self.table.shown_current.replace(shown.clone()) != shown {
            self.redraw_heads();
        }
    }

    /// The player's own lock of the current vehicle.
    pub fn current_lock(&self) -> Option<Lock> {
        let current = self.current.get();
        self.locks.with(|locks| locks.get(&current.id))
    }

    /// The ticked vehicles in the table.
    pub fn chosen(&self) -> BTreeSet<String> {
        let table = self.controls.list.table;
        let snapshot = self.table.snapshot.get();
        let rows = self.table.rows.get();
        let shown = rows.iter().enumerate().take(table.len());
        shown
            .filter(|&(row, _)| table.is_ticked(row))
            .filter_map(|(_, &index)| snapshot.cars.get(index))
            .map(|car| car.id.clone())
            .collect()
    }

    /// The ticked vehicles with those that are hidden, for restoring the ticks.
    pub fn ticked(&self) -> BTreeSet<String> {
        let mut ticked = self.chosen();
        ticked.extend(self.table.hidden_ticks.get().iter().cloned());
        ticked
    }

    pub fn state_text(&self, car: &Car) -> String {
        if self.held.with(|held| held.contains(&car.id)) {
            return t("in the current job").to_owned();
        }
        let lock = t(car.lock.text());
        let place = self.queue.with(|queue| queue.position(&car.id));
        if let Some(place) = place.filter(|_| car.lock != Lock::ForSale) {
            let text = tf("waiting for a sales space ({0})", &[&place]);
            return if car.lock == Lock::Waiting {
                text
            } else {
                format!("{text}, {lock}")
            };
        }
        let for_sale = || tf("FOR SALE: {0} $", &[&number(car.ad.price)]);
        match car.lock {
            Lock::InUse if car.place.is_some() => t("in use").to_owned(),
            Lock::ForSale if car.ad.price > 0.0 && car.fresh => {
                format!("{}, {}", for_sale(), t("new vehicle"))
            }
            Lock::ForSale if car.ad.price > 0.0 => for_sale(),
            Lock::ByUser | Lock::Hard if car.ad.price > 0.0 => format!("{}, {lock}", for_sale()),
            Lock::ByUser => match self.results.with(|results| results.get(&car.id).cloned()) {
                Some(result) => format!("{result}, {lock}"),
                None => lock.to_owned(),
            },
            Lock::Free => {
                let result = self.results.with(|results| results.get(&car.id).cloned());
                result.unwrap_or_else(|| {
                    t(if car.fresh {
                        "new vehicle"
                    } else if car.service {
                        "service vehicle – only when ticked"
                    } else {
                        "ready"
                    })
                    .to_owned()
                })
            }
            _ => lock.to_owned(),
        }
    }

    /// What the table shows of `state_text`; the rest is in the tooltip.
    pub fn state_label(&self, car: &Car) -> String {
        if self.held.with(|held| held.contains(&car.id)) {
            return self.state_text(car);
        }
        let place = self.queue.with(|queue| queue.position(&car.id));
        if let Some(place) = place.filter(|_| car.lock != Lock::ForSale) {
            return tf("queue {0}", &[&place]);
        }
        let text = match car.lock {
            Lock::ForSale if car.ad.price > 0.0 => {
                return tf("for sale: {0} $", &[&number(car.ad.price)]);
            }
            Lock::Free if car.service && !car.fresh => {
                let has_result = self.results.with(|results| results.contains_key(&car.id));
                if has_result {
                    return self.state_text(car);
                }
                "service vehicle"
            }
            Lock::ForSale => "for sale",
            Lock::ByUser => {
                let result = self.results.with(|results| results.get(&car.id).cloned());
                return result.unwrap_or_else(|| t("locked by you").to_owned());
            }
            Lock::Hard => "hard-locked by you",
            Lock::InUse => "in use",
            Lock::Customer => "customer vehicle",
            Lock::Automated => "automation active",
            Lock::Unknown => "status not readable",
            _ => return self.state_text(car),
        };
        t(text).to_owned()
    }

    /// Shows the whole status if the mouse is on a shortened one.
    fn show_state_tip(&self, message: Message) {
        let list = &self.controls.list;
        let hit = list.table.hit_test(message.point());
        let hit = hit.filter(|&(_, column)| column == Column::Status as usize);
        let car = hit.and_then(|(row, _)| Some((row, self.table.car(row)?)));
        let Some((row, car)) = car else {
            list.state_tip.set("", RECT::default());
            return;
        };
        let rect = list.table.cell_rect(row, Column::Status as usize);
        let (text, label) = (self.state_text(&car), self.state_label(&car));
        let is_whole = text == label && {
            let screen = WindowCanvas::new(*list.table);
            let _font = screen.canvas.select(&self.theme.font);
            screen.canvas.text_size(&label).cx + self.s(LABEL_SPACE) <= rect.right - rect.left
        };
        list.state_tip.set(if is_whole { "" } else { &text }, rect);
    }

    fn cell_text(&self, car: &Car, column: Column) -> String {
        const NONE: &str = "–";
        match column {
            Column::Name => car.name.clone(),
            Column::Safes if car.safes == 0 => NONE.to_owned(),
            Column::Safes => car.safes.to_string(),
            Column::Kind | Column::Id if car.service => NONE.to_owned(),
            Column::Kind => t(car.kind).to_owned(),
            Column::Color => t(car.color).to_owned(),
            Column::Plates => {
                let age = t(if car.plate { "new" } else { "old" });
                if car.state.is_empty() {
                    age.to_owned()
                } else {
                    format!("{}, {age}", car.state)
                }
            }
            Column::Id => car.id.chars().take(6).collect(),
            Column::Year => car.year.to_string(),
            Column::Distance => car
                .distance
                .map_or(NONE.to_owned(), |meters| format!("{} m", number(meters))),
            Column::Condition => percent(car.condition),
            Column::Paint => percent(car.paint),
            Column::Body => percent(car.body),
            Column::Technical => percent(car.parts),
            Column::Parts => if car.slots == 0 {
                "?"
            } else if car.race == car.slots {
                "Race"
            } else if car.sport == car.slots {
                "Sport"
            } else {
                t(if car.race + car.sport == 0 {
                    "stock"
                } else {
                    "mixed"
                })
            }
            .to_owned(),
            Column::Fuel => percent(car.fuel),
            Column::Mileage => number(car.km),
            Column::Value => number(car.value),
            Column::Rating => percent(car.rating),
            Column::Photos => match car.photos {
                None => "?".to_owned(),
                Some(0) => NONE.to_owned(),
                Some(photos) => photos.to_string(),
            },
            Column::Place => place_text(car),
            Column::Status => self.state_text(car),
        }
    }

    /// Updates the check box in the table header and the numbers above the table.
    pub fn show_ticks(&self) {
        let list = &self.controls.list;
        let snapshot = self.table.snapshot.get();
        let rows = self.table.rows.get();
        let selling = self.selling_ids();
        let (mut possible, mut on, mut ticked, mut ads) = (0, 0, 0, 0);
        for (row, &index) in rows.iter().enumerate().take(list.table.len()) {
            let Some(car) = snapshot.cars.get(index) else {
                continue;
            };
            let is_ticked = list.table.is_ticked(row);
            let is_meant = is_meant(car, &selling);
            ticked += usize::from(is_ticked);
            possible += usize::from(is_meant);
            on += usize::from(is_meant && is_ticked);
            ads += usize::from(has_ad(car));
        }
        if possible == 0 {
            // Only vehicles for sale in the list: the header box is for them.
            (possible, on) = (ads, ticked);
        }
        let state = if ticked == 0 {
            BST_UNCHECKED
        } else if on == possible {
            BST_CHECKED
        } else {
            BST_INDETERMINATE
        };
        if list.tick_all.send_number(BM_GETCHECK, 0, 0) != state as LRESULT {
            list.tick_all.send_number(BM_SETCHECK, state as usize, 0);
        }
        let total = snapshot.cars.len();
        let text = if rows.len() == total {
            let garage = snapshot.cars.iter().filter(|car| car.garage).count();
            let free = snapshot
                .cars
                .iter()
                .filter(|car| car.lock == Lock::Free)
                .count();
            tf(
                "{0} vehicles · {1} editable · {2} in the underground garage · {3} ticked",
                &[&total, &free, &garage, &ticked],
            )
        } else {
            let found = tf("{0} of {1} found", &[&rows.len(), &total]);
            let hidden = self.table.hidden_ticks.with(BTreeSet::len);
            let hidden = if hidden == 0 {
                String::new()
            } else {
                tf(" (+ {0} hidden, not included)", &[&hidden])
            };
            format!("{found} · {}{hidden}", tf("{0} ticked", &[&ticked]))
        };
        list.count.update_text(&text);
        self.redraw_heads();
    }

    fn passes(&self, car: &Car, filter: Filter) -> bool {
        let for_sale = car.is_for_sale();
        match filter {
            Filter::All => true,
            Filter::Editable => car.lock == Lock::Free,
            Filter::New => car.fresh,
            Filter::ForSale => for_sale,
            Filter::ByUser => matches!(car.lock, Lock::ByUser | Lock::Hard),
            Filter::Locked => {
                !matches!(
                    car.lock,
                    Lock::Free | Lock::ByUser | Lock::Hard | Lock::Waiting
                ) && !for_sale
            }
            Filter::InGarage => car.garage,
            Filter::WithSafe => car.safes > 0,
            Filter::Waiting => self.queue.with(|queue| queue.places.contains_key(&car.id)),
        }
    }

    /// Every word of the search has to occur in one of the text columns.
    fn contains_words(&self, car: &Car, words: &[&str]) -> bool {
        if words.is_empty() {
            return true;
        }
        let mut text = String::new();
        if car.safes > 0 {
            text += t("Safe");
            text.push('\n');
        }
        for column in Column::SEARCHED {
            text += &self.cell_text(car, column);
            text.push('\n');
        }
        let text = text.to_lowercase();
        words.iter().all(|word| text.contains(word))
    }

    fn search(&self, keep: &BTreeSet<String>) {
        let list = &self.controls.list;
        let words = list.search.text().to_lowercase();
        let words: Vec<&str> = words.split_whitespace().collect();
        let filter = FILTERS[list.filter.selected().unwrap_or(0)].0;
        let snapshot = self.table.snapshot.get();
        let mut rows = Vec::new();
        let mut hidden = BTreeSet::new();
        for (index, car) in snapshot.cars.iter().enumerate() {
            if self.passes(car, filter) && self.contains_words(car, &words) {
                rows.push(index);
            } else if self.keeps_tick(car) && keep.contains(&car.id) {
                hidden.insert(car.id.clone());
            }
        }
        self.table.rows.set(rows);
        self.table.hidden_ticks.set(hidden);
    }

    /// Shows the vehicles and ticks some of them. Rows are reused and only changed cells are
    /// written, so nothing flickers.
    pub fn fill(&self, keep: &BTreeSet<String>) {
        let table = self.controls.list.table;
        self.table.filling.set(true);
        self.search(keep);
        let snapshot = self.table.snapshot.get();
        let rows = self.table.rows.get();
        let highlighted = self.table.highlighted.get();
        table.resize(rows.len());
        let mut has_new_colors = false;
        for (row, &index) in rows.iter().enumerate() {
            let car = &snapshot.cars[index];
            for (at, column) in Column::ALL.into_iter().enumerate() {
                table.set_cell(row, at, &self.cell_text(car, column));
            }
            let is_ticked = self.keeps_tick(car) && keep.contains(&car.id);
            if table.is_ticked(row) != is_ticked {
                table.tick(row, is_ticked);
            }
            let is_highlighted = highlighted.contains(&car.id);
            if table.is_selected(row) != is_highlighted {
                table.select(row, is_highlighted);
            }
            let is_held = self.held.with(|held| held.contains(&car.id));
            let look =
                car.lock as isize + 100 * isize::from(car.fresh) + 1000 * isize::from(is_held);
            if table.row_data(row) != look {
                table.set_row_data(row, look);
                has_new_colors = true;
            }
        }
        self.table.filling.set(false);
        if has_new_colors {
            table.invalidate();
        }
        self.show_ticks();
    }

    fn sort_mark(&self, column: Column) -> String {
        let sort = self.table.sort.get();
        let Some(at) = sort.iter().position(|key| key.column == column) else {
            return String::new();
        };
        let arrow = if sort[at].down { "↓" } else { "↑" };
        if sort.len() > 1 {
            format!("{arrow}{} ", at + 1)
        } else {
            format!("{arrow} ")
        }
    }

    pub fn show_headers(&self) {
        for (index, column) in Column::ALL.into_iter().enumerate() {
            // Room for the check box
            let room = if index == 0 { "       " } else { "" };
            let title = format!("{room}{}{}", self.sort_mark(column), t(column.title()));
            self.controls.list.table.set_column_title(index, &title);
        }
        let activity = &self.controls.activity;
        for (index, title) in ["Activity", "Vehicle", "Status"].into_iter().enumerate() {
            activity.table.set_column_title(index, t(title));
        }
        for (index, title) in ["Time", "Event"].into_iter().enumerate() {
            activity.log.set_column_title(index, t(title));
        }
    }

    /// The names of the filters.
    pub fn fill_filters(&self) {
        let filter = self.controls.list.filter;
        let selected = filter.selected().unwrap_or(0);
        filter.fill(FILTERS.map(|(_, name)| t(name)), selected);
    }

    /// Sorts marked vehicles by the chosen columns. The usual order decides between equal ones.
    fn sort(&self, cars: &mut Vec<Car>) {
        enum Value {
            Number(f64),
            Text(String),
        }
        sort_cars(cars);
        let sort = self.table.sort.get();
        if sort.is_empty() {
            return;
        }
        let value = |car: &Car, column| {
            sort_number(car, column)
                .map_or_else(|| Value::Text(self.cell_text(car, column)), Value::Number)
        };
        let mut keyed: Vec<(Vec<Value>, Car)> = std::mem::take(cars)
            .into_iter()
            .map(|car| {
                (
                    sort.iter().map(|key| value(&car, key.column)).collect(),
                    car,
                )
            })
            .collect();
        keyed.sort_by(|(a, _), (b, _)| {
            let compared = sort.iter().zip(a.iter().zip(b)).map(|(key, pair)| {
                let order = match pair {
                    (Value::Number(a), Value::Number(b)) => {
                        // Without a distance (garage): always at the end
                        if key.column == Column::Distance && (*a < 0.0) != (*b < 0.0) {
                            return b.total_cmp(a);
                        }
                        a.total_cmp(b)
                    }
                    (Value::Text(a), Value::Text(b)) => compare(a, b),
                    _ => Ordering::Equal,
                };
                if key.down { order.reverse() } else { order }
            });
            compared
                .into_iter()
                .find(|order| order.is_ne())
                .unwrap_or(Ordering::Equal)
        });
        *cars = keyed.into_iter().map(|(_, car)| car).collect();
        cars.sort_by_key(Car::is_for_sale);
    }

    /// Marks the vehicles that the player has locked and those in the sale queue.
    fn mark(&self, cars: &mut [Car]) {
        let locks = self.locks.get();
        for car in cars.iter_mut() {
            car.base_lock = car.lock;
            if let Some(lock) = locks.get(&car.id) {
                car.lock = lock;
            }
            if car.lock == Lock::Hard {
                car.base_lock = Lock::Hard;
            }
        }
        self.queue.update(|queue| queue.mark(cars));
    }

    /// Reads all vehicles. Returns false if that is not possible.
    pub fn refresh(&self, quiet: bool) -> bool {
        if !crate::app::is_in_game() {
            self.show_waiting();
            return false;
        }
        let keep = self.ticked();
        let Some(mut snapshot) = run_on_main(self.setup.take_snapshot) else {
            self.status(t(NOT_RESPONDING));
            return false;
        };
        self.mark(&mut snapshot.cars);
        self.sort(&mut snapshot.cars);
        self.table.snapshot.set(snapshot);
        self.poll.updated_at.set(Some(Instant::now()));
        self.fill(&keep);
        self.show_places();
        self.show_current();
        let snapshot = self.table.snapshot.get();
        if let Some(error) = &snapshot.error {
            log!("{error}");
            self.set_link(Link::NoSave);
            self.status(t(error.as_str()));
            return false;
        }
        self.set_link(Link::Ready);
        if !quiet {
            let free = snapshot.cars.iter().filter(|car| car.lock == Lock::Free);
            let garage = free.clone().filter(|car| car.garage).count();
            let mut text = tf(
                "{0} own vehicles, {1} of them editable ({2} in the garage).",
                &[&snapshot.cars.len(), &free.count(), &garage],
            );
            if !snapshot.dlc {
                text += t(" Sport and race parts are not available without the tuning DLC.");
            }
            self.status(&text);
        }
        true
    }

    fn is_mouse_over_table(&self) -> bool {
        let rect = self.controls.list.table.rect();
        // SAFETY: The rectangle is valid.
        self.main.is_foreground() && unsafe { PtInRect(&rect, cursor()) != 0 }
    }

    /// Shows new data from the running game. The order stays as it is while the mouse is over the
    /// table.
    pub fn live_update(&self, mut snapshot: Snapshot) {
        if snapshot.error.is_some() {
            return;
        }
        self.mark(&mut snapshot.cars);
        let keep = self.ticked();
        if self
            .poll
            .result_at
            .get()
            .is_some_and(|at| at.elapsed() > Duration::from_secs(60))
        {
            self.results.update(BTreeMap::clear);
            self.poll.result_at.set(None);
        }
        if self.is_mouse_over_table() {
            let old = self.table.snapshot.get();
            let places: BTreeMap<&str, usize> = old
                .cars
                .iter()
                .zip(0..)
                .map(|(car, at)| (car.id.as_str(), at))
                .collect();
            snapshot.cars.sort_by_key(|car| {
                let place = places.get(car.id.as_str()).copied();
                (car.is_for_sale(), place.unwrap_or(usize::MAX))
            });
        } else {
            self.sort(&mut snapshot.cars);
        }
        self.table.snapshot.set(snapshot);
        self.fill(&keep);
        self.show_places();
        self.show_current();
        self.show_tuning();
    }

    /// A click sorts by one column: ascending, descending, off. Shift+click does the same for one
    /// more column.
    pub fn sort_by(&self, column: usize, more: bool) {
        let Some(&column) = Column::ALL.get(column) else {
            return;
        };
        self.table.sort.update(|sort| {
            let at = sort.iter().position(|key| key.column == column);
            match at {
                Some(at) if more || sort.len() == 1 => {
                    if sort[at].down {
                        sort.remove(at);
                    } else {
                        sort[at].down = true;
                    }
                }
                _ => {
                    if !more {
                        sort.clear();
                    }
                    sort.push(SortKey {
                        column,
                        down: false,
                    });
                }
            }
        });
        let sort = self.table.sort.get();
        let titles: Vec<&str> = sort.iter().map(|key| key.column.title()).collect();
        let down: String = sort
            .iter()
            .map(|key| if key.down { '1' } else { '0' })
            .collect();
        self.settings.set("SortBy", titles.join("|"));
        self.settings
            .set("SortDown", if down.is_empty() { "0" } else { &down });
        let keep = self.ticked();
        let mut cars = self.table.snapshot.with(|snapshot| snapshot.cars.clone());
        self.sort(&mut cars);
        self.table.snapshot.update(|snapshot| snapshot.cars = cars);
        self.show_headers();
        self.fill(&keep);
    }

    /// The vehicles in the table that fit, together with the hidden ticks.
    fn with_hidden(&self, fits: impl Fn(&Car) -> bool) -> BTreeSet<String> {
        let snapshot = self.table.snapshot.get();
        let mut ids = BTreeSet::clone(&self.table.hidden_ticks.get());
        let cars = self.table.rows.get();
        let cars = cars.iter().map(|&index| &snapshot.cars[index]);
        ids.extend(cars.filter(|car| fits(car)).map(|car| car.id.clone()));
        ids
    }

    /// Ticks all vehicles in the table that can be edited, or none. The tow vehicles are left out
    /// here like everywhere else where "all" is meant.
    pub fn tick_all(&self, on: bool) {
        let hidden = self.table.hidden_ticks.get();
        let mut keep = BTreeSet::clone(&hidden);
        if on {
            let selling = self.selling_ids();
            keep = self.with_hidden(|car| is_meant(car, &selling));
            if keep.len() == hidden.len() {
                keep = self.with_hidden(has_ad);
            }
            self.set_scope(Scope::Ticked);
        }
        self.fill(&keep);
        if !self.is_busy() {
            self.status(&tf("{0} vehicles ticked.", &[&self.chosen().len()]));
        }
    }

    /// Shows a new ad right away, without reading all vehicles again.
    pub fn show_for_sale(&self, id: &str, price: f64) {
        self.table.snapshot.update(|snapshot| {
            if let Some(car) = snapshot.cars.iter_mut().find(|car| car.id == id) {
                car.base_lock = Lock::ForSale;
                if car.lock != Lock::ByUser {
                    car.lock = Lock::ForSale;
                }
                car.ad.price = price;
            }
        });
    }

    /// The choices that tick several vehicles at once, or the current one.
    pub fn tick_menu(&self) {
        #[derive(Clone, Copy)]
        enum Choice {
            Below(i32),
            Ask,
            Current,
        }
        let limit = self.settings.int("ConditionLimit", 100).clamp(1, 100);
        let below = |limit: i32| tf("Condition below {0} %", &[&limit]);
        let mut entries = vec![Entry::new(&below(100), Choice::Below(100), true)];
        if limit < 100 {
            entries.push(Entry::new(&below(limit), Choice::Below(limit), true));
        }
        entries.push(Entry::new(t("Condition below …"), Choice::Ask, true));
        entries.push(Entry::Line);
        let has_current = self.current_id().is_some();
        let current = t("Current/last vehicle");
        entries.push(Entry::new(current, Choice::Current, has_current));
        match self.show_menu(&entries) {
            Some(Choice::Below(limit)) => self.tick_worn(limit),
            Some(Choice::Ask) => {
                let text = t("Tick all vehicles with a condition below (in %):");
                let start = limit as u32;
                if let Some(limit) = self.ask_number(t("Condition"), text, start, 3) {
                    let limit = limit.clamp(1, 100) as i32;
                    self.settings.set("ConditionLimit", limit);
                    self.tick_worn(limit);
                }
            }
            Some(Choice::Current) => self.tick_current(),
            None => {}
        }
    }

    /// Ticks all vehicles in the table whose condition is below the limit.
    fn tick_worn(&self, limit: i32) {
        let least = f64::from(limit) / 100.0 - 1e-9;
        let selling = self.selling_ids();
        let keep = self.with_hidden(|car| is_meant(car, &selling) && car.condition < least);
        self.set_scope(Scope::Ticked);
        self.fill(&keep);
        if !self.is_busy() {
            let number = keep.len() - self.table.hidden_ticks.with(BTreeSet::len).min(keep.len());
            self.status(&tf(
                "{0} vehicles with a condition below {1} % ticked.",
                &[&number, &limit],
            ));
        }
    }

    /// Shows all vehicles again, without the search and the filter.
    pub fn show_all_rows(&self) {
        self.controls.list.filter.select(0);
        self.controls.list.search.set_text("");
        self.fill(&self.ticked());
    }

    /// Ticks and highlights the vehicle that the player sits in or sat in last. Other ticks stay.
    pub fn tick_current(&self) {
        let Some(id) = self.current_id() else {
            self.status(t(
                "No vehicle known yet. Get into the vehicle once while the trainer is running.",
            ));
            return;
        };
        if !self.refresh(true) {
            return;
        }
        let find = || {
            let rows = self.table.rows.with(Vec::len);
            (0..rows).find_map(|row| Some((row, self.table.car(row).filter(|car| car.id == id)?)))
        };
        let found = find().or_else(|| {
            self.show_all_rows();
            find()
        });
        let Some((row, car)) = found else {
            self.status(t("The last vehicle no longer exists in this save."));
            return;
        };
        let table = self.controls.list.table;
        table.select_none();
        table.focus_row(row);
        table.show_row(row);
        table.focus();
        if !self.is_tickable(&car) {
            self.refuse_tick(&car);
            return;
        }
        table.tick(row, true);
        self.set_scope(Scope::Ticked);
        self.status(&tf("{0} ticked.", &[&car.name]));
    }

    /// Remembers which vehicles are highlighted.
    pub fn keep_highlights(&self) {
        let rows = self.controls.list.table.selected_rows();
        let cars = rows.into_iter().filter_map(|row| self.table.car(row));
        self.table.highlighted.set(cars.map(|car| car.id).collect());
    }

    /// A click on a check box only changes ticks: with Shift, those of all rows between the last
    /// ticked one and this one. If they are like that already, it does the opposite. Everywhere
    /// else, Windows highlights the rows.
    fn on_click(&self, message: Message) -> Option<LRESULT> {
        let table = self.controls.list.table;
        let point = message.point();
        let (row, column) = table.hit_test(point)?;
        if column != 0 || point.x >= table.cell_rect(row, 0).left {
            return None;
        }
        let car = self.table.car(row)?;
        table.focus();
        let anchor = self.table.anchor.borrow().clone();
        let is_range = message.wparam as u32 & MK_SHIFT != 0;
        let mut from = row;
        let mut on = !table.is_ticked(row);
        if is_range {
            let rows = self.table.rows.with(Vec::len);
            let last =
                (0..rows).find(|&row| self.table.car(row).is_some_and(|car| car.id == anchor.id));
            from = last.unwrap_or(row);
        } else if !self.is_tickable(&car) {
            self.refuse_tick(&car);
            return Some(0);
        }
        let rows: Vec<usize> = (from.min(row)..=from.max(row))
            .filter(|&row| {
                let car = self.table.car(row);
                car.is_some_and(|car| self.is_tickable(&car))
            })
            .collect();
        if is_range {
            let is_done = rows.iter().all(|&row| table.is_ticked(row) == anchor.on);
            on = anchor.on != is_done;
        }
        self.table.filling.set(true);
        rows.iter().for_each(|&row| table.tick(row, on));
        self.table.filling.set(false);
        self.show_ticks();
        if on {
            self.set_scope(Scope::Ticked);
        }
        if !is_range {
            self.table.anchor.replace(Anchor { id: car.id, on });
        }
        Some(0)
    }

    pub fn refuse_tick(&self, car: &Car) {
        let text = t("This vehicle is not touched: ").to_owned() + &self.state_text(car);
        self.status(&text);
    }

    pub fn save_columns(&self) {
        let table = self.controls.list.table;
        let hidden = self.table.hidden.get();
        let widths: Vec<String> = (0..Column::ALL.len())
            .map(|index| {
                hidden
                    .get(&index)
                    .copied()
                    .unwrap_or_else(|| table.column_width(index))
            })
            .map(|width| width.to_string())
            .collect();
        self.settings.set("ColumnWidths", widths.join(","));
        self.settings.set(GAUGE_SHOWN, 1);
        let titles: Vec<&str> = hidden
            .keys()
            .map(|&index| Column::ALL[index].title())
            .collect();
        self.settings.set("HiddenColumns", titles.join("|"));
    }

    pub fn hide_saved_columns(&self) {
        let titles = if self.settings.text("ColumnWidths").is_empty() {
            HIDDEN_AT_FIRST.to_owned()
        } else {
            self.settings.text("HiddenColumns")
        };
        for column in Column::ALL {
            if titles.split('|').any(|title| title == column.title()) {
                self.show_column(column, false);
            }
        }
    }

    pub fn is_hidden(&self, column: Column) -> bool {
        self.table
            .hidden
            .with(|hidden| hidden.contains_key(&(column as usize)))
    }

    /// Shows or hides a column. It keeps its width.
    pub fn show_column(&self, column: Column, on: bool) {
        if self.is_hidden(column) != on {
            return;
        }
        let (table, index) = (self.controls.list.table, column as usize);
        if on {
            let width = self.table.hidden.update(|hidden| hidden.remove(&index));
            table.set_column_width(index, width.unwrap_or_else(|| self.s(column.width())));
        } else {
            let width = table.column_width(index);
            table.set_column_width(index, 0);
            self.table
                .hidden
                .update(|hidden| hidden.insert(index, width));
        }
        table.invalidate();
    }

    /// Hidden columns cannot be dragged open.
    fn keeps_hidden(&self, message: Message) -> bool {
        // SAFETY: The header of the table sends these structures with the notification.
        unsafe {
            let header = &*(message.lparam as *const NMHDR);
            if header.code != HDN_ITEMCHANGINGW {
                return false;
            }
            let change = &*(message.lparam as *const NMHEADERW);
            let Some(item) = change.pitem.as_ref() else {
                return false;
            };
            item.mask & HDI_WIDTH != 0
                && item.cxy > 0
                && self
                    .table
                    .hidden
                    .with(|hidden| hidden.contains_key(&(change.iItem as usize)))
        }
    }
}

/// The messages of the vehicle table.
pub fn on_vehicles(message: Message) -> Option<LRESULT> {
    if matches!(message.id, WM_LBUTTONDOWN | WM_LBUTTONDBLCLK) {
        return with_ui(|ui| ui.on_click(message)).flatten();
    }
    if message.id == WM_NOTIFY && with_ui(|ui| ui.keeps_hidden(message)) == Some(true) {
        return Some(1);
    }
    if message.id == WM_MOUSEMOVE {
        with_ui(|ui| ui.show_state_tip(message));
    }
    None
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn vehicles_being_sold_are_not_meant() {
        let car = |id: &str, lock, service| Car {
            id: id.to_owned(),
            lock,
            service,
            ..Car::default()
        };
        let selling = BTreeSet::from(["B2".to_owned()]);
        assert!(is_meant(&car("A1", Lock::Free, false), &selling));
        assert!(!is_meant(&car("B2", Lock::Free, false), &selling));
        assert!(!is_meant(&car("C3", Lock::Free, true), &selling));
        assert!(!is_meant(&car("D4", Lock::ForSale, false), &selling));
    }
}
