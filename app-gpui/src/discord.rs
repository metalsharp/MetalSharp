//! Discord Rich Presence: the game being played, on the user's Discord profile. MetalSharp tells the Discord app on
//! this Mac over its local socket (`discord-ipc-0`…`9` in the user's temporary folder); it needs no Discord sign-in,
//! and nothing is sent anywhere else by MetalSharp. Off unless the user turns it on in Settings > Integrations.
//!
//! A thread keeps the connection, so a Discord that is slow, missing or restarted never holds the window up. Closing
//! the connection is what takes the game off the profile: Discord drops an activity with its connection.
use serde_json::{Value, json};
use std::io::{ErrorKind, Read, Write};
use std::os::unix::net::UnixStream;
use std::path::{Path, PathBuf};
use std::sync::mpsc::{Receiver, RecvTimeoutError, Sender, channel};
use std::time::{Duration, Instant};

/// MetalSharp's application on <https://discord.com/developers/applications>: its public Application ID, whose name
/// and icon Discord shows. Without one the feature and its setting are not there.
pub const APPLICATION_ID: &str = "1581414495434317938";

/// In the user's temporary folder: a locked file for each prefix whose game shows its own details, through MetalSharp
/// Wine's Discord bridge. MetalSharp's own activity steps aside for it.
const GAME_PRESENCE_DIR: &str = "metalsharp-discord";

const RETRY: Duration = Duration::from_secs(15);
/// Discord takes five updates in twenty seconds.
const UPDATE_INTERVAL: Duration = Duration::from_secs(4);
const POLL: Duration = Duration::from_secs(1);
const REPLY_TIMEOUT: Duration = Duration::from_secs(5);
const MAX_FRAME: usize = 1 << 20;
const MAX_TEXT: usize = 128;
const MAX_IMAGE_URL: usize = 256;

const HANDSHAKE: u32 = 0;
const FRAME: u32 = 1;
const CLOSE: u32 = 2;
const PING: u32 = 3;
const PONG: u32 = 4;

pub fn available() -> bool {
    !APPLICATION_ID.is_empty()
}

/// The game Discord shows.
#[derive(Clone, Debug, PartialEq)]
pub struct Activity {
    pub name: String,
    /// When it started, in seconds since 1970: Discord counts up from it.
    pub started: u64,
    /// Public addresses of its art, best first; the first that answers is shown, else MetalSharp's icon.
    pub images: Vec<String>,
}

/// The app's side: says which game to show. The thread starts with the first one.
#[derive(Default)]
pub struct Presence {
    worker: Option<Sender<Option<Activity>>>,
    shown: Option<Activity>,
}

impl Presence {
    pub fn set(&mut self, activity: Option<Activity>) {
        if activity == self.shown || !available() {
            return;
        }
        if self.worker.is_none() {
            let (sender, receiver) = channel();
            let thread = std::thread::Builder::new()
                .name("discord-presence".into())
                .spawn(move || {
                    let temp = user_temp_dir();
                    Worker::new(
                        APPLICATION_ID.into(),
                        vec![temp.clone()],
                        temp,
                        image_answers,
                    )
                    .run(&receiver);
                });
            if thread.is_err() {
                return;
            }
            self.worker = Some(sender);
        }
        self.shown.clone_from(&activity);
        if let Some(worker) = &self.worker {
            let _ = worker.send(activity);
        }
    }
}

/// macOS's per-user temporary folder, where Discord makes its socket. Asked of the system rather than read from
/// TMPDIR, which whoever started MetalSharp may have changed.
fn user_temp_dir() -> PathBuf {
    let mut buffer = [0u8; libc::PATH_MAX as usize];
    let length = unsafe {
        libc::confstr(
            libc::_CS_DARWIN_USER_TEMP_DIR,
            buffer.as_mut_ptr().cast(),
            buffer.len(),
        )
    };
    if length > 1 && length <= buffer.len() {
        use std::os::unix::ffi::OsStrExt;
        return PathBuf::from(std::ffi::OsStr::from_bytes(&buffer[..length - 1]));
    }
    std::env::temp_dir()
}

/// When process `pid` started, in seconds since 1970.
pub fn process_started(pid: u64) -> Option<u64> {
    let pid = libc::c_int::try_from(pid).ok().filter(|pid| *pid > 0)?;
    let mut info: libc::proc_bsdinfo = unsafe { std::mem::zeroed() };
    let size = std::mem::size_of::<libc::proc_bsdinfo>() as libc::c_int;
    let read =
        unsafe { libc::proc_pidinfo(pid, libc::PROC_PIDTBSDINFO, 0, (&raw mut info).cast(), size) };
    (read == size && info.pbi_start_tvsec > 0).then_some(info.pbi_start_tvsec)
}

/// Whether a running game shows its own details through MetalSharp Wine's Discord bridge, which then holds a lock on
/// a file there. The lock goes with the bridge, so a file left by one that was killed does not count.
fn game_shows_its_own(dir: &Path) -> bool {
    use std::os::fd::AsRawFd;
    let Ok(entries) = std::fs::read_dir(dir.join(GAME_PRESENCE_DIR)) else {
        return false;
    };
    entries.flatten().any(|entry| {
        std::fs::File::open(entry.path()).is_ok_and(|file| {
            let locked = unsafe { libc::flock(file.as_raw_fd(), libc::LOCK_SH | libc::LOCK_NB) };
            locked != 0 && std::io::Error::last_os_error().kind() == ErrorKind::WouldBlock
        })
    })
}

/// Whether an address answers with an image: Discord shows a broken picture for one that does not.
fn image_answers(url: &str) -> bool {
    let agent: ureq::Agent = ureq::Agent::config_builder()
        .timeout_global(Some(Duration::from_secs(5)))
        .build()
        .into();
    agent.head(url).call().is_ok_and(|response| {
        response
            .headers()
            .get("content-type")
            .and_then(|value| value.to_str().ok())
            .is_some_and(|kind| kind.starts_with("image/"))
    })
}

/// `text` in the 2 to 128 characters Discord takes.
fn fitted(text: &str) -> String {
    let text = text.trim();
    if text.chars().count() > MAX_TEXT {
        let mut cut: String = text.chars().take(MAX_TEXT - 1).collect();
        cut.push('…');
        return cut;
    }
    if text.chars().count() == 1 {
        return format!("{text}\u{200b}");
    }
    text.to_owned()
}

fn payload(activity: &Activity, image: Option<&str>, nonce: u64) -> Value {
    let name = fitted(&activity.name);
    let mut shown = json!({
        "type": 0,
        // Friends' lists show the details, the game, instead of the application's name.
        "status_display_type": 2,
        "details": name,
        "timestamps": {"start": activity.started},
    });
    if let Some(image) = image {
        shown["assets"] = json!({"large_image": image, "large_text": name});
    }
    json!({
        "cmd": "SET_ACTIVITY",
        "args": {"pid": std::process::id(), "activity": shown},
        "nonce": nonce.to_string(),
    })
}

fn frame(opcode: u32, body: &[u8]) -> Vec<u8> {
    let mut bytes = Vec::with_capacity(8 + body.len());
    bytes.extend_from_slice(&opcode.to_le_bytes());
    bytes.extend_from_slice(&(body.len() as u32).to_le_bytes());
    bytes.extend_from_slice(body);
    bytes
}

/// A connection to Discord's socket, and what has been read of its next frame.
struct Connection {
    stream: UnixStream,
    buffer: Vec<u8>,
}

impl Connection {
    /// Connects to the first Discord socket that answers, and introduces MetalSharp.
    fn open(application: &str, dirs: &[PathBuf]) -> Option<Self> {
        dirs.iter()
            .flat_map(|dir| (0..10).map(move |n| dir.join(format!("discord-ipc-{n}"))))
            .find_map(|path| {
                let stream = UnixStream::connect(path).ok()?;
                stream.set_write_timeout(Some(REPLY_TIMEOUT)).ok()?;
                let mut connection = Self {
                    stream,
                    buffer: Vec::new(),
                };
                let hello = json!({"v": 1, "client_id": application}).to_string();
                connection.send(HANDSHAKE, hello.as_bytes()).ok()?;
                let deadline = Instant::now() + REPLY_TIMEOUT;
                while Instant::now() < deadline {
                    match connection.receive(Duration::from_millis(200)).ok()? {
                        Some(reply) if reply["evt"] == "READY" => return Some(connection),
                        _ => {}
                    }
                }
                None
            })
    }

    fn send(&mut self, opcode: u32, body: &[u8]) -> std::io::Result<()> {
        self.stream.write_all(&frame(opcode, body))
    }

    /// The next message, or None when none came in `wait`. An error means the connection is over.
    fn receive(&mut self, wait: Duration) -> std::io::Result<Option<Value>> {
        self.stream
            .set_read_timeout(Some(wait.max(Duration::from_millis(1))))?;
        loop {
            if let Some((opcode, body)) = self.take_frame()? {
                match opcode {
                    FRAME => return Ok(serde_json::from_slice(&body).ok()),
                    PING => self.send(PONG, &body)?,
                    CLOSE => {
                        // {"code": 4000, "message": "Invalid Client ID"}, for one
                        eprintln!("[discord] closed: {}", String::from_utf8_lossy(&body));
                        return Err(ErrorKind::ConnectionAborted.into());
                    }
                    _ => {}
                }
                continue;
            }
            let mut chunk = [0u8; 4096];
            match self.stream.read(&mut chunk) {
                Ok(0) => return Err(ErrorKind::UnexpectedEof.into()),
                Ok(count) => self.buffer.extend_from_slice(&chunk[..count]),
                Err(error) if error.kind() == ErrorKind::Interrupted => {}
                Err(error)
                    if matches!(error.kind(), ErrorKind::WouldBlock | ErrorKind::TimedOut) =>
                {
                    return Ok(None);
                }
                Err(error) => return Err(error),
            }
        }
    }

    fn take_frame(&mut self) -> std::io::Result<Option<(u32, Vec<u8>)>> {
        let Some(header) = self.buffer.first_chunk::<8>() else {
            return Ok(None);
        };
        let opcode = u32::from_le_bytes([header[0], header[1], header[2], header[3]]);
        let length = u32::from_le_bytes([header[4], header[5], header[6], header[7]]) as usize;
        if length > MAX_FRAME {
            return Err(ErrorKind::InvalidData.into());
        }
        if self.buffer.len() < 8 + length {
            return Ok(None);
        }
        let body = self.buffer[8..8 + length].to_vec();
        self.buffer.drain(..8 + length);
        Ok(Some((opcode, body)))
    }
}

struct Worker {
    application: String,
    /// Folders Discord's socket is looked for in.
    dirs: Vec<PathBuf>,
    temp: PathBuf,
    image_answers: fn(&str) -> bool,
    wanted: Option<Activity>,
    connection: Option<Connection>,
    /// What Discord was told last on this connection, and when.
    sent: Option<(Activity, Instant)>,
    /// The art found for an activity's addresses, so a reconnection does not look again.
    image: Option<(Vec<String>, Option<String>)>,
    retry_at: Instant,
    nonce: u64,
}

impl Worker {
    fn new(
        application: String,
        dirs: Vec<PathBuf>,
        temp: PathBuf,
        image_answers: fn(&str) -> bool,
    ) -> Self {
        Self {
            application,
            dirs,
            temp,
            image_answers,
            wanted: None,
            connection: None,
            sent: None,
            image: None,
            retry_at: Instant::now(),
            nonce: 0,
        }
    }

    /// Until the app is gone.
    fn run(mut self, receiver: &Receiver<Option<Activity>>) {
        loop {
            // With no game there is nothing to wake up for but the next one.
            let next = if self.wanted.is_none() && self.connection.is_none() {
                receiver.recv().map_err(|_| RecvTimeoutError::Disconnected)
            } else {
                receiver.recv_timeout(POLL)
            };
            match next {
                Ok(activity) => {
                    self.wanted = receiver.try_iter().last().unwrap_or(activity);
                }
                Err(RecvTimeoutError::Timeout) => {}
                Err(RecvTimeoutError::Disconnected) => return,
            }
            self.step();
        }
    }

    /// Brings Discord to what is wanted, as far as it can be now.
    fn step(&mut self) {
        let Some(activity) = self
            .wanted
            .clone()
            .filter(|_| !game_shows_its_own(&self.temp))
        else {
            self.disconnect();
            return;
        };
        if self.connection.is_none() {
            if Instant::now() < self.retry_at {
                return;
            }
            self.connection = Connection::open(&self.application, &self.dirs);
            if self.connection.is_none() {
                self.retry_at = Instant::now() + RETRY;
                return;
            }
        }
        let due = match &self.sent {
            Some((sent, at)) => *sent != activity && at.elapsed() >= UPDATE_INTERVAL,
            None => true,
        };
        if due {
            let image = self.image_for(&activity);
            self.nonce += 1;
            let body = payload(&activity, image.as_deref(), self.nonce).to_string();
            let connection = self.connection.as_mut().expect("connected above");
            if connection.send(FRAME, body.as_bytes()).is_err() {
                self.lost();
                return;
            }
            self.sent = Some((activity, Instant::now()));
        }
        // Replies, and Discord quitting, which ends the connection.
        while let Some(connection) = self.connection.as_mut() {
            match connection.receive(Duration::from_millis(1)) {
                Ok(Some(reply)) if reply["evt"] == "ERROR" => {
                    eprintln!("[discord] refused: {}", reply["data"]["message"]);
                }
                Ok(Some(_)) => {}
                Ok(None) => break,
                Err(_) => self.lost(),
            }
        }
    }

    fn image_for(&mut self, activity: &Activity) -> Option<String> {
        if let Some((images, found)) = &self.image
            && *images == activity.images
        {
            return found.clone();
        }
        let found = activity
            .images
            .iter()
            .find(|url| {
                url.starts_with("https://")
                    && url.len() <= MAX_IMAGE_URL
                    && (self.image_answers)(url)
            })
            .cloned();
        self.image = Some((activity.images.clone(), found.clone()));
        found
    }

    fn disconnect(&mut self) {
        self.connection = None;
        self.sent = None;
    }

    fn lost(&mut self) {
        self.disconnect();
        self.retry_at = Instant::now() + RETRY;
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::os::unix::net::UnixListener;

    /// A folder for a test's socket. Short, as a socket's path has to fit in 104 bytes.
    struct Folder(PathBuf);
    impl Folder {
        fn new(name: &str) -> Self {
            let path = PathBuf::from(format!("/tmp/msd-{}-{name}", std::process::id()));
            let _ = std::fs::remove_dir_all(&path);
            std::fs::create_dir_all(&path).unwrap();
            Self(path)
        }
        fn discord(&self, n: u32) -> UnixListener {
            UnixListener::bind(self.0.join(format!("discord-ipc-{n}"))).unwrap()
        }
        fn worker(&self) -> Worker {
            Worker::new("123".into(), vec![self.0.clone()], self.0.clone(), |url| {
                url.contains("good")
            })
        }
    }
    impl Drop for Folder {
        fn drop(&mut self) {
            let _ = std::fs::remove_dir_all(&self.0);
        }
    }

    fn game(name: &str) -> Activity {
        Activity {
            name: name.into(),
            started: 1_700_000_000,
            images: vec![
                "https://example.com/missing.jpg".into(),
                "https://example.com/good.jpg".into(),
            ],
        }
    }

    fn read_frame(stream: &mut UnixStream) -> Option<(u32, Value)> {
        let mut header = [0u8; 8];
        stream.read_exact(&mut header).ok()?;
        let length = u32::from_le_bytes(header[4..].try_into().unwrap()) as usize;
        let mut body = vec![0u8; length];
        stream.read_exact(&mut body).ok()?;
        let opcode = u32::from_le_bytes(header[..4].try_into().unwrap());
        Some((opcode, serde_json::from_slice(&body).unwrap()))
    }

    /// Discord's side of one connection: the handshake, then each activity it is told, until it ends.
    fn serve(listener: UnixListener) -> Receiver<Value> {
        let (sender, receiver) = channel();
        std::thread::spawn(move || {
            let (mut stream, _) = listener.accept().unwrap();
            let (opcode, hello) = read_frame(&mut stream).unwrap();
            assert_eq!(opcode, HANDSHAKE);
            sender.send(hello).unwrap();
            // a frame in two pieces, with a ping before it
            let mut bytes = frame(PING, b"{}");
            bytes.extend(frame(FRAME, br#"{"cmd":"DISPATCH","evt":"READY"}"#));
            stream.write_all(&bytes[..20]).unwrap();
            std::thread::sleep(Duration::from_millis(30));
            stream.write_all(&bytes[20..]).unwrap();
            while let Some((opcode, message)) = read_frame(&mut stream) {
                if opcode == FRAME {
                    sender.send(message).unwrap();
                } else {
                    assert_eq!(opcode, PONG);
                }
            }
            // the end of the connection
            let _ = sender.send(Value::Null);
        });
        receiver
    }

    const WAIT: Duration = Duration::from_secs(5);

    #[test]
    fn the_game_is_shown_and_taken_off_with_the_connection() {
        let folder = Folder::new("shown");
        let discord = serve(folder.discord(0));
        let mut worker = folder.worker();
        worker.wanted = Some(game("Hades"));
        worker.step();
        assert_eq!(
            discord.recv_timeout(WAIT).unwrap(),
            json!({"v": 1, "client_id": "123"})
        );
        let message = discord.recv_timeout(WAIT).unwrap();
        assert_eq!(message["cmd"], "SET_ACTIVITY");
        assert_eq!(message["args"]["pid"], std::process::id());
        let shown = &message["args"]["activity"];
        assert_eq!(shown["details"], "Hades");
        assert_eq!(shown["timestamps"]["start"], 1_700_000_000);
        // the first address that answers
        assert_eq!(
            shown["assets"]["large_image"],
            "https://example.com/good.jpg"
        );
        // nothing new: nothing sent
        worker.step();
        assert!(discord.recv_timeout(Duration::from_millis(100)).is_err());
        worker.wanted = None;
        worker.step();
        assert_eq!(discord.recv_timeout(WAIT).unwrap(), Value::Null);
    }

    #[test]
    fn a_missing_or_restarted_discord_is_tried_again_later() {
        let folder = Folder::new("later");
        let mut worker = folder.worker();
        worker.wanted = Some(game("Hades"));
        worker.step();
        assert!(worker.connection.is_none());
        // started since, on its second socket: not tried until the wait is over
        let discord = serve(folder.discord(1));
        worker.step();
        assert!(worker.connection.is_none());
        worker.retry_at = Instant::now();
        worker.step();
        assert!(discord.recv_timeout(WAIT).is_ok());
        assert_eq!(discord.recv_timeout(WAIT).unwrap()["cmd"], "SET_ACTIVITY");
        // Discord quits: the activity is sent anew on the next connection
        let (ours, theirs) = UnixStream::pair().unwrap();
        worker.connection = Some(Connection {
            stream: ours,
            buffer: Vec::new(),
        });
        drop(theirs);
        worker.step();
        assert!(worker.connection.is_none() && worker.sent.is_none());
        assert!(worker.retry_at > Instant::now());
    }

    #[test]
    fn a_game_with_its_own_details_takes_the_place() {
        let folder = Folder::new("own");
        let discord = serve(folder.discord(0));
        let mut worker = folder.worker();
        worker.wanted = Some(game("Hades"));
        let marks = folder.0.join(GAME_PRESENCE_DIR);
        std::fs::create_dir_all(&marks).unwrap();
        // left by a bridge that is gone
        std::fs::write(marks.join("1"), "").unwrap();
        worker.step();
        assert!(worker.connection.is_some());
        let bridge = std::fs::File::create(marks.join("2")).unwrap();
        let locked = unsafe {
            use std::os::fd::AsRawFd;
            libc::flock(bridge.as_raw_fd(), libc::LOCK_EX | libc::LOCK_NB)
        };
        assert_eq!(locked, 0);
        worker.step();
        assert!(worker.connection.is_none());
        assert!(discord.iter().any(|message| message.is_null()));
        drop(bridge);
        assert!(!game_shows_its_own(&folder.0));
    }

    #[test]
    fn names_fit_discords_limits() {
        assert_eq!(fitted(" Hades "), "Hades");
        assert_eq!(fitted("N").chars().count(), 2);
        let long = fitted(&"é".repeat(300));
        assert_eq!(long.chars().count(), MAX_TEXT);
        assert!(long.ends_with('…'));
    }

    #[test]
    fn a_process_has_a_start_time() {
        let started = process_started(u64::from(std::process::id())).unwrap();
        let now = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap()
            .as_secs();
        assert!(started <= now && now - started < 24 * 3600);
        assert_eq!(process_started(0), None);
    }
}
