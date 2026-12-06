//! The MetalSharp menu in the macOS menu bar (#862: it had no items, so clicking it did nothing) and its keys:
//! About, Settings… (Cmd+,), Services, Hide (Cmd+H), Hide Others (Cmd+Opt+H), Show All and Quit (Cmd+Q).
//! Quit ends the app as closing its window does: `on_app_quit` (ui_live.rs) stops MetalSharp's Wine processes and
//! the backend it owns first.

use gpui::{App, KeyBinding, Menu, MenuItem, SystemMenuType, actions};

actions!(
    metalsharp,
    [About, OpenSettings, Hide, HideOthers, ShowAll, Quit]
);

/// The menu, its keys and what they do.
pub fn install(cx: &mut App) {
    cx.on_action(|_: &About, cx| {
        about_panel();
        cx.activate(true);
    });
    cx.on_action(|_: &OpenSettings, cx| open_settings(cx));
    cx.on_action(|_: &Hide, cx| cx.hide());
    cx.on_action(|_: &HideOthers, cx| cx.hide_other_apps());
    cx.on_action(|_: &ShowAll, cx| cx.unhide_other_apps());
    cx.on_action(|_: &Quit, cx| cx.quit());
    cx.bind_keys([
        KeyBinding::new("cmd-,", OpenSettings, None),
        KeyBinding::new("cmd-h", Hide, None),
        KeyBinding::new("alt-cmd-h", HideOthers, None),
        KeyBinding::new("cmd-q", Quit, None),
    ]);
    cx.set_menus(menus());
}

/// The menu again, in the language chosen since.
pub fn rebuild(cx: &mut App) {
    cx.set_menus(menus());
}

fn menus() -> Vec<Menu> {
    vec![Menu {
        name: "MetalSharp".into(),
        items: vec![
            MenuItem::action(t!("About MetalSharp"), About),
            MenuItem::separator(),
            MenuItem::action(t!("Settings…"), OpenSettings),
            MenuItem::separator(),
            MenuItem::os_submenu(t!("Services"), SystemMenuType::Services),
            MenuItem::separator(),
            MenuItem::action(t!("Hide MetalSharp"), Hide),
            MenuItem::action(t!("Hide Others"), HideOthers),
            MenuItem::action(t!("Show All"), ShowAll),
            MenuItem::separator(),
            MenuItem::action(t!("Quit MetalSharp"), Quit),
        ],
    }]
}

/// Settings in the library window (the first, when there are several).
fn open_settings(cx: &mut App) {
    let library = cx
        .windows()
        .into_iter()
        .find_map(|window| window.downcast::<crate::ui::MetalSharpApp>());
    if let Some(library) = library {
        let _ = library.update(cx, |app, window, cx| {
            window.activate_window();
            app.open_settings_preview(window, cx);
        });
        cx.activate(true);
    }
}

/// AppKit's standard About panel: the bundle's name, icon, version and copyright.
#[cfg(target_os = "macos")]
fn about_panel() {
    use objc2::msg_send;
    use objc2::runtime::{AnyClass, AnyObject};
    let Some(class) = AnyClass::get(c"NSApplication") else {
        return;
    };
    unsafe {
        let app: *mut AnyObject = msg_send![class, sharedApplication];
        if let Some(app) = app.as_ref() {
            let none: *mut AnyObject = std::ptr::null_mut();
            let _: () = msg_send![app, orderFrontStandardAboutPanel: none];
        }
    }
}

#[cfg(not(target_os = "macos"))]
fn about_panel() {}

#[cfg(test)]
mod tests {
    use super::menus;
    use gpui::MenuItem;

    // #862: the MetalSharp menu has its items, Quit last
    #[test]
    fn the_app_menu_has_about_settings_and_quit() {
        let menus = menus();
        assert_eq!(menus.len(), 1);
        let names: Vec<String> = menus[0]
            .items
            .iter()
            .filter_map(|item| match item {
                MenuItem::Action { name, .. } => Some(name.to_string()),
                _ => None,
            })
            .collect();
        assert_eq!(names.first().map(String::as_str), Some("About MetalSharp"));
        assert!(names.iter().any(|name| name == "Settings…"));
        assert_eq!(names.last().map(String::as_str), Some("Quit MetalSharp"));
    }
}
