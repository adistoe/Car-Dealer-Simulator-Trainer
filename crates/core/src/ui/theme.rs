//! Colors, fonts and sizes, like the HUD and the logo of the game.

use windows_sys::Win32::Foundation::COLORREF;
use windows_sys::Win32::Graphics::Gdi::{FW_BOLD, GetDeviceCaps, LOGPIXELSY};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    NONCLIENTMETRICSW, SPI_GETNONCLIENTMETRICS, SystemParametersInfoW,
};

use crate::win::gdi::{FontFile, Object, WindowCanvas, rgb};

pub const BACKGROUND: COLORREF = rgb(24, 25, 27);
pub const CARD: COLORREF = rgb(36, 38, 41);
/// The title row of a section under the mouse
pub const CARD_HOT: COLORREF = rgb(44, 47, 51);
/// Tables inside a card
pub const WELL: COLORREF = rgb(30, 32, 34);
/// The line at the top, in the red of the logo
pub const BRAND: COLORREF = rgb(200, 40, 48);
pub const LINE: COLORREF = rgb(45, 48, 52);
/// The edge of an empty check box
pub const BORDER: COLORREF = rgb(106, 112, 120);
pub const TEXT: COLORREF = rgb(240, 241, 242);
pub const MUTED: COLORREF = rgb(166, 171, 177);
pub const TEXT_OFF: COLORREF = rgb(112, 117, 124);
/// The blue of the logo
pub const ACCENT: COLORREF = rgb(0, 72, 168);
pub const ACCENT_DOWN: COLORREF = rgb(0, 54, 130);
pub const ACCENT_HOT: COLORREF = rgb(24, 98, 204);
pub const ACCENT_TEXT: COLORREF = rgb(255, 255, 255);
/// The edge of the control with the focus
pub const FOCUS: COLORREF = rgb(63, 125, 224);
pub const BUTTON: COLORREF = rgb(59, 63, 69);
pub const BUTTON_HOT: COLORREF = rgb(74, 79, 86);
pub const BUTTON_DOWN: COLORREF = rgb(50, 53, 58);
pub const BUTTON_OFF: COLORREF = rgb(43, 45, 49);
/// Input fields and open lists
pub const FIELD: COLORREF = rgb(51, 54, 59);
pub const TICK: COLORREF = rgb(47, 102, 204);
pub const TICK_HOT: COLORREF = rgb(76, 130, 230);
pub const SWITCH: COLORREF = rgb(70, 74, 81);
pub const SWITCH_HOT: COLORREF = rgb(86, 91, 99);
pub const KNOB: COLORREF = rgb(196, 200, 205);
pub const ROW_HOT: COLORREF = rgb(46, 50, 57);
pub const ROW_SELECTED: COLORREF = rgb(38, 55, 92);
pub const GAUGE_EMPTY: COLORREF = rgb(71, 75, 82);
pub const DELETE: COLORREF = rgb(255, 107, 98);
/// No free space
pub const FULL: COLORREF = rgb(255, 107, 98);

// Vehicles in the table
pub const FOR_SALE: COLORREF = rgb(130, 196, 255);
pub const NEW: COLORREF = rgb(61, 220, 151);
pub const BY_USER: COLORREF = rgb(255, 184, 92);
/// Hard-locked by the player
pub const HARD: COLORREF = rgb(255, 128, 88);
pub const LOCKED: COLORREF = rgb(143, 149, 156);
pub const WAITING: COLORREF = rgb(190, 165, 255);

/// The font of the game. Only this process sees it.
const FACE: &str = "Lato";
const REGULAR: &[u8] = include_bytes!("../../assets/lato/Lato-Regular.ttf");
const BOLD: &[u8] = include_bytes!("../../assets/lato/Lato-Bold.ttf");

/// A color with a share of another one in it.
pub fn mix(base: COLORREF, other: COLORREF, percent: u32) -> COLORREF {
    let (base, other) = (base.to_le_bytes(), other.to_le_bytes());
    let part = |at: usize| {
        ((u32::from(base[at]) * (100 - percent) + u32::from(other[at]) * percent) / 100) as u8
    };
    rgb(part(0), part(1), part(2))
}

pub struct Theme {
    pub dpi: i32,
    pub font: Object,
    pub bold: Object,
    pub section: Object,
    pub title: Object,
    pub background: Object,
    pub card: Object,
    pub well: Object,
    pub field: Object,
    /// Dropped after the fonts that use them
    _files: Option<[FontFile; 2]>,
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
        let files = FontFile::load(REGULAR).zip(FontFile::load(BOLD));
        let mut normal = metrics.lfMessageFont;
        if files.is_some() {
            normal.lfFaceName = [0; 32];
            for (to, from) in normal.lfFaceName.iter_mut().zip(FACE.encode_utf16()) {
                *to = from;
            }
        }
        let mut font = normal;
        font.lfWeight = FW_BOLD as i32;
        let bold = Object::font(&font);
        font.lfHeight = normal.lfHeight * 7 / 6;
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
            well: Object::brush(WELL),
            field: Object::brush(FIELD),
            _files: files.map(<[FontFile; 2]>::from),
        }
    }

    /// Scales a size for the display; sizes are in pixels at 100 %.
    pub fn scale(&self, size: i32) -> i32 {
        (size * self.dpi + 48) / 96
    }
}
