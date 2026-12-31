//! Production behaviour for the app's shell (`ui.rs`): startup, setup, the library's loads and launches,
//! Steam, streaming and updates, against the backend and the host.
use super::*;
use crate::activity::{Activity, EXITED, GRID, LIBRARY};
use crate::library_model::{self, LibGame};
use crate::live::{self, Live, error_text, is_ok};
use crate::toast;
use serde_json::{Value, json};
use std::collections::{HashMap, HashSet};
use std::time::{Duration, Instant, SystemTime};

const MS: fn(u64) -> Duration = Duration::from_millis;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub(super) enum LogClass {
    Info,
    Success,
    Warn,
    Error,
    Active,
}

/// The setup wizard's state.
#[derive(Default)]
pub(super) struct SetupFlow {
    pub install_progress: usize,
    pub install_status: String,
    pub installing: bool,
    pub install_logs: Vec<(String, LogClass)>,
    pub install_current: String,
    pub install_failed: bool,
    pub log_open: bool,
    pub steam_failed: bool,
    pub finishing: bool,
    pub steam_installed: bool,
    pub steam_installing: bool,
    pub steam_install_stage: String,
    /// Reopened from Settings: may be closed without finishing.
    pub dismissible: bool,
    pub generation: u64,
    /// Steam installer Wine processes already brought to the front once.
    pub installer_fronted: HashSet<i64>,
}

impl SetupFlow {
    pub fn runtime_ready(&self) -> bool {
        self.install_status == "complete"
    }
}

#[derive(Default, Clone)]
pub(super) struct StreamingState {
    pub status: Option<crate::streaming::StreamingStatus>,
    pub pairing: bool,
    pub launching: bool,
    pub stopping: bool,
    pub installing: bool,
    pub session: u64,
    pub polling: bool,
}

/// The app's and the library's live state.
#[derive(Clone, Copy, PartialEq, Eq)]
pub(super) enum SteamPending {
    Starting,
    Stopping,
}

/// The update's dialogs, one at a time: the release's notes, the choice between its builds, the notice
/// before the Arm64 build, and the last confirmation before MetalSharp closes to update.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) enum UpdateDialog {
    WhatsNew,
    Choose,
    ArmNotice,
    Confirm(&'static str),
}

pub(super) struct LiveState {
    pub enabled: bool,
    /// The startup video is due: attach the native overlay on next render.
    pub intro_pending: bool,
    /// Whether the default rules were applied to the library (kept in the app's preferences).
    pub default_rules_applied: bool,
    /// Run the startup update check once the first library load returns.
    pub update_check_after_library: bool,
    pub booting: bool,
    pub boot_error: Option<String>,
    /// Asked before the backend starts: where its data goes, or to connect its drive (ui_data_location.rs).
    pub data_prompt: Option<super::data_location_impl::DataPrompt>,
    /// Settings' Move of the data folder, with the backend stopped.
    pub data_move: Option<super::data_location_impl::DataMove>,
    pub migration: bool,
    pub backend_connected: bool,
    pub backend_version: Option<String>,
    pub wine_steam_installed: bool,
    pub wine_steam_running: bool,
    /// A Start/Stop Steam request is in flight; buttons show it and ignore clicks.
    pub steam_pending: Option<SteamPending>,
    pub mac_steam_installed: bool,
    pub mac_steam_running: bool,
    pub ubisoft_installed: bool,
    pub ubisoft_running: bool,
    pub ubisoft_installing: bool,
    pub rockstar: LauncherStatus,
    pub battlenet: LauncherStatus,
    pub epiclauncher: LauncherStatus,
    pub library: Vec<LibGame>,
    pub installed_count: usize,
    library_in_flight: bool,
    pending_force_reload: bool,
    pub steam_api_key: Option<String>,
    pub device_name: String,
    pub update_status: Option<Value>,
    pub update_downloading: bool,
    pub update_progress: f32,
    pub update_message: String,
    pub update_dismissed: bool,
    pub update_dialog: Option<UpdateDialog>,
    /// The FEX build's one-time welcome over the library: the page shown, or None.
    pub fex_welcome_page: Option<usize>,
    pub running: HashMap<u64, u64>,
    pub launching: Option<u64>,
    /// The game that was started and has no window yet: (the game, the windows there were before, since when)
    pub loading: Option<(u64, Vec<u32>, std::time::Instant)>,
    /// Installed GOG, Windows program and GameJolt entries from the
    /// Sharp Library, with their running and launching state.
    pub deck_games: Vec<LibGame>,
    /// The runtime (FEX or not) the lists were built for: the Steam library's and launchers' lanes, the deck pages'
    /// engine lists and the Sharp Library's entries. None until the first `/status`.
    pub lists_runtime: Option<(bool, bool)>,
    pub deck_running: HashSet<u64>,
    /// What Discord shows, and when each running game started (epoch seconds).
    discord: crate::discord::Presence,
    pub(super) discord_started: HashMap<u64, u64>,
    pub deck_busy: HashSet<u64>,
    pub deck_progress: HashMap<u64, f64>,
    /// Card and hero art the user picked for Sharp Library entries, by
    /// artwork key: (card, hero) file paths.
    pub custom_art: HashMap<String, (Option<String>, Option<String>)>,
    /// Launchers whose games folder is chosen and on a mounted drive.
    pub library_locations: HashSet<String>,
    running_poll_in_flight: bool,
    pub selected_pipeline: String,
    pub pipeline_saving: bool,
    pub metal_fx_mode: &'static str,
    pub metal_fx_busy: bool,
    pub controller_input: &'static str,
    pub controller_busy: bool,
    pub msync: bool,
    pub msync_busy: bool,
    pub metal_hud: bool,
    pub metal_hud_busy: bool,
    /// The Metal HUD's metrics (`metalHudElements`: MTL_HUD_ELEMENTS); empty for the HUD's own choice
    pub metal_hud_elements: Vec<String>,
    /// MoltenVK's ray tracing pipelines on the VKD3D-Proton lane (`rayTracing`): DXR 1.1 and feature level 12_2
    pub ray_tracing: bool,
    pub ray_tracing_busy: bool,
    /// The shared display mode and resolution games start with (`windowMode`, `gameResolution`): "default",
    /// "windowed" or "fullscreen", and "default" or a WxH
    pub window_mode: String,
    pub game_resolution: String,
    /// The frame rate limit (0 for none) of each FEX graphics lane: Mullion ("dxmt", in mullion.conf) and
    /// VKD3D-Proton ("vkd3d", VKD3D_FRAME_RATE at launch), from the backend's /framerate.
    pub frame_rate_dxmt: u32,
    pub frame_rate_vkd3d: u32,
    pub frame_rate_busy: bool,
    /// x87 acceleration (Rosetta's x87 sidecar) for every launch, from the config's x87Acceleration
    pub x87: bool,
    pub x87_busy: bool,
    pub steam_emu_active: bool,
    pub steam_emu_busy: bool,
    /// MetalVR's VR server (`/metalvr/status`), which the hero's VR Server button starts and stops for a game on
    /// the MetalVR route
    pub vr_server_running: bool,
    pub vr_server_busy: bool,
    /// MetalVR's headset (`/metalvr/headset`), chosen in a MetalVR game's settings
    pub vr_headset: VrHeadset,
    pub tuning: GameTuning,
    /// Game Settings > Storage, for the game they were measured for
    pub game_caches: GameCaches,
    /// The featured game's standalone app (`/pack-app/status`): its kind and id, and the app's path
    /// in Applications when it has one.
    pub packed_app: Option<((&'static str, String), Option<String>)>,
    pub pack_app_busy: bool,
    pub collection_saving: HashSet<u64>,
    /// steamcmd install jobs by appid (latest `/steamcmd/installs` entry).
    pub steamcmd_installs: HashMap<u64, Value>,
    pub steamcmd_polling: bool,
    pub play_history: HashMap<String, i64>,
    /// Each library page's own card order (app ids, by `LibraryPage::storage_id`), set by moving cards.
    pub card_order: HashMap<String, Vec<u64>>,
    /// Games hidden from their pages (`LibGame::hide_key`), from Game Settings > Presentation.
    pub hidden_games: HashSet<String>,
    /// The games marked as favorites in their settings (by `hide_key`): first on their pages.
    pub favorite_games: HashSet<String>,
    activity: Activity,
    watch_in_flight: bool,
    health_started: bool,
    steamapps_signature: Option<Vec<(String, u64)>>,
    disk_poll_in_flight: bool,
    steamapps_reload_at: Option<Instant>,
    grid_art_signature: Option<Vec<(std::path::PathBuf, u128)>>,
    gj_downloads: HashMap<u64, (Option<u64>, String, std::path::PathBuf, Option<u64>)>,
    /// The Game Jolt page each download started from, for the game's art (#822).
    gj_download_pages: HashMap<u64, String>,
    pub steam_fix_busy: bool,
    icon_refresh_attempts: u32,
    icon_refresh_scheduled: bool,
    featured_key: Option<(LibraryPage, u64)>,
    pub streaming: StreamingState,
    pub setup: SetupFlow,
}

/// Game Settings > Advanced for the selected game, from the backend's `/game-tuning` (its variables and
/// DLL overrides are edited in the overlay's text fields).
#[derive(Clone, Debug, Default, PartialEq)]
pub(super) struct GameTuning {
    /// The game these settings are for: the backend's provider and id.
    pub key: Option<(String, String)>,
    pub loaded: bool,
    pub env: String,
    pub dll_overrides: String,
    pub launch_args: String,
    /// "default", "winxp", "win7", "win81", "win10" or "win11".
    pub windows_version: String,
    /// 0 for every core.
    pub cpu_cores: u32,
    pub low_priority: bool,
    /// "default" (Settings' Retina), "on" or "off": a game in a bottle of its own
    pub retina: String,
    /// "default" (the display's own shape), "16:9", "16:10", "4:3" or "21:9" (metalsharp/MetalSharp#820)
    pub aspect_ratio: String,
    /// "winemetalgl" or "zink" (SharpGL_Switch)
    pub opengl_renderer: String,
    /// "moltenvk" or "kosmickrisp" (SharpVK_Switch)
    pub vulkan_renderer: String,
    /// Easy Anti-Cheat: the game starts on MetalSharp Wine's Linux engine (a Steam game under the Steam bridge)
    pub eac: bool,
    pub busy: bool,
}

impl GameTuning {
    /// The saved settings from a `/game-tuning` response.
    pub(super) fn from_response(key: (String, String), value: &Value) -> Self {
        let text = |name: &str| {
            value
                .get(name)
                .and_then(Value::as_str)
                .unwrap_or("")
                .to_owned()
        };
        let windows_version = text("windowsVersion");
        Self {
            key: Some(key),
            loaded: true,
            env: text("env"),
            dll_overrides: text("dllOverrides"),
            launch_args: text("launchArgs"),
            windows_version: if windows_version.is_empty() {
                "default".into()
            } else {
                windows_version
            },
            cpu_cores: value.get("cpuCores").and_then(Value::as_u64).unwrap_or(0) as u32,
            low_priority: value.get("lowPriority").and_then(Value::as_bool) == Some(true),
            retina: or_default(text("retina"), "default"),
            aspect_ratio: or_default(text("aspectRatio"), "default"),
            opengl_renderer: or_default(text("openglRenderer"), "winemetalgl"),
            vulkan_renderer: or_default(text("vulkanRenderer"), "moltenvk"),
            eac: value.get("eac").and_then(Value::as_bool) == Some(true),
            busy: false,
        }
    }
}

/// What one game's shader caches take per graphics route (`/cache/game-size`), shown in Game Settings > Storage.
#[derive(Clone, Debug, Default, PartialEq)]
pub(super) struct GameCaches {
    /// The game measured.
    pub key: Option<(LibraryPage, u64)>,
    /// Bytes per lane; None until the backend has answered.
    pub sizes: Option<HashMap<String, u64>>,
    /// The lane whose caches are being removed.
    pub removing: Option<&'static str>,
}

impl GameCaches {
    /// The bytes of a lane of the game's, when they are known.
    pub(super) fn bytes(&self, game: &LibGame, lane: &str) -> Option<u64> {
        (self.key == Some(game.key()))
            .then_some(self.sizes.as_ref()?)
            .and_then(|sizes| sizes.get(lane).copied())
    }
}

fn or_default(value: String, fallback: &str) -> String {
    if value.is_empty() {
        fallback.to_owned()
    } else {
        value
    }
}

/// One headset MetalVR supports, as `/metalvr/headset` lists it.
#[derive(Clone, Debug, Default, PartialEq)]
pub(super) struct VrHeadsetModel {
    pub key: String,
    pub name: String,
    /// "rift", "alvr", "lighthouse" or "psvr2"
    pub driver: String,
    /// streamed with ALVR (trusted by its client's name)
    pub streamed: bool,
    /// macOS hides its display until `metalvr display` lifts that
    pub display: bool,
}

/// The chosen headset, the ALVR client it trusts, MetalVR's state, and the headsets to choose from.
#[derive(Clone, Debug, Default, PartialEq)]
pub(super) struct VrHeadset {
    pub loaded: bool,
    pub busy: bool,
    pub headset: String,
    pub trust: String,
    pub installed: bool,
    pub models: Vec<VrHeadsetModel>,
}

impl VrHeadset {
    fn from_response(value: &Value) -> Self {
        let text = |value: &Value, name: &str| {
            value
                .get(name)
                .and_then(Value::as_str)
                .unwrap_or("")
                .to_owned()
        };
        Self {
            loaded: true,
            busy: false,
            headset: text(value, "headset"),
            trust: text(value, "trust"),
            installed: value.get("installed").and_then(Value::as_bool) == Some(true),
            models: value
                .get("headsets")
                .and_then(Value::as_array)
                .map(|list| {
                    list.iter()
                        .map(|model| VrHeadsetModel {
                            key: text(model, "key"),
                            name: text(model, "name"),
                            driver: text(model, "driver"),
                            streamed: model.get("streamed").and_then(Value::as_bool) == Some(true),
                            display: model.get("display").and_then(Value::as_bool) == Some(true),
                        })
                        .collect()
                })
                .unwrap_or_default(),
        }
    }

    pub(super) fn model(&self, key: &str) -> Option<&VrHeadsetModel> {
        self.models.iter().find(|model| model.key == key)
    }
}

/// Install and run state of a launcher MetalSharp starts itself.
#[derive(Clone, Copy, Default, PartialEq, Eq)]
pub(super) struct LauncherStatus {
    pub installed: bool,
    pub running: bool,
    pub installing: bool,
}

impl LiveState {
    pub(super) fn launcher_status_mut(&mut self, launcher: LauncherAction) -> &mut LauncherStatus {
        match launcher {
            LauncherAction::Rockstar => &mut self.rockstar,
            LauncherAction::EpicLauncher => &mut self.epiclauncher,
            _ => &mut self.battlenet,
        }
    }

    /// Apply an Ubisoft Connect status poll.
    /// Returns whether anything changed.
    fn apply_ubisoft_status(&mut self, installed: bool, running: bool, installing: bool) -> bool {
        set(&mut self.ubisoft_installed, installed)
            | set(&mut self.ubisoft_running, running)
            | set(&mut self.ubisoft_installing, installing)
    }
}

impl Default for LiveState {
    fn default() -> Self {
        Self {
            enabled: false,
            intro_pending: false,
            default_rules_applied: false,
            update_check_after_library: false,
            booting: false,
            boot_error: None,
            data_prompt: None,
            data_move: None,
            migration: false,
            backend_connected: false,
            backend_version: None,
            wine_steam_installed: false,
            wine_steam_running: false,
            steam_pending: None,
            mac_steam_installed: false,
            mac_steam_running: false,
            ubisoft_installed: false,
            ubisoft_running: false,
            ubisoft_installing: false,
            rockstar: LauncherStatus::default(),
            battlenet: LauncherStatus::default(),
            epiclauncher: LauncherStatus::default(),
            library: Vec::new(),
            installed_count: 0,
            library_in_flight: false,
            pending_force_reload: false,
            steam_api_key: None,
            device_name: String::new(),
            update_status: None,
            update_downloading: false,
            update_progress: 0.0,
            update_message: String::new(),
            update_dismissed: false,
            update_dialog: None,
            fex_welcome_page: None,
            running: HashMap::new(),
            launching: None,
            loading: None,
            deck_games: Vec::new(),
            lists_runtime: None,
            deck_running: HashSet::new(),
            discord: crate::discord::Presence::default(),
            discord_started: HashMap::new(),
            deck_busy: HashSet::new(),
            deck_progress: HashMap::new(),
            custom_art: HashMap::new(),
            library_locations: HashSet::new(),
            running_poll_in_flight: false,
            selected_pipeline: "auto".into(),
            pipeline_saving: false,
            metal_fx_mode: "off",
            metal_fx_busy: false,
            controller_input: "off",
            controller_busy: false,
            msync: true,
            msync_busy: false,
            metal_hud: false,
            metal_hud_busy: false,
            metal_hud_elements: Vec::new(),
            ray_tracing: false,
            ray_tracing_busy: false,
            window_mode: "default".into(),
            game_resolution: "default".into(),
            frame_rate_dxmt: 0,
            frame_rate_vkd3d: 0,
            frame_rate_busy: false,
            x87: false,
            x87_busy: false,
            steam_emu_active: false,
            steam_emu_busy: false,
            vr_server_running: false,
            vr_server_busy: false,
            vr_headset: VrHeadset::default(),
            tuning: GameTuning::default(),
            game_caches: GameCaches::default(),
            packed_app: None,
            pack_app_busy: false,
            collection_saving: HashSet::new(),
            steamcmd_installs: HashMap::new(),
            steamcmd_polling: false,
            play_history: HashMap::new(),
            card_order: HashMap::new(),
            hidden_games: HashSet::new(),
            favorite_games: HashSet::new(),
            activity: Activity::default(),
            watch_in_flight: false,
            health_started: false,
            steamapps_signature: None,
            disk_poll_in_flight: false,
            steamapps_reload_at: None,
            grid_art_signature: None,
            gj_downloads: HashMap::new(),
            gj_download_pages: HashMap::new(),
            steam_fix_busy: false,
            icon_refresh_attempts: 0,
            icon_refresh_scheduled: false,
            featured_key: None,
            streaming: StreamingState::default(),
            setup: SetupFlow::default(),
        }
    }
}

/// A query string value, percent-encoded.
fn query_escape(value: &str) -> String {
    value
        .bytes()
        .map(|byte| {
            if byte.is_ascii_alphanumeric() || b"-_.~".contains(&byte) {
                (byte as char).to_string()
            } else {
                format!("%{byte:02X}")
            }
        })
        .collect()
}

fn ui_state_path(home: &std::path::Path) -> std::path::PathBuf {
    home.join("gpui-ui-state.json")
}

/// The favorites first, each group in the order it had.
pub(super) fn favorites_first(games: Vec<LibGame>, favorites: &HashSet<String>) -> Vec<LibGame> {
    if favorites.is_empty() {
        return games;
    }
    let (mut first, rest): (Vec<LibGame>, Vec<LibGame>) = games
        .into_iter()
        .partition(|game| favorites.contains(&game.hide_key()));
    first.extend(rest);
    first
}

impl MetalSharpApp {
    // ───────────────────────────── boot ─────────────────────────────

    /// Production launch: own backend on `~/.metalsharp/run/backend.sock`.
    pub fn new_live(
        config: crate::backend_host::HostConfig,
        window: &mut Window,
        cx: &mut Context<Self>,
    ) -> Self {
        let mut app = Self::new();
        app.games.clear();
        app.live.enabled = true;
        app.live.booting = true;
        app.show_setup = false;
        app.step = 0;
        let live = Live::new(config);
        cx.set_global(live.clone());
        app.load_ui_state(&live);
        app.window_size.apply(window, cx);
        // Re-render when cached artwork resolves.
        if let Some(cache) = crate::artwork::cache(cx) {
            app.observers
                .push(cx.observe(&cache, |_, _, cx| cx.notify()));
        }
        app.live.activity.foreground = window.is_window_active();
        crate::artwork::set_paused(!app.live.activity.foreground);
        cx.observe_window_activation(window, |this, window, cx| {
            let active = window.is_window_active();
            this.live.activity.foreground = active;
            // Re-evaluate visible artwork timers when the window loses or regains focus.
            cx.notify();
            crate::artwork::set_paused(!active);
            if let Some(sharp) = &this.sharp_preview {
                sharp.update(cx, |sharp, _| sharp.set_foreground(active));
            }
            if active && this.live.health_started {
                this.live.activity.pending |= EXITED;
                this.live.steamapps_reload_at = Some(Instant::now() + MS(500));
            }
        })
        .detach();
        cx.on_app_quit(|_, cx| {
            // Electron cleanup(): end MetalSharp's Wine processes and terminate the
            // owned backend before exiting, without holding the closing window open
            // while the backend shuts down.
            if let Some(live) = Live::get(cx) {
                live.quit();
            }
            async {}
        })
        .detach();
        // The data folder first: a first launch can put it on an external drive, and one on a drive that is not
        // connected waits for it (ui_data_location.rs); then the backend, retried once as Electron did.
        app.boot_or_ask_data_location(cx);
        app.start_tick_loop(cx);
        app
    }

    fn load_ui_state(&mut self, live: &Live) {
        let Ok(text) = std::fs::read_to_string(ui_state_path(&live.home())) else {
            return;
        };
        let Ok(value) = serde_json::from_str::<Value>(&text) else {
            return;
        };
        if let Some(history) = value.get("playHistory").and_then(Value::as_object) {
            self.live.play_history = history
                .iter()
                .filter_map(|(k, v)| v.as_i64().map(|v| (k.clone(), v)))
                .collect();
        }
        if let Some(order) = value.get("cardOrder").and_then(Value::as_object) {
            // Earlier builds kept the Epic Games page's order under "epiclauncher".
            let launcher_order = order.contains_key("epiclauncher");
            self.live.card_order = order
                .iter()
                .filter(|(page, _)| !(launcher_order && page.as_str() == "epic"))
                .filter_map(|(page, ids)| {
                    let ids: Vec<u64> = ids.as_array()?.iter().filter_map(Value::as_u64).collect();
                    let page = if page == "epiclauncher" { "epic" } else { page };
                    (!ids.is_empty()).then(|| (page.to_owned(), ids))
                })
                .collect();
        }
        if let Some(theme) = value.get("theme").and_then(Value::as_str) {
            if let Some(found) = PreviewTheme::ALL.iter().find(|t| t.storage_id() == theme) {
                self.theme = *found;
            }
        }
        if let Some(language) = value.get("language").and_then(Value::as_str) {
            if let Some((code, _)) = LANGUAGES.iter().find(|(code, _)| *code == language) {
                self.selected_language = code;
                crate::i18n::set_language(code);
                if let Some(copy) = self.locales.get(*code) {
                    self.copy = copy.clone();
                }
            }
        }
        self.developer_mode = value
            .get("developerMode")
            .and_then(Value::as_bool)
            .unwrap_or(false);
        self.low_performance = value
            .get("lowPerformanceMode")
            .and_then(Value::as_bool)
            .unwrap_or(false);
        self.liquid_glass = value
            .get("liquidGlass")
            .and_then(Value::as_bool)
            .unwrap_or(true);
        self.glass_transparency = value
            .get("glassTransparency")
            .and_then(Value::as_u64)
            .map_or(0, |percent| percent.min(100) as u8);
        self.discord_presence = value
            .get("discordPresence")
            .and_then(Value::as_bool)
            .unwrap_or(false);
        self.library_grid = value.get("libraryLayout").and_then(Value::as_str) == Some("grid");
        self.window_size = value
            .get("windowSize")
            .and_then(|value| serde_json::from_value(value.clone()).ok())
            .unwrap_or_default();
        if let Some(art) = value.get("customArt").and_then(Value::as_object) {
            // Art picked before MetalSharp kept its own copy moves into custom-art/library now.
            let home = live.home();
            let path = |entry: &Value, key: &str, game: &str, hero: bool| {
                entry
                    .get(key)
                    .and_then(Value::as_str)
                    .map(|path| keep_custom_art(&home, game, hero, path))
            };
            self.live.custom_art = art
                .iter()
                .map(|(key, entry)| {
                    (
                        key.clone(),
                        (
                            path(entry, "card", key, false),
                            path(entry, "hero", key, true),
                        ),
                    )
                })
                .collect();
        }
        if let Some(hidden) = value.get("hiddenGames").and_then(Value::as_array) {
            self.live.hidden_games = hidden
                .iter()
                .filter_map(|key| key.as_str().map(str::to_owned))
                .collect();
        }
        if let Some(favorites) = value.get("favoriteGames").and_then(Value::as_array) {
            self.live.favorite_games = favorites
                .iter()
                .filter_map(|key| key.as_str().map(str::to_owned))
                .collect();
        }
        self.show_hidden_games = value
            .get("showHiddenGames")
            .and_then(Value::as_bool)
            .unwrap_or(false);
        self.sidebar_open = value
            .get("sidebarOpen")
            .and_then(Value::as_bool)
            .unwrap_or(true);
        self.page = value
            .get("libraryPage")
            .and_then(Value::as_str)
            .and_then(LibraryPage::from_storage_id)
            .unwrap_or_default();
        self.active_tab = self.home_tab();
        self.startup_video_seen = value
            .get("startupVideoSeen")
            .and_then(Value::as_bool)
            .unwrap_or(false);
        self.live.default_rules_applied = value
            .get("defaultRulesApplied")
            .and_then(Value::as_bool)
            .unwrap_or(false);
    }

    pub(super) fn save_ui_state(&self, cx: &App) {
        let Some(live) = Live::get(cx) else { return };
        let mut hidden_games: Vec<&String> = self.live.hidden_games.iter().collect();
        hidden_games.sort();
        let mut favorite_games: Vec<&String> = self.live.favorite_games.iter().collect();
        favorite_games.sort();
        let state = json!({
            "favoriteGames": favorite_games,
            "playHistory": self.live.play_history,
            "cardOrder": self.live.card_order,
            "hiddenGames": hidden_games,
            "showHiddenGames": self.show_hidden_games,
            "theme": self.theme.storage_id(),
            "language": self.selected_language,
            "developerMode": self.developer_mode,
            "lowPerformanceMode": self.low_performance,
            "liquidGlass": self.liquid_glass,
            "glassTransparency": self.glass_transparency,
            "discordPresence": self.discord_presence,
            "libraryLayout": if self.library_grid { "grid" } else { "steamDeck" },
            "windowSize": self.window_size,
            "libraryPage": self.page.storage_id(),
            "customArt": self
                .live
                .custom_art
                .iter()
                .map(|(key, (card, hero))| (key.clone(), json!({"card": card, "hero": hero})))
                .collect::<serde_json::Map<String, Value>>(),
            "sidebarOpen": self.sidebar_open,
            "startupVideoSeen": self.startup_video_seen,
            "defaultRulesApplied": self.live.default_rules_applied,
        });
        let path = ui_state_path(&live.home());
        if let Some(parent) = path.parent() {
            let _ = std::fs::create_dir_all(parent);
        }
        let _ = std::fs::write(path, serde_json::to_vec_pretty(&state).unwrap_or_default());
    }

    pub(super) fn after_backend_started(&mut self, cx: &mut Context<Self>) {
        let Some(live) = Live::get(cx) else { return };
        ensure_metalsharp_dirs(&live.home());
        // Startup: check_backend → migration → first launch → setup or init_app.
        self.check_backend(cx);
        let home = live.home();
        cx.spawn(async move |this, cx| {
            let (missed, migration) = cx
                .background_executor()
                .spawn({
                    let live = live.clone();
                    async move {
                        let missed = missed_update(
                            &live.home(),
                            &crate::problem_report::bundle_version(),
                            &crate::problem_report::version_of(std::path::Path::new(
                                "/Applications/MetalSharp.app",
                            )),
                        );
                        (missed, check_needs_migration(&live))
                    }
                })
                .await;
            let _ = this.update(cx, |this, cx| {
                if let Some(text) = missed {
                    toast::show_for(cx, text, toast::ToastKind::Error, MS(12_000));
                }
                if migration {
                    this.live.booting = false;
                    this.live.migration = true;
                    this.start_migration(cx);
                    cx.notify();
                    return;
                }
                let first_launch = is_first_launch(&home);
                if first_launch && !this.startup_video_seen {
                    this.live.intro_pending = true;
                }
                live::call(
                    cx,
                    "GET",
                    "/setup/state",
                    None,
                    live::DEFAULT_TIMEOUT,
                    move |this, state, cx| {
                        if let Some(name) = state
                            .as_ref()
                            .and_then(|s| s.get("deviceName"))
                            .and_then(Value::as_str)
                            .filter(|n| !n.is_empty())
                        {
                            this.live.device_name = name.to_owned();
                        }
                        let migration_required = state
                            .as_ref()
                            .and_then(|s| s.get("runtimeMigrationRequired"))
                            .and_then(Value::as_bool)
                            == Some(true);
                        this.live.booting = false;
                        if first_launch || migration_required {
                            this.open_setup(false, cx);
                        } else {
                            // The library loads before the update check: on the single-threaded
                            // backend a network update check must not delay the library.
                            this.live.update_check_after_library = true;
                            this.init_app(cx);
                        }
                        cx.notify();
                    },
                );
            });
        })
        .detach();
    }

    /// Attach the startup video (needs the window) and watch for its end.
    pub(super) fn show_startup_video(&mut self, window: &mut Window, cx: &mut Context<Self>) {
        self.live.intro_pending = false;
        if !crate::intro_video::show(window) {
            self.finish_startup_video(cx);
            return;
        }
        cx.spawn(async move |this, cx| {
            loop {
                cx.background_executor().timer(MS(50)).await;
                if crate::intro_video::poll_finished() {
                    let _ = this.update(cx, |this, cx| this.finish_startup_video(cx));
                    break;
                }
            }
        })
        .detach();
    }

    /// `finishStartupVideo`.
    fn finish_startup_video(&mut self, cx: &mut Context<Self>) {
        self.startup_video_seen = true;
        self.save_ui_state(cx);
        cx.notify();
    }

    pub(super) fn open_setup(&mut self, dismissible: bool, cx: &mut Context<Self>) {
        let generation = self.live.setup.generation + 1;
        self.live.setup = SetupFlow {
            dismissible,
            generation,
            ..Default::default()
        };
        self.show_setup = true;
        self.step = 0;
        self.settings_open = false;
        self.streaming_open = false;
        self.active_tab = self.home_tab();
        cx.notify();
    }

    /// Records the backend's runtime from a `/status` reply. The deck pages (Windows programs, GOG,
    /// Game Jolt) copy their engine lists and saved lanes when the Sharp Library syncs, and the
    /// backend's lists (the Steam library's, the launchers', Game Jolt's lanes) are the runtime's it
    /// ran on, so a runtime switch (the FEX | x86_64 toggle, or an update to the other build) rebuilds them.
    ///
    /// The switch is judged against the runtime the lists were built for, not against the last reply:
    /// the backend host records the new backend's runtime as it starts (`backend_host`), before this
    /// reply, so `set_from_reply` alone saw no change and the lists stayed the old runtime's (#835).
    fn apply_backend_variant(&mut self, status: &Value, cx: &mut Context<Self>) {
        crate::variant::set_from_reply(status);
        self.retire_global_linuxhost(cx);
        // which runtime, and whether FEX has its D3DMetal lane (a MetalSharp Wine update can bring it)
        let runtime = (crate::variant::is_fex(), crate::variant::fex_has_d3dmetal());
        if !runtime_lists_stale(&mut self.live.lists_runtime, runtime) {
            return;
        }
        if let Some(sharp) = self.sharp_preview.clone() {
            sharp.update(cx, |sharp, cx| sharp.reload_for_runtime(cx));
            self.sync_deck_games(sharp, cx);
        }
        if self.live.enabled {
            self.load_library(false, cx);
        }
        // The hero's graphics picker shows the new runtime's lane for the selected game.
        if !self.live.pipeline_saving {
            if let Some(game) = self.games.get(self.selected_game) {
                self.live.selected_pipeline = library_model::effective_pipeline(game);
            }
        }
        cx.notify();
    }

    pub(super) fn check_backend(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "GET",
            "/status",
            None,
            live::DEFAULT_TIMEOUT,
            |this, status, cx| {
                this.live.backend_connected = status.as_ref().is_some_and(is_ok);
                if let Some(status) = status.as_ref().filter(|s| is_ok(s)) {
                    this.apply_backend_variant(status, cx);
                }
                if let Some(version) = status
                    .as_ref()
                    .and_then(|s| s.get("version"))
                    .and_then(Value::as_str)
                {
                    this.live.backend_version = Some(version.to_owned());
                }
                cx.notify();
            },
        );
    }

    /// Brings the connected app up once the backend answers and setup is done.
    pub(super) fn init_app(&mut self, cx: &mut Context<Self>) {
        // The FEX build's welcome, once after an x86_64 install moved to it.
        self.check_fex_welcome(cx);
        live::call(
            cx,
            "GET",
            "/steam/api-key",
            None,
            live::DEFAULT_TIMEOUT,
            |this, result, cx| {
                this.live.steam_api_key = result
                    .as_ref()
                    .and_then(|r| r.get("key"))
                    .and_then(Value::as_str)
                    .map(str::to_owned);
                this.load_library(false, cx);
                live::call(
                    cx,
                    "GET",
                    "/setup/state",
                    None,
                    live::DEFAULT_TIMEOUT,
                    |this, state, cx| {
                        if let Some(name) = state
                            .as_ref()
                            .and_then(|s| s.get("deviceName"))
                            .and_then(Value::as_str)
                            .filter(|n| !n.is_empty())
                        {
                            this.live.device_name = name.to_owned();
                        }
                        this.start_health_polling();
                        cx.notify();
                    },
                );
            },
        );
        self.load_game_settings(cx);
    }

    fn start_health_polling(&mut self) {
        // Interval work runs from the shared tick loop once this flag is set.
        self.live.health_started = true;
    }

    // ─────────────────────────── tick loop ───────────────────────────

    fn start_tick_loop(&mut self, cx: &mut Context<Self>) {
        cx.spawn(async move |this, cx| {
            loop {
                cx.background_executor().timer(MS(500)).await;
                let alive = this.update(cx, |this, cx| {
                    if crate::lifecycle::quit_requested() {
                        if let Some(live) = Live::get(cx) {
                            live.quit();
                        }
                        cx.quit();
                        return;
                    }
                    this.on_tick(cx);
                });
                if alive.is_err() {
                    break;
                }
            }
        })
        .detach();
    }

    fn on_tick(&mut self, cx: &mut Context<Self>) {
        if !self.live.enabled
            || self.live.booting
            || self.live.boot_error.is_some()
            || self.live.data_prompt.is_some()
            || self.live.data_move.is_some()
        {
            // Never replay a Cmd+Option+Q pressed before the backend was ready.
            let _ = crate::hotkeys::take_force_quit_request();
            return;
        }
        if crate::hotkeys::take_force_quit_request() {
            self.force_quit_running_games(cx);
        }
        self.pump_gamejolt_downloads(cx);
        self.watch_loading(cx);
        let library_mounted = !self.show_setup
            && !self.live.migration
            && matches!(self.active_tab, LibraryTab::Play | LibraryTab::Collection);
        self.live.activity.advance();
        let tick = self.live.activity.tick;
        let running = !self.live.running.is_empty();
        let launching = self.live.launching.is_some() || self.live.loading.is_some();
        let discord = self.discord_presence && crate::discord::available();
        if (library_mounted
            || discord
            || running
            || launching
            || tick <= self.live.activity.fast_until)
            && self.live.activity.games_due(launching, running)
            && !self.live.running_poll_in_flight
        {
            self.live.activity.pending &= !EXITED;
            self.refresh_running_games(cx);
        }
        if discord {
            if tick % 10 == 0 {
                if let Some(sharp) = self.sharp_preview.clone()
                    && !self.live.deck_running.is_empty()
                {
                    sharp.update(cx, |sharp, cx| sharp.refresh_running_in_background(cx));
                }
            }
            if tick % 4 == 0 {
                self.update_discord();
            }
        }
        if !self.live.health_started {
            return;
        }
        let installing = self.live.steam_pending.is_some()
            || self.live.ubisoft_installing
            || self.live.rockstar.installing
            || self.live.battlenet.installing
            || self.live.epiclauncher.installing;
        let playing = running || !self.live.deck_running.is_empty();
        if self.live.activity.status_due(installing, playing) {
            self.refresh_steam_status(cx);
        }
        if tick % 240 == 0 {
            self.health_check(cx);
        }
        if tick % 1800 == 0 {
            self.check_for_updates(cx);
        }
        // Keep the dirty bits until the window returns or the in-flight scan finishes.
        // Install progress, hotkeys and process exits above never wait on visibility.
        if !self.live.activity.foreground && !installing && !self.live.steamcmd_polling {
            return;
        }
        if self.live.activity.reconcile_due() {
            self.watch_steamapps(cx);
            self.live.activity.pending |= GRID;
        }
        if self.live.activity.disk_due.is_none_or(|due| tick >= due) {
            self.live.activity.disk_due = None;
            if self.live.activity.pending & GRID != 0 && !self.live.disk_poll_in_flight {
                self.live.activity.pending &= !GRID;
                self.poll_disk_signatures(cx);
            }
            if self.live.activity.pending & LIBRARY != 0 {
                self.live.activity.pending &= !LIBRARY;
                self.live.steamapps_reload_at = Some(Instant::now());
            }
        }
        if let Some(due) = self.live.steamapps_reload_at {
            if Instant::now() >= due && !self.live.library_in_flight {
                self.live.steamapps_reload_at = None;
                self.load_library(false, cx);
            }
        }
    }

    /// Reconcile a grid event or an occasional fallback scan off the UI thread.
    fn poll_disk_signatures(&mut self, cx: &mut Context<Self>) {
        if self.live.disk_poll_in_flight {
            return;
        }
        let Some(live) = Live::get(cx) else { return };
        let home = live.home();
        self.live.disk_poll_in_flight = true;
        cx.spawn(async move |this, cx| {
            let (steamapps, grid) = cx
                .background_executor()
                .spawn(async move {
                    (
                        steamapps_signature(&home),
                        crate::host_actions::grid_art_signature(&home),
                    )
                })
                .await;
            let _ = this.update(cx, |this, cx| {
                this.live.disk_poll_in_flight = false;
                if let Some(signature) = steamapps {
                    this.apply_steamapps_signature(signature);
                }
                this.apply_grid_art_signature(grid, cx);
            });
        })
        .detach();
    }

    fn apply_steamapps_signature(&mut self, signature: Vec<(String, u64)>) {
        match &self.live.steamapps_signature {
            Some(previous) if *previous != signature => {
                self.live.steamapps_reload_at = Some(Instant::now() + MS(4500));
            }
            _ => {}
        }
        self.live.steamapps_signature = Some(signature);
    }

    fn health_check(&mut self, cx: &mut Context<Self>) {
        let previous = self.live.backend_connected;
        let alive = Live::get(cx).is_some_and(|live| live.backend_alive());
        live::call(
            cx,
            "GET",
            "/status",
            None,
            MS(1500),
            move |this, status, cx| {
                let connected = alive || status.as_ref().is_some_and(is_ok);
                if let Some(status) = status.as_ref().filter(|s| is_ok(s)) {
                    this.apply_backend_variant(status, cx);
                }
                this.live.backend_connected = connected;
                this.live.backend_version = status
                    .as_ref()
                    .and_then(|s| s.get("version"))
                    .and_then(Value::as_str)
                    .map(str::to_owned)
                    .filter(|_| connected);
                if previous && !connected {
                    toast::error(cx, t!("Backend connection lost"));
                } else if !previous && connected {
                    toast::success(cx, t!("Backend connected"));
                }
                cx.notify();
            },
        );
    }

    /// Electron `handleGameJoltDownload` + main `organizeGameJoltDownload`.
    fn pump_gamejolt_downloads(&mut self, cx: &mut Context<Self>) {
        use crate::mini_browser::GameJoltDownloadEvent as E;
        for event in crate::mini_browser::take_gamejolt_download_events() {
            match event {
                E::Started {
                    id,
                    filename,
                    path,
                    total,
                    page_url,
                } => {
                    if let Some(page_url) = page_url {
                        self.live.gj_download_pages.insert(id, page_url);
                    }
                    let toast = toast::show_download(cx, t!("Downloading {0}...", filename), 0.0);
                    self.live
                        .gj_downloads
                        .insert(id, (toast, filename, path, total));
                }
                E::Finished { id, filename, path } => {
                    let toast = self.live.gj_downloads.remove(&id).and_then(|entry| entry.0);
                    let page_url = self.live.gj_download_pages.remove(&id);
                    if let Some(toast) = toast {
                        toast::update_download(cx, toast, t!("Finishing {0}...", filename), 0.99);
                    }
                    let Some(live) = Live::get(cx) else { continue };
                    let dir = crate::host_actions::gamejolt_download_dir(&live.home());
                    cx.spawn(async move |this, cx| {
                        let (organized, synced) = cx
                            .background_executor()
                            .spawn(async move {
                                // another game's folder of the same name is left alone (#822)
                                let game_id = page_url
                                    .as_deref()
                                    .and_then(crate::host_actions::gamejolt_game_id);
                                let organized = crate::host_actions::organize_gamejolt_download(
                                    &path, &filename, &dir, game_id,
                                );
                                // its art and title from its Game Jolt page, before the sync that lists it
                                // (#822); a download whose page isn't known finds its game by its name
                                if let Ok(game_dir) = &organized {
                                    let fetched = match &page_url {
                                        Some(page_url) => crate::host_actions::fetch_gamejolt_art(
                                            game_dir, page_url,
                                        ),
                                        None => Err("no Game Jolt page".into()),
                                    }
                                    .or_else(|_| {
                                        crate::host_actions::fetch_gamejolt_art_by_name(game_dir)
                                    });
                                    if let Err(error) = fetched {
                                        eprintln!(
                                            "MetalSharp: no Game Jolt art for {filename}: {error}"
                                        );
                                    }
                                }
                                let synced = live
                                    .request("POST", "/gamejolt/sync", None, live::DEFAULT_TIMEOUT)
                                    .map(live::unwrap_data)
                                    .map(|r| r.get("ok").and_then(Value::as_bool) != Some(false))
                                    .unwrap_or(true);
                                (
                                    organized
                                        .map(|_| filename.clone())
                                        .map_err(|e| (filename, e)),
                                    synced,
                                )
                            })
                            .await;
                        let _ = this.update(cx, |this, cx| {
                            match (&organized, synced, toast) {
                                (Ok(name), true, Some(t)) => {
                                    toast::finish_download(cx, t, t!("{0} downloaded", name), true)
                                }
                                (Ok(name), false, Some(t)) => toast::finish_download(
                                    cx,
                                    t,
                                    t!("Could not download {0}", name),
                                    false,
                                ),
                                (Err((_, error)), _, Some(t)) => {
                                    toast::finish_download(cx, t, error.clone(), false)
                                }
                                _ => {}
                            }
                            if let Some(sharp) = this.sharp_preview.clone() {
                                sharp.update(cx, |sharp, cx| sharp.reload_gamejolt(cx));
                            }
                        });
                    })
                    .detach();
                }
                E::Failed {
                    id,
                    filename,
                    error,
                } => {
                    self.live.gj_download_pages.remove(&id);
                    if let Some((Some(toast), ..)) = self.live.gj_downloads.remove(&id) {
                        let message = if error.is_empty() {
                            t!("Could not download {0}", filename)
                        } else {
                            error
                        };
                        toast::finish_download(cx, toast, message, false);
                    }
                }
            }
        }
        for (toast, filename, path, total) in self.live.gj_downloads.values() {
            let (Some(toast), Some(total)) = (toast, total) else {
                continue;
            };
            let received = std::fs::metadata(path).map(|m| m.len()).unwrap_or(0);
            let progress = (received as f32 / *total as f32).min(0.99);
            toast::update_download(
                cx,
                *toast,
                t!(
                    "Downloading {0} — {1}%",
                    filename,
                    (received as f64 / *total as f64 * 100.0).round() as u64
                ),
                progress,
            );
        }
    }

    /// main `forceQuitRunningGames` (global Cmd+Option+Q).
    fn force_quit_running_games(&mut self, cx: &mut Context<Self>) {
        let Some(live) = Live::get(cx) else { return };
        cx.spawn(async move |this, cx| {
            cx.background_executor()
                .spawn(async move {
                    let post = |path: &str, timeout: u64| {
                        let _ = live.request("POST", path, None, MS(timeout));
                    };
                    post("/sharp-library/stop-all", 10_000);
                    post("/gamejolt/stop-all", 2_000);
                    let running: Vec<u64> = live
                        .request("GET", "/game/running", None, MS(2_000))
                        .ok()
                        .map(live::unwrap_data)
                        .filter(is_ok)
                        .and_then(|r| r.get("running").and_then(Value::as_array).cloned())
                        .unwrap_or_default()
                        .iter()
                        .filter_map(|g| g.get("appid").and_then(Value::as_u64))
                        .collect();
                    // EVE Online, Odyssey, Marvel Rivals, Baldur's Gate 3 use per-game stop paths.
                    for appid in [8500u64, 812140, 2767030, 1086940] {
                        if running.contains(&appid) {
                            let _ = live.request(
                                "POST",
                                "/kill",
                                Some(&json!({"appid": appid})),
                                MS(5_000),
                            );
                        }
                    }
                    post("/games/force-quit", 30_000);
                    post("/sharp-library/gog/stop-all", 30_000);
                })
                .await;
            let _ = this.update(cx, |this, cx| {
                this.refresh_running_games(cx);
            });
        })
        .detach();
    }

    // ─────────────────────────── library ───────────────────────────

    /// Refreshes Steam's status from the backend.
    pub(super) fn refresh_steam_status(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "GET",
            "/steam/status",
            None,
            live::DEFAULT_TIMEOUT,
            |this, status, cx| {
                if let Some(status) = status {
                    let flag =
                        |key: &str| status.get(key).and_then(Value::as_bool).unwrap_or(false);
                    let live = &mut this.live;
                    if set(&mut live.wine_steam_installed, flag("installed"))
                        | set(&mut live.wine_steam_running, flag("running"))
                        | set(&mut live.mac_steam_installed, flag("mac_installed"))
                        | set(&mut live.mac_steam_running, flag("mac_running"))
                    {
                        cx.notify();
                    }
                }
            },
        );
        live::call(
            cx,
            "GET",
            "/ubisoft/status",
            None,
            live::DEFAULT_TIMEOUT,
            |this, status, cx| {
                if let Some(status) = status {
                    let flag = |key: &str| status.get(key).and_then(Value::as_bool) == Some(true);
                    let installing = flag("installing");
                    if this.live.ubisoft_installing && !installing {
                        this.live.activity.pending |= LIBRARY;
                    }
                    if this.live.apply_ubisoft_status(
                        flag("installed"),
                        flag("running"),
                        installing,
                    ) {
                        cx.notify();
                    }
                }
            },
        );
        for launcher in [
            LauncherAction::Rockstar,
            LauncherAction::BattleNet,
            LauncherAction::EpicLauncher,
        ] {
            live::call(
                cx,
                "GET",
                format!("/{}/status", launcher.route()),
                None,
                live::DEFAULT_TIMEOUT,
                move |this, status, cx| {
                    if let Some(status) = status {
                        let flag =
                            |key: &str| status.get(key).and_then(Value::as_bool) == Some(true);
                        let next = LauncherStatus {
                            installed: flag("installed"),
                            running: flag("running"),
                            installing: flag("installing"),
                        };
                        let slot = this.live.launcher_status_mut(launcher);
                        let finished_install = slot.installing && !next.installing;
                        if *slot != next {
                            *slot = next;
                            if finished_install {
                                this.load_library(false, cx);
                            }
                            cx.notify();
                        }
                    }
                },
            );
        }
    }

    /// Start or stop the Rockstar Games Launcher or Battle.net, installing it
    /// first when it is missing.
    pub(super) fn toggle_store_launcher(
        &mut self,
        launcher: LauncherAction,
        cx: &mut Context<Self>,
    ) {
        let status = *self.live.launcher_status_mut(launcher);
        if status.installing {
            return;
        }
        let name = launcher.display_name();
        let route = launcher.route();
        if status.running {
            live::call(
                cx,
                "POST",
                format!("/{route}/stop"),
                None,
                live::DEFAULT_TIMEOUT,
                move |this, result, cx| {
                    let ok = result.as_ref().is_some_and(is_ok);
                    if ok {
                        this.live.launcher_status_mut(launcher).running = false;
                        toast::success(cx, t!("{0} stopped", name));
                    } else {
                        toast::error(
                            cx,
                            error_text(result.as_ref())
                                .unwrap_or_else(|| t!("Could not stop {0}", name)),
                        );
                    }
                    cx.notify();
                },
            );
            return;
        }
        live::call(
            cx,
            "POST",
            format!("/{route}/launch"),
            None,
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                let ok = result.as_ref().is_some_and(is_ok);
                let installing = result
                    .as_ref()
                    .and_then(|r| r.get("installing"))
                    .and_then(Value::as_bool)
                    == Some(true);
                if ok && installing {
                    this.live.launcher_status_mut(launcher).installing = true;
                    toast::info(cx, t!("Downloading and installing {0}…", name));
                } else if ok {
                    this.live.launcher_status_mut(launcher).running = true;
                    toast::success(cx, t!("Starting {0}…", name));
                } else {
                    toast::error(
                        cx,
                        error_text(result.as_ref())
                            .unwrap_or_else(|| t!("Could not start {0}", name)),
                    );
                }
                cx.notify();
            },
        );
    }

    fn watch_steamapps(&mut self, cx: &mut Context<Self>) {
        if self.live.watch_in_flight {
            return;
        }
        self.live.watch_in_flight = true;
        live::call(
            cx,
            "GET",
            "/steam/watch-steamapps",
            None,
            MS(30_000),
            |this, result, _| {
                this.live.watch_in_flight = false;
                let changed = result
                    .as_ref()
                    .and_then(|r| r.get("new_appids"))
                    .and_then(Value::as_array)
                    .is_some_and(|ids| !ids.is_empty());
                if changed || this.live.ubisoft_running {
                    this.live.activity.pending |= LIBRARY;
                }
            },
        );
    }

    /// Loads the library: coalesced Steam + Ubisoft load and merge.
    pub(super) fn load_library(&mut self, force: bool, cx: &mut Context<Self>) {
        if self.live.library_in_flight {
            if force {
                self.live.pending_force_reload = true;
            }
            return;
        }
        let Some(live) = Live::get(cx) else { return };
        self.live.library_in_flight = true;
        self.live.pending_force_reload = false;
        cx.spawn(async move |this, cx| {
            let mut refresh = force;
            loop {
                let (steam, ubisoft, launchers) = {
                    let live = live.clone();
                    cx.background_executor()
                        .spawn(async move {
                            let steam_path = if refresh {
                                "/steam/library?refresh=1"
                            } else {
                                "/steam/library"
                            };
                            let get = |path: &str| {
                                live.request("GET", path, None, MS(120_000))
                                    .ok()
                                    .map(live::unwrap_data)
                            };
                            std::thread::scope(|scope| {
                                let s = scope.spawn(|| get(steam_path));
                                let u = scope.spawn(|| get("/ubisoft/library"));
                                let r = scope.spawn(|| get("/rockstar/library"));
                                let b = scope.spawn(|| get("/battlenet/library"));
                                let e = scope.spawn(|| get("/epiclauncher/library"));
                                let join = |handle: std::thread::ScopedJoinHandle<'_, _>| {
                                    handle.join().ok().flatten()
                                };
                                (
                                    join(s),
                                    join(u),
                                    [
                                        ("rockstar", join(r)),
                                        ("battlenet", join(b)),
                                        ("epiclauncher", join(e)),
                                    ],
                                )
                            })
                        })
                        .await
                };
                if refresh {
                    let live = live.clone();
                    cx.background_executor()
                        .spawn(async move {
                            let _ = live.request("GET", "/scan", None, MS(120_000));
                        })
                        .await;
                }
                let again = this
                    .update(cx, |this, cx| {
                        if let Some(steam_games) = library_model::parse_library(steam.as_ref()) {
                            if let Some(reply) = &steam {
                                this.live.activity.watch(&live.home(), reply);
                            }
                            let ubisoft_games =
                                library_model::parse_library(ubisoft.as_ref()).unwrap_or_default();
                            let mut games =
                                library_model::merge_libraries(steam_games, ubisoft_games);
                            for (source, list) in &launchers {
                                let list =
                                    library_model::parse_library(list.as_ref()).unwrap_or_default();
                                games.extend(list.into_iter().map(|mut game| {
                                    game.source = Some((*source).to_owned());
                                    game
                                }));
                            }
                            this.live.installed_count =
                                games.iter().filter(|g| g.installed).count();
                            this.live.library = games;
                            this.rebuild_display_games(cx);
                            // LibraryView-only: never while setup/migration covers it.
                            if !this.live.library.is_empty()
                                && !this.show_setup
                                && !this.live.migration
                            {
                                this.apply_default_rules_once(cx);
                            }
                        }
                        this.refresh_steam_status(cx);
                        if std::mem::take(&mut this.live.update_check_after_library) {
                            this.check_for_updates(cx);
                        }
                        let again = this.live.pending_force_reload;
                        this.live.pending_force_reload = false;
                        if !again {
                            this.live.library_in_flight = false;
                        }
                        cx.notify();
                        again
                    })
                    .unwrap_or(false);
                if !again {
                    break;
                }
                refresh = true;
            }
        })
        .detach();
    }

    /// LibraryView `applyDefaultRulesOnce`: earlier builds seeded every Steam
    /// bottle with an explicit vkd3d override that masked the backend's
    /// recommended route. Reset untouched vkd3d seeds once per machine.
    fn apply_default_rules_once(&mut self, cx: &mut Context<Self>) {
        if self.live.default_rules_applied {
            return;
        }
        self.live.default_rules_applied = true;
        self.save_ui_state(cx);
        let repairs: Vec<(String, String, String)> = self
            .live
            .library
            .iter()
            .filter(|g| {
                g.page() == LibraryPage::Steam && g.installed && g.preferred_pipeline() == "vkd3d"
            })
            .filter_map(|g| {
                let recommended = g
                    .available_pipelines
                    .as_ref()?
                    .iter()
                    .find(|p| p.recommended)?
                    .id
                    .clone()
                    .filter(|id| !id.is_empty() && id != "vkd3d")?;
                Some((g.bottle_id(), g.name.clone(), recommended))
            })
            .collect();
        if repairs.is_empty() {
            return;
        }
        let Some(live) = Live::get(cx) else { return };
        cx.spawn(async move |this, cx| {
            cx.background_executor()
                .spawn(async move {
                    std::thread::scope(|scope| {
                        for (id, name, pipeline) in &repairs {
                            let live = &live;
                            scope.spawn(move || {
                                let _ = live.request(
                                    "POST",
                                    "/bottles/edit",
                                    Some(&json!({
                                        "id": id,
                                        "name": name,
                                        "preferredPipeline": pipeline,
                                    })),
                                    live::DEFAULT_TIMEOUT,
                                );
                            });
                        }
                    });
                })
                .await;
            let _ = this.update(cx, |this, cx| this.load_library(false, cx));
        })
        .detach();
    }

    /// Whether the game is hidden from its pages now: hidden in its settings, and Settings is not showing hidden games.
    pub(super) fn is_hidden(&self, game: &LibGame) -> bool {
        !self.show_hidden_games
            && !self.live.hidden_games.is_empty()
            && self.live.hidden_games.contains(&game.hide_key())
    }

    /// Game Settings > Presentation > Hide from library.
    pub(super) fn set_game_hidden(&mut self, game: &LibGame, hidden: bool, cx: &mut Context<Self>) {
        let key = game.hide_key();
        let changed = if hidden {
            self.live.hidden_games.insert(key)
        } else {
            self.live.hidden_games.remove(&key)
        };
        if !changed {
            return;
        }
        self.save_ui_state(cx);
        if hidden && !self.show_hidden_games {
            // it leaves the page, and its settings with it
            self.game_settings_open = false;
            toast::success(
                cx,
                t!(
                    "{0} is hidden. Settings > General shows hidden games.",
                    game.name
                ),
            );
        }
        self.apply_hidden_games(cx);
    }

    /// Game Settings > Presentation > Favorite: the game goes first on its page.
    pub(super) fn set_game_favorite(
        &mut self,
        game: &LibGame,
        favorite: bool,
        cx: &mut Context<Self>,
    ) {
        let key = game.hide_key();
        let changed = if favorite {
            self.live.favorite_games.insert(key)
        } else {
            self.live.favorite_games.remove(&key)
        };
        if changed {
            self.save_ui_state(cx);
            self.rebuild_display_games(cx);
            cx.notify();
        }
    }

    /// Settings > General > Show hidden games.
    pub(super) fn set_show_hidden_games(&mut self, show: bool, cx: &mut Context<Self>) {
        self.show_hidden_games = show;
        self.save_ui_state(cx);
        self.apply_hidden_games(cx);
    }

    /// The pages without the hidden games: the app's own lists and the Sharp Library's collections.
    pub(super) fn apply_hidden_games(&mut self, cx: &mut Context<Self>) {
        self.sync_sharp_hidden(cx);
        self.rebuild_display_games(cx);
        cx.notify();
    }

    /// The Sharp Library's collections leave out the hidden games.
    pub(super) fn sync_sharp_hidden(&mut self, cx: &mut Context<Self>) {
        let hidden: HashSet<u64> = if self.show_hidden_games {
            HashSet::new()
        } else {
            self.live
                .hidden_games
                .iter()
                .filter_map(|key| key.rsplit(':').next()?.parse().ok())
                .collect()
        };
        if let Some(sharp) = self.sharp_preview.clone() {
            sharp.update(cx, |sharp, cx| {
                if sharp.hidden != hidden {
                    sharp.hidden = hidden;
                    cx.notify();
                }
            });
        }
    }

    /// Recompute the displayed (installed, ordered) list and its artwork.
    pub(super) fn rebuild_display_games(&mut self, cx: &mut Context<Self>) {
        let page = self.page;
        let library: Vec<LibGame> = self
            .live
            .library
            .iter()
            .chain(&self.live.deck_games)
            .filter(|game| game.on_page(page) && !self.is_hidden(game))
            .cloned()
            .collect();
        let games = library_model::apply_card_order(
            library_model::live_games(&library, &self.live.play_history),
            self.live
                .card_order
                .get(page.storage_id())
                .map(Vec::as_slice)
                .unwrap_or_default(),
        );
        let previous = self.selected_key();
        self.games = favorites_first(games, &self.live.favorite_games);
        if let Some(key) = previous {
            if let Some(index) = self.games.iter().position(|g| g.key() == key) {
                self.selected_game = index;
            } else {
                self.selected_game = 0;
            }
        }
        self.selected_game = self.selected_game.min(self.games.len().saturating_sub(1));
        // The hero shows the first search match when the selection is filtered
        // out; keep handlers (EXE, Steam Emu, Bottle) pointed at that same game.
        let matches = self.matching_games();
        if !matches.is_empty() && !matches.contains(&self.selected_game) {
            self.selected_game = matches[0];
        }
        for game in &self.games {
            self.request_art(game, cx);
        }
        // Ubisoft icon extraction retry (LibraryView: 1.5 s × 12).
        let pending = self
            .games
            .iter()
            .any(|g| g.is_launcher_game() && g.icon_pending);
        if !pending {
            self.live.icon_refresh_attempts = 0;
        } else if !self.live.icon_refresh_scheduled && self.live.icon_refresh_attempts < 12 {
            self.live.icon_refresh_scheduled = true;
            cx.spawn(async move |this, cx| {
                cx.background_executor().timer(MS(1500)).await;
                let _ = this.update(cx, |this, cx| {
                    this.live.icon_refresh_scheduled = false;
                    this.live.icon_refresh_attempts += 1;
                    this.load_library(false, cx);
                });
            })
            .detach();
        }
        self.on_featured_changed(cx);
        // Electron recomputes the Bottle selector from the reloaded game.
        if !self.live.pipeline_saving {
            if let Some(game) = self.games.get(self.selected_game) {
                self.live.selected_pipeline = library_model::effective_pipeline(game);
            }
        }
    }

    pub(super) fn selected_key(&self) -> Option<(LibraryPage, u64)> {
        self.games.get(self.selected_game).map(LibGame::key)
    }

    pub(super) fn request_art(&self, game: &LibGame, cx: &mut Context<Self>) {
        // The Sharp Library resolves its own entries' artwork.
        if game.art_key.is_some() {
            return;
        }
        let Some(cache) = crate::artwork::cache(cx) else {
            return;
        };
        use crate::artwork::{Candidate as C, steam_cdn, store_background};
        let appid = game.appid;
        let embedded = game.embedded_icon_path.clone().map(C::LocalFile);
        let (card, hero): (Vec<C>, Vec<C>) = if game.is_launcher_game() {
            let urls: Vec<C> = [
                game.ubisoft_artwork_url.clone(),
                game.cover_url.clone(),
                game.header_url.clone(),
            ]
            .into_iter()
            .flatten()
            .filter(|u| !u.is_empty())
            .map(C::Url)
            .collect();
            // The launcher's own cover art (Battle.net's key art) comes first for
            // the card; the wide hero prefers SteamGridDB and falls back to it.
            let launcher_art = game
                .card_art_path
                .clone()
                .filter(|path| !path.is_empty())
                .map(C::LocalFile);
            // Ubisoft keeps no cover art: the same title's Steam store release has a proper
            // cover and hero, ahead of Ubisoft's page art and the game's EXE icon.
            let steam_store = |hero: bool| {
                (game.page() == LibraryPage::Ubisoft).then(|| C::SteamStoreByName {
                    name: game.name.clone(),
                    hero,
                })
            };
            let mut card: Vec<C> = steam_store(false).into_iter().collect();
            card.extend(launcher_art.clone());
            card.extend(urls.clone());
            card.push(C::SteamGridDb {
                name: game.name.clone(),
                hero: false,
            });
            card.extend(embedded.clone());
            let mut hero: Vec<C> = steam_store(true).into_iter().collect();
            hero.extend(urls);
            hero.push(C::SteamGridDb {
                name: game.name.clone(),
                hero: true,
            });
            hero.extend(launcher_art);
            hero.extend(embedded);
            (card, hero)
        } else if game.is_shortcut() {
            // Non-Steam shortcuts have no store artwork: Steam's own custom
            // grid images first, then SteamGridDB by name, then the EXE icon.
            let mut card = vec![
                C::Backend(format!("/art/grid/{appid}/poster")),
                C::Backend(format!("/art/grid/{appid}/header")),
                C::SteamGridDb {
                    name: game.name.clone(),
                    hero: false,
                },
            ];
            card.extend(embedded.clone());
            let mut hero = vec![
                C::Backend(format!("/art/grid/{appid}/hero")),
                C::SteamGridDb {
                    name: game.name.clone(),
                    hero: true,
                },
            ];
            hero.extend(embedded);
            (card, hero)
        } else {
            let primary = game
                .cover_url
                .clone()
                .filter(|u| !u.is_empty())
                .unwrap_or_else(|| steam_cdn(appid, "library_600x900_2x"));
            let header = game
                .header_url
                .clone()
                .filter(|u| !u.is_empty())
                .unwrap_or_else(|| steam_cdn(appid, "header"));
            // The Steam client's own library art (`/art/library`) comes right after custom grid art: newer games
            // keep theirs at content-hashed URLs, so the fixed CDN URLs below miss for them. A card never falls back
            // to the store page's background, a dark blur that buried those cards; the store's hashed header does.
            let mut card = vec![
                C::Backend(format!("/art/grid/{appid}/poster")),
                C::Backend(format!("/art/grid/{appid}/header")),
                C::Backend(format!("/art/library/{appid}/poster")),
                C::Url(primary.clone()),
                C::Url(format!("https://steamdb.info/resize/600x900/{primary}")),
                C::Url(steam_cdn(appid, "library_hero")),
                C::Url(header.clone()),
                C::StoreDetails { appid, hero: false },
                C::Backend(format!("/art/library/{appid}/header")),
            ];
            card.extend(embedded);
            let hero = vec![
                C::Backend(format!("/art/grid/{appid}/hero")),
                C::Backend(format!("/art/library/{appid}/hero")),
                C::Url(steam_cdn(appid, "library_hero")),
                C::Url(primary),
                C::Url(header),
                C::StoreDetails { appid, hero: true },
                C::Url(store_background(appid)),
            ];
            (card, hero)
        };
        let source = game.page().storage_id();
        // Art that arrived after an earlier miss (an extracted icon, or the
        // launcher's cached cover) gets another try.
        let ubisoft_icon_ready = game.is_launcher_game()
            && (game.embedded_icon_path.is_some() || game.card_art_path.is_some());
        cache.update(cx, |cache, cx| {
            if ubisoft_icon_ready {
                // The extracted EXE icon arrived after an earlier miss: retry.
                for kind in ["card", "hero"] {
                    let key = format!("{source}-{appid}-{kind}");
                    if cache.state(&key) == Some(&crate::artwork::ArtState::Missing) {
                        cache.forget(&key, cx);
                    }
                }
            }
            cache.resolve(format!("{source}-{appid}-card"), card, cx);
            cache.resolve(format!("{source}-{appid}-hero"), hero, cx);
        });
    }

    pub(super) fn tilted_art(
        &self,
        game: &LibGame,
        angle: i32,
        cx: &mut Context<Self>,
    ) -> Option<PathBuf> {
        let source = game.page().storage_id();
        let key = format!("{source}-{}-card", game.appid);
        crate::artwork::cache(cx)?.update(cx, |cache, cx| cache.tilted(&key, angle, cx))
    }

    /// The hero's image: portrait art (a launcher's cover) goes through its
    /// generated wide version; None while that is still rendering.
    pub(super) fn hero_art_path(&self, game: &LibGame, cx: &mut Context<Self>) -> Option<PathBuf> {
        let base = self.art_path(game, true, cx)?;
        if game.preview_art.is_some() {
            return Some(base);
        }
        let cache = crate::artwork::cache(cx)?;
        match cache.update(cx, |cache, cx| cache.wide_hero(&base, cx)) {
            crate::artwork::HeroArt::AsIs => Some(base),
            crate::artwork::HeroArt::Wide(wide) => wide,
        }
    }

    pub(super) fn art_path(&self, game: &LibGame, hero: bool, cx: &App) -> Option<PathBuf> {
        if let Some((cover, hero_art)) = game.preview_art {
            return Some(asset_path(if hero { hero_art } else { cover }));
        }
        if let Some(key) = &game.art_key {
            let custom = self.live.custom_art.get(key).and_then(|(card, hero_art)| {
                let card = card.as_deref().map(PathBuf::from).filter(|p| p.is_file());
                let hero_art = hero_art
                    .as_deref()
                    .map(PathBuf::from)
                    .filter(|p| p.is_file());
                if hero { hero_art.or(card) } else { card }
            });
            let cache = crate::artwork::cache(cx);
            let cache = || cache.as_ref().map(|cache| cache.read(cx));
            return custom
                .or_else(|| {
                    hero.then(|| cache()?.path(&format!("{key}-hero")))
                        .flatten()
                })
                .or_else(|| cache()?.path(key));
        }
        let source = game.page().storage_id();
        let kind = if hero { "hero" } else { "card" };
        let cache = crate::artwork::cache(cx)?;
        let cache = cache.read(cx);
        cache
            .path(&format!("{source}-{}-{kind}", game.appid))
            .or_else(|| {
                if hero {
                    cache.path(&format!("{source}-{}-card", game.appid))
                } else {
                    None
                }
            })
    }

    // ─────────────────────── running / play / stop ───────────────────────

    /// The game is being started, or runs and has not shown a window yet
    pub(super) fn is_loading(&self, appid: u64) -> bool {
        self.live.launching == Some(appid)
            || self
                .live
                .loading
                .as_ref()
                .is_some_and(|loading| loading.0 == appid)
    }

    /// Ends "Loading..." once the game has a window of its own, or after a while without one (a game in a headset,
    /// one that only shows in the menu bar).
    fn watch_loading(&mut self, cx: &mut Context<Self>) {
        let Some((appid, before, since)) = &self.live.loading else {
            return;
        };
        let waited = since.elapsed();
        let shown = waited > LOADING_AT_LEAST
            && game_windows().iter().any(|window| !before.contains(window));
        let gone = self.live.launching != Some(*appid)
            && !self.is_running(*appid)
            && waited > LOADING_UNSEEN;
        if shown || gone || waited > LOADING_AT_MOST {
            self.live.loading = None;
            cx.notify();
        }
    }

    pub(super) fn is_running(&self, appid: u64) -> bool {
        self.live.running.contains_key(&appid) || self.live.deck_running.contains(&appid)
    }

    /// Tells Discord which game is being played, or that none is.
    pub(super) fn update_discord(&mut self) {
        let activity = self
            .discord_presence
            .then(|| self.discord_activity())
            .flatten();
        self.live.discord.set(activity);
    }

    /// The game Discord shows: of those running, the one started last. A hidden game is never shown, whether or not
    /// Settings lists hidden games.
    pub(super) fn discord_activity(&mut self) -> Option<crate::discord::Activity> {
        let live = &mut self.live;
        let (running, deck_running) = (&live.running, &live.deck_running);
        live.discord_started
            .retain(|appid, _| running.contains_key(appid) || deck_running.contains(appid));
        let now = SystemTime::now()
            .duration_since(SystemTime::UNIX_EPOCH)
            .map_or(0, |now| now.as_secs());
        for (appid, pid) in running
            .iter()
            .map(|(appid, pid)| (*appid, *pid))
            .chain(deck_running.iter().map(|appid| (*appid, 0)))
        {
            live.discord_started
                .entry(appid)
                .or_insert_with(|| crate::discord::process_started(pid).unwrap_or(now));
        }
        let (game, started) = live
            .library
            .iter()
            .chain(&live.deck_games)
            .filter(|game| !game.name.trim().is_empty())
            .filter(|game| !live.hidden_games.contains(&game.hide_key()))
            .filter_map(|game| Some((game, *live.discord_started.get(&game.appid)?)))
            .max_by_key(|(game, started)| (*started, game.appid))?;
        Some(crate::discord::Activity {
            name: game.name.clone(),
            started,
            images: game.public_art(),
        })
    }

    /// Mirror the Sharp Library's installed games into the deck pages.
    pub(super) fn sync_deck_games(
        &mut self,
        sharp: gpui::Entity<crate::sharp_preview::SharpPreview>,
        cx: &mut Context<Self>,
    ) {
        let entries = sharp.read(cx).deck_games();
        let mut running = HashSet::new();
        let mut busy = HashSet::new();
        let mut progress = HashMap::new();
        let games: Vec<LibGame> = entries
            .into_iter()
            .map(|entry| {
                let appid = library_model::external_appid(entry.source, &entry.id);
                if entry.running {
                    running.insert(appid);
                }
                if entry.busy {
                    busy.insert(appid);
                }
                if let Some(percent) = entry.progress {
                    progress.insert(appid, percent);
                }
                LibGame {
                    appid,
                    name: entry.name,
                    installed: true,
                    source: Some(entry.source.to_owned()),
                    external_id: Some(entry.id),
                    art_key: Some(entry.art_key),
                    preferred_pipeline: entry.engine,
                    deck_engine_options: entry.engine_options,
                    executable_path: entry.executable,
                    launched_executable: entry.launched_executable,
                    game_dir: entry.folder,
                    needs_install: !entry.installed,
                    playtime_forever: entry.playtime_seconds / 60,
                    last_played_at: entry.last_played_at,
                    sharp_settings: entry.settings,
                    ..Default::default()
                }
            })
            .collect();
        let changed = games != self.live.deck_games;
        if changed
            || running != self.live.deck_running
            || busy != self.live.deck_busy
            || progress != self.live.deck_progress
        {
            self.live.deck_running = running;
            self.live.deck_busy = busy;
            self.live.deck_progress = progress;
            if changed {
                self.live.deck_games = games;
                if self.page.sharp_source().is_some() {
                    self.rebuild_display_games(cx);
                }
            }
            cx.notify();
        } else if self.page.sharp_source().is_some() {
            // Setup steps (prefix, login, sync) show on these pages.
            cx.notify();
        }
    }

    /// Download an owned GOG game into its managed folder.
    pub(super) fn install_deck_game(&mut self, game: LibGame, cx: &mut Context<Self>) {
        let (Some(id), Some(sharp)) = (game.external_id.clone(), self.sharp_preview.clone()) else {
            return;
        };
        let source = game.source.clone().unwrap_or_default();
        sharp.update(cx, |sharp, cx| sharp.deck_install(&source, &id, cx));
    }

    /// Pick a card or hero image for a Sharp Library entry.
    pub(super) fn pick_custom_art(&mut self, game: LibGame, hero: bool, cx: &mut Context<Self>) {
        let Some(key) = game.art_key.clone() else {
            return;
        };
        cx.spawn(async move |this, cx| {
            let title = if hero {
                t!("Choose hero art for {0}", game.name)
            } else {
                t!("Choose card art for {0}", game.name)
            };
            let Some(file) = crate::file_picker::Ask::new(crate::file_picker::What::File, title)
                .files(t!("Image"), &["png", "jpg", "jpeg", "webp", "gif"])
                .one(cx)
                .await
            else {
                return;
            };
            let picked = file.to_string_lossy().into_owned();
            let _ = this.update(cx, move |this, cx| {
                let path = match Live::get(cx) {
                    Some(live) => keep_custom_art(&live.home(), &key, hero, &picked),
                    None => picked,
                };
                let entry = this.live.custom_art.entry(key).or_default();
                if hero {
                    entry.1 = Some(path);
                } else {
                    entry.0 = Some(path);
                }
                this.save_ui_state(cx);
                cx.notify();
            });
        })
        .detach();
    }

    pub(super) fn reset_custom_art(&mut self, game: &LibGame, cx: &mut Context<Self>) {
        if let Some(key) = &game.art_key {
            self.live.custom_art.remove(key);
            self.save_ui_state(cx);
            cx.notify();
        }
    }

    fn refresh_running_games(&mut self, cx: &mut Context<Self>) {
        if self.live.running_poll_in_flight {
            return;
        }
        self.live.running_poll_in_flight = true;
        live::call(
            cx,
            "GET",
            "/game/running",
            None,
            live::DEFAULT_TIMEOUT,
            |this, result, cx| {
                this.live.running_poll_in_flight = false;
                let Some(result) = result.filter(is_ok) else {
                    return;
                };
                let Some(list) = result.get("running").and_then(Value::as_array) else {
                    return;
                };
                let mut next = HashMap::new();
                for entry in list {
                    let appid = entry.get("appid").and_then(Value::as_u64).unwrap_or(0);
                    let pid = entry.get("pid").and_then(Value::as_u64).unwrap_or(0);
                    if appid > 0 && pid > 0 {
                        next.insert(appid, pid);
                    }
                }
                let stopped = this
                    .live
                    .running
                    .keys()
                    .any(|appid| !next.contains_key(appid));
                if next != this.live.running {
                    this.live.activity.monitor(&next);
                    this.live.running = next;
                    cx.notify();
                }
                if stopped {
                    this.live.activity.pending |= LIBRARY;
                }
            },
        );
    }

    pub(super) fn stop_game(&mut self, game: LibGame, cx: &mut Context<Self>) {
        let body = json!({"appid": game.appid});
        live::call(
            cx,
            "POST",
            "/kill",
            Some(body),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                if !result.as_ref().is_some_and(is_ok) {
                    toast::error(
                        cx,
                        error_text(result.as_ref())
                            .unwrap_or_else(|| t!("Failed to stop {0}", game.name)),
                    );
                    return;
                }
                this.live.running.remove(&game.appid);
                this.live.activity.monitor(&this.live.running);
                toast::success(cx, t!("Stopped {0}", game.name));
                this.load_library(false, cx);
                cx.notify();
            },
        );
    }

    /// LibraryView `launchGame` (Play doubles as Stop while running).
    /// Started from the headset, a game that is not on the MetalVR route shows nothing there.
    fn say_where_it_plays(&self, game: &LibGame, cx: &mut Context<Self>) {
        let selected = self
            .games
            .get(self.selected_game)
            .is_some_and(|selected| selected.appid == game.appid);
        if crate::vr_panel::from_headset() && selected && self.live.selected_pipeline != "metalvr" {
            toast::show_for(
                cx,
                t!(
                    "{0} plays on your Mac's screen. To play it in the headset, choose MetalVR in its settings.",
                    game.name
                ),
                toast::ToastKind::Info,
                MS(9_000),
            );
        }
    }

    pub(super) fn launch_game(&mut self, game: LibGame, cx: &mut Context<Self>) {
        if !self.live.enabled {
            // the sample library starts nothing: it shows what starting looks like
            if self.live.loading.take().is_none() {
                self.live.loading = Some((game.appid, Vec::new(), Instant::now()));
                cx.spawn(async move |this, cx| {
                    cx.background_executor().timer(Duration::from_secs(4)).await;
                    let _ = this.update(cx, |this, cx| {
                        this.live.loading = None;
                        cx.notify();
                    });
                })
                .detach();
            }
            cx.notify();
            return;
        }
        if let (Some(id), Some(sharp)) = (game.external_id.clone(), self.sharp_preview.clone()) {
            if self.live.deck_busy.contains(&game.appid)
                || self.live.deck_progress.contains_key(&game.appid)
            {
                return;
            }
            if game.needs_install {
                let page = game.page();
                if self.live.library_locations.contains(page.storage_id()) {
                    self.install_deck_game(game, cx);
                } else {
                    self.ask_drive(page, drive_impl::DriveNext::DeckInstall(game), cx);
                }
                return;
            }
            let running = self.is_running(game.appid);
            let source = game.source.clone().unwrap_or_default();
            sharp.update(cx, |sharp, cx| sharp.deck_toggle(&source, &id, running, cx));
            if !running {
                self.live.loading = Some((game.appid, game_windows(), Instant::now()));
                let now = SystemTime::now()
                    .duration_since(SystemTime::UNIX_EPOCH)
                    .map(|d| d.as_millis() as i64)
                    .unwrap_or(0);
                self.live.play_history.insert(game.appid.to_string(), now);
                self.save_ui_state(cx);
            }
            return;
        }
        if self.is_running(game.appid) {
            self.stop_game(game, cx);
            return;
        }
        if self.live.launching == Some(game.appid) {
            return;
        }
        self.say_where_it_plays(&game, cx);
        self.live.launching = Some(game.appid);
        self.live.loading = Some((game.appid, game_windows(), std::time::Instant::now()));
        cx.notify();
        let (endpoint, body) = library_model::launch_request(&game);
        live::call(
            cx,
            "POST",
            endpoint,
            Some(body),
            MS(600_000),
            move |this, result, cx| {
                this.live.launching = None;
                if result.as_ref().is_some_and(is_ok) {
                    let result = result.unwrap();
                    if let Some(pid) = result.get("pid").and_then(Value::as_u64).filter(|p| *p > 0)
                    {
                        this.live.running.insert(game.appid, pid);
                        this.live.activity.monitor(&this.live.running);
                    }
                    this.live.activity.handoff();
                    let now = SystemTime::now()
                        .duration_since(SystemTime::UNIX_EPOCH)
                        .map(|d| d.as_millis() as i64)
                        .unwrap_or(0);
                    this.live.play_history.insert(game.appid.to_string(), now);
                    this.save_ui_state(cx);
                    toast::success(cx, t!("Launched {0}", game.name));
                    show_launch_quit_hint(game.name.clone(), cx);
                } else {
                    this.live.loading = None;
                    toast::error(
                        cx,
                        error_text(result.as_ref())
                            .unwrap_or_else(|| t!("Failed to launch {0}", game.name)),
                    );
                }
                cx.notify();
            },
        );
    }

    // ───────────────────────── hero settings ─────────────────────────

    /// LibraryView `watch(featuredGame)`.
    pub(super) fn on_featured_changed(&mut self, cx: &mut Context<Self>) {
        let key = self.selected_key();
        if key == self.live.featured_key {
            return;
        }
        self.live.featured_key = key;
        let Some(game) = self.games.get(self.selected_game).cloned() else {
            return;
        };
        self.live.selected_pipeline = library_model::effective_pipeline(&game);
        if !self.live.enabled {
            return;
        }
        if self.live.selected_pipeline == "metalvr" {
            self.load_vr_server_status(cx);
        }
        self.load_game_settings(cx);
        if game.installed && game.page() == LibraryPage::Steam && !game.is_shortcut() {
            let appid = game.appid;
            live::call(
                cx,
                "GET",
                format!("/goldberg/status?appid={appid}"),
                None,
                live::DEFAULT_TIMEOUT,
                move |this, result, cx| {
                    if this.selected_key() != Some((LibraryPage::Steam, appid)) {
                        return;
                    }
                    if let Some(result) = result.filter(is_ok) {
                        this.live.steam_emu_active = result
                            .get("goldberg_active")
                            .and_then(Value::as_bool)
                            .unwrap_or(false);
                        cx.notify();
                    }
                },
            );
        } else {
            self.live.steam_emu_active = false;
        }
    }

    pub(super) fn load_game_settings(&mut self, cx: &mut Context<Self>) {
        self.load_game_tuning(cx);
        self.load_packed_app_status(cx);
        live::call(
            cx,
            "GET",
            "/config",
            None,
            live::DEFAULT_TIMEOUT,
            |this, config, cx| {
                if let Some(config) = config.filter(is_ok) {
                    this.live.controller_input =
                        match config.get("controllerInput").and_then(Value::as_str) {
                            Some("x") => "x",
                            Some("d") => "d",
                            _ => "off",
                        };
                    this.live.msync = config.get("msync").and_then(Value::as_bool) != Some(false);
                    this.live.metal_hud =
                        config.get("metalHud").and_then(Value::as_bool) == Some(true);
                    this.live.metal_hud_elements = config
                        .get("metalHudElements")
                        .and_then(Value::as_str)
                        .unwrap_or("")
                        .split(',')
                        .filter(|name| !name.is_empty())
                        .map(str::to_owned)
                        .collect();
                    this.live.ray_tracing =
                        config.get("rayTracing").and_then(Value::as_bool) == Some(true);
                    this.live.window_mode = config
                        .get("windowMode")
                        .and_then(Value::as_str)
                        .unwrap_or("default")
                        .to_owned();
                    this.live.game_resolution = config
                        .get("gameResolution")
                        .and_then(Value::as_str)
                        .unwrap_or("default")
                        .to_owned();
                    if !this.game_settings_open {
                        this.fill_resolution_input(cx);
                    }
                    this.live.x87 =
                        config.get("x87Acceleration").and_then(Value::as_bool) == Some(true);
                    cx.notify();
                }
            },
        );
        {
            live::call(
                cx,
                "GET",
                "/framerate",
                None,
                live::DEFAULT_TIMEOUT,
                |this, state, cx| {
                    if let Some(state) = state.filter(is_ok) {
                        this.apply_frame_rate_state(&state);
                        cx.notify();
                    }
                },
            );
        }
        live::call(
            cx,
            "GET",
            "/metalfx/state",
            None,
            live::DEFAULT_TIMEOUT,
            |this, state, cx| {
                if let Some(state) = state.filter(is_ok) {
                    let factor = state.get("factor").and_then(Value::as_f64).unwrap_or(2.0);
                    this.live.metal_fx_mode =
                        if state.get("enabled").and_then(Value::as_bool) == Some(false) {
                            "off"
                        } else if (factor - 1.5).abs() < 0.01 {
                            "1.5"
                        } else if (factor - 1.75).abs() < 0.01 {
                            "1.75"
                        } else {
                            "2.0"
                        };
                    cx.notify();
                }
            },
        );
    }

    /// The selected game's Game Settings > Advanced, into the overlay's fields.
    pub(super) fn load_game_tuning(&mut self, cx: &mut Context<Self>) {
        let key = self
            .games
            .get(self.selected_game)
            .and_then(LibGame::tuning_key)
            .map(|(provider, id)| (provider.to_owned(), id));
        if self.live.tuning.key != key {
            self.live.tuning = GameTuning {
                key: key.clone(),
                ..GameTuning::default()
            };
            self.env_edit = None;
            if let Some([add, _, _]) = &self.tuning_inputs {
                add.update(cx, |input, cx| input.clear(cx));
            }
            self.fill_tuning_inputs(cx);
        }
        let Some((provider, id)) = key else {
            return;
        };
        if !self.live.enabled {
            return;
        }
        let path = format!(
            "/game-tuning?provider={}&id={}",
            query_escape(&provider),
            query_escape(&id)
        );
        live::call(
            cx,
            "GET",
            path,
            None,
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                let key = (provider, id);
                if this.live.tuning.key.as_ref() != Some(&key) || this.live.tuning.busy {
                    return;
                }
                if let Some(result) = result.filter(is_ok) {
                    this.live.tuning = GameTuning::from_response(key, &result);
                    this.fill_tuning_inputs(cx);
                    cx.notify();
                }
            },
        );
    }

    /// The DLL overrides and launch arguments fields show the saved values. (The variables are a list, and their field only adds to it.)
    pub(super) fn fill_tuning_inputs(&mut self, cx: &mut Context<Self>) {
        let Some([_, dlls, args]) = self.tuning_inputs.clone() else {
            return;
        };
        for (field, value) in [
            (dlls, self.live.tuning.dll_overrides.clone()),
            (args, self.live.tuning.launch_args.clone()),
        ] {
            field.update(cx, |input, cx| {
                if input.content.as_ref() != value {
                    input.clear(cx);
                    input.content = value.into();
                }
            });
        }
    }

    /// Saves part of the selected game's Game Settings > Advanced (the fields left out keep theirs).
    pub(super) fn save_game_tuning(
        &mut self,
        changes: Value,
        success: Option<&'static str>,
        cx: &mut Context<Self>,
    ) {
        self.save_game_tuning_then(changes, success, |_, _| {}, cx);
    }

    /// As save_game_tuning, with what to do once they are saved.
    fn save_game_tuning_then(
        &mut self,
        changes: Value,
        success: Option<&'static str>,
        saved: impl FnOnce(&mut Self, &mut Context<Self>) + 'static,
        cx: &mut Context<Self>,
    ) {
        if !self.live.enabled || self.live.tuning.busy {
            return;
        }
        let Some((provider, id)) = self.live.tuning.key.clone() else {
            return;
        };
        let name = self
            .games
            .get(self.selected_game)
            .map(|game| game.name.clone())
            .unwrap_or_default();
        let mut body = json!({"provider": provider, "id": id});
        if let (Some(body), Value::Object(changes)) = (body.as_object_mut(), changes) {
            body.extend(changes);
        }
        self.live.tuning.busy = true;
        cx.notify();
        live::call(
            cx,
            "POST",
            "/game-tuning",
            Some(body),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                let key = (provider, id);
                if this.live.tuning.key.as_ref() != Some(&key) {
                    return;
                }
                this.live.tuning.busy = false;
                match result {
                    Some(result) if is_ok(&result) => {
                        this.live.tuning = GameTuning::from_response(key, &result);
                        this.fill_tuning_inputs(cx);
                        saved(this, cx);
                        if let Some(success) = success {
                            toast::success(cx, t!("{0}: {1}", name, crate::i18n::text(success)));
                        }
                    }
                    other => {
                        let detail = other
                            .as_ref()
                            .and_then(|value| value.get("error"))
                            .and_then(Value::as_str)
                            .map(str::to_owned)
                            .unwrap_or_else(|| t!("the backend did not answer").to_owned());
                        toast::error(cx, t!("Could not save {0}'s settings: {1}", name, detail));
                    }
                }
                cx.notify();
            },
        );
    }

    /// Measures the selected game's shader caches for Game Settings > Storage.
    pub(super) fn load_game_caches(&mut self, cx: &mut Context<Self>) {
        let Some(game) = self.games.get(self.selected_game) else {
            return;
        };
        let key = game.key();
        let body = game.cache_request();
        if self.live.game_caches.key != Some(key) {
            let removing = self.live.game_caches.removing;
            self.live.game_caches = GameCaches {
                key: Some(key),
                sizes: None,
                removing,
            };
        }
        if !self.live.enabled {
            return;
        }
        live::call(
            cx,
            "POST",
            "/cache/game-size",
            Some(body),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                if this.live.game_caches.key != Some(key) {
                    return;
                }
                if let Some(lanes) = result
                    .filter(is_ok)
                    .as_ref()
                    .and_then(|result| result.get("lanes"))
                    .and_then(Value::as_object)
                {
                    this.live.game_caches.sizes = Some(
                        lanes
                            .iter()
                            .filter_map(|(lane, sizes)| {
                                Some((lane.clone(), sizes.get("bytes")?.as_u64()?))
                            })
                            .collect(),
                    );
                    cx.notify();
                }
            },
        );
    }

    /// Game Settings > Storage > Remove Shader Cache: one route's caches of the selected game.
    pub(super) fn remove_game_cache(
        &mut self,
        lane: &'static str,
        name: &'static str,
        cx: &mut Context<Self>,
    ) {
        if !self.live.enabled || self.live.game_caches.removing.is_some() {
            return;
        }
        let Some(game) = self.games.get(self.selected_game) else {
            return;
        };
        let title = game.name.clone();
        let mut body = game.cache_request();
        body["lane"] = json!(lane);
        self.live.game_caches.removing = Some(lane);
        cx.notify();
        live::call(
            cx,
            "POST",
            "/cache/game-clear",
            Some(body),
            live::STEAM_LAUNCH_TIMEOUT,
            move |this, result, cx| {
                this.live.game_caches.removing = None;
                match result {
                    Some(result) if is_ok(&result) => {
                        let freed = crate::settings_preview::format_bytes(
                            result
                                .get("bytes_freed")
                                .and_then(Value::as_u64)
                                .unwrap_or(0),
                        );
                        toast::success(
                            cx,
                            t!(
                                "{0}: {1} shader cache removed, {2} freed",
                                title,
                                name,
                                freed
                            ),
                        );
                    }
                    Some(result) if result.get("in_use").and_then(Value::as_bool) == Some(true) => {
                        toast::error(
                            cx,
                            t!("{0} is using its shader cache. Quit it first.", title),
                        )
                    }
                    other => {
                        let detail = error_text(other.as_ref())
                            .unwrap_or_else(|| t!("the backend did not answer").to_owned());
                        toast::error(
                            cx,
                            t!("Could not remove {0}'s shader cache: {1}", title, detail),
                        );
                    }
                }
                this.load_game_caches(cx);
                cx.notify();
            },
        );
    }

    /// Saves what the DLL overrides field holds.
    pub(super) fn save_dll_overrides(&mut self, cx: &mut Context<Self>) {
        let Some([_, dlls, _]) = &self.tuning_inputs else {
            return;
        };
        let text = dlls.read(cx).content.trim().to_owned();
        self.save_game_tuning(
            json!({"dllOverrides": text}),
            Some(tn!("DLL overrides saved (they apply at its next start)")),
            cx,
        );
    }

    /// Game Settings > Advanced: saves the launch arguments of a store's game. (A Windows program's are its own,
    /// `save_sharp_launch_args`.)
    pub(super) fn save_launch_args(&mut self, cx: &mut Context<Self>) {
        let Some([_, _, args]) = &self.tuning_inputs else {
            return;
        };
        let text = args.read(cx).content.trim().to_owned();
        self.save_game_tuning(
            json!({"launchArgs": text}),
            Some(tn!("launch arguments saved (they apply at its next start)")),
            cx,
        );
    }

    /// Saves the game's environment variables. `field` is the one they were typed in: it is emptied (and an edited
    /// row closed) once they are saved, and kept as it is when the backend refuses them.
    fn save_env(
        &mut self,
        env: String,
        field: Option<gpui::Entity<crate::search_input::SearchInput>>,
        cx: &mut Context<Self>,
    ) {
        self.save_game_tuning_then(
            json!({"env": env}),
            Some(tn!(
                "environment variables saved (they apply at its next start)"
            )),
            move |this, cx| {
                let Some(field) = field else {
                    return;
                };
                if this
                    .env_edit
                    .as_ref()
                    .is_some_and(|(_, edit)| *edit == field)
                {
                    this.env_edit = None;
                }
                field.update(cx, |input, cx| input.clear(cx));
            },
            cx,
        );
    }

    /// Game Settings > Advanced: adds the variables in the field to the game's.
    pub(super) fn add_env(&mut self, cx: &mut Context<Self>) {
        let Some([add, _, _]) = self.tuning_inputs.clone() else {
            return;
        };
        let typed = add.read(cx).content.trim().to_owned();
        if !typed.is_empty() {
            let env = crate::env_text::added(&self.live.tuning.env, &typed);
            self.save_env(env, Some(add), cx);
        }
    }

    pub(super) fn remove_env(&mut self, name: &str, cx: &mut Context<Self>) {
        let env = crate::env_text::without(&self.live.tuning.env, name);
        self.save_env(env, None, cx);
    }

    /// Turns a variable's row into a field that holds it.
    pub(super) fn edit_env(
        &mut self,
        entry: &crate::env_text::Entry,
        window: &mut gpui::Window,
        cx: &mut Context<Self>,
    ) {
        let text = entry.text.clone();
        let input = cx.new(|cx| {
            let mut input = crate::search_input::SearchInput::new(cx);
            input.placeholder = "NAME=value".into();
            input.font_size = 12.0;
            input.content = text.into();
            input
        });
        window.focus(&input.read(cx).focus_handle(cx));
        self.env_edit = Some((entry.name.clone(), input));
        cx.notify();
    }

    /// Saves the edited variable; one left empty is not changed.
    pub(super) fn save_env_edit(&mut self, cx: &mut Context<Self>) {
        let Some((name, input)) = self.env_edit.clone() else {
            return;
        };
        let typed = input.read(cx).content.trim().to_owned();
        let env = crate::env_text::edited(&self.live.tuning.env, &name, &typed);
        if typed.is_empty() || env == self.live.tuning.env {
            self.env_edit = None;
            cx.notify();
            return;
        }
        self.save_env(env, Some(input), cx);
    }

    pub(super) fn set_metal_fx(&mut self, mode: &'static str, cx: &mut Context<Self>) {
        if !self.live.enabled {
            return;
        }
        if self.live.metal_fx_busy {
            return;
        }
        self.live.metal_fx_busy = true;
        let body = if mode == "off" {
            json!({"enabled": false})
        } else {
            let factor = match mode {
                "1.5" => 1.5,
                "1.75" => 1.75,
                _ => 2.0,
            };
            json!({"enabled": true, "factor": factor})
        };
        live::call(
            cx,
            "POST",
            "/metalfx/toggle",
            Some(body),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                if result.as_ref().is_some_and(is_ok) {
                    this.live.metal_fx_mode = mode;
                } else {
                    toast::error(cx, t!("Failed to update MetalFX"));
                }
                this.live.metal_fx_busy = false;
                cx.notify();
            },
        );
    }

    pub(super) fn set_controller(&mut self, mode: &'static str, cx: &mut Context<Self>) {
        if !self.live.enabled {
            return;
        }
        if self.live.controller_busy {
            return;
        }
        self.live.controller_busy = true;
        live::call(
            cx,
            "POST",
            "/config",
            Some(json!({"controllerInput": mode})),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                if result.as_ref().is_some_and(is_ok) {
                    this.live.controller_input = mode;
                } else {
                    toast::error(cx, t!("Failed to update controller input"));
                }
                this.live.controller_busy = false;
                cx.notify();
            },
        );
    }

    pub(super) fn set_msync(&mut self, enabled: bool, cx: &mut Context<Self>) {
        if !self.live.enabled {
            return;
        }
        if self.live.msync_busy {
            return;
        }
        self.live.msync_busy = true;
        live::call(
            cx,
            "POST",
            "/config",
            Some(json!({"msync": enabled})),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                if result.as_ref().is_some_and(is_ok) {
                    this.live.msync = enabled;
                    // Games share the Steam client's wineserver, which keeps the setting it
                    // started with.
                    if crate::variant::is_fex() && this.live.wine_steam_running {
                        toast::info(cx, t!("msync changes when Steam next starts"));
                    }
                } else {
                    toast::error(cx, t!("Failed to update msync"));
                }
                this.live.msync_busy = false;
                cx.notify();
            },
        );
    }

    /// The Metal performance HUD in games, from their next launch.
    fn apply_frame_rate_state(&mut self, state: &Value) {
        let limit = |key: &str| state.get(key).and_then(Value::as_u64).unwrap_or(0) as u32;
        self.live.frame_rate_dxmt = limit("dxmt");
        self.live.frame_rate_vkd3d = limit("vkd3d");
    }

    /// The frame rate lane of the selected game's pipeline: Mullion or VKD3D-Proton, which keep the
    /// limit in different places; other pipelines have none. Mullion's limit is in mullion.conf, which
    /// every Mullion launch reads, Sharp Library entries' (GOG, Windows programs, Game Jolt) too;
    /// VKD3D-Proton's is set only for the Steam launches' VKD3D_FRAME_RATE.
    pub(super) fn frame_rate_lane(&self) -> Option<&'static str> {
        let lane = if crate::variant::is_fex() {
            crate::variant::fex_pipeline(&self.live.selected_pipeline)
        } else {
            crate::variant::x86_64_pipeline(&self.live.selected_pipeline)
        };
        let sharp_entry = self
            .games
            .get(self.selected_game)
            .is_some_and(|game| game.external_id.is_some());
        match lane {
            "dxmt" => Some("dxmt"),
            "vkd3d" if !sharp_entry => Some("vkd3d"),
            _ => None,
        }
    }

    pub(super) fn frame_rate_limit(&self) -> Option<u32> {
        self.frame_rate_lane().map(|lane| {
            if lane == "dxmt" {
                self.live.frame_rate_dxmt
            } else {
                self.live.frame_rate_vkd3d
            }
        })
    }

    pub(super) fn set_frame_rate(&mut self, fps: u32, cx: &mut Context<Self>) {
        if !self.live.enabled || self.live.frame_rate_busy {
            return;
        }
        let Some(lane) = self.frame_rate_lane() else {
            return;
        };
        self.live.frame_rate_busy = true;
        live::call(
            cx,
            "POST",
            "/framerate",
            Some(json!({"pipeline": lane, "fps": fps})),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                match result {
                    Some(state) if is_ok(&state) => this.apply_frame_rate_state(&state),
                    _ => toast::error(cx, t!("Failed to update the frame rate limit")),
                }
                this.live.frame_rate_busy = false;
                cx.notify();
            },
        );
    }

    pub(super) fn set_metal_hud(&mut self, enabled: bool, cx: &mut Context<Self>) {
        if !self.live.enabled || self.live.metal_hud_busy {
            return;
        }
        self.live.metal_hud_busy = true;
        live::call(
            cx,
            "POST",
            "/config",
            Some(json!({"metalHud": enabled})),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                if result.as_ref().is_some_and(is_ok) {
                    this.live.metal_hud = enabled;
                } else {
                    toast::error(cx, t!("Failed to update the Metal HUD"));
                }
                this.live.metal_hud_busy = false;
                cx.notify();
            },
        );
    }

    /// Shows or hides one of the Metal HUD's metrics. None chosen leaves the HUD's own selection.
    pub(super) fn toggle_metal_hud_element(
        &mut self,
        element: &'static str,
        cx: &mut Context<Self>,
    ) {
        if !self.live.enabled || self.live.metal_hud_busy {
            return;
        }
        let mut elements = self.live.metal_hud_elements.clone();
        if let Some(index) = elements.iter().position(|name| name == element) {
            elements.remove(index);
        } else {
            elements.push(element.to_owned());
        }
        self.live.metal_hud_busy = true;
        live::call(
            cx,
            "POST",
            "/config",
            Some(json!({"metalHudElements": elements.join(",")})),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                match result.filter(is_ok) {
                    Some(config) => {
                        this.live.metal_hud_elements = config
                            .get("metalHudElements")
                            .and_then(Value::as_str)
                            .unwrap_or("")
                            .split(',')
                            .filter(|name| !name.is_empty())
                            .map(str::to_owned)
                            .collect();
                    }
                    None => toast::error(cx, t!("Failed to update the Metal HUD")),
                }
                this.live.metal_hud_busy = false;
                cx.notify();
            },
        );
    }

    /// The display mode ("windowMode") or resolution ("gameResolution") every game starts with, unless a Windows
    /// program has its own.
    pub(super) fn set_shared_display(
        &mut self,
        key: &'static str,
        value: impl Into<String>,
        cx: &mut Context<Self>,
    ) {
        if !self.live.enabled {
            return;
        }
        let value: String = value.into();
        live::call(
            cx,
            "POST",
            "/config",
            Some(json!({ key: value.as_str() })),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                if result.as_ref().is_some_and(is_ok) {
                    if key == "windowMode" {
                        this.live.window_mode = value;
                    } else {
                        this.live.game_resolution = value;
                        this.fill_resolution_input(cx);
                    }
                } else {
                    toast::error(cx, t!("Failed to update the display settings"));
                }
                cx.notify();
            },
        );
    }

    pub(super) fn set_ray_tracing(&mut self, enabled: bool, cx: &mut Context<Self>) {
        if !self.live.enabled || self.live.ray_tracing_busy {
            return;
        }
        self.live.ray_tracing_busy = true;
        live::call(
            cx,
            "POST",
            "/config",
            Some(json!({"rayTracing": enabled})),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                if result.as_ref().is_some_and(is_ok) {
                    this.live.ray_tracing = enabled;
                } else {
                    toast::error(cx, t!("Failed to update ray tracing"));
                }
                this.live.ray_tracing_busy = false;
                cx.notify();
            },
        );
    }

    pub(super) fn load_vr_headset(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "GET",
            "/metalvr/headset",
            None,
            live::DEFAULT_TIMEOUT,
            |this, result, cx| {
                if let Some(result) = result.filter(is_ok) {
                    this.live.vr_headset = VrHeadset::from_response(&result);
                    cx.notify();
                }
            },
        );
    }

    /// Saves the headset (and, for a streamed one, the ALVR client it trusts) for the VR server's next start.
    pub(super) fn save_vr_headset(
        &mut self,
        headset: String,
        trust: Option<String>,
        cx: &mut Context<Self>,
    ) {
        if !self.live.enabled || self.live.vr_headset.busy {
            return;
        }
        let mut body = json!({"headset": headset});
        let trusting = trust.is_some();
        if let Some(trust) = trust {
            body["trust"] = json!(trust);
        }
        self.live.vr_headset.busy = true;
        cx.notify();
        live::call(
            cx,
            "POST",
            "/metalvr/headset",
            Some(body),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                this.live.vr_headset.busy = false;
                match result {
                    Some(result) if is_ok(&result) => {
                        this.live.vr_headset = VrHeadset::from_response(&result);
                        if let Some(running) = result.get("running").and_then(Value::as_bool) {
                            this.live.vr_server_running = running;
                        }
                        if this.live.vr_server_running {
                            toast::success(
                                cx,
                                t!("Headset saved: restart the VR server to use it"),
                            );
                        } else if trusting {
                            let trust = this.live.vr_headset.trust.clone();
                            if trust.is_empty() {
                                toast::success(cx, t!("Saved: no headset is trusted"));
                            } else {
                                toast::success(cx, t!("Headset trusted: {0}", trust));
                            }
                        }
                    }
                    other => toast::error(
                        cx,
                        t!(
                            "Could not save the headset: {0}",
                            other
                                .as_ref()
                                .and_then(|value| value.get("error"))
                                .and_then(Value::as_str)
                                .unwrap_or(t!("the backend did not answer"))
                        ),
                    ),
                }
                cx.notify();
            },
        );
    }

    /// A step of the headset's setup: install, display and steamvr open in Terminal (they may ask for a password),
    /// bluetooth and displays open their System Settings panes.
    pub(super) fn run_vr_setup_step(&mut self, step: &'static str, cx: &mut Context<Self>) {
        if !self.live.enabled {
            return;
        }
        live::call(
            cx,
            "POST",
            "/metalvr/setup",
            Some(json!({"step": step})),
            Duration::from_secs(20),
            |this, result, cx| {
                match result {
                    Some(result) if is_ok(&result) => {
                        this.live.vr_headset = VrHeadset::from_response(&result);
                    }
                    other => toast::error(
                        cx,
                        other
                            .as_ref()
                            .and_then(|value| value.get("error"))
                            .and_then(Value::as_str)
                            .unwrap_or(t!("The setup step did not start"))
                            .to_owned(),
                    ),
                }
                cx.notify();
            },
        );
    }

    pub(super) fn set_x87(&mut self, enabled: bool, cx: &mut Context<Self>) {
        if !self.live.enabled || self.live.x87_busy {
            return;
        }
        self.live.x87_busy = true;
        live::call(
            cx,
            "POST",
            "/config",
            Some(json!({"x87Acceleration": enabled})),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                if result.as_ref().is_some_and(is_ok) {
                    this.live.x87 = enabled;
                } else {
                    toast::error(cx, t!("Failed to update x87 acceleration"));
                }
                this.live.x87_busy = false;
                cx.notify();
            },
        );
    }

    pub(super) fn set_steam_emu(&mut self, enabled: bool, cx: &mut Context<Self>) {
        if !self.live.enabled {
            return;
        }
        let Some(game) = self.games.get(self.selected_game).cloned() else {
            return;
        };
        if self.live.steam_emu_busy || !game.installed {
            return;
        }
        self.live.steam_emu_busy = true;
        cx.notify();
        live::call(
            cx,
            "POST",
            "/goldberg/toggle",
            Some(json!({"appid": game.appid, "enable": enabled})),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                if result.as_ref().is_some_and(is_ok) {
                    let result = result.unwrap();
                    this.live.steam_emu_active = result
                        .get("goldberg_active")
                        .and_then(Value::as_bool)
                        .unwrap_or(false);
                    toast::success(
                        cx,
                        if enabled {
                            if result.get("cache_files_ok").and_then(Value::as_bool) == Some(false)
                            {
                                t!(
                                    "Steam emulator is on, but there is no backup of the original files to restore from"
                                )
                            } else {
                                t!("Steam Emu enabled; original Steam DLLs cached for safe restore")
                            }
                        } else {
                            t!("Steam Emu disabled; original Steam DLLs restored")
                        },
                    );
                } else {
                    toast::error(
                        cx,
                        error_text(result.as_ref())
                            .unwrap_or_else(|| t!("Failed to toggle Steam Emu").into()),
                    );
                }
                this.live.steam_emu_busy = false;
                cx.notify();
            },
        );
    }

    /// Whether MetalVR's VR server is running, for the hero's VR Server button.
    pub(super) fn load_vr_server_status(&mut self, cx: &mut Context<Self>) {
        if !self.live.enabled {
            return;
        }
        live::call(
            cx,
            "GET",
            "/metalvr/status",
            None,
            live::DEFAULT_TIMEOUT,
            |this, result, cx| {
                if let Some(running) = result
                    .as_ref()
                    .and_then(|r| r.get("running"))
                    .and_then(Value::as_bool)
                {
                    this.live.vr_server_running = running;
                    cx.notify();
                }
            },
        );
    }

    /// The hero's VR Server button: starts MetalVR's server (the headset comes on, and SteamVR and OpenXR games find
    /// it), or stops it.
    pub(super) fn toggle_vr_server(&mut self, cx: &mut Context<Self>) {
        if !self.live.enabled || self.live.vr_server_busy {
            return;
        }
        let start = !self.live.vr_server_running;
        self.live.vr_server_busy = true;
        cx.notify();
        live::call(
            cx,
            "POST",
            if start {
                "/metalvr/start"
            } else {
                "/metalvr/stop"
            },
            Some(json!({})),
            std::time::Duration::from_secs(30),
            move |this, result, cx| {
                this.live.vr_server_busy = false;
                if let Some(running) = result
                    .as_ref()
                    .and_then(|r| r.get("running"))
                    .and_then(Value::as_bool)
                {
                    this.live.vr_server_running = running;
                }
                if result.as_ref().is_some_and(is_ok) {
                    toast::success(
                        cx,
                        if start {
                            t!("VR server started")
                        } else {
                            t!("VR server stopped")
                        },
                    );
                    // The VR setup changed what Steam reads only as it starts
                    if start
                        && result
                            .as_ref()
                            .and_then(|r| r.get("steamRestart"))
                            .and_then(Value::as_bool)
                            .unwrap_or(false)
                    {
                        toast::info(cx, t!("Quit Steam and start it again before using SteamVR"));
                    }
                } else {
                    toast::error(
                        cx,
                        error_text(result.as_ref()).unwrap_or_else(|| {
                            if start {
                                t!("The VR server could not be started").into()
                            } else {
                                t!("The VR server could not be stopped").into()
                            }
                        }),
                    );
                }
                cx.notify();
            },
        );
    }

    /// The featured game's standalone app, from `/pack-app/status`.
    fn load_packed_app_status(&mut self, cx: &mut Context<Self>) {
        let target = self
            .games
            .get(self.selected_game)
            .and_then(LibGame::packed_app_ref);
        self.live.packed_app = target.clone().map(|target| (target, None));
        let Some((kind, id)) = target else {
            return;
        };
        live::call(
            cx,
            "POST",
            "/pack-app/status",
            Some(json!({"kind": kind, "id": id})),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                let Some(result) = result.filter(is_ok) else {
                    return;
                };
                if let Some((current, path)) = this.live.packed_app.as_mut() {
                    if current.0 == kind && current.1 == id {
                        *path = result
                            .get("packed")
                            .and_then(Value::as_bool)
                            .filter(|packed| *packed)
                            .and_then(|_| result.get("path").and_then(Value::as_str))
                            .map(str::to_owned);
                        cx.notify();
                    }
                }
            },
        );
    }

    /// Packs the featured game as `/Applications/<Game>.app` (or makes its app again).
    pub(super) fn pack_featured_app(&mut self, cx: &mut Context<Self>) {
        let Some(game) = self.games.get(self.selected_game).cloned() else {
            return;
        };
        let Some((kind, id)) = game.packed_app_ref() else {
            return;
        };
        if self.live.pack_app_busy {
            return;
        }
        // The app's icon: the game executable's own, else its extracted icon or card art.
        let executable = game.executable_path.clone().filter(|path| {
            path.to_lowercase().ends_with(".exe") && std::path::Path::new(path).is_file()
        });
        let icon = game
            .embedded_icon_path
            .clone()
            .filter(|path| std::path::Path::new(path).is_file())
            .or_else(|| {
                game.card_art_path
                    .clone()
                    .filter(|path| std::path::Path::new(path).is_file())
            })
            .or_else(|| {
                self.art_path(&game, false, cx)
                    .filter(|path| path.is_file())
                    .map(|path| path.to_string_lossy().into_owned())
            });
        self.live.pack_app_busy = true;
        cx.notify();
        live::call(
            cx,
            "POST",
            "/pack-app/create",
            Some(json!({
                "kind": kind,
                "id": id,
                "name": game.name,
                "executablePath": executable,
                "iconPath": icon,
            })),
            MS(120_000),
            move |this, result, cx| {
                this.live.pack_app_busy = false;
                match result.as_ref().filter(|r| is_ok(r)) {
                    Some(result) => {
                        let path = result
                            .get("path")
                            .and_then(Value::as_str)
                            .map(str::to_owned);
                        if let Some((current, packed)) = this.live.packed_app.as_mut() {
                            if current.0 == kind && current.1 == id {
                                *packed = path.clone();
                            }
                        }
                        toast::success(cx, t!("{0} is in Applications as its own app", game.name));
                    }
                    None => toast::error(
                        cx,
                        error_text(result.as_ref())
                            .unwrap_or_else(|| t!("Could not pack {0} as an app", game.name)),
                    ),
                }
                cx.notify();
            },
        );
    }

    /// Removes the featured game's standalone app from Applications.
    pub(super) fn remove_featured_app(&mut self, cx: &mut Context<Self>) {
        let Some(game) = self.games.get(self.selected_game).cloned() else {
            return;
        };
        let Some((kind, id)) = game.packed_app_ref() else {
            return;
        };
        if self.live.pack_app_busy {
            return;
        }
        self.live.pack_app_busy = true;
        cx.notify();
        live::call(
            cx,
            "POST",
            "/pack-app/remove",
            Some(json!({"kind": kind, "id": id})),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                this.live.pack_app_busy = false;
                if result.as_ref().is_some_and(is_ok) {
                    if let Some((current, packed)) = this.live.packed_app.as_mut() {
                        if current.0 == kind && current.1 == id {
                            *packed = None;
                        }
                    }
                    toast::success(cx, t!("Removed {0}'s app", game.name));
                } else {
                    toast::error(
                        cx,
                        error_text(result.as_ref())
                            .unwrap_or_else(|| t!("Could not remove {0}'s app", game.name)),
                    );
                }
                cx.notify();
            },
        );
    }

    /// LibraryView `chooseFeaturedExecutable`.
    pub(super) fn choose_featured_executable(&mut self, cx: &mut Context<Self>) {
        let Some(game) = self.games.get(self.selected_game).cloned() else {
            return;
        };
        if game.has_native_build || !game.installed {
            return;
        }
        let default_dir = [
            &game.executable_path,
            &game.launched_executable,
            &game.game_dir,
            &game.wine_game_path,
        ]
        .into_iter()
        .flatten()
        .find(|p| !p.is_empty())
        .map(|p| {
            let path = std::path::PathBuf::from(p);
            if path.is_file() {
                path.parent().map(|p| p.to_path_buf()).unwrap_or(path)
            } else {
                path
            }
        });
        cx.spawn(async move |this, cx| {
            let Some(file) = crate::file_picker::Ask::new(
                crate::file_picker::What::File,
                t!("Choose game executable"),
            )
            .files(t!("Windows executable"), &["exe"])
            .from(default_dir)
            .one(cx)
            .await
            else {
                return;
            };
            let selected = file.to_string_lossy().into_owned();
            let _ = this.update(cx, move |_, cx| {
                let (endpoint, body) = game.save_executable_request(&selected);
                live::call(
                    cx,
                    "POST",
                    endpoint,
                    Some(body),
                    live::DEFAULT_TIMEOUT,
                    move |this, result, cx| {
                        if !result.as_ref().is_some_and(is_ok) {
                            toast::error(
                                cx,
                                error_text(result.as_ref()).unwrap_or_else(|| {
                                    t!("Could not save {0}'s executable", game.name)
                                }),
                            );
                            return;
                        }
                        let saved = result
                            .as_ref()
                            .and_then(|r| r.get("executablePath"))
                            .and_then(Value::as_str)
                            .map(str::to_owned)
                            .unwrap_or(selected);
                        for list in [&mut this.games, &mut this.live.library] {
                            if let Some(entry) = list.iter_mut().find(|g| g.key() == game.key()) {
                                // a Windows program's or Game Jolt game's is the one the Sharp Library launches
                                if entry.launched_executable.is_some() {
                                    entry.launched_executable = Some(saved.clone());
                                } else {
                                    entry.executable_path = Some(saved.clone());
                                }
                            }
                        }
                        toast::success(cx, t!("{0}: launch executable saved", game.name));
                        // GOG's, Windows programs' and Game Jolt's entries come from the Sharp Library's lists:
                        // reload them so the deck keeps the new executable.
                        if matches!(
                            game.page(),
                            LibraryPage::Gog | LibraryPage::WindowsPrograms | LibraryPage::GameJolt
                        ) {
                            if let Some(sharp) = this.sharp_preview.clone() {
                                sharp.update(cx, |sharp, cx| sharp.reload(cx));
                            }
                        }
                        cx.notify();
                    },
                );
            });
        })
        .detach();
    }

    /// LibraryView `savePipeline` (hero) and `saveCollectionPipeline`.
    pub(super) fn save_pipeline(
        &mut self,
        game: LibGame,
        pipeline: String,
        collection: bool,
        cx: &mut Context<Self>,
    ) {
        let previous_raw = if !game.preferred_pipeline().is_empty() {
            game.preferred_pipeline().to_owned()
        } else {
            game.launch_method().to_owned()
        };
        if !self.live.enabled {
            return;
        }
        // GOG and the Windows Programs keep each game's engine in the Sharp Library (GOG's
        // engines file, the app's or Game Jolt game's entry).
        if let Some(source) = match game.page() {
            LibraryPage::Gog => Some("gog"),
            LibraryPage::WindowsPrograms => Some("windows"),
            LibraryPage::GameJolt => Some("gamejolt"),
            _ => None,
        } {
            let (Some(id), Some(sharp)) = (game.external_id.clone(), self.sharp_preview.clone())
            else {
                return;
            };
            if pipeline.is_empty() || pipeline == self.live.selected_pipeline {
                return;
            }
            self.live.selected_pipeline = pipeline.clone();
            for list in [&mut self.games, &mut self.live.library] {
                if let Some(entry) = list.iter_mut().find(|g| g.key() == game.key()) {
                    entry.preferred_pipeline = Some(pipeline.clone());
                }
            }
            sharp.update(cx, |sharp, cx| {
                sharp.deck_set_engine(source, &id, pipeline.clone(), cx)
            });
            toast::success(
                cx,
                t!(
                    "{0}: {1} selected",
                    game.name,
                    library_model::pipeline_label(&pipeline)
                ),
            );
            cx.notify();
            return;
        }
        if collection {
            if game.has_native_build || pipeline.is_empty() || pipeline == previous_raw {
                return;
            }
            self.live.collection_saving.insert(game.appid);
        } else {
            // A <select> change never fires for the current value.
            if self.live.pipeline_saving || pipeline == self.live.selected_pipeline {
                return;
            }
            self.live.pipeline_saving = true;
            self.live.selected_pipeline = pipeline.clone();
            if pipeline == "metalvr" {
                self.load_vr_server_status(cx);
            }
        }
        // Optimistic update, as the renderer mutates the game object.
        for list in [&mut self.games, &mut self.live.library] {
            if let Some(entry) = list.iter_mut().find(|g| g.key() == game.key()) {
                entry.preferred_pipeline = Some(pipeline.clone());
                entry.launch_method = Some(pipeline.clone());
                entry.launch_method_name = Some(library_model::pipeline_label(&pipeline));
            }
        }
        cx.notify();
        let (path, body, timeout) = library_model::pipeline_save_request(&game, &pipeline);
        live::call(
            cx,
            "POST",
            path,
            Some(body),
            MS(timeout),
            move |this, result, cx| {
                let ok = result.as_ref().is_some_and(is_ok);
                if collection {
                    this.live.collection_saving.remove(&game.appid);
                } else {
                    this.live.pipeline_saving = false;
                }
                if ok {
                    toast::success(
                        cx,
                        t!(
                            "{0}: {1} selected",
                            game.name,
                            library_model::pipeline_label(&pipeline)
                        ),
                    );
                    this.load_library(false, cx);
                } else {
                    let previous = if collection {
                        previous_raw.clone()
                    } else {
                        library_model::normalize_pipeline(&previous_raw)
                    };
                    for list in [&mut this.games, &mut this.live.library] {
                        if let Some(entry) = list.iter_mut().find(|g| g.key() == game.key()) {
                            entry.preferred_pipeline = if previous.is_empty() || previous == "auto"
                            {
                                None
                            } else {
                                Some(previous.clone())
                            };
                            entry.launch_method = Some(previous.clone())
                                .filter(|p| !p.is_empty())
                                .or(entry.launch_method.clone());
                        }
                    }
                    if !collection {
                        this.live.selected_pipeline = previous;
                    }
                    let fallback = if collection {
                        t!("Failed to update {0}", game.name)
                    } else {
                        t!("Could not save bottle route").into()
                    };
                    toast::error(cx, error_text(result.as_ref()).unwrap_or(fallback));
                    if collection {
                        this.load_library(false, cx);
                    }
                }
                cx.notify();
            },
        );
    }

    // ───────────────────────── Steam / Ubisoft ─────────────────────────

    /// LibraryTopbar / empty-hero `toggleSteam`.
    /// LibraryTopbar `toggleSteam`: stop when running, otherwise start.
    pub(super) fn toggle_steam(&mut self, reload: bool, cx: &mut Context<Self>) {
        if !self.live.enabled {
            self.steam_running = !self.steam_running;
            cx.notify();
            return;
        }
        if self.live.wine_steam_running {
            self.stop_steam(reload, cx);
        } else {
            self.start_steam(reload, cx);
        }
    }

    /// Start (or bring forward) Wine Steam. The library's empty-state button
    /// is labelled "Start Steam", so it always starts; toggling there stopped
    /// an already-running Steam behind a success toast.
    pub(super) fn start_steam(&mut self, reload: bool, cx: &mut Context<Self>) {
        if !self.live.enabled {
            self.steam_running = true;
            cx.notify();
            return;
        }
        if self.live.steam_pending.is_some() {
            return;
        }
        self.live.steam_pending = Some(SteamPending::Starting);
        cx.notify();
        live::call(
            cx,
            "POST",
            "/steam/launch",
            None,
            live::STEAM_LAUNCH_TIMEOUT,
            move |this, result, cx| {
                this.live.steam_pending = None;
                let ok = result.as_ref().is_some_and(is_ok);
                if ok {
                    this.live.wine_steam_running = true;
                }
                if ok {
                    toast::success(cx, t!("Wine Steam started"));
                } else {
                    toast::error(
                        cx,
                        error_text(result.as_ref())
                            .unwrap_or_else(|| t!("Failed to start Wine Steam").into()),
                    );
                }
                if reload {
                    this.load_library(false, cx);
                }
                cx.notify();
            },
        );
    }

    fn stop_steam(&mut self, reload: bool, cx: &mut Context<Self>) {
        if self.live.steam_pending.is_some() {
            return;
        }
        self.live.steam_pending = Some(SteamPending::Stopping);
        cx.notify();
        live::call(
            cx,
            "POST",
            "/steam/stop",
            None,
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                this.live.steam_pending = None;
                let ok = result.as_ref().is_some_and(is_ok);
                if ok {
                    this.live.wine_steam_running = false;
                }
                toast::show(
                    cx,
                    error_text(result.as_ref()).unwrap_or_else(|| t!("Wine Steam stopped").into()),
                    if ok {
                        toast::ToastKind::Success
                    } else {
                        toast::ToastKind::Error
                    },
                );
                if reload {
                    this.load_library(false, cx);
                }
                cx.notify();
            },
        );
    }

    /// LibraryTopbar `toggleUbisoft`.
    pub(super) fn toggle_ubisoft(&mut self, cx: &mut Context<Self>) {
        if self.live.ubisoft_installing {
            return;
        }
        if self.live.ubisoft_running {
            live::call(
                cx,
                "POST",
                "/ubisoft/stop",
                None,
                live::DEFAULT_TIMEOUT,
                |this, result, cx| {
                    let ok = result.as_ref().is_some_and(is_ok);
                    if ok {
                        this.live.ubisoft_running = false;
                    }
                    toast::show(
                        cx,
                        error_text(result.as_ref())
                            .unwrap_or_else(|| t!("Ubisoft Connect stopped").into()),
                        if ok {
                            toast::ToastKind::Success
                        } else {
                            toast::ToastKind::Error
                        },
                    );
                    cx.notify();
                },
            );
            return;
        }
        live::call(
            cx,
            "POST",
            "/ubisoft/launch",
            None,
            live::DEFAULT_TIMEOUT,
            |this, result, cx| {
                let ok = result.as_ref().is_some_and(is_ok);
                let installing = result
                    .as_ref()
                    .and_then(|r| r.get("installing"))
                    .and_then(Value::as_bool)
                    == Some(true);
                if ok && installing {
                    this.live.ubisoft_installing = true;
                    toast::info(cx, t!("Downloading and installing Ubisoft Connect…"));
                } else if ok {
                    this.live.ubisoft_running = true;
                    toast::success(
                        cx,
                        if crate::variant::is_fex() {
                            t!("Starting Ubisoft Connect with Mullion…")
                        } else {
                            t!("Starting Ubisoft Connect with D3DMetal…")
                        },
                    );
                } else {
                    toast::error(
                        cx,
                        error_text(result.as_ref())
                            .unwrap_or_else(|| t!("Could not start Ubisoft Connect").into()),
                    );
                }
                cx.notify();
            },
        );
    }

    /// LibraryTopbar `runSteamFix` → main-process `app:run-steam-fix`.
    pub(super) fn run_steam_fix(&mut self, cx: &mut Context<Self>) {
        if self.live.steam_fix_busy || !self.live.enabled {
            return;
        }
        self.steam_options_open = false;
        self.live.steam_fix_busy = true;
        toast::info(cx, t!("Fixing Steam…"));
        let Some(live) = Live::get(cx) else { return };
        cx.notify();
        cx.spawn(async move |this, cx| {
            let result = cx
                .background_executor()
                .spawn(
                    async move { run_bash_script(include_str!("../assets/steam-fix.sh"), &live) },
                )
                .await;
            let _ = this.update(cx, |this, cx| {
                this.live.steam_fix_busy = false;
                match result {
                    // The script reports what it repaired, e.g. a restored
                    // webhelper after a Steam client update.
                    Ok(output) => toast::success(
                        cx,
                        if output.is_empty() {
                            t!("Steam fixed").into()
                        } else {
                            output
                        },
                    ),
                    Err(error) => toast::error(
                        cx,
                        if error.is_empty() {
                            t!("Could not fix Steam").into()
                        } else {
                            error
                        },
                    ),
                }
                cx.notify();
            });
        })
        .detach();
    }

    /// LibraryView `openArtManager` → main `app:open-steam-art-manager`.
    pub(super) fn open_steam_art_manager(&mut self, cx: &mut Context<Self>) {
        let Some(live) = Live::get(cx) else { return };
        match crate::host_actions::open_steam_art_manager(&live.resources(), &live.home()) {
            Ok(Some(path)) => {
                cx.write_to_clipboard(gpui::ClipboardItem::new_string(path.clone()));
                let detail = path;
                cx.background_executor()
                    .spawn(async move {
                        rfd::MessageDialog::new()
                            .set_title("Steam Art Manager")
                            .set_description(t!(
                                "If Steam Art Manager asks for your Steam install path, paste (⌘V) the path below — it has been copied to your clipboard:\n\n{0}",
                                detail
                            ))
                            .set_level(rfd::MessageLevel::Info)
                            .show();
                    })
                    .detach();
            }
            Ok(None) => {}
            Err(error) => eprintln!("Steam Art Manager could not be launched: {error}"),
        }
    }

    fn apply_grid_art_signature(
        &mut self,
        signature: Vec<(std::path::PathBuf, u128)>,
        cx: &mut Context<Self>,
    ) {
        let Some(cache) = crate::artwork::cache(cx) else {
            return;
        };
        // First poll of a session compares against the signature saved with
        // the artwork cache, so art changed while MetalSharp was closed counts.
        let previous = match self.live.grid_art_signature.take() {
            Some(previous) => Some(previous),
            None => cache.update(cx, |cache, cx| cache.saved_grid_signature(cx)),
        };
        if let Some(previous) = previous.filter(|previous| *previous != signature) {
            let appids = crate::host_actions::grid_art_changed_appids(&previous, &signature);
            cache.update(cx, |cache, cx| {
                for appid in appids {
                    for kind in ["card", "hero"] {
                        cache.revalidate(&format!("steam-{appid}-{kind}"), cx);
                    }
                }
            });
        }
        cache.update(cx, |cache, cx| {
            cache.save_grid_signature(signature.clone(), cx)
        });
        self.live.grid_art_signature = Some(signature);
    }

    // ─────────────────────────── setup wizard ───────────────────────────

    /// SetupWizard `startInstall`.
    pub(super) fn setup_start_install(&mut self, cx: &mut Context<Self>) {
        let flow = &mut self.live.setup;
        if flow.installing || flow.runtime_ready() {
            return;
        }
        flow.installing = true;
        flow.install_logs.clear();
        flow.install_progress = 0;
        flow.install_failed = false;
        flow.install_current.clear();
        let generation = flow.generation;
        cx.notify();
        live::call(
            cx,
            "POST",
            "/setup/install-all",
            None,
            live::DEFAULT_TIMEOUT,
            move |this, started, cx| {
                if this.live.setup.generation != generation {
                    return;
                }
                if !started.as_ref().is_some_and(is_ok) {
                    toast::error(
                        cx,
                        error_text(started.as_ref())
                            .unwrap_or_else(|| this.copy.install_failed.clone()),
                    );
                    this.live.setup.installing = false;
                    cx.notify();
                    return;
                }
                let text = this.copy.starting_installation.clone();
                this.live.setup.install_logs.push((text, LogClass::Info));
                cx.notify();
                this.poll_install_progress(generation, -1, String::new(), cx);
            },
        );
    }

    fn poll_install_progress(
        &mut self,
        generation: u64,
        last_step: i64,
        last_status: String,
        cx: &mut Context<Self>,
    ) {
        cx.spawn(async move |this, cx| {
            cx.background_executor().timer(MS(500)).await;
            let _ = this.update(cx, move |this, cx| {
                if this.live.setup.generation != generation {
                    return;
                }
                live::call(
                    cx,
                    "GET",
                    "/setup/install-progress",
                    None,
                    live::DEFAULT_TIMEOUT,
                    move |this, progress, cx| {
                        if this.live.setup.generation != generation {
                            return;
                        }
                        let Some(progress) = progress else {
                            this.poll_install_progress(generation, last_step, last_status, cx);
                            return;
                        };
                        let step = progress.get("step").and_then(Value::as_i64).unwrap_or(0);
                        let total = progress.get("total").and_then(Value::as_i64).unwrap_or(0);
                        let status = progress
                            .get("status")
                            .and_then(Value::as_str)
                            .unwrap_or("")
                            .to_owned();
                        let log = progress
                            .get("log")
                            .and_then(Value::as_str)
                            .unwrap_or("")
                            .to_owned();
                        let current = progress
                            .get("current")
                            .and_then(Value::as_str)
                            .unwrap_or("");
                        let flow = &mut this.live.setup;
                        flow.install_progress = if total > 0 {
                            ((step as f64 / total as f64) * 100.0)
                                .round()
                                .clamp(0.0, 100.0) as usize
                        } else {
                            0
                        };
                        if !current.is_empty() {
                            flow.install_current = current.to_owned();
                        }
                        let mut finished = false;
                        // One step can report several parts (the Steam prefix: Windows, VC++,
                        // fonts); each new one is logged.
                        if crate::variant::is_fex()
                            && status == "installing"
                            && step == last_step
                            && !log.is_empty()
                            && flow.install_logs.last().map(|(text, _)| text) != Some(&log)
                        {
                            flow.install_logs.push((log.clone(), LogClass::Active));
                        }
                        if step != last_step || status != last_status {
                            match status.as_str() {
                                "done" => flow.install_logs.push((log, LogClass::Success)),
                                "skipped" => flow.install_logs.push((log, LogClass::Warn)),
                                "error" => {
                                    flow.install_logs.push((log, LogClass::Error));
                                    if let Some(error) =
                                        progress.get("error").and_then(Value::as_str)
                                    {
                                        flow.install_logs
                                            .push((t!("Error: {0}", error), LogClass::Error));
                                    }
                                    flow.installing = false;
                                    flow.install_failed = true;
                                    flow.log_open = true;
                                    finished = true;
                                }
                                "installing" if step != last_step => {
                                    flow.install_logs.push((log, LogClass::Active))
                                }
                                "complete" => {
                                    let text = this.copy.install_complete.clone();
                                    let flow = &mut this.live.setup;
                                    flow.install_logs.push((text.clone(), LogClass::Success));
                                    flow.install_progress = 100;
                                    flow.installing = false;
                                    flow.install_status = "complete".into();
                                    finished = true;
                                    toast::success(cx, text);
                                    this.setup_check_steam(cx, |_, _, _| {});
                                }
                                _ => {}
                            }
                        }
                        cx.notify();
                        if !finished {
                            this.poll_install_progress(generation, step, status, cx);
                        }
                    },
                );
            });
        })
        .detach();
    }

    fn setup_check_steam(
        &mut self,
        cx: &mut Context<Self>,
        then: impl FnOnce(&mut Self, Option<Value>, &mut Context<Self>) + 'static,
    ) {
        live::call(
            cx,
            "GET",
            "/steam/status",
            None,
            live::DEFAULT_TIMEOUT,
            move |this, status, cx| {
                if let Some(s) = status.as_ref() {
                    let installed = s.get("installed").and_then(Value::as_bool) == Some(true);
                    let installing = s.get("installing").and_then(Value::as_bool) == Some(true);
                    let flow = &mut this.live.setup;
                    flow.steam_installed = installed && !installing;
                    flow.steam_installing = installing;
                    if let Some(stage) = s.get("install_stage").and_then(Value::as_str) {
                        flow.steam_install_stage = stage.to_owned();
                    }
                } else {
                    this.live.setup.steam_installed = false;
                    this.live.setup.steam_installing = false;
                }
                cx.notify();
                then(this, status, cx);
            },
        );
    }

    /// SetupWizard `installSteam`.
    pub(super) fn setup_install_steam(&mut self, cx: &mut Context<Self>) {
        let flow = &mut self.live.setup;
        if !flow.runtime_ready() || flow.steam_installing || flow.steam_installed {
            return;
        }
        flow.steam_failed = false;
        flow.steam_installing = true;
        flow.steam_install_stage = "downloading".into();
        let generation = flow.generation;
        cx.notify();
        live::call(
            cx,
            "POST",
            "/steam/install",
            None,
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                if this.live.setup.generation != generation {
                    return;
                }
                if !result.as_ref().is_some_and(is_ok) {
                    let flow = &mut this.live.setup;
                    flow.steam_installing = false;
                    flow.steam_failed = true;
                    flow.steam_install_stage = "failed".into();
                    toast::error(
                        cx,
                        error_text(result.as_ref())
                            .unwrap_or_else(|| this.copy.steam_install_failed.clone()),
                    );
                    cx.notify();
                    return;
                }
                this.poll_steam_install(generation, Instant::now(), cx);
            },
        );
    }

    fn poll_steam_install(&mut self, generation: u64, started: Instant, cx: &mut Context<Self>) {
        cx.spawn(async move |this, cx| {
            cx.background_executor().timer(MS(1000)).await;
            let _ = this.update(cx, move |this, cx| {
                if this.live.setup.generation != generation {
                    return;
                }
                this.setup_check_steam(cx, move |this, status, cx| {
                    if this.live.setup.generation != generation {
                        return;
                    }
                    let installed = status.as_ref().is_some_and(|s| {
                        s.get("installed").and_then(Value::as_bool) == Some(true)
                            && s.get("installing").and_then(Value::as_bool) != Some(true)
                    });
                    if installed {
                        let flow = &mut this.live.setup;
                        flow.steam_installed = true;
                        flow.steam_installing = false;
                        flow.steam_install_stage = "complete".into();
                        toast::success(cx, this.copy.steam_installed.clone());
                        // Steam is marked installed: end the Wine Steam session
                        // (the backend's pkill-equivalent) instead of leaving
                        // the freshly installed client running.
                        this.stop_installed_steam_session(0, cx);
                        cx.notify();
                    } else if started.elapsed() > MS(300_000) {
                        let flow = &mut this.live.setup;
                        flow.steam_installing = false;
                        flow.steam_failed = true;
                        flow.steam_install_stage = "failed".into();
                        toast::error(cx, this.copy.steam_install_timed_out.clone());
                        cx.notify();
                    } else {
                        this.bring_steam_installer_forward(cx);
                        this.poll_steam_install(generation, started, cx);
                    }
                });
            });
        })
        .detach();
    }

    /// Wine windows open behind MetalSharp (macOS will not let a background
    /// process take focus), so hand activation to each Steam installer GUI
    /// process until it has been frontmost once; after that the user decides.
    fn bring_steam_installer_forward(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "GET",
            "/steam/stop-targets",
            None,
            MS(5000),
            |this, targets, _| {
                let flow = &mut this.live.setup;
                if !flow.steam_installing {
                    return;
                }
                let pids = targets
                    .as_ref()
                    .and_then(|t| t.get("targeted"))
                    .and_then(Value::as_array)
                    .into_iter()
                    .flatten()
                    .filter_map(|t| t.get("pid").and_then(Value::as_i64));
                for pid in pids {
                    if !flow.installer_fronted.contains(&pid) && activate_wine_app(pid) {
                        flow.installer_fronted.insert(pid);
                    }
                }
            },
        );
    }

    /// End the Wine session SteamSetup left behind and confirm it is gone
    /// (`running: false`), retrying so a stray wineserver cannot block the
    /// first Start Steam.
    fn stop_installed_steam_session(&mut self, attempt: u32, cx: &mut Context<Self>) {
        live::call(
            cx,
            "POST",
            "/steam/stop",
            None,
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                let stopped = result.as_ref().is_some_and(|r| {
                    is_ok(r) && r.get("running").and_then(Value::as_bool) == Some(false)
                });
                if stopped {
                    this.live.wine_steam_running = false;
                } else if attempt < 3 {
                    cx.spawn(async move |this, cx| {
                        cx.background_executor().timer(MS(1000)).await;
                        let _ = this.update(cx, |this, cx| {
                            this.stop_installed_steam_session(attempt + 1, cx)
                        });
                    })
                    .detach();
                } else {
                    toast::error(
                        cx,
                        error_text(result.as_ref()).unwrap_or_else(|| {
                            t!("Wine processes from the Steam install are still running").into()
                        }),
                    );
                }
                cx.notify();
            },
        );
    }

    /// SetupWizard `goToDoneStep`.
    pub(super) fn setup_go_to_done(&mut self, cx: &mut Context<Self>) {
        self.step = 2;
        cx.notify();
        live::call(
            cx,
            "GET",
            "/setup/device-name",
            None,
            live::DEFAULT_TIMEOUT,
            |this, result, cx| {
                if let Some(name) = result
                    .as_ref()
                    .and_then(|r| r.get("name"))
                    .and_then(Value::as_str)
                    .filter(|n| !n.is_empty())
                {
                    let name = name.to_owned();
                    if let Some(input) = this.setup_inputs.as_ref().map(|i| i[0].clone()) {
                        input.update(cx, |input, cx| {
                            input.content = name.clone().into();
                            cx.notify();
                        });
                    }
                    this.live.device_name = name;
                }
                cx.notify();
            },
        );
    }

    /// SetupWizard `finish`.
    pub(super) fn setup_finish(&mut self, cx: &mut Context<Self>) {
        if self.live.setup.finishing {
            return;
        }
        self.live.setup.finishing = true;
        cx.notify();
        let (name, key) = match self.setup_inputs.as_ref() {
            Some(inputs) => (
                inputs[0].read(cx).content.trim().to_owned(),
                inputs[1].read(cx).content.trim().to_owned(),
            ),
            None => Default::default(),
        };
        let name = if name.is_empty() {
            self.live.device_name.clone()
        } else {
            name
        };
        live::call(
            cx,
            "POST",
            "/steam/ensure-launch-ready",
            None,
            live::DEFAULT_TIMEOUT,
            move |this, wrappers, cx| {
                if !wrappers.as_ref().is_some_and(is_ok) {
                    toast::error(
                        cx,
                        error_text(wrappers.as_ref())
                            .unwrap_or_else(|| this.copy.wrapper_warning.clone()),
                    );
                }
                let body = json!({"step": 2, "deviceName": name, "completed": true});
                live::call(
                    cx,
                    "POST",
                    "/setup/save",
                    Some(body),
                    live::DEFAULT_TIMEOUT,
                    move |this, _, cx| {
                        this.live.device_name = name;
                        this.setup_save_keys(key, cx);
                    },
                );
            },
        );
    }

    fn setup_save_keys(&mut self, key: String, cx: &mut Context<Self>) {
        if !key.is_empty() {
            let body = json!({"key": key});
            live::call(
                cx,
                "POST",
                "/steam/save-api-key",
                Some(body),
                live::DEFAULT_TIMEOUT,
                move |this, result, cx| {
                    if !result.as_ref().is_some_and(is_ok) {
                        toast::error(
                            cx,
                            error_text(result.as_ref())
                                .unwrap_or_else(|| this.copy.api_key_save_failed.clone()),
                        );
                        this.live.setup.finishing = false;
                        cx.notify();
                        return;
                    }
                    this.live.steam_api_key = Some(key.clone());
                    if let Some(input) = this.setup_inputs.as_ref().map(|i| i[1].clone()) {
                        input.update(cx, |input, cx| input.clear(cx));
                    }
                    let result = result.unwrap();
                    if let Some(games) = library_model::parse_library(result.get("library")) {
                        this.live.library = games;
                        this.rebuild_display_games(cx);
                    }
                    let missing_id = result
                        .get("sync")
                        .and_then(|s| s.get("steam_id_detected"))
                        .and_then(Value::as_bool)
                        == Some(false);
                    if missing_id {
                        toast::error(cx, this.copy.api_key_steam_id_missing.clone());
                    } else {
                        toast::success(cx, t!("Steam API key saved"));
                    }
                    this.setup_save_keys(String::new(), cx);
                },
            );
            return;
        }
        // emit("done") → App.onSetupDone → initApp().
        self.live.setup.finishing = false;
        self.live.setup.generation += 1;
        self.show_setup = false;
        self.step = 0;
        self.init_app(cx);
        cx.notify();
    }

    /// Dismissible wizard close (App.onSetupClosed).
    pub(super) fn setup_close(&mut self, cx: &mut Context<Self>) {
        self.live.setup.generation += 1;
        self.show_setup = false;
        self.step = 0;
        if !self.live.health_started {
            self.start_health_polling();
        }
        cx.notify();
    }

    // ───────────────────────────── updates ─────────────────────────────

    pub(super) fn check_for_updates(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "GET",
            "/update/check",
            None,
            live::DEFAULT_TIMEOUT,
            |this, result, cx| {
                if let Some(result) = result {
                    // its `variant` is the app's build (what updates download), not the active runtime
                    if is_ok(&result)
                        && result.get("available").and_then(Value::as_bool) == Some(true)
                    {
                        let version = result
                            .get("latest_version")
                            .and_then(Value::as_str)
                            .unwrap_or("")
                            .to_owned();
                        toast::success(cx, t!("Update available: v{0}", version));
                    }
                    this.live.update_status = Some(result);
                    cx.notify();
                }
            },
        );
    }

    pub(super) fn update_available(&self) -> bool {
        self.live
            .update_status
            .as_ref()
            .is_some_and(|s| is_ok(s) && s.get("available").and_then(Value::as_bool) == Some(true))
    }

    pub(super) fn update_field(&self, key: &str) -> Option<String> {
        self.live
            .update_status
            .as_ref()
            .and_then(|s| s.get(key))
            .and_then(Value::as_str)
            .map(str::to_owned)
    }

    /// The release's notes, before anything is downloaded.
    pub(super) fn open_whats_new(&mut self, cx: &mut Context<Self>) {
        self.live.update_dialog = Some(UpdateDialog::WhatsNew);
        cx.notify();
    }

    /// The update, from wherever it is started: the choice between the release's builds when it has the
    /// Arm64 one with FEX, else straight to the confirmation.
    pub(super) fn open_update(&mut self, cx: &mut Context<Self>) {
        if self.live.update_downloading {
            return;
        }
        let arm = self.update_flag("fex_available");
        self.live.update_dialog = Some(if arm {
            UpdateDialog::Choose
        } else {
            UpdateDialog::Confirm("regular")
        });
        cx.notify();
    }

    /// The choice between the builds when the other build (`switch_variant`) is offered at this
    /// version (`switch_available`) and there is no update.
    pub(super) fn open_switch(&mut self, cx: &mut Context<Self>) {
        if self.live.update_downloading || !self.update_switch_offered() {
            return;
        }
        self.live.update_dialog = Some(UpdateDialog::Choose);
        cx.notify();
    }

    /// The other build is on offer at the version already installed. False whenever the backend
    /// reports no `switch_available`, which leaves the update UI as it was.
    pub(super) fn update_switch_offered(&self) -> bool {
        !self.update_available()
            && self.update_flag("switch_available")
            && self.update_same_version()
    }

    /// The build that is running: `variant` from `/update/check`, else from `/status`.
    pub(super) fn update_current_build(&self) -> &'static str {
        match self.update_field("variant").as_deref() {
            Some("fex") => "fex",
            Some(_) => "regular",
            None => crate::variant::app_name(),
        }
    }

    fn update_same_version(&self) -> bool {
        let latest = self.update_field("latest_version").unwrap_or_default();
        let current = self
            .update_field("current_version")
            .or_else(|| self.live.backend_version.clone())
            .unwrap_or_default();
        !latest.is_empty() && latest.trim_start_matches('v') == current.trim_start_matches('v')
    }

    /// Installing `variant` replaces this build with the other one at the same version.
    pub(super) fn update_is_switch(&self, variant: &str) -> bool {
        variant != self.update_current_build() && self.update_same_version()
    }

    /// `variant` is this build at the version already installed, so nothing to install.
    pub(super) fn update_is_installed(&self, variant: &str) -> bool {
        variant == self.update_current_build() && self.update_same_version()
    }

    /// One of the builds chosen: the Arm64 one first asks for macOS 15 or newer, unless this
    /// Mac already runs it.
    pub(super) fn start_update_download(&mut self, variant: &'static str, cx: &mut Context<Self>) {
        if self.live.update_downloading || self.update_is_installed(variant) {
            return;
        }
        self.live.update_dialog = Some(
            if variant == "fex" && self.update_current_build() == "fex" {
                UpdateDialog::Confirm("fex")
            } else if variant == "fex" {
                UpdateDialog::ArmNotice
            } else {
                UpdateDialog::Confirm("regular")
            },
        );
        cx.notify();
    }

    pub(super) fn update_flag(&self, key: &str) -> bool {
        self.live
            .update_status
            .as_ref()
            .and_then(|s| s.get(key))
            .and_then(Value::as_bool)
            == Some(true)
    }

    /// The release's build by name: `fex` is the Arm64 one with FEX, `regular` the x86_64 one.
    pub(super) fn update_build_name(&self, variant: &str) -> String {
        let version = self.update_field("latest_version").unwrap_or_default();
        if variant == "fex" {
            t!("MetalSharp {0} Arm64 with FEX", version)
        } else {
            format!("MetalSharp {version} x86_64")
        }
    }

    /// Starts an update's download. A newer version of the build that is running comes through Sparkle when this
    /// MetalSharp has it (a `.delta` when the release carries one for this version); switching to the other build,
    /// and a release whose feed has nothing newer, take the release's DMG as before.
    pub(super) fn begin_update_download(&mut self, variant: &'static str, cx: &mut Context<Self>) {
        self.live.update_dialog = None;
        if self.live.update_downloading {
            return;
        }
        if variant == self.update_current_build()
            && !self.update_is_switch(variant)
            && crate::sparkle::available()
            && crate::sparkle::update()
        {
            self.live.update_downloading = true;
            self.live.update_progress = 0.0;
            self.live.update_message = t!("Checking for the update...").into();
            cx.notify();
            self.poll_sparkle_update(variant, 0, false, cx);
            return;
        }
        self.begin_dmg_update(variant, cx);
    }

    /// Follows Sparkle's check, download and extraction in the update sheet. When the update is ready, MetalSharp
    /// stops Steam, Wine and its backend and writes its post-update migration marker before Sparkle installs; Sparkle
    /// then reports "installing", MetalSharp quits, and Sparkle's installer replaces the app and relaunches it.
    fn poll_sparkle_update(
        &mut self,
        variant: &'static str,
        polls: u32,
        preparing: bool,
        cx: &mut Context<Self>,
    ) {
        cx.spawn(async move |this, cx| {
            cx.background_executor().timer(MS(500)).await;
            let _ = this.update(cx, move |this, cx| {
                let polls = polls + 1;
                let state = crate::sparkle::state();
                match state.phase.as_str() {
                    // The feed has nothing newer: a release published before its appcast, or one without it.
                    "none" => {
                        this.live.update_downloading = false;
                        this.begin_dmg_update(variant, cx);
                        return;
                    }
                    "error" => {
                        if preparing {
                            this.undo_sparkle_preparation(cx);
                        }
                        this.live.update_downloading = false;
                        this.live.update_message.clear();
                        toast::error(
                            cx,
                            if state.error.is_empty() {
                                t!("The update failed").to_owned()
                            } else {
                                state.error.clone()
                            },
                        );
                        cx.notify();
                        return;
                    }
                    // Cancelled or set aside.
                    "idle" if polls > 4 => {
                        if preparing {
                            this.undo_sparkle_preparation(cx);
                        }
                        this.live.update_downloading = false;
                        this.live.update_message.clear();
                        cx.notify();
                        return;
                    }
                    "ready" if !preparing => {
                        this.live.update_progress = state.percent();
                        this.live.update_message = state.message();
                        cx.notify();
                        this.prepare_sparkle_install(state.version.clone(), variant, cx);
                        this.poll_sparkle_update(variant, polls, true, cx);
                        return;
                    }
                    "installing" => {
                        this.live.update_progress = state.percent();
                        this.live.update_message = state.message();
                        cx.notify();
                        cx.quit();
                        return;
                    }
                    _ => {}
                }
                this.live.update_progress = state.percent();
                this.live.update_message = state.message();
                cx.notify();
                this.poll_sparkle_update(variant, polls, preparing, cx);
            });
        })
        .detach();
    }

    /// Sparkle gave the update up after MetalSharp had prepared for it: the marker of a version that was not installed
    /// goes, and the backend starts again.
    fn undo_sparkle_preparation(&mut self, cx: &mut Context<Self>) {
        let Some(live) = Live::get(cx) else { return };
        cx.spawn(async move |_, cx| {
            let result = cx
                .background_executor()
                .spawn(async move {
                    let _ = std::fs::remove_file(live.home().join(".post-update-migration"));
                    if live.backend_alive() {
                        return Ok(());
                    }
                    live.start_backend()
                })
                .await;
            if let Err(error) = result {
                let _ = cx.update(|cx| toast::error(cx, error));
            }
        })
        .detach();
    }

    /// What update.sh did before replacing the app: Steam and Wine stopped, the migration marker written for the new
    /// version's first launch, and the backend stopped (it runs from inside the app). Then Sparkle may install.
    fn prepare_sparkle_install(
        &mut self,
        version: String,
        variant: &'static str,
        cx: &mut Context<Self>,
    ) {
        let Some(live) = Live::get(cx) else { return };
        cx.spawn(async move |this, cx| {
            let result = cx
                .background_executor()
                .spawn(async move {
                    let stop = live
                        .request("POST", "/steam/stop", None, MS(15_000))
                        .map(live::unwrap_data)
                        .map_err(|error| {
                            t!("Could not stop Steam and Wine for the update: {0}", error)
                        })?;
                    if !is_ok(&stop) || stop.get("running").and_then(Value::as_bool) != Some(false)
                    {
                        return Err(error_text(Some(&stop)).unwrap_or_else(|| {
                            t!("Steam and Wine did not stop; the update was not installed.").into()
                        }));
                    }
                    let now = std::time::SystemTime::now()
                        .duration_since(std::time::UNIX_EPOCH)
                        .map(|d| d.as_secs())
                        .unwrap_or(0);
                    let home = live.home();
                    std::fs::write(
                        home.join(".post-update-migration"),
                        format!(
                            "{}\n",
                            crate::sparkle::migration_marker(&version, variant, now)
                        ),
                    )
                    .map_err(|error| t!("Could not prepare the update: {0}", error))?;
                    live.stop_backend();
                    Ok(())
                })
                .await;
            let _ = this.update(cx, |this, cx| match result {
                Ok(()) => {
                    if !crate::sparkle::install() {
                        if let Some(live) = Live::get(cx) {
                            let _ =
                                std::fs::remove_file(live.home().join(".post-update-migration"));
                        }
                        this.live.update_downloading = false;
                        toast::error(
                            cx,
                            t!("The update is no longer ready; restart MetalSharp and try again."),
                        );
                        cx.notify();
                    }
                }
                Err(error) => {
                    crate::sparkle::cancel();
                    this.live.update_downloading = false;
                    toast::error(cx, error);
                    cx.notify();
                }
            });
        })
        .detach();
    }

    /// The release's DMG, installed by update.sh.
    fn begin_dmg_update(&mut self, variant: &'static str, cx: &mut Context<Self>) {
        let Some(live) = Live::get(cx) else { return };
        let script = match crate::updater_bridge::ensure_ready(&live) {
            Ok(script) => script,
            Err(error) => {
                toast::error(cx, error);
                return;
            }
        };
        let Some(pid) = live.backend_pid() else {
            toast::error(cx, t!("Could not find game services' process"));
            return;
        };
        let Some(target) = self
            .update_field("latest_version")
            .filter(|v| !v.is_empty())
        else {
            toast::error(cx, t!("Update version is unavailable"));
            return;
        };
        let url_key = if variant == "fex" {
            "fex_download_url"
        } else {
            "download_url"
        };
        // `download_url` is the running build's: on FEX that is the FEX DMG, so the regular one is
        // `regular_download_url` (absent from an older backend, where `download_url` is regular).
        let regular_url = (variant != "fex")
            .then(|| self.update_field("regular_download_url"))
            .flatten()
            .filter(|u| !u.is_empty());
        if regular_url.is_none()
            && self
                .update_field(url_key)
                .filter(|u| !u.is_empty())
                .is_none()
        {
            toast::error(
                cx,
                if variant == "fex" {
                    t!("FEX update DMG is unavailable")
                } else {
                    t!("This update's download is not available")
                },
            );
            return;
        }
        self.live.update_downloading = true;
        self.live.update_progress = 0.0;
        self.live.update_message = t!("Starting download...").into();
        crate::updater_bridge::clear_install_status(&live.home());
        cx.notify();
        live::call(
            cx,
            "POST",
            "/update/start",
            Some(json!({"variant": variant})),
            live::DEFAULT_TIMEOUT,
            move |this, result, cx| {
                if !result.as_ref().is_some_and(is_ok) {
                    toast::error(
                        cx,
                        error_text(result.as_ref())
                            .unwrap_or_else(|| t!("Failed to start download").into()),
                    );
                    this.live.update_downloading = false;
                    cx.notify();
                    return;
                }
                this.poll_update_download(variant, script, pid, target, 0, cx);
            },
        );
    }

    fn poll_update_download(
        &mut self,
        variant: &'static str,
        script: std::path::PathBuf,
        pid: u32,
        target: String,
        polls: u32,
        cx: &mut Context<Self>,
    ) {
        cx.spawn(async move |this, cx| {
            cx.background_executor().timer(MS(500)).await;
            let _ = this.update(cx, move |_, cx| {
                live::call(
                    cx,
                    "GET",
                    "/update/progress",
                    None,
                    live::DEFAULT_TIMEOUT,
                    move |this, progress, cx| {
                        let polls = polls + 1;
                        let Some(progress) = progress else {
                            this.poll_update_download(variant, script, pid, target, polls, cx);
                            return;
                        };
                        this.live.update_progress = progress
                            .get("percent")
                            .and_then(Value::as_f64)
                            .unwrap_or(0.0)
                            as f32;
                        this.live.update_message = progress
                            .get("message")
                            .and_then(Value::as_str)
                            .unwrap_or("")
                            .to_owned();
                        let status = progress.get("status").and_then(Value::as_str).unwrap_or("");
                        cx.notify();
                        if status == "downloaded" || status == "complete" {
                            live::call(
                                cx,
                                "GET",
                                format!("/update/dmg-path?variant={variant}"),
                                None,
                                live::DEFAULT_TIMEOUT,
                                move |this, dmg, cx| {
                                    let Some(path) = dmg
                                        .as_ref()
                                        .and_then(|d| d.get("path"))
                                        .and_then(Value::as_str)
                                        .map(str::to_owned)
                                    else {
                                        toast::error(cx, t!("Download complete but DMG not found"));
                                        this.live.update_downloading = false;
                                        cx.notify();
                                        return;
                                    };
                                    let Some(live) = Live::get(cx) else { return };
                                    if let Err(error) = crate::updater_bridge::spawn_install(
                                        &live, &script, &path, pid, &target, variant,
                                    ) {
                                        toast::error(cx, error);
                                        this.live.update_downloading = false;
                                        cx.notify();
                                        return;
                                    }
                                    this.live.update_message = t!("Installing update...").into();
                                    this.live.update_progress = 90.0;
                                    cx.notify();
                                    this.poll_update_install(0, cx);
                                },
                            );
                        } else if status == "error" {
                            this.live.update_downloading = false;
                            toast::error(
                                cx,
                                progress
                                    .get("error")
                                    .and_then(Value::as_str)
                                    .unwrap_or(t!("Download failed"))
                                    .to_owned(),
                            );
                            cx.notify();
                        } else if polls > 3600 {
                            this.live.update_downloading = false;
                            toast::error(cx, t!("Update download timed out"));
                            cx.notify();
                        } else {
                            this.poll_update_download(variant, script, pid, target, polls, cx);
                        }
                    },
                );
            });
        })
        .detach();
    }

    fn poll_update_install(&mut self, polls: u32, cx: &mut Context<Self>) {
        cx.spawn(async move |this, cx| {
            cx.background_executor().timer(MS(1000)).await;
            let _ = this.update(cx, move |this, cx| {
                let polls = polls + 1;
                let Some(live) = Live::get(cx) else { return };
                let Some(status) = crate::updater_bridge::read_install_status(&live.home()) else {
                    if polls > 180 {
                        this.live.update_downloading = false;
                        toast::error(cx, t!("Installer did not report status"));
                        cx.notify();
                    } else {
                        this.poll_update_install(polls, cx);
                    }
                    return;
                };
                this.live.update_progress = status
                    .get("percent")
                    .and_then(Value::as_f64)
                    .unwrap_or(90.0) as f32;
                this.live.update_message = status
                    .get("message")
                    .and_then(Value::as_str)
                    .unwrap_or(t!("Installing..."))
                    .to_owned();
                match status.get("phase").and_then(Value::as_str) {
                    Some("complete") => {
                        this.live.update_downloading = false;
                        this.live.update_progress = 100.0;
                        this.live.update_message.clear();
                        toast::success(cx, t!("Update installed — restarting..."));
                        cx.notify();
                        cx.spawn(async move |_, cx| {
                            cx.background_executor().timer(MS(2000)).await;
                            let _ = cx.update(|cx| cx.quit());
                        })
                        .detach();
                    }
                    Some("error") => {
                        this.live.update_downloading = false;
                        let message = status
                            .get("error")
                            .and_then(Value::as_str)
                            .or_else(|| status.get("message").and_then(Value::as_str))
                            .unwrap_or(t!("Install failed"))
                            .to_owned();
                        toast::error(cx, message);
                        cx.notify();
                    }
                    _ => {
                        cx.notify();
                        this.poll_update_install(polls, cx);
                    }
                }
            });
        })
        .detach();
    }

    // ───────────────────────────── migration ─────────────────────────────

    fn start_migration(&mut self, cx: &mut Context<Self>) {
        self.migration_view.status = "running".into();
        self.migration_attempt(0, cx);
    }

    fn migration_attempt(&mut self, attempt: u32, cx: &mut Context<Self>) {
        live::call(
            cx,
            "POST",
            "/update/migrate/start",
            None,
            MS(10_000),
            move |this, result, cx| {
                let ok = result.as_ref().is_some_and(is_ok);
                let error = error_text(result.as_ref()).unwrap_or_default();
                if ok || error.contains("migration already in progress") {
                    this.poll_migration(cx);
                    return;
                }
                let transient = result.is_none()
                    || [
                        "ECONNREFUSED",
                        "timeout",
                        "did not start in time",
                        "Migration backend unavailable",
                    ]
                    .iter()
                    .any(|needle| error.contains(needle));
                if transient && attempt < 20 {
                    cx.spawn(async move |this, cx| {
                        cx.background_executor().timer(MS(500)).await;
                        let _ = this.update(cx, |this, cx| this.migration_attempt(attempt + 1, cx));
                    })
                    .detach();
                    return;
                }
                this.migration_view.status = "error".into();
                this.migration_view.error = if error.is_empty() {
                    t!("Migration could not start").into()
                } else {
                    error
                };
                cx.notify();
            },
        );
    }

    fn poll_migration(&mut self, cx: &mut Context<Self>) {
        cx.spawn(async move |this, cx| {
            cx.background_executor().timer(MS(500)).await;
            let _ = this.update(cx, |_, cx| {
                live::call(
                    cx,
                    "GET",
                    "/update/migrate/progress",
                    None,
                    live::DEFAULT_TIMEOUT,
                    |this, progress, cx| {
                        if let Some(progress) = progress {
                            let view = &mut this.migration_view;
                            view.status = progress
                                .get("status")
                                .and_then(Value::as_str)
                                .unwrap_or("running")
                                .to_owned();
                            view.step = progress.get("step").and_then(Value::as_u64).unwrap_or(0);
                            view.total = progress.get("total").and_then(Value::as_u64).unwrap_or(0);
                            view.message = progress
                                .get("message")
                                .and_then(Value::as_str)
                                .unwrap_or("")
                                .to_owned();
                            view.error = progress
                                .get("error")
                                .and_then(Value::as_str)
                                .unwrap_or("")
                                .to_owned();
                            cx.notify();
                            if view.status == "complete" || view.status == "error" {
                                return;
                            }
                        }
                        this.poll_migration(cx);
                    },
                );
            });
        })
        .detach();
    }

    /// main `app:restart-after-migration`.
    /// main `app:restart-after-migration`: stop managed Wine (fail closed),
    /// clean updater leftovers, clear the marker, then relaunch the installed app.
    pub(super) fn restart_after_migration(&mut self, cx: &mut Context<Self>) {
        let Some(live) = Live::get(cx) else { return };
        cx.spawn(async move |_, cx| {
            let result = cx
                .background_executor()
                .spawn(async move {
                    let stop = live
                        .request("POST", "/steam/stop", None, MS(15_000))
                        .map(live::unwrap_data)
                        .map_err(|error| t!("Could not stop managed Wine processes: {0}", error))?;
                    if !is_ok(&stop) || stop.get("running").and_then(Value::as_bool) != Some(false) {
                        return Err(error_text(Some(&stop)).unwrap_or_else(|| {
                            t!("Managed Wine processes did not stop; MetalSharp was not relaunched.").into()
                        }));
                    }
                    let _ = live.request("POST", "/update/cleanup", None, MS(10_000));
                    let home = live.home();
                    if let Some(dmg) = crate::updater_bridge::read_install_status(&home)
                        .and_then(|s| s.get("dmg_path").and_then(Value::as_str).map(std::path::PathBuf::from))
                        .filter(|p| p.extension().is_some_and(|e| e.eq_ignore_ascii_case("dmg")))
                    {
                        let inside_updates = dmg.starts_with(home.join("cache/updates"));
                        let ours = dmg
                            .file_name()
                            .is_some_and(|n| n.to_string_lossy().to_lowercase().starts_with("metalsharp-"));
                        if inside_updates || ours {
                            let _ = std::fs::remove_file(&dmg);
                        }
                    }
                    crate::updater_bridge::clear_install_status(&home);
                    if let Ok(entries) = std::fs::read_dir("/Applications") {
                        for entry in entries.flatten() {
                            let name = entry.file_name().to_string_lossy().into_owned();
                            let stale = [".MetalSharp.app.previous.", ".MetalSharp.app.update."]
                                .iter()
                                .any(|prefix| {
                                    name.strip_prefix(prefix)
                                        .is_some_and(|n| !n.is_empty() && n.bytes().all(|b| b.is_ascii_digit()))
                                });
                            if stale {
                                crate::host_actions::remove_path(&entry.path());
                            }
                        }
                    }
                    let _ = std::fs::remove_file(home.join(".post-update-migration"));
                    live.stop_backend();
                    Ok(())
                })
                .await;
            let _ = cx.update(|cx| match result {
                Ok(()) => {
                    relaunch_after_exit();
                    cx.quit();
                }
                Err(error) => toast::error(cx, error),
            });
        })
        .detach();
    }

    // ───────────────────────────── streaming ─────────────────────────────

    pub(super) fn open_streaming_panel(&mut self, cx: &mut Context<Self>) {
        self.close_library_menus();
        self.streaming_open = true;
        self.streaming_unpair_confirm = false;
        if self.live.enabled {
            // StreamingOverlay remounts with fresh local state.
            self.live.streaming.session += 1;
            self.live.streaming.polling = false;
            self.live.streaming.installing = false;
            self.live.streaming.launching = false;
            self.live.streaming.stopping = false;
            self.live.streaming.pairing = false;
            self.streaming_refresh(cx, |_, _, _| {});
        }
        cx.notify();
    }

    pub(super) fn streaming_refresh(
        &mut self,
        cx: &mut Context<Self>,
        then: impl FnOnce(&mut Self, Option<crate::streaming::StreamingStatus>, &mut Context<Self>)
        + 'static,
    ) {
        live::call(
            cx,
            "GET",
            "/streaming/status",
            None,
            live::DEFAULT_TIMEOUT,
            move |this, status, cx| {
                let parsed = status
                    .filter(is_ok)
                    .and_then(|s| {
                        serde_json::from_value::<crate::streaming::StreamingStatus>(s).ok()
                    })
                    .map(crate::streaming::StreamingStatus::sanitize);
                if let Some(status) = &parsed {
                    this.live.streaming.status = Some(status.clone());
                }
                cx.notify();
                then(this, parsed, cx);
            },
        );
    }

    fn streaming_begin_polling(&mut self, cx: &mut Context<Self>) {
        let session = self.live.streaming.session;
        if self.live.streaming.polling {
            return;
        }
        self.live.streaming.polling = true;
        self.streaming_poll(session, cx);
    }

    fn streaming_poll(&mut self, session: u64, cx: &mut Context<Self>) {
        cx.spawn(async move |this, cx| {
            cx.background_executor().timer(MS(1500)).await;
            let _ = this.update(cx, move |this, cx| {
                if session != this.live.streaming.session || !this.streaming_open {
                    this.live.streaming.polling = false;
                    return;
                }
                this.streaming_refresh(cx, move |this, status, cx| {
                    let Some(status) = status else {
                        this.streaming_poll(session, cx);
                        return;
                    };
                    if status.installing {
                        this.streaming_poll(session, cx);
                        return;
                    }
                    this.live.streaming.polling = false;
                    this.live.streaming.installing = false;
                    match status.progress_status.as_deref() {
                        Some("complete") => {
                            toast::success(cx, t!("Sunshine installed — launching it now"));
                            this.streaming_launch(cx);
                        }
                        Some("error") => toast::error(
                            cx,
                            status
                                .progress_detail
                                .clone()
                                .unwrap_or_else(|| t!("Sunshine installation failed").into()),
                        ),
                        _ => {}
                    }
                });
            });
        })
        .detach();
    }

    pub(super) fn streaming_install(&mut self, cx: &mut Context<Self>) {
        if self.live.streaming.installing {
            return;
        }
        self.live.streaming.installing = true;
        live::call(
            cx,
            "POST",
            "/streaming/install",
            None,
            MS(30_000),
            |this, result, cx| {
                if !result.as_ref().is_some_and(is_ok) {
                    this.live.streaming.installing = false;
                    toast::error(
                        cx,
                        error_text(result.as_ref())
                            .unwrap_or_else(|| t!("Failed to start the Sunshine download").into()),
                    );
                    cx.notify();
                    return;
                }
                this.streaming_refresh(cx, |this, _, cx| this.streaming_begin_polling(cx));
            },
        );
    }

    pub(super) fn streaming_launch(&mut self, cx: &mut Context<Self>) {
        if self.live.streaming.launching {
            return;
        }
        self.live.streaming.launching = true;
        cx.notify();
        live::call(
            cx,
            "POST",
            "/streaming/launch",
            None,
            MS(75_000),
            |this, result, cx| {
                this.live.streaming.launching = false;
                if !result.as_ref().is_some_and(is_ok) {
                    toast::error(
                        cx,
                        error_text(result.as_ref())
                            .unwrap_or_else(|| t!("Could not launch Sunshine").into()),
                    );
                    cx.notify();
                    return;
                }
                if result
                    .as_ref()
                    .and_then(|r| r.get("creds_recognized"))
                    .and_then(Value::as_bool)
                    == Some(false)
                {
                    toast::error(
                        cx,
                        t!(
                            "Sunshine is running, but it uses different web credentials — manage them in the Sunshine web UI"
                        ),
                    );
                } else {
                    toast::success(cx, t!("Sunshine is running — pair your device below"));
                }
                this.streaming_refresh(cx, |_, _, _| {});
            },
        );
    }

    pub(super) fn streaming_stop(&mut self, cx: &mut Context<Self>) {
        if self.live.streaming.stopping {
            return;
        }
        self.live.streaming.stopping = true;
        live::call(
            cx,
            "POST",
            "/streaming/stop",
            None,
            live::DEFAULT_TIMEOUT,
            |this, _, cx| {
                this.live.streaming.stopping = false;
                this.streaming_refresh(cx, |_, _, _| {});
            },
        );
    }

    pub(super) fn streaming_pair(&mut self, cx: &mut Context<Self>) {
        if self.live.streaming.pairing {
            return;
        }
        let Some(pin_input) = self.streaming_pin.clone() else {
            return;
        };
        let pin = pin_input.read(cx).content.trim().to_owned();
        if pin.len() != 4 || !pin.bytes().all(|b| b.is_ascii_digit()) {
            toast::error(cx, t!("Enter the 4-digit PIN shown in Moonlight"));
            return;
        }
        self.live.streaming.pairing = true;
        cx.notify();
        live::call(
            cx,
            "POST",
            "/streaming/pin",
            Some(json!({"pin": pin})),
            MS(95_000),
            move |this, result, cx| {
                this.live.streaming.pairing = false;
                if result.as_ref().is_some_and(is_ok) {
                    pin_input.update(cx, |input, cx| input.clear(cx));
                    toast::success(
                        cx,
                        t!(
                            "Paired! Open Moonlight on your device and tap your Mac to start streaming"
                        ),
                    );
                } else {
                    toast::error(
                        cx,
                        error_text(result.as_ref()).unwrap_or_else(|| t!("Pairing failed").into()),
                    );
                }
                this.streaming_refresh(cx, |_, _, _| {});
            },
        );
    }

    pub(super) fn streaming_unpair_all(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "POST",
            "/streaming/unpair-all",
            None,
            MS(30_000),
            |this, result, cx| {
                if result.as_ref().is_some_and(is_ok) {
                    toast::success(cx, t!("All paired devices removed"));
                } else {
                    toast::error(
                        cx,
                        error_text(result.as_ref())
                            .unwrap_or_else(|| t!("Could not unpair devices").into()),
                    );
                }
                this.streaming_refresh(cx, |_, _, _| {});
            },
        );
    }
}

// ───────────────────────────── host helpers ─────────────────────────────

/// main `isFirstLaunch`: `setup.json` missing, unparsable or not completed.
/// `metalsharp-activate-pid` in-process: bring a regular GUI app's windows to
/// the front. Returns true once that process is the active application.
/// Non-GUI Wine processes (wineserver, services) have no running application.
#[cfg(target_os = "macos")]
fn activate_wine_app(pid: i64) -> bool {
    use objc2::msg_send;
    use objc2::runtime::{AnyClass, AnyObject, Bool, Sel};
    let Ok(pid) = i32::try_from(pid) else {
        return false;
    };
    let Some(class) = AnyClass::get(c"NSRunningApplication") else {
        return false;
    };
    unsafe {
        let app: *mut AnyObject = msg_send![class, runningApplicationWithProcessIdentifier: pid];
        let Some(app) = app.as_ref() else {
            return false;
        };
        // NSApplicationActivationPolicyRegular only: skip Wine's background agents.
        let policy: isize = msg_send![app, activationPolicy];
        if policy != 0 {
            return false;
        }
        let active: Bool = msg_send![app, isActive];
        if active.as_bool() {
            return true;
        }
        // macOS 14 cooperative activation: the active app yields first.
        if let Some(ns_app_class) = AnyClass::get(c"NSApplication") {
            let ns_app: *mut AnyObject = msg_send![ns_app_class, sharedApplication];
            if let Some(ns_app) = ns_app.as_ref() {
                let yield_sel = Sel::register(c"yieldActivationToApplication:");
                let responds: Bool = msg_send![ns_app, respondsToSelector: yield_sel];
                if responds.as_bool() {
                    let _: () = msg_send![ns_app, yieldActivationToApplication: app];
                }
            }
        }
        // NSApplicationActivateAllWindows
        let _: Bool = msg_send![app, activateWithOptions: 1usize << 0];
    }
    false
}

#[cfg(not(target_os = "macos"))]
fn activate_wine_app(_pid: i64) -> bool {
    true
}

fn is_first_launch(home: &std::path::Path) -> bool {
    std::fs::read_to_string(home.join("setup.json"))
        .ok()
        .and_then(|text| serde_json::from_str::<Value>(&text).ok())
        .map(|setup| setup.get("completed").and_then(Value::as_bool) != Some(true))
        .unwrap_or(true)
}

/// main `ensureMetalsharpDirs`.
fn ensure_metalsharp_dirs(home: &std::path::Path) {
    for dir in [
        "games",
        "cache",
        "logs",
        "sharp-library",
        "shader-cache",
        "pipeline-cache",
        "runtime/shims",
        "runtime/dxvk-1.10.3",
    ] {
        let _ = std::fs::create_dir_all(home.join(dir));
    }
}

/// The build that set this home up (setup.json `runtime_variant`; without one, the FEX build when
/// the Steam prefix is MetalSharp Wine's, else the regular build, 0.80.x and earlier) is not the build
/// running: its prefixes must move to this build's Wine.
/// Whether lists built for the runtime in `built_for` (None: none built yet) are stale now the backend runs `now`; it
/// then records `now`. The first reply only records it: the lists load after it.
fn runtime_lists_stale<T: Copy + PartialEq>(built_for: &mut Option<T>, now: T) -> bool {
    built_for.replace(now).is_some_and(|was| was != now)
}

fn variant_switch_pending(setup: &Value, steam_prefix_arm64: bool, running_variant: &str) -> bool {
    let recorded = setup
        .get("runtime_variant")
        .and_then(Value::as_str)
        .unwrap_or(if steam_prefix_arm64 { "fex" } else { "regular" });
    !recorded.eq_ignore_ascii_case(running_variant)
}

/// The Steam prefix carries MetalSharp Wine's arch marker (`.metalsharp-wine-arch` = arm64).
fn steam_prefix_arm64(home: &std::path::Path) -> bool {
    std::fs::read_to_string(home.join("prefix-steam/.metalsharp-wine-arch"))
        .is_ok_and(|text| text.starts_with("arm64"))
}

/// Whether version `a` is newer than `b` ("1.13.0" and "1.9.2"; what follows a `-` or `+` is ignored).
fn version_newer(a: &str, b: &str) -> bool {
    let parts = |version: &str| {
        let mut parts: Vec<u64> = version
            .trim_start_matches('v')
            .split(['-', '+'])
            .next()
            .unwrap_or("")
            .split('.')
            .map(|part| part.parse().unwrap_or(0))
            .collect();
        while parts.last() == Some(&0) {
            parts.pop();
        }
        parts
    };
    parts(a) > parts(b)
}

/// What to tell the user when the post-update marker is for a newer MetalSharp than this one. Either the update was not
/// installed (the marker is written before Sparkle's installer runs) and the marker goes, or it was, and this is an
/// older copy of the app somewhere else; then the marker stays for the installed one, which has yet to migrate.
/// `running` is this app bundle's version, empty outside one (a development build, which leaves the marker alone), and
/// `installed` the one in /Applications.
fn missed_update(home: &std::path::Path, running: &str, installed: &str) -> Option<String> {
    let marker_path = home.join(".post-update-migration");
    let marker: Value = serde_json::from_str(&std::fs::read_to_string(&marker_path).ok()?).ok()?;
    let target = marker.get("target_version").and_then(Value::as_str)?;
    if running.is_empty() || !version_newer(target, running) {
        return None;
    }
    if version_newer(installed, running) {
        return Some(t!(
            "MetalSharp {0} is in your Applications folder, but this is another copy, MetalSharp {1}. Quit it and open the one in Applications.",
            installed,
            running
        ));
    }
    let _ = std::fs::remove_file(&marker_path);
    Some(t!(
        "The update to MetalSharp {0} was not installed. This is still MetalSharp {1}; check for updates to try again.",
        target,
        running
    ))
}

/// main `checkNeedsMigration` (post-update marker + backend check), and a move between the builds.
fn check_needs_migration(live: &Live) -> bool {
    let home = live.home();
    let marker_path = home.join(".post-update-migration");
    let clear = || {
        let _ = std::fs::remove_file(&marker_path);
    };
    let Ok(text) = std::fs::read_to_string(home.join("setup.json")) else {
        clear();
        return false;
    };
    let Ok(setup) = serde_json::from_str::<Value>(&text) else {
        clear();
        return false;
    };
    if setup.get("completed").and_then(Value::as_bool) != Some(true)
        && !home.join("prefix-steam").exists()
    {
        clear();
        return false;
    }
    let marker = std::fs::read_to_string(&marker_path)
        .ok()
        .and_then(|t| serde_json::from_str::<Value>(&t).ok());
    let needed = marker
        .as_ref()
        .and_then(|m| m.get("needed"))
        .and_then(Value::as_bool)
        == Some(true);
    if !needed {
        // A build installed by hand over the other one (the FEX DMG dragged over 0.80.x or any
        // regular install) leaves no updater marker; setup.json still names the build that set it up.
        let running = live
            .request("GET", "/status", None, MS(3000))
            .ok()
            .map(live::unwrap_data)
            .and_then(|status| {
                status
                    .get("variant")
                    .and_then(Value::as_str)
                    .map(str::to_owned)
            })
            .unwrap_or_else(|| "regular".into());
        if !variant_switch_pending(&setup, steam_prefix_arm64(&home), &running) {
            return false;
        }
        return match live.request("GET", "/update/migrate/check", None, MS(3000)) {
            Ok(result) => {
                let result = live::unwrap_data(result);
                is_ok(&result) && result.get("needed").and_then(Value::as_bool) == Some(true)
            }
            Err(_) => false,
        };
    }
    match live.request("GET", "/update/migrate/check", None, MS(3000)) {
        Ok(result) => {
            let result = live::unwrap_data(result);
            let needs =
                is_ok(&result) && result.get("needed").and_then(Value::as_bool) == Some(true);
            // The installed copy of a newer version still needs its marker (missed_update).
            let for_newer = result.get("reason").and_then(Value::as_str)
                == Some("post_update_target_version_mismatch");
            if !needs && !for_newer {
                clear();
            }
            needs
        }
        Err(_) => needed,
    }
}

/// PATH for bundled scripts: the app's tools, the usual tool directories, then
/// every entry of the inherited PATH. The inherited value is itself a
/// `:`-separated list, so it is split rather than joined as one entry, which
/// `join_paths` rejects ("path segment contains separator `:`").
fn script_path(
    tools: std::path::PathBuf,
    inherited: Option<std::ffi::OsString>,
) -> Result<std::ffi::OsString, String> {
    std::env::join_paths(
        std::iter::once(tools)
            .chain(
                [
                    "/opt/homebrew/bin",
                    "/usr/local/bin",
                    "/usr/local/sbin",
                    "/usr/bin",
                    "/bin",
                    "/usr/sbin",
                    "/sbin",
                ]
                .map(std::path::PathBuf::from),
            )
            .chain(inherited.iter().flat_map(std::env::split_paths)),
    )
    .map_err(|e| e.to_string())
}

pub(super) fn run_bash_script(script: &str, live: &Live) -> Result<String, String> {
    use std::io::Write;
    let path = script_path(live.resources().join("tools"), std::env::var_os("PATH"))?;
    let mut command = std::process::Command::new("/bin/bash");
    crate::lifecycle::unmask_child_signals(&mut command);
    let mut child = command
        .env("PATH", path)
        .env("METALSHARP_HOME", live.home())
        .stdin(std::process::Stdio::piped())
        .stdout(std::process::Stdio::piped())
        .stderr(std::process::Stdio::piped())
        .spawn()
        .map_err(|e| e.to_string())?;
    if let Some(mut stdin) = child.stdin.take() {
        let _ = stdin.write_all(script.as_bytes());
    }
    let output = child.wait_with_output().map_err(|e| e.to_string())?;
    let text = format!(
        "{}{}",
        String::from_utf8_lossy(&output.stdout),
        String::from_utf8_lossy(&output.stderr)
    )
    .trim()
    .to_owned();
    if output.status.success() {
        Ok(text)
    } else if text.is_empty() {
        Err(t!(
            "Steam fix exited with code {0}",
            output.status.code().unwrap_or(-1)
        ))
    } else {
        Err(text)
    }
}

/// `showLaunchQuitHint`: 5 s after launch, a native notice that ⌘Q in the game
/// returns to MetalSharp (main `app:show-launch-overlay`).
fn show_launch_quit_hint(game: String, cx: &mut Context<MetalSharpApp>) {
    cx.spawn(async move |_, cx| {
        cx.background_executor().timer(MS(5000)).await;
        let _ = cx.update(|cx| crate::launch_overlay::show(cx, &game));
    })
    .detach();
}

/// main `spawnFreshInstalledAppAfterExit`: open the installed bundle once we exit.
fn relaunch_after_exit() {
    let installed = std::path::Path::new("/Applications/MetalSharp.app");
    let bundle = std::env::current_exe().ok().and_then(|exe| {
        exe.ancestors()
            .find(|p| p.extension().is_some_and(|e| e == "app"))
            .map(|p| p.to_path_buf())
    });
    let target = if installed.exists() {
        installed.to_path_buf()
    } else if let Some(bundle) = bundle.filter(|b| !b.starts_with("/Volumes/")) {
        bundle
    } else {
        relaunch_self();
        return;
    };
    let pid = std::process::id();
    let script = format!(
        "while kill -0 {pid} 2>/dev/null; do sleep 0.2; done; /usr/bin/open -n \"{}\"",
        target.to_string_lossy().replace('"', "\\\"")
    );
    let mut command = std::process::Command::new("/bin/sh");
    command.arg("-c").arg(script);
    crate::lifecycle::unmask_child_signals(&mut command);
    unsafe {
        use std::os::unix::process::CommandExt;
        command.pre_exec(|| {
            libc::setsid();
            Ok(())
        });
    }
    let _ = command
        .stdin(std::process::Stdio::null())
        .stdout(std::process::Stdio::null())
        .stderr(std::process::Stdio::null())
        .spawn();
}

pub(super) fn relaunch_self() {
    // Relaunch the enclosing .app bundle (Electron app.relaunch()).
    if let Ok(exe) = std::env::current_exe() {
        let bundle = exe
            .ancestors()
            .find(|p| p.extension().is_some_and(|e| e == "app"))
            .map(|p| p.to_path_buf());
        match bundle {
            Some(bundle) => {
                let _ = std::process::Command::new("/usr/bin/open")
                    .arg("-n")
                    .arg(bundle)
                    .spawn();
            }
            None => {
                let mut command = std::process::Command::new(exe);
                crate::lifecycle::unmask_child_signals(&mut command);
                let _ = command.spawn();
            }
        }
    }
}

#[derive(Default)]
pub(super) struct MigrationViewState {
    pub status: String,
    pub step: u64,
    pub total: u64,
    pub message: String,
    pub error: String,
}

/// name + mtime of every appmanifest, sorted. `None` if steamapps not readable (no steam
/// installed yet, or steam doing steam things)
/// Stores `value` in `slot`; true when it differed.
fn set(slot: &mut bool, value: bool) -> bool {
    std::mem::replace(slot, value) != value
}

fn steamapps_signature(home: &std::path::Path) -> Option<Vec<(String, u64)>> {
    let dir = home.join("prefix-steam/drive_c/Program Files (x86)/Steam/steamapps");
    let mut signature: Vec<(String, u64)> = std::fs::read_dir(&dir)
        .ok()?
        .filter_map(Result::ok)
        .filter_map(|entry| {
            let name = entry.file_name().to_string_lossy().into_owned();
            if !(name.starts_with("appmanifest_") && name.ends_with(".acf")) {
                return None;
            }
            let modified = entry
                .metadata()
                .ok()
                .and_then(|m| m.modified().ok())
                .and_then(|t| t.duration_since(SystemTime::UNIX_EPOCH).ok())
                .map(|d| d.as_millis() as u64)
                .unwrap_or(0);
            Some((name, modified))
        })
        .collect();
    signature.sort();
    Some(signature)
}

#[cfg(test)]
mod script_path_tests {
    use super::script_path;
    use std::path::PathBuf;

    #[test]
    fn inherited_path_entries_are_split_not_joined_whole() {
        let path = script_path(
            PathBuf::from("/Applications/MetalSharp.app/Contents/Resources/tools"),
            Some("/usr/bin:/bin:/usr/sbin:/sbin".into()),
        )
        .expect("a multi-entry inherited PATH must be accepted");
        let entries: Vec<PathBuf> = std::env::split_paths(&path).collect();
        assert_eq!(
            entries.first(),
            Some(&PathBuf::from(
                "/Applications/MetalSharp.app/Contents/Resources/tools"
            ))
        );
        assert!(entries.ends_with(&[
            PathBuf::from("/usr/bin"),
            PathBuf::from("/bin"),
            PathBuf::from("/usr/sbin"),
            PathBuf::from("/sbin"),
        ]));
        assert!(script_path(PathBuf::from("/tools"), None).is_ok());
    }
}

#[cfg(test)]
mod variant_switch_tests {
    use super::{runtime_lists_stale, variant_switch_pending};
    use serde_json::json;

    // #835: the backend host records a new backend's runtime before the app's first /status reply, so the lists are
    // judged against the runtime they were built for, whichever way the switch went
    #[test]
    fn lists_built_for_the_other_runtime_are_stale() {
        let mut built_for = None;
        // the first reply only records the runtime: the lists load after it
        assert!(!runtime_lists_stale(&mut built_for, false));
        assert!(!runtime_lists_stale(&mut built_for, false));
        // x86_64 to FEX
        assert!(runtime_lists_stale(&mut built_for, true));
        assert_eq!(built_for, Some(true));
        assert!(!runtime_lists_stale(&mut built_for, true));
        // and back
        assert!(runtime_lists_stale(&mut built_for, false));
        assert!(!runtime_lists_stale(&mut built_for, false));
    }

    #[test]
    fn a_build_installed_by_hand_over_the_other_migrates() {
        // The FEX DMG dragged over 0.80.x (no runtime_variant) or a regular 1.0.0 install.
        assert!(variant_switch_pending(
            &json!({"completed": true}),
            false,
            "fex"
        ));
        assert!(variant_switch_pending(
            &json!({"completed": true, "runtime_variant": "regular"}),
            false,
            "fex"
        ));
        // The regular DMG dragged back over the FEX build.
        assert!(variant_switch_pending(
            &json!({"completed": true, "runtime_variant": "fex"}),
            true,
            "regular"
        ));
        assert!(variant_switch_pending(
            &json!({"completed": true}),
            true,
            "regular"
        ));
        // The same build: nothing without the updater's marker.
        assert!(!variant_switch_pending(
            &json!({"completed": true}),
            false,
            "regular"
        ));
        assert!(!variant_switch_pending(
            &json!({"completed": true, "runtime_variant": "fex"}),
            true,
            "fex"
        ));
    }

    #[test]
    fn a_fresh_fex_setup_does_not_migrate_on_its_second_launch() {
        // What the setup wizard saves now, and what it saved before it recorded the build, over a
        // Steam prefix MetalSharp Wine built.
        assert!(!variant_switch_pending(
            &json!({"step": 2, "deviceName": "Mac", "completed": true, "runtime_variant": "fex"}),
            true,
            "fex"
        ));
        assert!(!variant_switch_pending(
            &json!({"step": 2, "deviceName": "Mac", "completed": true}),
            true,
            "fex"
        ));
        assert!(!variant_switch_pending(
            &json!({"step": 2, "deviceName": "Mac", "completed": true, "runtime_variant": "regular"}),
            false,
            "regular"
        ));
    }
}

/// MetalSharp's own copy of a picked card or hero image, in `custom-art/library` of its home,
/// so the art stays when the original moves and through updates. Returns the kept path, or the
/// original when it can't be copied (or is already the kept one).
pub(crate) fn keep_custom_art(
    home: &std::path::Path,
    key: &str,
    hero: bool,
    source: &str,
) -> String {
    let dir = home.join("custom-art/library");
    let source_path = std::path::Path::new(source);
    if source_path.starts_with(&dir) || !source_path.is_file() {
        return source.to_owned();
    }
    let stem: String = key
        .chars()
        .map(|c| {
            if c.is_ascii_alphanumeric() || c == '-' || c == '_' {
                c
            } else {
                '_'
            }
        })
        .collect();
    let stem = format!("{stem}-{}", if hero { "hero" } else { "card" });
    let extension = source_path
        .extension()
        .and_then(|e| e.to_str())
        .unwrap_or("png")
        .to_ascii_lowercase();
    let kept = dir.join(format!("{stem}.{extension}"));
    if std::fs::create_dir_all(&dir).is_err() || std::fs::copy(source_path, &kept).is_err() {
        return source.to_owned();
    }
    // the same art under another extension, from an earlier pick
    if let Ok(entries) = std::fs::read_dir(&dir) {
        for entry in entries.flatten() {
            let path = entry.path();
            if path != kept && path.file_stem().and_then(|s| s.to_str()) == Some(stem.as_str()) {
                let _ = std::fs::remove_file(path);
            }
        }
    }
    kept.to_string_lossy().into_owned()
}

#[cfg(test)]
mod custom_art_tests {
    use super::keep_custom_art;

    #[test]
    fn picked_art_is_kept_in_the_home_and_replaces_an_earlier_pick() {
        let root = std::env::temp_dir().join(format!("ms-custom-art-{}", std::process::id()));
        let home = root.join("home");
        std::fs::create_dir_all(&home).unwrap();
        let png = root.join("cover.png");
        let jpg = root.join("cover.jpg");
        std::fs::write(&png, b"png").unwrap();
        std::fs::write(&jpg, b"jpg").unwrap();
        let kept = keep_custom_art(&home, "steam:620", false, png.to_str().unwrap());
        assert_eq!(
            kept,
            home.join("custom-art/library/steam_620-card.png")
                .to_string_lossy()
        );
        assert_eq!(std::fs::read(&kept).unwrap(), b"png");
        // the original can go; a kept path stays as it is
        std::fs::remove_file(&png).unwrap();
        assert_eq!(keep_custom_art(&home, "steam:620", false, &kept), kept);
        let replaced = keep_custom_art(&home, "steam:620", false, jpg.to_str().unwrap());
        assert!(replaced.ends_with("steam_620-card.jpg"));
        assert!(!std::path::Path::new(&kept).exists());
        // a missing original is left as it was saved
        assert_eq!(
            keep_custom_art(&home, "x", true, "/no/such/file.png"),
            "/no/such/file.png"
        );
        let _ = std::fs::remove_dir_all(root);
    }
}

#[cfg(test)]
mod update_marker_tests {
    use super::{missed_update, version_newer};

    #[test]
    fn versions_compare_by_number() {
        assert!(version_newer("1.13.0", "1.12.0"));
        assert!(version_newer("1.13.0", "1.9.2"));
        assert!(version_newer("v1.12.1", "1.12"));
        assert!(!version_newer("1.12.0", "1.12"));
        assert!(!version_newer("1.12.0", "1.13.0"));
        assert!(!version_newer("", "1.12.0"));
    }

    #[test]
    fn a_marker_for_an_update_that_was_not_installed_is_dropped() {
        let home = std::env::temp_dir().join(format!("ms-missed-update-{}", std::process::id()));
        std::fs::create_dir_all(&home).unwrap();
        let marker = home.join(".post-update-migration");
        let write = |version: &str| {
            std::fs::write(
                &marker,
                crate::sparkle::migration_marker(version, "regular", 42),
            )
            .unwrap();
        };
        assert_eq!(missed_update(&home, "1.12.0", "1.12.0"), None);

        // Sparkle's installer failed: 1.12.0 is still what is installed.
        write("1.13.0");
        let text = missed_update(&home, "1.12.0", "1.12.0").unwrap();
        assert!(text.contains("1.13.0") && text.contains("1.12.0"), "{text}");
        assert!(!marker.exists());

        // It was installed, and an older copy was opened: the installed one still needs its marker.
        write("1.13.0");
        let text = missed_update(&home, "1.12.0", "1.13.0").unwrap();
        assert!(text.contains("Applications"), "{text}");
        assert!(marker.exists());

        // The update's own first start, and a development build, change nothing.
        assert_eq!(missed_update(&home, "1.13.0", "1.13.0"), None);
        assert_eq!(missed_update(&home, "", "1.13.0"), None);
        assert!(marker.exists());
        std::fs::remove_dir_all(&home).unwrap();
    }
}

/// A game's window shows no sooner than this: a window that was closing when Play was pressed is not the game's.
const LOADING_AT_LEAST: Duration = Duration::from_millis(800);
/// A game that MetalSharp does not see running (one that Steam starts) loads for this long at most.
const LOADING_UNSEEN: Duration = Duration::from_secs(20);
const LOADING_AT_MOST: Duration = Duration::from_secs(120);

unsafe extern "C" {
    fn ms_game_windows(ids: *mut u32, max: u32) -> u32;
}

/// The windows of MetalSharp's games and programs on the Mac's screen
fn game_windows() -> Vec<u32> {
    let mut ids = [0u32; 256];
    let count = unsafe { ms_game_windows(ids.as_mut_ptr(), ids.len() as u32) };
    ids[..count as usize].to_vec()
}
