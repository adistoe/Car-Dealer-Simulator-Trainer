//! Languages of the window.
//!
//! The code uses the English texts and `t` looks up the translation. A new language needs a table
//! like `german::TEXTS` and an entry in `LANGUAGES`.

mod german;

use std::cell::Cell;
use std::collections::HashMap;
use std::fmt::Display;
use std::sync::LazyLock;

type Table = LazyLock<HashMap<&'static str, &'static str>>;

pub struct Language {
    pub code: &'static str,
    pub name: &'static str,
    table: Table,
}

pub static LANGUAGES: [Language; 2] = [
    Language {
        code: "en",
        name: "English",
        table: LazyLock::new(HashMap::new),
    },
    Language {
        code: "de",
        name: "Deutsch",
        table: LazyLock::new(|| german::TEXTS.iter().copied().collect()),
    },
];

thread_local! {
    /// The language of the window that runs on this thread
    static CURRENT: Cell<&'static Language> = const { Cell::new(&LANGUAGES[0]) };
}

/// Selects a language by a code such as "de" or "de-CH". Unknown ones use English.
pub fn select(code: &str) {
    let language = LANGUAGES
        .iter()
        .find(|language| code.starts_with(language.code));
    CURRENT.set(language.unwrap_or(&LANGUAGES[0]));
}

/// The text in the selected language.
pub fn t(text: &str) -> &str {
    CURRENT.get().table.get(text).copied().unwrap_or(text)
}

/// Like `t`, and puts the arguments in the place of `{0}`, `{1}` and so on.
pub fn tf(text: &str, args: &[&dyn Display]) -> String {
    let mut rest = t(text);
    let mut result = String::with_capacity(rest.len());
    while let Some(start) = rest.find('{') {
        let end = rest[start..].find('}').map(|len| start + len);
        let arg = end.and_then(|end| args.get(rest[start + 1..end].parse::<usize>().ok()?));
        result.push_str(&rest[..start]);
        match (arg, end) {
            (Some(arg), Some(end)) => {
                result.push_str(&arg.to_string());
                rest = &rest[end + 1..];
            }
            _ => {
                result.push('{');
                rest = &rest[start + 1..];
            }
        }
    }
    result + rest
}

#[cfg(test)]
mod tests {
    use super::*;

    fn placeholders(text: &str) -> Vec<&str> {
        let mut found: Vec<&str> = text
            .split('{')
            .skip(1)
            .filter_map(|part| part.split_once('}'))
            .map(|p| p.0)
            .collect();
        found.sort_unstable();
        found
    }

    #[test]
    fn placeholders_match() {
        for (text, translation) in german::TEXTS {
            assert_eq!(placeholders(text), placeholders(translation), "{text}");
        }
    }

    #[test]
    fn nothing_is_empty_or_twice() {
        assert!(
            german::TEXTS
                .iter()
                .all(|(text, translation)| text.is_empty() == translation.is_empty())
        );
        assert_eq!(LANGUAGES[1].table.len(), german::TEXTS.len());
    }

    #[test]
    fn selection() {
        select("de-CH");
        assert_eq!(t("Vehicle"), "Fahrzeug");
        assert_eq!(t("not translated"), "not translated");
        select("fr");
        assert_eq!(t("Vehicle"), "Vehicle");
        select("");
        assert_eq!(t("Vehicle"), "Vehicle");
    }

    #[test]
    fn arguments() {
        select("en");
        assert_eq!(tf("{1} of {0}", &[&5, &2]), "2 of 5");
        assert_eq!(tf("{0} left", &[&"{1}", &"x"]), "{1} left");
        assert_eq!(tf("{2} and {", &[&1]), "{2} and {");
    }
}
