//! The controls of the window. The order of their creation decides where the Tab key goes next.

use std::collections::BTreeSet;
use std::ptr::null;

use trainer_common::wide::wide;
use windows_sys::Win32::Foundation::HINSTANCE;
use windows_sys::Win32::System::SystemServices::{
    SS_ENDELLIPSIS, SS_LEFT, SS_NOPREFIX, SS_NOTIFY, SS_OWNERDRAW,
};
use windows_sys::Win32::UI::Controls::{
    EM_SETLIMITTEXT, LVCFMT_CENTER, LVCFMT_LEFT, LVCFMT_RIGHT, LVS_EX_CHECKBOXES,
    LVS_EX_DOUBLEBUFFER, LVS_EX_FULLROWSELECT, LVS_EX_HEADERDRAGDROP, LVS_EX_INFOTIP,
    LVS_EX_LABELTIP, LVS_NOSORTHEADER, LVS_REPORT, LVS_SHOWSELALWAYS, LVS_SINGLESEL,
    PROGRESS_CLASSW, WC_COMBOBOXW, WC_LISTVIEWW,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    BS_3STATE, BS_AUTOCHECKBOX, BS_OWNERDRAW, CBS_DROPDOWNLIST, CBS_HASSTRINGS, CBS_OWNERDRAWFIXED,
    CreateWindowExW, ES_AUTOHSCROLL, ES_CENTER, ES_NUMBER, ES_RIGHT, GWL_STYLE, GetWindowLongPtrW,
    SetWindowLongPtrW, WS_CHILD, WS_CLIPCHILDREN, WS_CLIPSIBLINGS, WS_TABSTOP, WS_VISIBLE,
    WS_VSCROLL,
};
use windows_sys::core::{PCWSTR, w};

use super::drawing::{on_activity_header, on_button, on_header, on_progress, on_status};
use super::fields::{on_combo, on_field, on_open_list, set_combo_height};
use super::items::{ItemColumn, on_items};
use super::rows::on_table_head;
use super::sections::{Page, Section, TABS};
use super::table::{Column, on_vehicles, saved_widths};
use super::theme::{self, Theme};
use super::trading::{DEAL_NAMES, TIMES, times_of};
use crate::app::VERSION;
use crate::game::contracts::Deal;
use crate::settings::Settings;
use crate::win::common_controls::{DarkLook, set_row_height, subclass, use_dark_look};
use crate::win::tooltip::Tooltip;
use crate::win::{Combo, List, Window};

/// The numbers of the controls that send commands.
pub mod id {
    use crate::game::contracts::Deal;
    use crate::ui::model_menu::MODEL_KEYS;
    use crate::ui::sections::Page;

    pub const NONE: u16 = 0;
    pub const SPAWN: u16 = 60;
    pub const BRAND: u16 = 61;
    pub const MODEL: u16 = 62;
    pub const NEW_COLOR: u16 = 63;
    pub const NEW_PLACE: u16 = 64;
    pub const VEHICLES: u16 = 100;
    pub const DIAGNOSTICS: u16 = 101;
    pub const RELOAD: u16 = 102;
    pub const REPAIR: u16 = 103;
    pub const TELEPORT: u16 = 104;
    pub const PLACE: u16 = 105;
    pub const PARTS: u16 = 106;
    pub const CANCEL_JOB: u16 = 107;
    pub const LANGUAGE: u16 = 108;
    pub const HAGGLING: u16 = 109;
    pub const TALK: u16 = 110;
    pub const MONEY: u16 = 111;
    pub const SET_MONEY: u16 = 112;
    pub const COLOR: u16 = 113;
    pub const PAINT: u16 = 114;
    pub const TICK_ALL: u16 = 115;
    pub const RESET: u16 = 116;
    pub const SEARCH: u16 = 117;
    pub const CLEAR: u16 = 118;
    pub const SELL: u16 = 119;
    /// A check box that is only stored
    pub const OPTION: u16 = 120;
    pub const RANGE: u16 = 121;
    pub const EDIT_AD: u16 = 122;
    pub const OFF_SALE: u16 = 123;
    pub const LOAD_AD: u16 = 124;
    pub const PRICE: u16 = 125;
    /// Opens the menu that ticks vehicles
    pub const TICK: u16 = 126;
    pub const FILTER: u16 = 128;
    pub const MINIMUM: u16 = 129;
    pub const ITEMS: u16 = 130;
    pub const ITEM_SEARCH: u16 = 131;
    pub const NEW_KIND: u16 = 132;
    pub const NEW_ITEM: u16 = 133;
    pub const ADD_ITEM: u16 = 134;
    pub const SHOW_ORDER: u16 = 135;
    pub const SHOW_MODEL: u16 = 136;
    pub const SHOW_COLOR: u16 = 137;
    pub const ACTIVITY: u16 = 138;
    pub const LOG: u16 = 139;
    pub const QUEUE_PAUSE: u16 = 142;
    pub const SHOP: u16 = 143;
    pub const PAUSE_ALL: u16 = 144;
    pub const TUNING_KIND: u16 = 146;
    pub const TUNING_PART: u16 = 147;
    pub const TUNE: u16 = 148;
    pub const RESET_TUNING: u16 = 149;
    pub const TUNING_ORDERS: u16 = 150;
    pub const STATUS: u16 = 151;
    pub const TUNING_COLOR: u16 = 152;
    pub const HOUR_BACK: u16 = 153;
    pub const HOUR_ON: u16 = 154;
    pub const TO_OPENING: u16 = 155;
    pub const TO_BARN: u16 = 156;
    pub const ADD_TROPHY: u16 = 157;
    pub const TROPHY_MODEL: u16 = 158;
    pub const TROPHY_COLOR: u16 = 159;
    pub const TROPHY_KIND: u16 = 160;
    pub const ITEM_CLEAR: u16 = 161;
    pub const TO_OFFICE: u16 = 162;
    pub const SELL_FRONT: u16 = 163;
    pub const EVENT_SEARCH: u16 = 164;
    pub const EVENT_CLEAR: u16 = 165;
    pub const EVENT_FILTER: u16 = 166;

    // The first of several controls of the same kind
    /// Less, more and new for each offer
    pub const DEAL: u16 = 220;
    pub const DEAL_END: u16 = DEAL + 3 * Deal::COUNT as u16;
    pub const FULFILL: u16 = 236;
    pub const SCOPE: u16 = 240;
    pub const STORE: u16 = 260;
    /// The lists of the models to accept from customers
    pub const MODELS: u16 = 270;
    pub const TIMES: u16 = 300;
    /// Minus and plus of each number field
    pub const TIMES_STEP: u16 = 350;
    pub const PAGE: u16 = 400;
    pub const TAB: u16 = 420;

    // The ranges must not overlap.
    const _: () = {
        assert!(DEAL_END <= FULFILL);
        assert!(MODELS + MODEL_KEYS.len() as u16 <= TIMES);
        assert!(TIMES + TIMES_COUNT <= TIMES_STEP);
        assert!(TIMES_STEP + 2 * TIMES_COUNT <= PAGE);
        assert!(PAGE + Page::COUNT as u16 <= TAB);
    };
    const TIMES_COUNT: u16 = super::TIMES.len() as u16;
}

/// Controls that are treated alike.
#[derive(Default)]
pub struct Groups {
    /// The controls of each section, hidden along with it
    pub sections: [Vec<Window>; Section::COUNT],
    /// Texts and buttons on the window background
    pub on_background: BTreeSet<Window>,
    pub on_sidebar: BTreeSet<Window>,
    /// Icons that show their text when the mouse rests on them
    pub hints: Vec<(Window, Tooltip)>,
    pub fields: BTreeSet<Window>,
    /// Tables inside a card with their headers, and the buttons of a choice
    pub wells: BTreeSet<Window>,
    /// The options, drawn as switches
    pub checks: BTreeSet<Window>,
    /// Texts in gray
    pub muted: BTreeSet<Window>,
    /// Their texts follow the selected language
    pub translated: Vec<(Window, &'static str)>,
}

/// The sidebar, and the controls of the settings page.
pub struct TitleBar {
    pub title: Window,
    pub version: Window,
    /// Whether the shop is open
    pub shop: Window,
    /// The pages, in the order of `Page::ALL`
    pub nav: [Window; Page::COUNT],
    /// Explain the pins
    pub nav_tips: [Tooltip; Page::COUNT],
    pub language_label: Window,
    pub language: Combo,
    pub reset_label: Window,
    pub reset: Window,
    pub reload_label: Window,
    pub reload: Window,
    pub diagnostics_label: Window,
    pub diagnostics: Window,
}

/// The vehicle table and the row above it.
pub struct ListControls {
    pub count: Window,
    pub search: Window,
    pub clear: Window,
    pub filter: Combo,
    /// Opens a menu that ticks vehicles
    pub tick: Window,
    pub table: List,
    /// The whole status of a vehicle
    pub state_tip: Tooltip,
    /// How to lock a vehicle and to sort
    pub legend: Window,
    pub scope_label: Window,
    /// The options for the vehicles, in the order of `TABS`
    pub tabs: [Window; TABS.len()],
    pub tab_tips: [Tooltip; TABS.len()],
    /// Which vehicles the tabs use, in the order of `Scope::ALL`
    pub scope: [Window; 3],
    /// Free spaces; an area that is not loaded keeps its last known numbers in gray
    pub spaces: Window,
    /// The check box in the table header
    pub tick_all: Window,
}

pub struct EditControls {
    pub wash: Window,
    pub repair: Window,
    pub body: Window,
    pub fuel: Window,
    pub plates: Window,
    pub mileage: Window,
    pub parts_label: Window,
    pub parts: Combo,
    pub photos: Window,
    pub repair_now: Window,
    pub place_label: Window,
    pub place: Combo,
    pub teleport_now: Window,
    pub color_label: Window,
    pub color: Combo,
    pub color_note: Window,
    pub paint_now: Window,
}

pub struct TradeControls {
    pub talk_label: Window,
    /// The negotiation range
    pub talk: Combo,
    pub buying: Window,
    pub selling: Window,
    pub talk_hint: Window,
    pub sell_on_site: Window,
    pub sell_online: Window,
    pub haggling_label: Window,
    pub haggling: Combo,
    pub minimum_label: Window,
    pub minimum: Window,
    pub sell_hint: Window,
    pub buy_cars: Window,
    pub exchange_cars: Window,
    /// Open the lists of the models to accept, in the order of `OfferKind::ALL`
    pub models: [Window; 2],
    pub model_labels: [Window; 2],
    pub offer_hint: Window,
    pub balance: Window,
    /// The new balance
    pub money: Window,
    pub set_money: Window,
}

pub struct DealControls {
    pub name: Window,
    pub time: Window,
    /// Less, more and new
    pub buttons: [Window; 3],
    /// Hands over vehicles, only for the contracts of the wholesaler
    pub fulfill: Option<Window>,
}

/// The ad of a vehicle.
pub struct AdControls {
    pub hint: Window,
    pub range_label: Window,
    pub range: Combo,
    pub fixed: Window,
    pub leasing: Window,
    pub online: Window,
    pub warranty: Window,
}

pub struct ShowroomControls {
    pub keep_full: Window,
    pub order_label: Window,
    pub model_label: Window,
    pub color_label: Window,
    pub order: Combo,
    pub model: Combo,
    pub color: Combo,
}

pub struct SaleButtons {
    pub ad_label: Window,
    pub front_label: Window,
    pub price_label: Window,
    pub price: Window,
    pub sell: Window,
    /// Everything on the front parking
    pub sell_front: Window,
    pub edit: Window,
    pub remove: Window,
    pub load: Window,
}

pub struct SpawnControls {
    pub hint: Window,
    pub brand_label: Window,
    pub model_label: Window,
    pub color_label: Window,
    pub place_label: Window,
    pub brand: Combo,
    pub model: Combo,
    pub color: Combo,
    pub place: Combo,
    pub spawn_now: Window,
}

pub struct TuningControls {
    pub parts_hint: Window,
    pub kind_label: Window,
    pub part_label: Window,
    pub color_label: Window,
    pub reset_label: Window,
    /// Everything, or one kind of parts
    pub kind: Combo,
    /// The parts of that kind
    pub part: Combo,
    /// Keep, random, or one of `COLORS`
    pub color: Combo,
    pub tune_now: Window,
    pub reset: Window,
    pub orders_label: Window,
    /// What to do with customers, in the order of `OrderMode::ALL`
    pub orders: Combo,
    pub orders_hint: Window,
}

/// A number field with minus and plus.
pub struct TimesControls {
    pub label: Window,
    pub sign: Window,
    pub minus: Window,
    pub field: Window,
    pub plus: Window,
}

/// The options of the sections for the player, the business and driving.
pub struct ExtraControls {
    pub hint: Window,
    pub trucks: Window,
    pub tablet: Window,
    pub endless_fuel: Window,
    pub strong_wash: Window,
    pub full_speed: Window,
    pub odometer: Window,
    pub safes: Window,
    pub lockpicks: Window,
    pub unlock: Window,
    pub tireless: Window,
    pub repair_machine: Window,
    pub win_races: Window,
    pub instant_win: Window,
    pub freeze: Window,
    pub map_click: Window,
    pub trip_label: Window,
    pub to_office: Window,
    pub to_barn: Window,
    /// In the order of `TIMES`
    pub times: Vec<TimesControls>,
}

/// The clock of the game.
pub struct ClockControls {
    pub label: Window,
    pub hour_back: Window,
    pub hour_on: Window,
    pub to_opening: Window,
}

/// A new trophy, below the items.
pub struct TrophyControls {
    pub model_label: Window,
    pub color_label: Window,
    pub kind_label: Window,
    /// "All missing", then `MODELS`
    pub model: Combo,
    /// One of `COLORS`
    pub color: Combo,
    /// In the order of `TrophyKind::ALL`
    pub kind: Combo,
    pub add: Window,
    pub hint: Window,
}

pub struct ItemControls {
    /// Inventory and storage
    pub stores: [Window; 2],
    pub search: Window,
    pub clear: Window,
    pub count: Window,
    pub hint: Window,
    pub table: List,
    pub kind_label: Window,
    pub item_label: Window,
    pub number_label: Window,
    pub condition_label: Window,
    pub kind: Combo,
    pub item: Combo,
    pub number: Window,
    pub condition: Window,
    pub add: Window,
}

pub struct ActivityControls {
    pub table: List,
    /// Search, its clear button and filter for the log
    pub search: Window,
    pub clear: Window,
    pub filter: Combo,
    pub log: List,
    /// Both in the header of the table
    pub pause: Window,
    pub pause_all: Window,
}

pub struct StatusBar {
    /// Opens the activity section with a click
    pub status: Window,
    pub status_tip: Tooltip,
    pub progress: Window,
    pub cancel: Window,
}

pub struct Controls {
    pub title: TitleBar,
    pub list: ListControls,
    /// The titles of the pages
    pub heads: [Window; Page::COUNT],
    /// The titles above the cards
    pub titles: [Option<Window>; Section::COUNT],
    pub edit: EditControls,
    pub trade: TradeControls,
    pub deals: [DealControls; Deal::COUNT],
    /// Open offers do not run out
    pub hold: Window,
    /// Fulfill contracts although vehicles are missing
    pub force: Window,
    /// The pawn shop accepts everything
    pub force_pawn: Window,
    pub ads: AdControls,
    pub show: ShowroomControls,
    pub sale: SaleButtons,
    pub spawn: SpawnControls,
    pub tuning: TuningControls,
    pub extras: ExtraControls,
    pub clock: ClockControls,
    pub trophy: TrophyControls,
    pub items: ItemControls,
    pub activity: ActivityControls,
    pub bar: StatusBar,
    pub groups: Groups,
}

/// Keeps a window from painting over the controls in it.
fn clip_children(window: Window) {
    // SAFETY: Works with any handle.
    unsafe {
        let style = GetWindowLongPtrW(window.0, GWL_STYLE) | WS_CLIPCHILDREN as isize;
        SetWindowLongPtrW(window.0, GWL_STYLE, style);
    }
}

/// Creates a child window.
#[expect(clippy::too_many_arguments, reason = "all of them are needed")]
pub fn create_child(
    class: PCWSTR,
    text: &str,
    style: u32,
    ex_style: u32,
    (x, y, width, height): (i32, i32, i32, i32),
    parent: Window,
    id: u16,
    instance: HINSTANCE,
) -> Window {
    let text = wide(text);
    let style = WS_CHILD | WS_VISIBLE | style;
    let menu = usize::from(id) as *mut std::ffi::c_void;
    // SAFETY: The texts are zero-terminated and the parent exists.
    Window(unsafe {
        CreateWindowExW(
            ex_style,
            class,
            text.as_ptr(),
            style,
            x,
            y,
            width,
            height,
            parent.0,
            menu,
            instance,
            null(),
        )
    })
}

/// Creates the controls. Their places come from the layout.
struct Builder<'a> {
    parent: Window,
    instance: HINSTANCE,
    theme: &'a Theme,
    settings: &'a Settings,
    /// The section that new controls belong to
    section: Option<Section>,
    groups: Groups,
}

impl Builder<'_> {
    fn control(&mut self, class: PCWSTR, text: &str, style: u32, ex_style: u32, id: u16) -> Window {
        let style = style | WS_CLIPSIBLINGS;
        let place = (0, 0, 10, 10);
        let control = create_child(
            class,
            text,
            style,
            ex_style,
            place,
            self.parent,
            id,
            self.instance,
        );
        control.set_font(self.theme.font.as_font());
        if let Some(section) = self.section {
            self.groups.sections[section as usize].push(control);
        }
        control
    }

    fn translated(&mut self, control: Window, text: &'static str) -> Window {
        self.groups.translated.push((control, text));
        control
    }

    fn muted(&mut self, control: Window) -> Window {
        self.groups.muted.insert(control);
        control
    }

    fn on_background(&mut self, control: Window) -> Window {
        self.groups.on_background.insert(control);
        control
    }

    /// A text that is not translated.
    fn text(&mut self, text: &str, style: u32) -> Window {
        self.control(w!("STATIC"), text, style | SS_NOPREFIX, 0, id::NONE)
    }

    fn label(&mut self, text: &'static str) -> Window {
        self.styled_label(text, SS_ENDELLIPSIS)
    }

    fn styled_label(&mut self, text: &'static str, style: u32) -> Window {
        let label = self.text("", style);
        self.translated(label, text)
    }

    /// An icon that shows an explanation when the mouse rests on it.
    fn hint(&mut self, text: &'static str) -> Window {
        let hint = self.plain_hint();
        self.translated(hint, text)
    }

    /// One whose text is not translated.
    fn plain_hint(&mut self) -> Window {
        let hint = self.text("", SS_OWNERDRAW | SS_NOTIFY);
        self.groups.hints.push((
            hint,
            Tooltip::wrapped(hint, self.instance, self.theme.scale(360)),
        ));
        hint
    }

    /// One next to the title of a card.
    fn title_hint(&mut self, text: &'static str) -> Window {
        let hint = self.hint(text);
        self.on_background(hint)
    }

    /// The title above the card of a section.
    fn card_title(&mut self, section: Section) -> Option<Window> {
        let text = section.title();
        if text.is_empty() {
            return None;
        }
        self.section = Some(section);
        let title = self.styled_label(text, SS_LEFT);
        self.muted(title);
        Some(self.on_background(title))
    }

    fn check(&mut self, text: &'static str) -> Window {
        let style = BS_AUTOCHECKBOX as u32 | WS_TABSTOP;
        let check = self.control(w!("BUTTON"), "", style, 0, id::OPTION);
        self.groups.checks.insert(check);
        self.translated(check, text)
    }

    /// A button whose text is not translated.
    fn plain_button(&mut self, text: &str, id: u16) -> Window {
        let button = self.control(w!("BUTTON"), text, BS_OWNERDRAW as u32 | WS_TABSTOP, 0, id);
        subclass(button, on_button);
        button
    }

    fn button(&mut self, text: &'static str, id: u16) -> Window {
        let button = self.plain_button("", id);
        self.translated(button, text)
    }

    fn on_sidebar(&mut self, control: Window) -> Window {
        self.groups.on_sidebar.insert(control);
        control
    }

    /// A button of a choice lies on a darker area.
    fn choice(&mut self, button: Window) -> Window {
        self.groups.wells.insert(button);
        button
    }

    fn combo(&mut self, id: u16) -> Combo {
        let style = (CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS) as u32
            | WS_VSCROLL
            | WS_TABSTOP;
        let combo = self.control(WC_COMBOBOXW, "", style, 0, id);
        use_dark_look(combo, DarkLook::Field);
        set_combo_height(combo, self.theme);
        subclass(combo, on_combo);
        if let Some(list) = Combo(combo).open_part() {
            list.set_partner(combo);
            subclass(list, on_open_list);
        }
        Combo(combo)
    }

    fn edit(&mut self, text: &str, style: i32, id: u16, longest: usize) -> Window {
        let style = style as u32 | WS_TABSTOP;
        let edit = self.control(w!("EDIT"), text, style, 0, id);
        self.groups.fields.insert(edit);
        subclass(edit, on_field);
        edit.send_number(EM_SETLIMITTEXT, longest, 0);
        edit
    }

    fn table(&mut self, style: u32, ex_style: u32, id: u16) -> List {
        let table = List(self.control(WC_LISTVIEWW, "", LVS_REPORT | WS_TABSTOP | style, 0, id));
        use_dark_look(*table, DarkLook::Explorer);
        let is_well = id != id::VEHICLES;
        table.set_colors(theme::TEXT, if is_well { theme::WELL } else { theme::CARD });
        if is_well {
            self.groups.wells.extend([*table, table.header()]);
        }
        set_row_height(table, self.theme.scale(23));
        table.set_extended_style(ex_style | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        subclass(table.header(), on_table_head);
        table
    }

    fn title_bar(&mut self, side: Window) -> TitleBar {
        let content = std::mem::replace(&mut self.parent, side);
        let title = self.text(super::NAME, SS_LEFT);
        title.set_font(self.theme.section.as_font());
        self.on_sidebar(title);
        let version = self.text(&format!("Trainer {VERSION}"), SS_LEFT);
        self.on_sidebar(version);
        self.muted(version);
        let shop = self.plain_button("", id::SHOP);
        self.on_sidebar(shop);
        let nav = Page::ALL.map(|page| {
            let button = self.button(page.title(), id::PAGE + page as u16);
            self.on_sidebar(button)
        });
        self.parent = content;
        self.section = Some(Section::Settings);
        let bar = TitleBar {
            title,
            version,
            shop,
            nav,
            nav_tips: nav.map(|button| Tooltip::new(button, self.instance)),
            language_label: self.label("Language:"),
            language: self.combo(id::LANGUAGE),
            reset_label: self.label("Switch off all options"),
            reset: self.button("Reset all", id::RESET),
            reload_label: self.label("Restart the trainer"),
            reload: self.button("Reload", id::RELOAD),
            diagnostics_label: self.label("Write a file for problem reports"),
            diagnostics: self.button("Diagnostics", id::DIAGNOSTICS),
        };
        self.section = None;
        bar
    }

    fn vehicle_table(&mut self) -> ListControls {
        self.section = Some(Section::Table);
        let count = self.text("", SS_ENDELLIPSIS);
        self.muted(count);
        self.on_background(count);
        let search = self.edit("", ES_AUTOHSCROLL, id::SEARCH, 60);
        let clear = self.plain_button("×", id::CLEAR);
        let filter = self.combo(id::FILTER);
        let tick = self.button("Tick …", id::TICK);
        let ex_style = LVS_EX_CHECKBOXES | LVS_EX_HEADERDRAGDROP;
        let table = self.table(LVS_SHOWSELALWAYS, ex_style, id::VEHICLES);
        subclass(*table, on_vehicles);
        let widths = saved_widths(self.settings, self.theme);
        for (index, (column, width)) in Column::ALL.iter().zip(widths).enumerate() {
            let is_usable = (20..2000).contains(&width);
            let width = if is_usable {
                width
            } else {
                self.theme.scale(column.width())
            };
            let format = if column.is_number() {
                LVCFMT_RIGHT
            } else {
                LVCFMT_LEFT
            };
            table.insert_column(index, width, format);
        }
        let tabs: [Window; TABS.len()] = std::array::from_fn(|index| {
            let button = self.button(TABS[index].1, id::TAB + index as u16);
            self.on_background(button)
        });
        ListControls {
            count,
            search,
            clear,
            filter,
            tick,
            table,
            state_tip: Tooltip::new(*table, self.instance),
            legend: {
                let legend = self.plain_hint();
                self.on_background(legend)
            },
            tabs,
            tab_tips: tabs.map(|button| Tooltip::new(button, self.instance)),
            scope_label: {
                let label = self.label("Apply to:");
                self.muted(label);
                self.on_background(label)
            },
            scope: [0, 1, 2].map(|index| {
                let button = self.plain_button("", id::SCOPE + index);
                self.choice(button)
            }),
            spaces: self.text("", SS_OWNERDRAW),
            tick_all: self.tick_all(table),
        }
    }

    /// The box in the header that ticks all vehicles. As a child of the header it scrolls along
    /// with the table.
    fn tick_all(&mut self, table: List) -> Window {
        let header = table.header();
        clip_children(header);
        let size = self.theme.scale(14);
        let top = ((header.client_rect().bottom - size) / 2).max(0);
        let place = (self.theme.scale(6), top, size, size);
        let style = BS_3STATE as u32;
        let class = w!("BUTTON");
        let tick_all = create_child(
            class,
            "",
            style,
            0,
            place,
            header,
            id::TICK_ALL,
            self.instance,
        );
        subclass(header, on_header);
        tick_all
    }

    fn edit_controls(&mut self) -> EditControls {
        self.section = Some(Section::Repair);
        let wash = self.check("Wash and polish");
        let repair = self.check("Repair (parts, exhaust, fluids, tires)");
        let body = self.check("Bodywork and rust");
        let fuel = self.check("Fill the tank");
        let plates = self.check("Replace license plates");
        let mileage = self.check("Set mileage to 0");
        let photos = self.check("Take photos");
        let parts_label = self.label("Parts:");
        let parts = self.combo(id::PARTS);
        let repair_now = self.button("Repair now", id::REPAIR);
        self.section = Some(Section::Teleport);
        let place_label = self.label("Destination:");
        let place = self.combo(id::PLACE);
        let teleport_now = self.button("Teleport now", id::TELEPORT);
        self.section = Some(Section::Paint);
        EditControls {
            wash,
            repair,
            body,
            fuel,
            plates,
            mileage,
            photos,
            parts_label,
            parts,
            repair_now,
            place_label,
            place,
            teleport_now,
            color_label: self.label("New color:"),
            color_note: self
                .hint("Not for tuned vehicles. Special colors need a condition of 95 %."),
            color: self.combo(id::COLOR),
            paint_now: self.button("Paint now", id::PAINT),
        }
    }

    fn trade_controls(&mut self, minimum: i32) -> TradeControls {
        self.section = Some(Section::Negotiation);
        let talk_label = self.label("Range");
        let talk_hint =
            self.title_hint("Also applies online. The customer agrees within the chosen range.");
        let talk = self.combo(id::TALK);
        let buying = self.check("Buying");
        let selling = self.check("Selling");

        self.section = Some(Section::AutoSale);
        let sell_on_site = self.check("Sell to customers on site automatically");
        let sell_online = self.check("Sell to online customers automatically");
        let haggling_label = self.label("Haggling:");
        let haggling = self.combo(id::HAGGLING);
        let minimum_label = self.label("Sell from (% of the market value)");
        let minimum = minimum.to_string();
        let minimum = self.edit(&minimum, ES_NUMBER | ES_CENTER, id::MINIMUM, 3);
        let sell_hint = self.plain_hint();
        self.on_background(sell_hint);

        self.section = Some(Section::AutoPurchase);
        let buy_cars = self.check("Buy from customers automatically");
        let buy_label = self.label("Models to buy");
        let buy_models = self.plain_button("", id::MODELS);
        let exchange_cars = self.check("Exchange with customers automatically");
        let exchange_label = self.label("Models to exchange");
        let exchange_models = self.plain_button("", id::MODELS + 1);
        let offer_hint = self.title_hint(
            "While switched on, vehicles that are not ticked in the list are rejected automatically. If money or space is missing, the customer is left to you.",
        );

        self.section = Some(Section::Balance);
        let amount = self.settings.text("Amount");
        TradeControls {
            talk_label,
            talk,
            buying,
            selling,
            talk_hint,
            sell_on_site,
            sell_online,
            haggling_label,
            haggling,
            minimum_label,
            minimum,
            sell_hint,
            buy_cars,
            exchange_cars,
            models: [buy_models, exchange_models],
            model_labels: [buy_label, exchange_label],
            offer_hint,
            balance: self.text("", SS_ENDELLIPSIS),
            money: self.edit(&amount, ES_NUMBER | ES_RIGHT | ES_AUTOHSCROLL, id::MONEY, 9),
            set_money: self.button("Set balance", id::SET_MONEY),
        }
    }

    fn deal_controls(&mut self, index: usize) -> DealControls {
        self.section = Some(Section::Deals);
        let first = id::DEAL + 3 * index as u16;
        DealControls {
            name: self.label(DEAL_NAMES[index]),
            time: {
                let time = self.text("–", SS_ENDELLIPSIS);
                self.muted(time)
            },
            buttons: [
                self.button("−1 day", first),
                self.button("+1 day", first + 1),
                self.button("New", first + 2),
            ],
            fulfill: Deal::ALL[index]
                .is_contract()
                .then(|| self.button("Fulfill", id::FULFILL + index as u16)),
        }
    }

    fn ad_controls(&mut self) -> AdControls {
        self.section = Some(Section::Sale);
        AdControls {
            hint: self.hint(
                "The same ad as on the office computer. The price is the highest one within the color range.",
            ),
            range_label: self.label("Price:"),
            range: self.combo(id::RANGE),
            fixed: self.check("Non-negotiable"),
            leasing: self.check("Allow leasing (from level 12)"),
            online: self.check("Available for online sale (from level 10)"),
            warranty: self.check("Offer warranty (not for new vehicles)"),
        }
    }

    fn showroom_controls(&mut self) -> ShowroomControls {
        self.section = Some(Section::Showroom);
        ShowroomControls {
            keep_full: self.check("Keep the showroom full"),
            order_label: self.label("Prefer:"),
            model_label: self.label("Model:"),
            color_label: self.label("Color:"),
            order: self.combo(id::SHOW_ORDER),
            model: self.combo(id::SHOW_MODEL),
            color: self.combo(id::SHOW_COLOR),
        }
    }

    fn sale_buttons(&mut self) -> SaleButtons {
        self.section = Some(Section::Sale);
        let price = self.settings.text("SalePrice");
        SaleButtons {
            ad_label: self.label("Existing ads"),
            front_label: self.label("Everything on the front parking"),
            price_label: self.label("Own price"),
            price: self.edit(&price, ES_NUMBER | ES_RIGHT | ES_AUTOHSCROLL, id::PRICE, 9),
            load: self.button("Load ad", id::LOAD_AD),
            remove: self.button("Take off sale", id::OFF_SALE),
            edit: self.button("Change ad", id::EDIT_AD),
            sell_front: self.button("Put up for sale", id::SELL_FRONT),
            sell: self.button("Put up for sale", id::SELL),
        }
    }

    fn spawn_controls(&mut self) -> SpawnControls {
        self.section = Some(Section::Spawn);
        SpawnControls {
            hint: self.hint(
                "The new vehicle belongs to you: condition 100 %, full tank, 0 km. Free of charge; it counts towards the vehicle limit.",
            ),
            brand_label: self.label("Brand:"),
            model_label: self.label("Model:"),
            color_label: self.label("Color:"),
            place_label: self.label("Destination:"),
            brand: self.combo(id::BRAND),
            model: self.combo(id::MODEL),
            color: self.combo(id::NEW_COLOR),
            place: self.combo(id::NEW_PLACE),
            spawn_now: self.button("Spawn now", id::SPAWN),
        }
    }

    fn tuning_controls(&mut self) -> TuningControls {
        self.section = Some(Section::Orders);
        let orders_label = self.label("What happens to them");
        let orders = self.combo(id::TUNING_ORDERS);
        let orders_hint =
            self.title_hint("The automatic service also finishes orders you accepted yourself.");
        self.section = Some(Section::Tuning);
        TuningControls {
            kind_label: self.label("Kind of part"),
            part_label: self.label("Variant"),
            color_label: self.label("Color:"),
            reset_label: self.label("Installed tuning"),
            parts_hint: self.hint(
                "Not for vehicles in the garage. The parts are free of charge and add to the value like those from the tuning workshop.",
            ),
            kind: self.combo(id::TUNING_KIND),
            part: self.combo(id::TUNING_PART),
            color: self.combo(id::TUNING_COLOR),
            tune_now: self.button("Tune now", id::TUNE),
            reset: self.button("Remove all tuning", id::RESET_TUNING),
            orders_label,
            orders,
            orders_hint,
        }
    }

    fn times_controls(&mut self, index: usize) -> TimesControls {
        let times = &TIMES[index];
        let number = self.settings.int(times.key, times.least);
        let number = number.clamp(times.least, times.most).to_string();
        let digits = times.most.ilog10() as usize + 1;
        let index = index as u16;
        let label = self.label(times.label);
        let sign = self.text(if times.is_multiplier() { "×" } else { "" }, SS_LEFT);
        TimesControls {
            label,
            sign: self.muted(sign),
            minus: self.plain_button("−", id::TIMES_STEP + 2 * index),
            field: self.edit(&number, ES_NUMBER | ES_CENTER, id::TIMES + index, digits),
            plus: self.plain_button("+", id::TIMES_STEP + 2 * index + 1),
        }
    }

    /// The number fields of the current section.
    fn section_times(&mut self) -> Vec<TimesControls> {
        let range = self.section.map_or(0..0, times_of);
        range.map(|index| self.times_controls(index)).collect()
    }

    fn extra_controls(&mut self) -> ExtraControls {
        self.section = Some(Section::Business);
        let trucks = self.check("Load and unload delivery trucks at once");
        let tireless = self.check("Employees work around the clock");
        let repair_machine = self.check("Repair machine finishes parts at once");
        let business = self.section_times();

        self.section = Some(Section::Player);
        let full_speed = self.check("Full speed at once (on foot)");
        let map_click = self.check("Teleport with a middle click on the map");
        let mut times = self.section_times();
        let trip_label = self.label("Teleport to");
        let to_office = self.button("Office", id::TO_OFFICE);
        let to_barn = self.button("Barn find", id::TO_BARN);

        self.section = Some(Section::Tools);
        let hint = self.title_hint("If another mod has the same option, switch it off there.");
        let tablet = self.check("Computer and tablet both have all apps");
        let strong_wash = self.check("Stronger washing, waxing and polishing");
        let odometer = self.check("Unlimited odometer rollback (needle stays at zero)");
        let safes = self.check("Take safes from vehicles into the inventory");
        let lockpicks = self.check("Lockpicks do not break");
        let unlock = self.check("Pick locks at once (safes and vehicles)");

        self.section = Some(Section::Driving);
        let endless_fuel = self.check("Endless fuel (vehicle you are driving)");
        let win_races = self.check("Win races automatically (just reach the finish)");
        let instant_win = self.check("Win races instantly");
        // In the order of `TIMES`
        times.extend(business);
        times.extend(self.section_times());

        self.section = Some(Section::Time);
        let freeze = self.check("Freeze the time");
        times.extend(self.section_times());
        ExtraControls {
            hint,
            trucks,
            tablet,
            endless_fuel,
            strong_wash,
            full_speed,
            odometer,
            safes,
            lockpicks,
            unlock,
            tireless,
            repair_machine,
            win_races,
            instant_win,
            freeze,
            map_click,
            trip_label,
            to_office,
            to_barn,
            times,
        }
    }

    fn clock_controls(&mut self) -> ClockControls {
        self.section = Some(Section::Time);
        ClockControls {
            label: self.label("Clock"),
            hour_back: self.button("− 1 hour", id::HOUR_BACK),
            hour_on: self.button("+ 1 hour", id::HOUR_ON),
            to_opening: self.button("Skip to opening", id::TO_OPENING),
        }
    }

    fn trophy_controls(&mut self) -> TrophyControls {
        self.section = Some(Section::NewTrophy);
        TrophyControls {
            model_label: self.label("Model:"),
            color_label: self.label("Color:"),
            kind_label: self.label("Kind"),
            model: self.combo(id::TROPHY_MODEL),
            color: self.combo(id::TROPHY_COLOR),
            kind: self.combo(id::TROPHY_KIND),
            add: self.button("Add trophy", id::ADD_TROPHY),
            hint: self.title_hint(
                "Trophies stand on your shelf and count for the collection. To make one of a vehicle, right-click on it.",
            ),
        }
    }

    fn item_controls(&mut self) -> ItemControls {
        self.section = Some(Section::Items);
        let stores = [
            self.button("Inventory", id::STORE),
            self.button("Storage", id::STORE + 1),
        ]
        .map(|button| self.choice(button));
        let search = self.edit("", ES_AUTOHSCROLL, id::ITEM_SEARCH, 60);
        let clear = self.plain_button("×", id::ITEM_CLEAR);
        let count = self.text("", SS_ENDELLIPSIS);
        self.muted(count);
        let hint = self.hint(
            "Click a condition or a number in the table to change it. Several rows: select them with Ctrl or Shift, then change one of them.",
        );
        let table = self.table(LVS_SHOWSELALWAYS | WS_CLIPCHILDREN, 0, id::ITEMS);
        subclass(*table, on_items);
        set_row_height(table, self.theme.scale(28));
        for (index, column) in ItemColumn::ALL.iter().enumerate() {
            let format = match column {
                ItemColumn::Name | ItemColumn::Kind => LVCFMT_LEFT,
                ItemColumn::Price => LVCFMT_RIGHT,
                _ => LVCFMT_CENTER,
            };
            table.insert_column(index, self.theme.scale(100), format);
        }
        let style = ES_NUMBER | ES_CENTER | ES_AUTOHSCROLL;
        self.section = Some(Section::NewItem);
        ItemControls {
            stores,
            search,
            clear,
            count,
            hint,
            table,
            kind_label: self.label("Kind"),
            item_label: self.label("Item"),
            number_label: self.label("Number:"),
            condition_label: self.label("Condition (%)"),
            kind: self.combo(id::NEW_KIND),
            item: self.combo(id::NEW_ITEM),
            number: self.edit("1", style, id::NONE, 3),
            condition: self.edit("100", style, id::NONE, 3),
            add: self.button("Add", id::ADD_ITEM),
        }
    }

    fn activity_controls(&mut self) -> ActivityControls {
        self.section = Some(Section::Activity);
        let tips = LVS_EX_INFOTIP | LVS_EX_LABELTIP;
        let table = self.table(LVS_SHOWSELALWAYS | LVS_NOSORTHEADER, tips, id::ACTIVITY);
        let search = self.edit("", ES_AUTOHSCROLL, id::EVENT_SEARCH, 60);
        let clear = self.plain_button("×", id::EVENT_CLEAR);
        self.on_background(clear);
        let filter = self.combo(id::EVENT_FILTER);
        self.on_background(filter.0);
        let log = self.table(LVS_SINGLESEL | LVS_NOSORTHEADER, tips, id::LOG);
        for (list, columns) in [(table, 3), (log, 2)] {
            for index in 0..columns {
                list.insert_column(index, self.theme.scale(58), LVCFMT_LEFT);
            }
        }
        let [pause, pause_all] = self.pause_buttons(table);
        ActivityControls {
            table,
            search,
            clear,
            filter,
            log,
            pause,
            pause_all,
        }
    }

    /// As children of the header they are shown and hidden along with the table.
    fn pause_buttons(&mut self, table: List) -> [Window; 2] {
        let header = table.header();
        clip_children(header);
        let section = self.section.take();
        let parent = std::mem::replace(&mut self.parent, header);
        let buttons = [
            self.button("Pause sale queue", id::QUEUE_PAUSE),
            self.button("Pause all", id::PAUSE_ALL),
        ];
        self.groups.wells.extend(buttons);
        (self.section, self.parent) = (section, parent);
        subclass(header, on_activity_header);
        buttons
    }

    fn status_bar(&mut self, bar: Window) -> StatusBar {
        self.section = None;
        self.parent = bar;
        let style = SS_ENDELLIPSIS | SS_NOPREFIX | SS_NOTIFY;
        let status = self.control(w!("STATIC"), "", style, 0, id::STATUS);
        subclass(status, on_status);
        let progress = self.control(PROGRESS_CLASSW, "", 0, 0, id::NONE);
        use_dark_look(progress, DarkLook::Plain);
        subclass(progress, on_progress);
        progress.set_visible(false);
        let cancel = self.button("Cancel", id::CANCEL_JOB);
        cancel.set_visible(false);
        StatusBar {
            status,
            status_tip: Tooltip::new(status, self.instance),
            progress,
            cancel,
        }
    }
}

impl Controls {
    pub fn create(
        side: Window,
        content: Window,
        bar: Window,
        instance: HINSTANCE,
        theme: &Theme,
        settings: &Settings,
        minimum: i32,
    ) -> Self {
        let mut builder = Builder {
            parent: content,
            instance,
            theme,
            settings,
            section: None,
            groups: Groups::default(),
        };
        let b = &mut builder;
        let title = b.title_bar(side);
        let heads = Page::ALL.map(|page| {
            let head = b.styled_label(page.title(), SS_OWNERDRAW);
            b.on_background(head)
        });
        let titles = Page::ALL
            .iter()
            .flat_map(|page| page.sections())
            .map(|&section| b.card_title(section))
            .collect::<Vec<_>>()
            .try_into()
            .unwrap_or([None; Section::COUNT]);
        let list = b.vehicle_table();
        let edit = b.edit_controls();
        let trade = b.trade_controls(minimum);
        let deals: [_; Deal::COUNT] = std::array::from_fn(|index| b.deal_controls(index));
        let hold = b.check("Hold the time (open offers do not run out)");
        let force = b.check("Force fulfill (missing vehicles are skipped)");
        let force_pawn = b.check("Pawn shop ignores its requirements");
        let ads = b.ad_controls();
        let show = b.showroom_controls();
        let sale = b.sale_buttons();
        let spawn = b.spawn_controls();
        let tuning = b.tuning_controls();
        let extras = b.extra_controls();
        let clock = b.clock_controls();
        let items = b.item_controls();
        let trophy = b.trophy_controls();
        let activity = b.activity_controls();
        let bar = b.status_bar(bar);
        let controls = Self {
            title,
            list,
            heads,
            titles,
            edit,
            trade,
            deals,
            hold,
            force,
            force_pawn,
            ads,
            show,
            sale,
            spawn,
            tuning,
            extras,
            clock,
            trophy,
            items,
            activity,
            bar,
            groups: builder.groups,
        };
        for (check, key, default) in controls.stored_checks() {
            check.set_checked(settings.flag(key, default));
        }
        controls
    }

    /// The check boxes with their keys in the settings and their first state.
    pub fn stored_checks(&self) -> [(Window, &'static str, bool); 36] {
        let Self {
            edit,
            trade,
            extras,
            ads,
            ..
        } = self;
        [
            (edit.wash, "Wash", true),
            (edit.body, "Body", true),
            (edit.repair, "Repair", true),
            (edit.plates, "Plates", true),
            (edit.fuel, "Fuel", true),
            (edit.photos, "Photos", false),
            (edit.mileage, "Mileage", false),
            (extras.odometer, "UnlimitedOdometer", false),
            (extras.endless_fuel, "EndlessFuel", false),
            (extras.strong_wash, "StrongWash", false),
            (extras.full_speed, "InstantAcceleration", false),
            (self.hold, "HoldOffers", false),
            (self.force, "ForceFulfill", false),
            (self.force_pawn, "ForcePawnShop", false),
            (extras.tablet, "TabletApps", true),
            (extras.safes, "TakeSafes", false),
            (extras.lockpicks, "KeepLockpicks", false),
            (extras.unlock, "InstantUnlock", false),
            (extras.map_click, "MapTeleport", false),
            (extras.trucks, "UnloadTrucks", false),
            (extras.tireless, "TirelessEmployees", false),
            (extras.repair_machine, "InstantRepairMachine", false),
            (extras.win_races, "WinRaces", false),
            (extras.instant_win, "InstantRaceWins", false),
            (extras.freeze, "FreezeTime", false),
            (self.show.keep_full, "KeepShowroomFull", false),
            (trade.sell_on_site, "SellOnSite", false),
            (trade.sell_online, "SellOnline", false),
            (trade.buy_cars, "BuyFromCustomers", false),
            (trade.exchange_cars, "ExchangeWithCustomers", false),
            (trade.buying, "NegotiateBuying", true),
            (trade.selling, "NegotiateSelling", true),
            (ads.fixed, "SaleFixed", false),
            (ads.leasing, "SaleLeasing", false),
            (ads.online, "SaleOnline", false),
            (ads.warranty, "SaleWarranty", false),
        ]
    }
}
