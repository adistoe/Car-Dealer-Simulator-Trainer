//! Draws cards, buttons and the table header.

use windows_sys::Win32::Foundation::{LRESULT, POINT, RECT};
use windows_sys::Win32::Graphics::Gdi::{
    DT_CENTER, DT_END_ELLIPSIS, DT_LEFT, DT_NOPREFIX, DT_RIGHT, DT_SINGLELINE, DT_VCENTER,
};
use windows_sys::Win32::UI::Controls::{
    DRAWITEMSTRUCT, ODS_DISABLED, ODS_FOCUS, ODS_NOFOCUSRECT, ODS_SELECTED, WM_MOUSELEAVE,
};
use windows_sys::Win32::UI::Input::KeyboardAndMouse::{
    TME_LEAVE, TRACKMOUSEEVENT, TrackMouseEvent,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    BN_CLICKED, WM_COMMAND, WM_ERASEBKGND, WM_LBUTTONDBLCLK, WM_LBUTTONDOWN, WM_MOUSEMOVE, WM_SIZE,
};

use super::controls::id;
use super::layout::Scope;
use super::sections::Section;
use super::{Ui, theme, with_ui};
use crate::lang::t;
use crate::win::Window;
use crate::win::common_controls::Message;
use crate::win::gdi::{Canvas, Object, shrink};

/// The buttons in blue
const MAIN_ACTIONS: [u16; 6] = [
    id::REPAIR,
    id::TELEPORT,
    id::PAINT,
    id::SELL,
    id::SPAWN,
    id::ADD_ITEM,
];

#[derive(Clone, Copy, PartialEq, Eq)]
enum Look {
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
        let line = Object::pen(theme::LINE);
        let _pen = canvas.select(&line);
        if is_bar {
            canvas.line((0, 0), (rect.right, 0));
            return;
        }
        let _brush = canvas.select(&self.theme.card);
        for card in self.layout.cards.get().iter() {
            let RECT {
                left,
                top,
                right,
                bottom,
            } = card.rect;
            canvas.round_rect(card.rect, self.s(14));
            if bottom - top <= card.head + 2 {
                continue;
            }
            canvas.line((left + 1, top + card.head), (right - 1, top + card.head));
            for &x in &card.lines {
                canvas.line((x, top + card.head + self.s(70)), (x, bottom - self.s(18)));
            }
        }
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
        let is_on_background = self.controls.groups.on_background.contains(&button);
        let brush = if is_on_background {
            &self.theme.background
        } else {
            &self.theme.card
        };
        canvas.fill(item.rcItem, brush);
        canvas.set_transparent();
        let id = item.CtlID as u16;
        let section = id
            .checked_sub(id::SECTION)
            .and_then(|i| Section::ALL.get(usize::from(i)));
        match section {
            Some(&section) => self.draw_section_head(canvas, item.rcItem, section, look),
            None => self.draw_plain_button(canvas, item.rcItem, button, id, look),
        }
        if item.itemState & ODS_FOCUS != 0 && item.itemState & ODS_NOFOCUSRECT == 0 {
            canvas.focus_rect(shrink(item.rcItem, self.s(4), self.s(4)));
        }
    }

    fn draw_section_head(&self, canvas: Canvas, rect: RECT, section: Section, look: Look) {
        if matches!(look, Look::Hot | Look::Down) {
            let fill = Object::brush(if look == Look::Down {
                theme::DOWN
            } else {
                theme::HOT
            });
            let (_brush, _pen) = (canvas.select(&fill), canvas.select_no_pen());
            let mut area = shrink(rect, self.s(4), self.s(4));
            area.right += 1;
            area.bottom += 1;
            canvas.round_rect(area, self.s(10));
        }
        self.draw_arrow(canvas, rect, self.layout.is_open(section));
        let format = DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
        let mut area = rect;
        area.left += self.s(44);
        let title = t(section.title());
        {
            let _font = canvas.select(&self.theme.section);
            canvas.set_text_color(theme::TEXT);
            canvas.text_in(area, title, format | DT_LEFT);
            area.left += canvas.text_size(title).cx + self.s(24);
        }
        area.right -= self.s(20);
        let _font = canvas.select(&self.theme.font);
        canvas.set_text_color(theme::MUTED);
        canvas.text_in(
            area,
            &self.section_summary(section),
            format | DT_RIGHT | DT_END_ELLIPSIS,
        );
    }

    /// Points down when open and right when folded.
    fn draw_arrow(&self, canvas: Canvas, rect: RECT, is_open: bool) {
        let (x, y) = (rect.left + self.s(26), i32::midpoint(rect.top, rect.bottom));
        let size = self.s(5);
        let half = size / 2;
        let points = if is_open {
            [
                (x - size, y - half),
                (x + size, y - half),
                (x, y + half + 1),
            ]
        } else {
            [
                (x - half, y - size),
                (x - half, y + size),
                (x + half + 1, y),
            ]
        };
        let (fill, line) = (Object::brush(theme::MUTED), Object::pen(theme::MUTED));
        let (_brush, _pen) = (canvas.select(&fill), canvas.select(&line));
        canvas.polygon(&points.map(|(x, y)| POINT { x, y }));
    }

    /// Rounded buttons: blue for the main actions and the chosen vehicles, white for the rest.
    fn draw_plain_button(&self, canvas: Canvas, rect: RECT, button: Window, id: u16, look: Look) {
        let scope = id
            .checked_sub(id::SCOPE)
            .and_then(|i| Scope::ALL.get(usize::from(i)).copied());
        let is_blue = match scope {
            Some(scope) => scope == self.layout.scope.get(),
            None => MAIN_ACTIONS.contains(&id) || id == id::STORE + self.items.store.get() as u16,
        };
        let (fill, line, text_color) = match (is_blue, look) {
            (true, Look::Off) => (theme::ACCENT_OFF, theme::ACCENT_OFF, theme::CARD),
            (true, Look::Down) => (theme::ACCENT_DOWN, theme::ACCENT_DOWN, theme::CARD),
            (true, Look::Hot) => (theme::ACCENT_HOT, theme::ACCENT_HOT, theme::CARD),
            (true, Look::Normal) => (theme::ACCENT, theme::ACCENT, theme::CARD),
            (false, Look::Off) => (theme::BACKGROUND, theme::LINE, theme::TEXT_OFF),
            (false, Look::Down) if self.hot.get() == Some(button) => {
                (theme::DOWN, theme::BORDER_HOT, theme::TEXT)
            }
            (false, Look::Down) => (theme::DOWN, theme::BORDER, theme::TEXT),
            (false, Look::Hot) => (theme::HOT, theme::BORDER_HOT, theme::TEXT),
            (false, Look::Normal) => (theme::CARD, theme::BORDER, theme::TEXT),
        };
        {
            let (fill, line) = (Object::brush(fill), Object::pen(line));
            let (_brush, _pen) = (canvas.select(&fill), canvas.select(&line));
            canvas.round_rect(rect, self.s(12));
        }
        let _font = canvas.select(if is_blue {
            &self.theme.bold
        } else {
            &self.theme.font
        });
        canvas.set_text_color(text_color);
        let text = scope.map_or_else(|| button.text(), |scope| self.scope_text(scope));
        let margin = if rect.right - rect.left < self.s(60) {
            2
        } else {
            10
        };
        let format = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX;
        canvas.text_in(shrink(rect, self.s(margin), 0), &text, format);
    }

    /// Draws everything again that shows a summary.
    pub fn redraw_heads(&self) {
        for button in self.controls.heads.iter().chain(&self.controls.edit.scope) {
            button.invalidate();
        }
    }
}

/// The messages of the buttons.
pub fn on_button(message: Message) -> Option<LRESULT> {
    let button = message.window;
    match message.id {
        WM_MOUSEMOVE => {
            with_ui(|ui| {
                if ui.hot.replace(Some(button)) != Some(button) {
                    button.invalidate();
                    let mut track = TRACKMOUSEEVENT {
                        cbSize: size_of::<TRACKMOUSEEVENT>() as u32,
                        dwFlags: TME_LEAVE,
                        hwndTrack: button.0,
                        ..Default::default()
                    };
                    // SAFETY: The structure is complete.
                    unsafe { TrackMouseEvent(&mut track) };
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

/// The messages of the header of the vehicle table.
pub fn on_header(message: Message) -> Option<LRESULT> {
    match message.id {
        WM_COMMAND if message.wparam as u16 == id::TICK_ALL => {
            if (message.wparam >> 16) as u32 == BN_CLICKED {
                with_ui(|ui| {
                    ui.main
                        .send_number(WM_COMMAND, message.wparam, message.lparam)
                });
            }
            Some(0)
        }
        WM_SIZE => {
            with_ui(|ui| {
                let size = ui.s(13);
                let height = i32::from((message.lparam >> 16) as u16);
                let top = ((height - size) / 2).max(0);
                ui.controls.list.tick_all.move_to(ui.s(6), top, size, size);
            });
            None
        }
        _ => None,
    }
}
