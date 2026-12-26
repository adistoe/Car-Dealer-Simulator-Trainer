//! Reads arrays of Blueprint structures.

use crate::ue::{FArray, Mem, Obj, Plain, Prop, Var};

const MAX_ROWS: i32 = 10_000;

/// An array of structures, with its members as columns.
#[derive(Clone, Copy)]
pub struct Rows {
    data: Option<Mem>,
    len: usize,
    /// Bytes of a row
    size: usize,
    pub structure: Obj,
}

/// The structure in an array and its size. The position of `FArrayProperty::Inner` differs between
/// engine builds.
pub fn array_structure(array: Prop) -> Option<(Option<Obj>, usize)> {
    [0, 8].into_iter().find_map(|offset| {
        let inner = array.type_data().read::<Option<Mem>>(offset)?;
        let address = inner.as_ptr() as usize;
        let is_plausible = address >= 0x10000
            && address.is_multiple_of(8)
            && inner.is_readable(0x80)
            && Prop(inner).name().id == array.name().id;
        is_plausible.then(|| (Prop(inner).structure(), Prop(inner).size()))
    })
}

impl Rows {
    /// Reads the array in a field, `None` if its layout is unknown.
    pub fn new(array: Prop, base: Mem) -> Option<Self> {
        if array.size() != size_of::<FArray>() {
            return None;
        }
        let (structure, size) = array_structure(array)?;
        let values = array.at(base).read::<FArray>(0);
        let data = values.data.filter(|_| values.num < MAX_ROWS);
        Some(Self {
            data,
            len: if data.is_some() { values.len() } else { 0 },
            size,
            structure: structure.filter(|_| size > 0)?,
        })
    }

    /// Reads the array in a field of an object.
    pub fn of(object: Obj, name: &str) -> Option<Self> {
        Self::new(object.prop(name)?, *object)
    }

    pub fn len(&self) -> usize {
        self.len
    }

    pub fn iter(self) -> impl DoubleEndedIterator<Item = Row> {
        (0..self.len).filter_map(move |i| {
            Some(Row {
                rows: self,
                data: self.data?.offset(i * self.size),
            })
        })
    }
}

/// One structure of the array.
#[derive(Clone, Copy)]
pub struct Row {
    rows: Rows,
    pub data: Mem,
}

impl Row {
    /// Finds a member, `None` if it is missing or has another type.
    pub fn var<T: Plain>(self, name: &str) -> Option<Var<T>> {
        let prop = self.rows.structure.find_prop_prefix(name)?;
        (prop.size() == size_of::<T>()).then(|| Var::new(prop.at(self.data)))
    }

    /// Bytes of the structure.
    pub fn size(self) -> usize {
        self.rows.size
    }

    pub fn get<T: Plain>(self, name: &str) -> Option<T> {
        self.var(name).map(Var::get)
    }

    /// Reads an array of structures inside of this one.
    pub fn rows(self, name: &str) -> Option<Rows> {
        Rows::new(self.rows.structure.find_prop_prefix(name)?, self.data)
    }
}
