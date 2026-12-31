//! Is the game running, and is a save loaded? Until then, everything that needs the game is
//! disabled.

use std::cell::Cell;
use std::collections::{BTreeSet, VecDeque};
use std::time::{Duration, Instant};

use super::Ui;
use super::state::{State, is_due};
use crate::app::{is_in_game, run_on_main_within};
use crate::game::types::Snapshot;
use crate::game::world::NO_SAVE_LOADED;
use crate::lang::t;
use crate::log;

/// The game restores the vehicles first.
const SETTLE_TIME: Duration = Duration::from_secs(5);
/// Errors while the game starts are normal.
const ERROR_TIME: Duration = Duration::from_secs(30);

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Link {
    /// The window runs in `CDSTrainer.exe` and waits for the game
    NoGame,
    #[default]
    NoSave,
    Ready,
}

#[derive(Default)]
pub struct Connection {
    link: Cell<Link>,
    /// Why no save was found, and since when
    error: State<Option<(String, Instant)>>,
    loaded_since: Cell<Option<Instant>>,
    /// The last status text while waiting
    waiting: State<String>,
    next_check: Cell<Option<Instant>>,
}

impl Ui {
    pub fn is_ready(&self) -> bool {
        self.connection.link.get() == Link::Ready
    }

    /// Nothing of the last save stays in the window.
    fn forget_save(&self) {
        self.lineup.update(VecDeque::clear);
        self.current.update(|current| current.sitting = false);
        self.table.snapshot.set(Snapshot::default());
        self.fill(&BTreeSet::new());
        self.show_current();
        self.trading.balance.set(None);
        self.show_balance();
        self.set_shop_open(None);
        self.trading.offers.set(Default::default());
        self.show_deals();
        self.close_cell(false);
        self.items.list.set(None);
        self.fill_items();
    }

    pub fn set_link(&self, link: Link) {
        let is_ready = link == Link::Ready;
        if self.is_ready() && !is_ready {
            self.forget_save();
        } else if is_ready && !self.is_ready() {
            let open = run_on_main_within(Duration::from_millis(500), self.setup.is_shop_open);
            self.set_shop_open(open.flatten());
        }
        self.connection.link.set(link);
        self.connection.loaded_since.set(None);
        if is_ready {
            self.connection.error.set(None);
            self.connection.waiting.set(String::new());
        }
        let controls = &self.controls;
        let (edit, sale) = (&controls.edit, &controls.sale);
        // Everything that acts on the save. Settings stay usable, except those for the DLC.
        let buttons = [
            edit.repair_now,
            edit.teleport_now,
            edit.paint_now,
            sale.sell,
            sale.sell_front,
            sale.edit,
            sale.remove,
            sale.load,
            controls.spawn.spawn_now,
            controls.tuning.tune_now,
            controls.tuning.reset,
            controls.trade.set_money,
            controls.items.add,
            controls.trophy.add,
            controls.clock.hour_back,
            controls.clock.hour_on,
            controls.clock.to_opening,
            controls.extras.to_office,
            controls.extras.to_barn,
            controls.list.worn,
            controls.list.tick_current,
            controls.list.tick_all,
        ];
        let deals = controls
            .deals
            .iter()
            .flat_map(|deal| deal.buttons.into_iter().chain(deal.fulfill));
        buttons
            .into_iter()
            .chain(deals)
            .for_each(|button| button.enable(is_ready));
        if link == Link::NoGame {
            controls.title.diagnostics.enable(false);
            controls.title.reload.enable(false);
        }
        self.show_tuning();
    }

    fn waiting_text(&self) -> String {
        if !is_in_game() {
            return t("Waiting for Car Dealer Simulator. Start the game and the trainer connects by itself.").to_owned();
        }
        if self.connection.loaded_since.get().is_some() {
            return t("Reading vehicles …").to_owned();
        }
        match &*self.connection.error.get() {
            Some((error, since)) if since.elapsed() > ERROR_TIME => t(error).to_owned(),
            _ => t("Connected to the game. Load your save and the trainer continues by itself.")
                .to_owned(),
        }
    }

    /// The status text while waiting.
    pub fn show_waiting(&self) {
        let text = self.waiting_text();
        self.status(&text);
        self.connection.waiting.set(text);
    }

    /// Asks the game, `None` if it does not answer because it is loading.
    pub fn is_save_loaded(&self) -> Option<bool> {
        let result = run_on_main_within(Duration::from_millis(500), self.setup.check_save)?;
        let error = &self.connection.error;
        match &result {
            Err(new) if new.as_str() != NO_SAVE_LOADED => {
                if error.with(|old| old.as_ref().is_none_or(|(old, _)| old != new.as_str())) {
                    log!("{new}");
                    error.set(Some((new.as_str().to_owned(), Instant::now())));
                }
            }
            _ => error.set(None),
        }
        Some(result.is_ok())
    }

    /// Checks for a loaded save and continues once it is there.
    pub fn wait_for_save(&self) {
        let connection = &self.connection;
        if !is_in_game() || !is_due(connection.next_check.get()) {
            return;
        }
        let is_loaded = self.is_save_loaded().unwrap_or(false);
        let since = connection.loaded_since.get();
        if is_loaded && since.is_some_and(|since| since.elapsed() >= SETTLE_TIME) {
            self.apply_language();
            self.refresh(false);
            return;
        }
        connection
            .loaded_since
            .set(is_loaded.then(|| since.unwrap_or_else(Instant::now)));
        let pause = Duration::from_secs(if is_loaded { 1 } else { 3 });
        connection.next_check.set(Some(Instant::now() + pause));
        if self.waiting_text() != *connection.waiting.get() {
            self.show_waiting();
        }
    }
}
