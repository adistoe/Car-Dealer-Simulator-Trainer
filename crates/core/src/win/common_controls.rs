//! Version 6 of the common controls: modern look and subclassing.
//!
//! The game may not use the modern look for its own windows. An activation context gives the thread
//! of the window version 6, which draws buttons, check boxes and lists like current Windows. The
//! manifest is a resource of this DLL. The functions are looked up at runtime, because version 5
//! does not export all of them by name.

use std::mem::transmute;
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::ptr::null;
use std::sync::OnceLock;

use trainer_common::module::Module;
use trainer_common::wide::wide;
use windows_sys::Win32::Foundation::{
    GetLastError, HINSTANCE, HWND, INVALID_HANDLE_VALUE, LPARAM, LRESULT, POINT, WPARAM,
};
use windows_sys::Win32::Graphics::Dwm::{
    DWMWA_CLOAK, DWMWA_USE_IMMERSIVE_DARK_MODE, DWMWA_WINDOW_CORNER_PREFERENCE, DWMWCP_ROUND,
    DwmSetWindowAttribute,
};
use windows_sys::Win32::System::ApplicationInstallationAndServicing::{
    ACTCTXW, ActivateActCtx, CreateActCtxW, DeactivateActCtx, ReleaseActCtx,
};
use windows_sys::Win32::System::LibraryLoader::{GetModuleHandleW, GetProcAddress};
use windows_sys::Win32::UI::Controls::{
    HIMAGELIST, ICC_LISTVIEW_CLASSES, ICC_PROGRESS_CLASS, ICC_STANDARD_CLASSES, ILC_COLOR,
    INITCOMMONCONTROLSEX, LVM_SETIMAGELIST, LVSIL_SMALL, SetWindowTheme,
};
use windows_sys::Win32::UI::Shell::SUBCLASSPROC;
use windows_sys::Win32::UI::WindowsAndMessaging::WM_NCDESTROY;
use windows_sys::core::{BOOL, w};

use super::{List, Window};
use crate::log;

// Flags of `ACTCTXW`
const ACTCTX_FLAG_RESOURCE_NAME_VALID: u32 = 0x8;
const ACTCTX_FLAG_HMODULE_VALID: u32 = 0x80;

/// The ID of the manifest in the resources
const MANIFEST: u16 = 2;

type InitControls = unsafe extern "system" fn(*const INITCOMMONCONTROLSEX) -> BOOL;
type SetSubclass = unsafe extern "system" fn(HWND, SUBCLASSPROC, usize, usize) -> BOOL;
type RemoveSubclass = unsafe extern "system" fn(HWND, SUBCLASSPROC, usize) -> BOOL;
type DefSubclass = unsafe extern "system" fn(HWND, u32, WPARAM, LPARAM) -> LRESULT;
type CreateImageList = unsafe extern "system" fn(i32, i32, u32, i32, i32) -> HIMAGELIST;

struct Functions {
    set_subclass: SetSubclass,
    remove_subclass: RemoveSubclass,
    def_subclass: DefSubclass,
    create_image_list: CreateImageList,
}

static FUNCTIONS: OnceLock<Functions> = OnceLock::new();

/// Uses version 6 on this thread until it is dropped.
pub struct ModernLook {
    context: *mut std::ffi::c_void,
    cookie: usize,
}

impl ModernLook {
    pub fn activate(instance: HINSTANCE) -> Option<Self> {
        let path = wide(trainer_common::module::module_path(instance));
        let context = ACTCTXW {
            cbSize: size_of::<ACTCTXW>() as u32,
            dwFlags: ACTCTX_FLAG_HMODULE_VALID | ACTCTX_FLAG_RESOURCE_NAME_VALID,
            lpSource: path.as_ptr(),
            lpResourceName: usize::from(MANIFEST) as *const u16,
            hModule: instance,
            ..Default::default()
        };
        // SAFETY: The structure is complete and its path outlives the call.
        unsafe {
            let context = CreateActCtxW(&context);
            if context == INVALID_HANDLE_VALUE {
                log!("modern look not available ({})", GetLastError());
                return None;
            }
            let mut cookie = 0;
            ActivateActCtx(context, &mut cookie);
            Some(Self { context, cookie })
        }
    }
}

impl Drop for ModernLook {
    fn drop(&mut self) {
        // SAFETY: Both come from `activate` on the same thread.
        unsafe {
            DeactivateActCtx(0, self.cookie);
            ReleaseActCtx(self.context);
        }
    }
}

/// Loads the common controls. Returns `None` if they are not available.
pub fn load() -> Option<()> {
    if FUNCTIONS.get().is_some() {
        return Some(());
    }
    // SAFETY: This is a DLL of Windows, and it stays loaded.
    let module = unsafe { Module::load("comctl32.dll") }?;
    // SAFETY: The types are those of the documentation.
    let functions = unsafe {
        type Export = unsafe extern "system" fn() -> isize;
        let init = transmute::<Export, InitControls>(module.symbol(c"InitCommonControlsEx")?);
        init(&INITCOMMONCONTROLSEX {
            dwSize: size_of::<INITCOMMONCONTROLSEX>() as u32,
            dwICC: ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES,
        });
        Functions {
            set_subclass: transmute::<Export, SetSubclass>(module.symbol(c"SetWindowSubclass")?),
            remove_subclass: transmute::<Export, RemoveSubclass>(
                module.symbol(c"RemoveWindowSubclass")?,
            ),
            def_subclass: transmute::<Export, DefSubclass>(module.symbol(c"DefSubclassProc")?),
            create_image_list: transmute::<Export, CreateImageList>(
                module.symbol(c"ImageList_Create")?,
            ),
        }
    };
    module.leak();
    let _ = FUNCTIONS.set(functions);
    Some(())
}

/// A message to a control.
#[derive(Clone, Copy)]
pub struct Message {
    pub window: Window,
    pub id: u32,
    pub wparam: WPARAM,
    pub lparam: LPARAM,
}

impl Message {
    /// Lets the control handle the message.
    pub fn default(self) -> LRESULT {
        let Some(functions) = FUNCTIONS.get() else {
            return 0;
        };
        // SAFETY: The parameters are those of the message that is being handled.
        unsafe { (functions.def_subclass)(self.window.0, self.id, self.wparam, self.lparam) }
    }

    /// The mouse position in the control.
    pub fn point(self) -> POINT {
        let (x, y) = (self.lparam as u16 as i16, (self.lparam >> 16) as u16 as i16);
        POINT {
            x: x.into(),
            y: y.into(),
        }
    }
}

/// Handles the messages of a control. Returns `None` if the control should do it.
pub type Handler = fn(Message) -> Option<LRESULT>;

/// Sends the messages of a control through a function first. Each control can have one.
pub fn subclass(window: Window, handler: Handler) {
    if let Some(functions) = FUNCTIONS.get() {
        // SAFETY: `subclass_proc` stays valid, because the window is destroyed before the unload.
        unsafe { (functions.set_subclass)(window.0, Some(subclass_proc), 1, handler as usize) };
    }
}

unsafe extern "system" fn subclass_proc(
    window: HWND,
    id: u32,
    wparam: WPARAM,
    lparam: LPARAM,
    subclass: usize,
    handler: usize,
) -> LRESULT {
    let message = Message {
        window: Window(window),
        id,
        wparam,
        lparam,
    };
    if id == WM_NCDESTROY
        && let Some(functions) = FUNCTIONS.get()
    {
        // SAFETY: The control has this subclass.
        unsafe { (functions.remove_subclass)(window, Some(subclass_proc), subclass) };
        return message.default();
    }
    // SAFETY: `subclass` has stored a handler here.
    let handler = unsafe { transmute::<usize, Handler>(handler) };
    let result = catch_unwind(AssertUnwindSafe(|| handler(message)));
    result.ok().flatten().unwrap_or_else(|| message.default())
}

/// The dark looks that Windows has for its controls.
#[derive(Clone, Copy)]
pub enum DarkLook {
    /// Tables and scroll bars
    Explorer,
    /// Drop-down lists
    Field,
    /// Without a theme, so that the control uses its own colors
    Plain,
}

pub fn use_dark_look(window: Window, look: DarkLook) {
    let (name, ids) = match look {
        DarkLook::Explorer => (w!("DarkMode_Explorer"), null()),
        DarkLook::Field => (w!("DarkMode_CFD"), null()),
        DarkLook::Plain => (w!(""), w!("")),
    };
    // SAFETY: The names are zero-terminated.
    unsafe { SetWindowTheme(window.0, name, ids) };
}

/// Rounds the corners of a window that has no frame. Windows 10 ignores it.
pub fn round_corners(window: Window) {
    let corners = DWMWCP_ROUND;
    // SAFETY: The size matches the value.
    unsafe {
        DwmSetWindowAttribute(
            window.0,
            DWMWA_WINDOW_CORNER_PREFERENCE as u32,
            (&raw const corners).cast(),
            size_of_val(&corners) as u32,
        )
    };
}

/// Keeps a window off the screen although it is shown, for example until it is painted.
pub fn cloak(window: Window, on: bool) {
    let on = BOOL::from(on);
    // SAFETY: The size matches the value.
    unsafe {
        DwmSetWindowAttribute(
            window.0,
            DWMWA_CLOAK as u32,
            (&raw const on).cast(),
            size_of::<BOOL>() as u32,
        )
    };
}

/// Makes the title bar of a window dark.
pub fn use_dark_title_bar(window: Window) {
    let on: BOOL = 1;
    // SAFETY: The size matches the value. Older versions of Windows only return an error.
    unsafe {
        DwmSetWindowAttribute(
            window.0,
            DWMWA_USE_IMMERSIVE_DARK_MODE as u32,
            (&raw const on).cast(),
            size_of::<BOOL>() as u32,
        )
    };
}

/// Gives the menus of this process a dark frame until it is dropped. The function has no name, only a
/// number; without it, the frame stays bright.
pub struct DarkMenus {
    set_mode: SetAppMode,
    before: i32,
}

type SetAppMode = unsafe extern "system" fn(i32) -> i32;

impl DarkMenus {
    pub fn activate() -> Option<Self> {
        const SET_PREFERRED_APP_MODE: usize = 135;
        const FORCE_DARK: i32 = 2;
        // SAFETY: The window uses this DLL, so it stays loaded, and the type is the known one.
        unsafe {
            let module = GetModuleHandleW(w!("uxtheme.dll"));
            let function = GetProcAddress(module, SET_PREFERRED_APP_MODE as *const u8)?;
            let set_mode = transmute::<unsafe extern "system" fn() -> isize, SetAppMode>(function);
            let before = set_mode(FORCE_DARK);
            Some(Self { set_mode, before })
        }
    }
}

impl Drop for DarkMenus {
    fn drop(&mut self) {
        // SAFETY: Comes from `activate`.
        unsafe { (self.set_mode)(self.before) };
    }
}

/// Sets the height of the rows of a table, with an empty image that it deletes itself.
pub fn set_row_height(list: List, height: i32) {
    if let Some(functions) = FUNCTIONS.get() {
        // SAFETY: Has no requirements.
        let images = unsafe { (functions.create_image_list)(1, height, ILC_COLOR, 1, 1) };
        list.send_number(LVM_SETIMAGELIST, LVSIL_SMALL as WPARAM, images as LPARAM);
    }
}
