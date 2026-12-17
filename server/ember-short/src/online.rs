//! Aggregates the three per-game presence snapshots into the public counts.
//!
//! Each snapshot is a header line `ember-online-v1 <unix seconds>\n` followed
//! by up to 20,000 rows of `<game> <32 lowercase hex digest>\n`, where game
//! is one of `usf4`, `sfxt` or `sfv` and the digest stands for an Ember ID
//! rather than the raw id. Every snapshot must parse, be at most 35 seconds
//! old (never from the future), and end with a newline, or the aggregate is
//! withheld. A digest counts once in `total` and once under each game it
//! appears under, within and across sources: one friend can show up in more
//! than one game.

use std::{
    collections::HashSet, convert::Infallible, fs::OpenOptions, io::Read, path::Path, sync::Mutex,
    time::Duration,
};

use axum::{
    extract::State,
    http::{StatusCode, header},
    response::{IntoResponse, Response},
};

use super::{AppState, Clock, status};

const HEADER: &str = "ember-online-v1 ";
/// Snapshots older than this, or newer than `now`, are refused.
const MAX_AGE_SECS: u64 = 35;
/// Rows in one snapshot.
const MAX_ROWS: usize = 20_000;
/// Length of the lowercase hex digest of an Ember ID.
const DIGEST_BYTES: usize = 32;

// Header, a decimal u64, LF and the longest possible rows with separators.
const LIMIT: u64 = (HEADER.len() + 21 + MAX_ROWS * (4 + 1 + DIGEST_BYTES + 1)) as u64;

#[derive(Default)]
pub(super) struct Cache(Mutex<Option<Snapshot>>);

struct Snapshot {
    refreshed: u64,
    oldest: u64,
    body: String,
}

fn read(path: &Path) -> Option<String> {
    let mut options = OpenOptions::new();
    options.read(true);
    #[cfg(unix)]
    std::os::unix::fs::OpenOptionsExt::custom_flags(
        &mut options,
        libc::O_NOFOLLOW | libc::O_NONBLOCK,
    );
    let file = options.open(path).ok()?;
    let info = file.metadata().ok()?;
    if !info.is_file() || info.len() > LIMIT {
        return None;
    }
    let mut text = String::new();
    file.take(LIMIT + 1).read_to_string(&mut text).ok()?;
    (text.len() <= LIMIT as usize).then_some(text)
}

fn load(root: &Path, clock: Clock) -> Option<Snapshot> {
    let usf4 = read(&root.join("usf4/players"))?;
    let sfxt = read(&root.join("sfxt/players"))?;
    let sfv = read(&root.join("sfv/players"))?;
    // A bridge may have replaced a file while we were reading another.
    aggregate([&usf4, &sfxt, &sfv], clock())
}

// Neither disk access nor personal identifiers belong on the HTTP path.
pub(super) async fn refresh(state: &AppState, directory: &Path) -> Infallible {
    loop {
        let root = directory.to_owned();
        let clock = state.clock.clone();
        let counts = tokio::task::spawn_blocking(move || load(&root, clock))
            .await
            .ok()
            .flatten();
        *state.population.0.lock().unwrap_or_else(|e| e.into_inner()) = counts;
        tokio::time::sleep(Duration::from_secs(5)).await;
    }
}

pub(super) async fn counts(State(state): State<AppState>) -> Response {
    let now = (state.clock)();
    let latest = state.population.0.lock().unwrap_or_else(|e| e.into_inner());
    match latest.as_ref() {
        Some(snapshot) if now >= snapshot.refreshed && now <= snapshot.valid_until() => {
            let cache_control = if snapshot.valid_until() - now < 5 {
                "no-store"
            } else {
                "public, max-age=5"
            };
            (
                [
                    (header::CACHE_CONTROL, cache_control),
                    (header::CONTENT_TYPE, "application/json"),
                ],
                snapshot.body.clone(),
            )
                .into_response()
        }
        _ => status(StatusCode::SERVICE_UNAVAILABLE),
    }
}

impl Snapshot {
    fn valid_until(&self) -> u64 {
        self.oldest
            .saturating_add(MAX_AGE_SECS)
            .min(self.refreshed.saturating_add(10))
    }
}

fn aggregate(sources: [&str; 3], now: u64) -> Option<Snapshot> {
    let mut oldest = now;
    let mut ids = HashSet::new();
    let mut usf4 = HashSet::new();
    let mut sfxt = HashSet::new();
    let mut sfv = HashSet::new();
    for source in sources {
        let mut lines = source.split_terminator('\n');
        let stamp = lines.next()?.strip_prefix(HEADER)?;
        if !source.ends_with('\n') || !stamp.bytes().all(|b| b.is_ascii_digit()) {
            return None;
        }
        let stamp = stamp.parse().ok()?;
        if now.checked_sub(stamp)? > MAX_AGE_SECS {
            return None;
        }
        oldest = oldest.min(stamp);
        for (index, line) in lines.enumerate() {
            let (name, digest) = line.split_once(' ')?;
            if index >= MAX_ROWS
                || digest.len() != DIGEST_BYTES
                || !digest
                    .bytes()
                    .all(|byte| matches!(byte, b'0'..=b'9' | b'a'..=b'f'))
            {
                return None;
            }
            let game = match name {
                "usf4" => &mut usf4,
                "sfxt" => &mut sfxt,
                "sfv" => &mut sfv,
                _ => return None,
            };
            ids.insert(digest);
            game.insert(digest);
        }
    }
    let body = format!(
        "{{\"total\":{},\"usf4\":{},\"sfxt\":{},\"sfv\":{}}}",
        ids.len(),
        usf4.len(),
        sfxt.len(),
        sfv.len(),
    );
    Some(Snapshot {
        refreshed: now,
        oldest,
        body,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{Limits, router};
    use axum::{
        body::{Body, to_bytes},
        http::Request,
    };
    use std::fs;
    use tower::ServiceExt;

    const NOW: u64 = 1_700_000_000;
    const X: &str = "0123456789abcdef0123456789abcdef";
    const Y: &str = "fedcba9876543210fedcba9876543210";

    #[tokio::test]
    async fn only_fresh_totals_are_public_and_visitors_cannot_add_players() {
        let state = AppState::new(Limits::default(), std::sync::Arc::new(|| NOW));
        let app = router(state.clone());
        let get = || {
            app.clone()
                .oneshot(Request::get("/s/online").body(Body::empty()).unwrap())
        };
        assert_eq!(
            get().await.unwrap().status(),
            StatusCode::SERVICE_UNAVAILABLE
        );
        let dir = std::env::temp_dir().join(format!("ember-count-{:032x}", rand::random::<u128>()));
        fs::create_dir(&dir).unwrap();
        let sample = source(NOW, &[("sfxt", X)]);
        for name in ["usf4", "sfxt", "sfv"] {
            fs::create_dir(dir.join(name)).unwrap();
            fs::write(dir.join(name).join("players"), &sample).unwrap();
        }
        let snapshot = load(&dir, state.clock.clone()).unwrap();
        fs::write(dir.join("sfv/players"), source(NOW - 36, &[])).unwrap();
        assert!(load(&dir, state.clock.clone()).is_none());
        for name in ["usf4", "sfxt", "sfv"] {
            fs::remove_file(dir.join(name).join("players")).unwrap();
            fs::remove_dir(dir.join(name)).unwrap();
        }
        assert!(load(&dir, state.clock.clone()).is_none());
        fs::remove_dir(&dir).unwrap();
        *state.population.0.lock().unwrap() = Some(snapshot);
        let post = Request::post("/s/online").body(Body::from(sample)).unwrap();
        assert_eq!(
            app.clone().oneshot(post).await.unwrap().status(),
            StatusCode::METHOD_NOT_ALLOWED
        );
        let response = get().await.unwrap();
        assert_eq!(response.status(), StatusCode::OK);
        assert_eq!(
            response.headers()[header::CACHE_CONTROL],
            "public, max-age=5"
        );
        assert_eq!(response.headers()[header::CONTENT_TYPE], "application/json");
        assert_eq!(
            to_bytes(response.into_body(), 128).await.unwrap(),
            r#"{"total":1,"usf4":0,"sfxt":1,"sfv":0}"#
        );
        state
            .population
            .0
            .lock()
            .unwrap()
            .as_mut()
            .unwrap()
            .refreshed = NOW - 11;
        assert_eq!(
            get().await.unwrap().status(),
            StatusCode::SERVICE_UNAVAILABLE
        );
    }

    fn source(stamp: u64, rows: &[(&str, &str)]) -> String {
        let mut text = format!("{HEADER}{stamp}\n");
        for (game, digest) in rows {
            text.push_str(game);
            text.push(' ');
            text.push_str(digest);
            text.push('\n');
        }
        text
    }

    #[test]
    fn shared_friends_count_once_per_game_across_sources() {
        // X is one friend: it plays sfxt and usf4 in one source and repeats
        // in another; Y is a second sfxt player. No source fixes a game.
        let a = source(NOW, &[("sfxt", X), ("usf4", X), ("sfxt", X)]);
        let b = source(NOW, &[("sfxt", X), ("sfxt", Y)]);
        let c = source(NOW, &[]);
        assert_eq!(
            aggregate([a.as_str(), b.as_str(), c.as_str()], NOW)
                .map(|s| s.body)
                .as_deref(),
            Some(r#"{"total":2,"usf4":1,"sfxt":2,"sfv":0}"#)
        );
    }

    #[test]
    fn empty_snapshots_aggregate_to_zero() {
        let empty = source(NOW, &[]);
        assert_eq!(
            aggregate([empty.as_str(); 3], NOW)
                .map(|s| s.body)
                .as_deref(),
            Some(r#"{"total":0,"usf4":0,"sfxt":0,"sfv":0}"#)
        );
    }

    #[test]
    fn unknown_game_is_refused() {
        let bad = source(NOW, &[("sf6", X)]);
        let good = source(NOW, &[]);
        assert!(aggregate([good.as_str(), bad.as_str(), good.as_str()], NOW).is_none());
    }

    #[test]
    fn malformed_rows_and_headers_are_refused() {
        let good = source(NOW, &[("sfxt", X)]);
        for bad in [
            // No final newline.
            format!("{HEADER}{NOW}\nsfxt {X}"),
            // Empty source.
            String::new(),
            // Wrong magic.
            format!("ember-online-v2 {NOW}\n"),
            // Timestamp missing, oversized, or negative.
            "ember-online-v1\n".to_owned(),
            format!("{HEADER}17000000000000000000000\n"),
            format!("{HEADER}-1\n"),
            // Digest of the wrong length.
            format!("{HEADER}{NOW}\nsfxt {:0>31}\n", "1"),
            format!("{HEADER}{NOW}\nsfxt {:0>33}\n", "1"),
            // Uppercase hex and a non-hex character.
            format!("{HEADER}{NOW}\nsfxt 0123456789ABCDEF0123456789abcdef\n"),
            format!("{HEADER}{NOW}\nsfxt 0123456789abcdef0123456789abcdeg\n"),
            // Missing and doubled separator, and a trailing space.
            format!("{HEADER}{NOW}\nsfxt\n"),
            format!("{HEADER}{NOW}\nsfxt  {X}\n"),
            format!("{HEADER}{NOW}\nsfxt {X} \n"),
        ] {
            assert!(aggregate([good.as_str(), bad.as_str(), good.as_str()], NOW).is_none());
        }
    }

    #[test]
    fn snapshot_age_boundaries_are_enforced() {
        let good = source(NOW, &[]);
        for stamp in [NOW, NOW - MAX_AGE_SECS] {
            assert!(
                aggregate(
                    [good.as_str(), source(stamp, &[]).as_str(), good.as_str()],
                    NOW
                )
                .is_some()
            );
        }
        for stamp in [NOW + 1, NOW - MAX_AGE_SECS - 1] {
            assert!(
                aggregate(
                    [good.as_str(), source(stamp, &[]).as_str(), good.as_str()],
                    NOW
                )
                .is_none()
            );
        }
    }

    #[tokio::test]
    async fn counts_serve_fresh_snapshot_with_remaining_freshness() {
        let state = AppState::new(Limits::default(), std::sync::Arc::new(|| NOW));
        let app = router(state.clone());
        let load_at = |refreshed, oldest| {
            let a = source(refreshed, &[]);
            let b = source(oldest, &[]);
            let snapshot = aggregate([&a, &b, &a], refreshed).unwrap();
            *state.population.0.lock().unwrap() = Some(snapshot);
        };
        load_at(NOW, NOW - 30);
        let response = app
            .clone()
            .oneshot(Request::get("/s/online").body(Body::empty()).unwrap())
            .await
            .unwrap();
        assert_eq!(response.status(), StatusCode::OK);
        assert_eq!(
            response.headers()[header::CACHE_CONTROL],
            "public, max-age=5"
        );
        // Remaining freshness below 5 s: no-store so nginx cannot extend.
        load_at(NOW, NOW - 35);
        let response = app
            .clone()
            .oneshot(Request::get("/s/online").body(Body::empty()).unwrap())
            .await
            .unwrap();
        assert_eq!(response.status(), StatusCode::OK);
        assert_eq!(response.headers()[header::CACHE_CONTROL], "no-store");
        // Stale snapshot: refused regardless of refresh age.
        load_at(NOW - 1, NOW - 36);
        assert_eq!(
            app.clone()
                .oneshot(Request::get("/s/online").body(Body::empty()).unwrap())
                .await
                .unwrap()
                .status(),
            StatusCode::SERVICE_UNAVAILABLE
        );
        // Backwards time: no freshness at all.
        load_at(NOW + 5, NOW);
        assert_eq!(
            app.oneshot(Request::get("/s/online").body(Body::empty()).unwrap())
                .await
                .unwrap()
                .status(),
            StatusCode::SERVICE_UNAVAILABLE
        );
    }

    #[test]
    fn rows_over_the_limit_are_refused() {
        let rows: Vec<(&str, &str)> = (0..20_001).map(|_| ("sfxt", X)).collect();
        let text = source(NOW, &rows);
        let good = source(NOW, &[]);
        assert!(aggregate([good.as_str(), text.as_str(), good.as_str()], NOW).is_none());
        let rows: Vec<(&str, &str)> = (0..20_000).map(|_| ("sfxt", X)).collect();
        let text = source(NOW, &rows);
        assert!(aggregate([good.as_str(), text.as_str(), good.as_str()], NOW).is_some());
    }

    #[test]
    fn read_refuses_directories_and_oversized_files() {
        let dir = std::env::temp_dir().join(format!("ember-count-{:032x}", rand::random::<u128>()));
        fs::create_dir(&dir).unwrap();
        assert!(read(&dir).is_none());
        let big = dir.join("big");
        fs::write(&big, vec![b'a'; (LIMIT + 1) as usize]).unwrap();
        assert!(read(&big).is_none());
        let small = dir.join("small");
        fs::write(&small, b"ember-online-v1 1\n").unwrap();
        assert!(read(&small).is_some());
        fs::remove_dir_all(&dir).unwrap();
    }

    #[cfg(unix)]
    #[test]
    fn read_refuses_symlinks() {
        let dir = std::env::temp_dir().join(format!("ember-count-{:032x}", rand::random::<u128>()));
        fs::create_dir(&dir).unwrap();
        let target = dir.join("target");
        fs::write(&target, b"ember-online-v1 1\n").unwrap();
        let link = dir.join("link");
        std::os::unix::fs::symlink(&target, &link).unwrap();
        assert!(read(&link).is_none());
        fs::remove_dir_all(&dir).unwrap();
    }
}
