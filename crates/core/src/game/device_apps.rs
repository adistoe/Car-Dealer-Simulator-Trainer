//! Offers the same apps on the tablet and the office computer.
//!
//! Both can show additional apps, which the game itself uses for its DLC. For the apps that one of
//! them lacks, the mod hands it such an entry; the game then creates the icon and opens the app
//! itself. The game builds the icons anew each time a device is opened, so the mod looks at what is
//! there instead of remembering what it did. Then it puts the icons of both devices into the same
//! order. Map, camera and emergency refuel are actions of the player rather than apps, so they
//! stay on the tablet.

use std::collections::BTreeMap;

use super::tracker::{self, Manager};
use super::types::World;
use super::world::find_class;
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, FArray, FName, FString, FText, MapView, Obj, Plain, Result, Weak};

/// An app that one of the devices lacks.
struct ExtraApp {
    path: &'static str,
    name: &'static str,
    /// The key of the title in the texts of the game, and the title if it is missing
    title: &'static str,
    plain: &'static str,
    icon: Icon,
    color: [f32; 4],
}

enum Icon {
    /// A character of the icon font
    Sign(char),
    Image {
        path: &'static str,
        name: &'static str,
    },
}

const CAR_SHOP: ExtraApp = ExtraApp {
    path: "/Game/CarDealerSim/UI/InGame/CarShop/WBP_CarShopApplicationWidget",
    name: "WBP_CarShopApplicationWidget_C",
    title: "TOOLTIP_CARSHOP",
    plain: "Car Shop",
    icon: Icon::Sign('\u{F1B9}'),
    color: [0.1384, 0.2831, 0.0343, 1.0],
};
const UPGRADES: ExtraApp = ExtraApp {
    path: "/Game/CarDealerSim/UI/InGame/UpgradeApp/WBP_UpgradeApplicationWidget",
    name: "WBP_UpgradeApplicationWidget_C",
    title: "UPGRADES_TITLE",
    plain: "Upgrades",
    icon: Icon::Sign('\u{F35B}'),
    color: [0.0168, 0.0319, 0.3231, 1.0],
};
const AUTOMATION: ExtraApp = ExtraApp {
    path: "/Game/CarDealerSim/UI/InGame/AutomationApp/WBP_AutomationApp",
    name: "WBP_AutomationApp_C",
    title: "AUTOMATIONAPP_UI_TITLE",
    plain: "Automation",
    icon: Icon::Image {
        path: "/Game/CarDealerSim/Mechanics/Workers/UI/Textures/DIAL_Automation_icn",
        name: "DIAL_Automation_icn",
    },
    color: [0.0448, 0.0448, 0.0448, 1.0],
};

/// How to find an icon on a device.
#[derive(Clone, Copy)]
enum Place {
    Missing,
    /// The name of the widget
    Own(&'static str),
    Extra(&'static ExtraApp),
}

use Place::{Extra, Missing, Own};

const ROWS: usize = 2;

/// The same order on both devices, row by row: the icon on the tablet and on the computer. Icons
/// that only one device has come last in their row, so that they do not shift the others.
const ORDER: [(usize, Place, Place); 21] = [
    (0, Own("Icon_Mails"), Own("Icon_Mail")),
    (0, Extra(&CAR_SHOP), Own("Icon_CarShop")),
    (0, Extra(&UPGRADES), Own("Icon_Upgrades")),
    (0, Own("Icon_Bank"), Own("Icon_Bank")),
    (0, Own("Icon_OnlineShop"), Own("Icon_ShopOnline")),
    (0, Own("Icon_Autofleet"), Own("Icon_Autofleet")),
    (0, Own("Icon_JunkApp"), Own("Icon_JunkApp")),
    (0, Own("Icon_MissionLog"), Own("Icon_MissionLog")),
    (0, Own("Icon_Automation"), Extra(&AUTOMATION)),
    (0, Own("Icon_Camera"), Missing),
    (0, Own("Icon_Map"), Missing),
    (1, Own("Icon_Wholesale"), Own("Icon_Wholesale")),
    (1, Own("Icon_Workers"), Own("Icon_Workers")),
    (1, Own("Icon_ResetCars"), Own("Icon_ListOfCars")),
    (1, Own("Icon_Tutorials"), Own("Icon_Tutorials")),
    (1, Own("Icon_CarStatistics"), Own("Icon_CarStatistics")),
    (1, Own("Icon_ShoppingList"), Own("Icon_ShoppingList")),
    (1, Own("Icon_Dealership"), Own("Icon_Dealership")),
    (1, Own("Icon_Marketing"), Own("Icon_Marketing")),
    (1, Own("Icon_Refuel"), Missing),
    (1, Missing, Own("Icon_Brand")),
];

/// A `TSoftObjectPtr` that is not loaded yet.
#[derive(Clone, Copy)]
#[repr(C)]
struct SoftObject {
    index: i32,
    serial: i32,
    path: FName,
    name: FName,
    inner: FString,
}

// SAFETY: Numbers and a nullable pointer.
unsafe impl Plain for SoftObject {}

impl SoftObject {
    fn new(path: FName, name: FName) -> Self {
        Self {
            index: -1,
            serial: 0,
            path,
            name,
            inner: FString::default(),
        }
    }
}

#[derive(Clone, Copy)]
#[repr(transparent)]
struct Color([f32; 4]);

// SAFETY: Only numbers.
unsafe impl Plain for Color {}

#[derive(Clone, Copy, PartialEq, Eq)]
enum Kind {
    Tablet,
    Computer,
}

impl Kind {
    fn name(self) -> &'static str {
        match self {
            Self::Tablet => "tablet",
            Self::Computer => "computer",
        }
    }
}

/// The additional apps of a device: icon and app.
fn extra_apps(icons: Obj) -> Option<Vec<(Option<Obj>, SoftObject)>> {
    let apps = MapView::new(icons.prop("DlcApplications")?, *icons)?;
    (apps.value.size() == size_of::<SoftObject>()).then(|| {
        apps.items
            .iter()
            .map(|(icon, app)| (icon.read(0), app.read(0)))
            .collect()
    })
}

fn find_app(icons: Obj, app: &ExtraApp) -> Option<Obj> {
    let apps = extra_apps(icons)?;
    apps.into_iter()
        .find(|(_, known)| known.name.text() == app.name)?
        .0
}

/// The icons in a row, `None` if one is not readable.
fn read_row(row: Obj) -> Option<Vec<Obj>> {
    let slots: FArray = row.get("Slots")?;
    if !(0..=64).contains(&slots.num) {
        return None;
    }
    slots
        .values::<Option<Obj>>()
        .map(|slot| slot.filter(|slot| slot.is_alive())?.get_obj("Content"))
        .collect()
}

fn find_icon(icons: Obj, place: Place, now: &[Vec<Obj>; ROWS]) -> Option<Obj> {
    match place {
        Missing => None,
        Extra(app) => find_app(icons, app),
        // Not every icon is a variable of the widget.
        Own(name) => match icons.get::<Option<Obj>>(name) {
            Some(icon) => icon,
            None => now
                .iter()
                .flatten()
                .rfind(|icon| icon.name().text() == name)
                .copied(),
        },
    }
}

/// The order that the icons should have, `None` if too few of them are known.
fn wanted_order(icons: Obj, kind: Kind, now: &[Vec<Obj>; ROWS]) -> Option<[Vec<Obj>; ROWS]> {
    let mut wanted: [Vec<Obj>; ROWS] = Default::default();
    let mut last: [Vec<Obj>; ROWS] = Default::default();
    let mut placed = Vec::new();
    for (row, tablet, computer) in ORDER {
        let place = if kind == Kind::Tablet {
            tablet
        } else {
            computer
        };
        let is_on_both = !matches!(tablet, Missing) && !matches!(computer, Missing);
        let icon = find_icon(icons, place, now)
            .filter(|icon| now.iter().flatten().any(|shown| shown == icon))
            .filter(|icon| !placed.contains(icon));
        if let Some(icon) = icon {
            placed.push(icon);
            let list = if is_on_both { &mut wanted } else { &mut last };
            list[row].push(icon);
        }
    }
    if wanted.iter().map(Vec::len).sum::<usize>() < 6 {
        return None;
    }
    for ((wanted, last), now) in wanted.iter_mut().zip(last).zip(now) {
        // Apps of other DLCs stay in their row.
        wanted.extend(now.iter().filter(|icon| !placed.contains(icon)));
        wanted.extend(last);
    }
    Some(wanted)
}

/// Adding an icon again resets these.
struct IconState {
    icon: Obj,
    enabled: bool,
    focus: bool,
    /// The visibility of the sign for news
    news: u8,
}

impl IconState {
    fn read(icon: Obj) -> Self {
        const HIDDEN: u8 = 1;
        let ask = |object: Option<Obj>, function| {
            Call::new(object, function)
                .run()
                .and_then(|mut r| r.out::<bool>("ReturnValue"))
        };
        Self {
            icon,
            enabled: ask(icon.get_obj("WidgetButton"), "GetIsEnabled").unwrap_or(true),
            focus: ask(Some(icon), "HasAnyUserFocus").unwrap_or(false),
            news: Call::new(icon.get_obj("NewsBox"), "GetVisibility")
                .run()
                .and_then(|mut r| r.out("ReturnValue"))
                .unwrap_or(HIDDEN),
        }
    }

    fn restore(&self) {
        let news = self.icon.get_obj("NewsBox");
        let calls = [
            (!self.enabled)
                .then(|| Call::new(self.icon, "SetInteractable").arg("IsEnabled", false)),
            news.map(|news| Call::new(news, "SetVisibility").arg("InVisibility", self.news)),
            self.focus.then(|| Call::new(self.icon, "SetFocus")),
        ];
        for call in calls.into_iter().flatten() {
            let _ = call.run();
        }
    }
}

/// Sorts the icons. Returns false if they had to be moved or are not known; the caller limits how
/// often that is tried.
fn sort_apps(icons: Obj, kind: Kind) -> bool {
    let device = kind.name();
    let read = || {
        let rows = [
            icons.get_obj("HorizontalBox_1")?,
            icons.get_obj("HorizontalBox")?,
        ];
        Some((rows, [read_row(rows[0])?, read_row(rows[1])?]))
    };
    let Some((rows, now)) = read() else {
        log!("apps: icons of the {device} not readable, order unchanged");
        return false;
    };
    let Some(wanted) = wanted_order(icons, kind, &now) else {
        log!("apps: icons of the {device} unknown, order unchanged");
        return false;
    };
    if wanted == now {
        return true;
    }
    if rows
        .iter()
        .any(|&row| Call::new(row, "AddChild").prepare().is_err())
    {
        return false;
    }
    let states: Vec<IconState> = wanted
        .iter()
        .flatten()
        .map(|&icon| IconState::read(icon))
        .collect();
    for state in &states {
        let _ = Call::new(state.icon, "RemoveFromParent").run();
    }
    for (row, wanted) in rows.into_iter().zip(wanted) {
        for icon in wanted {
            if let Err(error) = Call::new(row, "AddChild").arg("Content", icon).run() {
                log!("apps: {error}");
            }
        }
    }
    states.iter().for_each(IconState::restore);
    log!("apps: icons of the {device} sorted");
    false
}

/// Hands an additional app to a device.
fn add_app(world: &World, icons: Obj, app: &ExtraApp) -> Result<()> {
    const TEXTS: &str = "/Game/CarDealerSim/Core/LOCKIT_KEYS.LOCKIT_KEYS";
    let name = |text| world.make_name(text).ok_or("names");
    let soft_object =
        |path, object| -> Result<SoftObject> { Ok(SoftObject::new(name(path)?, name(object)?)) };
    let widget = soft_object(app.path, app.name)?;
    let table = name(TEXTS)?;
    extra_apps(icons).ok_or("app list not readable")?;
    let class = find_class("DLCComputerApplicationSupportDataAsset").ok_or("class not found")?;
    let entry: Obj = Call::new(world.gameplay, "SpawnObject")
        .arg("ObjectClass", class)
        .arg("Outer", icons)
        .run()?
        .out("ReturnValue")?;

    // Texts are moved over as they are; the reference the game counted for the result now belongs
    // to the entry.
    let to_text = |text: &str| -> Result<FText> {
        Call::new(world.texts, "Conv_StringToText")
            .text("InString", text)
            .run()?
            .out("ReturnValue")
    };
    let sign = match app.icon {
        Icon::Sign(sign) => sign.to_string(),
        Icon::Image { .. } => String::new(),
    };
    let sign = to_text(&sign)?;
    let title = Call::new(world.texts, "TextFromStringTable")
        .arg("TableId", table)
        .text("Key", app.title)
        .run()
        .and_then(|mut r| r.out::<FText>("ReturnValue"));
    let title = match title {
        Ok(title) => title,
        Err(_) => to_text(app.plain)?,
    };
    if let Icon::Image { path, name } = app.icon
        && !entry.set("IconTexture", soft_object(path, name)?)
    {
        return Err("icon".into());
    }
    let is_set = entry.set("ApplicationWidget", widget)
        && entry.set("IconText", sign)
        && entry.set("ApplicationName", title)
        && entry.set("BackgroundColor", Color(app.color))
        && entry.set("IconSize", 62.0_f32)
        && entry.set("bDisplayOnTablet", true)
        && entry.set("bDisplayOnComputer", true);
    if !is_set {
        return Err("entry has a different layout".into());
    }
    Call::new(icons, "AddDlcAppIcon")
        .arg("DLCApplication", entry)
        .run()?;
    log!("apps: {} added", app.plain);
    Ok(())
}

/// A device that is open.
#[derive(Clone, Copy, Default)]
struct Device {
    widget: Weak,
    /// How often in a row something was missing or in the wrong place, so that a game version in
    /// which this does not work is left alone
    tries: u32,
}

impl Device {
    fn tick(&mut self, world: &World, widget: Option<Obj>, kind: Kind, apps: &[&ExtraApp]) {
        const MAX_TRIES: u32 = 8;
        let Some(widget) = widget else {
            *self = Self::default();
            return;
        };
        if !self.widget.is(widget) {
            *self = Self {
                widget: Weak::new(widget),
                tries: 0,
            };
        }
        let icons = match kind {
            Kind::Tablet => "WBP_TabletIcons",
            Kind::Computer => "WBP_TaskbarWidget",
        };
        let Some(icons) = widget.get_obj(icons).filter(|_| self.tries < MAX_TRIES) else {
            return;
        };
        let mut is_complete = true;
        for app in apps {
            if find_app(icons, app).is_none() {
                is_complete = false;
                if let Err(error) = add_app(world, icons, app) {
                    log!("apps: {} not added: {error}", app.plain);
                }
            }
        }
        is_complete &= sort_apps(icons, kind);
        self.tries = if is_complete { 0 } else { self.tries + 1 };
    }
}

/// Called ten times per second, so that the icons are there practically as soon as a device opens.
pub fn apps_tick() {
    static TABLET: Shared<Option<Device>> = Shared::new(None);
    static COMPUTERS: Shared<BTreeMap<Obj, Device>> = Shared::new(BTreeMap::new());

    let Ok(world) = World::find() else {
        return;
    };
    let mut tablet = TABLET.get().unwrap_or_default();
    let widget = world.player().and_then(|pawn| pawn.get_obj("TabletWidget"));
    tablet.tick(&world, widget, Kind::Tablet, &[&CAR_SHOP, &UPGRADES]);
    TABLET.set(Some(tablet));

    // The tablet shows it only then, too.
    let has_robots = tracker::manager(Manager::Economy)
        .is_some_and(|economy| economy.get("HasAutomationRobtics") == Some(true));
    let apps: &[&ExtraApp] = if has_robots { &[&AUTOMATION] } else { &[] };
    let mut computers = COMPUTERS.take();
    for computer in tracker::computers() {
        let widget = computer.get_obj("WidgetInstance");
        computers
            .entry(computer)
            .or_default()
            .tick(&world, widget, Kind::Computer, apps);
    }
    COMPUTERS.set(computers);
}
