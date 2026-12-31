//! Places the controls.
//!
//! The window has two panels: the content, which scrolls if the window is too small, and the status
//! bar at the bottom. Controls get their places in `Arrangement`; nothing is placed when they are
//! created.

use std::cell::{Cell, RefCell};
use std::ptr::null_mut;

use windows_sys::Win32::Foundation::RECT;
use windows_sys::Win32::UI::Controls::SetScrollInfo;
use windows_sys::Win32::UI::WindowsAndMessaging::{
    BeginDeferWindowPos, DeferWindowPos, EndDeferWindowPos, HDWP, SB_VERT, SCROLLINFO,
    SET_WINDOW_POS_FLAGS, SIF_DISABLENOSCROLL, SIF_PAGE, SIF_POS, SIF_RANGE, SWP_HIDEWINDOW,
    SWP_NOACTIVATE, SWP_NOMOVE, SWP_NOSIZE, SWP_NOZORDER, SWP_SHOWWINDOW,
};

use super::Ui;
use super::fields::FieldBox;
use super::sections::Section;
use super::state::State;
use super::trading::times_of;
use crate::game::sale_ads::PriceRange;
use crate::lang::t;
use crate::settings::Settings;
use crate::win::gdi::{WindowCanvas, draw_at_once};
use crate::win::{Combo, List, Window};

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

/// An area with a title.
#[derive(Clone)]
pub struct Card {
    pub rect: RECT,
    /// The height of the title row
    pub head: i32,
}

pub struct Layout {
    /// The unfolded sections
    pub open: [Cell<bool>; Section::COUNT],
    pub scope: Cell<Scope>,
    pub cards: State<Vec<Card>>,
    pub boxes: State<Vec<FieldBox>>,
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
            boxes: State::default(),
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
    Section::Edit,
    Section::Tuning,
    Section::Sale,
    Section::Spawn,
    Section::Trade,
    Section::Deals,
    Section::Business,
    Section::Driving,
    Section::Extras,
    Section::Time,
    Section::Items,
    Section::Activity,
];

const MANY_CONTROLS: i32 = 200;

// Sizes in pixels at 100 %
/// Around the cards
const MARGIN: i32 = 10;
/// Between two cards
const CARD_GAP: i32 = 6;
/// Above and below the content of a card
const ABOVE: i32 = 2;
const BELOW: i32 = 10;
/// Before the first field of a line
const LABEL: i32 = 90;
/// The least width of the options for ads
const SALE_CHECK: i32 = 330;
/// The height of a button
const ROW: i32 = 26;
/// From one row of controls to the next
const LINE: i32 = 30;
/// From one check box to the next
const CHECK: i32 = 22;
const TEXT: i32 = 18;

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
    boxes: RefCell<Vec<FieldBox>>,
}

impl<'a> Arrangement<'a> {
    fn new(ui: &'a Ui, panel: i32, moves: Option<HDWP>) -> Self {
        let left = ui.s(MARGIN) + ui.s(12);
        let width = (panel - 2 * left).max(ui.s(600));
        Self {
            ui,
            moves: moves.map(Cell::new),
            panel,
            left,
            width,
            boxes: RefCell::default(),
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

    /// A button in a row that starts at `y`.
    fn button(&self, window: Window, x: i32, y: i32, width: i32) {
        self.put(window, x, y, width, self.s(ROW));
    }

    /// A text in a row that starts at `y`.
    fn text(&self, window: Window, x: i32, y: i32, width: i32) {
        self.put(window, x, y + self.s(5), width, self.s(TEXT));
    }

    /// A check box in a row that starts at `y`.
    fn check(&self, window: Window, x: i32, y: i32, width: i32) {
        self.put(window, x, y + self.s(3), width, self.s(20));
    }

    /// An input field in a row that starts at `y`.
    fn field(&self, window: Window, x: i32, y: i32, width: i32) {
        self.place_box(window, (x, y, width, self.s(ROW)), false);
        let margin = self.s(if width < self.s(60) { 4 } else { 9 });
        self.put(
            window,
            x + margin,
            y + self.s(5),
            width - 2 * margin,
            self.s(16),
        );
    }

    /// A table inside a card. Returns the width of its rows.
    fn table(&self, table: List, x: i32, y: i32, width: i32, height: i32) -> i32 {
        self.place_box(*table, (x, y, width, height), true);
        let margin = self.s(4);
        let inner = width - 2 * margin;
        self.put(*table, x + margin, y + margin, inner, height - 2 * margin);
        inner
    }

    /// The buttons of a choice, side by side on a darker area.
    fn choice(&self, buttons: &[(Window, i32)], left: i32, y: i32) {
        let margin = self.s(2);
        let width = buttons.iter().map(|(_, width)| width).sum();
        self.place_box(buttons[0].0, (left, y, width, self.s(ROW)), true);
        let mut x = left;
        for &(button, width) in buttons {
            let height = self.s(ROW) - 2 * margin;
            self.put(button, x + margin, y + margin, width - 2 * margin, height);
            x += width;
        }
    }

    fn place_box(&self, window: Window, place: (i32, i32, i32, i32), is_well: bool) {
        let (left, top, width, height) = place;
        let rect = RECT {
            left,
            top,
            right: left + width,
            bottom: top + height,
        };
        self.boxes.borrow_mut().push(FieldBox {
            window,
            rect,
            is_well,
        });
    }

    /// A drop-down list in a row that starts at `y`. The height includes the open list.
    fn combo(&self, combo: Combo, x: i32, y: i32, width: i32, height: i32) {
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
            self.ui.layout.boxes.set(self.boxes.take());
        }
        y + self.s(2) - top
    }

    fn title_bar(&self, top: i32) -> i32 {
        let bar = &self.ui.controls.title;
        let margin = self.s(MARGIN);
        let y = top + self.s(6);
        let title = {
            let screen = WindowCanvas::new(self.ui.content);
            let _font = screen.canvas.select(&self.ui.theme.title);
            screen.canvas.text_size(&bar.title.text()).cx + self.s(4)
        };
        self.put(bar.title, margin + self.s(2), y, title, self.s(ROW));
        let version = margin + title + self.s(8);
        self.put(
            bar.version,
            version,
            y + self.s(7),
            self.s(44),
            self.s(TEXT),
        );
        self.button(bar.shop, version + self.s(45), y, self.s(130));
        let mut x = self.panel - margin;
        for (button, width) in [(bar.reload, 96), (bar.diagnostics, 100), (bar.reset, 140)] {
            x -= self.s(width);
            self.button(button, x, y, self.s(width));
            x -= self.s(6);
        }
        x -= self.s(140);
        self.combo(bar.language, x, y, self.s(140), 300);
        // No room for the label in a narrow window
        let label = if self.panel < self.s(1010) {
            0
        } else {
            self.s(80)
        };
        x -= label + self.s(6);
        self.text(bar.language_label, x, y, label);
        y + self.s(ROW + 6)
    }

    /// The search, the filter and the buttons that tick vehicles. They get a line of their own
    /// in a narrow window.
    fn table_filter(&self, y: i32, is_wide: bool) {
        let list = &self.ui.controls.list;
        let title = self.s(110);
        let clear = self.right() - self.s(ROW);
        let search_width = self.s(220);
        let search = clear - self.s(6) - search_width;
        self.button(list.clear, clear, y, self.s(ROW));
        self.field(list.search, search, y, search_width);

        let filter_width = self.s(180);
        let (x, line, filter) = if is_wide {
            let filter = search - self.s(8) - filter_width;
            (filter - self.s(452), y, filter)
        } else {
            let line = y + self.s(LINE);
            (self.left, line, self.right() - filter_width)
        };
        self.combo(list.filter, filter, line, filter_width, 300);
        self.button(list.worn, x, line, self.s(160));
        self.text(list.limit_label, x + self.s(168), line, self.s(42));
        self.field(list.limit, x + self.s(212), line, self.s(40));
        self.text(list.limit_unit, x + self.s(256), line, self.s(16));
        self.button(list.tick_current, x + self.s(284), line, self.s(160));

        let end = if is_wide { x } else { search };
        let count = end - self.s(8) - self.left - title;
        self.text(list.count, self.left + title, y, count);
    }

    fn vehicle_table(&self, y: i32, table_height: i32, cards: &mut Vec<Card>) -> i32 {
        let list = &self.ui.controls.list;
        let margin = self.s(MARGIN);
        let is_wide = self.width >= self.s(1350);
        let head = self.s(if is_wide { 36 } else { 36 + LINE });
        let screen = WindowCanvas::new(self.ui.content);
        let legend = self.ui.legend(screen.canvas, self.width, false);
        let spaces = self.ui.draw_spaces(screen.canvas, self.width, false);
        let top = y + head + spaces + self.s(8);
        let bottom = top + table_height;
        self.put(
            list.title,
            self.left,
            y + self.s(7),
            self.s(110),
            self.s(22),
        );
        self.table_filter(y + self.s(5), is_wide);
        self.put(
            list.spaces,
            self.left,
            y + head + self.s(4),
            self.width,
            spaces,
        );
        if self.moves.is_some() {
            self.ui.layout.spaces_height.set(spaces);
        }
        let rows = (table_height - legend - self.s(8)).max(self.s(40));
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
            bottom - legend - self.s(4),
            self.width,
            legend,
        );
        let bottom = self.scope(bottom + self.s(4)) + self.s(BELOW);
        let rect = RECT {
            left: margin,
            top: y,
            right: self.panel - margin,
            bottom,
        };
        cards.push(Card { rect, head });
        bottom + self.s(CARD_GAP)
    }

    /// Which vehicles the sections below use.
    fn scope(&self, y: i32) -> i32 {
        let list = &self.ui.controls.list;
        let label = self.s(LABEL);
        self.text(list.scope_label, self.left, y, label);
        let (ticked, all) = (self.s(150), self.s(130));
        let rest = self.width - label - ticked - all;
        let widths = [ticked, all, rest.min(self.s(360))];
        let buttons: Vec<_> = list.scope.into_iter().zip(widths).collect();
        self.choice(&buttons, self.left + label, y);
        y + self.s(ROW)
    }

    /// The heading of a section and, if it is open, its content.
    fn section(&self, y: i32, section: Section, cards: &mut Vec<Card>) -> i32 {
        let (head, margin) = (self.s(30), self.s(MARGIN));
        let title = self.ui.controls.heads[section as usize];
        self.put(
            title,
            margin + 1,
            y + 1,
            self.panel - 2 * margin - 2,
            head - 2,
        );
        let mut bottom = y + head;
        if self.ui.is_section_open(section) {
            let top = bottom + self.s(ABOVE);
            let end = match section {
                Section::Edit => self.edit(top),
                Section::Trade => self.trade(top),
                Section::Deals => self.deals(top),
                Section::Extras => self.extras(top),
                Section::Business | Section::Driving => self.options(top, section),
                Section::Sale => self.sale(top),
                Section::Spawn => self.spawn(top),
                Section::Items => self.items(top),
                Section::Activity => self.activity(top),
                Section::Tuning => self.tuning(top),
                Section::Time => self.clock(top),
            };
            bottom = end + self.s(BELOW);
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
        cards.push(Card { rect, head });
        bottom + self.s(CARD_GAP)
    }

    fn activity(&self, y: i32) -> i32 {
        let activity = &self.ui.controls.activity;
        let is_wide = self.width >= self.s(1180);
        let height = self.s(if is_wide { 156 } else { 124 });
        let gap = self.s(12);
        let table = if is_wide {
            self.width * 62 / 100
        } else {
            self.width
        };
        let rows = self.table(activity.table, self.left, y, table, height);
        // The log is next to the table, or below it.
        let (x, top, log, height) = if is_wide {
            let x = self.left + table + gap;
            (x, y, self.width - table - gap, height)
        } else {
            let top = y + height + self.s(6);
            (self.left, top, self.width, self.s(110))
        };
        let log = self.table(activity.log, x, top, log, height);
        if self.moves.is_some() {
            self.ui.size_activity_columns(rows, log);
        }
        top + height
    }

    fn edit(&self, y: i32) -> i32 {
        let edit = &self.ui.controls.edit;
        let left = self.left;
        // Three columns, each with its button at the bottom right
        let titles = y;
        let gap = self.s(24);
        let first = (self.width * 46 / 100).max(self.s(410));
        let other = (self.width - first - 2 * gap) / 2;
        let (second_x, third_x) = (left + first + gap, left + first + other + 2 * gap);
        self.put(edit.repair_title, left, titles, first, self.s(TEXT));
        self.put(edit.teleport_title, second_x, titles, other, self.s(TEXT));
        self.put(edit.paint_title, third_x, titles, other, self.s(TEXT));

        let y = titles + self.s(20);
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
            let (x, line) = (left + index % 2 * half, y + index / 2 * self.s(CHECK));
            self.check(check, x, line, half - self.s(8));
        }
        let parts = y + self.s(3 * CHECK + 4);
        // In a narrow window, the buttons and the labels of the lists get lines of their own.
        let is_wide = first >= self.s(600);
        let label = self.s(if is_wide { LABEL } else { 48 });
        self.text(edit.parts_label, left, parts, label);
        self.combo(
            edit.parts,
            left + label,
            parts,
            half - label - self.s(12),
            300,
        );
        let button = self.s(150);
        let (buttons, photos) = if is_wide {
            (parts, half - button - self.s(8))
        } else {
            (parts + self.s(LINE), half - self.s(8))
        };
        self.check(edit.photos, left + half, parts, photos);
        let (list_x, list_y) = if is_wide {
            (self.s(84), y)
        } else {
            (0, y + self.s(20))
        };
        let label = if is_wide { list_x } else { other };
        let note = list_y + self.s(LINE);
        self.text(edit.place_label, second_x, y, label);
        self.combo(edit.place, second_x + list_x, list_y, other - list_x, 420);
        self.text(edit.color_label, third_x, y, label);
        self.combo(edit.color, third_x + list_x, list_y, other - list_x, 560);
        self.put(edit.color_note, third_x, note, other, buttons - note);
        for (window, right) in [
            (edit.repair_now, left + first),
            (edit.teleport_now, second_x + other),
            (edit.paint_now, third_x + other),
        ] {
            self.button(window, right - button, buttons, button);
        }
        buttons + self.s(ROW)
    }

    /// The lists stand below the columns of the check boxes if there is room. Returns the bottom.
    fn showroom(&self, mut y: i32) -> i32 {
        let show = &self.ui.controls.show;
        let (columns, column) = self.check_columns(SALE_CHECK);
        self.check(show.keep_full, self.left, y, column - self.s(12));
        let (first, column) = if columns == 4 {
            (1, column)
        } else {
            y += self.s(LINE);
            (0, self.width / 3)
        };
        let label = self.s(58);
        for ((text, combo), index) in [
            (show.order_label, show.order),
            (show.model_label, show.model),
            (show.color_label, show.color),
        ]
        .into_iter()
        .zip(first..)
        {
            let x = self.left + index * column;
            let width = (column - label - self.s(12)).min(self.s(250));
            self.text(text, x, y, label);
            self.combo(combo, x + label, y, width, 420);
        }
        y + self.s(ROW)
    }

    fn sale(&self, mut y: i32) -> i32 {
        let (ads, sale) = (&self.ui.controls.ads, &self.ui.controls.sale);
        y = self.hint(ads.hint, y);
        let range_x = self.left + self.s(LABEL);
        self.text(ads.range_label, self.left, y, self.s(LABEL));
        self.combo(ads.range, range_x, y, self.s(260), 300);
        let range = ads.range.selected().map(|index| PriceRange::ALL[index]);
        let price_x = range_x + self.s(268);
        if range == Some(PriceRange::Own) {
            self.field(sale.price, price_x, y, self.s(100));
        } else {
            self.hide(sale.price);
        }
        // The main button is at the right, like in the section above.
        let gap = self.s(6);
        let buttons = [
            (sale.load, 140),
            (sale.remove, 140),
            (sale.edit, 140),
            (sale.sell_front, 260),
            (sale.sell, 150),
        ];
        let all = self.s(830) + 4 * gap;
        let mut x = self.right() - all;
        if x < price_x + self.s(116) {
            y += self.s(LINE);
        }
        for (button, width) in buttons {
            let width = self.s(width);
            self.button(button, x, y, width);
            x += width + gap;
        }
        let checks = [ads.fixed, ads.leasing, ads.online, ads.warranty];
        y = self.check_grid(&checks, y + self.s(LINE), SALE_CHECK);
        self.showroom(y + self.s(4))
    }

    /// A line of explanation. Returns the bottom.
    fn hint(&self, window: Window, y: i32) -> i32 {
        self.put(window, self.left, y, self.width, self.s(TEXT));
        y + self.s(TEXT + 4)
    }

    /// How many columns of check boxes there are, and their width.
    fn check_columns(&self, width: i32) -> (i32, i32) {
        let columns = (self.width / self.s(width)).clamp(1, 4);
        (columns, self.width / columns)
    }

    /// Up to four check boxes per line. Returns the bottom.
    fn check_grid(&self, checks: &[Window], y: i32, width: i32) -> i32 {
        let (columns, column) = self.check_columns(width);
        for (&check, index) in checks.iter().zip(0..) {
            let line = y + index / columns * self.s(CHECK);
            let x = self.left + index % columns * column;
            self.check(check, x, line, column - self.s(12));
        }
        y + div_ceil(checks.len() as i32, columns) * self.s(CHECK)
    }

    fn spawn(&self, mut y: i32) -> i32 {
        let spawn = &self.ui.controls.spawn;
        let gap = self.s(12);
        let button = self.s(150);
        let is_wide = self.width >= self.s(1000);
        // In a wide window, the button is in the line of the lists.
        let (columns, lists) = if is_wide {
            (4, self.width - button - gap)
        } else {
            (2, self.width)
        };
        let width = (lists - (columns - 1) * gap) / columns;
        y = self.hint(spawn.hint, y);
        for ((label, combo, height), index) in [
            (spawn.brand_label, spawn.brand, 420),
            (spawn.model_label, spawn.model, 420),
            (spawn.color_label, spawn.color, 560),
            (spawn.place_label, spawn.place, 420),
        ]
        .into_iter()
        .zip(0..)
        {
            let x = self.left + index % columns * (width + gap);
            let line = y + index / columns * self.s(TEXT + LINE);
            self.put(label, x, line, width, self.s(TEXT));
            self.combo(combo, x, line + self.s(TEXT), width, height);
        }
        let (x, line) = if is_wide {
            (self.right() - button, y + self.s(TEXT))
        } else {
            (self.left, y + 2 * self.s(TEXT + LINE))
        };
        self.button(spawn.spawn_now, x, line, button);
        line + self.s(ROW)
    }

    /// Two parts, side by side if there is room.
    fn tuning(&self, y: i32) -> i32 {
        let tuning = &self.ui.controls.tuning;
        let gap = self.s(12);
        let (list, tune, reset) = (self.s(200), self.s(150), self.s(190));
        let one_line = 3 * list + tune + reset + 4 * gap;
        let is_wide = self.width >= self.s(1400);
        let parts = if is_wide { one_line } else { self.width };

        self.put(tuning.parts_title, self.left, y, parts, self.s(TEXT));
        let line = y + self.s(20);
        self.combo(tuning.kind, self.left, line, list, 480);
        self.combo(tuning.part, self.left + list + gap, line, list, 480);
        self.combo(tuning.color, self.left + 2 * (list + gap), line, list, 480);
        let (x, line) = if one_line <= self.width {
            (self.left + 3 * (list + gap), line)
        } else {
            (self.left, line + self.s(LINE))
        };
        self.button(tuning.tune_now, x, line, tune);
        self.button(tuning.reset, x + tune + gap, line, reset);
        let hint = line + self.s(LINE);
        self.put(tuning.parts_hint, self.left, hint, parts, self.s(TEXT));
        let bottom = hint + self.s(TEXT);

        let (x, y) = if is_wide {
            (self.left + parts + self.s(24), y)
        } else {
            (self.left, bottom + self.s(10))
        };
        let width = self.right() - x;
        self.put(tuning.orders_title, x, y, width, self.s(TEXT));
        let line = y + self.s(20);
        self.combo(tuning.orders, x, line, width.min(2 * list + gap), 300);
        let hint = line + self.s(LINE);
        self.put(tuning.orders_hint, x, hint, width, self.s(TEXT));
        bottom.max(hint + self.s(TEXT))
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
                (self.left + index % 2 * column, y + index / 2 * self.s(LINE))
            }
        };
        for (check, index) in [trade.sell_on_site, trade.sell_online].into_iter().zip(0..) {
            let (x, line) = place(index);
            self.check(check, x, line, column - self.s(10));
        }
        let (x, line) = place(2);
        self.text(trade.haggling_label, x, line, self.s(80));
        self.combo(trade.haggling, x + self.s(82), line, self.s(190), 200);
        let (x, line) = place(3);
        self.text(trade.minimum_label, x, line, self.s(76));
        self.field(trade.minimum, x + self.s(80), line, self.s(44));
        let unit = column - self.s(140);
        self.text(trade.minimum_unit, x + self.s(130), line, unit);
        line + self.s(LINE)
    }

    /// Customers who sell or exchange their vehicle, in one line or two. Returns the bottom.
    fn car_offers(&self, y: i32) -> i32 {
        let trade = &self.ui.controls.trade;
        let is_wide = self.width >= self.s(1000);
        let mut line = y;
        for ((check, button), index) in [trade.buy_cars, trade.exchange_cars]
            .into_iter()
            .zip(trade.models)
            .zip(0..)
        {
            let mut x = self.left;
            if is_wide {
                x += index * self.width / 2;
            } else {
                line = y + index * self.s(LINE);
            }
            self.check(check, x, line, self.s(280));
            self.button(button, x + self.s(290), line, self.s(180));
        }
        line + self.s(LINE)
    }

    fn trade(&self, mut y: i32) -> i32 {
        let trade = &self.ui.controls.trade;
        let left = self.left;
        self.text(trade.talk_label, left, y, self.s(110));
        self.combo(trade.talk, left + self.s(114), y, self.s(280), 300);
        self.check(trade.buying, left + self.s(410), y, self.s(100));
        self.check(trade.selling, left + self.s(514), y, self.s(110));
        if self.width > self.s(960) {
            let x = self.s(636);
            self.text(trade.talk_hint, left + x, y, self.width - x);
        } else {
            self.hide(trade.talk_hint);
        }
        y = self.auto_sell(y + self.s(LINE));
        y = self.hint(trade.sell_hint, y);
        y = self.car_offers(y);
        y = self.hint(trade.offer_hint, y);
        self.text(trade.balance, left, y, self.s(250));
        self.field(trade.money, left + self.s(254), y, self.s(140));
        self.button(trade.set_money, left + self.s(402), y, self.s(170));
        y + self.s(ROW)
    }

    fn deals(&self, y: i32) -> i32 {
        let deals = &self.ui.controls.deals;
        let columns = (self.width / self.s(500)).clamp(1, 3);
        let column = self.width / columns;
        let place = |index: i32| {
            (
                self.left + index % columns * column,
                y + index / columns * self.s(LINE),
            )
        };
        for (deal, index) in deals.iter().zip(0..) {
            let (x, line) = place(index);
            self.text(deal.name, x, line, self.s(130));
            self.text(deal.time, x + self.s(132), line, self.s(112));
            for (button, number) in deal.buttons.into_iter().zip(0..) {
                let x = x + self.s(246 + number * 60);
                self.button(button, x, line, self.s(56));
            }
            if let Some(button) = deal.fulfill {
                self.button(button, x + self.s(426), line, self.s(68));
            }
        }
        let mut bottom = y;
        let controls = &self.ui.controls;
        let checks = [controls.hold, controls.force, controls.force_pawn];
        for (check, index) in checks.into_iter().zip(deals.len() as i32..) {
            let (x, line) = place(index);
            self.check(check, x, line, column - self.s(10));
            bottom = line + self.s(ROW);
        }
        bottom
    }

    fn extras(&self, y: i32) -> i32 {
        let extras = &self.ui.controls.extras;
        let y = self.hint(extras.hint, y);
        let y = self.options(y, Section::Extras) + self.s(LINE - ROW);
        self.button(extras.to_office, self.left, y, self.s(210));
        self.button(extras.to_barn, self.left + self.s(216), y, self.s(210));
        y + self.s(ROW)
    }

    /// The switches and number fields of a section. Returns the bottom.
    fn options(&self, y: i32, section: Section) -> i32 {
        let extras = &self.ui.controls.extras;
        let y = self.check_grid(&extras.checks(section), y, 340) + self.s(4);
        let columns = (self.width / self.s(310)).clamp(1, 4);
        let column = self.width / columns;
        let fields = &extras.times[times_of(section)];
        for (times, index) in fields.iter().zip(0..) {
            let x = self.left + index % columns * column;
            let line = y + index / columns * self.s(LINE);
            self.text(times.label, x, line, self.s(156));
            self.text(times.sign, x + self.s(158), line, self.s(14));
            self.button(times.minus, x + self.s(174), line, self.s(ROW));
            self.field(times.field, x + self.s(204), line, self.s(46));
            self.button(times.plus, x + self.s(254), line, self.s(ROW));
        }
        let lines = div_ceil(fields.len() as i32, columns);
        y + (lines - 1) * self.s(LINE) + self.s(ROW)
    }

    /// The day length with the buttons for the clock beside it. Returns the bottom.
    fn clock(&self, y: i32) -> i32 {
        let clock = &self.ui.controls.clock;
        let mut y = self.options(y, Section::Time) - self.s(ROW);
        let mut x = self.left + self.s(310);
        for (button, width) in [
            (clock.hour_back, 100),
            (clock.hour_on, 100),
            (clock.to_opening, 180),
        ] {
            let width = self.s(width);
            if x + width > self.right() {
                (x, y) = (self.left, y + self.s(LINE));
            }
            self.button(button, x, y, width);
            x += width + self.s(8);
        }
        y + self.s(ROW)
    }

    /// The lists for a new trophy. Returns the bottom.
    fn new_trophy(&self, mut y: i32) -> i32 {
        let trophy = &self.ui.controls.trophy;
        let start = self.left + self.s(94);
        let mut x = start;
        self.text(trophy.label, self.left, y, self.s(90));
        for (combo, width) in [(trophy.model, 230), (trophy.color, 170), (trophy.kind, 170)] {
            self.combo(combo, x, y, self.s(width), 420);
            x += self.s(width + 6);
        }
        if x + self.s(150) > self.right() {
            (x, y) = (start, y + self.s(LINE));
        }
        self.button(trophy.add, x, y, self.s(150));
        y += self.s(LINE);
        self.put(trophy.hint, self.left, y, self.width, self.s(TEXT));
        y + self.s(TEXT)
    }

    /// The fields for a new item. Returns the bottom.
    fn new_item(&self, mut y: i32) -> i32 {
        let items = &self.ui.controls.items;
        let left = self.left;
        self.text(items.item_label, left, y, self.s(90));
        self.combo(items.kind, left + self.s(94), y, self.s(150), 300);
        self.combo(items.item, left + self.s(250), y, self.s(300), 420);
        let mut x = left + self.s(566);
        if self.width < self.s(1000) {
            y += self.s(LINE);
            x = left + self.s(94);
        }
        self.text(items.number_label, x, y, self.s(56));
        self.field(items.number, x + self.s(58), y, self.s(56));
        x += self.s(130);
        self.text(items.condition_label, x, y, self.s(66));
        self.field(items.condition, x + self.s(68), y, self.s(44));
        self.text(items.condition_unit, x + self.s(116), y, self.s(16));
        self.button(items.add, x + self.s(144), y, self.s(150));
        y + self.s(ROW)
    }

    fn items(&self, mut y: i32) -> i32 {
        let items = &self.ui.controls.items;
        let left = self.left;
        let stores = items.stores.map(|button| (button, self.s(124)));
        self.choice(&stores, left, y);
        self.field(items.search, left + self.s(264), y, self.s(240));
        self.button(items.clear, left + self.s(510), y, self.s(ROW));
        let count = self.s(548);
        self.text(items.count, left + count, y, self.width - count);
        y = self.hint(items.hint, y + self.s(LINE));
        let height = self.s(280);
        let rows = self.table(items.table, left, y, self.width, height);
        if self.moves.is_some() {
            self.ui.size_item_columns(rows);
        }
        let y = self.new_item(y + height + self.s(6)) + self.s(LINE - ROW);
        self.new_trophy(y)
    }
}

impl Ui {
    /// The status shares its line with the progress of a job.
    pub fn arrange_bar(&self) {
        let bar = &self.controls.bar;
        let width = self.main.client_rect().right;
        let progress = if self.is_busy() { self.s(350) } else { 0 };
        let status = (width - self.s(2 * MARGIN) - progress).max(self.s(100));
        bar.status
            .move_to(self.s(MARGIN + 2), self.s(7), status, self.s(TEXT));
        let area = RECT {
            right: status,
            bottom: self.s(TEXT),
            ..Default::default()
        };
        bar.status_tip.set(t("Show the activity"), area);
        bar.progress
            .move_to(width - self.s(350), self.s(7), self.s(220), self.s(TEXT));
        bar.cancel
            .move_to(width - self.s(114), self.s(3), self.s(104), self.s(ROW));
    }

    pub fn arrange(&self) {
        if self.layout.is_arranging.replace(true) {
            return;
        }
        let window = self.main.client_rect();
        let bar = self.s(32);
        self.bar.move_to(0, window.bottom - bar, window.right, bar);
        self.content
            .move_to(0, 0, window.right, (window.bottom - bar).max(0));
        self.arrange_bar();
        self.content.set_redraw(false);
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
        self.content.set_redraw(true);
        draw_at_once(self.content);
        // What is outside the screen has no picture yet.
        if !self.content.is_on_screen() {
            self.content.redraw_all(0);
        }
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

    /// Scrolls until the section is visible.
    pub fn scroll_to_section(&self, section: Section) {
        // The first card is the vehicle table.
        let index = ORDER.iter().position(|&other| other == section);
        let card = index.and_then(|index| {
            let cards = &self.layout.cards;
            cards.with(|cards| cards.get(index + 1).map(|card| card.rect))
        });
        let Some(card) = card else { return };
        if card.top < 0 || card.bottom > self.content.client_rect().bottom {
            self.scroll_to(self.scroll_position() + card.top - self.s(CARD_GAP));
        }
    }

    pub fn scroll_position(&self) -> i32 {
        self.layout.scroll.get()
    }

    pub fn scroll_to(&self, position: i32) {
        let most = self.layout.content_height.get() - self.content.client_rect().bottom;
        let position = position.min(most).max(0);
        let distance = self.layout.scroll.get() - position;
        if distance == 0 {
            return;
        }
        let shift = |rect: &mut RECT| {
            rect.top += distance;
            rect.bottom += distance;
        };
        let layout = &self.layout;
        layout.scroll.set(position);
        // Windows cannot move a picture that is outside the screen.
        if !self.content.is_on_screen() {
            self.arrange();
            return;
        }
        layout
            .cards
            .update(|cards| cards.iter_mut().for_each(|card| shift(&mut card.rect)));
        layout
            .boxes
            .update(|boxes| boxes.iter_mut().for_each(|field| shift(&mut field.rect)));
        let visible = self.content.client_rect().bottom;
        self.set_scroll_bar(layout.content_height.get(), visible);
        self.content.scroll_content(distance);
    }
}
