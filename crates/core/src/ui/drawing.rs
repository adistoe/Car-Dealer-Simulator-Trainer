//! Draws cards, buttons and the table header.

use windows_sys::Win32::Foundation::{COLORREF, LRESULT, RECT};
use windows_sys::Win32::Graphics::Gdi::{
    DT_CENTER, DT_END_ELLIPSIS, DT_LEFT, DT_NOPREFIX, DT_RIGHT, DT_SINGLELINE, DT_VCENTER, HDC,
};
use windows_sys::Win32::UI::Controls::{
    BST_INDETERMINATE, BST_UNCHECKED, CDDS_PREPAINT, CDIS_HOT, CDRF_DODEFAULT, CDRF_SKIPDEFAULT,
    DLG_BUTTON_CHECK_STATE, DRAWITEMSTRUCT, NM_CUSTOMDRAW, NMCUSTOMDRAW, ODS_DISABLED, ODS_FOCUS,
    ODS_NOFOCUSRECT, ODS_SELECTED, PBM_GETPOS, PBM_GETRANGE, PBM_SETPOS, PBM_SETRANGE32,
    WM_MOUSELEAVE,
};
use windows_sys::Win32::UI::Input::KeyboardAndMouse::{
    TME_LEAVE, TRACKMOUSEEVENT, TrackMouseEvent,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    BM_GETCHECK, BN_CLICKED, IDC_HAND, LoadCursorW, SetCursor, UISF_HIDEFOCUS, WM_COMMAND,
    WM_DRAWITEM, WM_ERASEBKGND, WM_LBUTTONDBLCLK, WM_LBUTTONDOWN, WM_MOUSEMOVE, WM_NCCALCSIZE,
    WM_NCPAINT, WM_NOTIFY, WM_PAINT, WM_PRINTCLIENT, WM_QUERYUISTATE, WM_RBUTTONUP, WM_SETCURSOR,
    WM_SIZE,
};

use super::controls::id;
use super::format::percent;
use super::layout::Scope;
use super::rows::on_table_head;
use super::sections::Section;
use super::{Ui, theme, with_ui};
use crate::game::types::Lock;
use crate::lang::t;
use crate::win::Window;
use crate::win::common_controls::Message;
use crate::win::gdi::{Canvas, paint_window, shrink};

/// The buttons in the blue of the logo
const MAIN_ACTIONS: [u16; 7] = [
    id::REPAIR,
    id::TELEPORT,
    id::PAINT,
    id::SELL,
    id::SPAWN,
    id::ADD_ITEM,
    id::TUNE,
];

#[derive(Clone, Copy, PartialEq, Eq)]
pub(super) enum Look {
    Normal,
    Hot,
    Down,
    Off,
}

impl Ui {
    pub fn paint_panel(&self, panel: Window, canvas: Canvas) {
        let rect = panel.client_rect();
        let is_bar = panel == self.bar;
        canvas.fill(
            rect,
            if is_bar {
                &self.theme.card
            } else {
                &self.theme.background
            },
        );
        if is_bar {
            return;
        }
        let top = -self.scroll_position();
        let brand = RECT {
            top,
            bottom: top + self.s(3),
            ..rect
        };
        canvas.fill_color(brand, theme::BRAND);
        for card in self.layout.cards.get().iter() {
            canvas.smooth_box(card.rect, self.s(8), theme::CARD, None);
        }
        self.paint_boxes(canvas);
    }

    pub fn draw_button(&self, item: &DRAWITEMSTRUCT) {
        let button = Window(item.hwndItem);
        let canvas = Canvas(item.hDC);
        let look = if item.itemState & ODS_DISABLED != 0 {
            Look::Off
        } else if item.itemState & ODS_SELECTED != 0 {
            Look::Down
        } else if self.hot.get() == Some(button) {
            Look::Hot
        } else {
            Look::Normal
        };
        let id = item.CtlID as u16;
        let section = id
            .checked_sub(id::SECTION)
            .and_then(|i| Section::ALL.get(usize::from(i)));
        let shows_focus = item.itemState & (ODS_FOCUS | ODS_NOFOCUSRECT) == ODS_FOCUS;
        let edge = shows_focus.then(|| (theme::FOCUS, self.s(2)));
        canvas.set_transparent();
        match section {
            Some(&section) => self.draw_section_head(canvas, item.rcItem, section, look, edge),
            None => {
                canvas.fill(item.rcItem, self.surface(button).1);
                if id == id::SHOP {
                    self.draw_shop_sign(canvas, item.rcItem, look, edge);
                } else {
                    self.draw_plain_button(canvas, item.rcItem, button, look, edge);
                }
            }
        }
    }

    /// The button covers the top of its card, so it draws the round corners again.
    fn draw_section_head(
        &self,
        canvas: Canvas,
        rect: RECT,
        section: Section,
        look: Look,
        edge: Option<(COLORREF, i32)>,
    ) {
        let is_open = self.is_section_open(section);
        canvas.fill(rect, &self.theme.background);
        let card = RECT {
            left: rect.left - 1,
            top: rect.top - 1,
            right: rect.right + 1,
            bottom: rect.bottom + if is_open { self.s(20) } else { 1 },
        };
        canvas.smooth_box(card, self.s(8), theme::CARD, None);
        let is_hot = matches!(look, Look::Hot | Look::Down);
        if is_hot || edge.is_some() {
            let fill = if is_hot { theme::CARD_HOT } else { theme::CARD };
            canvas.smooth_box(shrink(rect, self.s(2), self.s(2)), self.s(6), fill, edge);
        }
        let center = (rect.left + self.s(16), i32::midpoint(rect.top, rect.bottom));
        let (title_color, color) = match look {
            Look::Off => (theme::TEXT_OFF, theme::TEXT_OFF),
            _ => (theme::TEXT, theme::MUTED),
        };
        self.draw_chevron(canvas, center, is_open, color);
        let format = DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
        let mut area = rect;
        area.left += self.s(30);
        let title = t(section.title());
        {
            let _font = canvas.select(&self.theme.section);
            canvas.set_text_color(title_color);
            canvas.text_in(area, title, format | DT_LEFT);
            area.left += canvas.text_size(title).cx + self.s(24);
        }
        area.right -= self.s(12);
        let _font = canvas.select(&self.theme.font);
        canvas.set_text_color(color);
        canvas.text_in(
            area,
            &self.section_summary(section),
            format | DT_RIGHT | DT_END_ELLIPSIS,
        );
    }

    /// Points down, or to the right.
    pub fn draw_chevron(&self, canvas: Canvas, (x, y): (i32, i32), is_down: bool, color: COLORREF) {
        let scale = self.theme.dpi as f32 / 96.0;
        let points =
            [(-3.5, -1.75), (0.0, 1.75), (3.5, -1.75)].map(|(along, across): (f32, f32)| {
                let (dx, dy) = if is_down {
                    (along, across)
                } else {
                    (across, along)
                };
                (x as f32 + dx * scale, y as f32 + dy * scale)
            });
        canvas.smooth_lines(&points, color, 1.6 * scale);
    }

    /// Rounded buttons: blue for the main actions, gray for the rest.
    fn draw_plain_button(
        &self,
        canvas: Canvas,
        rect: RECT,
        button: Window,
        look: Look,
        edge: Option<(COLORREF, i32)>,
    ) {
        let id = button.id();
        let scope = id
            .checked_sub(id::SCOPE)
            .and_then(|i| Scope::ALL.get(usize::from(i)).copied());
        let store = id
            .checked_sub(id::STORE)
            .filter(|&store| store < 2)
            .map(|store| store == self.items.store.get() as u16);
        // Buttons of a choice are calmer than those that do something.
        let chosen = scope
            .map(|scope| scope == self.layout.scope.get())
            .or(store);
        let is_blue = MAIN_ACTIONS.contains(&id) || self.dialog.suggested.get() == Some(button);
        let (fill, text_color) = match (chosen, is_blue, look) {
            (Some(_), _, Look::Off) => (theme::WELL, theme::TEXT_OFF),
            (Some(true), _, _) => (theme::BUTTON, theme::ACCENT_TEXT),
            (Some(false), _, Look::Normal) => (theme::WELL, theme::MUTED),
            (Some(false), _, _) => (theme::CARD_HOT, theme::TEXT),
            (_, _, Look::Off) => (theme::BUTTON_OFF, theme::TEXT_OFF),
            (_, true, Look::Down) => (theme::ACCENT_DOWN, theme::ACCENT_TEXT),
            (_, true, Look::Hot) => (theme::ACCENT_HOT, theme::ACCENT_TEXT),
            (_, true, Look::Normal) => (theme::ACCENT, theme::ACCENT_TEXT),
            (_, false, Look::Down) => (theme::BUTTON_DOWN, theme::TEXT),
            (_, false, Look::Hot) => (theme::BUTTON_HOT, theme::TEXT),
            (_, false, Look::Normal) => (theme::BUTTON, theme::TEXT),
        };
        canvas.smooth_box(rect, self.s(5), fill, edge);
        let _font = canvas.select(if is_blue || chosen == Some(true) {
            &self.theme.bold
        } else {
            &self.theme.font
        });
        let lock = self
            .current_lock()
            .filter(|_| scope == Some(Scope::Current));
        canvas.set_text_color(match lock {
            Some(Lock::Hard) => theme::HARD,
            Some(_) => theme::BY_USER,
            None => text_color,
        });
        let text = scope.map_or_else(|| button.text(), |scope| self.scope_text(scope));
        let margin = if rect.right - rect.left < self.s(60) {
            2
        } else {
            10
        };
        let format = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX;
        canvas.text_in(shrink(rect, self.s(margin), 0), &text, format);
    }

    /// The box of a check box, 14 pixels wide at 100 %.
    pub fn draw_box(
        &self,
        canvas: Canvas,
        (x, y): (i32, i32),
        state: DLG_BUTTON_CHECK_STATE,
        is_enabled: bool,
        is_hot: bool,
    ) {
        let size = self.s(14);
        let area = RECT {
            left: x,
            top: y,
            right: x + size,
            bottom: y + size,
        };
        let is_empty = state == BST_UNCHECKED;
        let fill = match (is_empty, is_enabled, is_hot) {
            (_, false, _) => theme::BUTTON_OFF,
            (true, _, false) => theme::BUTTON,
            (true, _, true) => theme::BUTTON_HOT,
            (false, _, false) => theme::TICK,
            (false, _, true) => theme::TICK_HOT,
        };
        let edge = (is_empty && is_enabled).then(|| (theme::BORDER, self.s(1)));
        canvas.smooth_box(area, self.s(4), fill, edge);
        let marks: &[(f32, f32)] = match state {
            BST_UNCHECKED => return,
            BST_INDETERMINATE => &[(4.0, 7.0), (10.0, 7.0)],
            _ => &[(3.5, 7.3), (6.0, 9.8), (10.6, 4.6)],
        };
        let scale = size as f32 / 14.0;
        let points: Vec<_> = marks
            .iter()
            .map(|(dx, dy)| (x as f32 + dx * scale, y as f32 + dy * scale))
            .collect();
        let color = if is_enabled {
            theme::ACCENT_TEXT
        } else {
            theme::TEXT_OFF
        };
        canvas.smooth_lines(&points, color, 1.8 * scale);
    }

    /// Returns the width.
    pub fn draw_switch(
        &self,
        canvas: Canvas,
        (x, y): (i32, i32),
        is_on: bool,
        is_enabled: bool,
        is_hot: bool,
    ) -> i32 {
        let (width, height) = (self.s(26), self.s(14));
        let area = RECT {
            left: x,
            top: y,
            right: x + width,
            bottom: y + height,
        };
        let fill = match (is_on, is_enabled, is_hot) {
            (_, false, _) => theme::BUTTON_OFF,
            (true, _, false) => theme::TICK,
            (true, _, true) => theme::TICK_HOT,
            (false, _, false) => theme::SWITCH,
            (false, _, true) => theme::SWITCH_HOT,
        };
        canvas.smooth_box(area, height / 2, fill, None);
        let size = self.s(10);
        let gap = (height - size) / 2;
        let left = if is_on {
            area.right - gap - size
        } else {
            x + gap
        };
        let knob = RECT {
            left,
            top: y + gap,
            right: left + size,
            bottom: y + gap + size,
        };
        let color = match (is_on, is_enabled) {
            (_, false) => theme::TEXT_OFF,
            (true, _) => theme::ACCENT_TEXT,
            (false, _) => theme::KNOB,
        };
        canvas.smooth_box(knob, size / 2, color, None);
        width
    }

    /// Draws a check box or a switch instead of Windows.
    pub fn draw_check(&self, draw: &NMCUSTOMDRAW) -> LRESULT {
        if draw.dwDrawStage != CDDS_PREPAINT {
            return CDRF_DODEFAULT as LRESULT;
        }
        let check = Window(draw.hdr.hwndFrom);
        let is_hot = draw.uItemState & CDIS_HOT != 0;
        Canvas(draw.hdc).buffered_part(draw.rc, |canvas| {
            self.paint_check(canvas, check, draw.rc, is_hot);
        });
        CDRF_SKIPDEFAULT as LRESULT
    }

    fn paint_check(&self, canvas: Canvas, check: Window, rect: RECT, is_hot: bool) {
        canvas.fill(rect, &self.theme.card);
        let is_enabled = check.is_enabled();
        let is_hot = is_enabled && is_hot;
        let state = check.send_number(BM_GETCHECK, 0, 0) as DLG_BUTTON_CHECK_STATE;
        let at = (rect.left, i32::midpoint(rect.top, rect.bottom) - self.s(7));
        let width = if self.controls.groups.checks.contains(&check) {
            self.draw_switch(canvas, at, state != BST_UNCHECKED, is_enabled, is_hot)
        } else {
            self.draw_box(canvas, at, state, is_enabled, is_hot);
            self.s(14)
        };
        let text = check.text();
        let mut area = rect;
        area.left += width + self.s(7);
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        canvas.set_text_color(if is_enabled {
            theme::TEXT
        } else {
            theme::TEXT_OFF
        });
        let format = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
        canvas.text_in(area, &text, format | DT_END_ELLIPSIS);
        let hides_focus = check.send_number(WM_QUERYUISTATE, 0, 0) as u32 & UISF_HIDEFOCUS != 0;
        if check.has_focus() && !hides_focus && !text.is_empty() {
            let end = area.right.min(area.left + canvas.text_size(&text).cx);
            let y = (rect.bottom - self.s(2)) as f32;
            let line = [(area.left as f32, y), (end as f32, y)];
            canvas.smooth_lines(&line, theme::FOCUS, self.s(2) as f32);
        }
    }

    /// A slim bar with the percentage next to it.
    fn paint_progress(&self, progress: Window, canvas: Canvas) {
        let rect = progress.client_rect();
        canvas.fill(rect, self.surface(progress).1);
        let steps = progress.send_number(PBM_GETRANGE, 0, 0).max(1);
        let share = progress.send_number(PBM_GETPOS, 0, 0) as f64 / steps as f64;
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        canvas.set_text_color(theme::MUTED);
        let format = DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
        canvas.text_in(rect, &percent(share), format);
        let height = self.s(6);
        let top = i32::midpoint(rect.top, rect.bottom) - height / 2;
        let whole = RECT {
            left: 0,
            top,
            right: rect.right - canvas.text_size("100 %").cx - self.s(10),
            bottom: top + height,
        };
        canvas.smooth_box(whole, height / 2, theme::GAUGE_EMPTY, None);
        if share > 0.0 {
            let width = (f64::from(whole.right) * share.min(1.0)).round() as i32;
            let done = RECT {
                right: width.max(height),
                ..whole
            };
            canvas.smooth_box(done, height / 2, theme::TICK_HOT, None);
        }
    }

    /// Draws everything again that shows a summary.
    pub fn redraw_heads(&self) {
        for button in self.controls.heads.iter().chain(&self.controls.list.scope) {
            button.invalidate();
        }
    }
}

/// Asks for `WM_MOUSELEAVE`.
pub fn track_mouse(window: Window) {
    let mut track = TRACKMOUSEEVENT {
        cbSize: size_of::<TRACKMOUSEEVENT>() as u32,
        dwFlags: TME_LEAVE,
        hwndTrack: window.0,
        ..Default::default()
    };
    // SAFETY: The structure is complete.
    unsafe { TrackMouseEvent(&mut track) };
}

/// The messages of the buttons.
pub fn on_button(message: Message) -> Option<LRESULT> {
    let button = message.window;
    match message.id {
        WM_MOUSEMOVE => {
            with_ui(|ui| {
                if ui.hot.replace(Some(button)) != Some(button) {
                    button.invalidate();
                    track_mouse(button);
                }
            });
            None
        }
        WM_MOUSELEAVE => {
            with_ui(|ui| {
                if ui.hot.get() == Some(button) {
                    ui.hot.set(None);
                }
            });
            button.invalidate();
            None
        }
        WM_ERASEBKGND => Some(1),
        // Fast clicks on plus and minus all count.
        WM_LBUTTONDBLCLK => Some(
            Message {
                id: WM_LBUTTONDOWN,
                ..message
            }
            .default(),
        ),
        _ => None,
    }
}

/// The messages of the status text, which can be clicked.
pub fn on_status(message: Message) -> Option<LRESULT> {
    if message.id != WM_SETCURSOR {
        return None;
    }
    // SAFETY: This is a cursor of Windows.
    unsafe { SetCursor(LoadCursorW(std::ptr::null_mut(), IDC_HAND)) };
    Some(1)
}

/// The messages of the progress bar.
pub fn on_progress(message: Message) -> Option<LRESULT> {
    let progress = message.window;
    match message.id {
        // Without the frame of Windows
        WM_NCCALCSIZE | WM_NCPAINT => Some(0),
        WM_ERASEBKGND => Some(1),
        WM_PRINTCLIENT => {
            with_ui(|ui| ui.paint_progress(progress, Canvas(message.wparam as HDC)));
            Some(0)
        }
        WM_PAINT => with_ui(|ui| {
            paint_window(progress, |canvas| ui.paint_progress(progress, canvas));
            0
        }),
        PBM_SETPOS | PBM_SETRANGE32 => {
            let result = message.default();
            progress.invalidate();
            Some(result)
        }
        _ => None,
    }
}

/// The messages of the header of the vehicle table.
pub fn on_header(message: Message) -> Option<LRESULT> {
    match message.id {
        // SAFETY: The box is the only child of the header, and `lparam` is that of the message.
        WM_NOTIFY => unsafe {
            let draw = &*(message.lparam as *const NMCUSTOMDRAW);
            let is_box = draw.hdr.idFrom == usize::from(id::TICK_ALL);
            (is_box && draw.hdr.code == NM_CUSTOMDRAW)
                .then(|| with_ui(|ui| ui.draw_check(draw)))
                .flatten()
        },
        WM_COMMAND if message.wparam as u16 == id::TICK_ALL => {
            if (message.wparam >> 16) as u32 == BN_CLICKED {
                with_ui(|ui| {
                    ui.main
                        .send_number(WM_COMMAND, message.wparam, message.lparam)
                });
            }
            Some(0)
        }
        // Next to the check box, the title does not react.
        WM_MOUSEMOVE | WM_LBUTTONDOWN | WM_LBUTTONDBLCLK
            if with_ui(|ui| ui.is_beside_check(message.point())) == Some(true) =>
        {
            with_ui(|ui| ui.set_hot_title(message.window, None));
            (message.id != WM_MOUSEMOVE).then_some(0)
        }
        WM_RBUTTONUP => {
            with_ui(|ui| ui.open_column_menu());
            Some(0)
        }
        WM_SIZE => {
            with_ui(|ui| {
                let size = ui.s(14);
                let height = i32::from((message.lparam >> 16) as u16);
                let top = ((height - size) / 2).max(0);
                ui.controls.list.tick_all.move_to(ui.s(6), top, size, size);
            });
            None
        }
        _ => on_table_head(message),
    }
}

/// The messages of the header of the activity table, which contains the pause buttons.
pub fn on_activity_header(message: Message) -> Option<LRESULT> {
    match message.id {
        WM_COMMAND | WM_DRAWITEM => with_ui(|ui| {
            // SAFETY: Passes the message on as it is.
            unsafe { ui.main.send(message.id, message.wparam, message.lparam) }
        }),
        WM_SIZE => {
            with_ui(|ui| {
                let mut right = i32::from(message.lparam as u16);
                let height = i32::from((message.lparam >> 16) as u16);
                let margin = ui.s(2);
                let activity = &ui.controls.activity;
                for (button, width) in [(activity.pause_all, 120), (activity.pause, 140)] {
                    let width = ui.s(width);
                    right -= width + margin;
                    button.move_to(right, margin, width, height - 2 * margin - 1);
                    right -= margin;
                }
            });
            None
        }
        _ => on_table_head(message),
    }
}
