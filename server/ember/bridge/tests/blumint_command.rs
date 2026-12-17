//! `ember-bridge blumint-register` runs without the server: nothing else in
//! this process sets up TLS, so registration must do it itself. Its own test
//! binary, because the setup is process-wide and any started bridge would do
//! it first.
use std::sync::{Arc, Mutex};

use axum::{
    Router,
    http::{StatusCode, Uri},
    routing::post,
};
use ember_bridge::{
    AppState, BluMintCallbacks, Clock, Db, Keys, config,
    integrations::Secrets,
    testing::{TempDir, connection, loopback_config},
};
use zeroize::Zeroizing;

/// A stand-in BluMint that records the path of each registration, and a
/// bridge whose blumint connection calls it.
async fn bridge(dir: &TempDir) -> (AppState, Arc<Mutex<Vec<String>>>) {
    let calls = Arc::new(Mutex::new(Vec::new()));
    let counted = calls.clone();
    let record = move |uri: Uri| {
        let counted = counted.clone();
        async move {
            counted.lock().unwrap().push(uri.path().to_owned());
            StatusCode::OK
        }
    };
    let app = Router::new()
        .route("/api/tournaments/setLookupPlayer", post(record.clone()))
        .route("/api/tournaments/match/setCreate", post(record.clone()))
        .route("/api/tournaments/match/setClose", post(record));
    let listener = tokio::net::TcpListener::bind("127.0.0.1:0").await.unwrap();
    let api_base = format!("http://{}/api", listener.local_addr().unwrap());
    tokio::spawn(async move { axum::serve(listener, app).await });

    let mut config = loopback_config(dir, "https://bridge.example");
    let mut blumint = connection("blumint-test", "BluMint (test)");
    blumint.kind = "blumint".into();
    blumint.environment = "staging".into();
    blumint.api_base = Some(api_base);
    config.tenants = vec![config::Tenant {
        id: "bm".into(),
        name: "BluMint".into(),
        connections: vec![blumint],
    }];
    config.validate().unwrap();
    let db = Db::open(&config.database).unwrap();
    let secrets = Secrets {
        api_keys: [(
            "blumint-test".to_owned(),
            Zeroizing::new("bm-key".to_owned()),
        )]
        .into(),
        ..Default::default()
    };
    let state = AppState::new(config, Keys::generate(), secrets, db, Clock::default());
    ember_bridge::sync_config(&state).await.unwrap();
    (state, calls)
}

/// The callback credentials not revoked, oldest first.
async fn live_credentials(state: &AppState) -> Vec<String> {
    state
        .db
        .read(|tx| {
            let mut statement = tx.prepare(
                "SELECT id FROM service_credentials
                 WHERE label = 'BluMint callbacks' AND revoked_at IS NULL ORDER BY rowid",
            )?;
            let ids = statement
                .query_map([], |row| row.get(0))?
                .collect::<rusqlite::Result<_>>()?;
            Ok(ids)
        })
        .await
        .unwrap()
}

#[tokio::test]
async fn registration_works_without_a_running_bridge() {
    let dir = TempDir::new("ember-bridge-command");
    let (state, calls) = bridge(&dir).await;
    let kept = ember_bridge::register_blumint(&state, "blumint-test", &BluMintCallbacks::all())
        .await
        .unwrap();
    assert!(kept.is_empty());
    assert_eq!(
        *calls.lock().unwrap(),
        [
            "/api/tournaments/setLookupPlayer",
            "/api/tournaments/match/setClose",
            "/api/tournaments/match/setCreate",
        ]
    );
}

#[tokio::test]
async fn registering_some_callbacks_keeps_the_earlier_credential() {
    let dir = TempDir::new("ember-bridge-command");
    let (state, calls) = bridge(&dir).await;
    ember_bridge::register_blumint(&state, "blumint-test", &BluMintCallbacks::all())
        .await
        .unwrap();
    let first = live_credentials(&state).await;
    assert_eq!(first.len(), 1);
    calls.lock().unwrap().clear();

    // Named in any order, registered create last; BluMint may still call
    // lookup with the first credential, so it stays.
    let kept = ember_bridge::register_blumint(
        &state,
        "blumint-test",
        &BluMintCallbacks::parse(&["create", "close"]).unwrap(),
    )
    .await
    .unwrap();
    assert_eq!(kept, first);
    assert_eq!(
        *calls.lock().unwrap(),
        [
            "/api/tournaments/match/setClose",
            "/api/tournaments/match/setCreate",
        ]
    );
    assert_eq!(live_credentials(&state).await.len(), 2);

    // A registration of all three revokes both.
    ember_bridge::register_blumint(&state, "blumint-test", &BluMintCallbacks::all())
        .await
        .unwrap();
    assert_eq!(live_credentials(&state).await.len(), 1);
}

#[test]
fn callbacks_are_named_once_each_and_registered_create_last() {
    let named =
        |names: &[&str]| BluMintCallbacks::parse(names).map(|callbacks| callbacks.to_string());
    assert_eq!(named(&[]).unwrap(), "lookup, close, create");
    assert_eq!(named(&["create", "close"]).unwrap(), "close, create");
    assert!(named(&["close", "close"]).is_err());
    assert!(named(&["setCreate"]).is_err());
}
