//! Puts vehicles up for sale and takes them off again.
//!
//! Does the same as "Post your advertisement" on the computer, with the same conditions: photos,
//! properly parked on a sales space, not needed for a quest. New vehicles from the authorized
//! dealer have a fixed price and no warranty option.

use std::collections::{BTreeSet, HashMap};

use super::negotiation::is_negotiating;
use super::parking::{find_slots, ground_below, is_slot_clear};
use super::tracker::{self, Manager};
use super::types::{Lock, Outcome, Place, World};
use super::vehicles::{
    find_infos, find_target, is_service_vehicle, preset_bool, texts, vehicle_value,
};
use crate::log;
use crate::ue::{Call, Error, FArray, FName, FString, MapView, Obj, Plain, Result, object_at};

pub(super) const NOT_READABLE: &str = "The sales data is not readable";
pub(super) const NOT_FOR_SALE: &str = "This vehicle is not for sale";
const AREA_NOT_LOADED: &str = "The sales space is not loaded right now. Go closer to it";

/// The reputation levels at which the game offers these options
const ONLINE_LEVEL: i32 = 10;
const LEASING_LEVEL: i32 = 12;

/// How the price of an ad is found. The colors are those of the bar in the ad.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum PriceRange {
    Blue,
    #[default]
    Green,
    Yellow,
    Red,
    /// The price that the player has entered
    Own,
    /// The price of the old ad
    Keep,
}

impl PriceRange {
    pub const ALL: [Self; 6] = [
        Self::Blue,
        Self::Green,
        Self::Yellow,
        Self::Red,
        Self::Own,
        Self::Keep,
    ];

    /// The least interest at which the bar has this color. At 0 nobody is interested.
    fn least_interest(self) -> Option<f64> {
        match self {
            Self::Blue => Some(0.6),
            Self::Green => Some(0.4),
            Self::Yellow => Some(0.25),
            Self::Red => Some(0.01),
            Self::Own | Self::Keep => None,
        }
    }
}

/// How to sell a vehicle.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct SaleOptions {
    pub range: PriceRange,
    /// The price for `PriceRange::Own`
    pub own: f64,
    pub fixed: bool,
    pub leasing: bool,
    pub online: bool,
    pub warranty: bool,
}

/// Why a vehicle cannot be put up for sale or taken off.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum SaleError {
    /// It has to be parked on a sales space first
    NeedsParking,
    /// It has no photos, or not of all sides
    NeedsPhotos,
    /// The sales space has to be loaded first
    NeedsArea,
    Other(Error),
}

impl SaleError {
    pub fn text(&self) -> &str {
        match self {
            Self::NeedsParking => "It is not on a sales space (front parking or showroom)",
            Self::NeedsPhotos => "Its photos are incomplete",
            Self::NeedsArea => AREA_NOT_LOADED,
            Self::Other(error) => error.as_str(),
        }
    }
}

impl<E: Into<Error>> From<E> for SaleError {
    fn from(error: E) -> Self {
        Self::Other(error.into())
    }
}

pub type SaleResult<T> = std::result::Result<T, SaleError>;

/// What `put_up_for_sale` has done.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Posted {
    Locked(Lock),
    /// With the price of the ad
    Done(f64),
}

/// All spaces where a vehicle can be sold, with their IDs. `None` if they cannot be read.
pub fn sales_slots(world: &World) -> Option<Vec<(String, Obj)>> {
    let customers = world.game_mode.get_obj("CustomerSystem")?;
    let slots = MapView::new(customers.prop("ParkingSlots")?, *customers)?;
    if slots.key.size() != size_of::<FString>() || slots.value.size() != size_of::<Obj>() {
        return None;
    }
    let slots = slots.items.into_iter().filter_map(|(id, slot)| {
        let slot = slot.read::<Option<Obj>>(0).filter(|slot| slot.is_alive())?;
        Some((id.read::<FString>(0).text(), slot))
    });
    Some(slots.collect())
}

/// The space a vehicle is properly parked on, if it can be sold there.
fn sales_space(world: &World, vehicle: Obj) -> Option<Obj> {
    sales_slots(world)?
        .into_iter()
        .map(|(_, slot)| slot)
        .find(|slot| {
            slot.get::<Obj>("ParkingSlotVehicle") == Some(vehicle)
                && slot.get("ProperlyParked") == Some(true)
        })
}

/// The space an ad belongs to, `None` if that part of the map is not loaded.
fn ad_space(world: &World, id: &str) -> Option<Obj> {
    sales_slots(world)?
        .into_iter()
        .find(|(slot, _)| slot == id)
        .map(|(_, slot)| slot)
}

/// An object and one of its functions that listens to an event.
#[derive(Clone, Copy)]
#[repr(C)]
struct Listener {
    index: i32,
    serial: i32,
    function: FName,
}

// SAFETY: Only numbers.
unsafe impl Plain for Listener {}

/// Triggers an event of the game (a multicast delegate) with an ad as its parameter, so that
/// customers and online negotiations hear about the change.
fn announce(object: Obj, event: &str, ad: Obj) -> Result<()> {
    let listeners: FArray = object.get(event).ok_or(NOT_READABLE)?;
    if listeners.num > 10_000 {
        return Err(NOT_READABLE.into());
    }
    // The list can change during the calls.
    let listeners: Vec<Listener> = listeners.values().collect();
    for listener in listeners {
        let Some(who) = object_at(listener.index, listener.serial) else {
            continue;
        };
        let function = who
            .class()
            .and_then(|class| class.find_func_by_name(listener.function));
        if let Some(function) = function {
            // Some do not have this parameter.
            let _ = Call::with_function(who, function)
                .arg("VehicleOffer", ad)
                .run();
        }
    }
    Ok(())
}

/// The photo folder of the save that is being played, like in the game's ad form.
fn photo_path(world: &World, file: &str) -> Result<String> {
    let path: FString = Call::new(world.game_mode, "ChangePhotoPathToCurrentSaveFile")
        .text("OldPath", file)
        .run()?
        .out("NewPath")?;
    let folder: FString = Call::new(world.system, "GetProjectSavedDirectory")
        .run()?
        .out("ReturnValue")?;
    Ok(join_saved(&folder.text(), &path.text()))
}

/// Replaces everything up to the folder "Saved".
fn join_saved(folder: &str, path: &str) -> String {
    match path.to_ascii_lowercase().find("saved") {
        Some(start) => format!("{folder}{}", &path[start + "saved".len()..]),
        None => path.to_owned(),
    }
}

/// The photos of a vehicle. The first one becomes the main picture.
#[derive(Default)]
struct Photos {
    paths: Vec<String>,
    pictures: Vec<Option<Obj>>,
    /// Different sides of the vehicle that are shown
    views: BTreeSet<u64>,
    is_from_studio: bool,
}

impl Photos {
    fn read(world: &World, economy: Obj, id: &str) -> Result<Self> {
        let mut photos = Self::default();
        let all: FArray = economy.get("PhotoInfos").ok_or(NOT_READABLE)?;
        for photo in all
            .values::<Option<Obj>>()
            .flatten()
            .filter(|photo| photo.is_alive())
        {
            let data = || {
                let car: FString = photo.get("CarIndex")?;
                let file: FString = photo.get("FilePath")?;
                let picture: Option<Obj> = photo.get("Texture")?;
                let views: FArray = photo.get("CapturedTags")?;
                (car.text() == id).then_some((file, picture, views))
            };
            let Some((file, picture, views)) = data() else {
                continue;
            };
            let path = photo_path(world, &file.text())
                .ok()
                .filter(|path| !path.is_empty());
            photos.paths.push(path.ok_or(NOT_READABLE)?);
            photos.pictures.push(picture);
            photos.views.extend(views.values::<u64>());
            photos.is_from_studio |= photo.get("MadeByPhotoStudio").unwrap_or(false);
        }
        Ok(photos)
    }

    /// Whether they show every side that the game counts. Pictures from the studio always do.
    fn are_complete(&self, info: Obj) -> bool {
        let sides = info.get::<i32>("CapturedPointsMax").unwrap_or(0);
        !self.paths.is_empty() && (self.is_from_studio || self.views.len() as i32 >= sides)
    }
}

/// Whether a vehicle has to be photographed before it can be put up for sale.
pub(super) fn needs_photos(world: &World, info: Obj, id: &str) -> Result<bool> {
    let economy = tracker::manager(Manager::Economy).ok_or(NOT_READABLE)?;
    Ok(!Photos::read(world, economy, id)?.are_complete(info))
}

/// The old ad when it is changed.
struct OldAd {
    obj: Obj,
    price: f64,
    paths: FArray,
    pictures: FArray,
}

/// The values the price range depends on. They are put back if something goes wrong.
struct PriceFactors {
    info: Obj,
    views: i32,
    is_from_studio: bool,
    has_warranty: bool,
}

impl PriceFactors {
    const VIEWS: &str = "CapturedPointsInOffer";
    const STUDIO: &str = "PhotoMadeByPhotoStudio";
    const WARRANTY: &str = "IsOnWarranty";

    fn read(info: Obj) -> Option<Self> {
        Some(Self {
            info,
            views: info.get(Self::VIEWS)?,
            is_from_studio: info.get(Self::STUDIO)?,
            has_warranty: info.get(Self::WARRANTY)?,
        })
    }

    fn write(&self) {
        self.info.set(Self::VIEWS, self.views);
        self.info.set(Self::STUDIO, self.is_from_studio);
        self.info.set(Self::WARRANTY, self.has_warranty);
    }
}

/// The highest price in whole numbers up to `most` at which `interest` still reaches the goal.
fn highest_price(
    most: i64,
    goal: f64,
    mut interest: impl FnMut(f64) -> Result<f64>,
) -> Result<f64> {
    let (mut low, mut high) = (1, most + 1);
    if interest(1.0)? < goal {
        return Err("This price range cannot be reached".into());
    }
    while high - low > 1 {
        let middle = (low + high) / 2;
        if interest(middle as f64)? >= goal {
            low = middle;
        } else {
            high = middle;
        }
    }
    Ok(low as f64)
}

/// What the game offers for this vehicle and reputation level.
struct Terms {
    /// New from the authorized dealer
    special: bool,
    fixed: bool,
    leasing: bool,
    online: bool,
    warranty: bool,
    level: i32,
}

impl Terms {
    fn read(info: Obj, economy: Obj, dealership: Obj, options: &SaleOptions) -> Result<Self> {
        let special: bool = Call::new(dealership, "Is Vehicle Special")
            .arg("NewParam1", info)
            .arg("CheckOnlyVisuals", false)
            .run()?
            .out("NewParam")?;
        let level = Call::new(economy, "GetReputationLevel")
            .run()?
            .out("ReputationLevel")?;
        let is_from_dealer = info.get("IsSpecialVehicle").unwrap_or(false);
        let has_warranty_level = || {
            Call::new(tracker::manager(Manager::Warranty), "HasEnoughLevel")
                .run()
                .and_then(|mut r| r.out("Unlock"))
                .unwrap_or(false)
        };
        Ok(Self {
            special,
            fixed: special || options.fixed,
            leasing: options.leasing && level >= LEASING_LEVEL,
            online: options.online && level >= ONLINE_LEVEL,
            warranty: options.warranty && !is_from_dealer && has_warranty_level(),
            level,
        })
    }

    fn price(
        &self,
        info: Obj,
        value: f64,
        options: &SaleOptions,
        old: Option<&OldAd>,
    ) -> Result<f64> {
        if self.special {
            // The price the game sets for new vehicles
            return Ok(old.map_or((1.4 * value).round(), |old| old.price));
        }
        let Some(least) = options.range.least_interest() else {
            if options.range == PriceRange::Keep {
                return old
                    .map(|old| old.price)
                    .ok_or_else(|| "A new ad needs a price".into());
            }
            let price = options.own.floor();
            let is_valid = (1.0..=999_999_999.0).contains(&price);
            return if is_valid {
                Ok(price)
            } else {
                Err("Enter a price first".into())
            };
        };
        highest_price((value * 3.0) as i64, least + 1e-6, |price| {
            if self.fixed {
                return Ok(((1.3 - price / value) / 0.5).clamp(0.0, 1.0));
            }
            Call::new(info, "OfferCompetitiveness")
                .arg("OfferPrice", price)
                .run()?
                .out("FinalValue")
        })
    }
}

fn is_at_car_meet(space: &str) -> bool {
    space.starts_with("AutomotiveMeet")
}

/// Checks whether an ad can be changed right now. Returns its space.
pub(super) fn check_ad(world: &World, ad: Obj, vehicle: Option<Obj>) -> SaleResult<Obj> {
    let space = ad
        .get::<FString>("ParkingSlotID")
        .ok_or(NOT_READABLE)?
        .text();
    if is_at_car_meet(&space) {
        return Err("This vehicle is offered at a car meet".into());
    }
    if is_negotiating(world) {
        return Err("A customer is negotiating right now".into());
    }
    ad_space(world, &space)
        .filter(|_| vehicle.is_some_and(Obj::is_alive))
        .ok_or(SaleError::NeedsArea)
}

/// Fails for vehicles that the game keeps for a quest.
pub(super) fn check_no_quest(economy: Obj, id: &str) -> Result<()> {
    const EXCLUDED: &str = "CarsExcludedFromSelling";
    economy.get::<FArray>(EXCLUDED).ok_or(NOT_READABLE)?;
    if texts(economy, EXCLUDED)
        .iter()
        .any(|excluded| excluded == id)
    {
        return Err("This vehicle is needed for a quest".into());
    }
    Ok(())
}

fn log_error(error: &SaleError) {
    if let SaleError::Other(error) = error {
        log!("  sale: {error}");
    }
}

/// Puts a vehicle up for sale, or changes its ad with `edit`.
pub fn put_up_for_sale(id: &str, options: &SaleOptions, edit: bool) -> SaleResult<Posted> {
    let (world, info, lock) = find_target(id)?;
    if edit && lock == Lock::Free {
        return Err(NOT_FOR_SALE.into());
    }
    if lock != if edit { Lock::ForSale } else { Lock::Free } {
        return Ok(Posted::Locked(lock));
    }
    post(&world, id, info.obj, info.vehicle(), options, edit)
        .inspect_err(log_error)
        .map(Posted::Done)
}

fn read_old_ad(info: Obj) -> Option<OldAd> {
    let obj = info.get_obj("VehicleOffer")?;
    Some(OldAd {
        obj,
        price: obj.get("OfferPrice")?,
        paths: obj.get("PlayerPhotoPaths")?,
        pictures: obj.get("Photos")?,
    })
}

fn post(
    world: &World,
    id: &str,
    info: Obj,
    vehicle: Option<Obj>,
    options: &SaleOptions,
    edit: bool,
) -> SaleResult<f64> {
    tracker::ensure();
    if is_service_vehicle(id, vehicle) {
        return Err("The tow vehicles cannot be sold here".into());
    }
    if vehicle.is_some() && vehicle == world.player() {
        return Err("You are sitting in this vehicle".into());
    }
    let economy = tracker::manager(Manager::Economy).ok_or(NOT_READABLE)?;
    let dealership = tracker::manager(Manager::Dealership).ok_or(NOT_READABLE)?;
    let can_offer: bool = info.get("CanCreateOffer").ok_or(NOT_READABLE)?;
    if world.system.is_none() {
        return Err(NOT_READABLE.into());
    }
    if !can_offer || !preset_bool(info, "CanBeSold") {
        return Err("The game does not allow selling this vehicle".into());
    }
    check_no_quest(economy, id)?;
    let (old, space) = if edit {
        let old = read_old_ad(info).ok_or(NOT_READABLE)?;
        let space = check_ad(world, old.obj, vehicle)?;
        (Some(old), space)
    } else {
        let space = vehicle.and_then(|vehicle| sales_space(world, vehicle));
        (None, space.ok_or(SaleError::NeedsParking)?)
    };
    // An existing ad keeps its photos.
    let photos = if edit {
        Photos::default()
    } else {
        Photos::read(world, economy, id)?
    };
    if !edit && !photos.are_complete(info) {
        return Err(SaleError::NeedsPhotos);
    }
    let terms = Terms::read(info, economy, dealership, options)?;
    // The price range depends on the photos in the ad and on the warranty, so the game has to know
    // them first.
    let before = PriceFactors::read(info).ok_or(NOT_READABLE)?;
    PriceFactors {
        info,
        views: if edit {
            before.views
        } else {
            photos.views.len() as i32
        },
        is_from_studio: if edit {
            before.is_from_studio
        } else {
            photos.is_from_studio
        },
        has_warranty: terms.warranty,
    }
    .write();
    let draft = Draft {
        world,
        info,
        space,
        old,
        photos,
        terms,
    };
    draft
        .post(options)
        .inspect_err(|_| before.write())
        .map_err(SaleError::Other)
}

/// An ad with everything it needs.
struct Draft<'a> {
    world: &'a World,
    info: Obj,
    space: Obj,
    old: Option<OldAd>,
    photos: Photos,
    terms: Terms,
}

impl Draft<'_> {
    fn post(&self, options: &SaleOptions) -> Result<f64> {
        let Self {
            world,
            info,
            terms,
            photos,
            ..
        } = self;
        let info = *info;
        let value = vehicle_value(info);
        if value < 1.0 {
            return Err("The game reports no value for this vehicle".into());
        }
        let price = terms.price(info, value, options, self.old.as_ref())?;
        let create = Call::new(world.game_mode, "CreatePlayerVehicleOffer")
            .arg("VehicleInfoObject", info)
            .arg("Price", price)
            .arg("ParkingSlot", self.space)
            .arg("Negotiable", !terms.fixed)
            .arg("AllowLeasing", terms.leasing)
            .arg("CanSellOnline", terms.online)
            .arg("IsOnWarranty", terms.warranty);
        let create = match &self.old {
            Some(old) => create
                .arg("PlayerPhotos", old.paths)
                .arg("Textures", old.pictures),
            None => create
                .texts("PlayerPhotos", &photos.paths)
                .array("Textures", &photos.pictures),
        };
        let create = create.prepare()?;
        if let Some(old) = &self.old {
            // Ends talks about the old ad.
            announce(world.game_mode, "OnPlayerOfferEdited", old.obj)?;
        }
        create.run();
        let ad = info.get_obj("VehicleOffer");
        if ad.is_none() || ad == self.old.as_ref().map(|old| old.obj) {
            return Err("The game did not create the ad".into());
        }
        if terms.special {
            info.set("IsSetAsNewVehicle", true);
        }
        log!(
            "  {}: {price:.0} (value {value:.0}), {} photos with {} views, new {} fixed {} \
             leasing {} online {} warranty {}, level {}",
            if self.old.is_some() {
                "ad changed"
            } else {
                "for sale"
            },
            self.old
                .as_ref()
                .map_or(photos.paths.len(), |old| old.paths.len()),
            photos.views.len(),
            terms.special,
            terms.fixed,
            terms.leasing,
            terms.online,
            terms.warranty,
            terms.level
        );
        Ok(price)
    }
}

/// Takes a vehicle off sale with the function the game itself uses when a dealer license expires.
/// It informs the customers, moves a vehicle from the showroom to a free outside space and removes
/// the sign.
pub fn take_off_sale(id: &str) -> SaleResult<Outcome> {
    let (world, info, lock) = find_target(id)?;
    match lock {
        Lock::Free => Err(NOT_FOR_SALE.into()),
        Lock::ForSale => remove_ad(&world, info.obj).inspect_err(log_error),
        _ => Ok(Outcome::Locked(lock)),
    }
}

fn remove_ad(world: &World, info: Obj) -> SaleResult<Outcome> {
    tracker::ensure();
    let dealership = tracker::manager(Manager::Dealership).ok_or(NOT_READABLE)?;
    let is_owned: bool = info.get("PlayerOwned").ok_or(NOT_READABLE)?;
    let ad = info.get_obj("VehicleOffer").ok_or(NOT_READABLE)?;
    if !is_owned {
        return Ok(Outcome::Locked(Lock::NotOwned));
    }
    let space = check_ad(world, ad, info.get("Vehicle"))?;
    let has_room = || {
        find_slots(world, None)
            .iter()
            .any(|slot| slot.place == Place::FRONT && !slot.taken && is_slot_clear(slot.obj))
    };
    if space.is_a("BP_ParkingSlot_Indoor_C") && !has_room() {
        return Err("A vehicle from the showroom needs a free space on the front parking".into());
    }
    Call::new(dealership, "ExpireLicensedOffer")
        .arg("VehicleOffer", ad)
        .run()?;
    if info.get::<Option<Obj>>("VehicleOffer") != Some(None) {
        return Err("The game did not remove the ad".into());
    }
    info.set("IsOnWarranty", false);
    log!("  taken off sale");
    Ok(Outcome::Done)
}

/// A vehicle that waits to be put up for sale.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Waiting {
    pub id: String,
    /// May be chosen now
    pub ready: bool,
}

/// What is possible for the waiting vehicles.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct QueueReport {
    /// The front parking is loaded
    pub loaded: bool,
    /// The first vehicle that can be put up for sale now: it stands on a sales space or fits on a
    /// free one
    pub next: Option<String>,
    /// Already for sale
    pub posted: Vec<String>,
}

/// Looks for the next vehicle to put up for sale. Changes nothing.
pub fn next_for_sale(world: &World, waiting: &[Waiting]) -> Option<QueueReport> {
    tracker::ensure();
    let known: HashMap<String, _> = find_infos(world)?
        .into_iter()
        .map(|info| (info.id(), info))
        .collect();
    let mut report = QueueReport::default();
    let (mut light, mut heavy) = (false, false);
    for slot in find_slots(world, None)
        .iter()
        .filter(|slot| slot.place == Place::FRONT)
    {
        if (slot.taken && report.loaded)
            || ground_below(world, slot.position, 100.0, 250.0).is_none()
        {
            continue;
        }
        report.loaded = true;
        if !slot.taken && is_slot_clear(slot.obj) {
            light = true;
            heavy |= slot.heavy;
        }
    }
    let pawn = world.player();
    for Waiting { id, ready } in waiting {
        let Some(info) = known.get(id) else {
            continue;
        };
        let lock = info.lock();
        if lock == Lock::ForSale {
            report.posted.push(id.clone());
        }
        let vehicle = info.vehicle();
        let is_sitting = vehicle.is_some() && vehicle == pawn;
        if !ready || lock != Lock::Free || report.next.is_some() || is_sitting {
            continue;
        }
        let is_parked = vehicle.is_some_and(|vehicle| sales_space(world, vehicle).is_some());
        let has_space = if preset_bool(info.obj, "IsHeavyWeightVehicle") {
            heavy
        } else {
            light
        };
        if is_parked || (has_space && !(info.garage && world.is_vehicle_limit_reached())) {
            report.next = Some(id.clone());
        }
    }
    Some(report)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn price_is_the_highest_that_reaches_the_goal() {
        let interest = |price: f64| Ok(1.0 - price / 1000.0);
        assert_eq!(highest_price(3000, 0.4, interest), Ok(600.0));
        assert_eq!(highest_price(500, 0.4, interest), Ok(500.0));
        assert!(highest_price(3000, 1.0, interest).is_err());
    }

    #[test]
    fn photo_folder_is_replaced() {
        assert_eq!(
            join_saved("D:/Game/Saved/", "x/Saved/Photos/1.png"),
            "D:/Game/Saved//Photos/1.png"
        );
        assert_eq!(join_saved("D:/", "1.png"), "1.png");
    }
}
