//! Reads a `TMap`.

use super::memory::{FArray, Mem};
use super::object::Prop;

const MAP_SIZE: usize = 0x50;

/// The entries of a map.
pub struct MapView {
    pub key: Prop,
    pub value: Prop,
    /// Where the key and the value of each entry are
    pub items: Vec<(Mem, Mem)>,
}

impl MapView {
    /// Reads the map in a field, `None` if its layout is not the expected one.
    pub fn new(map: Prop, base: Mem) -> Option<Self> {
        if map.size() != MAP_SIZE {
            return None;
        }
        let data = map.type_data();
        let key = Prop(data.read::<Option<Mem>>(0)?);
        let value = Prop(data.read::<Option<Mem>>(8)?);
        let layout = |i: usize| usize::try_from(data.read::<i32>(0x10 + 4 * i)).ok();
        let (value_offset, hash_next, hash_index, stride) =
            (layout(0)?, layout(1)?, layout(2)?, layout(3)?);
        let value_end = value_offset + value.size();
        let plausible = (key.size()..=key.size() + 16).contains(&value_offset)
            && (value_end..=value_end + 8).contains(&hash_next)
            && hash_index == hash_next + 4
            && (hash_index + 4..=hash_index + 20).contains(&stride);
        if !plausible {
            return None;
        }

        // A sparse array: a bit for each entry says whether it is used.
        let memory = map.at(base);
        let entries: FArray = memory.read(0);
        let bits = memory
            .read::<Option<Mem>>(0x20)
            .unwrap_or(memory.offset(0x10));
        let bit_count = usize::try_from(memory.read::<i32>(0x28)).unwrap_or(0);
        let is_used = |i: usize| bits.read::<u32>(i / 32 * 4) >> (i % 32) & 1 != 0;
        let items = entries
            .elements(stride)
            .take(bit_count)
            .enumerate()
            .filter(|&(i, _)| is_used(i))
            .map(|(_, entry)| (entry, entry.offset(value_offset)))
            .collect();
        Some(Self { key, value, items })
    }
}
