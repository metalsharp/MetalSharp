//! Game Settings > Advanced > Report a problem: a zip on the Desktop with what a bug report about a game needs,
//! which the user attaches to an issue themselves. Nothing is sent anywhere. Every text line goes through
//! `diagnostics::redact_line` first, so a credential-bearing line is replaced, as it is on the Logs page.
//!
//! The zip holds MetalSharp's logs of today and yesterday, the game's five newest launch logs (`logs/launches`: the
//! Mac, versions, Wine settings, Wine's errors and how each launch ended), the game's Mullion logs (`logs/dxmt/<id>`
//! and `logs/fex-dxmt/<id>`, where the backend points `MULLION_LOG_PATH`), the three newest crash reports, and
//! `system.txt`: the Mac, macOS, MetalSharp's version and build, and the game's route and its Game Settings.
//!
//! A launch log is the game's when its name has the game's app ID (Steam games) or when the executable its summary
//! names is the game's own, or it or the summary's folder is in one of the game's folders (read as the Mac has them:
//! the Steam prefix names a game through its `z:` drive): the backend gives GOG, Epic Games, Game Jolt and Windows programs ids of
//! its own, not the library's, and the launch log's first line says which, for the Mullion logs (#834). With them go
//! the newest launch log of the launcher the game runs in (the Steam client, Battle.net, the Rockstar Games Launcher,
//! Ubisoft Connect, the Epic Games Launcher), the store's own log a GOG game's output is in (`store-logs`), and a Windows program's
//! bottle's logs (`bottles/<id>`). The Mac user's name is left out of every copied line.
use crate::diagnostics::redact_line;
use std::fs;
use std::io::{self, BufRead, Write};
use std::path::{Path, PathBuf};
use std::process::Command;
use std::time::{Duration, SystemTime};

/// What the report says of the game.
#[derive(Default)]
pub struct GameFacts {
    pub name: String,
    pub appid: u64,
    /// MetalSharp's release version (the backend's, as the status bar shows it).
    pub version: String,
    /// Where the game is on the Mac: its folder and its executable's, for launch logs under another id.
    pub folders: Vec<String>,
    /// The executables the backend launches it by (a Windows program's, a Game Jolt game's), as a launch log's
    /// summary names them.
    pub executables: Vec<String>,
    pub source: String,
    pub pipeline: String,
    pub env: String,
    pub dll_overrides: String,
}

/// The most of one file that goes in: its end, where the problem is.
const MOST_BYTES: u64 = 4 << 20;

/// A name for files and folders: letters, digits and dashes.
pub fn slug(name: &str) -> String {
    let mut out = String::new();
    for c in name.chars() {
        if c.is_ascii_alphanumeric() {
            out.push(c);
        } else if !out.ends_with('-') && !out.is_empty() {
            out.push('-');
        }
    }
    let out = out.trim_end_matches('-');
    if out.is_empty() {
        "game".to_owned()
    } else {
        out.chars().take(48).collect()
    }
}

/// The Mac user's name, to leave out of the report: `$USER`, else the home folder's name.
fn user_name() -> Option<String> {
    std::env::var("USER")
        .ok()
        .filter(|user| !user.is_empty())
        .or_else(|| {
            std::env::var_os("HOME").and_then(|home| {
                Path::new(&home)
                    .file_name()
                    .map(|name| name.to_string_lossy().into_owned())
            })
        })
        .filter(|user| user.len() > 1)
}

/// `line` with the user's name in `/Users/<name>` and Wine's `\users\<name>` (any case, either slash) as `USER`.
fn without_user(line: &str, user: Option<&str>) -> String {
    let Some(user) = user else {
        return line.to_owned();
    };
    let lower = line.to_ascii_lowercase();
    let needle = user.to_ascii_lowercase();
    let mut out = String::with_capacity(line.len());
    let mut at = 0;
    while let Some(found) = lower[at..].find("users") {
        let start = at + found;
        let name_at = start + "users".len() + 1;
        let separated = matches!(line.as_bytes().get(start + 5), Some(b'/' | b'\\'));
        let before_ok = start == 0 || matches!(line.as_bytes()[start - 1], b'/' | b'\\');
        let ends = name_at + needle.len();
        if separated
            && before_ok
            && lower.get(name_at..ends) == Some(needle.as_str())
            && line
                .as_bytes()
                .get(ends)
                .is_none_or(|c| matches!(c, b'/' | b'\\' | b'"' | b'\'' | b' ' | b':' | b';'))
        {
            out.push_str(&line[at..name_at]);
            out.push_str("USER");
            at = ends;
        } else {
            out.push_str(&line[at..start + 5]);
            at = start + 5;
        }
    }
    out.push_str(&line[at..]);
    out
}

/// The lines of `from`'s last MOST_BYTES, redacted and without the user's name, into `to`.
fn copy_redacted(from: &Path, to: &Path) -> io::Result<()> {
    let user = user_name();
    let mut file = fs::File::open(from)?;
    let length = file.metadata()?.len();
    if length > MOST_BYTES {
        use std::io::{Seek, SeekFrom};
        file.seek(SeekFrom::Start(length - MOST_BYTES))?;
    }
    let mut out = io::BufWriter::new(fs::File::create(to)?);
    if length > MOST_BYTES {
        writeln!(
            out,
            "[the first {} bytes are left out]",
            length - MOST_BYTES
        )?;
    }
    for line in io::BufReader::new(file).split(b'\n') {
        let line = String::from_utf8_lossy(&line?).into_owned();
        writeln!(
            out,
            "{}",
            without_user(&redact_line(&line), user.as_deref())
        )?;
    }
    out.flush()
}

/// The newest `count` files of a folder (not its subfolders), newest first.
fn newest_files(folder: &Path, count: usize) -> Vec<PathBuf> {
    let mut files: Vec<(SystemTime, PathBuf)> = fs::read_dir(folder)
        .into_iter()
        .flatten()
        .flatten()
        .filter_map(|entry| {
            let meta = entry.metadata().ok()?;
            meta.is_file().then(|| {
                (
                    meta.modified().unwrap_or(SystemTime::UNIX_EPOCH),
                    entry.path(),
                )
            })
        })
        .collect();
    files.sort_by(|a, b| b.0.cmp(&a.0));
    files
        .into_iter()
        .take(count)
        .map(|(_, path)| path)
        .collect()
}

/// The running app's release version (its bundle's `CFBundleShortVersionString`), for when the backend has not said;
/// empty outside an app bundle.
pub fn bundle_version() -> String {
    std::env::current_exe()
        .ok()
        .and_then(|exe| Some(version_of(exe.parent()?.parent()?.parent()?)))
        .unwrap_or_default()
}

/// The release version of the app bundle at `bundle`; empty when there is none.
pub fn version_of(bundle: &Path) -> String {
    let plist = bundle.join("Contents/Info.plist");
    if !plist.is_file() {
        return String::new();
    }
    output(
        "/usr/libexec/PlistBuddy",
        &[
            "-c",
            "Print :CFBundleShortVersionString",
            &plist.to_string_lossy(),
        ],
    )
}

/// MetalSharp's release version before the backend has said: the bundle's, read once, else the app's own (#862: the
/// status bar showed Cargo's stale 1.1.0 until the backend answered).
pub fn app_version() -> &'static str {
    static VERSION: std::sync::OnceLock<String> = std::sync::OnceLock::new();
    VERSION.get_or_init(|| {
        let bundle = bundle_version();
        if bundle.is_empty() {
            env!("CARGO_PKG_VERSION").to_owned()
        } else {
            bundle
        }
    })
}

/// What a command prints, trimmed; empty when it does not run.
fn output(program: &str, args: &[&str]) -> String {
    Command::new(program)
        .args(args)
        .output()
        .ok()
        .map(|out| String::from_utf8_lossy(&out.stdout).trim().to_owned())
        .unwrap_or_default()
}

fn system_text(game: &GameFacts) -> String {
    let memory = output("/usr/sbin/sysctl", &["-n", "hw.memsize"])
        .parse::<u64>()
        .unwrap_or(0)
        >> 30;
    format!(
        "MetalSharp {} ({} build)\nmacOS {} ({})\nMac: {} ({}), {} GB\n\nGame: {}\nApp ID: {}\nSource: {}\nRoute: {}\n\
         Game Settings environment variables: {}\nGame Settings DLL overrides: {}\n\
         (What the game ran with, the route's and Wine's settings included, is in each launch log's summary.)\n",
        if game.version.is_empty() {
            "(version unknown)"
        } else {
            &game.version
        },
        if crate::variant::is_fex() {
            "Arm64 FEX"
        } else {
            "regular"
        },
        output("/usr/bin/sw_vers", &["-productVersion"]),
        output("/usr/bin/sw_vers", &["-buildVersion"]),
        output("/usr/sbin/sysctl", &["-n", "hw.model"]),
        output("/usr/sbin/sysctl", &["-n", "machdep.cpu.brand_string"]),
        memory,
        game.name,
        game.appid,
        if game.source.is_empty() {
            "steam"
        } else {
            &game.source
        },
        if game.pipeline.is_empty() {
            "default"
        } else {
            &game.pipeline
        },
        redact_line(if game.env.is_empty() {
            "(none set)"
        } else {
            &game.env
        }),
        if game.dll_overrides.is_empty() {
            "(none set)"
        } else {
            &game.dll_overrides
        },
    )
}

/// The start of a launch log: its header and the launch summary, which names the executable.
fn launch_log_head(file: &Path) -> String {
    use std::io::Read;
    let mut head = Vec::new();
    let _ = fs::File::open(file).and_then(|f| f.take(64 << 10).read_to_end(&mut head));
    String::from_utf8_lossy(&head).into_owned()
}

/// The length of a launch log name's time, `<date>_<time>`.
const LAUNCH_STAMP_LENGTH: usize = "2026-11-28_11-20-30".len();

/// What a launch that is not a game's is, from its first line's `appid <id> (<what>)`: "Steam client", "Battle.net".
fn launch_program(file: &Path) -> Option<String> {
    let head = launch_log_head(file);
    let rest = head.lines().next()?.split("appid ").nth(1)?;
    let inner = rest.split_once(" (")?.1;
    let (program, _) = inner.split_once(')')?;
    Some(program.to_owned())
}

/// The launcher a game of `source` runs in, whose own newest launch log goes in the report beside the game's.
fn launcher_of(source: &str) -> Option<&'static str> {
    match source {
        "" | "steam" | "steam_shortcut" => Some("Steam client"),
        "battlenet" => Some("Battle.net"),
        "rockstar" => Some("Rockstar Games Launcher"),
        "ubisoft" => Some("Ubisoft Connect"),
        "epiclauncher" => Some("Epic Games Launcher"),
        _ => None,
    }
}

/// A launch log summary's `<name>: <value>` lines, as `value`s: `output` (where a GOG game's output is) or
/// the header's `Bottle` (`Bottle: <id>, prefix <path>`).
fn launch_values(file: &Path, name: &str) -> Vec<String> {
    let prefix = format!("{name}: ");
    launch_log_head(file)
        .lines()
        .filter_map(|line| line.trim_start().strip_prefix(prefix.as_str()))
        .map(|value| value.trim().to_owned())
        .collect()
}

/// The newest `count` files of a folder and its subfolders one level down (a bottle's logs: `logs/<component>/`).
fn newest_files_nested(folder: &Path, count: usize) -> Vec<PathBuf> {
    let mut files: Vec<(SystemTime, PathBuf)> = Vec::new();
    let mut add = |dir: &Path| {
        for entry in fs::read_dir(dir).into_iter().flatten().flatten() {
            if let Some(meta) = entry.metadata().ok().filter(|meta| meta.is_file()) {
                files.push((
                    meta.modified().unwrap_or(SystemTime::UNIX_EPOCH),
                    entry.path(),
                ));
            }
        }
    };
    add(folder);
    for entry in fs::read_dir(folder).into_iter().flatten().flatten() {
        if entry.file_type().is_ok_and(|kind| kind.is_dir()) {
            add(&entry.path());
        }
    }
    files.sort_by(|a, b| b.0.cmp(&a.0));
    files
        .into_iter()
        .take(count)
        .map(|(_, path)| path)
        .collect()
}

/// The id the backend launched under: the first line's `appid <id>`.
fn launch_id(file: &Path) -> Option<String> {
    let head = launch_log_head(file);
    let rest = head.lines().next()?.split("appid ").nth(1)?;
    let id: String = rest.chars().take_while(|c| c.is_ascii_digit()).collect();
    (!id.is_empty()).then_some(id)
}

/// Whether a launch log (`<date>_<time>-<id>-<route>.log`) is the game's: by app ID, or by the executable in one of
/// its folders.
fn is_game_launch(file: &Path, game: &GameFacts) -> bool {
    let Some(name) = file.file_name().and_then(|name| name.to_str()) else {
        return false;
    };
    if !name.ends_with(".log") {
        return false;
    }
    // the id comes after the 19-character time (`2026-11-28_11-20-30`), whose own fields could match a short id
    if game.appid != 0
        && name
            .get(LAUNCH_STAMP_LENGTH..)
            .is_some_and(|rest| rest.starts_with(&format!("-{}-", game.appid)))
    {
        return true;
    }
    let folders: Vec<String> = game
        .folders
        .iter()
        .map(|folder| folder.trim_end_matches('/'))
        .filter(|folder| folder.len() > 1)
        .map(|folder| format!("{folder}/"))
        .collect();
    if folders.is_empty() && game.executables.is_empty() {
        return false;
    }
    launch_log_head(file).lines().any(|line| {
        let line = line.trim_start();
        let executable = line.strip_prefix("executable: ").map(mac_path);
        if executable
            .as_deref()
            .is_some_and(|exe| game.executables.iter().any(|own| own == exe))
        {
            return true;
        }
        executable
            .or_else(|| line.strip_prefix("folder: ").map(mac_path))
            .map(|path| format!("{}/", path.trim_end_matches('/')))
            .is_some_and(|path| {
                folders
                    .iter()
                    .any(|folder| path.starts_with(folder.as_str()))
            })
    })
}

/// A launch log's path as the Mac has it: a game the Steam prefix runs is named through the prefix's drives
/// (`<prefix>/dosdevices/z:/Users/...`, where `z:` is `/`), which is not where the library says the game is (#834).
fn mac_path(path: &str) -> String {
    let path = path.trim();
    for (drive, folder) in [
        ("/dosdevices/z:", None),
        ("/dosdevices/c:", Some("/drive_c")),
    ] {
        let Some(at) = path.to_ascii_lowercase().find(drive) else {
            continue;
        };
        let rest = &path[at + drive.len()..];
        if !rest.is_empty() && !rest.starts_with('/') {
            continue;
        }
        return match folder {
            Some(folder) => format!("{}{folder}{rest}", &path[..at]),
            None if rest.is_empty() => "/".to_owned(),
            None => rest.to_owned(),
        };
    }
    path.to_owned()
}

/// The newest launch logs (`<home>/logs/launches`), newest first: where a game's own are looked for.
fn recent_launches(home: &Path) -> Vec<PathBuf> {
    newest_files(&home.join("logs").join("launches"), 200)
}

/// The game's newest launch log, if it has one among the recent launches.
pub fn newest_launch_log(home: &Path, game: &GameFacts) -> Option<PathBuf> {
    recent_launches(home)
        .into_iter()
        .find(|file| is_game_launch(file, game))
}

fn day_name(time: SystemTime) -> String {
    let seconds = time
        .duration_since(SystemTime::UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0);
    output("/bin/date", &["-r", &seconds.to_string(), "+%Y-%m-%d"])
}

/// Makes the report and returns the zip's path: `~/Desktop/MetalSharp report - <game> - <time>.zip`. The folder it
/// is made from is `<home>/reports/<game>-<time>`, kept beside the zip's copy until the next report replaces it.
pub fn build(home: &Path, desktop: &Path, game: &GameFacts) -> io::Result<PathBuf> {
    let stamp = output("/bin/date", &["+%Y-%m-%d-%H%M%S"]);
    let name = format!("{}-{}", slug(&game.name), stamp);
    let reports = home.join("reports");
    // only the newest report's folder stays: older ones are in their zips
    if let Ok(entries) = fs::read_dir(&reports) {
        for entry in entries.flatten() {
            let _ = fs::remove_dir_all(entry.path());
        }
    }
    let folder = reports.join(&name);
    fs::create_dir_all(folder.join("logs"))?;
    fs::write(folder.join("system.txt"), system_text(game))?;
    let logs = home.join("logs");
    let now = SystemTime::now();
    for day in [now, now - Duration::from_secs(24 * 3600)] {
        let file = logs.join(format!("{}.log", day_name(day)));
        if file.is_file() {
            copy_redacted(&file, &folder.join("logs").join(file.file_name().unwrap()))?;
        }
    }
    // the game's own launch logs (#834), newest first, and the ids the backend launched it under
    let mut ids: Vec<String> = Vec::new();
    if game.appid != 0 {
        ids.push(game.appid.to_string());
    }
    let recent = recent_launches(home);
    let launches: Vec<PathBuf> = recent
        .iter()
        .filter(|file| is_game_launch(file, game))
        .take(5)
        .cloned()
        .collect();
    // the newest launch of the launcher the game runs in (the Steam client, Battle.net...), for what it did then
    let launcher: Option<PathBuf> = launcher_of(&game.source).and_then(|program| {
        recent
            .iter()
            .find(|file| launch_program(file).as_deref() == Some(program))
            .cloned()
    });
    if !launches.is_empty() || launcher.is_some() {
        fs::create_dir_all(folder.join("launches"))?;
    }
    let home_folder = home.canonicalize().unwrap_or_else(|_| home.to_path_buf());
    let mut copied_outputs: Vec<PathBuf> = Vec::new();
    let mut bottles: Vec<String> = Vec::new();
    for file in &launches {
        if let Some(id) = launch_id(file).filter(|id| !ids.contains(id)) {
            ids.push(id);
        }
        copy_redacted(
            file,
            &folder.join("launches").join(file.file_name().unwrap()),
        )?;
        // a GOG game's output, in its store's own log under MetalSharp's folder
        for output in launch_values(file, "output") {
            let Ok(output) = Path::new(&output).canonicalize() else {
                continue;
            };
            if !output.starts_with(&home_folder)
                || !output.is_file()
                || copied_outputs.contains(&output)
            {
                continue;
            }
            let target = folder.join("store-logs");
            fs::create_dir_all(&target)?;
            copy_redacted(&output, &target.join(output.file_name().unwrap()))?;
            copied_outputs.push(output);
        }
        for bottle in launch_values(file, "Bottle") {
            let id = bottle.split(',').next().unwrap_or("").trim().to_owned();
            if !id.is_empty()
                && id
                    .chars()
                    .all(|c| c.is_ascii_alphanumeric() || c == '_' || c == '-')
                && !bottles.contains(&id)
            {
                bottles.push(id);
            }
        }
    }
    if let Some(file) = &launcher {
        let target = folder.join("launches").join(file.file_name().unwrap());
        if !target.exists() {
            copy_redacted(file, &target)?;
        }
    }
    // a Windows program's bottle: its installers' and tools' logs
    for bottle in &bottles {
        let files = newest_files_nested(&home.join("bottles").join(bottle).join("logs"), 8);
        if files.is_empty() {
            continue;
        }
        let target = folder.join("bottles").join(bottle);
        fs::create_dir_all(&target)?;
        for file in files {
            copy_redacted(&file, &target.join(file.file_name().unwrap()))?;
        }
    }
    for id in &ids {
        for lane in ["dxmt", "fex-dxmt"] {
            let source = logs.join(lane).join(id);
            let files = newest_files(&source, 8);
            if files.is_empty() {
                continue;
            }
            let target = folder.join("mullion").join(lane);
            fs::create_dir_all(&target)?;
            for file in files {
                copy_redacted(&file, &target.join(file.file_name().unwrap()))?;
            }
        }
    }
    let crashes = newest_files(&logs.join("crash-reports"), 3);
    if !crashes.is_empty() {
        fs::create_dir_all(folder.join("crash-reports"))?;
        for file in crashes {
            copy_redacted(
                &file,
                &folder.join("crash-reports").join(file.file_name().unwrap()),
            )?;
        }
    }
    let zip = desktop.join(format!(
        "MetalSharp report - {} - {}.zip",
        slug(&game.name),
        stamp
    ));
    let status = Command::new("/usr/bin/ditto")
        .args(["-c", "-k", "--keepParent"])
        .arg(&folder)
        .arg(&zip)
        .status()?;
    if !status.success() {
        return Err(io::Error::other("ditto could not make the zip"));
    }
    Ok(zip)
}

/// Shows the zip in the Finder.
pub fn reveal(zip: &Path) {
    let _ = Command::new("/usr/bin/open").arg("-R").arg(zip).status();
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn slug_keeps_letters_and_digits() {
        assert_eq!(slug("Counter-Strike 2"), "Counter-Strike-2");
        assert_eq!(slug("  ???  "), "game");
        assert_eq!(
            slug("Tom Clancy's The Division® 2"),
            "Tom-Clancy-s-The-Division-2"
        );
    }

    #[test]
    fn a_report_holds_redacted_logs_and_the_game() {
        let root =
            std::env::temp_dir().join(format!("metalsharp-report-test-{}", std::process::id()));
        let _ = fs::remove_dir_all(&root);
        let home = root.join("home");
        let desktop = root.join("desktop");
        fs::create_dir_all(home.join("logs/fex-dxmt/730")).unwrap();
        fs::create_dir_all(&desktop).unwrap();
        fs::write(
            home.join(format!("logs/{}.log", day_name(SystemTime::now()))),
            "launch ok\nAuthorization: Bearer fixture-private\n",
        )
        .unwrap();
        fs::write(
            home.join("logs/fex-dxmt/730/cs2_d3d11.log"),
            "info: Mullion\n",
        )
        .unwrap();
        // the game's launch logs go in (#834); another game's (appid 7300) don't
        fs::create_dir_all(home.join("logs/launches")).unwrap();
        fs::write(
            home.join("logs/launches/2026-11-27_21-30-00-730-dxmt.log"),
            "Launch ended: exit code 0 after 5s\nAuthorization: Bearer launch-private\n",
        )
        .unwrap();
        fs::write(
            home.join("logs/launches/2026-11-27_21-31-00-7300-dxmt.log"),
            "another game\n",
        )
        .unwrap();
        let game = GameFacts {
            name: "Counter-Strike 2".into(),
            appid: 730,
            version: "1.7.0".into(),
            folders: Vec::new(),
            executables: Vec::new(),
            source: String::new(),
            pipeline: "dxmt".into(),
            env: "MULLION_LOSSY_TEXTURES=1".into(),
            dll_overrides: String::new(),
        };
        let zip = build(&home, &desktop, &game).unwrap();
        assert!(zip.is_file());
        let folder = fs::read_dir(home.join("reports"))
            .unwrap()
            .next()
            .unwrap()
            .unwrap()
            .path();
        let log =
            fs::read_to_string(folder.join(format!("logs/{}.log", day_name(SystemTime::now()))))
                .unwrap();
        assert!(log.contains("launch ok") && !log.contains("fixture-private"));
        assert!(folder.join("mullion/fex-dxmt/cs2_d3d11.log").is_file());
        let launch =
            fs::read_to_string(folder.join("launches/2026-11-27_21-30-00-730-dxmt.log")).unwrap();
        assert!(launch.contains("Launch ended") && !launch.contains("launch-private"));
        assert!(
            !folder
                .join("launches/2026-11-27_21-31-00-7300-dxmt.log")
                .exists()
        );
        let system = fs::read_to_string(folder.join("system.txt")).unwrap();
        assert!(
            system.contains("Counter-Strike 2")
                && system.contains("App ID: 730")
                && system.contains("MetalSharp 1.7.0 (")
                && system.contains("Game Settings environment variables: MULLION_LOSSY")
                && system.contains("Game Settings DLL overrides: (none set)")
        );
        let _ = fs::remove_dir_all(&root);
    }

    /// A Game Jolt game (#834): the library's id is not the backend's, so its launch logs are found by the
    /// executable's folder, and its Mullion logs by the id the launch log names.
    #[test]
    fn a_report_takes_the_launcher_store_and_bottle_logs() {
        let root =
            std::env::temp_dir().join(format!("metalsharp-report-more-{}", std::process::id()));
        let _ = fs::remove_dir_all(&root);
        let home = root.join("home");
        let desktop = root.join("desktop");
        fs::create_dir_all(home.join("logs/launches")).unwrap();
        fs::create_dir_all(home.join("logs/gog")).unwrap();
        fs::create_dir_all(home.join("bottles/tools/logs/vcredist")).unwrap();
        fs::create_dir_all(&desktop).unwrap();
        let launches = home.join("logs/launches");
        // a short app ID that the time's fields also have: not the game's
        fs::write(
            launches.join("2026-11-28_11-20-30-999-dxmt.log"),
            "MetalSharp launch log: appid 999, route dxmt\n",
        )
        .unwrap();
        fs::write(
            launches.join("2026-11-28_11-20-31-20-dxmt.log"),
            "MetalSharp launch log: appid 20, route dxmt\n",
        )
        .unwrap();
        fs::write(
            launches.join("2026-11-28_11-19-00-7-dxmt.log"),
            "MetalSharp launch log: appid 7 (Steam client), route dxmt\n",
        )
        .unwrap();
        let output = home.join("logs/gog/launch-1207-1.log");
        fs::write(&output, "gogdl: started\n").unwrap();
        fs::write(
            launches.join("2026-11-28_11-21-00-2147483999-dxmt.log"),
            format!(
                "MetalSharp launch log: appid 2147483999, route dxmt\n\
                 \x20 executable: /Games/GOG/Game/game.exe\n  folder: /Games/GOG/Game\n  output: {}\n",
                output.display()
            ),
        )
        .unwrap();
        fs::write(
            launches.join("2026-11-28_11-22-00-2147484000-dxmt.log"),
            "MetalSharp launch log: appid 2147484000 (Windows program), route dxmt\n\
             Bottle: tools, prefix /x\n  executable: /Games/Tool/tool.exe\n",
        )
        .unwrap();
        fs::write(
            home.join("bottles/tools/logs/vcredist/repair.log"),
            "repair\n",
        )
        .unwrap();
        let steam_game = GameFacts {
            name: "Short".into(),
            appid: 20,
            version: "1.7.0".into(),
            folders: vec![],
            executables: Vec::new(),
            source: "steam".into(),
            pipeline: "dxmt".into(),
            env: String::new(),
            dll_overrides: String::new(),
        };
        build(&home, &desktop, &steam_game).unwrap();
        let report = |home: &Path| {
            fs::read_dir(home.join("reports"))
                .unwrap()
                .next()
                .unwrap()
                .unwrap()
                .path()
        };
        let folder = report(&home);
        assert!(
            folder
                .join("launches/2026-11-28_11-20-31-20-dxmt.log")
                .is_file()
        );
        assert!(
            !folder
                .join("launches/2026-11-28_11-20-30-999-dxmt.log")
                .exists()
        );
        assert!(
            folder
                .join("launches/2026-11-28_11-19-00-7-dxmt.log")
                .is_file()
        );
        let gog_game = GameFacts {
            name: "GOG".into(),
            appid: 1,
            folders: vec!["/Games/GOG/Game".into()],
            executables: Vec::new(),
            source: "gog".into(),
            ..steam_game
        };
        build(&home, &desktop, &gog_game).unwrap();
        let folder = report(&home);
        assert!(
            folder
                .join("launches/2026-11-28_11-21-00-2147483999-dxmt.log")
                .is_file()
        );
        assert!(folder.join("store-logs/launch-1207-1.log").is_file());
        assert!(
            !folder
                .join("launches/2026-11-28_11-19-00-7-dxmt.log")
                .exists()
        );
        let program = GameFacts {
            name: "Tool".into(),
            folders: vec!["/Games/Tool".into()],
            executables: Vec::new(),
            source: "windows".into(),
            ..gog_game
        };
        build(&home, &desktop, &program).unwrap();
        assert!(report(&home).join("bottles/tools/repair.log").is_file());
        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn a_report_finds_an_external_games_logs_by_its_folder() {
        let root =
            std::env::temp_dir().join(format!("metalsharp-report-external-{}", std::process::id()));
        let _ = fs::remove_dir_all(&root);
        let home = root.join("home");
        let desktop = root.join("desktop");
        fs::create_dir_all(home.join("logs/launches")).unwrap();
        fs::create_dir_all(home.join("logs/fex-dxmt/399988997")).unwrap();
        fs::create_dir_all(&desktop).unwrap();
        fs::write(
            home.join("logs/launches/2026-11-27_21-30-00-399988997-dxmt.log"),
            "MetalSharp launch log: appid 399988997, route dxmt, fex runtime, 2026-11-27\n\
             [2026-11-27 21:30:00] Launch summary: appid=399988997 route=dxmt\n\
             \x20 executable: /Users/fixture/Games/GameJolt/frickbear-3/Frickbear 3.exe\n\
             \x20 env: WINEPREFIX=/Users/fixture/.metalsharp/prefix-steam\n\
             0124:err:module:load C:\\users\\fixture\\AppData\\save.dat\n",
        )
        .unwrap();
        fs::write(
            home.join("logs/launches/2026-11-27_21-31-00-123456-dxmt.log"),
            "MetalSharp launch log: appid 123456, route dxmt\n  executable: /Users/fixture/Games/GameJolt/other/Other.exe\n",
        )
        .unwrap();
        fs::write(
            home.join("logs/fex-dxmt/399988997/frickbear_d3d11.log"),
            "info: Mullion\n",
        )
        .unwrap();
        let game = GameFacts {
            name: "Frickbear's 3".into(),
            appid: 12244316440021285832,
            version: "1.7.0".into(),
            folders: vec!["/Users/fixture/Games/GameJolt/frickbear-3".into()],
            executables: Vec::new(),
            source: "gamejolt".into(),
            pipeline: "dxmt".into(),
            env: String::new(),
            dll_overrides: String::new(),
        };
        build(&home, &desktop, &game).unwrap();
        let folder = fs::read_dir(home.join("reports"))
            .unwrap()
            .next()
            .unwrap()
            .unwrap()
            .path();
        let launch = folder.join("launches/2026-11-27_21-30-00-399988997-dxmt.log");
        assert!(launch.is_file());
        assert!(
            !folder
                .join("launches/2026-11-27_21-31-00-123456-dxmt.log")
                .exists()
        );
        assert!(
            folder
                .join("mullion/fex-dxmt/frickbear_d3d11.log")
                .is_file()
        );
        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn a_launch_named_through_the_prefix_drive_or_by_its_executable_is_the_games() {
        assert_eq!(
            mac_path("/Users/fixture/.metalsharp/prefix-steam/dosdevices/z:/Users/fixture/a/b.exe"),
            "/Users/fixture/a/b.exe"
        );
        assert_eq!(
            mac_path("/p/dosdevices/c:/Program Files/G/g.exe"),
            "/p/drive_c/Program Files/G/g.exe"
        );
        assert_eq!(
            mac_path("/Games/dosdevices/z:x/a.exe"),
            "/Games/dosdevices/z:x/a.exe"
        );
        assert_eq!(mac_path("/Games/a.exe"), "/Games/a.exe");

        let root =
            std::env::temp_dir().join(format!("metalsharp-report-drive-{}", std::process::id()));
        let _ = fs::remove_dir_all(&root);
        fs::create_dir_all(&root).unwrap();
        let log = |name: &str, executable: &str| {
            let file = root.join(name);
            fs::write(
                &file,
                format!(
                    "MetalSharp launch log: appid 399988997, route dxmt\n  executable: {executable}\n  folder: /Other\n"
                ),
            )
            .unwrap();
            file
        };
        let game = |folders: Vec<String>, executables: Vec<String>| GameFacts {
            name: "Game".into(),
            appid: 12244316440021285832,
            version: String::new(),
            folders,
            executables,
            source: "gamejolt".into(),
            pipeline: String::new(),
            env: String::new(),
            dll_overrides: String::new(),
        };
        // Game Jolt: the Steam prefix names the game through z:
        let jolt = log(
            "2026-12-05_06-37-14-399988997-dxmt-Frickbears3.log",
            "/Users/fixture/.metalsharp/prefix-steam/dosdevices/z:/Users/fixture/.metalsharp/gamejolt/frickbears3/Frickbears3.exe",
        );
        assert!(is_game_launch(
            &jolt,
            &game(
                vec!["/Users/fixture/.metalsharp/gamejolt/frickbears3".into()],
                vec![]
            )
        ));
        assert!(!is_game_launch(
            &jolt,
            &game(
                vec!["/Users/fixture/.metalsharp/gamejolt/frick".into()],
                vec![]
            )
        ));
        // a Windows program: its own executable, not another program's in the same folder
        let tool = log(
            "2026-12-05_06-40-00-2147484000-wine_bare-Tool.log",
            "/Users/fixture/Downloads/Tool.exe",
        );
        assert!(is_game_launch(
            &tool,
            &game(vec![], vec!["/Users/fixture/Downloads/Tool.exe".into()])
        ));
        assert!(!is_game_launch(
            &tool,
            &game(vec![], vec!["/Users/fixture/Downloads/Other.exe".into()])
        ));
        assert!(!is_game_launch(&tool, &game(vec![], vec![])));
        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn the_users_name_is_left_out() {
        let user = Some("fixture");
        assert_eq!(
            without_user("executable: /Users/fixture/Games/a.exe", user),
            "executable: /Users/USER/Games/a.exe"
        );
        assert_eq!(
            without_user("C:\\users\\Fixture\\AppData", user),
            "C:\\users\\USER\\AppData"
        );
        assert_eq!(without_user("/Users/fixture", user), "/Users/USER");
        // another user's folder, and a name that only starts the same, stay
        assert_eq!(
            without_user("/Users/fixtures/x /Users/other/y", user),
            "/Users/fixtures/x /Users/other/y"
        );
        assert_eq!(without_user("no users here", user), "no users here");
        assert_eq!(without_user("/Users/fixture/x", None), "/Users/fixture/x");
    }
}
