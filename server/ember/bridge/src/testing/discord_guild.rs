//! A stand-in for Discord's guild members, for the tests of the supporter
//! mark and of moderators: it pages its members by ascending user ID as
//! Discord does, keeps every page request, and can answer 429, refuse or
//! fail first; answers one member's roles, counting the lookups, and can fail
//! them or say its bucket is spent; and Discord's sign-in, which signs
//! in the user ID a code names. And the bridge's own sync, run when a test
//! asks and counted, so a test can wait for the one the bridge runs as it
//! starts.
use std::{
    collections::{BTreeMap, VecDeque},
    sync::{Arc, Mutex},
};

use axum::{
    Router,
    extract::{Form, Path, Query, State},
    http::{HeaderMap, StatusCode},
    response::{IntoResponse, Response},
    routing::{get, post},
};
use serde::Deserialize;
use serde_json::json;

use crate::{AppState, config::SupporterRole};

pub const GUILD: &str = "1552161433435897877";
pub const ROLE: &str = "1553295869262958653";
pub const TOKEN: &str = "test-bot-token";

/// The role the tests sync, every 15 minutes.
pub fn role() -> SupporterRole {
    SupporterRole {
        role_id: ROLE.into(),
        enabled: true,
        refresh_minutes: 15,
    }
}

/// One request the stand-in received.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Seen {
    pub guild: String,
    pub after: u64,
    pub limit: usize,
    pub authorization: String,
}

/// What the stand-in holds and how it answers.
#[derive(Default)]
pub struct Fake {
    /// Each member's user ID and roles.
    pub members: BTreeMap<u64, Vec<String>>,
    /// Statuses answered, one per request, before the list is: a 429 says
    /// `retry_after` seconds.
    pub first: VecDeque<u16>,
    pub retry_after: f64,
    /// Each page says its bucket is spent and refills after this many
    /// seconds.
    pub reset_after: Option<f64>,
    pub seen: Vec<Seen>,
    /// One member's lookups received.
    pub member_reads: usize,
    /// Answers every member lookup with this status instead of the member.
    pub member_status: Option<u16>,
    /// Each member answer says its bucket is spent and refills after this
    /// many seconds.
    pub member_reset_after: Option<f64>,
}

impl Fake {
    /// Members `ids`, the first `holders` of them holding the role, each also
    /// holding another.
    pub fn with(&mut self, ids: impl IntoIterator<Item = u64>, holders: usize) {
        for (at, id) in ids.into_iter().enumerate() {
            let mut roles = vec!["1000000000000000001".to_owned()];
            if at < holders {
                roles.push(ROLE.to_owned());
            }
            self.members.insert(id, roles);
        }
    }
}

#[derive(Deserialize)]
struct Page {
    limit: usize,
    #[serde(default)]
    after: u64,
}

/// Serves a stand-in on loopback: it and the `api_base` to configure.
pub async fn serve() -> (Arc<Mutex<Fake>>, String) {
    let fake = Arc::new(Mutex::new(Fake::default()));
    let app = Router::new()
        .route("/api/v10/guilds/{guild}/members", get(members))
        .route("/api/v10/guilds/{guild}/members/{user}", get(member))
        .route("/api/oauth2/token", post(token))
        .route("/api/users/@me", get(me))
        .with_state(fake.clone());
    let listener = tokio::net::TcpListener::bind("127.0.0.1:0").await.unwrap();
    let address = listener.local_addr().unwrap();
    tokio::spawn(async move { axum::serve(listener, app).await.unwrap() });
    (fake, format!("http://{address}/api"))
}

/// Discord's token exchange, for a web sign-in: the code is the user ID
/// signing in, and so is the access token it gives.
async fn token(Form(form): Form<BTreeMap<String, String>>) -> Response {
    let code = form.get("code").cloned().unwrap_or_default();
    (
        [("content-type", "application/json")],
        json!({ "access_token": code, "token_type": "Bearer", "expires_in": 604_800,
                "scope": "identify" })
        .to_string(),
    )
        .into_response()
}

/// The user an access token belongs to.
async fn me(headers: HeaderMap) -> Response {
    let token = headers["authorization"].to_str().unwrap();
    let id = token.strip_prefix("Bearer ").unwrap_or_default();
    (
        [("content-type", "application/json")],
        json!({ "id": id, "username": format!("member{id}") }).to_string(),
    )
        .into_response()
}

async fn members(
    State(fake): State<Arc<Mutex<Fake>>>,
    Path(guild): Path<String>,
    Query(page): Query<Page>,
    headers: HeaderMap,
) -> Response {
    let mut fake = fake.lock().unwrap();
    fake.seen.push(Seen {
        guild,
        after: page.after,
        limit: page.limit,
        authorization: headers["authorization"].to_str().unwrap().to_owned(),
    });
    if let Some(status) = fake.first.pop_front() {
        let status = StatusCode::from_u16(status).unwrap();
        let body = json!({ "message": "stand-in", "retry_after": fake.retry_after,
                           "global": false });
        return (status, [("retry-after", "1")], body.to_string()).into_response();
    }
    let listed: Vec<_> = fake
        .members
        .range(page.after + 1..)
        .take(page.limit.min(1000))
        .map(|(id, roles)| {
            json!({ "user": { "id": id.to_string(), "username": format!("member{id}") },
                    "roles": roles, "joined_at": "2026-01-01T00:00:00+00:00" })
        })
        .collect();
    let mut response = (
        [("content-type", "application/json")],
        serde_json::to_string(&listed).unwrap(),
    )
        .into_response();
    if let Some(reset_after) = fake.reset_after {
        let headers = response.headers_mut();
        headers.insert("x-ratelimit-remaining", "0".parse().unwrap());
        headers.insert(
            "x-ratelimit-reset-after",
            reset_after.to_string().parse().unwrap(),
        );
    }
    response
}

/// One member and their roles, or 404 for someone not in the server.
async fn member(
    State(fake): State<Arc<Mutex<Fake>>>,
    Path((_guild, user)): Path<(String, u64)>,
) -> Response {
    let mut fake = fake.lock().unwrap();
    fake.member_reads += 1;
    if let Some(status) = fake.member_status {
        return StatusCode::from_u16(status).unwrap().into_response();
    }
    let Some(roles) = fake.members.get(&user) else {
        return StatusCode::NOT_FOUND.into_response();
    };
    let mut response = (
        [("content-type", "application/json")],
        json!({ "user": { "id": user.to_string() }, "roles": roles }).to_string(),
    )
        .into_response();
    if let Some(reset_after) = fake.member_reset_after {
        let headers = response.headers_mut();
        headers.insert("x-ratelimit-remaining", "0".parse().unwrap());
        headers.insert(
            "x-ratelimit-reset-after",
            reset_after.to_string().parse().unwrap(),
        );
    }
    response
}

/// One sync of the supporter role, as the bridge runs every
/// `refresh_minutes`.
pub async fn sync(state: &AppState) {
    crate::supporters::sync(state).await;
}

/// Syncs finished so far, good or not.
pub fn syncs(state: &AppState) -> u64 {
    state.supporters.passes()
}
