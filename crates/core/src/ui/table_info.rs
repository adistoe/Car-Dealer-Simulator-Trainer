//! The legend of the vehicle table and the free spaces.

use windows_sys::Win32::Foundation::RECT;
use windows_sys::Win32::Graphics::Gdi::{DT_LEFT, DT_NOPREFIX, DT_SINGLELINE, DT_VCENTER};

use super::{Ui, theme};
use crate::game::types::{Area, Place};
use crate::jobs::start::place_name;
use crate::lang::t;
use crate::win::gdi::{Canvas, WindowCanvas};

const LEGEND: [(u32, &str); 8] = [
    (theme::TEXT, "editable"),
    (theme::NEW, "new vehicle"),
    (theme::FOR_SALE, "for sale"),
    (theme::WAITING, "waiting for a sales space"),
    (theme::BY_USER, "locked by you"),
    (theme::LOCKED, "not editable right now"),
    (theme::MUTED, "Right-click a vehicle to lock or unlock it"),
    (
        theme::MUTED,
        "Shift+click a title to sort by several columns",
    ),
];

/// The free spaces of an area.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Space {
    area: Area,
    /// Otherwise these are the last known numbers
    is_known: bool,
}

fn space_name(place: Place) -> String {
    let name = match place {
        Place::GARAGE => t("underground garage"),
        Place::SHOWROOM => t("showroom"),
        _ => place_name(place),
    };
    let mut letters = name.chars();
    let first = letters.next().into_iter().flat_map(char::to_uppercase);
    first.chain(letters).collect()
}

impl Ui {
    /// Draws the legend, or only measures it. What does not fit goes to the next line. Returns the
    /// height.
    pub fn legend(&self, canvas: Canvas, width: i32, draw: bool) -> i32 {
        let line = self.s(18);
        let (mut x, mut y) = (0, 0);
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        for (color, text) in LEGEND {
            let text = t(text);
            let size = canvas.text_size(text);
            let mark = if color == theme::MUTED { 0 } else { self.s(16) };
            if x > 0 && x + mark + size.cx > width {
                x = 0;
                y += line;
            }
            if draw {
                if mark > 0 {
                    let (top, bottom) = (y + self.s(4), y + self.s(14));
                    canvas.fill_color(
                        RECT {
                            left: x,
                            top,
                            right: x + self.s(10),
                            bottom,
                        },
                        color,
                    );
                }
                canvas.set_text_color(color);
                canvas.text_at(x + mark, y + (line - size.cy) / 2, text);
            }
            x += mark + size.cx + line;
        }
        y + line
    }

    /// Draws the free spaces, or only measures them. Returns the height.
    pub fn draw_spaces(&self, canvas: Canvas, width: i32, draw: bool) -> i32 {
        let line = self.s(18);
        let (mut x, mut y) = (0, 0);
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        let text = |x: i32, y: i32, text: &str, color: u32| {
            if draw {
                let rect = RECT {
                    left: x,
                    top: y,
                    right: width,
                    bottom: y + line,
                };
                canvas.set_text_color(color);
                canvas.text_in(
                    rect,
                    text,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                );
            }
        };
        let title = t("Free spaces:");
        text(0, 0, title, theme::MUTED);
        x += canvas.text_size(title).cx + self.s(16);
        for Space { area, is_known } in self.spaces.get().iter() {
            let (free, total) = (area.free.to_string(), area.total.to_string());
            let name = space_name(area.place);
            let rest = if area.total > 0 {
                format!(" / {total}")
            } else if area.place == Place::TRANSPORTER {
                t("without trailer").to_owned()
            } else {
                t("too far away").to_owned()
            };
            // Room for the highest number, so that the line does not jump
            let (free_width, most) = if area.total > 0 {
                let _bold = canvas.select(&self.theme.bold);
                (canvas.text_size(&free).cx, canvas.text_size(&total).cx)
            } else {
                (0, 0)
            };
            let name_width = canvas.text_size(&name).cx + self.s(6);
            let rest_width = canvas.text_size(&rest).cx;
            if x > 0 && x + name_width + most + rest_width > width {
                x = 0;
                y += line;
            }
            let color = |color| if *is_known { color } else { theme::LOCKED };
            text(x, y, &name, color(theme::TEXT));
            if area.total > 0 {
                let _bold = canvas.select(&self.theme.bold);
                let free_color = if area.free > 0 {
                    theme::NEW
                } else {
                    theme::FULL
                };
                text(x + name_width, y, &free, color(free_color));
            }
            text(x + name_width + free_width, y, &rest, color(theme::MUTED));
            x += name_width + most + rest_width + self.s(24);
        }
        y + line
    }

    /// Takes the free spaces from the vehicle list.
    pub fn show_spaces(&self) {
        let snapshot = self.table.snapshot.get();
        let old = self.spaces.get();
        let areas = if snapshot.error.is_some() {
            &[][..]
        } else {
            &snapshot.areas[..]
        };
        let spaces: Vec<Space> = areas
            .iter()
            .filter(|area| !area.place.is_truck_zone())
            .map(|area| {
                let is_known = area.total > 0 || area.place == Place::TRANSPORTER;
                let last = old.iter().find(|space| space.area.place == area.place);
                let area = last.filter(|_| !is_known).map_or(*area, |space| space.area);
                Space { area, is_known }
            })
            .collect();
        if spaces == *old {
            return;
        }
        self.spaces.set(spaces);
        let control = self.controls.list.spaces;
        let width = control.client_rect().right;
        let height = self.draw_spaces(WindowCanvas::new(control).canvas, width, false);
        if height == self.layout.spaces_height.get() {
            control.invalidate();
        } else {
            self.arrange();
        }
    }
}
