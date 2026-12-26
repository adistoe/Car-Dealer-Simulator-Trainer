//! Notifications from the tables: clicks, keys and colors of the rows.

use windows_sys::Win32::Foundation::{COLORREF, LPARAM, LRESULT};
use windows_sys::Win32::UI::Controls::{
    CDDS_ITEMPREPAINT, CDDS_PREPAINT, CDDS_SUBITEM, CDIS_FOCUS, CDIS_HOT, CDIS_SELECTED,
    CDRF_DODEFAULT, CDRF_NOTIFYITEMDRAW, CDRF_NOTIFYSUBITEMDRAW, LVIF_STATE, LVIS_STATEIMAGEMASK,
    LVN_COLUMNCLICK, LVN_ITEMCHANGED, LVN_ITEMCHANGING, LVN_KEYDOWN, NM_CUSTOMDRAW, NM_RCLICK,
    NMHDR, NMLISTVIEW, NMLVCUSTOMDRAW, NMLVKEYDOWN,
};
use windows_sys::Win32::UI::Input::KeyboardAndMouse::{GetKeyState, VK_DELETE, VK_SHIFT};

use super::activity::ActKind;
use super::items::ItemColumn;
use super::{Ui, theme};
use crate::game::types::Lock;

/// The state image of a ticked check box
const TICKED: u32 = 2;

const NOTIFY_ROWS: LRESULT = CDRF_NOTIFYITEMDRAW as LRESULT;
const DEFAULT: LRESULT = CDRF_DODEFAULT as LRESULT;

/// A notification with the data that belongs to its code.
enum Notice<'a> {
    Key(u16),
    Table(&'a NMLISTVIEW),
    Draw(&'a mut NMLVCUSTOMDRAW),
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
            NM_CUSTOMDRAW => Notice::Draw(&mut *(lparam as *mut NMLVCUSTOMDRAW)),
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
        // SAFETY: Only for notifications of the tables.
        let notice = || unsafe { read_notice(lparam, code) };
        if from == controls.items.table.0.0 {
            self.on_item_table(code, notice())
        } else if from == controls.activity.table.0.0 {
            Some(self.on_activity_table(code, notice()))
        } else if from == controls.list.table.0.0 {
            self.on_vehicle_table(code, notice())
        } else {
            None
        }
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
            Notice::Draw(draw) => Some(self.draw_item_row(draw)),
            _ => None,
        }
    }

    fn draw_item_row(&self, draw: &mut NMLVCUSTOMDRAW) -> LRESULT {
        const CELL: u32 = CDDS_ITEMPREPAINT | CDDS_SUBITEM;
        let row = draw.nmcd.dwItemSpec;
        match draw.nmcd.dwDrawStage {
            CDDS_PREPAINT => NOTIFY_ROWS,
            CDDS_ITEMPREPAINT => {
                // One color for the whole row
                draw.nmcd.uItemState &= !(CDIS_SELECTED | CDIS_FOCUS | CDIS_HOT);
                draw.clrText = theme::TEXT;
                draw.clrTextBk = self.item_row_color(row);
                CDRF_NOTIFYSUBITEMDRAW as LRESULT
            }
            CELL => match ItemColumn::ALL.get(draw.iSubItem as usize) {
                Some(column) if column.is_clickable() => {
                    self.draw_item_cell(draw.nmcd.hdc, row, *column)
                }
                _ => DEFAULT,
            },
            _ => DEFAULT,
        }
    }

    fn on_activity_table(&self, code: u32, notice: Notice) -> LRESULT {
        match notice {
            Notice::Table(_) if code == LVN_ITEMCHANGED => self.show_activity_buttons(),
            Notice::Key(VK_DELETE) => {
                self.drop_waiting();
                self.show_activity();
            }
            Notice::Draw(draw) => match draw.nmcd.dwDrawStage {
                CDDS_PREPAINT => return NOTIFY_ROWS,
                CDDS_ITEMPREPAINT => draw.clrText = self.activity_color(draw.nmcd.dwItemSpec),
                _ => {}
            },
            _ => {}
        }
        0
    }

    fn activity_color(&self, row: usize) -> COLORREF {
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
                    self.show_ticks();
                }
                None
            }
            (NM_RCLICK, Notice::Table(click)) => {
                if let Ok(row) = usize::try_from(click.iItem) {
                    self.lock_menu(row);
                }
                Some(0)
            }
            (LVN_COLUMNCLICK, Notice::Table(click)) => {
                // SAFETY: Has no requirements.
                let is_shift_down = unsafe { GetKeyState(VK_SHIFT.into()) < 0 };
                self.sort_by(click.iSubItem as usize, is_shift_down);
                Some(0)
            }
            (NM_CUSTOMDRAW, Notice::Draw(draw)) => match draw.nmcd.dwDrawStage {
                CDDS_PREPAINT => Some(NOTIFY_ROWS),
                CDDS_ITEMPREPAINT => {
                    let row = draw.nmcd.dwItemSpec;
                    draw.clrText = self.vehicle_color(row);
                    draw.clrTextBk = if row % 2 == 1 {
                        theme::ROW
                    } else {
                        theme::CARD
                    };
                    Some(DEFAULT)
                }
                _ => None,
            },
            _ => None,
        }
    }

    /// Locked vehicles cannot be ticked.
    fn refuses_tick(&self, change: &NMLISTVIEW) -> bool {
        let is_tick = change.uChanged & LVIF_STATE != 0
            && (change.uNewState & LVIS_STATEIMAGEMASK) >> 12 == TICKED;
        if self.table.filling.get() || !is_tick {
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

    fn vehicle_color(&self, row: usize) -> COLORREF {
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
            _ => theme::LOCKED,
        }
    }
}
