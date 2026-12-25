//! Checks this PC's clock against an Ember server's, once per helper run.
//!
//! Windows paces the game with this clock, so a clock that runs slow plays
//! every frame late. That player falls behind every opponent, and each
//! opponent then rolls back and waits at GGPO's prediction limit all match,
//! while the player's own game looks smooth. One PC measured 8.1% slow (a
//! Ryzen with a changed base clock under VBS) and spoiled matches for every
//! opponent it met. The report puts that in the game's log before a match.
use super::Event;
use std::time::{Duration, Instant, SystemTime};
use tokio::{sync::mpsc, task::JoinHandle, time::sleep};

/// The helper starts with the game; the first reading waits until the
/// launch's own network work has settled.
const FIRST_AFTER: Duration = Duration::from_secs(15);
/// Time between the two readings. A Date header counts whole seconds, so the
/// server time between two readings is off by under a second: under 0.56% of
/// this span. Each reading is taken when its answer arrives, so a difference
/// in how long the two answers took to arrive adds to that; `OFF_PPM` leaves
/// room for it.
const SPAN: Duration = Duration::from_secs(180);
/// Tries for each reading, offline or with the site down, and the wait
/// between them.
const TRIES: u32 = 5;
const RETRY: Duration = Duration::from_secs(60);
/// Well above the 0.56% a healthy clock can show over `SPAN`. A clock 3.5%
/// slow already kept its player five frames behind every opponent.
const OFF_PPM: u32 = 20_000;

/// The server's time and this PC's clock at the same moment.
#[derive(Clone, Copy, Debug)]
pub(super) struct Reading {
    pub server: SystemTime,
    pub local: Instant,
}

/// How much faster (positive) or slower (negative) this PC's clock ran than
/// the server's, in parts per million, over `span_secs` of server time.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) struct Drift {
    pub ppm: i32,
    pub span_secs: u32,
}

impl Drift {
    pub(super) fn between(first: Reading, second: Reading) -> Option<Self> {
        // A server date that stood still or went back says nothing.
        let server = second
            .server
            .duration_since(first.server)
            .ok()
            .filter(|server| !server.is_zero())?;
        let local = second.local.checked_duration_since(first.local)?;
        let ppm = (local.as_secs_f64() / server.as_secs_f64() - 1.0) * 1e6;
        Some(Self {
            ppm: ppm.clamp(i32::MIN as f64, i32::MAX as f64) as i32,
            span_secs: u32::try_from(server.as_secs()).unwrap_or(u32::MAX),
        })
    }

    /// Off by enough to spoil the opponent's matches.
    pub(super) fn off(self) -> bool {
        self.ppm.unsigned_abs() >= OFF_PPM
    }
}

impl From<Drift> for Event {
    fn from(drift: Drift) -> Self {
        Event::ClockReport {
            drift_ppm: drift.ppm,
            span_secs: drift.span_secs,
            off: drift.off(),
        }
    }
}

/// One reading: this PC's clock is read as the answer's headers arrive.
async fn read(client: &reqwest::Client, url: &str) -> Option<Reading> {
    let response = client.head(url).send().await.ok()?;
    let local = Instant::now();
    let date = response
        .headers()
        .get(reqwest::header::DATE)?
        .to_str()
        .ok()?;
    let server = httpdate::parse_http_date(date).ok()?;
    Some(Reading { server, local })
}

/// A reading, tried again after `RETRY` while the server does not answer.
async fn read_retrying(client: &reqwest::Client, url: &str) -> Option<Reading> {
    for _ in 1..TRIES {
        if let Some(reading) = read(client, url).await {
            return Some(reading);
        }
        sleep(RETRY).await;
    }
    read(client, url).await
}

/// Takes the two readings from `reference` (any answer carries the server's
/// time) and sends one report. It runs beside the actor, so leaving a room,
/// which ends the actor's tasks, does not end it.
pub(super) fn spawn(events: mpsc::Sender<Event>, reference: String) -> JoinHandle<()> {
    tokio::spawn(async move {
        let Some(client) = crate::short_invite::client() else {
            return;
        };
        sleep(FIRST_AFTER).await;
        let Some(first) = read_retrying(client, &reference).await else {
            return;
        };
        sleep(SPAN).await;
        let Some(second) = read_retrying(client, &reference).await else {
            return;
        };
        if let Some(drift) = Drift::between(first, second) {
            let _ = events.send(drift.into()).await;
        }
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn reading(start: (SystemTime, Instant), server_secs: u64, local_ms: u64) -> Reading {
        Reading {
            server: start.0 + Duration::from_secs(server_secs),
            local: start.1 + Duration::from_millis(local_ms),
        }
    }

    #[test]
    fn a_slow_clock_is_reported_off() {
        let start = (
            SystemTime::UNIX_EPOCH + Duration::from_secs(1_796_000_000),
            Instant::now(),
        );
        // The case that led here: 130.9 s passed while this PC counted 120.3 s.
        let drift = Drift::between(reading(start, 0, 0), reading(start, 131, 120_298)).unwrap();
        assert!((-85_000..=-80_000).contains(&drift.ppm), "{drift:?}");
        assert_eq!(drift.span_secs, 131);
        assert!(drift.off());
        let fast = Drift::between(reading(start, 0, 0), reading(start, 180, 184_000)).unwrap();
        assert!(fast.ppm > 0 && fast.off());
    }

    #[test]
    fn whole_second_dates_leave_a_healthy_clock_alone() {
        let start = (SystemTime::UNIX_EPOCH, Instant::now());
        // The worst a correct clock can show: the Date header lags a full
        // second at one reading and not at the other.
        for (server, local) in [(180, 181_000), (181, 180_000), (180, 180_000)] {
            let drift =
                Drift::between(reading(start, 0, 0), reading(start, server, local)).unwrap();
            assert!(!drift.off(), "{drift:?}");
        }
    }

    #[test]
    fn a_server_date_that_stood_still_or_went_back_gives_no_report() {
        let start = (
            SystemTime::UNIX_EPOCH + Duration::from_secs(1000),
            Instant::now(),
        );
        assert_eq!(
            Drift::between(reading(start, 0, 0), reading(start, 0, 180_000)),
            None
        );
        assert_eq!(
            Drift::between(reading(start, 100, 0), reading(start, 0, 100_000)),
            None
        );
    }

    #[tokio::test]
    async fn a_reading_takes_the_servers_date_header() {
        use tokio::io::{AsyncReadExt, AsyncWriteExt};
        let listener = tokio::net::TcpListener::bind("127.0.0.1:0").await.unwrap();
        let url = format!("http://{}/", listener.local_addr().unwrap());
        let server = tokio::spawn(async move {
            let (mut socket, _) = listener.accept().await.unwrap();
            let mut request = [0u8; 1024];
            let _ = socket.read(&mut request).await.unwrap();
            let answer = "HTTP/1.1 404 Not Found\r\nDate: Wed, 02 Dec 2026 11:54:05 GMT\r\nContent-Length: 0\r\n\r\n";
            socket.write_all(answer.as_bytes()).await.unwrap();
        });
        let before = Instant::now();
        let reading = read(crate::short_invite::client().unwrap(), &url)
            .await
            .unwrap();
        server.await.unwrap();
        assert_eq!(
            reading.server,
            httpdate::parse_http_date("Wed, 02 Dec 2026 11:54:05 GMT").unwrap()
        );
        assert!(reading.local >= before);
    }

    #[test]
    fn the_report_carries_only_the_drift() {
        let json = serde_json::to_value(Event::from(Drift {
            ppm: -81_120,
            span_secs: 131,
        }))
        .unwrap();
        assert_eq!(json["type"], "clock_report");
        assert_eq!(json["drift_ppm"], -81_120);
        assert_eq!(json["span_secs"], 131);
        assert_eq!(json["off"], true);
        assert_eq!(json.as_object().unwrap().len(), 4);
    }
}
