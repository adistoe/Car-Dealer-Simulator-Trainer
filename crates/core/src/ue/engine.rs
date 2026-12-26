//! Finds the central tables and functions of the engine in the running game.

use std::collections::BTreeMap;
use std::mem::transmute;
use std::ptr::null;
use std::slice;
use std::sync::atomic::{AtomicPtr, AtomicUsize, Ordering};

use windows_sys::Win32::System::Diagnostics::Debug::{IMAGE_NT_HEADERS64, IMAGE_SECTION_HEADER};
use windows_sys::Win32::System::LibraryLoader::GetModuleHandleW;
use windows_sys::Win32::System::SystemServices::IMAGE_DOS_HEADER;

use super::memory::Mem;
use super::name::FName;
use super::object::{Obj, Prop, objects as all_objects};
use super::{Error, Result};

type ProcessEventFn = unsafe extern "C" fn(*mut u8, *mut u8, *mut u8);

/// Where `ProcessEvent` can be in the vtable of an object.
const PROCESS_EVENT_SLOTS: std::ops::Range<usize> = 0x40..0x58;

/// The `FChunkedFixedUObjectArray`
static OBJECTS: AtomicPtr<u8> = AtomicPtr::new(std::ptr::null_mut());
/// The `FNamePool`
static NAMES: AtomicPtr<u8> = AtomicPtr::new(std::ptr::null_mut());
static PROCESS_EVENT: AtomicPtr<u8> = AtomicPtr::new(std::ptr::null_mut());
/// Start of the type-specific data behind `FProperty`, 0 while unknown
static TYPE_DATA: AtomicUsize = AtomicUsize::new(0);

pub(super) fn objects() -> Option<Mem> {
    Mem::new(OBJECTS.load(Ordering::Relaxed))
}

pub(super) fn names() -> Option<Mem> {
    Mem::new(NAMES.load(Ordering::Relaxed))
}

pub(super) fn set_names(names: Option<Mem>) {
    NAMES.store(
        names.map_or(std::ptr::null_mut(), Mem::as_ptr),
        Ordering::Relaxed,
    );
}

pub(super) fn type_data() -> usize {
    TYPE_DATA.load(Ordering::Relaxed)
}

/// Whether `init` has found everything.
pub fn is_ready() -> bool {
    !PROCESS_EVENT.load(Ordering::Relaxed).is_null()
}

/// Whether `calibrate` was successful.
pub fn is_calibrated() -> bool {
    type_data() != 0
}

/// Calls a function of the engine. Does nothing while the engine was not found.
pub(super) fn process_event(object: Obj, function: Obj, params: Mem) {
    let address = PROCESS_EVENT.load(Ordering::Relaxed);
    if address.is_null() {
        return;
    }
    // SAFETY: `init` has checked the address against the vtable of an object. The parameters have
    // the size that the function asks for.
    unsafe {
        let call = transmute::<*mut u8, ProcessEventFn>(address);
        call(object.as_ptr(), function.as_ptr(), params.as_ptr());
    }
}

/// Bytes of machine code; `None` matches anything.
struct Pattern(Vec<Option<u8>>);

impl Pattern {
    fn new(text: &str) -> Self {
        Self(
            text.split(' ')
                .map(|byte| u8::from_str_radix(byte, 16).ok())
                .collect(),
        )
    }

    fn matches<'a>(&'a self, code: &'a [u8]) -> impl Iterator<Item = usize> + 'a {
        let first = self.0.first().copied().flatten();
        code.windows(self.0.len())
            .enumerate()
            .filter(move |(_, window)| {
                Some(window[0]) == first
                    && self
                        .0
                        .iter()
                        .zip(*window)
                        .all(|(want, is)| want.is_none_or(|b| b == *is))
            })
            .map(|(i, _)| i)
    }
}

/// The address that most of the matching instructions refer to.
fn most_common(code: &[u8], pattern: &str, min_count: usize) -> Option<Mem> {
    let mut counts = BTreeMap::<*const u8, usize>::new();
    for start in Pattern::new(pattern).matches(code) {
        // 3 bytes instruction, then the distance from its end
        let distance = [
            code[start + 3],
            code[start + 4],
            code[start + 5],
            code[start + 6],
        ];
        let distance = i32::from_le_bytes(distance) as isize;
        *counts
            .entry(code[start + 7..].as_ptr().wrapping_offset(distance))
            .or_default() += 1;
    }
    let mut best = (null(), 0);
    for (address, count) in counts {
        if count > best.1 {
            best = (address, count);
        }
    }
    if best.1 >= min_count {
        Mem::new(best.0.cast_mut())
    } else {
        None
    }
}

/// The machine code of the game.
fn code_section() -> Option<&'static [u8]> {
    // SAFETY: Windows has loaded the EXE, so its headers are valid and its code stays in memory.
    unsafe {
        let base = GetModuleHandleW(null()).cast::<u8>().cast_const();
        let nt = base
            .offset((*base.cast::<IMAGE_DOS_HEADER>()).e_lfanew as isize)
            .cast::<IMAGE_NT_HEADERS64>();
        let sections = (&raw const (*nt).OptionalHeader)
            .byte_add((*nt).FileHeader.SizeOfOptionalHeader.into())
            .cast::<IMAGE_SECTION_HEADER>();
        slice::from_raw_parts(sections, (*nt).FileHeader.NumberOfSections.into())
            .iter()
            .rfind(|section| section.Name == *b".text\0\0\0")
            .map(|section| {
                slice::from_raw_parts(
                    base.add(section.VirtualAddress as usize),
                    section.Misc.VirtualSize as usize,
                )
            })
    }
}

fn find_objects(code: &[u8]) -> Result<Mem> {
    let list = most_common(code, "48 8B 05 ? ? ? ? 48 8B 0C C8 48 8D 04 D1", 20)
        .ok_or("Object list not found")?;
    let plausible = list.is_readable(0x20)
        && (1_000..=20_000_000).contains(&list.read::<i32>(0x14))
        && list
            .read::<Option<Mem>>(0)
            .is_some_and(|chunks| chunks.is_readable(8));
    if plausible {
        Ok(list)
    } else {
        Err("Object list not plausible".into())
    }
}

fn find_names(code: &[u8]) -> Result<Mem> {
    let pool = most_common(code, "48 8D 0D ? ? ? ? E8 ? ? ? ? C6 05 ? ? ? ? 01", 3)
        .ok_or("Name table not found")?;
    let plausible = pool.is_readable(0x18)
        && pool
            .read::<Option<Mem>>(0x10)
            .is_some_and(|block| block.is_readable(64));
    if plausible {
        Ok(pool)
    } else {
        Err("Name table not plausible".into())
    }
}

/// The match must be part of the vtable of a real object.
fn find_process_event(code: &[u8]) -> Result<Mem> {
    let probe = all_objects(0)
        .take(200)
        .find_map(|(_, object)| object)
        .filter(|object| object.is_readable(0x30))
        .ok_or("No readable object")?;
    let vtable = probe
        .read::<Option<Mem>>(0)
        .filter(|vtable| vtable.is_readable(0x60 * 8))
        .ok_or("Vtable not plausible")?;
    let pattern = "40 55 56 57 41 54 41 55 41 56 41 57 48 81 EC ? ? ? ? 48 8D 6C 24 ? 48 89 9D";
    let hits: Vec<Mem> = Pattern::new(pattern)
        .matches(code)
        .filter_map(|start| Mem::new(code[start..].as_ptr().cast_mut()))
        .filter(|&m| {
            PROCESS_EVENT_SLOTS
                .into_iter()
                .any(|i| vtable.read::<Option<Mem>>(8 * i) == Some(m))
        })
        .collect();
    match hits[..] {
        [hit] => Ok(hit),
        _ => Err(Error::from(format!(
            "ProcessEvent is ambiguous ({})",
            hits.len()
        ))),
    }
}

/// Finds the engine in the running game.
pub fn init() -> Result<()> {
    let code = code_section().ok_or("Code section not found")?;
    let list = find_objects(code)?;
    let pool = find_names(code)?;
    OBJECTS.store(list.as_ptr(), Ordering::Relaxed);
    set_names(Some(pool));
    if FName::NONE.text() != "None" {
        return Err("Name table not plausible".into());
    }
    PROCESS_EVENT.store(find_process_event(code)?.as_ptr(), Ordering::Relaxed);
    Ok(())
}

/// What `init` and `calibrate` have found, for the diagnostics.
pub fn describe() -> String {
    // SAFETY: Only asks for the address of the EXE.
    let module = unsafe { GetModuleHandleW(null()) };
    format!(
        "Module {module:p}  objects {:p}  names {:p}  ProcessEvent {:p}  layout {:#x}\nObjects {}",
        OBJECTS.load(Ordering::Relaxed),
        NAMES.load(Ordering::Relaxed),
        PROCESS_EVENT.load(Ordering::Relaxed),
        type_data(),
        all_objects(0).count()
    )
}

/// Determines the position of the type-specific data using a known bool field with its own byte.
pub fn calibrate(prop: Prop) -> bool {
    let position = [0x70, 0x78]
        .into_iter()
        .find(|&o| prop.read::<u32>(o).to_le_bytes() == [1, 0, 1, 0xFF]);
    if let Some(position) = position {
        TYPE_DATA.store(position, Ordering::Relaxed);
    }
    position.is_some()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn patterns() {
        let code = [0x48, 0x8B, 0x05, 0x48, 0x01, 0x05, 0x48];
        let found = |text| Pattern::new(text).matches(&code).collect::<Vec<_>>();
        assert_eq!(found("48 ? 05"), [0, 3]);
        assert_eq!(found("48 8B"), [0]);
        assert_eq!(found("90"), []);
    }

    #[test]
    fn most_common_target() {
        // "48 8B 05" with the distance 1 from the end of the instruction
        let code = [0x48, 0x8B, 0x05, 1, 0, 0, 0, 0x90, 0x90];
        let target = Mem::new(code[8..].as_ptr().cast_mut());
        assert_eq!(most_common(&code, "48 8B 05 ? ? ? ?", 1), target);
        assert_eq!(most_common(&code, "48 8B 05 ? ? ? ?", 2), None);
    }
}
