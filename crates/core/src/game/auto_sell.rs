//! Sells to customers without the player.

use std::collections::BTreeSet;
use std::time::{Duration, Instant};

use super::negotiation::online_negotiations;
use super::rows::{Row, Rows};
use super::tracker::{self, Manager};
use super::types::World;
use super::vehicles::{car_id, car_name, find_info, vehicle_value};
use super::world::is_menu_open;
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, FString, Obj, Result, Weak};

const BUYS: u8 = 0;

/// More offers than this are not plausible
const MAX_ATTEMPTS: i32 = 5;

/// Who negotiates, and how.
///
/// Customers bargain by fixed rules: they never pay more than the asking price minus a small hidden
/// tolerance. An offer below that limit moves them towards it, by a quarter of the difference on
/// average (5 to 55 %); a higher offer does not move them at all. In the last round they also
/// accept anything less than 100 above their own offer. With three offers they end at about 87 to
/// 93 % of the asking price. `BestPrice` stays within these rules, `AdPrice` does not.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Haggling {
    #[default]
    BestPrice,
    FirstOffer,
    ByPlayer,
    AdPrice,
}

impl Haggling {
    pub const ALL: [Self; 4] = [
        Self::BestPrice,
        Self::FirstOffer,
        Self::ByPlayer,
        Self::AdPrice,
    ];
}

#[derive(Clone, Debug, PartialEq)]
pub struct SellRules {
    pub on_site: bool,
    pub online: bool,
    pub haggling: Haggling,
    /// Percent of the vehicle value
    pub minimum: i32,
    /// Vehicles that are not sold
    pub locked: BTreeSet<String>,
}

impl SellRules {
    fn is_enough(&self, price: f64, value: f64) -> bool {
        price >= value * f64::from(self.minimum) / 100.0 - 0.5
    }
}

/// A customer who was served.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Sale {
    pub id: String,
    pub name: String,
    pub price: f64,
    pub value: f64,
    pub online: bool,
    /// Otherwise the customer was turned down
    pub sold: bool,
}

/// A negotiation at its start.
struct Haggle {
    asked: f64,
    /// The hidden tolerance of the customer, as a part of the asking price
    tolerance: f64,
    /// On site every offer has to be below the previous one
    is_falling: bool,
    last: f64,
    attempts: i32,
}

impl Haggle {
    /// Places offers until no attempt is left. `place` gets the offer and whether it is the last
    /// one, and returns the new offer of the customer. Returns the last offer of the customer.
    fn run(mut self, mut npc: f64, mut place: impl FnMut(i32, bool) -> Option<f64>) -> f64 {
        while self.attempts > 0 {
            let is_last = self.attempts == 1;
            let mut limit = self.asked * (1.0 - self.tolerance);
            if self.is_falling {
                limit = limit.min(self.last * (1.0 - self.tolerance / 3.0));
            }
            let mut offer = limit.ceil() - 1.0;
            if is_last && offer - npc < 200.0 {
                offer = npc.floor() + 99.0; // a sure step instead of a small random one
            }
            // Above the offer of the customer, but never above the ad
            offer = offer.max(npc.floor() + 2.0).min(self.asked.floor());
            if offer <= npc || offer > 2e9 {
                break;
            }
            match place(offer as i32, is_last) {
                Some(now) => npc = now,
                None => break,
            }
            self.last = offer;
            self.attempts -= 1;
        }
        npc
    }
}

fn new_sale(world: &World, info: Obj, pawn: Obj, rules: &SellRules, online: bool) -> Option<Sale> {
    let vehicle: Option<Obj> = info.get("Vehicle")?;
    if info.get("PlayerOwned") != Some(true) || vehicle == Some(pawn) {
        return None;
    }
    let id = Some(car_id(info)).filter(|id| !id.is_empty() && !rules.locked.contains(id))?;
    Some(Sale {
        name: car_name(world, info, &id),
        value: vehicle_value(info),
        id,
        online,
        ..Sale::default()
    })
}

fn finish_sale(world: &World, mut sale: Sale) -> Sale {
    sale.sold = sale.sold && find_info(world, &sale.id).is_none();
    let percent = if sale.value > 0.0 {
        100.0 * sale.price / sale.value
    } else {
        0.0
    };
    log!(
        "{} customer: {} for {:.0}, {percent:.0} % of the value",
        if sale.online { "online" } else { "on-site" },
        if sale.sold { "sold" } else { "turned down" },
        sale.price
    );
    sale
}

/// What a check has done.
enum Served {
    Nobody,
    /// Somebody, but without a result
    Tried,
    Sale(Sale),
}

/// Whether a customer of this type waits for the player.
pub(super) fn is_waiting(client: Obj, kind: u8) -> bool {
    client.is_a("BP_ClientBase_C")
        && client.get("isWaitignForNegotiation") == Some(true)
        && client.get("CanInteract") == Some(true)
        && client.get("IsInNegotiation") == Some(false)
        && client.get("VehicleSaleType") == Some(kind)
}

/// A customer who waits for the player.
struct Client {
    obj: Obj,
    ad: Obj,
    info: Obj,
    talk: Obj,
}

impl Client {
    /// `None` for customers who do something else.
    fn read(obj: Obj) -> Option<Self> {
        if !is_waiting(obj, BUYS) {
            return None;
        }
        let ad = obj.get_obj("SelectedOffer")?;
        let talk = obj.get_obj("BP_NegatiationComp")?;
        let info = ad.get_obj("VehicleInfoObject")?;
        (talk.get("VehicleSaleType") == Some(BUYS)).then_some(Self {
            obj,
            ad,
            info,
            talk,
        })
    }
}

pub(super) fn view_target(controller: Obj) -> Option<Obj> {
    Call::new(controller, "GetViewTarget")
        .run()
        .and_then(|mut r| r.out::<Obj>("ReturnValue"))
        .ok()
}

/// Returns to the old view after a talk; the game always returns to the walking player.
pub(super) fn restore_view(controller: Obj, view: Option<Obj>) {
    if let Some(view) = view.filter(|view| view.is_alive())
        && view_target(controller) != Some(view)
    {
        run_quietly(Call::new(controller, "SetViewTargetWithBlend").arg("NewViewTarget", view));
    }
}

/// Calls something that is only cosmetic, so it may fail.
fn run_quietly(call: Call) {
    let _ = call.run();
}

/// Customers waiting next to a vehicle, one per check. The negotiation window opens and closes
/// within the same frame.
fn sell_on_site(world: &World, controller: Obj, pawn: Obj, rules: &SellRules) -> Served {
    /// A customer who could not be served is left alone for a minute.
    static FAILED: Shared<Option<(Weak, Instant)>> = Shared::new(None);

    let Some(system) = world.game_mode.get_obj("CustomerSystem") else {
        return Served::Nobody;
    };
    let failed = FAILED.get().filter(|(_, until)| Instant::now() < *until);
    let next = ["CurrentClients", "OtherClients"]
        .into_iter()
        .flat_map(|list| system.living_objects(list))
        .filter(|&client| !failed.is_some_and(|(failed, _)| failed.is(client)))
        .filter_map(Client::read)
        // A talk cannot be left again, so only ads with a fixed price.
        .filter(|client| {
            rules.haggling != Haggling::ByPlayer || client.ad.get("Negotiable") == Some(false)
        })
        .find_map(|client| {
            let sale = new_sale(world, client.info, pawn, rules, false)?;
            Some((client, sale))
        });
    let Some((client, sale)) = next else {
        return Served::Nobody;
    };
    let view = view_target(controller);
    FAILED.set(Some((
        Weak::new(client.obj),
        Instant::now() + Duration::from_secs(60),
    )));
    open_talk(controller, client.obj);
    let Some(sale) = talk_to(controller, &client, sale, rules) else {
        return Served::Tried;
    };
    restore_view(controller, view);
    let sale = finish_sale(world, sale);
    FAILED.set(None);
    Served::Sale(sale)
}

/// Without the HUD the window does not take over the input; otherwise the game would forget all
/// pressed keys.
pub(super) fn open_talk(controller: Obj, client: Obj) {
    run_quietly(Call::new(client, "SetIsWaiting").arg("Set", false));
    let hud = controller.get::<Option<Obj>>("MyHUD").flatten();
    controller.set("MyHUD", None::<Obj>);
    run_quietly(Call::new(client, "Interact"));
    controller.set("MyHUD", hud);
}

/// Accepts or rejects. The window is closed here instead of by the game, which keeps it in `field`.
pub(super) fn close_talk(controller: Obj, talk: Obj, field: &str, widget: Obj, accept: bool) {
    let is_quiet = !is_menu_open(controller) && talk.set(field, None::<Obj>);
    run_quietly(Call::new(
        talk,
        if accept {
            "ButtonAcceptNew"
        } else {
            "ButtonRejectNew"
        },
    ));
    if is_quiet && widget.is_alive() {
        if let Some(hints) = widget.get_obj("HintsToHideWidget") {
            run_quietly(Call::new(hints, "SetVisibility").arg("InVisibility", 3_u8));
        }
        run_quietly(Call::new(widget, "RemoveFromParent"));
    }
}

/// Negotiates and ends the talk. Returns `None` if the negotiation is not readable.
fn talk_to(controller: Obj, client: &Client, mut sale: Sale, rules: &SellRules) -> Option<Sale> {
    const WIDGET: &str = "NegotiationsSellWidgetNEW";
    let talk = client.talk;
    let widget = talk
        .get_obj(WIDGET)
        .filter(|_| client.obj.get("IsInNegotiation") == Some(true));
    let read = |name: &str| talk.get::<f64>(name).filter(|_| widget.is_some());
    let start = read("NpcOffer").and_then(|npc| {
        let haggle = Haggle {
            asked: read("StartingValue")?,
            tolerance: read("TolerancePrice")?,
            is_falling: true,
            last: read("LastPlayerOffer")?,
            attempts: talk.get("PlayerAttempts")?,
        };
        Some((npc, haggle))
    });
    let Some((first, haggle)) = start else {
        log!("on-site customer: negotiation not readable");
        if widget.is_some() {
            run_quietly(Call::new(talk, "ButtonRejectNew"));
        }
        return None;
    };
    let asked = haggle.asked;
    let mut npc = first;
    if rules.haggling == Haggling::BestPrice && haggle.attempts <= MAX_ATTEMPTS {
        npc = haggle.run(first, |offer, _| {
            Call::new(talk, "PlacePriceOfferSell")
                .arg("Offer", offer)
                .run()
                .ok()?;
            talk.get("NpcOffer")
        });
    }
    if rules.haggling == Haggling::AdPrice && asked > npc && talk.set("NpcOffer", asked.floor()) {
        npc = asked.floor();
    }
    sale.price = npc;
    sale.sold = npc >= 1.0 && rules.is_enough(npc, sale.value);
    log!("on-site customer: asked {asked:.0}, first offer {first:.0}, now {npc:.0}");
    close_talk(controller, talk, WIDGET, widget?, sale.sold);
    Some(sale)
}

/// The selling negotiations on the computer.
#[derive(Clone, Copy)]
struct OnlineList(Obj);

impl OnlineList {
    fn rows(self) -> impl Iterator<Item = Row> {
        Rows::of(self.0, "OnlineSellingNegotiations")
            .into_iter()
            .flat_map(Rows::iter)
    }

    /// The game can move the rows, so they are looked up again after every call.
    fn find(self, key: &str) -> Option<Row> {
        self.rows().find(|row| {
            row.get::<FString>("NegotiationID")
                .is_some_and(|id| id.text() == key)
        })
    }
}

/// A customer on the computer who waits for an answer and wants to buy.
struct OnlineClient {
    row: Row,
    key: String,
    ad: Obj,
    sale: Sale,
}

fn sell_online(world: &World, pawn: Obj, rules: &SellRules) -> Served {
    const OUR_TURN: u8 = 0;
    /// Not readable: left to the player
    static FAILED: Shared<BTreeSet<String>> = Shared::new(BTreeSet::new());

    let Some(negotiations) = online_negotiations(world) else {
        return Served::Nobody;
    };
    let list = OnlineList(negotiations);
    let is_for_player = |row: &Row| {
        let offer = row
            .get::<f64>("ClientLastOfferPrice")
            .zip(row.get::<f64>("InitialPrice"));
        rules.haggling == Haggling::ByPlayer
            && offer.is_some_and(|(client, asked)| client < asked - 0.5)
    };
    let next = list
        .rows()
        .filter(|row| {
            row.get("OnlineNegotiationStatus") == Some(OUR_TURN)
                && row.get("SaleType") == Some(BUYS)
                && !is_for_player(row)
        })
        .find_map(|row| {
            let key = row.get::<FString>("NegotiationID")?.text();
            if key.is_empty() || FAILED.lock().contains(&key) {
                return None;
            }
            let id = row.get::<FString>("CarID")?.text();
            let info = find_info(world, &id).filter(|info| !info.garage)?.obj;
            let ad = info.get_obj("VehicleOffer")?;
            let sale = new_sale(world, info, pawn, rules, true)?;
            Some(OnlineClient { row, key, ad, sale })
        });
    let Some(client) = next else {
        return Served::Nobody;
    };
    let key = client.key.clone();
    match answer_online(list, client, rules) {
        Ok(Some(sale)) => {
            if let Some(economy) = tracker::manager(Manager::Economy) {
                run_quietly(Call::new(economy, "UpdateOnlineNegotiationUnreadCount"));
            }
            let sale = finish_sale(world, sale);
            if !sale.sold && list.find(&key).is_some() {
                FAILED.lock().insert(key);
            }
            Served::Sale(sale)
        }
        Ok(None) => Served::Tried,
        Err(error) => {
            log!("online customer: {error}");
            FAILED.lock().insert(key);
            Served::Tried
        }
    }
}

/// Negotiates and accepts or rejects. Returns `None` if the customer is gone.
fn answer_online(
    list: OnlineList,
    client: OnlineClient,
    rules: &SellRules,
) -> Result<Option<Sale>> {
    const NOT_READABLE: &str = "negotiation not readable, left to the player";
    let OnlineClient {
        row,
        key,
        ad,
        mut sale,
    } = client;
    let offered = row.var::<f64>("ClientLastOfferPrice").ok_or(NOT_READABLE)?;
    let asked = row.get::<f64>("InitialPrice").ok_or(NOT_READABLE)?;
    let tolerance = row.get::<f64>("TolerancePrice").ok_or(NOT_READABLE)?;
    let used = row
        .get::<i32>("NegotiationAttemptCount")
        .ok_or(NOT_READABLE)?;
    let most = row
        .get::<i32>("MaxNegotiationAttempts")
        .ok_or(NOT_READABLE)?;
    let first = offered.get();
    let mut npc = first;
    if rules.haggling == Haggling::AdPrice && asked > npc {
        npc = asked.floor();
        offered.set(npc);
    }
    let attempts = most - used;
    if rules.haggling == Haggling::BestPrice && attempts <= MAX_ATTEMPTS {
        let haggle = Haggle {
            asked,
            tolerance,
            is_falling: false,
            last: asked,
            attempts,
        };
        npc = haggle.run(first, |offer, is_last| {
            let function = if is_last {
                "HandleBuyerLastResponseToOffer"
            } else {
                "HandleBuyerResponseToOffer"
            };
            Call::new(list.0, function)
                .arg("PlayerOffer", f64::from(offer))
                .text("NegotationID", &key)
                .run()
                .ok()?;
            list.find(&key)?.get("ClientLastOfferPrice")
        });
    }
    let Some(row) = list.find(&key) else {
        return Ok(None);
    };
    // What is left after the fee of the website
    let fee = list
        .0
        .get::<f64>("UsedCarsServiceFeePercent")
        .unwrap_or(0.0);
    sale.price = npc * (1.0 - fee);
    sale.sold = npc >= 1.0 && rules.is_enough(sale.price, sale.value);
    log!(
        "online customer: asked {asked:.0}, first offer {first:.0}, now {npc:.0}, fee {:.1} %",
        100.0 * fee
    );
    let function = if sale.sold {
        "AcceptOnlineNegotiation"
    } else {
        "RejectOnlineNegotiation"
    };
    Call::new(list.0, function)
        .structure("NegotiationData", row.data, row.size())
        .arg("VehicleOffer", ad)
        .run()?;
    Ok(Some(sale))
}

/// Serves at most one customer. Does nothing while the player uses a menu, the tablet or the
/// computer.
pub fn sell_tick(world: &World, rules: &SellRules) -> Option<Sale> {
    let pawn = world.player()?;
    let controller = pawn.get_obj("Controller").filter(|&pc| !is_menu_open(pc))?;
    let mut served = Served::Nobody;
    if rules.on_site {
        served = sell_on_site(world, controller, pawn, rules);
    }
    if rules.online && matches!(served, Served::Nobody) {
        served = sell_online(world, pawn, rules);
    }
    match served {
        Served::Sale(sale) => Some(sale),
        Served::Nobody | Served::Tried => None,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn haggle(attempts: i32) -> Haggle {
        Haggle {
            asked: 1000.0,
            tolerance: 0.03,
            is_falling: true,
            last: 1000.0,
            attempts,
        }
    }

    #[test]
    fn offers_stay_below_the_limit() {
        let mut offers = Vec::new();
        let last = haggle(3).run(500.0, |offer, is_last| {
            offers.push((offer, is_last));
            Some(500.0)
        });
        assert_eq!(offers, [(969, false), (959, false), (949, true)]);
        assert_eq!(last, 500.0);
    }

    #[test]
    fn last_offer_is_a_sure_step() {
        let mut offers = Vec::new();
        haggle(1).run(850.0, |offer, _| {
            offers.push(offer);
            Some(949.0)
        });
        assert_eq!(offers, [949]);
    }

    #[test]
    fn never_asks_for_more_than_the_ad() {
        let now = haggle(3).run(1000.0, |_, _| unreachable!("the customer already pays it"));
        assert_eq!(now, 1000.0);
    }
}
