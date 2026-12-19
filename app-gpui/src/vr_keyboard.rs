//! The keyboard in the headset (vr_panel.rs): shown while a text field has the focus, as there is no other one to type
//! with there. It finds its own keys under the pointer instead of taking GPUI's mouse events: a press on it must not
//! count as one beside the popup or the field it types into, which would close them.
use gpui::{
    Bounds, FontWeight, Keystroke, Modifiers, Pixels, Point, div, point, prelude::*, px, rgb, rgba,
    size,
};
use std::time::{Duration, Instant};

const UNIT: f32 = 58.0;
const GAP: f32 = 6.0;
const PAD: f32 = 12.0;
const KEY_HEIGHT: f32 = 50.0;
/// Units across, counted with the gaps between them
const COLUMNS: f32 = 15.0;
const MARGIN: f32 = 14.0;

const ROWS: [(&str, &str); 4] = [
    ("`1234567890-=", "~!@#$%^&*()_+"),
    ("qwertyuiop[]\\", "QWERTYUIOP{}|"),
    ("asdfghjkl;'", "ASDFGHJKL:\""),
    ("zxcvbnm,./", "ZXCVBNM<>?"),
];
/// How far each row's letters start from the left edge, in units: where a keyboard has Tab, Caps Lock and Shift
const INDENT: [f32; 4] = [0.0, 1.0, 1.5, 2.0];

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Key {
    Char(char, char),
    Shift,
    Delete,
    Space,
    Paste,
    Done,
}

/// What a key asks of the window
#[derive(Debug, PartialEq)]
pub enum Press {
    Type(Keystroke),
    /// The last key: Return, and the keyboard goes
    Done,
}

#[derive(Default)]
pub struct Keyboard {
    shift: bool,
    hovered: Option<Key>,
    held: Option<(Key, Instant)>,
    /// Over the field's window at its top, as the field is in its lower half
    top: bool,
    /// The key a gamepad is on, by its place in [`keys`]
    chosen: Option<usize>,
}

pub fn keys() -> Vec<(Key, Bounds<Pixels>)> {
    let place = |row: usize, column: f32, width: f32| {
        Bounds::new(
            point(
                px(PAD + column * (UNIT + GAP)),
                px(PAD + row as f32 * (KEY_HEIGHT + GAP)),
            ),
            size(px(width * (UNIT + GAP) - GAP), px(KEY_HEIGHT)),
        )
    };
    let mut keys = Vec::new();
    for (row, (plain, shifted)) in ROWS.iter().enumerate() {
        for (index, (a, b)) in plain.chars().zip(shifted.chars()).enumerate() {
            keys.push((Key::Char(a, b), place(row, INDENT[row] + index as f32, 1.0)));
        }
    }
    keys.push((Key::Delete, place(0, 13.0, 2.0)));
    keys.push((Key::Shift, place(3, 0.0, 2.0)));
    keys.push((Key::Shift, place(3, 12.0, 3.0)));
    keys.push((Key::Paste, place(4, 0.0, 2.5)));
    keys.push((Key::Space, place(4, 2.5, 9.0)));
    keys.push((Key::Done, place(4, 11.5, 3.5)));
    keys
}

impl Keyboard {
    pub fn size() -> gpui::Size<Pixels> {
        size(
            px(COLUMNS * (UNIT + GAP) - GAP + 2.0 * PAD),
            px(5.0 * (KEY_HEIGHT + GAP) - GAP + 2.0 * PAD),
        )
    }

    /// Where it is in a window of size `window`
    pub fn bounds(&self, window: gpui::Size<Pixels>) -> Bounds<Pixels> {
        let own = Self::size();
        let y = if self.top {
            px(MARGIN)
        } else {
            window.height - own.height - px(MARGIN)
        };
        Bounds::new(point((window.width - own.width) / 2.0, y), own)
    }

    /// A field at `field` got the focus: the keyboard starts over, on the half of the window the field is not in
    pub fn open(&mut self, field: Bounds<Pixels>, window: gpui::Size<Pixels>) {
        *self = Self::default();
        self.top = self.bounds(window).intersects(&field);
    }

    fn key_at(&self, window: gpui::Size<Pixels>, at: Point<Pixels>) -> Option<Key> {
        let at = at - self.bounds(window).origin;
        keys()
            .into_iter()
            .find(|(_, bounds)| bounds.contains(&at))
            .map(|(key, _)| key)
    }

    /// The pointer is at `at`. Returns whether the look changed.
    pub fn hover(&mut self, window: gpui::Size<Pixels>, at: Option<Point<Pixels>>) -> bool {
        let hovered = at.and_then(|at| self.key_at(window, at));
        std::mem::replace(&mut self.hovered, hovered) != hovered
    }

    pub fn down(&mut self, window: gpui::Size<Pixels>, at: Point<Pixels>) -> Option<Press> {
        let key = self.key_at(window, at)?;
        self.held = Some((key, Instant::now() + Duration::from_millis(450)));
        self.press(key)
    }

    pub fn up(&mut self) {
        self.held = None;
    }

    /// Delete goes on while it is held
    pub fn repeat(&mut self, now: Instant) -> Option<Press> {
        let (key, due) = self.held?;
        if key != Key::Delete || now < due {
            return None;
        }
        self.held = Some((key, now + Duration::from_millis(60)));
        self.press(key)
    }

    /// A gamepad goes to the next key that way. It starts at G, in the middle.
    pub fn step(&mut self, dir: crate::pad::Dir) {
        let keys = keys();
        let Some(at) = self.chosen else {
            self.chosen = keys.iter().position(|(key, _)| *key == Key::Char('g', 'G'));
            return;
        };
        let from = keys[at].1;
        let next = keys
            .iter()
            .enumerate()
            .filter(|(index, _)| *index != at)
            .filter_map(|(index, (_, to))| {
                crate::pad::distance(&from, to, dir).map(|far| (far, index))
            })
            .min_by(|a, b| a.0.total_cmp(&b.0));
        if let Some((_, index)) = next {
            self.chosen = Some(index);
        }
    }

    pub fn press_chosen(&mut self) -> Option<Press> {
        let Some(at) = self.chosen else {
            self.step(crate::pad::Dir::Down);
            return None;
        };
        self.press(keys()[at].0)
    }

    pub fn shift(&mut self) -> Option<Press> {
        self.press(Key::Shift)
    }

    fn press(&mut self, key: Key) -> Option<Press> {
        let named = |name: &str| Keystroke {
            key: name.to_owned(),
            ..Default::default()
        };
        Some(match key {
            Key::Char(plain, shifted) => {
                let shift = std::mem::take(&mut self.shift);
                let typed = if shift { shifted } else { plain };
                Press::Type(Keystroke {
                    modifiers: Modifiers {
                        shift,
                        ..Default::default()
                    },
                    key: plain.to_string(),
                    key_char: Some(typed.to_string()),
                })
            }
            Key::Shift => {
                self.shift = !self.shift;
                return None;
            }
            Key::Delete => Press::Type(named("backspace")),
            Key::Space => Press::Type(Keystroke {
                key_char: Some(" ".into()),
                ..named("space")
            }),
            Key::Paste => Press::Type(Keystroke {
                modifiers: Modifiers {
                    platform: true,
                    ..Default::default()
                },
                ..named("v")
            }),
            Key::Done => Press::Done,
        })
    }

    pub fn render(&self, window: gpui::Size<Pixels>) -> gpui::Div {
        let bounds = self.bounds(window);
        div()
            .absolute()
            .left(bounds.origin.x)
            .top(bounds.origin.y)
            .w(bounds.size.width)
            .h(bounds.size.height)
            .rounded(px(18.0))
            .border_1()
            .border_color(rgba(0xffffff26))
            .bg(rgb(0x15161a))
            .shadow_lg()
            .children(keys().into_iter().enumerate().map(|(index, (key, at))| {
                let chosen = self.chosen == Some(index);
                let lit = self.hovered == Some(key) || chosen;
                let strong = match key {
                    Key::Done => true,
                    Key::Shift => self.shift,
                    _ => false,
                };
                div()
                    .absolute()
                    .left(at.origin.x)
                    .top(at.origin.y)
                    .w(at.size.width)
                    .h(at.size.height)
                    .flex()
                    .items_center()
                    .justify_center()
                    .rounded(px(9.0))
                    .when(chosen, |key| key.border_3().border_color(rgb(0xffffff)))
                    .bg(rgb(match (strong, lit) {
                        (true, true) => 0x8a80ff,
                        (true, false) => 0x6c5ff5,
                        (false, true) => 0x4a4d57,
                        (false, false) => 0x2a2c33,
                    }))
                    .text_color(rgb(0xffffff))
                    .text_size(px(if matches!(key, Key::Char(..)) {
                        21.0
                    } else {
                        15.0
                    }))
                    .font_weight(FontWeight::SEMIBOLD)
                    .child(match key {
                        Key::Char(plain, shifted) => {
                            if self.shift { shifted } else { plain }.to_string()
                        }
                        Key::Shift => "⇧".to_owned(),
                        Key::Delete => "⌫".to_owned(),
                        Key::Space => String::new(),
                        Key::Paste => t!("Paste").to_owned(),
                        Key::Done => t!("Done").to_owned(),
                    })
            }))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const WINDOW: gpui::Size<Pixels> = gpui::Size {
        width: px(1120.0),
        height: px(720.0),
    };

    fn center(keyboard: &Keyboard, key: Key) -> Point<Pixels> {
        let (_, bounds) = keys().into_iter().find(|(k, _)| *k == key).unwrap();
        keyboard.bounds(WINDOW).origin + bounds.center()
    }

    #[test]
    fn keys_lie_inside_the_keyboard_without_touching_each_other() {
        let all = keys();
        let whole = Bounds::new(Point::default(), Keyboard::size());
        for (i, (key, bounds)) in all.iter().enumerate() {
            assert!(
                whole.contains(&bounds.origin) && whole.contains(&bounds.bottom_right()),
                "{key:?}"
            );
            for (other, with) in &all[i + 1..] {
                assert!(!bounds.intersects(with), "{key:?} and {other:?}");
            }
        }
        assert!(Keyboard::size().width < WINDOW.width && Keyboard::size().height < WINDOW.height);
    }

    #[test]
    fn shift_holds_for_one_character() {
        let mut keyboard = Keyboard::default();
        let typed = |press: Option<Press>| match press {
            Some(Press::Type(key)) => key.key_char.unwrap(),
            other => panic!("{other:?}"),
        };
        let (one, shift) = (
            center(&keyboard, Key::Char('1', '!')),
            center(&keyboard, Key::Shift),
        );
        assert_eq!(typed(keyboard.down(WINDOW, one)), "1");
        assert_eq!(keyboard.down(WINDOW, shift), None);
        assert_eq!(typed(keyboard.down(WINDOW, one)), "!");
        assert_eq!(typed(keyboard.down(WINDOW, one)), "1");
        let done = center(&keyboard, Key::Done);
        assert_eq!(keyboard.down(WINDOW, done), Some(Press::Done));
    }

    #[test]
    fn it_leaves_the_field_in_view() {
        let mut keyboard = Keyboard::default();
        for y in [40.0, 350.0, 660.0] {
            let field = Bounds::new(point(px(300.0), px(y)), size(px(400.0), px(30.0)));
            keyboard.open(field, WINDOW);
            assert!(!keyboard.bounds(WINDOW).intersects(&field), "{y}");
        }
    }

    #[test]
    fn only_delete_repeats() {
        let mut keyboard = Keyboard::default();
        let later = Instant::now() + Duration::from_secs(1);
        let a = center(&keyboard, Key::Char('a', 'A'));
        keyboard.down(WINDOW, a);
        assert_eq!(keyboard.repeat(later), None);
        let delete = center(&keyboard, Key::Delete);
        keyboard.down(WINDOW, delete);
        assert_eq!(keyboard.repeat(Instant::now()), None);
        assert!(keyboard.repeat(later).is_some());
        keyboard.up();
        assert_eq!(keyboard.repeat(later), None);
    }
}
