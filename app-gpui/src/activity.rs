//! Process exits and filesystem changes are hints. Keep a slow reconciliation
//! path for external launches, lost events and filesystems without FSEvents.
use std::path::Path;

pub const LIBRARY: u32 = 1;
pub const GRID: u32 = 2;
pub const EXITED: u32 = 4;

#[derive(Default)]
pub struct Activity {
    #[cfg(target_os = "macos")]
    native: native::Monitor,
    roots: Vec<String>,
    pub pending: u32,
    pub disk_due: Option<u64>,
    pub fast_until: u64,
    pub tick: u64,
    pub foreground: bool,
}

impl Activity {
    pub fn watch(&mut self, home: &Path, steam: &serde_json::Value) {
        let mut roots: Vec<_> = steam["watch_roots"]
            .as_array()
            .into_iter()
            .flatten()
            .filter_map(|v| v.as_str().map(String::from))
            .collect();
        for path in [
            "prefix-steam/drive_c/Program Files (x86)/Steam/userdata",
            "prefix-steam/system.reg",
            "prefix-ubisoft/system.reg",
            "prefix-battlenet/system.reg",
            "prefix-epiclauncher/drive_c/ProgramData/Epic/EpicGamesLauncher/Data/Manifests",
        ] {
            roots.push(home.join(path).to_string_lossy().into_owned());
        }
        roots.sort_unstable();
        roots.dedup();
        if roots == self.roots {
            return;
        }
        #[cfg(target_os = "macos")]
        if self.native.watch(&roots) {
            self.roots = roots;
            self.pending |= GRID;
        } else {
            self.roots.clear();
        }
    }

    pub fn monitor(&self, running: &std::collections::HashMap<u64, u64>) {
        #[cfg(target_os = "macos")]
        self.native.monitor(running.values().copied());
        #[cfg(not(target_os = "macos"))]
        let _ = running;
    }

    pub fn advance(&mut self) {
        self.tick += 1;
        #[cfg(target_os = "macos")]
        let events = self.native.take();
        #[cfg(not(target_os = "macos"))]
        let events = 0;
        self.note(events);
    }

    fn note(&mut self, events: u32) {
        self.pending |= events;
        if events & (GRID | LIBRARY) != 0 {
            // Coalesce a burst without starving the UI during a sustained download.
            self.disk_due.get_or_insert(self.tick + 3);
        }
        if events & EXITED != 0 {
            self.handoff();
        }
    }

    pub fn handoff(&mut self) {
        self.fast_until = self.tick + 60;
        self.pending |= EXITED;
    }

    pub fn games_due(&self, launching: bool, running: bool) -> bool {
        let interval = if launching || self.tick <= self.fast_until {
            4
        } else if running || self.foreground {
            30
        } else {
            120
        };
        self.pending & EXITED != 0 || self.tick == 1 || self.tick % interval == 0
    }

    pub fn status_due(&self, installing: bool, playing: bool) -> bool {
        let interval = if installing {
            10
        } else if self.foreground && !playing {
            30
        } else {
            120
        };
        self.tick % interval == 0
    }

    pub fn reconcile_due(&self) -> bool {
        self.tick % if self.roots.is_empty() { 30 } else { 240 } == 0
    }
}

#[cfg(target_os = "macos")]
mod native {
    use std::ffi::{CString, c_char, c_void};

    unsafe extern "C" {
        fn ms_activity_create() -> *mut c_void;
        fn ms_activity_watch(
            handle: *mut c_void,
            roots: *const *const c_char,
            count: usize,
        ) -> bool;
        fn ms_activity_processes(handle: *mut c_void, pids: *const i32, count: usize);
        fn ms_activity_take(handle: *mut c_void) -> u32;
        fn ms_activity_destroy(handle: *mut c_void);
    }

    // Only the GPUI thread owns this handle. Native callbacks touch an atomic
    // bitset and retain their context until after teardown.
    pub(super) struct Monitor(*mut c_void);

    impl Default for Monitor {
        fn default() -> Self {
            Self(unsafe { ms_activity_create() })
        }
    }

    impl Drop for Monitor {
        fn drop(&mut self) {
            unsafe { ms_activity_destroy(self.0) }
        }
    }

    impl Monitor {
        pub fn watch(&self, roots: &[String]) -> bool {
            let strings: Vec<_> = roots
                .iter()
                .filter_map(|p| CString::new(p.as_str()).ok())
                .collect();
            let paths: Vec<_> = strings.iter().map(|s| s.as_ptr()).collect();
            unsafe { ms_activity_watch(self.0, paths.as_ptr(), paths.len()) }
        }

        pub fn monitor(&self, pids: impl Iterator<Item = u64>) {
            let pids: Vec<_> = pids
                .filter_map(|pid| i32::try_from(pid).ok())
                .filter(|&pid| pid > 1)
                .collect();
            unsafe { ms_activity_processes(self.0, pids.as_ptr(), pids.len()) }
        }

        pub fn take(&self) -> u32 {
            unsafe { ms_activity_take(self.0) }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn background_preserves_exit_handoff_and_install_updates() {
        let mut a = Activity::default();
        a.tick = 10;
        assert!(!a.status_due(false, false));
        assert!(a.status_due(true, true));
        a.tick = 30;
        assert!(!a.games_due(false, false));
        a.foreground = true;
        assert!(a.games_due(false, false));
        assert!(a.status_due(false, false));
        assert!(!a.status_due(false, true));
        a.foreground = false;
        a.tick = 31;
        a.note(EXITED | LIBRARY);
        assert!(a.games_due(false, true));
        a.pending &= !EXITED;
        a.tick = 32;
        a.note(GRID);
        assert_eq!(a.disk_due, Some(34));
        assert_eq!(a.pending, LIBRARY | GRID);
        assert!(a.games_due(false, false));
        a.tick = 96;
        assert!(!a.games_due(false, false));
        a.tick = 120;
        assert!(a.games_due(false, false));
        assert!(a.status_due(false, true));
        assert!(a.reconcile_due());
    }
}
