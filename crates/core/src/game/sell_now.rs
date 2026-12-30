//! Sells vehicles at once, without a customer.

use super::negotiation::online_negotiations;
use super::sale_ads::{NOT_FOR_SALE, NOT_READABLE, SaleError, SaleResult, check_ad};
use super::tracker;
use super::types::{Lock, World};
use super::vehicles::{find_info, find_target};
use crate::log;
use crate::ue::{Call, FText, Obj};

/// What `sell_now` has done.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Sold {
    Locked(Lock),
    /// Nothing, it needs an ad first
    NoAd,
    /// With the price
    Done(f64),
}

/// Sells a vehicle for the price in its ad, with the function the game uses for online customers.
/// It pays, counts the sale and removes the vehicle; the fee of the website is left out.
pub fn sell_now(id: &str) -> SaleResult<Sold> {
    let (world, info, lock) = find_target(id)?;
    match lock {
        Lock::Free => Ok(Sold::NoAd),
        Lock::ForSale => {
            tracker::ensure();
            sell(&world, id, info.obj, info.vehicle())
                .inspect_err(|error| log!("  sale: {}", error.text()))
                .map(Sold::Done)
        }
        _ => Ok(Sold::Locked(lock)),
    }
}

fn sell(world: &World, id: &str, info: Obj, vehicle: Option<Obj>) -> SaleResult<f64> {
    if info.get("PlayerOwned") != Some(true) {
        return Err(NOT_FOR_SALE.into());
    }
    if vehicle.is_some() && vehicle == world.player() {
        return Err("You are sitting in this vehicle".into());
    }
    let ad = info.get_obj("VehicleOffer").ok_or(NOT_READABLE)?;
    check_ad(world, ad, vehicle)?;
    let price: f64 = ad
        .get("OfferPrice")
        .filter(|price| *price >= 1.0)
        .ok_or(NOT_READABLE)?;
    let negotiations = online_negotiations(world).ok_or(NOT_READABLE)?;
    let fee: f64 = negotiations
        .get("UsedCarsServiceFeePercent")
        .ok_or(NOT_READABLE)?;
    // The new owner in the list of warranties
    let customer: FText = Call::new(world.texts, "Conv_StringToText")
        .text("InString", "Customer")
        .run()?
        .out("ReturnValue")?;
    let accept = Call::new(negotiations, "AcceptSellingNegotiation")
        .member("NegotiationData", "ClientName", customer)
        .member("NegotiationData", "ClientLastOfferPrice", price)
        .member("NegotiationData", "SaleType", 0_u8)
        .arg("VehicleOffer", ad)
        .prepare()?;
    info.set("SellingPlayerPrice", price); // for the profit in the statistics
    negotiations.set("UsedCarsServiceFeePercent", 0.0);
    accept.run();
    negotiations.set("UsedCarsServiceFeePercent", fee);
    if find_info(world, id).is_some() {
        return Err(SaleError::Other("The game did not sell the vehicle".into()));
    }
    log!("  sold for {price:.0}");
    Ok(price)
}
