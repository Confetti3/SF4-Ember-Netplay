//! A bridge on a real loopback listener, plus helpers that act as the Ember
//! helper (signed challenges), a provider backend, an organizer and a
//! browser. All keys and seeds here are throwaway test values.
#![allow(dead_code)]

pub mod blumint;
pub mod challonge;
pub mod discord;
pub mod friends;
pub mod http;
pub mod league;
pub mod moderation;
pub mod play;
pub mod points;
pub mod profiles;
pub mod public_rooms;
pub mod receiver;
pub mod results;
pub mod seed;
pub mod sign_in;
pub mod sites;
pub mod steam;
pub mod supervisor;
pub mod watch;
pub mod website;

use std::ops::Deref;

use ember_bridge::{
    Config, config,
    testing::{Loopback, connection},
};
use ember_protocol::{
    EmberId, SigningIdentity,
    challenge::{Action, Challenge, Expected, Method, ProvenRequest, command_digest},
    encoding::OriginPolicy,
    json::{self, Value},
};
use reqwest::{Client, Response, StatusCode};
use serde_json::{Value as Json, json};
use zeroize::Zeroizing;

/// The shared loopback bridge, with two mock tenants, the mock browser, and
/// a client that follows no redirect.
pub struct Bridge {
    loopback: Loopback,
    pub client: Client,
    /// When it started, by its own clock, which the tests' sets are played
    /// after (`play::replay_of`).
    pub started_at: u32,
}

impl Deref for Bridge {
    type Target = Loopback;

    fn deref(&self) -> &Loopback {
        &self.loopback
    }
}

/// What this bridge's tests have in common beyond the shared configuration.
fn tenants(config: &mut Config) {
    config.display_name = "Test bridge".into();
    config.mock_browser = true;
    config.tenants = vec![
        config::Tenant {
            id: "t1".into(),
            name: "Tenant one".into(),
            connections: vec![
                connection("mock-a", "Mock mock-a"),
                connection("mock-b", "Mock mock-b"),
            ],
        },
        config::Tenant {
            id: "t2".into(),
            name: "Tenant two".into(),
            connections: vec![connection("mock-c", "Mock mock-c")],
        },
    ];
}

impl Bridge {
    pub async fn start() -> Self {
        Self::start_with(|_| {}, Default::default()).await
    }

    /// A bridge whose configuration `adjust` changes first, with these
    /// integration secrets.
    pub async fn start_with(
        adjust: impl FnOnce(&mut Config),
        integrations: ember_bridge::integrations::Secrets,
    ) -> Self {
        let loopback = Loopback::start_with(
            |config| {
                tenants(config);
                adjust(config);
            },
            integrations,
        )
        .await;
        Self {
            started_at: loopback.clock.now() as u32,
            loopback,
            client: Client::builder()
                .redirect(reqwest::redirect::Policy::none())
                .build()
                .unwrap(),
        }
    }

    /// Stops the service and starts a new one over the same database, secrets
    /// file and configuration, on a new port, as a process restart would. The
    /// per-process state starts empty; sessions and rooms are as stored. The
    /// bridge's origin is the new port's, so proofs made after it hold. It
    /// returns once the new one serves, so it has recorded its restart.
    pub async fn restart(&mut self, integrations: ember_bridge::integrations::Secrets) {
        self.restart_with(|_| {}, integrations).await;
    }

    /// `restart`, with the configuration `adjust` changes first, as an
    /// operator's edit before a restart.
    pub async fn restart_with(
        &mut self,
        adjust: impl FnOnce(&mut Config),
        integrations: ember_bridge::integrations::Secrets,
    ) {
        self.loopback.restart_with(adjust, integrations).await;
    }

    pub async fn provider(&self, connection: &str) -> String {
        ember_bridge::issue_credential(self.state(), Some(connection), None, "test provider")
            .await
            .unwrap()
    }

    pub async fn organizer(&self, tenant: &str) -> String {
        ember_bridge::issue_credential(self.state(), None, Some(tenant), "test organizer")
            .await
            .unwrap()
    }

    pub async fn get(&self, token: &str, path: &str) -> (StatusCode, Json) {
        read(
            self.client
                .get(self.url(path))
                .bearer_auth(token)
                .send()
                .await
                .unwrap(),
        )
        .await
    }

    pub async fn post(&self, token: &str, path: &str, body: Json) -> (StatusCode, Json) {
        self.post_keyed(token, path, body, None).await
    }

    pub async fn post_keyed(
        &self,
        token: &str,
        path: &str,
        body: Json,
        key: Option<&str>,
    ) -> (StatusCode, Json) {
        let mut request = self
            .client
            .post(self.url(path))
            .bearer_auth(token)
            .header("content-type", "application/json")
            .body(serde_json::to_vec(&body).unwrap());
        if let Some(key) = key {
            request = request.header("idempotency-key", key);
        }
        read(request.send().await.unwrap()).await
    }

    /// A request with any method, with `body` as JSON when there is one.
    pub async fn send(
        &self,
        token: &str,
        method: reqwest::Method,
        path: &str,
        body: Option<Json>,
    ) -> (StatusCode, Json) {
        let mut request = self
            .client
            .request(method, self.url(path))
            .bearer_auth(token);
        if let Some(body) = body {
            request = request
                .header("content-type", "application/json")
                .body(serde_json::to_vec(&body).unwrap());
        }
        read(request.send().await.unwrap()).await
    }

    pub async fn put(&self, token: &str, path: &str, body: Json) -> (StatusCode, Json) {
        self.send(token, reqwest::Method::PUT, path, Some(body))
            .await
    }

    pub async fn delete(&self, token: &str, path: &str) -> (StatusCode, Json) {
        self.send(token, reqwest::Method::DELETE, path, None).await
    }

    pub fn player(&self, byte: u8) -> Player {
        Player {
            identity: SigningIdentity::from_seed(&Zeroizing::new([byte; 32])).unwrap(),
            session: None,
        }
    }

    /// Requests a challenge for `command` at `action`/`path`, signs it as the
    /// helper would, and returns the proof-carrying body.
    pub async fn prove(
        &self,
        player: &Player,
        action: Action,
        method: Method,
        path: &str,
        command: Json,
    ) -> Vec<u8> {
        let command = json::to_value(&command).unwrap();
        let mut request = self
            .client
            .post(self.url("/v1/auth/challenges"))
            .header("content-type", "application/json")
            .body(
                serde_json::to_vec(&json!({
                    "public_key": player.identity.public_key(),
                    "action": action,
                    "method": method,
                    "path": path,
                    "request_digest": command_digest(&command),
                }))
                .unwrap(),
            );
        if let Some(session) = &player.session {
            request = request.bearer_auth(session);
        }
        let response = request.send().await.unwrap();
        assert_eq!(
            response.status(),
            StatusCode::CREATED,
            "challenge: {}",
            response.text().await.unwrap()
        );
        let challenge: Challenge = json::parse_as(&response.bytes().await.unwrap(), 8192).unwrap();
        let expected = Expected {
            bridge_id: &self.bridge_id,
            audience: &self.origin,
            ember_id: player.identity.ember_id(),
            action,
            method,
            path,
            command: &command,
        };
        let proof = challenge
            .sign(
                &player.identity,
                &expected,
                self.clock.now(),
                OriginPolicy::AllowLoopbackHttp,
            )
            .unwrap();
        ProvenRequest { command, proof }.to_json().unwrap()
    }

    pub async fn send_proof(
        &self,
        player: &Player,
        method: Method,
        path: &str,
        body: Vec<u8>,
    ) -> (StatusCode, Json) {
        let builder = match method {
            Method::Post => self.client.post(self.url(path)),
            Method::Delete => self.client.delete(self.url(path)),
        };
        let mut builder = builder
            .header("content-type", "application/json")
            .body(body);
        if let Some(session) = &player.session {
            builder = builder.bearer_auth(session);
        }
        read(builder.send().await.unwrap()).await
    }

    pub async fn open_session(&self, player: &mut Player) {
        let body = self
            .prove(
                player,
                Action::SessionCreate,
                Method::Post,
                "/v1/sessions",
                json!({ "requested_scopes": ["self:read", "tournament:participate"] }),
            )
            .await;
        let (status, created) = self
            .send_proof(player, Method::Post, "/v1/sessions", body)
            .await;
        assert_eq!(status, StatusCode::CREATED, "{created}");
        assert_eq!(created["ember_id"], player.id().as_str());
        player.session = Some(created["session_token"].as_str().unwrap().to_owned());
    }

    pub async fn claim(&self, player: &Player, code: &str, connection: &str) -> (StatusCode, Json) {
        let body = self
            .prove(
                player,
                Action::LinkClaim,
                Method::Post,
                "/v1/link-claims",
                json!({ "code": code, "connection_id": connection, "consent": true }),
            )
            .await;
        self.send_proof(player, Method::Post, "/v1/link-claims", body)
            .await
    }

    /// Provider-proxy linking of `subject` to `player` on `connection`.
    pub async fn link(
        &self,
        provider: &str,
        player: &Player,
        connection: &str,
        subject: &str,
    ) -> Json {
        let (status, intent) = self
            .post(
                provider,
                "/v1/link-intents",
                json!({ "subject": subject, "display_label": subject }),
            )
            .await;
        assert_eq!(status, StatusCode::CREATED, "{intent}");
        let (status, claim) = self
            .claim(player, intent["code"].as_str().unwrap(), connection)
            .await;
        assert_eq!(status, StatusCode::CREATED, "{claim}");
        let (status, link) = self
            .post(
                provider,
                &format!("/v1/link-intents/{}/approve", intent["intent_id"].as_str().unwrap()),
                json!({ "claim_id": claim["claim_id"], "ember_id": player.id(), "subject": subject }),
            )
            .await;
        assert_eq!(status, StatusCode::OK, "{link}");
        link
    }

    pub async fn events(&self, token: &str, after: &str) -> Vec<Json> {
        let (status, page) = self.get(token, &format!("/v1/events?after={after}")).await;
        assert_eq!(status, StatusCode::OK, "{page}");
        page["events"].as_array().unwrap().clone()
    }
}

pub struct Player {
    pub identity: SigningIdentity,
    pub session: Option<String>,
}

impl Player {
    pub fn id(&self) -> &EmberId {
        self.identity.ember_id()
    }

    pub fn token(&self) -> &str {
        self.session.as_deref().unwrap()
    }
}

pub async fn read(response: Response) -> (StatusCode, Json) {
    let status = response.status();
    let bytes = response.bytes().await.unwrap();
    let body = if bytes.is_empty() {
        Json::Null
    } else {
        serde_json::from_slice(&bytes)
            .unwrap_or_else(|_| Json::String(String::from_utf8_lossy(&bytes).into()))
    };
    (status, body)
}

pub fn code(body: &Json) -> &str {
    body["error"]["code"].as_str().unwrap_or("")
}

pub fn value(json: Json) -> Value {
    json::to_value(&json).unwrap()
}

pub fn types(events: &[Json]) -> Vec<String> {
    events
        .iter()
        .map(|event| event["type"].as_str().unwrap().to_owned())
        .collect()
}
