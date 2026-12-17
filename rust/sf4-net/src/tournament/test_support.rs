//! Fixtures the tournament modules' tests share: a helper run's shared state
//! and a bridge that answers its capabilities and the Steam proof.
use std::sync::{
    Arc, Mutex,
    atomic::{AtomicU8, AtomicUsize, Ordering},
};

use ember_protocol::play::{CLAIM_READY_FEATURE, CLAIM_UNCHANGED_FEATURE, WATCH_FEATURE};
use serde_json::{Value, json};

use super::{Shared, builtin::Builtin, client, play::State};

/// A bridge's `/v1/capabilities` answer, listing `features`.
pub(super) fn capabilities_json(features: &[&str]) -> Value {
    json!({
        "api_version": "v1", "event_version": "v1", "games": ["usf4"], "games_to_win": [1],
        "native_rules_profiles": [], "native_play": true, "result_sources": [],
        "features": features,
        "limits": {
            "max_body_bytes": 1, "max_proof_body_bytes": 1, "max_json_depth": 1,
            "challenge_lifetime_secs": 1, "session_lifetime_secs": 1, "link_code_lifetime_secs": 1,
        },
    })
}

/// A bridge origin on loopback whose `/v1/capabilities` answers as `mode`
/// says: 0 fails, 1 lists neither `ready` nor watching, 2 lists both, 3
/// lists both and answering a claim's held binding, 4 lists the Steam proof,
/// 5 lists both optional room fields.
/// It answers every other path so, and counts each request.
pub(super) async fn capabilities_server(mode: Arc<AtomicU8>) -> (String, Arc<AtomicUsize>) {
    bridge_server(mode, Arc::default()).await
}

/// What the loopback bridge answers `POST steam::PROOF_PATH` (its status
/// and body), and the bodies posted there.
#[derive(Default)]
pub(super) struct ProofRoute {
    pub answer: Mutex<(u16, Vec<u8>)>,
    pub posted: Mutex<Vec<Vec<u8>>>,
}

/// `capabilities_server`, whose `POST steam::PROOF_PATH` answers as `proof` says.
pub(super) async fn bridge_server(
    mode: Arc<AtomicU8>,
    proof: Arc<ProofRoute>,
) -> (String, Arc<AtomicUsize>) {
    use tokio::io::{AsyncReadExt, AsyncWriteExt};
    let listener = tokio::net::TcpListener::bind("127.0.0.1:0").await.unwrap();
    let origin = format!("http://{}", listener.local_addr().unwrap());
    let asked = Arc::new(AtomicUsize::new(0));
    let counted = asked.clone();
    tokio::spawn(async move {
        loop {
            let Ok((mut socket, _)) = listener.accept().await else {
                return;
            };
            let mut request = Vec::new();
            let mut buffer = [0; 1024];
            while !request.windows(4).any(|end| end == b"\r\n\r\n") {
                match socket.read(&mut buffer).await {
                    Ok(0) | Err(_) => break,
                    Ok(read) => request.extend_from_slice(&buffer[..read]),
                }
            }
            counted.fetch_add(1, Ordering::SeqCst);
            let proof_line = format!("POST {} ", ember_protocol::steam::PROOF_PATH);
            if request.starts_with(proof_line.as_bytes()) {
                let end = request
                    .windows(4)
                    .position(|end| end == b"\r\n\r\n")
                    .unwrap()
                    + 4;
                let head = String::from_utf8_lossy(&request[..end]).to_ascii_lowercase();
                let length: usize = head
                    .lines()
                    .find_map(|line| line.strip_prefix("content-length:"))
                    .map_or(0, |value| value.trim().parse().unwrap());
                let mut body = request[end..].to_vec();
                while body.len() < length {
                    match socket.read(&mut buffer).await {
                        Ok(0) | Err(_) => break,
                        Ok(read) => body.extend_from_slice(&buffer[..read]),
                    }
                }
                proof.posted.lock().unwrap().push(body);
                let (status, answer) = proof.answer.lock().unwrap().clone();
                let head = format!(
                    "HTTP/1.1 {status} X\r\ncontent-type: application/json\r\ncontent-length: {}\r\nconnection: close\r\n\r\n",
                    answer.len()
                );
                let _ = socket.write_all(head.as_bytes()).await;
                let _ = socket.write_all(&answer).await;
                continue;
            }
            let features: &[&str] = match mode.load(Ordering::SeqCst) {
                1 => &["matches.play"],
                2 => &["matches.play", CLAIM_READY_FEATURE, WATCH_FEATURE],
                3 => &[
                    "matches.play",
                    CLAIM_READY_FEATURE,
                    WATCH_FEATURE,
                    CLAIM_UNCHANGED_FEATURE,
                ],
                4 => &["matches.play", ember_protocol::steam::FEATURE],
                5 => &[
                    "matches.play",
                    ember_protocol::rooms::STEAM_ROOM_FEATURE,
                    ember_protocol::rooms::AREA_FEATURE,
                ],
                _ => {
                    let _ = socket
                        .write_all(b"HTTP/1.1 503 Service Unavailable\r\ncontent-length: 0\r\nconnection: close\r\n\r\n")
                        .await;
                    continue;
                }
            };
            let body = serde_json::to_vec(&capabilities_json(features)).unwrap();
            let head = format!(
                "HTTP/1.1 200 OK\r\ncontent-type: application/json\r\ncontent-length: {}\r\nconnection: close\r\n\r\n",
                body.len()
            );
            let _ = socket.write_all(head.as_bytes()).await;
            let _ = socket.write_all(&body).await;
        }
    });
    (origin, asked)
}

/// A helper run's shared state in `dir`, pinning `builtins`.
pub(super) fn shared_pinning(dir: &std::path::Path, builtins: &[Builtin]) -> Arc<Shared> {
    Arc::new(Shared {
        identity: std::sync::Mutex::new(crate::identity::Identity::open(
            dir.join("identity"),
            false,
            crate::identity::Cost::DEFAULT,
        )),
        status_sent: std::sync::Mutex::new(None),
        bridges: std::sync::Mutex::new(super::bridges::Store::open(dir.join("bridges"), builtins)),
        client: client::Client::new(),
        http: Arc::new(tokio::sync::Semaphore::new(1)),
        play: std::sync::Mutex::new(State::default()),
        spool: super::spool::Spool::open(dir.join("reports")),
        endpoint_id: "a".repeat(64),
        instance_id: ember_protocol::encoding::prefixed_id("ins", [1; 16]),
        home_region: Box::new(|| None),
    })
}
