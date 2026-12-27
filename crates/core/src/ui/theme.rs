//! Colors, fonts and sizes, like Windows 11.

use windows_sys::Win32::Foundation::COLORREF;
use windows_sys::Win32::Graphics::Gdi::{FW_SEMIBOLD, GetDeviceCaps, LOGPIXELSY};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    NONCLIENTMETRICSW, SPI_GETNONCLIENTMETRICS, SystemParametersInfoW,
};

use crate::win::gdi::{Object, WindowCanvas, rgb};

pub const BACKGROUND: COLORREF = rgb(243, 244, 246);
pub const CARD: COLORREF = rgb(255, 255, 255);
pub const LINE: COLORREF = rgb(223, 226, 231);
pub const BORDER: COLORREF = rgb(200, 205, 212);
pub const BORDER_HOT: COLORREF = rgb(140, 170, 205);
pub const TEXT: COLORREF = rgb(31, 35, 40);
pub const MUTED: COLORREF = rgb(98, 106, 116);
pub const ACCENT: COLORREF = rgb(0, 103, 192);
pub const ACCENT_DOWN: COLORREF = rgb(0, 78, 148);
pub const ACCENT_HOT: COLORREF = rgb(26, 124, 212);
pub const ACCENT_OFF: COLORREF = rgb(214, 218, 223);
pub const TEXT_OFF: COLORREF = rgb(160, 165, 172);
pub const HOT: COLORREF = rgb(236, 243, 251);
pub const DOWN: COLORREF = rgb(217, 230, 244);
pub const ROW: COLORREF = rgb(248, 249, 251);
pub const DELETE: COLORREF = rgb(180, 40, 40);
/// No free space
pub const FULL: COLORREF = rgb(190, 40, 40);

// Vehicles in the table
pub const FOR_SALE: COLORREF = rgb(38, 98, 150);
pub const NEW: COLORREF = rgb(20, 125, 60);
pub const BY_USER: COLORREF = rgb(165, 95, 0);
pub const LOCKED: COLORREF = rgb(150, 155, 162);
pub const WAITING: COLORREF = rgb(112, 80, 190);

pub struct Theme {
    pub dpi: i32,
    pub font: Object,
    pub bold: Object,
    pub section: Object,
    pub title: Object,
    pub background: Object,
    pub card: Object,
}

impl Theme {
    pub fn new() -> Self {
        // SAFETY: The canvas of the screen is valid.
        let dpi = unsafe { GetDeviceCaps(WindowCanvas::screen().canvas.0, LOGPIXELSY as i32) };
        let mut metrics = NONCLIENTMETRICSW {
            cbSize: size_of::<NONCLIENTMETRICSW>() as u32,
            ..Default::default()
        };
        // SAFETY: The size matches the structure.
        unsafe {
            SystemParametersInfoW(
                SPI_GETNONCLIENTMETRICS,
                metrics.cbSize,
                (&raw mut metrics).cast(),
                0,
            );
        }
        let normal = metrics.lfMessageFont;
        let mut font = normal;
        font.lfWeight = FW_SEMIBOLD as i32;
        let bold = Object::font(&font);
        font.lfHeight = normal.lfHeight * 9 / 8;
        let section = Object::font(&font);
        font.lfHeight = normal.lfHeight * 3 / 2;
        Self {
            dpi,
            font: Object::font(&normal),
            bold,
            section,
            title: Object::font(&font),
            background: Object::brush(BACKGROUND),
            card: Object::brush(CARD),
        }
    }

    /// Scales a size for the display; sizes are in pixels at 100 %.
    pub fn scale(&self, size: i32) -> i32 {
        (size * self.dpi + 48) / 96
    }
}
