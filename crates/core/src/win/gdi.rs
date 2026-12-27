//! Drawing.

use std::ptr::{null, null_mut};

use trainer_common::wide::wide;
use windows_sys::Win32::Foundation::{COLORREF, HANDLE, RECT, SIZE};
use windows_sys::Win32::Graphics::Gdi::{
    AddFontMemResourceEx, BeginPaint, BitBlt, CreateCompatibleBitmap, CreateCompatibleDC,
    CreateFontIndirectW, CreateSolidBrush, DCX_CACHE, DRAW_TEXT_FORMAT, DT_CALCRECT, DeleteDC,
    DeleteObject, DrawTextW, EndPaint, FillRect, FrameRect, GetCurrentObject, GetDC, GetDCEx,
    GetTextExtentPoint32W, GetWindowDC, HBRUSH, HDC, HFONT, HGDIOBJ, LOGFONTW, OBJ_FONT,
    PAINTSTRUCT, RDW_ALLCHILDREN, RDW_FRAME, RDW_INVALIDATE, RDW_NOCHILDREN, RDW_UPDATENOW,
    RDW_VALIDATE, RedrawWindow, ReleaseDC, RemoveFontMemResourceEx, SRCCOPY, SelectObject,
    SetBkMode, SetTextColor, SetViewportOrgEx, TRANSPARENT, TextOutW,
};
use windows_sys::Win32::Storage::Xps::{PW_CLIENTONLY, PrintWindow};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    GWL_STYLE, GetWindowLongPtrW, SetWindowLongPtrW, WS_CLIPCHILDREN,
};

use super::Window;

pub const fn rgb(red: u8, green: u8, blue: u8) -> COLORREF {
    red as u32 | (green as u32) << 8 | (blue as u32) << 16
}

/// The rectangle without a margin on each side.
pub fn shrink(rect: RECT, x: i32, y: i32) -> RECT {
    RECT {
        left: rect.left + x,
        top: rect.top + y,
        right: rect.right - x,
        bottom: rect.bottom - y,
    }
}

/// A pen, brush, font or bitmap that is deleted on drop.
pub struct Object(HGDIOBJ);

impl Object {
    pub fn brush(color: COLORREF) -> Self {
        // SAFETY: Has no requirements.
        Self(unsafe { CreateSolidBrush(color) })
    }

    pub fn font(font: &LOGFONTW) -> Self {
        // SAFETY: The structure is complete.
        Self(unsafe { CreateFontIndirectW(font) })
    }

    pub fn as_brush(&self) -> HBRUSH {
        self.0
    }

    pub fn as_font(&self) -> HFONT {
        self.0
    }
}

impl Drop for Object {
    fn drop(&mut self) {
        // SAFETY: Nothing else deletes the object.
        unsafe { DeleteObject(self.0) };
    }
}

/// A font from memory that only this process can use, until it is dropped.
pub struct FontFile(HANDLE);

impl FontFile {
    pub fn load(data: &'static [u8]) -> Option<Self> {
        let mut count = 0;
        // SAFETY: The size matches the data.
        let handle = unsafe {
            AddFontMemResourceEx(
                data.as_ptr().cast(),
                data.len() as u32,
                null(),
                &raw mut count,
            )
        };
        (!handle.is_null()).then_some(Self(handle))
    }
}

impl Drop for FontFile {
    fn drop(&mut self) {
        // SAFETY: Comes from `load`.
        unsafe { RemoveFontMemResourceEx(self.0) };
    }
}

/// Something to draw on.
#[derive(Clone, Copy)]
pub struct Canvas(pub HDC);

/// Brings the previous object back on drop.
pub struct Selected<'a> {
    canvas: Canvas,
    before: HGDIOBJ,
    _object: std::marker::PhantomData<&'a Object>,
}

impl Drop for Selected<'_> {
    fn drop(&mut self) {
        // SAFETY: The object was selected before.
        unsafe { SelectObject(self.canvas.0, self.before) };
    }
}

impl Canvas {
    /// Uses an object until the result is dropped.
    #[must_use]
    pub fn select<'a>(self, object: &'a Object) -> Selected<'a> {
        // SAFETY: The object lives longer than the selection.
        let before = unsafe { SelectObject(self.0, object.0) };
        Selected {
            canvas: self,
            before,
            _object: std::marker::PhantomData,
        }
    }

    pub fn fill(self, rect: RECT, brush: &Object) {
        // SAFETY: The brush is valid.
        unsafe { FillRect(self.0, &rect, brush.as_brush()) };
    }

    pub fn fill_color(self, rect: RECT, color: COLORREF) {
        self.fill(rect, &Object::brush(color));
    }

    /// Texts do not fill their background.
    pub fn set_transparent(self) {
        // SAFETY: Has no requirements.
        unsafe { SetBkMode(self.0, TRANSPARENT as i32) };
    }

    pub fn set_text_color(self, color: COLORREF) {
        // SAFETY: Has no requirements.
        unsafe { SetTextColor(self.0, color) };
    }

    pub fn text_size(self, text: &str) -> SIZE {
        let text = wide(text);
        let mut size = SIZE::default();
        // SAFETY: The length matches the text without its zero.
        unsafe {
            GetTextExtentPoint32W(self.0, text.as_ptr(), text.len() as i32 - 1, &mut size);
        }
        size
    }

    pub fn text_at(self, x: i32, y: i32, text: &str) {
        let text = wide(text);
        // SAFETY: The length matches the text without its zero.
        unsafe { TextOutW(self.0, x, y, text.as_ptr(), text.len() as i32 - 1) };
    }

    pub fn text_in(self, mut rect: RECT, text: &str, format: DRAW_TEXT_FORMAT) {
        let text = wide(text);
        // SAFETY: The text is zero-terminated.
        unsafe { DrawTextW(self.0, text.as_ptr(), -1, &mut rect, format) };
    }

    /// The size of a text that is wrapped at this width.
    pub fn text_bounds(self, text: &str, width: i32, format: DRAW_TEXT_FORMAT) -> SIZE {
        let text = wide(text);
        let mut rect = RECT {
            right: width,
            ..RECT::default()
        };
        // SAFETY: The text is zero-terminated.
        unsafe { DrawTextW(self.0, text.as_ptr(), -1, &mut rect, format | DT_CALCRECT) };
        SIZE {
            cx: rect.right,
            cy: rect.bottom,
        }
    }

    /// Draws into a picture first and shows it at once, so that nothing flickers.
    pub fn buffered(self, width: i32, height: i32, draw: impl FnOnce(Canvas)) {
        let rect = RECT {
            left: 0,
            top: 0,
            right: width,
            bottom: height,
        };
        self.buffered_part(rect, draw);
    }

    /// Like `buffered`, but only for a part, which keeps its coordinates.
    pub fn buffered_part(self, rect: RECT, draw: impl FnOnce(Canvas)) {
        let (width, height) = (rect.right - rect.left, rect.bottom - rect.top);
        // SAFETY: Everything that is created here is released at the end.
        unsafe {
            let memory = CreateCompatibleDC(self.0);
            let bitmap = CreateCompatibleBitmap(self.0, width.max(1), height.max(1));
            let before = SelectObject(memory, bitmap);
            SetViewportOrgEx(memory, -rect.left, -rect.top, null_mut());
            // The font of the control
            SelectObject(memory, GetCurrentObject(self.0, OBJ_FONT as u32));
            draw(Canvas(memory));
            let (x, y) = (rect.left, rect.top);
            BitBlt(self.0, x, y, width, height, memory, x, y, SRCCOPY);
            SelectObject(memory, before);
            DeleteObject(bitmap);
            DeleteDC(memory);
        }
    }
}

/// Draws over the outermost line of a window, which Windows makes bright.
pub fn draw_edge(window: Window, color: COLORREF) {
    let rect = window.rect();
    let size = RECT {
        left: 0,
        top: 0,
        right: rect.right - rect.left,
        bottom: rect.bottom - rect.top,
    };
    // SAFETY: The canvas is released at the end.
    unsafe {
        let whole = GetWindowDC(window.0);
        FrameRect(whole, &size, Object::brush(color).as_brush());
        ReleaseDC(window.0, whole);
    }
}

/// Handles `WM_PAINT` without flicker.
pub fn paint_window(window: Window, draw: impl FnOnce(Canvas)) {
    let mut paint = PAINTSTRUCT::default();
    let rect = window.client_rect();
    // SAFETY: Begin and end belong together.
    unsafe {
        Canvas(BeginPaint(window.0, &mut paint)).buffered(rect.right, rect.bottom, draw);
        EndPaint(window.0, &paint);
    }
}

/// Draws a window with all its children off the screen and shows the finished picture. Without
/// this, the controls appear one after another.
pub fn draw_at_once(window: Window) {
    let rect = window.client_rect();
    // SAFETY: The window is valid, and the style is put back.
    unsafe {
        let style = GetWindowLongPtrW(window.0, GWL_STYLE);
        // The picture must cover the children too.
        SetWindowLongPtrW(window.0, GWL_STYLE, style & !(WS_CLIPCHILDREN as isize));
        let screen = GetDCEx(window.0, null_mut(), DCX_CACHE);
        Canvas(screen).buffered(rect.right, rect.bottom, |canvas| {
            PrintWindow(window.0, canvas.0, PW_CLIENTONLY);
        });
        ReleaseDC(window.0, screen);
        SetWindowLongPtrW(window.0, GWL_STYLE, style);
        let done = RDW_VALIDATE | RDW_ALLCHILDREN;
        RedrawWindow(window.0, null(), null_mut(), done);
        let frame = RDW_FRAME | RDW_INVALIDATE | RDW_NOCHILDREN | RDW_UPDATENOW;
        RedrawWindow(window.0, null(), null_mut(), frame);
    }
}

/// The canvas of a window, or of the screen.
pub struct WindowCanvas {
    window: Window,
    pub canvas: Canvas,
}

impl WindowCanvas {
    pub fn new(window: Window) -> Self {
        // SAFETY: Released on drop.
        let canvas = Canvas(unsafe { GetDC(window.0) });
        Self { window, canvas }
    }

    pub fn screen() -> Self {
        Self::new(Window(std::ptr::null_mut()))
    }
}

impl Drop for WindowCanvas {
    fn drop(&mut self) {
        // SAFETY: Comes from `GetDC` for the same window.
        unsafe { ReleaseDC(self.window.0, self.canvas.0) };
    }
}
