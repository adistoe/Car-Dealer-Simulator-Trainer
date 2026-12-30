//! Questions in the look of the window.

use std::cell::Cell;
use std::ptr::null_mut;

use trainer_common::wide::wide;
use windows_sys::Win32::Foundation::{HWND, LPARAM, LRESULT, RECT, WPARAM};
use windows_sys::Win32::Graphics::Gdi::{
    DT_LEFT, DT_NOPREFIX, DT_WORDBREAK, HDC, MONITOR_DEFAULTTONEAREST, MonitorFromWindow,
    RDW_UPDATENOW,
};
use windows_sys::Win32::UI::Controls::{DRAWITEMSTRUCT, EM_SETLIMITTEXT, EM_SETSEL};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    BN_CLICKED, BS_OWNERDRAW, CreateWindowExW, DC_HASDEFID, DM_GETDEFID, DefWindowProcW,
    DispatchMessageW, EN_KILLFOCUS, EN_SETFOCUS, ES_AUTOHSCROLL, ES_NUMBER, GetMessageW, IDCANCEL,
    IDOK, IsDialogMessageW, MSG, PostQuitMessage, SW_SHOW, SW_SHOWNOACTIVATE, TranslateMessage,
    WM_CLOSE, WM_COMMAND, WM_CTLCOLOREDIT, WM_DESTROY, WM_DRAWITEM, WM_ERASEBKGND, WM_NULL,
    WM_PAINT, WM_PRINTCLIENT, WM_SETFOCUS, WS_CAPTION, WS_CLIPCHILDREN, WS_EX_CONTROLPARENT,
    WS_EX_DLGMODALFRAME, WS_POPUP, WS_SYSMENU, WS_TABSTOP,
};
use windows_sys::core::w;

use super::controls::create_child;
use super::drawing::on_button;
use super::state::State;
use super::window::{DIALOG_CLASS, guard, work_area};
use super::{Ui, theme};
use crate::lang::t;
use crate::win::Window;
use crate::win::common_controls::{cloak, subclass, use_dark_title_bar};
use crate::win::gdi::{Canvas, WindowCanvas, paint_window};

const MARGIN: i32 = 20;
const TEXT_WIDTH: i32 = 440;
const BUTTON: (i32, i32) = (100, 28);
const GAP: i32 = 8;
/// The box around the input field
const FIELD: (i32, i32) = (140, 28);

const YES: u16 = IDOK as u16;
/// Escape sends this too
const NO: u16 = IDCANCEL as u16;
const INPUT: u16 = 100;

/// The answer that the Enter key gives.
#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Suggested {
    Yes,
    No,
}

/// The open question.
#[derive(Default)]
pub struct Dialog {
    text: State<String>,
    buttons: Cell<Option<[Window; 2]>>,
    pub suggested: Cell<Option<Window>>,
    answer: Cell<Option<bool>>,
    /// Only if the question asks for a number
    field: Cell<Option<(Window, RECT)>>,
}

/// The input field of a question.
#[derive(Clone, Copy)]
struct Input {
    start: u32,
    /// The highest number of digits
    digits: usize,
}

pub unsafe extern "system" fn dialog_proc(
    window: HWND,
    id: u32,
    wparam: WPARAM,
    lparam: LPARAM,
) -> LRESULT {
    let result = guard(|ui| ui.on_dialog_message(Window(window), id, wparam, lparam));
    // SAFETY: The parameters are those of the message.
    result.unwrap_or_else(|| unsafe { DefWindowProcW(window, id, wparam, lparam) })
}

impl Ui {
    /// Asks a question and waits for yes or no.
    pub fn ask(&self, title: &str, question: &str, suggested: Suggested) -> bool {
        self.open_dialog(title, question, suggested, None).is_some()
    }

    /// Asks for a number. Returns `None` if the player cancels or enters nothing.
    pub fn ask_number(&self, title: &str, text: &str, start: u32, digits: usize) -> Option<u32> {
        let input = Input { start, digits };
        self.open_dialog(title, text, Suggested::Yes, Some(input))?
            .parse()
            .ok()
    }

    /// Shows the dialog. Returns the text of the input field, or `None` for a no.
    fn open_dialog(
        &self,
        title: &str,
        question: &str,
        suggested: Suggested,
        input: Option<Input>,
    ) -> Option<String> {
        if self.dialog.buttons.get().is_some() {
            return None;
        }
        self.dialog.text.set(question.to_owned());
        self.dialog.answer.set(None);
        let window = self.create_dialog(title, question, suggested, input);
        if window.0.is_null() {
            return None;
        }
        self.main.enable(false);
        // Without this, the buttons are white for a moment.
        cloak(window, true);
        window.show(if self.setup.off_screen {
            SW_SHOWNOACTIVATE
        } else {
            SW_SHOW
        });
        window.redraw_all(RDW_UPDATENOW);
        cloak(window, false);
        self.wait_for_answer(window);
        // The main window comes to the front only if it is enabled first.
        self.main.enable(true);
        let field = self.dialog.field.take();
        let text = field.map_or_else(String::new, |(field, _)| field.text());
        window.destroy();
        self.hot.set(None);
        self.dialog.buttons.set(None);
        self.dialog.suggested.set(None);
        (self.dialog.answer.get() == Some(true)).then_some(text)
    }

    fn create_dialog(
        &self,
        title: &str,
        question: &str,
        suggested: Suggested,
        input: Option<Input>,
    ) -> Window {
        let (button_width, button_height) = (self.s(BUTTON.0), self.s(BUTTON.1));
        let (margin, gap) = (self.s(MARGIN), self.s(GAP));
        let text = {
            let screen = WindowCanvas::new(self.main);
            let _font = screen.canvas.select(&self.theme.font);
            let format = DT_LEFT | DT_WORDBREAK | DT_NOPREFIX;
            screen
                .canvas
                .text_bounds(question, self.s(TEXT_WIDTH), format)
        };
        let width = text.cx.max(self.s(280)) + 2 * margin;
        let field_top = margin + text.cy + self.s(10);
        let text_bottom = match input {
            Some(_) => field_top + self.s(FIELD.1),
            None => margin + text.cy,
        };
        let buttons_top = text_bottom + margin;
        let height = buttons_top + button_height + self.s(16);

        let title = wide(title);
        // SAFETY: The class exists, the title is zero-terminated, and the main window owns the
        // dialog.
        let window = Window(unsafe {
            CreateWindowExW(
                WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT,
                DIALOG_CLASS,
                title.as_ptr(),
                WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
                0,
                0,
                width,
                height,
                self.main.0,
                null_mut(),
                self.instance,
                null_mut(),
            )
        });
        if window.0.is_null() {
            return window;
        }
        use_dark_title_bar(window);
        let (outside, inside) = (window.rect(), window.client_rect());
        self.center(
            window,
            width + outside.right - outside.left - inside.right,
            height + outside.bottom - outside.top - inside.bottom,
        );

        let no_left = width - margin - button_width;
        let yes_left = no_left - gap - button_width;
        let (yes, no) = if input.is_some() {
            ("OK", "Cancel")
        } else {
            ("Yes", "No")
        };
        if let Some(input) = input {
            self.create_input(window, field_top, input);
        }
        let buttons = [(yes, YES, yes_left), (no, NO, no_left)].map(|(text, id, left)| {
            let button = create_child(
                w!("BUTTON"),
                t(text),
                BS_OWNERDRAW as u32 | WS_TABSTOP,
                0,
                (left, buttons_top, button_width, button_height),
                window,
                id,
                self.instance,
            );
            button.set_font(self.theme.font.as_font());
            subclass(button, on_button);
            button
        });
        self.dialog.buttons.set(Some(buttons));
        self.dialog
            .suggested
            .set(Some(buttons[usize::from(suggested == Suggested::No)]));
        window
    }

    fn create_input(&self, window: Window, top: i32, input: Input) {
        let left = self.s(MARGIN);
        let rect = RECT {
            left,
            top,
            right: left + self.s(FIELD.0),
            bottom: top + self.s(FIELD.1),
        };
        let height = self.s(16);
        let place = (
            rect.left + self.s(9),
            i32::midpoint(rect.top, rect.bottom) - height / 2,
            rect.right - rect.left - self.s(18),
            height,
        );
        let field = create_child(
            w!("EDIT"),
            &input.start.to_string(),
            (ES_NUMBER | ES_AUTOHSCROLL) as u32 | WS_TABSTOP,
            0,
            place,
            window,
            INPUT,
            self.instance,
        );
        field.set_font(self.theme.font.as_font());
        field.send_number(EM_SETLIMITTEXT, input.digits, 0);
        field.send_number(EM_SETSEL, 0, -1);
        self.dialog.field.set(Some((field, rect)));
    }

    /// Puts the dialog in the middle of the main window, but not outside the screen.
    fn center(&self, window: Window, width: i32, height: i32) {
        let main = self.main.rect();
        let mut x = i32::midpoint(main.left, main.right) - width / 2;
        let mut y = i32::midpoint(main.top, main.bottom) - height / 2;
        // SAFETY: Works with any handle.
        let monitor = unsafe { MonitorFromWindow(self.main.0, MONITOR_DEFAULTTONEAREST) };
        if let Some(area) = work_area(monitor).filter(|_| !self.setup.off_screen) {
            x = x.min(area.right - width).max(area.left);
            y = y.min(area.bottom - height).max(area.top);
        }
        window.move_to(x, y, width, height);
    }

    fn wait_for_answer(&self, window: Window) {
        let mut message = MSG::default();
        while self.dialog.answer.get().is_none() {
            // SAFETY: The structure is valid, and the windows belong to this thread.
            unsafe {
                if GetMessageW(&mut message, null_mut(), 0, 0) <= 0 {
                    PostQuitMessage(0); // for the loop of the main window
                    return;
                }
                if IsDialogMessageW(window.0, &message) == 0 {
                    TranslateMessage(&message);
                    DispatchMessageW(&message);
                }
            }
        }
    }

    fn on_dialog_message(
        &self,
        window: Window,
        id: u32,
        wparam: WPARAM,
        lparam: LPARAM,
    ) -> Option<LRESULT> {
        let answer = |answer| {
            if self.dialog.answer.get().is_none() {
                self.dialog.answer.set(Some(answer));
                window.post(WM_NULL, 0); // wakes the loop up
            }
        };
        match id {
            WM_COMMAND if (wparam >> 16) as u32 == BN_CLICKED => match wparam as u16 {
                YES => answer(true),
                NO => answer(false),
                _ => {}
            },
            WM_COMMAND if matches!((wparam >> 16) as u32, EN_SETFOCUS | EN_KILLFOCUS) => {
                window.invalidate();
            }
            WM_CTLCOLOREDIT => return Some(self.color_field(Canvas(wparam as HDC))),
            WM_CLOSE | WM_DESTROY => answer(false),
            // Enter presses the button with the focus.
            DM_GETDEFID => {
                let focused = self.dialog.buttons.get().into_iter().flatten();
                let button = focused
                    .into_iter()
                    .find(|button| button.has_focus())
                    .or(self.dialog.suggested.get())?;
                return Some(((DC_HASDEFID << 16) | u32::from(button.id())) as LRESULT);
            }
            WM_SETFOCUS => match self.dialog.field.get() {
                Some((field, _)) => field.focus(),
                None => self.dialog.suggested.get()?.focus(),
            },
            WM_DRAWITEM => {
                // SAFETY: Windows sends this structure with the message.
                self.draw_item(unsafe { &*(lparam as *const DRAWITEMSTRUCT) });
                return Some(1);
            }
            WM_ERASEBKGND => return Some(1),
            WM_PRINTCLIENT => self.paint_dialog(window, Canvas(wparam as HDC)),
            WM_PAINT => paint_window(window, |canvas| self.paint_dialog(window, canvas)),
            _ => return None,
        }
        Some(0)
    }

    fn paint_dialog(&self, window: Window, canvas: Canvas) {
        let rect = window.client_rect();
        canvas.fill(rect, &self.theme.card);
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        canvas.set_text_color(theme::TEXT);
        let area = RECT {
            left: self.s(MARGIN),
            top: self.s(MARGIN),
            right: rect.right - self.s(MARGIN),
            bottom: rect.bottom,
        };
        self.dialog.text.with(|text| {
            canvas.text_in(area, text, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        });
        if let Some((field, rect)) = self.dialog.field.get() {
            self.paint_field(canvas, rect, field.has_focus());
        }
    }
}
