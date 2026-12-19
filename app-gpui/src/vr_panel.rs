//! MetalSharp in the VR headset: while MetalVR's server runs, its home shows MetalSharp's window, which the controllers
//! point at and click, so games are started and set up without taking the headset off.
//!
//! The headset's window is a second GPUI window with the same `MetalSharpApp` in it, so both always show the same. It
//! is never on the Mac's screen: GPUI draws it into pictures shared with MetalVR (vr/MSVRPanel.m). A thread of its own
//! talks to the server over MetalVR's protocol (protocol/metalvr_protocol.h there): it names the newest picture and gets
//! what the controllers did, which the main thread gives the window as a mouse's events.
use crate::pad::type_press;
use crate::ui::MetalSharpApp;
use crate::vr_keyboard::{Keyboard, Press};
use futures::StreamExt;
use futures::channel::{mpsc, oneshot};
use gpui::{
    AnyWindowHandle, App, AppContext, AsyncApp, Bounds, Context, Pixels, Point, Render, WeakEntity,
    Window, WindowBounds, WindowHandle, WindowOptions, div, point, prelude::*, px, size,
};
use std::cell::{Cell, RefCell};
use std::ffi::c_void;
use std::io::{Read, Write};
use std::net::{Ipv4Addr, TcpStream};
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, AtomicU32, AtomicU64, Ordering};
use std::time::{Duration, Instant};

/// The window's size in points: what reads well on a panel that fills the middle of the view
const WIDTH: f32 = 1120.0;
const HEIGHT: f32 = 720.0;
const SCALE: f32 = 2.0;

const DEFAULT_PORT: u16 = 37913;
const PROTOCOL_VERSION: u32 = 2;

unsafe extern "C" {
    fn ms_vr_panel_attach(view: *mut c_void, width: u32, height: u32, ids: *mut u32) -> bool;
    fn ms_vr_panel_draw(view: *mut c_void, image: *mut u32, serial: *mut u32);
    fn ms_vr_panel_keep_awake(on: bool);
    fn ms_vr_panel_mac_windows() -> u32;
    fn ms_vr_panel_mouse(view: *mut c_void, what: u32, x: f32, y: f32);
    fn ms_vr_panel_scroll(view: *mut c_void, x: f32, y: f32, dx: f32, dy: f32);
}

thread_local! {
    /// The headset's window, and whether it is the one being drawn
    static PANEL: Cell<Option<AnyWindowHandle>> = const { Cell::new(None) };
    static DRAWING: Cell<bool> = const { Cell::new(false) };
    /// The text field with the focus in it, as last drawn
    static FIELD: Cell<Option<Bounds<Pixels>>> = const { Cell::new(None) };
    /// When something was last pressed in the headset
    static PRESSED: Cell<Option<Instant>> = const { Cell::new(None) };
    static WATCHED: Cell<Option<MacWindows>> = const { Cell::new(None) };
    static ROOT: RefCell<WeakEntity<VrPanel>> = RefCell::new(WeakEntity::new_invalid());
    /// The headset shows the home, and the window in it
    static SEEN: Cell<bool> = const { Cell::new(false) };
}

/// Counts MetalSharp's windows on the Mac for a moment after a press in the headset
struct MacWindows {
    before: u32,
    until: Instant,
}

/// A window's root is about to draw: whether it is the headset's. What AppKit draws for a window on the Mac (Liquid
/// Glass, the start-up video) is not in GPUI's picture, so the headset's goes without.
pub fn begin_drawing(window: &Window) -> bool {
    let panel = PANEL.get() == Some(window.window_handle());
    DRAWING.set(panel);
    panel
}

pub fn drawing() -> bool {
    DRAWING.get()
}

/// A text field with the focus was drawn at `bounds`
pub fn field_drawn(window: &Window, bounds: Bounds<Pixels>) {
    if is_panel(window) {
        FIELD.set(Some(bounds));
    }
}

pub fn is_panel(window: &Window) -> bool {
    PANEL.get() == Some(window.window_handle())
}

/// The headset's window, while it is seen
pub fn visible() -> Option<AnyWindowHandle> {
    PANEL.get().filter(|_| SEEN.get())
}

/// A game has a screen in the headset, also one that MetalSharp did not start, like one played from Steam's window
pub fn game_open() -> bool {
    GAME_OPEN.load(Ordering::Relaxed)
}

/// The keyboard in the headset's window, when it shows
pub fn with_keyboard<R>(cx: &mut App, f: impl FnOnce(&mut Keyboard) -> R) -> Option<R> {
    let root = ROOT.with_borrow(Clone::clone);
    root.update(cx, |panel, cx| {
        cx.notify();
        panel.keyboard.as_mut().map(f)
    })
    .ok()
    .flatten()
}

/// Something in the headset's window was pressed
pub fn pressed() {
    PRESSED.set(Some(Instant::now()));
    WATCHED.set(Some(MacWindows {
        before: unsafe { ms_vr_panel_mac_windows() },
        until: Instant::now() + Duration::from_millis(2500),
    }));
}

/// What is being done now was asked for in the headset
pub fn from_headset() -> bool {
    PRESSED
        .get()
        .is_some_and(|at| at.elapsed() < Duration::from_secs(1))
}

// ---- the window ----

pub struct VrPanel {
    app: WeakEntity<MetalSharpApp>,
    keyboard: Option<Keyboard>,
    field: Option<Bounds<Pixels>>,
    /// The button is down, and whether on the keyboard
    down: Option<bool>,
}

impl Render for VrPanel {
    fn render(&mut self, window: &mut Window, _: &mut Context<Self>) -> impl IntoElement {
        FIELD.set(None);
        div()
            .size_full()
            .relative()
            .children(self.app.upgrade())
            .children(
                self.keyboard
                    .as_ref()
                    .map(|keyboard| keyboard.render(window.viewport_size()))
                    .map(|keyboard| gpui::deferred(keyboard).with_priority(usize::MAX)),
            )
    }
}

impl VrPanel {
    fn on_keyboard(&self, window: &Window, at: Point<Pixels>) -> bool {
        self.keyboard
            .as_ref()
            .is_some_and(|keyboard| keyboard.bounds(window.viewport_size()).contains(&at))
    }

    /// After a frame: the keyboard comes and goes with the focus of a text field
    fn follow_field(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        let field = FIELD.get();
        if field.is_some() && self.keyboard.is_none() {
            let mut keyboard = Keyboard::default();
            keyboard.open(field.unwrap(), window.viewport_size());
            self.keyboard = Some(keyboard);
            cx.notify();
        } else if field.is_none() && self.keyboard.is_some() {
            self.keyboard = None;
            cx.notify();
        }
        self.field = field;
    }
}

#[derive(Clone, Copy, Debug, PartialEq)]
enum Event {
    Move(f32, f32),
    Down(f32, f32),
    Up(f32, f32),
    Leave,
    Scroll(f32, f32, f32, f32),
    Back,
}

const MOVE: u32 = 0;
const DRAG: u32 = 1;
const DOWN: u32 = 2;
const UP: u32 = 3;
/// No view is there: whatever the pointer lit goes out
const OUTSIDE: f32 = -1000.0;

fn named(key: &str) -> gpui::Keystroke {
    gpui::Keystroke {
        key: key.to_owned(),
        ..Default::default()
    }
}

/// What a key of the headset's keyboard does
fn press(window: WindowHandle<VrPanel>, press: Press, cx: &mut AsyncApp) {
    let _ = AnyWindowHandle::from(window).update(cx, |_, window, cx| type_press(press, window, cx));
}

/// Gives the headset's window one event
fn apply(panel: &Panel, event: Event, cx: &mut AsyncApp) {
    let window = panel.window;
    let mouse = |what, x, y| unsafe { ms_vr_panel_mouse(panel.view.0, what, x, y) };
    match event {
        Event::Move(x, y) => {
            let at = point(px(x), px(y));
            let (keyboard, down) = window
                .update(cx, |panel, window, cx| {
                    let over = panel.on_keyboard(window, at);
                    let size = window.viewport_size();
                    if let Some(keyboard) = &mut panel.keyboard
                        && keyboard.hover(size, over.then_some(at))
                    {
                        cx.notify();
                    }
                    (panel.down.unwrap_or(over), panel.down.is_some())
                })
                .unwrap_or((true, false));
            if keyboard {
                mouse(MOVE, OUTSIDE, OUTSIDE);
            } else {
                mouse(if down { DRAG } else { MOVE }, x, y);
            }
        }
        Event::Down(x, y) => {
            let at = point(px(x), px(y));
            apply(panel, Event::Move(x, y), cx);
            PRESSED.set(Some(Instant::now()));
            let typed = window
                .update(cx, |panel, window, cx| {
                    let over = panel.on_keyboard(window, at);
                    panel.down = Some(over);
                    if !over {
                        // a press beside the field is done with it
                        if panel.field.is_some_and(|field| !field.contains(&at)) {
                            window.blur();
                        }
                        return None;
                    }
                    cx.notify();
                    let size = window.viewport_size();
                    Some(panel.keyboard.as_mut().and_then(|k| k.down(size, at)))
                })
                .unwrap_or(Some(None));
            match typed {
                Some(Some(key)) => press(window, key, cx),
                Some(None) => {}
                None => mouse(DOWN, x, y),
            }
        }
        Event::Up(x, y) => {
            let down = window
                .update(cx, |panel, _, _| {
                    if let Some(keyboard) = &mut panel.keyboard {
                        keyboard.up();
                    }
                    panel.down.take()
                })
                .unwrap_or(None);
            if down == Some(false) {
                pressed();
                mouse(UP, x, y);
            }
        }
        Event::Leave => {
            apply(panel, Event::Up(OUTSIDE, OUTSIDE), cx);
            apply(panel, Event::Move(OUTSIDE, OUTSIDE), cx);
        }
        Event::Scroll(x, y, dx, dy) => unsafe {
            ms_vr_panel_scroll(panel.view.0, x, y, dx, dy);
        },
        Event::Back => {
            let _ = AnyWindowHandle::from(window).update(cx, |root, window, cx| {
                let typing = root
                    .downcast::<VrPanel>()
                    .is_ok_and(|panel| panel.read(cx).keyboard.is_some());
                if typing {
                    window.blur();
                } else if !crate::pad::close_panel(window, cx) {
                    window.dispatch_keystroke(named("escape"), cx);
                }
            });
        }
    }
}

/// One frame of the headset's window: what the controllers did, then what that changed
fn frame(panel: &Panel, events: Vec<Event>, shared: &Shared, cx: &mut AsyncApp) {
    for event in events {
        apply(panel, event, cx);
    }
    let repeated = panel
        .window
        .update(cx, |panel, _, _| {
            panel
                .keyboard
                .as_mut()
                .and_then(|keyboard| keyboard.repeat(Instant::now()))
        })
        .unwrap_or(None);
    if let Some(key) = repeated {
        press(panel.window, key, cx);
    }
    let mut opened = false;
    if let Some(mut watched) = WATCHED.take() {
        let now = unsafe { ms_vr_panel_mac_windows() };
        opened = now > watched.before;
        watched.before = now;
        if !opened && Instant::now() < watched.until {
            WATCHED.set(Some(watched));
        }
    }
    if opened {
        let _ = cx.update(|cx| {
            crate::toast::info(cx, t!("This opened on your Mac's screen. Finish it there."))
        });
    }
    let (mut image, mut serial) = (0, 0);
    // outside of any update: GPUI takes the app for itself to draw
    unsafe { ms_vr_panel_draw(panel.view.0, &mut image, &mut serial) };
    DRAWING.set(false);
    let _ = panel
        .window
        .update(cx, |panel, window, cx| panel.follow_field(window, cx));
    shared.newest.store(
        u64::from(image) << 32 | u64::from(serial),
        Ordering::Release,
    );
}

#[derive(Clone, Copy)]
struct View(*mut c_void);

struct Panel {
    window: WindowHandle<VrPanel>,
    view: View,
    ids: [u32; 3],
}

fn ns_view(window: &Window) -> Option<View> {
    use raw_window_handle::{HasWindowHandle, RawWindowHandle};
    match HasWindowHandle::window_handle(window).ok()?.as_raw() {
        RawWindowHandle::AppKit(handle) => Some(View(handle.ns_view.as_ptr())),
        _ => None,
    }
}

fn open_panel(app: &WeakEntity<MetalSharpApp>, cx: &mut AsyncApp) -> Option<Panel> {
    let options = WindowOptions {
        window_bounds: Some(WindowBounds::Windowed(Bounds::new(
            Point::default(),
            size(px(WIDTH), px(HEIGHT)),
        ))),
        titlebar: None,
        focus: false,
        show: false,
        is_movable: false,
        is_resizable: false,
        is_minimizable: false,
        ..Default::default()
    };
    let app = app.clone();
    let window = cx
        .update(|cx| {
            cx.open_window(options, |window, cx| {
                // before its first picture, which is drawn right away
                PANEL.set(Some(window.window_handle()));
                let panel = cx.new(|_| VrPanel {
                    app,
                    keyboard: None,
                    field: None,
                    down: None,
                });
                ROOT.set(panel.downgrade());
                panel
            })
        })
        .ok()?
        .ok()?;
    let view = window
        .update(cx, |_, window, _| ns_view(window))
        .ok()
        .flatten();
    let mut ids = [0; 3];
    let attached = view.is_some_and(|view| unsafe {
        ms_vr_panel_attach(
            view.0,
            (WIDTH * SCALE) as u32,
            (HEIGHT * SCALE) as u32,
            ids.as_mut_ptr(),
        )
    });
    let Some(view) = view.filter(|_| attached) else {
        eprintln!("VR panel: no pictures to share with MetalVR");
        PANEL.set(None);
        ROOT.set(WeakEntity::new_invalid());
        let _ = window.update(cx, |_, window, _| window.remove_window());
        return None;
    };
    let _ = window.update(cx, |_, window, _| window.refresh());
    Some(Panel { window, view, ids })
}

// ---- the server ----

/// What the two threads share besides their messages
#[derive(Default)]
struct Shared {
    /// The newest picture: which of the three in the upper half, its serial in the lower
    newest: AtomicU64,
    /// A frame is being made on the main thread
    busy: AtomicBool,
}

enum Message {
    /// The server is there: the pictures' ids are wanted, None when there is no window to show
    Open(oneshot::Sender<Option<[u32; 3]>>),
    Frame(Vec<Event>),
    /// The headset shows the home, or no longer does
    Visible(bool),
}

/// Shows MetalSharp in MetalVR's home whenever its server runs, for as long as MetalSharp does.
pub fn install(app: WeakEntity<MetalSharpApp>, cx: &mut App) {
    static STARTED: AtomicBool = AtomicBool::new(false);
    if STARTED.swap(true, Ordering::SeqCst) {
        return;
    }
    let (sender, mut receiver) = mpsc::unbounded();
    let shared = Arc::new(Shared::default());
    let for_thread = shared.clone();
    let _ = std::thread::Builder::new()
        .name("vr-panel".into())
        .spawn(move || serve(&sender, &for_thread));
    cx.spawn(async move |cx| {
        let mut panel: Option<Panel> = None;
        while let Some(message) = receiver.next().await {
            match message {
                Message::Open(reply) => {
                    if panel.is_none() {
                        panel = open_panel(&app, cx);
                        if let Some(panel) = &panel {
                            frame(panel, Vec::new(), &shared, cx);
                        }
                    }
                    let _ = reply.send(panel.as_ref().map(|panel| panel.ids));
                }
                Message::Frame(events) => {
                    if let Some(panel) = &panel {
                        frame(panel, events, &shared, cx);
                    }
                    shared.busy.store(false, Ordering::Release);
                }
                Message::Visible(visible) => {
                    unsafe { ms_vr_panel_keep_awake(visible) };
                    SEEN.set(visible);
                    if let Some(panel) = &panel {
                        apply(panel, Event::Leave, cx);
                        if visible {
                            frame(panel, Vec::new(), &shared, cx);
                        }
                    }
                }
            }
        }
    })
    .detach();
}

fn port() -> u16 {
    std::env::var("METALVR_PORT")
        .ok()
        .and_then(|port| port.parse().ok())
        .unwrap_or(DEFAULT_PORT)
}

type Sender = mpsc::UnboundedSender<Message>;

fn serve(sender: &Sender, shared: &Shared) {
    loop {
        if let Ok(stream) = TcpStream::connect((Ipv4Addr::LOCALHOST, port())) {
            let shown = AtomicU32::new(0);
            if let Err(error) = talk(stream, sender, shared, &shown) {
                eprintln!("VR panel: {error}");
            }
            GAME_OPEN.store(false, Ordering::Relaxed);
            if shown.load(Ordering::Relaxed) & VISIBLE != 0
                && sender.unbounded_send(Message::Visible(false)).is_err()
            {
                return;
            }
            // an older MetalVR has no panel, or another one has it
            if shown.load(Ordering::Relaxed) == 0 {
                std::thread::sleep(Duration::from_secs(20));
            }
        }
        if sender.is_closed() {
            return;
        }
        std::thread::sleep(Duration::from_millis(1500));
    }
}

static GAME_OPEN: AtomicBool = AtomicBool::new(false);
const VISIBLE: u32 = 1;
const OPENED: u32 = 2;

fn talk(
    mut stream: TcpStream,
    sender: &Sender,
    shared: &Shared,
    state: &AtomicU32,
) -> std::io::Result<()> {
    stream.set_nodelay(true)?;
    stream.set_read_timeout(Some(Duration::from_secs(5)))?;
    let hello = wire::exchange(&mut stream, wire::HELLO, &wire::hello())?;
    wire::check(&hello)?;
    let (reply, answer) = oneshot::channel();
    if sender.unbounded_send(Message::Open(reply)).is_err() {
        return Ok(());
    }
    let Ok(Some(ids)) = futures::executor::block_on(answer) else {
        return Err(std::io::Error::other("no window for the headset"));
    };
    let open = wire::open((WIDTH * SCALE) as u32, (HEIGHT * SCALE) as u32, SCALE, &ids);
    wire::check(&wire::exchange(&mut stream, wire::PANEL_OPEN, &open)?)?;
    state.store(OPENED, Ordering::Relaxed);

    let mut waiting = Vec::new();
    let mut visible = false;
    loop {
        let newest = shared.newest.load(Ordering::Acquire);
        let request = wire::poll((newest >> 32) as u32, newest as u32);
        let response = wire::exchange(&mut stream, wire::PANEL_POLL, &request)?;
        wire::check(&response)?;
        let (now_visible, events) = wire::events(&response)?;
        GAME_OPEN.store(wire::game_open(&response), Ordering::Relaxed);
        waiting.extend(events);
        if now_visible != visible {
            visible = now_visible;
            state.store(
                OPENED | if visible { VISIBLE } else { 0 },
                Ordering::Relaxed,
            );
            if sender.unbounded_send(Message::Visible(visible)).is_err() {
                return Ok(());
            }
        }
        if !visible {
            waiting.clear();
            std::thread::sleep(Duration::from_millis(150));
            continue;
        }
        if !shared.busy.swap(true, Ordering::AcqRel)
            && sender
                .unbounded_send(Message::Frame(std::mem::take(&mut waiting)))
                .is_err()
        {
            return Ok(());
        }
        std::thread::sleep(Duration::from_millis(9));
    }
}

/// MetalVR's protocol, as far as a panel needs it: little-endian, as both sides are on the same Mac
mod wire {
    use super::{Event, Read, TcpStream, Write};
    use std::io::{Error, Result};

    const MAGIC: u32 = 0x3152_564d;
    const RESPONSE: u16 = 0x8000;
    const VERSION: u32 = super::PROTOCOL_VERSION;
    pub const HELLO: u16 = 1;
    pub const PANEL_OPEN: u16 = 14;
    pub const PANEL_POLL: u16 = 15;
    const MAX_EVENTS: usize = 16;
    const EVENT_SIZE: usize = 20;

    pub fn message(kind: u16, payload: &[u8]) -> Vec<u8> {
        let mut out = Vec::with_capacity(12 + payload.len());
        out.extend(MAGIC.to_le_bytes());
        out.extend(kind.to_le_bytes());
        out.extend(0u16.to_le_bytes());
        out.extend((payload.len() as u32).to_le_bytes());
        out.extend(payload);
        out
    }

    pub fn exchange(stream: &mut TcpStream, kind: u16, payload: &[u8]) -> Result<Vec<u8>> {
        stream.write_all(&message(kind, payload))?;
        let mut header = [0u8; 12];
        stream.read_exact(&mut header)?;
        let size = word(&header, 8).unwrap_or(0) as usize;
        if word(&header, 0) != Some(MAGIC)
            || u16::from_le_bytes([header[4], header[5]]) != kind | RESPONSE
            || size > 65536
        {
            return Err(Error::other("MetalVR answered something else"));
        }
        let mut response = vec![0; size];
        stream.read_exact(&mut response)?;
        Ok(response)
    }

    fn word(bytes: &[u8], at: usize) -> Option<u32> {
        Some(u32::from_le_bytes(bytes.get(at..at + 4)?.try_into().ok()?))
    }

    /// Every response begins with its result, 0 when all went well
    pub fn check(response: &[u8]) -> Result<()> {
        match word(response, 0) {
            Some(0) => Ok(()),
            Some(result) => Err(Error::other(format!("MetalVR answered error {result}"))),
            None => Err(Error::other("MetalVR answered nothing")),
        }
    }

    pub fn hello() -> Vec<u8> {
        let mut out = Vec::new();
        out.extend(VERSION.to_le_bytes());
        out.extend(std::process::id().to_le_bytes());
        out.extend(0u32.to_le_bytes()); // no graphics of its own
        let mut name = [0u8; 128];
        name[..10].copy_from_slice(b"MetalSharp");
        out.extend(name);
        out
    }

    pub fn open(width: u32, height: u32, scale: f32, ids: &[u32; 3]) -> Vec<u8> {
        let mut out = Vec::new();
        out.extend(width.to_le_bytes());
        out.extend(height.to_le_bytes());
        out.extend(scale.to_le_bytes());
        out.extend((ids.len() as u32).to_le_bytes());
        for id in ids {
            out.extend(id.to_le_bytes());
        }
        out
    }

    pub fn poll(image: u32, serial: u32) -> Vec<u8> {
        [image.to_le_bytes(), serial.to_le_bytes()].concat()
    }

    pub fn game_open(response: &[u8]) -> bool {
        word(response, 4).is_some_and(|flags| flags & 2 != 0)
    }

    /// Whether the headset shows the home, and what the controllers did
    pub fn events(response: &[u8]) -> Result<(bool, Vec<Event>)> {
        let short = || Error::other("MetalVR's answer is cut short");
        let visible = word(response, 4).ok_or_else(short)? & 1 != 0;
        let count = word(response, 12).ok_or_else(short)? as usize;
        let mut events = Vec::new();
        for index in 0..count.min(MAX_EVENTS) {
            let at = 16 + index * EVENT_SIZE;
            let number = |field: usize| {
                word(response, at + field)
                    .map(f32::from_bits)
                    .filter(|value| value.is_finite())
                    .ok_or_else(short)
            };
            let (x, y) = (number(4)?, number(8)?);
            events.push(match word(response, at).ok_or_else(short)? {
                1 => Event::Move(x, y),
                2 => Event::Down(x, y),
                3 => Event::Up(x, y),
                4 => Event::Leave,
                5 => Event::Scroll(x, y, number(12)?, number(16)?),
                6 => Event::Back,
                _ => continue,
            });
        }
        Ok((visible, events))
    }
}

#[cfg(test)]
mod tests {
    use super::{Event, wire};

    fn response(flags: u32, events: &[(u32, [f32; 4])]) -> Vec<u8> {
        let mut out: Vec<u8> = [0, flags, 7, events.len() as u32]
            .iter()
            .flat_map(|word| word.to_le_bytes())
            .collect();
        for (kind, numbers) in events {
            out.extend(kind.to_le_bytes());
            out.extend(numbers.iter().flat_map(|number| number.to_le_bytes()));
        }
        out
    }

    #[test]
    fn requests_have_the_sizes_metalvr_reads() {
        assert_eq!(wire::hello().len(), 140);
        assert_eq!(wire::open(2240, 1440, 2.0, &[1, 2, 3]).len(), 28);
        assert_eq!(wire::poll(1, 9), [1, 0, 0, 0, 9, 0, 0, 0]);
        let message = wire::message(wire::PANEL_POLL, &[5; 8]);
        assert_eq!(&message[..12], b"MVR1\x0f\0\0\0\x08\0\0\0");
        assert_eq!(message.len(), 20);
    }

    #[test]
    fn what_the_controllers_did_comes_in_order() {
        let answer = response(
            1,
            &[
                (1, [10.0, 20.0, 0.0, 0.0]),
                (2, [10.0, 20.0, 0.0, 0.0]),
                (3, [11.0, 20.0, 0.0, 0.0]),
                (5, [5.0, 6.0, 0.0, -30.0]),
                (6, [0.0; 4]),
                (4, [0.0; 4]),
                (99, [0.0; 4]),
            ],
        );
        wire::check(&answer).unwrap();
        assert_eq!(
            wire::events(&answer).unwrap(),
            (
                true,
                vec![
                    Event::Move(10.0, 20.0),
                    Event::Down(10.0, 20.0),
                    Event::Up(11.0, 20.0),
                    Event::Scroll(5.0, 6.0, 0.0, -30.0),
                    Event::Back,
                    Event::Leave,
                ]
            )
        );
    }

    #[test]
    fn a_broken_answer_is_an_error_and_not_a_click() {
        let whole = response(1, &[(2, [10.0, 20.0, 0.0, 0.0])]);
        assert!(!wire::game_open(&whole) && wire::game_open(&response(3, &[])));
        assert!(wire::events(&whole[..whole.len() - 12]).is_err());
        assert!(wire::events(&response(1, &[(2, [f32::NAN, 0.0, 0.0, 0.0])])).is_err());
        assert!(wire::check(&5u32.to_le_bytes()).is_err());
        assert!(wire::check(&[]).is_err());
    }
}
