//! Answers customers who sell or exchange their vehicle.

use std::collections::BTreeSet;
use std::time::{Duration, Instant};

use super::auto_sell::{close_talk, is_waiting, open_talk, restore_view, view_target};
use super::extras;
use super::spawn::MODELS;
use super::types::World;
use super::vehicles::{car_id, car_name, model_of};
use super::world::is_menu_open;
use crate::log;
use crate::sync::Shared;
use crate::ue::{Obj, Weak};

/// What a customer wants to do with their vehicle.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum OfferKind {
    Sale,
    Exchange,
}

impl OfferKind {
    pub const ALL: [Self; 2] = [Self::Sale, Self::Exchange];

    /// The type of the customer in the game
    fn number(self) -> u8 {
        match self {
            Self::Sale => 2,
            Self::Exchange => 3,
        }
    }

    /// Where the game keeps the open window
    fn widget(self) -> &'static str {
        match self {
            Self::Sale => "SellOwnCarWidget",
            Self::Exchange => "TradeCarsWidget",
        }
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct OfferRules {
    /// The models to accept, in the order of `OfferKind::ALL`. `None` leaves these customers to the
    /// player.
    pub accepted: [Option<BTreeSet<u8>>; OfferKind::ALL.len()],
    /// Vehicles that are not given away
    pub locked: BTreeSet<String>,
}

impl OfferRules {
    pub fn is_active(&self) -> bool {
        self.accepted.iter().any(Option::is_some)
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Answer {
    Accepted,
    TurnedDown,
    /// Left to the player, with the reason
    Left(&'static str),
}

/// A customer who was answered.
#[derive(Clone, Debug, PartialEq)]
pub struct CarOffer {
    pub kind: OfferKind,
    pub name: String,
    /// The player's vehicle in an exchange
    pub own: String,
    /// What the player pays, or gets in an exchange
    pub price: f64,
    pub answer: Answer,
}

/// Decides by the list. `obstacle` tells why the offer cannot be accepted.
fn decide(
    model: Option<u8>,
    accepted: &BTreeSet<u8>,
    obstacle: impl FnOnce() -> Option<&'static str>,
) -> Answer {
    match model.filter(|&id| MODELS.iter().any(|model| model.id == id)) {
        None => Answer::Left("the model is unknown"),
        Some(id) if !accepted.contains(&id) => Answer::TurnedDown,
        Some(_) => obstacle().map_or(Answer::Accepted, Answer::Left),
    }
}

fn purchase_obstacle(world: &World, price: f64) -> Option<&'static str> {
    let money = extras::economy(world).and_then(|economy| economy.get::<f64>("PlayerMoney"));
    if price < 1.0 {
        Some("the price is not readable")
    } else if money.is_none_or(|money| money < price) {
        Some("not enough money")
    } else if world.is_vehicle_limit_reached() {
        Some("the vehicle limit is reached")
    } else {
        None
    }
}

fn exchange_obstacle(own: Option<Obj>, pawn: Obj, rules: &OfferRules) -> Option<&'static str> {
    let Some(own) = own else {
        return Some("your vehicle is not readable");
    };
    if own.get::<Option<Obj>>("Vehicle").flatten() == Some(pawn) {
        Some("you are sitting in your vehicle")
    } else if rules.locked.contains(&car_id(own)) {
        Some("your vehicle is locked or in use")
    } else {
        None
    }
}

/// A customer who waits for the player.
struct Client {
    obj: Obj,
    kind: OfferKind,
    talk: Obj,
    /// The vehicle of the customer
    info: Obj,
    /// The player's vehicle in an exchange
    own: Option<Obj>,
}

impl Client {
    fn read(obj: Obj) -> Option<Self> {
        let kind = OfferKind::ALL
            .into_iter()
            .find(|kind| is_waiting(obj, kind.number()))?;
        let own = || obj.get_obj("SelectedOffer")?.get_obj("VehicleInfoObject");
        Some(Self {
            obj,
            kind,
            talk: obj.get_obj("BP_NegatiationComp")?,
            info: obj
                .get_obj("CurrentVehicle")?
                .get_obj("VehicleInfoObject")?,
            own: own().filter(|_| kind == OfferKind::Exchange),
        })
    }

    fn offer(&self, world: &World, pawn: Obj, rules: &OfferRules) -> Option<CarOffer> {
        let accepted = rules.accepted[self.kind as usize].as_ref()?;
        let name = |info| car_name(world, info, &car_id(info));
        let price = match self.kind {
            OfferKind::Sale => self.talk.get("ClientsCarPrice").unwrap_or(0.0),
            OfferKind::Exchange => 0.0, // known once the talk has started
        };
        let answer = decide(model_of(self.info), accepted, || match self.kind {
            OfferKind::Sale => purchase_obstacle(world, price),
            OfferKind::Exchange => exchange_obstacle(self.own, pawn, rules),
        });
        Some(CarOffer {
            kind: self.kind,
            name: name(self.info),
            own: self.own.map(name).unwrap_or_default(),
            price,
            answer,
        })
    }

    /// Opens the window of the game and answers within the same frame. Returns false if that did
    /// not work.
    fn answer(&self, controller: Obj, offer: &mut CarOffer) -> bool {
        let view = view_target(controller);
        open_talk(controller, self.obj);
        let widget = self
            .talk
            .get_obj(self.kind.widget())
            .filter(|_| self.obj.get("IsInNegotiation") == Some(true));
        let Some(widget) = widget else {
            return false;
        };
        let mut is_readable = true;
        if self.kind == OfferKind::Exchange {
            let cash = self.talk.get::<f64>("NpcOffer");
            is_readable = cash.is_some();
            offer.price = cash.unwrap_or(0.0);
        }
        let accept = is_readable && offer.answer == Answer::Accepted;
        close_talk(controller, self.talk, self.kind.widget(), widget, accept);
        restore_view(controller, view);
        is_readable && (!accept || self.info.get("PlayerOwned") == Some(true))
    }
}

/// Answers at most one customer. Does nothing while the player uses a menu, the tablet or the
/// computer.
pub fn offer_tick(world: &World, rules: &OfferRules) -> Option<CarOffer> {
    /// A customer who could not be answered is left alone for a minute.
    static FAILED: Shared<Option<(Weak, Instant)>> = Shared::new(None);
    /// The customer the player was told about, and why
    static LEFT: Shared<Option<(Weak, &'static str)>> = Shared::new(None);

    let pawn = world.player()?;
    let controller = pawn.get_obj("Controller").filter(|&pc| !is_menu_open(pc))?;
    let system = world.game_mode.get_obj("CustomerSystem")?;
    let failed = FAILED.get().filter(|(_, until)| Instant::now() < *until);
    let left = LEFT.get();
    let (client, mut offer) = system
        .living_objects("OtherClients")
        .into_iter()
        .filter(|&client| !failed.is_some_and(|(failed, _)| failed.is(client)))
        .filter_map(Client::read)
        .filter_map(|client| {
            let offer = client.offer(world, pawn, rules)?;
            Some((client, offer))
        })
        .find(|(client, offer)| match offer.answer {
            Answer::Left(reason) => {
                !left.is_some_and(|(told, why)| told.is(client.obj) && why == reason)
            }
            _ => true,
        })?;
    if let Answer::Left(reason) = offer.answer {
        LEFT.set(Some((Weak::new(client.obj), reason)));
    } else {
        FAILED.set(Some((
            Weak::new(client.obj),
            Instant::now() + Duration::from_secs(60),
        )));
        if !client.answer(controller, &mut offer) {
            log!("{:?} of {}: the talk did not work", offer.kind, offer.name);
            return None;
        }
        FAILED.set(None);
    }
    log!(
        "{:?} of {} for {:.0}: {:?}",
        offer.kind,
        offer.name,
        offer.price,
        offer.answer
    );
    Some(offer)
}

/// Reads a stored list. An empty text means all models, because nothing was chosen yet.
pub fn models_from(text: &str) -> BTreeSet<u8> {
    let all = MODELS.iter().map(|model| model.id);
    if text.is_empty() {
        return all.collect();
    }
    let chosen: BTreeSet<u8> = text.split(',').filter_map(|id| id.parse().ok()).collect();
    all.filter(|id| chosen.contains(id)).collect()
}

/// The text to store for a list.
pub fn models_text(models: &BTreeSet<u8>) -> String {
    if models.is_empty() {
        return "none".to_owned();
    }
    let ids: Vec<String> = models.iter().map(u8::to_string).collect();
    ids.join(",")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lists_are_kept() {
        let all = models_from("");
        assert_eq!(all.len(), MODELS.len());
        for models in [all, BTreeSet::new(), BTreeSet::from([0, 19, 45])] {
            let text = models_text(&models);
            assert!(text.len() < 500, "longer than a setting can be");
            assert_eq!(models_from(&text), models);
        }
        assert_eq!(models_from("19,250,x"), BTreeSet::from([19]));
    }

    #[test]
    fn decisions() {
        let accepted = BTreeSet::from([19]);
        assert_eq!(decide(Some(19), &accepted, || None), Answer::Accepted);
        assert_eq!(
            decide(Some(19), &accepted, || Some("why")),
            Answer::Left("why")
        );
        // Turning down is always possible.
        assert_eq!(
            decide(Some(0), &accepted, || Some("why")),
            Answer::TurnedDown
        );
        for model in [None, Some(250)] {
            assert!(matches!(decide(model, &accepted, || None), Answer::Left(_)));
        }
    }
}
