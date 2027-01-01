//! Sends vehicles to the junkyard, for money or for a trophy.

use super::extras::economy;
use super::remove::remove_vehicle;
use super::trophies::{Collection, Trophy, TrophyKind, add_to_shelf, free_shelf};
use super::types::{Outcome, World};
use super::vehicles::{find_target, vehicle_value};
use crate::log;
use crate::ue::{Call, FText, Obj, Result};

/// Scraps a vehicle. It pays the value of the vehicle, or makes a trophy of it. Returns what it has
/// paid.
pub fn scrap(id: &str, trophy: Option<TrophyKind>) -> Result<(Outcome, f64)> {
    let (world, info, _) = find_target(id)?;
    // Everything that is needed later has to be there before the vehicle is gone.
    if let Some(kind) = trophy {
        let shelf = free_shelf()?;
        let trophy = Trophy::of_vehicle(info.obj, kind).ok_or("Vehicle not readable")?;
        let outcome = remove_vehicle(id)?;
        if outcome == Outcome::Done {
            add_to_shelf(&Collection::new(&world), shelf, trophy)?;
        }
        return Ok((outcome, 0.0));
    }
    let economy = economy(&world).ok_or("The balance cannot be read")?;
    let price = vehicle_value(info.obj).round().max(0.0);
    let outcome = remove_vehicle(id)?;
    if outcome != Outcome::Done {
        return Ok((outcome, 0.0));
    }
    if price > 0.0 {
        pay(&world, economy, price)?;
    }
    log!("  junkyard: {price:.0}");
    Ok((outcome, price))
}

/// Pays with an entry in the banking app.
fn pay(world: &World, economy: Obj, price: f64) -> Result<()> {
    const DATA: &str = "TransactionData";
    let before: Option<f64> = economy.get("PlayerMoney");
    let name: FText = Call::new(world.texts, "Conv_StringToText")
        .text("InString", "Junkyard")
        .run()?
        .out("ReturnValue")?;
    let mut call = Call::new(economy, "AddMoneyAsTransaction")
        .member(DATA, "Amount", price)
        .member(DATA, "Name", name)
        .arg("bSkipNotification", false);
    // Without the date, the entry only shows the first day.
    if let Ok(mut time) = Call::new(economy, "GetGameTime").run()
        && let Ok((date, params)) = time.param("GameTime")
        && date.size() == size_of::<[u64; 2]>()
    {
        call = call.member(DATA, "Date", date.at(params).read::<[u64; 2]>(0));
    }
    let paid = call.run();
    if paid.is_err() || economy.get("PlayerMoney") == before {
        Call::new(economy, "AddMoney")
            .arg("MoneyToAdd", price)
            .run()?;
    }
    Ok(())
}
