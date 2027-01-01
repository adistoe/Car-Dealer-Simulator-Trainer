//! What the buttons, lists and fields of the window do.

use std::fs::File;
use std::io::{BufWriter, Write};
use std::time::{Duration, Instant};

use windows_sys::Win32::UI::Controls::{BST_CHECKED, EM_SETSEL};
use windows_sys::Win32::UI::Input::KeyboardAndMouse::{GetKeyState, VK_SHIFT};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    BM_GETCHECK, BN_CLICKED, BN_DOUBLECLICKED, CBN_CLOSEUP, CBN_DROPDOWN, CBN_SELCHANGE, EN_CHANGE,
    EN_KILLFOCUS, IDCANCEL, IDOK, STN_CLICKED,
};

use super::controls::id;
use super::dialog::Suggested;
use super::layout::Scope;
use super::sale_options::RANDOM;
use super::sections::{Page, TABS, tab_key};
use super::trading::{NO_TIMES, TIMES};
use super::{NOT_RESPONDING, Ui};
use crate::app::{VERSION, dir, is_in_game, request_reload, run_on_main, run_on_main_within};
use crate::game::contracts::DealChange;
use crate::game::day::Jump;
use crate::game::diagnostics::diagnose;
use crate::game::extras::extras_off;
use crate::game::items::Store;
use crate::game::spawn::MODELS;
use crate::game::trips::Goal;
use crate::jobs::{SaleMode, Task};
use crate::lang::{LANGUAGES, t};
use crate::log;
use crate::win::{Combo, Window};

const DEAL_CHANGES: [DealChange; 3] = [DealChange::DayLess, DealChange::DayMore, DealChange::New];

const ENTER: u16 = IDOK as u16;
const ESCAPE: u16 = IDCANCEL as u16;

/// The buttons that start a job
const JOB_BUTTONS: [u16; 10] = [
    id::REPAIR,
    id::SELL,
    id::SELL_FRONT,
    id::EDIT_AD,
    id::OFF_SALE,
    id::TELEPORT,
    id::PAINT,
    id::SPAWN,
    id::TUNE,
    id::RESET_TUNING,
];

/// The position in a group of controls with consecutive numbers.
fn index_in(id: u16, first: u16, count: usize) -> Option<usize> {
    id.checked_sub(first)
        .map(usize::from)
        .filter(|&index| index < count)
}

impl Ui {
    /// `event` is the notification code of the control. Returns false if there was nothing to do.
    pub fn on_command(&self, id: u16, event: u32) -> bool {
        if event == BN_DOUBLECLICKED && JOB_BUTTONS.contains(&id) {
            return false; // a double click starts only one job
        }
        self.on_group_command(id, event)
            || self.on_window_command(id, event)
            || self.on_vehicle_command(id, event)
            || self.on_tuning_command(id, event)
            || self.on_trade_command(id, event)
            || self.on_world_command(id, event)
            || self.on_other_command(id, event)
    }

    /// The controls of which there are several.
    fn on_group_command(&self, id: u16, event: u32) -> bool {
        if let Some(index) = index_in(id, id::PAGE, Page::COUNT) {
            self.on_page(Page::ALL[index]);
        } else if let Some(index) = index_in(id, id::TAB, TABS.len()) {
            self.on_tab(index);
        } else if let Some(index) = index_in(id, id::SCOPE, Scope::ALL.len()) {
            self.set_scope(Scope::ALL[index]);
        } else if let Some(index) = index_in(id, id::DEAL, usize::from(id::DEAL_END - id::DEAL)) {
            self.change_deal(index / 3, DEAL_CHANGES[index % 3]);
        } else if let Some(index) = index_in(id, id::FULFILL, 2) {
            self.fulfill_contract(index);
        } else if let Some(index) = index_in(id, id::TIMES, TIMES.len()) {
            self.on_times_typed(index, event);
        } else if let Some(index) = index_in(id, id::TIMES_STEP, 2 * TIMES.len()) {
            self.step_times(index / 2, if index % 2 == 1 { 1 } else { -1 });
        } else if let Some(index) = index_in(id, id::MODELS, self.trading.models.len()) {
            self.open_model_menu(index);
        } else if let Some(index) = index_in(id, id::STORE, 2) {
            self.choose_store([Store::Inventory, Store::Storage][index]);
        } else {
            return false;
        }
        true
    }

    /// Title bar, status bar and keys.
    fn on_window_command(&self, id: u16, event: u32) -> bool {
        match id {
            id::SHOP => self.toggle_shop(),
            id::RESET => self.reset_all(),
            id::DIAGNOSTICS => self.run_diagnostics(),
            id::RELOAD => self.reload(),
            id::LANGUAGE if event == CBN_SELCHANGE => self.change_language(),
            id::CANCEL_JOB => self.cancel_job(),
            id::STATUS if event == STN_CLICKED => self.open_page(Page::Activity),
            ENTER => self.on_enter(),
            ESCAPE => {
                for search in [
                    self.controls.list.search,
                    self.controls.items.search,
                    self.controls.activity.search,
                ] {
                    if search.has_focus() {
                        search.set_text("");
                    }
                }
            }
            _ => return false,
        }
        true
    }

    /// The vehicle table, editing, selling and creating vehicles.
    fn on_vehicle_command(&self, id: u16, event: u32) -> bool {
        let controls = &self.controls;
        let is_selected = event == CBN_SELCHANGE;
        match id {
            id::TICK => self.tick_menu(),
            id::FILTER if is_selected => self.fill(&self.ticked()),
            id::SEARCH if event == EN_CHANGE => self.fill(&self.ticked()),
            id::CLEAR => {
                self.show_all_rows();
                controls.list.search.focus();
            }
            id::TICK_ALL => {
                let state = controls.list.tick_all.send_number(BM_GETCHECK, 0, 0);
                self.tick_all(state != BST_CHECKED as isize);
            }
            id::REPAIR => self.start_repair(),
            id::TELEPORT => self.start_teleport(),
            id::PAINT => self.start_paint(),
            id::PARTS if is_selected => self.store_choice(controls.edit.parts, "Parts"),
            id::COLOR if is_selected => self.store_choice(controls.edit.color, "PaintColor"),
            id::PLACE if is_selected => {
                self.store_place(&self.places.teleport, controls.edit.place, "TeleportTarget");
            }
            id::SELL => self.start_sale(SaleMode::New),
            id::SELL_FRONT => self.sell_front(),
            id::EDIT_AD => self.start_sale(SaleMode::Edit),
            id::OFF_SALE => self.start_sale(SaleMode::Remove),
            id::LOAD_AD => self.load_ad(),
            id::RANGE => self.on_price_range(event),
            id::PRICE if event == EN_KILLFOCUS => {
                self.store_text(controls.sale.price, "SalePrice");
            }
            id::SHOW_MODEL if event == CBN_DROPDOWN => self.fill_show_models(),
            id::SHOW_MODEL | id::SHOW_ORDER | id::SHOW_COLOR if is_selected => {
                self.store_show_options();
            }
            id::SPAWN => self.start_spawn(),
            id::BRAND | id::MODEL if is_selected => self.on_model(id == id::BRAND),
            id::NEW_COLOR if is_selected => self.store_choice(controls.spawn.color, "SpawnPaint"),
            id::NEW_PLACE if is_selected => {
                self.store_place(&self.places.spawn, controls.spawn.place, "SpawnTarget");
            }
            _ => return false,
        }
        true
    }

    fn on_tuning_command(&self, id: u16, event: u32) -> bool {
        let tuning = &self.controls.tuning;
        let is_selected = event == CBN_SELCHANGE;
        match id {
            id::TUNING_KIND if is_selected => {
                self.store_choice(tuning.kind, "TuningKind");
                tuning.part.select(0);
                self.fill_tuning_parts();
                self.store_choice(tuning.part, "TuningPart");
            }
            id::TUNING_PART if is_selected => self.store_choice(tuning.part, "TuningPart"),
            id::TUNING_COLOR if is_selected => self.store_choice(tuning.color, "TuningColor"),
            id::TUNE => self.start_tuning(),
            id::RESET_TUNING => self.start_tuning_reset(),
            id::TUNING_ORDERS if is_selected => {
                self.store_choice(tuning.orders, "TuningOrders");
                self.redraw_heads();
            }
            _ => return false,
        }
        true
    }

    fn on_trade_command(&self, id: u16, event: u32) -> bool {
        let trade = &self.controls.trade;
        match id {
            id::TALK if event == CBN_SELCHANGE => self.store_choice(trade.talk, "Negotiation"),
            id::HAGGLING if event == CBN_SELCHANGE => {
                self.save_settings();
                self.show_sell_hint();
            }
            id::MINIMUM if event == EN_CHANGE => {
                self.poll.typed_at.set(Some(Instant::now()));
            }
            id::MONEY if event == EN_KILLFOCUS => self.store_text(trade.money, "Amount"),
            id::SET_MONEY => self.change_balance(),
            _ => return false,
        }
        true
    }

    /// The clock, teleports of the player and trophies.
    fn on_world_command(&self, id: u16, event: u32) -> bool {
        let trophy = &self.controls.trophy;
        let is_selected = event == CBN_SELCHANGE;
        match id {
            id::HOUR_BACK => self.change_time(Jump::Back),
            id::HOUR_ON => self.change_time(Jump::Forward),
            id::TO_OPENING => self.change_time(Jump::Opening),
            id::TO_BARN => self.teleport_player(Goal::Barn),
            id::TO_OFFICE => self.teleport_player(Goal::Office),
            id::ADD_TROPHY => self.add_chosen_trophy(),
            id::TROPHY_MODEL if is_selected => self.store_choice(trophy.model, "TrophyChoice"),
            id::TROPHY_COLOR if is_selected => self.store_choice(trophy.color, "TrophyColor"),
            id::TROPHY_KIND if is_selected => self.store_choice(trophy.kind, "TrophyKind"),
            _ => return false,
        }
        true
    }

    /// Options, items and the sale queue.
    fn on_other_command(&self, id: u16, event: u32) -> bool {
        match id {
            id::OPTION if event == BN_CLICKED => self.save_settings(),
            id::EVENT_FILTER if event == CBN_SELCHANGE => self.fill_events(),
            id::EVENT_SEARCH if event == EN_CHANGE => self.fill_events(),
            id::EVENT_CLEAR => self.show_all_events(),
            id::ITEM_SEARCH if event == EN_CHANGE => self.search_items(),
            id::ITEM_CLEAR => {
                let search = self.controls.items.search;
                search.set_text("");
                search.focus();
            }
            id::NEW_KIND if event == CBN_SELCHANGE => self.choose_new_kind(),
            id::ADD_ITEM => self.add_item(),
            id::PAUSE_ALL => self.pause_all(!self.all_paused.get()),
            id::QUEUE_PAUSE => {
                let is_paused = !self.queue.with(|queue| queue.paused);
                self.pause_queue(is_paused);
                self.status(t(if is_paused {
                    "The sale queue is paused."
                } else {
                    "The sale queue continues."
                }));
            }
            _ => return false,
        }
        true
    }

    fn store_choice(&self, combo: Combo, key: &str) {
        self.settings.set(key, combo.selected().unwrap_or(0));
    }

    fn store_text(&self, field: Window, key: &str) {
        self.settings.set(key, field.text());
    }

    /// Whether the click was on a pin or with Shift.
    fn is_pin_click(&self) -> bool {
        // SAFETY: Has no requirements.
        let is_shift_down = unsafe { GetKeyState(VK_SHIFT.into()) < 0 };
        self.layout.on_pin.take() || is_shift_down
    }

    /// A click on a page opens it. With Shift or on the pin, it stays open next to others.
    fn on_page(&self, page: Page) {
        if self.is_pin_click() {
            self.toggle_pin(page);
        } else {
            self.open_page(page);
        }
    }

    /// Shows the page instead of the last one. Pinned pages stay.
    fn open_page(&self, page: Page) {
        if self.layout.page.get() != page {
            self.close_cell(false);
            self.layout.page.set(page);
            self.settings.set("Page", page as usize);
            self.arrange();
            self.redraw_heads();
        }
        self.scroll_to_page(page);
    }

    fn toggle_pin(&self, page: Page) {
        self.close_cell(false);
        let is_pinned = !self.layout.is_pinned(page);
        self.layout.pinned[page as usize].set(is_pinned);
        self.settings.set_flag(&page.key(), is_pinned);
        self.arrange();
        self.redraw_heads();
    }

    /// Works like a click on a page.
    fn on_tab(&self, index: usize) {
        if self.is_pin_click() {
            let is_pinned = !self.layout.pinned_tabs[index].get();
            self.layout.pinned_tabs[index].set(is_pinned);
            self.settings.set_flag(&tab_key(index), is_pinned);
        } else {
            self.layout.tab.set(TABS[index].0);
            self.settings.set("Tab", index);
        }
        self.arrange();
        for tab in self.controls.list.tabs {
            tab.invalidate();
        }
    }

    /// Goes to the search of the items or the events if only they are visible, otherwise to that of
    /// the vehicles.
    pub fn find(&self) {
        let is_visible = |page| self.layout.is_visible(page);
        let only = |page| is_visible(page) && !is_visible(Page::Vehicles);
        let search = if only(Page::Inventory) {
            self.controls.items.search
        } else if only(Page::Activity) {
            self.controls.activity.search
        } else {
            self.open_page(Page::Vehicles);
            self.controls.list.search
        };
        search.focus();
        search.send_number(EM_SETSEL, 0, -1);
    }

    /// Switches every option off, so that the game behaves as without the mod. What was already
    /// changed in the save stays.
    fn reset_all(&self) {
        let question = t(
            "Switch off all options, so that the game runs as without the mod?\n\nVehicles that were already repaired, painted or moved, the balance and changed contracts stay as they are.",
        );
        if !self.ask(t("Reset all"), question, Suggested::Yes) {
            return;
        }
        let controls = &self.controls;
        let (edit, extras, trade) = (&controls.edit, &controls.extras, &controls.trade);
        for check in [
            extras.odometer,
            extras.endless_fuel,
            extras.strong_wash,
            extras.full_speed,
            controls.hold,
            controls.force,
            controls.force_pawn,
            extras.tablet,
            extras.trucks,
            extras.safes,
            extras.lockpicks,
            extras.unlock,
            extras.map_click,
            extras.tireless,
            extras.repair_machine,
            extras.win_races,
            extras.instant_win,
            extras.freeze,
            trade.sell_on_site,
            trade.sell_online,
            trade.buy_cars,
            trade.exchange_cars,
            controls.show.keep_full,
            edit.photos,
            edit.mileage,
        ] {
            check.set_checked(false);
        }
        for check in [edit.wash, edit.body, edit.repair, edit.plates, edit.fuel] {
            check.set_checked(true);
        }
        for (row, number) in extras.times.iter().zip(NO_TIMES) {
            row.field.set_text(&number.to_string());
        }
        self.trading.times.set(NO_TIMES);
        self.poll.typed_at.set(None);
        controls.tuning.orders.select(0);
        self.settings.set("TuningOrders", 0);
        trade.talk.select(0);
        self.settings.set("Negotiation", 0);
        edit.parts.select(0);
        self.settings.set("Parts", 0);
        if self.queue.with(|queue| !queue.places.is_empty()) {
            self.pause_queue(true);
        }
        self.save_settings();
        let is_done = !is_in_game() || run_on_main(extras_off).is_some();
        log!(
            "All options reset{}",
            if is_done {
                ""
            } else {
                " (game not responding)"
            }
        );
        self.status(t(if is_done {
            "All options are off. The game runs as without the mod."
        } else {
            "All options are off. The game is not responding right now and takes this over later."
        }));
    }

    fn run_diagnostics(&self) {
        let path = dir().unwrap_or_default().join("CDSTrainer-Diagnostics.txt");
        let Ok(file) = File::create(path) else {
            self.status(t("The diagnostics file cannot be written."));
            return;
        };
        let mut file = BufWriter::new(file);
        let answer = run_on_main_within(Duration::from_secs(30), || {
            writeln!(file, "Car Dealer Simulator Trainer {VERSION}")?;
            diagnose(&mut file)?;
            file.flush()
        });
        self.status(t(match answer {
            Some(Ok(())) => "Diagnostics saved: CDSTrainer-Diagnostics.txt (in the trainer folder)",
            Some(Err(_)) => "The diagnostics file cannot be written.",
            None => NOT_RESPONDING,
        }));
    }

    fn change_language(&self) {
        let selected = self.controls.title.language.selected().unwrap_or(0);
        let language = selected
            .checked_sub(1)
            .and_then(|index| LANGUAGES.get(index));
        self.settings.set(
            "Language",
            language.map_or("auto", |language| language.code),
        );
        self.apply_language();
        self.refresh(false);
    }

    /// Reloads the mod, after the running and lined up jobs.
    fn reload(&self) {
        self.reload_after.set(true);
        self.show_reload(true);
        self.status(t("The mod reloads as soon as the jobs are done."));
        self.reload_when_done();
    }

    pub fn show_reload(&self, is_waiting: bool) {
        let button = self.controls.title.reload;
        button.set_text(t(if is_waiting {
            "Reloading …"
        } else {
            "Reload"
        }));
        if is_waiting {
            button.enable(false);
        }
        button.invalidate();
    }

    /// Paused jobs never end by themselves, so it asks before they are lost.
    pub fn reload_when_done(&self) {
        let is_working = self.is_busy() && !self.run.with(|run| run.on_hold);
        if !self.reload_after.get() || is_working || self.has_next_job() {
            return;
        }
        self.reload_after.set(false);
        let has_paused = self.is_busy() || !self.lineup.with(|jobs| jobs.is_empty());
        let question = t("Paused jobs are lost when the mod reloads. Reload anyway?");
        if has_paused && !self.ask(t("Reload"), question, Suggested::Yes) {
            self.show_reload(false);
            self.controls.title.reload.enable(true);
            self.status("");
            return;
        }
        self.status(t("Reloading mod …"));
        request_reload();
    }

    fn cancel_job(&self) {
        let Some(job) = self.run.with(|run| run.job.clone()) else {
            return;
        };
        if matches!(&job.task, Task::Sale(sale) if sale.automatic) {
            self.pause_queue(true); // otherwise the queue would start again at once
        }
        self.finish("Cancelled");
    }

    fn on_enter(&self) {
        if !self.is_ready() {
            return;
        }
        if self.controls.trade.money.has_focus() {
            self.change_balance();
        }
    }

    /// Moving an open list would disturb it, so the window is arranged once it is closed.
    fn on_price_range(&self, event: u32) {
        let range = self.controls.ads.range;
        let is_selected = event == CBN_SELCHANGE;
        if is_selected {
            self.store_choice(range, "SaleRange");
        }
        if event == CBN_CLOSEUP || (is_selected && !range.is_open()) {
            self.arrange();
        }
    }

    fn on_model(&self, is_new_brand: bool) {
        if is_new_brand {
            self.fill_models(None);
        }
        let model = self
            .spawn_model()
            .map_or(RANDOM, |model| MODELS[model].name);
        self.settings
            .set("SpawnBrand", self.spawn_brand().unwrap_or(RANDOM));
        self.settings.set("SpawnModel", model);
    }

    fn on_times_typed(&self, index: usize, event: u32) {
        self.poll.typed_at.set(Some(Instant::now()));
        if event == EN_KILLFOCUS {
            let field = self.controls.extras.times[index].field;
            // An empty field or a number that is too low becomes the lowest number.
            field.update_text(&TIMES[index].read(field).to_string());
            self.save_settings();
        }
    }

    fn step_times(&self, index: usize, change: i32) {
        let field = self.controls.extras.times[index].field;
        let times = &TIMES[index];
        let number = (times.read(field) + change * times.step).clamp(times.least, times.most);
        field.set_text(&number.to_string());
        let mut all = self.trading.times.get();
        all[index] = number;
        self.trading.times.set(all);
        self.save_settings();
    }
}
