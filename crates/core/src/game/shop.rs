//! Opens and closes the shop, like the sign on the office door.

use super::negotiation::is_negotiating;
use super::types::World;
use super::world::find_class;
use crate::log;
use crate::ue::{Call, FRotator, Obj, Result, objects};

/// `None` if it cannot be read.
pub fn is_open(world: &World) -> Option<bool> {
    world.game_mode.get("IsOfficeOpen")
}

/// Whether the shop of the loaded save is open.
pub fn read_open() -> Option<bool> {
    is_open(&World::find().ok()?)
}

pub fn set_open(open: bool) -> Result<()> {
    let world = World::find()?;
    // Closing sends the customers home.
    if is_negotiating(&world) {
        return Err("A customer is negotiating right now".into());
    }
    Call::new(world.game_mode, "SetOfficeOpen")
        .arg("Status", open)
        .run()?;
    if let Err(error) = turn_signs(open) {
        log!("shop sign: {error}");
    }
    Ok(())
}

/// The sign only turns by itself when the player uses it.
fn turn_signs(open: bool) -> Result<()> {
    let class = find_class("BP_OpenCloseSign_C").ok_or("Sign not found")?;
    let rotation = FRotator {
        yaw: if open { 0.0 } else { 180.0 },
        ..FRotator::default()
    };
    let signs: Vec<Obj> = objects(0)
        .filter_map(|(_, object)| object)
        .filter(|object| object.class() == Some(class) && !object.is_template())
        .collect();
    for sign in signs {
        Call::new(sign.get_obj("Sign"), "K2_SetRelativeRotation")
            .arg("NewRotation", rotation)
            .arg("bSweep", false)
            .arg("bTeleport", true)
            .run()?;
    }
    Ok(())
}
