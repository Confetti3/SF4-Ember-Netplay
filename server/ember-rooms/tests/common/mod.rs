//! What the supervisor's route tests share: a supervisor over `fake_room_host`
//! children, which behave by room name, and the waits the tests use.
#![allow(dead_code)] // Each test file uses its own part.

use std::{
    collections::BTreeMap,
    future::Future,
    time::{Duration, Instant},
};

use axum::{
    Router,
    body::Body,
    http::{Method, Request, StatusCode},
};
use ember_rooms::{Build, Builds, Config, Settings, Supervisor, Tuning, router};
use serde_json::{Value, json};
use tower::ServiceExt;

pub const SECRET: &str = "0123456789abcdef0123456789abcdef";
pub const FAKE: &str = env!("CARGO_BIN_EXE_fake_room_host");

pub struct Harness {
    pub supervisor: Supervisor,
    pub app: Router,
}

/// A harness with generous timeouts; `adjust` shrinks the ones a test needs.
pub fn harness(adjust: impl FnOnce(&mut Config, &mut Tuning)) -> Harness {
    let mut builds = BTreeMap::new();
    builds.insert(
        "b1".to_owned(),
        Build {
            room_host: FAKE.to_owned(),
            helper: "helper-path".to_owned(),
            game: "usf4".to_owned(),
        },
    );
    builds.insert(
        "missing".to_owned(),
        Build {
            room_host: "definitely/not/a/binary".to_owned(),
            helper: "helper-path".to_owned(),
            game: "usf4".to_owned(),
        },
    );
    let mut config = Config {
        bind: "127.0.0.1:47830".to_owned(),
        secret_file: "unused".to_owned(),
        max_rooms: 8,
        port_range: [45800, 45809],
        empty_close_secs: 120,
        drain_secs: 600,
        builds: Builds {
            exact: builds,
            families: BTreeMap::new(),
        },
    };
    let mut tuning = Tuning::from_config(&config);
    tuning.hosted_timeout = Duration::from_secs(10);
    tuning.kill_grace = Duration::from_secs(5);
    tuning.probe_ports = false;
    adjust(&mut config, &mut tuning);
    let settings = Settings::new(config, SECRET.as_bytes()).unwrap();
    let supervisor = Supervisor::new(settings, tuning);
    Harness {
        app: router(supervisor.clone()),
        supervisor,
    }
}

pub fn room_id(number: u32) -> String {
    format!("{number:032x}")
}

pub fn body(number: u32, name: &str) -> Value {
    json!({
        "room_id": room_id(number), "name": name, "capacity": 8, "build_id": "b1",
        "creator": "emb_creator", "bridge_id": "brg_test",
        "ticket_key": "a2V5a2V5", "ticket_kid": "kid1",
    })
}

impl Harness {
    pub async fn send(
        &self,
        method: Method,
        path: &str,
        body: Option<Value>,
        authorization: Option<&str>,
    ) -> (StatusCode, Value) {
        let mut request = Request::builder().method(method).uri(path);
        if let Some(value) = authorization {
            request = request.header("authorization", value);
        }
        let payload = body.map_or_else(Body::empty, |value| Body::from(value.to_string()));
        let response = self
            .app
            .clone()
            .oneshot(request.body(payload).unwrap())
            .await
            .unwrap();
        let code = response.status();
        let bytes = axum::body::to_bytes(response.into_body(), usize::MAX)
            .await
            .unwrap();
        let value = serde_json::from_slice(&bytes)
            .unwrap_or_else(|_| Value::String(String::from_utf8_lossy(&bytes).into_owned()));
        (code, value)
    }

    pub async fn call(
        &self,
        method: Method,
        path: &str,
        body: Option<Value>,
    ) -> (StatusCode, Value) {
        let header = format!("Bearer {SECRET}");
        self.send(method, path, body, Some(&header)).await
    }

    pub async fn create(&self, number: u32, name: &str) -> (StatusCode, Value) {
        self.call(Method::POST, "/rooms", Some(body(number, name)))
            .await
    }

    pub async fn list(&self) -> Vec<Value> {
        let (code, value) = self.call(Method::GET, "/rooms", None).await;
        assert_eq!(code, StatusCode::OK);
        value.as_array().unwrap().clone()
    }

    /// Waits until the supervisor holds `count` rooms.
    pub async fn rooms_settle_at(&self, count: usize) {
        let settled = polled(Duration::from_secs(10), || async {
            self.supervisor.room_count() == count
        })
        .await;
        assert!(
            settled,
            "expected {count} rooms, have {}",
            self.supervisor.room_count()
        );
    }
}

/// Waits until `ready` holds, looking every 20 ms, and fails naming `what`
/// when `limit` has passed. For something that is to become true; a test
/// that something does not happen waits a window of its own.
pub async fn until<F, Fut>(what: &str, limit: Duration, ready: F)
where
    F: FnMut() -> Fut,
    Fut: Future<Output = bool>,
{
    assert!(
        polled(limit, ready).await,
        "gave up waiting for {what} after {limit:?}"
    );
}

/// Whether `ready` held within `limit`, for a wait that has more to say than
/// a name when it did not.
pub async fn polled<F, Fut>(limit: Duration, mut ready: F) -> bool
where
    F: FnMut() -> Fut,
    Fut: Future<Output = bool>,
{
    let started = Instant::now();
    while !ready().await {
        if started.elapsed() >= limit {
            return false;
        }
        tokio::time::sleep(Duration::from_millis(20)).await;
    }
    true
}
