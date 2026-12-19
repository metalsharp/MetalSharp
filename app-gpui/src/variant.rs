//! Which MetalSharp build the backend is: `regular` (the x86_64 Wine runtime under Rosetta) or
//! `fex` (MetalSharp Wine, the native Arm64 Wine that runs x86 code through FEX). The backend
//! reports it as `variant` in `GET /status` and `GET /update/check`; an older backend leaves it
//! out, which means regular. The UI reads it wherever the two builds differ.
use serde_json::Value;
use std::sync::atomic::{AtomicBool, Ordering};

static FEX: AtomicBool = AtomicBool::new(false);
static APP_FEX: AtomicBool = AtomicBool::new(false);
static LINUXHOST: AtomicBool = AtomicBool::new(false);
static LINUXHOST_AVAILABLE: AtomicBool = AtomicBool::new(false);
static FEX_D3DMETAL: AtomicBool = AtomicBool::new(false);
static CROSSARCHITECTURE: AtomicBool = AtomicBool::new(false);
static D3DMETAL_CACHE: AtomicBool = AtomicBool::new(false);
static D3DMETAL_CACHE_NATIVE: AtomicBool = AtomicBool::new(false);
static METAL_REFLEX: AtomicBool = AtomicBool::new(false);

/// LinuxHost, the toggle's third place: on the FEX runtime, every launch goes to MetalSharp Wine's Linux engine
/// (`wine -linuxhost`). The backend reports it as `linuxhost` in `GET /status`.
pub fn is_linuxhost() -> bool {
    is_fex() && LINUXHOST.load(Ordering::Relaxed)
}

/// Whether the installed MetalSharp Wine carries the Linux engine (`linuxhost_available` in `GET /status`).
pub fn linuxhost_available() -> bool {
    LINUXHOST_AVAILABLE.load(Ordering::Relaxed)
}

/// Whether the FEX runtime has the D3DMetal lane: the installed MetalSharp Wine carries Apple's arm64 D3DMetal
/// (`d3dmetal_available` in `GET /status`; an older backend leaves it out).
pub fn fex_has_d3dmetal() -> bool {
    FEX_D3DMETAL.load(Ordering::Relaxed)
}

/// Whether a game can run in Apple's CrossArchitecture instead of FEX: the installed MetalSharp Wine carries and loads
/// it, on macOS 27 (`crossarchitecture_available` in `GET /status`; an older backend leaves it out).
pub fn crossarchitecture_available() -> bool {
    is_fex() && CROSSARCHITECTURE.load(Ordering::Relaxed)
}

/// Whether the active runtime's Wine can keep a D3DMetal game's pipelines from one launch to the next
/// (`d3dmetal_cache_available` in `GET /status`; an older backend leaves it out).
pub fn d3dmetal_cache_available() -> bool {
    D3DMETAL_CACHE.load(Ordering::Relaxed)
}

/// Whether the installed Wine's Vulkan has Metal Reflex (`metal_reflex_available`; an older backend leaves it out).
pub fn metal_reflex_available() -> bool {
    METAL_REFLEX.load(Ordering::Relaxed)
}

/// Whether it can also give Metal's own shader cache more room instead (`d3dmetal_cache_native_available`).
pub fn d3dmetal_cache_native_available() -> bool {
    D3DMETAL_CACHE_NATIVE.load(Ordering::Relaxed)
}

/// Records the lane from a reply that has it (`/status`, `/runtime/state`); returns whether it came or went.
fn set_d3dmetal_from_reply(reply: &Value) -> bool {
    reply
        .get("d3dmetal_available")
        .and_then(Value::as_bool)
        .is_some_and(|available| FEX_D3DMETAL.swap(available, Ordering::Relaxed) != available)
}

/// Records LinuxHost from a reply that has it (`/status`, `/runtime/state`, `/runtime/linuxhost`).
pub fn set_linuxhost_from_reply(reply: &Value) {
    if let Some(on) = reply.get("linuxhost").and_then(Value::as_bool) {
        LINUXHOST.store(on, Ordering::Relaxed);
    }
    if let Some(available) = reply.get("linuxhost_available").and_then(Value::as_bool) {
        LINUXHOST_AVAILABLE.store(available, Ordering::Relaxed);
    }
}

/// True when the active Wine runtime is MetalSharp Wine (Arm64, FEX). A MetalSharp.app of either
/// build can run either runtime (the FEX | x86_64 toggle), so this follows the user's choice.
pub fn is_fex() -> bool {
    FEX.load(Ordering::Relaxed)
}

/// The active runtime's name: `fex` or `regular`.
pub fn name() -> &'static str {
    if is_fex() { "fex" } else { "regular" }
}

/// True when this MetalSharp.app is the FEX build (what updates download), whichever runtime is active.
pub fn app_is_fex() -> bool {
    APP_FEX.load(Ordering::Relaxed)
}

/// This MetalSharp.app's build: `fex` or `regular`.
pub fn app_name() -> &'static str {
    if app_is_fex() { "fex" } else { "regular" }
}

/// Records the active runtime (`variant`) and the app's build (`app_variant`) from a `/status`
/// reply. A reply without them (an older backend) is the regular build, whose runtime is its own.
/// Returns whether the active runtime or its lanes changed, so lane lists built for the old one get rebuilt.
pub fn set_from_reply(reply: &Value) -> bool {
    set_linuxhost_from_reply(reply);
    for (key, flag) in [
        ("crossarchitecture_available", &CROSSARCHITECTURE),
        ("d3dmetal_cache_available", &D3DMETAL_CACHE),
        ("d3dmetal_cache_native_available", &D3DMETAL_CACHE_NATIVE),
        ("metal_reflex_available", &METAL_REFLEX),
    ] {
        if let Some(available) = reply.get(key).and_then(Value::as_bool) {
            flag.store(available, Ordering::Relaxed);
        }
    }
    let lanes_changed = set_d3dmetal_from_reply(reply);
    store_reply(&FEX, &APP_FEX, reply) || lanes_changed
}

fn store_reply(fex_flag: &AtomicBool, app_flag: &AtomicBool, reply: &Value) -> bool {
    let fex = reply_is(reply, "variant");
    let was_fex = fex_flag.swap(fex, Ordering::Relaxed);
    let app = if reply.get("app_variant").is_some() {
        reply_is(reply, "app_variant")
    } else {
        fex
    };
    app_flag.store(app, Ordering::Relaxed);
    was_fex != fex
}

fn reply_is(reply: &Value, key: &str) -> bool {
    reply
        .get(key)
        .and_then(Value::as_str)
        .is_some_and(|variant| variant.eq_ignore_ascii_case("fex"))
}

/// The x86_64 runtime's lanes: MetalSharp Wine's (Mullion, VKD3D / DXVK, OpenGL on WineMetalGL) and D3DMetal. VKD3D / DXVK is one lane: VKD3D-Proton's D3D12 with the full DXVK (D3D11 to D3D8).
/// The graphics menus show both runtimes' lanes in one order: D3DMetal, Mullion, VKD3D / DXVK, OpenGL, MetalVR.
pub const X86_64_PIPELINE_OPTIONS: [(&str, &str); 5] = [
    ("d3dmetal", "D3DMetal"),
    ("dxmt", "Mullion (DXMT)"),
    ("vkd3d", "VKD3D / DXVK"),
    // Wine's own Direct3D on OpenGL, which WineMetalGL runs on Metal
    ("wine_bare", "OpenGL"),
    // Mullion with MetalVR: the VR server starts before the game, and SteamVR and OpenXR find the headset
    ("metalvr", "MetalVR"),
];

/// On the x86_64 runtime GPTK reads as D3DMetal, DXVK and the D3D9 route as VKD3D / DXVK, 32-bit
/// DXMT as Mullion and Wine's own Direct3D as OpenGL, as the backend runs them. A saved Mono/FNA lane, which is
/// gone, reads as Mullion.
pub fn x86_64_pipeline(id: &str) -> &str {
    match id {
        "m13" | "gptk" => "d3dmetal",
        "d3d9" | "m9" | "dxvk" | "dxvk_32" => "vkd3d",
        "dxmt_32" | "m10" | "m11" | "m10_32" | "m11_32" | "fna_arm64" | "fna_x86"
        | "fna_mono_xna" | "mono_fna_xna" => "dxmt",
        "m32" | "wine" => "wine_bare",
        other => other,
    }
}

/// The pipelines a game can pick on FEX; D3DMetal only where the installed MetalSharp Wine carries it
/// (`fex_pipeline_options`). GPTK reads as D3DMetal, and the D3D9 route is not part of it. VKD3D / DXVK is one
/// lane, as on x86_64:
/// MetalSharp Wine (since 9.0) runs VKD3D-Proton's D3D12 with the full DXVK (D3D11 to D3D3, 64- and 32-bit) in it.
const FEX_PIPELINE_OPTIONS: [(&str, &str); 5] = [
    // Apple's D3DMetal (Game Porting Toolkit 4.0 beta 4 and later), run by MetalSharp Wine itself. First, so that a
    // runtime without it has the rest (`fex_lanes`)
    ("d3dmetal", "D3DMetal"),
    ("dxmt", "Mullion (DXMT)"),
    ("vkd3d", "VKD3D / DXVK"),
    // Wine's own Direct3D on OpenGL (WineMetalGL), with the game asked for its OpenGL renderer.
    ("wine_bare", "OpenGL"),
    // Mullion with MetalVR: the VR server starts before the game, and SteamVR and OpenXR find the headset
    ("metalvr", "MetalVR"),
];

/// The lanes a game can pick on FEX now.
pub fn fex_pipeline_options() -> &'static [(&'static str, &'static str)] {
    fex_lanes(fex_has_d3dmetal())
}

fn fex_lanes(d3dmetal: bool) -> &'static [(&'static str, &'static str)] {
    &FEX_PIPELINE_OPTIONS[if d3dmetal { 0 } else { 1 }..]
}

/// A lane list in the order the graphics menus show (`lanes`'); an id that is no lane goes last, where it was.
fn in_menu_order(
    mut options: Vec<(String, String)>,
    lanes: &[(&str, &str)],
) -> Vec<(String, String)> {
    options.sort_by_key(|(id, _)| {
        lanes
            .iter()
            .position(|(lane, _)| lane == id)
            .unwrap_or(lanes.len())
    });
    options
}

/// On FEX the backend runs DXVK and the D3D9 route on the VKD3D / DXVK lane, as it does D3DMetal and GPTK where
/// MetalSharp Wine carries no D3DMetal, and 32-bit DXMT on Mullion, so a saved or recommended pipeline of one of
/// those reads as that lane, as does a saved Mono/FNA lane (gone), on Mullion. Every other id is unchanged.
pub fn fex_pipeline(id: &str) -> &str {
    fex_lane(id, fex_has_d3dmetal())
}

fn fex_lane(id: &str, d3dmetal: bool) -> &str {
    match id {
        "d3dmetal" | "m13" | "gptk" if d3dmetal => "d3dmetal",
        "d3dmetal" | "m13" | "gptk" | "d3d9" | "m9" | "dxvk" | "dxvk_32" => "vkd3d",
        "dxmt_32" | "m10" | "m11" | "m10_32" | "m11_32" | "fna_arm64" | "fna_x86"
        | "fna_mono_xna" | "mono_fna_xna" => "dxmt",
        "m32" | "wine" => "wine_bare",
        other => other,
    }
}

/// The FEX label for a pipeline id, after `fex_pipeline`.
pub fn fex_pipeline_label(id: &str) -> Option<&'static str> {
    let id = fex_pipeline(id);
    fex_pipeline_options()
        .iter()
        .find(|(pid, _)| *pid == id)
        .map(|(_, label)| *label)
}

/// A backend-provided pipeline list as FEX shows it: GPTK, D3D9 and a D3DMetal it doesn't have fold into their FEX
/// lanes (each shown once), every known id gets its FEX label, and the lanes are in the menus' order.
pub fn fex_options(options: impl IntoIterator<Item = (String, String)>) -> Vec<(String, String)> {
    let mut seen = std::collections::HashSet::new();
    let options = options
        .into_iter()
        .map(|(id, label)| match fex_pipeline_label(&id) {
            Some(fex_label) => (fex_pipeline(&id).to_owned(), fex_label.to_owned()),
            None => (id, label),
        })
        .filter(|(id, _)| seen.insert(id.clone()))
        .collect();
    in_menu_order(options, &FEX_PIPELINE_OPTIONS)
}

/// A backend-provided pipeline list as the x86_64 runtime shows it: DXVK and D3D9 fold into VKD3D / DXVK and 32-bit
/// DXMT into Mullion (each shown once, `x86_64_pipeline`), every lane gets its label, and the lanes are in the menus'
/// order. An older backend's Game Jolt list (VKD3D, DXMT, DXMT(32), D3D9) reads as today's lanes.
pub fn x86_64_options(
    options: impl IntoIterator<Item = (String, String)>,
) -> Vec<(String, String)> {
    let mut seen = std::collections::HashSet::new();
    let options = options
        .into_iter()
        .map(|(id, label)| {
            let lane = x86_64_pipeline(&id);
            match X86_64_PIPELINE_OPTIONS.iter().find(|(pid, _)| *pid == lane) {
                Some((pid, lane_label)) => ((*pid).to_owned(), (*lane_label).to_owned()),
                None => (id, label),
            }
        })
        .filter(|(id, _)| seen.insert(id.clone()))
        .collect();
    in_menu_order(options, &X86_64_PIPELINE_OPTIONS)
}

/// Where MetalSharp Wine carries no D3DMetal, FEX keeps the Sharp tools' D3DMetal flow: Apple's Game Porting Toolkit
/// in its own prefix, through Rosetta. These name it so.
pub const FEX_GPTK_LABEL: &str = "GPTK (Rosetta)";
pub const FEX_GPTK_PLAY_LABEL: &str = tn!("Play with GPTK (Rosetta)");

/// The Wine the backend runs, for the Settings backend row.
pub const FEX_WINE_LABEL: &str = "MetalSharp Wine (Arm64, FEX)";

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn missing_or_regular_variant_is_regular() {
        assert!(!reply_is(&json!({"ok": true}), "variant"));
        assert!(!reply_is(
            &json!({"ok": true, "variant": "regular"}),
            "variant"
        ));
        assert!(!reply_is(&json!({"ok": true, "variant": null}), "variant"));
        assert!(reply_is(&json!({"ok": true, "variant": "fex"}), "variant"));
    }

    #[test]
    fn store_reply_reports_a_runtime_switch() {
        let fex = AtomicBool::new(true);
        let app = AtomicBool::new(true);
        let regular = json!({"ok": true, "variant": "regular", "app_variant": "regular"});
        assert!(store_reply(&fex, &app, &regular));
        assert!(!fex.load(Ordering::Relaxed));
        assert!(!app.load(Ordering::Relaxed));
        assert!(!store_reply(&fex, &app, &regular));
        assert!(store_reply(
            &fex,
            &app,
            &json!({"ok": true, "variant": "fex"})
        ));
        assert!(app.load(Ordering::Relaxed));
    }

    #[test]
    fn rosetta_only_pipelines_read_as_fex_lanes() {
        for id in ["dxmt", "dxmt_32"] {
            assert_eq!(fex_pipeline(id), "dxmt");
            assert_eq!(fex_pipeline_label(id), Some("Mullion (DXMT)"));
        }
        for id in ["d3dmetal", "m13", "vkd3d", "d3d9", "m9", "dxvk", "dxvk_32"] {
            assert_eq!(fex_pipeline_label(id), Some("VKD3D / DXVK"), "{id}");
        }
        assert!(FEX_PIPELINE_OPTIONS.iter().all(|(id, _)| *id != "dxvk"));
        assert_eq!(fex_pipeline_label("wine_bare"), Some("OpenGL"));
        assert_eq!(fex_pipeline_label("auto"), None);
    }

    // The lane is there only where the installed MetalSharp Wine carries Apple's arm64 D3DMetal
    #[test]
    fn d3dmetal_is_a_fex_lane_where_wine_carries_it() {
        let ids =
            |d3dmetal| -> Vec<&str> { fex_lanes(d3dmetal).iter().map(|(id, _)| *id).collect() };
        assert_eq!(ids(false), ["dxmt", "vkd3d", "wine_bare", "metalvr"]);
        assert_eq!(
            ids(true),
            ["d3dmetal", "dxmt", "vkd3d", "wine_bare", "metalvr"]
        );
        // the x86_64 runtime's menu is the same, in the same order
        assert_eq!(fex_lanes(true), X86_64_PIPELINE_OPTIONS);
        for id in ["d3dmetal", "m13", "gptk"] {
            assert_eq!(fex_lane(id, true), "d3dmetal", "{id}");
            assert_eq!(fex_lane(id, false), "vkd3d", "{id}");
        }
        for id in ["d3d9", "dxvk", "vkd3d"] {
            assert_eq!(fex_lane(id, true), "vkd3d", "{id}");
        }
    }

    // #822: Game Jolt's lists from a backend before 1.6 (or one that kept them) show as the runtime's lanes
    #[test]
    fn older_lane_lists_read_as_todays_lanes() {
        let old = |ids: &[(&str, &str)]| -> Vec<(String, String)> {
            ids.iter()
                .map(|(id, label)| ((*id).to_owned(), (*label).to_owned()))
                .collect()
        };
        let x86 = x86_64_options(old(&[
            ("d3dmetal", "D3DMetal"),
            ("vkd3d", "VKD3D"),
            ("dxmt", "DXMT"),
            ("dxmt_32", "DXMT(32)"),
            ("d3d9", "D3D9"),
        ]));
        assert_eq!(
            x86,
            old(&[
                ("d3dmetal", "D3DMetal"),
                ("dxmt", "Mullion (DXMT)"),
                ("vkd3d", "VKD3D / DXVK"),
            ])
        );
        let fex = fex_options(old(&[
            ("dxmt", "Mullion (DXMT)"),
            ("vkd3d", "VKD3D-Proton"),
            ("dxvk", "DXVK"),
            ("wine_bare", "OpenGL"),
        ]));
        assert_eq!(
            fex,
            old(&[
                ("dxmt", "Mullion (DXMT)"),
                ("vkd3d", "VKD3D / DXVK"),
                ("wine_bare", "OpenGL"),
            ])
        );
    }

    // The Mono/FNA lane is gone: a saved one reads as Mullion, and the old Wine lane as OpenGL, on both runtimes
    #[test]
    fn saved_fna_lanes_read_as_mullion_and_m32_as_opengl() {
        for id in ["fna_arm64", "fna_x86", "fna_mono_xna", "mono_fna_xna"] {
            assert_eq!(x86_64_pipeline(id), "dxmt", "{id}");
            assert_eq!(fex_pipeline(id), "dxmt", "{id}");
        }
        assert_eq!(x86_64_pipeline("m32"), "wine_bare");
        assert_eq!(fex_pipeline("m32"), "wine_bare");
    }

    #[test]
    fn x86_64_runs_dxvk_on_the_vkd3d_dxvk_lane() {
        assert!(X86_64_PIPELINE_OPTIONS.iter().all(|(id, _)| *id != "dxvk"));
        assert!(X86_64_PIPELINE_OPTIONS.contains(&("vkd3d", "VKD3D / DXVK")));
        for id in ["dxvk", "dxvk_32", "d3d9", "m9", "vkd3d"] {
            assert_eq!(x86_64_pipeline(id), "vkd3d", "{id}");
        }
    }
}
