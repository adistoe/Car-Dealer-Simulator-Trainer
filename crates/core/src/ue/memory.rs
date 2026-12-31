//! Memory of the game and the plain types in it.

use std::ffi::c_void;
use std::marker::PhantomData;
use std::ptr::NonNull;
use std::slice;

use windows_sys::Win32::System::Diagnostics::Debug::ReadProcessMemory;
use windows_sys::Win32::System::Threading::GetCurrentProcess;

/// A type that the engine stores as is.
///
/// # Safety
///
/// Every bit pattern must be a valid value.
pub unsafe trait Plain: Copy + 'static {}

macro_rules! plain {
    ($($type:ty),* $(,)?) => {
        $(
            // SAFETY: Numbers and structures of numbers and nullable pointers have no invalid
            // values.
            unsafe impl Plain for $type {}
        )*
    };
}

plain!(
    u8, u16, u32, u64, i32, i64, f32, f64, [u64; 2], [f64; 2], [f32; 4], [u64; 33]
);
plain!(
    Option<Mem>,
    FArray,
    FString,
    FText,
    FVector,
    FRotator,
    FTransform
);

/// An address in the game.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, PartialOrd, Ord)]
#[repr(transparent)]
pub struct Mem(NonNull<u8>);

// SAFETY: Only an address. The rules in the module `ue` say when it may be followed.
unsafe impl Send for Mem {}

impl Mem {
    pub fn new(address: *mut u8) -> Option<Self> {
        NonNull::new(address).map(Self)
    }

    /// The memory of a buffer of the mod, for functions of the engine that fill it.
    pub fn of<T: Plain>(buffer: &mut [T]) -> Self {
        Self(NonNull::from(buffer).cast())
    }

    pub fn as_ptr(self) -> *mut u8 {
        self.0.as_ptr()
    }

    pub fn offset(self, offset: usize) -> Self {
        // SAFETY: See the module `ue`; the offsets stay within the structure they belong to.
        Self(unsafe { self.0.add(offset) })
    }

    pub fn read<T: Plain>(self, offset: usize) -> T {
        // SAFETY: See the module `ue`; any content is valid for `Plain`.
        unsafe { self.0.add(offset).cast::<T>().read_unaligned() }
    }

    pub fn write<T: Plain>(self, offset: usize, value: T) {
        // SAFETY: See the module `ue`.
        unsafe { self.0.add(offset).cast::<T>().write_unaligned(value) }
    }

    /// Copies a number of bytes.
    pub fn bytes(self, len: usize) -> Vec<u8> {
        // SAFETY: See the module `ue`.
        unsafe { slice::from_raw_parts(self.as_ptr(), len) }.to_vec()
    }

    /// Overwrites a number of bytes with those from another place.
    pub fn copy_from(self, source: Mem, len: usize) {
        // SAFETY: See the module `ue`.
        unsafe { std::ptr::copy(source.as_ptr(), self.as_ptr(), len) }
    }

    /// Checks whether the memory can be read, for addresses that may be wrong.
    pub fn is_readable(self, len: usize) -> bool {
        let mut buffer = vec![0_u8; len];
        let mut read = 0;
        // SAFETY: Reports an error for invalid addresses instead of crashing.
        let ok = unsafe {
            ReadProcessMemory(
                GetCurrentProcess(),
                self.as_ptr().cast::<c_void>(),
                buffer.as_mut_ptr().cast(),
                len,
                &mut read,
            )
        };
        ok != 0 && read == len
    }
}

/// A `TArray`.
#[derive(Clone, Copy, Debug, Default)]
#[repr(C)]
pub struct FArray {
    pub data: Option<Mem>,
    pub num: i32,
    pub max: i32,
}

impl FArray {
    /// An array with the memory of a buffer, which has to outlive it.
    pub fn of<T: Plain>(buffer: &mut [T]) -> Self {
        let len = buffer.len() as i32;
        Self {
            data: Some(Mem::of(buffer)),
            num: len,
            max: len,
        }
    }

    pub fn len(&self) -> usize {
        if self.data.is_some() {
            usize::try_from(self.num).unwrap_or(0)
        } else {
            0
        }
    }

    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }

    /// The elements of an array of numbers or pointers.
    pub fn values<T: Plain>(&self) -> impl Iterator<Item = T> + use<T> {
        self.elements(size_of::<T>()).map(|element| element.read(0))
    }

    /// The addresses of elements with this size.
    pub fn elements(&self, stride: usize) -> impl Iterator<Item = Mem> + use<> {
        let len = self.len();
        self.data
            .into_iter()
            .flat_map(move |data| (0..len).map(move |i| data.offset(i * stride)))
    }
}

/// A localized text. It can only be passed on to other functions.
#[derive(Clone, Copy, Debug, Default)]
#[repr(C)]
pub struct FText([u64; 2]);

/// A string of the engine, zero-terminated UTF-16.
#[derive(Clone, Copy, Debug, Default)]
#[repr(C)]
pub struct FString(pub FArray);

impl FString {
    /// Copies the text. An empty string has no memory.
    pub fn text(&self) -> String {
        let units: Vec<u16> = self
            .0
            .values()
            .take(self.0.len().saturating_sub(1))
            .collect();
        String::from_utf16_lossy(&units)
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq)]
#[repr(C)]
pub struct FVector {
    pub x: f64,
    pub y: f64,
    pub z: f64,
}

impl FVector {
    /// The distance on the ground, without the height.
    pub fn distance_xy(self, other: Self) -> f64 {
        (self.x - other.x).hypot(self.y - other.y)
    }

    pub fn distance(self, other: Self) -> f64 {
        self.distance_xy(other).hypot(self.z - other.z)
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq)]
#[repr(C)]
pub struct FRotator {
    pub pitch: f64,
    pub yaw: f64,
    pub roll: f64,
}

/// Rotation as a quaternion, position and scale, each filled up to four numbers.
#[derive(Clone, Copy, Debug, PartialEq)]
#[repr(C)]
pub struct FTransform {
    pub rotation: [f64; 4],
    pub position: FVector,
    pub padding0: f64,
    pub scale: FVector,
    pub padding1: f64,
}

impl Default for FTransform {
    fn default() -> Self {
        Self {
            rotation: [0.0, 0.0, 0.0, 1.0],
            position: FVector::default(),
            padding0: 0.0,
            scale: FVector {
                x: 1.0,
                y: 1.0,
                z: 1.0,
            },
            padding1: 0.0,
        }
    }
}

/// A value of the game that can be read and changed in place.
#[derive(Clone, Copy, Debug)]
pub struct Var<T> {
    memory: Mem,
    value: PhantomData<T>,
}

impl<T: Plain> Var<T> {
    pub fn new(memory: Mem) -> Self {
        Self {
            memory,
            value: PhantomData,
        }
    }

    pub fn get(self) -> T {
        self.memory.read(0)
    }

    pub fn set(self, value: T) {
        self.memory.write(0, value);
    }
}
