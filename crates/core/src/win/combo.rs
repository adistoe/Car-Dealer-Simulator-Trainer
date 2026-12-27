//! Drop-down lists.

use trainer_common::wide::{from_wide, wide};
use windows_sys::Win32::Foundation::LPARAM;
use windows_sys::Win32::UI::Controls::{COMBOBOXINFO, GetComboBoxInfo};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    CB_ADDSTRING, CB_GETCURSEL, CB_GETDROPPEDSTATE, CB_GETITEMDATA, CB_GETLBTEXT, CB_GETLBTEXTLEN,
    CB_RESETCONTENT, CB_SETCURSEL, CB_SETITEMDATA,
};

use super::Window;

#[derive(Clone, Copy, Debug)]
pub struct Combo(pub Window);

impl Combo {
    /// The number of the chosen entry.
    pub fn selected(self) -> Option<usize> {
        usize::try_from(self.0.send_number(CB_GETCURSEL, 0, 0)).ok()
    }

    pub fn select(self, index: usize) {
        self.0.send_number(CB_SETCURSEL, index, 0);
    }

    pub fn clear(self) {
        self.0.send_number(CB_RESETCONTENT, 0, 0);
    }

    /// Adds an entry with a number that belongs to it.
    pub fn add(self, text: &str, data: usize) {
        let text = wide(text);
        // SAFETY: The text is zero-terminated and copied by the list.
        let index = unsafe { self.0.send(CB_ADDSTRING, 0, text.as_ptr() as LPARAM) };
        if let Ok(index) = usize::try_from(index) {
            self.0.send_number(CB_SETITEMDATA, index, data as LPARAM);
        }
    }

    /// Replaces all entries and chooses one.
    pub fn fill<T: AsRef<str>>(self, entries: impl IntoIterator<Item = T>, selected: usize) {
        self.clear();
        for (index, entry) in entries.into_iter().enumerate() {
            self.add(entry.as_ref(), index);
        }
        self.select(selected);
    }

    /// The number that belongs to the chosen entry.
    pub fn selected_data(self) -> Option<usize> {
        let index = self.selected()?;
        usize::try_from(self.0.send_number(CB_GETITEMDATA, index, 0)).ok()
    }

    /// The text of the chosen entry.
    pub fn selected_text(self) -> Option<String> {
        self.entry_text(self.selected()?)
    }

    pub fn entry_text(self, index: usize) -> Option<String> {
        let len = usize::try_from(self.0.send_number(CB_GETLBTEXTLEN, index, 0)).ok()?;
        let mut buffer = vec![0u16; len + 1];
        // SAFETY: The buffer has the size that the list needs.
        unsafe {
            self.0
                .send(CB_GETLBTEXT, index, buffer.as_mut_ptr() as LPARAM)
        };
        Some(from_wide(&buffer))
    }

    /// The window that opens below.
    pub fn open_part(self) -> Option<Window> {
        let mut info = COMBOBOXINFO {
            cbSize: size_of::<COMBOBOXINFO>() as u32,
            ..Default::default()
        };
        // SAFETY: The size matches the structure.
        let is_known = unsafe { GetComboBoxInfo(self.0.0, &mut info) } != 0;
        (is_known && !info.hwndList.is_null()).then_some(Window(info.hwndList))
    }

    /// Whether the list is open.
    pub fn is_open(self) -> bool {
        self.0.send_number(CB_GETDROPPEDSTATE, 0, 0) != 0
    }
}
