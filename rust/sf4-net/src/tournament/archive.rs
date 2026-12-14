//! The public replay archive for the game's own browser
//! (docs/design/REPLAY_ARCHIVE.md): a page of the bridge's `GET /v1/archive`,
//! and one listed game written into a file the game names, which the game
//! then plays. The listing's types are the protocol's (`ember_protocol::archive`).
//!
//! Both are open routes, so no session is opened. The bridge says where its
//! archive lists its games in its capabilities (`Capabilities::archive`),
//! which is not always its own host. A bridge that says nothing is read at
//! `fallback_listing`. A game is fetched only from the host the listing is
//! on and only under the archive's own file names, so an answer cannot send
//! the helper anywhere else.
use std::{sync::Arc, time::Duration};

use ember_protocol::{
    archive::{MAX_URL, PATH, Page, Query},
    encoding::check_origin,
    replays::{self, MAX_REPLAY},
};
use serde_json::json;

use super::{
    Code, Failure, Outcome, Shared,
    bridges::Approved,
    check_path,
    client::{self, BridgeCall, Refusals, Verb},
    play::{self, Need},
};

/// The most a listing answer is read for: a full page of games with the sets,
/// events and countries that go with it.
const MAX_LISTING: usize = 320 * 1024;
const LISTING_TIMEOUT: Duration = Duration::from_secs(15);
const FETCH_TIMEOUT: Duration = Duration::from_secs(30);

/// A 404 is a place that does not serve the archive: a bridge without one.
const REFUSALS: Refusals<'static> = Refusals {
    reasons: &[],
    missing: Some(Code::ReplaysUnsupported),
};

/// Where a bridge that names no archive in its capabilities (the deployments
/// before they did) lists it: the `archive.` host beside a `bridge.` host
/// (production), else under `/archive/` on the bridge's own host (staging).
fn fallback_listing(origin: &str) -> String {
    match origin.strip_prefix("https://bridge.") {
        Some(rest) => format!("https://archive.{rest}{PATH}"),
        None => format!("{origin}/archive{PATH}"),
    }
}

/// The listing URL of `bridge`, split into its origin and path, and what the
/// bridge offers beside it.
struct Archive {
    origin: String,
    path: String,
    profiles: bool,
}

/// The archive needs no feature: what the bridge was last read to offer will
/// do, so a bridge without the profile routes (production before them) is not
/// read again on every page.
async fn archive_of(shared: &Arc<Shared>, bridge: &Approved) -> Result<Archive, Failure> {
    let offered = play::features(shared, bridge, Need::Nothing).await?;
    let listing = offered
        .archive
        .unwrap_or_else(|| fallback_listing(&bridge.origin));
    listing_address(&listing, offered.profiles)
}

fn listing_address(listing: &str, profiles: bool) -> Result<Archive, Failure> {
    let invalid = || Failure::new(Code::BridgeInvalidResponse);
    let url = reqwest::Url::parse(listing).map_err(|_| invalid())?;
    let origin = url.origin().ascii_serialization();
    // The archive runs on its own host or under /archive on the game's bridge.
    if url.path().strip_prefix("/archive").unwrap_or(url.path()) != PATH
        || url.query().is_some()
        || url.fragment().is_some()
        || !url.username().is_empty()
        || url.password().is_some()
        || check_origin(&origin, client::POLICY).is_err()
    {
        return Err(invalid());
    }
    Ok(Archive {
        origin,
        path: url.path().to_owned(),
        profiles,
    })
}

/// `path` with `pairs` as its query.
fn target(path: &str, pairs: &[(&str, String)]) -> Result<String, Failure> {
    let mut url =
        reqwest::Url::parse("https://archive.invalid").map_err(|_| Failure::new(Code::Internal))?;
    url.set_path(path);
    if !pairs.is_empty() {
        url.query_pairs_mut().extend_pairs(pairs);
    }
    Ok(match url.query() {
        Some(query) => format!("{}?{query}", url.path()),
        None => url.path().to_owned(),
    })
}

/// What a bridge is asked: `name` only when it lists the profile routes, which
/// is where it reads it; the substring `q` the game sends beside it is all an
/// older bridge reads.
fn asked(query: &Query, profiles: bool) -> Query {
    Query {
        name: query.name.clone().filter(|_| profiles),
        ..query.clone()
    }
}

/// A page of the archive on `bridge_id`. A bridge that does not list the
/// profile routes does not know `name`, so only the substring `q` beside it
/// is asked.
pub async fn list(shared: &Arc<Shared>, bridge_id: &str, query: &Query) -> Outcome {
    if !query.check() {
        return Err(Failure::new(Code::InvalidRequest));
    }
    let bridge = client::approved(shared, bridge_id)?;
    let archive = archive_of(shared, &bridge).await?;
    let path = target(&archive.path, &asked(query, archive.profiles).pairs())?;
    let call = BridgeCall::new(Verb::Get, &path, &[200])
        .refusals(REFUSALS)
        .limit(MAX_LISTING)
        .timeout(LISTING_TIMEOUT);
    let host = Approved {
        origin: archive.origin,
        ..bridge
    };
    let (status, body) = client::send(shared, &host, None, &call).await?;
    if status != 200 {
        return Err(client::refused(status, &body, &REFUSALS));
    }
    let page: Page = serde_json::from_slice(&body)
        .map_err(|_| Failure::new(Code::BridgeInvalidResponse))?;
    serde_json::to_value(page.bounded())
        .map(Some)
        .map_err(|_| Failure::new(Code::Internal))
}

/// Which product's replay a listed game's URL names.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Format {
    Ember,
    Sfxt,
}

impl Format {
    fn extension(self) -> &'static str {
        match self {
            Self::Ember => "emberreplay",
            Self::Sfxt => replays::sfxt::EXTENSION,
        }
    }

    fn limit(self) -> usize {
        match self {
            Self::Ember => MAX_REPLAY,
            Self::Sfxt => replays::sfxt::MAX_FILE,
        }
    }
}

/// Whether `path` ends with the extension of `format`'s public file.
fn matching_extension(path: &str, format: Format) -> bool {
    path.ends_with(&format!(".{}", format.extension()))
}

/// The digest `url` names, when it is a game of the archive on `origin`: a
/// plain address with no credentials, query or fragment, whose file is
/// `games/<digest>.emberreplay` or `games/<digest>.sfxtreplay`.
fn game_digest(url: &str, origin: &str) -> Result<(String, Format), Failure> {
    let invalid = || Failure::new(Code::InvalidRequest);
    if url.len() > MAX_URL {
        return Err(invalid());
    }
    let parsed = reqwest::Url::parse(url).map_err(|_| invalid())?;
    if !parsed.username().is_empty()
        || parsed.password().is_some()
        || parsed.query().is_some()
        || parsed.fragment().is_some()
        || parsed.origin().ascii_serialization() != origin
    {
        return Err(invalid());
    }
    let file = parsed.path().rsplit_once("/games/").map(|(_, file)| file);
    file.and_then(|file| {
        file.strip_suffix(".emberreplay")
            .map(|digest| (digest, Format::Ember))
            .or_else(|| {
                file.strip_suffix(".sfxtreplay")
                    .map(|digest| (digest, Format::Sfxt))
            })
    })
    .filter(|(digest, _)| {
        digest.len() == 64
            && digest
                .bytes()
                .all(|b| b.is_ascii_digit() || (b'a'..=b'f').contains(&b))
    })
    .map(|(digest, format)| (digest.to_owned(), format))
    .ok_or_else(invalid)
}

/// Writes the game at `url`, listed by the archive of `bridge_id`, to `path`
/// (a `.emberreplay` or `.sfxtreplay` matching the URL), once it is whole and
/// is the game its address names.
pub async fn fetch(shared: &Arc<Shared>, bridge_id: &str, url: &str, path: &str) -> Outcome {
    let target = check_path(path)?.to_owned();
    let bridge = client::approved(shared, bridge_id)?;
    let (digest, format) = game_digest(url, &archive_of(shared, &bridge).await?.origin)?;
    let extension = format.extension();
    if !matching_extension(path, format) {
        return Err(Failure::new(Code::InvalidPath));
    }
    let (status, body) = shared
        .client
        .exchange(
            reqwest::Method::GET,
            url,
            None,
            None,
            "application/octet-stream",
            format.limit(),
            Some(FETCH_TIMEOUT),
        )
        .await?;
    if status != 200 {
        return Err(client::refused(status, &body, &Refusals::NONE));
    }
    let named = match format {
        Format::Ember => replays::Replay::parse(&body).map(|replay| replay.digest_hex()),
        Format::Sfxt => {
            replays::sfxt::Replay::parse_published(&body).map(|replay| replay.digest_hex())
        }
    }
    .ok_or_else(|| Failure::new(Code::InvalidReplay))?;
    if named != digest {
        return Err(Failure::new(Code::InvalidReplay));
    }
    // Written whole beside its name and then moved there, so the game never
    // reads half a file.
    tokio::task::spawn_blocking(move || {
        let partial = target.with_extension(format!("{extension}.part"));
        std::fs::write(&partial, &body)?;
        std::fs::rename(&partial, &target)
    })
    .await
    .map_err(|_| Failure::new(Code::Internal))?
    .map_err(|_| Failure::new(Code::Io))?;
    Ok(Some(json!({ "path": path, "digest": digest })))
}

#[cfg(test)]
mod tests {
    use serde_json::{Value, json};

    use super::*;
    use crate::tournament::{Lane, Request};

    const DIGEST: &str = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

    #[test]
    fn requests_have_the_shapes_the_game_sends() {
        let list = json!({ "op": "archive_list", "bridge_id": "brg_x",
            "query": { "q": "Player 1", "name": "Player 1", "fighter": 12, "class": 7, "sort": "class", "cursor": "10.ab" } });
        let first = json!({ "op": "archive_list", "bridge_id": "brg_x", "query": {} });
        let fetch = json!({ "op": "archive_fetch", "bridge_id": "brg_x",
            "url": "https://x.example/games/a.emberreplay", "path": "C:/w/a.emberreplay" });
        for (value, op) in [(list, "archive_list"), (first, "archive_list"), (fetch, "archive_fetch")] {
            let parsed: Request = serde_json::from_value(value.clone()).expect("a request");
            assert_eq!(parsed.op(), op);
            assert_eq!(parsed.lane(), Lane::Bridge);
            assert_eq!(serde_json::to_value(&parsed).unwrap(), value);
        }
        let bare: Request =
            serde_json::from_value(json!({ "op": "archive_list", "bridge_id": "brg_x" })).unwrap();
        assert_eq!(bare.op(), "archive_list");
        for bad in [
            json!({ "op": "archive_list" }),
            json!({ "op": "archive_list", "bridge_id": "brg_x", "extra": 1 }),
            json!({ "op": "archive_list", "bridge_id": "brg_x", "query": { "fighter": "Ryu" } }),
            json!({ "op": "archive_fetch", "bridge_id": "brg_x", "url": "u" }),
        ] {
            assert!(serde_json::from_value::<Request>(bad.clone()).is_err(), "{bad}");
        }
    }

    #[test]
    fn a_fetch_path_matches_the_urls_product() {
        assert!(matching_extension("C:/w/a.emberreplay", Format::Ember));
        assert!(matching_extension("C:/w/a.sfxtreplay", Format::Sfxt));
        assert!(!matching_extension("C:/w/a.sfxtreplay", Format::Ember));
        assert!(!matching_extension("C:/w/a.emberreplay", Format::Sfxt));
        assert!(!matching_extension("C:/w/a.sfxtreplay.part", Format::Sfxt));
    }

    #[test]
    fn listing_preserves_the_proxy_prefix_but_not_arbitrary_routes() {
        let host = "https://sfxt-bridge.embernetplay.link";
        let address = listing_address(&fallback_listing(host), false).unwrap();
        assert_eq!(address.origin, host);
        assert_eq!(address.path, "/archive/v1/archive");
        assert!(listing_address(&format!("{host}/other{PATH}"), false).is_err());
        assert!(listing_address(&format!("{host}{PATH}?q=1"), false).is_err());
    }

    #[test]
    fn a_bridge_that_names_no_archive_is_read_where_the_deployments_list_it() {
        assert_eq!(
            fallback_listing("https://bridge-staging.embernetplay.link"),
            "https://bridge-staging.embernetplay.link/archive/v1/archive"
        );
        assert_eq!(
            fallback_listing("https://bridge.embernetplay.link"),
            "https://archive.embernetplay.link/v1/archive"
        );
        assert_eq!(
            fallback_listing("http://127.0.0.1:47821"),
            "http://127.0.0.1:47821/archive/v1/archive"
        );
    }

    #[test]
    fn a_game_is_fetched_only_from_the_host_its_listing_is_on() {
        let origin = "https://archive.example";
        let at = |address: &str| game_digest(address, origin);
        for (good, format) in [
            (
                format!("https://archive.example/replays-live/games/{DIGEST}.emberreplay"),
                Format::Ember,
            ),
            (
                format!("https://archive.example/games/{DIGEST}.emberreplay"),
                Format::Ember,
            ),
            (
                format!("https://archive.example/replays-live/games/{DIGEST}.sfxtreplay"),
                Format::Sfxt,
            ),
            (
                format!("https://archive.example/games/{DIGEST}.sfxtreplay"),
                Format::Sfxt,
            ),
        ] {
            let (digest, kind) = at(&good).unwrap_or_else(|_| panic!("{good}"));
            assert_eq!((digest.as_str(), kind), (DIGEST, format), "{good}");
        }
        for bad in [
            format!("https://elsewhere.example/games/{DIGEST}.emberreplay"),
            format!("https://elsewhere.example/games/{DIGEST}.sfxtreplay"),
            format!("http://archive.example/games/{DIGEST}.emberreplay"),
            format!("http://archive.example/games/{DIGEST}.sfxtreplay"),
            format!("https://archive.example:8443/games/{DIGEST}.emberreplay"),
            format!("https://user@archive.example/games/{DIGEST}.emberreplay"),
            format!("https://archive.example/games/{DIGEST}.emberreplay?x=1"),
            format!("https://archive.example/games/{DIGEST}.emberreplay#x"),
            format!("https://archive.example/sets/{DIGEST}.emberreplay"),
            format!("https://archive.example/games/{DIGEST}.emberreplay.sfxtreplay"),
            "https://archive.example/games/short.emberreplay".to_owned(),
            "https://archive.example/games/short.sfxtreplay".to_owned(),
            format!("https://archive.example/games/{DIGEST}.usf4replay"),
            format!("https://archive.example.evil.example/games/{DIGEST}.emberreplay"),
            format!("https://archive.example.evil.example/games/{DIGEST}.sfxtreplay"),
            "not an address".to_owned(),
            format!(
                "https://archive.example/{}/games/{DIGEST}.emberreplay",
                "p".repeat(MAX_URL)
            ),
            format!(
                "https://archive.example/{}/games/{DIGEST}.sfxtreplay",
                "p".repeat(MAX_URL)
            ),
        ] {
            assert!(at(&bad).is_err(), "{bad}");
        }
    }

    #[test]
    fn an_exact_name_goes_only_to_a_bridge_that_lists_profiles_with_q_beside_it() {
        let query: Query = serde_json::from_value(json!({ "name": "Ann", "q": "Ann" })).unwrap();
        assert!(query.check());
        assert_eq!(
            asked(&query, true).pairs(),
            vec![("name", "Ann".to_owned()), ("q", "Ann".to_owned())]
        );
        assert_eq!(asked(&query, false).pairs(), vec![("q", "Ann".to_owned())]);
        let long: Query = serde_json::from_value(json!({ "name": "n".repeat(33) })).unwrap();
        assert!(!long.check());
    }

    #[test]
    fn a_search_is_escaped_in_the_path() {
        let query: Query = serde_json::from_value(json!({ "q": "A&B =c+d/é #1", "name": "Ann" })).unwrap();
        assert_eq!(
            target(PATH, &query.pairs()).unwrap(),
            "/v1/archive?name=Ann&q=A%26B+%3Dc%2Bd%2F%C3%A9+%231"
        );
        assert_eq!(target(PATH, &[]).unwrap(), "/v1/archive");
    }

    #[test]
    fn a_bridge_without_an_archive_is_told_apart() {
        let missing = |status, body: &[u8]| client::refused(status, body, &REFUSALS);
        assert!(matches!(missing(404, b""), Failure::Local(Code::ReplaysUnsupported)));
        let not_found: Value = json!({ "error": {
            "code": "not_found", "message": "m", "retryable": false, "request_id": "req_1", "details": {},
        }});
        let body = serde_json::to_vec(&not_found).unwrap();
        assert!(matches!(missing(404, &body), Failure::Local(Code::ReplaysUnsupported)));
        assert_eq!(missing(429, b"").as_str(), "http_429");
    }
}
