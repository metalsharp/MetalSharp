use crate::library_model::{self, LibGame, LibraryPage};
use crate::sharp_preview::sharp_deck::GateStep;
#[path = "library_layout.rs"]
mod library_layout;
use crate::pad::Pad as _;
use gpui::{
    App, AppContext, ClickEvent, Context, Focusable, FontWeight, ObjectFit, Render, Window, div,
    img, linear_color_stop, linear_gradient, prelude::*, px, relative, rgb, rgba,
};
use library_layout::LibraryLayout;
use serde::Deserialize;
use std::collections::HashMap;
use std::path::PathBuf;

#[path = "ui_data_location.rs"]
mod data_location_impl;
#[path = "ui_drive.rs"]
mod drive_impl;
#[path = "ui_game_settings.rs"]
mod game_settings_impl;
#[path = "ui_live.rs"]
mod live_impl;
#[path = "ui_runtime.rs"]
mod runtime_impl;
#[path = "ui_steamcmd.rs"]
mod steamcmd_impl;
#[path = "ui_welcome.rs"]
mod welcome_impl;
use game_settings_impl::{GameSettingsTab, RESOLUTIONS};
use live_impl::{LiveState, LogClass, MigrationViewState, SteamPending, UpdateDialog};
use steamcmd_impl::{CollectionView, SteamcmdModal};

const PAGE_BG: u32 = 0x080a0d;
const PANEL_BG: u32 = 0x101316;
const TEXT: u32 = 0xf2efe6;
const MUTED: u32 = 0x9aa09e;
/// The shelf's cards in the usual window; a wide one with small cards shows more (LibraryLayout::dock_slots).
const DOCK_VISIBLE_CARDS: usize = 5;
// Bundled sample artwork is visual-only, not a claim of game/runtime compatibility.
const LIBRARY_GAMES: [(&str, &str, &str); 20] = [
    ("Cyberpunk 2077", "cyberpunk.jpg", "cyberpunk-hero.jpg"),
    ("Hades", "hades.jpg", "hades-hero.jpg"),
    ("ELDEN RING", "elden-ring.jpg", "elden-ring-hero.jpg"),
    ("Stray", "stray.jpg", "stray-hero.jpg"),
    ("Balatro", "balatro.jpg", "balatro-hero.jpg"),
    ("Portal 2", "portal-2.jpg", "portal-2-hero.jpg"),
    (
        "Hollow Knight",
        "hollow-knight.jpg",
        "hollow-knight-hero.jpg",
    ),
    (
        "Stardew Valley",
        "stardew-valley.jpg",
        "stardew-valley-hero.jpg",
    ),
    ("The Witcher 3", "witcher-3.jpg", "witcher-3-hero.jpg"),
    ("No Man’s Sky", "no-mans-sky.jpg", "no-mans-sky-hero.jpg"),
    (
        "Baldur’s Gate 3",
        "baldurs-gate-3.jpg",
        "baldurs-gate-3-hero.jpg",
    ),
    (
        "Red Dead Redemption 2",
        "red-dead-redemption-2.jpg",
        "red-dead-redemption-2-hero.jpg",
    ),
    ("Skyrim Special Edition", "skyrim.jpg", "skyrim-hero.jpg"),
    ("Dead Cells", "dead-cells.jpg", "dead-cells-hero.jpg"),
    ("Celeste", "celeste.jpg", "celeste-hero.jpg"),
    ("Cuphead", "cuphead.jpg", "cuphead-hero.jpg"),
    ("Ori and the Blind Forest", "ori.jpg", "ori-hero.jpg"),
    ("DOOM Eternal", "doom-eternal.jpg", "doom-eternal-hero.jpg"),
    (
        "Disco Elysium",
        "disco-elysium.jpg",
        "disco-elysium-hero.jpg",
    ),
    ("Terraria", "terraria.jpg", "terraria-hero.jpg"),
];
fn library_search_placeholder(window_width: f32) -> &'static str {
    if window_width <= 800.0 {
        t!("Search")
    } else {
        t!("Search games…")
    }
}

fn dock_card_lift(index: usize, selected: usize, slots: usize) -> f32 {
    let center = slots / 2;
    // the arch stops rising four cards out, so a long shelf's ends stay on it
    let arch = index.abs_diff(center).min(4) as f32 * 7.0;
    arch - if index == selected { 16.0 } else { 0.0 }
}

fn dock_card_angle(index: usize, slots: usize) -> i32 {
    let center = slots as i32 / 2;
    ((index as i32 - center) * 3).clamp(-12, 12)
}

use crate::i18n::LANGUAGES;

#[derive(Clone, Deserialize)]
#[serde(rename_all = "camelCase")]
struct SetupCopy {
    language_label: String,
    step_of: String,
    steps: Vec<String>,
    titles: Vec<String>,
    taglines: Vec<String>,
    lede: String,
    runtime_lede: String,
    bundled_tools: String,
    tool_extraction: String,
    tool_rar: String,
    tool_icons: String,
    tool_archives: String,
    install_runtime: String,
    install_complete: String,
    install_log: String,
    installing_steam: String,
    install_steam: String,
    steam_installed: String,
    start_steam_hint: String,
    device_name: String,
    device_placeholder: String,
    device_hint: String,
    api_key: String,
    api_placeholder: String,
    api_hint: String,
    launch: String,
    back: String,
    next: String,
    directx: String,
    directx_desc: String,
    steam: String,
    steam_desc: String,
    get_started: String,
    #[serde(default)]
    steam_failed: String,
    #[serde(default)]
    starting_installation: String,
    #[serde(default)]
    downloading_steam: String,
    #[serde(default)]
    creating_steam_prefix: String,
    #[serde(default)]
    retry_steam: String,
    #[serde(default)]
    preparing_steam: String,
    #[serde(default)]
    steam_install_failed: String,
    #[serde(default)]
    steam_install_timed_out: String,
    #[serde(default)]
    wrapper_warning: String,
    #[serde(default)]
    api_key_save_failed: String,
    #[serde(default)]
    api_key_steam_id_missing: String,
    #[serde(default)]
    install_failed: String,
    #[serde(default)]
    start_steam: String,
    #[serde(default)]
    start_steam_text: String,
    #[serde(default)]
    first_launch: String,
    #[serde(default)]
    first_launch_text: String,
}

impl SetupCopy {
    /// The FEX build installs MetalSharp Wine, not the x86_64 runtime bundles or GPTK, so its
    /// setup text says so. The locale files have only the regular wording; this text comes from the app's languages.
    fn for_variant(mut self) -> Self {
        if crate::variant::is_fex() {
            self.runtime_lede = t!("MetalSharp installs MetalSharp Wine, a native Arm64 Wine that runs Windows x86 games with FEX and Direct3D through Mullion (Metal), along with Steam support files.").into();
            self.tool_extraction = t!("Archive extraction").into();
            self.directx_desc = t!("Direct3D through Mullion, on Metal.").into();
        } else {
            // the locale files' wording still names the Mono/FNA lane, which is gone
            self.runtime_lede = t!("Installs the Wine runtime, graphics runtimes and Steam support files. GPTK is not installed during first-time setup.").into();
        }
        self
    }
}

pub(crate) fn asset_path(name: &str) -> PathBuf {
    let bundled = std::env::current_exe()
        .ok()
        .and_then(|exe| exe.parent().map(PathBuf::from))
        .map(|exe_dir| exe_dir.join("../Resources/assets").join(name));
    if let Some(path) = bundled.filter(|path| path.is_file()) {
        return path;
    }
    PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .join("assets")
        .join(name)
}

/**
 * Renders a fixed-size vector icon that does not shrink inside flexible controls.
 *
 * @param asset - SVG asset registered with the application.
 * @param size - Icon size in logical points.
 * @param color - Foreground RGB color.
 * @returns A vector icon with consistent sizing and alignment.
 */
pub(crate) fn control_icon(asset: &'static str, size: f32, color: u32) -> gpui::Svg {
    gpui::svg()
        .path(asset)
        .size(px(size))
        .flex_none()
        .text_color(rgb(color))
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum PreviewTheme {
    Dark,
    Light,
    Forest,
    OrangePeel,
    Dragonfruit,
    Lava,
    Space,
    Ocean,
    Honey,
    Neon,
}

impl PreviewTheme {
    const ALL: [Self; 10] = [
        Self::Dark,
        Self::Light,
        Self::Forest,
        Self::OrangePeel,
        Self::Dragonfruit,
        Self::Lava,
        Self::Space,
        Self::Ocean,
        Self::Honey,
        Self::Neon,
    ];

    fn label(self) -> &'static str {
        match self {
            Self::Dark => t!("Dark"),
            Self::Light => t!("Light"),
            Self::Forest => t!("Forest"),
            Self::OrangePeel => t!("Orange Peel"),
            Self::Dragonfruit => t!("Dragonfruit"),
            Self::Lava => t!("Lava"),
            Self::Space => t!("Space"),
            Self::Ocean => t!("Ocean"),
            Self::Honey => t!("Honey"),
            Self::Neon => t!("Neon"),
        }
    }

    fn render_icon(self, color: u32, size: f32) -> gpui::AnyElement {
        let asset = match self {
            Self::Dark => Some("theme-moon.svg"),
            Self::Light => Some("theme-sun.svg"),
            Self::Forest => Some("theme-forest.svg"),
            Self::OrangePeel => Some("theme-orange.svg"),
            Self::Dragonfruit => Some("theme-dragonfruit.svg"),
            Self::Space => Some("theme-galaxy.svg"),
            Self::Ocean => Some("theme-ocean.svg"),
            Self::Honey => Some("theme-honey.svg"),
            Self::Neon => Some("icon-bolt.svg"),
            Self::Lava => None,
        };
        if let Some(asset) = asset {
            gpui::svg()
                .path(asset)
                .size(px(size))
                .text_color(rgb(color))
                .into_any_element()
        } else {
            div()
                .text_size(px(size))
                .text_color(rgb(color))
                .child(match self {
                    Self::Lava => "♨",
                    _ => unreachable!(),
                })
                .into_any_element()
        }
    }

    fn button_border(self) -> u32 {
        if self == Self::Light {
            0xd4d4d4
        } else {
            self.accent()
        }
    }

    fn menu_bg(self) -> u32 {
        if self == Self::Light {
            0xffffff
        } else {
            self.control_bg()
        }
    }

    fn menu_hover(self) -> u32 {
        if self == Self::Light {
            0xeeeeee
        } else {
            self.control_hover()
        }
    }

    fn accent(self) -> u32 {
        match self {
            // black and white: the accent is white
            Self::Dark => 0xf2f2f2,
            Self::Light => 0x4db8ff,
            Self::Forest => 0x6fce88,
            Self::OrangePeel => 0xff9a45,
            Self::Dragonfruit => 0xff66aa,
            // a calm, slightly bright cabernet
            Self::Lava => 0xb0394d,
            Self::Space => 0xb48cff,
            Self::Ocean => 0x4ea8ff,
            Self::Honey => 0xf2c14e,
            Self::Neon => 0x19f0ff,
        }
    }

    fn dock_glow(self) -> u32 {
        match self {
            Self::Dark => 0x2aa1ff,
            // a white page: the glow is the accent's blue (cream vanished on it)
            Self::Light => 0x4db8ff,
            Self::Forest => 0x6fce88,
            Self::OrangePeel => 0xff7a1a,
            Self::Dragonfruit => 0xff2e88,
            Self::Lava => 0xc8455c,
            // Purple underglow beneath the dock's cards.
            Self::Space => 0x8a3dff,
            Self::Ocean => 0x1f7bff,
            Self::Honey => 0xffb020,
            Self::Neon => 0xff2bd6,
        }
    }

    fn control_bg(self) -> u32 {
        match self {
            Self::Dark => 0x000000,
            Self::Light => 0xffffff,
            Self::Forest => 0x182219,
            Self::OrangePeel => 0x231610,
            Self::Dragonfruit => 0x2c182a,
            Self::Lava => 0x22090e,
            Self::Space => 0x120d24,
            Self::Ocean => 0x0c1826,
            Self::Honey => 0x221b0c,
            Self::Neon => 0x0a0b14,
        }
    }

    fn control_hover(self) -> u32 {
        match self {
            Self::Dark => 0x161616,
            Self::Light => 0xf0f0f0,
            Self::Forest => 0x1e2b20,
            Self::OrangePeel => 0x2b1b12,
            Self::Dragonfruit => 0x361e33,
            Self::Lava => 0x320f16,
            Self::Space => 0x1c1535,
            Self::Ocean => 0x122236,
            Self::Honey => 0x2e2410,
            Self::Neon => 0x14162a,
        }
    }

    fn control_text(self) -> u32 {
        match self {
            Self::Light => 0x000000,
            Self::Forest => 0xdce8dc,
            Self::OrangePeel => 0xf2e4d8,
            Self::Dragonfruit => 0xf8e4f0,
            Self::Lava => 0xfbeef0,
            Self::Space => 0xece6ff,
            Self::Ocean => 0xe2eefb,
            Self::Honey => 0xf6ecd2,
            Self::Neon => 0xe8fbff,
            Self::Dark => 0xffffff,
        }
    }

    fn border(self) -> u32 {
        match self {
            Self::Dark => 0x3a3a3a,
            Self::Light => 0xd4d4d4,
            Self::Forest => 0x45634b,
            Self::OrangePeel => 0x65452f,
            Self::Dragonfruit => 0x70405e,
            Self::Lava => 0x6a2a35,
            Self::Space => 0x4a3a78,
            Self::Ocean => 0x2f547a,
            Self::Honey => 0x6b5626,
            Self::Neon => 0x2a5d78,
        }
    }

    fn page_palette(self) -> crate::page_palette::PagePalette {
        crate::page_palette::PagePalette {
            accent: self.accent(),
            control_border: match self {
                Self::Dark => 0xffffff38,
                Self::Light => 0x0000002e,
                Self::Forest => 0x8cbe963d,
                Self::OrangePeel => 0xffaa783d,
                Self::Dragonfruit => 0xffaad23d,
                Self::Lava => 0xd0607a4d,
                Self::Space => 0xb48cff3d,
                Self::Ocean => 0x78b4ff3d,
                Self::Honey => 0xf2c14e3d,
                Self::Neon => 0x19f0ff4d,
            },
            control_bg: self.control_bg(),
            control_text: self.control_text(),
            hover: self.control_hover(),
            menu_bg: self.menu_bg(),
            menu_hover: self.menu_hover(),
            light: self == Self::Light,
            glass: false,
        }
    }

    /// The website's chrome spectrum (cyan → blue → violet) for the default
    /// theme; other themes re-hue it around their own accent.
    fn spectrum(self) -> [gpui::Hsla; 3] {
        if self == Self::Dark {
            return [
                rgb(crate::page_palette::tc(0x5fe1ff)).into(),
                rgb(crate::page_palette::tc(0x3d7bff)).into(),
                rgb(crate::page_palette::tc(0x9b7bff)).into(),
            ];
        }
        // Galaxy: cosmic blue → violet → nebula magenta.
        if self == Self::Space {
            return [
                rgb(crate::page_palette::tc(0x6a7dff)).into(),
                rgb(crate::page_palette::tc(0x9b5cff)).into(),
                rgb(crate::page_palette::tc(0xe36bff)).into(),
            ];
        }
        // Neon: electric cyan → violet → hot magenta.
        if self == Self::Neon {
            return [
                rgb(crate::page_palette::tc(0x19f0ff)).into(),
                rgb(crate::page_palette::tc(0x7a5cff)).into(),
                rgb(crate::page_palette::tc(0xff2bd6)).into(),
            ];
        }
        let base: gpui::Hsla = rgb(self.accent()).into();
        let shift = |hue: f32, lightness: f32| gpui::Hsla {
            h: (base.h + hue).rem_euclid(1.0),
            s: base.s,
            l: (base.l + lightness).clamp(0.0, 0.88),
            a: 1.0,
        };
        [shift(-0.05, 0.12), base, shift(0.06, -0.06)]
    }

    /// Page background behind the library and collection views.
    fn page_bg(self) -> u32 {
        match self {
            Self::Dark => 0x000000,
            Self::Light => 0xffffff,
            Self::Space => 0x0a0818,
            Self::Ocean => 0x08111c,
            Self::Honey => 0x15120a,
            Self::Neon => 0x05060c,
            _ => 0x111416,
        }
    }

    /// The lighter top of gradients that fade into `page_bg`.
    fn page_bg_raised(self) -> u32 {
        match self {
            Self::Dark => 0x0b0b0b,
            Self::Light => 0xf4f4f4,
            Self::Space => 0x140f2a,
            Self::Ocean => 0x0f1d2e,
            Self::Honey => 0x211b0e,
            Self::Neon => 0x0d0f1f,
            _ => 0x1a1d20,
        }
    }

    /// Chrome bar ink: (the lighter edge, the deep edge).
    fn chrome_ink(self) -> (u32, u32) {
        match self {
            Self::Dark => (0x080808, 0x000000),
            Self::Light => (0xf7f7f7, 0xffffff),
            Self::Space => (0x110c26, 0x07051a),
            Self::Ocean => (0x0b1726, 0x050b14),
            Self::Honey => (0x1a150a, 0x0d0a05),
            Self::Neon => (0x0b0c1a, 0x030309),
            _ => (0x0d1018, 0x07080d),
        }
    }
}

impl PreviewTheme {
    fn hero_title(self) -> u32 {
        match self {
            Self::Dark => 0xffffff,
            Self::Light => 0x000000,
            Self::Space => 0xe4dcff,
            Self::Ocean => 0xdcecff,
            Self::Neon => 0xe8fbff,
            _ => 0xefcf9d,
        }
    }

    /// How the library's fixed colors are shown: black and white for Dark and Light, as they are otherwise.
    fn tone(self) -> crate::page_palette::Tone {
        match self {
            Self::Dark => crate::page_palette::Tone::Black,
            Self::Light => crate::page_palette::Tone::White,
            _ => crate::page_palette::Tone::Keep,
        }
    }

    /// Electron `useTheme` identifiers (persisted like localStorage `metalsharp-theme`).
    fn storage_id(self) -> &'static str {
        match self {
            Self::Dark => "dark",
            Self::Light => "light",
            Self::Forest => "forest",
            Self::OrangePeel => "orange-peel",
            Self::Dragonfruit => "dragonfruit",
            Self::Lava => "lava",
            Self::Space => "space",
            Self::Ocean => "ocean",
            Self::Honey => "honey",
            Self::Neon => "neon",
        }
    }
}

/// Website-style bar surface: deep ink, a hue wash from each end, and a
/// spectrum hairline on the edge that meets the page.
/// The text color that reads on `color` (0xRRGGBB): near-black on a light one, white on a dark one.
fn ink_on(color: u32) -> u32 {
    let (r, g, b) = ((color >> 16) & 0xff, (color >> 8) & 0xff, color & 0xff);
    // perceived brightness, 0-255
    if (r * 299 + g * 587 + b * 114) / 1000 > 140 {
        0x101318
    } else {
        0xffffff
    }
}

fn chrome_bar(theme: PreviewTheme, hairline_at_bottom: bool) -> gpui::Div {
    let [first, middle, last] = theme.spectrum();
    let (light, deep) = theme.chrome_ink();
    let (top, bottom) = if hairline_at_bottom {
        (light, deep)
    } else {
        (deep, light)
    };
    let wash = |color: gpui::Hsla, strength: f32, from_left: bool| {
        let (a, b) = if from_left {
            (color.opacity(strength), color.opacity(0.0))
        } else {
            (color.opacity(0.0), color.opacity(strength))
        };
        div().h_full().bg(linear_gradient(
            90.,
            linear_color_stop(a, 0.),
            linear_color_stop(b, 1.),
        ))
    };
    let segment = |from: gpui::Hsla, to: gpui::Hsla, share: f32| {
        div().h_full().w(relative(share)).bg(linear_gradient(
            90.,
            linear_color_stop(from, 0.),
            linear_color_stop(to, 1.),
        ))
    };
    let hairline = div()
        .absolute()
        .left(px(0.))
        .right(px(0.))
        .h(px(1.))
        .flex()
        .opacity(0.55)
        .child(segment(first.opacity(0.0), first, 0.12))
        .child(segment(first, middle, 0.38))
        .child(segment(middle, last, 0.38))
        .child(segment(last, last.opacity(0.0), 0.12));
    let hairline = if hairline_at_bottom {
        hairline.bottom(px(0.))
    } else {
        hairline.top(px(0.))
    };
    div()
        .relative()
        .bg(linear_gradient(
            180.,
            linear_color_stop(rgb(top), 0.),
            linear_color_stop(rgb(bottom), 1.),
        ))
        .child(
            div()
                .absolute()
                .top(px(0.))
                .left(px(0.))
                .right(px(0.))
                .bottom(px(0.))
                .flex()
                .child(wash(middle, 0.09, true).w(relative(0.45)))
                .child(div().flex_1())
                .child(wash(last, 0.06, false).w(relative(0.35))),
        )
        .child(hairline)
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum ArtMenuAnchor {
    Hero,
    Card,
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum LauncherAction {
    Steam,
    Ubisoft,
    Rockstar,
    BattleNet,
    /// Epic Games: the Epic Games Launcher (the Windows app).
    EpicLauncher,
    /// Windows Programs: pick an .exe or .msi to install into the Sharp Library.
    InstallProgram,
    /// Game Jolt: its Collection, with the Game Jolt browser games are downloaded from (#822).
    BrowseGameJolt,
    /// GOG: the next setup step (Create Prefix, Login), then Sync.
    SharpStore(&'static str),
}

/// The header's launcher button sits over the sidebar's column, which a store launcher's full label
/// ("Install Rockstar Launcher") outgrew (#862): the header says only the verb, as the page and icon name the launcher.
/// The empty page's button keeps the whole label.
fn header_launcher_label(action: LauncherAction, label: &'static str) -> &'static str {
    if !matches!(
        action,
        LauncherAction::Ubisoft
            | LauncherAction::Rockstar
            | LauncherAction::BattleNet
            | LauncherAction::EpicLauncher
    ) {
        return label;
    }
    if label.starts_with("Installing") {
        tn!("Installing…")
    } else if label.starts_with("Install") {
        tn!("Install")
    } else if label.starts_with("Launch") {
        tn!("Launch")
    } else if label.starts_with("Run") {
        tn!("Run")
    } else if label.starts_with("Stop") {
        tn!("Stop")
    } else {
        label
    }
}

impl LauncherAction {
    /// Backend route prefix of the Rockstar and Battle.net launchers.
    fn route(self) -> &'static str {
        match self {
            Self::Steam => "steam",
            Self::Ubisoft => "ubisoft",
            Self::Rockstar => "rockstar",
            Self::BattleNet => "battlenet",
            Self::EpicLauncher => "epiclauncher",
            Self::InstallProgram | Self::BrowseGameJolt | Self::SharpStore(_) => "sharp-library",
        }
    }
    fn display_name(self) -> &'static str {
        match self {
            Self::Steam => "Steam",
            Self::Ubisoft => "Ubisoft Connect",
            Self::Rockstar => "Rockstar Games Launcher",
            Self::BattleNet => "Battle.net",
            Self::EpicLauncher => "Epic Games",
            Self::InstallProgram => tn!("Windows program"),
            Self::BrowseGameJolt => "Game Jolt",
            Self::SharpStore(_) => "GOG",
        }
    }
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum LibraryTab {
    Play,
    Collection,
    SharpLibrary,
    Logs,
}

/// Where a Sharp Library entry (`source`, the deck's "gog", "windows" or "gamejolt", and its id) is in a page's
/// games.
fn deck_game_index(games: &[LibGame], source: &str, id: &str) -> Option<usize> {
    games.iter().position(|game| {
        game.source.as_deref() == Some(source) && game.external_id.as_deref() == Some(id)
    })
}

fn preview_games() -> Vec<LibGame> {
    LIBRARY_GAMES
        .iter()
        .enumerate()
        .map(|(index, (name, cover, hero))| LibGame {
            appid: index as u64 + 1,
            name: (*name).to_owned(),
            installed: true,
            state: Some("installed".into()),
            launch_method: Some("d3dmetal".into()),
            preview_art: Some((*cover, *hero)),
            ..Default::default()
        })
        .collect()
}

/// Text fields of a Windows program's or Game Jolt game's settings, for the game they were opened on.
struct SharpSettingInputs {
    key: (LibraryPage, u64),
    name: gpui::Entity<crate::search_input::SearchInput>,
    args: gpui::Entity<crate::search_input::SearchInput>,
}

pub struct MetalSharpApp {
    streaming_unpair_confirm: bool,
    streaming_unpair_deadline: Option<std::time::Instant>,
    show_setup: bool,
    theme: PreviewTheme,
    theme_menu_open: bool,
    steam_options_open: bool,
    page: LibraryPage,
    sidebar_open: bool,
    /// Slide of the sidebar: when it started and whether it is opening.
    sidebar_slide: Option<(std::time::Instant, bool)>,
    /// The window is narrow enough that the sidebar covers the page.
    sidebar_is_overlay: bool,
    page_top_inset: f32,
    settings_open: bool,
    settings_preview: Option<gpui::Entity<crate::settings_preview::SettingsPreview>>,
    streaming_open: bool,
    streaming_installed: bool,
    streaming_running: bool,
    streaming_pin: Option<gpui::Entity<crate::search_input::SearchInput>>,
    steam_running: bool,
    sharp_preview: Option<gpui::Entity<crate::sharp_preview::SharpPreview>>,
    logs_preview: Option<gpui::Entity<crate::logs_preview::LogsPreview>>,
    search_input: Option<gpui::Entity<crate::search_input::SearchInput>>,
    setup_inputs: Option<[gpui::Entity<crate::search_input::SearchInput>; 2]>,
    search_query: String,
    /// Displayed (installed, ordered) games: live library or bundled samples.
    games: Vec<LibGame>,
    selected_game: usize,
    dock_start: usize,
    pipeline_menu_open: bool,
    collection_menu: Option<(LibraryPage, u64)>,
    collection_view: CollectionView,
    steamcmd_modal: Option<SteamcmdModal>,
    steamcmd_inputs: Option<[gpui::Entity<crate::search_input::SearchInput>; 3]>,
    /// Game Settings > Advanced: the field that adds environment variables, and the DLL overrides one.
    tuning_inputs: Option<[gpui::Entity<crate::search_input::SearchInput>; 3]>,
    /// The environment variable being edited in its row, by name, and the field it is edited in
    env_edit: Option<(String, gpui::Entity<crate::search_input::SearchInput>)>,
    /// Whether Game Settings shows its Advanced Settings (collapsed whenever the popup opens or the
    /// game changes)
    game_settings_tab: GameSettingsTab,
    /// The Metal HUD's metric list, opened under its row
    hud_metrics_open: bool,
    /// The Headset tab's list of headsets, and the guided setup of the chosen one over the settings
    headset_menu_open: bool,
    vr_setup_open: bool,
    /// The ALVR client name a streamed headset is trusted by, in the guided setup
    vr_trust_input: Option<gpui::Entity<crate::search_input::SearchInput>>,
    game_settings_open: bool,
    /// The game settings' Name and Launch arguments fields for a Windows program or Game Jolt game.
    sharp_setting_inputs: Option<SharpSettingInputs>,
    /// The game settings' field for a resolution of the user's own, under the ones to pick from
    resolution_input: Option<gpui::Entity<crate::search_input::SearchInput>>,
    /// The game settings popup's scroll position, for its scrollbar
    game_settings_scroll: gpui::ScrollHandle,
    /// The Collection grid's, and the page and view it is for: another one starts at its top
    collection_scroll: gpui::ScrollHandle,
    collection_scroll_for: Option<(LibraryPage, CollectionView)>,
    /// The [...] art menu of a Sharp Library entry, opened from the hero or
    /// from the selected dock card.
    art_menu: Option<ArtMenuAnchor>,
    /// Drive choice shown before a launcher or the GOG prefix is set up.
    drive_prompt: Option<drive_impl::DrivePrompt>,
    /// An installed GOG or Game Jolt game waiting on "Uninstall <game>?".
    game_uninstall_prompt: Option<LibGame>,
    /// The FEX | x86_64 switch waiting on its prompt, download or restart.
    runtime_switch: Option<runtime_impl::RuntimeSwitch>,
    uninstall_prompt: Option<drive_impl::UninstallPrompt>,
    hovered_card: Option<usize>,
    /// Keyboard focus of the Play view: arrows or WASD move between cards, Enter plays.
    play_focus: Option<gpui::FocusHandle>,
    active_tab: LibraryTab,
    step: usize,
    selected_language: &'static str,
    language_menu_open: bool,
    locales: HashMap<String, SetupCopy>,
    copy: SetupCopy,
    developer_mode: bool,
    low_performance: bool,
    /// Settings > General: games hidden in their settings are listed again
    show_hidden_games: bool,
    /// How many cards the shelf showed when last laid out (LibraryLayout::dock_slots)
    dock_slots: usize,
    /// Liquid Glass, Settings > General (macOS 26 and later; off in Low Performance Mode)
    liquid_glass: bool,
    /// Liquid Glass's transparency, 0–100 % (Settings > Library & Display): 0 is the tinted look.
    glass_transparency: u8,
    /// The game being played shows on the user's Discord profile (Settings > Integrations); off unless turned on
    discord_presence: bool,
    /// The window background last set (blurred for Liquid Glass)
    window_glass: Option<bool>,
    /// The library's layout, and the tab it opens on: Grid (Collection) or Steam Deck (Play).
    library_grid: bool,
    window_size: crate::window_layout::WindowSize,
    startup_video_seen: bool,
    migration_view: MigrationViewState,
    live: LiveState,
    observers: Vec<gpui::Subscription>,
}

impl MetalSharpApp {
    pub fn new() -> Self {
        let locales: HashMap<String, SetupCopy> =
            serde_json::from_str(include_str!("../assets/setup-locales.json"))
                .expect("setup locale data must be valid JSON");
        let copy = locales
            .get("en")
            .expect("English setup locale must be present")
            .clone();
        Self {
            streaming_unpair_confirm: false,
            streaming_unpair_deadline: None,
            show_setup: false,
            theme: PreviewTheme::Dark,
            theme_menu_open: false,
            steam_options_open: false,
            page: LibraryPage::Steam,
            sidebar_open: true,
            sidebar_slide: None,
            sidebar_is_overlay: false,
            page_top_inset: 0.0,
            settings_open: false,
            settings_preview: None,
            streaming_open: false,
            streaming_installed: false,
            streaming_running: false,
            streaming_pin: None,
            steam_running: false,
            sharp_preview: None,
            logs_preview: None,
            search_input: None,
            setup_inputs: None,
            search_query: String::new(),
            games: preview_games(),
            selected_game: 0,
            dock_start: 0,
            pipeline_menu_open: false,
            collection_menu: None,
            collection_view: CollectionView::Installed,
            steamcmd_modal: None,
            steamcmd_inputs: None,
            tuning_inputs: None,
            env_edit: None,
            game_settings_tab: GameSettingsTab::Graphics,
            hud_metrics_open: false,
            headset_menu_open: false,
            vr_setup_open: false,
            vr_trust_input: None,
            game_settings_open: false,
            sharp_setting_inputs: None,
            resolution_input: None,
            game_settings_scroll: gpui::ScrollHandle::new(),
            collection_scroll: gpui::ScrollHandle::new(),
            collection_scroll_for: None,
            art_menu: None,
            drive_prompt: None,
            game_uninstall_prompt: None,
            runtime_switch: None,
            uninstall_prompt: None,
            hovered_card: None,
            play_focus: None,
            active_tab: LibraryTab::Play,
            step: 2,
            selected_language: "en",
            language_menu_open: false,
            locales,
            copy,
            developer_mode: false,
            low_performance: false,
            show_hidden_games: false,
            dock_slots: DOCK_VISIBLE_CARDS,
            liquid_glass: true,
            glass_transparency: 0,
            discord_presence: false,
            window_glass: None,
            library_grid: false,
            window_size: crate::window_layout::WindowSize::default(),
            startup_video_seen: false,
            migration_view: MigrationViewState::default(),
            live: LiveState::default(),
            observers: Vec::new(),
        }
    }

    fn ensure_inputs(&mut self, cx: &mut Context<Self>) {
        if self.setup_inputs.is_none() {
            let make = |placeholder: &str, secret: bool, cx: &mut Context<Self>| {
                cx.new(|cx| {
                    let mut input = crate::search_input::SearchInput::new(cx);
                    input.placeholder = placeholder.to_owned().into();
                    input.secret = secret;
                    input
                })
            };
            let device = make(&self.copy.device_placeholder.clone(), false, cx);
            let steam = make(&self.copy.api_placeholder.clone(), true, cx);
            self.setup_inputs = Some([device, steam]);
        }
        if self.tuning_inputs.is_none() {
            let make = |placeholder: &str, cx: &mut Context<Self>| {
                cx.new(|cx| {
                    let mut input = crate::search_input::SearchInput::new(cx);
                    input.placeholder = placeholder.to_owned().into();
                    input.font_size = 12.0;
                    input
                })
            };
            let env = make("DXVK_HUD=fps  NAME=\"a value\"", cx);
            let dlls = make("d3dx9_43=n,b; xinput1_3=b", cx);
            let args = make("-windowed \"-path C:\\Games\"", cx);
            self.tuning_inputs = Some([env, dlls, args]);
            self.fill_tuning_inputs(cx);
            self.resolution_input = Some(make("1600x900", cx));
            self.fill_resolution_input(cx);
        }
        if self.streaming_pin.is_none() {
            self.streaming_pin = Some(cx.new(|cx| {
                let mut input = crate::search_input::SearchInput::new(cx);
                input.placeholder = t!("PIN").into();
                input.secret = true;
                input
            }));
        }
        if let Some(pin) = &self.streaming_pin {
            pin.update(cx, |input, _| {
                if input.placeholder.as_ref() != t!("PIN") {
                    input.placeholder = t!("PIN").into();
                }
            });
        }
        if let Some(inputs) = &self.setup_inputs {
            let placeholders = [
                self.copy.device_placeholder.clone(),
                self.copy.api_placeholder.clone(),
            ];
            for (input, placeholder) in inputs.iter().zip(placeholders) {
                input.update(cx, |input, _| {
                    if input.placeholder.as_ref() != placeholder {
                        input.placeholder = placeholder.into();
                    }
                });
            }
        }
    }

    fn close_streaming_panel(&mut self, cx: &mut Context<Self>) {
        self.streaming_open = false;
        self.streaming_unpair_confirm = false;
        self.streaming_unpair_deadline = None;
        self.live.streaming.session += 1;
        if let Some(pin) = &self.streaming_pin {
            pin.update(cx, |input, cx| input.clear(cx));
        }
        cx.notify();
    }

    fn change_language(&mut self, code: &'static str, cx: &mut Context<Self>) {
        self.selected_language = code;
        crate::i18n::set_language(code);
        if let Some(copy) = self.locales.get(code).cloned() {
            self.copy = copy;
        }
        self.save_ui_state(cx);
        // every text on screen is in the old language: the menu bar, the library and the pages it owns draw again
        crate::app_menu::rebuild(cx);
        if let Some(settings) = &self.settings_preview {
            settings.update(cx, |_, cx| cx.notify());
        }
        if let Some(sharp) = &self.sharp_preview {
            sharp.update(cx, |_, cx| cx.notify());
        }
        if let Some(logs) = &self.logs_preview {
            logs.update(cx, |_, cx| cx.notify());
        }
        cx.notify();
    }

    fn render_status_screen(
        &self,
        title: String,
        detail: String,
        retry: bool,
        cx: &mut Context<Self>,
    ) -> gpui::Div {
        div()
            .size_full()
            .flex()
            .flex_col()
            .items_center()
            .justify_center()
            .gap(px(14.0))
            .bg(rgb(PAGE_BG))
            .font_family("Rethink Sans")
            .text_color(rgb(TEXT))
            .child(
                img(asset_path("metalsharp-logo.png"))
                    .size(px(72.0))
                    .object_fit(ObjectFit::Contain),
            )
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(10.0))
                    .text_size(px(20.0))
                    .font_weight(FontWeight::SEMIBOLD)
                    .children(crate::motion::in_progress(&title).then(|| {
                        crate::motion::spinner("status-loading", 20.0, TEXT, self.low_performance)
                    }))
                    .child(title),
            )
            .child(
                div()
                    .max_w(px(560.0))
                    .text_center()
                    .text_size(px(13.0))
                    .line_height(px(19.0))
                    .text_color(rgb(MUTED))
                    .child(detail),
            )
            .children(retry.then(|| {
                div()
                    .id("boot-retry")
                    .mt(px(6.0))
                    .h(px(40.0))
                    .px(px(22.0))
                    .flex()
                    .items_center()
                    .rounded(px(8.0))
                    .bg(rgb(crate::page_palette::tc(0xefe7d6)))
                    .text_color(rgb(crate::page_palette::tc(0x14161a)))
                    .font_weight(FontWeight::BOLD)
                    .cursor_pointer()
                    .on_press(cx.listener(|this, _, _, cx| this.retry_boot(cx)))
                    .child(t!("Retry"))
            }))
    }

    fn render_migration(&self, cx: &mut Context<Self>) -> gpui::Div {
        let view = &self.migration_view;
        let complete = view.status == "complete";
        let failed = view.status == "error";
        let percent = if view.total > 0 {
            (view.step as f32 / view.total as f32).clamp(0.0, 1.0)
        } else {
            0.0
        };
        div()
            .size_full()
            .flex()
            .items_center()
            .justify_center()
            .bg(rgb(PAGE_BG))
            .font_family("Rethink Sans")
            .text_color(rgb(TEXT))
            .child(
                div()
                    .w(px(520.0))
                    .max_w_full()
                    .p(px(28.0))
                    .rounded(px(14.0))
                    .border_1()
                    .border_color(rgb(crate::page_palette::tc(0x292b2d)))
                    .bg(rgb(PANEL_BG))
                    .flex()
                    .flex_col()
                    .gap(px(14.0))
                    .child(
                        div()
                            .text_size(px(22.0))
                            .font_family("Georgia")
                            .child(if complete {
                                t!("Update complete")
                            } else if failed {
                                t!("Migration failed")
                            } else {
                                t!("Finishing your update…")
                            }),
                    )
                    .child(div().text_size(px(13.0)).text_color(rgb(MUTED)).child(
                        if failed && !view.error.is_empty() {
                            view.error.clone()
                        } else if view.message.is_empty() {
                            t!("Migrating MetalSharp data to the new version.").to_owned()
                        } else {
                            view.message.clone()
                        },
                    ))
                    .child(
                        div()
                            .h(px(8.0))
                            .w_full()
                            .rounded_full()
                            .bg(rgb(crate::page_palette::tc(0x2a2d30)))
                            .child(
                                div()
                                    .h(px(8.0))
                                    .w(relative(if complete { 1.0 } else { percent }))
                                    .rounded_full()
                                    .bg(rgb(if failed { 0xd66a6a } else { 0xefe7d6 })),
                            ),
                    )
                    .children(complete.then(|| {
                        div()
                            .id("migration-restart")
                            .h(px(44.0))
                            .flex()
                            .items_center()
                            .justify_center()
                            .rounded(px(8.0))
                            .bg(rgb(crate::page_palette::tc(0xefe7d6)))
                            .text_color(rgb(crate::page_palette::tc(0x14161a)))
                            .font_weight(FontWeight::BOLD)
                            .cursor_pointer()
                            .on_press(
                                cx.listener(|this, _, _, cx| this.restart_after_migration(cx)),
                            )
                            .child(t!("Restart MetalSharp"))
                    })),
            )
    }

    /// The update's dialogs (UpdateDialog): a modal over the window, closed by its backdrop.
    fn render_update_dialog(
        &self,
        dialog: UpdateDialog,
        cx: &mut Context<Self>,
    ) -> gpui::Stateful<gpui::Div> {
        let button = |id: &'static str, label: gpui::SharedString, primary: bool| {
            div()
                .id(id)
                .h(px(34.0))
                .px(px(16.0))
                .flex()
                .items_center()
                .rounded(px(7.0))
                .border_1()
                .border_color(rgba(if primary { 0xefe7d6ff } else { 0xffffff2e }))
                .bg(rgb(if primary { 0xefe7d6 } else { 0x1d2124 }))
                .text_color(rgb(if primary { 0x14161a } else { 0xe6e8e7 }))
                .text_size(px(13.0))
                .font_weight(FontWeight::SEMIBOLD)
                .cursor_pointer()
                .child(label)
        };
        let close = |this: &mut Self, cx: &mut Context<Self>| {
            this.live.update_dialog = None;
            cx.notify();
        };
        let title = |text: String| {
            div()
                .text_size(px(17.0))
                .font_weight(FontWeight::BOLD)
                .child(text)
        };
        let body = |text: String| div().text_size(px(13.0)).line_height(px(19.0)).child(text);
        let buttons = || div().flex().justify_end().gap(px(8.0));
        let version = self.update_field("latest_version").unwrap_or_default();
        let (width, content): (f32, gpui::Div) = match dialog {
            UpdateDialog::WhatsNew => {
                let notes = self.update_field("release_notes").unwrap_or_default();
                let name = self
                    .update_field("release_name")
                    .filter(|name| !name.trim().is_empty());
                let notes = if notes.trim().is_empty() {
                    vec![
                        body(t!("No release notes were published for this update.").into())
                            .text_color(rgb(crate::page_palette::tc(0x9aa09e)))
                            .into_any_element(),
                    ]
                } else {
                    crate::markdown::render("update-notes", &notes)
                };
                (
                    560.0,
                    div()
                        .flex()
                        .flex_col()
                        .gap(px(14.0))
                        .child(
                            div()
                                .flex()
                                .flex_col()
                                .gap(px(3.0))
                                .child(title(t!("What's new in MetalSharp v{0}", version)))
                                .children(name.map(|name| {
                                    div()
                                        .text_size(px(12.0))
                                        .text_color(rgb(crate::page_palette::tc(0x9aa09e)))
                                        .child(name)
                                })),
                        )
                        .child(
                            div()
                                .id("update-notes-scroll")
                                .max_h(px(420.0))
                                .scrolls()
                                .pr(px(6.0))
                                .flex()
                                .flex_col()
                                .gap(px(9.0))
                                .children(notes),
                        )
                        .child(
                            buttons()
                                .child(
                                    button("update-notes-close", t!("Close").into(), false)
                                        .on_press(
                                            cx.listener(move |this, _, _, cx| close(this, cx)),
                                        ),
                                )
                                .children(self.update_available().then(|| {
                                    button("update-notes-update", t!("Update…").into(), true)
                                        .on_press(
                                            cx.listener(|this, _, _, cx| this.open_update(cx)),
                                        )
                                })),
                        ),
                )
            }
            UpdateDialog::Choose => {
                let size = |key: &str| {
                    self.live
                        .update_status
                        .as_ref()
                        .and_then(|s| s.get(key))
                        .and_then(serde_json::Value::as_u64)
                        .filter(|bytes| *bytes > 0)
                        .map(|bytes| t!(" · {0} MB", format!("{:.0}", bytes as f64 / 1_048_576.0)))
                        .unwrap_or_default()
                };
                // FEX marks the build this Mac runs; at the installed version it can't be picked.
                let fex = crate::variant::app_is_fex();
                let current = self.update_current_build();
                let option =
                    |id: &'static str, name: String, detail: String, variant: &'static str| {
                        let installed = self.update_is_installed(variant);
                        let name = if self.update_is_switch(variant) {
                            t!("Switch to {0}", name)
                        } else if fex && variant == current {
                            t!("{0} · current build", name)
                        } else {
                            name
                        };
                        div()
                            .id(id)
                            .p(px(14.0))
                            .rounded(px(9.0))
                            .border_1()
                            .border_color(rgba(crate::page_palette::tca(0xffffff24)))
                            .bg(rgba(crate::page_palette::tca(0xffffff08)))
                            .when(!installed, |option| {
                                option.cursor_pointer().hover(|style| {
                                    style
                                        .border_color(rgba(crate::page_palette::tca(0x5fb7e8ff)))
                                        .bg(rgba(crate::page_palette::tca(0x5fb7e81a)))
                                })
                            })
                            .opacity(if installed { 0.6 } else { 1.0 })
                            .flex()
                            .flex_col()
                            .gap(px(4.0))
                            .child(
                                div()
                                    .text_size(px(14.0))
                                    .font_weight(FontWeight::SEMIBOLD)
                                    .child(name),
                            )
                            .child(
                                div()
                                    .text_size(px(12.0))
                                    .line_height(px(17.0))
                                    .text_color(rgb(crate::page_palette::tc(0x9aa09e)))
                                    .child(detail),
                            )
                            .on_press(cx.listener(move |this, _, _, cx| {
                                this.start_update_download(variant, cx)
                            }))
                    };
                (
                    460.0,
                    div()
                        .flex()
                        .flex_col()
                        .gap(px(14.0))
                        .child(title(if self.update_switch_offered() {
                            t!("Switch your MetalSharp {0} build", version)
                        } else {
                            t!("Choose your MetalSharp {0} build", version)
                        }))
                        .child(body(if self.update_switch_offered() && current == "fex" {
                            t!("This Mac runs the Arm64 build with FEX. The x86_64 build of this version is also available.").into()
                        } else if self.update_switch_offered() {
                            t!("This Mac runs the x86_64 build. The Arm64 build with FEX of this version is also available.").into()
                        } else if fex {
                            t!("This update comes in two builds. The Arm64 build with FEX, which this Mac runs, is recommended.").into()
                        } else {
                            t!("This update comes in two builds. Pick the one for this Mac.").into()
                        }))
                        .child(option(
                            "update-choose-fex",
                            self.update_build_name("fex"),
                            if self.update_is_installed("fex") {
                                t!("Installed: the build this Mac runs, already at this version.").to_owned()
                            } else if fex {
                                t!( "Recommended. MetalSharp Wine for Apple Silicon, running x86 games through FEX.{0}",
                                    size("fex_download_size")
                                )
                            } else {
                                t!( "MetalSharp Wine for Apple Silicon, running x86 games through FEX. Needs macOS 15 or newer.{0}",
                                    size("fex_download_size")
                                )
                            },
                            "fex",
                        ))
                        .child(option(
                            "update-choose-regular",
                            self.update_build_name("regular"),
                            if fex {
                                t!( "The x86_64 Wine build, running games through Rosetta, for every macOS MetalSharp supports.{0}",
                                    size("regular_download_size")
                                )
                            } else {
                                t!( "The x86_64 Wine MetalSharp uses today, for every macOS MetalSharp supports.{0}",
                                    size("download_size")
                                )
                            },
                            "regular",
                        ))
                        .child(
                            buttons()
                                .child(button("update-choose-notes", t!("What's new").into(), false).on_press(
                                    cx.listener(|this, _, _, cx| this.open_whats_new(cx)),
                                ))
                                .child(button("update-choose-cancel", t!("Cancel").into(), false).on_press(cx.listener(
                                    move |this, _, _, cx| close(this, cx),
                                ))),
                        ),
                )
            }
            UpdateDialog::ArmNotice => {
                let detected = self.update_field("macos_version").filter(|v| !v.is_empty());
                let recommended = self.update_flag("fex_recommended");
                let (status, color) = match &detected {
                    Some(v) if recommended => (t!("This Mac is on macOS {0}.", v), 0x74d28a),
                    Some(v) => (t!("This Mac is on macOS {0}, older than 15.", v), 0xffd47f),
                    None => (
                        t!("MetalSharp could not read this Mac's macOS version.").to_owned(),
                        0xffd47f,
                    ),
                };
                (
                    460.0,
                    div()
                        .flex()
                        .flex_col()
                        .gap(px(14.0))
                        .child(title(t!("Before you install the Arm64 build").into()))
                        .child(body(t!( "{0} needs macOS 15 or newer, and macOS 26.4 or newer for 32-bit games. Please make sure this Mac is on macOS 15 or newer before you continue: on an older version it may not work on your system.",
                            self.update_build_name("fex")
                        )))
                        .child(body(t!( "If it isn't, update to the regular {0} release instead.",
                            self.update_build_name("regular")
                        )))
                        .child(div().text_size(px(12.5)).font_weight(FontWeight::SEMIBOLD).text_color(rgb(color)).child(status))
                        .child(
                            buttons()
                                .child(button("update-arm-back", t!("Back").into(), false).on_press(cx.listener(
                                    |this, _, _, cx| {
                                        this.live.update_dialog = Some(UpdateDialog::Choose);
                                        cx.notify();
                                    },
                                )))
                                .child(button("update-arm-regular", t!("Use x86_64 instead").into(), false).on_press(
                                    cx.listener(|this, _, _, cx| this.start_update_download("regular", cx)),
                                ))
                                .child(button("update-arm-continue", t!("Continue with Arm64").into(), true).on_press(
                                    cx.listener(|this, _, _, cx| {
                                        this.live.update_dialog = Some(UpdateDialog::Confirm("fex"));
                                        cx.notify();
                                    }),
                                )),
                        ),
                )
            }
            UpdateDialog::Confirm(variant) => (
                420.0,
                div()
                    .flex()
                    .flex_col()
                    .gap(px(14.0))
                    .child(title(if self.update_is_switch(variant) {
                        t!("Confirm Switch").into()
                    } else {
                        t!("Confirm Update").into()
                    }))
                    .child(body(if self.update_is_switch(variant) {
                        t!("Switch to {0}.", self.update_build_name(variant))
                    } else {
                        t!("Install {0}.", self.update_build_name(variant))
                    }))
                    .child(body(
                        t!("MetalSharp will now close and re-open on its own to update. Proceed?")
                            .into(),
                    ))
                    .child(
                        buttons()
                            .child(
                                button("update-confirm-cancel", t!("Cancel").into(), false)
                                    .on_press(cx.listener(move |this, _, _, cx| close(this, cx))),
                            )
                            .child(button("update-confirm-ok", t!("Ok").into(), true).on_press(
                                cx.listener(move |this, _, _, cx| {
                                    this.begin_update_download(variant, cx)
                                }),
                            )),
                    ),
            ),
        };
        div()
            .id("update-dialog-backdrop")
            .occlude()
            .absolute()
            .top_0()
            .left_0()
            .size_full()
            .flex()
            .items_center()
            .justify_center()
            .bg(rgba(crate::page_palette::tca(0x000000a0)))
            .on_click(cx.listener(move |this, _, _, cx| close(this, cx)))
            .child(
                div()
                    .id("update-dialog")
                    .pad_panel_closed_by(cx.listener(move |this, _, _, cx| close(this, cx)))
                    .on_click(|_, _, cx| cx.stop_propagation())
                    .w(px(width))
                    .p(px(22.0))
                    .rounded(px(12.0))
                    .border_1()
                    .border_color(rgba(crate::page_palette::tca(0xffffff1f)))
                    .bg(rgb(crate::page_palette::tc(0x14171a)))
                    .text_color(rgb(crate::page_palette::tc(0xe6e8e7)))
                    .child(content),
            )
    }
}

impl Render for MetalSharpApp {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        // Dark and Light are black and white UIs: the fixed colors painted this frame follow the theme
        crate::page_palette::set_tone(self.theme.tone());
        self.ensure_inputs(cx);
        // The window in the VR headset (vr_panel.rs): the same app, without what AppKit adds to the Mac's
        let headset = crate::vr_panel::begin_drawing(window);
        crate::motion::set_reduced(
            self.low_performance || (!headset && !window.is_window_active()),
        );
        crate::pad::begin(window);
        // Liquid Glass: the desktop shows through the window, blurred, under the translucent page.
        // Liquid Glass: AppKit's glass under GPUI's view (liquid_glass.rs, glass/MSGlass.swift), which GPUI leaves
        // clear wherever there is glass.
        let glass = self.glass();
        if !headset && self.window_glass != Some(glass) {
            window.set_background_appearance(if glass {
                gpui::WindowBackgroundAppearance::Transparent
            } else {
                gpui::WindowBackgroundAppearance::Opaque
            });
            if !glass {
                crate::liquid_glass::detach(window);
            }
            self.window_glass = Some(glass);
        }
        if self.live.intro_pending && !headset {
            self.show_startup_video(window, cx);
        }
        let toasts = crate::toast::hub(cx);
        let picker = crate::file_picker::picker(cx);
        let picker = picker.read(cx).is_open().then_some(picker);
        let library_visible = !(self.live.enabled && self.live.booting)
            && self.live.boot_error.is_none()
            && self.live.data_prompt.is_none()
            && self.live.data_move.is_none()
            && !self.live.migration
            && !self.show_setup;
        if !library_visible {
            self.deactivate_polling_pages(cx);
        }
        // The Play view has the keyboard unless the search field or a panel over it does, so arrows
        // move between cards without a click first, also after Collection or a closed panel.
        if library_visible
            && self.active_tab == LibraryTab::Play
            && !self.play_keys_blocked()
            && self.live.update_dialog.is_none()
            && self.live.fex_welcome_page.is_none()
        {
            let focus = self
                .play_focus
                .get_or_insert_with(|| cx.focus_handle())
                .clone();
            let searching = self
                .search_input
                .as_ref()
                .is_some_and(|input| input.read(cx).focus_handle(cx).is_focused(window));
            if !searching && !focus.is_focused(window) {
                window.focus(&focus);
            }
        }
        let body: gpui::AnyElement = if let Some(moving) = self.live.data_move.clone() {
            self.render_data_move(&moving).into_any_element()
        } else if let Some(prompt) = self.live.data_prompt.clone() {
            self.render_data_prompt(prompt, cx).into_any_element()
        } else if self.live.enabled && self.live.booting {
            self.render_status_screen(
                t!("Starting MetalSharp…").into(),
                t!("Starting the MetalSharp backend.").into(),
                false,
                cx,
            )
            .into_any_element()
        } else if let Some(error) = self.live.boot_error.clone() {
            self.render_status_screen(t!("MetalSharp backend unavailable").into(), error, true, cx)
                .into_any_element()
        } else if self.live.migration {
            self.render_migration(cx).into_any_element()
        } else if !self.show_setup {
            let library = self.render_library(window.viewport_size(), cx);
            if self.sidebar_slide.is_some() {
                window.request_animation_frame();
            }
            library.into_any_element()
        } else {
            let asset = |name: &str| asset_path(name);
            div()
                .size_full()
                .flex()
                .items_center()
                .justify_center()
                .bg(rgb(PAGE_BG))
                .font_family("Rethink Sans")
                .child(
                    div()
                        .size_full()
                        .flex()
                        .overflow_hidden()
                        .rounded(px(18.0))
                        .border_1()
                        .border_color(rgb(crate::page_palette::tc(0x292b2d)))
                        .bg(rgb(PANEL_BG))
                        .shadow_lg()
                        .child(render_visual(asset, self.copy.steps.clone(), self.step))
                        .child(self.render_setup_page(cx)),
                )
                .into_any_element()
        };
        let dark = self.theme != PreviewTheme::Light;
        div()
            .relative()
            .size_full()
            .children(glass.then(|| {
                crate::liquid_glass::begin(
                    dark,
                    self.theme.page_bg(),
                    self.theme.accent(),
                    // the default theme's selection is electric blue; the others glow their accent
                    if self.theme == PreviewTheme::Dark {
                        0x5cc8ff
                    } else {
                        self.theme.accent()
                    },
                    self.glass_clarity(),
                )
            }))
            .child(body)
            .children(
                glass.then(|| gpui::deferred(crate::liquid_glass::end()).with_priority(usize::MAX)),
            )
            .children(self.live.update_dialog.map(|dialog| {
                gpui::deferred(self.render_update_dialog(dialog, cx)).with_priority(300)
            }))
            .children(
                self.live
                    .fex_welcome_page
                    .filter(|_| library_visible)
                    .map(|page| {
                        gpui::deferred(self.render_fex_welcome(page, cx)).with_priority(290)
                    }),
            )
            .children(
                self.steamcmd_modal
                    .is_some()
                    .then(|| gpui::deferred(self.render_steamcmd_modal(cx)).with_priority(310)),
            )
            .children(picker.map(|picker| gpui::deferred(picker).with_priority(350)))
            .children(toasts.map(|hub| gpui::deferred(hub).with_priority(400)))
            .child(crate::pad::overlay(
                window,
                cx.listener(move |this, button, window, cx| {
                    if library_visible {
                        this.pad_button(button, window, cx);
                    }
                }),
            ))
    }
}

impl MetalSharpApp {
    /// Logs and Sharp poll the backend only while their tab is on screen.
    fn deactivate_polling_pages(&mut self, cx: &mut Context<Self>) {
        if let Some(sharp) = &self.sharp_preview {
            sharp.update(cx, |sharp, cx| sharp.set_active(false, cx));
        }
        if let Some(logs) = &self.logs_preview {
            logs.update(cx, |logs, cx| logs.set_active(false, cx));
        }
    }

    /// A game is running or starting, so a gamepad is the game's
    pub(crate) fn playing(&self) -> bool {
        !self.live.running.is_empty()
            || !self.live.deck_running.is_empty()
            || self.live.launching.is_some()
    }

    /// What the gamepad's buttons do that are not about the place the ring is on (pad.rs)
    fn pad_button(
        &mut self,
        button: &crate::pad::Button,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) {
        use crate::pad::Button;
        match button {
            Button::Back => {
                if self.sidebar_is_overlay && self.sidebar_open {
                    self.toggle_sidebar(cx);
                } else if matches!(
                    self.active_tab,
                    LibraryTab::Collection | LibraryTab::SharpLibrary
                ) {
                    self.set_page_collection(false, cx);
                }
            }
            Button::Previous | Button::Next => {
                let mut pages = LibraryPage::LAUNCHERS.to_vec();
                pages.push(LibraryPage::Logs);
                let at = pages
                    .iter()
                    .position(|page| *page == self.page)
                    .unwrap_or(0);
                let next = match button {
                    Button::Next => at + 1,
                    _ => at.wrapping_sub(1),
                };
                if let Some(page) = pages.get(next) {
                    self.set_page(*page, cx);
                }
            }
            Button::Menu => self.open_settings_preview(window, cx),
            Button::View => self.toggle_sidebar(cx),
            Button::Switch => {
                if self.page != LibraryPage::Logs {
                    self.set_page_collection(self.active_tab == LibraryTab::Play, cx);
                }
            }
            Button::Options => {
                if self.active_tab == LibraryTab::Play {
                    self.open_game_settings(cx);
                }
            }
            Button::Go(_) | Button::Press => {}
        }
        cx.notify();
    }

    fn retry_boot(&mut self, cx: &mut Context<Self>) {
        self.boot_backend(false, cx);
    }
}

fn render_visual(
    asset: impl Fn(&str) -> PathBuf,
    steps: Vec<String>,
    current_step: usize,
) -> gpui::Div {
    let cover = |name: &str| {
        img(asset(name))
            .w(px(96.0))
            .h(px(138.0))
            .object_fit(ObjectFit::Cover)
            .rounded(px(6.0))
    };

    div()
        .relative()
        .w(relative(0.52))
        .flex_none()
        .min_w_0()
        .h_full()
        .flex()
        .flex_col()
        .overflow_hidden()
        .bg(rgb(crate::page_palette::tc(0x0b0e12)))
        .child(
            img(asset("setup-backdrop.png"))
                .absolute()
                .top(px(0.0))
                .right(px(0.0))
                .bottom(px(0.0))
                .left(px(0.0))
                .object_fit(ObjectFit::Cover),
        )
        .child(
            div()
                .absolute()
                .top(px(54.0))
                .left(px(0.0))
                .right(px(0.0))
                .h(px(330.0))
                .flex()
                .items_center()
                .justify_center()
                .child(
                    img(asset("setup-hero-logo.png"))
                        .w(px(330.0))
                        .h(px(330.0))
                        .object_fit(ObjectFit::Contain),
                ),
        )
        // These covers are decorative setup artwork, not installed-library data.
        .child(
            div()
                .relative()
                .mt_auto()
                .flex()
                .items_end()
                .justify_center()
                .gap(px(14.0))
                .px(px(30.0))
                .pb(px(26.0))
                .child(cover("cyberpunk.jpg").mt(px(11.0)))
                .child(
                    cover("elden-ring.jpg")
                        .mb(px(14.0))
                        .w(px(108.0))
                        .h(px(154.0)),
                )
                .child(cover("hades.jpg").mb(px(5.0)))
                .child(cover("stray.jpg").mt(px(8.0))),
        )
        .child(render_steps(steps, current_step))
}

fn render_steps(labels: Vec<String>, current_step: usize) -> gpui::Div {
    let mut row = div()
        .relative()
        .flex()
        .items_start()
        .px(px(40.0))
        .pb(px(26.0));

    for (index, label) in labels.iter().enumerate() {
        let current = index == current_step;
        let done = index < current_step;
        let step = div()
            .flex()
            .flex_col()
            .items_center()
            .gap(px(8.0))
            .child(
                div()
                    .size(px(13.0))
                    .rounded_full()
                    .border_1()
                    .border_color(rgb(if current || done { 0xefe6d3 } else { 0x6a6a68 }))
                    .bg(rgb(if current || done { 0xefe6d3 } else { 0x15181b })),
            )
            .child(
                div()
                    .text_size(px(11.0))
                    .font_weight(if current {
                        FontWeight::SEMIBOLD
                    } else {
                        FontWeight::NORMAL
                    })
                    .text_color(rgb(if current { 0xffffff } else { 0x8c8e8d }))
                    .child(label.clone()),
            );
        row = row.child(step);
        if index < labels.len() - 1 {
            row = row.child(div().flex_1().h(px(1.0)).mt(px(6.0)).mx(px(12.0)).bg(rgb(
                if index < current_step {
                    0x8e8065
                } else {
                    0x454747
                },
            )));
        }
    }
    row
}

impl MetalSharpApp {
    /// Liquid Glass is on: chosen in Settings, on macOS 26 or later, and not in Low Performance Mode.
    fn glass(&self) -> bool {
        self.liquid_glass
            && !self.low_performance
            && game_settings_impl::macos_major() >= 26
            && !crate::vr_panel::drawing()
    }

    /// Liquid Glass's transparency as 0.0 (tinted) to 1.0 (clear).
    fn glass_clarity(&self) -> f32 {
        f32::from(self.glass_transparency.min(100)) / 100.0
    }

    /// `alpha` (0–255) of a wash GPUI paints over Liquid Glass, thinned as the glass is made clearer: at 100 % it
    /// keeps 40 %, so text over it still reads.
    fn glass_wash(&self, alpha: u32) -> u32 {
        (alpha as f32 * (1.0 - 0.6 * self.glass_clarity())).round() as u32
    }

    /// The theme's palette, with Liquid Glass when it is on.
    fn palette(&self) -> crate::page_palette::PagePalette {
        crate::page_palette::PagePalette {
            glass: self.glass(),
            ..self.theme.page_palette()
        }
    }

    /// A dropdown's fill: the theme's menu color, or under Liquid Glass a veil of it over the menu's own glass.
    fn menu_fill(&self) -> gpui::Rgba {
        if self.glass() {
            rgba((self.theme.menu_bg() << 8) | self.glass_wash(0x8c).max(0x60))
        } else {
            rgba((self.theme.menu_bg() << 8) | 0xff)
        }
    }

    /// The graphics selector's fill: a dark overlay of the theme's menu color, nearly opaque and not thinned by
    /// Glass Transparency, so the art and cards behind it don't show through its list.
    fn overlay_menu_fill(&self) -> gpui::Rgba {
        if self.glass() {
            rgba((self.theme.menu_bg() << 8) | 0xeb)
        } else {
            rgba((self.theme.menu_bg() << 8) | 0xff)
        }
    }

    /// A dropdown row's fill: the chosen (or hovered) row is lit; the others show the menu itself, which under
    /// Liquid Glass is glass.
    fn menu_item_fill(&self, lit: bool) -> gpui::Rgba {
        match (self.glass(), lit) {
            (true, true) => rgba(crate::page_palette::tca(0xffffff29)),
            (true, false) => rgba(crate::page_palette::tca(0x00000000)),
            (false, true) => rgba((self.theme.menu_hover() << 8) | 0xff),
            (false, false) => rgba((self.theme.menu_bg() << 8) | 0xff),
        }
    }

    /// Under Liquid Glass, the deep glass under a dropdown (a child of the menu, which is positioned).
    fn menu_glass(&self, id: &'static str) -> Option<impl IntoElement + use<>> {
        self.glass()
            .then(|| crate::liquid_glass::mark(id, crate::liquid_glass::Glass::Sheet, 10.0))
    }

    /// The fill and rim of the controls that sit on the hero art (the header's, the hero's): dark and smoky, or
    /// frosted glass.
    fn chrome(&self) -> (gpui::Rgba, gpui::Rgba) {
        if self.glass() {
            // the glass itself is AppKit's, under GPUI: here a wash of the theme's accent over it, and its rim
            (
                rgba((self.theme.accent() << 8) | self.glass_wash(0x30)),
                rgba(crate::page_palette::tca(0xffffff4d)),
            )
        } else {
            (
                rgba(crate::page_palette::tca(0x0c0f10b8)),
                rgba(crate::page_palette::tca(0xe7eaec4d)),
            )
        }
    }

    fn render_library(
        &mut self,
        viewport: gpui::Size<gpui::Pixels>,
        cx: &mut Context<Self>,
    ) -> gpui::Div {
        let layout = LibraryLayout::for_viewport(viewport.width.into(), viewport.height.into());
        if let Some(settings) = &self.settings_preview {
            let palette = self.palette();
            let language = self.selected_language;
            let app_state = self.settings_app_state();
            settings.update(cx, |settings, cx| {
                let changed = settings.palette != palette || settings.language != language;
                settings.palette = palette;
                settings.language = language;
                if settings.sync_app_state(app_state) || changed {
                    cx.notify();
                }
            });
        }
        if self.sharp_preview.is_none() {
            let sharp = cx.new(|cx| {
                let mut sharp = crate::sharp_preview::SharpPreview::new();
                sharp.asset_root = asset_path("");
                sharp.back_to_play = true;
                sharp.attach_live(cx);
                sharp
            });
            cx.observe(&sharp, |this, sharp, cx| this.sync_deck_games(sharp, cx))
                .detach();
            cx.subscribe(&sharp, |this, _, event, cx| match event {
                crate::sharp_preview::SharpPreviewEvent::BackToPlay => {
                    this.set_page_collection(false, cx)
                }
                crate::sharp_preview::SharpPreviewEvent::OpenGameSettings { source, id } => {
                    this.open_deck_game_settings(source, id, cx)
                }
            })
            .detach();
            self.sharp_preview = Some(sharp);
            self.sync_sharp_hidden(cx);
            self.sync_sharp_source(cx);
        }
        if let Some(sharp) = &self.sharp_preview {
            let palette = self.palette();
            // The GOG, Game Jolt and Windows Programs decks also need its data.
            let active =
                self.active_tab == LibraryTab::SharpLibrary || self.page.sharp_source().is_some();
            // App-level overlays cover the page; the native GameJolt view must hide.
            // The game settings popup too: it opens over the Collection view from a card's gear (#833).
            let obscured = self.active_tab != LibraryTab::SharpLibrary
                || self.game_settings_open
                || self.settings_open
                || self.streaming_open
                || self.live.update_dialog.is_some()
                || self.live.fex_welcome_page.is_some();
            sharp.update(cx, |sharp, cx| {
                sharp.set_obscured(obscured, cx);
                if sharp.palette != palette {
                    sharp.palette = palette;
                    cx.notify();
                }
                sharp.set_active(active, cx);
            });
        }
        if self.logs_preview.is_none() {
            self.logs_preview = Some(cx.new(|cx| {
                let mut logs = crate::logs_preview::LogsPreview::new();
                logs.attach_live(cx);
                logs
            }));
        }
        if let Some(logs) = &self.logs_preview {
            let palette = self.palette();
            let active = self.active_tab == LibraryTab::Logs;
            logs.update(cx, |logs, cx| {
                if logs.palette != palette {
                    logs.palette = palette;
                    cx.notify();
                }
                logs.set_active(active, cx);
            });
        }
        let show_search = self.page != LibraryPage::Logs
            && matches!(self.active_tab, LibraryTab::Play | LibraryTab::Collection);
        // The sidebar has its own stable width; the header's launcher button is laid out independently.
        let sidebar_full = layout.scaled(264.0);
        let sidebar_width = sidebar_full * self.sidebar_slide_fraction();
        // In a narrow window the sidebar slides over the page instead of
        // squeezing the hero and the dock's cards.
        let sidebar_overlay = self.sidebar_overlays(viewport);
        self.sidebar_is_overlay = sidebar_overlay;
        let content_viewport = if sidebar_overlay {
            viewport
        } else {
            gpui::size(viewport.width - px(sidebar_width), viewport.height)
        };
        // Pages run up under the transparent header.
        let top_inset = layout.header_height;
        self.page_top_inset = top_inset;
        if self.search_input.is_none() {
            let input = cx.new(crate::search_input::SearchInput::new);
            cx.observe(&input, |this, input, cx| {
                let query = input.read(cx).content.to_string();
                if this.search_query != query {
                    this.search_query = query;
                    this.dock_start = 0;
                    let matches = this.matching_games();
                    if !matches.contains(&this.selected_game) {
                        if let Some(first) = matches.first() {
                            this.selected_game = *first;
                        }
                    }
                    this.select_game(this.selected_game, cx);
                    cx.notify();
                }
            })
            .detach();
            self.search_input = Some(input);
        }
        let search_input = self.search_input.clone().unwrap();
        let theme = self.theme;
        search_input.update(cx, |input, _| {
            input.placeholder = library_search_placeholder(f32::from(viewport.width)).into();
            input.text_color = theme.control_text();
            input.font_size = layout.scaled(14.0);
            input.placeholder_color = if self.glass() {
                0xeef1f5
            } else if theme == PreviewTheme::Light {
                0x000000
            } else {
                0xaaaaaa
            };
            if self.glass() {
                input.text_color = 0xffffff;
            }
        });
        let control_text = theme.control_text();
        let control_border = rgba(theme.page_palette().control_border);
        let mut theme_menu = None;
        let mut steam_menu = None;
        if self.theme_menu_open {
            let mut menu = div()
                .id("theme_menu")
                .pad_panel_closed_by(cx.listener(|this, _, _, cx| {
                    this.theme_menu_open = false;
                    cx.notify();
                }))
                .absolute()
                .top(px(layout.control_height + layout.scaled(6.0)))
                .right(px(0.0))
                .w(px(layout.scaled(160.0)))
                .flex()
                .flex_col()
                .gap(px(2.0))
                .rounded(px(layout.scaled(8.0)))
                .border_1()
                .border_color(control_border)
                .bg(self.menu_fill())
                .children(self.menu_glass("theme-menu"))
                .shadow_lg()
                .p(px(6.0));
            for (index, option) in PreviewTheme::ALL.iter().copied().enumerate() {
                let selected = option == theme;
                menu = menu.child(
                    div()
                        .id(("library-theme-option", index))
                        .h(px(layout.scaled(29.0)))
                        .flex()
                        .items_center()
                        .gap(px(layout.scaled(8.0)))
                        .px(px(layout.scaled(8.0)))
                        .rounded(px(5.0))
                        .bg(self.menu_item_fill(selected))
                        .text_size(px(layout.scaled(11.0)))
                        .text_color(rgb(control_text))
                        .cursor_pointer()
                        .hover({
                            let fill = self.menu_item_fill(true);
                            move |style| style.bg(fill)
                        })
                        .on_press(cx.listener(move |this, _, _, cx| {
                            this.theme = option;
                            this.theme_menu_open = false;
                            this.save_ui_state(cx);
                            cx.notify();
                        }))
                        .child(
                            div()
                                .size(px(layout.scaled(17.0)))
                                .child(option.render_icon(control_text, layout.scaled(18.0))),
                        )
                        .child(option.label()),
                );
            }
            // The app's language, under the themes: its row opens the list the setup page and Settings have.
            let language_open = self.language_menu_open;
            let selected_language = self.selected_language;
            menu = menu
                .child(div().flex_none().h(px(1.0)).my(px(2.0)).bg(control_border))
                .child(
                    div()
                        .id("library-language-toggle")
                        .flex_none()
                        .h(px(layout.scaled(29.0)))
                        .flex()
                        .items_center()
                        .gap(px(layout.scaled(8.0)))
                        .px(px(layout.scaled(8.0)))
                        .rounded(px(5.0))
                        .bg(self.menu_item_fill(language_open))
                        .text_size(px(layout.scaled(11.0)))
                        .text_color(rgb(control_text))
                        .cursor_pointer()
                        .hover({
                            let fill = self.menu_item_fill(true);
                            move |style| style.bg(fill)
                        })
                        .on_press(cx.listener(|this, _, _, cx| {
                            this.language_menu_open = !this.language_menu_open;
                            cx.notify();
                        }))
                        .child(
                            div()
                                .w(px(layout.scaled(17.0)))
                                .flex_none()
                                .text_center()
                                .child("◎"),
                        )
                        .child(div().flex_1().min_w_0().truncate().child(t!("Language")))
                        .child(if language_open { "⌃" } else { "⌄" }),
                );
            if language_open {
                let mut languages = div()
                    .id("library-language-list")
                    .max_h(px(layout.scaled(236.0)))
                    .scrolls()
                    .flex()
                    .flex_col()
                    .gap(px(2.0));
                for (index, (code, native_name)) in LANGUAGES.iter().copied().enumerate() {
                    languages = languages.child(
                        div()
                            .id(("library-language-option", index))
                            .flex_none()
                            .h(px(layout.scaled(29.0)))
                            .flex()
                            .items_center()
                            .px(px(layout.scaled(8.0)))
                            .rounded(px(5.0))
                            .bg(self.menu_item_fill(code == selected_language))
                            .text_size(px(layout.scaled(11.0)))
                            .text_color(rgb(control_text))
                            .cursor_pointer()
                            .hover({
                                let fill = self.menu_item_fill(true);
                                move |style| style.bg(fill)
                            })
                            .on_press(cx.listener(move |this, _, _, cx| {
                                this.change_language(code, cx);
                                this.close_library_menus();
                                cx.notify();
                            }))
                            .child(native_name),
                    );
                }
                menu = menu.child(languages);
            }
            theme_menu = Some(gpui::deferred(menu).with_priority(10));
        }

        if self.steam_options_open && self.page_has_options() {
            let steam = self.page == LibraryPage::Steam;
            let (label, disabled) = if !steam {
                (t!("Uninstall {0}…", self.page_launcher_name()), false)
            } else if self.live.steam_fix_busy {
                (t!("Fixing Steam…").to_owned(), true)
            } else {
                (t!("Fix Steam").to_owned(), false)
            };
            let menu = div()
                .id("steam_menu")
                .pad_panel_closed_by(cx.listener(|this, _, _, cx| {
                    this.steam_options_open = false;
                    cx.notify();
                }))
                .absolute()
                .top(px(layout.control_height + layout.scaled(6.0)))
                .left(px(0.0))
                .min_w(px(layout.scaled(178.0)))
                .flex()
                .flex_col()
                .gap(px(2.0))
                .rounded(px(layout.scaled(8.0)))
                .border_1()
                .border_color(control_border)
                // nearly opaque, as the graphics selector's list: over light glass a veil of the menu color washed
                // its one item out
                .bg(self.overlay_menu_fill())
                .children(self.menu_glass("steam-menu"))
                .shadow_lg()
                .p(px(5.0))
                .child(
                    div()
                        .id("steam-menu-option")
                        .h(px(30.0))
                        .flex()
                        .items_center()
                        .gap(px(layout.scaled(8.0)))
                        .px(px(layout.scaled(10.0)))
                        .rounded(px(5.0))
                        .text_size(px(layout.scaled(12.5)))
                        .text_color(rgb(if self.glass() {
                            crate::page_palette::tc(0xf0f0ee)
                        } else {
                            control_text
                        }))
                        .opacity(if disabled { 0.5 } else { 1.0 })
                        .cursor_pointer()
                        .hover({
                            let fill = self.menu_item_fill(true);
                            move |style| style.bg(fill)
                        })
                        .on_press(cx.listener(move |this, _, _, cx| {
                            this.steam_options_open = false;
                            if steam {
                                this.run_steam_fix(cx);
                            } else {
                                let page = this.page;
                                this.ask_uninstall(page, cx);
                            }
                            cx.notify();
                        }))
                        .child(label),
                );
            steam_menu = Some(gpui::deferred(menu).with_priority(10));
        }

        // The header has no fill or divider: the sidebar toggle, search and the theme
        // and settings icons sit directly on the page's hero art.
        let glass = self.glass();
        let (chrome_fill, chrome_rim) = self.chrome();
        let plain_icon = |id: &'static str| {
            div()
                .id(id)
                .size(px(layout.control_height))
                .flex()
                .items_center()
                .justify_center()
                .rounded(px(if glass {
                    layout.control_height / 2.0
                } else {
                    layout.scaled(8.0)
                }))
                .when(glass, |icon| {
                    icon.relative().border_1().border_color(chrome_rim).child(
                        crate::liquid_glass::mark(
                            id,
                            crate::liquid_glass::Glass::Control,
                            layout.control_height / 2.0,
                        ),
                    )
                })
                .text_color(rgb(crate::page_palette::tc(0xffffff)))
                .cursor_pointer()
                .hover(|style| style.bg(rgba(crate::page_palette::tca(0xffffff1f))))
        };
        let header = div()
            .id("library-header")
            .pad_strip()
            .absolute()
            .top(px(0.0))
            .left(px(0.0))
            .right(px(0.0))
            .h(px(layout.header_height))
            .flex()
            .items_center()
            .gap(px(layout.scaled(10.0)))
            .px(px(layout.page_padding))
            .child(
                // The sidebar toggle and the page's launcher button. While the sidebar is open they fit over it,
                // ending where its items end, whatever the page's button says, so the sidebar's edge never runs
                // through the button and the search starts past the edge on every page.
                div()
                    .flex()
                    .flex_none()
                    .min_w_0()
                    .items_center()
                    .gap(px(layout.scaled(10.0)))
                    .when(sidebar_width > 0.5, |lead| {
                        let fit =
                            (sidebar_full - layout.page_padding - layout.scaled(10.0)).max(0.0);
                        // the slide shrinks the floor, not the cap: the cluster never squeezes as it closes
                        lead.min_w(px((sidebar_width
                            - layout.page_padding
                            - layout.scaled(10.0))
                        .clamp(0.0, fit)))
                            .max_w(px(fit))
                    })
                    .text_size(px(layout.scaled(15.0)))
                    .font_weight(FontWeight::SEMIBOLD)
                    .text_color(rgb(crate::page_palette::tc(0xe9edf7)))
                    // the sidebar toggle sits in the corner on its own: no logo or name before it
                    .child(
                        plain_icon("library-sidebar-toggle")
                            .flex_none()
                            .on_press(cx.listener(|this, _, _, cx| {
                                this.close_library_menus();
                                this.toggle_sidebar(cx);
                            }))
                            .child(control_icon(
                                "icon-sidebar.svg",
                                layout.scaled(19.0),
                                0xffffff,
                            )),
                    )
                    .children(self.render_launcher_group(
                        layout,
                        steam_menu,
                        // The button's label follows the window, not the sidebar width (which slides and used to
                        // feed back into this measurement).
                        f32::from(viewport.width) >= 980.0,
                        sidebar_width > 0.5,
                        cx,
                    )),
            )
            .child(if show_search {
                div()
                    .flex_1()
                    .min_w_0()
                    .px(px(layout.scaled(10.0)))
                    .flex()
                    .justify_center()
                    .child(
                        div()
                            .id("library-search")
                            .flex_1()
                            .min_w_0()
                            .max_w(px(layout.scaled(720.0)))
                            .overflow_hidden()
                            .h(px(layout.control_height))
                            .flex()
                            .items_center()
                            .gap(px(layout.scaled(11.0)))
                            .px(px(layout.scaled(12.0)))
                            .rounded(px(if glass {
                                layout.control_height / 2.0
                            } else {
                                layout.scaled(8.0)
                            }))
                            .border_1()
                            .border_color(chrome_rim)
                            .bg(chrome_fill)
                            .when(glass, |search| {
                                search.relative().child(crate::liquid_glass::mark(
                                    "library-search",
                                    crate::liquid_glass::Glass::Control,
                                    layout.control_height / 2.0,
                                ))
                            })
                            .text_size(px(layout.scaled(14.0)))
                            .text_color(rgb(crate::page_palette::tc(0xaaaaaa)))
                            .cursor(gpui::CursorStyle::IBeam)
                            .on_press(cx.listener(|this, _, window, cx| {
                                if let Some(input) = &this.search_input {
                                    window.focus(&input.read(cx).focus_handle(cx));
                                }
                                this.close_library_menus();
                                cx.notify();
                            }))
                            .child(control_icon(
                                "icon-search.svg",
                                layout.scaled(20.0),
                                if glass { 0xffffff } else { 0xaab4c4 },
                            ))
                            .child(div().flex_1().min_w_0().child(search_input)),
                    )
            } else {
                div().flex_1()
            })
            .child(self.render_runtime_toggle(layout, cx))
            .child(
                div()
                    .relative()
                    .flex_none()
                    .child(
                        plain_icon("library-theme-toggle")
                            .on_press(cx.listener(|this, _, _, cx| {
                                let open = !this.theme_menu_open;
                                this.close_library_menus();
                                this.theme_menu_open = open;
                                cx.notify();
                            }))
                            .child(theme.render_icon(0xffffff, layout.scaled(20.0))),
                    )
                    .children(theme_menu),
            )
            .child(
                plain_icon("library-settings-toggle")
                    .on_press(cx.listener(|this, _, window, cx| {
                        this.open_settings_preview(window, cx);
                    }))
                    .child(control_icon(
                        "launch-settings.svg",
                        layout.scaled(20.0),
                        0xffffff,
                    )),
            );

        let sidebar = (sidebar_width > 0.5).then(|| {
            let sidebar = self.render_sidebar(layout, sidebar_width, sidebar_full, cx);
            if sidebar_overlay {
                sidebar
                    .absolute()
                    .top(px(0.0))
                    .left(px(0.0))
                    .bottom(px(0.0))
                    .shadow_lg()
            } else {
                sidebar
            }
        });
        let (docked_sidebar, overlay_sidebar) = if sidebar_overlay {
            (None, sidebar)
        } else {
            (sidebar, None)
        };

        let body = match self.active_tab {
            LibraryTab::Play => self.render_library_play(content_viewport, cx),
            LibraryTab::Collection => self.render_library_collection(content_viewport, cx),
            LibraryTab::Logs => div()
                .id("logs-page-body")
                .relative()
                .flex_1()
                .min_h_0()
                .w_full()
                .overflow_hidden()
                .pt(px(top_inset))
                .child(self.logs_preview.clone().unwrap()),
            LibraryTab::SharpLibrary => div()
                .id("sharp-page-body")
                .relative()
                .flex_1()
                .min_h_0()
                .w_full()
                .overflow_hidden()
                .pt(px(top_inset))
                .child(self.sharp_preview.clone().unwrap()),
        };

        let footer = self.render_footer(layout, cx);
        let covered = self.glass() && (self.game_settings_open || self.settings_open);
        let update_banner = self.render_update_banner(cx);

        div()
            .relative()
            .size_full()
            .flex()
            .flex_col()
            .overflow_hidden()
            .font_family("Rethink Sans")
            .bg(if self.glass() {
                rgba(crate::page_palette::tca(0x00000000))
            } else {
                rgba((self.theme.page_bg() << 8) | 0xff)
            })
            // a panel under glass shows over the art alone: the library goes, and its surfaces' glass with it
            .children(covered.then(|| crate::liquid_glass::cover(true)))
            .children(update_banner)
            .child(
                div()
                    .relative()
                    .flex_1()
                    .min_h_0()
                    .w_full()
                    .flex()
                    .when(covered, |library| library.opacity(0.0))
                    .children(docked_sidebar)
                    .child(
                        div()
                            .relative()
                            .flex_1()
                            .min_w_0()
                            .h_full()
                            .flex()
                            .flex_col()
                            .child(body),
                    )
                    .children(overlay_sidebar)
                    .child(header),
            )
            .child(footer.when(covered, |footer| footer.opacity(0.0)))
            .children(covered.then(|| crate::liquid_glass::cover(false)))
            .children(
                self.settings_open.then(|| {
                    gpui::deferred(self.settings_preview.clone().unwrap()).with_priority(200)
                }),
            )
            .children(self.streaming_open.then(|| {
                gpui::deferred(self.render_streaming_overlay(viewport, cx)).with_priority(100)
            }))
            .children(
                self.render_game_settings_overlay(viewport, cx)
                    .map(|overlay| gpui::deferred(overlay).with_priority(140)),
            )
            .children(
                self.render_vr_setup_overlay(viewport, cx)
                    .map(|overlay| gpui::deferred(overlay).with_priority(145)),
            )
            .children(
                self.render_game_uninstall_prompt(viewport, cx)
                    .map(|prompt| gpui::deferred(prompt).with_priority(150)),
            )
            .children(
                self.render_runtime_prompt(viewport, cx)
                    .map(|prompt| gpui::deferred(prompt).with_priority(160)),
            )
            .children(
                self.render_drive_prompt(viewport, cx)
                    .map(|prompt| gpui::deferred(prompt).with_priority(150)),
            )
            .children(
                self.render_uninstall_prompt(viewport, cx)
                    .map(|prompt| gpui::deferred(prompt).with_priority(150)),
            )
    }

    /// The page's launcher button: (action, label, icon, busy). The label is English, shown with `i18n::text`.
    fn page_launcher(
        &self,
        cx: &App,
    ) -> Option<(LauncherAction, &'static str, &'static str, bool)> {
        match self.page {
            LibraryPage::Steam => {
                let running = if self.live.enabled {
                    self.live.wine_steam_running
                } else {
                    self.steam_running
                };
                let label = match self.live.steam_pending {
                    Some(SteamPending::Starting) => tn!("Starting Steam…"),
                    Some(SteamPending::Stopping) => tn!("Stopping Steam…"),
                    None if running => tn!("Stop Steam"),
                    None => tn!("Start Steam"),
                };
                Some((
                    LauncherAction::Steam,
                    label,
                    "icon-steam.svg",
                    self.live.steam_pending.is_some(),
                ))
            }
            LibraryPage::Ubisoft => {
                let (label, busy) = if self.live.ubisoft_installing {
                    (tn!("Installing Ubisoft Connect…"), true)
                } else if self.live.ubisoft_running {
                    (tn!("Stop Ubisoft Connect"), false)
                } else if self.live.ubisoft_installed {
                    (tn!("Launch Ubisoft Connect"), false)
                } else {
                    (tn!("Install Ubisoft Connect"), false)
                };
                Some((LauncherAction::Ubisoft, label, "icon-ubisoft.svg", busy))
            }
            LibraryPage::Rockstar => Some(self.store_launcher(LauncherAction::Rockstar)),
            LibraryPage::BattleNet => Some(self.store_launcher(LauncherAction::BattleNet)),
            LibraryPage::EpicLauncher => Some(self.store_launcher(LauncherAction::EpicLauncher)),
            LibraryPage::WindowsPrograms => Some((
                LauncherAction::InstallProgram,
                tn!("Install Program"),
                "icon-download.svg",
                false,
            )),
            // Browse Game Jolt opens the browser over the page; the same button brings the library back.
            LibraryPage::GameJolt => Some((
                LauncherAction::BrowseGameJolt,
                if self.active_tab == LibraryTab::SharpLibrary {
                    tn!("Back to Library")
                } else {
                    tn!("Browse Game Jolt")
                },
                "source-gamejolt.svg",
                false,
            )),
            LibraryPage::Gog => {
                let source = self.page.sharp_source()?;
                let sharp = self.sharp_preview.as_ref()?;
                let (label, busy) = match sharp.read(cx).deck_gate(source) {
                    Some(gate) if gate.step != GateStep::Sync => (gate.button, gate.busy),
                    gate => (tn!("GOG Connected"), gate.is_some_and(|gate| gate.busy)),
                };
                Some((
                    LauncherAction::SharpStore(source),
                    label,
                    self.page.icon(),
                    busy,
                ))
            }
            _ => None,
        }
    }

    fn store_launcher(
        &self,
        launcher: LauncherAction,
    ) -> (LauncherAction, &'static str, &'static str, bool) {
        let (status, icon, labels) = match launcher {
            LauncherAction::Rockstar => (
                self.live.rockstar,
                "icon-rockstar.svg",
                [
                    tn!("Installing Rockstar Launcher…"),
                    tn!("Stop Rockstar Launcher"),
                    tn!("Launch Rockstar Launcher"),
                    tn!("Install Rockstar Launcher"),
                ],
            ),
            LauncherAction::EpicLauncher => (
                self.live.epiclauncher,
                "source-epic.svg",
                [
                    tn!("Installing Epic Games…"),
                    tn!("Stop Epic Games"),
                    tn!("Run Epic Games"),
                    tn!("Install Epic Games"),
                ],
            ),
            _ => (
                self.live.battlenet,
                "icon-battlenet.svg",
                [
                    tn!("Installing Battle.net…"),
                    tn!("Stop Battle.net"),
                    tn!("Launch Battle.net"),
                    tn!("Install Battle.net"),
                ],
            ),
        };
        let label = if status.installing {
            labels[0]
        } else if status.running {
            labels[1]
        } else if status.installed {
            labels[2]
        } else {
            labels[3]
        };
        (launcher, label, icon, status.installing)
    }

    /// Launcher pages with a ⚙ beside their button: Fix Steam, or uninstall.
    fn page_has_options(&self) -> bool {
        !matches!(
            self.page,
            LibraryPage::WindowsPrograms | LibraryPage::GameJolt | LibraryPage::Logs
        )
    }

    fn page_launcher_name(&self) -> &'static str {
        match self.page {
            LibraryPage::Ubisoft => "Ubisoft Connect",
            LibraryPage::BattleNet => "Battle.net",
            LibraryPage::Rockstar => "Rockstar Games Launcher",
            LibraryPage::Gog => "GOG",
            LibraryPage::EpicLauncher => "Epic Games",
            _ => self.page.label(),
        }
    }

    fn run_launcher_action(&mut self, action: LauncherAction, cx: &mut Context<Self>) {
        // Installing a launcher first asks which drive its games go on.
        let installing_launcher = match action {
            LauncherAction::Ubisoft => {
                !self.live.ubisoft_installed
                    && !self.live.ubisoft_installing
                    && !self.live.ubisoft_running
            }
            LauncherAction::Rockstar | LauncherAction::BattleNet | LauncherAction::EpicLauncher => {
                let status = *self.live.launcher_status_mut(action);
                !status.installed && !status.installing && !status.running
            }
            _ => false,
        };
        if installing_launcher && self.live.enabled {
            self.ask_drive(self.page, drive_impl::DriveNext::Launcher(action), cx);
            return;
        }
        self.run_launcher_action_now(action, cx);
    }

    fn run_launcher_action_now(&mut self, action: LauncherAction, cx: &mut Context<Self>) {
        self.close_library_menus();
        match action {
            LauncherAction::Steam => self.toggle_steam(false, cx),
            LauncherAction::Ubisoft => self.toggle_ubisoft(cx),
            LauncherAction::Rockstar | LauncherAction::BattleNet | LauncherAction::EpicLauncher => {
                self.toggle_store_launcher(action, cx)
            }
            LauncherAction::InstallProgram => {
                if let Some(sharp) = &self.sharp_preview {
                    sharp.update(cx, |sharp, cx| sharp.deck_install_program(cx));
                }
            }
            LauncherAction::BrowseGameJolt => {
                let browsing = self.active_tab == LibraryTab::SharpLibrary;
                self.set_page_collection(!browsing, cx)
            }
            LauncherAction::SharpStore(source) => {
                let step = self
                    .sharp_preview
                    .as_ref()
                    .and_then(|sharp| sharp.read(cx).deck_gate(source))
                    .map_or(GateStep::Sync, |gate| gate.step);
                if step == GateStep::Prefix
                    && !self.live.library_locations.contains(self.page.storage_id())
                {
                    let page = self.page;
                    self.ask_drive(page, drive_impl::DriveNext::Gate(source, step), cx);
                } else if let Some(sharp) = &self.sharp_preview {
                    sharp.update(cx, |sharp, cx| sharp.run_gate(source, step, cx));
                }
            }
        }
        cx.notify();
    }

    fn set_page(&mut self, page: LibraryPage, cx: &mut Context<Self>) {
        self.close_library_menus();
        // Over the page, the sidebar gets out of the way once a page is picked.
        if self.sidebar_is_overlay && self.sidebar_open {
            self.toggle_sidebar(cx);
        }
        if self.page != page {
            self.page = page;
            self.selected_game = 0;
            self.dock_start = 0;
            self.rebuild_display_games(cx);
        }
        self.active_tab = if page == LibraryPage::Logs {
            LibraryTab::Logs
        } else {
            self.home_tab()
        };
        self.sync_sharp_source(cx);
        if self.live.enabled && page == LibraryPage::Gog {
            self.refresh_library_locations(cx);
        }
        self.save_ui_state(cx);
        cx.notify();
    }

    /// Library/Collection toggle of the Steam, GOG, Game Jolt and Windows Programs pages.
    fn set_page_collection(&mut self, collection: bool, cx: &mut Context<Self>) {
        self.close_library_menus();
        self.active_tab = match (collection, self.page.sharp_source()) {
            (false, _) => LibraryTab::Play,
            (true, Some(_)) => LibraryTab::SharpLibrary,
            (true, None) => LibraryTab::Collection,
        };
        self.sync_sharp_source(cx);
        cx.notify();
    }

    /// Point the Sharp Library view at the current page's source.
    fn sync_sharp_source(&mut self, cx: &mut Context<Self>) {
        let (Some(source), Some(sharp)) = (self.page.sharp_source(), &self.sharp_preview) else {
            return;
        };
        sharp.update(cx, |sharp, cx| sharp.show_source(source, cx));
    }

    const SIDEBAR_SLIDE: std::time::Duration = std::time::Duration::from_millis(260);

    /// How far the sidebar is out, 0–1, eased; 1 when open and still.
    fn sidebar_slide_fraction(&mut self) -> f32 {
        let Some((started, opening)) = self.sidebar_slide else {
            return if self.sidebar_open { 1.0 } else { 0.0 };
        };
        let t = if self.low_performance {
            1.0
        } else {
            (started.elapsed().as_secs_f32() / Self::SIDEBAR_SLIDE.as_secs_f32()).min(1.0)
        };
        if t >= 1.0 {
            self.sidebar_slide = None;
        }
        // Ease-out quint, as the rest of MetalSharp's motion: quick start, long soft landing.
        let eased = 1.0 - (1.0 - t).powi(5);
        if opening { eased } else { 1.0 - eased }
    }

    /// Whether the sidebar covers the page rather than narrowing it: never. It is always beside the page, with
    /// Liquid Glass (whose glass over the page would show the page through it) and without, so both behave alike.
    fn sidebar_overlays(&self, _viewport: gpui::Size<gpui::Pixels>) -> bool {
        false
    }

    fn toggle_sidebar(&mut self, cx: &mut Context<Self>) {
        let from = self.sidebar_slide_fraction();
        self.sidebar_open = !self.sidebar_open;
        // Reversing mid-slide starts from where the sidebar is.
        let opening = self.sidebar_open;
        let remaining = if opening { 1.0 - from } else { from };
        let elapsed = Self::SIDEBAR_SLIDE.mul_f32((1.0 - remaining).clamp(0.0, 1.0));
        self.sidebar_slide = Some((std::time::Instant::now() - elapsed, opening));
        self.save_ui_state(cx);
        cx.notify();
    }

    fn render_sidebar(
        &self,
        layout: LibraryLayout,
        width: f32,
        full_width: f32,
        cx: &mut Context<Self>,
    ) -> gpui::Stateful<gpui::Div> {
        let theme = self.theme;
        let accent = theme.accent();
        let (ink, _) = theme.chrome_ink();
        let glass = self.glass();
        // the wide pane has larger rows and text, with Liquid Glass and without
        let k = 1.12;
        let item = |page: LibraryPage, index: usize, cx: &mut Context<Self>| {
            let selected = page == self.page;
            div()
                .id(("sidebar-page", index))
                .relative()
                .h(px(layout.scaled(38.0 * k)))
                .flex()
                .items_center()
                .gap(px(layout.scaled(11.0 * k)))
                .px(px(layout.scaled(12.0 * k)))
                .rounded(px(layout.scaled(8.0 * k)))
                .text_size(px(layout.scaled(13.5 * k)))
                .font_weight(if selected {
                    FontWeight::SEMIBOLD
                } else {
                    FontWeight::NORMAL
                })
                .text_color(rgb(if selected { 0xffffff } else { 0xc3cbd8 }))
                .when(selected, |d| d.bg(rgba((accent << 8) | 0x2e)))
                .cursor_pointer()
                .hover(|style| style.bg(rgba(crate::page_palette::tca(0xffffff14))))
                .on_press(cx.listener(move |this, _, _, cx| this.set_page(page, cx)))
                .child(
                    div()
                        .absolute()
                        .left(px(0.0))
                        .top(px(layout.scaled(9.0 * k)))
                        .bottom(px(layout.scaled(9.0 * k)))
                        .w(px(3.0))
                        .rounded(px(2.0))
                        .when(selected, |d| d.bg(rgb(accent))),
                )
                .child(control_icon(
                    page.icon(),
                    layout.scaled(18.0 * k),
                    if selected { 0xffffff } else { 0xc3cbd8 },
                ))
                // a narrow sidebar has no room for "Windows Programs"
                .child(
                    if page == LibraryPage::WindowsPrograms && full_width < layout.scaled(215.0) {
                        t!("Programs")
                    } else {
                        page.label()
                    },
                )
        };
        let mut pages = div().flex().flex_col().gap(px(layout.scaled(3.0)));
        for (index, page) in LibraryPage::LAUNCHERS.into_iter().enumerate() {
            pages = pages.child(item(page, index, cx));
        }
        // The panel keeps its full width and slides under a clipping frame.
        // Clicks on the sidebar must not reach the page under it (it covers
        // the hero's Play button in narrow windows).
        div()
            .id("library-sidebar")
            .pad_cover()
            .relative()
            .flex_none()
            .w(px(width))
            .h_full()
            .overflow_hidden()
            .child(
                div()
                    .absolute()
                    .top(px(0.0))
                    .bottom(px(0.0))
                    .left(px(width - full_width))
                    .w(px(full_width))
                    .flex()
                    .flex_col()
                    .pt(px(layout.header_height + layout.scaled(8.0)))
                    .pb(px(layout.scaled(12.0)))
                    .px(px(layout.scaled(10.0)))
                    .when(!glass, |panel| panel.bg(rgba((ink << 8) | 0xf0)))
                    .when(glass, |panel| {
                        // its own neutral glass, in the page's color: the accent tinted it and washed into it
                        panel.child(crate::liquid_glass::mark(
                            "library-sidebar",
                            crate::liquid_glass::Glass::Sidebar,
                            0.0,
                        ))
                    })
                    .child(pages)
                    .child(div().flex_1())
                    .child(item(LibraryPage::Logs, LibraryPage::LAUNCHERS.len(), cx)),
            )
    }

    /// The page's launcher button (and Steam's options), left of the search
    /// field in the header. Narrow windows show its icon only.
    fn render_launcher_group(
        &self,
        layout: LibraryLayout,
        steam_menu: Option<gpui::Deferred>,
        show_label: bool,
        // over the open sidebar: the group fills what the header gives it, and a long label is cut short
        fill_header: bool,
        cx: &mut Context<Self>,
    ) -> Option<gpui::Div> {
        let (action, label, icon, busy) = self.page_launcher(cx)?;
        let label = crate::i18n::text(header_launcher_label(action, label));
        let (fill, border) = self.chrome();
        let glass = self.glass();
        let is_steam = self.page_has_options();
        Some(
            div()
                .relative()
                .flex()
                .flex_none()
                .min_w_0()
                .when(fill_header, |group| group.flex_1())
                .when(glass, |group| {
                    group.rounded_full().border_1().border_color(border).child(
                        crate::liquid_glass::mark(
                            "launcher-group",
                            crate::liquid_glass::Glass::Control,
                            999.0,
                        ),
                    )
                })
                .child(
                    div()
                        .id("library-launcher-button")
                        .h(px(layout.control_height))
                        .min_w_0()
                        .when(fill_header, |d| d.flex_1().justify_center())
                        .flex()
                        .items_center()
                        .gap(px(layout.scaled(8.0)))
                        .px(px(layout.scaled(if show_label { 15.0 } else { 11.0 })))
                        .rounded_l(px(layout.scaled(8.0)))
                        .when(!is_steam, |d| d.rounded_r(px(layout.scaled(8.0))))
                        .border_1()
                        .border_color(border)
                        .bg(fill)
                        .when(glass, |d| d.border_0().rounded_l(px(999.0)))
                        .text_size(px(layout.scaled(13.0)))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(rgb(crate::page_palette::tc(0xffffff)))
                        .when(busy, |d| d.opacity(0.7))
                        .when(!busy, |d| {
                            d.cursor_pointer().hover(move |style| {
                                style.bg(rgba(if glass { 0xffffff24 } else { 0x1a1e22d0 }))
                            })
                        })
                        .on_press(cx.listener(move |this, _, _, cx| {
                            if !busy {
                                this.run_launcher_action(action, cx);
                            }
                        }))
                        .child(control_icon(icon, layout.scaled(17.0), 0xffffff).flex_none())
                        .children(show_label.then(|| div().min_w_0().truncate().child(label))),
                )
                .children(is_steam.then(|| {
                    div()
                        .id("library-steam-options-toggle")
                        .flex_none()
                        .h(px(layout.control_height))
                        .w(px(layout.control_height))
                        .flex()
                        .items_center()
                        .justify_center()
                        .rounded_r(px(layout.scaled(8.0)))
                        .border_1()
                        .when(!glass, |d| d.border_l_0())
                        .border_color(border)
                        .bg(fill)
                        // one capsule with the launcher's button: a hairline between them
                        .when(glass, |d| d.border_0().border_l_1().rounded_r(px(999.0)))
                        .cursor_pointer()
                        .hover(move |style| {
                            style.bg(rgba(if glass { 0xffffff24 } else { 0x1a1e22d0 }))
                        })
                        .on_press(cx.listener(|this, _, _, cx| {
                            let open = !this.steam_options_open;
                            this.close_library_menus();
                            this.steam_options_open = open;
                            cx.notify();
                        }))
                        .child(control_icon(
                            "launch-settings.svg",
                            layout.scaled(19.0),
                            0xffffff,
                        ))
                }))
                .children(steam_menu),
        )
    }

    /// The update banner.
    fn render_update_banner(&self, cx: &mut Context<Self>) -> Option<gpui::Div> {
        if !self.update_available() || self.live.update_dismissed {
            return None;
        }
        let version = self.update_field("latest_version").unwrap_or_default();
        let notes = self.update_field("release_notes").unwrap_or_default();
        let first_line = notes
            .lines()
            .find(|line| !line.trim().is_empty())
            .unwrap_or("")
            .trim_start_matches('#')
            .replace("**", "")
            .replace('`', "")
            .trim()
            .to_owned();
        let changelog = if first_line.chars().count() <= 20 {
            first_line
        } else {
            format!("{}…", first_line.chars().take(19).collect::<String>())
        };
        let button = |id: &'static str, label: &'static str, primary: bool| {
            div()
                .id(id)
                .h(px(26.0))
                .px(px(11.0))
                .flex()
                .items_center()
                .rounded(px(6.0))
                .border_1()
                .border_color(rgba(if primary { 0x5fb7e8ff } else { 0xffffff2e }))
                .bg(rgba(if primary { 0x5fb7e833 } else { 0xffffff0a }))
                .text_size(px(11.5))
                .font_weight(FontWeight::SEMIBOLD)
                .text_color(rgb(crate::page_palette::tc(0xe6e8e7)))
                .cursor_pointer()
                .child(label)
        };
        let downloading = self.live.update_downloading;
        Some(
            div()
                .flex_none()
                .flex()
                .items_center()
                .justify_center()
                .gap(px(12.0))
                .px(px(16.0))
                .py(px(8.0))
                .bg(rgb(crate::page_palette::tc(0x15191c)))
                .border_b_1()
                .border_color(rgba(crate::page_palette::tca(0x8caac814)))
                .text_size(px(12.0))
                .font_weight(FontWeight::SEMIBOLD)
                .text_color(rgb(crate::page_palette::tc(0xe6e8e7)))
                .child(if downloading {
                    div().child(self.live.update_message.clone())
                } else {
                    div()
                        .flex()
                        .gap(px(8.0))
                        .child(t!("MetalSharp v{0} is available", version))
                        .child(
                            div()
                                .text_color(rgb(crate::page_palette::tc(0x9aa09e)))
                                .child(changelog),
                        )
                })
                .children(downloading.then(|| {
                    div()
                        .w(px(160.0))
                        .h(px(5.0))
                        .rounded_full()
                        .bg(rgb(crate::page_palette::tc(0x2a2d30)))
                        .child(
                            div()
                                .h(px(5.0))
                                .rounded_full()
                                .bg(rgb(crate::page_palette::tc(0x5fb7e8)))
                                .w(relative(
                                    (self.live.update_progress / 100.0).clamp(0.0, 1.0),
                                )),
                        )
                }))
                .children((!downloading).then(|| {
                    button("update-banner-notes", t!("What's new"), false)
                        .on_press(cx.listener(|this, _, _, cx| this.open_whats_new(cx)))
                }))
                .children((!downloading).then(|| {
                    button("update-banner-install", t!("Download & Install"), true)
                        .on_press(cx.listener(|this, _, _, cx| this.open_update(cx)))
                }))
                .children((!downloading).then(|| {
                    button("update-banner-close", "×", false).on_press(cx.listener(
                        |this, _, _, cx| {
                            this.live.update_dismissed = true;
                            cx.notify();
                        },
                    ))
                })),
        )
    }

    /// The library's footer: library status, the update control and streaming.
    fn render_footer(&self, layout: LibraryLayout, cx: &mut Context<Self>) -> gpui::Div {
        let theme = self.theme;
        let live = self.live.enabled;
        let (ready_label, ready_detail) = if !live {
            (
                t!("Sample library").to_owned(),
                t!("{0} sample games · UI preview only", self.games.len()),
            )
        } else {
            let total = self.live.library.len();
            let installed = self.live.installed_count;
            let label = if self.live.backend_connected {
                t!("Library ready")
            } else {
                t!("Offline")
            };
            let detail = if self.live.backend_connected {
                t!("Connected").to_owned()
            } else if let Some(version) = &self.live.backend_version {
                t!("Backend Runtime v{0}", version)
            } else {
                t!("Offline").to_owned()
            };
            (
                label.to_owned(),
                t!(
                    "{0} installed · {1} in library · {2}",
                    installed,
                    total,
                    detail
                ),
            )
        };
        let available = self.update_available();
        let downloading = self.live.update_downloading;
        let progress = self.live.update_progress.round().clamp(3.0, 100.0) as u32;
        let (update_title, update_detail) = if downloading {
            (
                t!("Updating… {0}%", progress),
                if self.live.update_message.is_empty() {
                    self.update_field("latest_version")
                        .unwrap_or_else(|| t!("Downloading…").into())
                } else {
                    self.live.update_message.clone()
                },
            )
        } else if available {
            (
                t!("Update Ready: Download Now?").to_owned(),
                t!(
                    "v{0} ready",
                    self.update_field("latest_version").unwrap_or_default()
                ),
            )
        } else if live {
            (
                t!("Up to date").to_owned(),
                t!(
                    "Version {0}",
                    self.live
                        .backend_version
                        .as_deref()
                        .unwrap_or_else(|| crate::problem_report::app_version())
                ),
            )
        } else {
            (
                t!("Up to date").to_owned(),
                t!("Preview build · updater disabled").to_owned(),
            )
        };
        let stream_hue = theme.spectrum()[0];
        let glass = self.glass();
        // on glass the quiet text is white: gray would sink into it
        let muted = if glass { 0xf1f4f7 } else { 0x969b9a };
        let bar = if self.glass() {
            // a bar of glass across the window's bottom, edge to edge
            let (fill, rim) = self.chrome();
            div()
                .relative()
                .border_t_1()
                .border_color(rim)
                .bg(fill)
                .bg(rgba((theme.accent() << 8) | self.glass_wash(0x1a)))
                .child(crate::liquid_glass::mark(
                    "library-footer",
                    crate::liquid_glass::Glass::Panel,
                    0.0,
                ))
        } else {
            chrome_bar(theme, false)
        };
        // Something is going on that the page may not show: a light runs along the bar's edge meanwhile.
        let working = self.live.launching.is_some()
            || self.live.loading.is_some()
            || self.live.setup.steam_installing
            || !self.live.deck_busy.is_empty();
        let bar = bar.relative().overflow_hidden().when(working, |bar| {
            bar.child(crate::motion::sweep(
                "footer-activity",
                theme.spectrum()[1],
                self.low_performance,
            ))
        });
        bar.h(px(layout.footer_height))
            .min_h(px(layout.footer_height))
            .flex()
            .items_center()
            .justify_between()
            .gap(px(layout.scaled(22.0)))
            .px(px(layout.page_padding))
            .text_color(rgb(crate::page_palette::tc(0xd8dad9)))
            .flex_none()
            .child(
                div()
                    .flex_1()
                    .min_w_0()
                    .flex()
                    .items_center()
                    .gap(px(layout.scaled(11.0)))
                    .child(
                        div()
                            .size(px(layout.scaled(25.0)))
                            .flex()
                            .items_center()
                            .justify_center()
                            .text_size(px(layout.scaled(20.0)))
                            .text_color(rgb(crate::page_palette::tc(0x74d28a)))
                            .child("✓"),
                    )
                    .child(
                        div()
                            .min_w_0()
                            .flex()
                            .flex_col()
                            .gap(px(layout.scaled(3.0)))
                            .child(
                                div()
                                    .text_size(px(layout.scaled(13.0)))
                                    .font_weight(FontWeight::SEMIBOLD)
                                    .text_color(rgb(crate::page_palette::tc(0xe2e4e3)))
                                    .truncate()
                                    .child(ready_label),
                            )
                            .child(
                                div()
                                    .text_size(px(layout.scaled(11.0)))
                                    .text_color(rgb(muted))
                                    .truncate()
                                    .child(ready_detail),
                            ),
                    ),
            )
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(layout.scaled(10.0)))
                    .px(px(layout.scaled(14.0)))
                    .py(px(layout.scaled(7.0)))
                    .rounded(px(layout.scaled(10.0)))
                    .border_1()
                    .border_color(rgba(crate::page_palette::tca(0xaabeff1f)))
                    .bg(rgba(crate::page_palette::tca(0xffffff08)))
                    .text_color(rgb(crate::page_palette::tc(0xd8dad9)))
                    .flex_none()
                    .id("footer-stream")
                    .cursor_pointer()
                    .hover(move |style| {
                        style
                            .border_color(stream_hue.opacity(0.45))
                            .bg(stream_hue.opacity(0.06))
                    })
                    .on_press(cx.listener(|this, _, _, cx| this.open_streaming_panel(cx)))
                    .child(
                        div()
                            .relative()
                            .size(px(layout.scaled(18.0)))
                            .child(
                                gpui::svg()
                                    .path("stream-tv.svg")
                                    .size(px(layout.scaled(18.0)))
                                    .text_color(stream_hue),
                            )
                            .child(
                                div()
                                    .absolute()
                                    .right(px(-5.0))
                                    .bottom(px(-3.0))
                                    .size(px(layout.scaled(14.0)))
                                    .flex()
                                    .items_center()
                                    .justify_center()
                                    .rounded_full()
                                    .bg(stream_hue)
                                    .child(
                                        gpui::svg()
                                            .path("stream-wifi.svg")
                                            .size(px(layout.scaled(9.0)))
                                            .text_color(rgb(crate::page_palette::tc(0x0f1214))),
                                    ),
                            ),
                    )
                    .child(
                        div()
                            .flex()
                            .flex_col()
                            .child(
                                div()
                                    .text_size(px(layout.scaled(12.5)))
                                    .font_weight(FontWeight::SEMIBOLD)
                                    .child(t!("Stream")),
                            )
                            .child(
                                div()
                                    .text_size(px(layout.scaled(10.5)))
                                    .text_color(rgb(muted))
                                    .child(t!("To phone / tablet")),
                            ),
                    ),
            )
            .child(
                div()
                    .flex()
                    .items_center()
                    .justify_end()
                    .flex_1()
                    .min_w_0()
                    .gap(px(layout.scaled(11.0)))
                    .child(
                        div()
                            .id("footer-update")
                            .size(px(layout.scaled(30.0)))
                            .flex()
                            .items_center()
                            .justify_center()
                            .rounded_full()
                            .border_1()
                            .border_color(rgba(if available { 0x74d28aff } else { 0xaabeff2e }))
                            .bg(rgba(if available {
                                0x1f3a28ff
                            } else if glass {
                                0xffffff2e
                            } else {
                                0x282c2dff
                            }))
                            .text_size(px(layout.scaled(16.0)))
                            .text_color(rgb(if available {
                                0x74d28a
                            } else if glass {
                                0xffffff
                            } else {
                                0x777d7b
                            }))
                            .when(available && !downloading, |button| button.cursor_pointer())
                            .on_press(cx.listener(|this, _, _, cx| {
                                if this.update_available() && !this.live.update_downloading {
                                    this.open_update(cx);
                                }
                            }))
                            .child(control_icon(
                                "icon-download.svg",
                                layout.scaled(18.0),
                                if available { 0x74d28a } else { 0x8e99aa },
                            )),
                    )
                    .child(
                        div()
                            .min_w_0()
                            .flex()
                            .flex_col()
                            .gap(px(layout.scaled(3.0)))
                            .child(
                                div()
                                    .text_size(px(layout.scaled(13.0)))
                                    .font_weight(FontWeight::SEMIBOLD)
                                    .text_color(rgb(crate::page_palette::tc(0xe2e4e3)))
                                    .truncate()
                                    .child(update_title),
                            )
                            .child(
                                div()
                                    .text_size(px(layout.scaled(11.0)))
                                    .text_color(rgb(muted))
                                    .truncate()
                                    .child(update_detail),
                            )
                            .children(downloading.then(|| {
                                div()
                                    .w(px(layout.scaled(140.0)))
                                    .h(px(layout.scaled(3.0)))
                                    .rounded_full()
                                    .bg(rgb(crate::page_palette::tc(0x2a2d30)))
                                    .child(
                                        div()
                                            .h(px(layout.scaled(3.0)))
                                            .rounded_full()
                                            .bg(rgb(crate::page_palette::tc(0x74d28a)))
                                            .w(relative(progress as f32 / 100.0)),
                                    )
                            })),
                    ),
            )
    }

    /// LibraryView empty hero ("YOUR LIBRARY AWAITS").
    fn render_empty_hero(
        &self,
        viewport: gpui::Size<gpui::Pixels>,
        cx: &mut Context<Self>,
    ) -> gpui::Stateful<gpui::Div> {
        let theme = self.theme;
        let glass = self.glass();
        let layout = LibraryLayout::for_viewport(viewport.width.into(), viewport.height.into());
        let hero_height =
            (f32::from(viewport.height) * 0.54).clamp(300.0, 520.0) + layout.header_height;
        let searching = !self.search_query.trim().is_empty() && !self.games.is_empty();
        let description = match self.page {
            LibraryPage::Steam => {
                tn!(
                    "Start Steam or install a game to see your real library here. MetalSharp will use the games already installed on this Mac."
                )
            }
            LibraryPage::Ubisoft => {
                tn!(
                    "Games you install with Ubisoft Connect show up here. Ubisoft games you own on Steam stay on the Steam page."
                )
            }
            LibraryPage::BattleNet => tn!("Games you install with Battle.net show up here."),
            LibraryPage::EpicLauncher => {
                tn!(
                    "Games you install with the Epic Games Launcher show up here. Install Epic Games picks the drive they go on."
                )
            }
            LibraryPage::Rockstar => {
                tn!(
                    "Games you install with the Rockstar Games Launcher show up here. Rockstar games you own on Steam stay on the Steam page."
                )
            }
            LibraryPage::Gog => tn!("Install games from your GOG library in Collection."),
            LibraryPage::WindowsPrograms => {
                tn!("Programs you install with a Windows installer show up here.")
            }
            LibraryPage::GameJolt => {
                tn!(
                    "Games you download in the Game Jolt browser show up here, with their art from Game Jolt."
                )
            }
            LibraryPage::Logs => "",
        };
        // Every page's install, prefix and launch button is the same size. Its label is English, translated here.
        let button = |id: &'static str, label: &'static str, icon: &'static str, busy: bool| {
            div()
                .id(id)
                .flex_none()
                .mt(px(layout.scaled(8.0)))
                .w(px(layout.scaled(264.0)))
                .h(px(layout.scaled(48.0)))
                .flex()
                .items_center()
                .justify_center()
                .gap(px(layout.scaled(10.0)))
                .rounded(px(layout.scaled(8.0)))
                .border_1()
                .border_color(rgb(theme.border()))
                .bg(rgb(theme.control_bg()))
                .text_size(px(layout.scaled(15.0)))
                .font_weight(FontWeight::BOLD)
                .text_color(rgb(theme.control_text()))
                .when(glass, |button| {
                    // the page's one action, on the brightest glass
                    button
                        .relative()
                        .rounded_full()
                        .border_color(rgba(crate::page_palette::tca(0xffffffa6)))
                        .bg(rgba((theme.accent() << 8) | 0xeb))
                        .text_color(rgb(ink_on(theme.accent())))
                        .child(crate::liquid_glass::mark(
                            "empty-page-action",
                            crate::liquid_glass::Glass::Primary,
                            999.0,
                        ))
                })
                .when(busy, |d| d.opacity(0.7))
                .when(!busy, |d| {
                    d.cursor_pointer()
                        .hover(|style| style.bg(rgb(theme.control_hover())))
                })
                .child(
                    gpui::svg()
                        .path(icon)
                        .flex_none()
                        .size(px(layout.scaled(20.0)))
                        .text_color(rgb(theme.control_text())),
                )
                .child(crate::i18n::text(label))
        };
        let gate = self.page.sharp_source().and_then(|source| {
            let gate = self.sharp_preview.as_ref()?.read(cx).deck_gate(source)?;
            Some((source, gate))
        });
        let description = gate
            .as_ref()
            .map_or(description, |(_, gate)| gate.description);
        let heading = gate
            .as_ref()
            .map_or(tn!("No installed games"), |(_, gate)| gate.heading);
        let action = if let Some((source, gate)) = gate {
            let step = gate.step;
            let busy = gate.busy;
            Some(
                button("library-empty-gate", gate.button, self.page.icon(), busy).on_press(
                    cx.listener(move |this, _, _, cx| {
                        if busy {
                            return;
                        }
                        if step == crate::sharp_preview::sharp_deck::GateStep::Prefix
                            && !this.live.library_locations.contains(this.page.storage_id())
                        {
                            let page = this.page;
                            this.ask_drive(page, drive_impl::DriveNext::Gate(source, step), cx);
                        } else if let Some(sharp) = &this.sharp_preview {
                            sharp.update(cx, |sharp, cx| sharp.run_gate(source, step, cx));
                        }
                    }),
                ),
            )
        } else if let Some((action, label, icon, busy)) = self.page_launcher(cx) {
            Some(
                button("library-empty-launcher", label, icon, busy).on_press(cx.listener(
                    move |this, _, _, cx| {
                        if !busy {
                            this.run_launcher_action(action, cx);
                        }
                    },
                )),
            )
        } else if self.page.has_collection() {
            Some(
                button(
                    "library-empty-collection",
                    tn!("Open Collection"),
                    self.page.icon(),
                    false,
                )
                .on_press(cx.listener(|this, _, _, cx| this.set_page_collection(true, cx))),
            )
        } else {
            None
        };
        div()
            .id("library-empty-scroll")
            .flex_1()
            .min_h_0()
            .scrolls()
            .when(!self.glass(), |page| page.bg(rgb(self.theme.page_bg())))
            // under Liquid Glass the page is a pane of glass, as the library's shelf is, so Glass Transparency
            // reaches a launcher's page with no games (it had no glass, and the slider changed nothing there)
            .when(self.glass(), |page| {
                page.relative().child(crate::liquid_glass::mark(
                    ("library-empty", self.page),
                    crate::liquid_glass::Glass::Panel,
                    0.0,
                ))
            })
            .flex()
            .flex_col()
            .child(
                // Grows with its text instead of squeezing the button.
                div()
                    .w_full()
                    .min_h(px(hero_height))
                    .flex_none()
                    .flex()
                    .items_center()
                    .justify_center()
                    .pt(px(self.page_top_inset))
                    .pb(px(24.0))
                    .when(!self.glass(), |hero| {
                        hero.bg(linear_gradient(
                            180.0,
                            linear_color_stop(rgb(self.theme.page_bg_raised()), 0.0),
                            linear_color_stop(rgb(self.theme.page_bg()), 1.0),
                        ))
                    })
                    .child(if searching {
                        div()
                            .text_color(rgb(crate::page_palette::tc(0xd4d5d4)))
                            .child(t!("No matching games"))
                    } else {
                        div()
                            .max_w(px(560.0))
                            .flex_none()
                            .flex()
                            .flex_col()
                            .items_center()
                            .gap(px(12.0))
                            .text_center()
                            .child(control_icon(self.page.icon(), 38.0, 0x9aa09e))
                            .child(
                                div()
                                    .text_size(px(11.0))
                                    .font_weight(FontWeight::BOLD)
                                    .text_color(rgb(crate::page_palette::tc(0xb9b0a1)))
                                    .child(t!(
                                        "YOUR {0} LIBRARY",
                                        self.page.label().to_uppercase()
                                    )),
                            )
                            .child(
                                div()
                                    .text_size(px(39.0))
                                    .font_family("Georgia")
                                    .text_color(rgb(theme.hero_title()))
                                    .child(crate::i18n::text(heading)),
                            )
                            .child(
                                div()
                                    .text_size(px(14.0))
                                    .line_height(px(21.0))
                                    .text_color(rgb(crate::page_palette::tc(0xaeb3b2)))
                                    .child(crate::i18n::text(description)),
                            )
                            .children(action)
                    }),
            )
    }

    fn render_library_play(
        &mut self,
        viewport: gpui::Size<gpui::Pixels>,
        cx: &mut Context<Self>,
    ) -> gpui::Stateful<gpui::Div> {
        let matches = self.matching_games();
        if matches.is_empty() {
            return self.render_empty_hero(viewport, cx);
        }
        let layout = LibraryLayout::for_viewport(viewport.width.into(), viewport.height.into());
        let glass = self.glass();
        let (chrome_fill, chrome_rim) = self.chrome();
        self.dock_slots = layout.dock_slots;
        let slots = layout.dock_slots;
        // The hero runs up under the transparent header; its content starts
        // below the header and the page's launcher row.
        let top_inset = self.page_top_inset;
        let hero_height = layout.hero_height + layout.header_height;
        let card_width = layout.dock_card_width;
        let card_height = layout.dock_card_height;
        let selected = if matches.contains(&self.selected_game) {
            self.selected_game
        } else {
            matches[0]
        };
        let game = self.games[selected].clone();
        let theme = self.theme;
        let accent = theme.accent();
        let is_running = self.is_running(game.appid);
        let install_progress = self.live.deck_progress.get(&game.appid).copied();
        // Narrow pages keep the action row on one line: a shorter Play and
        // the graphics picker without its label.
        let narrow_hero = layout.content_width < layout.scaled(860.0);
        let hero_art_menu = (self.art_menu == Some(ArtMenuAnchor::Hero))
            .then(|| gpui::deferred(self.render_art_menu(&game, layout, cx)).with_priority(20));
        let mut card_art_menu = (self.art_menu == Some(ArtMenuAnchor::Card))
            .then(|| gpui::deferred(self.render_art_menu(&game, layout, cx)).with_priority(20));
        let launching = self.is_loading(game.appid)
            || self.live.deck_busy.contains(&game.appid)
            || install_progress.is_some();
        let reduced = self.low_performance;
        // Graphics apply to Steam and the launchers' games (Epic Games' too), to GOG's, and to Windows
        // Programs that run on an engine. Every game has its settings (the gear).
        let bottle_settings = game.external_id.is_none();
        let store_game = game.page() == LibraryPage::Gog;
        let pipeline_picker = !game.has_native_build
            && (bottle_settings
                || store_game
                || (matches!(
                    game.page(),
                    LibraryPage::WindowsPrograms | LibraryPage::GameJolt
                ) && game.deck_engine_options.is_some()));
        let pipeline_label = library_model::game_pipeline_options(&game)
            .into_iter()
            .find(|(id, _)| *id == self.live.selected_pipeline)
            .map(|(_, label)| label)
            .unwrap_or_else(|| library_model::pipeline_label(&self.live.selected_pipeline));
        let pipeline_menu = self
            .pipeline_menu_open
            .then(|| gpui::deferred(self.render_pipeline_menu(&game, cx)).with_priority(20));
        let hero_art = self.hero_art_path(&game, cx);
        let play_game = game.clone();
        let badge = if game.has_native_build {
            Some(t!("Native macOS"))
        } else {
            Some(match game.page() {
                LibraryPage::Ubisoft => "Ubisoft Connect",
                LibraryPage::BattleNet => "Battle.net",
                LibraryPage::Rockstar => "Rockstar Games Launcher",
                LibraryPage::Gog => "GOG",
                LibraryPage::EpicLauncher => "Epic Games",
                LibraryPage::WindowsPrograms => t!("Windows program"),
                LibraryPage::GameJolt => "Game Jolt",
                LibraryPage::Steam | LibraryPage::Logs => t!("Windows · Steam library"),
            })
        };
        let playtime = library_model::playtime_label(game.playtime_forever);
        // Under Liquid Glass a game without art (a Windows program, most often) has no art to keep legible: its
        // hero is a pane of glass like the shelf, which Glass Transparency clears, not dark scrims over nothing,
        // which the slider couldn't reach
        let glass_pane_hero = glass && hero_art.is_none();
        let hero = div()
            .relative()
            .w_full()
            .h(px(hero_height))
            .min_h(px(hero_height))
            .flex_none()
            .flex()
            .items_center()
            .overflow_hidden()
            // Scrim only where the title and Play button sit; the rest of the
            // art shows at full brightness.
            .when(!glass_pane_hero, |hero| {
                hero.child(
                    div()
                        .absolute()
                        .top(px(0.0))
                        .right(px(0.0))
                        .bottom(px(0.0))
                        .left(px(0.0))
                        .bg(linear_gradient(
                            90.0,
                            linear_color_stop(rgba(crate::page_palette::tca(0x060809e8)), 0.0),
                            linear_color_stop(rgba(crate::page_palette::tca(0x06080900)), 0.72),
                        )),
                )
                // Keeps the header and launcher row legible over bright art.
                .child(
                    div()
                        .absolute()
                        .top(px(0.0))
                        .right(px(0.0))
                        .left(px(0.0))
                        .h(px(top_inset + layout.scaled(24.0)))
                        .bg(linear_gradient(
                            180.0,
                            linear_color_stop(rgba(crate::page_palette::tca(0x0608098c)), 0.0),
                            linear_color_stop(rgba(crate::page_palette::tca(0x06080900)), 1.0),
                        )),
                )
            })
            .when(glass_pane_hero, |hero| {
                hero.child(crate::liquid_glass::mark(
                    ("library-hero-pane", self.page),
                    crate::liquid_glass::Glass::Panel,
                    0.0,
                ))
            })
            .child(
                div()
                    .relative()
                    .w_full()
                    .max_w(px(layout.content_width))
                    .mx_auto()
                    .pt(px(top_inset))
                    .flex()
                    .flex_col()
                    .items_start()
                    .child(
                        div()
                            .mb(px(layout.scaled(12.0)))
                            .text_size(px(layout.scaled(11.0)))
                            .font_weight(FontWeight::SEMIBOLD)
                            .text_color(rgb(crate::page_palette::tc(0xc3cbd8)))
                            .child(t!("IN YOUR LIBRARY")),
                    )
                    .child(
                        div()
                            .mb(px(layout.scaled(12.0)))
                            .max_w(px(layout.scaled(680.0).min(layout.content_width)))
                            .line_clamp(2)
                            .text_size(px(layout.scaled(if layout.compact { 40.0 } else { 48.0 })))
                            .line_height(px(layout.scaled(if layout.compact {
                                46.0
                            } else {
                                54.0
                            })))
                            .font_weight(FontWeight::SEMIBOLD)
                            .text_color(rgb(crate::page_palette::tc(0xf7f8fc)))
                            .child(game.name.clone()),
                    )
                    .children(badge.map(|badge| {
                        div()
                            .px(px(layout.scaled(9.0)))
                            .py(px(3.0))
                            .rounded(px(5.0))
                            .border_1()
                            .border_color(chrome_rim)
                            .bg(chrome_fill)
                            .when(glass, |control| {
                                control
                                    .relative()
                                    .rounded_full()
                                    .child(crate::liquid_glass::mark(
                                        ("hero-control", 1usize),
                                        crate::liquid_glass::Glass::Control,
                                        999.0,
                                    ))
                            })
                            .text_size(px(layout.scaled(11.0)))
                            .font_weight(FontWeight::SEMIBOLD)
                            .text_color(rgb(crate::page_palette::tc(0xf0f0ee)))
                            .child(badge)
                    }))
                    .children(playtime.map(|playtime| {
                        div()
                            .mt(px(layout.scaled(8.0)))
                            .text_size(px(layout.scaled(12.0)))
                            .text_color(rgb(crate::page_palette::tc(0xc3cbd8)))
                            .child(playtime)
                    }))
                    .child(
                        div()
                            .w_full()
                            .mt(px(layout.scaled(22.0)))
                            .flex()
                            .items_center()
                            .flex_nowrap()
                            .gap(px(layout.scaled(14.0)))
                            .child(
                                div()
                                    .id("library-play-action")
                                    .w(px(layout.scaled(if narrow_hero { 150.0 } else { 210.0 })))
                                    .flex_none()
                                    .h(px(layout.scaled(48.0)))
                                    .flex()
                                    .items_center()
                                    .justify_center()
                                    .gap(px(layout.scaled(10.0)))
                                    .rounded(px(layout.scaled(8.0)))
                                    .border_1()
                                    .border_color(rgb(if is_running { 0xa52d2d } else { accent }))
                                    .bg(rgb(if is_running { 0xa52d2d } else { accent }))
                                    .when(glass && !is_running, |play| {
                                        // the brightest glass in the app: the one action that matters
                                        play.relative()
                                            .rounded_full()
                                            .border_color(rgba(crate::page_palette::tca(
                                                0xffffffa6,
                                            )))
                                            // the theme's accent, lit, over its glass
                                            .bg(rgba((accent << 8) | 0xeb))
                                            .child(crate::liquid_glass::mark(
                                                "hero-play",
                                                crate::liquid_glass::Glass::Primary,
                                                999.0,
                                            ))
                                    })
                                    .opacity(if launching { 0.82 } else { 1.0 })
                                    .text_size(px(layout.scaled(15.0)))
                                    .font_weight(FontWeight::BOLD)
                                    .text_color(rgb(if is_running {
                                        0xffffff
                                    } else {
                                        ink_on(accent)
                                    }))
                                    .cursor_pointer()
                                    .hover(move |style| {
                                        style
                                            .bg(rgb(if is_running { 0xbb3c3c } else { accent }))
                                            .opacity(0.92)
                                    })
                                    .on_press(cx.listener(move |this, _, _, cx| {
                                        this.launch_game(play_game.clone(), cx);
                                    }))
                                    .child(if launching && install_progress.is_none() {
                                        crate::motion::spinner(
                                            "hero-play-loading",
                                            layout.scaled(20.0),
                                            ink_on(accent),
                                            reduced,
                                        )
                                    } else if is_running {
                                        div()
                                            .size(px(layout.scaled(13.0)))
                                            .rounded(px(2.0))
                                            .bg(rgb(crate::page_palette::tc(0xffffff)))
                                            .into_any_element()
                                    } else {
                                        control_icon(
                                            if game.needs_install {
                                                "icon-download.svg"
                                            } else {
                                                "icon-play.svg"
                                            },
                                            layout.scaled(21.0),
                                            ink_on(accent),
                                        )
                                        .into_any_element()
                                    })
                                    .child(if let Some(percent) = install_progress {
                                        t!("Installing {0}%", format!("{percent:.0}"))
                                    } else if launching {
                                        t!("Loading…").to_owned()
                                    } else if is_running {
                                        t!("Stop").to_owned()
                                    } else if game.needs_install {
                                        t!("Install").to_owned()
                                    } else {
                                        t!("Play").to_owned()
                                    }),
                            )
                            .child(
                                div()
                                    .flex_none()
                                    .flex()
                                    .items_center()
                                    .gap(px(layout.scaled(9.0)))
                                    .children(game.art_key.is_some().then(|| {
                                        div()
                                            .relative()
                                            .flex_none()
                                            .child(
                                                div()
                                                    .id("library-art-options")
                                                    .size(px(layout.scaled(42.0)))
                                                    .flex()
                                                    .items_center()
                                                    .justify_center()
                                                    .rounded(px(layout.scaled(8.0)))
                                                    .border_1()
                                                    .border_color(chrome_rim)
                                                    .bg(chrome_fill)
                                                    .when(glass, |control| {
                                                        control.relative().rounded_full().child(
                                                            crate::liquid_glass::mark(
                                                                ("hero-control", 2usize),
                                                                crate::liquid_glass::Glass::Control,
                                                                999.0,
                                                            ),
                                                        )
                                                    })
                                                    .cursor_pointer()
                                                    .on_press(cx.listener(|this, _, _, cx| {
                                                        let open = this.art_menu
                                                            != Some(ArtMenuAnchor::Hero);
                                                        this.close_library_menus();
                                                        this.art_menu =
                                                            open.then_some(ArtMenuAnchor::Hero);
                                                        cx.notify();
                                                    }))
                                                    .child(control_icon(
                                                        "icon-more.svg",
                                                        layout.scaled(20.0),
                                                        0xf0f0ee,
                                                    )),
                                            )
                                            .children(hero_art_menu)
                                    }))
                                    .children((game.page() == LibraryPage::Steam).then(|| {
                                        div()
                                            .id("library-art-manager")
                                            .h(px(layout.scaled(42.0)))
                                            .px(px(layout.scaled(12.0)))
                                            .flex()
                                            .items_center()
                                            .justify_center()
                                            .rounded(px(layout.scaled(8.0)))
                                            .border_1()
                                            .border_color(chrome_rim)
                                            .bg(chrome_fill)
                                            .when(glass, |control| {
                                                control.relative().rounded_full().child(
                                                    crate::liquid_glass::mark(
                                                        ("hero-control", 3usize),
                                                        crate::liquid_glass::Glass::Control,
                                                        999.0,
                                                    ),
                                                )
                                            })
                                            .text_size(px(layout.scaled(16.0)))
                                            .text_color(rgb(crate::page_palette::tc(0xf0f0ee)))
                                            .cursor_pointer()
                                            .on_press(cx.listener(|this, _, _, cx| {
                                                this.open_steam_art_manager(cx)
                                            }))
                                            .child(control_icon(
                                                "icon-edit.svg",
                                                layout.scaled(20.0),
                                                0xf0f0ee,
                                            ))
                                    }))
                                    .children(pipeline_picker.then(|| {
                                        div()
                                            .relative()
                                            .flex_none()
                                            .child(
                                                div()
                                                    .id("library-pipeline-select")
                                                    .h(px(layout.scaled(42.0)))
                                                    .flex()
                                                    .items_center()
                                                    .gap(px(layout.scaled(9.0)))
                                                    .px(px(layout.scaled(13.0)))
                                                    .rounded(px(layout.scaled(8.0)))
                                                    .border_1()
                                                    .border_color(chrome_rim)
                                                    .bg(chrome_fill)
                                                    .when(glass, |control| {
                                                        control.relative().rounded_full().child(
                                                            crate::liquid_glass::mark(
                                                                ("hero-control", 4usize),
                                                                crate::liquid_glass::Glass::Control,
                                                                999.0,
                                                            ),
                                                        )
                                                    })
                                                    .text_size(px(layout.scaled(12.0)))
                                                    .text_color(rgb(crate::page_palette::tc(
                                                        0xf0f0ee,
                                                    )))
                                                    .cursor_pointer()
                                                    .on_press(cx.listener(|this, _, _, cx| {
                                                        if this.live.pipeline_saving {
                                                            return;
                                                        }
                                                        let open = !this.pipeline_menu_open;
                                                        this.close_library_menus();
                                                        this.pipeline_menu_open = open;
                                                        cx.notify();
                                                    }))
                                                    .child(pipeline_label.clone())
                                                    .child(if self.live.pipeline_saving {
                                                        div()
                                                            .child(t!("Saving…"))
                                                            .into_any_element()
                                                    } else {
                                                        control_icon(
                                                            "icon-chevron-down.svg",
                                                            layout.scaled(18.0),
                                                            0xf0f0ee,
                                                        )
                                                        .into_any_element()
                                                    }),
                                            )
                                            .children(pipeline_menu)
                                    }))
                                    .child({
                                        div().relative().flex_none().child(
                                            div()
                                                .id("library-game-settings")
                                                .size(px(layout.scaled(42.0)))
                                                .flex()
                                                .items_center()
                                                .justify_center()
                                                .rounded(px(layout.scaled(8.0)))
                                                .border_1()
                                                .border_color(chrome_rim)
                                                .bg(chrome_fill)
                                                .when(glass, |control| {
                                                    control.relative().rounded_full().child(
                                                        crate::liquid_glass::mark(
                                                            ("hero-control", 5usize),
                                                            crate::liquid_glass::Glass::Control,
                                                            999.0,
                                                        ),
                                                    )
                                                })
                                                .text_size(px(layout.scaled(17.0)))
                                                .text_color(rgb(crate::page_palette::tc(0xf0f0ee)))
                                                .cursor_pointer()
                                                .on_press(cx.listener(|this, _, _, cx| {
                                                    let open = !this.game_settings_open;
                                                    this.close_library_menus();
                                                    if open {
                                                        this.open_game_settings(cx);
                                                        this.load_game_tuning(cx);
                                                    }
                                                    cx.notify();
                                                }))
                                                .child(control_icon(
                                                    "launch-settings.svg",
                                                    layout.scaled(20.0),
                                                    0xf0f0ee,
                                                )),
                                        )
                                    })
                                    // MetalVR's server, started and stopped here for a game on the MetalVR route
                                    .children((self.live.selected_pipeline == "metalvr").then(
                                        || {
                                            let label = if self.live.vr_server_busy {
                                                if self.live.vr_server_running {
                                                    t!("Stopping…")
                                                } else {
                                                    t!("Starting…")
                                                }
                                            } else if self.live.vr_server_running {
                                                t!("Exit VR Server")
                                            } else {
                                                t!("Start VR Server")
                                            };
                                            div()
                                                .id("library-vr-server")
                                                .h(px(layout.scaled(42.0)))
                                                .px(px(layout.scaled(14.0)))
                                                .flex()
                                                .items_center()
                                                .justify_center()
                                                .rounded(px(layout.scaled(8.0)))
                                                .border_1()
                                                .border_color(chrome_rim)
                                                .bg(chrome_fill)
                                                .when(glass, |control| {
                                                    control.relative().rounded_full().child(
                                                        crate::liquid_glass::mark(
                                                            ("hero-control", 6usize),
                                                            crate::liquid_glass::Glass::Control,
                                                            999.0,
                                                        ),
                                                    )
                                                })
                                                .text_size(px(layout.scaled(13.0)))
                                                .text_color(rgb(crate::page_palette::tc(0xf0f0ee)))
                                                .cursor_pointer()
                                                .on_press(cx.listener(|this, _, _, cx| {
                                                    this.toggle_vr_server(cx)
                                                }))
                                                .gap(px(layout.scaled(8.0)))
                                                .children(self.live.vr_server_busy.then(|| {
                                                    crate::motion::spinner(
                                                        "vr-server-loading",
                                                        layout.scaled(15.0),
                                                        crate::page_palette::tc(0xf0f0ee),
                                                        reduced,
                                                    )
                                                }))
                                                .child(label)
                                        },
                                    )),
                            ),
                    ),
            );

        let mut cards = div()
            .flex_1()
            .min_w_0()
            .flex()
            .items_end()
            .justify_center()
            .gap(px(layout.dock_gap))
            .px(px(layout.scaled(10.0)))
            .pt(px(layout.scaled(if layout.compact { 22.0 } else { 36.0 })))
            .pb(px(layout.dock_vertical_padding
                - layout.scaled(if layout.compact { 58.0 } else { 80.0 })));
        let dock_start = self
            .dock_start
            .min(matches.len().saturating_sub(self.dock_slots));
        let visible_count = matches
            .len()
            .saturating_sub(dock_start)
            .min(self.dock_slots);
        let first_slot = (self.dock_slots - visible_count) / 2;
        for (slot, index) in matches
            .iter()
            .copied()
            .skip(dock_start)
            .take(self.dock_slots)
            .enumerate()
        {
            let card_game = self.games[index].clone();
            let selected_card = index == selected;
            let arch_slot = first_slot + slot;
            // Tilted cover variants: bundled for samples, rendered on demand for real games.
            let slot_angle = dock_card_angle(arch_slot, slots);
            let (angle, card_art) = match card_game.preview_art {
                Some((cover, _)) if slot_angle != 0 => (
                    slot_angle.clamp(-6, 6),
                    Some(asset_path(&format!(
                        "dock/{}-{}.png",
                        cover.trim_end_matches(".jpg"),
                        // the samples' tilts are bundled up to six degrees
                        slot_angle.clamp(-6, 6)
                    ))),
                ),
                Some(_) => (0, self.art_path(&card_game, false, cx)),
                None => match (slot_angle != 0)
                    .then(|| self.tilted_art(&card_game, slot_angle, cx))
                    .flatten()
                {
                    Some(path) => (slot_angle, Some(path)),
                    None => (0, self.art_path(&card_game, false, cx)),
                },
            };
            let hovered = self.hovered_card == Some(index);
            let running = self.is_running(card_game.appid);
            let launching = self.is_loading(card_game.appid);
            let gog_card = card_game.page() == LibraryPage::Gog;
            let card = div()
                .id(("showcase-card", index))
                .relative()
                .w(px(card_width))
                .h(px(card_height))
                .flex_none()
                .top(px(dock_card_lift(
                    arch_slot,
                    if selected_card { arch_slot } else { usize::MAX },
                    slots,
                )))
                .cursor_pointer()
                .on_hover(cx.listener(move |this, is_hovered, _, cx| {
                    this.hovered_card = if *is_hovered { Some(index) } else { None };
                    cx.notify();
                }))
                .on_click(cx.listener(move |this, _, _, cx| {
                    this.active_tab = LibraryTab::Play;
                    this.close_library_menus();
                    this.select_game(index, cx);
                    cx.notify();
                }))
                // A gamepad goes through the cards on the selected one, as the arrow keys do, and plays it.
                .when(selected_card, |card| {
                    let (turned, pressed) = (cx.weak_entity(), cx.weak_entity());
                    card.pad_dial(
                        "play-cards",
                        move |dir, _, cx| {
                            let by = if dir == crate::pad::Dir::Left { -1 } else { 1 };
                            turned
                                .update(cx, |this, cx| {
                                    let before = this.selected_game;
                                    this.step_selection(by, cx);
                                    this.selected_game != before
                                })
                                .unwrap_or_default()
                        },
                        Some(std::rc::Rc::new(move |_, cx| {
                            let enter = gpui::Keystroke {
                                key: "enter".into(),
                                ..Default::default()
                            };
                            let _ = pressed.update(cx, |this, cx| this.play_key(&enter, cx));
                        })),
                    )
                })
                // [...] on the selected card: its place in the dock, and a Sharp Library entry's own art.
                .children(selected_card.then(|| {
                    div()
                        .absolute()
                        .top(px(layout.scaled(8.0)))
                        .right(px(layout.scaled(8.0)))
                        .child(
                            div()
                                .id("dock-card-art-options")
                                .size(px(layout.scaled(30.0)))
                                .flex()
                                .items_center()
                                .justify_center()
                                .rounded(px(layout.scaled(7.0)))
                                .border_1()
                                .border_color(chrome_rim)
                                .bg(chrome_fill)
                                .when(glass, |control| {
                                    control.relative().rounded_full().child(
                                        crate::liquid_glass::mark(
                                            ("hero-control", 7usize),
                                            crate::liquid_glass::Glass::Control,
                                            999.0,
                                        ),
                                    )
                                })
                                .cursor_pointer()
                                .on_press(cx.listener(|this, _, _, cx| {
                                    cx.stop_propagation();
                                    let open = this.art_menu != Some(ArtMenuAnchor::Card);
                                    this.close_library_menus();
                                    this.art_menu = open.then_some(ArtMenuAnchor::Card);
                                    cx.notify();
                                }))
                                .child(control_icon(
                                    "icon-more.svg",
                                    layout.scaled(17.0),
                                    0xf0f0ee,
                                )),
                        )
                        .children(card_art_menu.take())
                }))
                .child(
                    div()
                        .absolute()
                        .top(px(layout.scaled(14.0)))
                        .right(px(layout.scaled(6.0)))
                        .bottom(px(layout.scaled(20.0)))
                        .left(px(layout.scaled(6.0)))
                        .rounded(px(layout.scaled(7.0)))
                        .shadow(vec![gpui::BoxShadow {
                            color: rgba(
                                theme.dock_glow() << 8 | if selected_card { 0x70 } else { 0x10 },
                            )
                            .into(),
                            offset: gpui::point(px(0.0), px(layout.scaled(16.0))),
                            blur_radius: px(layout.scaled(38.0)),
                            spread_radius: px(layout.scaled(9.0)),
                        }]),
                )
                .child(
                    div()
                        .absolute()
                        .top(px(0.0))
                        .right(px(0.0))
                        .bottom(px(layout.scaled(52.0)))
                        .left(px(0.0))
                        // the selected card's art on a frame of electric glass that turns with it
                        .when(glass && selected_card, |frame| {
                            frame.child(
                                div()
                                    .absolute()
                                    .top(px(-6.0))
                                    .left(px(-6.0))
                                    .right(px(-6.0))
                                    .bottom(px(-6.0))
                                    .child(crate::liquid_glass::mark_turned(
                                        "selected-card",
                                        crate::liquid_glass::Glass::Selected,
                                        layout.scaled(16.0),
                                        angle as f32,
                                    )),
                            )
                        })
                        .when(angle == 0, |frame| {
                            frame
                                .overflow_hidden()
                                .rounded(px(layout.scaled(7.0)))
                                .border_1()
                                .border_color(rgb(if selected_card { accent } else { 0x54595b }))
                                .bg(rgb(crate::page_palette::tc(0x242729)))
                                .shadow_lg()
                        })
                        .child(match card_art {
                            Some(art) => crate::artwork::art_img(
                                art,
                                if angle != 0 {
                                    ObjectFit::Contain
                                } else {
                                    ObjectFit::Cover
                                },
                            )
                            .w_full()
                            .h_full()
                            .when(angle != 0, |image| {
                                image
                                    .relative()
                                    .w(relative(1.4))
                                    .h(relative(630.0 / 486.0))
                                    .left(px(-card_width * 0.2))
                                    .top(px(-(card_height - layout.scaled(52.0)) * 72.0 / 486.0))
                            })
                            .into_any_element(),
                            None => div()
                                .size_full()
                                .flex()
                                .flex_col()
                                .items_center()
                                .justify_center()
                                .gap(px(layout.scaled(8.0)))
                                .p(px(layout.scaled(10.0)))
                                .child(
                                    img(asset_path("metalsharp-logo.png"))
                                        .size(px(card_width * 0.42))
                                        .object_fit(ObjectFit::Contain),
                                )
                                .child(
                                    div()
                                        .text_size(px(layout.scaled(11.0)))
                                        .text_center()
                                        .text_color(rgb(crate::page_palette::tc(0xd8dad9)))
                                        .child(card_game.name.clone()),
                                )
                                .into_any_element(),
                        })
                        .child(
                            div()
                                .absolute()
                                .top(px(0.0))
                                .right(px(0.0))
                                .bottom(px(0.0))
                                .left(px(0.0))
                                .bg(linear_gradient(
                                    180.0,
                                    linear_color_stop(
                                        rgba(if angle == 0 && gog_card {
                                            0x00000040
                                        } else {
                                            0x00000000
                                        }),
                                        0.0,
                                    ),
                                    linear_color_stop(
                                        rgba(match (angle == 0, gog_card) {
                                            (true, true) => 0x00000099,
                                            (true, false) => 0x00000066,
                                            (false, _) => 0x00000000,
                                        }),
                                        1.0,
                                    ),
                                )),
                        )
                        .child(if hovered || running || launching {
                            let action_game = card_game.clone();
                            div()
                                .id(("showcase-play-overlay", index))
                                .absolute()
                                .left(px(0.0))
                                .right(px(0.0))
                                .bottom(px(layout.scaled(16.0)))
                                .flex()
                                .justify_center()
                                .child(
                                    div()
                                        .id(("showcase-play", index))
                                        .h(px(layout.scaled(34.0)))
                                        .flex()
                                        .items_center()
                                        .gap(px(layout.scaled(7.0)))
                                        .px(px(layout.scaled(12.0)))
                                        .rounded(px(layout.scaled(6.0)))
                                        .border_1()
                                        .border_color(rgba(crate::page_palette::tca(0xffffff80)))
                                        .bg(rgb(if running { 0xa52d2d } else { 0xeee5d6 }))
                                        .text_size(px(layout.scaled(12.0)))
                                        .font_weight(FontWeight::BOLD)
                                        .text_color(rgb(if running { 0xffffff } else { 0x171819 }))
                                        .on_press(cx.listener(move |this, _, _, cx| {
                                            cx.stop_propagation();
                                            this.launch_game(action_game.clone(), cx);
                                        }))
                                        .child(if launching {
                                            crate::motion::spinner(
                                                ("showcase-play-loading", index),
                                                layout.scaled(13.0),
                                                0x171819,
                                                self.low_performance,
                                            )
                                        } else if running {
                                            "■".into_any_element()
                                        } else {
                                            "▶".into_any_element()
                                        })
                                        .child(if launching {
                                            t!("Loading…")
                                        } else if running {
                                            t!("Stop")
                                        } else {
                                            t!("Play")
                                        }),
                                )
                        } else {
                            div().id(("showcase-play-hidden", index)).h(px(0.0))
                        }),
                )
                .child(
                    div()
                        .absolute()
                        .left(px(0.0))
                        .right(px(0.0))
                        .bottom(px(0.0))
                        .flex()
                        .flex_col()
                        .items_center()
                        .gap(px(layout.scaled(7.0)))
                        .child(
                            div()
                                .w_full()
                                .truncate()
                                .text_center()
                                .text_size(px(layout.scaled(13.0)))
                                .font_weight(if selected_card {
                                    FontWeight::SEMIBOLD
                                } else {
                                    FontWeight::NORMAL
                                })
                                .text_color(rgb(if selected_card || glass {
                                    0xf4f6fa
                                } else {
                                    0xadb6c5
                                }))
                                .child(card_game.name.clone()),
                        )
                        .child(
                            div()
                                .w(px(layout.scaled(30.0)))
                                .h(px(layout.scaled(3.0)))
                                .rounded_full()
                                .bg(rgba(if selected_card { accent << 8 | 0xff } else { 0 })),
                        ),
                );
            cards = cards.child(card);
        }

        let can_scroll_back = dock_start > 0;
        let can_scroll_forward = dock_start + self.dock_slots < matches.len();
        let dock = div()
            .relative()
            .w_full()
            .flex_none()
            .px(px(layout.page_padding))
            .pt(px(layout.scaled(if layout.compact { 8.0 } else { 12.0 })))
            .when(glass, |dock| {
                // the shelf on a pane of glass from one edge of the page to the other (the sidebar's edge, when
                // that is open): a rim along its top, where it meets the art
                // it takes what height the hero leaves, so its bottom always meets the footer's top
                dock.flex_grow()
                    .flex_shrink_0()
                    .pb(px(layout.scaled(12.0)))
                    .border_t_1()
                    .border_color(chrome_rim)
                    .child(crate::liquid_glass::mark(
                        "library-shelf",
                        crate::liquid_glass::Glass::Shelf,
                        0.0,
                    ))
            })
            .child(
                div()
                    .w_full()
                    .max_w(px(layout.content_width))
                    .mx_auto()
                    .h(px(layout.scaled(if layout.compact { 28.0 } else { 32.0 })))
                    .flex()
                    .items_center()
                    .justify_between()
                    .child(
                        div()
                            .flex()
                            .items_center()
                            .gap(px(layout.scaled(10.0)))
                            .child(
                                div()
                                    .text_size(px(layout.scaled(17.0)))
                                    .font_weight(FontWeight::SEMIBOLD)
                                    .text_color(rgb(crate::page_palette::tc(0xf0f3f8)))
                                    .child(t!("Your library")),
                            )
                            .child(
                                div()
                                    .text_size(px(layout.scaled(12.0)))
                                    .text_color(rgb(if glass { 0xeef1f5 } else { 0x96a1b2 }))
                                    .child(if matches.len() == 1 {
                                        t!("1 game").to_owned()
                                    } else {
                                        t!("{0} games", matches.len())
                                    }),
                            ),
                    )
                    .child(
                        div()
                            .id("library-view-all")
                            .h_full()
                            .flex()
                            .items_center()
                            .text_size(px(layout.scaled(13.0)))
                            .text_color(rgb(crate::page_palette::tc(0xbfc8d7)))
                            .cursor_pointer()
                            .hover(|style| style.text_color(rgb(crate::page_palette::tc(0xffffff))))
                            .on_press(cx.listener(|this, _, _, cx| {
                                this.set_page_collection(true, cx);
                            }))
                            .child(t!("View collection  →")),
                    ),
            )
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(layout.scaled(10.0)))
                    .mx_auto()
                    .w_full()
                    .max_w(px(layout.content_width))
                    .relative()
                    // the arrows are drawn after the cards, so a tilted card never covers one
                    .child(div().flex_none().w(px(layout.scaled(46.0))))
                    .child(cards)
                    .child(
                        div()
                            .id("dock-previous")
                            .absolute()
                            .left_0()
                            .top_0()
                            .bottom_0()
                            .my_auto()
                            .w(px(layout.scaled(46.0)))
                            .h(px(layout.scaled(80.0)))
                            .flex()
                            .items_center()
                            .justify_center()
                            .flex_none()
                            .rounded(px(layout.scaled(8.0)))
                            .border_1()
                            .when(glass, |arrow| {
                                arrow.rounded_full().child(crate::liquid_glass::mark(
                                    ("dock-arrow", 0usize),
                                    crate::liquid_glass::Glass::Control,
                                    999.0,
                                ))
                            })
                            .border_color(if glass {
                                chrome_rim
                            } else {
                                rgb(accent).into()
                            })
                            .bg(if glass {
                                chrome_fill
                            } else {
                                rgb(crate::page_palette::tc(0x292d2f)).into()
                            })
                            .opacity(if can_scroll_back { 1.0 } else { 0.28 })
                            .text_size(px(layout.scaled(20.0)))
                            .text_color(rgb(crate::page_palette::tc(0xffffff)))
                            .cursor_pointer()
                            .on_press(cx.listener(|this, _, _, cx| {
                                this.scroll_dock(-1, cx);
                                cx.notify();
                            }))
                            .child(control_icon(
                                "icon-chevron-left.svg",
                                layout.scaled(22.0),
                                0xffffff,
                            )),
                    )
                    .child(
                        div()
                            .id("dock-next")
                            .w(px(layout.scaled(46.0)))
                            .h(px(layout.scaled(80.0)))
                            .flex()
                            .items_center()
                            .justify_center()
                            .flex_none()
                            .rounded(px(layout.scaled(8.0)))
                            .border_1()
                            .when(glass, |arrow| {
                                arrow
                                    .relative()
                                    .rounded_full()
                                    .child(crate::liquid_glass::mark(
                                        ("dock-arrow", 1usize),
                                        crate::liquid_glass::Glass::Control,
                                        999.0,
                                    ))
                            })
                            .border_color(if glass {
                                chrome_rim
                            } else {
                                rgb(accent).into()
                            })
                            .bg(if glass {
                                chrome_fill
                            } else {
                                rgb(crate::page_palette::tc(0x292d2f)).into()
                            })
                            .opacity(if can_scroll_forward { 1.0 } else { 0.28 })
                            .text_size(px(layout.scaled(20.0)))
                            .text_color(rgb(crate::page_palette::tc(0xffffff)))
                            .cursor_pointer()
                            .on_press(cx.listener(|this, _, _, cx| {
                                this.scroll_dock(1, cx);
                                cx.notify();
                            }))
                            .child(control_icon(
                                "icon-chevron-right.svg",
                                layout.scaled(22.0),
                                0xffffff,
                            )),
                    ),
            );

        // The art runs from the top of the window down behind the dock's
        // heading and fades out across the cards, so it frames the page
        // instead of stopping above the dock.
        let art_height = hero_height
            + layout.scaled(if layout.compact { 36.0 } else { 44.0 })
            + card_height * 0.55;
        let page_bg = self.theme.page_bg();
        let backdrop = div()
            .absolute()
            .top(px(0.0))
            .left(px(0.0))
            .right(px(0.0))
            .h(px(art_height))
            .overflow_hidden()
            .when(!glass, |backdrop| {
                backdrop.bg(rgb(crate::page_palette::tc(0x242629)))
            })
            .when(glass, |backdrop| {
                backdrop.child(crate::liquid_glass::hero(hero_art.clone()))
            })
            .children(hero_art.clone().filter(|_| !glass).map(|art| {
                // a new game's art fades in over the page
                crate::motion::fade(
                    crate::artwork::art_img(art, ObjectFit::Cover)
                        .absolute()
                        .top(px(0.0))
                        .left(px(0.0))
                        .size_full(),
                    ("hero-art-in", self.selected_game),
                    self.low_performance,
                )
            }))
            .child(
                div()
                    .absolute()
                    .left(px(0.0))
                    .right(px(0.0))
                    .bottom(px(0.0))
                    .h(px(art_height * 0.45))
                    .when(!glass, |fade| {
                        fade.bg(linear_gradient(
                            180.0,
                            linear_color_stop(rgba(page_bg << 8), 0.0),
                            linear_color_stop(rgb(page_bg), 1.0),
                        ))
                    }),
            );

        let focus = self
            .play_focus
            .get_or_insert_with(|| cx.focus_handle())
            .clone();
        div()
            .id("library-play-scroll")
            .relative()
            .flex_1()
            .min_h_0()
            .scrolls()
            .when(!glass, |page| page.bg(rgb(page_bg)))
            .flex()
            .flex_col()
            .track_focus(&focus)
            .on_mouse_down(
                gpui::MouseButton::Left,
                cx.listener(|this, _, window, _| {
                    if let Some(focus) = &this.play_focus {
                        window.focus(focus);
                    }
                }),
            )
            .on_key_down(cx.listener(|this, event: &gpui::KeyDownEvent, window, cx| {
                // Only while the Play view itself has focus: a text field keeps its keys.
                if this
                    .play_focus
                    .as_ref()
                    .is_some_and(|f| f.is_focused(window))
                    && this.play_key(&event.keystroke, cx)
                {
                    cx.stop_propagation();
                }
            }))
            .child(backdrop)
            .child(hero)
            .child(dock)
    }

    /// A prompt or menu over the Play view has the keyboard's attention instead of the cards.
    fn play_keys_blocked(&self) -> bool {
        self.game_settings_open
            || self.settings_open
            || self.streaming_open
            || self.game_uninstall_prompt.is_some()
            || self.drive_prompt.is_some()
            || self.uninstall_prompt.is_some()
            || self.runtime_switch.is_some()
            || self.steamcmd_modal.is_some()
    }

    /// Arrow keys or WASD on the Play view: Left/Right (A/D) step between cards, Up/Down (W/S) a dock's
    /// worth of cards, Home/End to the ends, Enter plays the selected game and Escape closes menus.
    /// True when the key was used.
    fn play_key(&mut self, keystroke: &gpui::Keystroke, cx: &mut Context<Self>) -> bool {
        let modifiers = keystroke.modifiers;
        if modifiers.platform || modifiers.control || modifiers.alt || modifiers.function {
            return false;
        }
        if keystroke.key == "escape" {
            self.close_library_menus();
            cx.notify();
            return true;
        }
        if self.play_keys_blocked() {
            return false;
        }
        if modifiers.shift {
            let delta = match keystroke.key.as_str() {
                "left" | "a" => -1,
                "right" | "d" => 1,
                _ => return false,
            };
            self.move_card(delta, cx);
            return true;
        }
        let page = self.dock_slots as isize;
        let step = match keystroke.key.as_str() {
            "left" | "a" => -1,
            "right" | "d" => 1,
            "up" | "w" => -page,
            "down" | "s" => page,
            "home" => isize::MIN / 2,
            "end" => isize::MAX / 2,
            "enter" => {
                let Some(game) = self.featured_game() else {
                    return false;
                };
                // Enter only starts a game; Stop stays on the button.
                if !self.is_running(game.appid) {
                    self.close_library_menus();
                    self.launch_game(game, cx);
                    cx.notify();
                }
                return true;
            }
            _ => return false,
        };
        self.step_selection(step, cx);
        true
    }

    /// Where the featured card can move: (left, right), among the cards the search shows.
    fn card_moves(&self) -> (bool, bool) {
        let matches = self.matching_games();
        let Some(game) = self.featured_game() else {
            return (false, false);
        };
        match matches
            .iter()
            .position(|index| self.games[*index].key() == game.key())
        {
            Some(position) => (position > 0, position + 1 < matches.len()),
            None => (false, false),
        }
    }

    /// Move the featured card one place left (-1) or right (1) among the cards the search shows. The
    /// page then keeps its own order (gpui-ui-state.json's cardOrder) until Reset order.
    fn move_card(&mut self, delta: isize, cx: &mut Context<Self>) {
        let Some(game) = self.featured_game() else {
            return;
        };
        let matches = self.matching_games();
        let Some(position) = matches
            .iter()
            .position(|index| self.games[*index].key() == game.key())
        else {
            return;
        };
        let target = position as isize + delta;
        if target < 0 || target as usize >= matches.len() {
            return;
        }
        let (from, to) = (matches[position], matches[target as usize]);
        let mut order: Vec<u64> = self.games.iter().map(|game| game.appid).collect();
        order.swap(from, to);
        self.live
            .card_order
            .insert(self.page.storage_id().to_owned(), order);
        self.selected_game = from;
        self.rebuild_display_games(cx);
        self.select_game(self.selected_game, cx);
        self.save_ui_state(cx);
        cx.notify();
    }

    /// Back to the page's usual order: the most recently played or downloaded first.
    fn reset_card_order(&mut self, cx: &mut Context<Self>) {
        if self
            .live
            .card_order
            .remove(self.page.storage_id())
            .is_none()
        {
            return;
        }
        self.rebuild_display_games(cx);
        self.select_game(self.selected_game, cx);
        self.save_ui_state(cx);
        cx.notify();
    }

    /// The game the hero shows: the selection, or the first search match when the search hides it.
    fn featured_game(&self) -> Option<LibGame> {
        let matches = self.matching_games();
        let index = if matches.contains(&self.selected_game) {
            self.selected_game
        } else {
            *matches.first()?
        };
        self.games.get(index).cloned()
    }

    /// Move the selection `delta` cards along the search's matches, stopping at either end.
    fn step_selection(&mut self, delta: isize, cx: &mut Context<Self>) {
        let matches = self.matching_games();
        if matches.is_empty() {
            return;
        }
        let position = matches
            .iter()
            .position(|index| *index == self.selected_game)
            .unwrap_or(0) as isize;
        let next = position
            .saturating_add(delta)
            .clamp(0, matches.len() as isize - 1) as usize;
        if matches[next] != self.selected_game {
            self.select_game(matches[next], cx);
            cx.notify();
        }
    }

    fn matching_games(&self) -> Vec<usize> {
        let query = self.search_query.trim().to_lowercase();
        if query.is_empty() {
            return (0..self.games.len()).collect();
        }
        self.games
            .iter()
            .enumerate()
            .filter_map(|(index, game)| {
                let developer = if game.page() == LibraryPage::Steam {
                    "MetalSharp library"
                } else {
                    game.page().label()
                };
                let tag = if game.page() != LibraryPage::Steam {
                    game.page().label().to_owned()
                } else {
                    crate::variant::is_fex()
                        .then(|| crate::variant::fex_pipeline_label(game.launch_method()))
                        .flatten()
                        .map(str::to_owned)
                        .or_else(|| game.launch_method_name.clone())
                        .unwrap_or_else(|| "Installed".into())
                };
                let state = if game.state.as_deref() == Some("installed") {
                    "Ready to play".to_owned()
                } else {
                    game.state.clone().unwrap_or_default()
                };
                [game.name.as_str(), developer, tag.as_str(), state.as_str()]
                    .iter()
                    .any(|value| value.to_lowercase().contains(&query))
                    .then_some(index)
            })
            .collect()
    }

    fn select_game(&mut self, index: usize, cx: &mut Context<Self>) {
        if index != self.selected_game {
            self.game_settings_tab = GameSettingsTab::Graphics;
            self.hud_metrics_open = false;
        }
        self.selected_game = index.min(self.games.len().saturating_sub(1));
        let matches = self.matching_games();
        if let Some(position) = matches.iter().position(|game| *game == self.selected_game) {
            if position < self.dock_start {
                self.dock_start = position;
            } else if position >= self.dock_start + self.dock_slots {
                self.dock_start = position + 1 - self.dock_slots;
            }
        }
        self.dock_start = self
            .dock_start
            .min(matches.len().saturating_sub(self.dock_slots));
        self.hovered_card = None;
        self.close_library_menus();
        self.on_featured_changed(cx);
    }

    fn scroll_dock(&mut self, direction: i32, cx: &mut Context<Self>) {
        let matches = self.matching_games();
        let last_start = matches.len().saturating_sub(self.dock_slots);
        let next_start = if direction > 0 {
            (self.dock_start + 1).min(last_start)
        } else {
            self.dock_start.saturating_sub(1)
        };
        if next_start == self.dock_start {
            return;
        }
        self.dock_start = next_start;
        let position = matches
            .iter()
            .position(|index| *index == self.selected_game)
            .unwrap_or(next_start);
        let next_position = if direction > 0 {
            position + 1
        } else {
            position.saturating_sub(1)
        };
        let next_position = next_position.clamp(next_start, next_start + self.dock_slots - 1);
        self.select_game(matches[next_position], cx);
    }

    pub(crate) fn open_settings_preview(
        &mut self,
        window: &mut gpui::Window,
        cx: &mut Context<Self>,
    ) {
        self.close_library_menus();
        self.streaming_open = false;
        if self.settings_preview.is_none() {
            let settings = cx.new(|cx| {
                let mut settings = crate::settings_preview::SettingsPreview::new();
                settings.attach_live(cx);
                settings
            });
            cx.subscribe_in(&settings, window, |this, _, event, window, cx| {
                use crate::settings_preview::SettingsPreviewEvent as E;
                match event {
                    E::Close => this.settings_open = false,
                    E::ReopenSetup => {
                        this.settings_open = false;
                        if this.live.enabled {
                            this.open_setup(true, cx);
                        } else {
                            this.show_setup = true;
                            this.step = 0;
                        }
                    }
                    E::LanguageChanged(code) => this.change_language(code, cx),
                    E::WhatsNew => this.open_whats_new(cx),
                    E::StartUpdate => this.open_update(cx),
                    E::SwitchBuild => this.open_switch(cx),
                    E::UpdateStatus(status) => this.live.update_status = Some(status.clone()),
                    // the active runtime went: the backend restarts on the other one, as after a switch
                    E::RuntimeUninstalled { restart } => {
                        if *restart {
                            this.restart_backend_after_runtime_change(cx);
                        }
                    }
                    E::SteamApiKeySaved(key, library) => {
                        this.live.steam_api_key = Some(key.clone());
                        match library {
                            Some(games) => {
                                this.live.library = games.clone();
                                this.live.installed_count =
                                    games.iter().filter(|g| g.installed).count();
                                this.rebuild_display_games(cx);
                            }
                            None => this.load_library(false, cx),
                        }
                    }
                    E::ReloadLibrary => this.load_library(false, cx),
                    E::RefreshLaunchers => this.refresh_steam_status(cx),
                    E::DeveloperMode(value) => {
                        this.developer_mode = *value;
                        this.save_ui_state(cx);
                    }
                    E::LowPerformance(value) => {
                        this.low_performance = *value;
                        this.save_ui_state(cx);
                    }
                    E::ShowHiddenGames(value) => this.set_show_hidden_games(*value, cx),
                    E::LiquidGlass(value) => {
                        this.liquid_glass = *value;
                        this.save_ui_state(cx);
                        cx.notify();
                    }
                    E::GlassTransparency(value) => {
                        this.glass_transparency = (*value).min(100);
                        this.save_ui_state(cx);
                        cx.notify();
                    }
                    E::DiscordPresence(value) => {
                        this.discord_presence = *value;
                        this.save_ui_state(cx);
                        this.update_discord();
                    }
                    E::LibraryLayout(grid) => {
                        this.library_grid = *grid;
                        // The library behind Settings switches now too.
                        if matches!(this.active_tab, LibraryTab::Play | LibraryTab::Collection) {
                            this.active_tab = this.home_tab();
                        }
                        this.save_ui_state(cx);
                    }
                    E::WindowSize(preset) => {
                        this.window_size = *preset;
                        preset.apply(window, cx);
                        this.save_ui_state(cx);
                    }
                    E::DeviceName(name) => this.live.device_name = name.clone(),
                    E::BackendRestarted => {
                        this.check_backend(cx);
                    }
                    E::MoveData(target) => this.start_data_move(target.clone(), cx),
                }
                cx.notify();
            })
            .detach();
            self.settings_preview = Some(settings);
        }
        let palette = self.palette();
        let language = self.selected_language;
        let app_state = self.settings_app_state();
        self.settings_preview
            .as_ref()
            .unwrap()
            .update(cx, |settings, cx| {
                settings.palette = palette;
                settings.language = language;
                settings.sync_app_state(app_state);
                settings.open(window, cx);
            });
        self.settings_open = true;
        cx.notify();
    }

    fn settings_app_state(&self) -> crate::settings_preview::AppState {
        crate::settings_preview::AppState {
            live: self.live.enabled,
            steam_api_key: self.live.steam_api_key.clone(),
            device_name: self.live.device_name.clone(),
            wine_steam_installed: self.live.wine_steam_installed,
            wine_steam_running: self.live.wine_steam_running,
            mac_steam_installed: self.live.mac_steam_installed,
            mac_steam_running: self.live.mac_steam_running,
            backend_connected: self.live.backend_connected,
            backend_version: self.live.backend_version.clone(),
            update_status: self.live.update_status.clone(),
            update_downloading: self.live.update_downloading,
            update_progress: self.live.update_progress,
            update_message: self.live.update_message.clone(),
            developer_mode: self.developer_mode,
            low_performance: self.low_performance,
            show_hidden_games: self.show_hidden_games,
            hidden_games: self.live.hidden_games.len(),
            liquid_glass: self.liquid_glass,
            liquid_glass_available: game_settings_impl::macos_major() >= 26,
            glass_transparency: self.glass_transparency,
            discord_presence: self.discord_presence,
            library_grid: self.library_grid,
            window_size: self.window_size,
        }
    }

    /// The library tab the app opens on, from Settings' Library Layout.
    fn home_tab(&self) -> LibraryTab {
        match self.page {
            LibraryPage::Logs => LibraryTab::Logs,
            LibraryPage::Steam if self.library_grid => LibraryTab::Collection,
            _ => LibraryTab::Play,
        }
    }

    /// Card and hero art choices for a Sharp Library entry, plus its
    /// Collection settings.
    fn render_art_menu(
        &self,
        game: &LibGame,
        layout: LibraryLayout,
        cx: &mut Context<Self>,
    ) -> gpui::Div {
        let theme = self.theme;
        let text = theme.control_text();
        let custom = game
            .art_key
            .as_ref()
            .is_some_and(|key| self.live.custom_art.contains_key(key));
        let item = |id: &'static str, label: &'static str| {
            div()
                .id(id)
                .h(px(30.0))
                .flex()
                .items_center()
                .px(px(layout.scaled(10.0)))
                .rounded(px(5.0))
                .text_size(px(layout.scaled(12.5)))
                .text_color(rgb(text))
                .cursor_pointer()
                .hover(move |style| style.bg(rgb(theme.menu_hover())))
                .child(label)
        };
        let (card_game, hero_game, reset_game) = (game.clone(), game.clone(), game.clone());
        let art = game.art_key.is_some();
        let uninstall_game = self.can_uninstall(&game).then(|| game.clone());
        let uninstall_label = if game.source.as_deref() == Some("windows") {
            t!("Remove from Library…")
        } else {
            t!("Uninstall…")
        };
        let (left, right) = self.card_moves();
        let ordered = self.live.card_order.contains_key(self.page.storage_id());
        let order_item = |id: &'static str, label: &'static str, enabled: bool| {
            item(id, label).opacity(if enabled { 1.0 } else { 0.4 })
        };
        div()
            .absolute()
            .top(px(layout.scaled(48.0)))
            .left(px(0.0))
            .min_w(px(layout.scaled(190.0)))
            .flex()
            .flex_col()
            .gap(px(2.0))
            .rounded(px(layout.scaled(8.0)))
            .border_1()
            .border_color(rgba(theme.page_palette().control_border))
            .bg(self.menu_fill())
            .children(self.menu_glass("art-menu"))
            .shadow_lg()
            .p(px(5.0))
            .pad_panel_closed_by(cx.listener(|this, _, _, cx| {
                this.art_menu = None;
                cx.notify();
            }))
            .children(art.then(|| {
                item("art-menu-card", t!("Set card art…")).on_press(cx.listener(
                    move |this, _, _, cx| {
                        this.art_menu = None;
                        this.pick_custom_art(card_game.clone(), false, cx);
                    },
                ))
            }))
            .children(art.then(|| {
                item("art-menu-hero", t!("Set hero art…")).on_press(cx.listener(
                    move |this, _, _, cx| {
                        this.art_menu = None;
                        this.pick_custom_art(hero_game.clone(), true, cx);
                    },
                ))
            }))
            .children(custom.then(|| {
                item("art-menu-reset", t!("Use original art")).on_press(cx.listener(
                    move |this, _, _, cx| {
                        this.art_menu = None;
                        this.reset_custom_art(&reset_game, cx);
                    },
                ))
            }))
            .children(art.then(|| {
                item("art-menu-collection", t!("Settings in Collection…")).on_press(cx.listener(
                    |this, _, _, cx| {
                        this.art_menu = None;
                        this.set_page_collection(true, cx);
                    },
                ))
            }))
            .children(uninstall_game.map(|game| {
                item("art-menu-uninstall", uninstall_label).on_press(cx.listener(
                    move |this, _, _, cx| {
                        this.art_menu = None;
                        this.game_uninstall_prompt = Some(game.clone());
                        cx.notify();
                    },
                ))
            }))
            .child(
                order_item("art-menu-move-left", t!("Move left"), left).on_press(cx.listener(
                    move |this, _, _, cx| {
                        if left {
                            this.move_card(-1, cx);
                        }
                    },
                )),
            )
            .child(
                order_item("art-menu-move-right", t!("Move right"), right).on_press(cx.listener(
                    move |this, _, _, cx| {
                        if right {
                            this.move_card(1, cx);
                        }
                    },
                )),
            )
            .children(ordered.then(|| {
                item("art-menu-reset-order", t!("Reset order")).on_press(cx.listener(
                    |this, _, _, cx| {
                        this.art_menu = None;
                        this.reset_card_order(cx);
                    },
                ))
            }))
    }

    /// Whether `game` can leave MetalSharp from its art menu or its settings' Uninstall tab: an installed GOG
    /// or Game Jolt game, or a Windows program, which (with Game Jolt games) leaves only once it is not running
    /// (#809).
    pub(super) fn can_uninstall(&self, game: &LibGame) -> bool {
        let windows_program = matches!(
            game.page(),
            LibraryPage::WindowsPrograms | LibraryPage::GameJolt
        );
        matches!(
            game.page(),
            LibraryPage::Gog | LibraryPage::WindowsPrograms | LibraryPage::GameJolt
        ) && game.installed
            && !game.needs_install
            && game.external_id.is_some()
            && !(windows_program && self.is_running(game.appid))
    }

    /// "Uninstall <game>?" for a GOG or Game Jolt game, or "Remove <program> from the library?" for a Windows
    /// program, centred over the window.
    fn render_game_uninstall_prompt(
        &self,
        viewport: gpui::Size<gpui::Pixels>,
        cx: &mut Context<Self>,
    ) -> Option<gpui::Stateful<gpui::Div>> {
        let game = self.game_uninstall_prompt.clone()?;
        let layout = LibraryLayout::for_viewport(viewport.width.into(), viewport.height.into());
        let theme = self.theme;
        let text_color = theme.control_text();
        let (title, keeps, action) = match game.source.as_deref() {
            Some("windows") => (
                t!("Remove {0} from the library?", game.name),
                t!(
                    "MetalSharp stops listing it. Its files and the Windows Programs prefix (saves and settings) stay on disk."
                ),
                t!("Remove"),
            ),
            Some("gamejolt") => (
                t!("Uninstall {0}?", game.name),
                t!("This removes its Game Jolt folder and cannot be undone."),
                t!("Uninstall"),
            ),
            _ => (
                t!("Uninstall {0}?", game.name),
                t!(
                    "Only the game's folder is deleted. The GOG prefix (saves and settings) and your GOG library stay."
                ),
                t!("Uninstall"),
            ),
        };
        let button = |id: &'static str, label: &'static str, primary: bool| {
            div()
                .id(id)
                .px(px(layout.scaled(14.0)))
                .py(px(layout.scaled(7.0)))
                .rounded(px(layout.scaled(7.0)))
                .text_size(px(layout.scaled(13.0)))
                .when(primary, |b| {
                    b.bg(rgb(crate::page_palette::tc(0xb3261e)))
                        .text_color(rgb(crate::page_palette::tc(0xffffff)))
                })
                .when(!primary, |b| b.text_color(rgb(text_color)))
                .cursor_pointer()
                .hover(move |style| {
                    if primary {
                        style.bg(rgb(crate::page_palette::tc(0xc9372c)))
                    } else {
                        style.bg(rgb(theme.menu_hover()))
                    }
                })
                .child(label)
        };
        let confirm = game.clone();
        let panel =
            div()
                .id("game-uninstall-prompt")
                .pad_panel_closed_by(cx.listener(|this, _, _, cx| {
                    this.game_uninstall_prompt = None;
                    cx.notify();
                }))
                .w(px(layout.scaled(440.0)))
                .flex()
                .flex_col()
                .gap(px(layout.scaled(14.0)))
                .p(px(layout.scaled(22.0)))
                .rounded(px(layout.scaled(12.0)))
                .border_1()
                .border_color(rgba(theme.page_palette().control_border))
                .bg(rgb(theme.menu_bg()))
                .shadow_lg()
                .child(
                    div()
                        .text_size(px(layout.scaled(18.0)))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(rgb(text_color))
                        .child(title),
                )
                .child(
                    div()
                        .text_size(px(layout.scaled(12.5)))
                        .line_height(px(layout.scaled(18.0)))
                        .text_color(rgb(crate::page_palette::tc(0xaeb3b2)))
                        .child(keeps),
                )
                .child(
                    div()
                        .flex()
                        .justify_end()
                        .gap(px(layout.scaled(8.0)))
                        .child(
                            button("game-uninstall-cancel", t!("Cancel"), false).on_press(
                                cx.listener(|this, _, _, cx| {
                                    this.game_uninstall_prompt = None;
                                    cx.notify();
                                }),
                            ),
                        )
                        .child(button("game-uninstall-confirm", action, true).on_press(
                            cx.listener(move |this, _, _, cx| {
                                this.game_uninstall_prompt = None;
                                let (Some(id), Some(sharp)) =
                                    (confirm.external_id.clone(), this.sharp_preview.clone())
                                else {
                                    return;
                                };
                                let source = confirm.source.clone().unwrap_or_default();
                                let title = confirm.name.clone();
                                sharp.update(cx, |sharp, cx| {
                                    sharp.deck_uninstall(&source, &id, title, cx)
                                });
                                cx.notify();
                            }),
                        )),
                );
        Some(
            div()
                .id("game-uninstall-scrim")
                .absolute()
                .top(px(0.0))
                .left(px(0.0))
                .size_full()
                .flex()
                .items_center()
                .justify_center()
                .occlude()
                .child(
                    div()
                        .id("game-uninstall-backdrop")
                        .absolute()
                        .top(px(0.0))
                        .left(px(0.0))
                        .size_full()
                        .bg(rgba(crate::page_palette::tca(0x000000a0)))
                        .on_click(cx.listener(|this, _, _, cx| {
                            this.game_uninstall_prompt = None;
                            cx.notify();
                        })),
                )
                .child(panel),
        )
    }

    fn close_library_menus(&mut self) {
        self.theme_menu_open = false;
        self.language_menu_open = false;
        self.steam_options_open = false;
        self.settings_open = false;
        self.game_settings_open = false;
        self.art_menu = None;
        self.pipeline_menu_open = false;
        self.collection_menu = None;
    }

    fn render_pipeline_menu(
        &self,
        game: &LibGame,
        cx: &mut Context<Self>,
    ) -> gpui::Stateful<gpui::Div> {
        let mut menu = div()
            .id("pipeline-menu")
            .pad_panel_closed_by(cx.listener(|this, _, _, cx| {
                this.pipeline_menu_open = false;
                cx.notify();
            }))
            .absolute()
            .top(px(50.0))
            .right(px(0.0))
            .w(px(166.0))
            .flex()
            .flex_col()
            .gap(px(3.0))
            .p(px(6.0))
            .rounded(px(8.0))
            .border_1()
            .border_color(rgb(self.theme.button_border()))
            .bg(self.overlay_menu_fill())
            .children(self.menu_glass("pipeline-menu"))
            .shadow_lg()
            .text_size(px(12.0))
            .text_color(rgb(self.theme.control_text()));
        for (index, (id, label)) in library_model::game_pipeline_options(game)
            .into_iter()
            .enumerate()
        {
            let active = self.live.selected_pipeline == id;
            let game = game.clone();
            menu = menu.child(
                div()
                    .id(("pipeline-option", index))
                    .h(px(32.0))
                    .px(px(9.0))
                    .flex()
                    .items_center()
                    .justify_between()
                    .rounded(px(5.0))
                    .bg(self.menu_item_fill(active))
                    .cursor_pointer()
                    .hover({
                        let fill = self.menu_item_fill(true);
                        move |style| style.bg(fill)
                    })
                    .child(label)
                    .child(if active { "✓" } else { "" })
                    .on_press(cx.listener(move |this, _, _, cx| {
                        this.pipeline_menu_open = false;
                        if this.live.enabled {
                            this.save_pipeline(game.clone(), id.clone(), false, cx);
                        } else {
                            this.live.selected_pipeline = id.clone();
                        }
                        cx.notify();
                    })),
            );
        }
        menu
    }

    // The game settings popup: crate::ui_game_settings.

    /// A GOG, Windows Programs or Game Jolt Collection card's gear (#833): select the game in the page's
    /// list, as the Steam Collection grid's gear does, and open its settings over the Collection view.
    fn open_deck_game_settings(&mut self, source: &str, id: &str, cx: &mut Context<Self>) {
        // the deck mirrors the Sharp Library when it changes; a card can be newer than this page's list
        if let Some(sharp) = self.sharp_preview.clone() {
            self.sync_deck_games(sharp, cx);
        }
        let Some(index) = deck_game_index(&self.games, source, id) else {
            return;
        };
        self.select_game(index, cx);
        self.open_game_settings(cx);
        self.load_game_tuning(cx);
        cx.notify();
    }

    /// Open the selected game's settings; a Windows program or Game Jolt game gets its Name (and a
    /// program its Launch arguments) as fields filled with what is saved.
    fn open_game_settings(&mut self, cx: &mut Context<Self>) {
        self.game_settings_open = true;
        self.hud_metrics_open = false;
        self.headset_menu_open = false;
        self.vr_setup_open = false;
        self.game_settings_tab = if self.live.selected_pipeline == "metalvr" {
            self.load_vr_headset(cx);
            GameSettingsTab::Headset
        } else {
            GameSettingsTab::Graphics
        };
        self.sharp_setting_inputs = None;
        self.fill_resolution_input(cx);
        let Some(game) = self.games.get(self.selected_game).cloned() else {
            return;
        };
        if !matches!(game.source.as_deref(), Some("windows" | "gamejolt")) {
            return;
        }
        let text_color = self.theme.control_text();
        let field = |content: String, placeholder: &'static str, cx: &mut Context<Self>| {
            cx.new(|cx| {
                let mut input = crate::search_input::SearchInput::new(cx);
                input.content = content.into();
                input.placeholder = placeholder.into();
                input.text_color = text_color;
                input.font_size = 12.0;
                input
            })
        };
        let args = game
            .sharp_settings
            .as_ref()
            .map(|settings| library_model::format_launch_args(&settings.launch_args))
            .unwrap_or_default();
        self.sharp_setting_inputs = Some(SharpSettingInputs {
            key: game.key(),
            name: field(game.name.clone(), t!("Name"), cx),
            args: field(args, "-windowed \"-path C:\\Games\"", cx),
        });
    }

    /// The selected game, its Sharp Library source and id, and the Sharp Library view, for its settings.
    fn sharp_settings_target(
        &self,
    ) -> Option<(
        LibGame,
        String,
        String,
        gpui::Entity<crate::sharp_preview::SharpPreview>,
    )> {
        let game = self.games.get(self.selected_game)?.clone();
        let source = game.source.clone()?;
        let id = game.external_id.clone()?;
        Some((game, source, id, self.sharp_preview.clone()?))
    }

    fn save_sharp_name(&mut self, cx: &mut Context<Self>) {
        let Some((game, source, id, sharp)) = self.sharp_settings_target() else {
            return;
        };
        let Some(inputs) = self
            .sharp_setting_inputs
            .as_ref()
            .filter(|inputs| inputs.key == game.key())
        else {
            return;
        };
        let name = inputs.name.read(cx).content.trim().to_owned();
        if name == game.name {
            return;
        }
        sharp.update(cx, |sharp, cx| sharp.deck_rename(&source, &id, name, cx));
    }

    /// The resolution games start in, as the selected game's settings show it: a Windows program's own (None when it
    /// keeps the shared one), or the shared one.
    fn shown_resolution(&self) -> Option<&str> {
        match self
            .games
            .get(self.selected_game)
            .and_then(|game| game.sharp_settings.as_ref())
        {
            Some(settings) => settings.game_resolution.as_deref(),
            None => Some(&self.live.game_resolution),
        }
    }

    /// The custom resolution field shows the saved one, and is empty while one of the choices is.
    fn fill_resolution_input(&mut self, cx: &mut Context<Self>) {
        let value = self
            .shown_resolution()
            .filter(|value| !RESOLUTIONS.iter().any(|(_, choice)| choice == value))
            .unwrap_or_default()
            .to_owned();
        self.show_resolution(value, cx);
    }

    fn show_resolution(&self, value: String, cx: &mut Context<Self>) {
        if let Some(input) = &self.resolution_input {
            input.update(cx, |input, cx| {
                if input.content.as_ref() != value {
                    input.clear(cx);
                    input.content = value.into();
                }
            });
        }
    }

    /// Saves the size typed in the custom resolution field: the Windows program's own, or the shared one.
    fn save_custom_resolution(&mut self, cx: &mut Context<Self>) {
        let Some(input) = self.resolution_input.clone() else {
            return;
        };
        let Some(size) = library_model::parse_resolution(&input.read(cx).content) else {
            crate::toast::error(
                cx,
                t!("Type a width and a height, such as 1600x900 (320x200 to 16384x16384)"),
            );
            return;
        };
        self.show_resolution(size.clone(), cx);
        if self
            .games
            .get(self.selected_game)
            .is_some_and(|game| game.sharp_settings.is_some())
        {
            self.set_sharp_preference("game_resolution", Some(size), cx);
        } else {
            self.set_shared_display("gameResolution", size, cx);
        }
    }

    fn save_sharp_launch_args(&mut self, cx: &mut Context<Self>) {
        let Some((game, _, id, sharp)) = self.sharp_settings_target() else {
            return;
        };
        let Some(inputs) = self
            .sharp_setting_inputs
            .as_ref()
            .filter(|inputs| inputs.key == game.key())
        else {
            return;
        };
        let args = library_model::parse_launch_args(&inputs.args.read(cx).content);
        sharp.update(cx, |sharp, cx| sharp.deck_set_launch_args(&id, args, cx));
    }

    fn set_sharp_preference(
        &mut self,
        key: &'static str,
        value: Option<String>,
        cx: &mut Context<Self>,
    ) {
        let Some((_, _, id, sharp)) = self.sharp_settings_target() else {
            return;
        };
        sharp.update(cx, |sharp, cx| {
            sharp.deck_set_preference(&id, key, value, cx)
        });
    }

    fn render_collection_menu(
        &self,
        game: &LibGame,
        cx: &mut Context<Self>,
    ) -> gpui::Stateful<gpui::Div> {
        let current = library_model::effective_pipeline(game);
        let mut menu = div()
            .id(("collection-pipeline-menu", game.appid as usize))
            .pad_panel_closed_by(cx.listener(|this, _, _, cx| {
                this.collection_menu = None;
                cx.notify();
            }))
            .absolute()
            .bottom(px(30.0))
            .left(px(0.0))
            .w(px(150.0))
            .flex()
            .flex_col()
            .gap(px(2.0))
            .p(px(5.0))
            .rounded(px(7.0))
            .border_1()
            .border_color(rgb(self.theme.button_border()))
            .bg(self.menu_fill())
            .children(self.menu_glass("collection-menu"))
            .shadow_lg()
            .text_size(px(11.5))
            .text_color(rgb(self.theme.control_text()));
        for (index, (id, label)) in library_model::game_pipeline_options(game)
            .into_iter()
            .enumerate()
        {
            let active = current == id;
            let game = game.clone();
            menu = menu.child(
                div()
                    .id(("collection-pipeline-option", index))
                    .h(px(28.0))
                    .px(px(8.0))
                    .flex()
                    .items_center()
                    .justify_between()
                    .rounded(px(5.0))
                    .bg(self.menu_item_fill(active))
                    .cursor_pointer()
                    .hover({
                        let fill = self.menu_item_fill(true);
                        move |style| style.bg(fill)
                    })
                    .child(label)
                    .child(if active { "✓" } else { "" })
                    .on_press(cx.listener(move |this, _, _, cx| {
                        cx.stop_propagation();
                        this.collection_menu = None;
                        this.save_pipeline(game.clone(), id.clone(), true, cx);
                        cx.notify();
                    })),
            );
        }
        menu
    }

    fn render_collection_tabs(&self, uninstalled_view: bool, cx: &mut Context<Self>) -> gpui::Div {
        let installed = self.live.installed_count;
        let uninstalled = self
            .live
            .library
            .iter()
            .filter(|g| !g.installed && g.page() == LibraryPage::Steam && g.appid != 0)
            .filter(|g| !self.is_hidden(g))
            .count();
        let tab = |id: &'static str, label: String, selected: bool| {
            div()
                .id(id)
                .h(px(32.0))
                .px(px(14.0))
                .flex()
                .items_center()
                .rounded(px(7.0))
                .border_1()
                .border_color(rgba(if selected { 0xefe7d6ff } else { 0xe7eaec3b }))
                .bg(rgb(if selected { 0xefe7d6 } else { 0x1f2325 }))
                .text_size(px(12.5))
                .font_weight(FontWeight::SEMIBOLD)
                .text_color(rgb(if selected { 0x14161a } else { 0xe1e3e2 }))
                .cursor_pointer()
                .child(label)
        };
        div()
            .mt(px(18.0))
            .flex()
            .gap(px(8.0))
            .child(
                tab(
                    "collection-tab-installed",
                    t!("Installed  {0}", installed),
                    !uninstalled_view,
                )
                .on_press(cx.listener(|this, _, _, cx| {
                    this.collection_view = CollectionView::Installed;
                    cx.notify();
                })),
            )
            .child(
                tab(
                    "collection-tab-uninstalled",
                    t!("Uninstalled  {0}", uninstalled),
                    uninstalled_view,
                )
                .on_press(cx.listener(|this, _, _, cx| this.show_uninstalled(cx))),
            )
    }

    fn render_library_collection(
        &mut self,
        viewport: gpui::Size<gpui::Pixels>,
        cx: &mut Context<Self>,
    ) -> gpui::Stateful<gpui::Div> {
        let layout = LibraryLayout::for_viewport(viewport.width.into(), viewport.height.into());
        let card_width = layout.collection_card_width;
        let theme = self.theme;
        let accent = theme.accent();
        let control_bg = theme.control_bg();
        let mut grid = div()
            .w_full()
            .min_w_0()
            .flex_none()
            .flex()
            .flex_wrap()
            .gap(px(layout.collection_gap))
            .max_w(px(layout.collection_columns as f32 * card_width
                + (layout.collection_columns - 1) as f32
                    * layout.collection_gap))
            .mx_auto();
        let shown = Some((self.page, self.collection_view));
        if self.collection_scroll_for != shown {
            self.collection_scroll_for = shown;
            self.collection_scroll
                .set_offset(gpui::point(px(0.0), px(0.0)));
        }
        let uninstalled_view =
            self.live.enabled && self.collection_view == CollectionView::Uninstalled;
        let matches = if uninstalled_view {
            Vec::new()
        } else {
            self.matching_games()
        };
        let uninstalled = if uninstalled_view {
            self.uninstalled_games()
        } else {
            Vec::new()
        };

        // The last child is the grid, after the variable-height heading. Keep a
        // spare row on each side for scrolling and gamepad focus. Padding keeps
        // the thumb and scroll extent independent of which rows are mounted.
        let scroll = &self.collection_scroll;
        let heading = scroll
            .bounds_for_item(scroll.children_count().saturating_sub(1))
            .map_or(0.0, |grid| f32::from(grid.top() - scroll.bounds().top()));
        let stride = card_width * 1.36 + layout.collection_gap;
        let columns = layout.collection_columns;
        let rows = (matches.len() + uninstalled.len()).div_ceil(columns);
        let height = f32::from(viewport.height);
        let top = (-f32::from(scroll.offset().y) - heading)
            .clamp(0.0, (rows as f32 * stride - height).max(0.0));
        let first = (top / stride).floor() as usize;
        let start = first.saturating_sub(1);
        let end = (1 + ((top + height) / stride).ceil() as usize).min(rows);
        grid = grid
            .pt(px(start as f32 * stride))
            .pb(px((rows - end) as f32 * stride));
        let skip = start * columns;
        let take = (end - start) * columns;
        for (index, game) in uninstalled.iter().enumerate().skip(skip).take(take) {
            self.request_art(game, cx);
            grid = grid.child(self.render_uninstalled_card(game, index, card_width, cx));
        }
        for index in matches.iter().copied().skip(skip).take(take) {
            let game = self.games[index].clone();
            let running = self.is_running(game.appid);
            let launching = self.is_loading(game.appid);
            let saving = self.live.collection_saving.contains(&game.appid);
            let art = self.art_path(&game, false, cx);
            let pipeline = library_model::effective_pipeline(&game);
            let pipeline_label = library_model::game_pipeline_options(&game)
                .into_iter()
                .find(|(id, _)| *id == pipeline)
                .map(|(_, label)| label)
                .unwrap_or_else(|| library_model::pipeline_label(&pipeline));
            let menu_open = self.collection_menu == Some(game.key());
            let menu = menu_open
                .then(|| gpui::deferred(self.render_collection_menu(&game, cx)).with_priority(30));
            let play_game = game.clone();
            let key = game.key();
            let badge = if game.page() != LibraryPage::Steam {
                Some(game.page().label())
            } else if game.has_native_build {
                Some(t!("Native macOS"))
            } else {
                None
            };
            grid = grid.child(
                div()
                    .id(("collection-card", index))
                    .debug_selector(move || format!("collection-card-{index}"))
                    .relative()
                    .w(px(card_width))
                    .h(px(card_width * 1.36))
                    .flex_none()
                    .overflow_hidden()
                    .rounded(px(layout.scaled(8.0)))
                    .border_1()
                    .border_color(rgba(crate::page_palette::tca(0xe0e2e03b)))
                    .bg(rgb(crate::page_palette::tc(0x242729)))
                    .shadow_lg()
                    .child(match art {
                        Some(art) => crate::artwork::art_img(art, ObjectFit::Cover)
                            .w_full()
                            .h_full()
                            .into_any_element(),
                        None => div()
                            .size_full()
                            .flex()
                            .items_center()
                            .justify_center()
                            .child(
                                img(asset_path("metalsharp-logo.png"))
                                    .size(px(card_width * 0.4))
                                    .object_fit(ObjectFit::Contain),
                            )
                            .into_any_element(),
                    })
                    .child(
                        div()
                            .absolute()
                            .top(px(0.0))
                            .right(px(0.0))
                            .bottom(px(0.0))
                            .left(px(0.0))
                            .bg(linear_gradient(
                                180.0,
                                linear_color_stop(rgba(crate::page_palette::tca(0x00000000)), 0.34),
                                linear_color_stop(rgba(crate::page_palette::tca(0x050708e6)), 1.0),
                            )),
                    )
                    // The game's settings (Graphics, Runtime, Advanced, Presentation), as the front card
                    // spread's gear opens them, without paging to the game there (#799). In the corner, so the
                    // narrowest cards keep their engine and Play on one row.
                    .child(
                        div()
                            .id(("collection-settings", index))
                            .absolute()
                            .top(px(layout.scaled(8.0)))
                            .right(px(layout.scaled(8.0)))
                            .size(px(layout.scaled(28.0)))
                            .flex()
                            .items_center()
                            .justify_center()
                            .rounded(px(999.0))
                            .border_1()
                            .border_color(rgb(theme.border()))
                            .bg(rgba(control_bg << 8 | 0xd8))
                            .cursor_pointer()
                            .hover(|style| style.opacity(0.85))
                            .on_press(cx.listener(move |this, _, _, cx| {
                                cx.stop_propagation();
                                this.select_game(index, cx);
                                this.open_game_settings(cx);
                                this.load_game_tuning(cx);
                                cx.notify();
                            }))
                            .child(control_icon(
                                "launch-settings.svg",
                                layout.scaled(15.0),
                                theme.control_text(),
                            )),
                    )
                    .child(
                        div()
                            .absolute()
                            .left(px(layout.scaled(12.0)))
                            .right(px(layout.scaled(12.0)))
                            .bottom(px(layout.scaled(12.0)))
                            .flex()
                            .flex_col()
                            .gap(px(layout.scaled(7.0)))
                            .child(
                                div()
                                    .text_size(px(layout.scaled(14.0)))
                                    .font_weight(FontWeight::BOLD)
                                    .text_color(rgb(crate::page_palette::tc(0xf0f0ed)))
                                    .child(game.name.clone()),
                            )
                            .children(badge.map(|badge| {
                                div()
                                    .text_size(px(layout.scaled(10.0)))
                                    .font_weight(FontWeight::SEMIBOLD)
                                    .text_color(rgb(crate::page_palette::tc(0xd8dad9)))
                                    .child(badge)
                            }))
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .gap(px(layout.scaled(6.0)))
                                    .children((!game.has_native_build).then(|| {
                                        div()
                                            .relative()
                                            .child(
                                                div()
                                                    .id(("collection-bottle", index))
                                                    .h(px(layout.scaled(24.0)))
                                                    .px(px(layout.scaled(7.0)))
                                                    .flex()
                                                    .items_center()
                                                    .rounded(px(layout.scaled(5.0)))
                                                    .border_1()
                                                    .border_color(rgb(theme.border()))
                                                    .bg(rgba(control_bg << 8 | 0xd8))
                                                    .text_size(px(layout.scaled(10.5)))
                                                    .font_weight(FontWeight::SEMIBOLD)
                                                    .text_color(rgb(self.theme.control_text()))
                                                    .opacity(if saving { 0.5 } else { 1.0 })
                                                    .cursor_pointer()
                                                    .on_press(cx.listener(move |this, _, _, cx| {
                                                        cx.stop_propagation();
                                                        if this
                                                            .live
                                                            .collection_saving
                                                            .contains(&key.1)
                                                        {
                                                            return;
                                                        }
                                                        let open =
                                                            this.collection_menu != Some(key);
                                                        this.close_library_menus();
                                                        this.collection_menu = open.then_some(key);
                                                        cx.notify();
                                                    }))
                                                    .child(format!("{pipeline_label}  ⌄")),
                                            )
                                            .children(menu)
                                    }))
                                    .child(
                                        div()
                                            .id(("collection-play", index))
                                            .h(px(layout.scaled(28.0)))
                                            .px(px(layout.scaled(11.0)))
                                            .flex()
                                            .items_center()
                                            .gap(px(layout.scaled(5.0)))
                                            .rounded(px(layout.scaled(6.0)))
                                            .border_1()
                                            .border_color(rgb(if running {
                                                0xa52d2d
                                            } else {
                                                accent
                                            }))
                                            .bg(rgb(if running { 0xa52d2d } else { accent }))
                                            .opacity(if launching { 0.6 } else { 1.0 })
                                            .text_size(px(layout.scaled(11.0)))
                                            .font_weight(FontWeight::BOLD)
                                            .text_color(rgb(if running {
                                                0xffffff
                                            } else {
                                                control_bg
                                            }))
                                            .cursor_pointer()
                                            .on_press(cx.listener(move |this, _, _, cx| {
                                                let running = this.is_running(play_game.appid);
                                                this.select_game(index, cx);
                                                if !running {
                                                    this.active_tab = LibraryTab::Play;
                                                }
                                                this.launch_game(play_game.clone(), cx);
                                                cx.notify();
                                            }))
                                            .children(launching.then(|| {
                                                crate::motion::spinner(
                                                    ("collection-play-loading", index),
                                                    layout.scaled(11.0),
                                                    control_bg,
                                                    self.low_performance,
                                                )
                                            }))
                                            .child(if launching {
                                                t!("Loading…")
                                            } else if running {
                                                t!("■ Stop")
                                            } else {
                                                t!("▶ Play")
                                            }),
                                    ),
                            ),
                    ),
            );
        }
        let count = if self.live.enabled {
            self.live.installed_count
        } else {
            matches.len()
        };

        // The page scrolls under the header, and its bar starts below it.
        let header = self.page_top_inset;
        let scroller = div()
            .id("library-collection-scroll")
            .flex_1()
            .min_w_0()
            .min_h_0()
            .flex()
            .flex_col()
            .scrolls_with(&self.collection_scroll)
            .on_scroll_wheel(crate::scrollbar::refresh_on_scroll)
            .when(!self.glass(), |page| page.bg(rgb(self.theme.page_bg())))
            .px(px(layout.page_padding))
            .pt(px(header))
            .pb(px(layout.scaled(60.0)))
            .child(
                div()
                    .id("collection-heading")
                    .relative()
                    .max_w(px(layout.content_width))
                    .mx_auto()
                    .pr(px(layout.scaled(160.0)))
                    .w_full()
                    .flex_none()
                    .flex()
                    .flex_col()
                    .items_start()
                    .when(!self.glass(), |heading| heading.bg(rgb(self.theme.page_bg())))
                    .mb(px(layout.scaled(30.0)))
                    .child(
                        div()
                            .mb(px(layout.scaled(12.0)))
                            .text_size(px(layout.scaled(11.0)))
                            .text_color(rgb(crate::page_palette::tc(0xb9b0a1)))
                            .child(t!("GAME COLLECTION")),
                    )
                    .child(
                        div()
                            .text_size(px(layout.scaled(42.0)))
                            .line_height(px(layout.scaled(48.0)))
                            .font_weight(FontWeight::SEMIBOLD)
                            .text_color(rgb(crate::page_palette::tc(0xeee9dd)))
                            .child(if uninstalled_view {
                                t!("Uninstalled games")
                            } else {
                                t!("Installed games")
                            }),
                    )
                    .child(
                        div()
                            .mt(px(layout.scaled(13.0)))
                            .text_size(px(layout.scaled(14.0)))
                            .text_color(rgb(crate::page_palette::tc(0xaeb3b2)))
                            .child(if uninstalled_view {
                                if uninstalled.len() == 1 {
                                    t!("1 game in your Steam library isn't installed yet. Install it with steamcmd.").to_owned()
                                } else {
                                    t!(
                                        "{0} games in your Steam library aren't installed yet. Install them with steamcmd.",
                                        uninstalled.len()
                                    )
                                }
                            } else if count == 1 {
                                t!("1 game installed and ready in your MetalSharp library.").to_owned()
                            } else {
                                t!("{0} games installed and ready in your MetalSharp library.", count)
                            }),
                    )
                    .when(self.live.enabled, |heading| {
                        heading.child(self.render_collection_tabs(uninstalled_view, cx))
                    })
                    .child(
                        div()
                            .id("collection-back-to-play")
                            .absolute()
                            .right(px(0.0))
                            .top(px(layout.scaled(34.0)))
                            .h(px(layout.scaled(38.0)))
                            .flex()
                            .items_center()
                            .gap(px(layout.scaled(8.0)))
                            .px(px(layout.scaled(14.0)))
                            .rounded(px(layout.scaled(8.0)))
                            .border_1()
                            .border_color(rgba(crate::page_palette::tca(0xe7eaec3b)))
                            .bg(rgb(crate::page_palette::tc(0x292d2f)))
                            .text_size(px(layout.scaled(13.0)))
                            .text_color(rgb(crate::page_palette::tc(0xe1e3e2)))
                            .cursor_pointer()
                            .on_press(cx.listener(|this, _, _, cx| {
                                this.active_tab = LibraryTab::Play;
                                cx.notify();
                            }))
                            .child(t!("⌂  Back to Play")),
                    ),
            )
            .child(if uninstalled_view && uninstalled.is_empty() {
                div()
                    .w_full()
                    .py(px(layout.scaled(60.0)))
                    .flex()
                    .flex_col()
                    .items_center()
                    .gap(px(layout.scaled(10.0)))
                    .text_color(rgb(crate::page_palette::tc(0xaeb3b2)))
                    .child(div().text_size(px(layout.scaled(36.0))).child("▦"))
                    .child(
                        div()
                            .text_size(px(layout.scaled(20.0)))
                            .text_color(rgb(crate::page_palette::tc(0xeee9dd)))
                            .child(t!("No uninstalled games")),
                    )
                    .child(div().text_size(px(layout.scaled(13.0))).child(
                        t!("Everything you own is installed, or add your Steam API key in Settings to load your full Steam library."),
                    ))
            } else if !uninstalled_view && matches.is_empty() {
                div()
                    .w_full()
                    .py(px(layout.scaled(60.0)))
                    .flex()
                    .flex_col()
                    .items_center()
                    .gap(px(layout.scaled(10.0)))
                    .text_color(rgb(crate::page_palette::tc(0xaeb3b2)))
                    .child(div().text_size(px(layout.scaled(36.0))).child("▦"))
                    .child(
                        div()
                            .text_size(px(layout.scaled(20.0)))
                            .text_color(rgb(crate::page_palette::tc(0xeee9dd)))
                            .child(t!("No installed games found")),
                    )
                    .child(
                        div()
                            .text_size(px(layout.scaled(13.0)))
                            .child(t!("Install a Steam game and refresh the library to see it here.")),
                    )
            } else {
                grid
            });
        div()
            .id("library-collection")
            .relative()
            .flex_1()
            .min_h_0()
            .flex()
            .child(scroller)
            .children(crate::scrollbar::vertical_below(
                "library-collection-scrollbar",
                &self.collection_scroll,
                header,
                (self.theme.control_text() << 8) | 0x66,
            ))
            .child(crate::scrollbar::keep_current(&self.collection_scroll))
    }
}

impl MetalSharpApp {
    fn render_streaming_overlay(
        &self,
        viewport: gpui::Size<gpui::Pixels>,
        cx: &mut Context<Self>,
    ) -> gpui::Stateful<gpui::Div> {
        let live = self.live.enabled;
        let stream = &self.live.streaming;
        let status = stream.status.as_ref();
        let installed = if live {
            status.is_some_and(|status| status.installed)
        } else {
            self.streaming_installed
        };
        let running = if live {
            status.is_some_and(|status| status.running)
        } else {
            self.streaming_running
        };
        let installing = status.is_some_and(|status| status.installing);
        let title = |label: &'static str| {
            div()
                .text_size(px(14.0))
                .font_weight(FontWeight::SEMIBOLD)
                .text_color(rgb(crate::page_palette::tc(0xe6e8e7)))
                .child(label)
        };
        let card = || {
            div()
                .flex_none()
                .p(px(16.0))
                .px(px(18.0))
                .rounded(px(12.0))
                .border_1()
                .border_color(rgba(crate::page_palette::tca(0xffffff12)))
                .bg(rgba(crate::page_palette::tca(0xffffff05)))
                .text_color(rgb(crate::page_palette::tc(0x9aa09e)))
        };
        let button = |id: &'static str, label: &'static str, primary: bool| {
            div()
                .id(id)
                .flex()
                .items_center()
                .gap(px(7.0))
                .px(px(15.0))
                .py(px(8.0))
                .rounded(px(8.0))
                .border_1()
                .border_color(rgba(if primary { 0x74d2c8ff } else { 0xffffff24 }))
                .bg(rgba(if primary { 0x74d2c8ff } else { 0xffffff0a }))
                .text_color(rgb(if primary { 0x10201d } else { 0xe2e4e3 }))
                .text_size(px(12.5))
                .font_weight(FontWeight::SEMIBOLD)
                .cursor_pointer()
                .children(crate::motion::in_progress(label).then(|| {
                    crate::motion::spinner(
                        (id, 1usize),
                        13.0,
                        if primary { 0x10201d } else { 0xe2e4e3 },
                        crate::motion::reduced(),
                    )
                }))
                .child(label)
        };
        let state_label = if live && status.is_none() {
            t!("Checking…").to_owned()
        } else if installing {
            status
                .and_then(|s| s.progress_status.clone())
                .unwrap_or_else(|| t!("Installing…").into())
        } else if running {
            t!("Connected").into()
        } else if installed {
            t!("Installed — Offline").into()
        } else {
            t!("Not installed").into()
        };
        let mut host = card().child(
            div()
                .flex()
                .items_center()
                .justify_between()
                .gap(px(12.0))
                .mb(px(10.0))
                .child(title(t!("Sunshine Host (this Mac)")))
                .child(
                    div()
                        .px(px(9.0))
                        .py(px(3.0))
                        .rounded_full()
                        .text_size(px(11.0))
                        .text_color(rgb(if running {
                            0x7ce0a3
                        } else if installed {
                            0xffd47f
                        } else {
                            0xb9bfbd
                        }))
                        .bg(rgba(if running {
                            0x74d28a1f
                        } else if installed {
                            0xffc14d1a
                        } else {
                            0xffffff0f
                        }))
                        .child(state_label),
                ),
        );
        if !installed {
            host = host.child(div().mb(px(12.0)).line_height(px(19.4)).child(t!("Sunshine captures this Mac's screen and streams it over your local network. Install it once — about a 40 MB download from LizardByte.")));
        }
        let mut actions = div().flex().flex_wrap().gap(px(9.0));
        if !installed && !installing {
            actions = actions.child(
                button(
                    "stream-install",
                    if stream.installing {
                        t!("Starting download…")
                    } else {
                        t!("↓  Install Sunshine")
                    },
                    true,
                )
                .on_press(cx.listener(|this, _, _, cx| {
                    if this.live.enabled {
                        this.streaming_install(cx);
                    } else {
                        this.streaming_installed = true;
                    }
                    cx.notify();
                })),
            );
        } else if !running && !installing {
            actions = actions.child(
                button(
                    "stream-start",
                    if stream.launching {
                        t!("Starting…")
                    } else {
                        t!("▶  Start Streaming Host")
                    },
                    true,
                )
                .on_press(cx.listener(|this, _, _, cx| {
                    if this.live.enabled {
                        this.streaming_launch(cx);
                    } else {
                        this.streaming_running = true;
                    }
                    cx.notify();
                })),
            );
        } else if running {
            actions = actions
                .child(
                    button("stream-stop", t!("■  Stop"), false).on_press(cx.listener(
                        |this, _, _, cx| {
                            if this.live.enabled {
                                this.streaming_stop(cx);
                            } else {
                                this.streaming_running = false;
                            }
                            cx.notify();
                        },
                    )),
                )
                .child(
                    button("stream-web", t!("↗  Sunshine Web UI"), false).on_press(cx.listener(
                        |this, _, _, cx| {
                            let url = this
                                .live
                                .streaming
                                .status
                                .as_ref()
                                .map(|s| s.web_url.clone())
                                .filter(|u| !u.is_empty())
                                .unwrap_or_else(|| "https://localhost:47990".into());
                            cx.open_url(&url);
                        },
                    )),
                );
        }
        host = host.child(actions);
        if let Some(status) = status {
            if status.installing || status.progress_detail.is_some() {
                host = host.child(div().mt(px(10.)).child(format!(
                    "{} · {}",
                    status.progress_status.as_deref().unwrap_or(t!("Status")),
                    status.progress_detail.as_deref().unwrap_or("")
                )));
            }
        }
        if installed {
            host = host.child(
                div()
                    .mt(px(10.0))
                    .text_size(px(11.5))
                    .text_color(rgb(crate::page_palette::tc(0x7d8381)))
                    .child(t!(
                        "Version {0} · {1}",
                        status
                            .map(|status| status.version.as_str())
                            .filter(|version| !version.is_empty())
                            .unwrap_or(t!("unknown")),
                        status
                            .map(|status| status.web_url.as_str())
                            .filter(|url| !url.is_empty())
                            .unwrap_or("https://localhost:47990")
                    )),
            );
        }
        let moonlight_instruction = t!(
            "1. Install Moonlight on your phone or tablet — App Store / Google Play (Works best on the same Wi-Fi.)"
        );
        // the stores' names are lit where a language keeps them as they are
        let store_names = "App Store / Google Play";
        let moonlight_line = gpui::StyledText::new(moonlight_instruction).with_highlights(
            moonlight_instruction.find(store_names).map(|links_start| {
                (
                    links_start..links_start + store_names.len(),
                    gpui::HighlightStyle {
                        color: Some(rgb(crate::page_palette::tc(0x74d2c8)).into()),
                        ..Default::default()
                    },
                )
            }),
        );
        let ready_to_pair = status.is_some_and(|s| s.running && s.creds_valid);
        let pin = div()
            .w(px(110.0))
            .h(px(36.0))
            .px(px(10.0))
            .flex()
            .items_center()
            .rounded(px(8.0))
            .border_1()
            .border_color(rgba(crate::page_palette::tca(0xffffff24)))
            .bg(rgba(crate::page_palette::tca(0xffffff0a)))
            .children(self.streaming_pin.clone());
        let mut pairing = card()
            .opacity(if running { 1.0 } else { 0.55 })
            .child(div().mb(px(10.0)).child(title(t!("Pair your device"))))
            .child(
                div()
                    .flex()
                    .flex_col()
                    .gap(px(5.0))
                    .mb(px(14.0))
                    .line_height(px(20.6))
                    .child(div().child(moonlight_line))
                    .child(
                        div()
                            .flex()
                            .gap(px(9.))
                            .child(button("stream-app-store", "↗ App Store", false).on_press(cx.listener(
                                |_, _, _, cx| {
                                    cx.open_url("https://apps.apple.com/app/moonlight-game-streaming/id1000551566")
                                },
                            )))
                            .child(button("stream-play-store", "↗ Google Play", false).on_press(cx.listener(
                                |_, _, _, cx| {
                                    cx.open_url("https://play.google.com/store/apps/details?id=com.limelight")
                                },
                            ))),
                    )
                    .child(t!("2. Start playing your game in MetalSharp on this Mac."))
                    .child(t!("3. Open Moonlight and tap this Mac — it shows a 4-digit PIN."))
                    .child(t!("4. Enter the PIN below to pair, then tap the game in Moonlight to start streaming.")),
            )
            .child(
                div().flex().gap(px(9.0)).child(pin).child(
                    button(
                        "stream-pair",
                        if stream.pairing { t!("Pairing…") } else { t!("Pair Device") },
                        true,
                    )
                    .opacity(if ready_to_pair { 1.0 } else { 0.5 })
                    .on_press(cx.listener(|this, _, _, cx| {
                        let ready = this
                            .live
                            .streaming
                            .status
                            .as_ref()
                            .is_some_and(|s| s.running && s.creds_valid);
                        if this.live.enabled && ready {
                            this.streaming_pair(cx);
                        }
                    })),
                ),
            );
        if let Some(status) = status {
            pairing = pairing.child(div().mt(px(10.)).child(
                if status.running && !status.creds_valid {
                    t!("Host is starting — pairing credentials are not ready yet").into()
                } else if status.pairing_count > 0 {
                    t!(
                        "{0} waiting to pair: {1}",
                        status.pairing_count,
                        status.pairings_summary
                    )
                } else {
                    String::new()
                },
            ));
        }
        let mut notes = card()
            .child(div().mb(px(10.0)).child(title(t!("Good to know"))))
            .child(
                div()
                    .flex()
                    .flex_col()
                    .gap(px(5.0))
                    .text_size(px(12.0))
                    .line_height(px(20.4))
                    .child(t!("• Sunshine on macOS is experimental: gamepads aren't supported yet — use touch controls in Moonlight."))
                    .child(t!("• macOS asks for Screen Recording permission the first time you stream. Approve it once."))
                    .child(t!("• Keep both devices on the same network; ports 47984–48010 must be reachable.")),
            );
        if installed {
            notes = notes.child(
                button(
                    "stream-unpair",
                    if self.streaming_unpair_confirm {
                        t!("Confirm — unpair ALL devices")
                    } else {
                        t!("Unpair all devices")
                    },
                    false,
                )
                .mt(px(12.0))
                .text_color(rgb(crate::page_palette::tc(0xff9d9d)))
                .border_color(rgba(crate::page_palette::tca(0xff7a7a4d)))
                .on_press(cx.listener(|this, _, _, cx| {
                    if this.streaming_unpair_confirm
                        && this
                            .streaming_unpair_deadline
                            .is_some_and(|deadline| std::time::Instant::now() < deadline)
                    {
                        this.streaming_unpair_confirm = false;
                        this.streaming_unpair_all(cx);
                    } else {
                        this.streaming_unpair_confirm = true;
                        this.streaming_unpair_deadline =
                            Some(std::time::Instant::now() + std::time::Duration::from_secs(10));
                    }
                    cx.notify();
                })),
            );
            if self.streaming_unpair_confirm {
                notes = notes.child(
                    button("stream-unpair-cancel", t!("Cancel unpair"), false)
                        .mt(px(8.))
                        .on_press(cx.listener(|this, _, _, cx| {
                            this.streaming_unpair_confirm = false;
                            cx.notify();
                        })),
                );
            }
        }
        div()
            .id("streaming-overlay")
            .occlude()
            .absolute()
            .top(px(0.0))
            .left(px(0.0))
            .size_full()
            .flex()
            .items_center()
            .justify_center()
            .p(px(24.0))
            .bg(rgba(crate::page_palette::tca(0x040608b8)))
            .on_click(cx.listener(|this, _, _, cx| this.close_streaming_panel(cx)))
            .child(
                div()
                    .id("streaming-panel")
                    .pad_panel_closed_by(
                        cx.listener(|this, _, _, cx| this.close_streaming_panel(cx)),
                    )
                    .w(px(680.0))
                    .max_w_full()
                    .h(px((f32::from(viewport.height) * 0.86).min(680.0)))
                    .flex()
                    .flex_col()
                    .rounded(px(16.0))
                    .overflow_hidden()
                    .border_1()
                    .border_color(rgba(crate::page_palette::tca(0xffffff17)))
                    .bg(rgb(crate::page_palette::tc(0x14171a)))
                    .shadow_lg()
                    .text_size(px(12.5))
                    .on_click(|_, _, cx| cx.stop_propagation())
                    .child(
                        div()
                            .flex_none()
                            .flex()
                            .items_center()
                            .justify_between()
                            .gap(px(14.0))
                            .py(px(18.0))
                            .px(px(22.0))
                            .border_b_1()
                            .border_color(rgba(crate::page_palette::tca(0xffffff12)))
                            .child(
                                div()
                                    .flex()
                                    .items_center()
                                    .gap(px(13.0))
                                    .child(
                                        div()
                                            .flex_none()
                                            .size(px(40.0))
                                            .flex()
                                            .items_center()
                                            .justify_center()
                                            .rounded(px(11.0))
                                            .border_1()
                                            .border_color(rgba(crate::page_palette::tca(0x74d2c859)))
                                            .bg(rgba(crate::page_palette::tca(0x74d2c814)))
                                            .child(
                                                gpui::svg()
                                                    .path("stream-tv.svg")
                                                    .size(px(20.0))
                                                    .text_color(rgb(crate::page_palette::tc(0x74d2c8))),
                                            ),
                                    )
                                    .child(
                                        div()
                                            .min_w_0()
                                            .flex()
                                            .flex_col()
                                            .gap(px(2.0))
                                            .child(
                                                div()
                                                    .text_size(px(18.0))
                                                    .font_weight(FontWeight::SEMIBOLD)
                                                    .text_color(rgb(crate::page_palette::tc(0xeef0ef)))
                                                    .child(t!("Game Streaming")),
                                            )
                                            .child(div().text_size(px(12.0)).text_color(rgb(crate::page_palette::tc(0x989e9c))).child(
                                                t!("Stream your MetalSharp games to a phone or tablet with Sunshine + Moonlight"),
                                            )),
                                    ),
                            )
                            .child(
                                div()
                                    .id("stream-close")
                                    .flex_none()
                                    .size(px(30.0))
                                    .rounded(px(8.0))
                                    .border_1()
                                    .border_color(rgba(crate::page_palette::tca(0xffffff24)))
                                    .flex()
                                    .items_center()
                                    .justify_center()
                                    .text_size(px(20.0))
                                    .text_color(rgba(crate::page_palette::tca(0xffffff99)))
                                    .cursor_pointer()
                                    .child("×")
                                    .on_press(cx.listener(|this, _, _, cx| this.close_streaming_panel(cx))),
                            ),
                    )
                    .child(
                        div()
                            .id("streaming-body")
                            .min_h_0()
                            .flex_1()
                            .scrolls()
                            .flex()
                            .flex_col()
                            .gap(px(14.0))
                            .pt(px(18.0))
                            .px(px(22.0))
                            .pb(px(22.0))
                            .child(host)
                            .child(pairing)
                            .child(notes),
                    ),
            )
    }
}

impl MetalSharpApp {
    fn render_setup_page(&mut self, cx: &mut Context<Self>) -> gpui::Div {
        let selected_language = self.selected_language;
        let copy = self.copy.clone().for_variant();
        let current_step = self.step.min(2);
        let language_menu_open = self.language_menu_open;
        let dismissible = self.live.setup.dismissible;
        let selected_name = LANGUAGES
            .iter()
            .find(|(code, _)| *code == selected_language)
            .map(|(_, name)| *name)
            .unwrap_or("English");
        let mut language_picker = div()
            .absolute()
            .top(px(18.0))
            .right(px(if dismissible { 60.0 } else { 18.0 }))
            .flex()
            .flex_col()
            .items_end()
            .child(
                div()
                    .id("language-picker-toggle")
                    .flex()
                    .items_center()
                    .gap(px(8.0))
                    .rounded(px(8.0))
                    .border_1()
                    .border_color(rgb(crate::page_palette::tc(0x343638)))
                    .bg(rgb(crate::page_palette::tc(0x1a1d20)))
                    .px(px(11.0))
                    .py(px(7.0))
                    .text_size(px(11.0))
                    .text_color(rgb(crate::page_palette::tc(0xc5c5c1)))
                    .cursor_pointer()
                    .hover(|style| style.bg(rgb(crate::page_palette::tc(0x25282b))))
                    .on_press(cx.listener(|this, _: &ClickEvent, _, cx| {
                        this.language_menu_open = !this.language_menu_open;
                        cx.notify();
                    }))
                    .child("◎")
                    .child(copy.language_label.clone())
                    .child(selected_name)
                    .child(if language_menu_open { "⌃" } else { "⌄" }),
            );

        if language_menu_open {
            let mut menu = div()
                .id("language-menu")
                .mt(px(6.0))
                .w(px(194.0))
                .max_h(px(310.0))
                .scrolls()
                .rounded(px(8.0))
                .border_1()
                .border_color(rgb(crate::page_palette::tc(0x343638)))
                .bg(rgb(crate::page_palette::tc(0x101316)))
                .shadow_lg()
                .p(px(4.0));
            for (index, (code, native_name)) in LANGUAGES.iter().copied().enumerate() {
                let is_selected = code == selected_language;
                menu = menu.child(
                    div()
                        .id(("language-option", index))
                        .w_full()
                        .rounded(px(5.0))
                        .px(px(10.0))
                        .py(px(8.0))
                        .text_size(px(12.0))
                        .text_color(rgb(if is_selected { 0xefe7d6 } else { 0xd3d3cf }))
                        .bg(rgb(if is_selected { 0x2b2d2e } else { 0x101316 }))
                        .cursor_pointer()
                        .hover(|style| style.bg(rgb(crate::page_palette::tc(0x303336))))
                        .on_press(cx.listener(move |this, _: &ClickEvent, _, cx| {
                            this.change_language(code, cx);
                            this.language_menu_open = false;
                            cx.notify();
                        }))
                        .child(native_name),
                );
            }
            language_picker = language_picker.child(menu);
        }

        let title = copy.titles[current_step].clone();
        let tagline = copy.taglines[current_step].clone();
        let step_label = copy
            .step_of
            .replace("{step}", &(current_step + 1).to_string())
            .replace("{total}", &copy.steps.len().to_string());
        let page_body = match current_step {
            0 => render_welcome_body(&copy),
            1 => self.render_runtime_body(cx, copy.clone()),
            _ => render_done_body(&copy, self.setup_inputs.clone(), cx),
        };
        let finishing = self.live.setup.finishing;
        let page_actions = if current_step == 0 {
            div().mt_auto().flex().justify_end().child(
                div()
                    .id("get-started")
                    .flex()
                    .items_center()
                    .justify_center()
                    .gap(px(10.0))
                    .h(px(52.0))
                    .px(px(32.0))
                    .rounded(px(10.0))
                    .bg(rgb(crate::page_palette::tc(0xefe7d6)))
                    .text_size(px(16.0))
                    .font_weight(FontWeight::BOLD)
                    .text_color(rgb(crate::page_palette::tc(0x14161a)))
                    .cursor_pointer()
                    .hover(|style| style.bg(rgb(crate::page_palette::tc(0xf7efdf))))
                    .on_press(cx.listener(|this, _, _, cx| {
                        this.step = 1;
                        cx.notify();
                    }))
                    .child("▶")
                    .child(copy.get_started.clone()),
            )
        } else if current_step == 1 {
            div()
                .mt_auto()
                .flex()
                .items_center()
                .justify_between()
                .gap(px(10.0))
                .child(
                    div()
                        .id("setup-back")
                        .flex()
                        .items_center()
                        .justify_center()
                        .h(px(44.0))
                        .px(px(18.0))
                        .rounded(px(8.0))
                        .border_1()
                        .border_color(rgb(crate::page_palette::tc(0x414345)))
                        .text_size(px(14.0))
                        .text_color(rgb(crate::page_palette::tc(0xd8d5cc)))
                        .cursor_pointer()
                        .hover(|style| style.bg(rgb(crate::page_palette::tc(0x222528))))
                        .on_press(cx.listener(|this, _, _, cx| {
                            this.step = 0;
                            cx.notify();
                        }))
                        .child(copy.back.clone()),
                )
                .child(
                    // Next is never disabled.
                    div()
                        .id("setup-next")
                        .flex()
                        .items_center()
                        .justify_center()
                        .h(px(52.0))
                        .px(px(32.0))
                        .rounded(px(10.0))
                        .bg(rgb(crate::page_palette::tc(0xefe7d6)))
                        .text_size(px(16.0))
                        .font_weight(FontWeight::BOLD)
                        .text_color(rgb(crate::page_palette::tc(0x14161a)))
                        .cursor_pointer()
                        .hover(|style| style.bg(rgb(crate::page_palette::tc(0xf7efdf))))
                        .on_press(cx.listener(|this, _, _, cx| {
                            if this.live.enabled {
                                this.setup_go_to_done(cx);
                            } else {
                                this.step = 2;
                            }
                            cx.notify();
                        }))
                        .child(copy.next.clone()),
                )
        } else {
            div().mt_auto().flex().justify_end().child(
                div()
                    .id("setup-launch")
                    .opacity(if finishing { 0.5 } else { 1.0 })
                    .flex()
                    .items_center()
                    .justify_center()
                    .h(px(52.0))
                    .px(px(32.0))
                    .rounded(px(10.0))
                    .bg(rgb(crate::page_palette::tc(0xefe7d6)))
                    .text_size(px(16.0))
                    .font_weight(FontWeight::BOLD)
                    .text_color(rgb(crate::page_palette::tc(0x14161a)))
                    .cursor_pointer()
                    .hover(|style| style.bg(rgb(crate::page_palette::tc(0xf7efdf))))
                    .on_press(cx.listener(|this, _, _, cx| {
                        if this.live.enabled {
                            this.setup_finish(cx);
                        } else {
                            this.show_setup = false;
                        }
                        cx.notify();
                    }))
                    .child(if finishing {
                        copy.preparing_steam.clone()
                    } else {
                        copy.launch.clone()
                    }),
            )
        };

        div()
            .relative()
            .w(relative(0.48))
            .flex_none()
            .min_w_0()
            .h_full()
            .flex()
            .flex_col()
            .border_l_1()
            .border_color(rgb(crate::page_palette::tc(0x242628)))
            .bg(linear_gradient(
                180.0,
                linear_color_stop(rgb(crate::page_palette::tc(0x171a1e)), 0.0),
                linear_color_stop(rgb(crate::page_palette::tc(0x131518)), 1.0),
            ))
            .px(px(49.0))
            .pt(px(49.0))
            .pb(px(28.0))
            .child(
                div()
                    .text_size(px(11.0))
                    .font_weight(FontWeight::BOLD)
                    .text_color(rgb(crate::page_palette::tc(0x999994)))
                    .child(step_label),
            )
            .child(
                div()
                    .mt(px(18.0))
                    .text_size(px(37.0))
                    .line_height(px(40.0))
                    .font_family("Georgia")
                    .font_weight(FontWeight::NORMAL)
                    .text_color(rgb(TEXT))
                    .child(title),
            )
            .child(
                div()
                    .mt(px(12.0))
                    .text_size(px(18.0))
                    .text_color(rgb(crate::page_palette::tc(0xe9e7e0)))
                    .child(tagline),
            )
            .child(
                div()
                    .id("setup-content-scroll")
                    .flex_1()
                    .min_h_0()
                    .scrolls()
                    .child(page_body),
            )
            .child(page_actions)
            .child(language_picker)
            .children(dismissible.then(|| {
                div()
                    .id("setup-close")
                    .absolute()
                    .top(px(18.0))
                    .right(px(18.0))
                    .size(px(32.0))
                    .flex()
                    .items_center()
                    .justify_center()
                    .rounded(px(8.0))
                    .border_1()
                    .border_color(rgb(crate::page_palette::tc(0x343638)))
                    .bg(rgb(crate::page_palette::tc(0x1a1d20)))
                    .text_color(rgb(crate::page_palette::tc(0xc5c5c1)))
                    .cursor_pointer()
                    .on_press(cx.listener(|this, _, _, cx| this.setup_close(cx)))
                    .child("✕")
            }))
    }

    fn render_runtime_body(&mut self, cx: &mut Context<Self>, copy: SetupCopy) -> gpui::Div {
        let flow = &self.live.setup;
        let runtime_ready = flow.runtime_ready();
        let runtime_installing = flow.installing;
        let runtime_progress = flow.install_progress;
        let install_log_open = flow.log_open;
        let has_logs = !flow.install_logs.is_empty();
        let steam_installed = flow.steam_installed;
        let steam_installing = flow.steam_installing;
        // The install button's label.
        let runtime_label = if runtime_ready {
            copy.install_complete.clone()
        } else if runtime_installing {
            // Polled /setup/install-progress: overall percent plus the current step.
            if flow.install_current.is_empty() {
                t!("Installing Runtime… {0}%", runtime_progress)
            } else {
                t!(
                    "Installing Runtime… {0}% · {1}",
                    runtime_progress,
                    flow.install_current
                )
            }
        } else if flow.install_failed {
            copy.install_failed.clone()
        } else {
            copy.install_runtime.clone()
        };
        // steamButtonLabel / steamInstallLabel.
        let steam_label = if steam_installed {
            copy.steam_installed.clone()
        } else if steam_installing {
            match flow.steam_install_stage.as_str() {
                "downloading" => copy.downloading_steam.clone(),
                "creating-steam-prefix" => copy.creating_steam_prefix.clone(),
                "installing-steam" => copy.installing_steam.clone(),
                "failed" => copy.retry_steam.clone(),
                _ => copy.preparing_steam.clone(),
            }
        } else if flow.steam_failed {
            copy.steam_failed.clone()
        } else {
            copy.install_steam.clone()
        };
        let logs: Vec<(String, LogClass)> = flow.install_logs.clone();

        div()
            .mt(px(8.0))
            .flex()
            .flex_col()
            .child(
                div()
                    .mt(px(18.0))
                    .mb(px(22.0))
                    .text_size(px(13.5))
                    .line_height(px(20.0))
                    .text_color(rgb(MUTED))
                    .child(copy.runtime_lede.clone()),
            )
            .child(
                div()
                    .mt(px(6.0))
                    .mb(px(10.0))
                    .text_size(px(10.5))
                    .font_weight(FontWeight::BOLD)
                    .text_color(rgb(crate::page_palette::tc(0x999994)))
                    .child(copy.bundled_tools.clone()),
            )
            .child(render_tool_row(
                "zstd / unzstd",
                copy.tool_extraction.clone(),
                false,
            ))
            .child(render_tool_row("unrar", copy.tool_rar.clone(), true))
            .child(render_tool_row(
                "wrestool / icotool",
                copy.tool_icons.clone(),
                true,
            ))
            .child(render_tool_row(
                "lsar / unar",
                copy.tool_archives.clone(),
                true,
            ))
            .child(
                div()
                    .mt(px(18.0))
                    .flex()
                    .items_start()
                    .gap(px(12.0))
                    .child(
                        div()
                            .flex_1()
                            .min_w_0()
                            .flex()
                            .flex_col()
                            .gap(px(10.0))
                            .child(
                                render_install_button(
                                    "install-runtime",
                                    runtime_label,
                                    runtime_installing,
                                    runtime_ready,
                                    runtime_progress,
                                    !runtime_installing && !runtime_ready,
                                )
                                .on_press(cx.listener(
                                    |this, _, _, cx| {
                                        this.start_runtime_install(cx);
                                    },
                                )),
                            )
                            .child(if has_logs {
                                div()
                                    .id("install-log-toggle")
                                    .h(px(38.0))
                                    .flex()
                                    .items_center()
                                    .justify_center()
                                    .gap(px(7.0))
                                    .rounded(px(8.0))
                                    .border_1()
                                    .border_color(rgb(if install_log_open {
                                        0xefe6d3
                                    } else {
                                        0x414345
                                    }))
                                    .text_size(px(12.0))
                                    .text_color(rgb(if install_log_open {
                                        0xefe6d3
                                    } else {
                                        0xcfd2cf
                                    }))
                                    .cursor_pointer()
                                    .on_press(cx.listener(|this, _, _, cx| {
                                        this.live.setup.log_open = !this.live.setup.log_open;
                                        cx.notify();
                                    }))
                                    .child("▤")
                                    .child(copy.install_log.clone())
                            } else {
                                div().id("install-log-placeholder").h(px(0.0))
                            }),
                    )
                    .child(
                        div()
                            .flex_1()
                            .min_w_0()
                            .flex()
                            .flex_col()
                            .gap(px(10.0))
                            .child(
                                render_install_button(
                                    "install-steam",
                                    steam_label,
                                    steam_installing,
                                    steam_installed,
                                    0,
                                    runtime_ready && !steam_installing && !steam_installed,
                                )
                                .on_press(cx.listener(
                                    |this, _, _, cx| {
                                        this.start_steam_install(cx);
                                    },
                                )),
                            )
                            .child(if !steam_installed {
                                div()
                                    .text_size(px(12.5))
                                    .text_color(rgb(MUTED))
                                    .child(copy.start_steam_hint.clone())
                            } else {
                                div().h(px(15.0))
                            }),
                    ),
            )
            .child(if install_log_open && has_logs {
                let mut log = div()
                    .id("setup-install-log")
                    .mt(px(14.0))
                    .max_h(px(160.0))
                    .scrolls()
                    .rounded(px(10.0))
                    .border_1()
                    .border_color(rgb(crate::page_palette::tc(0x292b2d)))
                    .bg(rgb(crate::page_palette::tc(0x0c0f11)))
                    .px(px(14.0))
                    .py(px(12.0))
                    .text_size(px(11.5))
                    .line_height(px(18.0))
                    .font_family("SF Mono")
                    .flex()
                    .flex_col();
                for (text, class) in logs {
                    let color = match class {
                        LogClass::Success => 0x7cbf6a,
                        LogClass::Warn => 0xd8a84b,
                        LogClass::Error => 0xd66a6a,
                        LogClass::Active => 0xefe6d3,
                        LogClass::Info => 0x9aa09e,
                    };
                    log = log.child(div().text_color(rgb(color)).child(text));
                }
                log
            } else {
                div().id("setup-install-log-placeholder").h(px(0.0))
            })
    }

    fn start_runtime_install(&mut self, cx: &mut Context<Self>) {
        if self.live.enabled {
            self.setup_start_install(cx);
            return;
        }
        let flow = &mut self.live.setup;
        if flow.installing || flow.runtime_ready() {
            return;
        }
        // Offline preview only: installation progress is simulated.
        flow.installing = true;
        flow.install_progress = 0;
        flow.install_logs
            .push(("Starting installation...".into(), LogClass::Info));
        cx.notify();
        cx.spawn(async move |this, cx| {
            for progress in [12, 27, 46, 68, 84, 100] {
                cx.background_executor()
                    .timer(std::time::Duration::from_millis(450))
                    .await;
                let _ = this.update(cx, |this, cx| {
                    this.live.setup.install_progress = progress;
                    cx.notify();
                });
            }
            let _ = this.update(cx, |this, cx| {
                this.live.setup.installing = false;
                this.live.setup.install_status = "complete".into();
                cx.notify();
            });
        })
        .detach();
    }

    fn start_steam_install(&mut self, cx: &mut Context<Self>) {
        if self.live.enabled {
            self.setup_install_steam(cx);
            return;
        }
        let flow = &mut self.live.setup;
        if !flow.runtime_ready() || flow.steam_installing || flow.steam_installed {
            return;
        }
        flow.steam_installing = true;
        cx.notify();
        cx.spawn(async move |this, cx| {
            cx.background_executor()
                .timer(std::time::Duration::from_secs(2))
                .await;
            let _ = this.update(cx, |this, cx| {
                this.live.setup.steam_installing = false;
                this.live.setup.steam_installed = true;
                cx.notify();
            });
        })
        .detach();
    }
}

pub(crate) fn open_help(
    purpose: crate::mini_browser::BrowserPurpose,
    url: &'static str,
    cx: &mut App,
) {
    #[cfg(target_os = "macos")]
    {
        if let (Ok(request), Some(mtm)) = (
            crate::mini_browser::MiniBrowserRequest::new(
                purpose,
                url,
                t!("MetalSharp account help"),
            ),
            objc2::MainThreadMarker::new(),
        ) {
            if crate::mini_browser::open_native(mtm, request, Box::new(|_| {})).is_ok() {
                return;
            }
        }
    }
    let _ = purpose;
    cx.open_url(url);
}
fn render_welcome_body(copy: &SetupCopy) -> gpui::Div {
    div()
        .mt(px(8.0))
        .flex()
        .flex_col()
        .child(
            div()
                .mt(px(18.0))
                .text_size(px(13.5))
                .line_height(px(20.0))
                .text_color(rgb(MUTED))
                .child(copy.lede.clone()),
        )
        .child(
            div()
                .mt(px(14.0))
                .flex()
                .flex_col()
                .child(render_feature(
                    "ϟ",
                    copy.directx.clone(),
                    copy.directx_desc.clone(),
                    false,
                ))
                .child(render_feature(
                    "⌘",
                    copy.steam.clone(),
                    copy.steam_desc.clone(),
                    true,
                )),
        )
}

fn render_done_body(
    copy: &SetupCopy,
    fields: Option<[gpui::Entity<crate::search_input::SearchInput>; 2]>,
    _cx: &mut Context<MetalSharpApp>,
) -> gpui::Div {
    let tip = |title: String, text: String| {
        div()
            .text_size(px(12.5))
            .line_height(px(19.0))
            .text_color(rgb(MUTED))
            .child(
                gpui::StyledText::new(format!("{title} — {text}")).with_highlights(vec![(
                    0..title.len(),
                    gpui::HighlightStyle {
                        color: Some(rgb(crate::page_palette::tc(0xeceae3)).into()),
                        font_weight: Some(FontWeight::SEMIBOLD),
                        ..Default::default()
                    },
                )]),
            )
    };
    div()
        .mt(px(8.0))
        .flex()
        .flex_col()
        .child(
            div()
                .size(px(54.0))
                .mb(px(18.0))
                .flex()
                .items_center()
                .justify_center()
                .rounded_full()
                .border_1()
                .border_color(rgb(crate::page_palette::tc(0x4a7044)))
                .bg(rgb(crate::page_palette::tc(0x17221a)))
                .text_size(px(30.0))
                .text_color(rgb(crate::page_palette::tc(0x7cbf6a)))
                .child("✓"),
        )
        .child(
            div()
                .flex()
                .flex_col()
                .gap(px(16.0))
                .mt(px(20.0))
                .child(render_done_form_group(
                    copy.device_name.clone(),
                    copy.device_placeholder.clone(),
                    copy.device_hint.clone(),
                    "device-name",
                    fields.as_ref().map(|fields| fields[0].clone()),
                    None,
                ))
                .child(render_done_form_group(
                    copy.api_key.clone(),
                    copy.api_placeholder.clone(),
                    format!("{} steamcommunity.com/dev/apikey", copy.api_hint),
                    "steam-api-key",
                    fields.as_ref().map(|fields| fields[1].clone()),
                    Some((
                        crate::mini_browser::BrowserPurpose::SteamApiKeyHelp,
                        "https://steamcommunity.com/dev/apikey",
                    )),
                )),
        )
        .child(
            div()
                .mt(px(20.0))
                .flex()
                .flex_col()
                .gap(px(8.0))
                .child(tip(copy.start_steam.clone(), copy.start_steam_text.clone()))
                .child(tip(
                    copy.first_launch.clone(),
                    copy.first_launch_text.clone(),
                )),
        )
}

fn render_done_form_group(
    label: String,
    placeholder: String,
    hint: String,
    id: &'static str,
    input: Option<gpui::Entity<crate::search_input::SearchInput>>,
    help: Option<(crate::mini_browser::BrowserPurpose, &'static str)>,
) -> gpui::Div {
    let field = if let Some(input) = input {
        div().w_full().child(input)
    } else {
        div().child(placeholder)
    };
    div()
        .flex()
        .flex_col()
        .gap(px(6.0))
        .child(
            div()
                .text_size(px(12.0))
                .font_weight(FontWeight::SEMIBOLD)
                .text_color(rgb(crate::page_palette::tc(0xcfd2cf)))
                .child(label),
        )
        .child(
            div()
                .id(id)
                .h(px(40.0))
                .flex()
                .items_center()
                .rounded(px(8.0))
                .border_1()
                .border_color(rgb(crate::page_palette::tc(0x3b3e40)))
                .bg(rgb(crate::page_palette::tc(0x191c1f)))
                .px(px(12.0))
                .text_size(px(13.0))
                .text_color(rgb(crate::page_palette::tc(0xeceae3)))
                .child(field),
        )
        .child(
            div()
                .id(gpui::SharedString::from(format!("{id}-hint")))
                .text_size(px(11.5))
                .text_color(rgb(crate::page_palette::tc(0x838987)))
                .when(help.is_some(), |style| style.cursor_pointer().underline())
                .on_press(move |_, _, cx| {
                    if let Some((purpose, url)) = help {
                        open_help(purpose, url, cx);
                    }
                })
                .child(hint),
        )
}

fn render_tool_row(title: &'static str, description: String, divider: bool) -> gpui::Div {
    let row = div()
        .flex()
        .items_center()
        .justify_between()
        .gap(px(16.0))
        .py(px(15.0))
        .child(
            div()
                .text_size(px(14.0))
                .text_color(rgb(crate::page_palette::tc(0xeceae3)))
                .child(title),
        )
        .child(
            div()
                .text_size(px(12.5))
                .text_color(rgb(MUTED))
                .text_right()
                .child(description),
        );
    if divider {
        row.border_t_1()
            .border_color(rgb(crate::page_palette::tc(0x292b2d)))
    } else {
        row
    }
}

fn render_install_button(
    id: &'static str,
    label: String,
    installing: bool,
    complete: bool,
    progress: usize,
    enabled: bool,
) -> gpui::Stateful<gpui::Div> {
    let mut button = div()
        .id(id)
        .relative()
        .w_full()
        .min_w_0()
        .h(px(52.0))
        .flex()
        .items_center()
        .justify_center()
        .overflow_hidden()
        .rounded(px(10.0))
        .bg(rgb(if complete { 0x3d9a58 } else { 0xefe7d6 }))
        .opacity(if enabled || complete { 1.0 } else { 0.45 })
        .text_size(px(14.0))
        .font_weight(FontWeight::BOLD)
        .text_color(rgb(if complete { 0xffffff } else { 0x14161a }));
    if enabled {
        button = button.cursor_pointer();
    }
    if installing && progress > 0 {
        button = button.child(
            div()
                .absolute()
                .top(px(0.0))
                .bottom(px(0.0))
                .left(px(0.0))
                .w(relative(progress as f32 / 100.0))
                .bg(rgb(crate::page_palette::tc(0xd8d0bc))),
        );
    }
    button.child(div().relative().text_center().child(if complete {
        format!("✓  {label}")
    } else {
        label
    }))
}

fn render_feature(
    icon: &'static str,
    title: String,
    description: String,
    divider: bool,
) -> gpui::Div {
    let row = div()
        .flex()
        .items_center()
        .gap(px(18.0))
        .py(px(19.0))
        .child(
            div()
                .size(px(48.0))
                .flex()
                .items_center()
                .justify_center()
                .rounded(px(11.0))
                .border_1()
                .border_color(rgb(crate::page_palette::tc(0x353638)))
                .bg(rgb(crate::page_palette::tc(0x191b1e)))
                .text_size(px(20.0))
                .text_color(rgb(crate::page_palette::tc(0xd8d5cc)))
                .child(icon),
        )
        .child(
            div()
                .flex()
                .flex_col()
                .gap(px(3.0))
                .child(
                    div()
                        .text_size(px(15.5))
                        .font_weight(FontWeight::SEMIBOLD)
                        .text_color(rgb(crate::page_palette::tc(0xeceae3)))
                        .child(title),
                )
                .child(
                    div()
                        .text_size(px(13.0))
                        .text_color(rgb(crate::page_palette::tc(0x9aa09e)))
                        .child(description),
                ),
        );
    if divider {
        row.border_t_1()
            .border_color(rgb(crate::page_palette::tc(0x292b2d)))
    } else {
        row
    }
}

#[cfg(test)]
mod tests {
    use super::{LANGUAGES, LauncherAction, MetalSharpApp, SetupCopy, header_launcher_label};
    use std::collections::HashMap;

    // #862: the header's store launcher labels fit the sidebar's column; Steam's and the empty page's stay whole
    #[test]
    fn header_launcher_labels_are_short_for_store_launchers() {
        let cases = [
            (
                LauncherAction::Rockstar,
                "Install Rockstar Launcher",
                "Install",
            ),
            (
                LauncherAction::Ubisoft,
                "Installing Ubisoft Connect…",
                "Installing…",
            ),
            (LauncherAction::BattleNet, "Launch Battle.net", "Launch"),
            (
                LauncherAction::EpicLauncher,
                "Install Epic Games",
                "Install",
            ),
            (LauncherAction::EpicLauncher, "Run Epic Games", "Run"),
            (LauncherAction::Ubisoft, "Stop Ubisoft Connect", "Stop"),
            (LauncherAction::Steam, "Start Steam", "Start Steam"),
            (
                LauncherAction::InstallProgram,
                "Install Program",
                "Install Program",
            ),
        ];
        for (action, label, expected) in cases {
            assert_eq!(header_launcher_label(action, label), expected);
        }
    }

    // A game hidden in its settings leaves its page, until Settings shows hidden games
    #[test]
    fn a_hidden_game_is_left_out_until_hidden_games_are_shown() {
        let mut app = MetalSharpApp::new();
        let game = app.games[0].clone();
        assert!(!app.is_hidden(&game));
        app.live.hidden_games.insert(game.hide_key());
        assert!(app.is_hidden(&game));
        assert!(!app.is_hidden(&app.games[1]));
        app.show_hidden_games = true;
        assert!(!app.is_hidden(&game));
    }

    // A favorite goes first on its page, the others keep their order
    #[test]
    fn favorites_come_first_and_keep_their_order() {
        let app = MetalSharpApp::new();
        let games = app.games.clone();
        assert!(games.len() >= 3);
        use std::collections::HashSet;
        let names =
            |games: &[crate::ui::LibGame]| games.iter().map(|g| g.name.clone()).collect::<Vec<_>>();
        let same = super::live_impl::favorites_first(games.clone(), &HashSet::new());
        assert_eq!(names(&same), names(&games));
        let favorites: HashSet<String> = [games[2].hide_key()].into_iter().collect();
        let sorted = super::live_impl::favorites_first(games.clone(), &favorites);
        assert_eq!(sorted[0].name, games[2].name);
        assert_eq!(sorted[1].name, games[0].name);
        assert_eq!(sorted[2].name, games[1].name);
    }

    // Discord shows the game started last, with its art; a hidden game never, even while Settings lists hidden games
    #[test]
    fn discord_shows_the_latest_game_that_is_not_hidden() {
        let mut app = MetalSharpApp::new();
        assert!(!app.discord_presence, "off until the user turns it on");
        let game = |appid: u64, name: &str, source: Option<&str>| crate::library_model::LibGame {
            appid,
            name: name.into(),
            source: source.map(str::to_owned),
            ..Default::default()
        };
        app.live.library = vec![game(620, "Portal 2", None), game(1145360, "Hades", None)];
        app.live.deck_games = vec![game(7, "Cuphead", Some("gog"))];
        assert_eq!(app.discord_activity(), None);

        // pids of no process: both started when first seen, so their times are set here
        app.live.running = [(620, 0), (1145360, 0), (99, 0)].into();
        app.live.discord_started = [(620, 100), (1145360, 200), (5, 900)].into();
        let shown = app.discord_activity().unwrap();
        assert_eq!((shown.name.as_str(), shown.started), ("Hades", 200));
        assert!(shown.images[0].contains("/1145360/"));
        // one that is gone is forgotten, so it counts anew when it is played again
        assert!(!app.live.discord_started.contains_key(&5));

        let hades = app.live.library[1].clone();
        app.live.hidden_games.insert(hades.hide_key());
        app.show_hidden_games = true;
        assert_eq!(app.discord_activity().unwrap().name, "Portal 2");

        app.live.deck_running = [7].into();
        let shown = app.discord_activity().unwrap();
        assert_eq!(shown.name, "Cuphead");
        assert!(shown.images.is_empty(), "no Steam address for a GOG game");

        app.live.running.clear();
        app.live.deck_running.clear();
        assert_eq!(app.discord_activity(), None);
    }

    /// Game Settings on one tab in a test window (TestPlatform: no real window, backend or data home), for a game
    /// whose settings have loaded.
    fn game_settings_window(
        cx: &mut gpui::TestAppContext,
        tab: super::GameSettingsTab,
    ) -> (gpui::Entity<MetalSharpApp>, &mut gpui::VisualTestContext) {
        let (view, cx) = cx.add_window_view(move |_, _| {
            let mut app = MetalSharpApp::new();
            let selected = app
                .games
                .iter()
                .position(|game| app.tunable(game))
                .expect("a preview game takes settings");
            let game = app.games[selected].clone();
            app.selected_game = selected;
            // Liquid Glass draws through the native window, which a test window has not: the plain look, a setting
            app.liquid_glass = false;
            app.window_glass = Some(false);
            app.game_settings_open = true;
            app.game_settings_tab = tab;
            app.live.tuning = super::live_impl::GameTuning {
                key: game.tuning_key().map(|(p, id)| (p.to_owned(), id)),
                loaded: true,
                env: "MULLION_LOSSY_TEXTURES=1".into(),
                ..Default::default()
            };
            app.live.game_caches = super::live_impl::GameCaches {
                key: Some(game.key()),
                sizes: Some([("dxmt".to_owned(), 5 << 20), ("vkd3d".to_owned(), 0)].into()),
                removing: None,
            };
            app
        });
        cx.simulate_resize(gpui::size(gpui::px(1400.0), gpui::px(2400.0)));
        cx.run_until_parked();
        (view, cx)
    }

    // Advanced has Report a problem and the display log, Graphics Mullion's switches, and Storage a button per graphics
    // route in the graphics menu's order. A click saves through the backend, which a test has not: it is ignored, and
    // nothing panics.
    #[gpui::test]
    fn game_settings_draw_each_tabs_rows(cx: &mut gpui::TestAppContext) {
        use super::GameSettingsTab as Tab;
        let tabs: [(Tab, &[&'static str]); 3] = [
            (Tab::Advanced, &["game-report-problem", "game-display-log"]),
            (
                Tab::Graphics,
                &[
                    "mullion-memory-saver",
                    "mullion-keep-wired",
                    "mullion-detailed-log",
                ],
            ),
            (
                Tab::Storage,
                &[
                    "game-cache-d3dmetal",
                    "game-cache-dxmt",
                    "game-cache-vkd3d",
                    "game-cache-wine_bare",
                ],
            ),
        ];
        for (tab, shown) in tabs {
            let (view, cx) = game_settings_window(cx, tab);
            for selector in tabs.iter().flat_map(|(_, rows)| rows.iter().copied()) {
                let bounds = cx.debug_bounds(selector);
                let drawn = bounds.is_some_and(|b| {
                    f32::from(b.size.width) > 0.0 && f32::from(b.size.height) > 0.0
                });
                assert_eq!(
                    drawn,
                    shown.contains(&selector),
                    "{tab:?}: {selector} {bounds:?}"
                );
            }
            let centers: Vec<_> = shown
                .iter()
                .map(|selector| cx.debug_bounds(selector).unwrap().center())
                .collect();
            assert!(centers.windows(2).all(|pair| pair[0].y < pair[1].y));
            if tab != Tab::Advanced {
                for center in centers {
                    cx.simulate_click(center, gpui::Modifiers::none());
                    cx.run_until_parked();
                }
            }
            view.update(cx, |app, _| {
                assert_eq!(app.live.tuning.env, "MULLION_LOSSY_TEXTURES=1");
                assert_eq!(app.live.game_caches.removing, None);
            });
        }
    }

    // Each environment variable has a row with Edit and Remove; Edit turns that row into a field holding the variable
    // as it was written, and Cancel turns it back. Without a backend nothing is saved, and what was typed stays.
    #[gpui::test]
    fn environment_variables_are_listed_one_by_one(cx: &mut gpui::TestAppContext) {
        let (view, cx) = game_settings_window(cx, super::GameSettingsTab::Advanced);
        let env = r#"MULLION_ASYNC_PSO=1 DXVK_CONFIG="dxvk.maxFrameRate = 60" -WINEDEBUG"#;
        view.update(cx, |app, cx| {
            app.live.tuning.env = env.into();
            cx.notify();
        });
        cx.run_until_parked();
        let click = |cx: &mut gpui::VisualTestContext, selector: &'static str| {
            let center = cx.debug_bounds(selector).expect(selector).center();
            cx.simulate_click(center, gpui::Modifiers::none());
            cx.run_until_parked();
        };
        assert!(cx.debug_bounds("game-env-edit-2").is_some());
        assert!(cx.debug_bounds("game-env-remove-3").is_none());
        click(cx, "game-env-edit-1");
        view.update(cx, |app, cx| {
            let (name, input) = app.env_edit.as_ref().expect("the row is a field");
            assert_eq!(name, "DXVK_CONFIG");
            assert_eq!(
                input.read(cx).content.as_ref(),
                r#"DXVK_CONFIG="dxvk.maxFrameRate = 60""#
            );
        });
        assert!(cx.debug_bounds("game-env-remove-2").is_some());
        click(cx, "game-env-edit-cancel");
        view.update(cx, |app, cx| {
            assert!(app.env_edit.is_none());
            let [add, _, _] = app.tuning_inputs.clone().expect("the fields are made");
            add.update(cx, |input, _| input.content = "A=1".into());
        });
        click(cx, "game-env-add");
        click(cx, "game-env-remove-0");
        view.update(cx, |app, cx| {
            assert_eq!(app.live.tuning.env, env);
            let [add, _, _] = app.tuning_inputs.clone().expect("the fields are made");
            assert_eq!(add.read(cx).content.as_ref(), "A=1");
        });
        // a long value leaves the buttons in the narrowest window
        view.update(cx, |app, cx| {
            app.live.tuning.env = format!("LONG={} A=1", "x".repeat(600));
            cx.notify();
        });
        cx.simulate_resize(gpui::size(gpui::px(720.0), gpui::px(2400.0)));
        cx.run_until_parked();
        let long = cx.debug_bounds("game-env-remove-0").expect("drawn");
        let short = cx.debug_bounds("game-env-remove-1").expect("drawn");
        assert!(f32::from(long.right()) < 720.0 && long.right() == short.right());
        assert!(long.bottom() <= short.top());
    }

    /// The Collection grid has a scroll bar that can be dragged, below the header the page scrolls under, and another
    /// page starts at its top (discussion 907).
    #[gpui::test]
    fn the_collection_grid_has_a_scroll_bar_to_drag(cx: &mut gpui::TestAppContext) {
        let games: Vec<super::LibGame> = (0..80)
            .map(|index| super::LibGame {
                appid: 1000 + index,
                name: format!("Game {index}"),
                installed: true,
                ..Default::default()
            })
            .collect();
        let (view, cx) = cx.add_window_view(move |_, _| {
            let mut app = MetalSharpApp::new();
            app.games = games.clone();
            app.selected_game = 0;
            app.active_tab = super::LibraryTab::Collection;
            app.liquid_glass = false;
            app.window_glass = Some(false);
            app
        });
        cx.simulate_resize(gpui::size(gpui::px(1280.0), gpui::px(800.0)));
        cx.run_until_parked();
        view.update(cx, |_, cx| cx.notify());
        cx.run_until_parked();
        let offset = |cx: &mut gpui::VisualTestContext| {
            view.update(cx, |app, _| -f32::from(app.collection_scroll.offset().y))
        };
        let header = view.update(cx, |app, _| app.page_top_inset);
        const THUMB: &str = "library-collection-scrollbar-thumb";
        let thumb = cx.debug_bounds(THUMB).expect("a long page has a bar");
        assert!(header > 0.0 && f32::from(thumb.top()) >= header);
        assert_eq!(offset(cx), 0.0);
        assert!(cx.debug_bounds("collection-card-0").is_some());
        assert!(cx.debug_bounds("collection-card-79").is_none());

        let from = thumb.center();
        let to = gpui::point(from.x, from.y + gpui::px(150.0));
        cx.simulate_mouse_down(from, gpui::MouseButton::Left, gpui::Modifiers::none());
        for step in [3.0, 150.0] {
            let at = gpui::point(from.x, from.y + gpui::px(step));
            cx.simulate_mouse_move(at, gpui::MouseButton::Left, gpui::Modifiers::none());
        }
        cx.simulate_mouse_up(to, gpui::MouseButton::Left, gpui::Modifiers::none());
        cx.run_until_parked();
        assert!(offset(cx) > 300.0, "dragged to {}", offset(cx));
        let moved = cx.debug_bounds(THUMB).expect("still a long page").top() - thumb.top();
        assert!((f32::from(moved) - 150.0).abs() < 4.0, "moved {moved:?}");

        view.update(cx, |app, cx| {
            let bottom = app.collection_scroll.max_offset().height;
            app.collection_scroll
                .set_offset(gpui::point(gpui::px(0.), -bottom));
            cx.notify();
        });
        cx.run_until_parked();
        let last = cx
            .debug_bounds("collection-card-79")
            .expect("last row mounted");
        assert!(f32::from(last.top()) < 800.0 && f32::from(last.bottom()) > header);
        // GPUI retains debug bounds from older frames. The card's last recorded
        // position must not have followed the scroll far outside the viewport.
        assert!(f32::from(cx.debug_bounds("collection-card-0").unwrap().bottom()) > -800.0);

        view.update(cx, |app, cx| {
            app.page = super::LibraryPage::Gog;
            cx.notify();
        });
        cx.run_until_parked();
        assert_eq!(offset(cx), 0.0);
    }

    /// A store's game has a field for launch arguments, and every game one for a resolution of its own, which shows
    /// the saved size unless it is one of the choices (discussion 907).
    #[gpui::test]
    fn launch_arguments_and_a_custom_resolution_have_fields(cx: &mut gpui::TestAppContext) {
        let (view, cx) = game_settings_window(cx, super::GameSettingsTab::Advanced);
        cx.simulate_resize(gpui::size(gpui::px(1280.0), gpui::px(2400.0)));
        cx.run_until_parked();
        assert!(cx.debug_bounds("game-tuning-save-args").is_some());
        view.update(cx, |app, cx| {
            app.live.tuning.launch_args = "-dx11 \"two words\"".into();
            app.fill_tuning_inputs(cx);
            let [_, _, args] = app.tuning_inputs.clone().expect("the fields are made");
            assert_eq!(args.read(cx).content.as_ref(), "-dx11 \"two words\"");

            app.game_settings_tab = super::GameSettingsTab::Presentation;
            let field = app.resolution_input.clone().expect("the field is made");
            for (saved, shown) in [
                ("default", ""),
                ("1600x1000", "1600x1000"),
                ("1920x1080", ""),
            ] {
                app.live.game_resolution = saved.into();
                app.fill_resolution_input(cx);
                assert_eq!(field.read(cx).content.as_ref(), shown);
            }
            cx.notify();
        });
        cx.run_until_parked();
        assert!(
            cx.debug_bounds("game-setting-custom-resolution-save")
                .is_some()
        );
    }

    // #833: a GOG, Windows Programs or Game Jolt Collection card's gear selects that game and opens its settings,
    // as the Steam Collection grid's gear does
    #[gpui::test]
    fn a_store_collection_card_opens_its_game_settings(cx: &mut gpui::TestAppContext) {
        let deck = |source: &str, id: &str, appid: u64| super::LibGame {
            appid,
            name: format!("{source} {id}"),
            installed: true,
            source: Some(source.to_owned()),
            external_id: Some(id.to_owned()),
            ..Default::default()
        };
        let games = vec![
            deck("gog", "1207658924", 11),
            deck("gog", "1207658925", 12),
            deck("windows", "app-1", 13),
            deck("gamejolt", "gamejolt_1a2b", 14),
        ];
        assert_eq!(super::deck_game_index(&games, "gog", "1207658925"), Some(1));
        assert_eq!(
            super::deck_game_index(&games, "gamejolt", "gamejolt_1a2b"),
            Some(3)
        );
        // the same id under another source is another game
        assert_eq!(super::deck_game_index(&games, "gog", "Fortnite"), None);
        let (view, cx) = cx.add_window_view(move |_, _| {
            let mut app = MetalSharpApp::new();
            app.games = games.clone();
            app.selected_game = 0;
            // Liquid Glass draws through the native window, which a test window has not: the plain look, a setting
            app.liquid_glass = false;
            app.window_glass = Some(false);
            app
        });
        view.update(cx, |app, cx| {
            app.open_deck_game_settings("windows", "app-1", cx);
            assert!(app.game_settings_open);
            assert_eq!(app.selected_game, 2);
            // a Windows program's settings have its Name and Launch arguments fields
            assert!(app.sharp_setting_inputs.is_some());
            app.game_settings_open = false;
            // a card the page doesn't list opens nothing
            app.open_deck_game_settings("gog", "missing", cx);
            assert!(!app.game_settings_open);
            assert_eq!(app.selected_game, 2);
        });
    }

    #[test]
    fn narrow_library_uses_short_search_copy() {
        assert_eq!(super::library_search_placeholder(720.0), "Search");
        assert_eq!(super::library_search_placeholder(800.0), "Search");
        assert_eq!(super::library_search_placeholder(1040.0), "Search games…");
        let app = MetalSharpApp::new();
        assert!(!app.streaming_open && !app.streaming_installed && !app.streaming_running);
        assert!(!app.live.enabled);
    }

    #[test]
    fn space_theme_is_galaxy_purple_and_leaves_other_themes_unchanged() {
        let space = super::PreviewTheme::Space;
        assert!(super::PreviewTheme::ALL.contains(&space));
        assert_eq!(space.label(), "Space");
        assert_eq!(space.storage_id(), "space");
        assert_eq!(space.dock_glow(), 0x8a3dff);
        assert_eq!(space.page_bg(), 0x0a0818);
        let icon = std::fs::read_to_string(super::asset_path("theme-galaxy.svg")).unwrap();
        assert!(icon.starts_with("<svg") && icon.contains("currentColor"));
        for theme in super::PreviewTheme::ALL {
            // Dark and Light are black and white UIs (black_and_white_themes); Ocean, Honey and Neon have
            // backgrounds of their own, as Space has
            if matches!(
                theme,
                super::PreviewTheme::Space
                    | super::PreviewTheme::Dark
                    | super::PreviewTheme::Light
                    | super::PreviewTheme::Ocean
                    | super::PreviewTheme::Honey
                    | super::PreviewTheme::Neon
            ) {
                continue;
            }
            assert_eq!(theme.page_bg(), 0x111416);
            assert_eq!(theme.page_bg_raised(), 0x1a1d20);
            assert_eq!(theme.chrome_ink(), (0x0d1018, 0x07080d));
        }
    }

    #[test]
    fn black_and_white_themes() {
        use crate::page_palette::Tone;
        // Light: a white UI with black text
        let light = super::PreviewTheme::Light;
        assert_eq!(light.control_text(), 0x000000);
        assert_eq!(light.hero_title(), 0x000000);
        assert_eq!(light.page_bg(), 0xffffff);
        assert_eq!(light.control_bg(), 0xffffff);
        assert_eq!(light.menu_bg(), 0xffffff);
        assert_eq!(light.button_border(), 0xd4d4d4);
        assert_eq!(light.dock_glow(), 0x4db8ff);
        assert_eq!(light.tone(), Tone::White);
        // Dark: a black UI with white text
        let dark = super::PreviewTheme::Dark;
        assert_eq!(dark.control_text(), 0xffffff);
        assert_eq!(dark.hero_title(), 0xffffff);
        assert_eq!(dark.page_bg(), 0x000000);
        assert_eq!(dark.control_bg(), 0x000000);
        assert_eq!(dark.chrome_ink(), (0x080808, 0x000000));
        assert_eq!(dark.tone(), Tone::Black);
        // the color themes keep their colors; Skeleton is gone, and Lava is a calm cabernet
        assert_eq!(super::PreviewTheme::Forest.tone(), Tone::Keep);
        assert_eq!(super::PreviewTheme::ALL.len(), 10);
        assert!(
            super::PreviewTheme::ALL
                .iter()
                .all(|theme| theme.storage_id() != "skeleton")
        );
        assert_eq!(super::PreviewTheme::Lava.accent(), 0xb0394d);
        for theme in super::PreviewTheme::ALL {
            assert!(!theme.storage_id().is_empty());
        }
    }

    #[test]
    fn search_filters_games_and_scrolls_only_matching_results() {
        let mut app = MetalSharpApp::new();
        app.search_query = "  PORTAL  ".into();
        assert_eq!(app.matching_games(), vec![5]);
        app.search_query = "no game matches this".into();
        assert!(app.matching_games().is_empty());
        app.search_query.clear();
        assert_eq!(app.matching_games().len(), super::LIBRARY_GAMES.len());
    }

    /// The preview's app in a test window, plain instead of in glass, which needs a native window
    fn pad_window(
        cx: &mut gpui::TestAppContext,
        size: (f32, f32),
    ) -> (gpui::Entity<MetalSharpApp>, &mut gpui::VisualTestContext) {
        let (view, cx) = cx.add_window_view(|_, _| {
            let mut app = MetalSharpApp::new();
            app.liquid_glass = false;
            app.window_glass = Some(false);
            app.low_performance = true;
            app
        });
        cx.simulate_resize(gpui::size(gpui::px(size.0), gpui::px(size.1)));
        cx.run_until_parked();
        (view, cx)
    }

    fn pad_press(cx: &mut gpui::VisualTestContext, button: crate::pad::Button) {
        cx.update(|window, cx| crate::pad::button(button, window, cx));
        cx.run_until_parked();
    }

    fn pad_on(cx: &mut gpui::VisualTestContext) -> String {
        cx.update(|window, _| crate::pad::testing::on(window))
            .unwrap_or_default()
    }

    // On every page, tab, menu and dialog, the D-pad gets to everything that can be pressed there.
    #[gpui::test]
    fn a_gamepad_gets_to_everything(cx: &mut gpui::TestAppContext) {
        use super::live_impl::UpdateDialog;
        use crate::library_model::LibraryPage;
        use crate::pad::Button;
        let mut all = Vec::new();
        // the headset's window, the smallest and a usual one
        for size in [(1120.0, 720.0), (720.0, 640.0), (1440.0, 864.0)] {
            let (view, cx) = pad_window(cx, size);
            let mut check = |cx: &mut gpui::VisualTestContext, what: &str, least: usize| {
                let (count, lost) = cx.update(|window, _| crate::pad::testing::lost(window));
                if count < least {
                    all.push(format!("{size:?} {what}: only {count} places"));
                }
                all.extend(lost.iter().map(|lost| format!("{size:?} {what}: {lost}")));
            };
            pad_press(cx, Button::Press);
            for menu in ["theme", "language", "steam", "art", "pipeline"] {
                view.update(cx, |app, cx| {
                    app.close_library_menus();
                    match menu {
                        "theme" => app.theme_menu_open = true,
                        "language" => {
                            app.theme_menu_open = true;
                            app.language_menu_open = true;
                        }
                        "steam" => app.steam_options_open = true,
                        "art" => app.art_menu = Some(super::ArtMenuAnchor::Card),
                        _ => app.pipeline_menu_open = true,
                    }
                    cx.notify();
                });
                cx.run_until_parked();
                check(cx, &format!("{menu} menu"), 1);
                pad_press(cx, Button::Back);
                view.update(cx, |app, _| {
                    assert!(
                        !app.theme_menu_open
                            && !app.steam_options_open
                            && app.art_menu.is_none()
                            && !app.pipeline_menu_open,
                        "Back closes the {menu} menu"
                    );
                });
                assert_eq!(pad_on(cx), "play-cards", "after the {menu} menu");
            }
            pad_press(cx, Button::Menu);
            for tab in 0..5 {
                check(cx, &format!("settings {tab}"), 6);
                pad_press(cx, Button::Next);
            }
            pad_press(cx, Button::Back);
            view.update(cx, |app, _| assert!(!app.settings_open));
            pad_press(cx, Button::Options);
            view.update(cx, |app, _| assert!(app.game_settings_open));
            for tab in 0..6 {
                check(cx, &format!("game settings {tab}"), 6);
                pad_press(cx, Button::Next);
            }
            pad_press(cx, Button::Back);
            view.update(cx, |app, _| assert!(!app.game_settings_open));
            for dialog in [
                "vr",
                "streaming",
                "new",
                "choose",
                "notice",
                "welcome",
                "uninstall",
                "game",
            ] {
                view.update(cx, |app, cx| {
                    match dialog {
                        "vr" => {
                            app.live.vr_headset = super::live_impl::VrHeadset {
                                loaded: true,
                                headset: "quest-3s".into(),
                                installed: true,
                                models: vec![super::live_impl::VrHeadsetModel {
                                    key: "quest-3s".into(),
                                    name: "Meta Quest 3S".into(),
                                    driver: "alvr".into(),
                                    streamed: true,
                                    display: false,
                                }],
                                ..Default::default()
                            };
                            app.game_settings_open = true;
                            app.vr_setup_open = true;
                        }
                        "streaming" => app.streaming_open = true,
                        "new" => app.live.update_dialog = Some(UpdateDialog::WhatsNew),
                        "choose" => app.live.update_dialog = Some(UpdateDialog::Choose),
                        "notice" => app.live.update_dialog = Some(UpdateDialog::ArmNotice),
                        "welcome" => app.live.fex_welcome_page = Some(1),
                        "uninstall" => {
                            app.uninstall_prompt = Some(super::drive_impl::UninstallPrompt {
                                page: LibraryPage::Ubisoft,
                                folder: Some("/Volumes/Games".into()),
                                delete_games: false,
                                busy: false,
                            })
                        }
                        _ => app.game_uninstall_prompt = app.featured_game(),
                    }
                    cx.notify();
                });
                cx.run_until_parked();
                check(cx, dialog, 1);
                pad_press(cx, Button::Back);
                if dialog == "vr" {
                    assert!(
                        pad_on(cx).starts_with("game-settings-tab"),
                        "under the headset's setup"
                    );
                    pad_press(cx, Button::Back);
                }
                view.update(cx, |app, _| {
                    assert!(
                        !app.vr_setup_open
                            && !app.streaming_open
                            && app.live.update_dialog.is_none()
                            && app.live.fex_welcome_page.is_none()
                            && app.uninstall_prompt.is_none()
                            && app.game_uninstall_prompt.is_none(),
                        "Back closes {dialog}"
                    );
                });
                assert_eq!(pad_on(cx), "play-cards", "after {dialog}");
            }
            // another page leaves the preview without its sample games
            let mut pages = LibraryPage::LAUNCHERS.to_vec();
            pages.push(LibraryPage::Logs);
            for page in pages {
                for collection in [false, true] {
                    view.update(cx, |app, cx| {
                        app.set_page(page, cx);
                        if collection && page != LibraryPage::Logs {
                            app.set_page_collection(true, cx);
                        }
                    });
                    cx.run_until_parked();
                    cx.update(|window, _| crate::pad::testing::start_over(window));
                    check(cx, &format!("{} collection {collection}", page.label()), 3);
                }
            }
            for step in 0..3 {
                view.update(cx, |app, cx| {
                    app.show_setup = true;
                    app.step = step;
                    cx.notify();
                });
                cx.run_until_parked();
                check(cx, &format!("setup {step}"), 1);
            }
        }
        assert!(all.is_empty(), "{:#?}", all);
    }

    // The cards turn with left and right, a field is typed in with the keyboard on the screen, and a file is chosen in
    // MetalSharp's own window.
    #[gpui::test]
    fn a_gamepad_plays_types_and_chooses_files(cx: &mut gpui::TestAppContext) {
        use crate::pad::{Button, Dir};
        cx.update(crate::search_input::register_keys);
        let (view, cx) = pad_window(cx, (1120.0, 720.0));
        pad_press(cx, Button::Press);
        assert_eq!(pad_on(cx), "play-cards");
        assert!(
            view.update(cx, |app, _| !app.playing()),
            "the first press only wakes it"
        );
        let before = view.update(cx, |app, _| app.selected_game);
        pad_press(cx, Button::Go(Dir::Right));
        assert_eq!(view.update(cx, |app, _| app.selected_game), before + 1);
        assert_eq!(pad_on(cx), "play-cards");
        pad_press(cx, Button::Go(Dir::Left));
        assert_eq!(view.update(cx, |app, _| app.selected_game), before);

        for _ in 0..12 {
            if pad_on(cx).contains("search") {
                break;
            }
            pad_press(cx, Button::Go(Dir::Up));
        }
        assert!(pad_on(cx).contains("search"), "{}", pad_on(cx));
        pad_press(cx, Button::Press);
        cx.run_until_parked();
        // the first step only shows the key it is on, G
        for button in [
            Button::Go(Dir::Right),
            Button::Press,
            Button::Go(Dir::Right),
            Button::Press,
            Button::Press,
            Button::Options,
            Button::Switch,
        ] {
            pad_press(cx, button);
        }
        assert_eq!(view.update(cx, |app, _| app.search_query.clone()), "gh ");
        for _ in 0..3 {
            pad_press(cx, Button::Options);
        }
        pad_press(cx, Button::Back);
        assert_eq!(view.update(cx, |app, _| app.search_query.clone()), "");
        assert!(
            pad_on(cx).contains("search"),
            "typing is over: {}",
            pad_on(cx)
        );

        let dir = std::env::temp_dir().join(format!("metalsharp-pad-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("game.exe"), b"").unwrap();
        cx.executor().allow_parking();
        for (buttons, chosen) in [
            (vec![Button::Back], None),
            (
                vec![Button::Go(Dir::Down), Button::Press],
                Some(dir.join("game.exe")),
            ),
        ] {
            let ask = crate::file_picker::Ask::new(crate::file_picker::What::File, "A game")
                .files("exe", &["exe"])
                .from(Some(dir.clone()));
            let answer = cx.update(|_, cx| cx.spawn(async move |cx| ask.one(cx).await));
            cx.run_until_parked();
            assert_eq!(pad_on(cx), "pick-up-0");
            for button in buttons {
                pad_press(cx, button);
            }
            assert_eq!(cx.executor().block_test(answer), chosen);
            assert!(pad_on(cx).contains("search"), "{}", pad_on(cx));
        }
        std::fs::remove_dir_all(&dir).unwrap();
    }

    #[test]
    fn sample_library_has_twenty_distinct_games_with_bundled_artwork() {
        let assets = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("assets");
        let mut names = std::collections::HashSet::new();
        for (name, cover, hero) in super::LIBRARY_GAMES {
            assert!(names.insert(name), "duplicate game name: {name}");
            for file in [cover, hero] {
                let bytes = std::fs::read(assets.join(file)).expect("bundled image missing");
                assert!(bytes.starts_with(&[0xff, 0xd8]), "not a JPEG: {file}");
            }
        }
        assert_eq!(names.len(), 20);
    }

    #[test]
    fn responsive_dock_fits_and_selection_forms_an_arch() {
        assert_eq!(super::dock_card_lift(2, 2, 5), -16.0);
        assert_eq!(
            super::dock_card_lift(1, 2, 5),
            super::dock_card_lift(3, 2, 5)
        );
        assert_eq!(
            (0..5)
                .map(|slot| super::dock_card_angle(slot, 5))
                .collect::<Vec<_>>(),
            [-6, -3, 0, 3, 6]
        );
    }

    #[test]
    fn setup_page_copy_is_available_for_every_language_option() {
        let locales: HashMap<String, SetupCopy> =
            serde_json::from_str(include_str!("../assets/setup-locales.json")).unwrap();
        assert_eq!(locales.len(), LANGUAGES.len());
        for (code, _) in LANGUAGES {
            let copy = locales
                .get(code)
                .unwrap_or_else(|| panic!("missing {code}"));
            assert_eq!(copy.titles.len(), 3, "invalid titles for {code}");
            assert!(
                !copy.runtime_lede.is_empty(),
                "missing runtime copy for {code}"
            );
            assert!(
                !copy.steam_install_timed_out.is_empty(),
                "missing steam timeout for {code}"
            );
            assert!(
                !copy.downloading_steam.is_empty(),
                "missing steam stage for {code}"
            );
            assert!(!copy.launch.is_empty(), "missing launch label for {code}");
            assert_eq!(copy.steps.len(), 3, "invalid step labels for {code}");
        }
    }
}
