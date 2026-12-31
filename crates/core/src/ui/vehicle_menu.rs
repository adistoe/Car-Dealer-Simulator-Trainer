//! The right-click menu of the vehicle table: actions for the highlighted vehicles, and locks.

use std::ptr::null;

use windows_sys::Win32::Foundation::{COLORREF, RECT};
use windows_sys::Win32::Graphics::Gdi::{
    DT_LEFT, DT_NOPREFIX, DT_SINGLELINE, DT_VCENTER, ExcludeClipRect,
};
use windows_sys::Win32::UI::Controls::{DRAWITEMSTRUCT, MEASUREITEMSTRUCT, ODS_SELECTED};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    AppendMenuW, CreatePopupMenu, DestroyMenu, HMENU, MENUINFO, MF_GRAYED, MF_OWNERDRAW, MF_POPUP,
    MF_SEPARATOR, MIM_APPLYTOSUBMENUS, MIM_BACKGROUND, SetMenuInfo, TPM_NOANIMATION, TPM_RETURNCMD,
    TPM_RIGHTBUTTON, TrackPopupMenu,
};

use super::dialog::Suggested;
use super::format::number;
use super::window::WM_SHAPE_MENUS;
use super::{Ui, theme};
use crate::game::trophies::TrophyKind;
use crate::game::tuning::{Tuning, TuningColor};
use crate::game::types::{Car, Lock, Options, PartsMode, Place};
use crate::game::vehicles::{COLOR_CHOICES, COLORS};
use crate::game::wear::Wear;
use crate::jobs::{SaleMode, SaleTask, Task};
use crate::lang::{t, tf};
use crate::win::common_controls::{DarkMenus, round_corners};
use crate::win::gdi::{Canvas, Object, WindowCanvas, draw_edge, rgb, shrink};
use crate::win::window::{cursor, open_menus};

const ROW: i32 = 24;
const LINE: i32 = 9;
const EDGE: i32 = 4;
const MARGIN: i32 = 14;
/// Room for the arrow of a submenu
const ARROW: i32 = 16;
/// The square of a color with the space after it
const SAMPLE: i32 = 22;

#[derive(Clone, Copy)]
pub enum Choice {
    Teleport(Place),
    /// An index of `COLORS`
    /// `None` is a random color
    Paint(Option<usize>),
    Repair(Options),
    /// Asks for the number first
    Mileage,
    /// Undoes a repair
    Wear(Wear),
    /// Random parts of every kind
    Tune,
    /// Asks first
    ResetTuning,
    Photos,
    Sale(SaleMode),
    /// Asks first
    Remove,
    /// Asks first. For money or for a trophy
    Junk(Option<TrophyKind>),
    /// Locks or unlocks
    Lock(Option<Lock>),
    UnlockAll,
    Unqueue,
}

pub enum Entry<C = Choice> {
    /// `None` is gray
    Item(String, Option<C>),
    Title(String),
    /// Below the title: the player has locked the vehicle
    Warning(String, COLORREF),
    /// An index of `COLORS`
    Color(usize, C),
    Menu(String, Vec<Self>),
    Line,
}

impl<C> Entry<C> {
    pub fn new(text: &str, choice: C, is_usable: bool) -> Self {
        Self::Item(text.to_owned(), is_usable.then_some(choice))
    }

    /// `None` if the choice is not usable, for menus that leave such entries out.
    fn offer(text: &str, choice: C, is_usable: bool) -> Option<Self> {
        is_usable.then(|| Self::new(text, choice, true))
    }

    /// A menu, or nothing if it would be empty.
    fn menu(text: &str, entries: impl Iterator<Item = Self>) -> Option<Self> {
        let entries: Vec<Self> = entries.collect();
        (!entries.is_empty()).then(|| Self::Menu(text.to_owned(), entries))
    }
}

/// The repairs that the menu can do one by one.
fn repairs() -> [(&'static str, Options); 5] {
    let nothing = Options::NOTHING;
    [
        (
            "Fill the tank",
            Options {
                fuel: true,
                ..nothing
            },
        ),
        (
            "Repair (parts, exhaust, fluids, tires)",
            Options {
                repair: true,
                ..nothing
            },
        ),
        (
            "Bodywork and rust",
            Options {
                body: true,
                ..nothing
            },
        ),
        (
            "Wash and polish",
            Options {
                wash: true,
                ..nothing
            },
        ),
        (
            "Replace license plates",
            Options {
                plates: true,
                ..nothing
            },
        ),
    ]
}

/// The game's values are linear, those of the screen are not.
fn screen_color(color: [f32; 3]) -> COLORREF {
    let [r, g, b] = color.map(|part| (part.powf(1.0 / 2.2) * 255.0).round() as u8);
    rgb(r, g, b)
}

/// How an entry of the open menu is drawn.
#[derive(Clone)]
pub struct MenuRow {
    text: String,
    /// The square before the name of a color
    sample: Option<COLORREF>,
    /// Instead of the usual one
    text_color: Option<COLORREF>,
    kind: RowKind,
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum RowKind {
    /// Empty space at the top and the bottom
    Edge,
    Title,
    Item,
    Off,
    Menu,
    Line,
}

/// Builds a menu. The number of an entry is its place in `choices`, counted from 1, and its data
/// is the place in `rows`.
fn build<C: Copy>(entries: &[Entry<C>], choices: &mut Vec<C>, rows: &mut Vec<MenuRow>) -> HMENU {
    // SAFETY: The menus are new, and the data are only numbers.
    unsafe {
        let menu = CreatePopupMenu();
        let add = |text: &str, kind, flags, id, sample, rows: &mut Vec<MenuRow>| {
            AppendMenuW(menu, MF_OWNERDRAW | flags, id, rows.len() as *const u16);
            let text = text.to_owned();
            rows.push(MenuRow {
                text,
                sample,
                text_color: None,
                kind,
            });
        };
        add("", RowKind::Edge, MF_SEPARATOR, 0, None, rows);
        for entry in entries {
            let (mut sample, mut text_color) = (None, None);
            let (text, kind, flags, id) = match entry {
                Entry::Item(text, Some(choice)) => {
                    choices.push(*choice);
                    (text.as_str(), RowKind::Item, 0, choices.len())
                }
                &Entry::Color(color, choice) => {
                    sample = Some(screen_color(COLORS[color].rgb));
                    choices.push(choice);
                    (t(COLORS[color].name), RowKind::Item, 0, choices.len())
                }
                Entry::Title(text) => (text.as_str(), RowKind::Title, MF_GRAYED, 0),
                Entry::Warning(text, color) => {
                    text_color = Some(*color);
                    (text.as_str(), RowKind::Off, MF_GRAYED, 0)
                }
                Entry::Item(text, None) => (text.as_str(), RowKind::Off, MF_GRAYED, 0),
                Entry::Menu(text, entries) => {
                    let inner = build(entries, choices, rows);
                    (text.as_str(), RowKind::Menu, MF_POPUP, inner as usize)
                }
                Entry::Line => ("", RowKind::Line, MF_SEPARATOR, 0),
            };
            add(text, kind, flags, id, sample, rows);
            if let Some(row) = rows.last_mut() {
                row.text_color = text_color;
            }
        }
        add("", RowKind::Edge, MF_SEPARATOR, 0, None, rows);
        menu
    }
}

/// The name of a single vehicle, or how many there are.
fn names(cars: &[Car]) -> String {
    match cars {
        [car] => car.name.clone(),
        _ => tf("{0} vehicles", &[&cars.len()]),
    }
}

impl Ui {
    /// Right-click on a vehicle: does something with all highlighted ones, or locks and unlocks.
    pub fn vehicle_menu(&self, row: usize) {
        let Some(car) = self.table.car(row) else {
            return;
        };
        let rows = self.controls.list.table.selected_rows();
        let mut cars: Vec<Car> = rows
            .into_iter()
            .filter_map(|row| self.table.car(row))
            .collect();
        if !cars.iter().any(|other| other.id == car.id) {
            cars = vec![car.clone()];
        }
        let mut entries = self.action_entries(&cars);
        entries.push(Entry::Line);
        entries.extend(self.lock_entries(&car, &cars));
        let Some(choice) = self.show_menu(&entries) else {
            return;
        };
        let task = match choice {
            Choice::Teleport(place) => Some(Task::Teleport(place)),
            Choice::Paint(color) => Some(Task::Paint(color)),
            Choice::Repair(options) => Some(Task::Repair {
                options: Some(options),
                photos: false,
            }),
            Choice::Mileage => self.ask_mileage(&names(&cars)).map(|mileage| Task::Repair {
                options: Some(Options {
                    mileage: Some(mileage),
                    ..Options::NOTHING
                }),
                photos: false,
            }),
            Choice::Wear(wear) => Some(Task::Wear(wear)),
            Choice::Tune => Some(Task::Tune(Tuning::Everything, TuningColor::Keep)),
            Choice::ResetTuning => self.ask_reset_tuning(&cars),
            Choice::Photos => Some(Task::Repair {
                options: None,
                photos: true,
            }),
            Choice::Sale(SaleMode::Sell) => self.ask_sell(&cars),
            Choice::Sale(mode) => self.sale_task(mode).map(Task::Sale),
            Choice::Remove => self.ask_remove(&cars),
            Choice::Junk(trophy) => self.ask_junk(&cars, trophy),
            Choice::Lock(_) | Choice::UnlockAll | Choice::Unqueue => {
                self.change_lock(&car, &cars, choice);
                return;
            }
        };
        if let Some(task) = task {
            let ids: Vec<String> = cars.into_iter().map(|car| car.id).collect();
            self.start_for(&ids, task);
        }
    }

    /// Asks for a mileage; 0 is suggested.
    fn ask_mileage(&self, names: &str) -> Option<u32> {
        let text = tf("New mileage of {0} in km:", &[&names]);
        self.ask_number(t("Set mileage"), &text, 0, 6)
    }

    /// Asks before vehicles are sold at once.
    fn ask_sell(&self, cars: &[Car]) -> Option<Task> {
        let is_direct = cars.len() == 1;
        let new = cars.iter().filter(|car| self.can_trade(car, is_direct));
        let new = new.count();
        let ads: Vec<&Car> = cars
            .iter()
            .filter(|car| self.fits(car, true, is_direct))
            .collect();
        // Only new ads need a price.
        let mode = if new > 0 {
            SaleMode::New
        } else {
            SaleMode::Sell
        };
        let task = self.sale_task(mode)?;
        let question = match (cars, &ads[..]) {
            ([car], [ad]) if ad.ad.price > 0.0 => tf(
                "Sell {0} for {1} $? This cannot be undone.",
                &[&car.name, &number(ad.ad.price)],
            ),
            ([car], _) => tf(
                "Sell {0} at once? It gets an ad with the price chosen under «Put up for sale» and is sold for it. This cannot be undone.",
                &[&car.name],
            ),
            _ => tf(
                "Sell {0} vehicles at once? Those without an ad get one with the price chosen under «Put up for sale», the others are sold for the price in their ad. This cannot be undone.",
                &[&(new + ads.len())],
            ),
        };
        self.ask(t("Sell now"), &question, Suggested::No)
            .then_some(Task::Sale(SaleTask {
                mode: SaleMode::Sell,
                ..task
            }))
    }

    /// Asks before vehicles are removed.
    fn ask_remove(&self, cars: &[Car]) -> Option<Task> {
        let is_direct = cars.len() == 1;
        let meant = cars.iter().filter(|car| self.can_trade(car, is_direct));
        let meant: Vec<Car> = meant.cloned().collect();
        let question = tf(
            "Remove {0} from your save for good, together with everything in the trunk? You get no money for it, and this cannot be undone.",
            &[&names(&meant)],
        );
        self.ask(t("Remove for good"), &question, Suggested::No)
            .then_some(Task::Remove)
    }

    /// Asks before vehicles are scrapped.
    fn ask_junk(&self, cars: &[Car], trophy: Option<TrophyKind>) -> Option<Task> {
        let is_direct = cars.len() == 1;
        let meant = cars.iter().filter(|car| self.can_trade(car, is_direct));
        let meant: Vec<Car> = meant.cloned().collect();
        let question = match trophy {
            None => {
                let value: f64 = meant.iter().map(|car| car.value).sum();
                tf(
                    "Sell {0} to the junkyard for about {1} $, together with everything in the trunk? This cannot be undone.",
                    &[&names(&meant), &number(value)],
                )
            }
            Some(kind) => tf(
                "Scrap {0}, together with everything in the trunk, and put a trophy of each vehicle on the shelf ({1})? You get no money for it, and this cannot be undone.",
                &[&names(&meant), &t(kind.text())],
            ),
        };
        self.ask(t("Junkyard"), &question, Suggested::No)
            .then_some(Task::Junk(trophy))
    }

    /// Asks before the tuning parts are removed.
    fn ask_reset_tuning(&self, cars: &[Car]) -> Option<Task> {
        let is_direct = cars.len() == 1;
        let meant = cars.iter().filter(|car| self.can_trade(car, is_direct));
        let meant: Vec<Car> = meant.cloned().collect();
        let question = tf(
            "Remove all tuning parts from {0}? You get no money for them, and this cannot be undone.",
            &[&names(&meant)],
        );
        self.ask(t("Remove tuning"), &question, Suggested::No)
            .then_some(Task::ResetTuning)
    }

    /// Whether a vehicle without an ad can be sold or removed.
    fn can_trade(&self, car: &Car, is_direct: bool) -> bool {
        !car.service && self.fits(car, false, is_direct)
    }

    /// Only what is possible for at least one of the vehicles.
    fn action_entries(&self, cars: &[Car]) -> Vec<Entry> {
        let mut entries = vec![Entry::Title(names(cars))];
        entries.extend(self.lock_warning(cars));
        for group in self.action_groups(cars) {
            if !group.is_empty() {
                entries.push(Entry::Line);
                entries.extend(group);
            }
        }
        entries
    }

    fn action_groups(&self, cars: &[Car]) -> [Vec<Entry>; 4] {
        // Vehicles locked by the player are only changed one by one.
        let is_direct = cars.len() == 1;
        let editable: Vec<&Car> = cars
            .iter()
            .filter(|car| self.fits(car, false, is_direct))
            .collect();
        let is_editable = !editable.is_empty();
        let is_outside = editable.iter().any(|car| !car.garage);
        let can_trade = editable.iter().any(|car| !car.service);
        let is_for_sale = cars.iter().any(|car| self.fits(car, true, is_direct));

        let places = self.places.teleport.entries().into_iter();
        let places = places.filter_map(|(place, name)| {
            let fits = place != Place::POSITION || editable.len() == 1;
            Entry::offer(&name, Choice::Teleport(place), is_editable && fits)
        });
        let random = Entry::offer(t("Random"), Choice::Paint(None), is_editable);
        let colors = (0..COLOR_CHOICES)
            .filter(|_| is_editable)
            .map(|color| Entry::Color(color, Choice::Paint(Some(color))));
        let has_dlc = self.table.snapshot.with(|snapshot| snapshot.dlc);
        let parts = [
            ("Stock parts", PartsMode::Stock),
            ("Sport parts", PartsMode::Sport),
            ("Race parts", PartsMode::Race),
        ];
        let parts = parts.into_iter().filter_map(|(text, parts)| {
            let options = Options {
                parts,
                ..Options::NOTHING
            };
            let is_usable = is_editable && (has_dlc || !parts.needs_dlc());
            Entry::offer(t(text), Choice::Repair(options), is_usable)
        });
        let can_tune = has_dlc && editable.iter().any(|car| !car.garage && !car.service);
        let tuning = [
            ("Random parts of every kind", Choice::Tune),
            ("Remove all tuning …", Choice::ResetTuning),
        ];
        let tuning = tuning
            .into_iter()
            .filter_map(|(text, choice)| Entry::offer(t(text), choice, can_tune));
        let looks = [
            Entry::menu(t("Teleport to"), places),
            Entry::menu(t("Change color"), random.into_iter().chain(colors)),
            Entry::menu(t("Install parts"), parts),
            Entry::menu(t("Tuning"), tuning),
        ];

        let repairs = repairs().into_iter().filter_map(|(text, options)| {
            Entry::offer(t(text), Choice::Repair(options), is_editable)
        });
        let wears = Wear::ALL.into_iter().filter_map(|wear| {
            let is_usable = is_editable && (is_outside || !wear.is_paint());
            Entry::offer(t(wear.text()), Choice::Wear(wear), is_usable)
        });
        let care = [
            Entry::offer(t("Set mileage …"), Choice::Mileage, is_editable),
            Entry::menu(t("Undo care and repair"), wears),
            Entry::offer(t("Take photos"), Choice::Photos, is_outside),
        ];

        let sales = [
            ("Put up for sale", SaleMode::New, can_trade),
            ("Sell now …", SaleMode::Sell, can_trade || is_for_sale),
            ("Change ad", SaleMode::Edit, is_for_sale),
            ("Take off sale", SaleMode::Remove, is_for_sale),
        ];
        let sales = sales.into_iter().filter_map(|(text, mode, is_usable)| {
            Entry::offer(t(text), Choice::Sale(mode), is_usable)
        });
        let junk = std::iter::once(("Sell to the junkyard …", None))
            .chain(TrophyKind::ALL.map(|kind| (kind.text(), Some(kind))))
            .filter_map(|(text, trophy)| Entry::offer(t(text), Choice::Junk(trophy), can_trade));
        let remove = [
            Entry::menu(t("Junkyard"), junk),
            Entry::offer(t("Remove for good …"), Choice::Remove, can_trade),
        ];
        [
            looks.into_iter().flatten().collect(),
            repairs.chain(care.into_iter().flatten()).collect(),
            sales.collect(),
            remove.into_iter().flatten().collect(),
        ]
    }

    /// The vehicles whose lock set by the player fits.
    fn by_lock(&self, cars: &[Car], fits: impl Fn(Option<Lock>) -> bool) -> Vec<Car> {
        let locks = self.locks.get();
        let cars = cars.iter().filter(|car| fits(locks.get(&car.id)));
        cars.cloned().collect()
    }

    /// Says that the player has locked the vehicle, or that locked ones are left out.
    fn lock_warning(&self, cars: &[Car]) -> Option<Entry> {
        let locked = self.by_lock(cars, |lock| lock.is_some());
        let first = locked.first()?;
        let is_hard = self.locks.with(|locks| locks.get(&first.id)) == Some(Lock::Hard);
        Some(match cars {
            [_] if is_hard => {
                let text = t("Hard-locked by you, cannot be changed");
                Entry::Warning(text.to_owned(), theme::HARD)
            }
            [_] => Entry::Warning(t("Locked by you").to_owned(), theme::BY_USER),
            _ => {
                let text = tf("{0} locked by you, left out", &[&locked.len()]);
                Entry::Warning(text, theme::BY_USER)
            }
        })
    }

    fn lock_entries(&self, car: &Car, cars: &[Car]) -> Vec<Entry> {
        let free = self.by_lock(cars, |lock| lock.is_none());
        let not_hard = self.by_lock(cars, |lock| lock != Some(Lock::Hard));
        let locked = self.by_lock(cars, |lock| lock.is_some());
        let mut entries = Vec::new();
        if !free.is_empty() {
            let text = tf("Lock {0}", &[&names(&free)]);
            entries.push(Entry::new(&text, Choice::Lock(Some(Lock::ByUser)), true));
        }
        if !not_hard.is_empty() {
            let text = tf("Hard-lock {0}", &[&names(&not_hard)]);
            entries.push(Entry::new(&text, Choice::Lock(Some(Lock::Hard)), true));
        }
        if !locked.is_empty() {
            let text = tf("Unlock {0}", &[&names(&locked)]);
            entries.push(Entry::new(&text, Choice::Lock(None), true));
            if self.locks.with(|locks| locks.ids().len() > locked.len()) {
                let text = t("Unlock all vehicles");
                entries.push(Entry::new(text, Choice::UnlockAll, true));
            }
        }
        if self.queue.with(|queue| queue.places.contains_key(&car.id))
            && !self.held.with(|held| held.contains(&car.id))
        {
            let text = tf("Remove {0} from the sale queue", &[&car.name]);
            entries.push(Entry::new(&text, Choice::Unqueue, true));
        }
        entries
    }

    fn change_lock(&self, car: &Car, cars: &[Car], choice: Choice) {
        let text = match choice {
            Choice::Unqueue => {
                self.unqueue(&car.id);
                self.fill(&self.ticked());
                self.status(&tf("{0} is no longer in the sale queue.", &[&car.name]));
                return;
            }
            Choice::Lock(new) => {
                let cars = self.by_lock(cars, |old| match new {
                    Some(Lock::Hard) => old != new,
                    Some(_) => old.is_none(),
                    None => old.is_some(),
                });
                cars.iter().for_each(|car| self.lock(&car.id, new));
                let text = match (new, &cars[..]) {
                    (Some(Lock::Hard), [_]) => {
                        "{0} is hard-locked. The mod does not touch it until you unlock it."
                    }
                    (Some(Lock::Hard), _) => {
                        "{0} are hard-locked. The mod does not touch them until you unlock them."
                    }
                    (Some(_), [_]) => {
                        "{0} is locked. Only its right-click menu and «Current/last vehicle» still change it."
                    }
                    (Some(_), _) => {
                        "{0} are locked. Only their own right-click menu and «Current/last vehicle» still change them."
                    }
                    (None, [_]) => "{0} is unlocked.",
                    (None, _) => "{0} are unlocked.",
                };
                tf(text, &[&names(&cars)])
            }
            Choice::UnlockAll => {
                // Only those of this save
                for car in &self.table.snapshot.get().cars {
                    if self.locks.with(|locks| locks.get(&car.id).is_some()) {
                        self.lock(&car.id, None);
                    }
                }
                t("All vehicles are unlocked.").to_owned()
            }
            _ => return,
        };
        self.refresh(true);
        self.status(&text);
    }

    fn lock(&self, id: &str, lock: Option<Lock>) {
        self.locks
            .update(|locks| locks.set(&self.settings, id, lock));
        if lock.is_some() {
            self.unqueue(id);
            self.pending
                .update(|pending| pending.remove(&self.settings, id));
            self.drop_from_jobs(id);
        }
    }

    /// Shows a menu at the mouse position and returns the choice.
    pub fn show_menu<C: Copy>(&self, entries: &[Entry<C>]) -> Option<C> {
        let at = cursor();
        self.main.bring_to_front();
        let (mut choices, mut rows) = (Vec::new(), Vec::new());
        let menu = build(entries, &mut choices, &mut rows);
        self.menu_rows.set(rows);
        let _frame = DarkMenus::activate();
        let look = MENUINFO {
            cbSize: size_of::<MENUINFO>() as u32,
            fMask: MIM_BACKGROUND | MIM_APPLYTOSUBMENUS,
            hbrBack: self.theme.card.as_brush(),
            ..Default::default()
        };
        // SAFETY: The menu is valid until it is destroyed together with the menus in it, and the
        // brush lives longer.
        let chosen = unsafe {
            SetMenuInfo(menu, &look);
            let flags = TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NOANIMATION;
            let chosen = TrackPopupMenu(menu, flags, at.x, at.y, 0, self.main.0, null());
            DestroyMenu(menu);
            chosen
        };
        let index = usize::try_from(chosen).ok()?.checked_sub(1)?;
        choices.get(index).copied()
    }

    /// Gives the open menus the frame of the other windows.
    pub fn shape_menus(&self) {
        for menu in open_menus() {
            round_corners(menu);
            draw_edge(menu, theme::CARD);
        }
    }

    fn row_font(&self, kind: RowKind) -> &Object {
        if kind == RowKind::Title {
            &self.theme.bold
        } else {
            &self.theme.font
        }
    }

    pub fn measure_menu_row(&self, item: &mut MEASUREITEMSTRUCT) {
        let Some(row) = self.menu_rows.with(|rows| rows.get(item.itemData).cloned()) else {
            return;
        };
        let screen = WindowCanvas::new(self.main);
        let _font = screen.canvas.select(self.row_font(row.kind));
        let room = 2 * MARGIN + ARROW + row.sample.map_or(0, |_| SAMPLE);
        let width = screen.canvas.text_size(&row.text).cx + self.s(room);
        let height = match row.kind {
            RowKind::Edge => EDGE,
            RowKind::Line => LINE,
            _ => ROW,
        };
        (item.itemWidth, item.itemHeight) = (width as u32, self.s(height) as u32);
    }

    pub fn draw_menu_row(&self, item: &DRAWITEMSTRUCT) {
        let Some(row) = self.menu_rows.with(|rows| rows.get(item.itemData).cloned()) else {
            return;
        };
        let canvas = Canvas(item.hDC);
        let rect = item.rcItem;
        let middle = i32::midpoint(rect.top, rect.bottom);
        canvas.fill(rect, &self.theme.card);
        if row.kind == RowKind::Edge {
            // Later, because the menu still draws its frame.
            self.main.post(WM_SHAPE_MENUS, 0);
            return;
        }
        if row.kind == RowKind::Line {
            let line = RECT {
                top: middle,
                bottom: middle + 1,
                ..shrink(rect, self.s(MARGIN), 0)
            };
            canvas.fill_color(line, theme::BUTTON);
            return;
        }
        let is_usable = matches!(row.kind, RowKind::Item | RowKind::Menu);
        if item.itemState & ODS_SELECTED != 0 && is_usable {
            let mark = shrink(rect, self.s(4), self.s(1));
            canvas.smooth_box(mark, self.s(4), theme::BUTTON, None);
        }
        let mut area = shrink(rect, self.s(MARGIN), 0);
        if let Some(color) = row.sample {
            let half = self.s(6);
            let square = RECT {
                left: area.left,
                top: middle - half,
                right: area.left + 2 * half,
                bottom: middle + half,
            };
            canvas.smooth_box(square, self.s(3), color, Some((theme::BORDER, 1)));
            area.left += self.s(SAMPLE);
        }
        let _font = canvas.select(self.row_font(row.kind));
        canvas.set_transparent();
        canvas.set_text_color(row.text_color.unwrap_or(match row.kind {
            RowKind::Off => theme::TEXT_OFF,
            RowKind::Title => theme::MUTED,
            _ => theme::TEXT,
        }));
        let format = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
        canvas.text_in(area, &row.text, format);
        if row.kind == RowKind::Menu {
            self.draw_chevron(
                canvas,
                (rect.right - self.s(MARGIN), middle),
                false,
                theme::MUTED,
            );
            // Windows would draw its own black arrow over it.
            // SAFETY: Only changes what else is drawn for this row.
            unsafe { ExcludeClipRect(item.hDC, rect.left, rect.top, rect.right, rect.bottom) };
        }
    }
}
