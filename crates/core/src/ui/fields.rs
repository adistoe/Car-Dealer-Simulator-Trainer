//! Input fields and drop-down lists. The panel draws the boxes behind the fields.

use trainer_common::wide::from_wide;
use windows_sys::Win32::Foundation::{LPARAM, LRESULT, RECT, WPARAM};
use windows_sys::Win32::Graphics::Gdi::{
    DT_END_ELLIPSIS, DT_LEFT, DT_NOPREFIX, DT_SINGLELINE, DT_VCENTER, HDC, RDW_FRAME, RDW_UPDATENOW,
};
use windows_sys::Win32::UI::Controls::{
    DRAWITEMSTRUCT, EM_GETCUEBANNER, EM_GETRECT, ODS_COMBOBOXEDIT, ODS_SELECTED,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    CB_SETITEMHEIGHT, SWP_HIDEWINDOW, SWP_NOMOVE, SWP_NOSIZE, SWP_SHOWWINDOW, WINDOWPOS,
    WM_CTLCOLORLISTBOX, WM_ENABLE, WM_ERASEBKGND, WM_KILLFOCUS, WM_NCPAINT, WM_PAINT,
    WM_PRINTCLIENT, WM_SETFOCUS, WM_WINDOWPOSCHANGED, WM_WINDOWPOSCHANGING,
};

use super::theme::{self, Theme};
use super::{Ui, with_ui};
use crate::win::common_controls::{Message, cloak};
use crate::win::gdi::{Canvas, WindowCanvas, draw_edge, paint_window, shrink};
use crate::win::{Combo, Window};

const TEXT_FORMAT: u32 = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS;

/// The box behind a field, or the darker one behind a table or a choice.
#[derive(Clone, Copy)]
pub struct FieldBox {
    pub window: Window,
    pub rect: RECT,
    pub is_well: bool,
}

/// Makes a drop-down list as high as a button.
pub fn set_combo_height(combo: Window, theme: &Theme) {
    const CLOSED: WPARAM = WPARAM::MAX;
    let height = theme.scale(26);
    combo.send_number(CB_SETITEMHEIGHT, 0, theme.scale(24) as LPARAM);
    combo.send_number(CB_SETITEMHEIGHT, CLOSED, height as LPARAM);
    // The control adds its own frame.
    let frame = combo.client_rect().bottom - height;
    combo.send_number(CB_SETITEMHEIGHT, CLOSED, (height - frame) as LPARAM);
}

impl Ui {
    pub fn paint_boxes(&self, canvas: Canvas) {
        for field in self.layout.boxes.get().iter() {
            if field.is_well {
                canvas.smooth_box(field.rect, self.s(6), theme::WELL, None);
            } else {
                self.paint_field(canvas, field.rect, field.window.has_focus());
            }
        }
    }

    pub fn paint_field(&self, canvas: Canvas, rect: RECT, has_focus: bool) {
        let edge = has_focus.then(|| (theme::FOCUS, self.s(2)));
        canvas.smooth_box(rect, self.s(5), theme::FIELD, edge);
    }

    fn redraw_box(&self, field: Window) {
        let boxes = self.layout.boxes.get();
        if let Some(field) = boxes.iter().find(|at| at.window == field) {
            self.content.invalidate_rect(field.rect);
        }
    }

    /// A click next to the text still belongs to the field.
    pub fn focus_field(&self, message: Message) {
        let point = message.point();
        let boxes = self.layout.boxes.get();
        let hit = boxes.iter().find(|field| {
            let RECT {
                left,
                top,
                right,
                bottom,
            } = field.rect;
            !field.is_well && (left..right).contains(&point.x) && (top..bottom).contains(&point.y)
        });
        if let Some(field) = hit.filter(|field| field.window.is_enabled()) {
            field.window.focus();
        }
    }

    fn paint_combo(&self, window: Window, canvas: Canvas) {
        let combo = Combo(window);
        let rect = window.client_rect();
        canvas.fill(rect, self.surface(window).1);
        self.paint_field(canvas, rect, window.has_focus() || combo.is_open());
        let is_enabled = window.is_enabled();
        let color = if is_enabled {
            theme::TEXT
        } else {
            theme::TEXT_OFF
        };
        let mut area = shrink(rect, self.s(9), 0);
        area.right -= self.s(16);
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        canvas.set_text_color(color);
        canvas.text_in(
            area,
            &combo.selected_text().unwrap_or_default(),
            TEXT_FORMAT,
        );
        let center = (
            rect.right - self.s(13),
            i32::midpoint(rect.top, rect.bottom),
        );
        self.draw_chevron(canvas, center, true, theme::MUTED);
    }

    /// Draws an entry of a drop-down list, or its text in the closed list.
    pub fn draw_entry(&self, item: &DRAWITEMSTRUCT) {
        let Some(text) = Combo(Window(item.hwndItem)).entry_text(item.itemID as usize) else {
            return;
        };
        let canvas = Canvas(item.hDC);
        let is_closed = item.itemState & ODS_COMBOBOXEDIT != 0;
        canvas.fill(item.rcItem, &self.theme.field);
        let mut area = item.rcItem;
        if is_closed {
            area.left = self.s(9);
        } else {
            if item.itemState & ODS_SELECTED != 0 {
                let mark = shrink(area, self.s(2), self.s(1));
                canvas.smooth_box(mark, self.s(4), theme::ACCENT, None);
            }
            area = shrink(area, self.s(9), 0);
        }
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        canvas.set_text_color(theme::TEXT);
        canvas.text_in(area, &text, TEXT_FORMAT);
    }
}

/// Windows draws the hint of an empty field too dark.
fn paint_hint(field: Window) {
    let mut hint = [0; 64];
    let mut rect = RECT::default();
    // SAFETY: The sizes match the buffer and the structure.
    unsafe {
        let size = hint.len() as LPARAM;
        field.send(EM_GETCUEBANNER, hint.as_mut_ptr() as WPARAM, size);
        field.send(EM_GETRECT, 0, (&raw mut rect) as LPARAM);
    }
    let hint = from_wide(&hint);
    if hint.is_empty() || field.has_focus() || !field.text().is_empty() {
        return;
    }
    with_ui(|ui| {
        let screen = WindowCanvas::new(field);
        let canvas = screen.canvas;
        canvas.fill(rect, &ui.theme.field);
        let _font = canvas.select(&ui.theme.font);
        canvas.set_transparent();
        canvas.set_text_color(theme::MUTED);
        canvas.text_in(rect, &hint, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
    });
}

/// The messages of an input field.
pub fn on_field(message: Message) -> Option<LRESULT> {
    let field = message.window;
    match message.id {
        WM_PAINT => {
            let result = message.default();
            paint_hint(field);
            Some(result)
        }
        WM_SETFOCUS | WM_KILLFOCUS => {
            let result = message.default();
            field.invalidate();
            with_ui(|ui| ui.redraw_box(field));
            Some(result)
        }
        _ => None,
    }
}

/// The messages of the open part of a drop-down list. Windows would let it slide down with a white
/// line at the end. It does not do that with a visible window, so the list is shown a bit earlier,
/// and only appears on the screen when it is painted.
pub fn on_open_list(message: Message) -> Option<LRESULT> {
    let list = message.window;
    // SAFETY: Windows sends this structure with both messages about the position.
    let position = || unsafe { &mut *(message.lparam as *mut WINDOWPOS) };
    let result = match message.id {
        WM_WINDOWPOSCHANGING => {
            let result = message.default();
            let position = position();
            let stays = SWP_NOMOVE | SWP_NOSIZE | SWP_HIDEWINDOW;
            let is_placed = position.flags & stays == 0;
            if is_placed && !list.is_visible() && Combo(list.partner()).is_open() {
                cloak(list, true);
                position.flags |= SWP_SHOWWINDOW;
            }
            result
        }
        WM_WINDOWPOSCHANGED => {
            let is_shown = position().flags & SWP_SHOWWINDOW != 0;
            let result = message.default();
            if is_shown {
                list.redraw_all(RDW_UPDATENOW | RDW_FRAME);
                cloak(list, false);
            }
            result
        }
        WM_NCPAINT => {
            let result = message.default();
            draw_edge(list, theme::BUTTON);
            result
        }
        _ => return None,
    };
    Some(result)
}

/// The messages of a drop-down list.
pub fn on_combo(message: Message) -> Option<LRESULT> {
    let combo = message.window;
    match message.id {
        WM_CTLCOLORLISTBOX => with_ui(|ui| ui.color_field(Canvas(message.wparam as HDC))),
        WM_ERASEBKGND => Some(1),
        WM_PRINTCLIENT => {
            with_ui(|ui| ui.paint_combo(combo, Canvas(message.wparam as HDC)));
            Some(0)
        }
        WM_PAINT => with_ui(|ui| {
            paint_window(combo, |canvas| ui.paint_combo(combo, canvas));
            0
        }),
        WM_SETFOCUS | WM_KILLFOCUS | WM_ENABLE => {
            let result = message.default();
            combo.invalidate();
            Some(result)
        }
        _ => None,
    }
}
