//! A game's environment variables (`/game-tuning`'s `env`) as entries: the text is split as the backend's
//! `next_token` (game_tuning.c) splits it, so Game Settings can list, edit and remove one variable and leave the
//! others as they were written. The backend still checks every text it is sent.

/// One variable: `NAME=value`, or `-NAME`, which takes one out of the game's environment (no value).
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Entry {
    pub name: String,
    pub value: Option<String>,
    /// as it was written, quotes and all
    pub text: String,
}

/// The text's entries: split on whitespace, where "…" (with \" and \\) and '…' keep spaces. None where a quote is
/// not closed.
pub fn entries(text: &str) -> Option<Vec<Entry>> {
    let mut out = Vec::new();
    let mut raw = String::new();
    let mut plain = String::new();
    let mut quote = None;
    let mut chars = text.chars().peekable();
    while let Some(c) = chars.next() {
        if quote.is_none() && c.is_whitespace() {
            if !raw.is_empty() {
                out.push(entry(std::mem::take(&mut raw), std::mem::take(&mut plain)));
            }
            continue;
        }
        raw.push(c);
        match (quote, c) {
            (None, '"' | '\'') => quote = Some(c),
            (Some(open), c) if c == open => quote = None,
            (Some('"'), '\\') if matches!(chars.peek(), Some('"' | '\\')) => {
                let escaped = chars.next().unwrap_or_default();
                raw.push(escaped);
                plain.push(escaped);
            }
            _ => plain.push(c),
        }
    }
    if quote.is_some() {
        return None;
    }
    if !raw.is_empty() {
        out.push(entry(raw, plain));
    }
    Some(out)
}

fn entry(text: String, plain: String) -> Entry {
    let (name, value) = match plain.strip_prefix('-') {
        Some(name) => (name.to_owned(), None),
        None => match plain.split_once('=') {
            Some((name, value)) => (name.to_owned(), Some(value.to_owned())),
            None => (plain, None),
        },
    };
    Entry { name, value, text }
}

fn join(entries: &[Entry]) -> String {
    entries
        .iter()
        .map(|entry| entry.text.as_str())
        .collect::<Vec<_>>()
        .join(" ")
}

/// The text without one variable.
pub fn without(text: &str, name: &str) -> String {
    let Some(mut all) = entries(text) else {
        return text.to_owned();
    };
    all.retain(|entry| entry.name != name);
    join(&all)
}

/// The text with `typed` (one entry or more) added. A variable it names again takes the new value.
pub fn added(text: &str, typed: &str) -> String {
    let Some(new) = entries(typed) else {
        // an open quote: the backend says so
        return typed.to_owned();
    };
    let mut all = entries(text).unwrap_or_default();
    all.retain(|entry| new.iter().all(|new| new.name != entry.name));
    all.extend(new);
    join(&all)
}

/// The text with the variable `name` written as `typed`, in its place in the list.
pub fn edited(text: &str, name: &str, typed: &str) -> String {
    let Some(new) = entries(typed) else {
        return typed.to_owned();
    };
    let mut all = Vec::new();
    for entry in entries(text).unwrap_or_default() {
        if entry.name == name {
            all.extend(new.iter().cloned());
        } else if new.iter().all(|new| new.name != entry.name) {
            all.push(entry);
        }
    }
    join(&all)
}

#[cfg(test)]
mod tests {
    use super::*;

    const TEXT: &str = r#"A=1 B="two words" -C D='it "is"' E="a \" b""#;

    #[test]
    fn a_text_splits_as_the_backend_splits_it() {
        let all = entries(TEXT).unwrap();
        let shown: Vec<_> = all
            .iter()
            .map(|e| (e.name.as_str(), e.value.as_deref()))
            .collect();
        assert_eq!(
            shown,
            [
                ("A", Some("1")),
                ("B", Some("two words")),
                ("C", None),
                ("D", Some(r#"it "is""#)),
                ("E", Some(r#"a " b"#)),
            ]
        );
        assert_eq!(join(&all), TEXT);
        assert_eq!(entries("  \n "), Some(vec![]));
        assert_eq!(entries(r#"A="open B=1"#), None);
        // a value keeps its own equals signs, and may be empty
        let all = entries(r#"DXVK_CONFIG="d3d9.shaderModel = 3" EMPTY="#).unwrap();
        assert_eq!(all[0].value.as_deref(), Some("d3d9.shaderModel = 3"));
        assert_eq!(all[1].value.as_deref(), Some(""));
    }

    #[test]
    fn one_variable_changes_and_the_others_stay_as_written() {
        assert_eq!(without(TEXT, "B"), r#"A=1 -C D='it "is"' E="a \" b""#);
        assert_eq!(without(TEXT, "C"), TEXT.replace("-C ", ""));
        assert_eq!(edited("A=1 B=2 C=3", "B", "B=9"), "A=1 B=9 C=3");
        // renamed to one that is in the list: there is one of it
        assert_eq!(edited("A=1 B=2 C=3", "A", "C=9"), "C=9 B=2");
        assert_eq!(added("A=1 B=2", "A=3 -D"), "B=2 A=3 -D");
        assert_eq!(added("", "A=3"), "A=3");
    }

    // it must not swallow the variables after it: the backend gets it alone, refuses it, and nothing is saved
    #[test]
    fn an_open_quote_is_sent_alone() {
        assert_eq!(edited("A=1 B=2", "A", r#"A="1"#), r#"A="1"#);
        assert_eq!(added("A=1", r#"B="1"#), r#"B="1"#);
    }
}
