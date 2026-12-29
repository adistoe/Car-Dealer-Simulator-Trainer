//! Notifications from the tables: clicks, keys and colors of the rows.

use windows_sys::Win32::Foundation::{COLORREF, LPARAM, LRESULT};
use windows_sys::Win32::UI::Controls::{
    LVIF_STATE, LVIS_SELECTED, LVIS_STATEIMAGEMASK, LVN_COLUMNCLICK, LVN_ITEMCHANGED,
    LVN_ITEMCHANGING, LVN_KEYDOWN, NM_CUSTOMDRAW, NM_RCLICK, NMCUSTOMDRAW, NMHDR, NMLISTVIEW,
    NMLVCUSTOMDRAW, NMLVKEYDOWN,
};
use windows_sys::Win32::UI::Input::KeyboardAndMouse::{GetKeyState, VK_DELETE, VK_SHIFT};

use super::activity::ActKind;
use super::layout::Scope;
use super::{Ui, theme};
use crate::game::types::Lock;
use crate::win::Window;

/// The state image of a ticked check box
const TICKED: u32 = 2;

/// Whether a check box gets ticked.
fn is_tick(change: &NMLISTVIEW) -> bool {
    let tick = |state: u32| (state & LVIS_STATEIMAGEMASK) >> 12 == TICKED;
    change.uChanged & LVIF_STATE != 0 && tick(change.uNewState) && !tick(change.uOldState)
}

/// A notification with the data that belongs to its code.
enum Notice<'a> {
    Key(u16),
    Table(&'a NMLISTVIEW),
    Other,
}

/// # Safety
///
/// `lparam` must come from a `WM_NOTIFY` message of a table.
unsafe fn read_notice<'a>(lparam: LPARAM, code: u32) -> Notice<'a> {
    // SAFETY: The code decides which structure the table has sent.
    unsafe {
        match code {
            LVN_KEYDOWN => Notice::Key((*(lparam as *const NMLVKEYDOWN)).wVKey),
            LVN_ITEMCHANGING | LVN_ITEMCHANGED | LVN_COLUMNCLICK => {
                Notice::Table(&*(lparam as *const NMLISTVIEW))
            }
            // The start of this structure is the same.
            NM_RCLICK => Notice::Table(&*(lparam as *const NMLISTVIEW)),
            _ => Notice::Other,
        }
    }
}

impl Ui {
    /// Returns `None` if Windows should handle the notification.
    ///
    /// # Safety
    ///
    /// `lparam` must come from a `WM_NOTIFY` message.
    pub unsafe fn on_notify(&self, lparam: LPARAM) -> Option<LRESULT> {
        // SAFETY: Every notification starts with this structure.
        let (from, code) = unsafe {
            let header = &*(lparam as *const NMHDR);
            (header.hwndFrom, header.code)
        };
        let controls = &self.controls;
        if code == NM_CUSTOMDRAW {
            // SAFETY: The parameter belongs to this notification.
            return unsafe { self.on_draw(Window(from), lparam) };
        }
        // SAFETY: Only for notifications of the tables.
        let notice = || unsafe { read_notice(lparam, code) };
        if from == controls.items.table.0.0 {
            self.on_item_table(code, notice())
        } else if from == controls.activity.table.0.0 {
            Some(self.on_activity_table(code, notice()))
        } else if from == controls.activity.log.0.0 && code == NM_RCLICK {
            self.log_menu();
            Some(0)
        } else if from == controls.list.table.0.0 {
            self.on_vehicle_table(code, notice())
        } else {
            None
        }
    }

    /// # Safety
    ///
    /// `lparam` must come from an `NM_CUSTOMDRAW` notification.
    unsafe fn on_draw(&self, from: Window, lparam: LPARAM) -> Option<LRESULT> {
        let controls = &self.controls;
        if controls.groups.checks.contains(&from) {
            // SAFETY: Buttons send this structure with the notification.
            return Some(self.draw_check(unsafe { &*(lparam as *const NMCUSTOMDRAW) }));
        }
        let tables = [
            controls.list.table,
            controls.items.table,
            controls.activity.table,
            controls.activity.log,
        ];
        let table = tables.into_iter().find(|table| table.0 == from)?;
        // SAFETY: Tables send this structure with the notification.
        Some(self.draw_table(table, unsafe { &*(lparam as *const NMLVCUSTOMDRAW) }))
    }

    fn on_item_table(&self, code: u32, notice: Notice) -> Option<LRESULT> {
        match notice {
            Notice::Table(data) if code == LVN_COLUMNCLICK => {
                self.sort_items(data.iSubItem as usize);
                Some(0)
            }
            Notice::Key(VK_DELETE) => {
                self.delete_items(&self.chosen_items());
                Some(0)
            }
            _ => None,
        }
    }

    fn on_activity_table(&self, code: u32, notice: Notice) -> LRESULT {
        match notice {
            Notice::Table(click) if code == NM_RCLICK && click.iItem >= 0 => self.activity_menu(),
            Notice::Key(VK_DELETE) => {
                self.drop_waiting();
                self.show_activity();
            }
            _ => {}
        }
        0
    }

    pub fn activity_color(&self, row: usize) -> COLORREF {
        match self
            .activity
            .acts
            .with(|acts| acts.get(row).map(|act| act.kind))
        {
            Some(ActKind::Now) => theme::NEW,
            Some(ActKind::Next | ActKind::Plan) => theme::TEXT,
            Some(ActKind::Waiting) => theme::WAITING,
            Some(ActKind::Ready) | None => theme::MUTED,
        }
    }

    fn on_vehicle_table(&self, code: u32, notice: Notice) -> Option<LRESULT> {
        match (code, notice) {
            (LVN_ITEMCHANGING, Notice::Table(change)) if self.refuses_tick(change) => Some(1),
            (LVN_ITEMCHANGED, Notice::Table(change)) => {
                if !self.table.filling.get() && change.uChanged & LVIF_STATE != 0 {
                    if (change.uNewState ^ change.uOldState) & LVIS_SELECTED != 0 {
                        self.keep_highlights();
                    }
                    if is_tick(change) {
                        self.set_scope(Scope::Ticked);
                    }
                    self.show_ticks();
                }
                None
            }
            (NM_RCLICK, Notice::Table(click)) => {
                if let Ok(row) = usize::try_from(click.iItem) {
                    self.vehicle_menu(row);
                }
                Some(0)
            }
            (LVN_COLUMNCLICK, Notice::Table(click)) => {
                // SAFETY: Has no requirements.
                let is_shift_down = unsafe { GetKeyState(VK_SHIFT.into()) < 0 };
                self.sort_by(click.iSubItem as usize, is_shift_down);
                Some(0)
            }
            _ => None,
        }
    }

    /// Locked vehicles cannot be ticked.
    fn refuses_tick(&self, change: &NMLISTVIEW) -> bool {
        if self.table.filling.get() || !is_tick(change) {
            return false;
        }
        let car = usize::try_from(change.iItem)
            .ok()
            .and_then(|row| self.table.car(row));
        let Some(car) = car.filter(|car| !self.is_tickable(car)) else {
            return false;
        };
        self.refuse_tick(&car);
        true
    }

    pub fn vehicle_color(&self, row: usize) -> COLORREF {
        let Some(car) = self.table.car(row) else {
            return theme::TEXT;
        };
        if self.held.with(|held| held.contains(&car.id)) {
            return theme::LOCKED;
        }
        match car.lock {
            Lock::Free if car.fresh => theme::NEW,
            Lock::Free => theme::TEXT,
            Lock::ForSale => theme::FOR_SALE,
            Lock::Waiting => theme::WAITING,
            Lock::ByUser => theme::BY_USER,
            Lock::Hard => theme::HARD,
            _ => theme::LOCKED,
        }
    }
}
