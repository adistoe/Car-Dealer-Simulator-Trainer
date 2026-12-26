//! Places the controls.
//!
//! The window has two panels: the content, which scrolls if the window is too small, and the status
//! bar at the bottom. Controls get their places in `Arrangement`; nothing is placed when they are
//! created.

use std::cell::Cell;
use std::ptr::null_mut;

use windows_sys::Win32::Foundation::RECT;
use windows_sys::Win32::UI::Controls::SetScrollInfo;
use windows_sys::Win32::UI::WindowsAndMessaging::{
    BeginDeferWindowPos, DeferWindowPos, EndDeferWindowPos, HDWP, SB_VERT, SCROLLINFO,
    SET_WINDOW_POS_FLAGS, SIF_DISABLENOSCROLL, SIF_PAGE, SIF_POS, SIF_RANGE, SWP_HIDEWINDOW,
    SWP_NOACTIVATE, SWP_NOMOVE, SWP_NOSIZE, SWP_NOZORDER, SWP_SHOWWINDOW,
};

use super::Ui;
use super::sections::Section;
use super::state::State;
use crate::game::sale_ads::PriceRange;
use crate::settings::Settings;
use crate::win::gdi::WindowCanvas;
use crate::win::{Combo, Window};

/// Which vehicles the actions use.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Scope {
    Ticked,
    All,
    /// The vehicle the player sits in or sat in last
    Current,
}

impl Scope {
    pub const ALL: [Self; 3] = [Self::Ticked, Self::All, Self::Current];
}

/// A white area.
#[derive(Clone)]
pub struct Card {
    pub rect: RECT,
    /// The height of the title row
    pub head: i32,
    /// Dividers
    pub lines: Vec<i32>,
}

pub struct Layout {
    /// The unfolded sections
    pub open: [Cell<bool>; Section::COUNT],
    pub scope: Cell<Scope>,
    pub cards: State<Vec<Card>>,
    /// The height that the free spaces have got
    pub spaces_height: Cell<i32>,
    scroll: Cell<i32>,
    content_height: Cell<i32>,
    is_arranging: Cell<bool>,
}

impl Layout {
    pub fn load(settings: &Settings) -> Self {
        Self {
            open: Section::ALL
                .map(|section| Cell::new(settings.flag(&section.key(), section.starts_open()))),
            scope: Cell::new(Scope::ALL[settings.index("Scope", 0, 3)]),
            cards: State::default(),
            spaces_height: Cell::new(0),
            scroll: Cell::new(0),
            content_height: Cell::new(0),
            is_arranging: Cell::new(false),
        }
    }

    pub fn is_open(&self, section: Section) -> bool {
        self.open[section as usize].get()
    }
}

/// The sections from top to bottom.
const ORDER: [Section; Section::COUNT] = [
    Section::Activity,
    Section::Edit,
    Section::Sale,
    Section::Spawn,
    Section::Trade,
    Section::Deals,
    Section::Extras,
    Section::Items,
];

const MANY_CONTROLS: i32 = 200;

fn div_ceil(a: i32, b: i32) -> i32 {
    (a + b - 1) / b
}

/// Places everything for one width of the content, or only measures it. The functions for the parts
/// get the top of their part and return the bottom.
struct Arrangement<'a> {
    ui: &'a Ui,
    /// `None` only measures
    moves: Option<Cell<HDWP>>,
    /// The width of the panel
    panel: i32,
    /// The content of the cards
    left: i32,
    width: i32,
}

impl<'a> Arrangement<'a> {
    fn new(ui: &'a Ui, panel: i32, moves: Option<HDWP>) -> Self {
        let left = ui.s(16) + ui.s(20);
        let width = (panel - 2 * left).max(ui.s(600));
        Self {
            ui,
            moves: moves.map(Cell::new),
            panel,
            left,
            width,
        }
    }

    fn s(&self, size: i32) -> i32 {
        self.ui.s(size)
    }

    fn right(&self) -> i32 {
        self.left + self.width
    }

    fn defer(&self, window: Window, place: (i32, i32, i32, i32), flags: SET_WINDOW_POS_FLAGS) {
        let Some(moves) = self.moves.as_ref().filter(|moves| !moves.get().is_null()) else {
            return;
        };
        let (x, y, width, height) = place;
        let flags = flags | SWP_NOZORDER | SWP_NOACTIVATE;
        // SAFETY: The list of moves is valid until it is null.
        moves.set(unsafe {
            DeferWindowPos(
                moves.get(),
                window.0,
                null_mut(),
                x,
                y,
                width,
                height,
                flags,
            )
        });
    }

    fn put(&self, window: Window, x: i32, y: i32, width: i32, height: i32) {
        self.defer(window, (x, y, width, height), SWP_SHOWWINDOW);
    }

    /// The height of a drop-down list includes its open list.
    fn put_combo(&self, combo: Combo, x: i32, y: i32, width: i32, height: i32) {
        self.put(combo.0, x, y, width, self.s(height));
    }

    fn hide(&self, window: Window) {
        self.defer(
            window,
            (0, 0, 0, 0),
            SWP_NOMOVE | SWP_NOSIZE | SWP_HIDEWINDOW,
        );
    }

    /// Everything from top to bottom. Returns the height.
    fn arrange(&self, table_height: i32) -> i32 {
        let top = if self.moves.is_some() {
            -self.ui.layout.scroll.get()
        } else {
            0
        };
        let mut cards = Vec::new();
        let mut y = self.title_bar(top);
        y = self.vehicle_table(y, table_height, &mut cards);
        for section in ORDER {
            y = self.section(y, section, &mut cards);
        }
        if self.moves.is_some() {
            self.ui.layout.cards.set(cards);
        }
        y + self.s(4) - top
    }

    fn title_bar(&self, y: i32) -> i32 {
        let bar = &self.ui.controls.title;
        let margin = self.s(16);
        self.put(
            bar.title,
            margin + self.s(2),
            y + self.s(12),
            self.s(340),
            self.s(32),
        );
        self.put(
            bar.version,
            margin + self.s(3),
            y + self.s(44),
            self.s(240),
            self.s(18),
        );
        let mut x = self.panel - margin - self.s(116);
        self.put(bar.reload, x, y + self.s(20), self.s(116), self.s(34));
        x -= self.s(124);
        self.put(bar.diagnostics, x, y + self.s(20), self.s(116), self.s(34));
        x -= self.s(154);
        self.put(bar.reset, x, y + self.s(20), self.s(146), self.s(34));
        x -= self.s(180);
        self.put_combo(bar.language, x, y + self.s(24), self.s(172), 300);
        // No room for the label in a narrow window
        let label = if self.panel < self.s(1010) {
            0
        } else {
            self.s(90)
        };
        x -= label + self.s(6);
        self.put(bar.language_label, x, y + self.s(28), label, self.s(20));
        y + self.s(74)
    }

    /// The search, the filter and the button for unrepaired vehicles. They get a line of their own
    /// in a narrow window.
    fn table_filter(&self, y: i32, is_wide: bool) {
        let list = &self.ui.controls.list;
        let search = self.s(260).min(self.width / 3);
        let right = self.panel - self.left;
        let rest = if is_wide {
            self.s(326) + self.s(208)
        } else {
            0
        };
        let count = self.width - self.s(134) - search - self.s(60) - rest;
        self.put(
            list.count,
            self.left + self.s(134),
            y + self.s(17),
            count,
            self.s(20),
        );
        let (x, line) = if is_wide {
            (right - search - self.s(38) - self.s(518), y)
        } else {
            (self.left, y + self.s(38))
        };
        self.put(list.worn, x, line + self.s(10), self.s(176), self.s(30));
        self.put(
            list.limit_label,
            x + self.s(184),
            line + self.s(17),
            self.s(42),
            self.s(20),
        );
        self.put(
            list.limit,
            x + self.s(228),
            line + self.s(13),
            self.s(40),
            self.s(24),
        );
        self.put(
            list.limit_unit,
            x + self.s(272),
            line + self.s(17),
            self.s(16),
            self.s(20),
        );
        let filter = if is_wide {
            right - search - self.s(38) - self.s(208)
        } else {
            right - self.s(200)
        };
        self.put_combo(list.filter, filter, line + self.s(13), self.s(200), 300);
        self.put(
            list.search,
            right - search - self.s(38),
            y + self.s(13),
            search,
            self.s(24),
        );
        self.put(
            list.clear,
            right - self.s(32),
            y + self.s(10),
            self.s(32),
            self.s(30),
        );
    }

    fn vehicle_table(&self, y: i32, table_height: i32, cards: &mut Vec<Card>) -> i32 {
        let list = &self.ui.controls.list;
        let margin = self.s(16);
        let is_wide = self.width >= self.s(1180);
        let head = self.s(if is_wide { 50 } else { 88 });
        let screen = WindowCanvas::new(self.ui.content);
        let legend = self.ui.legend(screen.canvas, self.width, false);
        let spaces = self.ui.draw_spaces(screen.canvas, self.width, false);
        let top = y + head + spaces + self.s(18);
        let bottom = top + table_height;
        self.put(
            list.title,
            self.left,
            y + self.s(14),
            self.s(130),
            self.s(24),
        );
        self.table_filter(y, is_wide);
        self.put(
            list.spaces,
            self.left,
            y + head + self.s(9),
            self.width,
            spaces,
        );
        if self.moves.is_some() {
            self.ui.layout.spaces_height.set(spaces);
        }
        let rows = (table_height - legend - self.s(18)).max(self.s(40));
        self.put(
            *list.table,
            margin + 1,
            top,
            self.panel - 2 * margin - 2,
            rows,
        );
        self.put(
            list.legend,
            self.left,
            bottom - legend - self.s(8),
            self.width,
            legend,
        );
        let rect = RECT {
            left: margin,
            top: y,
            right: self.panel - margin,
            bottom,
        };
        cards.push(Card {
            rect,
            head,
            lines: Vec::new(),
        });
        bottom + self.s(14)
    }

    /// The heading of a section and, if it is open, its content.
    fn section(&self, y: i32, section: Section, cards: &mut Vec<Card>) -> i32 {
        let (head, margin) = (self.s(48), self.s(16));
        let title = self.ui.controls.heads[section as usize];
        self.put(
            title,
            margin + 1,
            y + 1,
            self.panel - 2 * margin - 2,
            head - 2,
        );
        let mut bottom = y + head;
        let mut lines = Vec::new();
        if self.ui.layout.is_open(section) {
            bottom = match section {
                Section::Edit => self.edit(bottom, &mut lines),
                Section::Trade => self.trade(bottom),
                Section::Deals => self.deals(bottom),
                Section::Extras => self.extras(bottom),
                Section::Sale => self.sale(bottom),
                Section::Spawn => self.spawn(bottom),
                Section::Items => self.items(bottom),
                Section::Activity => self.activity(bottom),
            };
        } else {
            for &control in &self.ui.controls.groups.sections[section as usize] {
                self.hide(control);
            }
        }
        let rect = RECT {
            left: margin,
            top: y,
            right: self.panel - margin,
            bottom,
        };
        cards.push(Card { rect, head, lines });
        bottom + self.s(12)
    }

    fn activity(&self, top: i32) -> i32 {
        let activity = &self.ui.controls.activity;
        let is_wide = self.width >= self.s(1180);
        let y = top + self.s(14);
        let height = self.s(190);
        let table = if is_wide {
            self.width * 62 / 100
        } else {
            self.width
        };
        let log = if is_wide {
            self.width - table - self.s(16)
        } else {
            self.width
        };
        self.put(*activity.table, self.left, y, table, height);
        let mut buttons = y + height + self.s(12);
        let mut x = self.left;
        for (button, width) in [
            (activity.drop, 220),
            (activity.first, 160),
            (activity.pause, 160),
        ] {
            self.put(button, x, buttons, self.s(width), self.s(34));
            x += self.s(width) + self.s(8);
        }
        if is_wide {
            self.put(
                *activity.log,
                self.left + table + self.s(16),
                y,
                log,
                height,
            );
        } else {
            self.put(
                *activity.log,
                self.left,
                buttons + self.s(46),
                self.width,
                self.s(130),
            );
            buttons += self.s(142);
        }
        if self.moves.is_some() {
            self.ui.size_activity_columns(table, log);
        }
        buttons + self.s(34) + self.s(18)
    }

    fn edit(&self, top: i32, lines: &mut Vec<i32>) -> i32 {
        let edit = &self.ui.controls.edit;
        let left = self.left;
        let y = top + self.s(16);
        self.put(
            edit.scope_label,
            left,
            y + self.s(8),
            self.s(120),
            self.s(20),
        );
        let (ticked, all) = (self.s(170), self.s(150));
        let rest = self.width - self.s(124) - ticked - all - self.s(16);
        let mut x = left + self.s(124);
        for (button, width) in
            edit.scope
                .into_iter()
                .zip([ticked, all, rest.min(self.s(400)).max(self.s(230))])
        {
            self.put(button, x, y, width, self.s(36));
            x += width + self.s(8);
        }

        // Three columns
        let titles = y + self.s(58);
        let gap = self.s(32);
        let first = (self.width * 46 / 100).max(self.s(410));
        let other = (self.width - first - 2 * gap) / 2;
        let (second_x, third_x) = (left + first + gap, left + first + other + 2 * gap);
        lines.extend([second_x - gap / 2, third_x - gap / 2]);
        self.put(edit.repair_title, left, titles, first, self.s(22));
        self.put(edit.teleport_title, second_x, titles, other, self.s(22));
        self.put(edit.paint_title, third_x, titles, other, self.s(22));

        let y = titles + self.s(32);
        let half = first / 2;
        let checks = [
            edit.wash,
            edit.repair,
            edit.body,
            edit.fuel,
            edit.plates,
            edit.mileage,
        ];
        for (check, index) in checks.into_iter().zip(0..) {
            let (x, line) = (left + (index % 2) * half, y + (index / 2) * self.s(28));
            self.put(check, x, line, half - self.s(8), self.s(24));
        }
        let parts = y + 3 * self.s(28) + self.s(8);
        self.put(
            edit.parts_label,
            left,
            parts + self.s(5),
            self.s(56),
            self.s(20),
        );
        self.put_combo(edit.parts, left + self.s(58), parts, half - self.s(70), 300);
        self.put(
            edit.photos,
            left + half,
            parts + self.s(2),
            half - self.s(8),
            self.s(24),
        );

        let buttons = parts + self.s(46);
        let button = |width: i32| self.s(210).min(width);
        self.put(edit.repair_now, left, buttons, button(first), self.s(38));
        self.put(edit.place_label, second_x, y, other, self.s(20));
        self.put_combo(edit.place, second_x, y + self.s(24), other, 420);
        self.put(
            edit.teleport_now,
            second_x,
            buttons,
            button(other),
            self.s(38),
        );
        self.put(edit.color_label, third_x, y, other, self.s(20));
        self.put_combo(edit.color, third_x, y + self.s(24), other, 560);
        self.put(edit.color_note, third_x, y + self.s(62), other, self.s(52));
        self.put(edit.paint_now, third_x, buttons, button(other), self.s(38));
        buttons + self.s(38) + self.s(22)
    }

    /// Returns where the last line of the showroom options starts.
    fn showroom(&self, mut y: i32) -> i32 {
        let show = &self.ui.controls.show;
        self.put(
            show.keep_full,
            self.left,
            y + self.s(2),
            self.s(300),
            self.s(24),
        );
        let mut x = self.left + self.s(312);
        if self.width < self.s(1240) {
            y += self.s(34);
            x = self.left;
        }
        for (label, combo, label_width, combo_width) in [
            (show.order_label, show.order, 82, 200),
            (show.model_label, show.model, 60, 210),
            (show.color_label, show.color, 50, 150),
        ] {
            let (label_width, combo_width) = (self.s(label_width), self.s(combo_width));
            if x + label_width + combo_width > self.right() {
                y += self.s(34);
                x = self.left;
            }
            self.put(label, x, y + self.s(4), label_width, self.s(20));
            self.put_combo(combo, x + label_width, y, combo_width, 420);
            x += label_width + combo_width + self.s(16);
        }
        y
    }

    fn sale(&self, top: i32) -> i32 {
        let (ads, sale) = (&self.ui.controls.ads, &self.ui.controls.sale);
        let mut y = top + self.s(14);
        self.put(ads.hint, self.left, y, self.width, self.s(20));
        y += self.s(32);
        self.put(
            ads.range_label,
            self.left,
            y + self.s(8),
            self.s(76),
            self.s(20),
        );
        self.put_combo(
            ads.range,
            self.left + self.s(80),
            y + self.s(4),
            self.s(300),
            300,
        );
        let range = ads.range.selected().map(|index| PriceRange::ALL[index]);
        if range == Some(PriceRange::Own) {
            let x = self.left + self.s(388);
            self.put(sale.price, x, y + self.s(4), self.s(110), self.s(24));
        } else {
            self.hide(sale.price);
        }
        let mut width = self.s(182);
        let mut x = self.left + self.s(514);
        if x + 4 * (width + self.s(8)) > self.right() + self.s(8) {
            y += self.s(42);
            x = self.left;
            width = width.min((self.width - self.s(24)) / 4);
        }
        for button in [sale.sell, sale.edit, sale.remove, sale.load] {
            self.put(button, x, y - self.s(2), width, self.s(36));
            x += width + self.s(8);
        }
        y += self.s(46);
        let checks = [
            ads.fixed,
            ads.leasing,
            ads.online,
            ads.warranty,
            ads.park,
            ads.photos,
        ];
        y = self.check_grid(&checks, y, 330, 28) + self.s(14);
        self.showroom(y) + self.s(30) + self.s(14)
    }

    /// Up to four check boxes per line. Returns the bottom.
    fn check_grid(&self, checks: &[Window], y: i32, width: i32, height: i32) -> i32 {
        let columns = (self.width / self.s(width)).clamp(1, 4);
        let column = self.width / columns;
        for (&check, index) in checks.iter().zip(0..) {
            let line = y + (index / columns) * self.s(height);
            let x = self.left + (index % columns) * column;
            self.put(check, x, line, column - self.s(12), self.s(24));
        }
        y + div_ceil(checks.len() as i32, columns) * self.s(height)
    }

    fn spawn(&self, top: i32) -> i32 {
        let spawn = &self.ui.controls.spawn;
        let mut y = top + self.s(14);
        let gap = self.s(16);
        let columns = if self.width >= self.s(1000) { 4 } else { 2 };
        let width = (self.width - (columns - 1) * gap) / columns;
        self.put(spawn.hint, self.left, y, self.width, self.s(20));
        y += self.s(30);
        for ((label, combo, height), index) in [
            (spawn.brand_label, spawn.brand, 420),
            (spawn.model_label, spawn.model, 420),
            (spawn.color_label, spawn.color, 560),
            (spawn.place_label, spawn.place, 420),
        ]
        .into_iter()
        .zip(0..)
        {
            let x = self.left + (index % columns) * (width + gap);
            let line = y + (index / columns) * self.s(60);
            self.put(label, x, line, width, self.s(20));
            self.put_combo(combo, x, line + self.s(22), width, height);
        }
        y += 4 / columns * self.s(60) + self.s(6);
        self.put(spawn.spawn_now, self.left, y, self.s(210), self.s(38));
        y + self.s(38) + self.s(18)
    }

    /// Automatic selling, in one line or two. Returns the bottom.
    fn auto_sell(&self, y: i32) -> i32 {
        let trade = &self.ui.controls.trade;
        let is_wide = self.width >= self.s(1180);
        let column = if is_wide { self.s(290) } else { self.width / 2 };
        let place = |index: i32| {
            if is_wide {
                (self.left + index * column, y)
            } else {
                (self.left + index % 2 * column, y + index / 2 * self.s(32))
            }
        };
        for (check, index) in [trade.sell_on_site, trade.sell_online].into_iter().zip(0..) {
            let (x, line) = place(index);
            self.put(check, x, line, column - self.s(10), self.s(24));
        }
        let (x, line) = place(2);
        self.put(
            trade.haggling_label,
            x,
            line + self.s(3),
            self.s(80),
            self.s(20),
        );
        self.put_combo(trade.haggling, x + self.s(82), line, self.s(190), 200);
        let (x, line) = place(3);
        self.put(
            trade.minimum_label,
            x,
            line + self.s(3),
            self.s(76),
            self.s(20),
        );
        self.put(trade.minimum, x + self.s(80), line, self.s(44), self.s(24));
        let unit = column - self.s(140);
        self.put(
            trade.minimum_unit,
            x + self.s(130),
            line + self.s(3),
            unit,
            self.s(20),
        );
        line + self.s(32)
    }

    fn trade(&self, top: i32) -> i32 {
        let trade = &self.ui.controls.trade;
        let left = self.left;
        let mut y = top + self.s(18);
        self.put(
            trade.talk_label,
            left,
            y + self.s(5),
            self.s(130),
            self.s(20),
        );
        self.put_combo(trade.talk, left + self.s(134), y, self.s(280), 300);
        self.put(
            trade.buying,
            left + self.s(434),
            y + self.s(2),
            self.s(110),
            self.s(24),
        );
        self.put(
            trade.selling,
            left + self.s(548),
            y + self.s(2),
            self.s(120),
            self.s(24),
        );
        if self.width > self.s(960) {
            let width = self.width - self.s(684);
            self.put(
                trade.talk_hint,
                left + self.s(684),
                y + self.s(5),
                width,
                self.s(20),
            );
        } else {
            self.hide(trade.talk_hint);
        }
        y = self.auto_sell(y + self.s(46));
        self.put(trade.sell_hint, left, y, self.width, self.s(20));
        y += self.s(36);
        self.put(trade.balance, left, y + self.s(7), self.s(250), self.s(20));
        self.put(
            trade.money,
            left + self.s(254),
            y + self.s(2),
            self.s(160),
            self.s(28),
        );
        self.put(
            trade.set_money,
            left + self.s(426),
            y,
            self.s(190),
            self.s(34),
        );
        y + self.s(34) + self.s(20)
    }

    fn deals(&self, top: i32) -> i32 {
        let deals = &self.ui.controls.deals;
        let columns = (self.width / self.s(490)).clamp(1, 3);
        let column = self.width / columns;
        let y = top + self.s(16);
        let place = |index: i32| {
            (
                self.left + (index % columns) * column,
                y + (index / columns) * self.s(42),
            )
        };
        for (deal, index) in deals.iter().zip(0..) {
            let (x, line) = place(index);
            self.put(deal.name, x, line + self.s(8), self.s(150), self.s(20));
            self.put(
                deal.time,
                x + self.s(152),
                line + self.s(8),
                self.s(124),
                self.s(20),
            );
            for (button, number) in deal.buttons.into_iter().zip(0..) {
                let x = x + self.s(280) + number * self.s(70);
                self.put(button, x, line, self.s(64), self.s(34));
            }
        }
        let number = deals.len() as i32;
        let (x, line) = place(number);
        self.put(
            self.ui.controls.hold,
            x,
            line + self.s(6),
            column - self.s(10),
            self.s(24),
        );
        y + div_ceil(number + 1, columns) * self.s(42) + self.s(10)
    }

    fn extras(&self, top: i32) -> i32 {
        let extras = &self.ui.controls.extras;
        let mut y = top + self.s(14);
        self.put(extras.hint, self.left, y, self.width, self.s(20));
        y += self.s(30);
        let checks = [
            extras.tablet,
            extras.trucks,
            extras.endless_fuel,
            extras.strong_wash,
            extras.full_speed,
            extras.odometer,
            extras.safes,
            extras.lockpicks,
            extras.unlock,
        ];
        y = self.check_grid(&checks, y, 360, 30) + self.s(10);
        let columns = if self.width >= self.s(1550) {
            5
        } else {
            (self.width / self.s(310)).clamp(1, 3)
        };
        let column = self.width / columns;
        for (times, index) in extras.times.iter().zip(0..) {
            let x = self.left + (index % columns) * column;
            let line = y + (index / columns) * self.s(42);
            self.put(times.label, x, line + self.s(8), self.s(124), self.s(20));
            self.put(
                times.sign,
                x + self.s(126),
                line + self.s(8),
                self.s(14),
                self.s(20),
            );
            self.put(
                times.minus,
                x + self.s(144),
                line + self.s(1),
                self.s(34),
                self.s(32),
            );
            self.put(
                times.field,
                x + self.s(182),
                line + self.s(3),
                self.s(50),
                self.s(28),
            );
            self.put(
                times.plus,
                x + self.s(236),
                line + self.s(1),
                self.s(34),
                self.s(32),
            );
        }
        y + div_ceil(extras.times.len() as i32, columns) * self.s(42) + self.s(8)
    }

    /// The fields for a new item. Returns where the last line starts.
    fn new_item(&self, mut y: i32) -> i32 {
        let items = &self.ui.controls.items;
        let left = self.left;
        self.put(
            items.item_label,
            left,
            y + self.s(8),
            self.s(120),
            self.s(20),
        );
        self.put_combo(
            items.kind,
            left + self.s(124),
            y + self.s(5),
            self.s(150),
            300,
        );
        self.put_combo(
            items.item,
            left + self.s(282),
            y + self.s(5),
            self.s(300),
            420,
        );
        let mut x = left + self.s(598);
        if self.width < self.s(1050) {
            y += self.s(42);
            x = left + self.s(124);
        }
        self.put(items.number_label, x, y + self.s(8), self.s(56), self.s(20));
        self.put(
            items.number,
            x + self.s(58),
            y + self.s(4),
            self.s(56),
            self.s(26),
        );
        x += self.s(130);
        self.put(
            items.condition_label,
            x,
            y + self.s(8),
            self.s(66),
            self.s(20),
        );
        self.put(
            items.condition,
            x + self.s(68),
            y + self.s(4),
            self.s(44),
            self.s(26),
        );
        self.put(
            items.condition_unit,
            x + self.s(116),
            y + self.s(8),
            self.s(16),
            self.s(20),
        );
        self.put(items.add, x + self.s(144), y, self.s(150), self.s(34));
        y
    }

    fn items(&self, top: i32) -> i32 {
        let items = &self.ui.controls.items;
        let left = self.left;
        let mut y = top + self.s(14);
        for (button, index) in items.stores.into_iter().zip(0..) {
            self.put(
                button,
                left + index * self.s(138),
                y,
                self.s(130),
                self.s(34),
            );
        }
        self.put(
            items.search,
            left + self.s(292),
            y + self.s(5),
            self.s(240),
            self.s(24),
        );
        let count = self.width - self.s(548);
        self.put(
            items.count,
            left + self.s(548),
            y + self.s(8),
            count,
            self.s(20),
        );
        y += self.s(42);
        self.put(items.hint, left, y, self.width, self.s(20));
        y += self.s(26);
        self.put(*items.table, left, y, self.width, self.s(360));
        if self.moves.is_some() {
            self.ui.size_item_columns(self.width);
        }
        self.new_item(y + self.s(374)) + self.s(34) + self.s(18)
    }
}

impl Ui {
    /// The status shares its line with the progress of a job.
    pub fn arrange_bar(&self) {
        let bar = &self.controls.bar;
        let width = self.main.client_rect().right;
        let progress = if self.is_busy() { self.s(350) } else { 0 };
        let status = (width - self.s(36) - progress).max(self.s(100));
        bar.status
            .move_to(self.s(18), self.s(14), status, self.s(20));
        bar.progress
            .move_to(width - self.s(350), self.s(17), self.s(220), self.s(12));
        bar.cancel
            .move_to(width - self.s(120), self.s(7), self.s(104), self.s(32));
    }

    pub fn arrange(&self) {
        if self.layout.is_arranging.replace(true) {
            return;
        }
        let window = self.main.client_rect();
        let bar = self.s(46);
        self.bar.move_to(0, window.bottom - bar, window.right, bar);
        self.content
            .move_to(0, 0, window.right, (window.bottom - bar).max(0));
        self.arrange_bar();
        let mut table_height = 0;
        // The scroll bar takes width, so measure again once it shows.
        for _ in 0..2 {
            let content = self.content.client_rect();
            let fixed = Arrangement::new(self, content.right, None).arrange(0);
            table_height = (content.bottom - fixed).max(self.s(260));
            self.set_scroll_bar(fixed + table_height, content.bottom);
        }
        // SAFETY: The list is passed on through every call and ended once.
        unsafe {
            let moves = BeginDeferWindowPos(MANY_CONTROLS);
            let arrangement = Arrangement::new(self, self.content.client_rect().right, Some(moves));
            arrangement.arrange(table_height);
            let moves = arrangement.moves.map_or(null_mut(), Cell::into_inner);
            if !moves.is_null() {
                EndDeferWindowPos(moves);
            }
        }
        self.content.redraw_all(0);
        self.layout.is_arranging.set(false);
    }

    fn set_scroll_bar(&self, total: i32, visible: i32) {
        self.layout.content_height.set(total);
        let position = self.layout.scroll.get().clamp(0, (total - visible).max(0));
        self.layout.scroll.set(position);
        let always = if total > visible {
            SIF_DISABLENOSCROLL
        } else {
            0
        };
        let info = SCROLLINFO {
            cbSize: size_of::<SCROLLINFO>() as u32,
            fMask: SIF_RANGE | SIF_PAGE | SIF_POS | always,
            nMax: total - 1,
            nPage: visible.max(1) as u32,
            nPos: position,
            ..Default::default()
        };
        // SAFETY: The structure is complete.
        unsafe { SetScrollInfo(self.content.0, SB_VERT, &info, 1) };
    }

    pub fn scroll_position(&self) -> i32 {
        self.layout.scroll.get()
    }

    pub fn scroll_to(&self, position: i32) {
        let most = self.layout.content_height.get() - self.content.client_rect().bottom;
        let position = position.min(most).max(0);
        if self.layout.scroll.replace(position) != position {
            self.arrange();
        }
    }
}
