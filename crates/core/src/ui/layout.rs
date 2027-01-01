//! Places the controls.
//!
//! The window has three panels: the sidebar, the content, which scrolls if the window is too small,
//! and the status bar at the bottom. Controls get their places in `Arrangement`; nothing is placed
//! when they are created.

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
use super::sections::{Page, Section, TABS, tab_key};
use super::state::State;
use super::trading::times_of;
use crate::game::sale_ads::PriceRange;
use crate::lang::t;
use crate::settings::Settings;
use crate::win::gdi::{Object, WindowCanvas, draw_at_once};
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

pub struct Layout {
    /// The page that was clicked last. It gives way to the next one unless it is pinned.
    pub page: Cell<Page>,
    pub pinned: [Cell<bool>; Page::COUNT],
    /// The mouse button was released on the pin of a page or tab
    pub on_pin: Cell<bool>,
    /// The one of `TABS` that was clicked last. It gives way to the next one unless it is pinned.
    pub tab: Cell<Section>,
    pub pinned_tabs: [Cell<bool>; TABS.len()],
    pub scope: Cell<Scope>,
    pub cards: State<Vec<RECT>>,
    /// Between the rows of the cards
    pub lines: State<Vec<RECT>>,
    pub boxes: State<Vec<FieldBox>>,
    /// The visible pages with their places in the whole content
    tops: State<Vec<(Page, i32)>>,
    /// The height that the free spaces have got
    pub spaces_height: Cell<i32>,
    scroll: Cell<i32>,
    content_height: Cell<i32>,
    is_arranging: Cell<bool>,
}

impl Layout {
    pub fn load(settings: &Settings) -> Self {
        Self {
            page: Cell::new(Page::ALL[settings.index("Page", 0, Page::COUNT)]),
            pinned: Page::ALL.map(|page| Cell::new(settings.flag(&page.key(), false))),
            on_pin: Cell::new(false),
            tab: Cell::new(TABS[settings.index("Tab", 0, TABS.len())].0),
            pinned_tabs: std::array::from_fn(|index| {
                Cell::new(settings.flag(&tab_key(index), false))
            }),
            scope: Cell::new(Scope::ALL[settings.index("Scope", 0, 3)]),
            cards: State::default(),
            lines: State::default(),
            boxes: State::default(),
            tops: State::default(),
            spaces_height: Cell::new(0),
            scroll: Cell::new(0),
            content_height: Cell::new(0),
            is_arranging: Cell::new(false),
        }
    }

    pub fn is_pinned(&self, page: Page) -> bool {
        self.pinned[page as usize].get()
    }

    pub fn is_visible(&self, page: Page) -> bool {
        self.page.get() == page || self.is_pinned(page)
    }
}

const MANY_CONTROLS: i32 = 300;

// Sizes in pixels at 100 %
const SIDEBAR: i32 = 184;
/// Around the content
const MARGIN: i32 = 14;
/// Between two cards
const GAP: i32 = 12;
/// Between the edge of a card and its content
const INSET: i32 = 14;
/// The height of a button
const BUTTON: i32 = 26;
const TEXT: i32 = 18;
/// The height of a row in a card
const ROW: i32 = 36;
/// The least width for two columns
const TWO_COLUMNS: i32 = 900;

/// A column of the content.
#[derive(Clone, Copy)]
struct Area {
    x: i32,
    width: i32,
}

impl Area {
    fn right(self) -> i32 {
        self.x + self.width
    }

    fn shrink(self, by: i32) -> Self {
        Self {
            x: self.x + by,
            width: self.width - 2 * by,
        }
    }
}

/// Places everything for one width of the content, or only measures it. The functions for the parts
/// get the top of their part and return the bottom.
struct Arrangement<'a> {
    ui: &'a Ui,
    /// `None` only measures
    moves: Option<Cell<HDWP>>,
    /// The width of the panel
    panel: i32,
    /// The height that is left for the table of the page
    extra: i32,
    screen: WindowCanvas,
    cards: RefCell<Vec<RECT>>,
    lines: RefCell<Vec<RECT>>,
    boxes: RefCell<Vec<FieldBox>>,
    tops: RefCell<Vec<(Page, i32)>>,
}

/// The rows of a card: a name at the left and its control at the right.
struct Rows<'a, 'b> {
    on: &'a Arrangement<'b>,
    left: i32,
    top: i32,
    columns: i32,
    /// The width of a column
    width: i32,
    count: i32,
}

impl Rows<'_, '_> {
    /// Returns the place of the next row.
    fn next(&mut self) -> (i32, i32) {
        let on = self.on;
        let (line, column) = (self.count / self.columns, self.count % self.columns);
        self.count += 1;
        let x = self.left + column * (self.width + on.s(2 * INSET));
        let y = self.top + line * on.s(ROW);
        if line > 0 {
            on.lines.borrow_mut().push(RECT {
                left: x,
                top: y,
                right: x + self.width,
                bottom: y + 1,
            });
        }
        (x, y)
    }

    fn bottom(&self) -> i32 {
        self.top + div_ceil(self.count, self.columns) * self.on.s(ROW)
    }

    /// The width of a list or a number field.
    fn control(&self) -> i32 {
        (self.width * 48 / 100).clamp(self.on.s(170), self.on.s(300))
    }

    /// The name of a row, with the icon for its explanation.
    fn name(&self, label: Window, hint: Option<Window>, (x, y): (i32, i32), room: i32) {
        let on = self.on;
        let icon = if hint.is_some() { on.s(TEXT + 4) } else { 0 };
        let width = on.text_width(label, &on.ui.theme.font).min(room - icon);
        on.put(label, x, y + on.s(9), width, on.s(TEXT));
        if let Some(hint) = hint {
            on.icon(hint, x + width + on.s(4), y + on.s(9));
        }
    }

    fn check(&mut self, window: Window) {
        let (x, y) = self.next();
        let on = self.on;
        on.put(window, x, y + on.s(4), self.width, on.s(ROW - 8));
    }

    fn checks(&mut self, windows: &[Window]) {
        windows.iter().for_each(|&window| self.check(window));
    }

    /// `height` includes the open list.
    fn combo(&mut self, label: Window, hint: Option<Window>, combo: Combo, height: i32) {
        let at = self.next();
        let (on, width) = (self.on, self.control());
        self.name(label, hint, at, self.width - width - on.s(8));
        let x = at.0 + self.width - width;
        on.put(combo.0, x, at.1 + on.s(5), width, on.s(height));
    }

    fn field(&mut self, label: Window, hint: Option<Window>, field: Window) {
        let at = self.next();
        let (on, width) = (self.on, self.control());
        self.name(label, hint, at, self.width - width - on.s(8));
        on.field(field, at.0 + self.width - width, at.1 + on.s(5), width);
    }

    /// Buttons side by side at the right end of the row, with their least widths.
    fn buttons(&mut self, label: Window, buttons: &[(Window, i32)]) {
        let at = self.next();
        let left = self.right_buttons(at, buttons);
        self.name(label, None, at, left - at.0 - self.on.s(8));
    }

    /// Returns the left end.
    fn right_buttons(&self, (x, y): (i32, i32), buttons: &[(Window, i32)]) -> i32 {
        let on = self.on;
        let mut x = x + self.width;
        for &(button, width) in buttons.iter().rev() {
            let text = on.text_width(button, &on.ui.theme.font);
            let width = on.s(width).max(text + on.s(20));
            x -= width;
            on.button(button, x, y + on.s(5), width);
            x -= on.s(4);
        }
        x
    }

    /// The button for everything above it, in a row of its own.
    fn action(&mut self, button: Window) {
        while self.count % self.columns != self.columns - 1 {
            self.count += 1;
        }
        let at = self.next();
        self.right_buttons(at, &[(button, 150)]);
    }

    /// The number fields of a section.
    fn times(&mut self, section: Section) {
        let on = self.on;
        for times in &on.ui.controls.extras.times[times_of(section)] {
            let at = self.next();
            let width = self.control();
            let (x, y) = (at.0 + self.width - width, at.1 + on.s(5));
            let step = on.s(BUTTON);
            let gap = on.s(4);
            self.name(times.label, None, at, self.width - width - on.s(24));
            on.text(times.sign, x - on.s(16), y, on.s(12));
            on.button(times.minus, x, y, step);
            on.field(times.field, x + step + gap, y, width - 2 * (step + gap));
            on.button(times.plus, x + width - step, y, step);
        }
    }
}

fn div_ceil(a: i32, b: i32) -> i32 {
    (a + b - 1) / b
}

impl<'a> Arrangement<'a> {
    fn new(ui: &'a Ui, panel: i32, extra: i32, moves: Option<HDWP>) -> Self {
        Self {
            ui,
            moves: moves.map(Cell::new),
            panel,
            extra,
            screen: WindowCanvas::new(ui.content),
            cards: RefCell::default(),
            lines: RefCell::default(),
            boxes: RefCell::default(),
            tops: RefCell::default(),
        }
    }

    fn s(&self, size: i32) -> i32 {
        self.ui.s(size)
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

    fn hide(&self, window: Window) {
        self.defer(
            window,
            (0, 0, 0, 0),
            SWP_NOMOVE | SWP_NOSIZE | SWP_HIDEWINDOW,
        );
    }

    fn button(&self, window: Window, x: i32, y: i32, width: i32) {
        self.put(window, x, y, width, self.s(BUTTON));
    }

    /// A text next to a button that starts at `y`.
    fn text(&self, window: Window, x: i32, y: i32, width: i32) {
        self.put(window, x, y + self.s(4), width, self.s(TEXT));
    }

    /// The icon that shows an explanation.
    fn icon(&self, window: Window, x: i32, y: i32) {
        self.put(window, x, y, self.s(TEXT), self.s(TEXT));
    }

    fn text_width(&self, window: Window, font: &Object) -> i32 {
        let _font = self.screen.canvas.select(font);
        self.screen.canvas.text_size(&window.text()).cx + self.s(2)
    }

    fn field(&self, window: Window, x: i32, y: i32, width: i32) {
        self.place_box(window, (x, y, width, self.s(BUTTON)), false);
        let margin = self.s(9);
        self.put(
            window,
            x + margin,
            y + self.s(5),
            width - 2 * margin,
            self.s(16),
        );
    }

    /// A table on a darker area. Returns the width of its rows.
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
        self.place_box(buttons[0].0, (left, y, width, self.s(BUTTON)), true);
        let mut x = left;
        for &(button, width) in buttons {
            let height = self.s(BUTTON) - 2 * margin;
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

    fn card(&self, area: Area, top: i32, bottom: i32) {
        self.cards.borrow_mut().push(RECT {
            left: area.x,
            top,
            right: area.right(),
            bottom,
        });
    }

    /// Starts the rows of a card.
    fn rows(&self, area: Area, y: i32, columns: i32) -> Rows<'_, 'a> {
        let inner = area.shrink(self.s(INSET));
        Rows {
            on: self,
            left: inner.x,
            top: y + self.s(2),
            columns,
            width: (inner.width - (columns - 1) * self.s(2 * INSET)) / columns,
            count: 0,
        }
    }

    /// Places parts below each other, each in the column that ends first.
    fn flow<T>(
        &self,
        parts: &[T],
        area: Area,
        y: i32,
        columns: i32,
        place: impl Fn(&T, Area, i32) -> i32,
    ) -> i32 {
        let gap = self.s(GAP);
        let width = (area.width - (columns - 1) * gap) / columns;
        let mut bottoms = vec![y; columns as usize];
        for part in parts {
            let column = (0..bottoms.len())
                .min_by_key(|&column| bottoms[column])
                .unwrap_or(0);
            let x = area.x + column as i32 * (width + gap);
            bottoms[column] = place(part, Area { x, width }, bottoms[column]);
        }
        bottoms.into_iter().max().unwrap_or(y)
    }

    /// Everything from top to bottom. Returns the height.
    fn arrange(&self) -> i32 {
        let top = if self.moves.is_some() {
            -self.ui.layout.scroll.get()
        } else {
            0
        };
        let controls = &self.ui.controls;
        for page in Page::ALL {
            if !self.ui.layout.is_visible(page) {
                self.hide(controls.heads[page as usize]);
            }
            for &section in page.sections() {
                if !self.ui.is_section_visible(page, section) {
                    let hidden = &controls.groups.sections[section as usize];
                    hidden.iter().for_each(|&control| self.hide(control));
                }
            }
        }
        let margin = self.s(MARGIN);
        let area = Area {
            x: margin,
            width: (self.panel - 2 * margin).max(self.s(600)),
        };
        let columns = if area.width >= self.s(TWO_COLUMNS) {
            2
        } else {
            1
        };
        let pages = Page::ALL.into_iter();
        let pages: Vec<Page> = pages
            .filter(|&page| self.ui.layout.is_visible(page))
            .collect();
        let mut y = top + self.s(8);
        // Pages without a wide table share the width.
        for group in pages.chunk_by(|a, b| !a.is_wide() && !b.is_wide()) {
            y = if group.len() > 1 && columns > 1 {
                self.flow(group, area, y, columns, |&page, area, y| {
                    self.page(page, area, y, 1, top)
                })
            } else {
                group
                    .iter()
                    .fold(y, |y, &page| self.page(page, area, y, columns, top))
            };
        }
        if self.moves.is_some() {
            let layout = &self.ui.layout;
            layout.cards.set(self.cards.take());
            layout.lines.set(self.lines.take());
            layout.boxes.set(self.boxes.take());
            layout.tops.set(self.tops.take());
        }
        y - top
    }

    fn page(&self, page: Page, area: Area, y: i32, columns: i32, start: i32) -> i32 {
        self.tops.borrow_mut().push((page, y - start));
        let head = self.ui.controls.heads[page as usize];
        let list = &self.ui.controls.list;
        let (top, height) = (y + self.s(4), self.s(28));
        let y = y + self.s(38);
        if page == Page::Vehicles {
            let title = self.text_width(head, &self.ui.theme.title);
            self.put(head, area.x, top, title, height);
            let x = area.x + title + self.s(8);
            self.icon(list.legend, x, top + self.s(6));
            let count = x + self.s(TEXT + 12);
            self.put(
                list.count,
                count,
                top + self.s(6),
                area.right() - count,
                self.s(TEXT),
            );
            return self.vehicles(area, y, columns);
        }
        self.put(head, area.x, top, area.width, height);
        let sections = page.sections().iter().copied();
        let mut sections: Vec<Section> = sections
            .filter(|&section| self.ui.is_section_visible(page, section))
            .collect();
        let mut y = y;
        if matches!(page, Page::Inventory | Page::Activity) {
            let table = sections.remove(0);
            y = if table == Section::Items {
                self.items(area, y)
            } else {
                self.activity(area, y)
            } + self.s(GAP);
        }
        self.flow(&sections, area, y, columns, |&section, area, y| {
            self.section(section, area, y)
        })
    }

    /// The table, the tabs with their options, and what they apply to.
    fn vehicles(&self, area: Area, y: i32, columns: i32) -> i32 {
        let ui = self.ui;
        let (list, controls) = (&ui.controls.list, &ui.controls);
        let inner = area.shrink(self.s(INSET));

        let line = y + self.s(10);
        let (menu, filter, gap) = (self.s(110), self.s(190), self.s(8));
        self.button(list.tick, inner.right() - menu, line, menu);
        let x = inner.right() - menu - gap - filter;
        self.put(list.filter.0, x, line, filter, self.s(300));
        let clear = x - gap - self.s(BUTTON);
        self.button(list.clear, clear, line, self.s(BUTTON));
        self.field(list.search, inner.x, line, clear - self.s(4) - inner.x);

        let top = line + self.s(BUTTON + 8);
        let rows = self.s(220) + self.extra;
        self.put(*list.table, area.x + 1, top, area.width - 2, rows);
        let spaces = ui.draw_spaces(self.screen.canvas, inner.width, false);
        let below = top + rows + self.s(8);
        self.put(list.spaces, inner.x, below, inner.width, spaces);
        if self.moves.is_some() {
            ui.layout.spaces_height.set(spaces);
        }
        let bottom = below + spaces + self.s(9);
        self.card(area, y, bottom);

        let y = bottom + self.s(GAP);
        let mut x = area.x;
        for tab in list.tabs {
            let width = self.text_width(tab, &ui.theme.bold) + self.s(46);
            self.button(tab, x, y, width);
            x += width + self.s(4);
        }
        let top = y + self.s(BUTTON + 6);
        let open = ui.open_tabs();
        if open.len() > 1 {
            // What they all apply to comes first, and each card has its own button.
            self.scope(area, top, 0);
            let top = top + self.s(BUTTON + GAP);
            return self.flow(&open, area, top, columns, |&tab, area, y| {
                self.section(tab, area, y)
            });
        }
        if let Some(title) = controls.titles[open[0] as usize] {
            self.hide(title);
        }
        let mut rows = self.rows(area, top, columns);
        let button = self.tab(open[0], &mut rows);
        // As high as the largest tab, so that the table keeps its size
        let least = rows.top + self.s(ROW) * 8 / columns;
        let bottom = rows.bottom().max(least) + self.s(2);
        self.card(area, top, bottom);

        let y = bottom + self.s(8);
        let width = self.s(150);
        self.button(button, area.right() - width, y, width);
        self.scope(area, y, width);
        y + self.s(BUTTON + GAP)
    }

    /// The choice of the vehicles, with room for something at the right.
    fn scope(&self, area: Area, y: i32, reserved: i32) {
        let (ui, list) = (self.ui, &self.ui.controls.list);
        let label = self.text_width(list.scope_label, &ui.theme.font) + self.s(10);
        self.text(list.scope_label, area.x, y, label);
        let (ticked, all) = (self.s(130), self.s(110));
        let rest = area.width - reserved - label - ticked - all - self.s(16);
        let widths = [ticked, all, rest.min(self.s(330))];
        let buttons: Vec<_> = list.scope.into_iter().zip(widths).collect();
        self.choice(&buttons, area.x + label, y);
    }

    /// The options of a tab. Returns its main button.
    fn tab(&self, tab: Section, rows: &mut Rows) -> Window {
        let controls = &self.ui.controls;
        let edit = &controls.edit;
        match tab {
            Section::Teleport => {
                rows.combo(edit.place_label, None, edit.place, 420);
                edit.teleport_now
            }
            Section::Paint => {
                rows.combo(edit.color_label, Some(edit.color_note), edit.color, 560);
                edit.paint_now
            }
            Section::Tuning => {
                let tuning = &controls.tuning;
                let hint = Some(tuning.parts_hint);
                rows.combo(tuning.kind_label, hint, tuning.kind, 480);
                rows.combo(tuning.part_label, None, tuning.part, 480);
                rows.combo(tuning.color_label, None, tuning.color, 480);
                rows.buttons(tuning.reset_label, &[(tuning.reset, 190)]);
                tuning.tune_now
            }
            Section::Sale => {
                let (ads, sale) = (&controls.ads, &controls.sale);
                rows.combo(ads.range_label, Some(ads.hint), ads.range, 300);
                let range = ads.range.selected().map(|index| PriceRange::ALL[index]);
                rows.checks(&[ads.fixed, ads.leasing, ads.online, ads.warranty]);
                rows.buttons(
                    sale.ad_label,
                    &[(sale.load, 90), (sale.edit, 90), (sale.remove, 110)],
                );
                rows.buttons(sale.front_label, &[(sale.sell_front, 170)]);
                if range == Some(PriceRange::Own) {
                    rows.field(sale.price_label, None, sale.price);
                } else {
                    self.hide(sale.price_label);
                    self.hide(sale.price);
                }
                sale.sell
            }
            _ => {
                rows.checks(&[
                    edit.wash,
                    edit.repair,
                    edit.body,
                    edit.fuel,
                    edit.plates,
                    edit.mileage,
                    edit.photos,
                ]);
                rows.combo(edit.parts_label, None, edit.parts, 300);
                edit.repair_now
            }
        }
    }

    /// A card with rows below its title.
    fn section(&self, section: Section, area: Area, y: i32) -> i32 {
        let ui = self.ui;
        let controls = &ui.controls;
        let mut top = y;
        if let Some(title) = controls.titles[section as usize] {
            let width = self.text_width(title, &ui.theme.font);
            self.put(title, area.x + self.s(2), y, width, self.s(TEXT));
            let hint = match section {
                Section::Negotiation => Some(controls.trade.talk_hint),
                Section::AutoSale => Some(controls.trade.sell_hint),
                Section::AutoPurchase => Some(controls.trade.offer_hint),
                Section::Orders => Some(controls.tuning.orders_hint),
                Section::Tools => Some(controls.extras.hint),
                Section::NewTrophy => Some(controls.trophy.hint),
                _ => None,
            };
            if let Some(hint) = hint {
                self.icon(hint, area.x + width + self.s(6), y);
            }
            top += self.s(TEXT + 5);
        }
        let mut rows = self.rows(area, top, 1);
        match section {
            tab if TABS.iter().any(|&(other, _)| other == tab) => {
                let button = self.tab(tab, &mut rows);
                rows.action(button);
            }
            Section::Spawn => self.spawn(&mut rows),
            Section::Negotiation | Section::AutoSale | Section::AutoPurchase => {
                self.trade(section, &mut rows);
            }
            Section::Balance => self.balance(&mut rows),
            Section::Deals => self.deals(&mut rows),
            Section::Showroom => {
                let show = &controls.show;
                rows.check(show.keep_full);
                rows.combo(show.order_label, None, show.order, 420);
                rows.combo(show.model_label, None, show.model, 420);
                rows.combo(show.color_label, None, show.color, 420);
            }
            Section::Orders => {
                let tuning = &controls.tuning;
                rows.combo(tuning.orders_label, None, tuning.orders, 300);
            }
            Section::NewItem | Section::NewTrophy => self.new_things(section, &mut rows),
            Section::Settings => self.settings(&mut rows),
            _ => self.options(section, &mut rows),
        }
        let bottom = rows.bottom() + self.s(2);
        self.card(area, top, bottom);
        bottom + self.s(GAP)
    }

    /// The switches and number fields of a section.
    fn options(&self, section: Section, rows: &mut Rows) {
        let controls = &self.ui.controls;
        rows.checks(&controls.extras.checks(section));
        rows.times(section);
        match section {
            Section::Player => {
                let extras = &controls.extras;
                rows.buttons(
                    extras.trip_label,
                    &[(extras.to_office, 100), (extras.to_barn, 120)],
                );
            }
            Section::Time => {
                let clock = &controls.clock;
                rows.buttons(
                    clock.label,
                    &[
                        (clock.hour_back, 80),
                        (clock.hour_on, 80),
                        (clock.to_opening, 130),
                    ],
                );
            }
            _ => {}
        }
    }

    fn spawn(&self, rows: &mut Rows) {
        let spawn = &self.ui.controls.spawn;
        rows.combo(spawn.brand_label, Some(spawn.hint), spawn.brand, 420);
        rows.combo(spawn.model_label, None, spawn.model, 420);
        rows.combo(spawn.color_label, None, spawn.color, 560);
        rows.combo(spawn.place_label, None, spawn.place, 420);
        rows.action(spawn.spawn_now);
    }

    fn trade(&self, section: Section, rows: &mut Rows) {
        let trade = &self.ui.controls.trade;
        match section {
            Section::Negotiation => {
                rows.combo(trade.talk_label, None, trade.talk, 300);
                rows.checks(&[trade.buying, trade.selling]);
            }
            Section::AutoSale => {
                rows.checks(&[trade.sell_on_site, trade.sell_online]);
                rows.combo(trade.haggling_label, None, trade.haggling, 200);
                rows.field(trade.minimum_label, None, trade.minimum);
            }
            _ => {
                let [buy, exchange] = trade.models;
                let [buy_label, exchange_label] = trade.model_labels;
                rows.check(trade.buy_cars);
                rows.buttons(buy_label, &[(buy, 190)]);
                rows.check(trade.exchange_cars);
                rows.buttons(exchange_label, &[(exchange, 190)]);
            }
        }
    }

    fn balance(&self, rows: &mut Rows) {
        let trade = &self.ui.controls.trade;
        let (x, y) = rows.next();
        let y = y + self.s(5);
        let (button, field, gap) = (self.s(130), self.s(110), self.s(6));
        let right = x + rows.width;
        self.button(trade.set_money, right - button, y, button);
        let left = right - button - gap - field;
        self.field(trade.money, left, y, field);
        self.text(trade.balance, x, y, left - gap - x);
    }

    fn deals(&self, rows: &mut Rows) {
        let controls = &self.ui.controls;
        for deal in &controls.deals {
            let at = rows.next();
            let mut buttons: Vec<_> = deal.buttons.into_iter().zip([54, 54, 46]).collect();
            // Those without the last button leave its place free.
            let mut end = at;
            match deal.fulfill {
                Some(button) => buttons.push((button, 66)),
                None => end.0 -= self.s(70),
            }
            let left = rows.right_buttons(end, &buttons);
            let name = self.s(130).min((left - at.0) * 58 / 100);
            let y = at.1 + self.s(5);
            self.text(deal.name, at.0, y, name);
            let x = at.0 + name + self.s(4);
            self.text(deal.time, x, y, left - x - self.s(4));
        }
        rows.checks(&[controls.hold, controls.force, controls.force_pawn]);
    }

    fn new_things(&self, section: Section, rows: &mut Rows) {
        let (items, trophy) = (&self.ui.controls.items, &self.ui.controls.trophy);
        if section == Section::NewItem {
            rows.combo(items.kind_label, None, items.kind, 300);
            rows.combo(items.item_label, None, items.item, 420);
            rows.field(items.number_label, None, items.number);
            rows.field(items.condition_label, None, items.condition);
            rows.action(items.add);
        } else {
            rows.combo(trophy.model_label, None, trophy.model, 420);
            rows.combo(trophy.color_label, None, trophy.color, 420);
            rows.combo(trophy.kind_label, None, trophy.kind, 420);
            rows.action(trophy.add);
        }
    }

    fn settings(&self, rows: &mut Rows) {
        let bar = &self.ui.controls.title;
        rows.combo(bar.language_label, None, bar.language, 300);
        rows.buttons(bar.reset_label, &[(bar.reset, 150)]);
        rows.buttons(bar.reload_label, &[(bar.reload, 150)]);
        rows.buttons(bar.diagnostics_label, &[(bar.diagnostics, 150)]);
    }

    fn activity(&self, area: Area, y: i32) -> i32 {
        let activity = &self.ui.controls.activity;
        let is_wide = area.width >= self.s(TWO_COLUMNS);
        let (gap, line) = (self.s(GAP), self.s(BUTTON + 8));
        let extra = if self.ui.layout.is_visible(Page::Vehicles) {
            0
        } else {
            self.extra
        };
        let (rows, log, bottom) = if is_wide {
            let (table, height) = (area.width * 60 / 100, self.s(180) + extra);
            let rows = self.table(activity.table, area.x, y, table, height);
            let x = area.x + table + gap;
            let width = area.right() - x;
            self.event_filter(x, y, width);
            let log = self.table(activity.log, x, y + line, width, height - line);
            (rows, log, y + height)
        } else {
            let height = self.s(130) + extra / 2;
            let rows = self.table(activity.table, area.x, y, area.width, height);
            let top = y + height + gap;
            self.event_filter(area.x, top, area.width);
            let log = self.table(activity.log, area.x, top + line, area.width, height);
            (rows, log, top + line + height)
        };
        if self.moves.is_some() {
            self.ui.size_activity_columns(rows, log);
        }
        bottom
    }

    /// The search and the filter above the events.
    fn event_filter(&self, x: i32, y: i32, width: i32) {
        let activity = &self.ui.controls.activity;
        let (filter, gap) = (self.s(150), self.s(8));
        let right = x + width - filter;
        self.put(activity.filter.0, right, y, filter, self.s(330));
        let clear = right - gap - self.s(BUTTON);
        self.button(activity.clear, clear, y, self.s(BUTTON));
        self.field(activity.search, x, y, clear - self.s(4) - x);
    }

    fn items(&self, area: Area, y: i32) -> i32 {
        let items = &self.ui.controls.items;
        let inner = area.shrink(self.s(INSET));
        let line = y + self.s(10);
        let stores = items.stores.map(|button| (button, self.s(110)));
        self.choice(&stores, inner.x, line);
        let search = inner.x + self.s(230);
        let width = self.s(220);
        self.field(items.search, search, line, width);
        let clear = search + width + self.s(4);
        self.button(items.clear, clear, line, self.s(BUTTON));
        let hint = clear + self.s(BUTTON + 8);
        self.icon(items.hint, hint, line + self.s(4));
        let count = hint + self.s(TEXT + 8);
        self.text(items.count, count, line, inner.right() - count);

        let top = line + self.s(BUTTON + 8);
        let is_alone = !self.ui.layout.is_visible(Page::Vehicles);
        let height = self.s(240) + if is_alone { self.extra } else { 0 };
        let rows = self.table(items.table, inner.x, top, inner.width, height);
        if self.moves.is_some() {
            self.ui.size_item_columns(rows);
        }
        let bottom = top + height + self.s(INSET);
        self.card(area, y, bottom);
        bottom
    }
}

impl Ui {
    /// The height that only one table may take, so that the whole content fits exactly.
    fn takes_extra_height(&self) -> bool {
        let is_visible = |page| self.layout.is_visible(page);
        let tables = [Page::Vehicles, Page::Inventory, Page::Activity];
        is_visible(Page::Vehicles)
            || Page::ALL
                .into_iter()
                .filter(|&page| is_visible(page))
                .count()
                == 1
                && tables.into_iter().any(is_visible)
    }

    fn arrange_sidebar(&self) {
        let bar = &self.controls.title;
        let (margin, width) = (self.s(8), self.s(SIDEBAR - 16));
        let text = self.s(14);
        bar.title
            .move_to(text, self.s(14), self.s(SIDEBAR) - text, self.s(22));
        bar.version
            .move_to(text, self.s(36), self.s(SIDEBAR) - text, self.s(TEXT));
        bar.shop.move_to(margin, self.s(62), width, self.s(BUTTON));
        for (button, index) in bar.nav.into_iter().zip(0..) {
            let y = self.s(102) + index * self.s(36);
            button.move_to(margin, y, width, self.s(33));
        }
    }

    /// The status shares its line with the progress of a job.
    pub fn arrange_bar(&self) {
        let bar = &self.controls.bar;
        let width = self.main.client_rect().right;
        let progress = if self.is_busy() { self.s(350) } else { 0 };
        let status = (width - self.s(2 * MARGIN) - progress).max(self.s(100));
        bar.status
            .move_to(self.s(MARGIN), self.s(7), status, self.s(TEXT));
        let area = RECT {
            right: status,
            bottom: self.s(TEXT),
            ..Default::default()
        };
        bar.status_tip.set(t("Show the activity"), area);
        bar.progress
            .move_to(width - self.s(350), self.s(7), self.s(220), self.s(TEXT));
        bar.cancel
            .move_to(width - self.s(114), self.s(3), self.s(104), self.s(BUTTON));
    }

    pub fn arrange(&self) {
        if self.layout.is_arranging.replace(true) {
            return;
        }
        let window = self.main.client_rect();
        let bar = self.s(32);
        let height = (window.bottom - bar).max(0);
        let side = self.s(SIDEBAR);
        self.bar.move_to(0, window.bottom - bar, window.right, bar);
        self.side.move_to(0, 0, side, height);
        self.content
            .move_to(side, 0, (window.right - side).max(0), height);
        self.arrange_sidebar();
        self.arrange_bar();
        self.content.set_redraw(false);
        let mut extra = 0;
        // The scroll bar takes width, so measure again once it shows.
        for _ in 0..2 {
            let content = self.content.client_rect();
            let fixed = Arrangement::new(self, content.right, 0, None).arrange();
            extra = if self.takes_extra_height() {
                (content.bottom - fixed).max(0)
            } else {
                0
            };
            self.set_scroll_bar(fixed + extra, content.bottom);
        }
        // SAFETY: The list is passed on through every call and ended once.
        unsafe {
            let moves = BeginDeferWindowPos(MANY_CONTROLS);
            let width = self.content.client_rect().right;
            let arrangement = Arrangement::new(self, width, extra, Some(moves));
            arrangement.arrange();
            let moves = arrangement.moves.map_or(null_mut(), Cell::into_inner);
            if !moves.is_null() {
                EndDeferWindowPos(moves);
            }
        }
        self.show_hints();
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

    /// Scrolls until the title of the page is visible.
    pub fn scroll_to_page(&self, page: Page) {
        let tops = self.layout.tops.get();
        let Some(&(_, top)) = tops.iter().find(|(other, _)| *other == page) else {
            return;
        };
        let position = self.scroll_position();
        let visible = position..position + self.content.client_rect().bottom / 2;
        if !visible.contains(&top) {
            self.scroll_to(top);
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
            .update(|cards| cards.iter_mut().for_each(shift));
        layout
            .lines
            .update(|lines| lines.iter_mut().for_each(shift));
        layout
            .boxes
            .update(|boxes| boxes.iter_mut().for_each(|field| shift(&mut field.rect)));
        let visible = self.content.client_rect().bottom;
        self.set_scroll_bar(layout.content_height.get(), visible);
        self.content.scroll_content(distance);
    }
}
