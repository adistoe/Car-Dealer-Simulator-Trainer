//! The window.

mod activity;
mod clock;
mod column_menu;
mod commands;
mod connection;
pub(crate) mod controls;
pub(crate) mod dialog;
mod drawing;
pub mod events;
mod fields;
pub(crate) mod format;
mod items;
mod language;
pub(crate) mod layout;
mod model_menu;
mod notifications;
mod panel;
mod places;
mod polling;
mod rows;
mod sale_options;
mod sections;
mod shop;
pub(crate) mod state;
mod status;
pub mod table;
mod table_info;
pub(crate) mod theme;
pub mod trading;
mod trophies;
pub mod tuning;
mod vehicle_menu;
pub(crate) mod window;

use std::cell::{Cell, RefCell};
use std::collections::{BTreeMap, BTreeSet, VecDeque};
use std::rc::Rc;
use std::time::Instant;

use windows_sys::Win32::Foundation::HINSTANCE;

use self::column_menu::ColumnMenu;
use crate::game::types::Snapshot;
use crate::game::{shop as game_shop, snapshot};
use crate::jobs::locks::PlayerLocks;
use crate::jobs::pending::PendingRepairs;
use crate::jobs::queue::SaleQueue;
use crate::jobs::{Job, Run};
use crate::settings::Settings;
use crate::ue;
use crate::win::{Combo, Window};
use activity::Activity;
use connection::Connection;
use controls::Controls;
use dialog::Dialog;
use events::Event;
use items::ItemTable;
use layout::Layout;
use model_menu::ModelMenu;
use places::PlaceLists;
use polling::PollState;
use state::State;
use table::VehicleTable;
use table_info::Space;
use theme::Theme;
use trading::Trading;
use vehicle_menu::MenuRow;

const NAME: &str = "Car Dealer Simulator";
const TITLE: &str = "Car Dealer Simulator Trainer";
const NOT_RESPONDING: &str =
    "The game is not responding right now (loading?). Try again in a moment.";

/// The timers of the window.
pub mod timer {
    pub const STEP: usize = 1;
    /// Reads the vehicles after a job
    pub const AFTER: usize = 2;
    pub const POLL: usize = 3;
    pub const APPS: usize = 4;
    /// Starts the next job
    pub const NEXT: usize = 5;
    /// Watches for clicks on the map of the game
    pub const MAP: usize = 6;
    pub const ALL: [usize; 6] = [STEP, AFTER, POLL, APPS, NEXT, MAP];
}

/// Where the window gets its vehicles from. The demo uses invented ones and stays off the screen.
#[derive(Clone, Copy)]
pub struct Setup {
    pub take_snapshot: fn() -> Snapshot,
    pub check_save: fn() -> ue::Result<()>,
    pub is_shop_open: fn() -> Option<bool>,
    pub off_screen: bool,
}

impl Default for Setup {
    fn default() -> Self {
        Self {
            take_snapshot: snapshot::take_snapshot,
            check_save: snapshot::check_save,
            is_shop_open: game_shop::read_open,
            off_screen: false,
        }
    }
}

/// The vehicle the player sits in or sat in last.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct CurrentVehicle {
    pub id: String,
    pub sitting: bool,
    /// The odometer mini game is open
    pub odometer: bool,
}

/// The window with everything it knows. It belongs to one thread.
pub struct Ui {
    pub instance: HINSTANCE,
    pub setup: Setup,
    pub settings: Settings,
    pub theme: Theme,
    pub main: Window,
    /// The sidebar
    pub side: Window,
    /// Scrolls if the window is too small
    pub content: Window,
    /// The status bar at the bottom
    pub bar: Window,
    pub controls: Controls,
    /// The button under the mouse
    pub hot: Cell<Option<Window>>,
    /// The title of a table under the mouse: the header and the column
    pub hot_title: Cell<Option<(Window, usize)>>,
    pub column_menu: ColumnMenu,
    pub model_menu: ModelMenu,
    pub dialog: Dialog,
    pub layout: Layout,
    /// The vehicles were not read yet
    pub is_new: Cell<bool>,
    /// When to check the apps again
    pub next_apps: Cell<Option<Instant>>,
    pub connection: Connection,
    pub poll: PollState,
    pub current: State<CurrentVehicle>,
    /// `None` without a save
    pub shop_open: Cell<Option<bool>>,

    pub table: VehicleTable,
    pub spaces: State<Vec<Space>>,
    pub places: PlaceLists,
    pub items: ItemTable,
    pub trading: Trading,
    pub activity: Activity,
    pub events: State<VecDeque<Event>>,

    pub run: State<Run>,
    /// Jobs that start one after another once the running one is finished
    pub lineup: State<VecDeque<Job>>,
    pub last_job: Cell<u32>,
    /// Jobs, the sale queue and the automatic functions of the list wait
    pub all_paused: Cell<bool>,
    /// Vehicles the running job still has to do. It holds them even while the game uses them.
    pub held: State<BTreeSet<String>>,
    /// The entries of the open right-click menu
    pub menu_rows: State<Vec<MenuRow>>,
    /// What the last job has done with each vehicle, shown in the table
    pub results: State<BTreeMap<String, String>>,
    /// When a job has changed the paint; the game shows it a little later
    pub painted: State<BTreeMap<String, Instant>>,
    /// Close the window as soon as the photo studio is done
    pub close_after: Cell<bool>,
    /// Where the middle mouse button was pressed, while it is down
    pub middle_down: Cell<Option<(i32, i32)>>,
    /// When to look again after a teleport of the player that has to load the area first
    pub trip_check: Cell<Option<Instant>>,
    /// Reload as soon as the jobs are done
    pub reload_after: Cell<bool>,

    pub queue: State<SaleQueue>,
    /// When the sale queue was checked or the last job was finished
    pub queue_checked: Cell<Option<Instant>>,
    pub pending: State<PendingRepairs>,
    pub locks: State<PlayerLocks>,
    /// The preferred model for the showroom, empty for any
    pub show_model: State<String>,
}

thread_local! {
    static UI: RefCell<Option<Rc<Ui>>> = const { RefCell::new(None) };
}

/// Uses the window of this thread, if it is open.
pub fn with_ui<R>(function: impl FnOnce(&Ui) -> R) -> Option<R> {
    let ui = UI.with_borrow(Clone::clone)?;
    Some(function(&ui))
}

impl Ui {
    /// Scales a size for the display.
    fn s(&self, size: i32) -> i32 {
        self.theme.scale(size)
    }

    /// The ID of the vehicle the player sits in or sat in last.
    pub fn current_id(&self) -> Option<String> {
        self.current
            .with(|current| (!current.id.is_empty()).then(|| current.id.clone()))
    }

    /// Fills a list again and keeps the choice. The first time it comes from the settings.
    fn refill<T: AsRef<str>>(&self, combo: Combo, entries: &[T], key: &str, default: usize) {
        let selected = combo
            .selected()
            .unwrap_or_else(|| self.settings.index(key, default, entries.len()));
        combo.fill(entries, selected);
    }
}
