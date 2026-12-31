//! Draws the real trainer window with invented vehicles and saves it as a picture.
//!
//! `cargo run --example demo -- <folder> <width> <height> <language>` writes `shot.bmp` into the
//! folder. The window stays off the screen, and its settings are kept in the folder too.

use std::error::Error;
use std::ffi::c_void;
use std::path::{Path, PathBuf};
use std::ptr::null_mut;
use std::time::Duration;
use std::{env, fs, process, slice, thread};

use CDSTrainerCore::game::types::{Area, Car, Lock, Place, Snapshot};
use CDSTrainerCore::ui::Setup;
use trainer_common::loader_api::{LOADER_API_VERSION, LoaderApi};
use trainer_common::wide::from_wide;
use windows_sys::Win32::Foundation::{HWND, LPARAM, RECT};
use windows_sys::Win32::Graphics::Gdi::{
    BI_RGB, BITMAPINFO, BITMAPINFOHEADER, CreateCompatibleDC, CreateDIBSection, DIB_RGB_COLORS,
    DeleteDC, DeleteObject, GdiFlush, RDW_ALLCHILDREN, RDW_ERASE, RDW_FRAME, RDW_INVALIDATE,
    RDW_UPDATENOW, RedrawWindow, SelectObject,
};
use windows_sys::Win32::Storage::Xps::PrintWindow;
use windows_sys::Win32::UI::Controls::{
    LVIS_STATEIMAGEMASK, LVITEMW, LVM_GETITEMCOUNT, LVM_GETITEMTEXTW, LVM_SETITEMSTATE,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    AdjustWindowRect, FindWindowExW, GetClientRect, GetDlgItem, GetWindowThreadProcessId,
    SWP_NOACTIVATE, SWP_NOMOVE, SWP_NOZORDER, SendMessageW, SetWindowPos, WM_TIMER,
    WS_OVERLAPPEDWINDOW,
};
use windows_sys::core::w;

/// The number of the vehicle table
const VEHICLES: i32 = 100;
/// The timer that reads the vehicles again
const READ_AGAIN: usize = 2;
const TICKED: [&str; 2] = ["Vesper Gale", "Orion Regal"];

fn vehicles() -> Vec<Car> {
    let car = |id: &str, name: &str, kind, color, state: &str, condition: f64| Car {
        id: id.to_owned(),
        name: name.to_owned(),
        kind,
        color,
        state: state.to_owned(),
        lock: Lock::Free,
        condition,
        paint: (condition * 0.9 + 0.1).min(1.0),
        body: (condition * 1.1).min(1.0),
        parts: (condition * 0.95 + 0.05).min(1.0),
        rating: condition * 0.9,
        photos: Some(0),
        slots: 23,
        ..Car::default()
    };
    let mut cars = vec![
        Car {
            distance: Some(32.0),
            ..car("A10000", "Kestrel Nova", "Sedan", "Black", "Ohio", 0.40)
        },
        Car {
            distance: Some(85.0),
            place: Some(Place::SIDE),
            spot: "1".to_owned(),
            ..car("A80000", "Vesper Gale", "Sedan", "Green", "NY", 0.62)
        },
        Car {
            garage: true,
            fresh: true,
            place: Some(Place::GARAGE),
            ..car("G10000", "Orion Regal", "Bus", "Gray", "", 0.55)
        },
        Car {
            distance: Some(67.0),
            service: true,
            ..car("T10000", "Tow Truck", "", "White", "Minnesota", 0.81)
        },
        Car {
            distance: Some(76.0),
            service: true,
            ..car("T20000", "Tow Transporter", "", "Gold", "Ohio", 0.77)
        },
        Car {
            distance: Some(30.0),
            lock: Lock::ForSale,
            place: Some(Place::SHOWROOM),
            spot: "2".to_owned(),
            photos: Some(6),
            ..car("A20000", "Kestrel Regent", "SUV", "Silver", "NY", 1.0)
        },
        Car {
            distance: Some(42.0),
            lock: Lock::InUse,
            ..car("A30000", "Orion Pulse", "Coupe", "Red", "Minnesota", 0.48)
        },
        Car {
            distance: Some(50.0),
            lock: Lock::Customer,
            ..car(
                "A40000",
                "Orion Summit",
                "Muscle Car",
                "Navy blue",
                "",
                0.35,
            )
        },
        Car {
            lock: Lock::NotOnMap,
            ..car("A60000", "Alder Wagon", "Wagon", "White", "NY", 0.44)
        },
    ];
    for (car, n) in cars.iter_mut().zip(0..) {
        car.fuel = 0.16 + 0.07 * f64::from(n);
        car.year = 1994 + 2 * n;
        car.km = if car.fresh {
            0.0
        } else {
            f64::from(123_456 - 9870 * n)
        };
        car.value = f64::from(2540 + 1830 * n);
    }
    cars
}

fn take_snapshot() -> Snapshot {
    if env::var_os("NO_SAVE").is_some() {
        return Snapshot {
            error: Some("No save is loaded".into()),
            ..Snapshot::default()
        };
    }
    let dlc = env::var_os("NO_DLC").is_none();
    let hand_back = dlc.then(|| Area::new(Place::HAND_BACK, 4, 4));
    let areas = [
        Area::new(Place::FRONT, 14, 5),
        Area::new(Place::SIDE, 8, 6),
        Area::new(Place::TUNING_AREA, 6, 0),
        Area::new(Place::WAREHOUSE, 10, 7),
        Area::new(Place::SHOWROOM, 5, 4),
        Area::new(Place::OFFICE, 1, 1),
        Area::new(Place::WHOLESALER, 1, 0),
        Area::new(Place::GARAGE, 50, 49),
        Area::new(Place::TRANSPORTER, 7, 7),
    ];
    Snapshot {
        dlc,
        cars: vehicles(),
        areas: areas.into_iter().chain(hand_back).collect(),
        ..Snapshot::default()
    }
}

/// There is no game, so everything runs at once.
unsafe extern "C" fn run_directly(
    function: unsafe extern "C" fn(*mut c_void),
    context: *mut c_void,
    _: u32,
) -> bool {
    // SAFETY: The caller passes the context that belongs to the function.
    unsafe { function(context) };
    true
}

/// Writes new settings and returns the interface that usually comes from the loader.
fn prepare(folder: &Path, language: &str) -> std::io::Result<LoaderApi> {
    let settings = folder.join("Car Dealer Simulator Trainer");
    fs::create_dir_all(&settings)?;
    // Pages and tabs by their numbers, such as `PAGE=0 PINNED=24 TAB=4 PINNED_TABS=0`
    let number = |name: &str| env::var(name).unwrap_or_else(|_| "0".to_owned());
    let pins = |name: &str, key: &str| -> String {
        let numbers = env::var(name).unwrap_or_default();
        numbers
            .chars()
            .map(|number| format!("{key}{number}=1\r\n"))
            .collect()
    };
    let pinned = pins("PINNED", "Pinned") + &pins("PINNED_TABS", "PinnedTab");
    let text = format!(
        "[Settings]\r\nLanguage={language}\r\nPage={}\r\nTab={}\r\n{pinned}[LockedVehicles]\r\nA10000=1\r\n",
        number("PAGE"),
        number("TAB"),
    );
    fs::write(settings.join("CDSTrainer.ini"), text)?;
    let mut api = LoaderApi::new();
    api.version = LOADER_API_VERSION;
    api.run_on_main = Some(run_directly);
    api.set_dir(folder);
    Ok(api)
}

/// The window of this process.
fn find_window() -> Option<HWND> {
    let mut window = null_mut();
    loop {
        let mut owner = 0;
        // SAFETY: The name is zero-terminated; an unknown window only leaves `owner` at 0.
        unsafe {
            window = FindWindowExW(null_mut(), window, w!("CDSTrainerWnd"), null_mut());
            GetWindowThreadProcessId(window, &mut owner);
        }
        if window.is_null() {
            return None;
        }
        if owner == process::id() {
            return Some(window);
        }
    }
}

/// Ticks some vehicles.
fn tick(table: HWND) {
    let mut text = [0; 64];
    // SAFETY: The table belongs to this process, and the size matches the buffer.
    unsafe {
        let rows = SendMessageW(table, LVM_GETITEMCOUNT, 0, 0) as usize;
        for row in 0..rows {
            let mut item = LVITEMW {
                pszText: text.as_mut_ptr(),
                cchTextMax: text.len() as i32,
                ..Default::default()
            };
            SendMessageW(table, LVM_GETITEMTEXTW, row, (&raw mut item) as LPARAM);
            if TICKED.contains(&from_wide(&text).as_str()) {
                item.stateMask = LVIS_STATEIMAGEMASK;
                item.state = 2 << 12;
                SendMessageW(table, LVM_SETITEMSTATE, row, (&raw mut item) as LPARAM);
            }
        }
    }
}

/// Saves the content of a window as a picture.
fn save(window: HWND, file: &Path) -> Result<(), Box<dyn Error>> {
    const HEADERS: u32 = 54;
    /// Only the content, also if it is drawn by the graphics card
    const CONTENT: u32 = 3;
    let mut rect = RECT::default();
    let mut bits = null_mut();
    // SAFETY: All structures are complete, and the picture has four bytes per pixel.
    let (is_drawn, info, pixels) = unsafe {
        GetClientRect(window, &mut rect);
        let info = BITMAPINFO {
            bmiHeader: BITMAPINFOHEADER {
                biSize: size_of::<BITMAPINFOHEADER>() as u32,
                biWidth: rect.right,
                biHeight: -rect.bottom,
                biPlanes: 1,
                biBitCount: 32,
                biCompression: BI_RGB,
                ..Default::default()
            },
            ..Default::default()
        };
        let canvas = CreateCompatibleDC(null_mut());
        let bitmap = CreateDIBSection(canvas, &info, DIB_RGB_COLORS, &mut bits, null_mut(), 0);
        if bitmap.is_null() {
            return Err("there is no memory for the picture".into());
        }
        let old = SelectObject(canvas, bitmap);
        let is_drawn = PrintWindow(window, canvas, CONTENT) != 0;
        GdiFlush();
        let size = 4 * rect.right as usize * rect.bottom as usize;
        let pixels = slice::from_raw_parts(bits.cast::<u8>(), size).to_vec();
        SelectObject(canvas, old);
        DeleteObject(bitmap);
        DeleteDC(canvas);
        (is_drawn, info.bmiHeader, pixels)
    };
    if !is_drawn {
        return Err("the window cannot be drawn".into());
    }
    let mut data = b"BM".to_vec();
    for number in [HEADERS + pixels.len() as u32, 0, HEADERS, info.biSize] {
        data.extend(number.to_le_bytes());
    }
    data.extend(info.biWidth.to_le_bytes());
    data.extend(info.biHeight.to_le_bytes());
    data.extend(info.biPlanes.to_le_bytes());
    data.extend(info.biBitCount.to_le_bytes());
    data.resize(HEADERS as usize, 0);
    data.extend(pixels);
    fs::write(file, data)?;
    println!("{} x {}", rect.right, rect.bottom);
    Ok(())
}

fn main() -> Result<(), Box<dyn Error>> {
    let args: Vec<String> = env::args().skip(1).collect();
    let [folder, width, height, language] = &args[..] else {
        return Err("usage: demo <folder> <width> <height> <language>".into());
    };
    let folder = PathBuf::from(folder);
    // SAFETY: No other thread is running yet.
    unsafe { env::set_var("APPDATA", &folder) };
    let api = Box::leak(Box::new(prepare(&folder, language)?));
    let setup = Setup {
        take_snapshot,
        check_save: || match env::var_os("NO_SAVE") {
            Some(_) => Err("No save is loaded".into()),
            None => Ok(()),
        },
        is_shop_open: || Some(env::var_os("SHOP_CLOSED").is_none()),
        off_screen: true,
    };
    // SAFETY: The interface is never freed.
    if !unsafe { CDSTrainerCore::start(api, setup) } {
        return Err("the window did not open".into());
    }
    let mut rect = RECT {
        left: 0,
        top: 0,
        right: width.parse()?,
        bottom: height.parse()?,
    };
    let window = find_window().ok_or("the window is missing")?;
    // SAFETY: The names are zero-terminated and the windows belong to this process.
    unsafe {
        AdjustWindowRect(&mut rect, WS_OVERLAPPEDWINDOW, 0);
        let (width, height) = (rect.right - rect.left, rect.bottom - rect.top);
        let flags = SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE;
        SetWindowPos(window, null_mut(), 0, 0, width, height, flags);
        thread::sleep(Duration::from_millis(2500));
        let mut panel = null_mut();
        let mut table: HWND = null_mut();
        while table.is_null() {
            panel = FindWindowExW(window, panel, w!("CDSTrainerPanel"), null_mut());
            if panel.is_null() {
                return Err("the vehicle table is missing".into());
            }
            table = GetDlgItem(panel, VEHICLES);
        }
        tick(table);
        SendMessageW(window, WM_TIMER, READ_AGAIN, 0);
        thread::sleep(Duration::from_secs(1));
        let flags = RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW;
        RedrawWindow(window, null_mut(), null_mut(), flags);
        thread::sleep(Duration::from_secs(1)); // until the content is on the screen
        save(window, &folder.join("shot.bmp"))?;
    }
    CDSTrainerCore::CoreStop();
    Ok(())
}
