//! Draws the tables: rows without a grid and the column titles.

use windows_sys::Win32::Foundation::{COLORREF, LRESULT, POINT, RECT};
use windows_sys::Win32::Graphics::Gdi::{
    DRAW_TEXT_FORMAT, DT_CENTER, DT_END_ELLIPSIS, DT_LEFT, DT_NOPREFIX, DT_RIGHT, DT_SINGLELINE,
    DT_VCENTER, HDC,
};
use windows_sys::Win32::UI::Controls::{
    BST_CHECKED, BST_UNCHECKED, CDDS_ITEMPREPAINT, CDDS_POSTPAINT, CDDS_PREPAINT, CDIS_HOT,
    CDRF_DODEFAULT, CDRF_NOTIFYITEMDRAW, CDRF_NOTIFYPOSTPAINT, CDRF_SKIPDEFAULT, HDF_CENTER,
    HDF_JUSTIFYMASK, HDF_LEFT, HDF_RIGHT, HDS_BUTTONS, HEADER_CONTROL_FORMAT_FLAGS, NMLVCUSTOMDRAW,
    WM_MOUSELEAVE,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    GWL_STYLE, GetWindowLongPtrW, WM_ERASEBKGND, WM_MOUSEMOVE, WM_PAINT, WM_PRINTCLIENT,
};

use super::drawing::track_mouse;
use super::items::ItemColumn;
use super::table::Column;
use super::{Ui, theme, with_ui};
use crate::lang::t;
use crate::win::common_controls::Message;
use crate::win::gdi::{Canvas, paint_window, shrink};
use crate::win::list::headings;
use crate::win::{List, Window};

/// The space around the text of a status label, with that of the cell
pub const LABEL_SPACE: i32 = 28;

fn text_format(format: HEADER_CONTROL_FORMAT_FLAGS) -> DRAW_TEXT_FORMAT {
    let side = match format & HDF_JUSTIFYMASK {
        HDF_RIGHT => DT_RIGHT,
        HDF_CENTER => DT_CENTER,
        _ => DT_LEFT,
    };
    side | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS
}

/// The width for the check box in the header of the vehicle table
const CHECK_ROOM: i32 = 24;

impl Ui {
    /// Draws the rows of a table and the empty area below them instead of Windows.
    pub fn draw_table(&self, table: List, draw: &NMLVCUSTOMDRAW) -> LRESULT {
        let canvas = Canvas(draw.nmcd.hdc);
        let result = match draw.nmcd.dwDrawStage {
            CDDS_PREPAINT => CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT,
            CDDS_ITEMPREPAINT => {
                let row = draw.nmcd.dwItemSpec;
                self.draw_row(table, canvas, row, draw.nmcd.uItemState & CDIS_HOT != 0);
                CDRF_SKIPDEFAULT
            }
            CDDS_POSTPAINT => {
                let mut rest = table.client_rect();
                rest.top = match table.len().checked_sub(1) {
                    Some(last) => table.full_cell_rect(last, 0).bottom,
                    None => table.header().client_rect().bottom,
                };
                if rest.top < rest.bottom {
                    canvas.fill(rest, self.surface(*table).1);
                }
                CDRF_DODEFAULT
            }
            _ => CDRF_DODEFAULT,
        };
        result as LRESULT
    }

    fn row_colors(&self, table: List, row: usize, is_hot: bool) -> (COLORREF, COLORREF) {
        let controls = &self.controls;
        let text = if table.0 == controls.list.table.0 {
            self.vehicle_color(row)
        } else if table.0 == controls.activity.table.0 {
            self.activity_color(row)
        } else {
            theme::TEXT
        };
        let background = if table.is_selected(row) {
            theme::ROW_SELECTED
        } else if is_hot {
            theme::ROW_HOT
        } else {
            self.surface(*table).0
        };
        (text, background)
    }

    fn draw_row(&self, table: List, canvas: Canvas, row: usize, is_hot: bool) {
        let controls = &self.controls;
        let is_vehicles = table.0 == controls.list.table.0;
        let is_items = table.0 == controls.items.table.0;
        let (color, background) = self.row_colors(table, row, is_hot);
        let line = table.full_cell_rect(row, 0);
        let stock = t("stock");
        let whole = RECT {
            left: 0,
            right: table.client_rect().right,
            ..line
        };
        canvas.fill_color(whole, background);
        let border = RECT {
            top: line.bottom - 1,
            ..whole
        };
        canvas.fill_color(border, theme::LINE);
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        for (index, heading) in headings(table.header()).enumerate() {
            let cell = RECT {
                left: line.left + heading.rect.left,
                right: line.left + heading.rect.right,
                ..line
            };
            if cell.right <= cell.left || cell.right <= whole.left || cell.left >= whole.right {
                continue;
            }
            let item_column = ItemColumn::ALL.get(index).filter(|_| is_items);
            if let Some(&column) = item_column.filter(|column| column.is_clickable()) {
                self.draw_item_cell(canvas, row, column);
                continue;
            }
            let mut area = shrink(cell, self.s(6), 0);
            if is_vehicles && index == Column::Name as usize {
                let state = if table.is_ticked(row) {
                    BST_CHECKED
                } else {
                    BST_UNCHECKED
                };
                let top = i32::midpoint(cell.top, cell.bottom) - self.s(7);
                self.draw_box(canvas, (area.left, top), state, true, false);
                area.left += self.s(21);
            }
            canvas.set_text_color(color);
            if is_vehicles
                && index == Column::Condition as usize
                && let Some(car) = self.table.car(row)
            {
                area.left = self.draw_gauge(canvas, area, car.condition, color, background);
            }
            if is_vehicles
                && index == Column::Status as usize
                && let Some(car) = self.table.car(row)
            {
                let label = self.state_label(&car);
                self.draw_label(canvas, area, &label, color, background);
                continue;
            }
            let text = table.cell(row, index);
            if is_vehicles && (text == "–" || text == stock) {
                canvas.set_text_color(theme::mix(background, color, 45));
            }
            canvas.text_in(area, &text, text_format(heading.format));
        }
    }

    /// The status on a rounded area in a shade of its color.
    fn draw_label(
        &self,
        canvas: Canvas,
        area: RECT,
        text: &str,
        color: COLORREF,
        background: COLORREF,
    ) {
        let height = self.s(18);
        let top = i32::midpoint(area.top, area.bottom) - height / 2;
        let width = canvas.text_size(text).cx + self.s(16);
        let label = RECT {
            top,
            bottom: top + height,
            right: area.right.min(area.left + width),
            ..area
        };
        let fill = if matches!(color, theme::TEXT | theme::LOCKED) {
            theme::FIELD
        } else {
            theme::mix(background, color, 16)
        };
        canvas.smooth_box(label, height / 2, fill, None);
        canvas.set_text_color(color);
        canvas.text_in(shrink(label, self.s(8), 0), text, text_format(HDF_LEFT));
    }

    /// A bar with the condition, if there is room for the number too. Returns where that starts.
    fn draw_gauge(
        &self,
        canvas: Canvas,
        area: RECT,
        share: f64,
        color: COLORREF,
        background: COLORREF,
    ) -> i32 {
        let gap = self.s(7);
        let width = area.right - area.left - canvas.text_size("100 %").cx - gap;
        if width < self.s(16) {
            return area.left;
        }
        let top = i32::midpoint(area.top, area.bottom) - self.s(2);
        let whole = RECT {
            left: area.left,
            top,
            right: area.left + width,
            bottom: top + self.s(4),
        };
        let empty = theme::mix(background, color, 12);
        canvas.smooth_box(whole, self.s(2), empty, None);
        let full = RECT {
            right: whole.left + (f64::from(width) * share.clamp(0.0, 1.0)).round() as i32,
            ..whole
        };
        let fill = theme::mix(background, color, 45);
        canvas.smooth_box(full, self.s(2), fill, None);
        whole.right + gap
    }

    /// Whether a point in the header of the vehicle table belongs to the check box.
    pub fn is_beside_check(&self, point: POINT) -> bool {
        point.x < self.s(CHECK_ROOM)
    }

    pub fn set_hot_title(&self, header: Window, column: Option<usize>) {
        let title = column.map(|column| (header, column));
        if self.hot_title.replace(title) != title {
            header.invalidate();
            track_mouse(header);
        }
    }

    fn paint_table_head(&self, header: Window, canvas: Canvas) {
        let rect = header.client_rect();
        canvas.fill(rect, self.surface(header).1);
        let line = RECT {
            top: rect.bottom - 1,
            ..rect
        };
        canvas.fill_color(line, theme::LINE);
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        for (index, heading) in headings(header).enumerate() {
            if heading.rect.right <= heading.rect.left {
                continue;
            }
            let area = shrink(heading.rect, self.s(6), 0);
            let is_hot = self.hot_title.get() == Some((header, index));
            if is_hot {
                let mut mark = shrink(heading.rect, 1, self.s(2));
                if index == 0 && header == self.controls.list.table.header() {
                    // Not below the check box
                    mark.left += self.s(CHECK_ROOM);
                }
                canvas.smooth_box(mark, self.s(4), theme::BUTTON_DOWN, None);
            }
            canvas.set_text_color(if is_hot { theme::TEXT } else { theme::MUTED });
            canvas.text_in(area, &heading.text, text_format(heading.format));
        }
    }
}

/// The title below a point, if a click on it sorts the table.
fn title_at(header: Window, point: POINT) -> Option<usize> {
    // SAFETY: Works with any handle.
    let style = unsafe { GetWindowLongPtrW(header.0, GWL_STYLE) } as u32;
    if style & HDS_BUTTONS == 0 {
        return None;
    }
    headings(header).position(|heading| {
        (heading.rect.left..heading.rect.right).contains(&point.x)
            && !heading.text.trim().is_empty()
    })
}

/// The messages of the header of a table.
pub fn on_table_head(message: Message) -> Option<LRESULT> {
    let header = message.window;
    match message.id {
        WM_MOUSEMOVE => {
            let column = title_at(header, message.point());
            with_ui(|ui| ui.set_hot_title(header, column));
            None
        }
        WM_MOUSELEAVE => {
            with_ui(|ui| ui.set_hot_title(header, None));
            None
        }
        WM_ERASEBKGND => Some(1),
        WM_PRINTCLIENT => {
            with_ui(|ui| ui.paint_table_head(header, Canvas(message.wparam as HDC)));
            Some(0)
        }
        WM_PAINT => with_ui(|ui| {
            paint_window(header, |canvas| ui.paint_table_head(header, canvas));
            0
        }),
        _ => None,
    }
}
