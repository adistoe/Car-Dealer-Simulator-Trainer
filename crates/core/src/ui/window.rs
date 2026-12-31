//! The main window and its thread.

use std::cell::Cell;
use std::collections::VecDeque;
use std::os::windows::io::AsRawHandle;
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::process;
use std::ptr::{null, null_mut};
use std::rc::Rc;
use std::sync::atomic::{AtomicPtr, Ordering};
use std::sync::{Mutex, mpsc};
use std::thread::{self, JoinHandle};
use std::time::{Duration, Instant};

use trainer_common::handle::owned;
use trainer_common::loader_api::closed_event;
use trainer_common::wide::wide;
use windows_sys::Win32::Foundation::{
    HINSTANCE, HWND, LPARAM, LRESULT, POINT, RECT, WAIT_OBJECT_0, WPARAM,
};
use windows_sys::Win32::Graphics::Gdi::{
    GetMonitorInfoW, HMONITOR, MONITOR_DEFAULTTONEAREST, MONITOR_DEFAULTTONULL, MONITORINFO,
    MonitorFromPoint, MonitorFromRect, MonitorFromWindow,
};
use windows_sys::Win32::System::SystemInformation::GetTickCount;
use windows_sys::Win32::System::Threading::{
    EVENT_MODIFY_STATE, OpenEventW, SetEvent, WaitForSingleObject,
};
use windows_sys::Win32::UI::Controls::{DRAWITEMSTRUCT, MEASUREITEMSTRUCT, ODT_COMBOBOX, ODT_MENU};
use windows_sys::Win32::UI::Input::KeyboardAndMouse::{GetKeyState, VK_CONTROL};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    CreateWindowExW, DefWindowProcW, DispatchMessageW, GetForegroundWindow, GetMessageW, HWND_TOP,
    IDC_ARROW, IsDialogMessageW, LoadCursorW, MINMAXINFO, MSG, PostMessageW, PostQuitMessage,
    RegisterClassW, SW_SHOW, SW_SHOWMINNOACTIVE, SW_SHOWNOACTIVATE, SWP_NOACTIVATE, SWP_NOMOVE,
    SWP_NOSIZE, SWP_SHOWWINDOW, SetWindowPos, TranslateMessage, UnregisterClassW, WM_APP, WM_CLOSE,
    WM_COMMAND, WM_DESTROY, WM_DRAWITEM, WM_EXITSIZEMOVE, WM_GETMINMAXINFO, WM_KEYDOWN,
    WM_MEASUREITEM, WM_NOTIFY, WM_SIZE, WM_TIMER, WNDCLASSW, WNDPROC, WS_CHILD, WS_CLIPCHILDREN,
    WS_EX_CONTROLPARENT, WS_OVERLAPPEDWINDOW, WS_POPUP, WS_VISIBLE, WS_VSCROLL,
};
use windows_sys::core::{PCWSTR, w};

use super::column_menu;
use super::connection::{Connection, Link};
use super::controls::Controls;
use super::items::ItemTable;
use super::layout::Layout;
use super::sections::Page;
use super::state::State;
use super::table::VehicleTable;
use super::theme::Theme;
use super::trading::Trading;
use super::{CurrentVehicle, Setup, TITLE, UI, Ui, dialog, model_menu, panel, timer, with_ui};
use crate::app::{
    game_window, is_in_game, run_on_main_within, set_window_position, window_position,
};
use crate::game::device_apps::apps_tick;
use crate::game::extras::extras_off;
use crate::game::photo::abort_photos;
use crate::game::repair::check_score;
use crate::jobs::locks::PlayerLocks;
use crate::jobs::pending::PendingRepairs;
use crate::jobs::queue::SaleQueue;
use crate::lang::{LANGUAGES, t};
use crate::log;
use crate::settings::Settings;
use crate::win::Window;
use crate::win::common_controls::{self, DarkLook, ModernLook, use_dark_look, use_dark_title_bar};
use crate::win::gdi::Canvas;
use crate::win::smooth::GdiPlus;

/// Closes the window, because the mod is unloaded.
const WM_TRAINER_STOP: u32 = WM_APP + 0x3B0;
/// The right-click menu or one of its submenus was drawn.
pub const WM_SHAPE_MENUS: u32 = WM_APP + 0x3B1;

const MAIN_CLASS: PCWSTR = w!("CDSTrainerWnd");
const PANEL_CLASS: PCWSTR = w!("CDSTrainerPanel");
pub const MENU_CLASS: PCWSTR = w!("CDSTrainerMenu");
pub const MODELS_CLASS: PCWSTR = w!("CDSTrainerModels");
pub const DIALOG_CLASS: PCWSTR = w!("CDSTrainerDialog");

/// The main window, for other threads
static MAIN: AtomicPtr<std::ffi::c_void> = AtomicPtr::new(null_mut());
static THREAD: Mutex<Option<JoinHandle<()>>> = Mutex::new(None);

/// Opens the window on its own thread. Returns false if that is not possible.
pub fn open(instance: HINSTANCE, settings: Settings, setup: Setup) -> bool {
    let (ready, is_ready) = mpsc::channel();
    let instance = instance as usize;
    let thread = thread::Builder::new()
        .name("CDSTrainer window".to_owned())
        .spawn(move || {
            run(instance as HINSTANCE, settings, setup, || {
                // The other end may have stopped waiting.
                let _ = ready.send(());
            });
        });
    let Ok(thread) = thread else {
        return false;
    };
    let answer = is_ready.recv_timeout(Duration::from_secs(10));
    if answer == Err(mpsc::RecvTimeoutError::Disconnected) {
        let _ = thread.join();
        return false;
    }
    *lock_thread() = Some(thread);
    true
}

fn lock_thread() -> std::sync::MutexGuard<'static, Option<JoinHandle<()>>> {
    THREAD
        .lock()
        .unwrap_or_else(std::sync::PoisonError::into_inner)
}

/// Closes the window and waits for its thread. Returns false if it hangs.
pub fn close() -> bool {
    let mut thread = lock_thread();
    let Some(running) = thread.as_ref() else {
        return true;
    };
    // SAFETY: The message has no parameters, and the handle is valid as long as `running`.
    let result = unsafe {
        PostMessageW(MAIN.load(Ordering::Acquire), WM_TRAINER_STOP, 0, 0);
        WaitForSingleObject(running.as_raw_handle(), 30_000)
    };
    if result != WAIT_OBJECT_0 {
        log!("Mod does not respond, the old version stays in memory");
        return false;
    }
    if let Some(thread) = thread.take() {
        // A panic is already in the log.
        let _ = thread.join();
    }
    log!("Mod unloaded");
    true
}

/// Lets the window of this thread handle a message. A panic must not reach Windows.
pub fn guard(handle: impl FnOnce(&Ui) -> Option<LRESULT>) -> Option<LRESULT> {
    catch_unwind(AssertUnwindSafe(|| with_ui(handle)))
        .ok()
        .flatten()
        .flatten()
}

/// The window classes, removed again before the DLL is unloaded.
struct Classes(HINSTANCE);

impl Classes {
    fn register(instance: HINSTANCE, theme: &Theme) -> Self {
        // A build that was unloaded without removing its classes may have had the same address.
        Self::unregister(instance);
        let class = |name: PCWSTR, procedure: WNDPROC| {
            let class = WNDCLASSW {
                lpfnWndProc: procedure,
                hInstance: instance,
                lpszClassName: name,
                // SAFETY: This is a cursor of Windows.
                hCursor: unsafe { LoadCursorW(null_mut(), IDC_ARROW) },
                hbrBackground: theme.background.as_brush(),
                ..Default::default()
            };
            // SAFETY: The structure is complete.
            unsafe { RegisterClassW(&class) };
        };
        class(MAIN_CLASS, Some(main_proc));
        class(PANEL_CLASS, Some(panel::panel_proc));
        class(MENU_CLASS, Some(column_menu::menu_proc));
        class(MODELS_CLASS, Some(model_menu::models_proc));
        class(DIALOG_CLASS, Some(dialog::dialog_proc));
        Self(instance)
    }

    fn unregister(instance: HINSTANCE) {
        for name in [
            MAIN_CLASS,
            PANEL_CLASS,
            MENU_CLASS,
            MODELS_CLASS,
            DIALOG_CLASS,
        ] {
            // SAFETY: The name is zero-terminated. Windows keeps classes that still have windows.
            unsafe { UnregisterClassW(name, instance) };
        }
    }
}

impl Drop for Classes {
    fn drop(&mut self) {
        Self::unregister(self.0);
    }
}

fn run(instance: HINSTANCE, settings: Settings, setup: Setup, ready: impl FnOnce()) {
    let _look = ModernLook::activate(instance);
    if common_controls::load().is_none() {
        log!("The common controls are not available");
        return;
    }
    let _smooth = GdiPlus::start();
    let theme = Theme::new();
    let _classes = Classes::register(instance, &theme);
    let ui = Rc::new(Ui::create(instance, settings, theme, setup));
    let main = ui.main;
    MAIN.store(main.0, Ordering::Release);
    UI.set(Some(ui.clone()));
    ui.fill_language_names();
    ui.fill_brands();
    ui.hide_saved_columns();
    ui.arrange();
    main.start_timer(timer::AFTER, 100);
    main.start_timer(timer::POLL, 300);
    main.start_timer(timer::APPS, 100);
    main.start_timer(timer::MAP, 30);
    ui.show_first();
    drop(ui);
    ready();
    run_messages(main);
    MAIN.store(null_mut(), Ordering::Release);
    UI.set(None);
}

fn run_messages(main: Window) {
    let mut message = MSG::default();
    // SAFETY: The structure is valid, and the windows belong to this thread.
    unsafe {
        while GetMessageW(&mut message, null_mut(), 0, 0) > 0 {
            let is_find = message.message == WM_KEYDOWN
                && message.wParam == usize::from(b'F')
                && GetKeyState(VK_CONTROL.into()) < 0;
            if is_find {
                with_ui(Ui::find);
            } else if IsDialogMessageW(main.0, &message) == 0 {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
    }
}

/// The work area of a monitor.
pub fn work_area(monitor: HMONITOR) -> Option<RECT> {
    let mut info = MONITORINFO {
        cbSize: size_of::<MONITORINFO>() as u32,
        ..Default::default()
    };
    // SAFETY: The size matches the structure.
    (unsafe { GetMonitorInfoW(monitor, &mut info) } != 0).then_some(info.rcWork)
}

fn rect_at(x: i32, y: i32, width: i32, height: i32) -> RECT {
    RECT {
        left: x,
        top: y,
        right: x + width,
        bottom: y + height,
    }
}

/// Position and size of the window: those of the last time, but always on a screen.
fn window_place(settings: &Settings, theme: &Theme) -> (i32, i32, i32, i32) {
    let size = |key, default, least| {
        settings
            .int(key, theme.scale(default))
            .max(theme.scale(least))
    };
    let (mut width, mut height) = (size("WindowW", 1480, 880), size("WindowH", 1000, 520));
    let (mut x, mut y) = window_position().unwrap_or((80, 80));
    if !settings.text("WindowX").is_empty() {
        let last = (settings.int("WindowX", 80), settings.int("WindowY", 80));
        let title = rect_at(last.0, last.1, width, 40);
        // SAFETY: The rectangle is valid.
        if unsafe { !MonitorFromRect(&title, MONITOR_DEFAULTTONULL).is_null() } {
            (x, y) = last;
        }
    }
    // SAFETY: The rectangle is valid.
    let monitor =
        unsafe { MonitorFromRect(&rect_at(x, y, width, height), MONITOR_DEFAULTTONEAREST) };
    if let Some(area) = work_area(monitor) {
        width = width.min(area.right - area.left);
        height = height.min(area.bottom - area.top);
        x = x.min(area.right - width).max(area.left);
        y = y.min(area.bottom - height).max(area.top);
    }
    set_window_position(x, y);
    (x, y, width, height)
}

fn create_panel(parent: Window, style: u32, instance: HINSTANCE) -> Window {
    let style = WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | style;
    let ex_style = WS_EX_CONTROLPARENT;
    // SAFETY: The class exists and the parent is valid.
    Window(unsafe {
        CreateWindowExW(
            ex_style,
            PANEL_CLASS,
            null(),
            style,
            0,
            0,
            10,
            10,
            parent.0,
            null_mut(),
            instance,
            null(),
        )
    })
}

impl Ui {
    fn create(instance: HINSTANCE, settings: Settings, theme: Theme, setup: Setup) -> Self {
        let (mut x, mut y, width, height) = window_place(&settings, &theme);
        if setup.off_screen {
            (x, y) = (-20_000, -20_000);
        }
        let title = wide(TITLE);
        // SAFETY: The class exists and the title is zero-terminated.
        let main = Window(unsafe {
            CreateWindowExW(
                0,
                MAIN_CLASS,
                title.as_ptr(),
                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                x,
                y,
                width,
                height,
                null_mut(),
                null_mut(),
                instance,
                null(),
            )
        });
        use_dark_title_bar(main);
        let side = create_panel(main, 0, instance);
        let content = create_panel(main, WS_VSCROLL, instance);
        use_dark_look(content, DarkLook::Explorer);
        let bar = create_panel(main, 0, instance);
        let trading = Trading::load(&settings);
        let minimum = trading.minimum.get();
        let controls = Controls::create(side, content, bar, instance, &theme, &settings, minimum);
        let current = CurrentVehicle {
            id: settings.text("LastVehicle"),
            ..CurrentVehicle::default()
        };
        Self {
            instance,
            setup,
            main,
            side,
            content,
            bar,
            controls,
            hot: Cell::new(None),
            hot_title: Cell::new(None),
            column_menu: Default::default(),
            model_menu: Default::default(),
            dialog: Default::default(),
            layout: Layout::load(&settings),
            is_new: Cell::new(true),
            next_apps: Cell::new(None),
            connection: Connection::default(),
            poll: Default::default(),
            current: State::new(current),
            shop_open: Cell::new(None),
            table: VehicleTable::load(&settings),
            spaces: State::default(),
            places: Default::default(),
            items: ItemTable::load(&settings),
            trading,
            activity: Default::default(),
            events: State::default(),
            run: State::default(),
            lineup: State::default(),
            last_job: Cell::new(0),
            all_paused: Cell::new(settings.flag("AllPaused", false)),
            held: State::default(),
            menu_rows: State::default(),
            results: State::default(),
            painted: State::default(),
            close_after: Cell::new(false),
            middle_down: Cell::new(None),
            trip_check: Cell::new(None),
            reload_after: Cell::new(false),
            queue: State::new(SaleQueue::load(&settings)),
            queue_checked: Cell::new(None),
            pending: State::new(PendingRepairs::load(&settings)),
            locks: State::new(PlayerLocks::load(&settings)),
            show_model: State::new(settings.text("ShowroomModel")),
            settings,
            theme,
        }
    }

    /// Opens a popup window at a point, or where there is space for it. `keep` stores it before it
    /// gets its first messages from being shown.
    pub(super) fn open_popup(
        &self,
        class: PCWSTR,
        mut at: POINT,
        width: i32,
        height: i32,
        keep: impl FnOnce(Window),
    ) {
        let is_hidden = self.setup.off_screen;
        if is_hidden {
            let RECT { left, top, .. } = self.main.rect();
            at = POINT { x: left, y: top };
        }
        // SAFETY: Has no requirements.
        let monitor = unsafe { MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST) };
        if let Some(area) = work_area(monitor).filter(|_| !is_hidden) {
            at.x = at.x.min(area.right - width).max(area.left);
            at.y = at.y.min(area.bottom - height).max(area.top);
        }
        // SAFETY: The class exists, and the main window owns the popup.
        let popup = Window(unsafe {
            CreateWindowExW(
                0,
                class,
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
        common_controls::round_corners(popup);
        keep(popup);
        if is_hidden {
            popup.show(SW_SHOWNOACTIVATE);
        } else {
            popup.show(SW_SHOW);
            popup.bring_to_front();
        }
    }

    /// The languages, until the texts are shown in the chosen one.
    fn fill_language_names(&self) {
        let code = self.settings.text("Language");
        let selected = LANGUAGES.iter().position(|language| language.code == code);
        let names = LANGUAGES.iter().map(|language| language.name);
        let entries = std::iter::once("").chain(names);
        self.controls
            .title
            .language
            .fill(entries, selected.map_or(0, |index| index + 1));
    }

    /// Shows the window. After a handover it does not cover the game, which is just starting.
    fn show_first(&self) {
        if self.setup.off_screen {
            self.main.show(SW_SHOWNOACTIVATE);
            return;
        }
        let Some(is_minimized) = self.take_handover() else {
            self.main.show(SW_SHOW);
            self.main.bring_to_front();
            return;
        };
        if is_minimized {
            self.main.show(SW_SHOWMINNOACTIVE);
            return;
        }
        // SAFETY: Works with any handle.
        unsafe {
            let front = GetForegroundWindow();
            let after = if game_window() == Some(front) {
                front
            } else {
                HWND_TOP
            };
            let flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW;
            SetWindowPos(self.main.0, after, 0, 0, 0, 0, flags);
        }
    }

    /// Whether the window that waited for the game was minimized, if it was closed just now.
    fn take_handover(&self) -> Option<bool> {
        if !is_in_game() {
            return None;
        }
        let entry = self.settings.text("Handover");
        self.settings.remove("Handover");
        let (at, is_minimized) = entry.split_once(',')?;
        // SAFETY: Has no requirements.
        let passed = unsafe { GetTickCount() }.wrapping_sub(at.parse().ok()?);
        (passed < 60_000).then_some(is_minimized == "1")
    }

    /// The window in the game continues where the waiting one stopped.
    fn store_handover(&self) {
        // SAFETY: Has no requirements.
        let now = unsafe { GetTickCount() };
        self.settings.set(
            "Handover",
            format!("{now},{}", i32::from(self.main.is_minimized())),
        );
    }

    /// The smallest size of the window, but never larger than the screen.
    fn limit_size(&self, info: &mut MINMAXINFO) {
        let mut least = POINT {
            x: self.s(970),
            y: self.s(520),
        };
        // SAFETY: Works with any handle.
        let monitor = unsafe { MonitorFromWindow(self.main.0, MONITOR_DEFAULTTONEAREST) };
        if let Some(area) = work_area(monitor) {
            least.x = least.x.min(area.right - area.left);
            least.y = least.y.min(area.bottom - area.top);
        }
        info.ptMinTrackSize = least;
        if self.setup.off_screen {
            info.ptMaxTrackSize = POINT { x: 5000, y: 5000 };
        }
    }

    /// Draws an item without flicker.
    pub(super) fn draw_item(&self, item: &DRAWITEMSTRUCT) {
        Canvas(item.hDC).buffered_part(item.rcItem, |canvas| {
            let hDC = canvas.0;
            self.draw_item_on(&DRAWITEMSTRUCT { hDC, ..*item });
        });
    }

    fn draw_item_on(&self, item: &DRAWITEMSTRUCT) {
        if item.CtlType == ODT_COMBOBOX {
            self.draw_entry(item);
            return;
        }
        let list = &self.controls.list;
        let control = Window(item.hwndItem);
        let canvas = Canvas(item.hDC);
        let controls = &self.controls;
        if control == list.spaces {
            canvas.fill(item.rcItem, &self.theme.card);
            self.draw_spaces(canvas, item.rcItem.right, true);
        } else if let Some(page) = controls.heads.iter().position(|&head| head == control) {
            self.draw_page_title(canvas, item.rcItem, Page::ALL[page]);
        } else if controls
            .groups
            .hints
            .iter()
            .any(|(hint, _)| *hint == control)
        {
            self.draw_hint(canvas, item.rcItem, control);
        } else {
            self.draw_button(item);
        }
    }

    /// Keeps the apps of the tablet and the computer complete, independent of running jobs.
    fn update_apps(&self) {
        let is_on = self.is_ready() && self.controls.extras.tablet.is_checked();
        if !is_on || !super::state::is_due(self.next_apps.get()) {
            return;
        }
        if run_on_main_within(Duration::from_millis(300), apps_tick).is_none() {
            // Main menu or loading: check less often
            self.next_apps
                .set(Some(Instant::now() + Duration::from_secs(3)));
        }
    }

    fn read_first_time(&self) {
        self.is_new.set(false);
        self.set_link(if is_in_game() {
            Link::NoSave
        } else {
            Link::NoGame
        });
        let is_loaded = is_in_game() && self.is_save_loaded() == Some(true);
        self.apply_language();
        if is_loaded {
            self.status(t("Reading vehicles …"));
            self.refresh(false);
        } else {
            self.show_waiting();
        }
    }

    /// After a job: the game's own notification about the rating and the new data of the vehicles.
    fn read_again(&self) {
        let ids = self.poll.score_ids.update(std::mem::take);
        if !ids.is_empty() {
            crate::app::run_on_main(|| ids.iter().for_each(|id| check_score(id, false)));
        }
        self.refresh(true);
    }

    fn on_timer(&self, number: usize) {
        if number == timer::MAP {
            self.watch_map();
            self.continue_trip();
            return;
        }
        let is_shooting = self.run.with(|run| run.photos.shooting.is_some());
        if self.close_after.get() && !is_shooting {
            self.close_after.set(false);
            self.main.post(WM_CLOSE, 0);
            return;
        }
        self.reload_when_done();
        let is_new = self.is_new.get();
        match number {
            timer::STEP => self.step(),
            timer::NEXT => {
                self.main.stop_timer(timer::NEXT);
                self.next_job();
            }
            timer::POLL if !is_new => self.poll(),
            timer::APPS => {
                self.update_apps();
                return;
            }
            timer::AFTER => {
                self.main.stop_timer(timer::AFTER);
                if self.is_busy() {
                    return;
                }
                if is_new {
                    self.read_first_time();
                    return;
                }
                self.read_again();
            }
            _ => {}
        }
        if !self.is_new.get() {
            self.show_activity();
        }
    }

    fn shut_down(&self) {
        const TIMEOUT: Duration = Duration::from_secs(2);
        self.save_settings();
        self.save_columns();
        if self.run.with(|run| run.photos.shooting.is_some()) {
            run_on_main_within(TIMEOUT, abort_photos);
        }
        run_on_main_within(TIMEOUT, extras_off);
        if let Some(rect) = self.main.normal_rect() {
            set_window_position(rect.left, rect.top);
        }
        self.main.destroy();
    }

    /// Closing the window ends the mod; the loader stays in the game, and starting `CDSTrainer.exe`
    /// again loads the mod anew.
    fn on_close(&self) {
        self.lineup.update(VecDeque::clear);
        if self.run.with(|run| run.photos.shooting.is_some()) {
            // The vehicle returns from the studio first, see `on_timer`.
            self.close_after.set(true);
            self.finish("Cancelled");
            return;
        }
        log!("Window closed");
        tell_closed();
        self.shut_down();
    }

    fn store_position(&self) {
        if let Some(rect) = self.main.normal_rect() {
            self.settings.set("WindowX", rect.left);
            self.settings.set("WindowY", rect.top);
            self.settings.set("WindowW", rect.right - rect.left);
            self.settings.set("WindowH", rect.bottom - rect.top);
        }
    }

    /// Returns `None` for messages that Windows should handle.
    ///
    /// # Safety
    ///
    /// The parameters must be those of the message.
    unsafe fn on_message(&self, id: u32, wparam: WPARAM, lparam: LPARAM) -> Option<LRESULT> {
        match id {
            WM_SIZE => self.arrange(),
            // SAFETY: Windows sends this structure with the message.
            WM_GETMINMAXINFO => self.limit_size(unsafe { &mut *(lparam as *mut MINMAXINFO) }),
            WM_DRAWITEM => {
                // SAFETY: Windows sends this structure with the message.
                let item = unsafe { &*(lparam as *const DRAWITEMSTRUCT) };
                if item.CtlType == ODT_MENU {
                    self.draw_menu_row(item);
                } else {
                    self.draw_item(item);
                }
                return Some(1);
            }
            WM_SHAPE_MENUS => self.shape_menus(),
            WM_MEASUREITEM => {
                // SAFETY: Windows sends this structure with the message.
                let item = unsafe { &mut *(lparam as *mut MEASUREITEMSTRUCT) };
                if item.CtlType != ODT_MENU {
                    return None;
                }
                self.measure_menu_row(item);
                return Some(1);
            }
            WM_TIMER => self.on_timer(wparam),
            // SAFETY: The parameter is that of the message.
            WM_NOTIFY => return unsafe { self.on_notify(lparam) },
            WM_COMMAND => {
                if self.on_command(wparam as u16, u32::from((wparam >> 16) as u16)) {
                    self.redraw_heads();
                    if !self.is_new.get() {
                        self.show_activity();
                    }
                }
            }
            WM_CLOSE => self.on_close(),
            WM_TRAINER_STOP => {
                if !is_in_game() {
                    self.store_handover();
                }
                self.shut_down();
            }
            WM_EXITSIZEMOVE => self.store_position(), // moved or resized
            WM_DESTROY => {
                timer::ALL
                    .into_iter()
                    .for_each(|number| self.main.stop_timer(number));
                // SAFETY: Has no requirements.
                unsafe { PostQuitMessage(0) };
            }
            _ => return None,
        }
        Some(0)
    }
}

/// `CDSTrainer.exe` waits for the next game only if the player did not close the window.
fn tell_closed() {
    let name = wide(closed_event(process::id()));
    // SAFETY: The name is zero-terminated, and the event is closed by its owner.
    unsafe {
        if let Some(event) = owned(OpenEventW(EVENT_MODIFY_STATE, 0, name.as_ptr())) {
            SetEvent(event.as_raw_handle());
        }
    }
}

unsafe extern "system" fn main_proc(
    window: HWND,
    id: u32,
    wparam: WPARAM,
    lparam: LPARAM,
) -> LRESULT {
    // SAFETY: The parameters are those of the message.
    let result = guard(|ui| unsafe { ui.on_message(id, wparam, lparam) });
    // SAFETY: See above.
    result.unwrap_or_else(|| unsafe { DefWindowProcW(window, id, wparam, lparam) })
}
