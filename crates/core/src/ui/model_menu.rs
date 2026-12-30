//! The list of the models to accept from customers. It stays open for several changes.

use std::cell::Cell;

use windows_sys::Win32::Foundation::{HWND, LPARAM, LRESULT, POINT, RECT, WPARAM};
use windows_sys::Win32::Graphics::Gdi::{
    DT_CENTER, DT_END_ELLIPSIS, DT_LEFT, DT_NOPREFIX, DT_SINGLELINE, DT_VCENTER,
};
use windows_sys::Win32::UI::Controls::WM_MOUSELEAVE;
use windows_sys::Win32::UI::Input::KeyboardAndMouse::{
    VK_DOWN, VK_ESCAPE, VK_LEFT, VK_RETURN, VK_RIGHT, VK_SPACE, VK_UP,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    DefWindowProcW, WM_ACTIVATE, WM_CLOSE, WM_DESTROY, WM_ERASEBKGND, WM_KEYDOWN, WM_LBUTTONUP,
    WM_MOUSEMOVE, WM_PAINT, WM_PRINTCLIENT,
};

use super::drawing::track_mouse;
use super::window::{MODELS_CLASS, guard};
use super::{Ui, theme};
use crate::game::car_offers::{OfferKind, models_text};
use crate::game::spawn::MODELS;
use crate::jobs::start::model_name;
use crate::lang::{t, tf};
use crate::win::Window;
use crate::win::gdi::{Canvas, WindowCanvas, paint_window, shrink};

const ROW: i32 = 24;
const MARGIN: i32 = 6;
const COLUMNS: usize = 3;
/// The models in each column
const LINES: usize = MODELS.len().div_ceil(COLUMNS);
/// The entries after the models
const MARK_ALL: usize = MODELS.len();
const UNMARK_ALL: usize = MARK_ALL + 1;
const HEADING: &str = "Ticked: accepted automatically. Not ticked: rejected automatically.";
/// The settings of the lists, in the order of `OfferKind::ALL`
pub const MODEL_KEYS: [&str; OfferKind::ALL.len()] = ["BuyModels", "ExchangeModels"];

#[derive(Default)]
pub struct ModelMenu {
    window: Cell<Option<Window>>,
    /// The entry under the mouse
    hot: Cell<Option<usize>>,
    /// The index of the open list
    list: Cell<usize>,
}

pub unsafe extern "system" fn models_proc(
    window: HWND,
    id: u32,
    wparam: WPARAM,
    lparam: LPARAM,
) -> LRESULT {
    let result = guard(|ui| ui.on_models_message(Window(window), id, wparam, lparam));
    // SAFETY: The parameters are those of the message.
    result.unwrap_or_else(|| unsafe { DefWindowProcW(window, id, wparam, lparam) })
}

/// The entry that a key leads to.
fn next_entry(hot: Option<usize>, key: u16) -> usize {
    let Some(entry) = hot else {
        return if key == VK_UP { UNMARK_ALL } else { 0 };
    };
    match key {
        VK_UP => entry.saturating_sub(1),
        VK_DOWN => (entry + 1).min(UNMARK_ALL),
        VK_LEFT if entry >= MARK_ALL => MARK_ALL,
        VK_RIGHT if entry >= MARK_ALL => UNMARK_ALL,
        VK_LEFT => entry.checked_sub(LINES).unwrap_or(entry),
        VK_RIGHT if entry + LINES < MODELS.len() => entry + LINES,
        _ => entry,
    }
}

impl Ui {
    /// Shows on the buttons how many models are accepted.
    pub fn show_model_counts(&self) {
        let buttons = self.controls.trade.models;
        for (button, models) in buttons.into_iter().zip(&self.trading.models) {
            let count = models.with(|models| models.len());
            button.set_text(&tf("Accepted: {0} of {1}", &[&count, &MODELS.len()]));
            button.invalidate();
        }
    }

    /// Opens the list below its button.
    pub fn open_model_menu(&self, list: usize) {
        if self.model_menu.window.get().is_some() {
            return;
        }
        let (column, heading) = {
            let screen = WindowCanvas::new(self.main);
            let _font = screen.canvas.select(&self.theme.font);
            let width = |text: &str| screen.canvas.text_size(text).cx;
            let models = (0..MODELS.len()).map(|model| width(&model_name(model)));
            (models.max().unwrap_or(0), width(t(HEADING)))
        };
        let width = (COLUMNS as i32 * (column + self.s(60))).max(heading + self.s(24));
        let height = self.s(2 * MARGIN + ROW * (LINES as i32 + 2));
        let button = self.controls.trade.models[list].rect();
        let at = POINT {
            x: button.left,
            y: button.bottom + self.s(2),
        };
        self.model_menu.hot.set(None);
        self.model_menu.list.set(list);
        self.open_popup(MODELS_CLASS, at, width, height, |menu| {
            self.model_menu.window.set(Some(menu));
        });
    }

    fn model_entry(&self, menu: Window, entry: usize) -> RECT {
        let width = menu.client_rect().right;
        let (columns, column, line) = if entry < MARK_ALL {
            (COLUMNS, entry / LINES, entry % LINES + 1)
        } else {
            (2, entry - MARK_ALL, LINES + 1)
        };
        let top = self.s(MARGIN) + line as i32 * self.s(ROW);
        RECT {
            left: column as i32 * width / columns as i32,
            top,
            right: (column as i32 + 1) * width / columns as i32,
            bottom: top + self.s(ROW),
        }
    }

    fn on_models_message(
        &self,
        menu: Window,
        id: u32,
        wparam: WPARAM,
        lparam: LPARAM,
    ) -> Option<LRESULT> {
        let entry_at = || {
            let (x, y) = (i32::from(lparam as i16), i32::from((lparam >> 16) as i16));
            (0..=UNMARK_ALL).find(|&entry| {
                let area = self.model_entry(menu, entry);
                (area.left..area.right).contains(&x) && (area.top..area.bottom).contains(&y)
            })
        };
        let hot = &self.model_menu.hot;
        match id {
            WM_ERASEBKGND => {}
            WM_PRINTCLIENT => self.paint_models(menu, Canvas(wparam as _)),
            WM_PAINT => paint_window(menu, |canvas| self.paint_models(menu, canvas)),
            WM_MOUSEMOVE => {
                let entry = entry_at();
                if hot.replace(entry) != entry {
                    menu.invalidate();
                    track_mouse(menu);
                }
            }
            WM_MOUSELEAVE => {
                hot.set(None);
                menu.invalidate();
            }
            WM_LBUTTONUP => {
                if let Some(entry) = entry_at() {
                    self.choose_model_entry(entry);
                    menu.invalidate();
                }
            }
            WM_KEYDOWN => {
                match wparam as u16 {
                    VK_ESCAPE => menu.post(WM_CLOSE, 0),
                    key @ (VK_UP | VK_DOWN | VK_LEFT | VK_RIGHT) => {
                        hot.set(Some(next_entry(hot.get(), key)));
                    }
                    VK_SPACE | VK_RETURN => {
                        if let Some(entry) = hot.get() {
                            self.choose_model_entry(entry);
                        }
                    }
                    _ => return None,
                }
                menu.invalidate();
            }
            // A click somewhere else closes the list.
            WM_ACTIVATE if wparam as u16 == 0 => menu.post(WM_CLOSE, 0),
            WM_DESTROY => self.model_menu.window.set(None),
            _ => return None,
        }
        Some(0)
    }

    fn choose_model_entry(&self, entry: usize) {
        let list = self.model_menu.list.get();
        let models = &self.trading.models[list];
        models.update(|models| match entry {
            MARK_ALL => models.extend(MODELS.iter().map(|model| model.id)),
            UNMARK_ALL => models.clear(),
            _ => {
                let id = MODELS[entry].id;
                if !models.remove(&id) {
                    models.insert(id);
                }
            }
        });
        self.settings
            .set(MODEL_KEYS[list], models.with(models_text));
        self.show_model_counts();
    }

    fn paint_models(&self, menu: Window, canvas: Canvas) {
        const FORMAT: u32 = DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS;
        let rect = menu.client_rect();
        let models = self.trading.models[self.model_menu.list.get()].get();
        canvas.fill(rect, &self.theme.card);
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        canvas.set_text_color(theme::MUTED);
        let heading = RECT {
            top: self.s(MARGIN),
            bottom: self.s(MARGIN + ROW),
            ..rect
        };
        canvas.text_in(shrink(heading, self.s(12), 0), t(HEADING), DT_LEFT | FORMAT);
        let line = RECT {
            top: self.model_entry(menu, MARK_ALL).top,
            bottom: self.model_entry(menu, MARK_ALL).top + 1,
            ..rect
        };
        canvas.fill_color(line, theme::LINE);
        canvas.set_text_color(theme::TEXT);
        for entry in 0..=UNMARK_ALL {
            let place = self.model_entry(menu, entry);
            let is_hot = self.model_menu.hot.get() == Some(entry);
            if is_hot {
                let mark = shrink(place, self.s(4), self.s(1));
                canvas.smooth_box(mark, self.s(4), theme::BUTTON_DOWN, None);
            }
            let mut area = shrink(place, self.s(12), 0);
            if let Some(model) = MODELS.get(entry) {
                let at = (
                    area.left,
                    i32::midpoint(place.top, place.bottom) - self.s(7),
                );
                let is_on = models.contains(&model.id);
                area.left += self.draw_switch(canvas, at, is_on, true, is_hot) + self.s(10);
                canvas.text_in(area, &model_name(entry), DT_LEFT | FORMAT);
            } else {
                let text = if entry == MARK_ALL {
                    "Mark all"
                } else {
                    "Unmark all"
                };
                canvas.text_in(area, t(text), DT_CENTER | FORMAT);
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn keys_reach_every_entry() {
        assert_eq!(next_entry(None, VK_DOWN), 0);
        assert_eq!(next_entry(None, VK_UP), UNMARK_ALL);
        assert_eq!(next_entry(Some(0), VK_UP), 0);
        assert_eq!(next_entry(Some(0), VK_LEFT), 0);
        assert_eq!(next_entry(Some(0), VK_RIGHT), LINES);
        assert_eq!(next_entry(Some(LINES), VK_LEFT), 0);
        assert_eq!(next_entry(Some(MARK_ALL - 1), VK_RIGHT), MARK_ALL - 1);
        assert_eq!(next_entry(Some(MARK_ALL - 1), VK_DOWN), MARK_ALL);
        assert_eq!(next_entry(Some(MARK_ALL), VK_RIGHT), UNMARK_ALL);
        assert_eq!(next_entry(Some(UNMARK_ALL), VK_DOWN), UNMARK_ALL);
    }
}
