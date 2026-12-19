//! Game Settings > Graphics > Mullion: switches for Mullion's features a player may want per game, kept as variables
//! in the game's own environment variables (`/game-tuning`'s `env`), so Advanced's list shows what a switch did and a
//! variable added there turns its switch on. Mullion reads them where it starts (Direct3D 10 to 12 on the DXMT and
//! Mullion routes); other routes ignore them. The display log (#834) is a switch of the same kind, for Wine, on any
//! route, and is in Advanced.

/// One switch: its variable, the value that turns it on, and whether it is on without the variable.
pub struct Switch {
    pub id: &'static str,
    pub title: &'static str,
    pub hint: &'static str,
    pub variable: &'static str,
    /// the value the switch sets when it is on, or (default_on) off
    pub value: &'static str,
    pub default_on: bool,
}

pub const SWITCHES: &[Switch] = &[
    Switch {
        id: "mullion-memory-saver",
        title: tn!("Memory saver"),
        hint: tn!(
            "A Direct3D 12 game's large HDR textures take half the memory with lossy compression, at a small cost \
               in precision (M2 and later). For a game that runs out of memory on this Mac."
        ),
        variable: "MULLION_LOSSY_TEXTURES",
        value: "1",
        default_on: false,
    },
    Switch {
        id: "mullion-keep-wired",
        title: tn!("Keep memory ready while idle"),
        hint: tn!(
            "Keeps the game's GPU memory in place through pauses, loading screens and time in the background, so its \
               first frames after are not slow."
        ),
        variable: "MULLION_RESIDENCY_HEARTBEAT",
        value: "0",
        default_on: true,
    },
    Switch {
        id: "mullion-detailed-log",
        title: tn!("Detailed log"),
        hint: tn!(
            "Mullion's log also notes GPU errors, memory, slow shaders and late frames, for a problem report."
        ),
        variable: "MULLION_TRACE_GPU",
        value: "1",
        default_on: false,
    },
];

/// Game Settings > Advanced > Display log (#834): Wine's Mac driver traces for this game's launch log, on any route:
/// window frames and sizes, fullscreen, focus gained and lost, the app activated and deactivated, minimizing, and
/// display mode changes (winemac.drv's `macdrv` and `display` channels). Fixmes stay off, as without it.
pub const DISPLAY_LOG: Switch = Switch {
    id: "game-display-log",
    title: tn!("Display log"),
    hint: tn!(
        "The game's launch log also notes its window's size and position, fullscreen, focus and display mode \
           changes, for a problem report about the screen. It makes the log much longer."
    ),
    variable: "WINEDEBUG",
    value: "fixme-all,+macdrv,+display",
    default_on: false,
};

/// Game Settings > Graphics > CrossArchitecture: Apple's x86_64 emulator in place of FEX, for this game, on any route.
/// MetalSharp Wine's ntdll reads the variable where a program starts, and takes FEX where the emulator doesn't load.
/// Shown where the installed Wine has it (`variant::crossarchitecture_available`).
pub const CROSSARCHITECTURE: Switch = Switch {
    id: "game-setting-crossarchitecture",
    title: "CrossArchitecture",
    hint: tn!(
        "Runs the game's x86 code in Apple's CrossArchitecture, from the Game Porting Toolkit, instead of FEX: for a \
           game that crashes or runs badly on FEX. 64-bit games only; 32-bit ones stay on FEX. This game only."
    ),
    variable: "METALSHARP_CROSSARCHITECTURE",
    value: "1",
    default_on: false,
};

/// Game Settings > Graphics > RTX Remix: the ray tracing NVIDIA's RTX Remix needs from MoltenVK, for a game it was added
/// to. Remix is a `d3d9.dll` beside the game's program, which MetalSharp Wine loads ahead of its own on every route. The
/// game's variable wins over Settings' switch for every game, whichever way that is.
pub const RTX_REMIX: Switch = Switch {
    id: "game-setting-rtx-remix",
    title: "RTX Remix",
    hint: tn!(
        "For a Direct3D 9 game with NVIDIA's RTX Remix added to its folder: turns on the MoltenVK ray tracing that \
           Remix draws with. Experimental. This game only."
    ),
    variable: "MVK_CONFIG_ENABLE_EXPERIMENTAL_RAY_TRACING",
    value: "1",
    default_on: false,
};

/// Game Settings > Graphics > D3DMetal cache: what a D3DMetal game keeps from one launch to the next. MetalSharp Wine
/// reads the variable in the game (its docs/OPTIONS.md, "Pipeline cache"), and takes a value it doesn't know as off.
const D3DMETAL_CACHE: &str = "METALSHARP_PIPELINE_CACHE";

/// The cache's choices: the last only where the installed Wine has it (`variant::d3dmetal_cache_native_available`).
pub const D3DMETAL_CACHE_CHOICES: [(&str, &str); 3] = [
    (tn!("Off"), "0"),
    (tn!("Pipelines"), "1"),
    ("Metal 8 GB", "hack"),
];

/// The choice the text makes. `full`, which also keeps Metal 4's pipelines, is for Advanced's list and is none of them.
pub fn d3dmetal_cache(text: &str) -> &'static str {
    match value_of(text, D3DMETAL_CACHE).as_deref() {
        Some("1") => "1",
        Some("hack") => "hack",
        Some("full") => "full",
        _ => "0",
    }
}

/// The text with the cache set to a choice; off takes the variable out.
pub fn with_d3dmetal_cache(text: &str, choice: &str) -> String {
    with_variable(text, D3DMETAL_CACHE, (choice != "0").then_some(choice))
}

/// Game Settings > Graphics > Metal Reflex: MetalVulkan's low latency mode (its VK_NV_low_latency2), which starts
/// each frame late enough that it does not wait behind the one the GPU is drawing. MetalVulkan's MoltenVK reads the
/// variable in the game.
const METAL_REFLEX: &str = "METALSHARP_REFLEX";

/// Metal Reflex's choices: the game's own Reflex setting decides, always on, on with boost, or never.
pub const METAL_REFLEX_CHOICES: [(&str, &str); 4] = [
    (tn!("Game"), "game"),
    (tn!("On"), "1"),
    (tn!("Boost"), "2"),
    (tn!("Off"), "off"),
];

/// The choice the text makes; anything else is the game's.
pub fn metal_reflex(text: &str) -> &'static str {
    match value_of(text, METAL_REFLEX).as_deref() {
        Some("1") => "1",
        Some("2") => "2",
        Some("off") => "off",
        _ => "game",
    }
}

/// The text with Metal Reflex set to a choice; the game's takes the variable out.
pub fn with_metal_reflex(text: &str, choice: &str) -> String {
    with_variable(text, METAL_REFLEX, (choice != "game").then_some(choice))
}

/// The variables the detailed log sets beside its own.
const DETAILED_LOG_ALSO: &[&str] = &[
    "MULLION_TRACE_MEMORY",
    "MULLION_TRACE_SHADER",
    "MULLION_TRACE_PRESENT",
];

/// The value the text gives a variable, if it gives one.
pub fn value_of(text: &str, name: &str) -> Option<String> {
    crate::env_text::entries(text)?
        .into_iter()
        .rev()
        .filter(|entry| entry.name == name)
        .find_map(|entry| entry.value)
}

/// The text with a variable set to a value, or taken out (None), keeping every other variable as it was written.
pub fn with_variable(text: &str, name: &str, value: Option<&str>) -> String {
    match value {
        Some(value) => crate::env_text::added(text, &format!("{name}={value}")),
        None => crate::env_text::without(text, name),
    }
}

impl Switch {
    pub fn is_on(&self, text: &str) -> bool {
        match value_of(text, self.variable) {
            Some(value) => (value == self.value) != self.default_on,
            None => self.default_on,
        }
    }

    /// The text with the switch turned to `on`.
    pub fn turned(&self, text: &str, on: bool) -> String {
        let set = (on != self.default_on).then_some(self.value);
        let mut text = with_variable(text, self.variable, set);
        if self.variable == "MULLION_TRACE_GPU" {
            for also in DETAILED_LOG_ALSO {
                text = with_variable(&text, also, set);
            }
        }
        text
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_switch_adds_and_removes_only_its_variable() {
        let saver = &SWITCHES[0];
        let text = r#"DXVK_HUD=fps NAME="a value""#;
        assert!(!saver.is_on(text));
        let on = saver.turned(text, true);
        assert_eq!(
            on,
            r#"DXVK_HUD=fps NAME="a value" MULLION_LOSSY_TEXTURES=1"#
        );
        assert!(saver.is_on(&on));
        assert_eq!(saver.turned(&on, false), r#"DXVK_HUD=fps NAME="a value""#);
    }

    #[test]
    fn a_switch_on_by_default_writes_its_off_value() {
        let wired = &SWITCHES[1];
        assert!(wired.is_on(""));
        let off = wired.turned("", false);
        assert_eq!(off, "MULLION_RESIDENCY_HEARTBEAT=0");
        assert!(!wired.is_on(&off));
        assert_eq!(wired.turned(&off, true), "");
    }

    #[test]
    fn the_detailed_log_sets_its_categories_together() {
        let log = &SWITCHES[2];
        let on = log.turned("-WINEDEBUG", true);
        assert!(
            on.starts_with("-WINEDEBUG MULLION_TRACE_GPU=1")
                && on.contains("MULLION_TRACE_PRESENT=1")
        );
        assert_eq!(log.turned(&on, false), "-WINEDEBUG");
    }

    #[test]
    fn the_display_log_sets_wine_debug_only() {
        let text = "DXVK_HUD=fps";
        assert!(!DISPLAY_LOG.is_on(text));
        let on = DISPLAY_LOG.turned(text, true);
        assert_eq!(on, "DXVK_HUD=fps WINEDEBUG=fixme-all,+macdrv,+display");
        assert!(DISPLAY_LOG.is_on(&on));
        // another WINEDEBUG typed in is not the display log's
        assert!(!DISPLAY_LOG.is_on("WINEDEBUG=+seh"));
        assert_eq!(DISPLAY_LOG.turned(&on, false), "DXVK_HUD=fps");
    }

    #[test]
    fn crossarchitecture_sets_its_variable_only() {
        let on = CROSSARCHITECTURE.turned("DXVK_HUD=fps", true);
        assert_eq!(on, "DXVK_HUD=fps METALSHARP_CROSSARCHITECTURE=1");
        assert!(CROSSARCHITECTURE.is_on(&on) && !CROSSARCHITECTURE.is_on("DXVK_HUD=fps"));
        assert_eq!(CROSSARCHITECTURE.turned(&on, false), "DXVK_HUD=fps");
    }

    #[test]
    fn rtx_remix_turns_on_ray_tracing_for_the_game() {
        let on = RTX_REMIX.turned("DXVK_HUD=fps", true);
        assert_eq!(
            on,
            "DXVK_HUD=fps MVK_CONFIG_ENABLE_EXPERIMENTAL_RAY_TRACING=1"
        );
        assert!(RTX_REMIX.is_on(&on) && !RTX_REMIX.is_on("DXVK_HUD=fps"));
        assert!(!RTX_REMIX.is_on("MVK_CONFIG_ENABLE_EXPERIMENTAL_RAY_TRACING=0"));
        assert_eq!(RTX_REMIX.turned(&on, false), "DXVK_HUD=fps");
    }

    #[test]
    fn metal_reflex_sets_its_variable_only() {
        assert_eq!(metal_reflex("DXVK_HUD=fps"), "game");
        for (_, choice) in METAL_REFLEX_CHOICES {
            let text = with_metal_reflex("DXVK_HUD=fps METALSHARP_REFLEX=2", choice);
            assert_eq!(metal_reflex(&text), choice);
            assert_eq!(with_metal_reflex(&text, "game"), "DXVK_HUD=fps");
        }
        assert_eq!(metal_reflex("METALSHARP_REFLEX=yes"), "game");
    }

    #[test]
    fn the_d3dmetal_cache_sets_its_variable_only() {
        assert_eq!(d3dmetal_cache("DXVK_HUD=fps"), "0");
        for (_, choice) in D3DMETAL_CACHE_CHOICES {
            let text = with_d3dmetal_cache("DXVK_HUD=fps METALSHARP_PIPELINE_CACHE=full", choice);
            assert_eq!(d3dmetal_cache(&text), choice);
            assert_eq!(with_d3dmetal_cache(&text, "0"), "DXVK_HUD=fps");
        }
        assert_eq!(
            with_d3dmetal_cache("", "hack"),
            "METALSHARP_PIPELINE_CACHE=hack"
        );
        // typed in Advanced: its own mode, and a value Wine takes as off
        assert_eq!(d3dmetal_cache("METALSHARP_PIPELINE_CACHE=full"), "full");
        assert_eq!(d3dmetal_cache("METALSHARP_PIPELINE_CACHE=yes"), "0");
    }

    #[test]
    fn a_removed_variable_turns_its_switch_back() {
        assert!(!SWITCHES[0].is_on("-MULLION_LOSSY_TEXTURES"));
        assert_eq!(
            with_variable(
                "-MULLION_LOSSY_TEXTURES A=1",
                "MULLION_LOSSY_TEXTURES",
                None
            ),
            "A=1"
        );
        assert_eq!(value_of(r#"X="1 2""#, "X").as_deref(), Some("1 2"));
    }
}
