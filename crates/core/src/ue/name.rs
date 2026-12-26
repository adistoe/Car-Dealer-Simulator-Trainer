//! The name table.

use super::engine;
use super::memory::{Mem, Plain};

/// An entry of the name table with a number behind it: "Box_1" is "Box" with the number 2.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Hash)]
#[repr(C)]
pub struct FName {
    pub id: u32,
    pub num: u32,
}

// SAFETY: Two numbers.
unsafe impl Plain for FName {}

/// The header of an entry: the length and whether it is UTF-16.
struct Entry {
    text: Mem,
    len: usize,
    is_wide: bool,
}

impl FName {
    pub const NONE: Self = Self { id: 0, num: 0 };

    fn entry(self) -> Option<Entry> {
        let block = engine::names()?.read::<Option<Mem>>(0x10 + 8 * (self.id >> 16) as usize)?;
        let entry = block.offset(2 * (self.id & 0xFFFF) as usize);
        let header: u16 = entry.read(0);
        Some(Entry {
            text: entry.offset(2),
            len: usize::from(header >> 6),
            is_wide: header & 1 != 0,
        })
    }

    /// The name with its number. Characters outside of ASCII become question marks.
    pub fn text(self) -> String {
        let Some(entry) = self.entry() else {
            return String::new();
        };
        let ascii = |c: u16| {
            u8::try_from(c)
                .ok()
                .filter(u8::is_ascii)
                .map_or('?', char::from)
        };
        let mut text: String = if entry.is_wide {
            (0..entry.len)
                .map(|i| ascii(entry.text.read(2 * i)))
                .collect()
        } else {
            (0..entry.len)
                .map(|i| ascii(entry.text.read::<u8>(i).into()))
                .collect()
        };
        if self.num != 0 {
            text += &format!("_{}", self.num - 1);
        }
        text
    }

    /// Compares without case, like the engine.
    pub fn is(self, name: &str) -> bool {
        let base = if self.num == 0 {
            name
        } else {
            let Some((base, number)) = name.rsplit_once('_') else {
                return false;
            };
            if number != (self.num - 1).to_string() {
                return false;
            }
            base
        };
        self.entry().is_some_and(|entry| {
            !entry.is_wide
                && entry.len == base.len()
                && base
                    .bytes()
                    .enumerate()
                    .all(|(i, c)| entry.text.read::<u8>(i).eq_ignore_ascii_case(&c))
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// A name table with one block, built like the one of the engine.
    struct FakeNames {
        block: Vec<u16>,
        pool: Vec<Option<Mem>>,
        used: usize,
    }

    impl FakeNames {
        fn new() -> Self {
            Self {
                block: vec![0; 256],
                pool: vec![None; 3],
                used: 0,
            }
        }

        fn add(&mut self, text: &str, num: u32) -> FName {
            let id = self.used;
            self.block[id] = (text.len() << 6) as u16;
            for (i, pair) in text.as_bytes().chunks(2).enumerate() {
                let high = pair.get(1).copied().unwrap_or(0);
                self.block[id + 1 + i] = u16::from_le_bytes([pair[0], high]);
            }
            self.used += 1 + text.len().div_ceil(2);
            FName { id: id as u32, num }
        }

        fn install(&mut self) {
            self.pool[2] = Some(Mem::of(&mut self.block));
            engine::set_names(Some(Mem::of(&mut self.pool)));
        }
    }

    impl Drop for FakeNames {
        fn drop(&mut self) {
            engine::set_names(None);
        }
    }

    #[test]
    fn names() {
        let mut table = FakeNames::new();
        let none = table.add("None", 0);
        let numbered = table.add("Box", 2);
        table.install();
        assert_eq!(none.text(), "None");
        assert_eq!(numbered.text(), "Box_1");
        assert!(none.is("none"));
        assert!(!none.is("Non"));
        assert!(numbered.is("Box_1"));
        assert!(!numbered.is("Box"));
        assert!(!numbered.is("Box_2"));
        assert!(!numbered.is("_1"));
    }
}
