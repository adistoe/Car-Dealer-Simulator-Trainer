//! Calls functions of the game.

use super::memory::{FArray, FString, Mem, Plain};
use super::object::{Obj, Prop, Value};
use super::{Error, Result, engine};

/// Collects the arguments for a function. Nothing is called if the function or a parameter is
/// missing.
pub struct Call(Result<Prepared>);

/// A call with everything in place that is known to exist in the game.
pub struct Prepared {
    object: Obj,
    function: Obj,
    params: Vec<u64>,
    /// Texts and arrays that the parameters point to
    texts: Vec<Vec<u16>>,
    arrays: Vec<Vec<u64>>,
}

impl Prepared {
    fn new(object: Option<Obj>, name: &str) -> Result<Self> {
        let object = object.ok_or_else(|| Error::from(format!("{name}: no object")))?;
        let function = object
            .class()
            .and_then(|class| class.find_func(name))
            .ok_or_else(|| Error::from(format!("Missing function: {name}")))?;
        Ok(Self::with_function(object, function))
    }

    fn with_function(object: Obj, function: Obj) -> Self {
        let params = vec![0; function.params_size() / 8 + 4];
        Self {
            object,
            function,
            params,
            texts: Vec::new(),
            arrays: Vec::new(),
        }
    }

    fn error(&self, problem: &str, param: &str) -> Error {
        Error::from(format!(
            "{problem}: {}.{param}",
            self.function.name().text()
        ))
    }

    fn param(&self, name: &str) -> Result<Prop> {
        self.function
            .find_prop(name)
            .filter(|p| p.is_param() && p.offset() + p.size() <= self.function.params_size())
            .ok_or_else(|| self.error("Missing parameter", name))
    }

    fn store<T: Value>(&mut self, name: &str, value: T) -> Result<()> {
        let param = self.param(name)?;
        if value.store(param, Mem::of(&mut self.params)) {
            Ok(())
        } else {
            Err(self.error("Parameter type", name))
        }
    }

    /// Copies a text for the time of the call.
    fn keep_text(&mut self, text: &str) -> FString {
        let mut units: Vec<u16> = text.encode_utf16().chain(Some(0)).collect();
        let string = FString(FArray::of(&mut units));
        self.texts.push(units);
        string
    }

    /// Copies an array for the time of the call.
    fn keep_array<T: Plain>(&mut self, values: impl ExactSizeIterator<Item = T>) -> FArray {
        let len = values.len();
        if len == 0 {
            return FArray::default();
        }
        let mut memory = vec![0_u64; (len * size_of::<T>()).div_ceil(8)];
        let start = Mem::of(&mut memory);
        for (i, value) in values.enumerate() {
            start.write(i * size_of::<T>(), value);
        }
        self.arrays.push(memory);
        FArray {
            data: Some(start),
            num: len as i32,
            max: len as i32,
        }
    }

    pub fn run(mut self) -> Returned {
        engine::process_event(self.object, self.function, Mem::of(&mut self.params));
        Returned(self)
    }
}

impl Call {
    pub fn new(object: impl Into<Option<Obj>>, function: &str) -> Self {
        Self(Prepared::new(object.into(), function))
    }

    /// A call of a function that is already known.
    pub fn with_function(object: Obj, function: Obj) -> Self {
        Self(Ok(Prepared::with_function(object, function)))
    }

    fn and_then(self, change: impl FnOnce(&mut Prepared) -> Result<()>) -> Self {
        Self(self.0.and_then(|mut call| change(&mut call).map(|()| call)))
    }

    pub fn arg<T: Value>(self, name: &str, value: T) -> Self {
        self.and_then(|call| call.store(name, value))
    }

    pub fn text(self, name: &str, text: &str) -> Self {
        self.and_then(|call| {
            let string = call.keep_text(text);
            call.store(name, string)
        })
    }

    pub fn texts(self, name: &str, texts: &[String]) -> Self {
        self.and_then(|call| {
            let strings: Vec<FString> = texts.iter().map(|text| call.keep_text(text)).collect();
            let array = call.keep_array(strings.into_iter());
            call.store(name, array)
        })
    }

    pub fn array<T: Plain>(self, name: &str, values: &[T]) -> Self {
        self.and_then(|call| {
            let array = call.keep_array(values.iter().copied());
            call.store(name, array)
        })
    }

    /// Fills one member of a structure in a parameter. The others stay zero.
    pub fn member<T: Plain>(self, name: &str, member: &str, value: T) -> Self {
        self.and_then(|call| {
            let param = call.param(name)?;
            param
                .member(Mem::of(&mut call.params), member)
                .ok_or_else(|| call.error("Missing member", member))?
                .set(value);
            Ok(())
        })
    }

    /// Copies a whole structure into a parameter with the same size.
    pub fn structure(self, name: &str, data: Mem, size: usize) -> Self {
        self.and_then(|call| {
            let param = call.param(name)?;
            if param.size() != size {
                return Err("unknown data layout".into());
            }
            param.at(Mem::of(&mut call.params)).copy_from(data, size);
            Ok(())
        })
    }

    /// Checks everything without calling the function yet.
    pub fn prepare(self) -> Result<Prepared> {
        self.0
    }

    pub fn run(self) -> Result<Returned> {
        self.0.map(Prepared::run)
    }
}

/// The parameters after a call.
pub struct Returned(Prepared);

impl Returned {
    /// Reads an output or the "ReturnValue".
    pub fn out<T: Value>(&mut self, name: &str) -> Result<T> {
        let (param, memory) = self.param(name)?;
        T::load(param, memory).ok_or_else(|| self.0.error("Parameter type", name))
    }

    /// An output without a simple type, with the memory of all parameters. It is only valid as long
    /// as this object.
    pub fn param(&mut self, name: &str) -> Result<(Prop, Mem)> {
        Ok((self.0.param(name)?, Mem::of(&mut self.0.params)))
    }
}
