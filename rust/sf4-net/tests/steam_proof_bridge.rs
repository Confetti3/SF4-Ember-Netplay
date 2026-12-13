//! The Steam proof end to end: the helper driven by the game's request names
//! against the real bridge on loopback, whose public rooms' door takes a Steam
//! account and which checks tickets against the fixtures' key
//! (`ember_bridge::testing::steam`). The keys are protected by a passphrase,
//! so this runs off Windows too.

mod public_rooms_support;

use std::sync::{Arc, Mutex};

use ember_bridge::{
    config::{Accounts, Discord, PublicDoor},
    testing::steam::{EXPIRES_AT, OTHER_APP, PLAYER1, PLAYER1_STEAM, bytes},
};
use ember_protocol::{encoding::b64u, steam::PROOF_PATH};
use public_rooms_support::*;
use serde_json::{Value, json};
use tokio::net::TcpListener;

/// A bridge whose public rooms' door takes `accounts` (none: an open door),
/// behind a stand-in that notes each request it passes on. It offers Discord
/// sign-in, which a door taking a Discord account needs; Discord itself is
/// never reached.
async fn bridge_taking(
    dirs: &Dirs,
    url: String,
    accounts: Option<Accounts>,
) -> (ember_bridge::Running, String, Arc<Mutex<Vec<String>>>) {
    let front = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let origin = format!("http://{}", front.local_addr().unwrap());
    let behind = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let upstream = behind.local_addr().unwrap().to_string();
    let running = bridge_at_with(
        &dirs.0,
        Some(url),
        behind,
        origin.clone(),
        SECRET,
        |config| {
            config.discord = Some(Discord {
                client_id: "1546980049692135514".into(),
                api_base: "https://discord.com/api".into(),
                guild_id: None,
                supporters: None,
                moderation: None,
            });
            config.rooms.as_mut().unwrap().door = Some(PublicDoor::taking(accounts));
        },
    )
    .await;
    let seen = Arc::default();
    tokio::spawn(noted_in_front(front, upstream, Arc::clone(&seen)));
    (running, origin, seen)
}

/// The game's `steam_proof` for the fixture ticket `hex`: its bytes as the
/// game sends them, unpadded base64url.
async fn prove(worker: &mut Worker, bridge_id: &str, hex: &str) -> Answer {
    let ticket = b64u(&bytes(hex));
    worker
        .ask(json!({ "op": "steam_proof", "bridge_id": bridge_id, "ticket": ticket }))
        .await
}

/// The proofs the stand-in passed on to the bridge.
fn proofs_posted(seen: &Mutex<Vec<String>>) -> usize {
    let line = format!("POST {PROOF_PATH} ");
    seen.lock()
        .unwrap()
        .iter()
        .filter(|seen| seen.starts_with(&line))
        .count()
}

// A door that takes a Steam account only: refused before a proof, held with
// the fixture ticket's account, then admitted; a ticket for another app is
// refused and leaves its player outside.
#[tokio::test]
async fn a_proved_steam_account_opens_a_steam_door() {
    let dirs = dirs("steam-door");
    let (_supervisor, url) = fake_supervisor().await;
    let (_running, origin, seen) = bridge_taking(&dirs, url, Some(Accounts::Steam)).await;
    let (player1_endpoint, player2_endpoint) = ("a".repeat(64), "b".repeat(64));
    let (player1_dirs, player2_dirs) = (Dirs(dirs.0.join("player1")), Dirs(dirs.0.join("player2")));
    let mut player1 = Worker::start(&player1_dirs, &player1_endpoint);
    let mut player2 = Worker::start(&player2_dirs, &player2_endpoint);
    let (player1_id, bridge_id) = player1.join_protected(&origin).await;
    player2.join_protected(&origin).await;

    assert_eq!(
        refused(player1.create(&bridge_id, "Friendly matches", 2).await),
        "steam_required"
    );

    let held = ok(prove(&mut player1, &bridge_id, PLAYER1).await);
    assert_eq!(
        held,
        json!({ "proof": "held", "account": { "steam_id": PLAYER1_STEAM, "expires_at": EXPIRES_AT } })
    );
    assert!(!held.to_string().contains(&b64u(&bytes(PLAYER1))));
    let created = ok(player1.create(&bridge_id, "Friendly matches", 2).await);
    assert_admits(
        &origin,
        &bridge_id,
        &created,
        &player1_endpoint,
        &player1_id,
    )
    .await;

    assert_eq!(
        refused(prove(&mut player2, &bridge_id, OTHER_APP).await),
        "steam_ticket_refused"
    );
    assert_eq!(
        refused(player2.create(&bridge_id, "Open Mic", 2).await),
        "steam_required"
    );
    assert_eq!(proofs_posted(&seen), 2);
}

// An open door asks no account, so its bridge does not list the Steam proof:
// the helper answers `not_taken` and the bridge is sent nothing to store.
#[tokio::test]
async fn an_open_door_takes_no_steam_account() {
    let dirs = dirs("open-door");
    let (_supervisor, url) = fake_supervisor().await;
    let (_running, origin, seen) = bridge_taking(&dirs, url, None).await;
    let mut player1 = Worker::start(&dirs, &"a".repeat(64));
    let (_, bridge_id) = player1.join_protected(&origin).await;

    let answer = ok(prove(&mut player1, &bridge_id, PLAYER1).await);
    assert_eq!(answer, json!({ "proof": "not_taken" }));
    assert_eq!(proofs_posted(&seen), 0);
    // The capabilities the helper read are why.
    let body = reqwest::get(format!("{origin}/v1/capabilities"))
        .await
        .unwrap()
        .bytes()
        .await
        .unwrap();
    let capabilities: Value = serde_json::from_slice(&body).unwrap();
    assert!(
        !capabilities["features"]
            .as_array()
            .unwrap()
            .contains(&json!(ember_protocol::steam::FEATURE))
    );
}

// A door that takes either account refuses a player with neither apart.
#[tokio::test]
async fn a_door_taking_either_account_asks_for_one() {
    let dirs = dirs("either-door");
    let (_supervisor, url) = fake_supervisor().await;
    let door = Accounts::SteamOrDiscord { min_age_days: 7 };
    let (_running, origin, _) = bridge_taking(&dirs, url, Some(door)).await;
    let mut player1 = Worker::start(&dirs, &"a".repeat(64));
    let (_, bridge_id) = player1.join_protected(&origin).await;

    assert_eq!(
        refused(player1.create(&bridge_id, "Friendly matches", 2).await),
        "account_required"
    );
}
