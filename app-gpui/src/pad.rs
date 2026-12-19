//! The whole app by gamepad, on the Mac and in the VR headset (vr_panel.rs).
//!
//! What can be pressed is written down as it is drawn: [`Pad::on_press`] is `on_click` that also notes where the
//! element is, and dialogs, menus and scrolled areas note themselves the same way. The D-pad and the left stick then
//! go from one such place to the nearest in that direction, with a ring around it, and A does what a click there does.
//! So every page works by gamepad without code of its own, as long as it uses these instead of GPUI's `on_click`,
//! `occlude` and `overflow_y_scroll`.
use crate::vr_keyboard::{Keyboard, Press};
use gpui::{
    AnyWindowHandle, App, AsyncApp, Bounds, ClickEvent, ContentMask, ElementId, FontWeight,
    KeyboardButton, KeyboardClickEvent, MouseDownEvent, MouseMoveEvent, Pixels, Point,
    ScrollHandle, SharedString, WeakEntity, Window, WindowId, canvas, div, point, prelude::*, px,
    quad, rgb, rgba, size,
};
use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::rc::Rc;
use std::time::{Duration, Instant};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Dir {
    Up,
    Down,
    Left,
    Right,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Button {
    Go(Dir),
    /// A, or Cross
    Press,
    /// B, or Circle
    Back,
    /// X, or Square
    Options,
    /// Y, or Triangle
    Switch,
    /// The left and right shoulder
    Previous,
    Next,
    Menu,
    View,
}

type Click = Rc<dyn Fn(&ClickEvent, &mut Window, &mut App)>;
pub type Handler = Rc<dyn Fn(&mut Window, &mut App)>;
pub type Turn = Rc<dyn Fn(Dir, &mut Window, &mut App) -> bool>;
type ButtonHandler = Rc<dyn Fn(&Button, &mut Window, &mut App)>;

#[derive(Clone)]
pub enum Kind {
    Plain,
    /// One of a row of tabs, which the shoulder buttons go through; whether it is the one shown
    Tab(bool),
    /// A text field
    Field,
    /// Takes left and right itself: a slider, the Play page's cards
    Dial(Turn),
}

#[derive(Clone)]
struct Target {
    id: Option<ElementId>,
    bounds: Bounds<Pixels>,
    mask: Bounds<Pixels>,
    kind: Kind,
    /// What a click on it does
    press: Option<Click>,
}

#[derive(Clone)]
enum Item {
    Target(Target),
    /// Nothing under it can be pressed
    Cover(Bounds<Pixels>),
    /// A bar over the top of a scrolled page
    Strip(Bounds<Pixels>),
    /// A dialog or a menu: while it is there, nothing else can be gone to. With what closes it.
    Panel {
        id: Option<ElementId>,
        bounds: Bounds<Pixels>,
        close: Option<Handler>,
    },
    Scroll(Bounds<Pixels>, ScrollHandle),
}

#[derive(Clone, Debug, PartialEq)]
struct Focus {
    id: Option<ElementId>,
    bounds: Bounds<Pixels>,
}

impl Focus {
    fn on(target: &Target) -> Self {
        Self {
            id: target.id.clone(),
            bounds: target.bounds,
        }
    }
}

#[derive(Default)]
struct State {
    items: Vec<Item>,
    /// A gamepad is what the window was last used with: the ring shows
    active: bool,
    focus: Option<Focus>,
    /// The panels that are open, and where the ring was when each opened
    panels: Vec<Option<ElementId>>,
    /// Another page may be coming: what is not found again is not looked for nearby
    turned: bool,
    trail: Vec<Option<Focus>>,
    buttons: Option<ButtonHandler>,
    field: Option<Bounds<Pixels>>,
    keyboard: Option<Keyboard>,
    /// Until when the buttons are explained
    hint: Option<Instant>,
    /// Where the mouse was when the gamepad was last used
    mouse: Option<Point<Pixels>>,
}

thread_local! {
    static BUILDING: RefCell<Vec<Item>> = const { RefCell::new(Vec::new()) };
    static WINDOWS: RefCell<HashMap<WindowId, State>> = RefCell::new(HashMap::new());
    /// The window being drawn
    static DRAWN: Cell<Option<WindowId>> = const { Cell::new(None) };
    /// The positions of the scrolled areas that have no other handle
    static HANDLES: RefCell<HashMap<(WindowId, ElementId), ScrollHandle>> =
        RefCell::new(HashMap::new());
    /// The key events being dispatched are the gamepad's
    static OWN: Cell<bool> = const { Cell::new(false) };
    static USED: Cell<Option<Instant>> = const { Cell::new(None) };
    static SONY: Cell<bool> = const { Cell::new(false) };
}

fn note(item: Item) {
    BUILDING.with_borrow_mut(|items| items.push(item));
}

fn state<R>(window: &Window, f: impl FnOnce(&mut State) -> R) -> R {
    let id = window.window_handle().window_id();
    WINDOWS.with_borrow_mut(|windows| f(windows.entry(id).or_default()))
}

/// What is being done now was asked for with a gamepad
pub fn recent() -> bool {
    USED.get()
        .is_some_and(|at| at.elapsed() < Duration::from_secs(1))
}

/// A child that fills its parent and draws nothing, but notes where that is
fn noting(make: impl FnOnce(Bounds<Pixels>, Bounds<Pixels>) -> Item + 'static) -> impl IntoElement {
    canvas(
        move |bounds, window, _| {
            let ContentMask { bounds: mask } = window.content_mask();
            note(make(bounds, mask));
        },
        |_, _, _, _| {},
    )
    .absolute()
    .top_0()
    .left_0()
    .size_full()
}

/// Notes each link of a text whose links are at `ranges`. Comes after the text.
pub fn links(
    text: gpui::TextLayout,
    ranges: Vec<std::ops::Range<usize>>,
    press: impl Fn(usize, &mut App) + 'static,
) -> impl IntoElement {
    let press = Rc::new(press);
    canvas(
        move |_, window, _| {
            let mask = window.content_mask().bounds;
            let line = text.line_height();
            for (index, range) in ranges.into_iter().enumerate() {
                let press = press.clone();
                let (Some(from), Some(to)) = (
                    text.position_for_index(range.start),
                    text.position_for_index(range.end),
                ) else {
                    continue;
                };
                // of a link over the end of a line, the part on the first one
                let right = if to.y > from.y {
                    text.bounds().right()
                } else {
                    to.x
                };
                note(Item::Target(Target {
                    id: None,
                    bounds: Bounds::new(from, size(right - from.x, line)),
                    mask,
                    kind: Kind::Plain,
                    press: Some(Rc::new(move |_, _, cx| press(index, cx))),
                }));
            }
        },
        |_, _, _, _| {},
    )
    .absolute()
}

/// Elements a gamepad can use
pub trait Pad: InteractiveElement + ParentElement + Sized {
    fn pad_kind(mut self, kind: Kind, press: Option<Click>) -> Self {
        let id = self.interactivity().element_id.clone();
        self.child(noting(move |bounds, mask| {
            Item::Target(Target {
                id,
                bounds,
                mask,
                kind,
                press,
            })
        }))
    }

    /// `on_click`, for the mouse and a gamepad
    fn on_press(self, listener: impl Fn(&ClickEvent, &mut Window, &mut App) + 'static) -> Self
    where
        Self: StatefulInteractiveElement,
    {
        let press: Click = Rc::new(listener);
        let click = press.clone();
        self.on_click(move |event, window, cx| click(event, window, cx))
            .pad_kind(Kind::Plain, Some(press))
    }

    /// `on_press` for one of a row of tabs
    fn on_press_tab(
        self,
        shown: bool,
        listener: impl Fn(&ClickEvent, &mut Window, &mut App) + 'static,
    ) -> Self
    where
        Self: StatefulInteractiveElement,
    {
        let press: Click = Rc::new(listener);
        let click = press.clone();
        self.on_click(move |event, window, cx| click(event, window, cx))
            .pad_kind(Kind::Tab(shown), Some(press))
    }

    /// A text field, which gets the focus
    fn pad_field(self, focus: gpui::FocusHandle) -> Self {
        self.pad_kind(
            Kind::Field,
            Some(Rc::new(move |_, window, _| window.focus(&focus))),
        )
    }

    /// Left and right are `turn`'s as long as it returns true
    fn pad_dial(
        self,
        id: impl Into<ElementId>,
        turn: impl Fn(Dir, &mut Window, &mut App) -> bool + 'static,
        press: Option<Handler>,
    ) -> Self {
        let (id, kind) = (Some(id.into()), Kind::Dial(Rc::new(turn)));
        let press = press.map(|press| {
            Rc::new(move |_: &ClickEvent, window: &mut Window, cx: &mut App| press(window, cx))
                as Click
        });
        self.child(noting(move |bounds, mask| {
            Item::Target(Target {
                id,
                bounds,
                mask,
                kind,
                press,
            })
        }))
    }

    /// `occlude`, over part of the page
    fn pad_cover(self) -> Self {
        self.occlude()
            .child(noting(|bounds, _| Item::Cover(bounds)))
    }

    /// `occlude`, for a bar the page scrolls under
    fn pad_strip(self) -> Self {
        self.occlude()
            .child(noting(|bounds, _| Item::Strip(bounds)))
    }

    /// `occlude`, for a dialog or a menu. Comes before the element's children.
    fn pad_panel(self) -> Self {
        self.pad_panel_with(None)
    }

    /// `pad_panel` with what Back does, taken from `cx.listener`
    fn pad_panel_closed_by(
        self,
        close: impl Fn(&ClickEvent, &mut Window, &mut App) + 'static,
    ) -> Self {
        self.pad_panel_with(Some(Rc::new(move |window, cx| {
            close(&ClickEvent::default(), window, cx)
        })))
    }

    fn pad_panel_with(mut self, close: Option<Handler>) -> Self {
        let id = self.interactivity().element_id.clone();
        self.occlude()
            .child(noting(move |bounds, _| Item::Panel { id, bounds, close }))
    }

    /// `overflow_y_scroll`, which a gamepad scrolls too
    fn scrolls(mut self) -> Self
    where
        Self: StatefulInteractiveElement,
    {
        let id = self.interactivity().element_id.clone();
        let handle = DRAWN.get().zip(id).map_or_else(ScrollHandle::new, |key| {
            HANDLES.with_borrow_mut(|handles| handles.entry(key).or_default().clone())
        });
        self.scrolls_with(&handle)
    }

    /// `scrolls` for an area with a handle of its own, as one with a scroll bar has: `track_scroll` is in it
    fn scrolls_with(self, handle: &ScrollHandle) -> Self
    where
        Self: StatefulInteractiveElement,
    {
        let noted = handle.clone();
        self.overflow_y_scroll()
            .track_scroll(handle)
            .child(noting(move |_, mask| Item::Scroll(mask, noted)))
    }
}

impl<E: InteractiveElement + ParentElement> Pad for E {}

// ---- where the ring goes ----

fn area(bounds: &Bounds<Pixels>) -> f32 {
    f32::from(bounds.size.width).max(0.0) * f32::from(bounds.size.height).max(0.0)
}

fn inside(outer: &Bounds<Pixels>, inner: &Bounds<Pixels>) -> bool {
    let slack = px(1.0);
    inner.left() >= outer.left() - slack
        && inner.top() >= outer.top() - slack
        && inner.right() <= outer.right() + slack
        && inner.bottom() <= outer.bottom() + slack
}

/// The scrolled area a target belongs to, also while it is scrolled out of it. `before` is what was drawn before the
/// target: an area drawn before the panel it is in is the page's behind that.
fn scroll_of(before: &[Item], target: &Target) -> Option<Bounds<Pixels>> {
    let panel = before
        .iter()
        .rposition(|item| matches!(item, Item::Panel { .. }));
    before[panel.unwrap_or(0)..]
        .iter()
        .filter_map(|item| match item {
            Item::Scroll(bounds, _) => Some(*bounds),
            _ => None,
        })
        .filter(|bounds| {
            inside(bounds, &target.mask)
                && target.bounds.left() < bounds.right()
                && target.bounds.right() > bounds.left()
        })
        .min_by(|a, b| area(a).total_cmp(&area(b)))
}

/// The part of the window a target shows in: the area it scrolls in without the bars over that, or what clips it
fn view_of(items: &[Item], index: usize, target: &Target) -> (Bounds<Pixels>, bool) {
    let Some(mut view) = scroll_of(&items[..index], target) else {
        return (target.mask, false);
    };
    for item in &items[index..] {
        if let Item::Strip(strip) = item
            && strip.intersects(&view)
            && strip.top() <= view.top()
        {
            let bottom = view.bottom();
            view.origin.y = strip.bottom();
            view.size.height = bottom - strip.bottom();
        }
    }
    (view, true)
}

/// A place the ring can go to
#[derive(Clone)]
struct Place {
    target: Target,
    view: Bounds<Pixels>,
    /// The area it scrolls in, when it does
    scroll: Option<Bounds<Pixels>>,
    /// Enough of it shows to go there without scrolling
    shows: bool,
    /// On a bar that every page has
    bar: bool,
}

/// The places that can be gone to now: those of the topmost panel, or else the page's
fn places(items: &[Item]) -> Vec<Place> {
    let panel = items
        .iter()
        .enumerate()
        .rev()
        .find_map(|(index, item)| match item {
            Item::Panel { bounds, .. } => Some((index, *bounds)),
            _ => None,
        });
    let mut places: Vec<Place> = Vec::new();
    for (index, item) in items.iter().enumerate() {
        let Item::Target(target) = item else { continue };
        if f32::from(target.bounds.size.width) < 4.0 || f32::from(target.bounds.size.height) < 4.0 {
            continue;
        }
        let (view, scrolls) = view_of(items, index, target);
        let seen = target.bounds.intersect(&view);
        let shows = area(&seen) >= 0.5 * area(&target.bounds).min(area(&view));
        if !scrolls && !shows {
            continue;
        }
        if let Some((at, panel)) = panel {
            let within = if scrolls {
                inside(&panel, &view)
            } else {
                panel.contains(&seen.center())
            };
            if index < at || !within {
                continue;
            }
        }
        let covered = shows
            && items[index..].iter().any(|item| match item {
                Item::Cover(cover) => cover.contains(&seen.center()),
                _ => false,
            });
        if covered {
            continue;
        }
        places.push(Place {
            target: target.clone(),
            view,
            scroll: scrolls.then_some(view),
            shows,
            bar: items[..index].iter().any(|item| match item {
                Item::Cover(bar) | Item::Strip(bar) => bar.contains(&seen.center()),
                _ => false,
            }),
        });
    }
    // A box that is pressed to type in the field in it is that field
    let fields: Vec<Bounds<Pixels>> = places
        .iter()
        .filter(|place| matches!(place.target.kind, Kind::Field))
        .map(|place| place.target.bounds)
        .collect();
    for field in fields {
        let own = area(&field);
        let found = places.iter_mut().find(|place| {
            matches!(place.target.kind, Kind::Plain)
                && inside(&place.target.bounds, &field)
                && area(&place.target.bounds) < 4.0 * own
        });
        if let Some(found) = found {
            found.target.kind = Kind::Field;
            places.retain(|place| {
                place.target.bounds != field || !matches!(place.target.kind, Kind::Field)
            });
        }
    }
    places
}

/// How far `to` is from `from` in direction `dir`, None when it is not that way
pub fn distance(from: &Bounds<Pixels>, to: &Bounds<Pixels>, dir: Dir) -> Option<f32> {
    let span = |bounds: &Bounds<Pixels>, across: bool| -> (f32, f32) {
        if across {
            (bounds.left().into(), bounds.right().into())
        } else {
            (bounds.top().into(), bounds.bottom().into())
        }
    };
    let across = matches!(dir, Dir::Left | Dir::Right);
    let forward = matches!(dir, Dir::Down | Dir::Right);
    let ((a0, a1), (b0, b1)) = (span(from, across), span(to, across));
    let (middle_a, middle_b) = ((a0 + a1) / 2.0, (b0 + b1) / 2.0);
    let ahead = if forward {
        middle_b - middle_a
    } else {
        middle_a - middle_b
    };
    if ahead < 2.0 {
        return None;
    }
    let ((c0, c1), (d0, d1)) = (span(from, !across), span(to, !across));
    let aside = (d0 - c1).max(c0 - d1).max(0.0);
    let shared = c1.min(d1) - c0.max(d0);
    // Beside rather than ahead: in the same row for up and down, the same column for left and right
    let overlap = a1.min(b1) - a0.max(b0);
    if shared <= 0.0 && overlap > 0.5 * (a1 - a0).min(b1 - b0) {
        return None;
    }
    let gap = if forward { b0 - a1 } else { a0 - b1 }.max(0.0);
    let middles = ((c0 + c1) - (d0 + d1)).abs() / 2.0;
    Some(gap + 2.5 * aside + 0.15 * middles + 0.05 * ahead)
}

/// The place to go to from `from`. Up and down go through all of a scrolled area before they leave it.
fn nearest<'a>(places: &'a [Place], from: &Place, dir: Dir) -> Option<&'a Place> {
    let along = matches!(dir, Dir::Up | Dir::Down) && from.scroll.is_some();
    places
        .iter()
        .filter(|place| {
            place.shows
                || place.scroll == from.scroll
                // a scrolled area of which nothing shows that could be gone to first
                || !places
                    .iter()
                    .any(|other| other.shows && other.scroll == place.scroll)
        })
        .filter(|place| {
            place.target.bounds != from.target.bounds || place.target.id != from.target.id
        })
        .filter_map(|place| {
            let far = distance(&from.target.bounds, &place.target.bounds, dir)?;
            Some((along && place.scroll != from.scroll, far, place))
        })
        .min_by(|a, b| a.0.cmp(&b.0).then(a.1.total_cmp(&b.1)))
        .map(|(_, _, place)| place)
}

fn apart(a: &Bounds<Pixels>, b: &Bounds<Pixels>) -> f32 {
    let by = a.center() - b.center();
    f32::from(by.x).hypot(f32::from(by.y))
}

/// Where the ring starts on a page or in a panel: the page's cards, else the tab that is shown, else the first thing in
/// what scrolls, else the first there is but the button that closes it
fn first(places: &[Place]) -> Option<&Place> {
    let shown: Vec<&Place> = places.iter().filter(|place| place.shows).collect();
    let is = |test: fn(&Kind) -> bool| shown.iter().copied().find(|place| test(&place.target.kind));
    shown
        .iter()
        .copied()
        .find(|place| matches!(place.target.kind, Kind::Dial(_)) && place.target.press.is_some())
        .or_else(|| is(|kind| matches!(kind, Kind::Tab(true))))
        .or_else(|| shown.iter().copied().find(|place| place.scroll.is_some()))
        .or_else(|| {
            shown.iter().copied().find(|place| {
                !place.bar
                    && !place
                        .target
                        .id
                        .as_ref()
                        .is_some_and(|id| id.to_string().contains("close"))
            })
        })
        .or_else(|| shown.first().copied())
        .or_else(|| places.first())
}

impl State {
    fn places(&self) -> Vec<Place> {
        places(&self.items)
    }

    /// The place the ring is on, found again by its id, else the one nearest to where it was
    fn find(&self, places: &[Place]) -> Option<Place> {
        let focus = self.focus.as_ref()?;
        let by = |place: &&Place| apart(&place.target.bounds, &focus.bounds);
        let same = places
            .iter()
            .filter(|place| focus.id.is_some() && place.target.id == focus.id)
            .min_by(|a, b| by(a).total_cmp(&by(b)));
        same.or_else(|| {
            places
                .iter()
                .filter(|place| place.shows)
                .min_by(|a, b| by(a).total_cmp(&by(b)))
        })
        .cloned()
    }

    /// Keeps the ring on something that is there: in a panel when one opened, back where it was when it closed
    fn settle(&mut self) -> Option<Place> {
        let panels: Vec<Option<ElementId>> = self
            .items
            .iter()
            .filter_map(|item| match item {
                Item::Panel { id, .. } => Some(id.clone()),
                _ => None,
            })
            .collect();
        let places = self.places();
        let common = panels
            .iter()
            .zip(&self.panels)
            .take_while(|(now, before)| now == before)
            .count();
        if self.panels.len() > common {
            let mut back = None;
            while self.trail.len() > common {
                back = self.trail.pop();
            }
            self.focus = back.flatten();
        }
        if panels.len() > common {
            while self.trail.len() < panels.len() {
                self.trail.push(self.focus.take());
            }
            self.focus = first(&places).map(|place| Focus::on(&place.target));
        }
        self.panels = panels;
        if std::mem::take(&mut self.turned)
            && self.focus.as_ref().is_some_and(|focus| {
                !places
                    .iter()
                    .any(|place| place.target.id == focus.id && place.shows)
            })
        {
            self.focus = None;
        }
        let place = self.find(&places).or_else(|| first(&places).cloned());
        self.focus = place.as_ref().map(|place| Focus::on(&place.target));
        place
    }

    fn close(&self) -> Option<Option<Handler>> {
        self.items.iter().rev().find_map(|item| match item {
            Item::Panel { close, .. } => Some(close.clone()),
            _ => None,
        })
    }
}

// ---- a window's part ----

/// A window's root is about to draw
pub fn begin(window: &Window) {
    BUILDING.with_borrow_mut(Vec::clear);
    DRAWN.set(Some(window.window_handle().window_id()));
    state(window, |state| state.field = None);
}

/// A text field with the focus was drawn at `bounds`
pub fn field_drawn(window: &Window, bounds: Bounds<Pixels>) {
    state(window, |state| state.field = Some(bounds));
}

/// The last child of a window's root: the ring, the keyboard, what the buttons do; and the end of what [`begin`] began.
/// `buttons` gets those that mean something only to the page.
pub fn overlay(
    window: &Window,
    buttons: impl Fn(&Button, &mut Window, &mut App) + 'static,
) -> impl IntoElement {
    let buttons: ButtonHandler = Rc::new(buttons);
    let viewport = window.viewport_size();
    let (keyboard, hint) = state(window, |state| {
        let hint = state.active && state.hint.is_some_and(|until| Instant::now() < until);
        (
            state
                .keyboard
                .as_ref()
                .map(|keyboard| keyboard.render(viewport)),
            hint,
        )
    });
    let hint = hint && keyboard.is_none();
    gpui::deferred(
        div()
            .absolute()
            .top_0()
            .left_0()
            .size_full()
            .child(
                canvas(
                    move |_, window, _| {
                        let items = BUILDING.with_borrow_mut(std::mem::take);
                        state(window, |state| {
                            state.items = items;
                            state.buttons = Some(buttons);
                            if state.active { state.settle() } else { None }
                        })
                    },
                    move |_, place, window, _| {
                        if let Some(place) = place {
                            paint_ring(&place, window);
                        }
                        let typing = state(window, |state| state.active && state.field.is_some());
                        let here = !crate::vr_panel::is_panel(window);
                        let shown = state(window, |state| state.keyboard.is_some());
                        if here && typing != shown {
                            state(window, |state| {
                                state.keyboard = state.field.filter(|_| typing).map(|field| {
                                    let mut keyboard = Keyboard::default();
                                    keyboard.open(field, viewport);
                                    keyboard
                                });
                            });
                            window.on_next_frame(|window, _| window.refresh());
                        }
                        watch_mouse(window);
                    },
                )
                .absolute()
                .top_0()
                .left_0()
                .size_full(),
            )
            .children(keyboard)
            .children(hint.then(explain)),
    )
    .with_priority(usize::MAX - 1)
}

fn paint_ring(place: &Place, window: &mut Window) {
    let seen = place.target.bounds.intersect(&place.view);
    let bounds = Bounds::new(
        seen.origin - point(px(4.0), px(4.0)),
        seen.size + size(px(8.0), px(8.0)),
    );
    let radius = px(f32::from(bounds.size.height.min(bounds.size.width)).min(26.0) / 2.0);
    let border = gpui::BorderStyle::Solid;
    let clear = gpui::transparent_black();
    let dark = Bounds::new(
        bounds.origin - point(px(1.5), px(1.5)),
        bounds.size + size(px(3.0), px(3.0)),
    );
    window.paint_quad(quad(
        dark,
        radius + px(1.5),
        clear,
        px(6.0),
        rgba(0x000000a0),
        border,
    ));
    window.paint_quad(quad(bounds, radius, clear, px(3.0), rgb(0xffffff), border));
}

/// The mouse or the Mac's keyboard is being used again: the ring goes
fn watch_mouse(window: &mut Window) {
    let stop = |window: &mut Window| {
        let was = state(window, |state| {
            state.keyboard = None;
            std::mem::replace(&mut state.active, false)
        });
        if was {
            window.refresh();
        }
    };
    window.on_mouse_event(move |event: &MouseMoveEvent, phase, window, _| {
        if phase != gpui::DispatchPhase::Capture || OWN.get() {
            return;
        }
        // the hand that holds the gamepad shakes a headset's pointer, and a table a mouse
        let moved = state(window, |state| {
            let from = *state.mouse.get_or_insert(event.position);
            state.active
                && apart(
                    &Bounds::new(from, Default::default()),
                    &Bounds::new(event.position, Default::default()),
                ) > 60.0
        });
        if moved {
            stop(window);
        }
    });
    window.on_mouse_event(move |_: &MouseDownEvent, phase, window, _| {
        if phase == gpui::DispatchPhase::Capture && !OWN.get() {
            stop(window);
        }
    });
    window.on_key_event(move |_: &gpui::KeyDownEvent, phase, window, _| {
        if phase == gpui::DispatchPhase::Capture && !OWN.get() {
            stop(window);
        }
    });
}

/// What the main buttons do, for a moment after a gamepad is first used
fn explain() -> gpui::Div {
    let sony = SONY.get();
    let part = |glyph: &'static str, what: SharedString| {
        div()
            .flex()
            .items_center()
            .gap(px(7.0))
            .child(
                div()
                    .min_w(px(22.0))
                    .h(px(22.0))
                    .px(px(6.0))
                    .flex()
                    .items_center()
                    .justify_center()
                    .rounded_full()
                    .border_1()
                    .border_color(rgba(0xffffff80))
                    .text_size(px(11.0))
                    .child(glyph),
            )
            .child(what)
    };
    div()
        .absolute()
        .left_0()
        .right_0()
        .bottom(px(18.0))
        .flex()
        .justify_center()
        .child(
            div()
                .flex()
                .items_center()
                .gap(px(18.0))
                .px(px(18.0))
                .py(px(9.0))
                .rounded_full()
                .border_1()
                .border_color(rgba(0xffffff26))
                .bg(rgba(0x101114f2))
                .shadow_lg()
                .text_size(px(13.0))
                .font_weight(FontWeight::MEDIUM)
                .text_color(rgb(0xffffff))
                .child(part(if sony { "✕" } else { "A" }, t!("Select").into()))
                .child(part(if sony { "○" } else { "B" }, t!("Back").into()))
                .child(part(
                    if sony { "L1 R1" } else { "LB RB" },
                    t!("Switch page").into(),
                )),
        )
}

// ---- what the buttons do ----

/// Closes the dialog or menu on top. Returns false when there is none that closes.
pub fn close_panel(window: &mut Window, cx: &mut App) -> bool {
    let Some(Some(close)) = state(window, |state| state.close()) else {
        return false;
    };
    close(window, cx);
    window.refresh();
    true
}

fn own<R>(f: impl FnOnce() -> R) -> R {
    OWN.set(true);
    let result = f();
    OWN.set(false);
    result
}

/// Scrolls the area seen at `view` by `by`, down when that is negative. Returns whether there was anything left to scroll.
fn scroll(view: Bounds<Pixels>, by: Pixels, window: &mut Window) -> bool {
    let handle = state(window, |state| {
        state
            .items
            .iter()
            .filter_map(|item| match item {
                Item::Scroll(bounds, handle) if inside(bounds, &view) => {
                    Some((area(bounds), handle))
                }
                _ => None,
            })
            .min_by(|a, b| a.0.total_cmp(&b.0))
            .map(|(_, handle)| handle.clone())
    });
    let Some(handle) = handle else { return false };
    let before = handle.offset();
    let y = (before.y + by).clamp(-handle.max_offset().height, px(0.0));
    handle.set_offset(point(before.x, y));
    window.refresh();
    y != before.y
}

/// What a key of the keyboard on the screen does
pub fn type_press(press: Press, window: &mut Window, cx: &mut App) {
    own(|| match press {
        Press::Type(key) => {
            window.dispatch_keystroke(key, cx);
        }
        Press::Done => {
            let enter = gpui::Keystroke {
                key: "enter".into(),
                ..Default::default()
            };
            window.dispatch_keystroke(enter, cx);
            window.blur();
        }
    });
}

/// Puts the ring on `place`, scrolling it into view first
fn go(place: &Place, window: &mut Window) {
    let bounds = place.target.bounds;
    let mut focus = Focus::on(&place.target);
    if let Some(view) = place.scroll {
        // with some room, so that what comes next is seen too
        let room = px(f32::from(view.size.height * 0.18).min(90.0));
        let room = room.min((view.size.height - bounds.size.height).max(px(0.0)) / 2.0);
        let by = if bounds.top() < view.top() + room && bounds.bottom() < view.bottom() - room {
            view.top() + room - bounds.top()
        } else if bounds.bottom() > view.bottom() - room && bounds.top() > view.top() + room {
            view.bottom() - room - bounds.bottom()
        } else {
            px(0.0)
        };
        if by != px(0.0) && scroll(view, by, window) {
            focus.bounds.origin.y += by;
        }
    }
    state(window, |state| state.focus = Some(focus));
    window.refresh();
}

fn press(place: &Place, window: &mut Window, cx: &mut App) {
    if let Some(press) = &place.target.press {
        let event = ClickEvent::Keyboard(KeyboardClickEvent {
            button: KeyboardButton::Enter,
            bounds: place.target.bounds.intersect(&place.view),
        });
        press(&event, window, cx);
        window.refresh();
    }
}

/// The keyboard on the screen, of the headset's window or a gamepad's own
fn keyboard<R>(window: &mut Window, cx: &mut App, f: impl FnOnce(&mut Keyboard) -> R) -> Option<R> {
    if crate::vr_panel::is_panel(window) {
        return crate::vr_panel::with_keyboard(cx, f);
    }
    state(window, |state| state.keyboard.as_mut().map(f))
}

fn named(key: &str) -> gpui::Keystroke {
    gpui::Keystroke {
        key: key.into(),
        ..Default::default()
    }
}

/// A button that may show another page: the ring starts over if the place it was on is not there any more
fn turn_page(handler: &ButtonHandler, button: &Button, window: &mut Window, cx: &mut App) {
    handler(button, window, cx);
    state(window, |state| state.turned = true);
}

/// One press of a button, or its repetition while held
pub fn button(button: Button, window: &mut Window, cx: &mut App) {
    USED.set(Some(Instant::now()));
    let woke = state(window, |state| {
        state.mouse = None;
        let woke = !std::mem::replace(&mut state.active, true);
        if woke {
            state.hint = Some(Instant::now() + Duration::from_secs(6));
            state.settle();
        }
        woke
    });
    if woke {
        window.refresh();
        let handle = window.window_handle();
        cx.spawn(async move |cx| {
            cx.background_executor()
                .timer(Duration::from_millis(6100))
                .await;
            let _ = handle.update(cx, |_, window, _| window.refresh());
        })
        .detach();
    }

    // typing
    let typed = keyboard(window, cx, |keyboard| match button {
        Button::Go(dir) => {
            keyboard.step(dir);
            None
        }
        Button::Press => keyboard.press_chosen(),
        Button::Options => Some(Press::Type(named("backspace"))),
        Button::Switch => Some(Press::Type(gpui::Keystroke {
            key_char: Some(" ".into()),
            ..named("space")
        })),
        Button::Previous | Button::Next => keyboard.shift(),
        Button::Menu => Some(Press::Done),
        Button::Back | Button::View => None,
    });
    if let Some(typed) = typed {
        if let Some(typed) = typed {
            type_press(typed, window, cx);
        } else if matches!(button, Button::Back) {
            window.blur();
        }
        window.refresh();
        return;
    }

    // the first touch only shows where the ring is
    if woke && matches!(button, Button::Go(_) | Button::Press) {
        return;
    }
    let (place, places, panel, handler) = state(window, |state| {
        let place = state.settle();
        (place, state.places(), state.close(), state.buttons.clone())
    });
    match button {
        Button::Go(dir) => {
            let Some(place) = place else {
                return;
            };
            if let Kind::Dial(turn) = &place.target.kind
                && matches!(dir, Dir::Left | Dir::Right)
                && turn(dir, window, cx)
            {
                window.refresh();
                return;
            }
            if let Some(next) = nearest(&places, &place, dir) {
                go(next, window);
            } else if let Some(view) = place.scroll
                && matches!(dir, Dir::Up | Dir::Down)
            {
                // only text is left that way
                let by = view.size.height * if dir == Dir::Up { 0.4 } else { -0.4 };
                scroll(view, by, window);
            }
        }
        Button::Press => {
            if let Some(place) = place {
                if crate::vr_panel::is_panel(window) {
                    crate::vr_panel::pressed();
                }
                press(&place, window, cx);
            }
        }
        Button::Back => {
            match panel {
                Some(Some(close)) => close(window, cx),
                Some(None) => {}
                None => {
                    if let Some(handler) = handler {
                        turn_page(&handler, &button, window, cx);
                    }
                }
            }
            window.refresh();
        }
        Button::Previous | Button::Next => {
            let tabs: Vec<&Place> = places
                .iter()
                .filter(|place| matches!(place.target.kind, Kind::Tab(_)))
                .collect();
            let shown = tabs
                .iter()
                .position(|place| matches!(place.target.kind, Kind::Tab(true)));
            if let Some(shown) = shown {
                let next = match button {
                    Button::Next => shown + 1,
                    _ => shown.wrapping_sub(1),
                };
                if let Some(tab) = tabs.get(next) {
                    state(window, |state| state.focus = Some(Focus::on(&tab.target)));
                    press(tab, window, cx);
                }
            } else if panel.is_none()
                && let Some(handler) = handler
            {
                turn_page(&handler, &button, window, cx);
            }
            window.refresh();
        }
        Button::Options | Button::Switch | Button::Menu | Button::View => {
            if panel.is_none()
                && let Some(handler) = handler
            {
                if button == Button::Switch {
                    turn_page(&handler, &button, window, cx);
                } else {
                    handler(&button, window, cx);
                }
            } else if button == Button::Menu
                && let Some(Some(close)) = panel
            {
                close(window, cx);
            }
            window.refresh();
        }
    }
}

/// The right stick scrolls: the area the ring is in, else the largest there is
pub fn scroll_stick(by: f32, window: &mut Window) {
    USED.set(Some(Instant::now()));
    let view = state(window, |state| {
        let panel = state.items.iter().rev().find_map(|item| match item {
            Item::Panel { bounds, .. } => Some(*bounds),
            _ => None,
        });
        state.settle().and_then(|place| place.scroll).or_else(|| {
            state
                .items
                .iter()
                .filter_map(|item| match item {
                    Item::Scroll(bounds, _) if panel.is_none_or(|panel| inside(&panel, bounds)) => {
                        Some(*bounds)
                    }
                    _ => None,
                })
                .max_by(|a, b| area(a).total_cmp(&area(b)))
        })
    });
    if let Some(view) = view {
        scroll(view, px(by), window);
    }
}

// ---- the gamepads ----

#[repr(C)]
#[derive(Clone, Copy, Default, Debug)]
struct Raw {
    count: u32,
    buttons: u32,
    sony: u32,
    lx: f32,
    ly: f32,
    rx: f32,
    ry: f32,
}

unsafe extern "C" {
    fn ms_pad_read(state: *mut Raw);
    fn ms_pad_app_active() -> bool;
    fn ms_pad_native_key(code: u16, character: u32, shift: bool);
    fn ms_pad_native_close();
    fn ms_pad_native_alert() -> bool;
    /// pad/MSSteamPad.m: whether MetalSharp is the one using the gamepads
    fn ms_steam_pads_take(take: bool);
    #[cfg(test)]
    fn ms_steam_parse(data: *const u8, length: usize, buttons: *mut u32, axes: *mut f32) -> i32;
}

const L3: u32 = 1 << 12;
const R3: u32 = 1 << 13;
/// The buttons in the order of pad/MSPad.m's bits
const RAW: [Button; 12] = [
    Button::Go(Dir::Up),
    Button::Go(Dir::Down),
    Button::Go(Dir::Left),
    Button::Go(Dir::Right),
    Button::Press,
    Button::Back,
    Button::Options,
    Button::Switch,
    Button::Previous,
    Button::Next,
    Button::Menu,
    Button::View,
];

const REPEAT_AFTER: Duration = Duration::from_millis(380);
const REPEAT_EVERY: Duration = Duration::from_millis(110);

/// Turns what is held into presses
#[derive(Default)]
struct Presses {
    held: u32,
    /// Held since before the pad was MetalSharp's: they count only once let go
    ignored: u32,
    repeat: Option<(usize, Instant)>,
}

impl Presses {
    /// The stick as a D-pad: it has to come back some way before it lets go
    fn with_stick(&self, raw: &Raw) -> u32 {
        let mut held = raw.buttons;
        let sides = [
            (raw.ly, raw.lx),
            (-raw.ly, raw.lx),
            (-raw.lx, raw.ly),
            (raw.lx, raw.ly),
        ];
        for (bit, (out, aside)) in sides.into_iter().enumerate() {
            let needed = if self.held >> bit & 1 != 0 { 0.4 } else { 0.6 };
            if out > needed && out > aside.abs() {
                held |= 1 << bit;
            }
        }
        held
    }

    fn take(&mut self, raw: &Raw, mine: bool, now: Instant) -> Vec<Button> {
        let held = self.with_stick(raw);
        if !mine {
            self.ignored = held;
            self.held = held;
            self.repeat = None;
            return Vec::new();
        }
        self.ignored &= held;
        let held = held & !self.ignored;
        let new = held & !self.held;
        self.held = held;
        let mut pressed = Vec::new();
        for (bit, button) in RAW.into_iter().enumerate() {
            if new >> bit & 1 != 0 {
                pressed.push(button);
                if bit < 4 || button == Button::Options {
                    self.repeat = Some((bit, now + REPEAT_AFTER));
                }
            }
        }
        if let Some((bit, due)) = self.repeat {
            if held >> bit & 1 == 0 {
                self.repeat = None;
            } else if now >= due {
                self.repeat = Some((bit, now + REPEAT_EVERY));
                // X repeats only as the keyboard's delete
                if bit < 4 || recent_typing() {
                    pressed.push(RAW[bit]);
                }
            }
        }
        pressed
    }
}

thread_local! {
    static TYPING: Cell<bool> = const { Cell::new(false) };
}

fn recent_typing() -> bool {
    TYPING.get()
}

/// What the gamepad works on now
enum Taker {
    Window(AnyWindowHandle),
    /// A window of AppKit's: an alert, a page to sign in on
    Native,
}

/// The headset's window while it is seen, else MetalSharp's window in front on the Mac. A running game has the gamepad
/// for itself, unless one went to MetalSharp's window or took it with both sticks pressed (`taken`).
fn taker(playing: bool, taken: bool, cx: &App) -> Option<Taker> {
    let front = unsafe { ms_pad_app_active() };
    if let Some(panel) = crate::vr_panel::visible()
        && (!playing || front || taken)
    {
        return Some(Taker::Window(panel));
    }
    if !front {
        return None;
    }
    match cx.active_window() {
        Some(window) if !unsafe { ms_pad_native_alert() } => Some(Taker::Window(window)),
        _ => Some(Taker::Native),
    }
}

fn native(button: Button) {
    let key = |code, character, shift| unsafe { ms_pad_native_key(code, character, shift) };
    match button {
        Button::Go(Dir::Up) => key(126, 0xf700, false),
        Button::Go(Dir::Down) => key(125, 0xf701, false),
        Button::Go(Dir::Left) => key(48, 0x19, true),
        Button::Go(Dir::Right) => key(48, 0x09, false),
        Button::Press => key(36, 0x0d, false),
        Button::Back if unsafe { ms_pad_native_alert() } => key(53, 0x1b, false),
        Button::Back => unsafe { ms_pad_native_close() },
        _ => {}
    }
}

/// Reads the gamepads for as long as MetalSharp runs
pub fn install(app: WeakEntity<crate::ui::MetalSharpApp>, cx: &mut App) {
    thread_local!(static STARTED: Cell<bool> = const { Cell::new(false) });
    if STARTED.replace(true) {
        return;
    }
    // For tests: a file with what a gamepad does, one name a line
    let script = std::env::var_os("METALSHARP_PAD_SCRIPT")
        .filter(|_| cfg!(debug_assertions))
        .map(std::path::PathBuf::from);
    cx.spawn(async move |cx| {
        let mut presses = Presses::default();
        let mut taken = false;
        let mut chord = false;
        let mut last = Instant::now();
        loop {
            let mut raw = Raw::default();
            unsafe { ms_pad_read(&mut raw) };
            let playing = app
                .read_with(cx, |app, _| app.playing())
                .unwrap_or_default()
                || crate::vr_panel::game_open();
            if let Some(script) = &script {
                run_script(script, cx);
            }
            if raw.count == 0 {
                unsafe { ms_steam_pads_take(false) };
                presses = Presses::default();
                let wait = if script.is_some() { 60 } else { 1000 };
                cx.background_executor()
                    .timer(Duration::from_millis(wait))
                    .await;
                last = Instant::now();
                continue;
            }
            SONY.set(raw.sony != 0);
            let both = raw.buttons & (L3 | R3) == L3 | R3;
            if both && !chord {
                taken = !taken;
            }
            chord = both;
            taken &= playing;
            let taker = cx
                .update(|cx| taker(playing, taken, cx))
                .unwrap_or_default();
            // a Steam Controller is a keyboard and a mouse until someone takes it as a gamepad
            unsafe { ms_steam_pads_take(taker.is_some()) };
            let now = Instant::now();
            let since = (now - last).as_secs_f32().min(0.1);
            last = now;
            let pressed = presses.take(&raw, taker.is_some(), now);
            match &taker {
                Some(Taker::Window(window)) => {
                    for pressed in pressed {
                        let _ = window.update(cx, |_, window, cx| button(pressed, window, cx));
                    }
                    if raw.ry.abs() > 0.25 {
                        let by = raw.ry * raw.ry.abs() * 2200.0 * since;
                        let _ = window.update(cx, |_, window, _| scroll_stick(by, window));
                    }
                    let typing = window
                        .update(cx, |_, window, cx| keyboard(window, cx, |_| ()).is_some())
                        .unwrap_or_default();
                    TYPING.set(typing);
                }
                Some(Taker::Native) => pressed.into_iter().for_each(native),
                None => {}
            }
            let wait = if taker.is_some() { 10 } else { 120 };
            cx.background_executor()
                .timer(Duration::from_millis(wait))
                .await;
        }
    })
    .detach();
}

fn run_script(path: &std::path::Path, cx: &mut AsyncApp) {
    let Ok(text) = std::fs::read_to_string(path) else {
        return;
    };
    let _ = std::fs::remove_file(path);
    let Ok(Some(window)) =
        cx.update(|cx| crate::vr_panel::visible().or_else(|| cx.windows().into_iter().next()))
    else {
        return;
    };
    for name in text.split_whitespace() {
        let pressed = match name {
            "up" => Button::Go(Dir::Up),
            "down" => Button::Go(Dir::Down),
            "left" => Button::Go(Dir::Left),
            "right" => Button::Go(Dir::Right),
            "a" => Button::Press,
            "b" => Button::Back,
            "x" => Button::Options,
            "y" => Button::Switch,
            "l1" => Button::Previous,
            "r1" => Button::Next,
            "menu" => Button::Menu,
            "view" => Button::View,
            _ => continue,
        };
        let _ = window.update(cx, |_, window, cx| button(pressed, window, cx));
    }
}

#[cfg(test)]
pub mod testing {
    use super::*;

    fn name(place: &Place) -> String {
        let b = place.target.bounds;
        format!(
            "{} at {},{} {}x{}{}",
            place
                .target
                .id
                .as_ref()
                .map_or("?".into(), |id| id.to_string()),
            f32::from(b.left()).round(),
            f32::from(b.top()).round(),
            f32::from(b.size.width).round(),
            f32::from(b.size.height).round(),
            if place.shows { "" } else { " (scrolled)" }
        )
    }

    pub fn start_over(window: &Window) {
        state(window, |state| state.focus = None);
    }

    /// Where the ring is
    pub fn on(window: &Window) -> Option<String> {
        state(window, |state| state.settle())
            .and_then(|place| place.target.id)
            .map(|id| id.to_string())
    }

    /// How many places there are, and those the D-pad cannot get to from where the ring is
    pub fn lost(window: &Window) -> (usize, Vec<String>) {
        state(window, |state| {
            let places = state.places();
            let Some(from) = state.settle() else {
                return (places.len(), places.iter().map(name).collect());
            };
            let at = |place: &Place| {
                places
                    .iter()
                    .position(|other| {
                        other.target.bounds == place.target.bounds
                            && other.target.id == place.target.id
                    })
                    .unwrap()
            };
            let mut seen = vec![false; places.len()];
            let mut next = vec![at(&from)];
            while let Some(index) = next.pop() {
                if std::mem::replace(&mut seen[index], true) {
                    continue;
                }
                for dir in [Dir::Up, Dir::Down, Dir::Left, Dir::Right] {
                    if let Some(to) = nearest(&places, &places[index], dir) {
                        next.push(at(to));
                    }
                }
            }
            if seen.iter().any(|seen| !seen) && std::env::var_os("PLACES").is_some() {
                places
                    .iter()
                    .for_each(|place| println!("    {}", name(place)));
            }
            let lost = places
                .iter()
                .zip(&seen)
                .filter(|(_, seen)| !**seen)
                .map(|(place, _)| name(place))
                .collect();
            (places.len(), lost)
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_steam_controllers_report_is_read() {
        let mut report = [0u8; 64];
        fn parse(report: &[u8; 64]) -> (i32, u32, [f32; 4]) {
            let (mut buttons, mut axes) = (0u32, [0f32; 4]);
            let kind = unsafe {
                ms_steam_parse(
                    report.as_ptr(),
                    report.len(),
                    &mut buttons,
                    axes.as_mut_ptr(),
                )
            };
            (kind, buttons, axes)
        }
        assert_eq!(parse(&report).0, 0, "not a report of the pad");
        report[0] = 1;
        report[2] = 1;
        report[8] = 0x80 | 0x08; // A and the left bumper
        report[9] = 0x01 | 0x40; // the left pad clicked up, and the right menu button
        report[10] = 0x40; // the stick pressed
        report[16..18].copy_from_slice(&16384i16.to_le_bytes());
        report[18..20].copy_from_slice(&(-32767i16).to_le_bytes());
        report[20..22].copy_from_slice(&9000i16.to_le_bytes());
        let (kind, buttons, axes) = parse(&report);
        assert_eq!(kind, 1);
        // in the order of RAW: up, A, the previous page, the menu, and L3
        assert_eq!(buttons, 1 | 1 << 4 | 1 << 8 | 1 << 10 | L3);
        assert!((axes[0] - 0.5).abs() < 0.01 && axes[1] == -1.0);
        assert_eq!(axes[2], 0.0, "no finger on the right pad");
        // a finger on the left pad alone is not the stick
        report[10] = 0x08;
        let (kind, _, axes) = parse(&report);
        assert_eq!((kind, axes[0], axes[1]), (1, 0.0, 0.0));
        // the pad left its dongle
        report[2] = 3;
        report[4] = 1;
        assert_eq!(parse(&report).0, 2);
    }

    #[test]
    fn held_buttons_press_once_and_directions_repeat() {
        let start = Instant::now();
        let at = |ms| start + Duration::from_millis(ms);
        let held = |buttons| Raw {
            count: 1,
            buttons,
            ..Default::default()
        };
        let (down, a) = (1 << 1, 1 << 4);
        let go = [Button::Go(Dir::Down)];
        let mut presses = Presses::default();
        assert_eq!(presses.take(&held(a), true, at(0)), [Button::Press]);
        assert!(presses.take(&held(a), true, at(900)).is_empty());
        assert_eq!(presses.take(&held(down), true, at(1000)), go);
        assert!(presses.take(&held(down), true, at(1300)).is_empty());
        assert_eq!(presses.take(&held(down), true, at(1390)), go);
        assert!(presses.take(&held(down), true, at(1420)).is_empty());
        assert_eq!(presses.take(&held(down), true, at(1510)), go);
        assert!(presses.take(&held(0), true, at(1520)).is_empty());

        // a button still held from the game that just closed does nothing until it is let go
        assert!(presses.take(&held(a), false, at(2000)).is_empty());
        assert!(presses.take(&held(a), true, at(2010)).is_empty());
        assert!(presses.take(&held(0), true, at(2020)).is_empty());
        assert_eq!(presses.take(&held(a), true, at(2030)), [Button::Press]);
    }

    #[test]
    fn the_stick_is_a_d_pad_that_does_not_tremble() {
        let start = Instant::now();
        let mut presses = Presses::default();
        let mut push = |lx, ly| {
            let raw = Raw {
                count: 1,
                lx,
                ly,
                ..Default::default()
            };
            presses.take(&raw, true, start)
        };
        assert!(push(0.3, 0.2).is_empty());
        assert_eq!(push(0.2, 0.7), [Button::Go(Dir::Up)]);
        assert!(push(0.1, 0.5).is_empty());
        assert!(push(0.1, 0.65).is_empty());
        assert!(push(0.0, 0.0).is_empty());
        assert_eq!(push(0.9, 0.8), [Button::Go(Dir::Right)]);
    }
}
