//! The website's sign-in the way its tests do it: a bridge with the website
//! configured (`start`), a browser signing in on it (`signed_in`) and the
//! requests a signed-in or signed-out browser makes (`browse`).
use std::sync::Mutex;

use ember_bridge::{config, integrations::Secrets, testing::discord_guild};
use reqwest::{Method, StatusCode};
use serde_json::{Value as Json_, json};
use zeroize::Zeroizing;

use super::{
    Bridge,
    http::{BROWSER, set_cookie_line, value_of},
    profiles::World,
    sign_in::{self, Code, FakeSite},
    supervisor,
};

pub const SITE: &str = "https://site.example";
pub const BOARD: &str = "/v1/points/board/public";
pub const ME: &str = "/v1/website/me";
pub const CARD: &str = "/v1/website/card";
pub const SESSION: &str = "ember_site";
pub const STATE: &str = "ember_site_state";
/// The Discord accounts the stand-in signs in, which are `account(1)` to
/// `account(3)`.
pub const ACCOUNTS: [&str; 3] = [
    "381906487192731649",
    "381906487192731650",
    "381906487192731651",
];
pub const DAY: u64 = 24 * 60 * 60;

/// A bridge with public rooms, friends, Discord sign-in and the website's
/// routes, whose clock moves only when a test moves it. Codes `good-1` to
/// `good-3` sign in `ACCOUNTS`.
pub async fn start(classes: bool) -> World {
    start_with(classes, |_| {}).await
}

/// `start`, with the configuration changed by `more`.
pub async fn start_with(classes: bool, more: impl FnOnce(&mut config::Config)) -> World {
    with_callback(classes, "/account/discord/callback", more).await
}

pub async fn with_callback(
    classes: bool,
    callback: &'static str,
    more: impl FnOnce(&mut config::Config),
) -> World {
    let discord = FakeSite::new(
        "/api/oauth2/token",
        "/api/users/@me",
        ("1546980049692135514", "test-secret"),
        callback,
        vec![
            ("good-1", Code::SignsIn((ACCOUNTS[0], "one"))),
            ("good-2", Code::SignsIn((ACCOUNTS[1], "two"))),
            ("good-3", Code::SignsIn((ACCOUNTS[2], "three"))),
        ],
        &[],
        |(id, username)| json!({ "id": id, "username": username }),
    );
    let api_base = format!("{}/api", discord.serve().await);
    let (fake, url) = supervisor::fake_supervisor().await;
    let bridge = Bridge::start_with(
        |config| {
            supervisor::enable(config, url);
            let rooms = config.rooms.as_mut().unwrap();
            rooms.friends = true;
            rooms.skill_badges = classes;
            config.discord = Some(config::Discord {
                client_id: "1546980049692135514".into(),
                api_base,
                guild_id: None,
                supporters: None,
                moderation: None,
            });
            config.website = Some(config::Website {
                origin: SITE.into(),
                sessions_from: 0,
            });
            more(config);
        },
        Secrets {
            discord_client_secret: Some(Zeroizing::new("test-secret".into())),
            // Read only where a test configures `discord.supporters`.
            discord_bot_token: Some(Zeroizing::new(discord_guild::TOKEN.into())),
            ..supervisor::secrets()
        },
    )
    .await;
    bridge.clock.freeze();
    World {
        bridge,
        _fake: fake,
        answers: Mutex::default(),
        accounts: Mutex::default(),
        ember_ids: Mutex::default(),
    }
}

/// A sign-in start from address `from`.
pub async fn start_request(world: &World, from: &str) -> reqwest::Response {
    let bridge = &world.bridge;
    bridge
        .client
        .get(bridge.url("/v1/website/sign-in"))
        .header("x-real-ip", from)
        .send()
        .await
        .unwrap()
}

/// Starts a sign-in from address `from`: the state Discord would hand back
/// and the state cookie.
pub async fn start_sign_in(world: &World, from: &str) -> (String, String) {
    start_on(world, from, "/account").await
}

pub async fn start_on(world: &World, from: &str, path: &str) -> (String, String) {
    let started = start_request(world, from).await;
    assert_eq!(started.status(), StatusCode::SEE_OTHER);
    let location = url::Url::parse(started.headers()["location"].to_str().unwrap()).unwrap();
    assert_eq!(location.path(), "/oauth2/authorize");
    let query = sign_in::query(&location);
    assert_eq!(query["scope"], "identify");
    assert_eq!(
        query["redirect_uri"],
        format!("{SITE}{path}/discord/callback")
    );
    let kept = set_cookie_line(&started, STATE).unwrap();
    assert!(
        kept.ends_with(&format!(
            "; Path={path}; HttpOnly; SameSite=Lax; Max-Age=600; Secure"
        )),
        "{kept}"
    );
    assert_eq!(value_of(&kept), query["state"]);
    (query["state"].clone(), value_of(&kept).to_owned())
}

/// The browser back from Discord with `query`, holding state cookie `kept`.
pub async fn back(world: &World, query: &str, kept: Option<&str>) -> reqwest::Response {
    let bridge = &world.bridge;
    let request = bridge
        .client
        .get(bridge.url(&format!("/v1/website/discord/callback?{query}")));
    let request = match kept {
        Some(kept) => request.header("cookie", format!("{STATE}={kept}")),
        None => request,
    };
    let back = request.send().await.unwrap();
    assert_eq!(back.status(), StatusCode::SEE_OTHER);
    // The state is spent either way.
    assert!(set_cookie_line(&back, STATE).unwrap().contains("Max-Age=0"));
    back
}

/// Signs a browser in with `code`: its session cookie's value.
pub async fn signed_in(world: &World, code: &str) -> String {
    let (state, kept) = start_sign_in(world, BROWSER).await;
    let back = back(world, &format!("code={code}&state={state}"), Some(&kept)).await;
    assert_eq!(back.headers()["location"], format!("{SITE}/me"));
    let session = set_cookie_line(&back, SESSION).unwrap();
    assert!(
        session.ends_with("; Path=/account; HttpOnly; SameSite=Lax; Max-Age=2592000; Secure"),
        "{session}"
    );
    value_of(&session).to_owned()
}

/// A request from a browser holding `session`; its answer is kept for the
/// world's scan.
pub async fn browse(
    world: &World,
    method: Method,
    path: &str,
    session: Option<&str>,
    body: Option<Json_>,
) -> (StatusCode, Json_) {
    let bridge = &world.bridge;
    let mut request = bridge
        .client
        .request(method, bridge.url(path))
        .header("origin", SITE)
        .header("sec-fetch-site", "same-origin");
    if let Some(session) = session {
        request = request.header("cookie", format!("{SESSION}={session}"));
    }
    if let Some(body) = body {
        request = request.body(body.to_string());
    }
    let (status, answer) = super::read(request.send().await.unwrap()).await;
    world.record(path, &answer);
    (status, answer)
}

pub async fn board(world: &World, query: &str) -> Json_ {
    let (status, board) = browse(world, Method::GET, &format!("{BOARD}{query}"), None, None).await;
    assert_eq!(status, StatusCode::OK, "{board}");
    board
}

pub async fn own(world: &World, session: &str) -> Json_ {
    let (status, own) = browse(world, Method::GET, ME, Some(session), None).await;
    assert_eq!(status, StatusCode::OK, "{own}");
    own
}

pub async fn card(world: &World, session: &str, asked: Json_) -> Json_ {
    let (status, found) = browse(world, Method::POST, CARD, Some(session), Some(asked)).await;
    assert_eq!(status, StatusCode::OK, "{found}");
    found
}

/// A POST to `path` with exactly `headers` (plus the session cookie when
/// given) and optional JSON `body`; unlike `browse`, it supplies none of the
/// same-origin headers itself, so tests can choose where a request is from.
pub async fn post_with_headers(
    world: &World,
    path: &str,
    session: Option<&str>,
    headers: &[(&str, &str)],
    body: Option<Json_>,
) -> reqwest::Response {
    let bridge = &world.bridge;
    let mut request = bridge.client.post(bridge.url(path));
    if let Some(session) = session {
        request = request.header("cookie", format!("{SESSION}={session}"));
    }
    for (name, value) in headers {
        request = request.header(*name, *value);
    }
    if let Some(body) = body {
        request = request.body(body.to_string());
    }
    request.send().await.unwrap()
}
