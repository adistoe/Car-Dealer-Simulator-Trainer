//! Items in the inventory and in the storage.

use std::collections::{BTreeMap, BTreeSet, HashMap};

use super::trucks::Instance;
use super::types::World;
use super::vehicles::items_in;
use super::world::NO_SAVE_LOADED;
use crate::log;
use crate::sync::Shared;
use crate::ue::{Call, FArray, FName, FText, Mem, Obj, Result, Weak, objects};

/// The kinds of the game's `E_ProductType`, and one for tuning parts.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub struct ItemKind(pub usize);

impl ItemKind {
    pub const OTHER: Self = Self(3);
    pub const TUNING: Self = Self(8);
    pub const COUNT: usize = 9;

    fn of(item: Obj) -> Self {
        if item.is_a("BP_ProductData_TuningPart_C") {
            return Self::TUNING;
        }
        let kind = item.get::<u8>("ProductType").map(|kind| Self(kind.into()));
        kind.filter(|&kind| kind < Self::TUNING)
            .unwrap_or(Self::OTHER)
    }
}

/// Where items are.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Store {
    #[default]
    Inventory,
    Storage,
}

/// Items that look the same.
#[derive(Clone, Debug, PartialEq)]
pub struct Item {
    pub id: String,
    pub name: String,
    pub kind: ItemKind,
    /// The condition
    pub percent: i32,
    pub count: usize,
    pub price: f64,
}

impl Item {
    /// Whether it is the same row, no matter how many items it has.
    pub fn is_same(&self, other: &Self) -> bool {
        self.id == other.id && self.percent == other.percent && self.name == other.name
    }
}

/// All items in a store.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct ItemList {
    pub used: i32,
    pub capacity: i32,
    pub rows: Vec<Item>,
}

/// An item that can be added.
#[derive(Clone, Debug, PartialEq)]
pub struct CatalogItem {
    pub id: String,
    pub name: String,
    pub kind: ItemKind,
}

/// What is the same for all items with an ID
static KNOWN: Shared<BTreeMap<String, Item>> = Shared::new(BTreeMap::new());

/// The class of each item in the catalog
static CLASSES: Shared<BTreeMap<String, Weak>> = Shared::new(BTreeMap::new());

fn container(world: &World, store: Store) -> Result<Obj> {
    if !world.is_loaded() {
        return Err(NO_SAVE_LOADED.into());
    }
    let container = match store {
        Store::Storage => world.game_mode.get_obj("BPC_PlayerStorage"),
        Store::Inventory => world
            .controller()
            .and_then(|pc| pc.get_obj("BP_InventoryComp")),
    };
    container.ok_or_else(|| "The items cannot be read right now".into())
}

fn item_name(world: &World, item: Obj) -> Option<String> {
    world.read_text(item.get::<FText>("DisplayName")?)
}

fn known_item(world: &World, item: Obj, id: &str) -> Item {
    if let Some(known) = KNOWN.lock().get(id) {
        return known.clone();
    }
    let known = Item {
        id: id.to_owned(),
        name: item_name(world, item).unwrap_or_else(|| id.to_owned()),
        kind: ItemKind::of(item),
        percent: 0,
        count: 0,
        price: item.get("BasePrice").unwrap_or(0.0),
    };
    KNOWN.lock().insert(id.to_owned(), known.clone());
    known
}

/// Reads the single items, and the rows with those of the same kind and condition. Each item comes
/// with the index of its row.
fn read_rows(world: &World, container: Obj) -> (Vec<Item>, Vec<(Obj, usize)>) {
    let mut rows: Vec<Item> = Vec::new();
    let mut items = Vec::new();
    let mut indices = BTreeMap::new();
    for object in items_in(container) {
        let Some((id, condition)) = object
            .get::<FName>("ProductID")
            .zip(object.get::<f64>("Durability"))
        else {
            continue;
        };
        let id = id.text();
        let percent = (condition * 100.0).round() as i32;
        let mut item = known_item(world, object, &id);
        // Every one of these has its own name.
        if id == "VehicleTrophy" || id == "VehicleKey" {
            item.name = item_name(world, object).unwrap_or_default();
        }
        let key = (id, item.name.clone(), percent);
        let index = *indices.entry(key).or_insert_with(|| {
            rows.push(Item { percent, ..item });
            rows.len() - 1
        });
        rows[index].count += 1;
        items.push((object, index));
    }
    (rows, items)
}

/// Reads all items, `None` if they are not readable right now.
pub fn read_items(world: &World, store: Store) -> Option<ItemList> {
    let container = container(world, store).ok()?;
    let ask = |function, output| -> Option<i32> {
        Call::new(container, function)
            .run()
            .and_then(|mut r| r.out(output))
            .ok()
    };
    Some(ItemList {
        used: ask("GetItemCount", "Count")?,
        capacity: ask("GetCapacity", "Capacity")?,
        rows: read_rows(world, container).0,
    })
}

fn set_condition(item: Obj, value: f64) -> bool {
    let apply = || {
        let _ = Call::new(item, "SetDurability")
            .arg("InDurability", value)
            .run();
        item.get::<f64>("Durability")
            .is_some_and(|now| (now - value).abs() < 0.005)
    };
    if apply() {
        return true;
    }
    // The canister works it out from the fuel inside.
    let fill = || {
        let data: Instance = item.get("CustomData")?;
        let (structure, memory) = data.structure.zip(data.data)?;
        let most: f64 = structure.find_prop_prefix("MaxFuel")?.load(memory)?;
        let fuel = structure.find_prop_prefix("CurrentFuel")?;
        crate::ue::Value::store(most * value, fuel, memory).then_some(())
    };
    fill().is_some() && apply()
}

/// Shows the items again in the inventory or storage window of the game, if it is open.
pub fn refresh_item_windows() {
    let widgets = World::find()
        .ok()
        .and_then(|world| world.open_widgets())
        .unwrap_or_default();
    for widget in widgets {
        for (class, function) in [
            ("WBP_InventoryWidget_C", "RefreshItemsView"),
            ("WBP_Storage_C", "RefreshTileViews"),
        ] {
            if widget.is_a(class) {
                let _ = Call::new(widget, function).run();
            }
        }
    }
}

/// What to do with items.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ItemEdit {
    Remove,
    /// Set the condition to this percentage
    Repair(i32),
}

/// How many items were changed.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct EditCount {
    pub done: usize,
    pub failed: usize,
}

/// Changes or deletes up to `limit` items. The `count` of each pick says how many are still to do.
/// Called again until nothing is left.
pub fn edit_items(
    store: Store,
    picks: &mut [Item],
    edit: ItemEdit,
    limit: usize,
) -> Result<EditCount> {
    let world = World::find()?;
    let container = container(&world, store)?;
    let (rows, items) = read_rows(&world, container);
    let mut todo = Vec::new();
    for (object, row) in items {
        if todo.len() == limit {
            break;
        }
        let pick = picks
            .iter()
            .position(|pick| pick.count > 0 && pick.is_same(&rows[row]));
        if let Some(pick) = pick {
            picks[pick].count -= 1;
            todo.push((object, pick));
        }
    }
    if todo.is_empty() {
        picks.iter_mut().for_each(|pick| pick.count = 0); // gone in the meantime
    }
    let mut count = EditCount::default();
    for (object, pick) in todo {
        let ok = match edit {
            ItemEdit::Remove => Call::new(container, "RemoveItem")
                .arg("Item", object)
                .run()
                .and_then(|mut r| r.out("Success"))
                .unwrap_or(false),
            ItemEdit::Repair(percent) => set_condition(object, f64::from(percent) / 100.0),
        };
        if ok {
            count.done += 1;
        } else {
            count.failed += 1;
            picks[pick].count = 0;
        }
    }
    Ok(count)
}

/// Adds new items. `done` counts them, also if there is no space for all.
pub fn add_items(
    store: Store,
    id: &str,
    number: usize,
    percent: i32,
    done: &mut usize,
) -> Result<()> {
    let world = World::find()?;
    let container = container(&world, store)?;
    let class = CLASSES.lock().get(id).copied().and_then(Weak::get);
    let class = class.ok_or("Items of this kind cannot be added")?;
    let before: BTreeSet<Obj> = items_in(container).collect();
    let mut is_full = false;
    for _ in 0..number {
        let is_added: bool = Call::new(container, "AddItemByClass")
            .arg("ItemClass", class)
            .arg("ForceAdd", false)
            .run()?
            .out("Success")
            .unwrap_or(false);
        if !is_added {
            is_full = true;
            break;
        }
        *done += 1;
    }
    let (rows, items) = read_rows(&world, container);
    for (object, row) in items {
        if rows[row].id == id && !before.contains(&object) {
            set_condition(object, f64::from(percent) / 100.0);
        }
    }
    if is_full {
        Err("There is no more space".into())
    } else {
        Ok(())
    }
}

/// Not addable is what does something at once: unlocks, packs that are unpacked, and items that need
/// further data. The upgrades for the tow trucks are ordinary items.
fn is_addable(id: &str) -> bool {
    const SPECIAL: [&str; 11] = [
        "ElectricTools",
        "RepairMachine",
        "PhotoStudioUpgrade",
        "AutomationRobot",
        "StorageUpgrade",
        "VehicleTrophy",
        "BarnFinds",
        "CustomWallpaperFrame",
        "Fusepack",
        "Cigarettes",
        "Candy",
    ];
    id == "CandyOne" || !SPECIAL.iter().any(|special| id.starts_with(special))
}

/// The rows of a data table with the name of each. They are in a `TMap<FName, uint8*>` right after
/// the field `RowStruct`.
fn table_rows(table: Obj) -> Option<Vec<(FName, Option<Mem>)>> {
    const STRIDE: usize = 24;
    let map = table.prop("RowStruct")?.at(*table).offset(8);
    let entries: FArray = map.read(0);
    let bits = map.read::<Option<Mem>>(0x20).unwrap_or(map.offset(0x10));
    let is_plausible = (1..=5000).contains(&entries.num)
        && map.read::<i32>(0x28) >= entries.num
        && entries.data?.is_readable(entries.len() * STRIDE);
    if !is_plausible {
        return None;
    }
    let is_used = |i: usize| bits.read::<u32>(i / 32 * 4) >> (i % 32) & 1 != 0;
    let entries = entries
        .elements(STRIDE)
        .enumerate()
        .filter(|&(i, _)| is_used(i));
    Some(
        entries
            .map(|(_, entry)| (entry.read(0), entry.read(8)))
            .collect(),
    )
}

/// Finds all items the game can load from a save, in its table `DT_Items`.
pub fn read_catalog(world: &World) -> Option<Vec<CatalogItem>> {
    let mut table = None;
    let mut defaults = HashMap::new();
    for object in objects(0).filter_map(|(_, object)| object) {
        let Some(class) = object.class() else {
            continue;
        };
        if object.is_class_default() {
            if object.is_a("BP_ProductDataBase_C") {
                defaults.insert(class, object);
            }
        } else if object.name().is("DT_Items") && object.is_a("DataTable") {
            table = Some(object);
        }
    }
    let Some((table, structure)) = table.and_then(|t| Some((t, t.get::<Obj>("RowStruct")?))) else {
        log!("items: table not found");
        return None;
    };
    let columns = structure
        .find_prop_prefix("ProductClass")
        .filter(|class| class.size() == 8)
        .zip(structure.find_prop_prefix("DLCType"));
    let Some(((class_column, dlc_column), rows)) = columns.zip(table_rows(table)) else {
        log!("items: table not readable");
        return None;
    };

    let mut catalog = Vec::new();
    let mut classes = BTreeMap::new();
    let mut dlcs = BTreeMap::new();
    for (name, row) in rows {
        let row_size = (class_column.offset() + 8).max(dlc_column.offset() + 1);
        let Some(row) = row.filter(|row| row.is_readable(row_size)) else {
            continue;
        };
        let id = name.text();
        let class: Option<Obj> = class_column.at(row).read(0);
        let Some((class, &item)) = class.and_then(|class| Some((class, defaults.get(&class)?)))
        else {
            continue;
        };
        // The game would drop items of a missing DLC when loading.
        let dlc: u8 = dlc_column.at(row).read(0);
        if !is_addable(&id) || !*dlcs.entry(dlc).or_insert_with(|| world.has_dlc(dlc)) {
            continue;
        }
        classes.insert(id.clone(), Weak::new(class));
        catalog.push(CatalogItem {
            name: item_name(world, item).unwrap_or_else(|| id.clone()),
            kind: ItemKind::of(item),
            id,
        });
    }
    CLASSES.set(classes);
    add_ids_to_same_names(&mut catalog);
    log!("items: {} in the catalog", catalog.len());
    Some(catalog).filter(|catalog| !catalog.is_empty())
}

fn add_ids_to_same_names(catalog: &mut [CatalogItem]) {
    let mut counts = HashMap::<String, usize>::new();
    for item in catalog.iter() {
        *counts.entry(item.name.clone()).or_default() += 1;
    }
    for item in catalog {
        if counts[&item.name] > 1 {
            item.name = format!("{} ({})", item.name, item.id);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn upgrades_and_packs_cannot_be_added() {
        assert!(is_addable("Battery"));
        assert!(!is_addable("StorageUpgrade_2"));
        assert!(!is_addable("CandyPack"));
        assert!(is_addable("CandyOne"));
        assert!(is_addable("TowTruckBigUnicCarPaint"));
    }

    #[test]
    fn same_names_get_their_ids() {
        let item = |id: &str, name: &str| CatalogItem {
            id: id.to_owned(),
            name: name.to_owned(),
            kind: ItemKind::OTHER,
        };
        let mut catalog = [
            item("A1", "Paint"),
            item("A2", "Paint"),
            item("B", "Battery"),
        ];
        add_ids_to_same_names(&mut catalog);
        assert_eq!(
            catalog.map(|item| item.name),
            ["Paint (A1)", "Paint (A2)", "Battery"]
        );
    }
}
