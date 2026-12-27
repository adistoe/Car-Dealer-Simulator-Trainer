//! Contracts and fleet offers.
//!
//! Game time is a `DateTime` (100 ns). The game renews dealer and B2B contracts only at the exact
//! minute of their end date, so new end dates are always counted from the current game time. Its
//! apps also fetch a new contract as soon as more than the usual time is left; therefore the usual
//! time is the limit here.

use super::extras::economy;
use super::rows::Rows;
use super::tracker::{self, Manager};
use super::types::World;
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, FArray, Obj, Plain, Result, Var, Weak};

pub const MINUTE: i64 = 600_000_000;
pub const HOUR: i64 = 60 * MINUTE;
pub const DAY: i64 = 24 * HOUR;

/// The pawn shop opens at this hour
const PAWN_SHOP_OPENS: i64 = 7 * HOUR;

pub(super) const NOT_READABLE: &str = "This offer cannot be read right now";
const NOT_CHANGED: &str = "The game did not take over the change";
pub(super) const STILL_PENDING: &str = "A delivery or reward is still pending. Finish it first";
pub(super) const NOT_UNLOCKED: &str = "Not unlocked in the game yet";

/// The `OrderStatus` of a contract
pub(super) const NOT_COLLECTED: u8 = 1;
pub(super) const COMPLETED: u8 = 3;

/// The offers with a time limit.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Deal {
    Wholesale,
    B2b,
    Fleet,
    Junk,
    Pawn,
}

impl Deal {
    pub const ALL: [Self; 5] = [
        Self::Wholesale,
        Self::B2b,
        Self::Fleet,
        Self::Junk,
        Self::Pawn,
    ];
    pub const COUNT: usize = Self::ALL.len();

    /// Whether it is a contract that asks for own vehicles.
    pub fn is_contract(self) -> bool {
        matches!(self, Self::Wholesale | Self::B2b)
    }

    /// The usual time for an offer.
    fn usual_time(self) -> i64 {
        if self == Self::B2b { 14 * DAY } else { 7 * DAY }
    }

    /// The object in the game that manages the offer.
    pub fn object(self) -> Option<Obj> {
        tracker::manager(match self {
            Self::Wholesale | Self::B2b => Manager::Wholesaler,
            Self::Fleet => Manager::Fleet,
            Self::Junk => Manager::Junkyard,
            Self::Pawn => Manager::PawnShop,
        })
    }

    /// The field with the offer.
    fn field(self) -> &'static str {
        match self {
            Self::Wholesale => "Current Order Wholesale",
            Self::B2b => "CurrentB2BContract",
            Self::Fleet => "CurrentAutofleetOffer",
            Self::Junk => "CurrentVehicleOffer",
            Self::Pawn => "CurrentRequests",
        }
    }

    fn member<T: Plain>(self, object: Obj, name: &str) -> Option<Var<T>> {
        object.prop(self.field())?.member(*object, name)
    }

    /// The state of a dealer or B2B contract.
    pub(super) fn status(self, object: Obj) -> Option<u8> {
        self.member(object, "OrderStatus").map(Var::get)
    }

    /// An array of structures in the offer.
    pub(super) fn rows(self, object: Obj, name: &str) -> Option<Rows> {
        let offer = object.prop(self.field())?;
        Rows::new(
            offer.structure()?.find_prop_prefix(name)?,
            offer.at(*object),
        )
    }

    /// When the offer ends. The pawn shop counts in whole days.
    fn end(self, object: Obj) -> Option<i64> {
        match self {
            Self::Wholesale | Self::B2b | Self::Fleet => {
                self.member(object, "EndDate").map(Var::get)
            }
            Self::Junk => Some(object.get::<i64>("LastOfferCreateTime")? + self.usual_time()),
            Self::Pawn => {
                let last: i32 = object.get("LastRequestRefreshDay")?;
                let interval: i32 = object.get("RefreshRequestIntervalDays")?;
                Some(i64::from(last + interval) * DAY + PAWN_SHOP_OPENS)
            }
        }
    }

    /// Moves the end of the offer. Returns `None` if that is not possible.
    fn set_end(self, object: Obj, end: i64, now: i64) -> Option<()> {
        match self {
            Self::Wholesale | Self::B2b | Self::Fleet => {
                self.member(object, "EndDate")?.set(end);
                Some(())
            }
            Self::Junk => object
                .set("LastOfferCreateTime", end - self.usual_time())
                .then_some(()),
            Self::Pawn => {
                let last: i32 = object.get("LastRequestRefreshDay")?;
                let interval: i32 = object.get("RefreshRequestIntervalDays")?;
                let next = (end / DAY) as i32 - interval;
                let days = i64::from(next - last);
                if days == 0 || next < 1 {
                    return (days == 0).then_some(());
                }
                // Accepted requests have an end date of their own.
                for row in Rows::of(object, self.field())
                    .into_iter()
                    .flat_map(Rows::iter)
                {
                    if row.get::<u8>("RequestStatus") == Some(1)
                        && let Some(end) = row.var::<i64>("EndDate")
                    {
                        end.set((end.get() + days * DAY).max(now + HOUR));
                    }
                }
                object.set("LastRequestRefreshDay", next).then_some(())
            }
        }
    }
}

/// The state of an offer.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct TimedOffer {
    pub found: bool,
    pub unlocked: bool,
    /// Can still be accepted or delivered
    pub open: bool,
    /// Something of it is still pending
    pub busy: bool,
    /// The time that is left
    pub left: i64,
}

/// All offers in the order of `Deal::ALL`.
pub type Offers = [TimedOffer; Deal::COUNT];

struct Watch {
    economy: Weak,
    now: i64,
    ends: [Option<i64>; Deal::COUNT],
}

static WATCH: Shared<Option<Watch>> = Shared::new(None);

/// The time in the game, the same as its `GetGameTime_Normalized`.
pub fn game_now(economy: Obj) -> Option<i64> {
    let time: i64 = economy.get("GameDateTime")?;
    let day: i32 = economy.get("DayCounter")?;
    let is_loaded = economy.get("Loaded") == Some(true);
    (is_loaded && time >= 0).then(|| i64::from(day) * DAY + time % DAY)
}

fn ask(object: Obj, function: &str, output: &str) -> bool {
    Call::new(object, function)
        .run()
        .and_then(|mut r| r.out(output))
        .unwrap_or(false)
}

pub fn read_deal(deal: Deal, economy: Option<Obj>, now: i64) -> TimedOffer {
    try_read_deal(deal, economy, now).unwrap_or_default()
}

fn try_read_deal(deal: Deal, economy: Option<Obj>, now: i64) -> Option<TimedOffer> {
    let object = deal.object()?;
    let end = deal.end(object)?;
    if deal != Deal::Junk && object.get::<Option<Obj>>("Economy System")? != economy {
        return None; // belongs to another save
    }
    let has_cars = |name| {
        deal.member::<FArray>(object, name)
            .is_some_and(|cars| cars.get().num > 0)
    };
    let flag = |name| object.get(name).unwrap_or(false);
    let mut offer = TimedOffer {
        found: true,
        left: end - now,
        ..TimedOffer::default()
    };
    match deal {
        Deal::Wholesale | Deal::B2b => {
            let (function, contract) = if deal == Deal::Wholesale {
                ("HasEnoughLevel", 1)
            } else {
                ("HasEnoughLevelForB2BContracts", 2)
            };
            offer.unlocked = ask(object, function, "Unlock");
            let status = deal.status(object);
            offer.open = has_cars("OrderArray") && status.is_some_and(|s| s != COMPLETED);
            let delivery = tracker::manager(Manager::WholesalerDelivery);
            let active = Call::new(delivery, "GetActiveContractType")
                .run()
                .and_then(|mut r| r.out::<u8>("ReturnValue"));
            offer.busy = active == Ok(contract) || status == Some(NOT_COLLECTED);
        }
        Deal::Fleet => {
            offer.unlocked = ask(object, "CheckIfAutofleetSystemUnlocked", "Unlocked");
            offer.open = has_cars("CarsInOffer");
            offer.busy = flag("bIsPurchaseTransportActive");
        }
        Deal::Junk => {
            offer.unlocked = ask(object, "IsJunkAppUnlocked", "Result");
            offer.open = has_cars("CarsInOffer");
            offer.busy = flag("bIsVehicleTransportActive");
        }
        Deal::Pawn => {
            offer.unlocked = flag("ReceivedTonyLombardoWelcomeMail");
            for row in Rows::of(object, deal.field())
                .into_iter()
                .flat_map(Rows::iter)
            {
                let status = row.get::<u8>("RequestStatus");
                offer.open |= status.is_some_and(|s| s < 2);
                offer.busy |= status == Some(1);
            }
        }
    }
    Some(offer)
}

/// Reads all offers. With `hold`, the time that has passed since the last check is added to every
/// open offer.
pub fn deal_tick(world: &World, hold: bool) -> Offers {
    let mut offers = Offers::default();
    let economy = economy(world);
    let current = economy
        .filter(|_| world.is_loaded())
        .and_then(|economy| Some((economy, game_now(economy)?)));
    let Some((economy, now)) = current else {
        WATCH.set(None);
        return offers;
    };
    let last = WATCH
        .lock()
        .take()
        .filter(|last| last.economy.is(economy) && now >= last.now && now - last.now <= 2 * DAY);
    let mut ends = [None; Deal::COUNT];
    for (i, deal) in Deal::ALL.into_iter().enumerate() {
        let mut offer = read_deal(deal, Some(economy), now);
        let mut end = offer.left + now;
        // A different end means a new offer or another save.
        if let Some(last) = last.as_ref().filter(|last| last.ends[i] == Some(end))
            && hold
            && offer.found
            && offer.open
            && offer.unlocked
        {
            let to = if deal == Deal::Pawn {
                end + (now / DAY - last.now / DAY) * DAY
            } else {
                end + now - last.now
            };
            if to != end
                && end > last.now
                && let Some(object) = deal.object()
                && deal.set_end(object, to, now).is_some()
            {
                end = deal.end(object).unwrap_or(end);
                offer.left = end - now;
            }
        }
        ends[i] = offer.found.then_some(end);
        offers[i] = offer;
    }
    WATCH.set(Some(Watch {
        economy: Weak::new(economy),
        now,
        ends,
    }));
    offers
}

/// What to do with an offer.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum DealChange {
    DayLess,
    DayMore,
    /// Replace it now
    New,
}

fn days(time: i64) -> f64 {
    time as f64 / DAY as f64
}

/// The new end after a change by a day.
fn shifted_end(deal: Deal, change: DealChange, left: i64, now: i64) -> Result<i64> {
    const LONGEST: &str = "The longest possible time is already set";
    let most = deal.usual_time();
    let wanted = left.max(0)
        + if change == DealChange::DayMore {
            DAY
        } else {
            -DAY
        };
    if deal == Deal::Pawn {
        if wanted > most + PAWN_SHOP_OPENS {
            return Err(LONGEST.into());
        }
        if wanted < HOUR {
            return Err("Less than a day is left. Use \"New\"".into());
        }
        return Ok(now + wanted);
    }
    if change == DealChange::DayMore && left >= most {
        return Err(LONGEST.into());
    }
    if change == DealChange::DayLess && left <= HOUR {
        return Err("Less than an hour is left. Use \"New\"".into());
    }
    Ok(now + wanted.clamp(HOUR, most))
}

/// Changes the time that is left for an offer or replaces the offer.
pub fn change_deal(deal: Deal, change: DealChange) -> Result<()> {
    let world = World::find()?;
    let economy = economy(&world)
        .filter(|_| world.is_loaded())
        .ok_or(NOT_READABLE)?;
    let now = game_now(economy).ok_or(NOT_READABLE)?;
    let object = deal.object().ok_or(NOT_READABLE)?;
    let offer = read_deal(deal, Some(economy), now);
    if !offer.found {
        return Err(NOT_READABLE.into());
    }
    if !offer.unlocked {
        return Err(NOT_UNLOCKED.into());
    }
    let before = offer.left + now;
    let number = deal as usize;
    let end = if change == DealChange::New {
        if offer.busy {
            return Err(if deal == Deal::Pawn {
                "You have accepted a request. Finish it first".into()
            } else {
                STILL_PENDING.into()
            });
        }
        replace_offer(deal, object, now)?;
        let Some(end) = deal.end(object).filter(|&end| end > now + DAY) else {
            if deal != Deal::Pawn {
                deal.set_end(object, before, now);
            }
            return Err("The game did not create a new offer".into());
        };
        log!("offer {number}: new, {:.2} days left", days(end - now));
        end
    } else {
        let end = shifted_end(deal, change, offer.left, now)?;
        let end = deal
            .set_end(object, end, now)
            .and_then(|()| deal.end(object))
            .filter(|&end| end != before)
            .ok_or(NOT_CHANGED)?;
        log!(
            "offer {number}: {:.2} -> {:.2} days left",
            days(offer.left),
            days(end - now)
        );
        end
    };
    if let Some(watch) = WATCH.lock().as_mut() {
        watch.ends[number] = Some(end);
    }
    Ok(())
}

/// Lets the offer run out now, then the game's own check creates the next one.
fn replace_offer(deal: Deal, object: Obj, now: i64) -> Result<()> {
    if deal == Deal::Pawn {
        Call::new(object, "ForceGenerateNewEntreis").run()?;
        return Ok(());
    }
    let is_junk = deal == Deal::Junk;
    let check = Call::new(
        object,
        if is_junk {
            "CheckShouldCreateNewOffer"
        } else {
            "CheckTime"
        },
    )
    .prepare()?;
    let is_over = if is_junk {
        object.set("LastOfferCreateTime", 0_i64)
    } else {
        deal.set_end(object, now, now).is_some()
    };
    if !is_over {
        return Err(NOT_CHANGED.into());
    }
    check.run();
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_day_more_up_to_the_usual_time() {
        let end = |left| shifted_end(Deal::Fleet, DealChange::DayMore, left, 0);
        assert_eq!(end(2 * DAY), Ok(3 * DAY));
        assert_eq!(end(7 * DAY - HOUR), Ok(7 * DAY));
        assert!(end(7 * DAY).is_err());
    }

    #[test]
    fn a_day_less_down_to_an_hour() {
        let end = |left| shifted_end(Deal::B2b, DealChange::DayLess, left, 0);
        assert_eq!(end(3 * DAY), Ok(2 * DAY));
        assert_eq!(end(2 * HOUR), Ok(HOUR));
        assert!(end(HOUR).is_err());
    }

    #[test]
    fn the_pawn_shop_counts_whole_days() {
        assert!(shifted_end(Deal::Pawn, DealChange::DayLess, DAY, 0).is_err());
        assert!(shifted_end(Deal::Pawn, DealChange::DayMore, 6 * DAY + 8 * HOUR, 0).is_err());
    }
}
