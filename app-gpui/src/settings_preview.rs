//! Categorized Settings overlay. Live controls call the backend and the app's own host actions.
use crate::live::{self, error_text, is_ok};
use crate::pad::Pad as _;
use crate::page_palette::PagePalette;
use crate::toast;
use crate::window_layout::WindowSize;
use gpui::{
    AppContext, Context, EventEmitter, FocusHandle, FontWeight, Render, Window, div, prelude::*,
    px, rgb, rgba,
};
use serde_json::{Value, json};

use std::collections::HashMap;

use crate::i18n::LANGUAGES;

#[derive(Clone, Debug)]
pub enum SettingsPreviewEvent {
    LiquidGlass(bool),
    /// Liquid Glass's transparency, 0–100 %: how much of the art and desktop shows through its panels (#807).
    GlassTransparency(u8),
    Close,
    ReopenSetup,
    LanguageChanged(&'static str),
    /// The update's dialogs: its notes, or the update itself (the choice between its builds)
    WhatsNew,
    StartUpdate,
    /// FEX only: the other build at this version, offered as a switch rather than an update.
    SwitchBuild,
    UpdateStatus(Value),
    /// A Wine runtime was uninstalled; `restart`: it was the active one, so the backend now runs the other.
    RuntimeUninstalled {
        restart: bool,
    },
    SteamApiKeySaved(String, Option<Vec<crate::library_model::LibGame>>),
    ReloadLibrary,
    RefreshLaunchers,
    DeveloperMode(bool),
    LowPerformance(bool),
    ShowHiddenGames(bool),
    /// Library Layout: true for Grid, false for Steam Deck
    LibraryLayout(bool),
    DiscordPresence(bool),
    WindowSize(WindowSize),
    DeviceName(String),
    BackendRestarted,
    /// Data Location's Move, confirmed: the app stops the backend and moves the data folder (ui_data_location.rs).
    MoveData(crate::data_location::Target),
}

/// App-level state the app (`ui.rs`) hands the overlay.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct AppState {
    pub live: bool,
    pub steam_api_key: Option<String>,
    pub device_name: String,
    pub wine_steam_installed: bool,
    pub wine_steam_running: bool,
    pub mac_steam_installed: bool,
    pub mac_steam_running: bool,
    pub backend_connected: bool,
    pub backend_version: Option<String>,
    pub update_status: Option<Value>,
    pub update_downloading: bool,
    pub update_progress: f32,
    pub update_message: String,
    pub developer_mode: bool,
    pub low_performance: bool,
    /// Games hidden in their settings are listed again, and how many are hidden
    pub show_hidden_games: bool,
    pub hidden_games: usize,
    /// Liquid Glass, and whether this Mac has it (macOS 26 and later)
    pub liquid_glass: bool,
    pub liquid_glass_available: bool,
    /// Liquid Glass's transparency, 0–100 % in steps of 10: 0 is the default, tinted look.
    pub glass_transparency: u8,
    /// The game being played shows on the user's Discord profile
    pub discord_presence: bool,
    pub library_grid: bool,
    pub window_size: WindowSize,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum ConfirmAction {
    SwitchToMac,
    ForceKill,
    Uninstall,
    /// FEX: after Mullion's own caches are cleared, Metal's cache that every Mullion game shares.
    ClearMullionShared,
    /// Move the data folder to `move_target`.
    MoveData,
    /// One Wine runtime, "fex" or "regular", uninstalled (the other stays).
    UninstallRuntime(&'static str),
    /// Wine Steam's client deleted; its games and saves stay (#863).
    DeleteWineSteam,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum SettingsCategory {
    General,
    Integrations,
    Storage,
    Updates,
    Advanced,
}

impl SettingsCategory {
    const ALL: [Self; 5] = [
        Self::General,
        Self::Integrations,
        Self::Storage,
        Self::Updates,
        Self::Advanced,
    ];

    fn label_key(self) -> &'static str {
        match self {
            Self::General => "settings.category_general",
            Self::Integrations => "settings.category_integrations",
            Self::Storage => "settings.category_storage",
            Self::Updates => "settings.updates",
            Self::Advanced => "settings.category_advanced",
        }
    }

    fn description_key(self) -> &'static str {
        match self {
            Self::General => "settings.category_general_desc",
            Self::Integrations => "settings.category_integrations_desc",
            Self::Storage => "settings.category_storage_desc",
            Self::Updates => "settings.category_updates_desc",
            Self::Advanced => "settings.category_advanced_desc",
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
enum SettingsSection {
    Device,
    Library,
    SteamAccount,
    SteamRuntime,
    Discord,
    Folders,
    Cache,
    Updates,
    Services,
    Developer,
    DataAccess,
    Danger,
}

impl SettingsSection {
    fn category(self) -> SettingsCategory {
        match self {
            Self::Device | Self::Library => SettingsCategory::General,
            Self::SteamAccount | Self::SteamRuntime | Self::Discord => {
                SettingsCategory::Integrations
            }
            Self::Folders | Self::Cache => SettingsCategory::Storage,
            Self::Updates => SettingsCategory::Updates,
            Self::Services | Self::Developer | Self::DataAccess | Self::Danger => {
                SettingsCategory::Advanced
            }
        }
    }
}

pub struct SettingsPreview {
    pub palette: PagePalette,
    /// The selected page's scroll position, for its scrollbar
    category_scroll: gpui::ScrollHandle,
    pub language: &'static str,
    focus: Option<FocusHandle>,
    locales: HashMap<String, HashMap<String, String>>,
    narrow: bool,
    category: SettingsCategory,
    app: AppState,
    steam_key_input: Option<gpui::Entity<crate::search_input::SearchInput>>,
    graphics_logs: bool,
    retina: bool,
    retina_busy: bool,
    /// Retina changed while Wine Steam was running: it applies once Wine Steam restarts (metalsharp/MetalSharp#797)
    retina_restart: bool,
    ray_tracing: bool,
    ray_tracing_busy: bool,
    exclude_native: bool,
    native_busy: bool,
    backend_restarting: bool,
    /// FEX only: each graphics lane's caches (`lanes` in `/cache/size`), by lane id.
    cache_lanes: Option<Value>,
    /// /runtime/state: which Wine runtimes are installed, and the active one.
    runtime_state: Option<Value>,
    uninstalling_runtime: bool,
    /// Wine Steam is installing from Settings (#863), or its client is being deleted.
    steam_installing: bool,
    steam_deleting: bool,
    confirm: Option<ConfirmAction>,
    /// Data Location: where the data folder is, the drives it can move to, and its size once counted.
    data_location: Option<crate::data_location::Location>,
    data_drives: Vec<crate::data_location::Drive>,
    data_size: Option<u64>,
    move_target: Option<crate::data_location::Target>,
    language_menu: bool,
    uninstalling: bool,
    /// Window position of the language button click; the menu is drawn at
    /// the overlay root (this overlay is itself deferred, so no nested defer).
    language_anchor: gpui::Point<gpui::Pixels>,
    notice: Option<&'static str>,
}

impl Default for SettingsPreview {
    fn default() -> Self {
        Self::new()
    }
}

/// The cache rows of both runtimes: lane id (Mullion is "dxmt"), name, and what the lane keeps. The FEX runtime's
/// has D3DMetal's, the last, where MetalSharp Wine carries it.
const CACHE_LANES: [(&str, &str, &str); 4] = [
    (
        "dxmt",
        "Mullion (DXMT)",
        tn!(
            "Mullion's shader databases per game, and Metal's pipeline cache that every Mullion game shares (cleared only after you confirm)"
        ),
    ),
    (
        "vkd3d",
        "VKD3D-Proton",
        tn!(
            "VKD3D-Proton's pipeline cache and DXVK state caches for games on the VKD3D-Proton lane"
        ),
    ),
    (
        "dxvk",
        "DXVK",
        tn!("DXVK's state caches for games on the DXVK lane"),
    ),
    (
        "d3dmetal",
        "D3DMetal",
        tn!("Metal's shader cache for games on Apple's D3DMetal lane"),
    ),
];

/// The active runtime's cache lanes (Settings shows one row each).
fn cache_lanes() -> &'static [(&'static str, &'static str, &'static str)] {
    if crate::variant::is_fex() && !crate::variant::fex_has_d3dmetal() {
        &CACHE_LANES[..CACHE_LANES.len() - 1]
    } else {
        &CACHE_LANES
    }
}

#[derive(Clone, Copy, Debug)]
struct SettingsLayout {
    width: f32,
    height: f32,
    top: f32,
    gutter: f32,
    sidebar: bool,
}

/**
 * Fit the panel to the logical viewport; macOS handles the display's pixel density.
 *
 * @param width - Available window width in logical points.
 * @param height - Available window height in logical points.
 * @returns Panel bounds and the navigation layout that fits the window.
 */
fn settings_layout(width: f32, height: f32) -> SettingsLayout {
    let gutter = if width < 780.0 { 12.0 } else { 24.0 };
    let panel_width = (width - gutter * 2.0).clamp(280.0, 1180.0);
    let top = (height * 0.045).clamp(16.0, 56.0);
    SettingsLayout {
        width: panel_width,
        height: (height - top - gutter).clamp(240.0, 1000.0),
        top,
        gutter,
        sidebar: width >= 900.0,
    }
}

/**
 * Keeps the language menu inside the viewport, opening upward when space below is limited.
 *
 * @param anchor_y - Language button click position in logical points.
 * @param viewport_height - Available window height in logical points.
 * @returns Menu top and maximum height in logical points.
 */
fn language_menu_bounds(anchor_y: f32, viewport_height: f32) -> (f32, f32) {
    let height = viewport_height.max(0.0);
    let gutter = (height * 0.5).min(8.0);
    let bottom = height - gutter;
    let anchor = anchor_y.clamp(gutter, bottom);
    let below_top = (anchor + 18.0).min(bottom);
    let above_bottom = (anchor - 18.0).max(gutter);
    let below_height = (bottom - below_top).min(360.0);
    let above_height = (above_bottom - gutter).min(360.0);
    if below_height < 120.0 && above_height > below_height {
        (above_bottom - above_height, above_height)
    } else {
        (below_top, below_height)
    }
}

fn format_cache(cache: Option<&Value>) -> (String, bool) {
    let Some(cache) = cache else {
        return ("...".into(), false);
    };
    match cache.get("status").and_then(Value::as_str) {
        Some("missing") => (t!("Missing").into(), false),
        Some("empty") => (t!("Empty").into(), false),
        _ => {
            let size = format_bytes(cache.get("bytes").and_then(Value::as_u64).unwrap_or(0));
            let summary = match cache.get("files").and_then(Value::as_u64).unwrap_or(0) {
                1 => t!("{0} · 1 file", size),
                files => t!("{0} · {1} files", size, files),
            };
            (summary, true)
        }
    }
}

impl SettingsPreview {
    pub fn new() -> Self {
        Self {
            palette: PagePalette::default(),
            category_scroll: gpui::ScrollHandle::new(),
            language: "en",
            focus: None,
            locales: serde_json::from_str(include_str!("../assets/settings-locales.json"))
                .expect("Settings locale data"),
            narrow: false,
            category: SettingsCategory::General,
            app: AppState::default(),
            steam_key_input: None,
            graphics_logs: false,
            retina: false,
            retina_busy: false,
            retina_restart: false,
            ray_tracing: false,
            ray_tracing_busy: false,
            exclude_native: false,
            native_busy: false,
            backend_restarting: false,
            cache_lanes: None,
            runtime_state: None,
            uninstalling_runtime: false,
            steam_installing: false,
            steam_deleting: false,
            confirm: None,
            data_location: None,
            data_drives: Vec::new(),
            data_size: None,
            move_target: None,
            language_menu: false,
            uninstalling: false,
            language_anchor: gpui::Point::default(),
            notice: Some(tn!("Preview mode · changes aren’t saved")),
        }
    }

    /// Create the credential inputs (live builds only).
    pub fn attach_live(&mut self, cx: &mut Context<Self>) {
        if crate::live::Live::get(cx).is_none() {
            return;
        }
        self.notice = None;
        let make = |placeholder: &str, cx: &mut Context<Self>| {
            cx.new(|cx| {
                let mut input = crate::search_input::SearchInput::new(cx);
                input.placeholder = placeholder.to_owned().into();
                input.secret = true;
                input
            })
        };
        let steam_placeholder = self.tr("ui.settings.apiKey").to_string();
        self.steam_key_input = Some(make(&steam_placeholder, cx));
    }

    /// Returns true when visible state changed.
    pub fn sync_app_state(&mut self, app: AppState) -> bool {
        if self.app == app {
            return false;
        }
        self.app = app;
        true
    }

    pub fn open(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        if self.focus.is_none() {
            self.focus = Some(cx.focus_handle());
        }
        if let Some(focus) = &self.focus {
            window.focus(focus);
        }
        if self.app.live {
            // SettingsOverlay onMounted.
            if let (Some(input), Some(key)) =
                (&self.steam_key_input, self.app.steam_api_key.clone())
            {
                input.update(cx, |input, cx| {
                    input.content = key.into();
                    cx.notify();
                });
            }
            self.refresh_config(cx);
            self.refresh_cache_sizes(cx);
            self.refresh_runtime_state(cx);
            self.refresh_data_location(cx);
        }
    }

    /// Data Location: where the data folder is and the drives it can go to now; its size is counted off the UI
    /// thread, as it walks every file.
    fn refresh_data_location(&mut self, cx: &mut Context<Self>) {
        let Some(live) = crate::live::Live::get(cx) else {
            return;
        };
        let home = live.home();
        self.data_location = Some(crate::data_location::location(&home));
        self.data_drives = crate::data_location::drives();
        cx.spawn(async move |this, cx| {
            let size = cx
                .background_executor()
                .spawn(async move { crate::data_location::data_size(&home) })
                .await;
            let _ = this.update(cx, |this, cx| {
                this.data_size = Some(size);
                cx.notify();
            });
        })
        .detach();
    }

    /// Data Location's Move buttons: to each other drive, and back to this Mac from a drive.
    fn data_location_control(&self, cx: &mut Context<Self>) -> gpui::Div {
        use crate::data_location::{Location, Target};
        let current = self
            .data_location
            .as_ref()
            .and_then(Location::drive_name)
            .map(str::to_owned);
        let mut control = div()
            .flex()
            .flex_wrap()
            .items_center()
            .justify_end()
            .gap(px(8.));
        if current.is_some() {
            control = control.child(
                self.action_button("move-data-mac", t!("Move to This Mac"), false)
                    .on_press(cx.listener(|s, _, _, cx| {
                        s.move_target = Some(Target::ThisMac);
                        s.confirm = Some(ConfirmAction::MoveData);
                        cx.notify();
                    })),
            );
        }
        for (index, drive) in self.data_drives.iter().enumerate() {
            if current.as_deref() == Some(drive.name.as_str()) {
                continue;
            }
            let drive = drive.clone();
            control = control.child(
                self.action_button(
                    ("move-data-drive", index),
                    t!("Move to {0}", drive.name),
                    false,
                )
                .on_press(cx.listener(move |s, _, _, cx| {
                    s.move_target = Some(Target::Drive(drive.clone()));
                    s.confirm = Some(ConfirmAction::MoveData);
                    cx.notify();
                })),
            );
        }
        control
    }

    fn data_location_text(&self) -> String {
        use crate::data_location::Location;
        let size = self
            .data_size
            .map(|size| format!(" ({})", crate::data_location::format_size(size)))
            .unwrap_or_default();
        match &self.data_location {
            Some(Location::Drive { folder, name }) => {
                t!(
                    "On {0}{1}, in {2}. The drive needs to be connected to use MetalSharp.",
                    name,
                    size,
                    folder.display()
                )
            }
            Some(Location::Disconnected { name, .. }) => {
                t!("On {0}, which isn't connected.", name)
            }
            _ => t!(
                "On this Mac{0}. Moving it to an external drive frees space here; the drive then needs to be connected to use MetalSharp.",
                size
            ),
        }
    }

    fn tr(&self, key: &str) -> gpui::SharedString {
        self.locales
            .get(self.language)
            .and_then(|locale| locale.get(key))
            .or_else(|| self.locales["en"].get(key))
            .cloned()
            .unwrap_or_else(|| key.to_owned())
            .into()
    }

    fn refresh_config(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "GET",
            "/config",
            None,
            live::DEFAULT_TIMEOUT,
            |this, r, cx| {
                if let Some(r) = r.filter(is_ok) {
                    this.apply_config(&r);
                    cx.notify();
                }
            },
        );
    }

    fn apply_config(&mut self, config: &Value) {
        self.graphics_logs = config
            .get("graphicsRuntimeLogs")
            .or_else(|| config.get("graphics_runtime_logs"))
            .and_then(Value::as_bool)
            .unwrap_or(false);
        self.retina = config.get("retinaMode").and_then(Value::as_bool) == Some(true);
        self.ray_tracing = config.get("rayTracing").and_then(Value::as_bool) == Some(true);
        self.exclude_native = config
            .get("excludeNativeMacSteamGames")
            .and_then(Value::as_bool)
            == Some(true);
    }

    fn refresh_cache_sizes(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "GET",
            "/cache/size",
            None,
            live::DEFAULT_TIMEOUT,
            |this, r, cx| {
                if let Some(r) = r.filter(is_ok) {
                    this.cache_lanes = r.get("lanes").cloned();
                    cx.notify();
                }
            },
        );
    }

    fn refresh_runtime_state(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "GET",
            "/runtime/state",
            None,
            live::DEFAULT_TIMEOUT,
            |this, r, cx| {
                if let Some(r) = r.filter(is_ok) {
                    this.runtime_state = Some(r);
                    cx.notify();
                }
            },
        );
    }

    /// Whether `variant`'s runtime is installed, per the last /runtime/state.
    fn runtime_installed(&self, variant: &str) -> bool {
        self.runtime_state
            .as_ref()
            .and_then(|s| s.get(variant))
            .and_then(|v| v.get("installed"))
            .and_then(Value::as_bool)
            == Some(true)
    }

    /// Whether anything of `variant`'s runtime is on disk to uninstall (installed, or only downloaded or partly set
    /// up), per the last /runtime/state. A backend without "present" reports only "installed".
    fn runtime_present(&self, variant: &str) -> bool {
        self.runtime_state
            .as_ref()
            .and_then(|s| s.get(variant))
            .and_then(|v| v.get("present").or_else(|| v.get("installed")))
            .and_then(Value::as_bool)
            == Some(true)
    }

    /// The runtime the backend runs on ("fex" or "regular"), per the last /runtime/state.
    fn active_runtime(&self) -> Option<&str> {
        self.runtime_state
            .as_ref()
            .and_then(|s| s.get("active"))
            .and_then(Value::as_str)
    }

    /// Settings' "Uninstall FEX" / "Uninstall x86_64": that runtime only (the backend refuses the last one).
    fn uninstall_runtime(&mut self, variant: &'static str, cx: &mut Context<Self>) {
        if self.uninstalling_runtime {
            return;
        }
        self.uninstalling_runtime = true;
        let name = if variant == "fex" { "FEX" } else { "x86_64" };
        toast::info(cx, t!("Uninstalling the {0} Wine runtime…", name));
        cx.notify();
        live::call(
            cx,
            "POST",
            "/runtime/uninstall",
            Some(json!({ "variant": variant })),
            std::time::Duration::from_secs(300),
            move |this, r, cx| {
                this.uninstalling_runtime = false;
                match r.as_ref() {
                    Some(r) if is_ok(r) => {
                        toast::success(cx, t!("The {0} Wine runtime is uninstalled", name));
                        let restart = r.get("restart").and_then(Value::as_bool) == Some(true);
                        cx.emit(SettingsPreviewEvent::RuntimeUninstalled { restart });
                    }
                    r => toast::error(
                        cx,
                        t!(
                            "Could not uninstall the {0} Wine runtime: {1}",
                            name,
                            r.and_then(|r| r.get("error"))
                                .and_then(Value::as_str)
                                .unwrap_or(t!("no reply"))
                        ),
                    ),
                }
                this.refresh_runtime_state(cx);
                cx.notify();
            },
        );
    }

    fn save_api_key(&mut self, cx: &mut Context<Self>) {
        let Some(input) = self.steam_key_input.clone() else {
            return;
        };
        let key = input.read(cx).content.trim().to_owned();
        if key.is_empty() {
            toast::error(cx, t!("Please enter a Steam API key"));
            return;
        }
        live::call(
            cx,
            "POST",
            "/steam/save-api-key",
            Some(json!({"key": key})),
            live::DEFAULT_TIMEOUT,
            move |_, r, cx| {
                if !r.as_ref().is_some_and(is_ok) {
                    toast::error(
                        cx,
                        error_text(r.as_ref())
                            .unwrap_or_else(|| t!("Failed to save Steam API key").into()),
                    );
                    return;
                }
                let r = r.unwrap();
                let library = r
                    .get("library")
                    .and_then(|l| crate::library_model::parse_library(Some(l)));
                let total = r
                    .get("library")
                    .and_then(|l| l.get("total"))
                    .and_then(Value::as_u64)
                    .unwrap_or(0);
                cx.emit(SettingsPreviewEvent::SteamApiKeySaved(key.clone(), library));
                if r.get("sync")
                    .and_then(|s| s.get("steam_id_detected"))
                    .and_then(Value::as_bool)
                    == Some(false)
                {
                    toast::error(cx, t!("API key saved, but SteamID was not detected yet"));
                } else {
                    toast::success(cx, t!("API key saved — synced {0} games", total));
                }
            },
        );
    }

    fn change_device_name(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "GET",
            "/setup/device-name",
            None,
            live::DEFAULT_TIMEOUT,
            |_, r, cx| {
                let Some(name) = r
                    .as_ref()
                    .and_then(|r| r.get("name"))
                    .and_then(Value::as_str)
                    .filter(|name| !name.is_empty())
                    .map(str::to_owned)
                else {
                    return;
                };
                cx.emit(SettingsPreviewEvent::DeviceName(name.clone()));
                live::call(
                    cx,
                    "POST",
                    "/setup/save",
                    Some(json!({"deviceName": name})),
                    live::DEFAULT_TIMEOUT,
                    move |_, _, cx| {
                        toast::success(cx, t!("Device name changed to {0}", name));
                    },
                );
            },
        );
    }

    fn set_library_layout(&mut self, grid: bool, cx: &mut Context<Self>) {
        if self.app.library_grid == grid {
            return;
        }
        self.app.library_grid = grid;
        cx.emit(SettingsPreviewEvent::LibraryLayout(grid));
        cx.notify();
    }

    /// Stops Wine Steam and starts it again, so a changed Retina setting reaches it and its games.
    fn restart_wine_steam(&mut self, cx: &mut Context<Self>) {
        self.retina_restart = false;
        cx.notify();
        toast::success(cx, t!("Restarting Wine Steam..."));
        live::call(
            cx,
            "POST",
            "/steam/stop",
            None,
            live::DEFAULT_TIMEOUT,
            |_, r, cx| {
                if !r.as_ref().is_some_and(is_ok) {
                    toast::error(
                        cx,
                        error_text(r.as_ref())
                            .unwrap_or_else(|| t!("Wine Steam did not stop").into()),
                    );
                    cx.emit(SettingsPreviewEvent::RefreshLaunchers);
                    return;
                }
                live::call(
                    cx,
                    "POST",
                    "/steam/launch",
                    None,
                    live::STEAM_LAUNCH_TIMEOUT,
                    |_, r, cx| {
                        if r.as_ref().is_some_and(is_ok) {
                            toast::success(
                                cx,
                                t!("Wine Steam restarted with the new Retina setting"),
                            );
                        } else {
                            toast::error(
                                cx,
                                error_text(r.as_ref())
                                    .unwrap_or_else(|| t!("Failed to start Wine Steam").into()),
                            );
                        }
                        cx.emit(SettingsPreviewEvent::RefreshLaunchers);
                    },
                );
            },
        );
    }

    /// Installs Wine Steam without the setup wizard (#863): /steam/install, then /steam/status until it is in.
    fn install_wine_steam(&mut self, cx: &mut Context<Self>) {
        if self.steam_installing || self.app.wine_steam_installed {
            return;
        }
        self.steam_installing = true;
        toast::info(cx, t!("Installing Wine Steam…"));
        cx.notify();
        live::call(
            cx,
            "POST",
            "/steam/install",
            None,
            live::DEFAULT_TIMEOUT,
            |this, r, cx| {
                if r.as_ref().is_some_and(is_ok) {
                    this.poll_wine_steam_install(std::time::Instant::now(), cx);
                } else {
                    this.steam_installing = false;
                    toast::error(
                        cx,
                        error_text(r.as_ref())
                            .unwrap_or_else(|| t!("Could not install Wine Steam").into()),
                    );
                    cx.notify();
                }
            },
        );
    }

    fn poll_wine_steam_install(&mut self, started: std::time::Instant, cx: &mut Context<Self>) {
        cx.spawn(async move |this, cx| {
            cx.background_executor()
                .timer(std::time::Duration::from_secs(2))
                .await;
            let _ = this.update(cx, move |_, cx| {
                live::call(
                    cx,
                    "GET",
                    "/steam/status",
                    None,
                    live::DEFAULT_TIMEOUT,
                    move |this, r, cx| {
                        let flag = |key: &str| {
                            r.as_ref().and_then(|r| r.get(key)).and_then(Value::as_bool)
                                == Some(true)
                        };
                        if flag("installed") && !flag("installing") {
                            this.steam_installing = false;
                            this.app.wine_steam_installed = true;
                            toast::success(cx, t!("Wine Steam is installed"));
                            cx.emit(SettingsPreviewEvent::RefreshLaunchers);
                            cx.notify();
                        } else if !flag("installing")
                            && started.elapsed() > std::time::Duration::from_secs(20)
                            || started.elapsed() > std::time::Duration::from_secs(900)
                        {
                            this.steam_installing = false;
                            toast::error(cx, t!("Wine Steam did not finish installing"));
                            cx.notify();
                        } else {
                            this.poll_wine_steam_install(started, cx);
                        }
                    },
                );
            });
        })
        .detach();
    }

    /// Settings > Advanced > Danger Zone's "Delete Wine Steam" (#863): its client goes, its games and saves stay.
    fn delete_wine_steam(&mut self, cx: &mut Context<Self>) {
        if self.steam_deleting {
            return;
        }
        self.steam_deleting = true;
        toast::info(cx, t!("Deleting Wine Steam…"));
        cx.notify();
        live::call(
            cx,
            "POST",
            "/launchers/uninstall",
            Some(json!({"launcher": "steam", "delete_games": false})),
            std::time::Duration::from_secs(120),
            |this, r, cx| {
                this.steam_deleting = false;
                if r.as_ref().is_some_and(is_ok) {
                    this.app.wine_steam_installed = false;
                    this.app.wine_steam_running = false;
                    toast::success(cx, t!("Wine Steam is deleted. Its games and saves stay."));
                } else {
                    toast::error(
                        cx,
                        error_text(r.as_ref())
                            .unwrap_or_else(|| t!("Could not delete Wine Steam").into()),
                    );
                }
                cx.emit(SettingsPreviewEvent::RefreshLaunchers);
                cx.notify();
            },
        );
    }

    fn toggle_wine_steam(&mut self, cx: &mut Context<Self>) {
        if self.app.wine_steam_running {
            live::call(
                cx,
                "POST",
                "/steam/stop",
                None,
                live::DEFAULT_TIMEOUT,
                |_, r, cx| {
                    let stopped = r.as_ref().is_some_and(is_ok)
                        && r.as_ref()
                            .and_then(|r| r.get("running"))
                            .and_then(Value::as_bool)
                            == Some(false);
                    if stopped {
                        toast::success(cx, t!("Wine Steam stopped"));
                    } else {
                        toast::error(
                            cx,
                            error_text(r.as_ref())
                                .unwrap_or_else(|| t!("Wine Steam is still running").into()),
                        );
                    }
                    cx.emit(SettingsPreviewEvent::RefreshLaunchers);
                },
            );
        } else {
            toast::success(cx, t!("Starting Wine Steam…"));
            live::call(
                cx,
                "POST",
                "/steam/launch",
                None,
                live::STEAM_LAUNCH_TIMEOUT,
                |_, r, cx| {
                    if r.as_ref().is_some_and(is_ok) {
                        toast::success(cx, t!("Wine Steam started"));
                    } else {
                        toast::error(
                            cx,
                            error_text(r.as_ref())
                                .unwrap_or_else(|| t!("Failed to start Wine Steam").into()),
                        );
                    }
                    cx.emit(SettingsPreviewEvent::RefreshLaunchers);
                },
            );
        }
    }

    fn install_mac_steam(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "POST",
            "/steam/mac-install",
            None,
            live::DEFAULT_TIMEOUT,
            |_, r, cx| {
                if r.as_ref().is_some_and(is_ok) {
                    if r.as_ref()
                        .and_then(|r| r.get("installed"))
                        .and_then(Value::as_bool)
                        == Some(true)
                    {
                        toast::success(cx, t!("macOS Steam is already installed"));
                    } else {
                        toast::success(cx, t!("Steam download page opened"));
                    }
                } else {
                    toast::error(
                        cx,
                        error_text(r.as_ref())
                            .unwrap_or_else(|| t!("Could not open macOS Steam installer").into()),
                    );
                }
                cx.emit(SettingsPreviewEvent::RefreshLaunchers);
            },
        );
    }

    fn toggle_mac_steam(&mut self, cx: &mut Context<Self>) {
        if self.app.mac_steam_running {
            live::call(
                cx,
                "POST",
                "/steam/mac-stop",
                None,
                live::DEFAULT_TIMEOUT,
                |_, r, cx| {
                    let stopped = r.as_ref().is_some_and(is_ok)
                        && r.as_ref()
                            .and_then(|r| r.get("running"))
                            .and_then(Value::as_bool)
                            == Some(false);
                    if stopped {
                        toast::success(cx, t!("Mac Steam stopped"));
                    } else {
                        toast::error(
                            cx,
                            error_text(r.as_ref())
                                .unwrap_or_else(|| t!("Mac Steam is still running").into()),
                        );
                    }
                    cx.emit(SettingsPreviewEvent::RefreshLaunchers);
                },
            );
        } else if self.app.wine_steam_running {
            self.confirm = Some(ConfirmAction::SwitchToMac);
            cx.notify();
        } else {
            self.launch_mac_steam(cx);
        }
    }

    fn launch_mac_steam(&mut self, cx: &mut Context<Self>) {
        toast::success(cx, t!("Starting Mac Steam..."));
        live::call(
            cx,
            "POST",
            "/steam/mac-launch",
            None,
            live::DEFAULT_TIMEOUT,
            |_, r, cx| {
                if r.as_ref().is_some_and(is_ok) {
                    toast::success(cx, t!("Mac Steam started"));
                }
                cx.emit(SettingsPreviewEvent::RefreshLaunchers);
            },
        );
    }

    fn switch_to_mac_steam(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "POST",
            "/steam/stop",
            None,
            live::DEFAULT_TIMEOUT,
            |this, r, cx| {
                let stopped = r.as_ref().is_some_and(is_ok)
                    && r.as_ref()
                        .and_then(|r| r.get("running"))
                        .and_then(Value::as_bool)
                        == Some(false);
                if !stopped {
                    toast::error(
                        cx,
                        error_text(r.as_ref())
                            .unwrap_or_else(|| t!("Wine Steam is still running").into()),
                    );
                    cx.emit(SettingsPreviewEvent::RefreshLaunchers);
                    return;
                }
                this.launch_mac_steam(cx);
            },
        );
    }

    fn restart_backend(&mut self, cx: &mut Context<Self>) {
        if self.backend_restarting {
            return;
        }
        let Some(live) = crate::live::Live::get(cx) else {
            return;
        };
        self.backend_restarting = true;
        toast::success(cx, t!("Restarting game services…"));
        cx.notify();
        cx.spawn(async move |this, cx| {
            let result = cx
                .background_executor()
                .spawn(async move {
                    let started = live.start_backend();
                    (started, live.backend_alive())
                })
                .await;
            let _ = this.update(cx, |this, cx| {
                this.backend_restarting = false;
                match result {
                    (Ok(()), true) => toast::success(cx, t!("Game services restarted")),
                    (Err(error), _) => toast::error(cx, error),
                    _ => toast::error(cx, t!("Game services did not come back")),
                }
                cx.emit(SettingsPreviewEvent::BackendRestarted);
                cx.notify();
            });
        })
        .detach();
    }

    fn force_kill(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "POST",
            "/processes/force-kill",
            Some(json!({})),
            std::time::Duration::from_millis(15_000),
            |_, r, cx| {
                let Some(r) = r else {
                    toast::error(cx, t!("Force kill request failed"));
                    return;
                };
                let count = r
                    .get("terminated_count")
                    .and_then(Value::as_u64)
                    .unwrap_or_else(|| {
                        r.get("terminated")
                            .and_then(Value::as_array)
                            .map_or(0, |a| a.len() as u64)
                            + r.get("killed")
                                .and_then(Value::as_array)
                                .map_or(0, |a| a.len() as u64)
                    });
                if is_ok(&r) {
                    toast::success(
                        cx,
                        if count == 1 {
                            t!("Force killed 1 process").to_owned()
                        } else if count > 0 {
                            t!("Force killed {0} processes", count)
                        } else {
                            t!("No MetalSharp runtime processes found").into()
                        },
                    );
                } else {
                    let errors = r
                        .get("errors")
                        .and_then(Value::as_array)
                        .map_or(0, Vec::len);
                    toast::error(
                        cx,
                        error_text(Some(&r)).unwrap_or_else(|| {
                            t!("Force kill completed with {0} error(s)", errors)
                        }),
                    );
                }
            },
        );
    }

    fn set_graphics_logs(&mut self, enabled: bool, cx: &mut Context<Self>) {
        let previous = self.graphics_logs;
        self.graphics_logs = enabled;
        cx.notify();
        live::call(
            cx,
            "POST",
            "/config",
            Some(json!({"graphicsRuntimeLogs": enabled, "logs": enabled})),
            live::DEFAULT_TIMEOUT,
            move |this, r, cx| {
                if let Some(r) = r.filter(is_ok) {
                    this.apply_config(&r);
                    toast::success(
                        cx,
                        if this.graphics_logs {
                            t!("Graphics runtime logs enabled for future launches")
                        } else {
                            t!("Graphics runtime logs disabled")
                        },
                    );
                } else {
                    this.graphics_logs = previous;
                    toast::error(cx, t!("Failed to save graphics logging setting"));
                }
                cx.notify();
            },
        );
    }

    fn set_retina(&mut self, enabled: bool, cx: &mut Context<Self>) {
        if self.retina_busy || enabled == self.retina {
            return;
        }
        let previous = self.retina;
        self.retina_busy = true;
        self.retina = enabled;
        cx.notify();
        live::call(
            cx,
            "POST",
            "/config",
            Some(json!({"retinaMode": enabled})),
            live::DEFAULT_TIMEOUT,
            move |this, r, cx| {
                if let Some(r) = r.filter(is_ok) {
                    this.apply_config(&r);
                    // Steam games and the Steam client take it at Wine Steam's next start; say so where it stays
                    // in sight, with the restart beside it.
                    this.retina_restart = this.app.wine_steam_running;
                    toast::success(
                        cx,
                        if enabled {
                            t!("Retina rendering enabled")
                        } else {
                            t!("Retina rendering disabled")
                        },
                    );
                } else {
                    this.retina = previous;
                    toast::error(cx, t!("Failed to update Retina rendering"));
                }
                this.retina_busy = false;
                cx.notify();
            },
        );
    }

    fn set_ray_tracing(&mut self, enabled: bool, cx: &mut Context<Self>) {
        if self.ray_tracing_busy || enabled == self.ray_tracing {
            return;
        }
        let previous = self.ray_tracing;
        self.ray_tracing_busy = true;
        self.ray_tracing = enabled;
        cx.notify();
        live::call(
            cx,
            "POST",
            "/config",
            Some(json!({"rayTracing": enabled})),
            live::DEFAULT_TIMEOUT,
            move |this, r, cx| {
                if let Some(r) = r.filter(is_ok) {
                    this.apply_config(&r);
                    toast::success(
                        cx,
                        if enabled {
                            t!("Ray tracing enabled — applies at the next game launch")
                        } else {
                            t!("Ray tracing disabled — applies at the next game launch")
                        },
                    );
                } else {
                    this.ray_tracing = previous;
                    toast::error(cx, t!("Failed to update ray tracing"));
                }
                this.ray_tracing_busy = false;
                cx.notify();
            },
        );
    }

    fn set_exclude_native(&mut self, enabled: bool, cx: &mut Context<Self>) {
        if self.native_busy || enabled == self.exclude_native {
            return;
        }
        let previous = self.exclude_native;
        self.native_busy = true;
        self.exclude_native = enabled;
        cx.notify();
        live::call(
            cx,
            "POST",
            "/config",
            Some(json!({"excludeNativeMacSteamGames": enabled})),
            live::DEFAULT_TIMEOUT,
            move |this, r, cx| {
                if let Some(r) = r.filter(is_ok) {
                    this.apply_config(&r);
                    cx.emit(SettingsPreviewEvent::ReloadLibrary);
                } else {
                    this.exclude_native = previous;
                    toast::error(cx, t!("Failed to update native Steam game visibility"));
                }
                this.native_busy = false;
                cx.notify();
            },
        );
    }

    fn open_folder(&mut self, logs: bool, cx: &mut Context<Self>) {
        let Some(live) = crate::live::Live::get(cx) else {
            return;
        };
        let path = if logs {
            live.home().join("logs")
        } else {
            live.home()
        };
        match crate::host_actions::open_folder(&path) {
            Ok(()) => toast::success(
                cx,
                if logs {
                    t!("Logs folder opened")
                } else {
                    t!("MetalSharp data folder opened")
                },
            ),
            Err(error) => toast::error(
                cx,
                if error.is_empty() {
                    if logs {
                        t!("Failed to open logs").into()
                    } else {
                        t!("Failed to open data folder").into()
                    }
                } else {
                    error
                },
            ),
        }
    }

    fn repair_data_access(&mut self, cx: &mut Context<Self>) {
        let Some(live) = crate::live::Live::get(cx) else {
            return;
        };
        let result = crate::host_actions::verify_data_access(&live.home());
        if is_ok(&result) {
            toast::success(cx, t!("MetalSharp data access verified"));
        } else {
            let first = result
                .get("checks")
                .and_then(Value::as_array)
                .and_then(|checks| {
                    checks
                        .iter()
                        .find(|c| c.get("ok").and_then(Value::as_bool) != Some(true))
                })
                .and_then(|c| c.get("error"))
                .and_then(Value::as_str)
                .map(str::to_owned);
            toast::error(
                cx,
                first.unwrap_or_else(|| t!("MetalSharp data access needs attention").into()),
            );
        }
    }

    /// `lane` is a lane from `cache_lanes()`.
    fn clear_cache(&mut self, lane: &'static str, cx: &mut Context<Self>) {
        self.clear_cache_with(lane, false, cx);
    }

    /// Mullion's Metal cache that every Mullion game shares, which the user confirmed clearing.
    fn mullion_shared_cache_bytes(&self) -> u64 {
        self.cache_lanes
            .as_ref()
            .and_then(|lanes| lanes.get("dxmt"))
            .and_then(|lane| lane.get("shared_bytes"))
            .and_then(Value::as_u64)
            .unwrap_or(0)
    }

    /// `shared`: also Metal's Mullion cache in the user's cache folder (asked first).
    fn clear_cache_with(&mut self, lane: &'static str, shared: bool, cx: &mut Context<Self>) {
        let Some((id, name, _)) = cache_lanes().iter().find(|(id, ..)| *id == lane) else {
            return;
        };
        let body = json!({"type": "lane", "lane": id, "shared": shared});
        // MetalSharp's own Mullion caches go first; Metal's shared one only once the user agrees.
        let ask_shared = lane == "dxmt" && !shared && self.mullion_shared_cache_bytes() > 0;
        live::call(
            cx,
            "POST",
            "/cache/clear",
            Some(body),
            live::DEFAULT_TIMEOUT,
            move |this, r, cx| {
                if let Some(r) = r.filter(is_ok) {
                    let freed =
                        format_bytes(r.get("bytes_freed").and_then(Value::as_u64).unwrap_or(0));
                    toast::success(cx, t!("{0} cache cleared — {1} freed", name, freed));
                    if ask_shared {
                        this.confirm = Some(ConfirmAction::ClearMullionShared);
                        cx.notify();
                    }
                }
                this.refresh_cache_sizes(cx);
            },
        );
    }

    fn check_for_updates(&mut self, cx: &mut Context<Self>) {
        toast::success(cx, t!("Checking for updates..."));
        live::call(
            cx,
            "GET",
            "/update/check",
            None,
            live::DEFAULT_TIMEOUT,
            |this, r, cx| {
                if let Some(r) = &r {
                    cx.emit(SettingsPreviewEvent::UpdateStatus(r.clone()));
                    this.app.update_status = Some(r.clone());
                }
                match r.as_ref() {
                    Some(r)
                        if is_ok(r)
                            && r.get("available").and_then(Value::as_bool) == Some(true) =>
                    {
                        toast::success(
                            cx,
                            t!(
                                "Update available: v{0}",
                                r.get("latest_version")
                                    .and_then(Value::as_str)
                                    .unwrap_or("")
                            ),
                        )
                    }
                    Some(r) if is_ok(r) => toast::success(cx, t!("You're up to date!")),
                    _ => toast::error(cx, t!("Could not check for updates")),
                }
                cx.notify();
            },
        );
    }

    /// main `app:uninstall` after confirmation. Everything slow (process
    /// teardown, backend stop, deletion) runs off the UI thread; the result
    /// dialog runs on the main thread, as AppKit requires.
    fn uninstall(&mut self, cx: &mut Context<Self>) {
        let Some(live) = crate::live::Live::get(cx) else {
            return;
        };
        if self.uninstalling {
            return;
        }
        self.uninstalling = true;
        toast::info(cx, t!("Uninstalling MetalSharp…"));
        cx.notify();
        cx.spawn(async move |_, cx| {
            let failures = cx
                .background_executor()
                .spawn(async move {
                    // Stop every managed Wine session (the launchers and their games) so nothing
                    // recreates files in the prefixes.
                    let body = json!({});
                    let _ = live.request(
                        "POST",
                        "/sharp-library/stop-all",
                        Some(&body),
                        std::time::Duration::from_secs(10),
                    );
                    let _ = live.request(
                        "POST",
                        "/processes/force-kill",
                        Some(&body),
                        std::time::Duration::from_secs(15),
                    );
                    live.stop_backend();
                    crate::host_actions::related_data_paths(&live.home())
                        .into_iter()
                        .filter(|path| !crate::host_actions::remove_path(path))
                        .map(|path| path.to_string_lossy().into_owned())
                        .collect::<Vec<_>>()
                })
                .await;
            let trashing = crate::host_actions::schedule_bundle_trash();
            let removed = failures.is_empty();
            let detail = if removed {
                format!(
                    "{} {}\n\n{}",
                    t!(
                        "All MetalSharp-owned Wine prefixes (Steam, Ubisoft, Battle.net, GOG, Epic Games and Windows Programs), bottles, Steam data, runtime, caches and settings have been deleted."
                    ),
                    if trashing {
                        t!("When you close this window, MetalSharp will be moved to the Trash.")
                    } else {
                        t!("Close this window to exit MetalSharp.")
                    },
                    t!("Click OK to close the app.")
                )
            } else {
                format!(
                    "{}\n\n{}",
                    t!(
                        "Some files remain on disk. MetalSharp will not claim that uninstall completed successfully."
                    ),
                    failures.join("\n")
                )
            };
            rfd::AsyncMessageDialog::new()
                .set_title(if removed {
                    t!("MetalSharp Uninstalled")
                } else {
                    t!("MetalSharp Uninstall Incomplete")
                })
                .set_description(detail)
                .set_level(if removed {
                    rfd::MessageLevel::Info
                } else {
                    rfd::MessageLevel::Error
                })
                .set_buttons(rfd::MessageButtons::Ok)
                .show()
                .await;
            let _ = cx.update(|cx| cx.quit());
        })
        .detach();
    }

    fn category_navigation(&self, sidebar: bool, cx: &mut Context<Self>) -> gpui::Div {
        let p = self.palette;
        let mut navigation = div()
            .flex_none()
            .flex()
            .gap(px(5.0))
            .p(px(12.0))
            .bg(rgba((p.hover << 8) | 0x38))
            .when(sidebar, |d| d.w(px(196.0)).h_full().flex_col().border_r_1())
            .when(!sidebar, |d| d.w_full().flex_wrap().border_b_1())
            .border_color(rgba((p.control_text << 8) | 0x12));
        for category in SettingsCategory::ALL {
            let active = self.category == category;
            navigation = navigation.child(
                p.nav_item(
                    ("settings-category", category as usize),
                    self.tr(category.label_key()),
                    active,
                )
                .on_press_tab(
                    active,
                    cx.listener(move |this, _, _, cx| {
                        this.category = category;
                        this.category_scroll
                            .set_offset(gpui::point(px(0.0), px(0.0)));
                        this.language_menu = false;
                        cx.notify();
                    }),
                ),
            );
        }
        navigation
    }

    fn credential_control(&self, cx: &mut Context<Self>) -> gpui::Div {
        let configured = self
            .app
            .steam_api_key
            .as_deref()
            .is_some_and(|k| !k.is_empty());
        let input = self.steam_key_input.clone();
        let field = div()
            .min_w_0()
            .flex_1()
            .h(px(38.0))
            .px(px(10.0))
            .flex()
            .items_center()
            .rounded(px(8.0))
            .border_1()
            .border_color(rgba(self.palette.control_border))
            .bg(rgba((self.palette.control_bg << 8) | 0xb3))
            .text_size(px(13.0))
            .text_color(rgb(self.palette.control_text))
            .overflow_hidden();
        let field = match input {
            Some(input) => field.child(div().w_full().child(input)),
            None => field
                .text_color(rgba((self.palette.control_text << 8) | 0x99))
                .child(self.tr("ui.settings.apiKey")),
        };
        div()
            .w_full()
            .min_w_0()
            .flex()
            .flex_col()
            .items_start()
            .gap(px(10.0))
            .child(
                div()
                    .w_full()
                    .min_w_0()
                    .flex()
                    .items_center()
                    .gap(px(10.0))
                    .child(field)
                    .child(
                        self.action_button("steam-save", t!("Save & Sync"), true)
                            .h(px(38.0))
                            .on_press(cx.listener(|this, _, _, cx| this.save_api_key(cx))),
                    ),
            )
            .child(self.badge(
                self.tr(if configured {
                    "ui.settings.keySaved"
                } else {
                    "ui.settings.noKey"
                }),
                configured,
            ))
    }

    fn language_control(&self, cx: &mut Context<Self>) -> gpui::Div {
        let label = LANGUAGES
            .iter()
            .find(|(code, _)| *code == self.language)
            .map(|(_, name)| *name)
            .unwrap_or("English");
        div().relative().flex_none().child(
            self.action_button("language-pick", label, false)
                .min_w(px(160.0))
                .gap(px(10.0))
                .child(crate::ui::control_icon(
                    "icon-chevron-down.svg",
                    18.0,
                    self.palette.control_text,
                ))
                .on_press(cx.listener(|this, event: &gpui::ClickEvent, _, cx| {
                    this.language_menu = !this.language_menu;
                    this.language_anchor = event.position();
                    cx.notify();
                })),
        )
    }

    /// Language list, drawn at the overlay root below the clicked button.
    fn language_menu_overlay(
        &self,
        height: f32,
        cx: &mut Context<Self>,
    ) -> gpui::Stateful<gpui::Div> {
        let anchor = self.language_anchor;
        let (top, max_height) = language_menu_bounds(f32::from(anchor.y), height);
        let mut menu = div()
            .id("settings-language-list")
            .pad_panel_closed_by(cx.listener(|this, _, _, cx| {
                this.language_menu = false;
                cx.notify();
            }))
            .absolute()
            .top(px(top))
            .left((anchor.x - px(170.0)).max(px(8.0)))
            .w(px(210.0))
            .max_h(px(max_height))
            .scrolls()
            .p(px(6.0))
            .rounded(px(8.0))
            .border_1()
            .border_color(rgba(self.palette.control_border))
            .bg(rgb(self.palette.menu_bg))
            .shadow_lg()
            .on_click(|_, _, cx| cx.stop_propagation());
        for (code, name) in LANGUAGES {
            menu = menu.child(
                div()
                    .id(code)
                    .px(px(9.0))
                    .py(px(7.0))
                    .rounded(px(5.0))
                    .text_color(rgb(self.palette.control_text))
                    .text_size(px(12.0))
                    .cursor_pointer()
                    .hover(|style| style.bg(rgb(self.palette.menu_hover)))
                    .child(name)
                    .on_press(cx.listener(move |this, _, _, cx| {
                        this.language = code;
                        this.language_menu = false;
                        cx.emit(SettingsPreviewEvent::LanguageChanged(code));
                        cx.notify();
                    })),
            );
        }
        menu
    }

    fn confirmation_overlay(&self, cx: &mut Context<Self>) -> gpui::Stateful<gpui::Div> {
        let action = self.confirm.unwrap();
        let (title, copy, confirm): (gpui::SharedString, gpui::SharedString, gpui::SharedString) = match action {
            ConfirmAction::ForceKill => (
                t!("Force Kill Processes").into(),
                t!("Force kill MetalSharp Wine/runtime processes? This can stop active games, installers, and downloads.").into(),
                t!("Force Kill").into(),
            ),
            ConfirmAction::Uninstall => (
                t!("Uninstall MetalSharp?").into(),
                t!("Permanently delete the Steam, Ubisoft, Battle.net, GOG, Epic Games and Windows Programs Wine prefixes, bottles, Steam installation, both Wine runtimes (FEX and x86_64), shader caches, and settings, and move MetalSharp to the Trash? The app will close after cleanup.").into(),
                t!("Uninstall").into(),
            ),
            ConfirmAction::UninstallRuntime(variant) => {
                let (name, other) = if variant == "fex" { ("FEX", "x86_64") } else { ("x86_64", "FEX") };
                (
                    t!("Uninstall the {0} Wine runtime?", name).into(),
                    t!(
                        "Delete the {0} Wine runtime and its shader caches? Your prefixes, games and settings stay, and MetalSharp keeps running on the {1} runtime. You can set {0} up again from the FEX | x86_64 toggle.",
                        name,
                        other
                    )
                    .into(),
                    t!("Uninstall {0}", name).into(),
                )
            }
            ConfirmAction::DeleteWineSteam => (
                t!("Delete Wine Steam?").into(),
                t!("Stop Wine Steam and its games, then delete the Steam client from MetalSharp's Steam prefix? Installed games (steamapps) and saves (userdata) stay, and so does the Rockstar Games Launcher. Install Steam again from Settings > Integrations.").into(),
                t!("Delete Wine Steam").into(),
            ),
            ConfirmAction::SwitchToMac => (
                t!("Switch Steam Client").into(),
                t!("Stop Wine Steam and start Mac Steam?").into(),
                t!("OK").into(),
            ),
            ConfirmAction::ClearMullionShared => (
                t!("Also clear Metal's Mullion cache?").into(),
                t!("MetalSharp's Mullion caches are cleared. Metal also keeps a pipeline cache that every Mullion game shares, including games started outside MetalSharp. Clearing it affects every Mullion game: each rebuilds its shaders the next time it starts.").into(),
                t!("Clear for Every Mullion Game").into(),
            ),
            ConfirmAction::MoveData => {
                let drive = match &self.move_target {
                    Some(crate::data_location::Target::Drive(drive)) => Some(drive.name.clone()),
                    _ => None,
                };
                let size = self
                    .data_size
                    .map(|size| format!(" ({})", crate::data_location::format_size(size)))
                    .unwrap_or_default();
                (
                    match &drive {
                        Some(drive) => t!("Move MetalSharp's data to {0}?", drive),
                        None => t!("Move MetalSharp's data to this Mac?").to_owned(),
                    }
                    .into(),
                    match &drive {
                        Some(drive) => t!(
                            "MetalSharp closes Steam and any running games, copies its data{0} to {1}, checks the copy, and then deletes the original. This can take a while; keep MetalSharp open and the drive connected until it's done.",
                            size,
                            drive
                        ),
                        None => t!(
                            "MetalSharp closes Steam and any running games, copies its data{0} to this Mac, checks the copy, and then deletes the original. This can take a while; keep MetalSharp open and the drive connected until it's done.",
                            size
                        ),
                    }
                    .into(),
                    t!("Move").into(),
                )
            }
        };
        div()
            .id("settings-confirm-backdrop")
            .occlude()
            .absolute()
            .inset_0()
            .flex()
            .items_center()
            .justify_center()
            .p(px(24.0))
            .bg(rgba(crate::page_palette::tca(0x00000088)))
            .on_click(cx.listener(|this, _, _, cx| {
                this.confirm = None;
                cx.stop_propagation();
                cx.notify();
            }))
            .child(
                div()
                    .id("settings-confirm-dialog")
                    .pad_panel_closed_by(cx.listener(|this, _, _, cx| {
                        this.confirm = None;
                        cx.notify();
                    }))
                    .on_click(|_, _, cx| cx.stop_propagation())
                    .w(px(400.0))
                    .max_w_full()
                    .p(px(20.0))
                    .rounded(px(10.0))
                    .border_1()
                    .border_color(rgba(self.palette.control_border))
                    .bg(rgb(self.palette.menu_bg))
                    .text_color(rgb(self.palette.control_text))
                    .flex()
                    .flex_col()
                    .gap(px(14.0))
                    .child(
                        div()
                            .text_size(px(15.0))
                            .font_weight(FontWeight::BOLD)
                            .child(title),
                    )
                    .child(div().text_size(px(12.0)).line_height(px(18.0)).child(copy))
                    .child(
                        div()
                            .flex()
                            .justify_end()
                            .gap(px(8.0))
                            .child(
                                self.action_button("confirm-cancel", t!("Cancel"), false)
                                    .on_press(cx.listener(|this, _, _, cx| {
                                        this.confirm = None;
                                        cx.notify();
                                    })),
                            )
                            .child(self.action_button("confirm-ok", confirm, true).on_press(
                                cx.listener(move |this, _, _, cx| {
                                    this.confirm = None;
                                    if this.app.live {
                                        match action {
                                            ConfirmAction::ForceKill => this.force_kill(cx),
                                            ConfirmAction::Uninstall => this.uninstall(cx),
                                            ConfirmAction::UninstallRuntime(variant) => {
                                                this.uninstall_runtime(variant, cx)
                                            }
                                            ConfirmAction::DeleteWineSteam => {
                                                this.delete_wine_steam(cx)
                                            }
                                            ConfirmAction::SwitchToMac => {
                                                this.switch_to_mac_steam(cx)
                                            }
                                            ConfirmAction::ClearMullionShared => {
                                                this.clear_cache_with("dxmt", true, cx)
                                            }
                                            ConfirmAction::MoveData => {
                                                if let Some(target) = this.move_target.take() {
                                                    cx.emit(SettingsPreviewEvent::MoveData(target));
                                                }
                                            }
                                        }
                                    }
                                    cx.notify();
                                }),
                            )),
                    ),
            )
    }

    fn dismiss(&mut self, cx: &mut Context<Self>) {
        cx.emit(SettingsPreviewEvent::Close);
    }
    fn action_button(
        &self,
        id: impl Into<gpui::ElementId>,
        label: impl Into<gpui::SharedString>,
        primary: bool,
    ) -> gpui::Stateful<gpui::Div> {
        let p = self.palette;
        div()
            .id(id)
            .flex_none()
            .flex()
            .items_center()
            .justify_center()
            .h(px(38.))
            .px(px(13.))
            .rounded(px(8.))
            .border_1()
            .border_color(rgba(if primary {
                (p.accent << 8) | 0xff
            } else {
                p.control_border
            }))
            .bg(rgb(if primary { p.accent } else { p.control_bg }))
            .text_color(rgb(if primary { 0x101416 } else { p.control_text }))
            .text_size(px(14.))
            .font_weight(FontWeight::SEMIBOLD)
            .cursor_pointer()
            .hover(move |s| s.bg(rgb(if primary { p.accent } else { p.hover })))
            .child(label.into())
    }
    fn row(
        &self,
        title: impl Into<gpui::SharedString>,
        desc: impl Into<gpui::SharedString>,
        control: impl IntoElement,
    ) -> gpui::Div {
        self.row_with_desc(title, desc.into(), control)
    }
    /// Description text followed by a link that opens the key page in the
    /// mini browser (same as the setup screen's API key hints).
    fn help_desc(
        &self,
        desc: impl Into<gpui::SharedString>,
        id: &'static str,
        link: &'static str,
        purpose: crate::mini_browser::BrowserPurpose,
        url: &'static str,
    ) -> gpui::Div {
        let p = self.palette;
        // A column, not a wrapping row: the text must shrink and wrap inside
        // the description column instead of running under the controls.
        div()
            .w_full()
            .min_w_0()
            .flex()
            .flex_col()
            .gap(px(2.))
            .child(div().w_full().min_w_0().child(desc.into()))
            .child(
                div()
                    .id(id)
                    .text_color(rgb(p.control_text))
                    .underline()
                    .cursor_pointer()
                    .on_press(move |_, _, cx| crate::ui::open_help(purpose, url, cx))
                    .child(link),
            )
    }
    fn row_with_desc(
        &self,
        title: impl Into<gpui::SharedString>,
        desc: impl IntoElement,
        control: impl IntoElement,
    ) -> gpui::Div {
        self.palette.setting_row(title, desc, control, self.narrow)
    }

    fn credential_row(
        &self,
        title: impl Into<gpui::SharedString>,
        desc: impl IntoElement,
        cx: &mut Context<Self>,
    ) -> gpui::Div {
        div()
            .w_full()
            .min_w_0()
            .py(px(16.0))
            .border_b_1()
            .border_color(rgba((self.palette.control_text << 8) | 0x12))
            .child(
                div()
                    .text_size(px(14.0))
                    .font_weight(FontWeight::SEMIBOLD)
                    .child(title.into()),
            )
            .child(
                div()
                    .mt(px(7.0))
                    .text_size(px(13.0))
                    .line_height(px(20.0))
                    .text_color(rgba((self.palette.control_text << 8) | 0xad))
                    .child(desc),
            )
            .child(div().mt(px(14.0)).child(self.credential_control(cx)))
    }

    fn card(
        &self,
        title: impl Into<gpui::SharedString>,
        content: impl IntoElement,
        danger: bool,
    ) -> gpui::Div {
        let p = self.palette;
        let title: gpui::SharedString = title.into();
        div()
            .min_w_0()
            .px(px(20.0))
            .pt(px(18.0))
            .pb(px(4.0))
            .rounded(px(14.0))
            .border_1()
            .border_color(rgba(if danger {
                0xff70703d
            } else {
                (p.control_text << 8) | 0x14
            }))
            .bg(rgba((p.hover << 8) | if p.light { 0x88 } else { 0x52 }))
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(8.0))
                    .mb(px(4.0))
                    .text_color(rgb(if danger {
                        if p.light { 0xa33131 } else { 0xff8585 }
                    } else {
                        p.control_text
                    }))
                    .text_size(px(16.0))
                    .font_weight(FontWeight::SEMIBOLD)
                    .child(title),
            )
            .child(content)
    }
    fn badge(&self, text: impl Into<gpui::SharedString>, good: bool) -> gpui::Div {
        let (success, warn, success_alpha) = match self.palette.accent {
            0x4db8ff => (0x438f55, 0xa97818, 0x1a),
            0xd6d0c4 => (0xa3b89f, 0xc4b088, 0x24),
            0x6fce88 => (0x6fce88, 0xd8b24b, 0x24),
            0xff9a45 | 0xf23a2e => (0x7cbf6a, 0xffb84d, 0x24),
            0xff66aa => (0x9be34a, 0xffc44d, 0x1f),
            _ => (0x6bbf7a, 0xd8a84b, 0x24),
        };
        let color = if good { success } else { warn };
        div()
            .flex_none()
            .flex()
            .items_center()
            .min_h(px(22.0))
            .px(px(8.0))
            .py(px(2.0))
            .rounded(px(4.0))
            .bg(rgba(
                (color << 8)
                    | if good {
                        success_alpha
                    } else if self.palette.light {
                        0x1a
                    } else {
                        0x24
                    },
            ))
            .text_color(rgb(color))
            .text_size(px(11.0))
            .font_weight(FontWeight::BOLD)
            .child(text.into())
    }
    fn toggle(
        &self,
        id: &'static str,
        enabled: bool,
        cx: &mut Context<Self>,
        f: impl Fn(&mut Self, &mut Context<Self>) + 'static,
    ) -> gpui::Stateful<gpui::Div> {
        self.palette
            .switch(id, enabled)
            .on_press(cx.listener(move |this, _, _, cx| f(this, cx)))
    }
    fn text_control(&self, text: impl Into<gpui::SharedString>) -> gpui::Div {
        div()
            .text_color(rgb(self.palette.control_text))
            .text_size(px(13.))
            .child(text.into())
    }
}
impl EventEmitter<SettingsPreviewEvent> for SettingsPreview {}

impl Render for SettingsPreview {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let p = self.palette;
        let viewport = window.viewport_size();
        let layout = settings_layout(f32::from(viewport.width), f32::from(viewport.height));
        let content_width = layout.width - if layout.sidebar { 244.0 } else { 48.0 };
        self.narrow = content_width < 560.0;
        let app = self.app.clone();
        let steam_row = self.credential_row(
            self.tr("ui.settings.apiKey"),
            self.help_desc(
                self.tr("ui.settingsDesc.apiKey"),
                "settings-steam-api-key-link",
                "steamcommunity.com/dev/apikey",
                crate::mini_browser::BrowserPurpose::SteamApiKeyHelp,
                "https://steamcommunity.com/dev/apikey",
            ),
            cx,
        );
        let device_label = if app.device_name.is_empty() {
            self.tr("ui.settings.notSet").to_string()
        } else {
            app.device_name.clone()
        };
        let device_row = self.row(
            self.tr("ui.settings.deviceName"),
            self.tr("ui.settingsDesc.device"),
            div()
                .flex()
                .items_center()
                .gap(px(8.))
                .child(self.text_control(device_label))
                .child(
                    self.action_button("device-change", self.tr("ui.settings.change"), false)
                        .on_press(cx.listener(|this, _, _, cx| this.change_device_name(cx))),
                ),
        );
        let language_row = self
            .row(
                self.tr("language.label"),
                t!("Choose the language used in MetalSharp."),
                self.language_control(cx),
            )
            .border_b_0();
        let wine_row = self.row(
            self.tr("ui.settings.wineSteam"),
            self.tr("ui.settingsDesc.wineSteam"),
            div()
                .flex()
                .items_center()
                .gap(px(8.))
                .child(if app.wine_steam_installed {
                    self.badge(self.tr("ui.settings.installed"), true)
                } else {
                    self.badge(self.tr("ui.settings.notInstalled"), false)
                })
                .when(app.wine_steam_installed, |d| {
                    d.child(
                        self.action_button(
                            "wine-toggle",
                            if app.wine_steam_running {
                                self.tr("ui.settings.stopSteam")
                            } else {
                                self.tr("ui.settings.startSteam")
                            },
                            false,
                        )
                        .on_press(cx.listener(|this, _, _, cx| this.toggle_wine_steam(cx))),
                    )
                }),
        );
        let installing = self.steam_installing;
        let setup_row = self.row(
            t!("Missing Windows Steam?"),
            t!("Install Wine Steam here, or re-run the setup wizard to install or repair the Steam runtime"),
            div()
                .flex()
                .gap(px(8.))
                .child(
                    self.action_button(
                        "install-wine-steam",
                        if installing {
                            t!("Installing…")
                        } else {
                            t!("Install Steam")
                        },
                        true,
                    )
                    .opacity(if installing { 0.5 } else { 1.0 })
                    .on_press(cx.listener(|this, _, _, cx| this.install_wine_steam(cx))),
                )
                .child(
                    self.action_button("run-setup", t!("Run Setup Wizard"), false).on_press(
                        cx.listener(|_, _, _, cx| cx.emit(SettingsPreviewEvent::ReopenSetup)),
                    ),
                ),
        );
        let mac_row = self.row(
            self.tr("ui.settings.steamMac"),
            self.tr("ui.settingsDesc.macSteam"),
            div()
                .flex()
                .items_center()
                .gap(px(8.))
                .child(if app.mac_steam_installed {
                    self.badge(self.tr("ui.settings.installed"), true)
                } else {
                    self.badge(self.tr("ui.settings.notInstalled"), false)
                })
                .child(
                    self.action_button(
                        "mac-action",
                        if app.mac_steam_installed {
                            if app.mac_steam_running {
                                self.tr("ui.settings.stopSteamMac")
                            } else {
                                self.tr("ui.settings.startSteamMac")
                            }
                        } else {
                            self.tr("ui.settings.installMacSteam")
                        },
                        !app.mac_steam_installed,
                    )
                    .on_press(cx.listener(|this, _, _, cx| {
                        if !this.app.mac_steam_installed {
                            this.install_mac_steam(cx);
                        } else {
                            this.toggle_mac_steam(cx);
                        }
                    })),
                )
                .when(app.mac_steam_installed, |d| {
                    d.child(self.text_control(t!("Exclude native")))
                        .child(
                            self.toggle("exclude-native", self.exclude_native, cx, |s, cx| {
                                let next = !s.exclude_native;
                                s.set_exclude_native(next, cx)
                            }),
                        )
                }),
        );
        let retina = self.row(
            t!("High Resolution (Retina)"),
            if self.retina_restart {
                t!(
                    "Wine Steam is running with the previous setting: restart it to apply Retina to Steam and its \
                     games. Other games take it at their next start; each game can also have its own in its settings."
                )
                .into()
            } else {
                self.tr("ui.settingsDesc.retina")
            },
            div()
                .flex()
                .items_center()
                .gap(px(8.))
                .when(self.retina_restart, |row| {
                    row.child(
                        self.action_button("retina-restart-steam", t!("Restart Wine Steam"), true)
                            .h(px(30.))
                            .text_size(px(12.5))
                            .on_press(cx.listener(|this, _, _, cx| this.restart_wine_steam(cx))),
                    )
                })
                .child(self.toggle("retina-toggle", self.retina, cx, |s, cx| {
                    let next = !s.retina;
                    s.set_retina(next, cx)
                })),
        );
        // The VKD3D-Proton lane (both Wine runtimes): MoltenVK's experimental ray tracing pipelines, for DXR 1.1
        // and feature level 12_2.
        let ray_tracing = Some(()).map(|_| {
            self.row(
                t!("Ray Tracing (VKD3D-Proton)"),
                t!("MoltenVK's experimental ray tracing, so VKD3D-Proton games get DXR 1.1 and feature level 12_2"),
                self.toggle("ray-tracing-toggle", self.ray_tracing, cx, |s, cx| {
                    let next = !s.ray_tracing;
                    s.set_ray_tracing(next, cx)
                }),
            )
        });
        let backend = self.row(
            t!("Game services"),
            t!("Manages game launches and your connected libraries."),
            div()
                .flex()
                .items_center()
                .gap(px(8.))
                .child(if app.backend_connected {
                    self.badge(self.tr("ui.settings.connected"), true)
                } else {
                    self.badge(self.tr("ui.settings.offline"), false)
                })
                .children(
                    app.backend_version
                        .as_ref()
                        .map(|v| self.text_control(format!("v{v}"))),
                )
                .children(
                    crate::variant::is_fex()
                        .then(|| self.text_control(crate::variant::FEX_WINE_LABEL.to_owned())),
                ),
        );
        let restart = self.row(
            t!("Restart game services"),
            t!("Restart game services if a launcher stops responding."),
            self.action_button(
                "restart-backend",
                if self.backend_restarting {
                    self.tr("ui.settings.restarting")
                } else {
                    t!("Restart game services").into()
                },
                false,
            )
            .on_press(cx.listener(|s, _, _, cx| s.restart_backend(cx))),
        );
        let kill = self.row(
            self.tr("ui.settings.forceKill"),
            self.tr("ui.settingsDesc.forceKill"),
            self.action_button("force-kill", self.tr("ui.settings.forceKill"), false)
                .bg(rgba(crate::page_palette::tca(0xff5c5c1f)))
                .border_color(rgba(crate::page_palette::tca(0xff5c5c8c)))
                .text_color(rgb(if p.light { 0xa33131 } else { 0xff8585 }))
                .on_press(cx.listener(|s, _, _, cx| {
                    s.confirm = Some(ConfirmAction::ForceKill);
                    cx.notify()
                })),
        );
        let perf = self.row(
            self.tr("ui.settings.lowPerformance"),
            self.tr("ui.settingsDesc.lowPerformance"),
            div()
                .flex()
                .items_center()
                .gap(px(8.))
                .child(self.badge(
                    if app.low_performance {
                        t!("Reduced Effects")
                    } else {
                        t!("Full Effects")
                    },
                    !app.low_performance,
                ))
                .child(
                    self.toggle("low-performance", app.low_performance, cx, |s, cx| {
                        let next = !s.app.low_performance;
                        s.app.low_performance = next;
                        toast::success(
                            cx,
                            if next {
                                t!("Low Performance Mode enabled")
                            } else {
                                t!("Low Performance Mode disabled")
                            },
                        );
                        cx.emit(SettingsPreviewEvent::LowPerformance(next));
                        cx.notify();
                    }),
                ),
        );
        let hidden_row = self.row(
            t!("Show hidden games"),
            match app.hidden_games {
                0 => t!("Games hidden in Game Settings > Presentation are listed again. None are hidden.")
                    .to_string(),
                1 => t!("Games hidden in Game Settings > Presentation are listed again. 1 game is hidden.")
                    .to_string(),
                count => t!(
                    "Games hidden in Game Settings > Presentation are listed again. {0} games are hidden.",
                    count
                ),
            },
            self.toggle("show-hidden-games", app.show_hidden_games, cx, |s, cx| {
                let next = !s.app.show_hidden_games;
                s.app.show_hidden_games = next;
                cx.emit(SettingsPreviewEvent::ShowHiddenGames(next));
                cx.notify();
            }),
        );
        let discord_row = self.row(
            t!("Show the game I'm playing"),
            t!(
                "The game's name, artwork and how long you have played, on your Discord profile. It needs the Discord \
                 app running on this Mac."
            ),
            self.toggle("discord-presence", app.discord_presence, cx, |s, cx| {
                let next = !s.app.discord_presence;
                s.app.discord_presence = next;
                cx.emit(SettingsPreviewEvent::DiscordPresence(next));
                cx.notify();
            })
            .debug_selector(|| "discord-presence".into()),
        );
        let glass_row = self.row(
            "Liquid Glass",
            if app.liquid_glass_available {
                t!(
                    "macOS 26's translucent look: the window and its panels are frosted glass over your desktop and \
                     the game's art. Off keeps the classic look; Low Performance Mode also turns it off."
                )
            } else {
                t!("macOS 26's translucent look. This Mac has an earlier macOS, so MetalSharp keeps its classic look.")
            },
            self.toggle(
                "liquid-glass",
                app.liquid_glass && app.liquid_glass_available,
                cx,
                |s, cx| {
                    if !s.app.liquid_glass_available {
                        return;
                    }
                    let next = !s.app.liquid_glass;
                    s.app.liquid_glass = next;
                    cx.emit(SettingsPreviewEvent::LiquidGlass(next));
                    cx.notify();
                },
            )
            .opacity(if app.liquid_glass_available { 1.0 } else { 0.45 }),
        );
        // Under Liquid Glass: how clear its panels are, from tinted (0 %) to clear (100 %), as macOS's own
        // Liquid Glass setting goes from Tinted to Clear. A click or a drag along the track sets it, in tens.
        let transparency_row = (app.liquid_glass && app.liquid_glass_available).then(|| {
            let value = app.glass_transparency.min(100);
            let this = cx.weak_entity();
            let mut track = div()
                .id("glass-transparency")
                .pad_dial("glass-transparency", move |dir, _, cx| {
                    let percent = match dir {
                        crate::pad::Dir::Left => value.saturating_sub(10),
                        _ => (value + 10).min(100),
                    };
                    let _ = this.update(cx, |s, cx| {
                        s.app.glass_transparency = percent;
                        cx.emit(SettingsPreviewEvent::GlassTransparency(percent));
                        cx.notify();
                    });
                    true
                }, None)
                .flex()
                .items_center()
                .w(px(170.))
                .h(px(24.))
                .gap(px(2.))
                .cursor_pointer();
            for step in 0..=10u8 {
                let percent = step * 10;
                let set = move |s: &mut Self, cx: &mut Context<Self>| {
                    if s.app.glass_transparency != percent {
                        s.app.glass_transparency = percent;
                        cx.emit(SettingsPreviewEvent::GlassTransparency(percent));
                        cx.notify();
                    }
                };
                track = track.child(
                    div()
                        .id(("glass-transparency-step", step as usize))
                        .flex_1()
                        .h_full()
                        .flex()
                        .items_center()
                        .on_mouse_down(
                            gpui::MouseButton::Left,
                            cx.listener(move |s, _, _, cx| set(s, cx)),
                        )
                        .on_mouse_move(cx.listener(move |s, event: &gpui::MouseMoveEvent, _, cx| {
                            if event.pressed_button == Some(gpui::MouseButton::Left) {
                                set(s, cx)
                            }
                        }))
                        .child(
                            div()
                                .w_full()
                                .h(px(if percent == value { 14. } else { 6. }))
                                .rounded(px(999.))
                                .bg(rgba(if percent <= value {
                                    (p.accent << 8) | 0xff
                                } else {
                                    p.control_border
                                })),
                        ),
                );
            }
            self.row(
                t!("Glass Transparency"),
                t!(
                    "How much of the game's art and your desktop shows through Liquid Glass's panels, such as the \
                     library's: 0 % is the tinted look, higher is clearer, with a lighter blur."
                ),
                div()
                    .flex()
                    .items_center()
                    .gap(px(10.))
                    .child(track)
                    .child(div().w(px(38.)).child(self.text_control(format!("{value}%")))),
            )
        });
        let library_layout = self.row(
            self.tr("ui.settings.libraryLayout"),
            self.tr("ui.settingsDesc.libraryLayout"),
            div()
                .flex()
                .items_center()
                .gap(px(6.))
                .child(
                    self.action_button(
                        "library-layout-deck",
                        self.tr("ui.settings.layoutSteamDeck"),
                        !app.library_grid,
                    )
                    .on_press(cx.listener(|s, _, _, cx| s.set_library_layout(false, cx))),
                )
                .child(
                    self.action_button(
                        "library-layout-grid",
                        self.tr("ui.settings.layoutGrid"),
                        app.library_grid,
                    )
                    .on_press(cx.listener(|s, _, _, cx| s.set_library_layout(true, cx))),
                ),
        );
        let mut window_presets = div().w_full().flex().flex_wrap().gap(px(8.0));
        for preset in WindowSize::ALL {
            window_presets = window_presets.child(
                self.action_button(
                    preset.label_key(),
                    self.tr(preset.label_key()),
                    app.window_size == preset,
                )
                .on_press(cx.listener(move |this, _, _, cx| {
                    this.app.window_size = preset;
                    cx.emit(SettingsPreviewEvent::WindowSize(preset));
                    cx.notify();
                })),
            );
        }
        let window_size = div()
            .w_full()
            .min_w_0()
            .py(px(16.0))
            .border_b_1()
            .border_color(rgba((p.control_text << 8) | 0x12))
            .child(
                div()
                    .text_size(px(14.0))
                    .font_weight(FontWeight::SEMIBOLD)
                    .child(self.tr("settings.window_size")),
            )
            .child(
                div()
                    .mt(px(7.0))
                    .text_size(px(13.0))
                    .line_height(px(20.0))
                    .text_color(rgba((p.control_text << 8) | 0xad))
                    .child(self.tr("settings.window_size_desc")),
            )
            .child(div().mt(px(12.0)).child(window_presets));
        let dev = self.row(
            self.tr("ui.settings.developerTools"),
            self.tr("ui.settingsDesc.developer"),
            self.toggle("developer", app.developer_mode, cx, |s, cx| {
                let next = !s.app.developer_mode;
                s.app.developer_mode = next;
                cx.emit(SettingsPreviewEvent::DeveloperMode(next));
                cx.notify()
            }),
        );
        let logs = self.row(
            self.tr("ui.settings.graphicsLogs"),
            t!("Opt in to Mullion graphics logs for future launches. Off by default to keep routine launches quiet unless requested."),
            div()
                .flex()
                .items_center()
                .gap(px(8.))
                .child(self.badge(
                    if self.graphics_logs {
                        t!("Logs On")
                    } else {
                        t!("Default Off")
                    },
                    !self.graphics_logs,
                ))
                .child(self.toggle("graphics-logs", self.graphics_logs, cx, |s, cx| {
                    let next = !s.graphics_logs;
                    s.set_graphics_logs(next, cx)
                })),
        );
        let folders = self.row(
            self.tr("ui.settings.dataFolder"),
            self.tr("ui.settingsDesc.dataFolder"),
            div()
                .flex()
                .items_center()
                .gap(px(8.))
                .child(
                    self.action_button("open-data", self.tr("ui.settings.openData"), false)
                        .on_press(cx.listener(|s, _, _, cx| s.open_folder(false, cx))),
                )
                .child(
                    self.action_button("open-logs", self.tr("ui.settings.openLogs"), false)
                        .on_press(cx.listener(|s, _, _, cx| s.open_folder(true, cx))),
                ),
        );
        let data_location = self.row(
            self.tr("ui.settings.dataLocation"),
            self.data_location_text(),
            self.data_location_control(cx),
        );
        let repair = self.row(
            self.tr("ui.settings.dataAccess"),
            self.tr("ui.settingsDesc.dataAccess"),
            self.action_button("repair-data", self.tr("ui.settings.repairVerify"), true)
                .on_press(cx.listener(|s, _, _, cx| s.repair_data_access(cx))),
        );
        let cache_row = |this: &Self,
                         id: &'static str,
                         title: gpui::SharedString,
                         desc: gpui::SharedString,
                         cache: Option<&Value>,
                         kind: &'static str,
                         apps: bool,
                         cx: &mut Context<Self>| {
            let (status, good) = format_cache(cache);
            let app_count = cache
                .and_then(|c| c.get("apps"))
                .and_then(Value::as_u64)
                .filter(|n| *n > 0);
            let modified = cache
                .and_then(|c| c.get("last_modified"))
                .and_then(Value::as_str)
                .map(str::to_owned);
            this.row(
                title,
                desc,
                div()
                    .flex()
                    .items_center()
                    .gap(px(8.))
                    .child(this.badge(status, good))
                    .children(app_count.filter(|_| apps).map(|n| match n {
                        1 => this.text_control(t!("1 app").to_owned()),
                        n => this.text_control(t!("{0} apps", n)),
                    }))
                    .children(modified.map(|m| this.text_control(m)))
                    .child(
                        this.action_button(id, this.tr("ui.settings.clear"), false)
                            .on_press(cx.listener(move |s, _, _, cx| s.clear_cache(kind, cx))),
                    ),
            )
        };
        // One row per graphics lane of the active runtime, each with its real size and its own Clear.
        let lane_sizes = self.cache_lanes.clone();
        let lane_rows: Vec<_> = {
            cache_lanes()
                .iter()
                .map(|(lane, name, desc)| {
                    let button: &'static str = match *lane {
                        "dxmt" => "clear-cache-dxmt",
                        "vkd3d" => "clear-cache-vkd3d",
                        "d3dmetal" => "clear-cache-d3dmetal",
                        _ => "clear-cache-dxvk",
                    };
                    cache_row(
                        self,
                        button,
                        t!("{0} Cache", name).into(),
                        crate::i18n::text(desc).into(),
                        lane_sizes.as_ref().and_then(|lanes| lanes.get(*lane)),
                        lane,
                        true,
                        cx,
                    )
                })
                .collect()
        };
        let status = app.update_status.clone().unwrap_or(Value::Null);
        let status_ok = is_ok(&status);
        let available = status_ok && status.get("available").and_then(Value::as_bool) == Some(true);
        let latest = status
            .get("latest_version")
            .and_then(Value::as_str)
            .unwrap_or("")
            .to_owned();
        let current = status
            .get("current_version")
            .and_then(Value::as_str)
            .map(str::to_owned);
        let same_version = !latest.is_empty() && current.as_deref() == Some(latest.as_str());
        let version = self.row(
            self.tr("ui.settings.version"),
            if available {
                gpui::SharedString::from(t!(
                    "v{0} available (current: v{1})",
                    latest,
                    current.clone().unwrap_or_default()
                ))
            } else if status_ok || !app.live {
                self.tr("ui.settings.upToDate")
            } else {
                self.tr("ui.settings.couldNotCheck")
            },
            div()
                .flex()
                .items_center()
                .gap(px(8.))
                .child(self.badge(
                    match current {
                        Some(current) => format!("v{current}"),
                        None => t!("Unknown version").to_owned(),
                    },
                    status_ok,
                ))
                .when(!app.update_downloading, |d| {
                    d.child(
                        self.action_button("check-updates", self.tr("ui.settings.checkNow"), false)
                            .on_press(cx.listener(|s, _, _, cx| s.check_for_updates(cx))),
                    )
                }),
        );
        let update = (available && !app.update_downloading).then(|| {
            self.row(
                self.tr("ui.settings.downloadUpdate"),
                t!("v{0} is ready to download", latest),
                self.action_button(
                    "download-update",
                    self.tr("ui.settings.downloadInstall"),
                    true,
                )
                .on_press(cx.listener(|_, _, _, cx| cx.emit(SettingsPreviewEvent::StartUpdate))),
            )
        });
        let notes = (available && !app.update_downloading).then(|| {
            self.row(
                self.tr("ui.settings.whatsNew"),
                t!("What changed in v{0}", latest),
                self.action_button("update-notes", self.tr("ui.settings.whatsNew"), false)
                    .on_press(cx.listener(|_, _, _, cx| cx.emit(SettingsPreviewEvent::WhatsNew))),
            )
        });
        // The other build (`switch_variant`) at the installed version is a switch, not an update.
        let switch_to_fex = status.get("switch_variant").and_then(Value::as_str) == Some("fex");
        let switch = (crate::variant::app_is_fex()
            && status_ok
            && !available
            && !app.update_downloading
            && status.get("switch_available").and_then(Value::as_bool) == Some(true)
            && same_version)
            .then(|| {
                self.row(
                    t!("Switch build"),
                    if switch_to_fex {
                        t!(
                            "MetalSharp v{0} Arm64 with FEX is also available for this Mac",
                            latest
                        )
                    } else {
                        t!(
                            "MetalSharp v{0} x86_64 is also available for this Mac",
                            latest
                        )
                    },
                    self.action_button("switch-build", t!("Switch…"), false)
                        .on_press(
                            cx.listener(|_, _, _, cx| cx.emit(SettingsPreviewEvent::SwitchBuild)),
                        ),
                )
            });
        let progress = app.update_downloading.then(|| {
            self.row(
                if app.update_message.is_empty() {
                    self.tr("ui.settings.updating")
                } else {
                    app.update_message.clone().into()
                },
                t!("Do not close MetalSharp during an update."),
                div()
                    .flex()
                    .items_center()
                    .gap(px(8.))
                    .child(
                        div()
                            .w(px(120.))
                            .h(px(7.))
                            .rounded(px(999.))
                            .bg(rgb(p.hover))
                            .child(
                                div()
                                    .h(px(7.))
                                    .w(gpui::relative((app.update_progress / 100.).clamp(0.0, 1.0)))
                                    .rounded(px(999.))
                                    .bg(rgb(p.accent)),
                            ),
                    )
                    .child(self.text_control(format!("{}%", app.update_progress.round() as u32))),
            )
        });
        // One runtime only, for a user who wants just one of the two. The inactive one is offered whenever anything
        // of it is on disk, including a download whose setup never finished (#813); the active one only when the
        // other is installed to switch to (the last one goes with "Uninstall MetalSharp").
        let active = self.active_runtime().map(str::to_owned);
        let offered = |variant: &str| {
            let other = if variant == "fex" { "regular" } else { "fex" };
            match active.as_deref() {
                Some(a) if a == variant => self.runtime_installed(other),
                Some(_) => self.runtime_present(variant),
                None => self.runtime_installed("fex") && self.runtime_installed("regular"),
            }
        };
        let runtime_uninstalls: Vec<_> = [
            ("fex", "uninstall-fex", t!("Uninstall FEX"), t!("Delete the FEX Wine runtime (Arm64 with FEX) and its shader caches, keeping the x86_64 one, your prefixes and settings")),
            ("regular", "uninstall-x86_64", t!("Uninstall x86_64"), t!("Delete the x86_64 Wine runtime (Rosetta 2) and its shader caches, keeping the FEX one, your prefixes and settings")),
        ]
        .into_iter()
        .filter(|(variant, ..)| offered(variant))
        .map(|(variant, id, label, desc)| {
            self.row(
                label,
                desc,
                self.action_button(id, label, false)
                    .bg(rgba(crate::page_palette::tca(0xff5c5c1f)))
                    .border_color(rgba(crate::page_palette::tca(0xff5c5c8c)))
                    .text_color(rgb(if p.light { 0xa33131 } else { 0xff8585 }))
                    .on_press(cx.listener(move |s, _, _, cx| {
                        s.confirm = Some(ConfirmAction::UninstallRuntime(variant));
                        cx.notify()
                    })),
            )
        })
        .collect();
        let delete_steam = app.wine_steam_installed.then(|| {
            self.row(
                t!("Delete Wine Steam"),
                t!("Delete the Windows Steam client from MetalSharp's Steam prefix, keeping its installed games and saves"),
                self.action_button("delete-wine-steam", t!("Delete Wine Steam"), false)
                    .bg(rgba(crate::page_palette::tca(0xff5c5c1f)))
                    .border_color(rgba(crate::page_palette::tca(0xff5c5c8c)))
                    .text_color(rgb(if p.light { 0xa33131 } else { 0xff8585 }))
                    .opacity(if self.steam_deleting { 0.5 } else { 1.0 })
                    .on_press(cx.listener(|s, _, _, cx| {
                        s.confirm = Some(ConfirmAction::DeleteWineSteam);
                        cx.notify()
                    })),
            )
        });
        let uninstall = self.row(
            self.tr("ui.settings.uninstall"),
            self.tr("ui.settingsDesc.uninstall"),
            self.action_button("uninstall", self.tr("ui.settings.uninstall"), false)
                .bg(rgba(crate::page_palette::tca(0xff5c5c1f)))
                .border_color(rgba(crate::page_palette::tca(0xff5c5c8c)))
                .text_color(rgb(if p.light { 0xa33131 } else { 0xff8585 }))
                .on_press(cx.listener(|s, _, _, cx| {
                    s.confirm = Some(ConfirmAction::Uninstall);
                    cx.notify()
                })),
        );
        let mut updates = div().child(version);
        if let Some(r) = notes {
            updates = updates.child(r)
        }
        if let Some(r) = update {
            updates = updates.child(r)
        }
        if let Some(r) = switch {
            updates = updates.child(r)
        }
        if let Some(r) = progress {
            updates = updates.child(r)
        }
        let mut sections = vec![
            (
                SettingsSection::Device,
                self.card(
                    self.tr("settings.device_language"),
                    div().child(device_row).child(language_row),
                    false,
                ),
            ),
            (
                SettingsSection::Library,
                self.card(
                    self.tr("settings.library_display"),
                    div()
                        .child(library_layout)
                        .child(window_size)
                        .child(perf)
                        .child(hidden_row)
                        .child(glass_row)
                        .children(transparency_row)
                        .child(retina.border_b_0()),
                    false,
                ),
            ),
            (
                SettingsSection::SteamAccount,
                self.card(
                    self.tr("settings.steamIntegration"),
                    div().child(steam_row.border_b_0()),
                    false,
                ),
            ),
            (
                SettingsSection::SteamRuntime,
                self.card(
                    self.tr("settings.steam"),
                    div()
                        .child(wine_row)
                        .when(!app.wine_steam_installed, |d| d.child(setup_row))
                        .child(mac_row)
                        .children(ray_tracing),
                    false,
                ),
            ),
            (
                SettingsSection::Folders,
                self.card(
                    self.tr("settings.dataPermissions"),
                    div().child(folders).child(data_location.border_b_0()),
                    false,
                ),
            ),
            (
                SettingsSection::Cache,
                self.card(self.tr("settings.cache"), div().children(lane_rows), false),
            ),
            (
                SettingsSection::Updates,
                self.card(self.tr("settings.updates"), updates, false),
            ),
            (
                SettingsSection::Services,
                self.card(
                    self.tr("settings.backend"),
                    div().child(backend).child(restart.border_b_0()),
                    false,
                ),
            ),
            (
                SettingsSection::Developer,
                self.card(
                    self.tr("ui.settings.developerTools"),
                    div().child(dev).when(app.developer_mode, |d| d.child(logs)),
                    false,
                ),
            ),
            (
                SettingsSection::DataAccess,
                self.card(
                    self.tr("ui.settings.dataAccess"),
                    div().child(repair.border_b_0()),
                    false,
                ),
            ),
            (
                SettingsSection::Danger,
                self.card(
                    self.tr("ui.settings.dangerZone"),
                    div()
                        .child(kill)
                        .children(runtime_uninstalls)
                        .children(delete_steam)
                        .child(uninstall.border_b_0()),
                    true,
                ),
            ),
        ];
        if crate::discord::available() {
            sections.push((
                SettingsSection::Discord,
                self.card("Discord", div().child(discord_row.border_b_0()), false),
            ));
        }
        let active = self.category;
        let content = div()
            .w_full()
            .max_w(px(800.0))
            .mx_auto()
            .flex()
            .flex_col()
            .gap(px(18.0))
            .child(
                div()
                    .mb(px(4.0))
                    .child(
                        div()
                            .text_size(px(24.0))
                            .font_weight(FontWeight::SEMIBOLD)
                            .child(self.tr(active.label_key())),
                    )
                    .child(
                        div()
                            .mt(px(7.0))
                            .text_size(px(13.0))
                            .line_height(px(20.0))
                            .text_color(rgba((p.control_text << 8) | 0xa8))
                            .child(self.tr(active.description_key())),
                    ),
            )
            .children(
                sections
                    .into_iter()
                    .filter(|(section, _)| section.category() == active)
                    .map(|(_, card)| card),
            );
        let scroller = div()
            .relative()
            .flex_1()
            .min_w_0()
            .min_h_0()
            .flex()
            .child(
                div()
                    .id(("settings-category-scroll", active as usize))
                    .flex_1()
                    .min_w_0()
                    .min_h_0()
                    .scrolls_with(&self.category_scroll)
                    .on_scroll_wheel(crate::scrollbar::refresh_on_scroll)
                    .p(px(24.0))
                    .child(content),
            )
            .children(crate::scrollbar::vertical(
                "settings-category-scrollbar",
                &self.category_scroll,
                (p.control_text << 8) | 0x66,
            ));
        let body = div()
            .flex_1()
            .min_h_0()
            .flex()
            .when(!layout.sidebar, |d| d.flex_col())
            .child(self.category_navigation(layout.sidebar, cx))
            .child(scroller);
        let mut panel = div()
            .id("settings-panel")
            .pad_panel_closed_by(cx.listener(|this, _, _, cx| this.dismiss(cx)))
            .on_click(|_, _, cx| cx.stop_propagation())
            .flex()
            .flex_col()
            .w(px(layout.width))
            .max_w_full()
            .h(px(layout.height))
            .rounded(px(18.0))
            .border_1()
            .border_color(p.panel_border())
            .bg(p.panel_bg())
            .when(p.glass, |panel| {
                panel.relative().child(crate::liquid_glass::mark(
                    "settings-glass",
                    crate::liquid_glass::Glass::Sheet,
                    18.0,
                ))
            })
            .text_color(rgb(p.control_text))
            .shadow(vec![gpui::BoxShadow {
                color: rgba(0x0000008c).into(),
                offset: gpui::point(px(0.), px(22.)),
                blur_radius: px(55.),
                spread_radius: px(0.),
            }]);
        let header = div()
            .flex_none()
            .flex()
            .items_center()
            .justify_between()
            .gap(px(16.))
            .px(px(26.0))
            .pt(px(22.0))
            .pb(px(20.0))
            .border_b_1()
            .border_color(rgba(p.control_border))
            .bg(rgba((p.hover << 8) | 0x66))
            .child(
                div()
                    .flex()
                    .flex_col()
                    .gap(px(4.))
                    .child(
                        div()
                            .text_color(rgba((p.control_text << 8) | 0x99))
                            .text_size(px(10.0))
                            .font_weight(FontWeight::SEMIBOLD)
                            .child("METALSHARP"),
                    )
                    .child(
                        div()
                            .font_family("Rethink Sans")
                            .text_size(px(26.))
                            .font_weight(FontWeight::SEMIBOLD)
                            .line_height(px(30.0))
                            .child(self.tr("settings.title")),
                    ),
            )
            .child(
                self.action_button("close-settings", "", false)
                    .size(px(38.0))
                    .px(px(0.0))
                    .child(crate::ui::control_icon(
                        "icon-close.svg",
                        20.0,
                        p.control_text,
                    ))
                    .on_press(cx.listener(|s, _, _, cx| s.dismiss(cx))),
            );
        panel = panel.child(header);
        if let Some(note) = self.notice {
            panel = panel.child(
                div()
                    .flex_none()
                    .px(px(20.))
                    .py(px(7.))
                    .bg(rgba((p.accent << 8) | 0x17))
                    .text_color(rgb(p.control_text))
                    .text_size(px(12.0))
                    .child(crate::i18n::text(note)),
            );
        }
        panel = panel.child(body);
        // This overlay is itself drawn deferred by the shell; GPUI aborts on a
        // nested defer, so the menu and confirm are plain top-most children.
        let bounds = window.viewport_size();
        let language_menu = self
            .language_menu
            .then(|| self.language_menu_overlay(f32::from(bounds.height), cx));
        let confirmation = self.confirm.map(|_| self.confirmation_overlay(cx));
        div()
            .id("settings-overlay")
            .absolute()
            .inset_0()
            .flex()
            .justify_center()
            .items_start()
            .pt(px(layout.top))
            .px(px(layout.gutter))
            .pb(px(layout.gutter))
            .bg(self.palette.scrim())
            .on_click(cx.listener(|this, _, _, cx| this.dismiss(cx)))
            .child(crate::motion::appear(
                panel
                    .track_focus(&self.focus.get_or_insert_with(|| cx.focus_handle()).clone())
                    .on_key_down(cx.listener(|this, event: &gpui::KeyDownEvent, _, cx| {
                        if event.keystroke.key == "escape" {
                            if this.language_menu {
                                this.language_menu = false;
                            } else if this.confirm.is_some() {
                                this.confirm = None;
                            } else {
                                this.dismiss(cx);
                            }
                            cx.notify();
                        }
                    })),
                "settings-panel-in",
                12.0,
                self.app.low_performance,
            ))
            .children(language_menu)
            .children(confirmation)
    }
}

pub(crate) fn format_bytes(bytes: u64) -> String {
    if bytes < 1024 {
        t!("{0} B", bytes)
    } else if bytes < 1024 * 1024 {
        t!("{0} KB", format!("{:.1}", bytes as f64 / 1024.0))
    } else if bytes < 1024 * 1024 * 1024 {
        t!("{0} MB", format!("{:.1}", bytes as f64 / (1024.0 * 1024.0)))
    } else {
        t!(
            "{0} GB",
            format!("{:.1}", bytes as f64 / (1024.0 * 1024.0 * 1024.0))
        )
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    // Settings > Integrations draws the Discord switch, and a click on it tells the app
    #[gpui::test]
    fn the_discord_switch_is_under_integrations(cx: &mut gpui::TestAppContext) {
        let (view, cx) = cx.add_window_view(|window, cx| {
            let mut settings = SettingsPreview::new();
            settings.open(window, cx);
            settings.category = SettingsCategory::Integrations;
            // no opening animation to wait for
            settings.app.low_performance = true;
            settings
        });
        let told = std::rc::Rc::new(std::cell::RefCell::new(Vec::new()));
        let _subscription = cx.update(|_, cx| {
            let told = told.clone();
            cx.subscribe(&view, move |_, event: &SettingsPreviewEvent, _| {
                if let SettingsPreviewEvent::DiscordPresence(on) = event {
                    told.borrow_mut().push(*on);
                }
            })
        });
        cx.simulate_resize(gpui::size(px(1400.0), px(1100.0)));
        cx.run_until_parked();
        // the last card of the page
        view.update(cx, |settings, cx| {
            settings.category_scroll.scroll_to_bottom();
            cx.notify();
        });
        cx.run_until_parked();
        for _ in 0..2 {
            let switch = cx.debug_bounds("discord-presence").expect("not drawn");
            cx.simulate_click(switch.center(), gpui::Modifiers::none());
            cx.run_until_parked();
        }
        assert_eq!(*told.borrow(), [true, false]);
    }

    #[test]
    fn language_menu_fits_near_bottom_and_preserves_top_anchors() {
        for height in [540.0, 640.0, 1080.0] {
            assert_eq!(language_menu_bounds(40.0, height), (58.0, 360.0));
            for anchor in [height - 30.0, height - 80.0] {
                let (top, max_height) = language_menu_bounds(anchor, height);
                assert!(top >= 8.0);
                assert!(top + max_height <= height - 8.0);
                assert!(top + max_height < anchor);
                assert!((120.0..=360.0).contains(&max_height));
            }
        }
        let (top, max_height) = language_menu_bounds(60.0, 120.0);
        assert!(top >= 8.0 && top + max_height <= 112.0);
        assert!(max_height < 120.0);
    }

    #[test]
    fn settings_panel_fits_logical_viewports() {
        for (width, height) in [
            (720.0, 540.0),
            (960.0, 540.0),
            (1280.0, 720.0),
            (1920.0, 1080.0),
            (2560.0, 1440.0),
            (3840.0, 2160.0),
        ] {
            let layout = settings_layout(width, height);
            assert!(layout.width + layout.gutter * 2.0 <= width);
            assert!(layout.height + layout.top + layout.gutter <= height);
            assert!(layout.width <= 1180.0 && layout.height <= 1000.0);
            if layout.sidebar {
                assert!(layout.width - 244.0 >= 608.0);
            }
        }
        assert!(!settings_layout(899.0, 720.0).sidebar);
        assert!(settings_layout(900.0, 720.0).sidebar);
    }

    #[test]
    fn settings_categories_keep_preferences_and_advanced_actions_separate() {
        use SettingsCategory as Category;
        use SettingsSection as Section;
        let groups = [
            (Category::General, vec![Section::Device, Section::Library]),
            (
                Category::Integrations,
                vec![Section::SteamAccount, Section::SteamRuntime],
            ),
            (Category::Storage, vec![Section::Folders, Section::Cache]),
            (Category::Updates, vec![Section::Updates]),
            (
                Category::Advanced,
                vec![
                    Section::Services,
                    Section::Developer,
                    Section::DataAccess,
                    Section::Danger,
                ],
            ),
        ];
        let mut seen = std::collections::HashSet::new();
        for (category, sections) in groups {
            assert!(!sections.is_empty());
            for section in sections {
                assert!(seen.insert(section));
                assert_eq!(section.category(), category);
            }
        }
        assert_eq!(seen.len(), 11);
        assert_eq!(SettingsPreview::new().category, Category::General);
    }

    #[test]
    fn safe_defaults_and_language_fixture() {
        let s = SettingsPreview::new();
        assert_eq!(s.language, "en");
        assert!(!s.retina);
        assert!(!s.app.wine_steam_installed);
        assert_eq!(s.app.window_size, WindowSize::Automatic);
        assert_eq!(LANGUAGES.len(), 20);
    }
    #[test]
    fn all_settings_locales_have_source_keys_and_english_fallback() {
        let mut preview = SettingsPreview::new();
        for (language, _) in LANGUAGES {
            preview.language = language;
            // every language has each of English's texts, and no others
            let mut keys: Vec<_> = preview.locales[language].keys().collect();
            let mut english: Vec<_> = preview.locales["en"].keys().collect();
            keys.sort();
            english.sort();
            assert_eq!(keys, english, "{language}");
            assert!(!preview.tr("settings.title").is_empty());
            for category in SettingsCategory::ALL {
                assert!(preview.locales["en"].contains_key(category.label_key()));
                assert!(preview.locales["en"].contains_key(category.description_key()));
                assert!(!preview.tr(category.label_key()).is_empty());
                assert!(!preview.tr(category.description_key()).is_empty());
            }
        }
        preview.language = "unsupported";
        assert_eq!(preview.tr("settings.title").as_ref(), "Settings");
        assert_eq!(format_bytes(1024), "1.0 KB");
    }
    #[test]
    fn window_size_choices_are_visible_and_localized() {
        let mut preview = SettingsPreview::new();
        let labels = ["Automatic", "Compact", "Full HD", "2K", "Large (4K)"];
        for (preset, label) in WindowSize::ALL.into_iter().zip(labels) {
            assert_eq!(preview.tr(preset.label_key()).as_ref(), label);
        }
        for (language, _) in LANGUAGES {
            preview.language = language;
            assert!(preview.locales[language].contains_key("settings.window_size"));
            for preset in WindowSize::ALL {
                assert!(preview.locales[language].contains_key(preset.label_key()));
                assert!(!preview.tr(preset.label_key()).is_empty());
            }
        }
    }

    #[test]
    fn cache_summary_matches_overlay_text() {
        assert_eq!(format_cache(None).0, "...");
        assert_eq!(format_cache(Some(&json!({"status":"empty"}))).0, "Empty");
        assert_eq!(
            format_cache(Some(&json!({"status":"active","bytes":2048,"files":3}))).0,
            "2.0 KB · 3 files"
        );
        assert_eq!(
            format_cache(Some(&json!({"status":"active","bytes":2048,"files":1}))).0,
            "2.0 KB · 1 file"
        );
    }
}
