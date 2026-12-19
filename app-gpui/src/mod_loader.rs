//! Game Settings > Advanced > Mod loader: finds the mod loaders in a game's folder and has Wine load their DLLs.
//!
//! A mod loader gets into a game as a DLL of a name Windows has too (BepInEx as winhttp.dll, MelonLoader as
//! version.dll, an ASI loader as dinput8.dll), put beside the game's executable. Windows takes the one beside the
//! executable; Wine takes its own unless a DLL override says "native first". This finds the loaders and gives the
//! overrides they need. It installs nothing and changes no file of the game.
use std::path::{Path, PathBuf};

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Found {
    pub name: &'static str,
    /// The DLLs Wine has to take from the game's folder, without ".dll"
    pub dlls: Vec<&'static str>,
    /// A program that starts the game with its mods, to choose as the launch executable
    pub launcher: Option<String>,
}

/// Loaders that come as a marker (a folder or file beside the executable) and one DLL
const BY_MARKER: [(&str, &str, &[&str]); 5] = [
    ("BepInEx", "bepinex", &["winhttp", "version"]),
    ("BepInEx", "doorstop_config.ini", &["winhttp", "version"]),
    (
        "MelonLoader",
        "melonloader",
        &["version", "winhttp", "winmm"],
    ),
    ("UE4SS", "ue4ss.dll", &["dwmapi", "xinput1_3"]),
    ("UE4SS", "ue4ss", &["dwmapi", "xinput1_3"]),
];

/// The names an ASI loader, or a loader that reads a "mods" folder, takes. Direct3D's are left out: those DLLs are
/// the graphics lane's.
const PROXIES: [&str; 9] = [
    "dinput8",
    "dsound",
    "winmm",
    "version",
    "xinput1_3",
    "xinput1_4",
    "wininet",
    "winhttp",
    "dinput",
];

/// Folders whose content a proxy DLL loads
const MOD_FOLDERS: [&str; 4] = ["mods", "plugins", "scripts", "asi"];

/// Script extenders and the like: programs that start the game themselves
const LAUNCHERS: [(&str, &str); 8] = [
    ("SKSE", "skse64_loader.exe"),
    ("SKSE", "skse_loader.exe"),
    ("F4SE", "f4se_loader.exe"),
    ("SFSE", "sfse_loader.exe"),
    ("NVSE", "nvse_loader.exe"),
    ("OBSE", "obse_loader.exe"),
    ("FOSE", "fose_loader.exe"),
    ("Mod Engine 2", "modengine2_launcher.exe"),
];

/// The names in `folder`, in lower case: (files, folders)
fn names(folder: &Path) -> (Vec<String>, Vec<String>) {
    let (mut files, mut folders) = (Vec::new(), Vec::new());
    for entry in std::fs::read_dir(folder).into_iter().flatten().flatten() {
        let name = entry.file_name().to_string_lossy().to_lowercase();
        match std::fs::metadata(entry.path()) {
            Ok(meta) if meta.is_dir() => folders.push(name),
            Ok(_) => files.push(name),
            Err(_) => {}
        }
    }
    (files, folders)
}

/// The mod loaders in one folder
fn detect_in(folder: &Path) -> Vec<Found> {
    let (files, folders) = names(folder);
    let has_dll = |dll: &str| files.iter().any(|file| file == &format!("{dll}.dll"));
    let mut found: Vec<Found> = Vec::new();
    fn add(
        found: &mut Vec<Found>,
        name: &'static str,
        dlls: Vec<&'static str>,
        launcher: Option<String>,
    ) {
        match found.iter_mut().find(|found| found.name == name) {
            Some(found) => {
                for dll in dlls {
                    if !found.dlls.contains(&dll) {
                        found.dlls.push(dll);
                    }
                }
            }
            None => found.push(Found {
                name,
                dlls,
                launcher,
            }),
        }
    }
    for (name, marker, dlls) in BY_MARKER {
        if files.iter().chain(&folders).any(|entry| entry == marker) {
            let dlls: Vec<&str> = dlls.iter().copied().filter(|dll| has_dll(dll)).collect();
            if !dlls.is_empty() {
                add(&mut found, name, dlls, None);
            }
        }
    }
    let asi = files.iter().any(|file| file.ends_with(".asi"))
        || folders
            .iter()
            .any(|folder| MOD_FOLDERS.contains(&folder.as_str()));
    if asi {
        let taken: Vec<&str> = found.iter().flat_map(|found| found.dlls.clone()).collect();
        let dlls: Vec<&str> = PROXIES
            .into_iter()
            .filter(|dll| has_dll(dll) && !taken.contains(dll))
            .collect();
        if !dlls.is_empty() {
            add(&mut found, "ASI loader", dlls, None);
        }
    }
    for (name, launcher) in LAUNCHERS {
        if files.iter().any(|file| file == launcher) {
            add(&mut found, name, Vec::new(), Some(launcher.to_owned()));
        }
    }
    found
}

/// The mod loaders in a game's folders (its own, and its executable's), each once
pub fn detect(folders: &[PathBuf]) -> Vec<Found> {
    let mut all: Vec<Found> = Vec::new();
    for folder in folders {
        for found in detect_in(folder) {
            match all.iter_mut().find(|known| known.name == found.name) {
                Some(known) => {
                    for dll in found.dlls {
                        if !known.dlls.contains(&dll) {
                            known.dlls.push(dll);
                        }
                    }
                    known.launcher = known.launcher.take().or(found.launcher);
                }
                None => all.push(found),
            }
        }
    }
    all
}

/// `current` (Game Settings' DLL overrides, "a,b=n,b;c=d") with the loaders' DLLs as native first. An override the
/// player set for one of those names stays as it is. None when nothing has to change.
pub fn overrides(current: &str, found: &[Found]) -> Option<String> {
    let set: Vec<String> = current
        .split(';')
        .filter_map(|entry| entry.split_once('='))
        .flat_map(|(names, _)| names.split(','))
        .map(|name| name.trim().to_lowercase())
        .collect();
    let new: Vec<&str> = found
        .iter()
        .flat_map(|found| found.dlls.iter().copied())
        .filter(|dll| !set.iter().any(|name| name == dll))
        .collect();
    if new.is_empty() {
        return None;
    }
    let added = format!("{}=n,b", new.join(","));
    let current = current.trim().trim_end_matches(';');
    Some(if current.is_empty() {
        added
    } else {
        format!("{current};{added}")
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn game(name: &str, files: &[&str], folders: &[&str]) -> PathBuf {
        let dir =
            std::env::temp_dir().join(format!("metalsharp-mods-{}-{name}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        for file in files {
            std::fs::write(dir.join(file), b"").unwrap();
        }
        for folder in folders {
            std::fs::create_dir_all(dir.join(folder)).unwrap();
        }
        dir
    }

    #[test]
    fn loaders_are_found_by_what_they_put_beside_the_game() {
        let unity = game(
            "unity",
            &["Game.exe", "winhttp.dll", "doorstop_config.ini"],
            &["BepInEx"],
        );
        assert_eq!(
            detect(&[unity.clone()]),
            [Found {
                name: "BepInEx",
                dlls: vec!["winhttp"],
                launcher: None
            }]
        );
        let melon = game("melon", &["version.dll"], &["MelonLoader", "Mods"]);
        let found = detect(&[melon.clone()]);
        assert_eq!(
            found.len(),
            1,
            "version.dll is MelonLoader's, not an ASI loader's too"
        );
        assert_eq!(
            (found[0].name, found[0].dlls.clone()),
            ("MelonLoader", vec!["version"])
        );
        let asi = game("asi", &["DINPUT8.dll", "widescreen.asi", "d3d9.dll"], &[]);
        assert_eq!(
            detect(&[asi.clone()])[0].dlls,
            ["dinput8"],
            "Direct3D stays the lane's"
        );
        let skyrim = game("skyrim", &["skse64_loader.exe", "SkyrimSE.exe"], &[]);
        assert_eq!(
            detect(&[skyrim.clone()])[0].launcher.as_deref(),
            Some("skse64_loader.exe")
        );
        // a DLL of that name without the loader's marker is the game's own
        let plain = game("plain", &["winhttp.dll", "version.dll", "Game.exe"], &[]);
        assert!(detect(&[plain.clone(), plain.join("missing")]).is_empty());
        for dir in [unity, melon, asi, skyrim, plain] {
            std::fs::remove_dir_all(dir).unwrap();
        }
    }

    #[test]
    fn overrides_are_added_once_and_the_players_own_stay() {
        let found = [Found {
            name: "BepInEx",
            dlls: vec!["winhttp", "version"],
            launcher: None,
        }];
        assert_eq!(
            overrides("", &found).as_deref(),
            Some("winhttp,version=n,b")
        );
        assert_eq!(
            overrides("d3dx9_43=n,b;Version=b", &found).as_deref(),
            Some("d3dx9_43=n,b;Version=b;winhttp=n,b")
        );
        assert_eq!(overrides("winhttp,version=n,b", &found), None);
    }
}
