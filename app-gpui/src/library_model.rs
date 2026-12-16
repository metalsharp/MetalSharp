//! Library data model and its pure rules: merging the launchers' lists into one library, ordering it, and the
//! lane (pipeline) helpers.
use serde::{Deserialize, Deserializer};
use serde_json::{Value, json};
use std::collections::HashMap;

fn lenient_string<'de, D: Deserializer<'de>>(d: D) -> Result<Option<String>, D::Error> {
    Ok(match Value::deserialize(d)? {
        Value::String(s) => Some(s),
        Value::Number(n) => Some(n.to_string()),
        _ => None,
    })
}

fn lenient_bool<'de, D: Deserializer<'de>>(d: D) -> Result<bool, D::Error> {
    Ok(matches!(Value::deserialize(d)?, Value::Bool(true)))
}

fn lenient_u64<'de, D: Deserializer<'de>>(d: D) -> Result<u64, D::Error> {
    Ok(match Value::deserialize(d)? {
        Value::Number(n) => n
            .as_u64()
            .or_else(|| n.as_f64().map(|f| f.max(0.0) as u64))
            .unwrap_or(0),
        Value::String(s) => s.parse().unwrap_or(0),
        _ => 0,
    })
}

#[derive(Clone, Debug, Default, Deserialize, PartialEq)]
pub struct PipelineOption {
    #[serde(default, deserialize_with = "lenient_string")]
    pub id: Option<String>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub name: Option<String>,
    #[serde(default, deserialize_with = "lenient_bool")]
    pub recommended: bool,
}

#[derive(Clone, Debug, Default, Deserialize, PartialEq)]
pub struct LibGame {
    /// A Sharp Library entry's engine choices (GOG, Epic, Windows Programs), from its deck entry.
    #[serde(skip)]
    pub deck_engine_options: Option<Vec<(String, String)>>,
    #[serde(default, deserialize_with = "lenient_u64")]
    pub appid: u64,
    #[serde(default)]
    pub name: String,
    #[serde(default, deserialize_with = "lenient_bool")]
    pub installed: bool,
    #[serde(default, deserialize_with = "lenient_string")]
    pub state: Option<String>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub cover_url: Option<String>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub header_url: Option<String>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub launch_method: Option<String>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub launch_method_name: Option<String>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub preferred_pipeline: Option<String>,
    #[serde(default)]
    pub available_pipelines: Option<Vec<PipelineOption>>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub wine_game_path: Option<String>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub executable_path: Option<String>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub bottle_id: Option<String>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub embedded_icon_path: Option<String>,
    #[serde(default, deserialize_with = "lenient_bool")]
    pub icon_pending: bool,
    #[serde(default, deserialize_with = "lenient_string")]
    pub ubisoft_artwork_url: Option<String>,
    /// The launcher's own cover art on disk (Battle.net's cached key art).
    #[serde(default, deserialize_with = "lenient_string")]
    pub card_art_path: Option<String>,
    #[serde(default, deserialize_with = "lenient_bool")]
    pub has_native_build: bool,
    #[serde(default, deserialize_with = "lenient_string")]
    pub source: Option<String>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub ubisoft_id: Option<String>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub rockstar_id: Option<String>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub battlenet_id: Option<String>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub epiclauncher_id: Option<String>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub game_dir: Option<String>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub last_played_at: Option<String>,
    #[serde(default, deserialize_with = "lenient_string")]
    pub last_played: Option<String>,
    /// When MetalSharp first saw the game fully downloaded (epoch seconds; Steam games), absent when unknown.
    #[serde(default, deserialize_with = "lenient_string")]
    pub installed_at: Option<String>,
    #[serde(default, deserialize_with = "lenient_u64")]
    pub playtime_2weeks: u64,
    #[serde(default, deserialize_with = "lenient_u64")]
    pub playtime_forever: u64,
    /// Bundled preview artwork (offline preview only).
    #[serde(skip)]
    pub preview_art: Option<(&'static str, &'static str)>,
    /// Sharp Library id of a GOG, Epic, Windows program or GameJolt entry.
    #[serde(skip)]
    pub external_id: Option<String>,
    /// The executable the backend launches a Windows program or Game Jolt game by, which its launch logs name.
    #[serde(skip)]
    pub launched_executable: Option<String>,
    /// Artwork cache key resolved by the Sharp Library.
    #[serde(skip)]
    pub art_key: Option<String>,
    /// An owned GOG or Epic game that is listed but not downloaded yet.
    #[serde(skip)]
    pub needs_install: bool,
    /// A Windows program's own launch settings, from its Sharp Library entry.
    #[serde(skip)]
    pub sharp_settings: Option<SharpAppSettings>,
}

/// A Windows program's launch arguments and its own display and controller choices (`window_mode`,
/// `game_resolution`, `controller_input` in the Sharp Library); None keeps the shared choice.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct SharpAppSettings {
    pub launch_args: Vec<String>,
    pub window_mode: Option<String>,
    pub game_resolution: Option<String>,
    pub controller_input: Option<String>,
}

/// Launch arguments typed on one line: split at spaces, with "double quotes" around an argument that has
/// spaces in it.
pub fn parse_launch_args(line: &str) -> Vec<String> {
    let mut args = Vec::new();
    let mut current = String::new();
    let (mut quoted, mut started) = (false, false);
    for ch in line.chars() {
        match ch {
            '"' => {
                quoted = !quoted;
                started = true;
            }
            c if c.is_whitespace() && !quoted => {
                if started {
                    args.push(std::mem::take(&mut current));
                    started = false;
                }
            }
            c => {
                current.push(c);
                started = true;
            }
        }
    }
    if started {
        args.push(current);
    }
    args
}

/// A resolution typed as "1600x900" ("1600 x 900" and "1600×900" too), as the backend keeps it; None when it
/// is not one it takes (config.h's MS_RESOLUTION_*).
pub fn parse_resolution(text: &str) -> Option<String> {
    let (width, height) = text.split_once(['x', 'X', '×', '*'])?;
    let side = |text: &str, minimum: u32| {
        let text = text.trim();
        text.bytes()
            .all(|digit| digit.is_ascii_digit())
            .then(|| text.parse::<u32>().ok())
            .flatten()
            .filter(|side| (minimum..=16384).contains(side))
    };
    Some(format!("{}x{}", side(width, 320)?, side(height, 200)?))
}

/// The arguments on one line, as `parse_launch_args` reads them back.
pub fn format_launch_args(args: &[String]) -> String {
    args.iter()
        .map(|arg| {
            if arg.is_empty() || arg.chars().any(char::is_whitespace) {
                format!("\"{arg}\"")
            } else {
                arg.clone()
            }
        })
        .collect::<Vec<_>>()
        .join(" ")
}

impl LibGame {
    /// A game from a launcher MetalSharp runs itself (Ubisoft Connect, the
    /// Rockstar Games Launcher, Battle.net): the backend lists its graphics
    /// options and launches it through `/<launcher>/launch-game`.
    pub fn is_launcher_game(&self) -> bool {
        matches!(
            self.page(),
            LibraryPage::Ubisoft
                | LibraryPage::Rockstar
                | LibraryPage::BattleNet
                | LibraryPage::EpicLauncher
        )
    }
    /// The launcher's route prefix and this game's id field and value.
    fn launcher_route(&self) -> Option<(&'static str, &'static str, &Option<String>)> {
        match self.page() {
            LibraryPage::Ubisoft => Some(("ubisoft", "ubisoft_id", &self.ubisoft_id)),
            LibraryPage::Rockstar => Some(("rockstar", "rockstar_id", &self.rockstar_id)),
            LibraryPage::BattleNet => Some(("battlenet", "battlenet_id", &self.battlenet_id)),
            LibraryPage::EpicLauncher => {
                Some(("epiclauncher", "epiclauncher_id", &self.epiclauncher_id))
            }
            _ => None,
        }
    }
    /// Endpoint and body that save this game's chosen executable.
    pub fn save_executable_request(&self, path: &str) -> (String, Value) {
        match self.page() {
            LibraryPage::Gog => {
                return (
                    "/sharp-library/gog/save-executable".into(),
                    serde_json::json!({"productId": self.external_id, "executablePath": path}),
                );
            }
            // the Sharp Library's entry, and a Game Jolt game's choice among its folder's programs
            LibraryPage::WindowsPrograms => {
                return (
                    "/sharp-library/save-executable".into(),
                    serde_json::json!({"id": self.external_id, "executablePath": path}),
                );
            }
            LibraryPage::GameJolt => {
                return (
                    "/gamejolt/save-executable".into(),
                    serde_json::json!({"id": self.external_id, "executablePath": path}),
                );
            }
            _ => {}
        }
        match self.launcher_route() {
            Some((route, key, id)) => (
                format!("/{route}/save-executable"),
                serde_json::json!({key: id, "executablePath": path}),
            ),
            None => (
                "/steam/save-executable".into(),
                serde_json::json!({"appid": self.appid, "executablePath": path}),
            ),
        }
    }
    /// The backend's key for this game's Game Settings > Advanced (`/game-tuning`): the launcher and its
    /// own id for the game, as the executable overrides are keyed.
    pub fn tuning_key(&self) -> Option<(&'static str, String)> {
        let (provider, id) = match self.page() {
            LibraryPage::Steam => ("steam", (self.appid != 0).then(|| self.appid.to_string())),
            LibraryPage::Ubisoft
            | LibraryPage::Rockstar
            | LibraryPage::BattleNet
            | LibraryPage::EpicLauncher => {
                let (route, _, id) = self.launcher_route()?;
                (route, id.clone())
            }
            LibraryPage::Gog => ("gog", self.external_id.clone()),
            LibraryPage::WindowsPrograms => ("windows", self.external_id.clone()),
            LibraryPage::GameJolt => ("gamejolt", self.external_id.clone()),
            LibraryPage::Logs => return None,
        };
        id.filter(|id| !id.is_empty()).map(|id| (provider, id))
    }
    /// The game as the backend finds its shader caches by (`/cache/game-size` and `/cache/game-clear`): a Steam
    /// game's app id, and any game's folder and program.
    pub fn cache_request(&self) -> Value {
        let on_mac = |paths: [&Option<String>; 2]| {
            paths
                .into_iter()
                .flatten()
                .find(|path| path.starts_with('/'))
                .cloned()
                .unwrap_or_default()
        };
        let page = self.page();
        json!({
            "appid": if page == LibraryPage::Steam { self.appid } else { 0 },
            "gamejolt": page == LibraryPage::GameJolt,
            "gameDir": on_mac([&self.game_dir, &self.wine_game_path]),
            "executable": on_mac([&self.launched_executable, &self.executable_path]),
        })
    }
    /// The backend's name for this game as a standalone app (`/pack-app/*`): its kind and id.
    /// None for a game that is not installed or a native macOS build.
    pub fn packed_app_ref(&self) -> Option<(&'static str, String)> {
        if !self.installed || self.needs_install || self.has_native_build {
            return None;
        }
        let id = |id: &Option<String>| id.clone().filter(|id| !id.is_empty());
        match self.page() {
            LibraryPage::Steam => (self.appid > 0).then(|| ("steam", self.appid.to_string())),
            LibraryPage::Ubisoft | LibraryPage::Rockstar | LibraryPage::BattleNet => {
                let (route, _, store_id) = self.launcher_route()?;
                Some((route, id(store_id)?))
            }
            // The backend's standalone apps start these through the Epic Games Launcher.
            LibraryPage::EpicLauncher => Some(("epic", id(&self.epiclauncher_id)?)),
            LibraryPage::Gog => Some(("gog", id(&self.external_id)?)),
            LibraryPage::GameJolt => Some(("gamejolt", id(&self.external_id)?)),
            LibraryPage::WindowsPrograms => Some(("windows", id(&self.external_id)?)),
            LibraryPage::Logs => None,
        }
    }
    /// A non-Steam game the user added to Wine Steam (shortcuts.vdf).
    pub fn is_shortcut(&self) -> bool {
        self.source.as_deref() == Some("steam_shortcut")
    }
    pub fn str_or<'a>(value: &'a Option<String>) -> &'a str {
        value.as_deref().unwrap_or("")
    }
    pub fn launch_method(&self) -> &str {
        Self::str_or(&self.launch_method)
    }
    pub fn preferred_pipeline(&self) -> &str {
        Self::str_or(&self.preferred_pipeline)
    }
    pub fn bottle_id(&self) -> String {
        self.bottle_id
            .clone()
            .filter(|id| !id.is_empty())
            .unwrap_or_else(|| format!("steam_{}", self.appid))
    }
    /// Library identity used for selection: each launcher's app ids live in
    /// their own namespace in the backend.
    pub fn key(&self) -> (LibraryPage, u64) {
        (self.page(), self.appid)
    }
    /// Public addresses of the game's cover, best first: its store's own, then Steam's for a Steam game.
    pub fn public_art(&self) -> Vec<String> {
        let steam = self.page() == LibraryPage::Steam && !self.is_shortcut();
        let asset = |name| steam.then(|| crate::artwork::steam_cdn(self.appid, name));
        [
            self.cover_url.clone(),
            asset("library_600x900"),
            self.header_url.clone(),
            asset("header"),
            self.ubisoft_artwork_url.clone(),
        ]
        .into_iter()
        .flatten()
        .filter(|url| url.starts_with("https://"))
        .collect()
    }
    /// The game's name in the saved list of hidden games: its page and id.
    pub fn hide_key(&self) -> String {
        format!("{}:{}", self.page().storage_id(), self.appid)
    }
    /// The sidebar page this game is listed on. Steam copies of games that
    /// run through Ubisoft Connect or the Rockstar launcher stay on Steam.
    /// A Steam copy of a Rockstar Games title: listed on the Rockstar page too, where it
    /// stays a Steam game, so it launches through Steam with the Steam prefix's patches.
    pub fn is_steam_rockstar(&self) -> bool {
        self.page() == LibraryPage::Steam && ROCKSTAR_STEAM_APPIDS.contains(&self.appid)
    }

    /// Whether this game is listed on `page`.
    pub fn on_page(&self, page: LibraryPage) -> bool {
        self.page() == page
            || (page == LibraryPage::Rockstar && self.installed && self.is_steam_rockstar())
    }

    pub fn page(&self) -> LibraryPage {
        match self.source.as_deref() {
            Some("ubisoft") => LibraryPage::Ubisoft,
            Some("battlenet") => LibraryPage::BattleNet,
            Some("rockstar") => LibraryPage::Rockstar,
            Some("gog") => LibraryPage::Gog,
            Some("epiclauncher") => LibraryPage::EpicLauncher,
            Some("windows") => LibraryPage::WindowsPrograms,
            Some("gamejolt") => LibraryPage::GameJolt,
            _ => LibraryPage::Steam,
        }
    }
}

/// Rockstar Games titles on Steam.
const ROCKSTAR_STEAM_APPIDS: [u64; 17] = [
    12100,   // Grand Theft Auto III
    12110,   // Grand Theft Auto: Vice City
    12120,   // Grand Theft Auto: San Andreas
    12140,   // Max Payne
    12150,   // Max Payne 2: The Fall of Max Payne
    12200,   // Bully: Scholarship Edition
    12210,   // Grand Theft Auto IV: The Complete Edition
    12220,   // Manhunt
    110800,  // L.A. Noire
    204100,  // Max Payne 3
    271590,  // Grand Theft Auto V Legacy
    1174180, // Red Dead Redemption 2
    1546970, // Grand Theft Auto: Vice City – The Definitive Edition
    1546990, // Grand Theft Auto III – The Definitive Edition
    1547000, // Grand Theft Auto: San Andreas – The Definitive Edition
    2668510, // Red Dead Redemption
    3240220, // Grand Theft Auto V Enhanced
];

/// Sidebar pages, in sidebar order. Logs is pinned to the sidebar's bottom.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Hash, PartialOrd, Ord)]
pub enum LibraryPage {
    #[default]
    Steam,
    Ubisoft,
    BattleNet,
    Rockstar,
    Gog,
    /// Epic Games: the Epic Games Launcher (the Windows app) and the games it installs.
    EpicLauncher,
    WindowsPrograms,
    /// Game Jolt games, which were a source on the Windows Programs page's Collection (#822).
    GameJolt,
    Logs,
}

impl LibraryPage {
    pub const LAUNCHERS: [Self; 8] = [
        Self::Steam,
        Self::Ubisoft,
        Self::BattleNet,
        Self::Rockstar,
        Self::Gog,
        Self::EpicLauncher,
        Self::GameJolt,
        Self::WindowsPrograms,
    ];
    /// The page's name as the user reads it.
    pub fn label(self) -> &'static str {
        match self {
            Self::WindowsPrograms => t!("Windows Programs"),
            Self::Logs => t!("Logs"),
            page => page.english_label(),
        }
    }
    /// The page's name in English, for what is kept on disk (a folder's name).
    pub fn english_label(self) -> &'static str {
        match self {
            Self::Steam => "Steam",
            Self::Ubisoft => "Ubisoft",
            Self::BattleNet => "Battle.net",
            Self::Rockstar => "Rockstar",
            Self::Gog => "GOG",
            Self::EpicLauncher => "Epic Games",
            Self::WindowsPrograms => "Windows Programs",
            Self::GameJolt => "Game Jolt",
            Self::Logs => "Logs",
        }
    }
    pub fn icon(self) -> &'static str {
        match self {
            Self::Steam => "icon-steam.svg",
            Self::Ubisoft => "icon-ubisoft.svg",
            Self::BattleNet => "icon-battlenet.svg",
            Self::Rockstar => "icon-rockstar.svg",
            Self::Gog => "source-gog.svg",
            Self::EpicLauncher => "source-epic.svg",
            Self::WindowsPrograms => "icon-windows.svg",
            Self::GameJolt => "icon-bolt.svg",
            Self::Logs => "icon-logs.svg",
        }
    }
    pub fn storage_id(self) -> &'static str {
        match self {
            Self::Steam => "steam",
            Self::Ubisoft => "ubisoft",
            Self::BattleNet => "battlenet",
            Self::Rockstar => "rockstar",
            Self::Gog => "gog",
            Self::EpicLauncher => "epic",
            Self::WindowsPrograms => "windows",
            Self::GameJolt => "gamejolt",
            Self::Logs => "logs",
        }
    }
    pub fn from_storage_id(id: &str) -> Option<Self> {
        // Earlier builds kept the Epic Games Launcher's page under "epiclauncher".
        let id = if id == "epiclauncher" { "epic" } else { id };
        Self::LAUNCHERS
            .into_iter()
            .chain([Self::Logs])
            .find(|page| page.storage_id() == id)
    }
    /// Pages whose Collection view is the Sharp Library source view.
    pub fn sharp_source(self) -> Option<&'static str> {
        match self {
            Self::Gog => Some("gog"),
            Self::WindowsPrograms => Some("installers"),
            Self::GameJolt => Some("gamejolt"),
            _ => None,
        }
    }
    /// Pages with a Library/Collection toggle.
    pub fn has_collection(self) -> bool {
        self == Self::Steam || self.sharp_source().is_some()
    }
}

pub fn parse_library(value: Option<&Value>) -> Option<Vec<LibGame>> {
    let value = value?;
    let games = value.get("games")?.as_array()?;
    Some(
        games
            .iter()
            .filter_map(|game| serde_json::from_value::<LibGame>(game.clone()).ok())
            .collect(),
    )
}

/// Steam and Ubisoft Connect games, each listed on its own page. A game
/// without a source is a Steam game.
pub fn merge_libraries(steam: Vec<LibGame>, ubisoft: Vec<LibGame>) -> Vec<LibGame> {
    let mut games = steam;
    games.extend(ubisoft.into_iter().map(|mut game| {
        if game.source.is_none() {
            game.source = Some("ubisoft".into());
        }
        game
    }));
    games
}

/// App id for a Sharp Library entry: the source in the top four bits keeps it
/// clear of Steam and Ubisoft ids and of the other sources.
pub fn external_appid(source: &str, id: &str) -> u64 {
    let tag: u64 = match source {
        "windows" => 0x9,
        "gamejolt" => 0xa,
        "gog" => 0xb,
        _ => 0xc,
    };
    let hash = id.bytes().fold(0xcbf2_9ce4_8422_2325u64, |hash, byte| {
        (hash ^ u64::from(byte)).wrapping_mul(0x0100_0000_01b3)
    });
    (tag << 60) | (hash & ((1 << 60) - 1))
}

fn parse_time(value: &Option<String>) -> i64 {
    // RFC3339-ish or epoch seconds; anything unparseable sorts as 0 like Date.parse NaN.
    let Some(value) = value.as_deref().filter(|v| !v.is_empty()) else {
        return 0;
    };
    if let Ok(n) = value.parse::<i64>() {
        return n * 1000;
    }
    0
}

/// When the game was last touched, in milliseconds: the latest of its local play history, the backend's last-played
/// times and when it finished downloading. Last played leads, unless a game was downloaded since.
pub fn recency(game: &LibGame, history: &HashMap<String, i64>) -> i64 {
    history
        .get(&game.appid.to_string())
        .copied()
        .unwrap_or(0)
        .max(parse_time(&game.last_played_at))
        .max(parse_time(&game.last_played))
        .max(parse_time(&game.installed_at))
}

/// LibraryView `liveGames`: installed only, the most recently played or downloaded first (`recency`), then
/// recent/total playtime, then name.
pub fn live_games(library: &[LibGame], history: &HashMap<String, i64>) -> Vec<LibGame> {
    let mut games: Vec<LibGame> = library.iter().filter(|g| g.installed).cloned().collect();
    games.sort_by(|a, b| {
        let (ar, br) = (recency(a, history), recency(b, history));
        if ar != br {
            return br.cmp(&ar);
        }
        let ap = a.playtime_2weeks * 100 + a.playtime_forever;
        let bp = b.playtime_2weeks * 100 + b.playtime_forever;
        bp.cmp(&ap)
            .then_with(|| a.name.to_lowercase().cmp(&b.name.to_lowercase()))
    });
    games
}

/// A page's own card order over `live_games`' order: the games the user placed come first, in their
/// places; games added since follow in their usual order.
pub fn apply_card_order(games: Vec<LibGame>, order: &[u64]) -> Vec<LibGame> {
    if order.is_empty() {
        return games;
    }
    let mut placed: Vec<Option<LibGame>> = vec![None; order.len()];
    let mut rest = Vec::new();
    for game in games {
        match order.iter().position(|appid| *appid == game.appid) {
            Some(slot) if placed[slot].is_none() => placed[slot] = Some(game),
            _ => rest.push(game),
        }
    }
    placed.into_iter().flatten().chain(rest).collect()
}

/// "Played 2h 5m" for a play time in minutes; None before a minute is played.
pub fn playtime_label(minutes: u64) -> Option<String> {
    match (minutes / 60, minutes % 60) {
        (0, 0) => None,
        (0, m) => Some(t!("Played {0}m", m)),
        (h, 0) => Some(t!("Played {0}h", h)),
        (h, m) => Some(t!("Played {0}h {1}m", h, m)),
    }
}

/// The x86_64 runtime's lanes (`variant::X86_64_PIPELINE_OPTIONS`).
pub const PIPELINE_OPTIONS: [(&str, &str); 5] = crate::variant::X86_64_PIPELINE_OPTIONS;

pub fn pipeline_label(id: &str) -> String {
    if crate::variant::is_fex() {
        return crate::variant::fex_pipeline_label(id)
            .unwrap_or(t!("Auto"))
            .to_owned();
    }
    let id = crate::variant::x86_64_pipeline(id);
    PIPELINE_OPTIONS
        .iter()
        .find(|(pid, _)| *pid == id)
        .map(|(_, label)| (*label).to_owned())
        .unwrap_or_else(|| t!("Auto").into())
}

pub fn normalize_pipeline(id: &str) -> String {
    if crate::variant::is_fex() {
        return match crate::variant::fex_pipeline_label(id) {
            Some(_) => crate::variant::fex_pipeline(id).to_owned(),
            None => "auto".into(),
        };
    }
    let id = crate::variant::x86_64_pipeline(id);
    if PIPELINE_OPTIONS.iter().any(|(pid, _)| *pid == id) {
        id.to_owned()
    } else {
        "auto".into()
    }
}

/// `gamePipelineOptions`: Ubisoft, Rockstar and Battle.net games take the backend's list, which is the
/// active runtime's lanes, as Steam games are offered them: D3DMetal (on FEX where MetalSharp Wine
/// carries it, `variant::fex_pipeline_options`), Mullion (DXMT), VKD3D / DXVK and OpenGL, in that order. GOG, Epic and
/// Windows programs use the runtime's list directly.
pub fn game_pipeline_options(game: &LibGame) -> Vec<(String, String)> {
    game_pipeline_options_for(game, crate::variant::is_fex())
}

fn game_pipeline_options_for(game: &LibGame, fex: bool) -> Vec<(String, String)> {
    let mut options = runtime_pipeline_options_for(game, fex);
    // MetalVR readies the VR server, SteamVR and the prefix's OpenXR runtime before a Steam game; other games keep
    // their own launch paths, so it is a Steam game's choice alone
    if game.page() != LibraryPage::Steam {
        options.retain(|(id, _)| id != "metalvr");
    }
    options
}

fn runtime_pipeline_options_for(game: &LibGame, fex: bool) -> Vec<(String, String)> {
    if let Some(options) = &game.deck_engine_options {
        return options.clone();
    }
    if fex {
        let options: Vec<(String, String)> = if game.is_launcher_game() {
            game.available_pipelines
                .clone()
                .unwrap_or_default()
                .into_iter()
                .filter_map(|option| Some((option.id?, option.name.unwrap_or_default())))
                .collect()
        } else {
            crate::variant::fex_pipeline_options()
                .iter()
                .map(|(id, label)| ((*id).to_owned(), (*label).to_owned()))
                .collect()
        };
        // The backend runs DXVK and D3D9 (and a D3DMetal this Wine lacks) on the VKD3D / DXVK lane here: show each
        // lane once.
        return crate::variant::fex_options(options);
    }
    if !game.is_launcher_game() {
        return PIPELINE_OPTIONS
            .iter()
            .map(|(id, label)| ((*id).to_owned(), (*label).to_owned()))
            .collect();
    }
    crate::variant::x86_64_options(
        game.available_pipelines
            .clone()
            .unwrap_or_default()
            .into_iter()
            .filter_map(|option| Some((option.id?, option.name.unwrap_or_default()))),
    )
}

/// `collectionPipelineValue` / featured watcher selection.
pub fn effective_pipeline(game: &LibGame) -> String {
    effective_pipeline_for(game, crate::variant::is_fex())
}

fn effective_pipeline_for(game: &LibGame, fex: bool) -> String {
    let effective = if !game.preferred_pipeline().is_empty() {
        game.preferred_pipeline()
    } else {
        game.launch_method()
    };
    let recommended = game
        .available_pipelines
        .as_ref()
        .and_then(|options| options.iter().find(|option| option.recommended))
        .and_then(|option| option.id.clone())
        .unwrap_or_default();
    let options = game_pipeline_options_for(game, fex);
    // A saved or recommended pipeline reads as the lane it runs on, on either runtime (as Steam games' do).
    let fex_id = |id: String| {
        if fex {
            crate::variant::fex_pipeline(&id).to_owned()
        } else {
            crate::variant::x86_64_pipeline(&id).to_owned()
        }
    };
    // With neither, the lane the backend runs an unset game on, which on FEX is not the menu's first.
    let unset = if fex { "dxmt" } else { "d3dmetal" };
    [
        fex_id(effective.to_owned()),
        fex_id(recommended),
        unset.to_owned(),
    ]
    .into_iter()
    .find(|id| options.iter().any(|(option, _)| option == id))
    .or_else(|| options.first().map(|(id, _)| id.clone()))
    .unwrap_or_else(|| unset.into())
}

pub fn is_wine_steam_route(launch_method: &str) -> bool {
    let launch_method = launch_method.to_lowercase();
    // DXVK and Wine are FEX-only pipeline choices.
    if crate::variant::is_fex() && ["dxvk", "wine_bare"].contains(&launch_method.as_str()) {
        return true;
    }
    [
        "d3dmetal",
        "vkd3d",
        "d3d9",
        "dxmt",
        "dxmt_32",
        "metalvr",
        "steam",
        "wine_steam",
    ]
    .contains(&launch_method.as_str())
}

/// LibraryView `launchGame` endpoint + body selection.
pub fn launch_request(game: &LibGame) -> (String, Value) {
    let launch_method = if game.launch_method().is_empty() {
        "auto".to_owned()
    } else {
        game.launch_method().to_owned()
    };
    if let Some((route, key, id)) = game.launcher_route() {
        let pipeline = if !game.preferred_pipeline().is_empty() {
            Value::String(game.preferred_pipeline().to_owned())
        } else if !game.launch_method().is_empty() {
            Value::String(game.launch_method().to_owned())
        } else {
            Value::Null
        };
        return (
            format!("/{route}/launch-game"),
            serde_json::json!({"appid": game.appid, key: id, "pipeline": pipeline}),
        );
    }
    let endpoint = if game.has_native_build {
        "/steam/mac-launch-game"
    } else if is_wine_steam_route(&launch_method) {
        "/steam/launch-game"
    } else {
        "/game/launch-auto"
    };
    (
        endpoint.to_owned(),
        serde_json::json!({"appid": game.appid, "launchMethod": launch_method}),
    )
}

/// LibraryView `savePipeline` / `saveCollectionPipeline` route selection.
pub fn pipeline_save_request(game: &LibGame, pipeline: &str) -> (String, Value, u64) {
    if let Some((route, key, id)) = game.launcher_route() {
        (
            format!("/{route}/save-pipeline"),
            serde_json::json!({key: id, "pipeline": pipeline}),
            30_000,
        )
    } else if pipeline == "d3dmetal" && !crate::variant::is_fex() {
        // the x86_64 runtime's D3DMetal bottle; on FEX the lane is saved like any other
        (
            "/d3dmetal/bottles/save".into(),
            serde_json::json!({
                "appid": game.appid,
                "bottleId": game.bottle_id(),
                "name": game.name,
                "gameDir": LibGame::str_or(&game.wine_game_path),
            }),
            10 * 60 * 1000,
        )
    } else {
        (
            "/bottles/edit".into(),
            serde_json::json!({"id": game.bottle_id(), "name": game.name, "preferredPipeline": pipeline}),
            30_000,
        )
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn game(value: Value) -> LibGame {
        serde_json::from_value(value).unwrap()
    }

    #[test]
    fn packed_apps_name_games_by_kind_and_id() {
        let steam = game(json!({"appid": 220, "name": "Half-Life 2", "installed": true}));
        assert_eq!(steam.packed_app_ref(), Some(("steam", "220".to_owned())));
        let ubisoft = game(
            json!({"appid": 2147484283u64, "installed": true, "source": "ubisoft", "ubisoft_id": "635"}),
        );
        assert_eq!(
            ubisoft.packed_app_ref(),
            Some(("ubisoft", "635".to_owned()))
        );
        let battlenet = game(
            json!({"appid": 5, "installed": true, "source": "battlenet", "battlenet_id": "wow"}),
        );
        assert_eq!(
            battlenet.packed_app_ref(),
            Some(("battlenet", "wow".to_owned()))
        );
        let mut gog = game(json!({"appid": 9, "installed": true, "source": "gog"}));
        gog.external_id = Some("1207658924".into());
        assert_eq!(gog.packed_app_ref(), Some(("gog", "1207658924".to_owned())));
        let mut windows = game(json!({"appid": 10, "installed": true, "source": "windows"}));
        windows.external_id = Some("sharp_17".into());
        assert_eq!(
            windows.packed_app_ref(),
            Some(("windows", "sharp_17".to_owned()))
        );
        let mut gamejolt = game(json!({"appid": 14, "installed": true, "source": "gamejolt"}));
        gamejolt.external_id = Some("gamejolt_1a2b".into());
        assert_eq!(
            gamejolt.packed_app_ref(),
            Some(("gamejolt", "gamejolt_1a2b".to_owned()))
        );
        let native = game(json!({"appid": 11, "installed": true, "has_native_build": true}));
        assert_eq!(native.packed_app_ref(), None);
        let not_installed = game(json!({"appid": 12, "installed": false}));
        assert_eq!(not_installed.packed_app_ref(), None);
        let no_id = game(json!({"appid": 13, "installed": true, "source": "rockstar"}));
        assert_eq!(no_id.packed_app_ref(), None);
    }

    #[test]
    fn steam_rockstar_titles_are_on_the_rockstar_page_too() {
        let rdr2 =
            game(json!({"appid": 1174180u64, "name": "Red Dead Redemption 2", "installed": true}));
        assert!(rdr2.on_page(LibraryPage::Steam) && rdr2.on_page(LibraryPage::Rockstar));
        assert_eq!(rdr2.page(), LibraryPage::Steam);
        let owned = game(
            json!({"appid": 271590u64, "name": "Grand Theft Auto V Legacy", "installed": false}),
        );
        assert!(!owned.on_page(LibraryPage::Rockstar));
        let other = game(json!({"appid": 730u64, "name": "Counter-Strike 2", "installed": true}));
        assert!(!other.on_page(LibraryPage::Rockstar));
    }

    #[test]
    fn steam_shortcuts_launch_through_wine_steam() {
        let shortcut = game(json!({
            "appid": 3039101758u64, "name": "Soma", "installed": true,
            "source": "steam_shortcut", "gameid": "13052842659859660800",
            "launch_method": "steam", "cover_url": null
        }));
        assert!(shortcut.is_shortcut() && shortcut.page() == LibraryPage::Steam);
        assert_eq!(shortcut.key(), (LibraryPage::Steam, 3039101758));
        let (endpoint, body) = launch_request(&shortcut);
        assert_eq!(endpoint, "/steam/launch-game");
        assert_eq!(body["launchMethod"], "steam");
        assert_eq!(body["appid"], 3039101758u64);
        let routed = game(
            json!({"appid": 3039101758u64, "source": "steam_shortcut", "launch_method": "d3dmetal"}),
        );
        assert_eq!(launch_request(&routed).0, "/steam/launch-game");
        assert!(!game(json!({"appid": 400, "name": "Portal"})).is_shortcut());
    }

    #[test]
    fn steam_and_ubisoft_games_stay_on_their_own_pages() {
        let steam = vec![
            game(json!({"appid":1,"name":"Far Cry 5","installed":false})),
            game(json!({"appid":2,"name":"Portal","installed":true})),
            game(json!({"appid":3,"name":"Soma","installed":true,"source":"steam_shortcut"})),
        ];
        let ubisoft = vec![
            game(json!({"appid":900,"name":"Far Cry 5","installed":true,"ubisoft_id":5})),
            game(json!({"appid":2,"name":"portal ","installed":true,"source":"ubisoft"})),
        ];
        let merged = merge_libraries(steam, ubisoft);
        let pages: Vec<_> = merged.iter().map(|g| (g.appid, g.page())).collect();
        assert_eq!(
            pages,
            vec![
                (1, LibraryPage::Steam),
                (2, LibraryPage::Steam),
                (3, LibraryPage::Steam),
                (900, LibraryPage::Ubisoft),
                (2, LibraryPage::Ubisoft),
            ]
        );
        assert_ne!(merged[1].key(), merged[4].key());
        assert_eq!(merged[3].ubisoft_id.as_deref(), Some("5"));
    }

    // Epic Games: the Epic Games Launcher's games use its routes; the page keeps the id "epic"
    #[test]
    fn epic_games_launcher_games_use_its_routes() {
        let fortnite = game(
            json!({"appid": 268435457u64, "installed": true, "source": "epiclauncher",
            "epiclauncher_id": "Fortnite"}),
        );
        assert_eq!(fortnite.page(), LibraryPage::EpicLauncher);
        assert!(fortnite.is_launcher_game());
        let (path, body, _) = pipeline_save_request(&fortnite, "dxvk");
        assert_eq!(path, "/epiclauncher/save-pipeline");
        assert_eq!(
            body,
            json!({"epiclauncher_id": "Fortnite", "pipeline": "dxvk"})
        );
        assert_eq!(
            fortnite.tuning_key(),
            Some(("epiclauncher", "Fortnite".to_owned()))
        );
        assert_eq!(
            fortnite.packed_app_ref(),
            Some(("epic", "Fortnite".to_owned()))
        );
        assert_eq!(LibraryPage::EpicLauncher.storage_id(), "epic");
        assert_eq!(LibraryPage::EpicLauncher.label(), "Epic Games");
        for id in ["epic", "epiclauncher"] {
            assert_eq!(
                LibraryPage::from_storage_id(id),
                Some(LibraryPage::EpicLauncher)
            );
        }
    }

    #[test]
    fn rockstar_and_battlenet_games_use_their_launcher_routes() {
        let rockstar = game(json!({"appid": 1073741825u64, "source": "rockstar",
            "rockstar_id": "gta5", "preferred_pipeline": "d3dmetal"}));
        assert!(rockstar.is_launcher_game());
        assert_eq!(
            launch_request(&rockstar),
            (
                "/rockstar/launch-game".to_owned(),
                json!({"appid": 1073741825u64, "rockstar_id": "gta5", "pipeline": "d3dmetal"})
            )
        );
        let battlenet = game(json!({"appid": 536870913u64, "source": "battlenet",
            "battlenet_id": "prometheus"}));
        let (path, body, _) = pipeline_save_request(&battlenet, "dxmt");
        assert_eq!(path, "/battlenet/save-pipeline");
        assert_eq!(
            body,
            json!({"battlenet_id": "prometheus", "pipeline": "dxmt"})
        );
        assert_eq!(
            battlenet.save_executable_request("/x/Overwatch.exe").0,
            "/battlenet/save-executable"
        );
        // Windows programs and Game Jolt games save theirs in the Sharp Library, by its id for them
        for (source, endpoint) in [
            ("windows", "/sharp-library/save-executable"),
            ("gamejolt", "/gamejolt/save-executable"),
        ] {
            let mut sharp = game(json!({"appid": 9, "source": source}));
            sharp.external_id = Some("entry".into());
            assert_eq!(
                sharp.save_executable_request("/x/Game.exe"),
                (
                    endpoint.to_owned(),
                    json!({"id": "entry", "executablePath": "/x/Game.exe"})
                )
            );
        }
        let steam = game(json!({"appid": 400}));
        assert!(!steam.is_launcher_game());
        assert_eq!(
            steam.save_executable_request("/x").0,
            "/steam/save-executable"
        );
    }

    #[test]
    fn a_hidden_games_key_is_its_page_and_id() {
        assert_eq!(game(json!({"appid": 400})).hide_key(), "steam:400");
        let gog = game(json!({"appid": 9, "installed": true, "source": "gog"}));
        assert_eq!(
            gog.hide_key(),
            format!("{}:9", LibraryPage::Gog.storage_id())
        );
        // the Sharp Library's collections leave a game out by the id after the page
        assert_eq!(gog.hide_key().rsplit(':').next(), Some("9"));
    }

    #[test]
    fn tuning_keys_follow_each_launchers_ids() {
        assert_eq!(
            game(json!({"appid": 400})).tuning_key(),
            Some(("steam", "400".to_owned()))
        );
        assert_eq!(
            game(json!({"appid": 1, "source": "ubisoft", "ubisoft_id": "720"})).tuning_key(),
            Some(("ubisoft", "720".to_owned()))
        );
        assert_eq!(
            game(json!({"appid": 1, "source": "battlenet", "battlenet_id": "wow"})).tuning_key(),
            Some(("battlenet", "wow".to_owned()))
        );
        assert_eq!(
            game(json!({"appid": 1, "source": "rockstar"})).tuning_key(),
            None
        );
        for (source, provider) in [
            ("gog", "gog"),
            ("windows", "windows"),
            ("gamejolt", "gamejolt"),
        ] {
            let mut entry = game(json!({"appid": 1, "source": source}));
            assert_eq!(entry.tuning_key(), None);
            entry.external_id = Some("sharp_17".to_owned());
            assert_eq!(entry.tuning_key(), Some((provider, "sharp_17".to_owned())));
        }
    }

    #[test]
    fn external_ids_stay_apart_by_source() {
        let gog = external_appid("gog", "1207658924");
        assert_eq!(gog, external_appid("gog", "1207658924"));
        assert_ne!(gog, external_appid("epic", "1207658924"));
        assert_eq!(gog >> 60, 0xb);
        assert!(external_appid("windows", "sharp_1") > u64::from(u32::MAX));
    }

    #[test]
    fn sources_map_to_sidebar_pages() {
        for (source, page) in [
            ("battlenet", LibraryPage::BattleNet),
            ("rockstar", LibraryPage::Rockstar),
            ("gog", LibraryPage::Gog),
            ("epiclauncher", LibraryPage::EpicLauncher),
            ("windows", LibraryPage::WindowsPrograms),
            ("gamejolt", LibraryPage::GameJolt),
        ] {
            assert_eq!(game(json!({"appid": 1, "source": source})).page(), page);
        }
        for page in LibraryPage::LAUNCHERS
            .into_iter()
            .chain([LibraryPage::Logs])
        {
            assert_eq!(LibraryPage::from_storage_id(page.storage_id()), Some(page));
        }
        assert!(LibraryPage::Steam.has_collection() && LibraryPage::Gog.has_collection());
        assert!(!LibraryPage::Ubisoft.has_collection() && !LibraryPage::Logs.has_collection());
    }

    #[test]
    fn synced_owned_games_remain_available_outside_the_installed_library() {
        let response = json!({"ok": true, "library": {"games": [
            {"appid": 400, "name": "Portal", "installed": true, "state": "installed"},
            {
                "appid": 620, "name": "Portal 2", "installed": false, "state": "not_installed",
                "cover_url": "https://steamcdn-a.akamaihd.net/steam/apps/620/library_600x900.jpg",
                "header_url": "https://steamcdn-a.akamaihd.net/steam/apps/620/header.jpg",
                "wine_game_path": null, "executable_path": null, "bottle_id": null
            }
        ]}});
        let library = merge_libraries(parse_library(response.get("library")).unwrap(), Vec::new());
        assert_eq!(library.len(), 2);
        let owned = &library[1];
        assert_eq!(owned.appid, 620);
        assert!(!owned.installed && owned.page() == LibraryPage::Steam);
        assert_eq!(owned.state.as_deref(), Some("not_installed"));
        assert_eq!(
            owned.cover_url,
            response["library"]["games"][1]["cover_url"]
                .as_str()
                .map(str::to_owned)
        );
        assert_eq!(
            owned.header_url,
            response["library"]["games"][1]["header_url"]
                .as_str()
                .map(str::to_owned)
        );
        assert!(owned.wine_game_path.is_none() && owned.executable_path.is_none());
        let installed = live_games(&library, &HashMap::new());
        assert_eq!(
            installed.iter().map(|game| game.appid).collect::<Vec<_>>(),
            [400]
        );
    }

    fn order(library: &[LibGame], history: &HashMap<String, i64>) -> Vec<u64> {
        live_games(library, history)
            .iter()
            .map(|g| g.appid)
            .collect()
    }

    #[test]
    fn a_game_downloaded_since_the_last_play_comes_first() {
        // seconds from the backend; the play history is in milliseconds
        let played =
            game(json!({"appid": 1, "name": "Played", "installed": true, "last_played": "1000"}));
        let downloaded =
            game(json!({"appid": 2, "name": "New", "installed": true, "installed_at": 2000}));
        let older =
            game(json!({"appid": 3, "name": "Older", "installed": true, "installed_at": 500}));
        let library = vec![played, downloaded, older];
        assert_eq!(order(&library, &HashMap::new()), [2, 1, 3]);
    }

    #[test]
    fn placed_cards_lead_in_their_order_and_new_games_follow() {
        let games: Vec<LibGame> = [1, 2, 3, 4]
            .into_iter()
            .map(|appid| LibGame {
                appid,
                ..Default::default()
            })
            .collect();
        let ids = |games: Vec<LibGame>| games.into_iter().map(|g| g.appid).collect::<Vec<_>>();
        assert_eq!(ids(apply_card_order(games.clone(), &[])), [1, 2, 3, 4]);
        // 9 was uninstalled; 4 is new since the order was set.
        assert_eq!(ids(apply_card_order(games, &[3, 9, 1, 2])), [3, 1, 2, 4]);
    }

    #[test]
    fn launch_args_split_at_spaces_and_keep_quoted_ones_whole() {
        let args = parse_launch_args(r#"  -dx11 "C:\My Games\save" -w 1280 "" "#);
        assert_eq!(args, ["-dx11", r"C:\My Games\save", "-w", "1280", ""]);
        assert_eq!(
            format_launch_args(&args),
            r#"-dx11 "C:\My Games\save" -w 1280 """#
        );
        assert_eq!(parse_launch_args(&format_launch_args(&args)), args);
        assert!(parse_launch_args("   ").is_empty());
    }

    #[test]
    fn resolutions_are_read_as_people_type_them() {
        for text in [
            "1600x900",
            " 1600 X 900 ",
            "1600×900",
            "1600*900",
            "01600x900",
        ] {
            assert_eq!(
                parse_resolution(text).as_deref(),
                Some("1600x900"),
                "{text}"
            );
        }
        for text in [
            "",
            "1600",
            "x900",
            "1600x",
            "9x9",
            "1600x900x2",
            "-1600x900",
            "+1600x900",
            "1600x99999",
        ] {
            assert_eq!(parse_resolution(text), None, "{text}");
        }
    }

    #[test]
    fn playtime_reads_in_hours_and_minutes() {
        assert_eq!(playtime_label(0), None);
        assert_eq!(playtime_label(7).as_deref(), Some("Played 7m"));
        assert_eq!(playtime_label(120).as_deref(), Some("Played 2h"));
        assert_eq!(playtime_label(125).as_deref(), Some("Played 2h 5m"));
    }

    #[test]
    fn playing_after_the_download_puts_last_played_back_first() {
        let downloaded =
            game(json!({"appid": 2, "name": "New", "installed": true, "installed_at": 2000}));
        let played = game(json!({"appid": 1, "name": "Played", "installed": true}));
        let library = vec![downloaded, played];
        let mut history = HashMap::new();
        history.insert("1".to_owned(), 3_000_000); // 3000 s, after the download
        assert_eq!(order(&library, &history), [1, 2]);
        history.insert("1".to_owned(), 1_000_000); // played before the download
        assert_eq!(order(&library, &history), [2, 1]);
    }

    #[test]
    fn an_unknown_download_time_keeps_the_old_order() {
        let a = game(
            json!({"appid": 1, "name": "A", "installed": true, "installed_at": null, "playtime_forever": 5}),
        );
        let b = game(json!({"appid": 2, "name": "B", "installed": true, "playtime_forever": 9}));
        let library = vec![a, b];
        assert_eq!(order(&library, &HashMap::new()), [2, 1]);
        assert_eq!(recency(&library[0], &HashMap::new()), 0);
    }

    #[test]
    fn launch_routes_match_renderer() {
        let g = game(json!({"appid":10,"name":"x","launch_method":"dxmt"}));
        assert_eq!(launch_request(&g).0, "/steam/launch-game");
        let g = game(json!({"appid":10,"name":"x","launch_method":"auto"}));
        assert_eq!(launch_request(&g).0, "/game/launch-auto");
        let g = game(json!({"appid":10,"name":"x"}));
        assert_eq!(
            launch_request(&g),
            (
                "/game/launch-auto".to_owned(),
                json!({"appid":10,"launchMethod":"auto"})
            )
        );
        let g = game(json!({"appid":10,"name":"x","has_native_build":true}));
        assert_eq!(launch_request(&g).0, "/steam/mac-launch-game");
        let g = game(
            json!({"appid":10,"name":"x","source":"ubisoft","ubisoft_id":"77","preferred_pipeline":"dxmt"}),
        );
        assert_eq!(
            launch_request(&g),
            (
                "/ubisoft/launch-game".to_owned(),
                json!({"appid":10,"ubisoft_id":"77","pipeline":"dxmt"})
            )
        );
    }

    #[test]
    fn pipeline_saves_use_d3dmetal_route_or_bottle_edit() {
        let g = game(json!({"appid":10,"name":"G","wine_game_path":"C:/G"}));
        let (path, body, _) = pipeline_save_request(&g, "d3dmetal");
        assert_eq!(path, "/d3dmetal/bottles/save");
        assert_eq!(
            body,
            json!({"appid":10,"bottleId":"steam_10","name":"G","gameDir":"C:/G"})
        );
        let (path, body, _) = pipeline_save_request(&g, "dxmt");
        assert_eq!(path, "/bottles/edit");
        assert_eq!(
            body,
            json!({"id":"steam_10","name":"G","preferredPipeline":"dxmt"})
        );
        assert_eq!(
            effective_pipeline(&game(json!({"appid":1,"name":"a","launch_method":"vkd3d"}))),
            "vkd3d"
        );
        assert_eq!(
            effective_pipeline(&game(json!({"appid":1,"name":"a"}))),
            "d3dmetal"
        );
    }

    // Game Settings > Storage names a game to the backend by its Steam id, or by its folder and program alone
    #[test]
    fn a_game_names_its_shader_caches_to_the_backend() {
        let steam = game(
            json!({"appid":620,"name":"Portal 2","wine_game_path":"/Games/common/Portal 2",
            "executable_path":"/Games/common/Portal 2/portal2.exe"}),
        );
        assert_eq!(
            steam.cache_request(),
            json!({"appid":620,"gamejolt":false,"gameDir":"/Games/common/Portal 2",
                "executable":"/Games/common/Portal 2/portal2.exe"})
        );
        // another launcher's number is no Steam id, and a Windows path is no folder of the Mac's
        let ubisoft = game(
            json!({"appid":620,"name":"u","source":"ubisoft","ubisoft_id":"7","game_dir":"/Games/U",
            "executable_path":"C:\\U\\u.exe"}),
        );
        assert_eq!(
            ubisoft.cache_request(),
            json!({"appid":0,"gamejolt":false,"gameDir":"/Games/U","executable":""})
        );
        let mut jolt = game(json!({"appid":9,"name":"j","source":"gamejolt"}));
        jolt.launched_executable = Some("/Games/J/j.exe".into());
        assert_eq!(
            jolt.cache_request(),
            json!({"appid":0,"gamejolt":true,"gameDir":"","executable":"/Games/J/j.exe"})
        );
    }

    #[test]
    fn fex_lists_mullion_one_vkd3d_dxvk_lane_opengl_and_maps_saved_pipelines() {
        let g = game(json!({"appid":1,"name":"a","preferred_pipeline":"d3dmetal"}));
        let ids: Vec<String> = game_pipeline_options_for(&g, true)
            .into_iter()
            .map(|(id, _)| id)
            .collect();
        assert_eq!(ids, ["dxmt", "vkd3d", "wine_bare", "metalvr"]);
        assert_eq!(effective_pipeline_for(&g, true), "vkd3d");
        assert_eq!(effective_pipeline_for(&g, false), "d3dmetal");
        for (saved, lane) in [
            ("m13", "vkd3d"),
            ("dxmt_32", "dxmt"),
            ("d3d9", "vkd3d"),
            ("dxvk", "vkd3d"),
            ("dxvk_32", "vkd3d"),
        ] {
            let g = game(json!({"appid":1,"name":"a","launch_method":saved}));
            assert_eq!(effective_pipeline_for(&g, true), lane);
        }
        let g = game(json!({"appid":1,"name":"a","launch_method":"vkd3d"}));
        assert_eq!(effective_pipeline_for(&g, true), "vkd3d");
        let ubisoft = game(
            json!({"appid":2,"name":"u","source":"ubisoft","ubisoft_id":"7",
            "available_pipelines":[{"id":"d3dmetal","name":"D3DMetal"},{"id":"dxmt","name":"DXMT"},{"id":"d3d9","name":"D3D9"}]}),
        );
        assert_eq!(
            game_pipeline_options_for(&ubisoft, true),
            [
                ("dxmt".to_owned(), "Mullion (DXMT)".to_owned()),
                ("vkd3d".to_owned(), "VKD3D / DXVK".to_owned())
            ]
        );
        // x86_64 shows the same list in the same order, D3DMetal first and D3D9 on VKD3D / DXVK
        let ids: Vec<String> = game_pipeline_options_for(&ubisoft, false)
            .into_iter()
            .map(|(id, _)| id)
            .collect();
        assert_eq!(ids, ["d3dmetal", "dxmt", "vkd3d"]);
        // a game with nothing saved reads as the lane the backend runs it on, not as the menu's first
        let unset = game(json!({"appid":1,"name":"a","source":"gog"}));
        let mut unset = unset;
        unset.deck_engine_options = Some(
            PIPELINE_OPTIONS
                .iter()
                .map(|(id, label)| ((*id).to_owned(), (*label).to_owned()))
                .collect(),
        );
        assert_eq!(effective_pipeline_for(&unset, true), "dxmt");
        assert_eq!(effective_pipeline_for(&unset, false), "d3dmetal");
        assert_eq!(
            game_pipeline_options_for(&g, false).len(),
            PIPELINE_OPTIONS.len()
        );
    }
}
