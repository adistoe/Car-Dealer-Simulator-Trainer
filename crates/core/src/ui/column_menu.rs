//! The menu that shows and hides the columns of the vehicle table. It stays open for several
//! changes.

use std::cell::Cell;
use std::ptr::{null, null_mut};

use windows_sys::Win32::Foundation::{HWND, LPARAM, LRESULT, POINT, RECT, WPARAM};
use windows_sys::Win32::Graphics::Gdi::{
    DT_LEFT, DT_NOPREFIX, DT_SINGLELINE, DT_VCENTER, MONITOR_DEFAULTTONEAREST, MonitorFromPoint,
};
use windows_sys::Win32::UI::Controls::WM_MOUSELEAVE;
use windows_sys::Win32::UI::Input::KeyboardAndMouse::{
    VK_DOWN, VK_ESCAPE, VK_RETURN, VK_SPACE, VK_UP,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    CreateWindowExW, DefWindowProcW, SW_SHOW, SW_SHOWNOACTIVATE, WM_ACTIVATE, WM_CLOSE, WM_DESTROY,
    WM_ERASEBKGND, WM_KEYDOWN, WM_LBUTTONUP, WM_MOUSEMOVE, WM_PAINT, WM_PRINTCLIENT, WS_POPUP,
};

use super::drawing::track_mouse;
use super::table::Column;
use super::window::{MENU_CLASS, guard, work_area};
use super::{Ui, theme};
use crate::lang::t;
use crate::win::Window;
use crate::win::common_controls::round_corners;
use crate::win::gdi::{Canvas, WindowCanvas, paint_window, shrink};
use crate::win::window::cursor;

const ROW: i32 = 24;
const MARGIN: i32 = 6;

/// The vehicle and its check box always stay.
const COLUMNS: &[Column] = Column::ALL.split_at(1).1;
/// The row below the columns
const SHOW_ALL: usize = COLUMNS.len();

#[derive(Default)]
pub struct ColumnMenu {
    window: Cell<Option<Window>>,
    /// The row under the mouse
    hot: Cell<Option<usize>>,
}

pub unsafe extern "system" fn menu_proc(
    window: HWND,
    id: u32,
    wparam: WPARAM,
    lparam: LPARAM,
) -> LRESULT {
    let result = guard(|ui| ui.on_menu_message(Window(window), id, wparam, lparam));
    // SAFETY: The parameters are those of the message.
    result.unwrap_or_else(|| unsafe { DefWindowProcW(window, id, wparam, lparam) })
}

impl Ui {
    /// Opens the menu at the mouse.
    pub fn open_column_menu(&self) {
        if self.column_menu.window.get().is_some() {
            return;
        }
        let texts = COLUMNS.iter().map(|column| column.title());
        let widest = {
            let screen = WindowCanvas::new(self.main);
            let _font = screen.canvas.select(&self.theme.font);
            let widths = texts
                .chain(["Show all columns"])
                .map(|text| screen.canvas.text_size(t(text)).cx);
            widths.max().unwrap_or(0)
        };
        let width = widest + self.s(2 * MARGIN + 60);
        let height = self.s(2 * MARGIN + ROW * (SHOW_ALL as i32 + 1));
        let is_hidden = self.setup.off_screen;
        let mut at = if is_hidden {
            let RECT { left, top, .. } = self.main.rect();
            POINT { x: left, y: top }
        } else {
            cursor()
        };
        // SAFETY: Has no requirements.
        let monitor = unsafe { MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST) };
        if let Some(area) = work_area(monitor).filter(|_| !is_hidden) {
            at.x = at.x.min(area.right - width).max(area.left);
            at.y = at.y.min(area.bottom - height).max(area.top);
        }
        self.column_menu.hot.set(None);
        // SAFETY: The class exists, and the main window owns the menu.
        let menu = Window(unsafe {
            CreateWindowExW(
                0,
                MENU_CLASS,
                null(),
                WS_POPUP,
                at.x,
                at.y,
                width,
                height,
                self.main.0,
                null_mut(),
                self.instance,
                null(),
            )
        });
        round_corners(menu);
        self.column_menu.window.set(Some(menu));
        if is_hidden {
            menu.show(SW_SHOWNOACTIVATE);
        } else {
            menu.show(SW_SHOW);
            menu.bring_to_front();
        }
    }

    fn on_menu_message(
        &self,
        menu: Window,
        id: u32,
        wparam: WPARAM,
        lparam: LPARAM,
    ) -> Option<LRESULT> {
        let row_at = || {
            let point = POINT {
                x: i32::from(lparam as i16),
                y: i32::from((lparam >> 16) as i16),
            };
            let row = (point.y - self.s(MARGIN)).div_euclid(self.s(ROW));
            let is_inside = (0..menu.client_rect().right).contains(&point.x);
            usize::try_from(row)
                .ok()
                .filter(|&row| is_inside && row <= SHOW_ALL)
        };
        let hot = &self.column_menu.hot;
        match id {
            WM_ERASEBKGND => {}
            WM_PRINTCLIENT => self.paint_menu(menu, Canvas(wparam as _)),
            WM_PAINT => paint_window(menu, |canvas| self.paint_menu(menu, canvas)),
            WM_MOUSEMOVE => {
                let row = row_at();
                if hot.replace(row) != row {
                    menu.invalidate();
                    track_mouse(menu);
                }
            }
            WM_MOUSELEAVE => {
                hot.set(None);
                menu.invalidate();
            }
            WM_LBUTTONUP => {
                if let Some(row) = row_at() {
                    self.choose_menu_row(row);
                    menu.invalidate();
                }
            }
            WM_KEYDOWN => {
                let last = SHOW_ALL;
                match wparam as u16 {
                    VK_ESCAPE => menu.post(WM_CLOSE, 0),
                    VK_DOWN => hot.set(Some(hot.get().map_or(0, |row| (row + 1).min(last)))),
                    VK_UP => hot.set(Some(hot.get().map_or(last, |row| row.saturating_sub(1)))),
                    VK_SPACE | VK_RETURN => {
                        if let Some(row) = hot.get() {
                            self.choose_menu_row(row);
                        }
                    }
                    _ => return None,
                }
                menu.invalidate();
            }
            // A click somewhere else closes the menu.
            WM_ACTIVATE if wparam as u16 == 0 => menu.post(WM_CLOSE, 0),
            WM_DESTROY => self.column_menu.window.set(None),
            _ => return None,
        }
        Some(0)
    }

    fn choose_menu_row(&self, row: usize) {
        if let Some(&column) = COLUMNS.get(row) {
            self.show_column(column, self.is_hidden(column));
        } else {
            for &column in COLUMNS {
                self.show_column(column, true);
            }
        }
        self.save_columns();
    }

    fn paint_menu(&self, menu: Window, canvas: Canvas) {
        let rect = menu.client_rect();
        canvas.fill(rect, &self.theme.card);
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        for row in 0..=SHOW_ALL {
            let top = self.s(MARGIN) + row as i32 * self.s(ROW);
            let line = RECT {
                top,
                bottom: top + self.s(ROW),
                ..rect
            };
            let is_hot = self.column_menu.hot.get() == Some(row);
            if is_hot {
                let mark = shrink(line, self.s(4), self.s(1));
                canvas.smooth_box(mark, self.s(4), theme::BUTTON_DOWN, None);
            }
            let mut area = shrink(line, self.s(12), 0);
            let text = if let Some(&column) = COLUMNS.get(row) {
                let at = (area.left, i32::midpoint(line.top, line.bottom) - self.s(7));
                let is_on = !self.is_hidden(column);
                area.left += self.draw_switch(canvas, at, is_on, true, is_hot) + self.s(10);
                column.title()
            } else {
                canvas.fill_color(
                    RECT {
                        bottom: top + 1,
                        ..line
                    },
                    theme::LINE,
                );
                "Show all columns"
            };
            canvas.set_text_color(theme::TEXT);
            let format = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
            canvas.text_in(area, t(text), format);
        }
    }
}
