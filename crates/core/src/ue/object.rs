//! Objects, their classes and fields.

use std::ops::Deref;

use super::engine;
use super::memory::{FArray, Mem, Plain, Var};
use super::name::FName;

/// Longer arrays of objects are not plausible.
const MAX_ARRAY: i32 = 10_000;

/// Bytes of an entry in the object list.
const ITEM_SIZE: usize = 24;

mod offset {
    // UObject
    pub const FLAGS: usize = 0x08;
    pub const INDEX: usize = 0x0C;
    pub const CLASS: usize = 0x10;
    pub const NAME: usize = 0x18;
    // UField, UStruct, UFunction
    pub const NEXT_FIELD: usize = 0x28;
    pub const SUPER: usize = 0x40;
    pub const CHILDREN: usize = 0x48;
    pub const PROPERTIES: usize = 0x50;
    pub const SCRIPT: usize = 0x60;
    pub const PARAMS_SIZE: usize = 0xB6;
}

pub(super) mod prop_offset {
    // FField, FProperty
    pub const NEXT: usize = 0x18;
    pub const NAME: usize = 0x20;
    pub const SIZE: usize = 0x34;
    pub const FLAGS: usize = 0x38;
    pub const OFFSET: usize = 0x44;
}

/// An object of the engine; classes, structures and functions are objects too.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, PartialOrd, Ord)]
#[repr(transparent)]
pub struct Obj(pub Mem);

// SAFETY: A nullable pointer.
unsafe impl Plain for Option<Obj> {}

impl Deref for Obj {
    type Target = Mem;

    fn deref(&self) -> &Mem {
        &self.0
    }
}

impl Obj {
    pub fn class(self) -> Option<Obj> {
        self.read(offset::CLASS)
    }

    pub fn name(self) -> FName {
        self.read(offset::NAME)
    }

    pub fn index(self) -> i32 {
        self.read(offset::INDEX)
    }

    pub fn super_struct(self) -> Option<Obj> {
        self.read(offset::SUPER)
    }

    /// Whether this is the pattern of a class, not a real object.
    pub fn is_class_default(self) -> bool {
        self.read::<u32>(offset::FLAGS) & 0x10 != 0
    }

    /// Whether this is a class default object or another template.
    pub fn is_template(self) -> bool {
        self.read::<u32>(offset::FLAGS) & 0x30 != 0
    }

    /// The Blueprint code of this function.
    pub fn script(self) -> FArray {
        self.read(offset::SCRIPT)
    }

    pub(super) fn params_size(self) -> usize {
        self.read::<u16>(offset::PARAMS_SIZE).into()
    }

    /// Whether the object is still in the object list and not about to be deleted.
    pub fn is_alive(self) -> bool {
        item_object(self.index()) == Some(self)
    }

    /// Checks the class of the object and all its base classes.
    pub fn is_a(self, class: &str) -> bool {
        self.class()
            .is_some_and(|c| c.with_supers().any(|c| c.name().is(class)))
    }

    /// This class or structure and everything it is derived from.
    pub fn with_supers(self) -> impl Iterator<Item = Obj> {
        std::iter::successors(Some(self), |s| s.super_struct())
    }

    /// All fields of this class or structure or the parameters of this function.
    pub fn props(self) -> impl Iterator<Item = Prop> {
        self.with_supers().flat_map(|s| {
            let first = s.read::<Option<Mem>>(offset::PROPERTIES).map(Prop);
            std::iter::successors(first, |p| {
                p.read::<Option<Mem>>(prop_offset::NEXT).map(Prop)
            })
        })
    }

    /// Finds a field of this class or structure or a parameter of this function.
    pub fn find_prop(self, name: &str) -> Option<Prop> {
        self.props().find(|p| p.name().is(name))
    }

    /// Finds a field of a Blueprint structure, there "Durability" is "Durability_5_E5CE...".
    pub fn find_prop_prefix(self, name: &str) -> Option<Prop> {
        self.props().find(|p| {
            let text = p.name().text();
            let has_prefix = text.as_bytes().get(name.len()) == Some(&b'_')
                && text.as_bytes()[..name.len()].eq_ignore_ascii_case(name.as_bytes());
            has_prefix || p.name().is(name)
        })
    }

    /// The functions of this class.
    fn funcs(self) -> impl Iterator<Item = Obj> {
        self.with_supers().flat_map(|s| {
            let first = s.read::<Option<Obj>>(offset::CHILDREN);
            std::iter::successors(first, |f| f.read(offset::NEXT_FIELD))
        })
    }

    pub fn find_func(self, name: &str) -> Option<Obj> {
        self.funcs().find(|f| f.name().is(name))
    }

    pub fn find_func_by_name(self, name: FName) -> Option<Obj> {
        self.funcs().find(|f| f.name() == name)
    }

    /// The field of this object's class.
    pub fn prop(self, name: &str) -> Option<Prop> {
        self.class()?.find_prop(name)
    }

    /// Reads a field, `None` if it is missing or has another type.
    pub fn get<T: Value>(self, name: &str) -> Option<T> {
        T::load(self.prop(name)?, self.0)
    }

    /// Reads a field with an object that is still alive.
    pub fn get_obj(self, name: &str) -> Option<Obj> {
        self.get::<Option<Obj>>(name)?.filter(|o| o.is_alive())
    }

    /// Copies an array of objects. Some of them may be gone.
    pub fn objects(self, name: &str) -> Vec<Obj> {
        self.get::<FArray>(name)
            .filter(|array| array.num < MAX_ARRAY)
            .map(|array| array.values::<Option<Obj>>().flatten().collect())
            .unwrap_or_default()
    }

    /// Like `objects`, only with the ones that are still alive.
    pub fn living_objects(self, name: &str) -> Vec<Obj> {
        let mut objects = self.objects(name);
        objects.retain(|o| o.is_alive());
        objects
    }

    /// Writes a field. Returns false if it is missing or has another type.
    pub fn set<T: Value>(self, name: &str, value: T) -> bool {
        self.prop(name).is_some_and(|p| value.store(p, self.0))
    }
}

/// A field of a class or structure, or a parameter of a function.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Prop(pub Mem);

impl Deref for Prop {
    type Target = Mem;

    fn deref(&self) -> &Mem {
        &self.0
    }
}

impl Prop {
    pub fn name(self) -> FName {
        self.read(prop_offset::NAME)
    }

    pub fn offset(self) -> usize {
        self.read::<i32>(prop_offset::OFFSET) as usize
    }

    pub fn size(self) -> usize {
        self.read::<i32>(prop_offset::SIZE) as usize
    }

    pub(super) fn is_param(self) -> bool {
        self.read::<u64>(prop_offset::FLAGS) & 0x80 != 0
    }

    /// Where the type-specific data starts, for example the structure of a structure field.
    pub fn type_data(self) -> Mem {
        (*self).offset(engine::type_data())
    }

    /// The type of the elements of an array. Its position differs between engine builds, and bytes
    /// before it may have any content.
    pub fn inner(self) -> Option<Prop> {
        [0, 8].into_iter().find_map(|offset| {
            let inner = self.type_data().read::<Option<Mem>>(offset)?;
            let address = inner.as_ptr() as usize;
            let is_plausible = address >= 0x10000
                && address.is_multiple_of(8)
                && inner.is_readable(0x80)
                && Prop(inner).name().id == self.name().id;
            is_plausible.then_some(Prop(inner))
        })
    }

    /// The structure of a structure field.
    pub fn structure(self) -> Option<Obj> {
        self.type_data().read(0)
    }

    /// Where the field lies in an object or structure.
    pub fn at(self, base: Mem) -> Mem {
        base.offset(self.offset())
    }

    pub fn load<T: Value>(self, base: Mem) -> Option<T> {
        T::load(self, base)
    }

    /// Finds a member of the Blueprint structure in this field.
    pub fn member<T: Plain>(self, base: Mem, name: &str) -> Option<Var<T>> {
        let member = self.structure()?.find_prop_prefix(name)?;
        (member.size() == size_of::<T>()).then(|| Var::new(member.at(self.at(base))))
    }

    /// The byte and the masks of a bool: its own bits and the ones for "true".
    fn bool_bits(self, base: Mem) -> (Mem, u8, u8) {
        let [_, byte, value, field]: [u8; 4] = self.type_data().read::<u32>(0).to_le_bytes();
        (self.at(base).offset(byte.into()), field, value)
    }
}

/// A type that fields and parameters can have.
pub trait Value: Sized {
    /// Reads a field, `None` if it has another size.
    fn load(prop: Prop, base: Mem) -> Option<Self>;

    /// Writes a field. Returns false if it has another size.
    fn store(self, prop: Prop, base: Mem) -> bool;
}

impl<T: Plain> Value for T {
    fn load(prop: Prop, base: Mem) -> Option<Self> {
        (prop.size() == size_of::<T>()).then(|| prop.at(base).read(0))
    }

    fn store(self, prop: Prop, base: Mem) -> bool {
        let fits = prop.size() == size_of::<T>();
        if fits {
            prop.at(base).write(0, self);
        }
        fits
    }
}

/// An object that has to exist, `None` for a null pointer too.
impl Value for Obj {
    fn load(prop: Prop, base: Mem) -> Option<Self> {
        Option::<Obj>::load(prop, base).flatten()
    }

    fn store(self, prop: Prop, base: Mem) -> bool {
        Some(self).store(prop, base)
    }
}

/// Can be a whole byte or one bit of it.
impl Value for bool {
    fn load(prop: Prop, base: Mem) -> Option<Self> {
        let (byte, field, _) = prop.bool_bits(base);
        Some(byte.read::<u8>(0) & field != 0)
    }

    fn store(self, prop: Prop, base: Mem) -> bool {
        let (byte, field, value) = prop.bool_bits(base);
        let others = byte.read::<u8>(0) & !field;
        byte.write(0, others | if self { value } else { 0 });
        true
    }
}

fn item(index: i32) -> Option<Mem> {
    let list = engine::objects()?;
    let index = usize::try_from(index).ok().filter(|&i| i < count(list))?;
    let chunks = list.read::<Option<Mem>>(0)?;
    let chunk = chunks.read::<Option<Mem>>((index >> 16) * 8)?;
    Some(chunk.offset((index & 0xFFFF) * ITEM_SIZE))
}

/// The object at a place of the object list, if it is alive.
fn item_object(index: i32) -> Option<Obj> {
    let item = item(index)?;
    let object = item.read::<Option<Obj>>(0)?;
    // Item: Garbage. Object: MirroredGarbage, BeginDestroyed, FinishDestroyed
    let dead = item.read::<u32>(8) & (1 << 21) != 0
        || object.read::<u32>(offset::FLAGS) & 0x4001_8000 != 0;
    (!dead).then_some(object)
}

/// The living object at a place of the object list, if it has this serial number.
pub fn object_at(index: i32, serial: i32) -> Option<Obj> {
    item(index).filter(|item| item.read::<i32>(16) == serial)?;
    item_object(index)
}

fn count(list: Mem) -> usize {
    usize::try_from(list.read::<i32>(0x14)).unwrap_or(0)
}

/// The living objects from an index on, with the index of each.
pub fn objects(from: usize) -> impl Iterator<Item = (usize, Option<Obj>)> {
    let count = engine::objects().map_or(0, count);
    (from..count).map(|i| (i, item_object(i as i32)))
}

/// A reference that can be checked later without touching an object that may be gone.
#[derive(Clone, Copy, Debug, Default)]
pub struct Weak(Option<(Obj, i32)>);

impl Weak {
    pub const NONE: Self = Self(None);

    pub fn new(object: Obj) -> Self {
        Self(Some((object, object.index())))
    }

    /// The object, if it still exists.
    pub fn get(self) -> Option<Obj> {
        let (object, index) = self.0?;
        (item_object(index) == Some(object)).then_some(object)
    }

    /// Whether it refers to this object, which must be alive.
    pub fn is(self, object: Obj) -> bool {
        self.get() == Some(object)
    }
}

impl From<Option<Obj>> for Weak {
    fn from(object: Option<Obj>) -> Self {
        object.map(Self::new).unwrap_or_default()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn bool_and_array_fields() {
        let mut memory = [0_u64; 16];
        let mut object = [0_u8; 16];
        let prop = Prop(Mem::of(&mut memory));
        let base = Mem::of(&mut object);
        prop.write(prop_offset::OFFSET, 4_i32);
        prop.write(0x78, u32::from_le_bytes([1, 0, 1, 0xFF]));
        assert!(engine::calibrate(prop));
        assert_eq!(engine::type_data(), 0x78);

        // The third bit of the second byte
        prop.write(0x78, u32::from_le_bytes([1, 1, 4, 4]));
        base.write(5, 0xF0_u8);
        assert_eq!(prop.load(base), Some(false));
        assert!(true.store(prop, base));
        assert_eq!(prop.load(base), Some(true));
        assert_eq!(base.read::<u8>(5), 0xF4, "the other bits stay");
        assert!(false.store(prop, base));
        assert_eq!(base.read::<u8>(5), 0xF0);
        assert!(!engine::calibrate(prop));

        // An array with leftovers in the unused bytes before the type of its elements
        let mut element = [0_u64; 16];
        let element = Mem::of(&mut element);
        let mut memory = [0_u64; 20];
        let array = Prop(Mem::of(&mut memory));
        array.write(0x78, 0xFFFF_FF00_FFFF_FF00_u64);
        assert_eq!(array.inner(), None);
        array.write(0x80, Some(element));
        assert_eq!(array.inner(), Some(Prop(element)));
    }
}
