//! Choosing files and folders. With the mouse that is macOS's own dialog; with a gamepad, which cannot use that one,
//! or in the headset, which does not show it, it is this one, drawn in MetalSharp's window.
use crate::pad::Pad as _;
use futures::channel::oneshot;
use gpui::{
    App, AppContext, AsyncApp, Context, Entity, FontWeight, Global, Render, SharedString, Window,
    div, prelude::*, px, rgb, rgba,
};
use std::collections::BTreeSet;
use std::path::{Path, PathBuf};

const SHOWN: usize = 800;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum What {
    File,
    Files,
    Folder,
}

/// What is to be chosen
pub struct Ask {
    pub what: What,
    pub title: String,
    /// What the files are, and how their names end. All files when that is empty.
    pub files: (String, &'static [&'static str]),
    pub from: Option<PathBuf>,
}

impl Ask {
    pub fn new(what: What, title: impl Into<String>) -> Self {
        Self {
            what,
            title: title.into(),
            files: (String::new(), &[]),
            from: None,
        }
    }

    pub fn files(mut self, name: impl Into<String>, endings: &'static [&'static str]) -> Self {
        self.files = (name.into(), endings);
        self
    }

    pub fn from(mut self, folder: Option<PathBuf>) -> Self {
        self.from = folder.filter(|folder| folder.is_dir());
        self
    }

    /// What was chosen; nothing when it was cancelled
    pub async fn run(self, cx: &mut AsyncApp) -> Vec<PathBuf> {
        if crate::pad::recent() || crate::vr_panel::from_headset() {
            let (sender, answer) = oneshot::channel();
            let asked = cx.update(|cx| {
                let picker = picker(cx);
                picker.update(cx, |picker, cx| picker.ask(self, sender, cx));
            });
            if asked.is_err() {
                return Vec::new();
            }
            return answer.await.unwrap_or_default();
        }
        let mut dialog = rfd::AsyncFileDialog::new().set_title(&self.title);
        if !self.files.1.is_empty() {
            dialog = dialog.add_filter(&self.files.0, self.files.1);
        }
        if let Some(from) = &self.from {
            dialog = dialog.set_directory(from);
        }
        let chosen = match self.what {
            What::File => dialog.pick_file().await.map(|file| vec![file]),
            What::Files => dialog.pick_files().await,
            What::Folder => dialog.pick_folder().await.map(|folder| vec![folder]),
        };
        chosen
            .unwrap_or_default()
            .iter()
            .map(|file| file.path().to_path_buf())
            .collect()
    }

    pub async fn one(self, cx: &mut AsyncApp) -> Option<PathBuf> {
        self.run(cx).await.into_iter().next()
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
struct Entry {
    name: String,
    folder: bool,
}

/// What `folder` has to choose from: its folders, then the files with one of the `endings`
fn list(folder: &Path, files: bool, endings: &[&str]) -> std::io::Result<Vec<Entry>> {
    let mut entries: Vec<Entry> = std::fs::read_dir(folder)?
        .flatten()
        .filter_map(|entry| {
            let name = entry.file_name().to_string_lossy().into_owned();
            // through a link, as in Finder
            let folder = std::fs::metadata(entry.path()).ok()?.is_dir();
            let fits = || {
                let ending = Path::new(&name).extension()?.to_str()?.to_lowercase();
                endings.contains(&ending.as_str()).then_some(())
            };
            let wanted = folder || (files && (endings.is_empty() || fits().is_some()));
            (wanted && !name.starts_with('.')).then_some(Entry { name, folder })
        })
        .collect();
    entries.sort_by_key(|entry| (!entry.folder, entry.name.to_lowercase()));
    Ok(entries)
}

struct Open {
    ask: Ask,
    answer: oneshot::Sender<Vec<PathBuf>>,
    folder: PathBuf,
    entries: Vec<Entry>,
    failed: bool,
    chosen: BTreeSet<PathBuf>,
}

#[derive(Default)]
pub struct Picker {
    open: Option<Open>,
    /// Where something was chosen last
    last: Option<PathBuf>,
    /// Counts the folders gone to, so that a slow one does not show over a later one
    visit: usize,
}

struct PickerGlobal(Entity<Picker>);
impl Global for PickerGlobal {}

/// The one picker, which every window of MetalSharp shows while it is open
pub fn picker(cx: &mut App) -> Entity<Picker> {
    if let Some(global) = cx.try_global::<PickerGlobal>() {
        return global.0.clone();
    }
    let picker = cx.new(|_| Picker::default());
    cx.set_global(PickerGlobal(picker.clone()));
    picker
}

fn home() -> PathBuf {
    std::env::var_os("HOME").map_or_else(|| "/".into(), PathBuf::from)
}

/// Folders to begin at: the user's own, and the drives
fn starts() -> Vec<(String, PathBuf)> {
    let home = home();
    let mut starts = vec![home.clone(), home.join("Desktop"), home.join("Downloads")];
    if let Ok(drives) = list(Path::new("/Volumes"), false, &[]) {
        starts.extend(
            drives
                .into_iter()
                .map(|drive| Path::new("/Volumes").join(drive.name)),
        );
    }
    starts
        .into_iter()
        .filter_map(|path| Some((path.file_name()?.to_string_lossy().into_owned(), path)))
        .collect()
}

impl Picker {
    pub fn is_open(&self) -> bool {
        self.open.is_some()
    }

    fn ask(&mut self, ask: Ask, answer: oneshot::Sender<Vec<PathBuf>>, cx: &mut Context<Self>) {
        let folder = ask
            .from
            .clone()
            .or_else(|| self.last.clone().filter(|last| last.is_dir()))
            .unwrap_or_else(home);
        self.open = Some(Open {
            ask,
            answer,
            folder: folder.clone(),
            entries: Vec::new(),
            failed: false,
            chosen: BTreeSet::new(),
        });
        // the windows show it only while it is open
        cx.refresh_windows();
        self.go(folder, cx);
    }

    fn go(&mut self, folder: PathBuf, cx: &mut Context<Self>) {
        let Some(open) = &self.open else { return };
        let (files, endings) = (open.ask.what != What::Folder, open.ask.files.1);
        self.visit += 1;
        let visit = self.visit;
        cx.spawn(async move |this, cx| {
            let read = folder.clone();
            let entries = cx
                .background_executor()
                .spawn(async move { list(&read, files, endings) })
                .await;
            let _ = this.update(cx, |this, cx| {
                if this.visit != visit {
                    return;
                }
                if let Some(open) = &mut this.open {
                    open.failed = entries.is_err();
                    open.entries = entries.unwrap_or_default();
                    open.folder = folder;
                    cx.notify();
                }
            });
        })
        .detach();
    }

    fn close(&mut self, chosen: Vec<PathBuf>, cx: &mut Context<Self>) {
        if let Some(open) = self.open.take() {
            if !chosen.is_empty() {
                self.last = Some(open.folder);
            }
            let _ = open.answer.send(chosen);
        }
        cx.refresh_windows();
    }

    fn press(&mut self, entry: Entry, cx: &mut Context<Self>) {
        let Some(open) = &mut self.open else { return };
        let path = open.folder.join(&entry.name);
        if entry.folder {
            self.go(path, cx);
        } else if open.ask.what == What::Files {
            if !open.chosen.remove(&path) {
                open.chosen.insert(path);
            }
            cx.notify();
        } else {
            self.close(vec![path], cx);
        }
    }
}

impl Render for Picker {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let Some(open) = &self.open else {
            return div().into_any_element();
        };
        let viewport = window.viewport_size();
        let button = |id: SharedString, label: String, primary: bool| {
            div()
                .id(id)
                .flex_none()
                .h(px(34.0))
                .px(px(16.0))
                .flex()
                .items_center()
                .rounded(px(7.0))
                .border_1()
                .border_color(rgba(if primary { 0xefe7d6ff } else { 0xffffff2e }))
                .bg(rgb(if primary { 0xefe7d6 } else { 0x1d2124 }))
                .text_color(rgb(if primary { 0x14161a } else { 0xe6e8e7 }))
                .text_size(px(13.0))
                .font_weight(FontWeight::SEMIBOLD)
                .cursor_pointer()
                .child(label)
        };
        let row = |id: (&'static str, usize), name: String, mark: &'static str, lit: bool| {
            div()
                .id(id)
                .flex_none()
                .h(px(34.0))
                .px(px(12.0))
                .flex()
                .items_center()
                .gap(px(10.0))
                .rounded(px(6.0))
                .when(lit, |row| row.bg(rgba(0xffffff24)))
                .hover(|row| row.bg(rgba(0xffffff18)))
                .cursor_pointer()
                .child(div().w(px(14.0)).text_color(rgb(0x96a1b2)).child(mark))
                .child(div().flex_1().min_w_0().truncate().child(name))
        };
        let mut places = div().flex_none().flex().flex_wrap().gap(px(6.0));
        for (index, (name, path)) in starts().into_iter().enumerate() {
            places = places.child(
                button(format!("pick-start-{index}").into(), name, false)
                    .h(px(28.0))
                    .px(px(11.0))
                    .text_size(px(12.0))
                    .on_press(cx.listener(move |this, _, _, cx| this.go(path.clone(), cx))),
            );
        }
        let mut rows = div()
            .id("pick-list")
            .flex_1()
            .min_h_0()
            .scrolls()
            .flex()
            .flex_col()
            .gap(px(2.0))
            .p(px(6.0))
            .rounded(px(8.0))
            .border_1()
            .border_color(rgba(0xffffff1f))
            .text_size(px(13.0));
        if let Some(parent) = open.folder.parent().map(Path::to_path_buf) {
            rows = rows.child(
                row(("pick-up", 0), "..".into(), "↑", false)
                    .on_press(cx.listener(move |this, _, _, cx| this.go(parent.clone(), cx))),
            );
        }
        for (index, entry) in open.entries.iter().take(SHOWN).enumerate() {
            let chosen = open.chosen.contains(&open.folder.join(&entry.name));
            let mark = match (entry.folder, chosen) {
                (true, _) => "›",
                (false, true) => "✓",
                (false, false) => "",
            };
            let pressed = entry.clone();
            rows = rows.child(
                row(("pick-entry", index), entry.name.clone(), mark, chosen)
                    .on_press(cx.listener(move |this, _, _, cx| this.press(pressed.clone(), cx))),
            );
        }
        let note = if open.failed {
            Some(t!("This folder can't be opened.").to_owned())
        } else if open.entries.is_empty() {
            Some(t!("There is nothing to choose here.").to_owned())
        } else {
            (open.entries.len() > SHOWN).then(|| t!("Only the first {0} are shown.", SHOWN))
        };
        rows = rows.children(note.map(|note| {
            div()
                .px(px(12.0))
                .py(px(8.0))
                .text_color(rgb(0x96a1b2))
                .child(note)
        }));
        let done = match open.ask.what {
            What::File => None,
            What::Files => (!open.chosen.is_empty()).then(|| {
                let chosen: Vec<PathBuf> = open.chosen.iter().cloned().collect();
                (t!("Add"), chosen)
            }),
            What::Folder => {
                (!open.failed).then(|| (t!("Use This Folder"), vec![open.folder.clone()]))
            }
        };
        let panel = div()
            .id("file-picker")
            .pad_panel_closed_by(cx.listener(|this, _, _, cx| this.close(Vec::new(), cx)))
            .w(px((f32::from(viewport.width) - 48.0).min(640.0)))
            .h(px((f32::from(viewport.height) - 48.0).min(620.0)))
            .p(px(20.0))
            .flex()
            .flex_col()
            .gap(px(12.0))
            .rounded(px(14.0))
            .border_1()
            .border_color(rgba(0xffffff1f))
            .bg(rgb(0x14171a))
            .shadow_lg()
            .text_color(rgb(0xe6e8e7))
            .font_family("Rethink Sans")
            .child(
                div()
                    .flex_none()
                    .text_size(px(17.0))
                    .font_weight(FontWeight::BOLD)
                    .child(open.ask.title.clone()),
            )
            .child(places)
            .child(
                div()
                    .flex_none()
                    .truncate()
                    .text_size(px(12.0))
                    .text_color(rgb(0x96a1b2))
                    .child(open.folder.display().to_string()),
            )
            .child(rows)
            .child(
                div()
                    .flex_none()
                    .flex()
                    .justify_end()
                    .gap(px(8.0))
                    .child(
                        button("pick-cancel".into(), t!("Cancel").into(), false)
                            .on_press(cx.listener(|this, _, _, cx| this.close(Vec::new(), cx))),
                    )
                    .children(done.map(|(label, chosen)| {
                        button("pick-done".into(), label.into(), true).on_press(
                            cx.listener(move |this, _, _, cx| this.close(chosen.clone(), cx)),
                        )
                    })),
            );
        div()
            .id("file-picker-scrim")
            .occlude()
            .absolute()
            .top_0()
            .left_0()
            .size_full()
            .flex()
            .items_center()
            .justify_center()
            .bg(rgba(0x000000a0))
            .child(panel)
            .into_any_element()
    }
}

#[cfg(test)]
mod tests {
    use super::{Entry, list};

    #[test]
    fn folders_come_first_then_the_files_wanted() {
        let dir = std::env::temp_dir().join(format!("metalsharp-pick-{}", std::process::id()));
        std::fs::create_dir_all(dir.join("Zelda")).unwrap();
        std::fs::create_dir_all(dir.join(".hidden")).unwrap();
        for name in ["Setup.EXE", "a.msi", "notes.txt", ".secret.exe"] {
            std::fs::write(dir.join(name), b"").unwrap();
        }
        let names = |files, endings: &[&str]| -> Vec<(String, bool)> {
            list(&dir, files, endings)
                .unwrap()
                .into_iter()
                .map(|Entry { name, folder }| (name, folder))
                .collect()
        };
        assert_eq!(
            names(true, &["exe", "msi"]),
            [
                ("Zelda".to_owned(), true),
                ("a.msi".to_owned(), false),
                ("Setup.EXE".to_owned(), false)
            ]
        );
        assert_eq!(names(false, &[]), [("Zelda".to_owned(), true)]);
        assert_eq!(names(true, &[]).len(), 4);
        std::fs::remove_dir_all(&dir).unwrap();
        assert!(list(&dir, true, &[]).is_err());
    }
}
