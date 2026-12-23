//! The helper's bridge client (spec 10). It talks only to approved bridges,
//! checks every challenge against the operation the user started before
//! signing it, and keeps session tokens in memory only.
use std::{
    collections::HashMap,
    sync::{Arc, Mutex, MutexGuard, TryLockError},
    time::Duration,
};

use ember_protocol::{
    EmberId,
    api::{BridgeProfile, Capabilities, ErrorCode, SigningKey, SigningKeys, WELL_KNOWN_PATH},
    challenge::{
        Action, Challenge, Expected, MAX_PROOF_BODY, Method, ProvenRequest, command_digest,
    },
    encoding::{OriginPolicy, check_origin, is_prefixed_id},
    json,
};
use serde::{Deserialize, de::DeserializeOwned};
use serde_json::{Value, json, value::RawValue};
use zeroize::Zeroizing;

use super::{Code, Failure, Locked, Outcome, Refusal, Shared, bridges::Approved};
use crate::identity::Identity;

pub(super) const MAX_RESPONSE: usize = 64 * 1024;
const JSON: &str = "application/json";
/// How long creating a room may take. The bridge waits up to 30 s for the
/// supervisor, and the room host it starts may take up to 25 s to report
/// hosted, so the ordinary request timeout would give up on a room that is
/// then opened.
pub(super) const CREATE_TIMEOUT: Duration = Duration::from_secs(45);
pub(super) const POLICY: OriginPolicy = OriginPolicy::AllowLoopbackHttp;
/// Renew a cached session this long before it expires.
const SESSION_MARGIN_SECS: u64 = 30;

/// A bridge session, valid only for the origin that issued it and the
/// Ember ID that opened it.
struct Session {
    token: Zeroizing<String>,
    expires_at: u64,
    origin: String,
    ember_id: EmberId,
}

pub struct Client {
    http: Option<reqwest::Client>,
    sessions: Mutex<HashMap<String, Session>>,
    /// Sessions on the bracket site each bridge names, by bridge ID (desk.rs).
    sites: Mutex<HashMap<String, SiteSession>>,
}

/// A session on a bridge's bracket site: the site (the bridge with the
/// site's origin), its token, and whether the player organizes there.
#[derive(Clone)]
pub(super) struct SiteSession {
    pub site: Approved,
    pub token: Zeroizing<String>,
    pub expires_at: u64,
    pub ember_id: EmberId,
    pub organizer: bool,
}

pub(super) fn now() -> u64 {
    crate::identity::unix_now().unwrap_or(0)
}

fn unreachable() -> Failure {
    Failure::new(Code::BridgeUnreachable)
}

impl Client {
    pub fn new() -> Self {
        // iroh already links rustls with ring; reqwest needs it installed as
        // the process default before building a client.
        let _ = rustls::crypto::ring::default_provider().install_default();
        let http = reqwest::Client::builder()
            .redirect(reqwest::redirect::Policy::none())
            .connect_timeout(Duration::from_secs(5))
            .timeout(Duration::from_secs(15))
            .user_agent(concat!("sf4-net/", env!("CARGO_PKG_VERSION")))
            .build()
            .ok();
        Self {
            http,
            sessions: Mutex::new(HashMap::new()),
            sites: Mutex::new(HashMap::new()),
        }
    }

    pub fn forget_sessions(&self) {
        if let Ok(mut sessions) = self.sessions.lock() {
            sessions.clear();
        }
        if let Ok(mut sites) = self.sites.lock() {
            sites.clear();
        }
    }

    pub fn forget_session(&self, bridge_id: &str) {
        if let Ok(mut sessions) = self.sessions.lock() {
            sessions.remove(bridge_id);
        }
        self.forget_site_session(bridge_id);
    }

    pub(super) fn site_session(&self, bridge_id: &str, ember_id: &EmberId) -> Option<SiteSession> {
        let sites = self.sites.lock().ok()?;
        sites
            .get(bridge_id)
            .filter(|session| &session.ember_id == ember_id)
            .filter(|session| session.expires_at > now() + SESSION_MARGIN_SECS)
            .cloned()
    }

    pub(super) fn keep_site_session(&self, session: SiteSession) {
        if let Ok(mut sites) = self.sites.lock() {
            sites.insert(session.site.bridge_id.clone(), session);
        }
    }

    pub(super) fn forget_site_session(&self, bridge_id: &str) {
        if let Ok(mut sites) = self.sites.lock() {
            sites.remove(bridge_id);
        }
    }

    fn cached(&self, bridge: &Approved, ember_id: &EmberId) -> Option<Zeroizing<String>> {
        let sessions = self.sessions.lock().ok()?;
        sessions
            .get(&bridge.bridge_id)
            .filter(|session| session.origin == bridge.origin && &session.ember_id == ember_id)
            .filter(|session| session.expires_at > now() + SESSION_MARGIN_SECS)
            .map(|session| session.token.clone())
    }

    /// Holds `token` as a session `ember_id` opened on `bridge` for ten
    /// minutes, for tests whose loopback bridge answers a session route but
    /// not the sign-in before it.
    #[cfg(test)]
    pub(super) fn keep_session(&self, bridge: &Approved, ember_id: EmberId, token: &str) {
        self.sessions.lock().unwrap().insert(
            bridge.bridge_id.clone(),
            Session {
                token: Zeroizing::new(token.into()),
                expires_at: now() + 600,
                origin: bridge.origin.clone(),
                ember_id,
            },
        );
    }

    /// Sends one JSON request and reads at most `MAX_RESPONSE` bytes back.
    pub(super) async fn call(
        &self,
        method: reqwest::Method,
        url: &str,
        token: Option<&str>,
        body: Option<Vec<u8>>,
    ) -> Result<(u16, Vec<u8>), Failure> {
        self.exchange(method, url, token, body, JSON, MAX_RESPONSE, None)
            .await
    }

    /// One request with a body of `content_type`, `max` bytes read back at
    /// most, and `timeout` as its total time in place of the client's own.
    #[allow(clippy::too_many_arguments)]
    pub(super) async fn exchange(
        &self,
        method: reqwest::Method,
        url: &str,
        token: Option<&str>,
        body: Option<Vec<u8>>,
        content_type: &str,
        max: usize,
        timeout: Option<Duration>,
    ) -> Result<(u16, Vec<u8>), Failure> {
        let http = self.http.as_ref().ok_or_else(unreachable)?;
        let mut request = http.request(method, url);
        if let Some(timeout) = timeout {
            request = request.timeout(timeout);
        }
        if let Some(token) = token {
            request = request.bearer_auth(token);
        }
        if let Some(body) = body {
            request = request.header("content-type", content_type).body(body);
        }
        let mut response = request.send().await.map_err(|_| unreachable())?;
        let status = response.status().as_u16();
        let mut bytes = Vec::new();
        while let Some(chunk) = response.chunk().await.map_err(|_| unreachable())? {
            if bytes.len() + chunk.len() > max {
                return Err(Failure::new(Code::BridgeResponseTooLarge));
            }
            bytes.extend_from_slice(&chunk);
        }
        Ok((status, bytes))
    }

    /// Fetches a bridge's discovery document and capabilities. This does not
    /// make the bridge trusted; the caller shows it for approval.
    pub async fn inspect(&self, origin: &str) -> Result<(BridgeProfile, Capabilities), Failure> {
        let mut profile = self.profile(origin).await?;
        // The UI and saved approvals use the same bounded, single-line name.
        profile.display_name = profile
            .display_name
            .trim()
            .chars()
            .filter(|c| !c.is_control())
            .take(64)
            .collect();
        Ok((profile, self.capabilities(origin).await?))
    }

    /// Checks a built-in bridge before each new session: its origin must
    /// still serve the pinned bridge ID, else nothing is proved to it. A
    /// domain now pointing at another bridge fails every request while it
    /// does; one that cannot be reached is not a mismatch.
    async fn check_pin(&self, bridge: &Approved) -> Result<(), Failure> {
        match self.profile(&bridge.origin).await {
            Ok(profile) if profile.bridge_id == bridge.bridge_id => Ok(()),
            Ok(_) => Err(Failure::new(Code::PinnedBridgeMismatch)),
            Err(Failure::Local(Code::BridgeMismatch)) => {
                Err(Failure::new(Code::PinnedBridgeMismatch))
            }
            Err(failure) => Err(failure),
        }
    }

    /// The discovery document at `origin`, which must describe that origin.
    async fn profile(&self, origin: &str) -> Result<BridgeProfile, Failure> {
        check_origin(origin, POLICY).map_err(|_| Failure::new(Code::InvalidOrigin))?;
        let (status, body) = self
            .call(
                reqwest::Method::GET,
                &format!("{origin}{WELL_KNOWN_PATH}"),
                None,
                None,
            )
            .await?;
        if status != 200 {
            return Err(Failure::new(Code::NotABridge));
        }
        let profile: BridgeProfile =
            json::parse_as(&body, MAX_RESPONSE).map_err(|_| Failure::new(Code::NotABridge))?;
        // A bridge must describe the origin it is served from.
        if profile.origin != origin || !is_prefixed_id(&profile.bridge_id, "brg") {
            return Err(Failure::new(Code::BridgeMismatch));
        }
        Ok(profile)
    }

    /// What the bridge at `origin` offers (`read_capabilities`).
    pub async fn capabilities(&self, origin: &str) -> Result<Capabilities, Failure> {
        check_origin(origin, POLICY).map_err(|_| Failure::new(Code::InvalidOrigin))?;
        let (status, body) = self
            .call(
                reqwest::Method::GET,
                &format!("{origin}/v1/capabilities"),
                None,
                None,
            )
            .await?;
        if status != 200 {
            return Err(Failure::new(Code::NotABridge));
        }
        let offered = read_capabilities(&body).ok_or_else(|| Failure::new(Code::NotABridge))?;
        if offered.api_version != "v1" {
            return Err(Failure::new(Code::UnsupportedBridge));
        }
        Ok(offered)
    }

    /// The bridge's public signing keys, from the approved origin only.
    pub async fn signing_keys(&self, origin: &str) -> Result<Vec<SigningKey>, Failure> {
        check_origin(origin, POLICY).map_err(|_| Failure::new(Code::InvalidOrigin))?;
        let (status, body) = self
            .call(
                reqwest::Method::GET,
                &format!("{origin}/v1/signing-keys"),
                None,
                None,
            )
            .await?;
        if status != 200 {
            return Err(Failure::new(Code::NotABridge));
        }
        let keys: SigningKeys =
            json::parse_as(&body, MAX_RESPONSE).map_err(|_| Failure::new(Code::NotABridge))?;
        Ok(keys.keys)
    }
}

/// The capabilities document `body`, held to the strict JSON rules
/// (`json::parse`) everywhere but the sign-in sites an older bridge still
/// lists: the document's own members are split out as written (`Members`),
/// every one but `sign_in_sites` is put back byte for byte and read
/// strictly, and the site list is dropped unread, whatever it holds.
fn read_capabilities(body: &[u8]) -> Option<Capabilities> {
    let Members(members) = serde_json::from_slice(body).ok()?;
    let mut rest = Vec::with_capacity(body.len());
    rest.push(b'{');
    for (key, value) in members {
        if key == "sign_in_sites" {
            continue;
        }
        if rest.len() > 1 {
            rest.push(b',');
        }
        serde_json::to_writer(&mut rest, &key).ok()?;
        rest.push(b':');
        rest.extend_from_slice(value.get().as_bytes());
    }
    rest.push(b'}');
    json::parse_as(&rest, MAX_RESPONSE).ok()
}

/// A JSON object's members in the order written, a repeated key kept each
/// time, each value only checked to be JSON and kept as its text.
struct Members<'a>(Vec<(String, &'a RawValue)>);

impl<'de> Deserialize<'de> for Members<'de> {
    fn deserialize<D: serde::Deserializer<'de>>(deserializer: D) -> Result<Self, D::Error> {
        struct Visit;
        impl<'de> serde::de::Visitor<'de> for Visit {
            type Value = Members<'de>;
            fn expecting(&self, formatter: &mut std::fmt::Formatter) -> std::fmt::Result {
                formatter.write_str("a JSON object")
            }
            fn visit_map<A: serde::de::MapAccess<'de>>(
                self,
                mut map: A,
            ) -> Result<Self::Value, A::Error> {
                let mut members = Vec::new();
                while let Some(member) = map.next_entry::<String, &'de RawValue>()? {
                    members.push(member);
                }
                Ok(Members(members))
            }
        }
        deserializer.deserialize_map(Visit)
    }
}

/// An HTTP verb a bridge route is called with.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) enum Verb {
    Get,
    Post,
    Put,
    Patch,
    Delete,
}

impl Verb {
    fn http(self) -> reqwest::Method {
        match self {
            Self::Get => reqwest::Method::GET,
            Self::Post => reqwest::Method::POST,
            Self::Put => reqwest::Method::PUT,
            Self::Patch => reqwest::Method::PATCH,
            Self::Delete => reqwest::Method::DELETE,
        }
    }

    /// The method a proof of a command is made for: the one verb the request
    /// is sent with, so the two cannot differ. Routes with other verbs take
    /// no proof.
    fn proven(self) -> Option<Method> {
        match self {
            Self::Post => Some(Method::Post),
            Self::Delete => Some(Method::Delete),
            Self::Get | Self::Put | Self::Patch => None,
        }
    }
}

/// What a bridge call carries.
#[derive(Clone, Copy)]
pub(super) enum Body<'a> {
    None,
    /// A JSON body the session token alone authorizes.
    Json(&'a [u8]),
    /// A body of another type, which the session token alone authorizes.
    Raw {
        content_type: &'a str,
        bytes: &'a [u8],
    },
    /// A command proven by the identity for `action`, sent with its proof.
    Proven {
        action: Action,
        command: &'a Value,
    },
}

/// How a route's refusals are worded: a bridge's `details.reason` that is one
/// of `reasons` is the failure as it is, and a 404 naming none of them is a
/// bridge without the route, `missing`, when there is one to name.
#[derive(Clone, Copy)]
pub(super) struct Refusals<'a> {
    pub reasons: &'a [&'a str],
    pub missing: Option<Code>,
}

impl Refusals<'static> {
    /// The bridge's error code or `http_<status>`, nothing worded apart.
    pub(super) const NONE: Self = Self {
        reasons: &[],
        missing: None,
    };
}

/// One authenticated call to a bridge: the verb and path, what it carries, the
/// statuses that are its answer and how it is refused.
pub(super) struct BridgeCall<'a> {
    verb: Verb,
    path: &'a str,
    body: Body<'a>,
    success: &'a [u16],
    pub(super) refusals: Refusals<'a>,
    timeout: Option<Duration>,
    /// The most bytes of the bridge's answer read.
    limit: usize,
}

impl<'a> BridgeCall<'a> {
    pub(super) fn new(verb: Verb, path: &'a str, success: &'a [u16]) -> Self {
        Self {
            verb,
            path,
            body: Body::None,
            success,
            refusals: Refusals::NONE,
            timeout: None,
            limit: MAX_RESPONSE,
        }
    }

    pub(super) fn body(self, body: Body<'a>) -> Self {
        Self { body, ..self }
    }

    pub(super) fn refusals(self, refusals: Refusals<'a>) -> Self {
        Self { refusals, ..self }
    }

    /// The call's total time in place of the client's own.
    pub(super) fn timeout(self, timeout: Duration) -> Self {
        Self {
            timeout: Some(timeout),
            ..self
        }
    }

    /// The most bytes of the answer read, in place of the usual 64 KiB.
    pub(super) fn limit(self, limit: usize) -> Self {
        Self { limit, ..self }
    }
}

/// Sends `call` to `bridge`, proving its command first when it carries one,
/// and answers the bridge's status and body. `token` is the session's, or
/// none for the call that opens one.
pub(super) async fn send(
    shared: &Arc<Shared>,
    bridge: &Approved,
    token: Option<&str>,
    call: &BridgeCall<'_>,
) -> Result<(u16, Vec<u8>), Failure> {
    let (body, content_type) = match call.body {
        Body::None => (None, JSON),
        Body::Json(bytes) => (Some(bytes.to_vec()), JSON),
        Body::Raw {
            content_type,
            bytes,
        } => (Some(bytes.to_vec()), content_type),
        Body::Proven { action, command } => {
            let method = call
                .verb
                .proven()
                .ok_or_else(|| Failure::new(Code::Internal))?;
            let proven = prove(shared, bridge, token, action, method, call.path, command).await?;
            (Some(proven), JSON)
        }
    };
    shared
        .client
        .exchange(
            call.verb.http(),
            &format!("{}{}", bridge.origin, call.path),
            token,
            body,
            content_type,
            call.limit,
            call.timeout,
        )
        .await
}

/// `send`, and the bridge's answer as JSON.
pub(super) async fn fetch(
    shared: &Arc<Shared>,
    bridge: &Approved,
    token: Option<&str>,
    call: &BridgeCall<'_>,
) -> Result<Value, Failure> {
    let (status, body) = send(shared, bridge, token, call).await?;
    answer(status, &body, call.success, &call.refusals)
}

/// `send`, and the bridge's answer read as `T`.
pub(super) async fn fetch_as<T: DeserializeOwned>(
    shared: &Arc<Shared>,
    bridge: &Approved,
    token: Option<&str>,
    call: &BridgeCall<'_>,
) -> Result<T, Failure> {
    let (status, body) = send(shared, bridge, token, call).await?;
    read(status, &body, call.success, &call.refusals)
}

/// `call` under a session on `bridge_id`, and the bridge's answer as JSON.
pub(super) async fn request(
    shared: &Arc<Shared>,
    bridge_id: &str,
    call: &BridgeCall<'_>,
) -> Result<Value, Failure> {
    with_session(shared, bridge_id, |bridge, token| async move {
        fetch(shared, &bridge, Some(&token), call).await
    })
    .await
}

/// `call` under a session on `bridge_id`, and the bridge's answer read as `T`.
pub(super) async fn request_as<T: DeserializeOwned>(
    shared: &Arc<Shared>,
    bridge_id: &str,
    call: &BridgeCall<'_>,
) -> Result<T, Failure> {
    with_session(shared, bridge_id, |bridge, token| async move {
        fetch_as(shared, &bridge, Some(&token), call).await
    })
    .await
}

/// `call` under a session on `bridge_id`, which the bridge answers with no
/// body.
pub(super) async fn request_empty(
    shared: &Arc<Shared>,
    bridge_id: &str,
    call: &BridgeCall<'_>,
) -> Result<(), Failure> {
    with_session(shared, bridge_id, |bridge, token| async move {
        let (status, body) = send(shared, &bridge, Some(&token), call).await?;
        empty(status, &body, call.success, &call.refusals)
    })
    .await
}

/// The bridge's answer, as a failure code when it is not a success.
pub(super) fn answer(
    status: u16,
    body: &[u8],
    success: &[u16],
    refusals: &Refusals<'_>,
) -> Result<Value, Failure> {
    if success.contains(&status) {
        return json::parse(body, MAX_RESPONSE)
            .and_then(|value| json::from_value::<Value>(&value))
            .map_err(|_| Failure::new(Code::BridgeInvalidResponse));
    }
    Err(refused(status, body, refusals))
}

/// The bridge's answer read as `T`, as a failure code when it is not a
/// success or is not a `T`.
pub(super) fn read<T: DeserializeOwned>(
    status: u16,
    body: &[u8],
    success: &[u16],
    refusals: &Refusals<'_>,
) -> Result<T, Failure> {
    if success.contains(&status) {
        return json::parse_as(body, MAX_RESPONSE)
            .map_err(|_| Failure::new(Code::BridgeInvalidResponse));
    }
    Err(refused(status, body, refusals))
}

/// Whether the bridge's answer is a success of a route answered with no
/// body, else why not.
pub(super) fn empty(
    status: u16,
    body: &[u8],
    success: &[u16],
    refusals: &Refusals<'_>,
) -> Result<(), Failure> {
    if success.contains(&status) {
        Ok(())
    } else {
        Err(refused(status, body, refusals))
    }
}

/// The failure for an answer that is not a success of its route.
pub(super) fn refused(status: u16, body: &[u8], refusals: &Refusals<'_>) -> Failure {
    let refusal = Refusal::read(status, body, refusals.reasons);
    match refusals.missing {
        Some(missing) if status == 404 && !refusal.is_listed(refusals.reasons) => {
            Failure::new(missing)
        }
        _ => Failure::Bridge(refusal),
    }
}

/// The failure for a bridge's refusal (`Refusal::read`).
pub(super) fn refusal(status: u16, body: &[u8], reasons: &[&str]) -> Failure {
    Failure::Bridge(Refusal::read(status, body, reasons))
}

/// Whether this build pins `bridge_id` (builtin.rs).
pub(super) fn pinned(shared: &Shared, bridge_id: &str) -> Result<bool, Failure> {
    Ok(shared.bridges.locked()?.pins(bridge_id))
}

pub(super) fn approved(shared: &Shared, bridge_id: &str) -> Result<Approved, Failure> {
    shared
        .bridges
        .locked()?
        .get(bridge_id)
        .ok_or_else(|| Failure::new(Code::BridgeNotApproved))
}

/// How long a bridge job waits for the identity. Bridge jobs run side by side
/// (`HTTP_CONCURRENCY`) and each holds the identity well under a millisecond
/// to read its ID or sign, so this outlasts any of them; a key operation (an
/// export or an unlock) holds it for seconds, and is `identity_busy`.
const IDENTITY_WAIT: Duration = Duration::from_millis(250);
const IDENTITY_POLL: Duration = Duration::from_millis(2);

/// The identity, for reading its ID or signing. Waiting on the lock would tie
/// up a runtime thread behind a key operation, so it is tried, and tried
/// again until `IDENTITY_WAIT`: a single try would fail one of two jobs that
/// sign at the same moment.
pub(super) async fn identity(shared: &Shared) -> Result<MutexGuard<'_, Identity>, Failure> {
    let deadline = tokio::time::Instant::now() + IDENTITY_WAIT;
    loop {
        match shared.identity.try_lock() {
            Ok(identity) => return Ok(identity),
            Err(TryLockError::Poisoned(_)) => return Err(Failure::new(Code::Internal)),
            Err(TryLockError::WouldBlock) if tokio::time::Instant::now() >= deadline => {
                return Err(Failure::new(Code::IdentityBusy));
            }
            Err(TryLockError::WouldBlock) => {}
        }
        tokio::time::sleep(IDENTITY_POLL).await;
    }
}

/// Requests a challenge for `command`, checks it, and signs it.
async fn prove(
    shared: &Shared,
    bridge: &Approved,
    token: Option<&str>,
    action: Action,
    method: Method,
    path: &str,
    command: &Value,
) -> Result<Vec<u8>, Failure> {
    let command = json::to_value(command).map_err(|_| Failure::new(Code::Internal))?;
    let public_key = {
        let identity = identity(shared).await?;
        identity
            .signer()
            .ok_or_else(|| Failure::new(Code::IdentityUnavailable))?
            .public_key()
    };
    let request = json!({
        "public_key": public_key,
        "action": action,
        "method": method,
        "path": path,
        "request_digest": command_digest(&command),
    });
    let (status, body) = shared
        .client
        .call(
            reqwest::Method::POST,
            &format!("{}/v1/auth/challenges", bridge.origin),
            token,
            Some(serde_json::to_vec(&request).map_err(|_| Failure::new(Code::Internal))?),
        )
        .await?;
    if status != 201 {
        return Err(refusal(status, &body, &[]));
    }
    let challenge: Challenge = json::parse_as(&body, MAX_PROOF_BODY)
        .map_err(|_| Failure::new(Code::BridgeInvalidResponse))?;
    let proof = {
        let identity = identity(shared).await?;
        let signer = identity
            .signer()
            .ok_or_else(|| Failure::new(Code::IdentityUnavailable))?;
        // The challenge must name the approved bridge, our ID, and exactly
        // this operation and command; anything else is never signed.
        let expected = Expected {
            bridge_id: &bridge.bridge_id,
            audience: &bridge.origin,
            ember_id: signer.ember_id(),
            action,
            method,
            path,
            command: &command,
        };
        challenge
            .sign(signer, &expected, now(), POLICY)
            .map_err(|_| Failure::new(Code::ChallengeMismatch))?
    };
    ProvenRequest { command, proof }
        .to_json()
        .map_err(|_| Failure::new(Code::Internal))
}

#[derive(Deserialize)]
struct SessionCreated {
    session_token: String,
    expires_at: u64,
}

/// The unlocked identity's ID, without waiting on key work.
pub(super) async fn current_id(shared: &Shared) -> Result<EmberId, Failure> {
    identity(shared)
        .await?
        .signer()
        .map(|signer| signer.ember_id().clone())
        .ok_or_else(|| Failure::new(Code::IdentityUnavailable))
}

async fn session(shared: &Arc<Shared>, bridge: &Approved) -> Result<Zeroizing<String>, Failure> {
    // A session opened by an identity the player has since replaced is never reused.
    let ember_id = current_id(shared).await?;
    if let Some(token) = shared.client.cached(bridge, &ember_id) {
        return Ok(token);
    }
    let pinned = pinned(shared, &bridge.bridge_id)?;
    if pinned {
        shared.client.check_pin(bridge).await?;
    }
    let command = json!({ "requested_scopes": ["self:read", "tournament:participate"] });
    let call = BridgeCall::new(Verb::Post, "/v1/sessions", &[201]).body(Body::Proven {
        action: Action::SessionCreate,
        command: &command,
    });
    let created: SessionCreated = fetch_as(shared, bridge, None, &call).await?;
    let token = Zeroizing::new(created.session_token);
    if let Ok(mut sessions) = shared.client.sessions.lock() {
        sessions.insert(
            bridge.bridge_id.clone(),
            Session {
                token: token.clone(),
                expires_at: created.expires_at,
                origin: bridge.origin.clone(),
                ember_id,
            },
        );
    }
    if pinned {
        activate(shared, &bridge.bridge_id).await;
    }
    Ok(token)
}

/// Runs `operation` with a session, retrying once with a new session if the
/// bridge no longer accepts the cached one. The operation is called again, so
/// a caller borrows what it sends (a reference is copied into each future)
/// and clones none of it.
pub(super) async fn with_session<T, F, Fut>(
    shared: &Arc<Shared>,
    bridge_id: &str,
    mut operation: F,
) -> Result<T, Failure>
where
    F: FnMut(Approved, Zeroizing<String>) -> Fut,
    Fut: std::future::Future<Output = Result<T, Failure>>,
{
    let bridge = approved(shared, bridge_id)?;
    let token = session(shared, &bridge).await?;
    match operation(bridge.clone(), token).await {
        Err(Failure::Bridge(refusal)) if refusal.is(ErrorCode::Unauthenticated) => {
            shared.client.forget_session(bridge_id);
            let token = session(shared, &bridge).await?;
            operation(bridge, token).await
        }
        other => other,
    }
}

/// A dormant built-in becomes one of the player's services once a session
/// to it opens. It counts as used for the rest of the run even when that
/// cannot be recorded (`Store::activate`).
async fn activate(shared: &Arc<Shared>, bridge_id: &str) {
    let store = shared.clone();
    let id = bridge_id.to_owned();
    let _ = tokio::task::spawn_blocking(move || {
        if let Ok(mut bridges) = store.bridges.lock() {
            let _ = bridges.activate(&id);
        }
    })
    .await;
}

pub async fn links(shared: &Arc<Shared>, bridge_id: &str) -> Outcome {
    let call = BridgeCall::new(Verb::Get, "/v1/links", &[200]);
    request(shared, bridge_id, &call).await.map(Some)
}

pub async fn claim(
    shared: &Arc<Shared>,
    bridge_id: &str,
    connection_id: &str,
    code: &str,
) -> Outcome {
    if code.len() > 16 || connection_id.is_empty() || connection_id.len() > 64 {
        return Err(Failure::new(Code::InvalidRequest));
    }
    let command = json!({ "code": code, "connection_id": connection_id, "consent": true });
    let call = BridgeCall::new(Verb::Post, "/v1/link-claims", &[201]).body(Body::Proven {
        action: Action::LinkClaim,
        command: &command,
    });
    request(shared, bridge_id, &call).await.map(Some)
}

pub async fn cancel_claim(shared: &Arc<Shared>, bridge_id: &str, claim_id: &str) -> Outcome {
    if !is_prefixed_id(claim_id, "lkc") {
        return Err(Failure::new(Code::InvalidRequest));
    }
    let path = format!("/v1/link-claims/{claim_id}/cancel");
    let command = json!({ "claim_id": claim_id });
    let call = BridgeCall::new(Verb::Post, &path, &[200]).body(Body::Proven {
        action: Action::LinkCancel,
        command: &command,
    });
    request(shared, bridge_id, &call).await.map(Some)
}

pub async fn remove_link(shared: &Arc<Shared>, bridge_id: &str, link_id: &str) -> Outcome {
    if !is_prefixed_id(link_id, "lnk") {
        return Err(Failure::new(Code::InvalidRequest));
    }
    let path = format!("/v1/links/{link_id}");
    let command = json!({ "link_id": link_id });
    let call = BridgeCall::new(Verb::Delete, &path, &[200]).body(Body::Proven {
        action: Action::LinkRemove,
        command: &command,
    });
    request(shared, bridge_id, &call).await.map(Some)
}

#[cfg(test)]
mod tests;
