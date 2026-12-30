//! Types shared by the game modules.

use crate::ue::{Error, Obj};

/// Which parts a repair installs.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum PartsMode {
    #[default]
    Keep,
    Stock,
    Sport,
    Race,
}

impl PartsMode {
    pub const ALL: [Self; 4] = [Self::Keep, Self::Stock, Self::Sport, Self::Race];

    /// Whether the parts belong to the tuning DLC.
    pub fn needs_dlc(self) -> bool {
        matches!(self, Self::Sport | Self::Race)
    }
}

/// What to restore on a vehicle.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Options {
    pub wash: bool,
    pub body: bool,
    pub repair: bool,
    pub plates: bool,
    pub fuel: bool,
    /// The new mileage in kilometers
    pub mileage: Option<u32>,
    pub parts: PartsMode,
}

impl Options {
    pub const NOTHING: Self = Self {
        wash: false,
        body: false,
        repair: false,
        plates: false,
        fuel: false,
        mileage: None,
        parts: PartsMode::Keep,
    };
}

impl Default for Options {
    fn default() -> Self {
        Self {
            wash: true,
            body: true,
            repair: true,
            plates: true,
            fuel: true,
            mileage: None,
            parts: PartsMode::Keep,
        }
    }
}

/// Reason why a vehicle must not be touched.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, PartialOrd, Ord)]
pub enum Lock {
    Free,
    #[default]
    Unknown,
    ForSale,
    NotOwned,
    Customer,
    InUse,
    NotOnMap,
    Automated,
    /// Set by the window: only actions for this one vehicle change it
    ByUser,
    /// Set by the window: nothing changes it
    Hard,
    /// Set by the window
    Waiting,
}

impl Lock {
    /// The English text for the window and the log.
    pub fn text(self) -> &'static str {
        match self {
            Self::Free => "ready",
            Self::Unknown => "locked: status not readable",
            Self::ForSale => "FOR SALE - locked",
            Self::NotOwned => "not owned by you",
            Self::Customer => "customer vehicle - locked",
            Self::InUse => "in use (lift, workshop ...)",
            Self::NotOnMap => "not on the map",
            Self::Automated => "automation active - locked",
            Self::ByUser => "locked by you (right-click to unlock)",
            Self::Hard => "hard-locked by you (right-click to unlock)",
            Self::Waiting => "in the sale queue",
        }
    }
}

/// What the player has open in the game. Some automatic functions wait meanwhile.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum OpenMenu {
    Tablet,
    Computer,
    Negotiation,
    Other,
}

impl OpenMenu {
    /// The English text for the state of a waiting function.
    pub fn text(self) -> &'static str {
        match self {
            Self::Tablet => "paused by the tablet",
            Self::Computer => "paused by the PC",
            Self::Negotiation => "paused by a negotiation",
            Self::Other => "paused by a menu",
        }
    }
}

/// A parking area or another place where a vehicle can stand.
///
/// Values below 100 are those of the game's `E_AutomationZoneType`: 0 photos, 1 paint, 2 wash,
/// 3 body, 4 lift, 5 air, 6 fuel, then the named ones.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct Place(pub i32);

impl Place {
    /// As a destination: next to the player
    pub const POSITION: Self = Self(0);
    pub const LIFT: Self = Self(4);
    pub const WAREHOUSE: Self = Self(7);
    pub const SIDE: Self = Self(8);
    pub const FRONT: Self = Self(9);
    pub const TUNING_AREA: Self = Self(10);
    pub const GARAGE: Self = Self(11);
    pub const LOADING: Self = Self(12);
    pub const TRANSPORTER: Self = Self(100);
    pub const TOW_TRUCK: Self = Self(101);
    pub const TUNING: Self = Self(102);
    pub const SHOWROOM: Self = Self(103);
    pub const OTHER: Self = Self(104);
    pub const OFFICE: Self = Self(105);
    pub const WHOLESALER: Self = Self(106);
    /// Where customers pick up their tuned vehicles
    pub const HAND_BACK: Self = Self(107);

    /// Whether it is one of the areas with parking spaces.
    pub fn is_parking_area(self) -> bool {
        (Self::WAREHOUSE..=Self::TUNING_AREA).contains(&self) || self == Self::HAND_BACK
    }

    /// Whether it is one of the two places of the Tow Transporter.
    pub fn is_truck_zone(self) -> bool {
        self == Self::OFFICE || self == Self::WHOLESALER
    }
}

/// A vehicle in the list.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Car {
    pub id: String,
    pub name: String,
    /// Body type
    pub kind: &'static str,
    /// English name for `lang::t`
    pub color: &'static str,
    /// State on the license plate
    pub state: String,
    pub lock: Lock,
    /// The lock for actions that are meant for just this vehicle: `ByUser` does not count
    pub base_lock: Lock,
    pub garage: bool,
    /// Tow truck or tow transporter
    pub service: bool,
    pub plate: bool,
    /// New from an authorised dealership
    pub fresh: bool,
    pub year: i32,
    /// Slots with race parts, with sport parts and all that can have them
    pub race: usize,
    pub sport: usize,
    pub slots: usize,
    pub place: Option<Place>,
    /// Number of the parking space, if it has one
    pub spot: String,
    /// Unopened safes in the trunk
    pub safes: usize,
    /// Pictures on the office computer, `None` if not known yet
    pub photos: Option<usize>,
    pub ad: Ad,
    pub rating: f64,
    pub condition: f64,
    pub paint: f64,
    pub body: f64,
    pub parts: f64,
    pub km: f64,
    pub value: f64,
    /// Fuel level from 0 to 1
    pub fuel: f64,
    /// Distance to the player in meters
    pub distance: Option<f64>,
}

impl Car {
    /// Whether it has an ad, even if the player has locked it.
    pub fn is_for_sale(&self) -> bool {
        self.lock == Lock::ForSale || self.ad.price > 0.0
    }
}

/// The sales ad of a vehicle.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Ad {
    pub price: f64,
    pub fixed: bool,
    pub leasing: bool,
    pub online: bool,
    pub warranty: bool,
}

/// How full a parking area is.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Area {
    pub place: Place,
    pub total: usize,
    pub free: usize,
    /// Not loaded right now, but the mod can load it
    pub remote: bool,
}

impl Area {
    pub fn new(place: Place, total: usize, free: usize) -> Self {
        Self {
            place,
            total,
            free,
            remote: false,
        }
    }
}

/// All own vehicles and parking areas at one time.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Snapshot {
    pub error: Option<Error>,
    pub cars: Vec<Car>,
    pub areas: Vec<Area>,
    pub dlc: bool,
}

/// The central objects of the loaded save.
#[derive(Clone, Copy, Debug)]
pub struct World {
    pub game_mode: Obj,
    pub strings: Obj,
    pub garage: Option<Obj>,
    pub dlcs: Option<Obj>,
    pub texts: Option<Obj>,
    pub gameplay: Option<Obj>,
    pub system: Option<Obj>,
}

/// The data of a vehicle in the game.
#[derive(Clone, Copy, Debug)]
pub struct Info {
    pub obj: Obj,
    /// In the underground garage, so there is no vehicle on the map
    pub garage: bool,
}

/// What an action has done, if it did not fail.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Outcome {
    Unchanged,
    Done,
    /// Nothing was done, because the vehicle must not be touched
    Locked(Lock),
}
