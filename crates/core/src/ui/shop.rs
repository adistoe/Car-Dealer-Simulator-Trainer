//! The sign in the title bar that shows whether the shop is open. A click opens or closes it.

use windows_sys::Win32::Foundation::{COLORREF, RECT};
use windows_sys::Win32::Graphics::Gdi::{DT_LEFT, DT_NOPREFIX, DT_SINGLELINE, DT_VCENTER};

use super::drawing::Look;
use super::events::EventKind;
use super::{NOT_RESPONDING, Ui, theme};
use crate::app::run_on_main;
use crate::game::shop::set_open;
use crate::lang::t;
use crate::log;
use crate::win::gdi::Canvas;

impl Ui {
    /// `None` if there is no save or the state is unknown.
    pub fn set_shop_open(&self, open: Option<bool>) {
        if self.shop_open.replace(open) != open {
            self.show_shop();
        }
    }

    pub fn show_shop(&self) {
        let sign = self.controls.title.shop;
        let open = self.shop_open.get();
        sign.set_text(t(match open {
            Some(true) => "Shop open",
            Some(false) => "Shop closed",
            None => "Shop",
        }));
        sign.enable(open.is_some());
        sign.invalidate();
    }

    pub fn toggle_shop(&self) {
        let Some(open) = self.shop_open.get().map(|open| !open) else {
            return;
        };
        match run_on_main(move || set_open(open)) {
            None => self.status(t(NOT_RESPONDING)),
            Some(Ok(())) => {
                self.set_shop_open(Some(open));
                self.report(
                    EventKind::Other,
                    t(if open {
                        "The shop is open now."
                    } else {
                        "The shop is closed now."
                    }),
                );
            }
            Some(Err(error)) => {
                log!("shop: {error}");
                self.status(t(error.as_str()));
            }
        }
    }

    /// Green if open, red if closed, gray if unknown.
    pub(super) fn draw_shop_sign(
        &self,
        canvas: Canvas,
        rect: RECT,
        look: Look,
        edge: Option<(COLORREF, i32)>,
    ) {
        let color = match self.shop_open.get() {
            Some(true) => theme::NEW,
            Some(false) => theme::FULL,
            None => theme::TEXT_OFF,
        };
        let share = match look {
            Look::Normal | Look::Off => 18,
            Look::Hot => 32,
            Look::Down => 12,
        };
        let fill = theme::mix(theme::BACKGROUND, color, share);
        canvas.smooth_box(rect, (rect.bottom - rect.top) / 2, fill, edge);
        let _font = canvas.select(&self.theme.bold);
        let text = self.controls.title.shop.text();
        let (dot, gap) = (self.s(8), self.s(7));
        let width = dot + gap + canvas.text_size(&text).cx;
        let left = rect.left + (rect.right - rect.left - width) / 2;
        let top = i32::midpoint(rect.top, rect.bottom) - dot / 2;
        let light = RECT {
            left,
            top,
            right: left + dot,
            bottom: top + dot,
        };
        canvas.smooth_box(light, dot / 2, color, None);
        canvas.set_text_color(color);
        let area = RECT {
            left: left + dot + gap,
            ..rect
        };
        let format = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
        canvas.text_in(area, &text, format);
    }
}
