//! Minimal access to the reflection system of Unreal Engine 5.4 (Shipping).
//!
//! Classes, fields and functions are looked up by name at runtime, there are no hard-coded
//! addresses.
//!
//! # Safety
//!
//! The functions here follow pointers of the running game. They can be called without `unsafe`
//! under two conditions that the whole crate has to keep:
//!
//! - They run on the main thread of the game, so nothing changes in between.
//! - [`Obj`], [`Prop`] and [`Mem`] are not kept from one such run to the next. For that there is
//!   [`Weak`].

mod call;
mod engine;
mod map;
mod memory;
mod name;
mod object;

pub use call::{Call, Prepared, Returned};
pub use engine::{calibrate, describe, init, is_calibrated, is_ready};
pub use map::MapView;
pub use memory::{FArray, FRotator, FString, FText, FTransform, FVector, Mem, Plain, Var};
pub use name::FName;
pub use object::{Obj, Prop, Value, Weak, object_at, objects};

use std::borrow::Cow;
use std::fmt;

/// Why something in the game did not work, as an English text for `lang::t`.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Error(Cow<'static, str>);

pub type Result<T> = std::result::Result<T, Error>;

impl Error {
    pub fn as_str(&self) -> &str {
        &self.0
    }
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(&self.0)
    }
}

impl std::error::Error for Error {}

impl From<&'static str> for Error {
    fn from(text: &'static str) -> Self {
        Self(Cow::Borrowed(text))
    }
}

impl From<String> for Error {
    fn from(text: String) -> Self {
        Self(Cow::Owned(text))
    }
}

impl From<Error> for String {
    fn from(error: Error) -> Self {
        error.0.into_owned()
    }
}
