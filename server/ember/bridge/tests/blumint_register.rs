//! Registering the bridge's endpoints with a stand-in BluMint
//! (`ember-bridge blumint-register`), and the credentials BluMint then calls
//! them with. tests/blumint_command.rs covers registering some callbacks.
mod common;

use common::blumint::*;
use reqwest::StatusCode;
use serde_json::json;

#[tokio::test]
async fn registration_tells_blumint_where_to_call_with_a_working_credential() {
    let f = fixture().await;
    ember_bridge::register_blumint(
        f.bridge.state(),
        CONNECTION,
        &ember_bridge::BluMintCallbacks::all(),
    )
    .await
    .unwrap();
    let calls = f.blumint.lock().unwrap().calls.clone();
    let urls: Vec<_> = calls
        .iter()
        .map(|(path, key, body)| {
            assert_eq!(key, "bm-key");
            assert!(body.get("retrieveMatchStatusUrl").is_none(), "{body}");
            let field = ["lookupPlayerUrl", "createMatchUrl", "closeMatchUrl"]
                .into_iter()
                .find(|field| body.get(field).is_some())
                .unwrap();
            (
                path.clone(),
                body[field].as_str().unwrap().to_owned(),
                body["authentication"].clone(),
            )
        })
        .collect();
    let paths: Vec<_> = urls
        .iter()
        .map(|(path, url, _)| (path.as_str(), url.clone()))
        .collect();
    assert_eq!(
        paths,
        [
            (
                "/api/tournaments/setLookupPlayer",
                f.bridge.url("/v1/blumint/lookup")
            ),
            (
                "/api/tournaments/match/setClose",
                f.bridge.url("/v1/blumint/matches/close")
            ),
            // Last: registering it turns on automatic lobbies.
            (
                "/api/tournaments/match/setCreate",
                f.bridge.url("/v1/blumint/matches")
            ),
        ]
    );
    // BluMint stores a credential per route, so every row carries the same
    // working one, as its secret and never as `apiKey`.
    let token = urls[0].2["secret"].as_str().unwrap().to_owned();
    for (path, _, authentication) in &urls {
        assert_eq!(
            authentication,
            &json!({
                "config": { "location": "header", "key": "Authorization", "valuePrefix": "Bearer " },
                "secret": token,
            }),
            "{path}"
        );
    }
    let (status, _) = f
        .bridge
        .post(
            &token,
            "/v1/blumint/lookup",
            json!({ "discord": [PLAYER1] }),
        )
        .await;
    assert_eq!(status, StatusCode::OK);
    // A connection that is not BluMint's is refused.
    assert!(
        ember_bridge::register_blumint(
            f.bridge.state(),
            "mock-a",
            &ember_bridge::BluMintCallbacks::all()
        )
        .await
        .is_err()
    );
}

// BluMint keeps one credential per route, so once a registration has handed
// every route a new one, the one an earlier registration handed over calls
// nothing. A registration that fails partway leaves every credential working,
// since BluMint may hold either on each route.
#[tokio::test]
async fn a_new_registration_retires_the_credential_an_earlier_one_handed_over() {
    let f = fixture().await;
    let secret = || {
        f.blumint.lock().unwrap().calls.last().unwrap().2["authentication"]["secret"]
            .as_str()
            .unwrap()
            .to_owned()
    };
    let f = &f;
    let calls_with = |token: String| async move {
        f.bridge
            .post(
                &token,
                "/v1/blumint/lookup",
                json!({ "discord": [PLAYER1] }),
            )
            .await
            .0
    };
    // BluMint's create route is not there yet.
    f.blumint
        .lock()
        .unwrap()
        .answers
        .extend([(200, None), (200, None), (404, None)]);
    assert!(
        ember_bridge::register_blumint(
            f.bridge.state(),
            CONNECTION,
            &ember_bridge::BluMintCallbacks::all()
        )
        .await
        .is_err()
    );
    let first = secret();
    assert_eq!(calls_with(first.clone()).await, StatusCode::OK);
    ember_bridge::register_blumint(
        f.bridge.state(),
        CONNECTION,
        &ember_bridge::BluMintCallbacks::all(),
    )
    .await
    .unwrap();
    let second = secret();
    assert_ne!(first, second);
    assert_eq!(calls_with(first).await, StatusCode::UNAUTHORIZED);
    assert_eq!(calls_with(second.clone()).await, StatusCode::OK);
    f.blumint
        .lock()
        .unwrap()
        .answers
        .extend([(200, None), (503, None)]);
    assert!(
        ember_bridge::register_blumint(
            f.bridge.state(),
            CONNECTION,
            &ember_bridge::BluMintCallbacks::all()
        )
        .await
        .is_err()
    );
    let third = secret();
    assert_eq!(calls_with(second).await, StatusCode::OK);
    assert_eq!(calls_with(third).await, StatusCode::OK);
    // The test's own provider credential is not BluMint's callback one.
    assert_eq!(calls_with(f.provider.clone()).await, StatusCode::OK);
}
