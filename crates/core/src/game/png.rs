//! Writes single-colour RGBA images.
//!
//! The game stores the dirt of a vehicle as 2048 x 2048 PNG masks; a clean vehicle has uniform
//! masks, so no image library is needed.

const SIGNATURE: &[u8] = b"\x89PNG\r\n\x1a\n";

/// The shortest run length for each code from 257 on, and the number of extra bits.
const RUNS: [(usize, u32); 29] = [
    (3, 0),
    (4, 0),
    (5, 0),
    (6, 0),
    (7, 0),
    (8, 0),
    (9, 0),
    (10, 0),
    (11, 1),
    (13, 1),
    (15, 1),
    (17, 1),
    (19, 2),
    (23, 2),
    (27, 2),
    (31, 2),
    (35, 3),
    (43, 3),
    (51, 3),
    (59, 3),
    (67, 4),
    (83, 4),
    (99, 4),
    (115, 4),
    (131, 5),
    (163, 5),
    (195, 5),
    (227, 5),
    (258, 0),
];
const LONGEST_RUN: usize = 258;

/// Writes a deflate block with the fixed Huffman codes.
struct Deflate {
    out: Vec<u8>,
    bits: u32,
    count: u32,
}

impl Deflate {
    fn new() -> Self {
        // The header of a zlib stream, then the start of the only block
        let mut deflate = Self {
            out: vec![0x78, 0x01],
            bits: 0,
            count: 0,
        };
        deflate.put(1, 1);
        deflate.put(1, 2);
        deflate
    }

    fn put(&mut self, value: u32, count: u32) {
        self.bits |= value << self.count;
        self.count += count;
        while self.count >= 8 {
            self.out.push(self.bits as u8);
            self.bits >>= 8;
            self.count -= 8;
        }
    }

    /// Huffman codes start with their highest bit.
    fn code(&mut self, value: u32, count: u32) {
        self.put(value.reverse_bits() >> (32 - count), count);
    }

    fn literal(&mut self, value: u8) {
        match u32::from(value) {
            v @ 0..144 => self.code(0x30 + v, 8),
            v => self.code(0x190 + v - 144, 9),
        }
    }

    /// Repeats the last byte.
    fn repeat(&mut self, len: usize) {
        let index = RUNS.partition_point(|&(shortest, _)| shortest <= len) - 1;
        let (shortest, extra) = RUNS[index];
        match index as u32 {
            i @ 0..23 => self.code(i + 1, 7),
            i => self.code(0xC0 + i - 23, 8),
        }
        self.put((len - shortest) as u32, extra);
        self.code(0, 5); // distance 1
    }

    fn finish(mut self) -> Vec<u8> {
        self.code(0, 7); // end of the block
        if self.count > 0 {
            self.out.push(self.bits as u8);
        }
        self.out
    }
}

fn crc(data: &[u8]) -> u32 {
    !data.iter().fold(!0, |crc, &byte| {
        (0..8).fold(crc ^ u32::from(byte), |crc, _| {
            if crc & 1 != 0 {
                0xEDB8_8320 ^ (crc >> 1)
            } else {
                crc >> 1
            }
        })
    })
}

fn adler(data: &[u8]) -> u32 {
    const MODULUS: u32 = 65521;
    let (low, high) = data.iter().fold((1, 0), |(low, high), &byte| {
        let low = (low + u32::from(byte)) % MODULUS;
        (low, (high + low) % MODULUS)
    });
    high << 16 | low
}

fn compress(raw: &[u8]) -> Vec<u8> {
    let mut deflate = Deflate::new();
    let mut i = 0;
    while i < raw.len() {
        let last = i.checked_sub(1).map(|before| raw[before]);
        let run = raw[i..]
            .iter()
            .take(LONGEST_RUN)
            .take_while(|&&byte| Some(byte) == last)
            .count();
        if run < 3 {
            deflate.literal(raw[i]);
            i += 1;
        } else {
            deflate.repeat(run);
            i += run;
        }
    }
    let mut out = deflate.finish();
    out.extend(adler(raw).to_be_bytes());
    out
}

fn chunk(file: &mut Vec<u8>, kind: &[u8; 4], data: &[u8]) {
    file.extend((data.len() as u32).to_be_bytes());
    let start = file.len();
    file.extend(kind);
    file.extend(data);
    let crc = crc(&file[start..]);
    file.extend(crc.to_be_bytes());
}

/// A square image with one color.
pub fn uniform(size: u32, rgba: [u8; 4]) -> Vec<u8> {
    // Row filters: the first row stores one pixel and zeros ("Sub"), all others repeat it ("Up"),
    // so the raw data consists almost entirely of zeros.
    let row = size as usize * 4 + 1;
    let mut raw = vec![0; row * size as usize];
    for line in raw.chunks_exact_mut(row) {
        line[0] = 2;
    }
    raw[0] = 1;
    raw[1..5].copy_from_slice(&rgba);

    let [a, b, c, d] = size.to_be_bytes();
    // Width and height, then 8 bits per channel with alpha
    let header = [a, b, c, d, a, b, c, d, 8, 6, 0, 0, 0];
    let mut file = SIGNATURE.to_vec();
    chunk(&mut file, b"IHDR", &header);
    chunk(&mut file, b"IDAT", &compress(&raw));
    chunk(&mut file, b"IEND", &[]);
    file
}

#[cfg(test)]
mod tests {
    use std::fs;
    use std::ptr::null_mut;

    use trainer_common::wide::wide;
    use windows_sys::Win32::Graphics::GdiPlus::{
        GdipBitmapGetPixel, GdipCreateBitmapFromFile, GdipDisposeImage, GdipGetImageHeight,
        GdipGetImageWidth, GdiplusStartup, GdiplusStartupInput, Ok as OK,
    };

    use super::*;
    use crate::settings::testing::TempDir;

    /// Decodes the image with Windows, so that an independent program checks the compression.
    fn check(size: u32, [red, green, blue, alpha]: [u8; 4]) {
        let dir = TempDir::new();
        let file = dir.0.join("image.png");
        fs::write(&file, uniform(size, [red, green, blue, alpha])).unwrap();
        let path = wide(&file);
        let expected = u32::from_be_bytes([alpha, red, green, blue]);
        let mut bitmap = null_mut();
        let (mut width, mut height) = (0, 0);
        // SAFETY: The path is zero-terminated, and the image is valid until it is disposed.
        unsafe {
            assert_eq!(GdipCreateBitmapFromFile(path.as_ptr(), &mut bitmap), OK);
            assert_eq!(GdipGetImageWidth(bitmap.cast(), &mut width), OK);
            assert_eq!(GdipGetImageHeight(bitmap.cast(), &mut height), OK);
            assert_eq!((width, height), (size, size));
            for x in [0, size / 2, size - 1] {
                let mut color = 0;
                let y = size - 1 - x;
                assert_eq!(
                    GdipBitmapGetPixel(bitmap, x as i32, y as i32, &mut color),
                    OK
                );
                assert_eq!(color, expected);
            }
            GdipDisposeImage(bitmap.cast());
        }
    }

    #[test]
    fn windows_reads_the_images() {
        let mut token = 0;
        let input = GdiplusStartupInput {
            GdiplusVersion: 1,
            ..Default::default()
        };
        // SAFETY: The structure is complete; GDI+ stays until the process ends.
        unsafe { assert_eq!(GdiplusStartup(&mut token, &input, null_mut()), OK) };
        check(1, [1, 2, 3, 255]);
        check(3, [200, 150, 144, 143]);
        check(64, [255, 0, 128, 255]);
        check(2048, [0, 0, 0, 0]); // the masks of a clean vehicle
        check(2048, [0, 0, 0, 255]);
    }
}
