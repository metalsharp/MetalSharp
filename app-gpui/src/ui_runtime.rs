//! x86_64 | FEX | LinuxHost: the Wine runtime toggle at the top of every library page. LinuxHost is the FEX
//! runtime with every launch on MetalSharp Wine's Linux engine (`wine -linuxhost`), for games whose anti-cheat
//! supports Linux: choosing it switches to FEX first when x86_64 is active, then turns it on. A MetalSharp.app of either
//! build runs either runtime: MetalSharp Wine (Arm64, x86 code through FEX) or the x86_64 Wine under
//! Rosetta. Switching to one that isn't set up asks first, downloads it when this MetalSharp.app does
//! not carry it, and runs its setup; prefixes (Steam's, launchers', games') are shared, so a Steam set up
//! under one starts and plays under the other. The backend restarts on the runtime switched to.
use super::*;
use crate::live::{self, Live, error_text, is_ok};
use crate::toast;
use serde_json::{Value, json};

#[derive(Clone, Copy, PartialEq, Eq)]
pub(super) enum RuntimeStage {
    Confirm,
    Downloading,
    Switching,
}

#[derive(Clone)]
pub(super) struct RuntimeSwitch {
    pub target: &'static str,
    pub installed: bool,
    pub source: bool,
    /// Installed from an earlier MetalSharp Wine release, with nothing of this one to install from: a switch
    /// downloads this release first.
    pub outdated: bool,
    pub stage: RuntimeStage,
    pub received: u64,
    pub total: u64,
    pub error: Option<String>,
}

pub(super) fn runtime_label(variant: &str) -> &'static str {
    match variant {
        "fex" => "FEX",
        "linuxhost" => "LinuxHost",
        _ => "x86_64",
    }
}

fn runtime_long_name(variant: &str) -> &'static str {
    if variant == "fex" {
        "MetalSharp Wine (Arm64, FEX)"
    } else {
        "x86_64 Wine (Rosetta)"
    }
}

impl MetalSharpApp {
    /// LinuxHost on or off (POST /runtime/linuxhost): the facade reads it at each launch, so nothing restarts.
    pub(super) fn set_linuxhost(&mut self, on: bool, cx: &mut Context<Self>) {
        live::call(
            cx,
            "POST",
            "/runtime/linuxhost",
            Some(json!({ "on": on })),
            live::DEFAULT_TIMEOUT,
            move |_this, reply, cx| {
                if let Some(reply) = reply.as_ref() {
                    crate::variant::set_linuxhost_from_reply(reply);
                }
                if !reply.as_ref().is_some_and(is_ok) {
                    toast::error(
                        cx,
                        error_text(reply.as_ref()).unwrap_or_else(|| "Could not change LinuxHost".into()),
                    );
                } else if on {
                    toast::success(cx, "LinuxHost: games start on MetalSharp Wine's Linux engine");
                } else {
                    toast::success(cx, "LinuxHost off: games start on MetalSharp Wine (FEX)");
                }
                cx.notify();
            },
        );
    }

    /// A click on the toggle: the runtimes' state, then the prompt. LinuxHost and FEX are one runtime, so going
    /// between them only changes the setting.
    pub(super) fn request_runtime_switch(&mut self, target: &'static str, cx: &mut Context<Self>) {
        if self.runtime_switch.is_some() {
            return;
        }
        let linuxhost = crate::variant::is_linuxhost();
        if target == "linuxhost" {
            if linuxhost {
                return;
            }
            if !crate::variant::linuxhost_available() {
                toast::error(cx, "This MetalSharp Wine has no Linux engine: install a MetalSharp Wine with LinuxHost");
                return;
            }
            if crate::variant::is_fex() {
                self.set_linuxhost(true, cx);
                return;
            }
            // x86_64 first goes to FEX; LinuxHost turns on after the switch
            self.linuxhost_after_switch = true;
            self.request_runtime_switch("fex", cx);
            return;
        }
        if linuxhost {
            self.set_linuxhost(false, cx);
            if target == "fex" {
                return;
            }
        }
        if target == crate::variant::name() {
            return;
        }
        live::call(
            cx,
            "GET",
            "/runtime/state",
            None,
            live::DEFAULT_TIMEOUT,
            move |this, state, cx| {
                let Some(state) = state.filter(|s| is_ok(s)) else {
                    toast::error(cx, "Could not read the Wine runtimes");
                    return;
                };
                let entry = state.get(target);
                let flag = |key: &str| {
                    entry
                        .and_then(|e| e.get(key))
                        .and_then(Value::as_bool)
                        .unwrap_or(false)
                };
                this.runtime_switch = Some(RuntimeSwitch {
                    target,
                    installed: flag("installed"),
                    source: flag("source"),
                    outdated: flag("outdated"),
                    stage: RuntimeStage::Confirm,
                    received: 0,
                    total: 0,
                    error: None,
                });
                cx.notify();
            },
        );
    }

    /// After Settings uninstalled the active runtime: the backend switched to the other one, so it starts again
    /// on that one, as after a switch from the toggle.
    pub(super) fn restart_backend_after_runtime_change(&mut self, cx: &mut Context<Self>) {
        let Some(live) = Live::get(cx) else { return };
        cx.spawn(async move |this, cx| {
            let started = cx
                .background_executor()
                .spawn(async move { live.start_backend() })
                .await;
            let _ = this.update(cx, |this, cx| {
                match started {
                    Ok(()) => this.after_backend_started(cx),
                    Err(error) => toast::error(cx, error),
                }
                cx.notify();
            });
        })
        .detach();
    }

    fn confirm_runtime_switch(&mut self, cx: &mut Context<Self>) {
        let Some(switch) = self.runtime_switch.as_mut() else {
            return;
        };
        switch.error = None;
        if (switch.installed && !switch.outdated) || switch.source {
            self.perform_runtime_switch(cx);
            return;
        }
        switch.stage = RuntimeStage::Downloading;
        let target = switch.target;
        cx.notify();
        live::call(
            cx,
            "POST",
            "/runtime/download",
            Some(json!({ "variant": target })),
            live::DEFAULT_TIMEOUT,
            move |this, started, cx| {
                if !started.as_ref().is_some_and(is_ok) {
                    this.runtime_switch_failed(
                        error_text(started.as_ref())
                            .unwrap_or_else(|| "Could not start the download".into()),
                        cx,
                    );
                    return;
                }
                this.poll_runtime_download(cx);
            },
        );
    }

    fn poll_runtime_download(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "GET",
            "/runtime/download/progress",
            None,
            live::DEFAULT_TIMEOUT,
            |this, progress, cx| {
                let Some(progress) = progress else {
                    this.runtime_switch_failed("The download stopped".into(), cx);
                    return;
                };
                let number = |key: &str| progress.get(key).and_then(Value::as_u64).unwrap_or(0);
                let flag = |key: &str| progress.get(key).and_then(Value::as_bool).unwrap_or(false);
                if let Some(switch) = this.runtime_switch.as_mut() {
                    switch.received = number("received");
                    switch.total = number("total");
                }
                cx.notify();
                if flag("done") {
                    if flag("ok") {
                        this.perform_runtime_switch(cx);
                    } else {
                        let error = progress
                            .get("error")
                            .and_then(Value::as_str)
                            .unwrap_or("The download failed");
                        this.runtime_switch_failed(error.to_owned(), cx);
                    }
                    return;
                }
                cx.spawn(async move |this, cx| {
                    cx.background_executor()
                        .timer(std::time::Duration::from_millis(500))
                        .await;
                    let _ = this.update(cx, |this, cx| {
                        if this.runtime_switch.is_some() {
                            this.poll_runtime_download(cx);
                        }
                    });
                })
                .detach();
            },
        );
    }

    /// The switch itself, then the backend's restart on the new runtime, then its setup when it isn't
    /// set up yet.
    fn perform_runtime_switch(&mut self, cx: &mut Context<Self>) {
        let Some(switch) = self.runtime_switch.as_mut() else {
            return;
        };
        switch.stage = RuntimeStage::Switching;
        let target = switch.target;
        cx.notify();
        live::call(
            cx,
            "POST",
            "/runtime/switch",
            Some(json!({ "variant": target })),
            std::time::Duration::from_secs(120),
            move |this, reply, cx| {
                if !reply.as_ref().is_some_and(is_ok) {
                    this.runtime_switch_failed(
                        error_text(reply.as_ref())
                            .unwrap_or_else(|| "Could not switch the Wine runtime".into()),
                        cx,
                    );
                    return;
                }
                let installed = reply
                    .as_ref()
                    .and_then(|r| r.get("installed"))
                    .and_then(Value::as_bool)
                    .unwrap_or(false);
                let Some(live) = Live::get(cx) else { return };
                cx.spawn(async move |this, cx| {
                    let started = cx
                        .background_executor()
                        .spawn(async move { live.start_backend() })
                        .await;
                    let _ = this.update(cx, |this, cx| {
                        this.runtime_switch = None;
                        match started {
                            Ok(()) if installed => {
                                toast::success(cx, format!("Now on {}", runtime_long_name(target)));
                                this.after_backend_started(cx);
                                this.repair_vcrun(cx);
                                if std::mem::take(&mut this.linuxhost_after_switch) && target == "fex" {
                                    this.set_linuxhost(true, cx);
                                }
                            }
                            Ok(()) => {
                                // the runtime's setup, which installs it (and converts the Steam prefix where it must)
                                this.check_backend(cx);
                                this.open_setup(true, cx);
                                this.step = 1;
                                this.setup_start_install(cx);
                            }
                            Err(error) => toast::error(cx, error),
                        }
                        cx.notify();
                    });
                })
                .detach();
            },
        );
    }

    /// The shared VC++ repair after a switch: each prefix gets the VC++ 2015-2022 runtime the new runtime needs
    /// (Microsoft's ARM64 one under FEX, downloaded on the first switch; the x64 one under x86_64). Quick when the
    /// prefixes already have it.
    fn repair_vcrun(&mut self, cx: &mut Context<Self>) {
        live::call(
            cx,
            "POST",
            "/runtime/vcrun/repair",
            None,
            std::time::Duration::from_secs(1800),
            move |_this, reply, cx| {
                if !reply.as_ref().is_some_and(is_ok) {
                    toast::error(
                        cx,
                        error_text(reply.as_ref())
                            .unwrap_or_else(|| "Could not set up the VC++ 2022 runtime".into()),
                    );
                }
            },
        );
    }

    fn runtime_switch_failed(&mut self, error: String, cx: &mut Context<Self>) {
        self.linuxhost_after_switch = false;
        if let Some(switch) = self.runtime_switch.as_mut() {
            switch.error = Some(error);
            switch.stage = RuntimeStage::Confirm;
        }
        cx.notify();
    }

    /// x86_64 | FEX | LinuxHost, right of the search field in the header (where Library | Collection was).
    pub(super) fn render_runtime_toggle(
        &self,
        layout: LibraryLayout,
        cx: &mut Context<Self>,
    ) -> gpui::Div {
        let glass = self.glass();
        let (fill, border) = self.chrome();
        // FEX and LinuxHost are one runtime: LinuxHost is lit while its setting is on
        let active = if crate::variant::is_linuxhost() { "linuxhost" } else { crate::variant::name() };
        let segment = |id: &'static str, variant: &'static str| {
            let on = active == variant;
            div()
                .id(id)
                .h_full()
                .flex()
                .items_center()
                .px(px(layout.scaled(14.0)))
                .rounded(px(if glass { 999.0 } else { layout.scaled(6.0) }))
                .text_size(px(layout.scaled(12.5)))
                .font_weight(FontWeight::SEMIBOLD)
                .text_color(rgb(if on || glass { 0xffffff } else { 0xaab4c4 }))
                .when(on, |d| {
                    d.bg(rgba(if glass { 0xffffff4d } else { 0xffffff26 }))
                })
                .cursor_pointer()
                .on_click(
                    cx.listener(move |this, _, _, cx| this.request_runtime_switch(variant, cx)),
                )
                .child(runtime_label(variant))
        };
        div()
            .flex_none()
            .h(px(layout.control_height))
            .flex()
            .items_center()
            .gap(px(2.0))
            .p(px(3.0))
            .rounded(px(layout.scaled(8.0)))
            .border_1()
            .border_color(border)
            .bg(fill)
            .when(glass, |toggle| {
                toggle
                    .relative()
                    .rounded_full()
                    .child(crate::liquid_glass::mark(
                        "runtime-toggle",
                        crate::liquid_glass::Glass::Control,
                        999.0,
                    ))
            })
            .child(segment("runtime-toggle-x86_64", "regular"))
            .child(segment("runtime-toggle-fex", "fex"))
            .child(segment("runtime-toggle-linuxhost", "linuxhost"))
    }

    pub(super) fn render_runtime_prompt(
        &self,
        viewport: gpui::Size<gpui::Pixels>,
        cx: &mut Context<Self>,
    ) -> Option<gpui::Stateful<gpui::Div>> {
        let switch = self.runtime_switch.clone()?;
        let layout = LibraryLayout::for_viewport(viewport.width.into(), viewport.height.into());
        let theme = self.theme;
        let text_color = theme.control_text();
        let name = runtime_long_name(switch.target);
        let (title, body, confirm) = if switch.installed && switch.outdated {
            (
                format!("Update and switch to {name}?"),
                format!(
                    "The {name} you have is from an earlier MetalSharp. MetalSharp downloads this version's (about 1.5 GB) and switches to it. Steam and any running games close first; your Steam login, games, saves and prefixes carry over."
                ),
                "Update and switch",
            )
        } else if switch.installed {
            (
                format!("Switch to {name}?"),
                "Steam and any running games close first. Your Steam login, games, saves and prefixes carry over; the first start of each prefix after a switch takes a few seconds longer while Wine updates it.".to_owned(),
                "Switch",
            )
        } else if switch.source {
            (
                format!("Set up {name}?"),
                format!(
                    "{name} isn't set up yet. MetalSharp sets it up next to the one you have, so you can switch between them here. Your Steam login, games and prefixes carry over."
                ),
                "Set up",
            )
        } else {
            (
                format!("Download and set up {name}?"),
                format!(
                    "{name} isn't installed. MetalSharp downloads it (about 1.5 GB) and sets it up next to the one you have, so you can switch between them here. Your Steam login, games and prefixes carry over."
                ),
                "Download and set up",
            )
        };
        let status = match switch.stage {
            RuntimeStage::Downloading if switch.total > 0 => Some(format!(
                "Downloading… {:.1} of {:.1} GB",
                switch.received as f64 / 1e9,
                switch.total as f64 / 1e9
            )),
            RuntimeStage::Downloading => Some(format!(
                "Downloading… {:.1} GB",
                switch.received as f64 / 1e9
            )),
            RuntimeStage::Switching => Some("Switching…".to_owned()),
            RuntimeStage::Confirm => None,
        };
        let busy = switch.stage != RuntimeStage::Confirm;
        let button = |id: &'static str, label: &'static str, primary: bool| {
            div()
                .id(id)
                .px(px(layout.scaled(14.0)))
                .py(px(layout.scaled(7.0)))
                .rounded(px(layout.scaled(7.0)))
                .text_size(px(layout.scaled(13.0)))
                .when(primary, |b| {
                    b.bg(rgb(crate::page_palette::tc(0x2f6fdf)))
                        .text_color(rgb(crate::page_palette::tc(0xffffff)))
                })
                .when(!primary, |b| b.text_color(rgb(text_color)))
                .cursor_pointer()
                .hover(move |style| {
                    if primary {
                        style.bg(rgb(crate::page_palette::tc(0x3d7ef0)))
                    } else {
                        style.bg(rgb(theme.menu_hover()))
                    }
                })
                .child(label)
        };
        let mut actions = div().flex().justify_end().gap(px(layout.scaled(8.0)));
        if !busy {
            actions = actions
                .child(
                    button("runtime-switch-cancel", "Cancel", false).on_click(cx.listener(
                        |this, _, _, cx| {
                            this.runtime_switch = None;
                            this.linuxhost_after_switch = false;
                            cx.notify();
                        },
                    )),
                )
                .child(
                    button("runtime-switch-confirm", confirm, true)
                        .on_click(cx.listener(|this, _, _, cx| this.confirm_runtime_switch(cx))),
                );
        }
        let panel = div()
            .id("runtime-switch-prompt")
            .occlude()
            .w(px(layout.scaled(460.0)))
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
                    .child(body),
            )
            .children(status.map(|status| {
                div()
                    .text_size(px(layout.scaled(12.5)))
                    .text_color(rgb(text_color))
                    .child(status)
            }))
            .children(switch.error.map(|error| {
                div()
                    .text_size(px(layout.scaled(12.5)))
                    .text_color(rgb(crate::page_palette::tc(0xff7a6e)))
                    .child(error)
            }))
            .child(actions);
        Some(
            div()
                .id("runtime-switch-scrim")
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
                        .id("runtime-switch-backdrop")
                        .absolute()
                        .top(px(0.0))
                        .left(px(0.0))
                        .size_full()
                        .bg(rgba(crate::page_palette::tca(0x000000a0)))
                        .on_click(cx.listener(|this, _, _, cx| {
                            if this
                                .runtime_switch
                                .as_ref()
                                .is_some_and(|s| s.stage == RuntimeStage::Confirm)
                            {
                                this.runtime_switch = None;
                                this.linuxhost_after_switch = false;
                                cx.notify();
                            }
                        })),
                )
                .child(panel),
        )
    }
}
