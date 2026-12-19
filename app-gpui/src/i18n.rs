//! The app's language. `t!("Play")` gives the text in the chosen language, and `t!("{0} is hidden", name)` fills a
//! sentence in: `{0}`, `{1}`… are the arguments, in whatever order the language puts them. A text in a `const` is
//! marked `tn!("Play")` and shown with `i18n::text`.
//!
//! The English text is the key. Each language has `assets/locales/<code>.json`, English text to translation; a text a
//! language lacks shows in English. `i18n-catalog.py` lists the texts the source uses (`assets/locales/en.json`) and
//! checks that every language has each of them.

use std::collections::HashMap;
use std::fmt::Display;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::{LazyLock, OnceLock};

/// The languages MetalSharp offers: code, and its name in the language itself.
pub const LANGUAGES: [(&str, &str); 20] = [
    ("en", "English"),
    ("zh-CN", "简体中文"),
    ("es", "Español"),
    ("hi", "हिन्दी"),
    ("ar", "العربية"),
    ("pt-BR", "Português (Brasil)"),
    ("bn", "বাংলা"),
    ("ru", "Русский"),
    ("ja", "日本語"),
    ("pa", "ਪੰਜਾਬੀ"),
    ("de", "Deutsch"),
    ("jv", "Basa Jawa"),
    ("ko", "한국어"),
    ("fr", "Français"),
    ("te", "తెలుగు"),
    ("vi", "Tiếng Việt"),
    ("tr", "Türkçe"),
    ("ur", "اردو"),
    ("it", "Italiano"),
    ("mr", "मराठी"),
];

/// Each language's file, in `LANGUAGES`' order after English.
const CATALOGS: [&str; 19] = [
    include_str!("../assets/locales/zh-CN.json"),
    include_str!("../assets/locales/es.json"),
    include_str!("../assets/locales/hi.json"),
    include_str!("../assets/locales/ar.json"),
    include_str!("../assets/locales/pt-BR.json"),
    include_str!("../assets/locales/bn.json"),
    include_str!("../assets/locales/ru.json"),
    include_str!("../assets/locales/ja.json"),
    include_str!("../assets/locales/pa.json"),
    include_str!("../assets/locales/de.json"),
    include_str!("../assets/locales/jv.json"),
    include_str!("../assets/locales/ko.json"),
    include_str!("../assets/locales/fr.json"),
    include_str!("../assets/locales/te.json"),
    include_str!("../assets/locales/vi.json"),
    include_str!("../assets/locales/tr.json"),
    include_str!("../assets/locales/ur.json"),
    include_str!("../assets/locales/it.json"),
    include_str!("../assets/locales/mr.json"),
];

/// Each language's texts, read when the language is first used: only the chosen one costs memory.
static TRANSLATIONS: LazyLock<Vec<OnceLock<HashMap<String, String>>>> =
    LazyLock::new(|| CATALOGS.iter().map(|_| OnceLock::new()).collect());

/// The texts of the language at `index` of `CATALOGS`.
fn catalog(index: usize) -> Option<&'static HashMap<String, String>> {
    let texts = TRANSLATIONS.get(index)?;
    Some(texts.get_or_init(|| serde_json::from_str(CATALOGS[index]).unwrap_or_default()))
}

/// The chosen language's place in `LANGUAGES`.
static LANGUAGE: AtomicUsize = AtomicUsize::new(0);

/// Chooses the language by its code; an unknown code is English.
pub fn set_language(code: &str) {
    let index = LANGUAGES
        .iter()
        .position(|(language, _)| *language == code)
        .unwrap_or(0);
    LANGUAGE.store(index, Ordering::Relaxed);
}

/// The chosen language's code.
pub fn language() -> &'static str {
    LANGUAGES[LANGUAGE.load(Ordering::Relaxed).min(LANGUAGES.len() - 1)].0
}

fn translated(english: &str) -> Option<&'static str> {
    let index = LANGUAGE.load(Ordering::Relaxed);
    let text = catalog(index.checked_sub(1)?)?.get(english)?;
    (!text.is_empty()).then_some(text.as_str())
}

/// `english` in the chosen language (`t!`).
pub fn text(english: &'static str) -> &'static str {
    translated(english).unwrap_or(english)
}

/// As `text`, for a text made at run time (a backend label, say) that the languages may have.
pub fn text_of(english: &str) -> String {
    translated(english).unwrap_or(english).to_owned()
}

/// `english` in the chosen language with `{0}`, `{1}`… replaced by the arguments (`t!`).
pub fn format(english: &'static str, arguments: &[&dyn Display]) -> String {
    let template = text(english);
    let mut out = String::with_capacity(template.len() + 16);
    let mut rest = template;
    while let Some(open) = rest.find('{') {
        out.push_str(&rest[..open]);
        let after = &rest[open + 1..];
        let argument = after
            .find('}')
            .and_then(|close| Some((close, after[..close].parse::<usize>().ok()?)))
            .and_then(|(close, index)| Some((close, arguments.get(index)?)));
        match argument {
            Some((close, argument)) => {
                out.push_str(&argument.to_string());
                rest = &after[close + 1..];
            }
            None => {
                out.push('{');
                rest = after;
            }
        }
    }
    out.push_str(rest);
    out
}

/// `t!("Play")` is the text in the chosen language; `t!("{0} of {1}", done, total)` fills it in.
#[macro_export]
macro_rules! t {
    ($english:literal) => {
        $crate::i18n::text($english)
    };
    ($english:literal, $($argument:expr),+ $(,)?) => {
        $crate::i18n::format($english, &[$(&$argument as &dyn ::std::fmt::Display),+])
    };
}

/// Marks a text for the languages where `t!` cannot run (a `const`, a table); show it with `i18n::text`.
#[macro_export]
macro_rules! tn {
    ($english:literal) => {
        $english
    };
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_sentence_takes_its_arguments_in_any_order() {
        assert_eq!(format("{0} of {1}", &[&3, &"ten"]), "3 of ten");
        assert_eq!(format("{1}: {0} {0}", &[&"a", &"b"]), "b: a a");
        // what is not an argument stays as written
        assert_eq!(format("{2} {x} {", &[&1]), "{2} {x} {");
    }

    #[test]
    fn every_language_has_a_catalog_that_parses() {
        assert_eq!(CATALOGS.len() + 1, LANGUAGES.len());
        for (catalog, (code, _)) in CATALOGS.iter().zip(&LANGUAGES[1..]) {
            let parsed: Result<HashMap<String, String>, _> = serde_json::from_str(catalog);
            assert!(parsed.is_ok(), "{code}'s catalog is not valid JSON");
        }
    }

    // A translation keeps its sentence's arguments: one that drops or invents `{n}` would show the wrong thing.
    #[test]
    fn translations_keep_their_arguments() {
        let arguments = |text: &str| {
            let mut found: Vec<String> = Vec::new();
            let mut rest = text;
            while let Some(open) = rest.find('{') {
                rest = &rest[open + 1..];
                if let Some(close) = rest.find('}') {
                    if rest[..close].parse::<usize>().is_ok() {
                        found.push(rest[..close].to_owned());
                    }
                }
            }
            found.sort();
            found.dedup();
            found
        };
        for (index, (code, _)) in LANGUAGES[1..].iter().enumerate() {
            for (english, translation) in catalog(index).expect("a catalog for each language") {
                if translation.is_empty() {
                    continue;
                }
                assert_eq!(
                    arguments(english),
                    arguments(translation),
                    "{code}: {english:?} -> {translation:?}"
                );
            }
        }
    }
}
