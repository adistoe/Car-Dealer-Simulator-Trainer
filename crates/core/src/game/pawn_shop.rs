//! Lets the pawn shop accept every delivery, no matter what the request asks for.
//!
//! The game checks the requirements in its Blueprint functions, right when the player clicks the
//! button. While the option is on, the jumps to "not met" in their code lead to the next
//! instruction instead. Everything else, like the reward, is still done by the game.

use super::contracts::Deal;
use super::tracker::{self, Manager};
use crate::log;
use crate::sync::Shared;
use crate::ue::{Obj, Weak};

// Instructions of Blueprint code
const LOCAL_VARIABLE: u8 = 0x00;
const JUMP_IF_NOT: u8 = 0x07;
const LET_BOOL: u8 = 0x14;
const TRUE: u8 = 0x27;
const FALSE: u8 = 0x28;

/// What to change in a function. Both name a variable of it.
#[derive(Clone, Copy)]
enum Change {
    /// Go on although the variable is false
    IgnoreJump(&'static str),
    /// The first value of the variable is true
    StartTrue(&'static str),
}

/// The functions with what to change in them.
const CHANGES: [(Manager, &str, Change); 5] = [
    (
        Manager::PawnShop,
        "ValidateVehicleRequest",
        Change::IgnoreJump("CallFunc_IsDeliveredVehicleConditionMet_Result"),
    ),
    // Without a vehicle, no requirement is checked at all.
    (
        Manager::PawnShop,
        "ValidateVehicleRequest",
        Change::StartTrue("RequestValidTemp"),
    ),
    (
        Manager::PawnShop,
        "ValidateItemRequest",
        Change::IgnoreJump("CallFunc_IsItemConditionMet_Result"),
    ),
    // The buttons are gray otherwise.
    (
        Manager::PawnShopCard,
        "Get_AcceptButtonCar_bIsEnabled",
        Change::IgnoreJump("CallFunc_Is_Vehicle_in_Request_Zone_VehicleIn"),
    ),
    (
        Manager::PawnShopCard,
        "Get Accept Item Button Enabled",
        Change::IgnoreJump("CallFunc_GreaterEqual_IntInt_ReturnValue"),
    ),
];

/// A place in the code with the bytes of the game and those of the mod.
#[derive(Clone, Debug, PartialEq, Eq)]
struct Edit {
    at: usize,
    original: Vec<u8>,
    written: Vec<u8>,
}

/// The instruction that reads a variable.
fn variable(address: u64) -> [u8; 9] {
    let mut code = [LOCAL_VARIABLE; 9];
    code[1..].copy_from_slice(&address.to_le_bytes());
    code
}

/// Finds the only jump that depends on the variable.
fn ignore_jump(code: &[u8], address: u64) -> Option<Edit> {
    const LEN: usize = 14;
    let variable = variable(address);
    let mut jumps = code
        .windows(LEN)
        .enumerate()
        .filter(|(_, window)| window[0] == JUMP_IF_NOT && window[5..] == variable);
    let (at, window) = jumps.next().filter(|_| jumps.next().is_none())?;
    let next = u32::try_from(at + LEN).ok()?;
    Some(Edit {
        at: at + 1,
        original: window[1..5].to_vec(),
        written: next.to_le_bytes().to_vec(),
    })
}

/// Finds the first assignment to the variable, which has to be "false".
fn start_true(code: &[u8], address: u64) -> Option<Edit> {
    const LEN: usize = 11;
    let variable = variable(address);
    let (at, window) = code
        .windows(LEN)
        .enumerate()
        .find(|(_, window)| window[0] == LET_BOOL && window[1..10] == variable)?;
    matches!(window[10], FALSE | TRUE).then(|| Edit {
        at: at + 10,
        original: vec![FALSE],
        written: vec![TRUE],
    })
}

fn find_edit(function: Obj, change: Change) -> Option<Edit> {
    let (Change::IgnoreJump(name) | Change::StartTrue(name)) = change;
    let address = function.find_prop(name)?.as_ptr() as u64;
    let code = code(function)?;
    match change {
        Change::IgnoreJump(_) => ignore_jump(&code, address),
        Change::StartTrue(_) => start_true(&code, address),
    }
}

fn code(function: Obj) -> Option<Vec<u8>> {
    let script = function.script();
    Some(script.data?.bytes(script.len()))
}

/// Replaces bytes in the code, unless something else is there.
fn replace(function: Obj, at: usize, old: &[u8], new: &[u8]) {
    let script = function.script();
    let Some(data) = script.data.filter(|_| at + old.len() <= script.len()) else {
        return;
    };
    let place = data.offset(at);
    if place.bytes(old.len()) == old {
        for (offset, &byte) in new.iter().enumerate() {
            place.write(offset, byte);
        }
    }
}

/// A function that was dealt with, by its place in `CHANGES`.
struct Patch {
    index: usize,
    function: Weak,
    /// `None` if the function is not as expected
    edit: Option<Edit>,
}

static PATCHES: Shared<Vec<Patch>> = Shared::new(Vec::new());

/// The function in its class. The card is known as a class already, the shop as an object.
fn find_function(manager: Manager, name: &str) -> Option<Obj> {
    let class = if manager == Manager::PawnShopCard {
        tracker::manager(manager)?
    } else {
        Deal::Pawn.object()?.class()?
    };
    class.find_func(name)
}

/// Switches the requirements off or on again.
pub fn force_tick(force: bool) {
    if !force {
        force_off();
        return;
    }
    let mut patches = PATCHES.lock();
    // The game may load the classes again.
    patches.retain(|patch| patch.function.get().is_some());
    for (index, (manager, name, change)) in CHANGES.into_iter().enumerate() {
        if patches.iter().any(|patch| patch.index == index) {
            continue;
        }
        let Some(function) = find_function(manager, name) else {
            continue;
        };
        let edit = find_edit(function, change);
        match &edit {
            Some(edit) => {
                replace(function, edit.at, &edit.original, &edit.written);
                log!("pawn shop: {name} changed at {}", edit.at);
            }
            None => log!("pawn shop: {name} is not as expected"),
        }
        patches.push(Patch {
            index,
            function: Weak::new(function),
            edit,
        });
    }
}

/// Puts the code of the game back.
pub fn force_off() {
    for patch in PATCHES.take() {
        if let (Some(function), Some(edit)) = (patch.function.get(), patch.edit) {
            replace(function, edit.at, &edit.written, &edit.original);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const RESULT: u64 = 0x0000_01BB_BEC0_B5A0;
    const OTHER: u64 = 0x0000_01BB_BEC0_0000;

    fn jump(target: u32, address: u64) -> Vec<u8> {
        let mut code = vec![JUMP_IF_NOT];
        code.extend(target.to_le_bytes());
        code.extend(variable(address));
        code
    }

    fn set(address: u64, value: u8) -> Vec<u8> {
        let mut code = vec![LET_BOOL];
        code.extend(variable(address));
        code.push(value);
        code
    }

    #[test]
    fn jumps_lead_to_the_next_instruction() {
        let code = [jump(500, OTHER), jump(894, RESULT), vec![0x0B]].concat();
        let edit = ignore_jump(&code, RESULT).unwrap();
        assert_eq!(edit.at, 15);
        assert_eq!(edit.original, 894_u32.to_le_bytes());
        assert_eq!(edit.written, 28_u32.to_le_bytes());
    }

    #[test]
    fn unclear_jumps_are_left_alone() {
        let code = [jump(1, RESULT), jump(2, RESULT)].concat();
        assert_eq!(ignore_jump(&code, RESULT), None);
        assert_eq!(ignore_jump(&code, OTHER), None);
    }

    #[test]
    fn only_the_first_value_changes() {
        let code = [set(OTHER, FALSE), set(RESULT, FALSE), set(RESULT, TRUE)].concat();
        let edit = start_true(&code, RESULT).unwrap();
        assert_eq!((edit.at, &edit.written[..]), (21, &[TRUE][..]));
        assert_eq!(start_true(&set(RESULT, 0x0B), RESULT), None);
    }
}
