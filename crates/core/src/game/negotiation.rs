//! Negotiations with customers and sellers.
//!
//! Factor 1 is like in the game, a larger one means that many times the usual range, and 0 accepts
//! every price. Offers that the customer would turn down are placed a second time with a matching
//! limit, so the game itself accepts them.

use std::collections::BTreeSet;

use super::diagnostics::class_name;
use super::rows::{Row, Rows};
use super::tracker;
use super::types::{OpenMenu, World};
use super::world::is_menu_open;
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, FString, Obj, Weak};

const BUY_WIDGET: &str = "WBP_NegotiationBuyWidget_C";
const SELL_WIDGETS: [&str; 2] = [
    "WBP_NegotiationSellWidgetNew_C",
    "WBP_NegotiationTradeWidget_C",
];

/// How the mod changes negotiations.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct TalkRules {
    pub factor: f64,
    pub buying: bool,
    pub selling: bool,
}

impl TalkRules {
    fn applies(&self, buy: bool) -> bool {
        if buy { self.buying } else { self.selling }
    }

    fn allows_buying(&self, offer: f64, initial: f64, minimal: f64) -> bool {
        let range = self.factor * (initial - minimal).max(0.0);
        offer >= 1.0 && (self.factor <= 0.0 || offer >= initial - range - 0.5)
    }

    fn allows_selling(&self, offer: f64, first: f64, asked: f64) -> bool {
        let range = self.factor * (asked - first).max(first * 0.1);
        offer >= 1.0 && (self.factor <= 0.0 || offer <= first + range + 0.5)
    }
}

/// What happened in negotiations.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct TalkReport {
    /// A negotiation window is open
    pub open: bool,
    pub accepted: u32,
    /// The last accepted offer
    pub price: f64,
}

impl TalkReport {
    fn accept(&mut self, price: f64) {
        self.accepted += 1;
        self.price = price;
    }
}

fn direction(buy: bool) -> &'static str {
    if buy { "buying" } else { "selling" }
}

/// The negotiation that is open
#[derive(Clone, Copy)]
struct Talk {
    widget: Weak,
    attempts: i32,
    first: f64,
}

static TALK: Shared<Option<Talk>> = Shared::new(None);

/// Whether a widget belongs to a negotiation, and whether the player buys in it.
fn talk_kind(widget: Obj) -> Option<bool> {
    if widget.is_a(BUY_WIDGET) {
        return Some(true);
    }
    SELL_WIDGETS
        .iter()
        .any(|class| widget.is_a(class))
        .then_some(false)
}

/// Whether a negotiation window is open. Ads are left alone while a customer is talking about one.
pub fn is_negotiating(world: &World) -> bool {
    let widgets = world.open_widgets().unwrap_or_default();
    widgets
        .into_iter()
        .any(|widget| talk_kind(widget).is_some())
}

/// What the player has open, for the window.
pub fn open_menu(world: &World) -> Option<OpenMenu> {
    /// Menus that are already in the log
    static LOGGED: Shared<BTreeSet<String>> = Shared::new(BTreeSet::new());

    let pawn = world.player()?;
    if !is_menu_open(pawn.get_obj("Controller")?) {
        return None;
    }
    let widgets = world.open_widgets().unwrap_or_default();
    if widgets.iter().any(|&widget| talk_kind(widget).is_some()) {
        return Some(OpenMenu::Negotiation);
    }
    let names: Vec<String> = widgets.iter().map(|&widget| class_name(widget)).collect();
    let is_open = |device: Option<Obj>, name: &str| {
        device.is_some_and(|device| widgets.contains(&device))
            || names.iter().any(|class| class.contains(name))
    };
    if is_open(pawn.get_obj("TabletWidget"), "Tablet") {
        return Some(OpenMenu::Tablet);
    }
    let mut computers = tracker::computers().into_iter();
    if is_open(None, "Computer")
        || computers.any(|computer| is_open(computer.get_obj("WidgetInstance"), "Computer"))
    {
        return Some(OpenMenu::Computer);
    }
    let names = names.join(", ");
    let mut logged = LOGGED.lock();
    if !logged.contains(&names) {
        log!("menu open: {names}");
        logged.insert(names);
    }
    Some(OpenMenu::Other)
}

/// Checks the negotiation with a customer on site.
pub fn talk_tick(world: &World, rules: &TalkRules, report: &mut TalkReport) {
    let open = world
        .open_widgets()
        .unwrap_or_default()
        .into_iter()
        .find_map(|widget| {
            let buy = talk_kind(widget)?;
            let talk = widget.get_obj("NegotiationComp")?;
            let attempts: i32 = talk.get("PlayerAttempts")?;
            let last: f64 = talk.get("LastPlayerOffer")?;
            let wanted: f64 = talk.get(if buy { "CurrentPrice" } else { "NpcOffer" })?;
            Some((widget, buy, talk, attempts, last, wanted))
        });
    let Some((widget, buy, talk, attempts, last, wanted)) = open else {
        return;
    };
    report.open = true;
    let Some(before) = TALK.get().filter(|talk| talk.widget.is(widget)) else {
        TALK.set(Some(Talk {
            widget: Weak::new(widget),
            attempts,
            first: wanted,
        }));
        return;
    };
    TALK.set(Some(Talk { attempts, ..before }));
    let is_placed = attempts < before.attempts;
    if !is_placed || last < 1.0 || !rules.applies(buy) {
        return;
    }
    let repeated = if buy {
        repeat_purchase(rules, talk, attempts, last, wanted)
    } else {
        repeat_sale(rules, talk, attempts, last, wanted, before.first)
    };
    if repeated.is_none() {
        return;
    }
    let attempts = talk.get("PlayerAttempts").unwrap_or(attempts);
    TALK.set(Some(Talk { attempts, ..before }));
    report.accept(last);
    let kind = direction(buy);
    log!("negotiation: {kind} for {last:.0} accepted (customer wanted {wanted:.0})");
}

/// Places the last offer again. Returns `None` if it is not allowed or already good enough.
fn repeat_purchase(
    rules: &TalkRules,
    talk: Obj,
    attempts: i32,
    last: f64,
    wanted: f64,
) -> Option<()> {
    let initial = talk.get("InitialPrice")?;
    let minimal = talk.get("MinimalPrice")?;
    let tolerance: f64 = talk.get("TolerancePrice")?;
    if wanted <= last + 0.5 || !rules.allows_buying(last, initial, minimal) {
        return None;
    }
    talk.set("TolerancePrice", tolerance.min(last - 1.0));
    talk.set("CurrentPrice", last);
    talk.set("LastPlayerOffer", last - 1.0);
    talk.set("PlayerAttempts", attempts + 1);
    let _ = Call::new(talk, "PlacePriceOffer")
        .arg("Offer", last as i32)
        .run();
    talk.set("TolerancePrice", tolerance);
    Some(())
}

fn repeat_sale(
    rules: &TalkRules,
    talk: Obj,
    attempts: i32,
    last: f64,
    wanted: f64,
    first: f64,
) -> Option<()> {
    let asked = talk.get("StartingValue")?;
    let limit: f64 = talk.get("NPCmoneyCAP")?;
    if wanted >= last - 0.5 || !rules.allows_selling(last, first, asked) {
        return None;
    }
    if limit < last {
        talk.set("NPCmoneyCAP", last);
    }
    talk.set("NpcOffer", last);
    talk.set("PlayerAttempts", attempts + 1);
    let _ = Call::new(talk, "PlacePriceOfferSell")
        .arg("Offer", last as i32)
        .run();
    Some(())
}

/// The component with the negotiations on the computer.
pub fn online_negotiations(world: &World) -> Option<Obj> {
    world.game_mode.get_obj("BPC_OnlineNegotiations")
}

/// The vehicles that customers negotiate about online, `None` if they cannot be read.
pub fn online_vehicles(world: &World) -> Option<Vec<String>> {
    let rows = Rows::of(online_negotiations(world)?, "OnlineSellingNegotiations")?;
    rows.iter()
        .map(|row| Some(row.get::<FString>("CarID")?.text()))
        .collect()
}

/// Checks the negotiations on the computer.
pub fn online_tick(world: &World, rules: &TalkRules, report: &mut TalkReport) {
    let Some(negotiations) = online_negotiations(world) else {
        return;
    };
    for buy in [true, false] {
        let list = if buy {
            "OnlinePurchaseNegotiations"
        } else {
            "OnlineSellingNegotiations"
        };
        let rows = Rows::of(negotiations, list).filter(|_| rules.applies(buy));
        for row in rows.into_iter().flat_map(Rows::iter) {
            if let Some((offer, wanted)) = accept_online(rules, buy, row) {
                report.accept(offer);
                let kind = direction(buy);
                log!(
                    "online negotiation: {kind} for {offer:.0} will be accepted \
                     (customer wanted {wanted:.0})"
                );
            }
        }
    }
}

/// Changes a negotiation so that the customer accepts. Returns the offer and what the customer
/// wanted.
fn accept_online(rules: &TalkRules, buy: bool, row: Row) -> Option<(f64, f64)> {
    const WAITING_FOR_REPLY: u8 = 1;
    const PLAYER: u8 = 0;
    const CUSTOMER: u8 = 1;
    if row.get::<u8>("OnlineNegotiationStatus")? != WAITING_FOR_REPLY {
        return None;
    }
    let client = row.var::<f64>("ClientLastOfferPrice")?;
    let mine = row.var::<f64>("PlayerLastOfferPrice")?;
    let initial = row.get("InitialPrice")?;
    let minimal = row.get("MinimalPrice")?;
    let tolerance = row.var::<f64>("TolerancePrice")?;
    let attempts = row.get::<i32>("NegotiationAttemptCount")?;
    let messages = row.rows("Messages")?;
    let (first, last) = (messages.iter().next()?, messages.iter().next_back()?);
    let first_offer = (first.get::<u8>("Sender")?, first.get::<f64>("OfferPrice")?);
    // The last message has to be the player's offer.
    let offer = last
        .get::<f64>("OfferPrice")
        .filter(|_| last.get("Sender") == Some(PLAYER))?;
    let wanted = client.get();
    if buy {
        if wanted <= offer + 0.5 || !rules.allows_buying(offer, initial, minimal) {
            return None;
        }
        tolerance.set(tolerance.get().min(offer - 1.0));
        mine.set(if attempts > 1 { offer - 1.0 } else { offer });
    } else {
        let first = if first_offer.0 == CUSTOMER {
            first_offer.1
        } else {
            wanted
        };
        if wanted >= offer - 0.5 || !rules.allows_selling(offer, first, initial) {
            return None;
        }
    }
    client.set(offer);
    Some((offer, wanted))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn rules(factor: f64) -> TalkRules {
        TalkRules {
            factor,
            buying: true,
            selling: true,
        }
    }

    #[test]
    fn range_for_buying() {
        assert!(rules(1.0).allows_buying(900.0, 1000.0, 900.0));
        assert!(!rules(1.0).allows_buying(899.0, 1000.0, 900.0));
        assert!(rules(2.0).allows_buying(800.0, 1000.0, 900.0));
        assert!(rules(0.0).allows_buying(1.0, 1000.0, 900.0));
        assert!(!rules(0.0).allows_buying(0.0, 1000.0, 900.0));
    }

    #[test]
    fn range_for_selling() {
        assert!(rules(1.0).allows_selling(1000.0, 800.0, 1000.0));
        assert!(!rules(1.0).allows_selling(1001.0, 800.0, 1000.0));
        assert!(
            rules(1.0).allows_selling(1100.0, 1000.0, 1000.0),
            "at least 10 % more"
        );
        assert!(rules(0.0).allows_selling(1e6, 800.0, 1000.0));
    }
}
