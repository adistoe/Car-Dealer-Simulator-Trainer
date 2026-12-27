//! Shapes with smooth edges, drawn by GDI+.

use std::ptr::null_mut;

use windows_sys::Win32::Foundation::{COLORREF, RECT};
use windows_sys::Win32::Graphics::GdiPlus::{
    DashCapRound, FillModeWinding, GdipAddPathArc, GdipClosePathFigure, GdipCreateFromHDC,
    GdipCreatePath, GdipCreatePen1, GdipCreateSolidFill, GdipDeleteBrush, GdipDeleteGraphics,
    GdipDeletePath, GdipDeletePen, GdipDrawLines, GdipDrawPath, GdipFillPath,
    GdipSetPenLineCap197819, GdipSetPenLineJoin, GdipSetPixelOffsetMode, GdipSetSmoothingMode,
    GdiplusShutdown, GdiplusStartup, GdiplusStartupInput, GpGraphics, LineCapRound, LineJoinRound,
    PixelOffsetModeHalf, PointF, SmoothingModeAntiAlias, UnitPixel,
};

use super::gdi::Canvas;
use crate::log;

/// GDI+ until it is dropped.
pub struct GdiPlus(usize);

impl GdiPlus {
    pub fn start() -> Option<Self> {
        let input = GdiplusStartupInput {
            GdiplusVersion: 1,
            ..Default::default()
        };
        let mut token = 0;
        // SAFETY: The structure is complete; without an output the background thread is allowed.
        let status = unsafe { GdiplusStartup(&mut token, &input, null_mut()) };
        if status != 0 {
            log!("GDI+ is not available ({status})");
        }
        (status == 0).then_some(Self(token))
    }
}

impl Drop for GdiPlus {
    fn drop(&mut self) {
        // SAFETY: Everything that was drawn has released its objects.
        unsafe { GdiplusShutdown(self.0) };
    }
}

fn argb(color: COLORREF) -> u32 {
    let [red, green, blue, _] = color.to_le_bytes();
    u32::from_be_bytes([255, red, green, blue])
}

impl Canvas {
    fn with_graphics(self, draw: impl FnOnce(*mut GpGraphics)) {
        let mut graphics = null_mut();
        // SAFETY: The graphics are valid if they were created, and deleted at the end.
        unsafe {
            if GdipCreateFromHDC(self.0, &mut graphics) != 0 {
                return;
            }
            GdipSetSmoothingMode(graphics, SmoothingModeAntiAlias);
            GdipSetPixelOffsetMode(graphics, PixelOffsetModeHalf);
            draw(graphics);
            GdipDeleteGraphics(graphics);
        }
    }

    /// A filled box with round corners and an optional edge of a color and a width.
    pub fn smooth_box(
        self,
        rect: RECT,
        radius: i32,
        fill: COLORREF,
        edge: Option<(COLORREF, i32)>,
    ) {
        let inset = edge.map_or(0.0, |(_, width)| width as f32 / 2.0);
        let (left, top) = (rect.left as f32 + inset, rect.top as f32 + inset);
        let (right, bottom) = (rect.right as f32 - inset, rect.bottom as f32 - inset);
        if right <= left || bottom <= top {
            return;
        }
        let size = (2.0 * radius as f32).min(right - left).min(bottom - top);
        self.with_graphics(|graphics| {
            let (mut path, mut brush, mut pen) = (null_mut(), null_mut(), null_mut());
            // SAFETY: All objects are created here and deleted at the end. Calls with an object
            // that could not be created only return an error.
            unsafe {
                GdipCreatePath(FillModeWinding, &mut path);
                for (x, y, angle) in [
                    (left, top, 180.0),
                    (right - size, top, 270.0),
                    (right - size, bottom - size, 0.0),
                    (left, bottom - size, 90.0),
                ] {
                    GdipAddPathArc(path, x, y, size, size, angle, 90.0);
                }
                GdipClosePathFigure(path);
                GdipCreateSolidFill(argb(fill), &mut brush);
                GdipFillPath(graphics, brush.cast(), path);
                GdipDeleteBrush(brush.cast());
                if let Some((color, width)) = edge {
                    GdipCreatePen1(argb(color), width as f32, UnitPixel, &mut pen);
                    GdipDrawPath(graphics, pen, path);
                    GdipDeletePen(pen);
                }
                GdipDeletePath(path);
            }
        });
    }

    /// Connected lines with round ends.
    pub fn smooth_lines(self, points: &[(f32, f32)], color: COLORREF, width: f32) {
        let points: Vec<PointF> = points.iter().map(|&(X, Y)| PointF { X, Y }).collect();
        self.with_graphics(|graphics| {
            let mut pen = null_mut();
            // SAFETY: The pen is deleted at the end, and the number matches the points.
            unsafe {
                GdipCreatePen1(argb(color), width, UnitPixel, &mut pen);
                GdipSetPenLineCap197819(pen, LineCapRound, LineCapRound, DashCapRound);
                GdipSetPenLineJoin(pen, LineJoinRound);
                GdipDrawLines(graphics, pen, points.as_ptr(), points.len() as i32);
                GdipDeletePen(pen);
            }
        });
    }
}
