//! `CDSTrainerCore.dll`: the mod window. Runs inside the game; the loader attaches and detaches it.
#![allow(non_snake_case, reason = "the name of the DLL")]

pub mod app;
pub mod game;
mod jobs;
mod lang;
mod settings;
mod sync;
pub mod ue;
pub mod ui;
mod win;

use std::panic;
use std::ptr::null_mut;

use trainer_common::loader_api::{LOADER_API_VERSION, LoaderApi};
use windows_sys::Win32::Foundation::HINSTANCE;
use windows_sys::Win32::System::LibraryLoader::{
    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
    GetModuleHandleExW,
};

use settings::Settings;
use ui::{Setup, window};

/// The module that contains this code.
fn this_module() -> HINSTANCE {
    let flags =
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    let mut module = null_mut();
    // SAFETY: With this flag the name is any address in the module.
    unsafe { GetModuleHandleExW(flags, this_module as *const u16, &mut module) };
    module
}

/// Opens the window. Returns false if the loader does not fit or the window cannot be opened.
///
/// # Safety
///
/// `api` must be null or point to an interface that stays valid until `CoreStop` has returned true.
pub unsafe fn start(api: *mut LoaderApi, setup: Setup) -> bool {
    // SAFETY: The caller guarantees a valid pointer.
    let version = unsafe { api.as_ref() }.map(|api| api.version);
    if version != Some(LOADER_API_VERSION) {
        return false;
    }
    // SAFETY: The caller guarantees that the interface stays valid.
    unsafe { app::connect(api) };
    panic::set_hook(Box::new(|info| log!("{info}")));
    let settings = Settings::find(&app::dir().unwrap_or_default());
    log!("Mod {} started", app::VERSION);
    window::open(this_module(), settings, setup)
}

/// Opens the window.
///
/// # Safety
///
/// See `start`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn CoreStart(api: *mut LoaderApi) -> bool {
    // SAFETY: The caller guarantees a valid interface.
    unsafe { start(api, Setup::default()) }
}

/// Closes the window. Returns false if it hangs; the DLL must stay loaded then.
#[unsafe(no_mangle)]
pub extern "C" fn CoreStop() -> bool {
    window::close()
}
