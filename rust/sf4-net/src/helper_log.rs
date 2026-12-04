//! The helper's own log, `sf4-net.log` in the folder the launcher and game log
//! to. It records what the game's log cannot see: which paths a game
//! connection opened, which one carried the game, and how a link ended. A
//! helper keeps its file under `MAX_BYTES` by moving it to `PREVIOUS`. It
//! names peers by their short id and paths by kind (`invite::Route`), never
//! an address, a key, a ticket or an invitation. Nothing is written until
//! `start` names a folder, which only the Windows helper does.
use std::{
    fmt, fs,
    io::{self, Write},
    path::{Path, PathBuf},
    sync::{Mutex, OnceLock},
    time::Duration,
};

use iroh::{EndpointId, TransportAddr, endpoint::Connection};
use tokio::time::Instant;

pub const FILE: &str = "sf4-net.log";
/// The file before the current one; each rotation replaces it.
pub const PREVIOUS: &str = "sf4-net.1.log";
pub const MAX_BYTES: u64 = 512 * 1024;

static LOG: OnceLock<Mutex<RollingFile>> = OnceLock::new();

/// Opens the log in `directory`, which must exist. Only the first call counts.
pub fn start(directory: &Path) -> io::Result<()> {
    let file = RollingFile::open(directory, MAX_BYTES)?;
    let _ = LOG.set(Mutex::new(file));
    Ok(())
}

/// Whether `start` opened a log.
pub fn active() -> bool {
    LOG.get().is_some()
}

/// One line, stamped with the local time, as the game's log, and this
/// process's id. A message can carry text a peer chose (a connection's close
/// reason), so it stays on its one line (`one_line`).
pub fn write(message: fmt::Arguments) {
    let message = one_line(&message.to_string());
    #[cfg(test)]
    CAPTURED.with_borrow_mut(|lines| {
        if let Some(lines) = lines {
            lines.push(message.clone());
        }
    });
    let Some(log) = LOG.get() else {
        return;
    };
    let line = format!("[{}] [{}] {message}\n", local_time(), std::process::id());
    if let Ok(mut log) = log.lock() {
        log.write(&line);
    }
}

/// `text` with every control character, and the Unicode line and paragraph
/// separators, escaped (`\n`, `\u{1b}`): nothing in it can start a line of
/// its own or rewrite one on a terminal.
fn one_line(text: &str) -> String {
    let mut line = String::with_capacity(text.len());
    for character in text.chars() {
        if character.is_control() || matches!(character, '\u{2028}' | '\u{2029}') {
            line.extend(character.escape_default());
        } else {
            line.push(character);
        }
    }
    line
}

#[cfg(test)]
thread_local! {
    static CAPTURED: std::cell::RefCell<Option<Vec<String>>> = const { std::cell::RefCell::new(None) };
}

/// Tests: the lines written on this thread while it lives. A test's runtime
/// runs the actors it spawns on its own thread, so their lines are seen too.
#[cfg(test)]
pub(crate) struct Capture;

#[cfg(test)]
impl Capture {
    pub(crate) fn start() -> Self {
        CAPTURED.set(Some(Vec::new()));
        Self
    }

    pub(crate) fn lines(&self) -> Vec<String> {
        CAPTURED.with_borrow(|lines| lines.clone().unwrap_or_default())
    }
}

#[cfg(test)]
impl Drop for Capture {
    fn drop(&mut self) {
        CAPTURED.set(None);
    }
}

/// How the helper log names a game link: its generation and the peer's short id.
pub(crate) fn game_tag(peer: EndpointId, generation: u64) -> String {
    format!("game {generation} peer {}", peer.fmt_short())
}

/// `format!`-style line in the helper log; nothing without one.
#[macro_export]
macro_rules! helper_log {
    ($($arg:tt)*) => {
        $crate::helper_log::write(format_args!($($arg)*))
    };
}

pub(crate) struct RollingFile {
    path: PathBuf,
    previous: PathBuf,
    file: Option<fs::File>,
    size: u64,
    limit: u64,
}

impl RollingFile {
    pub(crate) fn open(directory: &Path, limit: u64) -> io::Result<Self> {
        let path = directory.join(FILE);
        let file = fs::OpenOptions::new()
            .create(true)
            .append(true)
            .open(&path)?;
        let size = file.metadata()?.len();
        Ok(Self {
            previous: directory.join(PREVIOUS),
            path,
            file: Some(file),
            size,
            limit,
        })
    }

    pub(crate) fn write(&mut self, line: &str) {
        if self.size + line.len() as u64 > self.limit {
            self.rotate();
        }
        if let Some(file) = &mut self.file
            && file.write_all(line.as_bytes()).is_ok()
        {
            self.size += line.len() as u64;
        }
    }

    /// Moves the current file over the previous one and starts a new one.
    /// Another helper that still has the file open goes on writing to the
    /// moved file (Rust opens files with delete sharing); a reader without
    /// that sharing makes the move fail, and the next line tries again.
    fn rotate(&mut self) {
        self.file = None;
        let moved = fs::rename(&self.path, &self.previous).is_ok();
        let reopened = fs::OpenOptions::new()
            .create(true)
            .append(true)
            .open(&self.path);
        self.file = reopened.ok();
        if moved {
            self.size = self
                .file
                .as_ref()
                .and_then(|file| file.metadata().ok())
                .map_or(0, |metadata| metadata.len());
        }
    }
}

/// The local wall-clock time to the millisecond.
#[cfg(windows)]
fn local_time() -> String {
    use windows_sys::Win32::{Foundation::SYSTEMTIME, System::SystemInformation::GetLocalTime};
    // SAFETY: GetLocalTime only fills the structure it is given.
    let t = unsafe {
        let mut time: SYSTEMTIME = std::mem::zeroed();
        GetLocalTime(&mut time);
        time
    };
    format!(
        "{:04}-{:02}-{:02} {:02}:{:02}:{:02}.{:03}",
        t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds
    )
}

/// Only the Windows helper calls `start`; elsewhere seconds since the epoch.
#[cfg(not(windows))]
fn local_time() -> String {
    let since = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .unwrap_or_default();
    format!("{}.{:03}", since.as_secs(), since.subsec_millis())
}

/// At most `max` lines per `window`; the next line let through after a full
/// window says how many were left out.
pub(crate) struct Limit {
    window: Duration,
    max: u32,
    started: Option<Instant>,
    used: u32,
    suppressed: u32,
}

impl Limit {
    pub(crate) fn new(window: Duration, max: u32) -> Self {
        Self {
            window,
            max,
            started: None,
            used: 0,
            suppressed: 0,
        }
    }

    /// `Some(left out before it)` when a line at `now` may be written.
    pub(crate) fn admit(&mut self, now: Instant) -> Option<u32> {
        if self
            .started
            .is_none_or(|started| now.duration_since(started) >= self.window)
        {
            self.started = Some(now);
            self.used = 0;
        }
        if self.used >= self.max {
            self.suppressed += 1;
            return None;
        }
        self.used += 1;
        Some(std::mem::take(&mut self.suppressed))
    }
}

/// Path events of one game connection: at most this many lines a minute.
const PATH_LINES_PER_MINUTE: u32 = 30;

/// Logs `connection`'s path events (opened, selected, closed) until it
/// closes: holepunching and every move between relay and direct during the
/// game. Nothing is spawned without a log.
pub(crate) fn watch_paths(connection: &Connection, tag: String) {
    use iroh::endpoint::PathEvent;
    fn detail(remote: &TransportAddr) -> String {
        crate::invite::Route::of(Some(remote)).detail()
    }
    use n0_future::StreamExt;
    if !active() {
        return;
    }
    let mut events = connection.path_events();
    let watched = connection.clone();
    tokio::spawn(async move {
        let mut limit = Limit::new(Duration::from_secs(60), PATH_LINES_PER_MINUTE);
        while let Some(event) = events.next().await {
            let line = match &event {
                PathEvent::Opened { remote_addr, .. } => {
                    format!("path opened {}", detail(remote_addr))
                }
                PathEvent::Selected {
                    id, remote_addr, ..
                } => {
                    let rtt = watched
                        .paths()
                        .get(*id)
                        .map_or(0, |path| path.rtt().as_millis());
                    format!("path selected {} rtt={rtt}ms", detail(remote_addr))
                }
                PathEvent::Closed {
                    remote_addr,
                    last_stats,
                    ..
                } => format!(
                    "path closed {} rtt={}ms lost={} congestion={} sent={} received={}",
                    detail(remote_addr),
                    last_stats.rtt.as_millis(),
                    last_stats.lost_packets,
                    last_stats.congestion_events,
                    last_stats.udp_tx.datagrams,
                    last_stats.udp_rx.datagrams
                ),
                PathEvent::Lagged { missed, .. } => format!("path events missed={missed}"),
                _ => continue,
            };
            match limit.admit(Instant::now()) {
                Some(0) => crate::helper_log!("{tag}: {line}"),
                Some(left_out) => {
                    crate::helper_log!("{tag}: {line} ({left_out} earlier path lines left out)")
                }
                None => {}
            }
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_file_rotates_into_one_previous_file() {
        let directory = std::env::temp_dir().join(format!("sf4-net-log-{}", std::process::id()));
        let _ = fs::remove_dir_all(&directory);
        fs::create_dir_all(&directory).unwrap();
        let mut log = RollingFile::open(&directory, 100).unwrap();
        let line = format!("{}\n", "a".repeat(39));
        for _ in 0..2 {
            log.write(&line);
        }
        assert!(!directory.join(PREVIOUS).exists());
        log.write(&line);
        log.write("b\n");
        assert_eq!(
            fs::read_to_string(directory.join(PREVIOUS)).unwrap(),
            line.repeat(2)
        );
        assert_eq!(
            fs::read_to_string(directory.join(FILE)).unwrap(),
            format!("{line}b\n")
        );
        for _ in 0..6 {
            log.write(&line);
        }
        let total: u64 = fs::read_dir(&directory)
            .unwrap()
            .map(|entry| entry.unwrap().metadata().unwrap().len())
            .sum();
        assert_eq!(fs::read_dir(&directory).unwrap().count(), 2);
        assert!(total <= 200, "{total}");
        // A reopened log goes on from the size it finds.
        drop(log);
        let reopened = RollingFile::open(&directory, 100).unwrap();
        assert_eq!(
            reopened.size,
            fs::metadata(directory.join(FILE)).unwrap().len()
        );
        fs::remove_dir_all(&directory).unwrap();
    }

    #[test]
    fn a_line_keeps_text_a_peer_chose_on_that_line() {
        let log = Capture::start();
        let reason = "closed by peer: x\r\n[0] next\u{1b}[2J\u{2028}é";
        crate::helper_log!("close={reason}");
        assert_eq!(
            log.lines(),
            [r"close=closed by peer: x\r\n[0] next\u{1b}[2J\u{2028}é"]
        );
    }

    #[test]
    fn a_burst_is_cut_and_the_next_window_says_how_much() {
        let start = Instant::now();
        let mut limit = Limit::new(Duration::from_secs(60), 3);
        let admitted: Vec<_> = (0..10).map(|_| limit.admit(start)).collect();
        assert_eq!(admitted[..3], [Some(0), Some(0), Some(0)]);
        assert!(admitted[3..].iter().all(Option::is_none));
        assert_eq!(limit.admit(start + Duration::from_secs(59)), None);
        assert_eq!(limit.admit(start + Duration::from_secs(60)), Some(8));
        assert_eq!(limit.admit(start + Duration::from_secs(61)), Some(0));
    }
}
