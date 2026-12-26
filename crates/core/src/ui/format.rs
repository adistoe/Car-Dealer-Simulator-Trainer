//! Formats and compares numbers and texts.

use std::cmp::Ordering;

use trainer_common::wide::wide;
use windows_sys::Win32::Globalization::{
    CSTR_GREATER_THAN, CSTR_LESS_THAN, CompareStringW, LOCALE_USER_DEFAULT, NORM_IGNORECASE,
    SORT_DIGITSASNUMBERS,
};

/// 0.999 -> 99 %, only perfect vehicles show 100.
pub fn percent(value: f64) -> String {
    format!("{} %", (value * 100.0 + 0.0001).floor() as i64)
}

/// 1234567 -> 1'234'567
pub fn number(value: f64) -> String {
    let value = value.round() as i64;
    let digits = value.unsigned_abs().to_string();
    let mut text = String::from(if value < 0 { "-" } else { "" });
    for (index, digit) in digits.chars().enumerate() {
        if index > 0 && (digits.len() - index).is_multiple_of(3) {
            text.push('\'');
        }
        text.push(digit);
    }
    text
}

/// Like `number`, with a plus for a gain.
pub fn signed(value: f64) -> String {
    let sign = if value.round() > 0.0 { "+" } else { "" };
    format!("{sign}{}", number(value))
}

/// Compares like the Explorer: without upper and lower case, and numbers by their value.
pub fn compare(a: &str, b: &str) -> Ordering {
    let (a, b) = (wide(a), wide(b));
    let flags = NORM_IGNORECASE | SORT_DIGITSASNUMBERS;
    // SAFETY: Both texts are zero-terminated.
    match unsafe { CompareStringW(LOCALE_USER_DEFAULT, flags, a.as_ptr(), -1, b.as_ptr(), -1) } {
        CSTR_LESS_THAN => Ordering::Less,
        CSTR_GREATER_THAN => Ordering::Greater,
        _ => Ordering::Equal,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn percentages() {
        assert_eq!(percent(0.0), "0 %");
        assert_eq!(percent(1.0), "100 %");
        assert_eq!(percent(0.999), "99 %");
        assert_eq!(percent(0.29), "29 %"); // 0.29 * 100 is slightly below 29
    }

    #[test]
    fn thousands() {
        assert_eq!(number(0.0), "0");
        assert_eq!(number(999.0), "999");
        assert_eq!(number(1000.0), "1'000");
        assert_eq!(number(1_234_567.0), "1'234'567");
        assert_eq!(number(-1234.4), "-1'234");
        assert_eq!(number(-0.4), "0");
    }

    #[test]
    fn signs() {
        assert_eq!(signed(1500.0), "+1'500");
        assert_eq!(signed(-1500.0), "-1'500");
        assert_eq!(signed(0.2), "0");
    }

    #[test]
    fn order() {
        assert_eq!(compare("Lot 9", "lot 10"), Ordering::Less);
        assert_eq!(compare("ABC", "abc"), Ordering::Equal);
        assert_eq!(compare("b", "A"), Ordering::Greater);
    }
}
