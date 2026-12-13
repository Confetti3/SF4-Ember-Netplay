//! `PUT /rooms/{room_id}/silenced`: the bridge's word on who is silenced
//! reaches the room's host as a line on its stdin, the newest set each time.
#![cfg(feature = "test-fake-host")]

mod common;

use std::time::Duration;

use axum::http::{Method, StatusCode};
use serde_json::{Value, json};

use common::{Harness, harness, room_id, until};

fn account(index: usize) -> String {
    format!("emb1_{index:052}")
}

impl Harness {
    async fn silence(&self, number: u32, accounts: Value) -> StatusCode {
        let path = format!("/rooms/{}/silenced", room_id(number));
        self.call(Method::PUT, &path, Some(json!({ "accounts": accounts })))
            .await
            .0
    }

    /// The silenced accounts room 1's host last said it was told, if any.
    async fn told(&self) -> Option<Value> {
        self.list()
            .await
            .first()?
            .get("details")?
            .get("silenced")
            .cloned()
    }
}

#[tokio::test]
async fn the_host_is_told_the_newest_set_whole() {
    let harness = harness(|_, _| {});
    assert_eq!(
        harness.create(1, "echo-silenced").await.0,
        StatusCode::CREATED
    );
    let (one, two) = (account(1), account(2));
    assert_eq!(
        harness.silence(1, json!([one, two])).await,
        StatusCode::NO_CONTENT
    );
    until(
        "the host to hear of two",
        Duration::from_secs(4),
        || async { harness.told().await == Some(json!([one, two])) },
    )
    .await;
    // The next set replaces it, an empty one too.
    assert_eq!(
        harness.silence(1, json!([two])).await,
        StatusCode::NO_CONTENT
    );
    until(
        "the host to hear of one",
        Duration::from_secs(4),
        || async { harness.told().await == Some(json!([two])) },
    )
    .await;
    assert_eq!(harness.silence(1, json!([])).await, StatusCode::NO_CONTENT);
    until(
        "the host to hear of none",
        Duration::from_secs(4),
        || async { harness.told().await == Some(json!([])) },
    )
    .await;
    // The room id is matched as the other routes match it.
    let upper = format!("/rooms/{}/silenced", room_id(0xab).to_uppercase());
    assert_eq!(
        harness.create(0xab, "echo-silenced").await.0,
        StatusCode::CREATED
    );
    let (code, _) = harness
        .call(Method::PUT, &upper, Some(json!({ "accounts": [one] })))
        .await;
    assert_eq!(code, StatusCode::NO_CONTENT);
}

#[tokio::test]
async fn a_set_that_is_not_one_and_a_room_that_is_not_listed_are_refused() {
    let harness = harness(|_, _| {});
    assert_eq!(
        harness.create(1, "echo-silenced").await.0,
        StatusCode::CREATED
    );
    // The most a set may hold is taken; the stand-in host cannot echo that
    // many in its details, so a short set after it is the one looked for.
    let most: Vec<String> = (0..128).map(account).collect();
    assert_eq!(
        harness.silence(1, json!(most)).await,
        StatusCode::NO_CONTENT
    );
    let good = json!([account(1)]);
    assert_eq!(
        harness.silence(1, good.clone()).await,
        StatusCode::NO_CONTENT
    );
    let too_many: Vec<String> = (0..129).map(account).collect();
    for accounts in [
        json!(too_many),
        json!([""]),
        json!(["two words"]),
        json!(["a".repeat(65)]),
        json!([7]),
        json!("emb1_a"),
    ] {
        assert_eq!(
            harness.silence(1, accounts.clone()).await,
            StatusCode::BAD_REQUEST,
            "{accounts}"
        );
    }
    let path = format!("/rooms/{}/silenced", room_id(1));
    for body in [json!({}), json!({ "accounts": [], "more": 1 })] {
        let (code, value) = harness.call(Method::PUT, &path, Some(body)).await;
        assert_eq!(
            (code, value),
            (
                StatusCode::BAD_REQUEST,
                json!({ "reason": "invalid_request" })
            )
        );
    }
    // The set the host has is still the last good one.
    until(
        "the host to hear of the good set",
        Duration::from_secs(4),
        || async { harness.told().await == Some(good.clone()) },
    )
    .await;
    tokio::time::sleep(Duration::from_millis(200)).await;
    assert_eq!(harness.told().await, Some(good));
    // No such room, and without the secret no answer at all.
    assert_eq!(harness.silence(2, json!([])).await, StatusCode::NOT_FOUND);
    let (code, _) = harness
        .send(Method::PUT, &path, Some(json!({ "accounts": [] })), None)
        .await;
    assert_eq!(code, StatusCode::UNAUTHORIZED);
    // A room being closed is no longer listed, so it is not told either.
    let (code, _) = harness
        .call(Method::DELETE, &format!("/rooms/{}", room_id(1)), None)
        .await;
    assert_eq!(code, StatusCode::NO_CONTENT);
    assert_eq!(harness.silence(1, json!([])).await, StatusCode::NOT_FOUND);
    harness.rooms_settle_at(0).await;
}

/// A host that stops reading its stdin is killed for it: the write is given
/// the time a close is given, and the supervisor's other rooms go on.
#[tokio::test]
async fn a_host_that_does_not_read_is_not_waited_for() {
    let harness = harness(|_, tuning| tuning.kill_grace = Duration::from_millis(300));
    assert_eq!(
        harness.create(1, "ignore-stdin").await.0,
        StatusCode::CREATED
    );
    assert_eq!(
        harness.create(2, "echo-silenced").await.0,
        StatusCode::CREATED
    );
    // Each set differs, so each is written: far more than a pipe holds.
    let filled = common::polled(Duration::from_secs(20), || async {
        static NEXT: std::sync::atomic::AtomicUsize = std::sync::atomic::AtomicUsize::new(0);
        let first = NEXT.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
        let accounts: Vec<String> = (first..first + 128).map(account).collect();
        harness.silence(1, json!(accounts)).await == StatusCode::NOT_FOUND
    })
    .await;
    assert!(filled, "the deaf host was still listed");
    harness.rooms_settle_at(1).await;
    assert_eq!(
        harness.silence(2, json!([account(7)])).await,
        StatusCode::NO_CONTENT
    );
    until("the other host to hear", Duration::from_secs(4), || async {
        harness
            .list()
            .await
            .iter()
            .any(|room| room["details"]["silenced"] == json!([account(7)]))
    })
    .await;
}
