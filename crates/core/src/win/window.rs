//! Windows and controls.

use std::ptr::{null, null_mut};

use trainer_common::wide::{from_wide, wide};
use windows_sys::Win32::Foundation::{HWND, LPARAM, LRESULT, POINT, RECT, WPARAM};
use windows_sys::Win32::Graphics::Gdi::{HFONT, InvalidateRect, RDW_ALLCHILDREN, RDW_ERASE};
use windows_sys::Win32::Graphics::Gdi::{
    RDW_INVALIDATE, RDW_UPDATENOW, REDRAW_WINDOW_FLAGS, RedrawWindow,
};
use windows_sys::Win32::System::Threading::GetCurrentThreadId;
use windows_sys::Win32::UI::Controls::{BST_CHECKED, BST_UNCHECKED, EM_SETCUEBANNER};
use windows_sys::Win32::UI::Input::KeyboardAndMouse::{
    EnableWindow, GetFocus, IsWindowEnabled, SetFocus,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    BM_GETCHECK, BM_SETCHECK, DestroyWindow, FindWindowExW, GWLP_USERDATA, GetClientRect,
    GetCursorPos, GetDlgCtrlID, GetForegroundWindow, GetSystemMetrics, GetWindowLongPtrW,
    GetWindowRect, GetWindowTextLengthW, GetWindowTextW, GetWindowThreadProcessId, IDYES, IsIconic,
    IsWindowVisible, IsZoomed, KillTimer, MB_ICONQUESTION, MB_YESNO, MESSAGEBOX_RESULT,
    MESSAGEBOX_STYLE, MessageBoxW, MoveWindow, PostMessageW, SHOW_WINDOW_CMD, SM_CXVIRTUALSCREEN,
    SM_CYVIRTUALSCREEN, SM_XVIRTUALSCREEN, SM_YVIRTUALSCREEN, SW_ERASE, SW_HIDE, SW_INVALIDATE,
    SW_SCROLLCHILDREN, SW_SHOW, ScrollWindowEx, SendMessageW, SetForegroundWindow, SetTimer,
    SetWindowLongPtrW, SetWindowTextW, ShowWindow, WM_SETFONT, WM_SETREDRAW,
};

/// The menus of Windows that this thread has open, with their submenus.
pub fn open_menus() -> impl Iterator<Item = Window> {
    /// The number of the window class instead of a name
    const MENU: usize = 32768;
    let next = |after: HWND| {
        // SAFETY: The class is known, and a missing window ends the search.
        let menu = unsafe { FindWindowExW(null_mut(), after, MENU as *const u16, null()) };
        (!menu.is_null()).then_some(menu)
    };
    std::iter::successors(next(null_mut()), move |&menu| next(menu))
        .filter(|&menu| {
            // SAFETY: Has no requirements.
            unsafe { GetWindowThreadProcessId(menu, null_mut()) == GetCurrentThreadId() }
        })
        .map(Window)
        .filter(|menu| menu.is_visible())
}

/// A handle of a window or control. The functions do nothing if the window is gone.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub struct Window(pub HWND);

impl Window {
    /// Sends a message.
    ///
    /// # Safety
    ///
    /// The parameters must be valid for this message.
    pub unsafe fn send(self, message: u32, wparam: WPARAM, lparam: LPARAM) -> LRESULT {
        // SAFETY: The caller guarantees valid parameters.
        unsafe { SendMessageW(self.0, message, wparam, lparam) }
    }

    /// Sends a message whose parameters are only numbers.
    pub fn send_number(self, message: u32, wparam: WPARAM, lparam: LPARAM) -> LRESULT {
        // SAFETY: Used for messages without pointers.
        unsafe { self.send(message, wparam, lparam) }
    }

    /// Puts a message without pointers into the queue.
    pub fn post(self, message: u32, wparam: WPARAM) {
        // SAFETY: There are no pointers in the message.
        unsafe { PostMessageW(self.0, message, wparam, 0) };
    }

    /// The number of a control.
    pub fn id(self) -> u16 {
        // SAFETY: Works with any handle.
        unsafe { GetDlgCtrlID(self.0) as u16 }
    }

    pub fn text(self) -> String {
        // SAFETY: The size matches the buffer.
        unsafe {
            let mut buffer = vec![0; GetWindowTextLengthW(self.0) as usize + 1];
            GetWindowTextW(self.0, buffer.as_mut_ptr(), buffer.len() as i32);
            from_wide(&buffer)
        }
    }

    pub fn set_text(self, text: &str) {
        let text = wide(text);
        // SAFETY: The text is zero-terminated.
        unsafe { SetWindowTextW(self.0, text.as_ptr()) };
    }

    /// Sets the text without flicker if it is the same. Returns whether it has changed.
    pub fn update_text(self, text: &str) -> bool {
        let changed = self.text() != text;
        if changed {
            self.set_text(text);
        }
        changed
    }

    /// The gray text of an empty field without the focus.
    pub fn set_hint(self, text: &str) {
        let text = wide(text);
        // SAFETY: The text is zero-terminated and copied.
        unsafe { self.send(EM_SETCUEBANNER, 0, text.as_ptr() as LPARAM) };
    }

    pub fn set_font(self, font: HFONT) {
        self.send_number(WM_SETFONT, font as WPARAM, 1);
    }

    /// Stops or continues drawing during larger changes.
    pub fn set_redraw(self, on: bool) {
        self.send_number(WM_SETREDRAW, on.into(), 0);
    }

    /// Whether a check box is ticked.
    pub fn is_checked(self) -> bool {
        self.send_number(BM_GETCHECK, 0, 0) == BST_CHECKED as LRESULT
    }

    pub fn set_checked(self, on: bool) {
        let state = if on { BST_CHECKED } else { BST_UNCHECKED };
        self.send_number(BM_SETCHECK, state as WPARAM, 0);
    }

    pub fn is_enabled(self) -> bool {
        // SAFETY: Works with any handle.
        unsafe { IsWindowEnabled(self.0) != 0 }
    }

    pub fn enable(self, on: bool) {
        if self.is_enabled() != on {
            // SAFETY: Works with any handle.
            unsafe { EnableWindow(self.0, on.into()) };
        }
    }

    pub fn show(self, command: SHOW_WINDOW_CMD) {
        // SAFETY: Works with any handle.
        unsafe { ShowWindow(self.0, command) };
    }

    pub fn set_visible(self, on: bool) {
        self.show(if on { SW_SHOW } else { SW_HIDE });
    }

    pub fn is_minimized(self) -> bool {
        // SAFETY: Works with any handle.
        unsafe { IsIconic(self.0) != 0 }
    }

    /// The position on the screen, `None` while the window is minimized or maximized.
    pub fn normal_rect(self) -> Option<RECT> {
        // SAFETY: Works with any handle.
        let is_zoomed = unsafe { IsZoomed(self.0) != 0 };
        (!self.is_minimized() && !is_zoomed).then(|| self.rect())
    }

    /// The position on the screen.
    pub fn rect(self) -> RECT {
        let mut rect = RECT::default();
        // SAFETY: Fills the given structure.
        unsafe { GetWindowRect(self.0, &mut rect) };
        rect
    }

    pub fn client_rect(self) -> RECT {
        let mut rect = RECT::default();
        // SAFETY: Fills the given structure.
        unsafe { GetClientRect(self.0, &mut rect) };
        rect
    }

    pub fn move_to(self, x: i32, y: i32, width: i32, height: i32) {
        // SAFETY: Works with any handle.
        unsafe { MoveWindow(self.0, x, y, width, height, 1) };
    }

    /// Draws the window again soon.
    pub fn invalidate(self) {
        // SAFETY: No rectangle means the whole window.
        unsafe { InvalidateRect(self.0, null(), 0) };
    }

    /// Draws a part of the window again soon.
    pub fn invalidate_rect(self, rect: RECT) {
        // SAFETY: The rectangle is valid.
        unsafe { InvalidateRect(self.0, &rect, 0) };
    }

    /// Draws the window with all children again.
    pub fn redraw_all(self, flags: REDRAW_WINDOW_FLAGS) {
        let flags = flags | RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN;
        // SAFETY: No region means the whole window.
        unsafe { RedrawWindow(self.0, null(), null_mut(), flags) };
    }

    /// Remembers another window that belongs to this one.
    pub fn set_partner(self, partner: Self) {
        // SAFETY: Only stores a number that the controls of Windows do not use.
        unsafe { SetWindowLongPtrW(self.0, GWLP_USERDATA, partner.0 as isize) };
    }

    pub fn partner(self) -> Self {
        // SAFETY: Has no requirements.
        Self(unsafe { GetWindowLongPtrW(self.0, GWLP_USERDATA) } as HWND)
    }

    pub fn is_visible(self) -> bool {
        // SAFETY: Has no requirements.
        unsafe { IsWindowVisible(self.0) != 0 }
    }

    /// Whether no part is outside the screens.
    pub fn is_on_screen(self) -> bool {
        let mut rect = RECT::default();
        // SAFETY: Changes the given structure.
        unsafe { GetWindowRect(self.0, &mut rect) };
        // SAFETY: Has no requirements.
        let [x, y, width, height] = [
            SM_XVIRTUALSCREEN,
            SM_YVIRTUALSCREEN,
            SM_CXVIRTUALSCREEN,
            SM_CYVIRTUALSCREEN,
        ]
        .map(|index| unsafe { GetSystemMetrics(index) });
        rect.left >= x && rect.top >= y && rect.right <= x + width && rect.bottom <= y + height
    }

    /// Moves the content with all children and draws what comes into view.
    pub fn scroll_content(self, distance: i32) {
        let flags = SW_SCROLLCHILDREN | SW_INVALIDATE | SW_ERASE;
        // SAFETY: Without rectangles and regions, the whole window is meant.
        unsafe {
            ScrollWindowEx(
                self.0,
                0,
                distance,
                null(),
                null(),
                null_mut(),
                null_mut(),
                flags,
            );
            RedrawWindow(self.0, null(), null_mut(), RDW_ALLCHILDREN | RDW_UPDATENOW);
        }
    }

    pub fn has_focus(self) -> bool {
        // SAFETY: Has no requirements.
        unsafe { GetFocus() == self.0 }
    }

    pub fn focus(self) {
        // SAFETY: Works with any handle.
        unsafe { SetFocus(self.0) };
    }

    pub fn is_foreground(self) -> bool {
        // SAFETY: Has no requirements.
        unsafe { GetForegroundWindow() == self.0 }
    }

    pub fn bring_to_front(self) {
        // SAFETY: Works with any handle.
        unsafe { SetForegroundWindow(self.0) };
    }

    pub fn start_timer(self, id: usize, milliseconds: u32) {
        // SAFETY: Without a function the timer only sends messages.
        unsafe { SetTimer(self.0, id, milliseconds, None) };
    }

    pub fn stop_timer(self, id: usize) {
        // SAFETY: Works with any handle.
        unsafe { KillTimer(self.0, id) };
    }

    pub fn destroy(self) {
        // SAFETY: Works with any handle.
        unsafe { DestroyWindow(self.0) };
    }

    /// Shows a message box and waits for the answer.
    pub fn message_box(
        self,
        text: &str,
        title: &str,
        style: MESSAGEBOX_STYLE,
    ) -> MESSAGEBOX_RESULT {
        let (text, title) = (wide(text), wide(title));
        // SAFETY: Both texts are zero-terminated.
        unsafe { MessageBoxW(self.0, text.as_ptr(), title.as_ptr(), style) }
    }

    /// Asks a question that is answered with yes or no.
    pub fn confirm(self, question: &str, title: &str) -> bool {
        self.message_box(question, title, MB_YESNO | MB_ICONQUESTION) == IDYES
    }
}

/// The mouse position on the screen.
pub fn cursor() -> POINT {
    let mut point = POINT::default();
    // SAFETY: Fills the given structure.
    unsafe { GetCursorPos(&mut point) };
    point
}
