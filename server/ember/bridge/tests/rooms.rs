//! Public rooms against a stand-in room supervisor: the routes are off without
//! one, a room is listed once the supervisor reports a member, tickets verify
//! against the bridge's published key, and the supervisor's reports (members,
//! kicks, rooms gone) move the bridge's view of each room.
mod common;

use std::sync::Arc;

use common::{
    Bridge, code,
    public_rooms::{
        cause, create_room, create_room_with, listing, open_room, player, reason, send, start,
        ticket,
    },
    supervisor::{BUILD, ENDPOINT, Gate, enable, fake_supervisor, report, report_details, secrets},
};
use ember_bridge::config;
use ember_protocol::{
    PublicKey, SigningIdentity,
    rooms::{MAX_ROOM_BANS, RoomAdmission, RoomSummary, TICKET_SECS},
};
use reqwest::StatusCode;
use serde_json::json;
use zeroize::Zeroizing;

#[tokio::test]
async fn a_bridge_without_a_supervisor_offers_no_rooms() {
    let bridge = Bridge::start().await;
    let player1 = player(&bridge, 1).await;
    let (status, capabilities) = bridge.get(player1.token(), "/v1/capabilities").await;
    assert_eq!(status, StatusCode::OK);
    assert!(!capabilities["features"].to_string().contains("rooms"));
    let (status, body) = send(
        &bridge,
        reqwest::Method::GET,
        player1.token(),
        "198.51.100.1",
        "/v1/rooms",
        None,
    )
    .await;
    assert_eq!(status, StatusCode::NOT_FOUND, "{body}");
    let (status, _) = create_room(&bridge, &player1, "198.51.100.1", "Room", 4).await;
    assert_eq!(status, StatusCode::NOT_FOUND);
    let (status, _) = ticket(&bridge, &player1, "198.51.100.1", &"a".repeat(32), BUILD).await;
    assert_eq!(status, StatusCode::NOT_FOUND);

    // A supervisor address without its secret is as good as none.
    let (_, url) = fake_supervisor().await;
    let bridge = Bridge::start_with(|config| enable(config, url), Default::default()).await;
    let player1 = player(&bridge, 1).await;
    let (_, capabilities) = bridge.get(player1.token(), "/v1/capabilities").await;
    assert!(!capabilities["features"].to_string().contains("rooms"));
}

#[tokio::test]
async fn the_supervisor_must_be_a_loopback_address() {
    let mut config = (*Bridge::start().await.state().config).clone();
    config.integration_secrets = Some("integrations.json".into());
    for refused in [
        "https://127.0.0.1:8790",
        "http://rooms.example:8790",
        "http://10.0.0.5:8790",
        "http://127.0.0.1:8790/rooms",
        "http://user:pw@127.0.0.1:8790",
    ] {
        config.rooms = Some(config::Rooms {
            supervisor_url: refused.into(),
            skill_badges: false,
            friends: false,
            developers: Vec::new(),
            game: ember_protocol::game::Game::Usf4,
            private_room_points: false,
            door: None,
        });
        assert!(config.validate().is_err(), "{refused}");
    }
    for accepted in [
        "http://127.0.0.1:8790",
        "http://localhost:8790/",
        "http://[::1]:8790",
    ] {
        config.rooms = Some(config::Rooms {
            supervisor_url: accepted.into(),
            skill_badges: false,
            friends: false,
            developers: Vec::new(),
            game: ember_protocol::game::Game::Usf4,
            private_room_points: false,
            door: None,
        });
        assert!(config.validate().is_ok(), "{accepted}");
    }
    // The game its players play is one public rooms are for; any other
    // fails as the config is read (`Game`), before it is validated.
    for game in [
        ember_protocol::game::Game::Usf4,
        ember_protocol::game::Game::Sfv,
    ] {
        if let Some(rooms) = &mut config.rooms {
            rooms.game = game;
        }
        assert!(config.validate().is_ok(), "{game:?}");
    }
    for unknown in ["sf6", ""] {
        assert!(
            ember_protocol::game::Game::of(unknown).is_err(),
            "{unknown}"
        );
    }
}

#[tokio::test]
async fn a_player_session_is_needed() {
    let (bridge, _) = start().await;
    let (_, capabilities) = bridge
        .get(&bridge.provider("mock-a").await, "/v1/capabilities")
        .await;
    assert!(capabilities["features"].to_string().contains("rooms"));
    let response = bridge
        .client
        .get(bridge.url("/v1/rooms"))
        .send()
        .await
        .unwrap();
    assert_eq!(response.status(), StatusCode::UNAUTHORIZED);
    let provider = bridge.provider("mock-a").await;
    let (status, _) = bridge.get(&provider, "/v1/rooms").await;
    assert_eq!(status, StatusCode::FORBIDDEN);
}

#[tokio::test]
async fn creating_a_room_asks_the_supervisor_with_the_bridges_ticket_key() {
    let (bridge, fake) = start().await;
    let player1 = player(&bridge, 1).await;
    let (status, room) =
        create_room(&bridge, &player1, "198.51.100.1", "Friendly matches", 8).await;
    assert_eq!(status, StatusCode::CREATED, "{room}");
    let summary: RoomSummary = serde_json::from_value(room).unwrap();
    summary.check().unwrap();
    assert_eq!(
        (summary.name.as_str(), summary.capacity, summary.members),
        ("Friendly matches", 8, 0)
    );
    assert_eq!(summary.region, "use1");

    let (status, keys) = bridge.get(player1.token(), "/v1/signing-keys").await;
    assert_eq!(status, StatusCode::OK);
    let sent = fake.lock().unwrap().created[0].clone();
    assert_eq!(sent["room_id"], summary.room_id.as_str());
    assert_eq!(sent["creator"], player1.id().as_str());
    assert_eq!(sent["bridge_id"], bridge.bridge_id.as_str());
    assert_eq!(sent["build_id"], BUILD);
    assert_eq!(sent["ticket_key"], keys["keys"][0]["x"]);
    assert_eq!(sent["ticket_kid"], keys["keys"][0]["kid"]);
}

/// Matches are played player to player, wherever the room host runs, so a
/// room is listed in the region its creator gave, and in its host's when they
/// gave none.
#[tokio::test]
async fn a_room_is_listed_in_its_creators_region_or_else_its_hosts() {
    let (bridge, fake) = start().await;
    let (player1, player2, lee) = (
        player(&bridge, 1).await,
        player(&bridge, 2).await,
        player(&bridge, 3).await,
    );
    let body = json!({ "name": "EU Kings", "capacity": 4, "build_id": BUILD, "region": "euc1" });
    let (status, room) = create_room_with(&bridge, &player1, "198.51.100.1", body).await;
    assert_eq!(status, StatusCode::CREATED, "{room}");
    assert_eq!(room["region"], "euc1");
    let eu = room["room_id"].as_str().unwrap().to_owned();
    let us = open_room(&bridge, &player2, "198.51.100.2", 4).await;
    report(&fake, &eu, 1, 0, &[]);
    report(&fake, &us, 1, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;

    let region_of = |rooms: &[RoomSummary], room_id: &str| {
        let room = rooms.iter().find(|room| room.room_id == room_id).unwrap();
        room.region.clone()
    };
    for query in ["", "?detail=1"] {
        let rooms = listing(&bridge, &lee, query).await;
        assert_eq!(region_of(&rooms, &eu), "euc1", "{query}");
        assert_eq!(region_of(&rooms, &us), "use1", "{query}");
    }
    // The web rooms page reads the same.
    let request = bridge.client.get(bridge.url("/v1/rooms/public")).send();
    let (_, public) = common::read(request.await.unwrap()).await;
    let public: Vec<RoomSummary> = serde_json::from_value(public["rooms"].clone()).unwrap();
    assert_eq!(region_of(&public, &eu), "euc1");
    assert_eq!(region_of(&public, &us), "use1");
    let (status, admission) = ticket(&bridge, &lee, "198.51.100.3", &eu, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{admission}");
    assert_eq!(admission["room"]["region"], "euc1");
}

#[tokio::test]
async fn a_region_that_is_not_a_relay_code_is_refused() {
    let (bridge, fake) = start().await;
    let player1 = player(&bridge, 1).await;
    for region in [
        json!(""),
        json!("other"),
        json!("USE1"),
        json!("eu-central"),
        json!(1),
    ] {
        let body = json!({ "name": "Room", "capacity": 4, "build_id": BUILD, "region": region });
        let (status, body) = create_room_with(&bridge, &player1, "198.51.100.1", body).await;
        assert_eq!(status, StatusCode::BAD_REQUEST, "{region}");
        assert_eq!(code(&body), "invalid_request", "{region}");
    }
    assert!(fake.lock().unwrap().created.is_empty());
    // None of that used up the creator's one room.
    open_room(&bridge, &player1, "198.51.100.1", 4).await;
}

#[tokio::test]
async fn names_and_sizes_are_checked_before_the_supervisor_is_asked() {
    let (bridge, fake) = start().await;
    let player1 = player(&bridge, 1).await;
    for name in ["", " padded", "two\nlines", &"x".repeat(65)] {
        let (status, body) = create_room(&bridge, &player1, "198.51.100.1", name, 4).await;
        assert_eq!(status, StatusCode::BAD_REQUEST, "{name:?}");
        assert_eq!(reason(&body), "invalid_name");
    }
    let (status, body) = create_room(&bridge, &player1, "198.51.100.1", "Room", 1).await;
    assert_eq!(status, StatusCode::BAD_REQUEST);
    assert_eq!(code(&body), "invalid_request");
    assert!(fake.lock().unwrap().created.is_empty());
    // None of that used up the creator's one room.
    open_room(&bridge, &player1, "198.51.100.1", 4).await;
}

// A creator who has left a room the others still play in may open another:
// the room counts against them only until it has opened and its host says
// they are gone. Before it opens, or with a host that says nothing, it counts.
#[tokio::test]
async fn a_room_its_creator_left_no_longer_counts_against_them() {
    let (bridge, fake) = start().await;
    let one = player(&bridge, 1).await;
    let first = open_room(&bridge, &one, "198.51.100.1", 4).await;
    let refused = |body: &serde_json::Value| cause(body) == "own_room";

    // Not opened yet, and its host says the creator is not in: still theirs.
    report_details(&fake, &first, json!({ "creator_in": false }));
    ember_bridge::poll_rooms(bridge.state()).await;
    let (status, body) = create_room(&bridge, &one, "198.51.100.1", "Again", 4).await;
    assert!(status == StatusCode::CONFLICT && refused(&body), "{body}");

    // Open with the creator inside, then with a host that says nothing. (A
    // host that never says is a_create_right_after_the_creators_room_ended...)
    report(&fake, &first, 3, 1, &[]);
    report_details(&fake, &first, json!({ "creator_in": true }));
    ember_bridge::poll_rooms(bridge.state()).await;
    let (status, body) = create_room(&bridge, &one, "198.51.100.1", "Again", 4).await;
    assert!(status == StatusCode::CONFLICT && refused(&body), "{body}");
    report_details(&fake, &first, json!({ "set_format": 2 }));
    ember_bridge::poll_rooms(bridge.state()).await;
    let (status, body) = create_room(&bridge, &one, "198.51.100.1", "Again", 4).await;
    assert!(status == StatusCode::CONFLICT && refused(&body), "{body}");

    // The creator left; two others play on. A new room is theirs to open, and
    // that one counts as their open room in turn.
    report(&fake, &first, 2, 1, &[]);
    report_details(&fake, &first, json!({ "creator_in": false }));
    ember_bridge::poll_rooms(bridge.state()).await;
    let second = open_room(&bridge, &one, "198.51.100.1", 4).await;
    assert_ne!(second, first);
    let (status, body) = create_room(&bridge, &one, "198.51.100.1", "Third", 4).await;
    assert!(status == StatusCode::CONFLICT && refused(&body), "{body}");

    // Back in the first room, both count; the bridge keeps polling both.
    report_details(&fake, &first, json!({ "creator_in": true }));
    ember_bridge::poll_rooms(bridge.state()).await;
    let listed = listing(&bridge, &one, "").await;
    assert!(
        listed.iter().any(|room| room.room_id == first),
        "{listed:?}"
    );
    assert_eq!(fake.lock().unwrap().created.len(), 2);
}

#[tokio::test]
async fn one_open_room_per_creator_and_two_per_address() {
    let (bridge, fake) = start().await;
    let (player1, player2, kim, lee) = (
        player(&bridge, 1).await,
        player(&bridge, 2).await,
        player(&bridge, 3).await,
        player(&bridge, 4).await,
    );
    let first = open_room(&bridge, &player1, "198.51.100.1", 4).await;
    let (status, body) = create_room(&bridge, &player1, "198.51.100.9", "Again", 4).await;
    assert_eq!(status, StatusCode::CONFLICT, "{body}");
    // Still `room_limit` for older games; the cause tells newer ones whose limit.
    assert_eq!(reason(&body), "room_limit");
    assert_eq!(cause(&body), "own_room");

    // Two creators behind one address fill it; the third is turned away.
    open_room(&bridge, &player2, "198.51.100.2", 4).await;
    open_room(&bridge, &kim, "198.51.100.2", 4).await;
    let (status, body) = create_room(&bridge, &lee, "198.51.100.2", "Third", 4).await;
    assert_eq!(status, StatusCode::CONFLICT, "{body}");
    assert_eq!(reason(&body), "room_limit");
    assert_eq!(cause(&body), "network");
    // An IPv6 address counts by its /64.
    open_room(&bridge, &lee, "2001:db8:1:2::1", 4).await;
    assert_eq!(fake.lock().unwrap().created.len(), 4);

    // Once the supervisor stops reporting Player 1's room she may open another.
    fake.lock()
        .unwrap()
        .rooms
        .retain(|room| room["room_id"] != first.as_str());
    bridge.clock.advance(2);
    ember_bridge::poll_rooms(bridge.state()).await;
    open_room(&bridge, &player1, "198.51.100.1", 4).await;
}

/// A room whose last member left is gone from the supervisor at once, but the
/// bridge only hears of it on its next poll. A create the room would refuse
/// asks the supervisor first, so the creator need not wait for that poll; a
/// room the supervisor still hosts still refuses.
#[tokio::test]
async fn a_create_right_after_the_creators_room_ended_does_not_wait_for_the_poll() {
    let (bridge, fake) = start().await;
    let (player1, player2, kim, lee) = (
        player(&bridge, 1).await,
        player(&bridge, 2).await,
        player(&bridge, 3).await,
        player(&bridge, 4).await,
    );
    let first = open_room(&bridge, &player1, "198.51.100.1", 4).await;
    ember_bridge::poll_rooms(bridge.state()).await;
    report(&fake, &first, 1, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    // Still hosted: refused, after asking.
    let (status, body) = create_room(&bridge, &player1, "198.51.100.1", "Again", 4).await;
    assert_eq!(status, StatusCode::CONFLICT, "{body}");
    assert_eq!(reason(&body), "room_limit");
    // Its last member leaves and its host closes it; no poll runs.
    fake.lock()
        .unwrap()
        .rooms
        .retain(|room| room["room_id"] != first.as_str());
    let second = open_room(&bridge, &player1, "198.51.100.1", 4).await;
    assert_ne!(second, first);
    assert_eq!(fake.lock().unwrap().created.len(), 2);

    // The same for an address limit a room that has just ended was filling.
    let sams = open_room(&bridge, &player2, "198.51.100.2", 4).await;
    open_room(&bridge, &kim, "198.51.100.2", 4).await;
    let (status, body) = create_room(&bridge, &lee, "198.51.100.2", "Third", 4).await;
    assert_eq!(status, StatusCode::CONFLICT, "{body}");
    assert_eq!(reason(&body), "room_limit");
    fake.lock()
        .unwrap()
        .rooms
        .retain(|room| room["room_id"] != sams.as_str());
    open_room(&bridge, &lee, "198.51.100.2", 4).await;
    // Player 2's room is recorded closed, and Player 2 may open another.
    open_room(&bridge, &player2, "198.51.100.3", 4).await;
}

/// Creates refused for the room limit at the same time share one poll of
/// the supervisor instead of queueing one each, and a supervisor that does
/// not answer costs a refused create a bounded wait, not the full timeout.
#[tokio::test]
async fn refused_creates_share_one_poll_and_wait_a_bounded_time() {
    let (bridge, fake) = start().await;
    let player1 = player(&bridge, 1).await;
    open_room(&bridge, &player1, "198.51.100.1", 4).await;
    ember_bridge::poll_rooms(bridge.state()).await;
    let gate = Arc::new(Gate::default());
    fake.lock().unwrap().list_hold = Some(gate.clone());
    let before = fake.lock().unwrap().listed;
    let creates = async {
        tokio::join!(
            create_room(&bridge, &player1, "198.51.100.1", "One", 4),
            create_room(&bridge, &player1, "198.51.100.1", "Two", 4),
            create_room(&bridge, &player1, "198.51.100.1", "Three", 4),
            create_room(&bridge, &player1, "198.51.100.1", "Four", 4),
        )
    };
    let release = async {
        gate.arrived.notified().await;
        // Give the other refusals time to queue behind this poll.
        tokio::time::sleep(std::time::Duration::from_millis(300)).await;
        fake.lock().unwrap().list_hold = None;
        gate.release.notify_one();
    };
    let ((one, two, three, four), ()) = tokio::join!(creates, release);
    for (status, body) in [one, two, three, four] {
        assert_eq!(status, StatusCode::CONFLICT, "{body}");
        assert_eq!(reason(&body), "room_limit");
    }
    // One shared listing, and at most one more from the background poll.
    assert!(fake.lock().unwrap().listed - before <= 2);

    // A listing that never comes back: the refusal arrives after the bound.
    let stuck = Arc::new(Gate::default());
    fake.lock().unwrap().list_hold = Some(stuck.clone());
    let started = std::time::Instant::now();
    let (status, body) = create_room(&bridge, &player1, "198.51.100.1", "Late", 4).await;
    assert_eq!(status, StatusCode::CONFLICT, "{body}");
    assert_eq!(reason(&body), "room_limit");
    assert!(started.elapsed() < std::time::Duration::from_secs(12));
    fake.lock().unwrap().list_hold = None;
    stuck.release.notify_waiters();
}

#[tokio::test]
async fn the_address_limit_survives_a_bridge_restart() {
    let (mut bridge, fake) = start().await;
    let (player2, kim, lee) = (
        player(&bridge, 2).await,
        player(&bridge, 3).await,
        player(&bridge, 4).await,
    );
    open_room(&bridge, &player2, "198.51.100.2", 4).await;
    open_room(&bridge, &kim, "198.51.100.2", 4).await;

    // The supervisor keeps both rooms alive across the restart; the stored
    // address hashes must still match the same address afterwards.
    bridge.restart(secrets()).await;
    assert_eq!(fake.lock().unwrap().rooms.len(), 2);
    let (status, body) = create_room(&bridge, &lee, "198.51.100.2", "Third", 4).await;
    assert_eq!(status, StatusCode::CONFLICT, "{body}");
    assert_eq!(reason(&body), "room_limit");
    assert_eq!(fake.lock().unwrap().created.len(), 2);
    // Another address is still free.
    open_room(&bridge, &lee, "198.51.100.3", 4).await;
}

#[tokio::test]
async fn the_supervisors_refusals_reach_the_player_and_free_the_creator() {
    let (bridge, fake) = start().await;
    let player1 = player(&bridge, 1).await;
    for (refusal, status) in [
        ("unsupported_build", StatusCode::UNPROCESSABLE_ENTITY),
        ("room_limit", StatusCode::CONFLICT),
    ] {
        fake.lock().unwrap().refuse = Some(refusal);
        let (got, body) = create_room(&bridge, &player1, "198.51.100.1", "Room", 4).await;
        assert_eq!(got, status, "{body}");
        assert_eq!(reason(&body), refusal);
        // The room server's own limit is not the player's.
        assert_eq!(cause(&body), "");
    }
    fake.lock().unwrap().refuse = None;
    open_room(&bridge, &player1, "198.51.100.1", 4).await;
}

#[tokio::test]
async fn a_room_is_listed_once_it_has_a_member_and_fullest_last() {
    let (bridge, fake) = start().await;
    let (player1, player2, kim, lee) = (
        player(&bridge, 1).await,
        player(&bridge, 2).await,
        player(&bridge, 3).await,
        player(&bridge, 4).await,
    );
    let almost = open_room(&bridge, &player1, "198.51.100.1", 4).await;
    let quiet = open_room(&bridge, &player2, "198.51.100.2", 4).await;
    let big = open_room(&bridge, &kim, "198.51.100.3", 8).await;
    ember_bridge::poll_rooms(bridge.state()).await;
    assert!(listing(&bridge, &lee, "").await.is_empty());

    report(&fake, &almost, 3, 1, &[]);
    report(&fake, &quiet, 1, 0, &[]);
    report(&fake, &big, 1, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    let rooms = listing(&bridge, &lee, "").await;
    let order: Vec<_> = rooms.iter().map(|room| room.room_id.as_str()).collect();
    assert_eq!(order, [big.as_str(), quiet.as_str(), almost.as_str()]);
    assert_eq!(
        (rooms[2].members, rooms[2].tables_playing, rooms[2].capacity),
        (3, 1, 4)
    );
    assert_eq!(listing(&bridge, &lee, "?build_id=build-1").await.len(), 3);
    assert!(listing(&bridge, &lee, "?build_id=build-2").await.is_empty());

    // Everyone leaves: the room is no longer listed, though it is still open.
    report(&fake, &big, 0, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    assert_eq!(listing(&bridge, &lee, "").await.len(), 2);
}

#[tokio::test]
async fn a_ticket_verifies_with_the_published_key_and_admits_its_endpoint() {
    let (bridge, fake) = start().await;
    let (player1, player2) = (player(&bridge, 1).await, player(&bridge, 2).await);
    let room_id = open_room(&bridge, &player1, "198.51.100.1", 4).await;
    report(&fake, &room_id, 1, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;

    let (status, body) = ticket(&bridge, &player2, "198.51.100.2", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{body}");
    let admission: RoomAdmission = serde_json::from_value(body).unwrap();
    admission.check().unwrap();
    assert_eq!(admission.invitation, format!("sf4e3:{room_id}"));
    assert_eq!(admission.room.members, 1);

    let (_, keys) = bridge.get(player2.token(), "/v1/signing-keys").await;
    let key = PublicKey::from_b64u(keys["keys"][0]["x"].as_str().unwrap()).unwrap();
    let kid = keys["keys"][0]["kid"].as_str().unwrap();
    let verified = admission.ticket.verify(&key, kid).unwrap();
    let now = bridge.clock.now();
    assert_eq!(&verified.ember_id, player2.id());
    assert_eq!(verified.bridge_id, bridge.bridge_id);
    assert_eq!(verified.expires_at, verified.issued_at + TICKET_SECS);
    assert!(verified.admits(&room_id, ENDPOINT, now));
    assert!(!verified.admits(&room_id, &"c".repeat(64), now));
    assert!(!verified.admits(&"c".repeat(32), ENDPOINT, now));
    assert!(!verified.admits(&room_id, ENDPOINT, now + TICKET_SECS + 1));

    // The creator takes a ticket the same way.
    let (status, _) = ticket(&bridge, &player1, "198.51.100.1", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED);
}

#[tokio::test]
async fn only_the_creator_gets_a_ticket_before_the_room_has_a_member() {
    let (bridge, fake) = start().await;
    let (player1, player2) = (player(&bridge, 1).await, player(&bridge, 2).await);
    let room_id = open_room(&bridge, &player1, "198.51.100.1", 4).await;

    // The room is not public yet: another account is refused as if it were
    // not there, before and after a poll that reports no member.
    for _ in 0..2 {
        let (status, body) = ticket(&bridge, &player2, "198.51.100.2", &room_id, BUILD).await;
        assert_eq!(status, StatusCode::NOT_FOUND, "{body}");
        assert_eq!(reason(&body), "room_not_open");
        ember_bridge::poll_rooms(bridge.state()).await;
    }
    // The creator is admitted, as is anyone once the supervisor has reported a
    // member.
    let (status, body) = ticket(&bridge, &player1, "198.51.100.1", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{body}");
    report(&fake, &room_id, 1, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    let (status, body) = ticket(&bridge, &player2, "198.51.100.2", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{body}");

    // The room empties: it is not listed, but being first is over for good.
    report(&fake, &room_id, 0, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    assert!(listing(&bridge, &player2, "").await.is_empty());
    let (status, body) = ticket(&bridge, &player2, "198.51.100.2", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{body}");
    let (status, _) = ticket(&bridge, &player1, "198.51.100.1", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED);
    // A room that does not exist is still not found.
    let (_, body) = ticket(&bridge, &player2, "198.51.100.2", &"e".repeat(32), BUILD).await;
    assert_eq!(reason(&body), "room_not_found");
}

/// The supervisor keeps only the latest status, so a creator who came and went
/// between two polls must still count: the room stays empty for the listing
/// but is no longer creator-only.
#[tokio::test]
async fn a_member_who_came_and_went_between_polls_still_opens_the_room() {
    let (bridge, fake) = start().await;
    let (player1, player2) = (player(&bridge, 1).await, player(&bridge, 2).await);
    let room_id = open_room(&bridge, &player1, "198.51.100.1", 4).await;
    ember_bridge::poll_rooms(bridge.state()).await;
    let (status, body) = ticket(&bridge, &player2, "198.51.100.2", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::NOT_FOUND, "{body}");

    // Occupied, then empty again, before the bridge looks.
    report(&fake, &room_id, 1, 0, &[]);
    report(&fake, &room_id, 0, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    assert!(listing(&bridge, &player2, "").await.is_empty());
    let (status, body) = ticket(&bridge, &player2, "198.51.100.2", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{body}");
}

#[tokio::test]
async fn tickets_are_refused_for_the_wrong_build_a_full_room_and_a_banned_player() {
    let (bridge, fake) = start().await;
    let (player1, player2, kim) = (
        player(&bridge, 1).await,
        player(&bridge, 2).await,
        player(&bridge, 3).await,
    );
    let room_id = open_room(&bridge, &player1, "198.51.100.1", 2).await;
    report(&fake, &room_id, 1, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;

    let (status, body) = ticket(&bridge, &player2, "198.51.100.2", &room_id, "build-2").await;
    assert_eq!(status, StatusCode::UNPROCESSABLE_ENTITY, "{body}");
    assert_eq!(reason(&body), "unsupported_build");
    let (status, body) = ticket(&bridge, &player2, "198.51.100.2", &"e".repeat(32), BUILD).await;
    assert_eq!(status, StatusCode::NOT_FOUND, "{body}");
    assert_eq!(reason(&body), "room_not_found");

    // The host kicks Player 2; Kim still may join.
    report(&fake, &room_id, 1, 0, &[player2.id().as_str()]);
    ember_bridge::poll_rooms(bridge.state()).await;
    let (status, body) = ticket(&bridge, &player2, "198.51.100.2", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::FORBIDDEN, "{body}");
    assert_eq!(reason(&body), "banned");
    // The ban stays after the supervisor stops listing it.
    report(&fake, &room_id, 1, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    let (status, _) = ticket(&bridge, &player2, "198.51.100.2", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::FORBIDDEN);
    let (status, _) = ticket(&bridge, &kim, "198.51.100.3", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED);

    report(&fake, &room_id, 2, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    let (status, body) = ticket(&bridge, &kim, "198.51.100.3", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CONFLICT, "{body}");
    assert_eq!(reason(&body), "room_full");
}

#[tokio::test]
async fn a_room_the_supervisor_stops_reporting_closes() {
    let (bridge, fake) = start().await;
    let (player1, player2) = (player(&bridge, 1).await, player(&bridge, 2).await);
    let room_id = open_room(&bridge, &player1, "198.51.100.1", 4).await;
    report(&fake, &room_id, 1, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    assert_eq!(listing(&bridge, &player2, "").await.len(), 1);

    // An unreachable supervisor says nothing about the room.
    fake.lock().unwrap().down = true;
    bridge.clock.advance(2);
    ember_bridge::poll_rooms(bridge.state()).await;
    assert_eq!(listing(&bridge, &player2, "").await.len(), 1);
    let (status, _) = ticket(&bridge, &player2, "198.51.100.2", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED);

    {
        let mut hosting = fake.lock().unwrap();
        hosting.down = false;
        hosting.rooms.clear();
    }
    ember_bridge::poll_rooms(bridge.state()).await;
    assert!(listing(&bridge, &player2, "").await.is_empty());
    let (status, body) = ticket(&bridge, &player2, "198.51.100.2", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::NOT_FOUND, "{body}");
    assert_eq!(reason(&body), "room_not_found");
}

#[tokio::test]
async fn a_room_still_starting_is_not_closed_by_a_poll() {
    let (bridge, fake) = start().await;
    let player1 = player(&bridge, 1).await;
    let gate = Arc::new(Gate::default());
    fake.lock().unwrap().hold = Some(gate.clone());
    let creating = {
        let (client, url, token) = (
            bridge.client.clone(),
            bridge.url("/v1/rooms"),
            player1.token().to_owned(),
        );
        tokio::spawn(async move {
            client
                .post(url)
                .bearer_auth(token)
                .header("content-type", "application/json")
                .body(
                    json!({ "name": "Slow", "capacity": 4, "build_id": BUILD, "region": "aps1" })
                        .to_string(),
                )
                .send()
                .await
                .unwrap()
        })
    };
    gate.arrived.notified().await;
    bridge.clock.advance(2);
    ember_bridge::poll_rooms(bridge.state()).await;
    // A second room by the same creator is refused while the first starts.
    let (status, _) = create_room(&bridge, &player1, "198.51.100.1", "Other", 4).await;
    assert_eq!(status, StatusCode::CONFLICT);
    // A pending room is recorded with its creator's region and no host's, and
    // is not ticketed, not even to its creator.
    let pending: String = bridge
        .state()
        .db
        .read(|tx| {
            Ok(tx.query_row(
                "SELECT room_id FROM rooms WHERE creator_region = 'aps1' AND region IS NULL",
                [],
                |row| row.get(0),
            )?)
        })
        .await
        .unwrap();
    let (status, body) = ticket(&bridge, &player1, "198.51.100.1", &pending, BUILD).await;
    assert_eq!(status, StatusCode::NOT_FOUND, "{body}");
    assert_eq!(reason(&body), "room_not_found");
    gate.release.notify_one();
    let (status, room) = common::read(creating.await.unwrap()).await;
    assert_eq!(status, StatusCode::CREATED, "{room}");
    assert_eq!(room["region"], "aps1");
    let room_id = room["room_id"].as_str().unwrap();
    assert_eq!(room_id, pending);
    report(&fake, room_id, 1, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    assert_eq!(listing(&bridge, &player1, "").await.len(), 1);
}

#[tokio::test]
async fn a_room_published_while_the_list_is_in_flight_is_not_closed() {
    let (bridge, fake) = start().await;
    let player1 = player(&bridge, 1).await;
    let create_gate = Arc::new(Gate::default());
    fake.lock().unwrap().hold = Some(create_gate.clone());
    let creating = {
        let (client, url, token) = (
            bridge.client.clone(),
            bridge.url("/v1/rooms"),
            player1.token().to_owned(),
        );
        tokio::spawn(async move {
            client
                .post(url)
                .bearer_auth(token)
                .header("content-type", "application/json")
                .body(json!({ "name": "Slow", "capacity": 4, "build_id": BUILD }).to_string())
                .send()
                .await
                .unwrap()
        })
    };
    create_gate.arrived.notified().await;
    // The reservation is older than the poll that follows.
    bridge.clock.advance(2);
    let list_gate = Arc::new(Gate::default());
    fake.lock().unwrap().list_hold = Some(list_gate.clone());
    // The poll asks the supervisor, which answers as it stands: no rooms.
    // Then the creation finishes and the answer reaches the bridge.
    let finishing = async {
        list_gate.arrived.notified().await;
        create_gate.release.notify_one();
        let (status, room) = common::read(creating.await.unwrap()).await;
        assert_eq!(status, StatusCode::CREATED, "{room}");
        list_gate.release.notify_one();
        room["room_id"].as_str().unwrap().to_owned()
    };
    let (_, room_id) = tokio::join!(ember_bridge::poll_rooms(bridge.state()), finishing);

    // The report did not include the room, which is no evidence it ended.
    let (status, body) = ticket(&bridge, &player1, "198.51.100.1", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{body}");
    fake.lock().unwrap().list_hold = None;
    report(&fake, &room_id, 1, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    assert_eq!(listing(&bridge, &player1, "").await.len(), 1);
    let (status, _) = ticket(&bridge, &player1, "198.51.100.1", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED);
}

async fn stored_bans(bridge: &Bridge) -> i64 {
    bridge
        .state()
        .db
        .read(|tx| Ok(tx.query_row("SELECT COUNT(*) FROM room_bans", [], |row| row.get(0))?))
        .await
        .unwrap()
}

#[tokio::test]
async fn a_rooms_bans_up_to_the_cap_are_all_kept() {
    let (bridge, fake) = start().await;
    let (player1, player2) = (player(&bridge, 1).await, player(&bridge, 2).await);
    let room_id = open_room(&bridge, &player1, "198.51.100.1", 4).await;
    let banned: Vec<String> = (0..MAX_ROOM_BANS)
        .map(|index| {
            let mut seed = [0u8; 32];
            seed[..8].copy_from_slice(&(index as u64 + 100).to_le_bytes());
            SigningIdentity::from_seed(&Zeroizing::new(seed))
                .unwrap()
                .ember_id()
                .to_string()
        })
        .collect();
    // The last of the 512 is Player 2.
    let mut reported: Vec<&str> = banned.iter().map(String::as_str).collect();
    reported[MAX_ROOM_BANS - 1] = player2.id().as_str();
    report(&fake, &room_id, 1, 0, &reported);
    ember_bridge::poll_rooms(bridge.state()).await;
    assert_eq!(stored_bans(&bridge).await, MAX_ROOM_BANS as i64);
    let (status, body) = ticket(&bridge, &player2, "198.51.100.2", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::FORBIDDEN, "{body}");
    assert_eq!(reason(&body), "banned");
    // Reporting the same bans again, or none, forgets nothing.
    report(&fake, &room_id, 1, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    assert_eq!(stored_bans(&bridge).await, MAX_ROOM_BANS as i64);
    let (status, _) = ticket(&bridge, &player2, "198.51.100.2", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::FORBIDDEN);
}

#[tokio::test]
async fn ticket_requests_are_limited_per_address() {
    let (bridge, fake) = start().await;
    let (player1, player2) = (player(&bridge, 1).await, player(&bridge, 2).await);
    let room_id = open_room(&bridge, &player1, "198.51.100.1", 4).await;
    report(&fake, &room_id, 1, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    for _ in 0..30 {
        let (status, _) = ticket(&bridge, &player2, "203.0.113.7", &room_id, BUILD).await;
        assert_eq!(status, StatusCode::CREATED);
    }
    let (status, body) = ticket(&bridge, &player2, "203.0.113.7", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::TOO_MANY_REQUESTS, "{body}");
    // Another address, even for the same player, is counted apart.
    let (status, _) = ticket(&bridge, &player2, "203.0.113.8", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED);
}
