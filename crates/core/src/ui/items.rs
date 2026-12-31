//! Inventory and storage.

use std::cell::Cell;
use std::cmp::Ordering;
use std::collections::{BTreeMap, BTreeSet};
use std::time::{Duration, Instant};

use windows_sys::Win32::Foundation::{LRESULT, RECT};
use windows_sys::Win32::Graphics::Gdi::{
    DT_CENTER, DT_NOPREFIX, DT_SINGLELINE, DT_VCENTER, HDC, ScreenToClient,
};
use windows_sys::Win32::System::SystemServices::{MK_CONTROL, MK_SHIFT};
use windows_sys::Win32::UI::Controls::{EM_SETLIMITTEXT, EM_SETSEL};
use windows_sys::Win32::UI::Input::KeyboardAndMouse::{VK_ESCAPE, VK_RETURN, VK_TAB};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    DLGC_WANTALLKEYS, ES_AUTOHSCROLL, ES_CENTER, ES_NUMBER, GetSystemMetrics, HTCLIENT, IDC_HAND,
    IDC_IBEAM, LoadCursorW, SM_CXVSCROLL, SetCursor, WM_APP, WM_CHAR, WM_CTLCOLOREDIT,
    WM_GETDLGCODE, WM_HSCROLL, WM_KEYDOWN, WM_KILLFOCUS, WM_LBUTTONDBLCLK, WM_LBUTTONDOWN,
    WM_MOUSEWHEEL, WM_SETCURSOR, WM_VSCROLL,
};
use windows_sys::core::w;

use super::controls::{create_child, id};
use super::dialog::Suggested;
use super::format::{compare, number};
use super::state::State;
use super::{NOT_RESPONDING, TITLE, Ui, theme, with_ui};
use crate::app::{run_on_main, run_on_main_within};
use crate::game::items::{
    CatalogItem, EditCount, Item, ItemEdit, ItemKind, ItemList, Store, add_items, edit_items,
    read_items, refresh_item_windows,
};
use crate::game::types::World;
use crate::lang::{t, tf};
use crate::log;
use crate::settings::Settings;
use crate::win::Window;
use crate::win::common_controls::{Message, subclass};
use crate::win::gdi::{Canvas, shrink};
use crate::win::window::cursor;

/// Ends the editing of a cell; the first parameter tells whether to use the number
const WM_CLOSE_CELL: u32 = WM_APP + 1;

pub const KIND_NAMES: [&str; ItemKind::COUNT] = [
    "Car parts",
    "Components",
    "Consumables",
    "Other",
    "Decoration",
    "Valuables",
    "Safes",
    "Lockpicks",
    "Tuning",
];

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ItemColumn {
    Name,
    Kind,
    Condition,
    Number,
    Price,
    Delete,
}

impl ItemColumn {
    pub const ALL: [Self; 6] = [
        Self::Name,
        Self::Kind,
        Self::Condition,
        Self::Number,
        Self::Price,
        Self::Delete,
    ];

    fn title(self) -> &'static str {
        match self {
            Self::Name => "Item",
            Self::Kind => "Kind",
            Self::Condition => "Condition",
            Self::Number => "Number",
            Self::Price => "Price",
            Self::Delete => "",
        }
    }

    /// The cells that can be edited look like fields, the last one is a button.
    pub fn is_clickable(self) -> bool {
        matches!(self, Self::Condition | Self::Number | Self::Delete)
    }
}

/// The cell that is being edited.
#[derive(Clone, Debug)]
struct CellEdit {
    field: Window,
    row: usize,
    column: ItemColumn,
    /// The rows that get the number
    items: Vec<Item>,
}

pub struct ItemTable {
    /// `None` if no save is loaded
    pub list: State<Option<ItemList>>,
    pub catalog: State<Vec<CatalogItem>>,
    pub store: Cell<Store>,
    /// The kind that was chosen for a new item
    new_kind: Cell<usize>,
    pub read_at: Cell<Option<Instant>>,
    sort: Cell<(ItemColumn, bool)>,
    /// The items of the rows; the search hides the others
    shown: State<Vec<Item>>,
    cell: State<Option<CellEdit>>,
}

impl ItemTable {
    pub fn load(settings: &Settings) -> Self {
        let is_storage = settings.int("ItemsIn", 0) == 1;
        Self {
            list: State::default(),
            catalog: State::default(),
            store: Cell::new(if is_storage {
                Store::Storage
            } else {
                Store::Inventory
            }),
            new_kind: Cell::new(0),
            read_at: Cell::new(None),
            sort: Cell::new((ItemColumn::Name, false)),
            shown: State::default(),
            cell: State::default(),
        }
    }

    pub fn is_editing(&self) -> bool {
        self.cell.with(Option::is_some)
    }
}

fn kind_name(item: &Item) -> &'static str {
    t(KIND_NAMES[item.kind.0])
}

/// Whether the name or the kind of an item contains the search, which is in lowercase.
fn matches_search(name: &str, kind: ItemKind, search: &str) -> bool {
    search.is_empty()
        || name.to_lowercase().contains(search)
        || t(KIND_NAMES[kind.0]).to_lowercase().contains(search)
}

/// The kinds with items that match, all of them without a search.
fn matching_kinds(catalog: &[CatalogItem], search: &str) -> Vec<usize> {
    let is_found = |kind: usize| {
        catalog
            .iter()
            .any(|item| item.kind.0 == kind && matches_search(&item.name, item.kind, search))
    };
    (0..ItemKind::COUNT)
        .filter(|&kind| search.is_empty() || is_found(kind))
        .collect()
}

fn compare_items(a: &Item, b: &Item, (column, down): (ItemColumn, bool)) -> Ordering {
    let order = match column {
        ItemColumn::Name | ItemColumn::Delete => Ordering::Equal,
        ItemColumn::Kind => compare(kind_name(a), kind_name(b)),
        ItemColumn::Condition => a.percent.cmp(&b.percent),
        ItemColumn::Number => a.count.cmp(&b.count),
        ItemColumn::Price => a.price.total_cmp(&b.price),
    };
    let order = order.then_with(|| compare(&a.name, &b.name));
    let order = if down { order.reverse() } else { order };
    order.then_with(|| b.percent.cmp(&a.percent))
}

fn read_number(field: Window, default: i32, least: i32, most: i32) -> i32 {
    field.text().parse().unwrap_or(default).clamp(least, most)
}

impl Ui {
    pub fn show_item_headers(&self) {
        let (sorted, down) = self.items.sort.get();
        for (index, column) in ItemColumn::ALL.into_iter().enumerate() {
            let mark = match (column == sorted, down) {
                (false, _) => "",
                (true, true) => "↓ ",
                (true, false) => "↑ ",
            };
            let title = mark.to_owned() + t(column.title());
            self.controls.items.table.set_column_title(index, &title);
        }
    }

    pub fn sort_items(&self, column: usize) {
        let column = ItemColumn::ALL[column];
        if column == ItemColumn::Delete {
            return;
        }
        let (sorted, down) = self.items.sort.get();
        self.items.sort.set((column, column == sorted && !down));
        self.show_item_headers();
        self.fill_items();
    }

    /// Shows the items. Rows are reused and the selection is kept.
    pub fn fill_items(&self) {
        if self.items.is_editing() {
            return;
        }
        let controls = &self.controls.items;
        let table = controls.table;
        let chosen = self.chosen_items();
        let list = self.items.list.get();
        let all = list
            .as_ref()
            .as_ref()
            .map_or(&[][..], |list| &list.rows[..]);
        let search = controls.search.text().to_lowercase();
        let is_found = |item: &&Item| matches_search(&item.name, item.kind, &search);
        let mut shown: Vec<Item> = all.iter().filter(is_found).cloned().collect();
        let sort = self.items.sort.get();
        shown.sort_by(|a, b| compare_items(a, b, sort));
        // Some variants of a part have the same name.
        let mut variants = BTreeMap::<&str, BTreeSet<&str>>::new();
        for item in all {
            variants.entry(&item.name).or_default().insert(&item.id);
        }
        self.items.shown.set(shown.clone());
        table.set_redraw(false);
        table.resize(shown.len());
        for (row, item) in shown.iter().enumerate() {
            let has_variants = variants
                .get(item.name.as_str())
                .is_some_and(|ids| ids.len() > 1);
            let name = if has_variants && !item.id.is_empty() {
                format!("{} ({})", item.name, item.id)
            } else {
                item.name.clone()
            };
            table.set_cell(row, 0, &name);
            table.set_cell(row, 1, kind_name(item));
            table.set_cell(row, 2, &format!("{} %", item.percent));
            table.set_cell(row, 3, &item.count.to_string());
            table.set_cell(row, 4, &number(item.price));
            table.select(row, chosen.iter().any(|chosen| chosen.is_same(item)));
        }
        table.set_redraw(true);
        table.invalidate();
        controls.count.set_text(&match &*list {
            Some(list) => {
                let count: usize = list.rows.iter().map(|item| item.count).sum();
                tf(
                    "{0} items, {1} of {2} slots used",
                    &[&count, &list.used, &list.capacity],
                )
            }
            None => t("No save loaded").to_owned(),
        });
    }

    /// Filters the table and the lists for a new item.
    pub fn search_items(&self) {
        self.fill_items();
        self.fill_new_kinds();
    }

    /// Shows the kinds with items that match the search. The chosen kind comes back once it matches
    /// again.
    pub fn fill_new_kinds(&self) {
        let controls = &self.controls.items;
        let search = controls.search.text().to_lowercase();
        let kinds = self
            .items
            .catalog
            .with(|catalog| matching_kinds(catalog, &search));
        let chosen = self.items.new_kind.get();
        controls.kind.clear();
        for &kind in &kinds {
            controls.kind.add(t(KIND_NAMES[kind]), kind);
        }
        let selected = kinds.iter().position(|&kind| kind == chosen);
        controls.kind.select(selected.unwrap_or(0));
        self.fill_new_items();
    }

    pub fn choose_new_kind(&self) {
        if let Some(kind) = self.controls.items.kind.selected_data() {
            self.items.new_kind.set(kind);
        }
        self.fill_new_items();
    }

    /// Shows the items of the chosen kind that can be added and match the search.
    fn fill_new_items(&self) {
        let controls = &self.controls.items;
        let kind = controls.kind.selected_data();
        let before = controls.item.selected_data();
        let search = controls.search.text().to_lowercase();
        let catalog = self.items.catalog.get();
        let mut entries: Vec<(usize, &CatalogItem)> = catalog
            .iter()
            .enumerate()
            .filter(|(_, item)| Some(item.kind.0) == kind)
            .filter(|(_, item)| matches_search(&item.name, item.kind, &search))
            .collect();
        entries.sort_by(|(_, a), (_, b)| compare(&a.name, &b.name));
        controls.item.0.set_redraw(false);
        controls.item.clear();
        for (index, item) in &entries {
            controls.item.add(&item.name, *index);
        }
        let selected = entries.iter().position(|(index, _)| Some(*index) == before);
        controls.item.select(selected.unwrap_or(0));
        controls.item.0.set_redraw(true);
        controls.item.0.redraw_all(0);
    }

    fn reload_items(&self) {
        if !self.is_ready() {
            return;
        }
        let store = self.items.store.get();
        let list = run_on_main_within(Duration::from_secs(3), move || {
            read_items(&World::find().ok()?, store)
        });
        if let Some(list) = list {
            self.items.list.set(list);
            self.fill_items();
        }
        self.items.read_at.set(Some(Instant::now()));
    }

    pub fn chosen_items(&self) -> Vec<Item> {
        let shown = self.items.shown.get();
        let rows = self.controls.items.table.selected_rows();
        rows.into_iter()
            .filter_map(|row| shown.get(row).cloned())
            .collect()
    }

    /// Changes items in parts, so that the game does not stop for long. Also returns what went
    /// wrong.
    fn edit_in_parts(&self, mut picks: Vec<Item>, edit: ItemEdit) -> (EditCount, Option<String>) {
        let store = self.items.store.get();
        let mut total = EditCount::default();
        let mut problem = None;
        while problem.is_none() && picks.iter().any(|pick| pick.count > 0) {
            match run_on_main(|| edit_items(store, &mut picks, edit, 100)) {
                None => problem = Some(NOT_RESPONDING.trim_end_matches('.').to_owned()),
                Some(Err(error)) => problem = Some(error.as_str().to_owned()),
                Some(Ok(count)) => {
                    total.done += count.done;
                    total.failed += count.failed;
                }
            }
        }
        log!(
            "items: {edit:?} in the {store:?}, {total:?} {}",
            problem.as_deref().unwrap_or("")
        );
        (total, problem)
    }

    /// Adds items in parts. Returns how many, and what went wrong.
    fn add_in_parts(&self, id: &str, number: usize, percent: i32) -> (usize, Option<String>) {
        const PART: usize = 50;
        let store = self.items.store.get();
        let mut done = 0;
        let mut left = number;
        let mut problem = None;
        while left > 0 && problem.is_none() {
            let part = left.min(PART);
            match run_on_main(|| add_items(store, id, part, percent, &mut done)) {
                None => problem = Some(NOT_RESPONDING.trim_end_matches('.').to_owned()),
                Some(result) => problem = result.err().map(|error| error.as_str().to_owned()),
            }
            left -= part;
        }
        let why = problem.as_deref().unwrap_or("");
        log!("items: {id}: {done} of {number} added to the {store:?} {why}");
        (done, problem)
    }

    /// Shows the new items and what was done.
    fn items_changed(&self, mut parts: Vec<String>, failed: usize, problem: Option<&str>) {
        run_on_main_within(Duration::from_secs(3), refresh_item_windows);
        self.reload_items();
        if failed > 0 {
            parts.push(tf("Not possible: {0}.", &[&failed]));
        }
        if let Some(problem) = problem {
            parts.push(format!("{}.", t(problem)));
        }
        self.status(&parts.join(" "));
    }

    fn set_condition(&self, items: Vec<Item>, percent: i32) {
        let picks: Vec<Item> = items
            .into_iter()
            .filter(|item| item.percent != percent)
            .collect();
        if picks.is_empty() {
            return;
        }
        let (count, problem) = self.edit_in_parts(picks, ItemEdit::Repair(percent));
        let text = tf("Condition changed: {0} items.", &[&count.done]);
        self.items_changed(vec![text], count.failed, problem.as_deref());
    }

    pub fn delete_items(&self, items: &[Item]) {
        let count: usize = items.iter().map(|item| item.count).sum();
        if count == 0 {
            return;
        }
        if count > 1 {
            let question = match items {
                [item] => tf("Delete {0} x {1}?", &[&count, &item.name]),
                _ => tf("Delete {0} items from {1} rows?", &[&count, &items.len()]),
            };
            let warning = t("This cannot be undone without loading a save.");
            if !self.ask(TITLE, &format!("{question}\n{warning}"), Suggested::No) {
                return;
            }
        }
        let (count, problem) = self.edit_in_parts(items.to_vec(), ItemEdit::Remove);
        let text = tf("Items deleted: {0}.", &[&count.done]);
        self.items_changed(vec![text], count.failed, problem.as_deref());
    }

    /// Adds or deletes items until every row has this number.
    fn set_count(&self, items: &[Item], count: usize) {
        let too_many: Vec<Item> = items
            .iter()
            .filter(|item| item.count > count)
            .map(|item| Item {
                count: item.count - count,
                ..item.clone()
            })
            .collect();
        let has_too_many = !too_many.is_empty();
        let (gone, mut problem) = self.edit_in_parts(too_many, ItemEdit::Remove);
        let mut added = 0;
        for item in items.iter().filter(|item| item.count < count) {
            if problem.is_some() {
                break;
            }
            let (done, why) = self.add_in_parts(&item.id, count - item.count, item.percent);
            added += done;
            problem = why;
        }
        if !has_too_many && added == 0 && problem.is_none() {
            return;
        }
        let mut parts = Vec::new();
        if added > 0 {
            parts.push(tf("Items added: {0}.", &[&added]));
        }
        if gone.done > 0 {
            parts.push(tf("Items deleted: {0}.", &[&gone.done]));
        }
        self.items_changed(parts, gone.failed, problem.as_deref());
    }

    fn cell_rect(&self, row: usize, column: ItemColumn) -> RECT {
        let rect = self.controls.items.table.cell_rect(row, column as usize);
        let margin = if column == ItemColumn::Delete { 6 } else { 8 };
        shrink(rect, self.s(margin), self.s(2))
    }

    /// Edits a cell of the selected rows.
    fn open_cell(&self, row: usize, column: ItemColumn) {
        let items = self.chosen_items();
        let Some(item) = self.items.shown.with(|shown| shown.get(row).cloned()) else {
            return;
        };
        if items.is_empty() {
            return;
        }
        let is_condition = column == ItemColumn::Condition;
        let text = if is_condition {
            item.percent.to_string()
        } else {
            item.count.to_string()
        };
        let rect = shrink(self.cell_rect(row, column), self.s(4), 0);
        let top = i32::midpoint(rect.top, rect.bottom) - self.s(8);
        let place = (rect.left, top, rect.right - rect.left, self.s(16));
        let style = (ES_NUMBER | ES_CENTER | ES_AUTOHSCROLL) as u32;
        let table = self.controls.items.table;
        let field = create_child(
            w!("EDIT"),
            &text,
            style,
            0,
            place,
            *table,
            id::NONE,
            self.instance,
        );
        field.set_font(self.theme.font.as_font());
        field.send_number(EM_SETLIMITTEXT, if is_condition { 3 } else { 4 }, 0);
        subclass(field, on_cell);
        self.items.cell.set(Some(CellEdit {
            field,
            row,
            column,
            items,
        }));
        field.focus();
        field.send_number(EM_SETSEL, 0, -1);
        table.redraw_row(row);
    }

    /// Ends the editing of a cell and uses its number if `apply` is set.
    pub fn close_cell(&self, apply: bool) {
        let Some(cell) = self.items.cell.update(Option::take) else {
            return;
        };
        let text = cell.field.text();
        cell.field.destroy();
        self.controls.items.table.redraw_row(cell.row);
        let Some(number) = text.parse::<i32>().ok().filter(|_| apply) else {
            return;
        };
        if cell.column == ItemColumn::Condition {
            self.set_condition(cell.items, number.min(100));
        } else {
            self.set_count(&cell.items, number.max(0) as usize);
        }
    }

    pub fn draw_item_cell(&self, canvas: Canvas, row: usize, column: ItemColumn) {
        let Some(item) = self.items.shown.with(|shown| shown.get(row).cloned()) else {
            return;
        };
        let rect = self.cell_rect(row, column);
        let is_edited = self.items.cell.with(|cell| {
            cell.as_ref()
                .is_some_and(|cell| (cell.row, cell.column) == (row, column))
        });
        let edge = is_edited.then(|| (theme::FOCUS, self.s(2)));
        canvas.smooth_box(rect, self.s(5), theme::FIELD, edge);
        let (text, color) = match column {
            ItemColumn::Delete => (t("Delete").to_owned(), theme::DELETE),
            ItemColumn::Condition => (format!("{} %", item.percent), theme::TEXT),
            _ => (item.count.to_string(), theme::TEXT),
        };
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        canvas.set_text_color(color);
        canvas.text_in(
            rect,
            &text,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
        );
    }

    /// The name gets the remaining width.
    pub fn size_item_columns(&self, width: i32) {
        let table = self.controls.items.table;
        // SAFETY: Has no requirements.
        let mut rest = width - unsafe { GetSystemMetrics(SM_CXVSCROLL) } - self.s(4);
        for (index, width) in [170, 110, 110, 100, 110].into_iter().enumerate() {
            let width = self.s(width);
            table.set_column_width(index + 1, width);
            rest -= width;
        }
        table.set_column_width(0, rest.max(self.s(160)));
    }

    pub fn choose_store(&self, store: Store) {
        self.close_cell(false);
        self.items.store.set(store);
        self.settings.set("ItemsIn", store as i32);
        let controls = &self.controls.items;
        controls.table.select_none();
        self.reload_items();
        controls
            .stores
            .iter()
            .for_each(|button| button.invalidate());
    }

    pub fn add_item(&self) {
        let controls = &self.controls.items;
        let number = read_number(controls.number, 1, 1, 999);
        let percent = read_number(controls.condition, 100, 0, 100);
        let index = controls.item.selected_data();
        let catalog = self.items.catalog.get();
        let Some(item) = index.and_then(|index| catalog.get(index)) else {
            self.status(t("Choose an item"));
            return;
        };
        let (done, problem) = self.add_in_parts(&item.id, number as usize, percent);
        let added = (done > 0).then(|| tf("{0} x {1} added.", &[&done, &item.name]));
        self.items_changed(added.into_iter().collect(), 0, problem.as_deref());
    }

    /// A click on a cell that can be edited.
    fn on_item_click(&self, message: Message) -> Option<LRESULT> {
        self.close_cell(true);
        let table = self.controls.items.table;
        let (row, column) = table.hit_test(message.point())?;
        let column = ItemColumn::ALL[column];
        if message.wparam as u32 & (MK_CONTROL | MK_SHIFT) != 0 || !column.is_clickable() {
            return None;
        }
        table.focus();
        if !table.is_selected(row) {
            table.select_none();
            table.focus_row(row);
        }
        if column == ItemColumn::Delete {
            self.delete_items(&self.chosen_items());
        } else {
            self.open_cell(row, column);
        }
        Some(0)
    }

    /// Shows a text cursor or a hand over the cells that can be edited.
    fn set_item_cursor(&self) -> Option<LRESULT> {
        let table = self.controls.items.table;
        let mut point = cursor();
        // SAFETY: Changes the given structure.
        unsafe { ScreenToClient(table.0.0, &mut point) };
        let (_, column) = table.hit_test(point)?;
        let shape = match ItemColumn::ALL[column] {
            ItemColumn::Delete => IDC_HAND,
            ItemColumn::Condition | ItemColumn::Number => IDC_IBEAM,
            _ => return None,
        };
        // SAFETY: These are cursors of Windows.
        unsafe { SetCursor(LoadCursorW(std::ptr::null_mut(), shape)) };
        Some(1)
    }
}

/// The messages of the item table.
pub fn on_items(message: Message) -> Option<LRESULT> {
    with_ui(|ui| match message.id {
        WM_CLOSE_CELL => {
            ui.close_cell(message.wparam != 0);
            Some(0)
        }
        WM_VSCROLL | WM_HSCROLL | WM_MOUSEWHEEL => {
            ui.close_cell(true);
            None
        }
        WM_CTLCOLOREDIT => Some(ui.color_field(Canvas(message.wparam as HDC))),
        WM_LBUTTONDOWN | WM_LBUTTONDBLCLK => ui.on_item_click(message),
        WM_SETCURSOR
            if u32::from(message.lparam as u16) == HTCLIENT
                && message.wparam == message.window.0 as usize =>
        {
            ui.set_item_cursor()
        }
        _ => None,
    })
    .flatten()
}

/// The messages of the field in a cell. It is closed later, because it still handles the message.
fn on_cell(message: Message) -> Option<LRESULT> {
    let close = |apply: bool| {
        with_ui(|ui| ui.controls.items.table.post(WM_CLOSE_CELL, apply.into()));
    };
    let is_end_key = [VK_RETURN, VK_ESCAPE, VK_TAB].contains(&(message.wparam as u16));
    match message.id {
        WM_GETDLGCODE => Some(message.default() | DLGC_WANTALLKEYS as LRESULT),
        WM_KEYDOWN if is_end_key => {
            close(message.wparam as u16 != VK_ESCAPE);
            Some(0)
        }
        WM_CHAR if is_end_key => Some(0),
        WM_KILLFOCUS => {
            let is_open = with_ui(|ui| {
                ui.items.cell.with(|cell| {
                    cell.as_ref()
                        .is_some_and(|cell| cell.field == message.window)
                })
            });
            if is_open == Some(true) {
                close(true);
            }
            None
        }
        _ => None,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn searching_new_items() {
        let item = |name: &str, kind| CatalogItem {
            id: String::new(),
            name: name.to_owned(),
            kind: ItemKind(kind),
        };
        let catalog = [
            item("Brake Disc", 0),
            item("Fuse", 1),
            item("Brake Fluid", 2),
        ];
        assert_eq!(matching_kinds(&catalog, "brake"), [0, 2]);
        assert_eq!(matching_kinds(&catalog, "nothing"), []);
        assert_eq!(matching_kinds(&catalog, "").len(), ItemKind::COUNT);
        // The name of a kind finds everything in it.
        assert_eq!(matching_kinds(&catalog, "consum"), [2]);
        assert!(matches_search("Brake Disc", ItemKind(0), "disc"));
        assert!(!matches_search("Brake Disc", ItemKind(0), "fluid"));
    }

    #[test]
    fn sorting_items() {
        let item = |name: &str, percent, count| Item {
            id: String::new(),
            name: name.to_owned(),
            kind: ItemKind::OTHER,
            percent,
            count,
            price: 0.0,
        };
        let (a, b, worn) = (item("A", 100, 5), item("B", 100, 1), item("A", 50, 5));
        let sorted = |sort| {
            let mut items = [&worn, &b, &a];
            items.sort_by(|a, b| compare_items(a, b, sort));
            items.map(|item| (item.name.as_str(), item.percent))
        };
        assert_eq!(
            sorted((ItemColumn::Name, false)),
            [("A", 100), ("A", 50), ("B", 100)]
        );
        assert_eq!(
            sorted((ItemColumn::Name, true)),
            [("B", 100), ("A", 100), ("A", 50)]
        );
        assert_eq!(
            sorted((ItemColumn::Number, false)),
            [("B", 100), ("A", 100), ("A", 50)]
        );
    }
}
