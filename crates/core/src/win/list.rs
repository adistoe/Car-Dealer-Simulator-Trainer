//! Tables (list views).

use std::ops::Deref;

use trainer_common::wide::{from_wide, wide};
use windows_sys::Win32::Foundation::{COLORREF, LPARAM, POINT, RECT, WPARAM};
use windows_sys::Win32::UI::Controls::{
    HDI_FORMAT, HDI_TEXT, HDITEMW, HDM_GETITEMCOUNT, HDM_GETITEMRECT, HDM_GETITEMW,
    HEADER_CONTROL_FORMAT_FLAGS, LVCF_FMT, LVCF_TEXT, LVCF_WIDTH, LVCOLUMNW, LVCOLUMNW_FORMAT,
    LVHITTESTINFO, LVIF_PARAM, LVIF_TEXT, LVIR_BOUNDS, LVIR_LABEL, LVIS_FOCUSED, LVIS_SELECTED,
    LVIS_STATEIMAGEMASK, LVITEMW, LVM_DELETEITEM, LVM_ENSUREVISIBLE, LVM_GETCOLUMNWIDTH,
    LVM_GETHEADER, LVM_GETITEMCOUNT, LVM_GETITEMRECT, LVM_GETITEMSTATE, LVM_GETITEMTEXTW,
    LVM_GETITEMW, LVM_GETNEXTITEM, LVM_GETSUBITEMRECT, LVM_INSERTCOLUMNW, LVM_INSERTITEMW,
    LVM_REDRAWITEMS, LVM_SETBKCOLOR, LVM_SETCOLUMNW, LVM_SETCOLUMNWIDTH,
    LVM_SETEXTENDEDLISTVIEWSTYLE, LVM_SETITEMSTATE, LVM_SETITEMTEXTW, LVM_SETITEMW,
    LVM_SETSELECTIONMARK, LVM_SETTEXTBKCOLOR, LVM_SETTEXTCOLOR, LVM_SUBITEMHITTEST, LVNI_SELECTED,
};

use super::Window;

/// State images of the check boxes, shifted to their place in the item state
const UNTICKED: u32 = 1 << 12;
const TICKED: u32 = 2 << 12;

#[derive(Clone, Copy, Debug)]
pub struct List(pub Window);

impl Deref for List {
    type Target = Window;

    fn deref(&self) -> &Window {
        &self.0
    }
}

impl List {
    /// Sends a message with a structure that Windows reads or fills.
    fn send_struct<T>(self, message: u32, wparam: WPARAM, data: &mut T) -> isize {
        // SAFETY: Every message below gets the structure that belongs to it.
        unsafe { self.0.send(message, wparam, (&raw mut *data) as LPARAM) }
    }

    pub fn set_extended_style(self, style: u32) {
        self.send_number(LVM_SETEXTENDEDLISTVIEWSTYLE, 0, style as LPARAM);
    }

    /// The colors of the rows and of the empty area.
    pub fn set_colors(self, text: COLORREF, background: COLORREF) {
        self.send_number(LVM_SETTEXTCOLOR, 0, text as LPARAM);
        self.send_number(LVM_SETTEXTBKCOLOR, 0, background as LPARAM);
        self.send_number(LVM_SETBKCOLOR, 0, background as LPARAM);
    }

    pub fn header(self) -> Window {
        Window(self.send_number(LVM_GETHEADER, 0, 0) as _)
    }

    pub fn insert_column(self, index: usize, width: i32, format: LVCOLUMNW_FORMAT) {
        let mut text = wide(" ");
        let mut column = LVCOLUMNW {
            mask: LVCF_WIDTH | LVCF_TEXT | LVCF_FMT,
            fmt: format,
            cx: width,
            pszText: text.as_mut_ptr(),
            ..Default::default()
        };
        self.send_struct(LVM_INSERTCOLUMNW, index, &mut column);
    }

    pub fn set_column_title(self, index: usize, title: &str) {
        let mut text = wide(title);
        let mut column = LVCOLUMNW {
            mask: LVCF_TEXT,
            pszText: text.as_mut_ptr(),
            ..Default::default()
        };
        self.send_struct(LVM_SETCOLUMNW, index, &mut column);
    }

    pub fn column_width(self, index: usize) -> i32 {
        self.send_number(LVM_GETCOLUMNWIDTH, index, 0) as i32
    }

    pub fn set_column_width(self, index: usize, width: i32) {
        if self.column_width(index) != width {
            self.send_number(LVM_SETCOLUMNWIDTH, index, width as LPARAM);
        }
    }

    pub fn len(self) -> usize {
        self.send_number(LVM_GETITEMCOUNT, 0, 0) as usize
    }

    pub fn is_empty(self) -> bool {
        self.len() == 0
    }

    pub fn insert_row(self, row: usize) {
        let mut text = [0];
        let mut item = LVITEMW {
            mask: LVIF_TEXT,
            iItem: row as i32,
            pszText: text.as_mut_ptr(),
            ..Default::default()
        };
        self.send_struct(LVM_INSERTITEMW, 0, &mut item);
    }

    pub fn delete_row(self, row: usize) {
        self.send_number(LVM_DELETEITEM, row, 0);
    }

    /// Adds or deletes rows at the end.
    pub fn resize(self, rows: usize) {
        for row in (rows..self.len()).rev() {
            self.delete_row(row);
        }
        for row in self.len()..rows {
            self.insert_row(row);
        }
    }

    pub fn cell(self, row: usize, column: usize) -> String {
        let mut text = [0; 512];
        let mut item = LVITEMW {
            iSubItem: column as i32,
            pszText: text.as_mut_ptr(),
            cchTextMax: text.len() as i32,
            ..Default::default()
        };
        self.send_struct(LVM_GETITEMTEXTW, row, &mut item);
        from_wide(&text)
    }

    /// Changes a cell without flicker if it is the same.
    pub fn set_cell(self, row: usize, column: usize, text: &str) {
        if self.cell(row, column) == text {
            return;
        }
        let mut text = wide(text);
        let mut item = LVITEMW {
            iSubItem: column as i32,
            pszText: text.as_mut_ptr(),
            ..Default::default()
        };
        self.send_struct(LVM_SETITEMTEXTW, row, &mut item);
    }

    /// The number that belongs to a row.
    pub fn row_data(self, row: usize) -> isize {
        let mut item = LVITEMW {
            mask: LVIF_PARAM,
            iItem: row as i32,
            ..Default::default()
        };
        self.send_struct(LVM_GETITEMW, 0, &mut item);
        item.lParam
    }

    pub fn set_row_data(self, row: usize, data: isize) {
        let mut item = LVITEMW {
            mask: LVIF_PARAM,
            iItem: row as i32,
            lParam: data,
            ..Default::default()
        };
        self.send_struct(LVM_SETITEMW, 0, &mut item);
    }

    /// Changes the state of a row, or of all rows for `None`.
    fn set_state(self, row: Option<usize>, state: u32, mask: u32) {
        let mut item = LVITEMW {
            state,
            stateMask: mask,
            ..Default::default()
        };
        self.send_struct(LVM_SETITEMSTATE, row.unwrap_or(usize::MAX), &mut item);
    }

    fn state(self, row: usize, mask: u32) -> u32 {
        self.send_number(LVM_GETITEMSTATE, row, mask as LPARAM) as u32
    }

    pub fn is_ticked(self, row: usize) -> bool {
        self.state(row, LVIS_STATEIMAGEMASK) == TICKED
    }

    pub fn tick(self, row: usize, on: bool) {
        self.set_state(
            Some(row),
            if on { TICKED } else { UNTICKED },
            LVIS_STATEIMAGEMASK,
        );
    }

    pub fn is_selected(self, row: usize) -> bool {
        self.state(row, LVIS_SELECTED) != 0
    }

    pub fn select(self, row: usize, on: bool) {
        self.set_state(Some(row), if on { LVIS_SELECTED } else { 0 }, LVIS_SELECTED);
    }

    pub fn select_none(self) {
        self.set_state(None, 0, LVIS_SELECTED);
    }

    /// Selects a row like a click does.
    pub fn focus_row(self, row: usize) {
        let state = LVIS_SELECTED | LVIS_FOCUSED;
        self.set_state(Some(row), state, state);
        self.send_number(LVM_SETSELECTIONMARK, 0, row as LPARAM);
    }

    /// Scrolls to a row.
    pub fn show_row(self, row: usize) {
        self.send_number(LVM_ENSUREVISIBLE, row, 0);
    }

    pub fn selected_rows(self) -> Vec<usize> {
        let next = |row: isize| {
            let next = self.send_number(LVM_GETNEXTITEM, row as WPARAM, LVNI_SELECTED as LPARAM);
            (next >= 0).then_some(next)
        };
        std::iter::successors(next(-1), |&row| next(row))
            .map(|row| row as usize)
            .collect()
    }

    /// The row and column at a position in the table.
    pub fn hit_test(self, point: POINT) -> Option<(usize, usize)> {
        let mut hit = LVHITTESTINFO {
            pt: point,
            ..Default::default()
        };
        self.send_struct(LVM_SUBITEMHITTEST, 0, &mut hit);
        Some((
            usize::try_from(hit.iItem).ok()?,
            usize::try_from(hit.iSubItem).ok()?,
        ))
    }

    pub fn cell_rect(self, row: usize, column: usize) -> RECT {
        if column == 0 {
            let mut rect = RECT {
                left: LVIR_LABEL as i32,
                ..Default::default()
            };
            self.send_struct(LVM_GETITEMRECT, row, &mut rect);
            return rect;
        }
        self.full_cell_rect(row, column)
    }

    /// Like `cell_rect`, but for the first column the whole row.
    pub fn full_cell_rect(self, row: usize, column: usize) -> RECT {
        let mut rect = RECT {
            left: LVIR_BOUNDS as i32,
            top: column as i32,
            ..Default::default()
        };
        self.send_struct(LVM_GETSUBITEMRECT, row, &mut rect);
        rect
    }

    pub fn redraw_row(self, row: usize) {
        self.send_number(LVM_REDRAWITEMS, row, row as LPARAM);
    }
}

/// A column title.
pub struct Heading {
    pub rect: RECT,
    pub text: String,
    pub format: HEADER_CONTROL_FORMAT_FLAGS,
}

/// The column titles of a table by the index of their column.
pub fn headings(header: Window) -> impl Iterator<Item = Heading> {
    let count = header.send_number(HDM_GETITEMCOUNT, 0, 0).max(0) as usize;
    (0..count).map(move |index| {
        let mut rect = RECT::default();
        let mut text = [0; 128];
        let mut item = HDITEMW {
            mask: HDI_TEXT | HDI_FORMAT,
            pszText: text.as_mut_ptr(),
            cchTextMax: text.len() as i32,
            ..Default::default()
        };
        // SAFETY: The header fills the structures, and the size matches the buffer.
        unsafe {
            header.send(HDM_GETITEMRECT, index, (&raw mut rect) as LPARAM);
            header.send(HDM_GETITEMW, index, (&raw mut item) as LPARAM);
        }
        Heading {
            rect,
            text: from_wide(&text),
            format: item.fmt,
        }
    })
}
