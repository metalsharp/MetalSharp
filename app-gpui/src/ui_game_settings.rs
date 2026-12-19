//! A game's settings, opened from its hero's gear: the same panel for every library (Steam, GOG, Epic Games,
//! Battle.net, Ubisoft, Rockstar and Windows programs), laid out like Settings with a tab per group. A game on
//! the MetalVR route gets its headset and the settings VR keeps instead.
use super::*;
use serde_json::json;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) enum GameSettingsTab {
    Graphics,
    Runtime,
    Advanced,
    Presentation,
    Storage,
    Headset,
    Uninstall,
}

/// The sizes of a game's virtual desktop to pick from; any other is typed in (`custom_resolution_rows`).
pub(super) const RESOLUTIONS: [(&str, &str); 5] = [
    (tn!("Game default"), "default"),
    ("720p", "1280x720"),
    ("1080p", "1920x1080"),
    ("1440p", "2560x1440"),
    ("4K", "3840x2160"),
];

/// Game Settings > Runtime > Wine tools: what each button says, and the tool's name for `POST /game-tuning/tool`.
const WINE_TOOLS: [(&str, &str); 7] = [
    (tn!("Run a program…"), "run"),
    (tn!("Wine configuration"), "winecfg"),
    (tn!("Registry editor"), "regedit"),
    (tn!("Task manager"), "taskmgr"),
    (tn!("Command prompt"), "cmd"),
    (tn!("Control panel"), "control"),
    (tn!("Installed programs"), "uninstaller"),
];

impl GameSettingsTab {
    fn label(self) -> &'static str {
        match self {
            Self::Graphics => t!("Graphics"),
            Self::Runtime => t!("Runtime"),
            Self::Advanced => t!("Advanced"),
            Self::Presentation => t!("Presentation"),
            Self::Storage => t!("Storage"),
            Self::Headset => t!("Headset"),
            Self::Uninstall => t!("Uninstall"),
        }
    }

    fn description(self, vr: bool) -> &'static str {
        match self {
            Self::Graphics if vr => {
                t!("What the game keeps on MetalVR: synchronization, MetalFX and the Metal HUD.")
            }
            Self::Graphics => {
                t!(
                    "Synchronization, upscaling, the drivers the game's graphics run on, and Mullion's switches."
                )
            }
            Self::Runtime => {
                t!(
                    "The Metal HUD, which executable starts, the Steam emulator, Easy Anti-Cheat and controllers."
                )
            }
            Self::Advanced => {
                t!(
                    "The game's own environment, DLL overrides, Windows version, CPU cores and priority."
                )
            }
            Self::Presentation => {
                t!("How the game is shown: its name, window, resolution, frame rate and Retina.")
            }
            Self::Storage => {
                t!("The shader caches this game has made on this Mac, one for each graphics route.")
            }
            Self::Headset => t!("The headset MetalVR streams this game to, and its setup."),
            Self::Uninstall => {
                t!("Remove the game from this Mac, or a Windows program from the library.")
            }
        }
    }
}

/// The Metal HUD's metrics (MTL_HUD_ELEMENTS), as Apple's "Customizing Metal Performance HUD" names them.
const HUD_METRICS: [(&str, &str); 20] = [
    ("fps", tn!("FPS")),
    ("fpsgraph", tn!("FPS graph")),
    ("frameinterval", tn!("Frame interval")),
    ("frameintervalgraph", tn!("Frame interval graph")),
    ("frameintervalhistogram", tn!("Frame interval histogram")),
    ("presentdelay", tn!("Present delay")),
    ("gputime", tn!("GPU time")),
    ("gputimeline", tn!("GPU timeline")),
    ("metalcpu", tn!("Command buffers")),
    ("toplabeledcommandbuffers", tn!("Top command buffers")),
    ("toplabeledencoders", tn!("Top encoders")),
    ("shaders", tn!("Shader compiler")),
    ("memory", tn!("Memory")),
    ("thermal", tn!("Thermal state")),
    ("disk", tn!("Disk")),
    ("framenumber", tn!("Frame number")),
    ("device", tn!("Device")),
    ("rosetta", "Rosetta"),
    ("layersize", tn!("Layer size")),
    ("layerscale", tn!("Layer scale")),
];

/// The graphics routes whose shader caches Game Settings > Storage removes, in the graphics menu's order: the lane
/// (`/cache/game-size`), its name and what it keeps for a game.
pub(super) const GAME_CACHE_LANES: [(&str, &str, &str); 4] = [
    (
        "d3dmetal",
        "D3DMetal",
        tn!("Shaders Apple's D3DMetal has converted for this game."),
    ),
    (
        "dxmt",
        "Mullion",
        tn!("Shaders and pipelines Mullion has built for this game."),
    ),
    (
        "vkd3d",
        "VKD3D / DXVK",
        tn!("What VKD3D-Proton, DXVK and MoltenVK keep for this game."),
    ),
    (
        "wine_bare",
        "OpenGL",
        tn!("Pipelines WineMetalGL has compiled for this game."),
    ),
];

/// The macOS major version (26 for macOS 26), or 0 when it can't be read.
pub(super) fn macos_major() -> u32 {
    static MAJOR: std::sync::OnceLock<u32> = std::sync::OnceLock::new();
    *MAJOR.get_or_init(|| {
        let mut buffer = [0u8; 32];
        let mut length = buffer.len();
        let name = c"kern.osproductversion";
        // SAFETY: sysctlbyname writes at most `length` bytes into `buffer` and updates `length`.
        let status = unsafe {
            libc::sysctlbyname(
                name.as_ptr(),
                buffer.as_mut_ptr().cast(),
                &mut length,
                std::ptr::null_mut(),
                0,
            )
        };
        if status != 0 {
            return 0;
        }
        std::str::from_utf8(&buffer[..length.saturating_sub(1)])
            .ok()
            .and_then(|version| version.split('.').next())
            .and_then(|major| major.parse().ok())
            .unwrap_or(0)
    })
}

impl MetalSharpApp {
    /// The selected game's folders on the Mac: its own, and its executable's
    fn game_folders(&self) -> Vec<std::path::PathBuf> {
        let Some(game) = self.games.get(self.selected_game) else {
            return Vec::new();
        };
        let mut folders: Vec<std::path::PathBuf> = Vec::new();
        if let Some(dir) = game.game_dir.as_deref().filter(|dir| dir.starts_with('/')) {
            folders.push(dir.into());
        }
        if let Some(parent) = game
            .executable_path
            .as_deref()
            .filter(|exe| exe.starts_with('/'))
            .and_then(|exe| std::path::Path::new(exe).parent())
            && !folders.iter().any(|folder| folder == parent)
        {
            folders.push(parent.to_path_buf());
        }
        folders.retain(|folder| folder.is_dir());
        folders
    }

    fn open_game_folder(&mut self, cx: &mut Context<Self>) {
        match self.game_folders().first() {
            Some(folder) => {
                let _ = std::process::Command::new("/usr/bin/open")
                    .arg(folder)
                    .status();
            }
            None => crate::toast::error(cx, t!("MetalSharp does not know this game's folder.")),
        }
    }

    /// Game Settings > Advanced > Wine tools: opens one of Wine's tools in the prefix the game last started in.
    fn open_wine_tool(&mut self, tool: &'static str, cx: &mut Context<Self>) {
        if !self.live.enabled {
            crate::toast::info(
                cx,
                t!("Wine's tools open for installed games, not in the preview."),
            );
            return;
        }
        let Some((provider, id)) = self.live.tuning.key.clone() else {
            return;
        };
        if tool == "run" {
            // A program of the user's own: a mod manager, a trainer, a configuration tool.
            cx.spawn(async move |this, cx| {
                let Some(file) = crate::file_picker::Ask::new(
                    crate::file_picker::What::File,
                    t!("Choose a Windows program to run"),
                )
                .files(t!("Windows program"), &["exe", "msi", "bat", "cmd"])
                .one(cx)
                .await
                else {
                    return;
                };
                let path = file.to_string_lossy().into_owned();
                let _ = this.update(cx, move |this, cx| {
                    this.start_wine_tool(
                        json!({"provider": provider, "id": id, "tool": "run", "path": path}),
                        cx,
                    )
                });
            })
            .detach();
            return;
        }
        self.start_wine_tool(json!({"provider": provider, "id": id, "tool": tool}), cx);
    }

    fn start_wine_tool(&mut self, body: serde_json::Value, cx: &mut Context<Self>) {
        crate::toast::info(cx, t!("Opening…"));
        crate::live::call(
            cx,
            "POST",
            "/game-tuning/tool",
            Some(body),
            crate::live::DEFAULT_TIMEOUT,
            move |_, result, cx| {
                if !result.as_ref().is_some_and(crate::live::is_ok) {
                    let detail = crate::live::error_text(result.as_ref())
                        .unwrap_or_else(|| t!("the backend did not answer").to_owned());
                    crate::toast::error(cx, t!("Could not open the tool: {0}", detail));
                }
            },
        );
    }

    /// Game Settings > Advanced > Mod loader: has the game load the mod loaders that are in its folder.
    fn use_mod_loader(&mut self, cx: &mut Context<Self>) {
        let folders = self.game_folders();
        if folders.is_empty() {
            crate::toast::error(cx, t!("MetalSharp does not know this game's folder."));
            return;
        }
        let found = crate::mod_loader::detect(&folders);
        if found.is_empty() {
            crate::toast::info(
                cx,
                t!(
                    "No mod loader found in the game's folder. Put one there and press Mod loader again."
                ),
            );
            return;
        }
        let names: Vec<&str> = found.iter().map(|found| found.name).collect();
        let names = names.join(", ");
        if let Some(launcher) = found.iter().find_map(|found| found.launcher.clone()) {
            crate::toast::info(
                cx,
                t!(
                    "{0} starts the game itself: choose {1} under Runtime > Launch executable.",
                    names,
                    launcher
                ),
            );
        }
        match crate::mod_loader::overrides(&self.live.tuning.dll_overrides, &found) {
            Some(overrides) => {
                self.save_game_tuning(
                    json!({"dllOverrides": overrides}),
                    Some(tn!("mod loader turned on (it applies at its next start)")),
                    cx,
                );
            }
            None if found.iter().any(|found| !found.dlls.is_empty()) => {
                crate::toast::success(cx, t!("{0} is already turned on for this game.", names));
            }
            None => {}
        }
    }

    /// The tabs of the selected game's settings, with Uninstall last for a game that can leave MetalSharp.
    fn game_settings_tabs(&self) -> &'static [GameSettingsTab] {
        let uninstall = self
            .games
            .get(self.selected_game)
            .is_some_and(|game| self.can_uninstall(game));
        match (self.live.selected_pipeline == "metalvr", uninstall) {
            (true, false) => &[
                GameSettingsTab::Headset,
                GameSettingsTab::Graphics,
                GameSettingsTab::Storage,
            ],
            (true, true) => &[
                GameSettingsTab::Headset,
                GameSettingsTab::Graphics,
                GameSettingsTab::Storage,
                GameSettingsTab::Uninstall,
            ],
            (false, false) => &[
                GameSettingsTab::Graphics,
                GameSettingsTab::Runtime,
                GameSettingsTab::Advanced,
                GameSettingsTab::Presentation,
                GameSettingsTab::Storage,
            ],
            (false, true) => &[
                GameSettingsTab::Graphics,
                GameSettingsTab::Runtime,
                GameSettingsTab::Advanced,
                GameSettingsTab::Presentation,
                GameSettingsTab::Storage,
                GameSettingsTab::Uninstall,
            ],
        }
    }

    /// The selected game's settings, centered over the window: the close button, Escape or a click around the
    /// panel closes it.
    pub(super) fn render_game_settings_overlay(
        &self,
        viewport: gpui::Size<gpui::Pixels>,
        cx: &mut Context<Self>,
    ) -> Option<gpui::Stateful<gpui::Div>> {
        if !self.game_settings_open {
            return None;
        }
        let game = self.games.get(self.selected_game)?.clone();
        let p = self.theme.page_palette();
        let width = (f32::from(viewport.width) - 48.0).clamp(300.0, 900.0);
        let height = (f32::from(viewport.height) - 48.0).clamp(260.0, 660.0);
        let sidebar = width >= 660.0;
        let narrow = width < 540.0;
        let vr = self.live.selected_pipeline == "metalvr";
        let tabs = self.game_settings_tabs();
        let tab = if tabs.contains(&self.game_settings_tab) {
            self.game_settings_tab
        } else {
            tabs[0]
        };
        let rows = match tab {
            GameSettingsTab::Graphics => self.graphics_rows(&game, vr, narrow, cx),
            GameSettingsTab::Runtime => self.runtime_rows(&game, narrow, cx),
            GameSettingsTab::Advanced => self.advanced_rows(&game, narrow, cx),
            GameSettingsTab::Presentation => self.presentation_rows(&game, narrow, cx),
            GameSettingsTab::Storage => self.storage_rows(&game, narrow, cx),
            GameSettingsTab::Headset => self.headset_rows(narrow, cx),
            GameSettingsTab::Uninstall => self.uninstall_rows(&game, narrow, cx),
        };

        let mut navigation = div()
            .flex_none()
            .flex()
            .gap(px(5.0))
            .p(px(12.0))
            .bg(rgba((p.hover << 8) | 0x38))
            .when(sidebar, |d| d.w(px(184.0)).h_full().flex_col().border_r_1())
            .when(!sidebar, |d| d.w_full().flex_wrap().border_b_1())
            .border_color(rgba((p.control_text << 8) | 0x12));
        for (index, item) in tabs.iter().copied().enumerate() {
            navigation = navigation.child(
                p.nav_item(("game-settings-tab", index), item.label(), item == tab)
                    .on_press_tab(
                        item == tab,
                        cx.listener(move |this, _, _, cx| {
                            this.game_settings_tab = item;
                            this.hud_metrics_open = false;
                            if item == GameSettingsTab::Storage {
                                this.load_game_caches(cx);
                            }
                            this.game_settings_scroll
                                .set_offset(gpui::point(px(0.0), px(0.0)));
                            cx.notify();
                        }),
                    ),
            );
        }

        let content = div()
            .w_full()
            .max_w(px(680.0))
            .mx_auto()
            .flex()
            .flex_col()
            .child(
                div()
                    .mb(px(6.0))
                    .child(
                        div()
                            .text_size(px(22.0))
                            .font_weight(FontWeight::SEMIBOLD)
                            .child(tab.label()),
                    )
                    .child(
                        div()
                            .mt(px(6.0))
                            .text_size(px(13.0))
                            .line_height(px(20.0))
                            .text_color(rgba((p.control_text << 8) | 0xa8))
                            .child(tab.description(vr)),
                    ),
            )
            .children(rows)
            // the Storage and Uninstall tabs change nothing about how the game starts
            .children(
                (!matches!(tab, GameSettingsTab::Storage | GameSettingsTab::Uninstall)).then(
                    || {
                        div()
                            .pt(px(14.0))
                            .text_size(px(12.0))
                            .text_color(rgba((p.control_text << 8) | 0x80))
                            .child(t!("Changes apply when the game next starts."))
                    },
                ),
            );
        let scroller = div()
            .relative()
            .flex_1()
            .min_w_0()
            .min_h_0()
            .flex()
            .child(
                div()
                    .id("game-settings-scroll")
                    .flex_1()
                    .min_w_0()
                    .min_h_0()
                    .scrolls_with(&self.game_settings_scroll)
                    .on_scroll_wheel(crate::scrollbar::refresh_on_scroll)
                    .px(px(if narrow { 16.0 } else { 26.0 }))
                    .py(px(20.0))
                    .child(crate::motion::appear(
                        content,
                        ("game-settings-tab-in", tab as usize),
                        6.0,
                        self.low_performance,
                    )),
            )
            .children(crate::scrollbar::vertical(
                "game-settings-scrollbar",
                &self.game_settings_scroll,
                (p.control_text << 8) | 0x66,
            ));
        let header = div()
            .flex_none()
            .flex()
            .items_center()
            .justify_between()
            .gap(px(16.))
            .px(px(24.0))
            .pt(px(20.0))
            .pb(px(18.0))
            .border_b_1()
            .border_color(rgba(p.control_border))
            .bg(rgba((p.hover << 8) | 0x66))
            .child(
                div()
                    .min_w_0()
                    .flex()
                    .flex_col()
                    .gap(px(4.))
                    .child(
                        div()
                            .text_color(rgba((p.control_text << 8) | 0x99))
                            .text_size(px(10.0))
                            .font_weight(FontWeight::SEMIBOLD)
                            .child(if vr {
                                t!("GAME SETTINGS · METALVR")
                            } else {
                                t!("GAME SETTINGS")
                            }),
                    )
                    .child(
                        div()
                            .font_family("Rethink Sans")
                            .text_size(px(24.))
                            .font_weight(FontWeight::SEMIBOLD)
                            .line_height(px(28.0))
                            .truncate()
                            .child(game.name.clone()),
                    ),
            )
            .child(
                p.button("close-game-settings", "", false)
                    .size(px(36.0))
                    .px(px(0.0))
                    .child(crate::ui::control_icon(
                        "icon-close.svg",
                        18.0,
                        p.control_text,
                    ))
                    .on_press(cx.listener(|this, _, _, cx| {
                        this.game_settings_open = false;
                        cx.notify();
                    })),
            );
        let panel = div()
            .id("game-settings-popover")
            .pad_panel_closed_by(cx.listener(|this, _, _, cx| {
                this.game_settings_open = false;
                cx.notify();
            }))
            .on_click(|_, _, cx| cx.stop_propagation())
            .flex()
            .flex_col()
            .w(px(width))
            .h(px(height))
            .rounded(px(18.0))
            .border_1()
            .border_color(p.panel_border())
            .bg(p.panel_bg())
            .when(p.glass, |panel| {
                panel.relative().child(crate::liquid_glass::mark(
                    "game-settings-glass",
                    crate::liquid_glass::Glass::Sheet,
                    18.0,
                ))
            })
            .text_color(rgb(p.control_text))
            .overflow_hidden()
            .shadow(vec![gpui::BoxShadow {
                color: rgba(0x0000008c).into(),
                offset: gpui::point(px(0.), px(22.)),
                blur_radius: px(55.),
                spread_radius: px(0.),
            }])
            .child(header)
            .child(
                div()
                    .flex_1()
                    .min_h_0()
                    .flex()
                    .when(!sidebar, |d| d.flex_col())
                    .child(navigation)
                    .child(scroller),
            );
        Some(
            div()
                .id("game-settings-overlay")
                .absolute()
                .top(px(0.0))
                .left(px(0.0))
                .size_full()
                .flex()
                .items_center()
                .justify_center()
                .occlude()
                .bg(p.scrim())
                .on_click(cx.listener(|this, _, _, cx| {
                    this.game_settings_open = false;
                    cx.notify();
                }))
                .child(crate::motion::appear(
                    panel,
                    "game-settings-in",
                    12.0,
                    self.low_performance,
                )),
        )
    }

    /// Choices for one setting: (label, value) pairs, the current value, and what a click on one does. A label is
    /// English (`tn!`) and shown in the chosen language.
    fn choices(
        &self,
        id: &'static str,
        options: &[(&'static str, &'static str)],
        current: &str,
        enabled: bool,
        cx: &mut Context<Self>,
        on_pick: impl Fn(&mut Self, &'static str, &mut Context<Self>) + Clone + 'static,
    ) -> gpui::Div {
        let p = self.theme.page_palette();
        let mut row = div()
            .flex()
            .flex_wrap()
            .justify_end()
            .gap(px(6.0))
            .opacity(if enabled { 1.0 } else { 0.5 });
        for (index, (label, value)) in options.iter().copied().enumerate() {
            let active = current == value;
            let pick = on_pick.clone();
            row = row.child(
                p.choice((id, index), crate::i18n::text(label), active)
                    .on_press(cx.listener(move |this, _, _, cx| {
                        if enabled && !active {
                            pick(this, value, cx);
                        }
                    })),
            );
        }
        row
    }

    /// A text field (an input entity) with a button that saves it.
    fn field_with_button(
        &self,
        id: &'static str,
        input: &gpui::Entity<crate::search_input::SearchInput>,
        button: impl IntoElement,
        cx: &mut Context<Self>,
    ) -> gpui::Div {
        let p = self.theme.page_palette();
        let theme = self.theme;
        input.update(cx, |input, _| {
            input.text_color = theme.control_text();
            input.placeholder_color = if theme == PreviewTheme::Light {
                0x7a7a7a
            } else {
                0x6f7778
            };
        });
        let focus_input = input.clone();
        div()
            .w_full()
            .flex()
            .items_center()
            .gap(px(8.0))
            .child(
                div()
                    .id(id)
                    .flex_1()
                    .min_w_0()
                    .h(px(34.0))
                    .px(px(10.0))
                    .overflow_hidden()
                    .flex()
                    .items_center()
                    .rounded(px(8.0))
                    .border_1()
                    .border_color(rgba(p.control_border))
                    .bg(rgb(theme.page_bg_raised()))
                    .cursor(gpui::CursorStyle::IBeam)
                    .on_press(move |_, window, cx| {
                        window.focus(&focus_input.read(cx).focus_handle(cx));
                    })
                    .child(div().flex_1().min_w_0().child(input.clone())),
            )
            .child(button)
    }

    /// A switch that is one of the game's own environment variables, as a row of its own.
    fn tuning_switch_row(
        &self,
        switch: &'static crate::mullion_switches::Switch,
        saved: &'static str,
        narrow: bool,
        cx: &mut Context<Self>,
    ) -> gpui::Div {
        let p = self.theme.page_palette();
        let tuning = &self.live.tuning;
        let enabled = tuning.loaded && !tuning.busy;
        let on = switch.is_on(&tuning.env);
        p.setting_row(
            switch.title,
            crate::i18n::text(switch.hint),
            p.switch(switch.id, on)
                .debug_selector(|| switch.id.into())
                .opacity(if enabled { 1.0 } else { 0.5 })
                .on_press(cx.listener(move |this, _, _, cx| {
                    let env = switch.turned(&this.live.tuning.env, !on);
                    this.save_game_tuning(json!({"env": env}), Some(crate::i18n::text(saved)), cx)
                })),
            narrow,
        )
    }

    fn graphics_rows(
        &self,
        game: &LibGame,
        vr: bool,
        narrow: bool,
        cx: &mut Context<Self>,
    ) -> Vec<gpui::Div> {
        let p = self.theme.page_palette();
        let mut rows = Vec::new();
        let msync = self.live.msync;
        rows.push(p.setting_row(
            "msync",
            t!("Shared-memory synchronization, faster than Wine's own in most games. For every game."),
            p.switch("game-setting-msync", msync)
                .on_press(cx.listener(move |this, _, _, cx| this.set_msync(!msync, cx))),
            narrow,
        ));
        rows.push(p.setting_row(
            "MetalFX",
            t!("Renders below the display and upscales with MetalFX: the factor divides the resolution the game \
             is shown. For every game."),
            self.choices(
                "game-setting-metalfx",
                &[("1.5×", "1.5"), ("1.75×", "1.75"), ("2×", "2.0"), (tn!("Off"), "off")],
                self.live.metal_fx_mode,
                true,
                cx,
                |this, mode, cx| this.set_metal_fx(mode, cx),
            ),
            narrow,
        ));
        if vr {
            rows.extend(self.metal_hud_rows(narrow, cx));
            return rows;
        }
        // Rosetta's x87 sidecar; the FEX build runs x87 code with FEX.
        if !crate::variant::is_fex() {
            let x87 = self.live.x87;
            rows.push(p.setting_row(
                t!("x87 acceleration"),
                t!("Rosetta's x87 sidecar, which speeds up old x87 floating point. For every game."),
                p.switch("game-setting-x87", x87)
                    .on_press(cx.listener(move |this, _, _, cx| this.set_x87(!x87, cx))),
                narrow,
            ));
        }
        if crate::variant::is_fex() {
            let ray_tracing = self.live.ray_tracing;
            rows.push(p.setting_row(
                t!("MoltenVK ray tracing"),
                t!("MoltenVK's ray tracing pipelines on the VKD3D-Proton lane: DXR 1.1 and feature level 12_2. \
                 MoltenVK calls them experimental. For every game."),
                p.switch("game-setting-ray-tracing", ray_tracing).on_press(cx.listener(
                    move |this, _, _, cx| this.set_ray_tracing(!ray_tracing, cx),
                )),
                narrow,
            ));
        }
        let tuning = &self.live.tuning;
        let tunable = self.tunable(game);
        let enabled = tunable && tuning.loaded && !tuning.busy;
        if tunable && crate::variant::crossarchitecture_available() {
            rows.push(self.tuning_switch_row(
                &crate::mullion_switches::CROSSARCHITECTURE,
                tn!("CrossArchitecture setting saved (it applies at the game's next start)"),
                narrow,
                cx,
            ));
        }
        // Remix runs on MetalSharp Wine itself; LinuxHost's engine has not been tried with it
        if tunable && !crate::variant::is_linuxhost() {
            rows.push(self.tuning_switch_row(
                &crate::mullion_switches::RTX_REMIX,
                tn!("RTX Remix setting saved (it applies at the game's next start)"),
                narrow,
                cx,
            ));
        }
        if tunable && crate::variant::d3dmetal_cache_available() {
            let native = crate::variant::d3dmetal_cache_native_available();
            let choices = &crate::mullion_switches::D3DMETAL_CACHE_CHOICES;
            rows.push(p.setting_row(
                t!("D3DMetal cache"),
                if native {
                    t!("For stutter that comes back at every launch. Pipelines keeps the pipelines the game compiled, \
                     up to 10 GB. Metal 8 GB gives Metal's own shader cache 8 GB instead of 1, for large games. \
                     Experimental, and only on the D3DMetal route. This game only.")
                } else {
                    t!("For stutter that comes back at every launch. Pipelines keeps the pipelines the game compiled, \
                     up to 10 GB. Experimental, and only on the D3DMetal route. This game only.")
                },
                self.choices(
                    "game-setting-d3dmetal-cache",
                    &choices[..if native { 3 } else { 2 }],
                    crate::mullion_switches::d3dmetal_cache(&tuning.env),
                    enabled,
                    cx,
                    |this, choice, cx| {
                        let env = crate::mullion_switches::with_d3dmetal_cache(
                            &this.live.tuning.env,
                            choice,
                        );
                        this.save_game_tuning(
                            json!({"env": env}),
                            Some(t!(
                                "D3DMetal cache setting saved (it applies at the game's next start)"
                            )),
                            cx,
                        )
                    },
                ),
                narrow,
            ));
        }
        if tunable && crate::variant::metal_reflex_available() {
            rows.push(p.setting_row(
                t!("Metal Reflex"),
                t!("Low input latency on MetalVulkan (DXVK, VKD3D-Proton and Vulkan games): each frame starts just                  late enough that it does not wait behind the one the GPU is drawing. Game leaves it to the game's                  own NVIDIA Reflex setting, On paces every game, Boost also asks macOS for exact timers and the                  fastest scheduling. This game only."),
                self.choices(
                    "game-setting-metal-reflex",
                    &crate::mullion_switches::METAL_REFLEX_CHOICES,
                    crate::mullion_switches::metal_reflex(&tuning.env),
                    enabled,
                    cx,
                    |this, choice, cx| {
                        let env = crate::mullion_switches::with_metal_reflex(
                            &this.live.tuning.env,
                            choice,
                        );
                        this.save_game_tuning(
                            json!({"env": env}),
                            Some(t!(
                                "Metal Reflex setting saved (it applies at the game's next start)"
                            )),
                            cx,
                        )
                    },
                ),
                narrow,
            ));
        }
        rows.push(p.setting_row(
            t!("OpenGL renderer"),
            if tunable {
                t!("WineMetalGL runs OpenGL on Metal directly. Zink is Mesa's OpenGL on Vulkan, for games \
                 WineMetalGL doesn't draw right. This game only.")
            } else {
                t!("Install the game to choose its renderers.")
            },
            self.choices(
                "game-setting-opengl",
                &[("WineMetalGL", "winemetalgl"), ("Zink", "zink")],
                &tuning.opengl_renderer,
                enabled,
                cx,
                |this, value, cx| {
                    this.save_game_tuning(json!({"openglRenderer": value}), None, cx)
                },
            ),
            narrow,
        ));
        let kosmickrisp = macos_major() >= 26;
        rows.push(p.setting_row(
            t!("Vulkan renderer"),
            if !kosmickrisp {
                t!("MoltenVK. KosmicKrisp, Mesa's Vulkan on Metal, needs macOS 26 or later.")
            } else if tunable {
                t!("MoltenVK, or KosmicKrisp: Mesa's Vulkan driver on Metal, for Vulkan games and Zink. This \
                 game only.")
            } else {
                t!("Install the game to choose its renderers.")
            },
            self.choices(
                "game-setting-vulkan",
                &[("MoltenVK", "moltenvk"), ("KosmicKrisp", "kosmickrisp")],
                &tuning.vulkan_renderer,
                enabled && kosmickrisp,
                cx,
                |this, value, cx| {
                    this.save_game_tuning(json!({"vulkanRenderer": value}), None, cx)
                },
            ),
            narrow,
        ));
        if tunable {
            rows.push(p.setting_row(
            "Mullion",
            t!("For Direct3D 10, 11 and 12 on the Mullion route. Each switch is a variable in Advanced's environment \
             variables. This game only."),
            div(),
            narrow,
        ));
            for (index, switch) in crate::mullion_switches::SWITCHES.iter().enumerate() {
                let on = switch.is_on(&tuning.env);
                rows.push(
                    p.setting_row(
                        crate::i18n::text(switch.title),
                        crate::i18n::text(switch.hint),
                        p.switch(switch.id, on)
                            .debug_selector(|| switch.id.into())
                            .opacity(if enabled { 1.0 } else { 0.5 })
                            .on_press(cx.listener(move |this, _, _, cx| {
                                let switch = &crate::mullion_switches::SWITCHES[index];
                                let env = switch.turned(&this.live.tuning.env, !on);
                                this.save_game_tuning(
                                    json!({"env": env}),
                                    Some(t!(
                                        "Mullion setting saved (it applies at its next start)"
                                    )),
                                    cx,
                                )
                            })),
                        narrow,
                    ),
                );
            }
        }
        rows
    }

    /// Whether the game has its own settings (`/game-tuning`): an installed Windows game.
    pub(super) fn tunable(&self, game: &LibGame) -> bool {
        game.installed
            && !game.needs_install
            && !game.has_native_build
            && game.tuning_key().is_some()
    }

    /// The Metal HUD switch, with the metrics it shows in a list under it.
    fn metal_hud_rows(&self, narrow: bool, cx: &mut Context<Self>) -> Vec<gpui::Div> {
        let p = self.theme.page_palette();
        let metal_hud = self.live.metal_hud;
        let open = self.hud_metrics_open;
        let chosen = &self.live.metal_hud_elements;
        let summary = if chosen.is_empty() {
            t!("Metrics: HUD default").to_string()
        } else {
            t!("Metrics: {0}", chosen.len())
        };
        let control =
            div()
                .flex()
                .items_center()
                .gap(px(8.0))
                .child(
                    p.choice(
                        "game-setting-hud-metrics",
                        format!("{summary} {}", if open { "▴" } else { "▾" }),
                        open,
                    )
                    .on_press(cx.listener(|this, _, _, cx| {
                        this.hud_metrics_open = !this.hud_metrics_open;
                        cx.notify();
                    })),
                )
                .child(p.switch("game-setting-metal-hud", metal_hud).on_press(
                    cx.listener(move |this, _, _, cx| this.set_metal_hud(!metal_hud, cx)),
                ));
        let mut rows = vec![p.setting_row(
            "Metal HUD",
            t!("Apple's Metal performance HUD over the game, with the metrics chosen under Metrics. For every game."),
            control,
            narrow,
        )];
        if open {
            let mut list = div()
                .w_full()
                .flex()
                .flex_wrap()
                .gap(px(6.0))
                .py(px(12.0))
                .border_b_1()
                .border_color(rgba((p.control_border & 0xffffff00) | 0x22));
            for (index, (element, label)) in HUD_METRICS.into_iter().enumerate() {
                let on = chosen.iter().any(|name| name == element);
                list =
                    list.child(
                        p.choice(
                            ("game-setting-hud-metric", index),
                            format!(
                                "{} {}",
                                if on { "✓" } else { "+" },
                                crate::i18n::text(label)
                            ),
                            on,
                        )
                        .on_press(cx.listener(move |this, _, _, cx| {
                            this.toggle_metal_hud_element(element, cx)
                        })),
                    );
            }
            rows.push(
                div()
                    .w_full()
                    .flex()
                    .flex_col()
                    .child(
                        div()
                            .pt(px(10.0))
                            .text_size(px(12.0))
                            .text_color(rgba((p.control_text << 8) | 0x99))
                            .child(t!("None chosen shows the HUD's own selection.")),
                    )
                    .child(list),
            );
        }
        rows
    }

    fn runtime_rows(&self, game: &LibGame, narrow: bool, cx: &mut Context<Self>) -> Vec<gpui::Div> {
        let p = self.theme.page_palette();
        let mut rows = self.metal_hud_rows(narrow, cx);
        // A Game Jolt game that is a Mac app has no Windows program to choose (it has no engines either).
        let mac_app =
            game.source.as_deref() == Some("gamejolt") && game.deck_engine_options.is_none();
        if game.installed && !game.needs_install && !game.has_native_build && !mac_app {
            // Windows programs and Game Jolt games start the executable the Sharp Library has for them.
            let executable_name = game
                .executable_path
                .as_deref()
                .or(game.launched_executable.as_deref())
                .filter(|path| !path.is_empty())
                .and_then(|path| path.rsplit(['/', '\\']).next());
            rows.push(
                p.setting_row(
                    t!("Launch executable"),
                    match executable_name {
                        Some(name) => t!("The program MetalSharp starts for this game: {0}.", name),
                        None => t!(
                            "The program MetalSharp starts for this game: Automatically detected."
                        )
                        .to_owned(),
                    },
                    p.button("choose-game-executable", t!("Choose EXE"), false)
                        .on_press(
                            cx.listener(|this, _, _, cx| this.choose_featured_executable(cx)),
                        ),
                    narrow,
                ),
            );
        }
        // Goldberg stands in for a Steam app; a non-Steam shortcut has none.
        if game.page() == LibraryPage::Steam && !game.is_shortcut() {
            let active = self.live.steam_emu_active;
            let enabled = game.installed && !self.live.steam_emu_busy;
            rows.push(p.setting_row(
                t!("Steam emulator"),
                t!("Goldberg's Steam API in the game's folder, so it starts without the Steam client. This game only."),
                p.switch("game-setting-steam-emu", active)
                    .opacity(if enabled { 1.0 } else { 0.5 })
                    .on_press(cx.listener(move |this, _, _, cx| {
                        if enabled {
                            this.set_steam_emu(!active, cx)
                        }
                    })),
                narrow,
            ));
        }
        // Easy Anti-Cheat's Linux support, on MetalSharp Wine's Linux engine: the FEX runtime, with a MetalSharp Wine
        // that carries the engine.
        if crate::variant::is_fex()
            && crate::variant::linuxhost_available()
            && game.installed
            && !game.has_native_build
            && self.tunable(game)
        {
            let tuning = &self.live.tuning;
            let enabled = tuning.loaded && !tuning.busy;
            let eac = tuning.eac;
            let steam = game.page() == LibraryPage::Steam;
            rows.push(p.setting_row(
                "EAC",
                if steam {
                    t!("For games with Easy Anti-Cheat: the game starts on MetalSharp Wine's Linux engine, where EAC's \
                     Linux support runs, connected to the Steam client that is already open. This game only.")
                } else {
                    t!("For games with Easy Anti-Cheat: the game starts on MetalSharp Wine's Linux engine, where EAC's \
                     Linux support runs. This game only.")
                },
                p.switch("game-setting-eac", eac)
                    .debug_selector(|| "game-setting-eac".into())
                    .opacity(if enabled { 1.0 } else { 0.5 })
                    .on_press(cx.listener(move |this, _, _, cx| {
                        this.save_game_tuning(
                            json!({"eac": !eac}),
                            Some(if eac {
                                t!("EAC off: the game starts on MetalSharp Wine (FEX)")
                            } else {
                                t!("EAC on: the game starts on the Linux engine")
                            }),
                            cx,
                        )
                    })),
                narrow,
            ));
        }
        // MetalSharp Wine's own xinput/dinput see controllers through SDL; the FEX build stages no input shims.
        if !crate::variant::is_fex() {
            if let Some(settings) = game.sharp_settings.as_ref() {
                let current = settings.controller_input.clone().unwrap_or_default();
                rows.push(p.setting_row(
                    t!("Controller input"),
                    t!("Shared uses the Windows Programs collection's choice."),
                    self.choices(
                        "game-setting-sharp-controller",
                        &[
                            (tn!("Shared"), ""),
                            (tn!("Off"), "off"),
                            ("XInput", "x"),
                            ("DInput", "d"),
                        ],
                        &current,
                        true,
                        cx,
                        |this, value, cx| {
                            this.set_sharp_preference(
                                "controller_input",
                                (!value.is_empty()).then(|| value.into()),
                                cx,
                            )
                        },
                    ),
                    narrow,
                ));
            } else {
                rows.push(p.setting_row(
                    t!("Controller input"),
                    t!("The controller API the game is given. For every game."),
                    self.choices(
                        "game-setting-controller",
                        &[(tn!("Off"), "off"), ("XInput", "x"), ("DInput", "d")],
                        self.live.controller_input,
                        true,
                        cx,
                        |this, mode, cx| this.set_controller(mode, cx),
                    ),
                    narrow,
                ));
            }
        }
        rows
    }

    fn advanced_rows(
        &self,
        game: &LibGame,
        narrow: bool,
        cx: &mut Context<Self>,
    ) -> Vec<gpui::Div> {
        let p = self.theme.page_palette();
        let mut rows = Vec::new();
        if let Some(row) = self.packed_app_row(game, narrow, cx) {
            rows.push(row);
        }
        rows.push(p.setting_row(
            t!("Report a problem"),
            t!("Puts MetalSharp's and this game's logs, its settings and the Mac's details in a zip on the Desktop, to \
             attach to an issue. Nothing is sent."),
            p.button("game-report-problem", t!("Make report"), false)
                .debug_selector(|| "game-report-problem".into())
                .on_press(cx.listener(|this, _, _, cx| this.make_problem_report(cx))),
            narrow,
        ));
        // A Windows program's own launch arguments.
        if let Some(inputs) = self
            .sharp_setting_inputs
            .as_ref()
            .filter(|inputs| inputs.key == game.key() && game.sharp_settings.is_some())
        {
            let field = self
                .field_with_button(
                    "sharp-setting-args",
                    &inputs.args,
                    p.button("sharp-setting-args-save", t!("Save"), false)
                        .on_press(cx.listener(|this, _, _, cx| this.save_sharp_launch_args(cx))),
                    cx,
                )
                .on_key_down(cx.listener(|this, event: &gpui::KeyDownEvent, _, cx| {
                    if event.keystroke.key == "enter" {
                        this.save_sharp_launch_args(cx);
                        cx.stop_propagation();
                    }
                }));
            rows.push(p.setting_row(
                t!("Launch arguments"),
                t!("Passed to the program at each start; quotes keep spaces in an argument."),
                div(),
                narrow,
            ));
            rows.push(div().w_full().pb(px(12.0)).child(field));
        }
        if !self.tunable(game) {
            rows.push(p.setting_row(
                t!("Game settings"),
                t!("Environment variables, DLL overrides, the Windows version, CPU cores and priority are for an \
                 installed Windows game."),
                div(),
                narrow,
            ));
            return rows;
        }
        let Some(inputs) = self.tuning_inputs.clone() else {
            return rows;
        };
        let tuning = &self.live.tuning;
        let enabled = tuning.loaded && !tuning.busy;
        rows.extend(self.env_rows(&inputs[0], enabled, narrow, cx));
        // A Windows program has its own, above.
        if game.sharp_settings.is_none() {
            rows.push(p.setting_row(
                t!("Launch arguments"),
                t!("Passed to the program at each start; quotes keep spaces in an argument."),
                div(),
                narrow,
            ));
            rows.push(
                div().w_full().pb(px(12.0)).child(
                    self.field_with_button(
                        "game-tuning-args",
                        &inputs[2],
                        p.button("game-tuning-save-args", t!("Save"), false)
                            .debug_selector(|| "game-tuning-save-args".into())
                            .opacity(if enabled { 1.0 } else { 0.5 })
                            .on_press(cx.listener(|this, _, _, cx| this.save_launch_args(cx))),
                        cx,
                    )
                    .on_key_down(cx.listener(
                        |this, event: &gpui::KeyDownEvent, _, cx| {
                            if event.keystroke.key == "enter" {
                                this.save_launch_args(cx);
                                cx.stop_propagation();
                            }
                        },
                    )),
                ),
            );
        }
        rows.push(p.setting_row(
            t!("Mod loader"),
            t!("Finds the mod loader in the game's folder (BepInEx, MelonLoader, UE4SS, an ASI loader, a script \
             extender) and has the game load it. Put the loader in the folder first."),
            div()
                .flex()
                .gap(px(8.0))
                .child(
                    p.button("game-mod-loader-folder", t!("Open Folder"), false)
                        .on_press(cx.listener(|this, _, _, cx| this.open_game_folder(cx))),
                )
                .child(
                    p.button("game-mod-loader", t!("Mod loader"), true)
                        .on_press(cx.listener(|this, _, _, cx| this.use_mod_loader(cx))),
                ),
            narrow,
        ));
        rows.push(p.setting_row(
            t!("Wine tools"),
            t!("Wine's own tools, opened in the Wine prefix this game last started in: its configuration, the \
             registry, the task manager, a command prompt, the control panel and the list of installed programs. \
             Run a program starts one of your own there, such as a mod manager."),
            div(),
            narrow,
        ));
        rows.push(
            div()
                .w_full()
                .pb(px(12.0))
                .flex()
                .flex_wrap()
                .gap(px(8.0))
                .children(WINE_TOOLS.iter().map(|(label, tool)| {
                    p.button(
                        gpui::SharedString::from(format!("game-wine-tool-{tool}")),
                        crate::i18n::text(label),
                        false,
                    )
                    .on_press(cx.listener(move |this, _, _, cx| this.open_wine_tool(tool, cx)))
                })),
        );
        rows.push(p.setting_row(
            t!("DLL overrides"),
            t!("For this game's executable: name=n (native), b (builtin), n,b, b,n or d (disabled)."),
            div(),
            narrow,
        ));
        rows.push(
            div().w_full().pb(px(12.0)).child(
                self.field_with_button(
                    "game-tuning-dlls",
                    &inputs[1],
                    p.button("game-tuning-save-dlls", t!("Save"), false)
                        .on_press(cx.listener(|this, _, _, cx| this.save_dll_overrides(cx))),
                    cx,
                ),
            ),
        );
        rows.push(p.setting_row(
            t!("Windows version"),
            t!("The version Wine reports to this game's executable."),
            self.choices(
                "game-tuning-windows",
                &[
                    (tn!("Default"), "default"),
                    ("XP", "winxp"),
                    ("7", "win7"),
                    ("8.1", "win81"),
                    ("10", "win10"),
                    ("11", "win11"),
                ],
                &tuning.windows_version,
                enabled,
                cx,
                |this, version, cx| {
                    this.save_game_tuning(json!({"windowsVersion": version}), None, cx)
                },
            ),
            narrow,
        ));
        let cores = tuning.cpu_cores.to_string();
        rows.push(p.setting_row(
            t!("CPU cores"),
            t!("The processor count the game sees, where MetalSharp starts the game itself."),
            self.choices(
                "game-tuning-cores",
                &[
                    (tn!("Auto"), "0"),
                    ("1", "1"),
                    ("2", "2"),
                    ("4", "4"),
                    ("6", "6"),
                    ("8", "8"),
                ],
                &cores,
                enabled,
                cx,
                |this, count, cx| {
                    let count: u32 = count.parse().unwrap_or(0);
                    this.save_game_tuning(json!({"cpuCores": count}), None, cx)
                },
            ),
            narrow,
        ));
        let low = tuning.low_priority;
        rows.push(
            p.setting_row(
                t!("Low priority"),
                t!("Runs the game at a lower scheduling priority, so the Mac stays responsive."),
                p.switch("game-tuning-priority", low)
                    .opacity(if enabled { 1.0 } else { 0.5 })
                    .on_press(cx.listener(move |this, _, _, cx| {
                        this.save_game_tuning(json!({"lowPriority": !low}), None, cx)
                    })),
                narrow,
            ),
        );
        let display_log = crate::mullion_switches::DISPLAY_LOG.is_on(&tuning.env);
        rows.push(
            p.setting_row(
                crate::i18n::text(crate::mullion_switches::DISPLAY_LOG.title),
                crate::i18n::text(crate::mullion_switches::DISPLAY_LOG.hint),
                p.switch(crate::mullion_switches::DISPLAY_LOG.id, display_log)
                    .debug_selector(|| crate::mullion_switches::DISPLAY_LOG.id.into())
                    .opacity(if enabled { 1.0 } else { 0.5 })
                    .on_press(cx.listener(move |this, _, _, cx| {
                        let env = crate::mullion_switches::DISPLAY_LOG
                            .turned(&this.live.tuning.env, !display_log);
                        this.save_game_tuning(
                            json!({"env": env}),
                            Some(t!(
                                "Display log saved (it applies at the game's next start)"
                            )),
                            cx,
                        )
                    })),
                narrow,
            ),
        );
        rows
    }

    /// Game Settings > Advanced > Environment variables: the game's variables, each with Edit and Remove, and a field
    /// that adds more.
    fn env_rows(
        &self,
        add: &gpui::Entity<crate::search_input::SearchInput>,
        enabled: bool,
        narrow: bool,
        cx: &mut Context<Self>,
    ) -> Vec<gpui::Div> {
        let p = self.theme.page_palette();
        let entries = crate::env_text::entries(&self.live.tuning.env).unwrap_or_default();
        let opacity = if enabled { 1.0 } else { 0.5 };
        let mut rows = vec![p.setting_row(
            t!("Environment variables"),
            t!(
                "NAME=value, separated by spaces; quotes keep spaces in a value, -NAME removes one."
            ),
            div().when(!entries.is_empty(), |d| {
                d.child(
                    p.button("game-env-copy", t!("Copy all"), false)
                        .on_press(cx.listener(|this, _, _, cx| {
                            cx.write_to_clipboard(gpui::ClipboardItem::new_string(
                                this.live.tuning.env.clone(),
                            ));
                            crate::toast::success(cx, t!("Environment variables copied"));
                        })),
                )
            }),
            narrow,
        )];
        let mut list = div()
            .w_full()
            .pt(px(10.0))
            .pb(px(12.0))
            .flex()
            .flex_col()
            .gap(px(8.0));
        for (index, entry) in entries.into_iter().enumerate() {
            if let Some((_, input)) = self
                .env_edit
                .as_ref()
                .filter(|(name, _)| *name == entry.name)
            {
                let buttons = div()
                    .flex()
                    .gap(px(6.0))
                    .child(
                        p.button("game-env-edit-save", t!("Save"), false)
                            .opacity(opacity)
                            .on_press(cx.listener(|this, _, _, cx| this.save_env_edit(cx))),
                    )
                    .child(
                        p.button("game-env-edit-cancel", t!("Cancel"), false)
                            .debug_selector(|| "game-env-edit-cancel".into())
                            .on_press(cx.listener(|this, _, _, cx| {
                                this.env_edit = None;
                                cx.notify();
                            })),
                    );
                list = list.child(
                    self.field_with_button("game-env-edit", input, buttons, cx)
                        .on_key_down(cx.listener(|this, event: &gpui::KeyDownEvent, _, cx| {
                            match event.keystroke.key.as_str() {
                                "enter" => this.save_env_edit(cx),
                                "escape" => this.env_edit = None,
                                _ => return,
                            }
                            cx.stop_propagation();
                            cx.notify();
                        })),
                );
                continue;
            }
            let name = entry.name.clone();
            let value = entry
                .value
                .clone()
                .unwrap_or_else(|| t!("Removed at launch").to_owned());
            list = list.child(
                div()
                    .w_full()
                    .min_w_0()
                    .flex()
                    .items_center()
                    .gap(px(6.0))
                    .child(
                        div()
                            .flex_1()
                            .min_w_0()
                            .child(
                                div()
                                    .text_color(rgb(p.control_text))
                                    .text_size(px(13.0))
                                    .child(entry.name.clone()),
                            )
                            .child(
                                div()
                                    .text_color(rgba((p.control_text << 8) | 0xad))
                                    .text_size(px(12.0))
                                    .when(entry.value.is_none(), |d| d.italic())
                                    .child(value),
                            ),
                    )
                    .child(
                        p.button(("game-env-edit", index), t!("Edit"), false)
                            .debug_selector(move || format!("game-env-edit-{index}"))
                            .on_press(cx.listener(move |this, _, window, cx| {
                                this.edit_env(&entry, window, cx)
                            })),
                    )
                    .child(
                        p.button(("game-env-remove", index), t!("Remove"), false)
                            .debug_selector(move || format!("game-env-remove-{index}"))
                            .opacity(opacity)
                            .on_press(
                                cx.listener(move |this, _, _, cx| this.remove_env(&name, cx)),
                            ),
                    ),
            );
        }
        rows.push(
            list.child(
                self.field_with_button(
                    "game-tuning-env",
                    add,
                    p.button("game-env-add", t!("Add"), false)
                        .debug_selector(|| "game-env-add".into())
                        .opacity(opacity)
                        .on_press(cx.listener(|this, _, _, cx| this.add_env(cx))),
                    cx,
                )
                .on_key_down(cx.listener(
                    |this, event: &gpui::KeyDownEvent, _, cx| {
                        if event.keystroke.key == "enter" {
                            this.add_env(cx);
                            cx.stop_propagation();
                        }
                    },
                )),
            ),
        );
        rows
    }

    /// Game Settings > Advanced > Report a problem: the zip is made off the UI thread, then shown in the Finder.
    fn make_problem_report(&mut self, cx: &mut Context<Self>) {
        let Some(live) = crate::live::Live::get(cx) else {
            return;
        };
        let Some(game) = self.games.get(self.selected_game) else {
            return;
        };
        let mut folders: Vec<String> = Vec::new();
        if let Some(dir) = game.game_dir.as_deref().filter(|dir| dir.starts_with('/')) {
            folders.push(dir.to_owned());
        }
        if let Some(parent) = game
            .executable_path
            .as_deref()
            .filter(|exe| exe.starts_with('/'))
            .and_then(|exe| std::path::Path::new(exe).parent())
        {
            folders.push(parent.to_string_lossy().into_owned());
        }
        let facts = crate::problem_report::GameFacts {
            name: game.name.clone(),
            appid: game.appid,
            version: self
                .live
                .backend_version
                .clone()
                .unwrap_or_else(|| crate::problem_report::app_version().to_owned()),
            folders,
            executables: game.launched_executable.iter().cloned().collect(),
            source: game.source.clone().unwrap_or_default(),
            pipeline: self.live.selected_pipeline.clone(),
            env: self.live.tuning.env.clone(),
            dll_overrides: self.live.tuning.dll_overrides.clone(),
        };
        let home = live.home();
        let Some(desktop) =
            std::env::var_os("HOME").map(|home| std::path::PathBuf::from(home).join("Desktop"))
        else {
            return;
        };
        crate::toast::info(cx, t!("Making a problem report for {0}…", facts.name));
        cx.spawn(async move |_, cx| {
            let made = cx
                .background_executor()
                .spawn(async move { crate::problem_report::build(&home, &desktop, &facts) })
                .await;
            let _ = cx.update(|cx| match made {
                Ok(zip) => {
                    crate::problem_report::reveal(&zip);
                    let name = zip
                        .file_name()
                        .map(|n| n.to_string_lossy().into_owned())
                        .unwrap_or_default();
                    crate::toast::success(cx, t!("{0} is on the Desktop", name));
                }
                Err(error) => crate::toast::error(cx, t!("Could not make the report: {0}", error)),
            });
        })
        .detach();
    }

    /// The game as its own app in Applications, which starts it (and its launcher) and quits with it.
    fn packed_app_row(
        &self,
        game: &LibGame,
        narrow: bool,
        cx: &mut Context<Self>,
    ) -> Option<gpui::Div> {
        let p = self.theme.page_palette();
        let (_, packed) = self
            .live
            .packed_app
            .as_ref()
            .filter(|(target, _)| game.packed_app_ref().as_ref() == Some(target))?;
        let busy = self.live.pack_app_busy;
        let detail = match packed {
            Some(path) => path
                .rsplit('/')
                .next()
                .map(|name| t!("In Applications as {0}.", name))
                .unwrap_or_else(|| t!("In Applications.").to_string()),
            None => t!("The game as its own app, which opens from Applications or the Dock.")
                .to_string(),
        };
        let mut buttons = div()
            .flex()
            .gap(px(6.0))
            .opacity(if busy { 0.5 } else { 1.0 })
            .child(
                p.button(
                    "pack-game-app",
                    if packed.is_some() {
                        t!("Update .app")
                    } else {
                        t!("Pack as .app")
                    },
                    false,
                )
                .on_press(cx.listener(|this, _, _, cx| this.pack_featured_app(cx))),
            );
        if packed.is_some() {
            buttons = buttons.child(
                p.button("remove-game-app", t!("Remove .app"), false)
                    .on_press(cx.listener(|this, _, _, cx| this.remove_featured_app(cx))),
            );
        }
        Some(p.setting_row(t!("Standalone app"), detail, buttons, narrow))
    }

    /// The Uninstall tab: what uninstalling the game removes and keeps, and the button that asks to (the same
    /// prompt as its art menu's Uninstall…).
    /// Game Settings > Storage: what the game's shaders take on each graphics route, each with a button that
    /// removes them.
    fn storage_rows(&self, game: &LibGame, narrow: bool, cx: &mut Context<Self>) -> Vec<gpui::Div> {
        let p = self.theme.page_palette();
        let caches = &self.live.game_caches;
        let installed = self.tunable(game);
        let running = self.is_running(game.appid);
        let mut rows = Vec::new();
        for (index, (lane, name, hint)) in GAME_CACHE_LANES.into_iter().enumerate() {
            let size = caches.bytes(game, lane);
            let removing = caches.removing == Some(lane);
            let enabled = installed && !running && caches.removing.is_none() && size != Some(0);
            let kept = match size {
                Some(0) => t!("Empty").to_owned(),
                Some(bytes) => crate::settings_preview::format_bytes(bytes),
                None => String::new(),
            };
            let hint = crate::i18n::text(hint);
            rows.push(
                p.setting_row(
                    name,
                    if kept.is_empty() {
                        hint.to_owned()
                    } else {
                        format!("{hint} {kept}")
                    },
                    p.button(
                        ("game-cache-remove", index),
                        if removing {
                            t!("Removing…")
                        } else {
                            t!("Remove Shader Cache")
                        },
                        false,
                    )
                    .debug_selector(move || format!("game-cache-{lane}"))
                    .opacity(if enabled { 1.0 } else { 0.5 })
                    .on_press(cx.listener(move |this, _, _, cx| {
                        if enabled {
                            this.remove_game_cache(lane, name, cx);
                        }
                    })),
                    narrow,
                ),
            );
        }
        rows.push(
            div()
                .pt(px(14.0))
                .text_size(px(12.0))
                .line_height(px(18.0))
                .text_color(rgba((p.control_text << 8) | 0x80))
                .child(if running {
                    t!("The game is running. Quit it to remove its shader caches.")
                } else if !installed {
                    t!("Install the game first.")
                } else {
                    t!(
                        "The game makes its shaders again as it runs, so it can stutter or load slower the first time. Saves and settings stay."
                    )
                }),
        );
        rows
    }

    fn uninstall_rows(
        &self,
        game: &LibGame,
        narrow: bool,
        cx: &mut Context<Self>,
    ) -> Vec<gpui::Div> {
        let p = self.theme.page_palette();
        let (title, desc, label) = match game.source.as_deref() {
            Some("windows") => (
                t!("Remove from Library"),
                t!(
                    "MetalSharp stops listing it. Its files and the Windows Programs prefix (saves and settings) stay on disk."
                ),
                t!("Remove…"),
            ),
            Some("gamejolt") => (
                t!("Uninstall"),
                t!("Removes its Game Jolt folder. This cannot be undone."),
                t!("Uninstall…"),
            ),
            _ => (
                t!("Uninstall"),
                t!(
                    "Deletes the game's folder. The GOG prefix (saves and settings) and your GOG library stay."
                ),
                t!("Uninstall…"),
            ),
        };
        let target = game.clone();
        vec![
            p.setting_row(
                title,
                desc,
                p.button("game-settings-uninstall", label, false)
                    .text_color(rgb(crate::page_palette::tc(0xff8585)))
                    .border_color(rgba(crate::page_palette::tca(0xff5c5c55)))
                    .on_press(cx.listener(move |this, _, _, cx| {
                        this.game_settings_open = false;
                        this.game_uninstall_prompt = Some(target.clone());
                        cx.notify();
                    })),
                narrow,
            ),
        ]
    }

    /// Under the resolutions to pick from: a size of the user's own.
    fn custom_resolution_rows(&self, narrow: bool, cx: &mut Context<Self>) -> Vec<gpui::Div> {
        let Some(input) = self.resolution_input.clone() else {
            return Vec::new();
        };
        let p = self.theme.page_palette();
        vec![
            p.setting_row(
                t!("Custom resolution"),
                t!("A width and a height, such as 1600x900. One larger than the display is fitted to it."),
                div(),
                narrow,
            ),
            div().w_full().pb(px(12.0)).child(
                self.field_with_button(
                    "game-setting-custom-resolution",
                    &input,
                    p.button("game-setting-custom-resolution-save", t!("Save"), false)
                        .debug_selector(|| "game-setting-custom-resolution-save".into())
                        .on_press(cx.listener(|this, _, _, cx| this.save_custom_resolution(cx))),
                    cx,
                )
                .on_key_down(cx.listener(|this, event: &gpui::KeyDownEvent, _, cx| {
                    if event.keystroke.key == "enter" {
                        this.save_custom_resolution(cx);
                        cx.stop_propagation();
                    }
                })),
            ),
        ]
    }

    fn presentation_rows(
        &self,
        game: &LibGame,
        narrow: bool,
        cx: &mut Context<Self>,
    ) -> Vec<gpui::Div> {
        let p = self.theme.page_palette();
        let mut rows = Vec::new();
        // A Windows program's or Game Jolt game's name.
        if let Some(inputs) = self
            .sharp_setting_inputs
            .as_ref()
            .filter(|inputs| inputs.key == game.key())
        {
            rows.push(p.setting_row(
                t!("Name"),
                t!("How the game is listed in your library."),
                div(),
                narrow,
            ));
            rows.push(
                div().w_full().pb(px(12.0)).child(
                    self.field_with_button(
                        "sharp-setting-name",
                        &inputs.name,
                        p.button("sharp-setting-name-save", t!("Rename"), false)
                            .on_press(cx.listener(|this, _, _, cx| this.save_sharp_name(cx))),
                        cx,
                    )
                    .on_key_down(cx.listener(
                        |this, event: &gpui::KeyDownEvent, _, cx| {
                            if event.keystroke.key == "enter" {
                                this.save_sharp_name(cx);
                                cx.stop_propagation();
                            }
                        },
                    )),
                ),
            );
        }
        const MODES: [(&str, &str); 3] = [
            (tn!("Game default"), "default"),
            (tn!("Windowed"), "windowed"),
            (tn!("Fullscreen"), "fullscreen"),
        ];
        if let Some(settings) = game.sharp_settings.as_ref() {
            // A Windows program's own display mode and resolution, over the collection's.
            let with_shared = |options: &[(&'static str, &'static str)]| {
                let mut all = vec![(tn!("Shared"), "")];
                all.extend_from_slice(options);
                all
            };
            let mode = settings.window_mode.clone().unwrap_or_default();
            rows.push(p.setting_row(
                t!("Display mode"),
                t!("Windowed and a resolution use a Wine virtual desktop. Shared uses the Windows Programs \
                 collection's choice."),
                self.choices(
                    "sharp-setting-window-mode",
                    &with_shared(&MODES),
                    &mode,
                    true,
                    cx,
                    |this, value, cx| {
                        this.set_sharp_preference("window_mode", (!value.is_empty()).then(|| value.into()), cx)
                    },
                ),
                narrow,
            ));
            let resolution = settings.game_resolution.clone().unwrap_or_default();
            rows.push(p.setting_row(
                t!("Resolution"),
                t!("The size of the program's virtual desktop."),
                self.choices(
                    "sharp-setting-resolution",
                    &with_shared(&RESOLUTIONS),
                    &resolution,
                    true,
                    cx,
                    |this, value, cx| {
                        this.show_resolution(String::new(), cx);
                        this.set_sharp_preference(
                            "game_resolution",
                            (!value.is_empty()).then(|| value.into()),
                            cx,
                        )
                    },
                ),
                narrow,
            ));
            rows.extend(self.custom_resolution_rows(narrow, cx));
        } else {
            rows.push(p.setting_row(
                t!("Display mode"),
                t!("Windowed and a resolution use a Wine virtual desktop. For every game."),
                self.choices(
                    "game-setting-window-mode",
                    &MODES,
                    &self.live.window_mode,
                    true,
                    cx,
                    |this, value, cx| this.set_shared_display("windowMode", value, cx),
                ),
                narrow,
            ));
            rows.push(p.setting_row(
                t!("Resolution"),
                t!("The size of the virtual desktop games start in. For every game."),
                self.choices(
                    "game-setting-resolution",
                    &RESOLUTIONS,
                    &self.live.game_resolution,
                    true,
                    cx,
                    |this, value, cx| this.set_shared_display("gameResolution", value, cx),
                ),
                narrow,
            ));
            rows.extend(self.custom_resolution_rows(narrow, cx));
        }
        // The frame rate limit of the lane the game runs on (Mullion's mullion.conf, VKD3D-Proton's
        // VKD3D_FRAME_RATE).
        if let Some(limit) = self.frame_rate_limit() {
            let current = limit.to_string();
            rows.push(p.setting_row(
                t!("Limit framerate"),
                t!("A ceiling on the game's frame rate, for the graphics lane it runs on."),
                self.choices(
                    "game-setting-frame-rate",
                    &[("30", "30"), ("60", "60"), (tn!("Off"), "0")],
                    &current,
                    true,
                    cx,
                    |this, fps, cx| this.set_frame_rate(fps.parse().unwrap_or(0), cx),
                ),
                narrow,
            ));
        }
        // Retina is a prefix's, and Wine keeps the one it started with: a Steam game's launch restarts Wine Steam
        // when it runs with the other one (metalsharp/MetalSharp#797).
        if self.tunable(game) {
            let tuning = &self.live.tuning;
            rows.push(p.setting_row(
                t!("High resolution (Retina)"),
                if game.page() == LibraryPage::Steam {
                    t!("The game at the display's full resolution. Default follows Settings > General. Wine Steam \
                     restarts for a game whose setting is not the one it is running with.")
                } else {
                    t!("The game at the display's full resolution. Default follows Settings > General. A launcher \
                     that is already running keeps the one it started with.")
                },
                self.choices(
                    "game-setting-retina",
                    &[(tn!("Default"), "default"), (tn!("On"), "on"), (tn!("Off"), "off")],
                    &tuning.retina,
                    tuning.loaded && !tuning.busy,
                    cx,
                    |this, value, cx| this.save_game_tuning(json!({"retina": value}), None, cx),
                ),
                narrow,
            ));
        }
        // A game held to an aspect ratio starts in a Wine desktop of that shape that covers the screen in black
        // (metalsharp/MetalSharp#820), where MetalSharp starts the game's process itself.
        if self.tunable(game)
            && matches!(
                game.page(),
                LibraryPage::Steam | LibraryPage::Gog | LibraryPage::WindowsPrograms
            )
        {
            let tuning = &self.live.tuning;
            rows.push(p.setting_row(
                t!("Aspect ratio"),
                t!("Holds the game to this screen shape, full screen with black bars. Try 16:9 when a game is cut \
                 off or misplaced on a MacBook display. Not used in Windowed mode or with a resolution set."),
                self.choices(
                    "game-setting-aspect-ratio",
                    &[
                        (tn!("Default"), "default"),
                        ("16:9", "16:9"),
                        ("16:10", "16:10"),
                        ("4:3", "4:3"),
                        ("21:9", "21:9"),
                    ],
                    &tuning.aspect_ratio,
                    tuning.loaded && !tuning.busy,
                    cx,
                    |this, value, cx| this.save_game_tuning(json!({"aspectRatio": value}), None, cx),
                ),
                narrow,
            ));
        }
        let favorite = self.live.favorite_games.contains(&game.hide_key());
        let target = game.clone();
        rows.push(p.setting_row(
            t!("Favorite"),
            t!("Puts this game first on its store page."),
            p.switch("game-setting-favorite", favorite).on_press(
                cx.listener(move |this, _, _, cx| this.set_game_favorite(&target, !favorite, cx)),
            ),
            narrow,
        ));
        let hidden = self.live.hidden_games.contains(&game.hide_key());
        let target = game.clone();
        rows.push(p.setting_row(
            t!("Hide from library"),
            t!("Takes this game off its store page. Settings > General > Show hidden games lists hidden games again."),
            p.switch("game-setting-hidden", hidden)
                .on_press(cx.listener(move |this, _, _, cx| {
                    this.set_game_hidden(&target, !hidden, cx)
                })),
            narrow,
        ));
        rows
    }

    /// The Headset tab: the headset MetalVR streams to (one list for every headset it supports, saved for the
    /// VR server's next start), and the guided setup of the chosen one.
    fn headset_rows(&self, narrow: bool, cx: &mut Context<Self>) -> Vec<gpui::Div> {
        let p = self.theme.page_palette();
        let vr = &self.live.vr_headset;
        let mut rows = Vec::new();
        if !vr.loaded {
            rows.push(p.setting_row(
                t!("Headset"),
                t!("Asking MetalVR…"),
                crate::motion::spinner(
                    "vr-headset-loading",
                    18.0,
                    p.accent,
                    crate::motion::reduced(),
                ),
                narrow,
            ));
            return rows;
        }
        let current = vr.model(&vr.headset);
        let open = self.headset_menu_open;
        rows.push(
            p.setting_row(
                t!("Headset"),
                match current {
                    Some(model) if model.streamed => {
                        t!("Streamed over Wi-Fi or USB with ALVR's client on the headset.")
                    }
                    Some(_) => t!("Plugged into this Mac's video output and USB."),
                    None => {
                        t!("Choose the headset you play with. It is saved for every MetalVR game.")
                    }
                },
                p.choice(
                    "vr-headset-menu",
                    format!(
                        "{} {}",
                        current
                            .map(|model| model.name.as_str())
                            .unwrap_or(t!("Choose a headset")),
                        if open { "▴" } else { "▾" }
                    ),
                    open,
                )
                .opacity(if vr.busy { 0.5 } else { 1.0 })
                .on_press(cx.listener(|this, _, _, cx| {
                    this.headset_menu_open = !this.headset_menu_open;
                    cx.notify();
                })),
                narrow,
            ),
        );
        if open {
            let mut list = div()
                .w_full()
                .flex()
                .flex_wrap()
                .gap(px(6.0))
                .py(px(12.0))
                .border_b_1()
                .border_color(rgba((p.control_border & 0xffffff00) | 0x22));
            for (index, model) in vr.models.iter().enumerate() {
                let key = model.key.clone();
                list = list.child(
                    p.choice(
                        ("vr-headset", index),
                        model.name.clone(),
                        model.key == vr.headset,
                    )
                    .on_press(cx.listener(move |this, _, _, cx| {
                        this.headset_menu_open = false;
                        if this.live.vr_headset.headset != key {
                            this.save_vr_headset(key.clone(), None, cx);
                        }
                        cx.notify();
                    })),
                );
            }
            rows.push(list);
        }
        rows.push(
            p.setting_row(
                t!("Setup"),
                match current {
                    Some(model) => t!(
                        "A guided setup for the {0}: what to connect, and each step.",
                        model.name
                    ),
                    None => t!("Choose a headset first.").to_string(),
                },
                p.button("vr-headset-setup", t!("Setup"), true)
                    .opacity(if current.is_some() { 1.0 } else { 0.5 })
                    .on_press(cx.listener(|this, _, _, cx| this.open_vr_setup(cx))),
                narrow,
            ),
        );
        rows.push(p.setting_row(
            "MetalVR",
            if vr.installed {
                t!("Installed. Start the VR server from the game's hero before you play.")
            } else {
                t!("Not installed yet: the setup installs it.")
            },
            div(),
            narrow,
        ));
        rows
    }

    fn open_vr_setup(&mut self, cx: &mut Context<Self>) {
        let vr = &self.live.vr_headset;
        if vr.model(&vr.headset).is_none() {
            return;
        }
        let trust = vr.trust.clone();
        let text_color = self.theme.control_text();
        self.vr_trust_input = Some(cx.new(|cx| {
            let mut input = crate::search_input::SearchInput::new(cx);
            input.content = trust.into();
            input.placeholder = "1234.client".into();
            input.text_color = text_color;
            input.font_size = 13.0;
            input
        }));
        self.vr_setup_open = true;
        self.headset_menu_open = false;
        cx.notify();
    }

    fn save_vr_trust(&mut self, cx: &mut Context<Self>) {
        let Some(input) = self.vr_trust_input.clone() else {
            return;
        };
        let trust = input.read(cx).content.trim().to_owned();
        let headset = self.live.vr_headset.headset.clone();
        self.save_vr_headset(headset, Some(trust), cx);
    }

    /// The chosen headset's guided setup (MetalVR's docs/headsets): each step, with the button that does it where
    /// MetalSharp can.
    pub(super) fn render_vr_setup_overlay(
        &self,
        viewport: gpui::Size<gpui::Pixels>,
        cx: &mut Context<Self>,
    ) -> Option<gpui::Stateful<gpui::Div>> {
        if !self.vr_setup_open || !self.game_settings_open {
            return None;
        }
        let vr = &self.live.vr_headset;
        let model = vr.model(&vr.headset)?.clone();
        let p = self.theme.page_palette();
        let width = (f32::from(viewport.width) - 64.0).clamp(300.0, 620.0);
        let height = (f32::from(viewport.height) - 64.0).clamp(260.0, 640.0);
        let installed = vr.installed;

        // (title, what to do, action button: (label, step) or a special action)
        enum Action {
            Step(&'static str, &'static str),
            Trust,
            None,
        }
        let connect = match (model.driver.as_str(), model.key.as_str()) {
            ("rift", "rift-cv1") => {
                t!(
                    "The headset's HDMI into this Mac's own HDMI port (not a hub or adapter: macOS may never turn its \
                 display on through one), its USB into a USB 3 port. Rift Sensors are optional: with them the \
                 headset and Touch controllers are tracked in position."
                )
            }
            ("rift", _) => {
                t!(
                    "The Rift S's DisplayPort through a USB-C to DisplayPort cable, its USB into a USB 3 port. The \
                 first time the server starts, allow the camera (\"Rift S Sensor\") when macOS asks: without it the \
                 headset tracks rotation only."
                )
            }
            ("lighthouse", _) => {
                t!(
                    "DisplayPort through a USB-C or Thunderbolt port (Vive and Vive Pro: through the link box), USB \
                 into a USB 3 port, and power. Base stations set up, and the controllers already paired with the \
                 headset (pairing is done once in SteamVR on Windows or Linux)."
                )
            }
            ("psvr2", _) => {
                t!(
                    "Sony's PlayStation VR2 PC adapter with its power supply: a USB-C to DisplayPort cable into the \
                 adapter's DisplayPort input, and the adapter's USB into a USB 3 port."
                )
            }
            _ if model.key == "steam-frame" => {
                t!(
                    "The Frame and this Mac on the same network (Wi-Fi 6E or 7 on the Frame; the Mac preferably \
                 wired). Install MetalVR's patched ALVR client on the Frame (MetalVR's scripts/build-alvr-client.sh, \
                 then adb install with the Frame in developer mode)."
                )
            }
            _ => {
                t!(
                    "The headset and this Mac on the same network (5 or 6 GHz Wi-Fi, the Mac preferably wired), or the \
                 headset on USB with developer mode and USB debugging on. Install ALVR's client v20 on the headset \
                 from the Meta store or ALVR's releases."
                )
            }
        };
        let mut steps: Vec<(&'static str, String, Action)> = vec![
            (t!("Connect"), connect.to_string(), Action::None),
            (
                t!("Install MetalVR"),
                if installed {
                    t!("Installed in MetalSharp's folder (metalvr-runtime).").to_string()
                } else {
                    t!("Downloads MetalVR, checks it, and installs it in Terminal.").to_string()
                },
                Action::Step(
                    if installed {
                        t!("Reinstall")
                    } else {
                        t!("Install")
                    },
                    "install",
                ),
            ),
        ];
        if model.driver == "psvr2" {
            steps.push((
                t!("Pair the Sense controllers"),
                t!("In Bluetooth settings: hold a controller's Create or Options button and the PS button until its \
                 light blinks, then connect it. Do this for both.")
                    .to_string(),
                Action::Step(t!("Open Bluetooth"), "bluetooth"),
            ));
        }
        if model.display {
            steps.push((
                t!("Let macOS show the headset"),
                t!("macOS keeps a headset's display off the desktop. This writes the override that lifts that, in \
                 Terminal (it asks for your password once per Mac). Then unplug the headset's video cable and plug \
                 it in again; if macOS makes it the main display, move the menu bar back in Displays.")
                    .to_string(),
                Action::Step(t!("Run in Terminal"), "display"),
            ));
            steps.push((
                t!("Displays"),
                t!("Only if the headset became the main display.").to_string(),
                Action::Step(t!("Open Displays"), "displays"),
            ));
        }
        steps.push((
            "SteamVR",
            t!("Gives SteamVR in MetalSharp's Steam MetalVR's driver, for SteamVR games (OpenXR games need nothing). \
             Install SteamVR in MetalSharp's Steam first.")
                .to_string(),
            Action::Step(t!("Set up SteamVR"), "steamvr"),
        ));
        if model.streamed {
            steps.push((
                t!("Trust the headset"),
                t!("Start ALVR's client on the headset: it shows its name, such as 1234.client. Only a trusted headset \
                 may connect; on USB, the name is client.wired.")
                    .to_string(),
                Action::Trust,
            ));
        }
        if model.driver == "lighthouse" {
            steps.push((
                t!("First start"),
                t!("Keep the headset still in view of the base stations for a few seconds while MetalVR finds them; \
                 it remembers where they stand.")
                    .to_string(),
                Action::None,
            ));
        }
        steps.push((
            t!("Play"),
            t!("Start the VR server with the VR Server button beside the game's settings, then press Play.").to_string(),
            Action::None,
        ));

        let mut list = div().flex().flex_col();
        for (index, (title, text, action)) in steps.into_iter().enumerate() {
            let control: gpui::AnyElement = match action {
                Action::Step(label, step) => p
                    .button(("vr-setup-step", index), label, false)
                    .on_press(cx.listener(move |this, _, _, cx| this.run_vr_setup_step(step, cx)))
                    .into_any_element(),
                Action::Trust => match self.vr_trust_input.as_ref() {
                    Some(input) => self
                        .field_with_button(
                            "vr-setup-trust",
                            input,
                            p.button("vr-setup-trust-save", t!("Trust"), false)
                                .on_press(cx.listener(|this, _, _, cx| this.save_vr_trust(cx))),
                            cx,
                        )
                        .w(px(300.0))
                        .into_any_element(),
                    None => div().into_any_element(),
                },
                Action::None => div().into_any_element(),
            };
            let badge = div()
                .flex_none()
                .size(px(26.0))
                .rounded(px(999.0))
                .flex()
                .items_center()
                .justify_center()
                .bg(rgba((p.accent << 8) | 0x2e))
                .text_color(rgb(if p.light { p.control_text } else { p.accent }))
                .text_size(px(12.5))
                .font_weight(FontWeight::SEMIBOLD)
                .child(format!("{}", index + 1));
            list = list.child(
                div()
                    .flex()
                    .gap(px(14.0))
                    .py(px(14.0))
                    .border_b_1()
                    .border_color(rgba((p.control_border & 0xffffff00) | 0x22))
                    .child(badge)
                    .child(
                        div()
                            .flex_1()
                            .min_w_0()
                            .flex()
                            .flex_col()
                            .gap(px(8.0))
                            .child(
                                div()
                                    .text_size(px(14.0))
                                    .font_weight(FontWeight::SEMIBOLD)
                                    .child(title),
                            )
                            .child(
                                div()
                                    .text_size(px(13.0))
                                    .line_height(px(20.0))
                                    .text_color(rgba((p.control_text << 8) | 0xad))
                                    .child(text),
                            )
                            .child(control),
                    ),
            );
        }
        let panel = div()
            .id("vr-setup-panel")
            .pad_panel_closed_by(cx.listener(|this, _, _, cx| {
                this.vr_setup_open = false;
                cx.notify();
            }))
            .on_click(|_, _, cx| cx.stop_propagation())
            .flex()
            .flex_col()
            .w(px(width))
            .h(px(height))
            .rounded(px(18.0))
            .border_1()
            .border_color(p.panel_border())
            .bg(p.panel_bg())
            .when(p.glass, |panel| {
                panel.relative().child(crate::liquid_glass::mark(
                    "vr-setup-glass",
                    crate::liquid_glass::Glass::Sheet,
                    18.0,
                ))
            })
            .text_color(rgb(p.control_text))
            .overflow_hidden()
            .shadow(vec![gpui::BoxShadow {
                color: rgba(0x0000008c).into(),
                offset: gpui::point(px(0.), px(22.)),
                blur_radius: px(55.),
                spread_radius: px(0.),
            }])
            .child(
                div()
                    .flex_none()
                    .flex()
                    .items_center()
                    .justify_between()
                    .px(px(24.0))
                    .pt(px(20.0))
                    .pb(px(18.0))
                    .border_b_1()
                    .border_color(rgba(p.control_border))
                    .bg(rgba((p.hover << 8) | 0x66))
                    .child(
                        div()
                            .flex()
                            .flex_col()
                            .gap(px(4.0))
                            .child(
                                div()
                                    .text_color(rgba((p.control_text << 8) | 0x99))
                                    .text_size(px(10.0))
                                    .font_weight(FontWeight::SEMIBOLD)
                                    .child(t!("METALVR SETUP")),
                            )
                            .child(
                                div()
                                    .font_family("Rethink Sans")
                                    .text_size(px(22.))
                                    .font_weight(FontWeight::SEMIBOLD)
                                    .child(model.name.clone()),
                            ),
                    )
                    .child(
                        p.button("vr-setup-done", t!("Done"), true)
                            .on_press(cx.listener(|this, _, _, cx| {
                                this.vr_setup_open = false;
                                this.load_vr_headset(cx);
                                cx.notify();
                            })),
                    ),
            )
            .child(
                div()
                    .id("vr-setup-scroll")
                    .flex_1()
                    .min_h_0()
                    .scrolls()
                    .px(px(24.0))
                    .pb(px(16.0))
                    .child(list),
            );
        Some(
            div()
                .id("vr-setup-overlay")
                .absolute()
                .top(px(0.0))
                .left(px(0.0))
                .size_full()
                .flex()
                .items_center()
                .justify_center()
                .occlude()
                .bg(p.scrim())
                .on_click(cx.listener(|this, _, _, cx| {
                    this.vr_setup_open = false;
                    cx.notify();
                }))
                .child(crate::motion::appear(
                    panel,
                    "vr-setup-in",
                    12.0,
                    self.low_performance,
                )),
        )
    }
}
