//! Live Sharp Library sources (Windows programs, GOG, Game Jolt): their state and backend
//! requests. Rendering reuses the Sharp card/page styling.
use super::*;
use crate::live::{self, error_text, is_ok};
use crate::toast;
use serde_json::{Value, json};
use std::collections::{HashMap, HashSet};
use std::time::Duration;

const MS: fn(u64) -> Duration = Duration::from_millis;

/// The engine choices: the active runtime's lanes, as Steam games are offered them. D3DMetal
/// (on FEX where MetalSharp Wine carries it), Mullion (DXMT), VKD3D / DXVK and OpenGL.
pub(super) fn engine_options() -> Vec<(String, String)> {
    let lanes: &[(&str, &str)] = if crate::variant::is_fex() {
        crate::variant::fex_pipeline_options()
    } else {
        &crate::variant::X86_64_PIPELINE_OPTIONS
    };
    // MetalVR is a Steam game's route (library_model::game_pipeline_options_for); store pages launch otherwise
    lanes
        .iter()
        .filter(|(i, _)| *i != "metalvr")
        .map(|(i, l)| ((*i).to_owned(), (*l).to_owned()))
        .collect()
}

/// A saved engine as the lane it runs on, for the pickers: `auto` is the lane the backend gives an
/// unset game (`auto_lane`), and an older route (D3D9, DXVK, 32-bit DXMT) is its lane's.
pub(super) fn engine_lane(engine: &str, auto_lane: &str) -> String {
    if engine.is_empty() || engine == "auto" {
        return auto_lane.to_owned();
    }
    if crate::variant::is_fex() {
        crate::variant::fex_pipeline(engine).to_owned()
    } else {
        crate::variant::x86_64_pipeline(engine).to_owned()
    }
}

/// The lane a GOG game saved as "auto" runs on: the backend's launch.env takes it as Mullion.
pub(super) const STORE_AUTO_LANE: &str = "dxmt";

/// A Sharp Library app's engine choices: this build's engines and OpenGL (Wine's own Direct3D,
/// no graphics route), which is what an app saved as "auto" runs on.
pub(super) fn app_engine_options() -> Vec<(String, String)> {
    let mut options = engine_options();
    if !options.iter().any(|(id, _)| id == "wine_bare") {
        options.push(("wine_bare".to_owned(), "OpenGL".to_owned()));
    }
    options
}

/// An app's engine for the pickers: one saved as "auto" (or none) launches with no graphics
/// route, the same as OpenGL.
pub(super) fn app_engine(app: &Value) -> String {
    engine_lane(s(app, "engine"), "wine_bare")
}

/// A Game Jolt game's engine choices: the pipelines its entry lists, as this runtime's lanes (an older backend
/// listed DXMT(32), D3D9 and DXVK as lanes of their own), or this runtime's engines and OpenGL (#822).
pub(super) fn gamejolt_engine_options(game: &Value) -> Vec<(String, String)> {
    game.get("available_pipelines")
        .and_then(Value::as_array)
        .map(|list| {
            list.iter()
                .map(|p| (s(p, "id").to_owned(), s(p, "name").to_owned()))
                .filter(|(id, _)| !id.is_empty())
                .collect()
        })
        .filter(|list: &Vec<(String, String)>| !list.is_empty())
        .map(|list| {
            if crate::variant::is_fex() {
                crate::variant::fex_options(list)
            } else {
                crate::variant::x86_64_options(list)
            }
        })
        .unwrap_or_else(app_engine_options)
}

/// The lane a Game Jolt game saved as "auto" runs on (the backend's `ms_gamejolt_launch_json`).
fn gamejolt_auto_lane() -> &'static str {
    if crate::variant::is_fex() {
        "dxmt"
    } else {
        "vkd3d"
    }
}

/// A Game Jolt game's engine for the pickers: its saved one as the lane it runs on, so an older choice (DXMT(32),
/// D3D9, DXVK) shows as its lane's. A native game keeps "native" (it has no picker).
pub(super) fn gamejolt_engine(game: &Value) -> String {
    let engine = s(game, "engine");
    if engine == "native" {
        return engine.to_owned();
    }
    engine_lane(engine, gamejolt_auto_lane())
}

#[derive(Clone, Debug, PartialEq)]
pub(super) enum SharpConfirm {
    UninstallApp(String, String),
    DisconnectGog,
    UninstallGameJolt(String, String, String),
}

#[derive(Default)]
pub(super) struct SharpLive {
    pub apps: Vec<Value>,
    pub sharp_running: HashMap<String, u64>,
    pub gog_status: Option<Value>,
    pub gog_games: Vec<Value>,
    pub gog_progress: HashMap<String, f64>,
    pub gog_engines: HashMap<String, String>,
    pub gog_loading: HashSet<String>,
    pub gj_games: Vec<Value>,
    pub gj_storage: Option<Value>,
    pub gj_running: HashMap<String, u64>,
    pub gj_loading: bool,
    pub open_bottle: HashSet<String>,
    pub engine_menu: Option<String>,
    pub confirm: Option<SharpConfirm>,
    pub oauth: Option<std::sync::mpsc::Receiver<crate::mini_browser::MiniBrowserResult>>,
    pub bottles: Vec<Value>,
    pub d3d_states: HashMap<String, Value>,
    pub d3d_actions: HashMap<String, Vec<Value>>,
    pub bottle_loading: HashSet<String>,
    pub doctor_open: HashSet<String>,
    pub doctor_loading: HashSet<String>,
    pub doctor_reports: HashMap<String, Value>,
    pub diagnostics_open: HashSet<String>,
    pub diagnostics_loading: HashSet<String>,
    pub launch_errors: HashMap<String, String>,
    pub recent_log_lines: HashMap<String, Vec<String>>,
    pub recent_crashes: HashMap<String, Vec<Value>>,
    pub name_edit: Option<super::sharp_tools::NameEdit>,
    pub cover_drag: Option<(String, bool)>,
    pub slider_bounds: std::rc::Rc<std::cell::RefCell<HashMap<String, gpui::Bounds<gpui::Pixels>>>>,
    pub cover_dims: std::cell::RefCell<HashMap<std::path::PathBuf, Option<(u32, u32)>>>,
    pub embed_obscured: bool,
    pub active: bool,
    pub loaded: bool,
    polling: bool,
    background: bool,
    tick: u64,
    in_flight: HashSet<&'static str>,
}

fn s<'a>(value: &'a Value, key: &str) -> &'a str {
    value.get(key).and_then(Value::as_str).unwrap_or("")
}

fn b(value: &Value, key: &str) -> bool {
    value.get(key).and_then(Value::as_bool) == Some(true)
}

fn sort_by_title(list: &mut [Value], key: &str) {
    list.sort_by(|a, b| s(a, key).to_lowercase().cmp(&s(b, key).to_lowercase()));
}

impl SharpPreview {
    pub fn attach_live(&mut self, cx: &mut Context<Self>) {
        if crate::live::Live::get(cx).is_none() {
            return;
        }
        let mut live = SharpLive::default();
        let engines_path =
            crate::live::Live::get(cx).map(|l| l.home().join("gpui-gog-engines.json"));
        if let Some(path) = engines_path {
            if let Ok(text) = std::fs::read_to_string(path) {
                if let Ok(map) = serde_json::from_str::<HashMap<String, String>>(&text) {
                    live.gog_engines = map;
                }
            }
        }
        self.live = Some(live);
        self.state.notice.clear();
        if let Some(cache) = crate::artwork::cache(cx) {
            cx.observe(&cache, |_, _, cx| cx.notify()).detach();
        }
    }

    pub fn set_foreground(&mut self, active: bool) {
        if let Some(live) = &mut self.live {
            live.background = !active;
        }
    }

    pub fn set_active(&mut self, active: bool, cx: &mut Context<Self>) {
        let Some(live) = self.live.as_mut() else {
            return;
        };
        if live.active == active {
            return;
        }
        live.active = active;
        if !active {
            crate::mini_browser::hide_embedded_gamejolt();
        }
        if active {
            self.load(cx);
            if !self.live.as_ref().is_some_and(|l| l.polling) {
                self.live.as_mut().unwrap().polling = true;
                self.start_polling(cx);
            }
        }
    }

    fn live_mut(&mut self) -> &mut SharpLive {
        self.live.as_mut().expect("live sharp state")
    }

    fn start_polling(&mut self, cx: &mut Context<Self>) {
        cx.spawn(async move |this, cx| {
            loop {
                cx.background_executor().timer(MS(500)).await;
                let keep = this.update(cx, |this, cx| {
                    let Some(live) = this.live.as_mut() else {
                        return false;
                    };
                    if !live.active {
                        live.polling = false;
                        return false;
                    }
                    live.tick += 1;
                    let tick = live.tick;
                    // OAuth completion from the native browser.
                    if let Some(result) = live.oauth.as_ref().and_then(|rx| rx.try_recv().ok()) {
                        live.oauth = None;
                        this.finish_oauth(result, cx);
                    }
                    let live = this.live.as_ref().unwrap();
                    let slow = live.background && tick % 120 != 0;
                    let check_gj = !slow || !live.gj_running.is_empty();
                    let check_sharp = !slow || !live.sharp_running.is_empty();
                    if tick % 3 == 0 {
                        if check_gj {
                            this.refresh_gamejolt_running(cx);
                        }
                        if check_sharp {
                            this.refresh_sharp_running(cx);
                        }
                    }
                    if tick % 4 == 0 {
                        let live = this.live.as_ref().unwrap();
                        let gog = this.state.source == SharpSource::Gog
                            && live.gog_games.iter().any(|g| b(g, "running"));
                        if gog {
                            this.refresh_gog_running(cx);
                        }
                    }
                    true
                });
                if !matches!(keep, Ok(true)) {
                    break;
                }
            }
        })
        .detach();
    }

    fn guarded(&mut self, key: &'static str) -> bool {
        let live = self.live_mut();
        if live.in_flight.contains(key) {
            return false;
        }
        live.in_flight.insert(key);
        true
    }

    fn release(&mut self, key: &'static str) {
        if let Some(live) = self.live.as_mut() {
            live.in_flight.remove(key);
        }
    }

    /// Sharp Library apps only (also after an installer exits and the backend
    /// adds what it installed).
    fn load_apps(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "GET",
            "/sharp-library",
            None,
            live::DEFAULT_TIMEOUT,
            |this, r, cx| {
                if let Some(r) = r.filter(is_ok) {
                    let mut apps = r
                        .get("apps")
                        .and_then(Value::as_array)
                        .cloned()
                        .unwrap_or_default();
                    sort_by_title(&mut apps, "name");
                    this.live_mut().apps = apps;
                    this.request_covers(cx);
                    cx.notify();
                }
            },
        );
    }

    /// After the backend changed runtime (FEX | x86_64): every source again from the new backend, whose lanes and
    /// saved engines are its runtime's (Game Jolt lists its pipelines per game). A view not loaded yet loads when it
    /// is first shown, from the new backend already (#835).
    pub fn reload_for_runtime(&mut self, cx: &mut Context<Self>) {
        let Some(live) = self.live.as_mut() else {
            return;
        };
        // The old backend's in-flight replies are gone with it.
        live.in_flight.clear();
        if live.loaded {
            self.load(cx);
        }
        cx.notify();
    }

    /// SharpView `load()`.
    pub(super) fn load(&mut self, cx: &mut Context<Self>) {
        self.load_apps(cx);
        self.load_bottles(cx);
        self.refresh_gog(cx);
        self.load_gamejolt(cx, true);
        self.live_mut().loaded = true;
    }

    fn request_covers(&mut self, cx: &mut Context<Self>) {
        let Some(cache) = crate::artwork::cache(cx) else {
            return;
        };
        use crate::artwork::Candidate as C;
        let live = self.live.as_ref().unwrap();
        let mut requests: Vec<(String, Vec<C>)> = Vec::new();
        for app in &live.apps {
            let id = s(app, "id");
            let encoded: String = url::form_urlencoded::byte_serialize(id.as_bytes()).collect();
            requests.push((
                format!("sharp-app-{id}"),
                vec![C::Backend(format!("/sharp-library/cover?id={encoded}"))],
            ));
        }
        for game in &live.gog_games {
            let id = s(game, "productId");
            // Cards: GOG's portrait cover; imageUrl is the store page's faded backdrop, kept for
            // libraries synced before coverUrl.
            let card: Vec<C> = ["coverUrl", "imageUrl"]
                .iter()
                .map(|key| s(game, key))
                .filter(|url| !url.is_empty())
                .map(|url| C::Url(url.to_owned()))
                .collect();
            if !card.is_empty() {
                requests.push((format!("sharp-gog-{id}"), card));
            }
            let hero = s(game, "heroUrl");
            if !hero.is_empty() {
                requests.push((
                    format!("sharp-gog-{id}-hero"),
                    vec![C::Url(hero.to_owned())],
                ));
            }
        }
        for game in &live.gj_games {
            let id = s(game, "id");
            let encoded: String = url::form_urlencoded::byte_serialize(id.as_bytes()).collect();
            let mut candidates = vec![C::Backend(format!("/gamejolt/cover?id={encoded}"))];
            let cover = s(game, "cover_path");
            if !cover.is_empty() {
                candidates.insert(0, C::LocalFile(cover.to_owned()));
            }
            requests.push((format!("sharp-gamejolt-{id}"), candidates));
            // the header art from its Game Jolt page, which its hero shows (#822)
            let hero = s(game, "hero_path");
            if !hero.is_empty() {
                requests.push((
                    format!("sharp-gamejolt-{id}-hero"),
                    vec![C::LocalFile(hero.to_owned())],
                ));
            }
        }
        cache.update(cx, |cache, cx| {
            for (key, candidates) in requests {
                cache.resolve(key, candidates, cx);
            }
        });
    }

    pub(super) fn cover_path(&self, key: &str, cx: &gpui::App) -> Option<std::path::PathBuf> {
        crate::artwork::cache(cx)?.read(cx).path(key)
    }

    // ───────────────────────────── installers ─────────────────────────────

    /// What runs, refreshed while this view does not show (it polls only while it does).
    pub fn refresh_running_in_background(&mut self, cx: &mut Context<Self>) {
        if self.live.as_ref().is_some_and(|live| !live.active) {
            self.refresh_sharp_running(cx);
            self.refresh_gamejolt_running(cx);
            self.refresh_gog_running(cx);
        }
    }

    fn refresh_sharp_running(&mut self, cx: &mut Context<Self>) {
        if !self.guarded("sharp-running") {
            return;
        }
        live::call(
            cx,
            "GET",
            "/sharp-library/running",
            None,
            live::DEFAULT_TIMEOUT,
            |this, r, cx| {
                this.release("sharp-running");
                if let Some(r) = r.filter(is_ok) {
                    let next: HashMap<String, u64> = r
                        .get("running")
                        .and_then(Value::as_array)
                        .into_iter()
                        .flatten()
                        .filter_map(|e| {
                            Some((e.get("id")?.as_str()?.to_owned(), e.get("pid")?.as_u64()?))
                        })
                        .collect();
                    if next != this.live_mut().sharp_running {
                        let exited = this
                            .live_mut()
                            .sharp_running
                            .keys()
                            .any(|id| !next.contains_key(id));
                        this.live_mut().sharp_running = next;
                        if exited {
                            this.load_apps(cx);
                        }
                        cx.notify();
                    }
                }
            },
        );
    }

    pub(super) fn install_exe(&mut self, cx: &mut Context<Self>) {
        cx.spawn(async move |this, cx| {
            let Some(file) = crate::file_picker::Ask::new(crate::file_picker::What::File, t!("Windows installer"))
                .files(t!("Windows installer"), &["exe", "msi"])
                .one(cx)
                .await
            else {
                return;
            };
            let path = file.to_string_lossy().into_owned();
            let _ = this.update(cx, move |_, cx| {
                toast::info(cx, t!("Installing application..."));
                live::call(
                    cx,
                    "POST",
                    "/sharp-library/install",
                    Some(json!({"srcPath": path})),
                    live::DEFAULT_TIMEOUT,
                    |this, r, cx| {
                        if let Some(app) = r.as_ref().filter(|r| is_ok(r)).and_then(|r| r.get("app")) {
                            if super::sharp_deck::installer_like(s(app, "exe_path")) {
                                // A setup stays out of the library: run it now, and what it
                                // installs is added when it exits.
                                this.launch_app(app.clone(), cx);
                            } else {
                                toast::success(cx, t!("Installed {0}", s(app, "name")));
                            }
                            this.load(cx);
                        } else if r.as_ref().is_some_and(|r| is_ok(r) && b(r, "installing")) {
                            toast::success(
                                cx,
                                r.as_ref()
                                    .and_then(|r| r.get("message"))
                                    .and_then(Value::as_str)
                                    .unwrap_or(t!("Installer started. Finish setup, then refresh Windows Programs."))
                                    .to_owned(),
                            );
                            this.load(cx);
                        } else {
                            toast::error(cx, error_text(r.as_ref()).unwrap_or_else(|| t!("Failed to install").into()));
                        }
                    },
                );
            });
        })
        .detach();
    }

    pub(super) fn launch_app(&mut self, app: Value, cx: &mut Context<Self>) {
        if self.launch_app_d3dmetal(&app, cx) {
            return;
        }
        let id = s(&app, "id").to_owned();
        let name = s(&app, "name").to_owned();
        let engine = app
            .get("engine")
            .and_then(Value::as_str)
            .unwrap_or("auto")
            .to_owned();
        toast::info(cx, t!("Launching {0}...", name));
        live::call(
            cx,
            "POST",
            "/sharp-library/launch",
            Some(json!({"id": id, "engine": engine})),
            live::DEFAULT_TIMEOUT,
            move |this, r, cx| {
                let pid = r
                    .as_ref()
                    .filter(|r| is_ok(r))
                    .and_then(|r| r.get("pid"))
                    .and_then(Value::as_u64);
                if let Some(pid) = pid {
                    let live = this.live_mut();
                    live.sharp_running.insert(id.clone(), pid);
                    live.launch_errors.insert(id.clone(), String::new());
                    live.diagnostics_open.remove(&id);
                    let warning = r
                        .as_ref()
                        .and_then(|r| r.get("warnings"))
                        .and_then(Value::as_array)
                        .and_then(|w| w.first())
                        .and_then(Value::as_str)
                        .map(str::to_owned);
                    crate::launch_overlay::hint_later(name.clone(), cx);
                    toast::success(
                        cx,
                        match warning {
                            Some(w) => t!("Launched {0}: {1}", name, w),
                            None => t!("Launched {0}", name),
                        },
                    );
                    // MetalSharp Wine installs the WebView2 Runtime before the program starts, the first time
                    if r.as_ref().is_some_and(|r| b(r, "installing_webview2")) {
                        toast::info(
                            cx,
                            t!(
                                "Installing Microsoft Edge WebView2 for {0}. This happens once and takes about a minute.",
                                name
                            ),
                        );
                    }
                } else {
                    let error =
                        error_text(r.as_ref()).unwrap_or_else(|| t!("Failed to launch {0}", name));
                    this.live_mut()
                        .launch_errors
                        .insert(id.clone(), error.clone());
                    toast::error(cx, error);
                    this.open_diagnostics(app, cx);
                }
                cx.notify();
            },
        );
    }

    pub(super) fn stop_app(&mut self, app: Value, cx: &mut Context<Self>) {
        let id = s(&app, "id").to_owned();
        let name = s(&app, "name").to_owned();
        live::call(
            cx,
            "POST",
            "/sharp-library/stop",
            Some(json!({"id": id})),
            live::DEFAULT_TIMEOUT,
            move |this, r, cx| {
                if r.as_ref().is_some_and(is_ok) {
                    this.live_mut().sharp_running.remove(&id);
                    toast::info(cx, t!("Closed {0}", name));
                } else {
                    toast::error(
                        cx,
                        error_text(r.as_ref()).unwrap_or_else(|| t!("Could not close {0}", name)),
                    );
                    this.refresh_sharp_running(cx);
                }
                cx.notify();
            },
        );
    }

    pub(super) fn set_app_engine(&mut self, id: String, engine: String, cx: &mut Context<Self>) {
        self.update_engine_then(id, engine, cx, |_, _| {});
    }

    pub(super) fn set_app_cover(&mut self, id: String, cx: &mut Context<Self>) {
        cx.spawn(async move |this, cx| {
            let Some(file) =
                crate::file_picker::Ask::new(crate::file_picker::What::File, t!("Image"))
                    .files(t!("Image"), &["jpg", "jpeg", "png", "webp"])
                    .one(cx)
                    .await
            else {
                return;
            };
            let path = file.to_string_lossy().into_owned();
            let _ = this.update(cx, move |_, cx| {
                live::call(
                    cx,
                    "POST",
                    "/sharp-library/set-cover",
                    Some(json!({"id": id, "coverPath": path})),
                    live::DEFAULT_TIMEOUT,
                    move |this, r, cx| {
                        if r.as_ref().is_some_and(is_ok) {
                            if let Some(cache) = crate::artwork::cache(cx) {
                                cache.update(cx, |cache, cx| {
                                    cache.forget(&format!("sharp-app-{id}"), cx)
                                });
                            }
                            toast::success(cx, t!("Cover updated"));
                            this.load(cx);
                        } else {
                            toast::error(
                                cx,
                                error_text(r.as_ref())
                                    .unwrap_or_else(|| t!("Failed to set cover").into()),
                            );
                        }
                    },
                );
            });
        })
        .detach();
    }

    pub(super) fn uninstall_app(&mut self, id: String, name: String, cx: &mut Context<Self>) {
        live::call(
            cx,
            "POST",
            "/sharp-library/uninstall",
            Some(json!({"id": id})),
            live::DEFAULT_TIMEOUT,
            move |this, r, cx| {
                if r.as_ref().is_some_and(is_ok) {
                    toast::success(cx, t!("Uninstalled {0}", name));
                    this.load(cx);
                } else {
                    toast::error(
                        cx,
                        error_text(r.as_ref()).unwrap_or_else(|| t!("Failed to uninstall").into()),
                    );
                }
            },
        );
    }

    // ───────────────────────────────── GOG ─────────────────────────────────

    fn set_gog_games(&mut self, games: Vec<Value>) {
        let mut unique: Vec<Value> = Vec::new();
        for game in games {
            let id = s(&game, "productId").to_owned();
            if let Some(previous) = unique.iter_mut().find(|g| s(g, "productId") == id) {
                let mut merged = previous.clone();
                if let (Some(target), Some(source)) = (merged.as_object_mut(), game.as_object()) {
                    for (k, v) in source {
                        if (k == "title"
                            && (v.as_str().unwrap_or("").is_empty() || v.as_str() == Some(&id)))
                            || ((k == "imageUrl" || k == "iconUrl") && v.is_null())
                        {
                            continue;
                        }
                        target.insert(k.clone(), v.clone());
                    }
                }
                *previous = merged;
            } else {
                unique.push(game);
            }
        }
        sort_by_title(&mut unique, "title");
        self.live_mut().gog_games = unique;
    }

    fn upsert_gog_game(&mut self, game: Value) {
        let mut games = self.live_mut().gog_games.clone();
        games.push(game);
        self.set_gog_games(games);
    }

    pub(super) fn refresh_gog(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "GET",
            "/sharp-library/gog/status",
            None,
            live::DEFAULT_TIMEOUT,
            |this, r, cx| {
                if let Some(status) = r.filter(is_ok).and_then(|r| r.get("status").cloned()) {
                    this.live_mut().gog_status = Some(status);
                    cx.notify();
                }
            },
        );
        live::call(
            cx,
            "GET",
            "/sharp-library/gog/games",
            None,
            live::DEFAULT_TIMEOUT,
            |this, r, cx| {
                if let Some(r) = r.filter(is_ok) {
                    let games = r
                        .get("games")
                        .and_then(Value::as_array)
                        .cloned()
                        .unwrap_or_default();
                    this.set_gog_games(games);
                    if let Some(status) = r.get("status") {
                        this.live_mut().gog_status = Some(status.clone());
                    }
                    let downloading: Vec<String> = this
                        .live_mut()
                        .gog_games
                        .iter()
                        .filter(|g| s(g, "status") == "downloading")
                        .map(|g| s(g, "productId").to_owned())
                        .collect();
                    for id in downloading {
                        if !this.live_mut().gog_progress.contains_key(&id) {
                            this.live_mut().gog_progress.insert(id.clone(), 0.0);
                            this.monitor_gog_progress(id, 0, cx);
                        }
                    }
                    this.request_covers(cx);
                    cx.notify();
                }
            },
        );
    }

    fn refresh_gog_running(&mut self, cx: &mut Context<Self>) {
        if !self.guarded("gog-running") {
            return;
        }
        live::call(
            cx,
            "GET",
            "/sharp-library/gog/games",
            None,
            live::DEFAULT_TIMEOUT,
            |this, r, cx| {
                this.release("gog-running");
                if let Some(r) = r.filter(is_ok) {
                    this.set_gog_games(
                        r.get("games")
                            .and_then(Value::as_array)
                            .cloned()
                            .unwrap_or_default(),
                    );
                    if let Some(status) = r.get("status") {
                        this.live_mut().gog_status = Some(status.clone());
                    }
                    cx.notify();
                }
            },
        );
    }

    pub(super) fn initialize_gog_prefix(&mut self, cx: &mut Context<Self>) {
        self.live_mut().gog_loading.insert("setup".into());
        cx.notify();
        live::call(
            cx,
            "POST",
            "/sharp-library/gog/initialize-prefix",
            Some(json!({})),
            MS(5 * 60 * 1000),
            |this, r, cx| {
                this.live_mut().gog_loading.remove("setup");
                if r.as_ref().is_some_and(is_ok) {
                    if let Some(mut status) = r.as_ref().and_then(|r| r.get("status")).cloned() {
                        let authenticated = b(&status, "authenticated");
                        status["prefixInitialized"] = json!(true);
                        status["status"] = json!(if authenticated {
                            "ready"
                        } else {
                            "needs_login"
                        });
                        status["ready"] = json!(authenticated);
                        this.live_mut().gog_status = Some(status);
                    }
                    this.refresh_gog(cx);
                    toast::success(cx, t!("GOG prefix ready"));
                } else {
                    let hangup = r.is_none()
                        || error_text(r.as_ref())
                            .is_some_and(|e| e.to_lowercase().contains("socket hang up"));
                    let error = error_text(r.as_ref())
                        .unwrap_or_else(|| t!("Failed to initialize GOG prefix").into());
                    // Decide after the refreshed status arrives (Electron awaits refreshGog).
                    live::call(
                        cx,
                        "GET",
                        "/sharp-library/gog/status",
                        None,
                        live::DEFAULT_TIMEOUT,
                        move |this, status, cx| {
                            if let Some(status) =
                                status.filter(is_ok).and_then(|r| r.get("status").cloned())
                            {
                                this.live_mut().gog_status = Some(status);
                            }
                            let initialized = this
                                .live_mut()
                                .gog_status
                                .as_ref()
                                .is_some_and(|s| b(s, "prefixInitialized"));
                            if hangup && initialized {
                                toast::success(cx, t!("GOG prefix ready"));
                            } else {
                                toast::error(cx, error);
                            }
                            this.refresh_gog(cx);
                        },
                    );
                }
                cx.notify();
            },
        );
    }

    fn disconnect_gog(&mut self, cx: &mut Context<Self>) {
        self.live_mut().gog_loading.insert("login".into());
        live::call(
            cx,
            "POST",
            "/sharp-library/gog/logout",
            Some(json!({})),
            MS(30_000),
            |this, r, cx| {
                this.live_mut().gog_loading.remove("login");
                if r.as_ref().is_some_and(is_ok) {
                    if let Some(status) = r.as_ref().and_then(|r| r.get("status")).cloned() {
                        this.live_mut().gog_status = Some(status);
                    }
                    this.refresh_gog(cx);
                    // Signing out also forgets the browser's persistent GOG login.
                    crate::mini_browser::forget_browser_sign_in(
                        crate::mini_browser::BrowserPurpose::GogAuth,
                    );
                    toast::success(cx, t!("GOG disconnected"));
                } else {
                    toast::error(
                        cx,
                        error_text(r.as_ref())
                            .unwrap_or_else(|| t!("Failed to disconnect GOG").into()),
                    );
                }
                cx.notify();
            },
        );
    }

    pub(super) fn gog_auth_button(&mut self, cx: &mut Context<Self>) {
        let status = self.live_mut().gog_status.clone().unwrap_or(Value::Null);
        if b(&status, "authenticated") {
            self.live_mut().confirm = Some(SharpConfirm::DisconnectGog);
            cx.notify();
            return;
        }
        let url = s(&status, "authUrl").to_owned();
        if url.is_empty() {
            return;
        }
        self.live_mut().gog_loading.insert("login".into());
        self.open_oauth(crate::mini_browser::BrowserPurpose::GogAuth, &url, cx);
    }

    fn open_oauth(
        &mut self,
        purpose: crate::mini_browser::BrowserPurpose,
        url: &str,
        cx: &mut Context<Self>,
    ) {
        if self.live_mut().oauth.is_some() {
            // One sign-in window at a time; a second would orphan the first result.
            self.live_mut().gog_loading.remove("login");
            toast::error(cx, t!("Finish the open sign-in window first"));
            cx.notify();
            return;
        }
        #[cfg(target_os = "macos")]
        {
            let request = crate::mini_browser::MiniBrowserRequest::new(
                purpose,
                url,
                t!("MetalSharp account sign-in"),
            );
            if let (Ok(request), Some(mtm)) = (request, objc2::MainThreadMarker::new()) {
                let (tx, rx) = std::sync::mpsc::channel();
                if crate::mini_browser::open_native(
                    mtm,
                    request,
                    Box::new(move |result| {
                        let _ = tx.send(result);
                    }),
                )
                .is_ok()
                {
                    self.live_mut().oauth = Some(rx);
                    cx.notify();
                    return;
                }
            }
        }
        self.live_mut().gog_loading.remove("login");
        toast::error(cx, t!("Could not open the sign-in window"));
        cx.notify();
    }

    fn finish_oauth(
        &mut self,
        result: crate::mini_browser::MiniBrowserResult,
        cx: &mut Context<Self>,
    ) {
        use crate::mini_browser::MiniBrowserResult as R;
        match result {
            R::GogCode(code) => {
                toast::success(cx, t!("GOG login code captured; finishing connection…"));
                live::call(
                    cx,
                    "POST",
                    "/sharp-library/gog/auth-code",
                    Some(json!({"code": code})),
                    MS(90_000),
                    |this, r, cx| {
                        this.live_mut().gog_loading.remove("login");
                        if let Some(status) = r
                            .as_ref()
                            .filter(|r| is_ok(r))
                            .and_then(|r| r.get("status"))
                            .cloned()
                        {
                            this.live_mut().gog_status = Some(status);
                            toast::success(cx, t!("GOG connected"));
                            this.sync_gog(cx);
                        } else {
                            toast::error(
                                cx,
                                error_text(r.as_ref())
                                    .unwrap_or_else(|| t!("Failed to connect GOG").into()),
                            );
                        }
                        cx.notify();
                    },
                );
            }
            R::Cancelled => {
                self.live_mut().gog_loading.remove("login");
                toast::error(cx, t!("GOG login cancelled"));
            }
            _ => {
                self.live_mut().gog_loading.remove("login");
                toast::error(cx, t!("Failed to connect GOG"));
            }
        }
        cx.notify();
    }

    pub(super) fn sync_gog(&mut self, cx: &mut Context<Self>) {
        self.live_mut().gog_loading.insert("sync".into());
        cx.notify();
        live::call(
            cx,
            "POST",
            "/sharp-library/gog/sync",
            Some(json!({})),
            MS(5 * 60 * 1000),
            |this, r, cx| {
                this.live_mut().gog_loading.remove("sync");
                if let Some(r) = r.as_ref().filter(|r| is_ok(r)) {
                    if let Some(games) = r.get("games").and_then(Value::as_array) {
                        this.set_gog_games(games.clone());
                    }
                    if let Some(status) = r.get("status") {
                        this.live_mut().gog_status = Some(status.clone());
                    }
                    this.refresh_gog(cx);
                    toast::success(cx, t!("GOG library synced"));
                } else {
                    toast::error(
                        cx,
                        error_text(r.as_ref())
                            .unwrap_or_else(|| t!("Failed to sync GOG library").into()),
                    );
                }
                cx.notify();
            },
        );
    }

    /// Download a GOG game into the managed "MetalSharp GOG Games" folder;
    /// without a chosen drive yet, ask for a folder as before.
    pub(super) fn install_gog_game(&mut self, game: Value, cx: &mut Context<Self>) {
        self.request_gog_install(game, None, cx);
    }

    fn request_gog_install(&mut self, game: Value, path: Option<String>, cx: &mut Context<Self>) {
        let title = s(&game, "title").to_owned();
        let id = s(&game, "productId").to_owned();
        let platform = match s(&game, "platform") {
            "" => "windows",
            other => other,
        }
        .to_owned();
        let mut body = json!({"productId": id, "title": title, "platform": platform});
        if let Some(path) = &path {
            body["installPath"] = json!(path);
        }
        self.live_mut().gog_loading.insert(format!("{id}:install"));
        cx.notify();
        live::call(
            cx,
            "POST",
            "/sharp-library/gog/install",
            Some(body),
            MS(90_000),
            move |this, r, cx| {
                this.live_mut().gog_loading.remove(&format!("{id}:install"));
                if let Some(game) = r
                    .as_ref()
                    .filter(|r| is_ok(r))
                    .and_then(|r| r.get("game"))
                    .cloned()
                {
                    this.upsert_gog_game(game);
                    toast::success(cx, t!("Downloading {0}", title));
                    this.monitor_gog_progress(id, 0, cx);
                } else if path.is_none() && r.as_ref().is_some_and(|r| b(r, "needs_location")) {
                    let game = this
                        .live
                        .as_ref()
                        .and_then(|live| live.gog_games.iter().find(|g| s(g, "productId") == id))
                        .cloned();
                    if let Some(game) = game {
                        this.pick_install_folder(title.clone(), cx, move |this, folder, cx| {
                            this.request_gog_install(game, Some(folder), cx)
                        });
                    }
                } else {
                    toast::error(
                        cx,
                        error_text(r.as_ref())
                            .unwrap_or_else(|| t!("Failed to download {0}", title)),
                    );
                }
                cx.notify();
            },
        );
    }

    /// Fallback folder choice for a GOG download.
    fn pick_install_folder(
        &mut self,
        title: String,
        cx: &mut Context<Self>,
        then: impl FnOnce(&mut Self, String, &mut Context<Self>) + 'static,
    ) {
        cx.spawn(async move |this, cx| {
            let Some(folder) = crate::file_picker::Ask::new(
                crate::file_picker::What::Folder,
                t!("Choose install folder for {0}", title),
            )
            .one(cx)
            .await
            else {
                return;
            };
            let path = folder.to_string_lossy().into_owned();
            let _ = this.update(cx, move |this, cx| then(this, path, cx));
        })
        .detach();
    }

    fn monitor_gog_progress(&mut self, id: String, attempt: u32, cx: &mut Context<Self>) {
        if attempt >= 720 {
            // Let the next refresh restart monitoring (Electron re-monitors on load).
            self.live_mut().gog_progress.remove(&id);
            return;
        }
        live::call(
            cx,
            "POST",
            "/sharp-library/gog/progress",
            Some(json!({"productId": id})),
            live::DEFAULT_TIMEOUT,
            move |this, r, cx| {
                let Some(r) = r.filter(is_ok) else {
                    this.live_mut().gog_progress.remove(&id);
                    cx.notify();
                    return;
                };
                let previous = this
                    .live_mut()
                    .gog_progress
                    .get(&id)
                    .copied()
                    .unwrap_or(0.0);
                let percent = r.get("percent").and_then(Value::as_f64).unwrap_or(previous);
                this.live_mut().gog_progress.insert(id.clone(), percent);
                if let Some(game) = r.get("game").cloned() {
                    this.upsert_gog_game(game);
                }
                cx.notify();
                let still = b(&r, "active")
                    || r.get("game")
                        .is_some_and(|g| s(g, "status") == "downloading");
                if !still {
                    this.live_mut().gog_progress.remove(&id);
                    this.request_covers(cx);
                    return;
                }
                cx.spawn(async move |this, cx| {
                    cx.background_executor().timer(MS(2000)).await;
                    let _ = this.update(cx, |this, cx| {
                        this.monitor_gog_progress(id, attempt + 1, cx)
                    });
                })
                .detach();
            },
        );
    }

    pub(super) fn play_gog_game(&mut self, game: Value, cx: &mut Context<Self>) {
        let id = s(&game, "productId").to_owned();
        let title = s(&game, "title").to_owned();
        let engine = self
            .live_mut()
            .gog_engines
            .get(&id)
            .cloned()
            .unwrap_or_else(|| "auto".into());
        self.live_mut().gog_loading.insert(format!("{id}:play"));
        cx.notify();
        live::call(
            cx,
            "POST",
            "/sharp-library/gog/play",
            Some(json!({"productId": id, "engine": engine})),
            MS(90_000),
            move |this, r, cx| {
                this.live_mut().gog_loading.remove(&format!("{id}:play"));
                if let Some(game) = r
                    .as_ref()
                    .filter(|r| is_ok(r))
                    .and_then(|r| r.get("game"))
                    .cloned()
                {
                    this.upsert_gog_game(game);
                    crate::launch_overlay::hint_later(title.clone(), cx);
                    toast::success(cx, t!("{0} launched", title));
                } else {
                    toast::error(
                        cx,
                        error_text(r.as_ref()).unwrap_or_else(|| t!("Failed to launch {0}", title)),
                    );
                }
                cx.notify();
            },
        );
    }

    pub(super) fn stop_gog_game(&mut self, game: Value, cx: &mut Context<Self>) {
        let id = s(&game, "productId").to_owned();
        let title = s(&game, "title").to_owned();
        self.live_mut().gog_loading.insert(format!("{id}:stop"));
        live::call(
            cx,
            "POST",
            "/sharp-library/gog/stop",
            Some(json!({"productId": id})),
            live::DEFAULT_TIMEOUT,
            move |this, r, cx| {
                this.live_mut().gog_loading.remove(&format!("{id}:stop"));
                if let Some(game) = r
                    .as_ref()
                    .filter(|r| is_ok(r))
                    .and_then(|r| r.get("game"))
                    .cloned()
                {
                    this.upsert_gog_game(game);
                    toast::success(cx, t!("{0} stopped", title));
                } else {
                    toast::error(
                        cx,
                        error_text(r.as_ref()).unwrap_or_else(|| t!("Failed to stop {0}", title)),
                    );
                }
                cx.notify();
            },
        );
    }

    pub(super) fn uninstall_gog_game(&mut self, id: String, title: String, cx: &mut Context<Self>) {
        self.live_mut()
            .gog_loading
            .insert(format!("{id}:uninstall"));
        cx.notify();
        live::call(
            cx,
            "POST",
            "/sharp-library/gog/uninstall",
            Some(json!({"productId": id})),
            MS(90_000),
            move |this, r, cx| {
                this.live_mut()
                    .gog_loading
                    .remove(&format!("{id}:uninstall"));
                if let Some(game) = r
                    .as_ref()
                    .filter(|r| is_ok(r))
                    .and_then(|r| r.get("game"))
                    .cloned()
                {
                    this.upsert_gog_game(game);
                    toast::success(cx, t!("{0} uninstalled", title));
                } else {
                    toast::error(
                        cx,
                        error_text(r.as_ref())
                            .unwrap_or_else(|| t!("Failed to uninstall {0}", title)),
                    );
                }
                cx.notify();
            },
        );
    }

    pub(super) fn set_gog_engine(&mut self, id: String, engine: String, cx: &mut Context<Self>) {
        self.live_mut()
            .gog_engines
            .insert(id.clone(), engine.clone());
        if let Some(live) = crate::live::Live::get(cx) {
            let _ = std::fs::write(
                live.home().join("gpui-gog-engines.json"),
                serde_json::to_vec(&self.live_mut().gog_engines).unwrap_or_default(),
            );
        }
        // Stage the route's DLLs beside the game now, like Steam bottles do,
        // instead of waiting for the next launch.
        let installed = self
            .live_mut()
            .gog_games
            .iter()
            .any(|game| s(game, "productId") == id && b(game, "installed"));
        if installed {
            live::call(
                cx,
                "POST",
                "/sharp-library/gog/set-engine",
                Some(json!({"productId": id, "engine": engine})),
                MS(30_000),
                |_, r, cx| {
                    if !r.as_ref().is_some_and(is_ok) {
                        toast::error(
                            cx,
                            error_text(r.as_ref())
                                .unwrap_or_else(|| t!("Could not stage the graphics route").into()),
                        );
                    }
                },
            );
        }
        cx.notify();
    }

    // ─────────────────────────────── GameJolt ───────────────────────────────

    pub(super) fn load_gamejolt(&mut self, cx: &mut Context<Self>, then_sync: bool) {
        live::call(
            cx,
            "GET",
            "/gamejolt",
            None,
            live::DEFAULT_TIMEOUT,
            move |this, r, cx| {
                if let Some(r) = r.filter(is_ok) {
                    let mut games = r
                        .get("games")
                        .and_then(Value::as_array)
                        .cloned()
                        .unwrap_or_default();
                    sort_by_title(&mut games, "name");
                    this.live_mut().gj_games = games;
                    if let Some(storage) = r.get("storage") {
                        this.live_mut().gj_storage = Some(storage.clone());
                    }
                    this.request_covers(cx);
                    this.backfill_gamejolt(cx);
                    cx.notify();
                }
                if then_sync {
                    this.sync_gamejolt(false, cx);
                }
            },
        );
        live::call(
            cx,
            "GET",
            "/gamejolt/storage",
            None,
            live::DEFAULT_TIMEOUT,
            |this, r, cx| {
                if let Some(r) = r.filter(is_ok) {
                    this.live_mut().gj_storage = Some(r);
                    cx.notify();
                }
            },
        );
    }

    /// Games listed before their Game Jolt art and title were known (downloaded before, or from a page the app didn't
    /// see) look themselves up on Game Jolt, each once a launch; the list is read again when one finds its game.
    fn backfill_gamejolt(&mut self, cx: &mut Context<Self>) {
        static TRIED: std::sync::Mutex<Option<HashSet<std::path::PathBuf>>> =
            std::sync::Mutex::new(None);
        let dirs: Vec<std::path::PathBuf> = {
            let mut tried = TRIED.lock().unwrap_or_else(|e| e.into_inner());
            let tried = tried.get_or_insert_with(HashSet::new);
            let Some(live) = self.live.as_ref() else {
                return;
            };
            live.gj_games
                .iter()
                .filter_map(|game| game.get("install_dir").and_then(Value::as_str))
                .map(std::path::PathBuf::from)
                .filter(|dir| !crate::host_actions::gamejolt_has_title(dir))
                .filter(|dir| tried.insert(dir.clone()))
                .collect()
        };
        if dirs.is_empty() {
            return;
        }
        cx.spawn(async move |this, cx| {
            let found = cx
                .background_executor()
                .spawn(async move {
                    dirs.iter()
                        .filter(|dir| crate::host_actions::fetch_gamejolt_art_by_name(dir).is_ok())
                        .count()
                })
                .await;
            if found > 0 {
                let _ = this.update(cx, |this, cx| this.load_gamejolt(cx, false));
            }
        })
        .detach();
    }

    pub(super) fn sync_gamejolt(&mut self, show: bool, cx: &mut Context<Self>) {
        self.live_mut().gj_loading = true;
        cx.notify();
        live::call(
            cx,
            "POST",
            "/gamejolt/sync",
            None,
            live::DEFAULT_TIMEOUT,
            move |this, r, cx| {
                this.live_mut().gj_loading = false;
                let Some(r) = r.filter(is_ok) else {
                    if show {
                        toast::error(cx, t!("Game Jolt scan failed"));
                    }
                    cx.notify();
                    return;
                };
                let mut games = r
                    .get("games")
                    .and_then(Value::as_array)
                    .cloned()
                    .unwrap_or_default();
                sort_by_title(&mut games, "name");
                let count = games.len();
                this.live_mut().gj_games = games;
                if let Some(storage) = r.get("storage") {
                    this.live_mut().gj_storage = Some(storage.clone());
                }
                this.request_covers(cx);
                this.backfill_gamejolt(cx);
                if show {
                    toast::success(
                        cx,
                        if count == 1 {
                            t!("Found 1 Game Jolt game").to_owned()
                        } else {
                            t!("Found {0} Game Jolt games", count)
                        },
                    );
                }
                cx.notify();
            },
        );
    }

    pub(super) fn choose_gamejolt_storage(&mut self, cx: &mut Context<Self>) {
        cx.spawn(async move |this, cx| {
            let Some(folder) = crate::file_picker::Ask::new(
                crate::file_picker::What::Folder,
                t!("Choose the parent folder for Game Jolt games"),
            )
            .one(cx)
            .await
            else {
                return;
            };
            let root = folder.to_string_lossy().into_owned();
            let _ = this.update(cx, move |_, cx| {
                live::call(
                    cx,
                    "POST",
                    "/gamejolt/storage",
                    Some(json!({"rootPath": root})),
                    live::DEFAULT_TIMEOUT,
                    |this, r, cx| {
                        if r.as_ref().is_some_and(is_ok) {
                            this.live_mut().gj_storage = r;
                            if let Some(live) = crate::live::Live::get(cx) {
                                crate::mini_browser::set_gamejolt_download_dir(
                                    crate::host_actions::gamejolt_download_dir(&live.home()),
                                );
                            }
                            this.sync_gamejolt(true, cx);
                        } else {
                            toast::error(
                                cx,
                                error_text(r.as_ref()).unwrap_or_else(|| {
                                    t!("Could not change Game Jolt storage").into()
                                }),
                            );
                        }
                    },
                );
            });
        })
        .detach();
    }

    pub fn reload_gamejolt(&mut self, cx: &mut Context<Self>) {
        if self.live.is_some() {
            self.load_gamejolt(cx, false);
        }
    }

    /// Open the GameJolt store in the native browser (Electron embeds it below the grid).
    fn refresh_gamejolt_running(&mut self, cx: &mut Context<Self>) {
        if !self.guarded("gj-running") {
            return;
        }
        live::call(
            cx,
            "GET",
            "/gamejolt/running",
            None,
            live::DEFAULT_TIMEOUT,
            |this, r, cx| {
                this.release("gj-running");
                let Some(r) = r.filter(is_ok) else { return };
                let next: HashMap<String, u64> = r
                    .get("running")
                    .and_then(Value::as_array)
                    .into_iter()
                    .flatten()
                    .filter_map(|e| {
                        Some((e.get("id")?.as_str()?.to_owned(), e.get("pid")?.as_u64()?))
                    })
                    .collect();
                if next != this.live_mut().gj_running {
                    this.live_mut().gj_running = next;
                    cx.notify();
                }
            },
        );
    }

    pub(super) fn launch_gamejolt(&mut self, game: Value, cx: &mut Context<Self>) {
        let id = s(&game, "id").to_owned();
        let name = s(&game, "name").to_owned();
        let engine = if b(&game, "native") {
            "native".to_owned()
        } else {
            s(&game, "engine").to_owned()
        };
        toast::info(cx, t!("Launching {0}...", name));
        live::call(
            cx,
            "POST",
            "/gamejolt/launch",
            Some(json!({"id": id, "exePath": s(&game, "exe_path"), "engine": engine})),
            live::DEFAULT_TIMEOUT,
            move |this, r, cx| {
                if let Some(pid) = r
                    .as_ref()
                    .filter(|r| is_ok(r))
                    .and_then(|r| r.get("pid"))
                    .and_then(Value::as_u64)
                {
                    this.live_mut().gj_running.insert(id.clone(), pid);
                    crate::launch_overlay::hint_later(name.clone(), cx);
                    toast::success(cx, t!("Launched {0}", name));
                } else {
                    toast::error(
                        cx,
                        error_text(r.as_ref()).unwrap_or_else(|| t!("Failed to launch {0}", name)),
                    );
                }
                cx.notify();
            },
        );
    }

    pub(super) fn stop_gamejolt(&mut self, game: Value, cx: &mut Context<Self>) {
        let id = s(&game, "id").to_owned();
        let name = s(&game, "name").to_owned();
        live::call(
            cx,
            "POST",
            "/gamejolt/stop",
            Some(json!({"id": id})),
            live::DEFAULT_TIMEOUT,
            move |this, r, cx| {
                if r.as_ref().is_some_and(is_ok) {
                    this.live_mut().gj_running.remove(&id);
                } else {
                    toast::error(
                        cx,
                        error_text(r.as_ref()).unwrap_or_else(|| t!("Could not stop {0}", name)),
                    );
                    this.refresh_gamejolt_running(cx);
                }
                cx.notify();
            },
        );
    }

    pub(super) fn uninstall_gamejolt(
        &mut self,
        id: String,
        name: String,
        install_dir: String,
        cx: &mut Context<Self>,
    ) {
        live::call(
            cx,
            "POST",
            "/gamejolt/uninstall",
            Some(json!({"id": id, "installDir": install_dir})),
            live::DEFAULT_TIMEOUT,
            move |this, r, cx| {
                if !r.as_ref().is_some_and(is_ok) {
                    toast::error(
                        cx,
                        error_text(r.as_ref())
                            .unwrap_or_else(|| t!("Could not uninstall {0}", name)),
                    );
                    return;
                }
                this.live_mut().gj_running.remove(&id);
                this.sync_gamejolt(false, cx);
                toast::success(cx, t!("{0} uninstalled", name));
            },
        );
    }

    pub(super) fn set_gamejolt_engine(
        &mut self,
        id: String,
        engine: String,
        cx: &mut Context<Self>,
    ) {
        let previous = {
            let live = self.live_mut();
            let Some(game) = live.gj_games.iter_mut().find(|g| s(g, "id") == id) else {
                return;
            };
            let previous = s(game, "engine").to_owned();
            game["engine"] = json!(engine);
            previous
        };
        cx.notify();
        live::call(
            cx,
            "POST",
            "/gamejolt/engine",
            Some(json!({"id": id, "engine": engine})),
            live::DEFAULT_TIMEOUT,
            move |this, r, cx| {
                if !r.as_ref().is_some_and(is_ok) {
                    if let Some(game) = this
                        .live_mut()
                        .gj_games
                        .iter_mut()
                        .find(|g| s(g, "id") == id)
                    {
                        game["engine"] = json!(previous);
                    }
                    toast::error(
                        cx,
                        error_text(r.as_ref())
                            .unwrap_or_else(|| t!("Could not save Game Jolt launch option").into()),
                    );
                    cx.notify();
                }
            },
        );
    }

    // ─────────────────────────── confirmations ───────────────────────────

    pub(super) fn run_confirm(&mut self, action: SharpConfirm, cx: &mut Context<Self>) {
        self.live_mut().confirm = None;
        match action {
            SharpConfirm::UninstallApp(id, name) => self.uninstall_app(id, name, cx),
            SharpConfirm::DisconnectGog => self.disconnect_gog(cx),
            SharpConfirm::UninstallGameJolt(id, name, dir) => {
                self.uninstall_gamejolt(id, name, dir, cx)
            }
        }
        cx.notify();
    }

    pub(super) fn confirm_copy(action: &SharpConfirm) -> (String, String, &'static str) {
        match action {
            SharpConfirm::UninstallApp(_, name) => {
                (t!("Uninstall {0}?", name), String::new(), t!("Uninstall"))
            }
            SharpConfirm::DisconnectGog => (
                t!("Disconnect GOG?").into(),
                t!("Disconnect GOG and show Login again? Installed games will stay on disk.")
                    .into(),
                t!("Disconnect"),
            ),
            SharpConfirm::UninstallGameJolt(_, name, _) => (
                t!("Uninstall {0}?", name),
                t!("This removes its Game Jolt folder and cannot be undone.").into(),
                t!("Uninstall"),
            ),
        }
    }

    /// Header Refresh/Sync (`refreshCurrentSource` / `syncGameJolt`).
    pub(super) fn refresh_current_source(&mut self, cx: &mut Context<Self>) {
        match self.state.source {
            SharpSource::GameJolt => self.sync_gamejolt(true, cx),
            SharpSource::Gog => {
                if self
                    .live_mut()
                    .gog_status
                    .as_ref()
                    .is_some_and(|s| b(s, "authenticated"))
                {
                    self.sync_gog(cx);
                } else {
                    self.refresh_gog(cx);
                    toast::success(cx, t!("GOG status refreshed"));
                }
            }
            _ => {
                self.load(cx);
                toast::success(cx, t!("Windows Programs refreshed"));
            }
        }
    }
}

#[cfg(test)]
mod engine_lane_tests {
    use super::{STORE_AUTO_LANE, engine_lane, engine_options};

    #[test]
    fn x86_64_pages_offer_the_runtime_lanes_and_map_saved_routes_onto_them() {
        let ids: Vec<String> = engine_options().into_iter().map(|(id, _)| id).collect();
        assert_eq!(ids, ["d3dmetal", "dxmt", "vkd3d", "wine_bare"]);
        assert_eq!(engine_lane("auto", STORE_AUTO_LANE), "dxmt");
        assert_eq!(engine_lane("", "wine_bare"), "wine_bare");
        for (saved, lane) in [
            ("d3d9", "vkd3d"),
            ("dxvk", "vkd3d"),
            ("dxmt_32", "dxmt"),
            ("m13", "d3dmetal"),
        ] {
            assert_eq!(engine_lane(saved, STORE_AUTO_LANE), lane, "{saved}");
        }
    }
}
