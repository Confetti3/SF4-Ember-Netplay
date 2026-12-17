//! SFxT's local Steam room key through the room routes: where the bridge
//! offers it, refuses it elsewhere, and holds a fresh Ember ID back through a
//! prior ID's active ban without copying a case or changing signed tickets.
mod common;

use common::{
    Bridge, Player,
    moderation::{self, Desk, MODERATOR, case, member},
    public_rooms::{self, reason},
    steam::{door, proved},
    supervisor::{BUILD, ENDPOINT, Supervisor, enable, fake_supervisor, secrets},
};
use ember_bridge::config::{Accounts, PublicDoor};
use ember_protocol::{
    game::Game,
    moderation::lift_path,
    rooms::{RoomAdmission, STEAM_ROOM_FEATURE},
};
use reqwest::StatusCode;
use rusqlite::OptionalExtension;
use serde_json::{Value as Json, json};

fn key(letter: char) -> String {
    letter.to_string().repeat(64)
}

fn sfxt_room_body(key: Option<&str>) -> Json {
    let mut body = json!({
        "name": "Casuals",
        "capacity": 4,
        "build_id": BUILD,
        "game": "sfxt",
    });
    if let Some(key) = key {
        body["steam_room_key"] = json!(key);
    }
    body
}

async fn create_with_key(
    bridge: &Bridge,
    player: &Player,
    ip: &str,
    name: &str,
    key: &str,
) -> (StatusCode, Json) {
    let body = json!({
        "name": name,
        "capacity": 4,
        "build_id": BUILD,
        "game": "sfxt",
        "steam_room_key": key,
    });
    public_rooms::create_room_with(bridge, player, ip, body).await
}

async fn ticket_with_key(
    bridge: &Bridge,
    player: &Player,
    ip: &str,
    room_id: &str,
    key: &str,
) -> (StatusCode, Json) {
    let body = json!({
        "endpoint_id": ENDPOINT,
        "build_id": BUILD,
        "game": "sfxt",
        "steam_room_key": key,
    });
    public_rooms::send(
        bridge,
        reqwest::Method::POST,
        player.token(),
        ip,
        &format!("/v1/rooms/{room_id}/tickets"),
        Some(body),
    )
    .await
}

async fn features(bridge: &Bridge) -> Vec<String> {
    let (status, capabilities) = bridge.get("", "/v1/capabilities").await;
    assert_eq!(status, StatusCode::OK, "{capabilities}");
    serde_json::from_value(capabilities["features"].clone()).unwrap()
}

async fn mini_bridge(game: Game, public_door: Option<PublicDoor>, url: String) -> Bridge {
    Bridge::start_with(
        move |config| {
            enable(config, url);
            config.rooms.as_mut().unwrap().game = game;
            config.rooms.as_mut().unwrap().door = public_door;
        },
        secrets(),
    )
    .await
}

/// An SFxT bridge whose door takes an old Discord account or a proved Steam
/// account, with its moderator signed in and a desk.
async fn sfxt_moderated() -> (Bridge, Supervisor, Desk) {
    let (bridge, supervisor, _guild) = moderation::start_with(|config| {
        config.rooms.as_mut().unwrap().game = Game::Sfxt;
        door(config, Some(Accounts::SteamOrDiscord { min_age_days: 7 }));
    })
    .await;
    member(&bridge, 1, MODERATOR).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    (bridge, supervisor, desk)
}

async fn key_digest(bridge: &Bridge, ember_id: &str) -> Option<String> {
    let ember_id = ember_id.to_owned();
    bridge
        .state()
        .db
        .read(move |tx| {
            Ok(tx
                .query_row(
                    "SELECT key_digest FROM steam_room_keys WHERE ember_id = ?1",
                    [ember_id],
                    |row| row.get(0),
                )
                .optional()?)
        })
        .await
        .unwrap()
}

async fn count(bridge: &Bridge, query: &'static str, value: String) -> i64 {
    bridge
        .state()
        .db
        .read(move |tx| Ok(tx.query_row(query, [value], |row| row.get(0))?))
        .await
        .unwrap()
}

async fn key_row_count(bridge: &Bridge, ember_id: &str) -> i64 {
    count(
        bridge,
        "SELECT COUNT(*) FROM steam_room_keys WHERE ember_id = ?1",
        ember_id.to_owned(),
    )
    .await
}

/// Every stored key digest, however it was earned: the table holds one row
/// per Ember ID, replaced on each successful key.
async fn key_rows(bridge: &Bridge) -> i64 {
    bridge
        .state()
        .db
        .read(|tx| Ok(tx.query_row("SELECT COUNT(*) FROM steam_room_keys", [], |row| row.get(0))?))
        .await
        .unwrap()
}

async fn record_key(bridge: &Bridge, player: &Player, ip: &str, key: &str) -> String {
    let (status, made) = create_with_key(bridge, player, ip, "Prior room", key).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
    key_digest(bridge, player.id().as_str()).await.unwrap()
}

async fn open_case(b: &Bridge, desk: &Desk, kind: &str, who: &Player, secs: Option<u64>) -> u64 {
    let (status, opened) = desk.open_case(b, case(kind, who.id().as_str(), secs)).await;
    assert_eq!(status, StatusCode::CREATED, "{opened}");
    opened["case"].as_u64().unwrap()
}

async fn lift(bridge: &Bridge, desk: &Desk, case_number: u64) {
    let body = json!({ "reason": "Appeal accepted" });
    let (status, _) = desk.post(bridge, &lift_path(case_number), body).await;
    assert_eq!(status, StatusCode::NO_CONTENT);
}

async fn assert_digest(bridge: &Bridge, player: &Player, digest: &str) {
    let stored = key_digest(bridge, player.id().as_str()).await;
    assert_eq!(stored.as_deref(), Some(digest));
}

async fn sanction_count(bridge: &Bridge, player: &Player) -> i64 {
    count(
        bridge,
        "SELECT COUNT(*) FROM sanctions WHERE ember_id = ?1",
        player.id().as_str().to_owned(),
    )
    .await
}

async fn ember_subject_count(bridge: &Bridge, player: &Player) -> i64 {
    count(
        bridge,
        "SELECT COUNT(*) FROM sanction_subjects WHERE kind = 'ember' AND value = ?1",
        player.id().as_str().to_owned(),
    )
    .await
}

async fn assert_key_barred(
    bridge: &Bridge,
    (status, refused): (StatusCode, Json),
    fresh: &Player,
    digest: &str,
    redacted: &[&str],
) {
    assert_eq!(status, StatusCode::FORBIDDEN, "{refused}");
    assert_eq!(refused["error"]["details"], json!({ "reason": "door_refused" }));
    let text = refused.to_string();
    for secret in redacted {
        assert!(!text.contains(secret), "{refused}");
    }
    assert_eq!(key_digest(bridge, fresh.id().as_str()).await, None);
    assert_eq!(sanction_count(bridge, fresh).await, 0);
    assert_eq!(ember_subject_count(bridge, fresh).await, 0);
    assert_eq!(
        count(
            bridge,
            "SELECT COUNT(*) FROM sanction_subjects WHERE value = ?1",
            digest.to_owned(),
        )
        .await,
        0
    );
}

async fn assert_both_doors_barred(
    bridge: &Bridge,
    player: &Player,
    ip: &str,
    room_id: &str,
    key: &str,
    digest: &str,
    redacted: &[&str],
) {
    for reply in [
        create_with_key(bridge, player, ip, "Blocked", key).await,
        ticket_with_key(bridge, player, ip, room_id, key).await,
    ] {
        assert_key_barred(bridge, reply, player, digest, redacted).await;
    }
}

#[tokio::test]
async fn the_feature_is_advertised_only_on_an_sfxt_bridge_with_a_steam_door() {
    let (_fake, url) = fake_supervisor().await;
    for (name, game, public_door, listed) in [
        (
            "SFxT with Steam",
            Game::Sfxt,
            Some(PublicDoor::taking(Some(Accounts::Steam))),
            true,
        ),
        (
            "SFxT with no account",
            Game::Sfxt,
            Some(PublicDoor::taking(None)),
            false,
        ),
        ("SFxT with the door off", Game::Sfxt, None, false),
        (
            "USF4 with Steam",
            Game::Usf4,
            Some(PublicDoor::taking(Some(Accounts::Steam))),
            false,
        ),
    ] {
        let bridge = mini_bridge(game, public_door, url.clone()).await;
        assert_eq!(
            features(&bridge)
                .await
                .contains(&STEAM_ROOM_FEATURE.to_owned()),
            listed,
            "{name}"
        );
    }
    let without_rooms = Bridge::start().await;
    assert!(
        !features(&without_rooms)
            .await
            .contains(&STEAM_ROOM_FEATURE.to_owned())
    );
    let (discord, _supervisor, _guild) = moderation::start_with(|config| {
        config.rooms.as_mut().unwrap().game = Game::Sfxt;
    })
    .await;
    assert!(
        !features(&discord)
            .await
            .contains(&STEAM_ROOM_FEATURE.to_owned())
    );
    let (both, _supervisor, _guild) = moderation::start_with(|config| {
        config.rooms.as_mut().unwrap().game = Game::Sfxt;
        door(config, Some(Accounts::SteamOrDiscord { min_age_days: 7 }));
    })
    .await;
    assert!(
        features(&both)
            .await
            .contains(&STEAM_ROOM_FEATURE.to_owned())
    );
}

#[tokio::test]
async fn a_key_is_refused_on_another_configuration_door_or_game() {
    let key = key('a');
    let (_fake, url) = fake_supervisor().await;

    let open = mini_bridge(Game::Sfxt, None, url.clone()).await;
    let player = public_rooms::player(&open, 2).await;
    let (status, refused) =
        public_rooms::create_room_with(&open, &player, "198.51.100.32", sfxt_room_body(Some(&key)))
            .await;
    assert_eq!(status, StatusCode::BAD_REQUEST, "{refused}");
    assert!(
        refused["error"]["message"]
            .as_str()
            .unwrap_or("")
            .contains("steam_room_key"),
        "{refused}"
    );
    assert_eq!(key_digest(&open, player.id().as_str()).await, None);

    // Another configured game, even for an explicit SFxT room and ticket.
    let usf4 = mini_bridge(
        Game::Usf4,
        Some(PublicDoor::taking(Some(Accounts::Steam))),
        url.clone(),
    )
    .await;
    let player = public_rooms::player(&usf4, 3).await;
    proved(&usf4, &player, common::steam::SFXT_PLAYER).await;
    let (status, refused) =
        public_rooms::create_room_with(&usf4, &player, "198.51.100.33", sfxt_room_body(Some(&key)))
            .await;
    assert_eq!(status, StatusCode::BAD_REQUEST, "{refused}");
    assert_eq!(key_digest(&usf4, player.id().as_str()).await, None);
    let (status, made) =
        public_rooms::create_room_with(&usf4, &player, "198.51.100.33", sfxt_room_body(None)).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
    let room_id = made["room_id"].as_str().unwrap();
    let (status, refused) = ticket_with_key(&usf4, &player, "198.51.100.33", room_id, &key).await;
    assert_eq!(status, StatusCode::BAD_REQUEST, "{refused}");
    assert_eq!(key_digest(&usf4, player.id().as_str()).await, None);

    // A Discord-only door on an SFxT bridge still does not take a key.
    let (discord, _supervisor, _guild) = moderation::start_with(|config| {
        config.rooms.as_mut().unwrap().game = Game::Sfxt;
    })
    .await;
    let player = member(&discord, 3, "175928847299117034").await;
    let (status, refused) = public_rooms::create_room_with(
        &discord,
        &player,
        "198.51.100.34",
        sfxt_room_body(Some(&key)),
    )
    .await;
    assert_eq!(status, StatusCode::BAD_REQUEST, "{refused}");
    assert_eq!(key_digest(&discord, player.id().as_str()).await, None);
    let (status, made) =
        public_rooms::create_room_with(&discord, &player, "198.51.100.34", sfxt_room_body(None))
            .await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
    let room_id = made["room_id"].as_str().unwrap();
    let (status, refused) =
        ticket_with_key(&discord, &player, "198.51.100.34", room_id, &key).await;
    assert_eq!(status, StatusCode::BAD_REQUEST, "{refused}");
    assert_eq!(key_digest(&discord, player.id().as_str()).await, None);

    // On a bridge that offers the feature, a key still needs its explicit
    // SFxT game: another game, or no game, is refused before any door.
    let offering = mini_bridge(
        Game::Sfxt,
        Some(PublicDoor::taking(Some(Accounts::Steam))),
        url.clone(),
    )
    .await;
    let player = public_rooms::player(&offering, 4).await;
    for game in [Some("usf4"), None] {
        let mut body = json!({
            "name": "Casuals",
            "capacity": 4,
            "build_id": BUILD,
            "steam_room_key": key,
        });
        if let Some(game) = game {
            body["game"] = json!(game);
        }
        let (status, refused) =
            public_rooms::create_room_with(&offering, &player, "198.51.100.35", body).await;
        assert_eq!(status, StatusCode::BAD_REQUEST, "{game:?}: {refused}");
        let mut ticket = json!({
            "endpoint_id": ENDPOINT,
            "build_id": BUILD,
            "steam_room_key": key,
        });
        if let Some(game) = game {
            ticket["game"] = json!(game);
        }
        let (status, refused) = public_rooms::send(
            &offering,
            reqwest::Method::POST,
            player.token(),
            "198.51.100.35",
            "/v1/rooms/0123456789abcdef0123456789abcdef/tickets",
            Some(ticket),
        )
        .await;
        assert_eq!(status, StatusCode::BAD_REQUEST, "{game:?}: {refused}");
    }
    assert_eq!(key_digest(&offering, player.id().as_str()).await, None);
}

#[tokio::test]
async fn a_valid_key_stores_only_on_success_and_leaves_the_signed_ticket_unchanged() {
    let (fake, url) = fake_supervisor().await;
    let bridge = Bridge::start_with(
        |config| {
            enable(config, url);
            config.rooms.as_mut().unwrap().game = Game::Sfxt;
            door(config, Some(Accounts::Steam));
        },
        secrets(),
    )
    .await;
    let host = public_rooms::player(&bridge, 2).await;
    proved(&bridge, &host, common::steam::SFXT_PLAYER).await;
    let room_id = public_rooms::opened_room(&bridge, &fake, &host, "198.51.100.42").await;
    let joiner = public_rooms::player(&bridge, 3).await;
    // No Discord account or game ticket for the joiner. Listing a room and
    // entering it are separate: this session needs a fresh key to get in.
    let (status, refused) =
        public_rooms::ticket(&bridge, &joiner, "198.51.100.43", &room_id, BUILD).await;
    assert_eq!(
        (status, reason(&refused)),
        (StatusCode::FORBIDDEN, "steam_required")
    );
    let first_key = key('b');
    let (status, admitted) =
        ticket_with_key(&bridge, &joiner, "198.51.100.43", &room_id, &first_key).await;
    assert_eq!(status, StatusCode::CREATED, "{admitted}");
    let admission: RoomAdmission = serde_json::from_value(admitted.clone()).unwrap();
    admission.check().unwrap();
    assert_eq!(
        admission.ticket.ticket.ember_id.as_str(),
        joiner.id().as_str()
    );
    assert_eq!(admission.ticket.ticket.room_id, room_id);
    assert_eq!(admission.ticket.ticket.endpoint_id, ENDPOINT);
    assert!(
        admitted["ticket"]["signature"]
            .as_str()
            .is_some_and(|signature| !signature.is_empty())
    );
    assert!(!admitted.to_string().contains(&first_key));
    let first_digest = key_digest(&bridge, joiner.id().as_str())
        .await
        .expect("the successful ticket stored the key");
    assert_eq!(first_digest.len(), 64);
    assert_ne!(first_digest, first_key);
    assert_eq!(key_row_count(&bridge, joiner.id().as_str()).await, 1);

    let second_key = key('c');
    let (status, made) =
        create_with_key(&bridge, &joiner, "198.51.100.43", "Second", &second_key).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
    assert!(!made.to_string().contains(&second_key));
    let second_digest = key_digest(&bridge, joiner.id().as_str())
        .await
        .expect("the successful create replaced the digest");
    assert_ne!(first_digest, second_digest);
    assert_eq!(key_row_count(&bridge, joiner.id().as_str()).await, 1);

    // A create the room limit refuses does not replace the latest digest.
    let (status, refused) =
        create_with_key(&bridge, &joiner, "198.51.100.43", "Third", &first_key).await;
    assert_ne!(status, StatusCode::CREATED, "{refused}");
    assert_eq!(reason(&refused), "room_limit");
    let stored = key_digest(&bridge, joiner.id().as_str()).await;
    assert_eq!(stored.as_deref(), Some(second_digest.as_str()));

    let created: Vec<String> = fake
        .lock()
        .unwrap()
        .created
        .iter()
        .map(Json::to_string)
        .collect();
    assert!(
        created.iter().all(|body| !body.contains(&first_key)
            && !body.contains(&second_key)
            && !body.contains("steam_room_key")),
        "{created:?}"
    );
}

#[tokio::test]
async fn conduct_is_still_checked_before_the_key() {
    let (fake, url) = fake_supervisor().await;
    let bridge = mini_bridge(
        Game::Sfxt,
        Some(PublicDoor::taking(Some(Accounts::Steam))),
        url,
    )
    .await;
    let host = public_rooms::player(&bridge, 2).await;
    proved(&bridge, &host, common::steam::SFXT_PLAYER).await;
    let room_id = public_rooms::opened_room(&bridge, &fake, &host, "198.51.100.52").await;
    let mut player = bridge.player(3);
    bridge.open_session(&mut player).await;
    let key = key('d');
    let (status, refused) =
        create_with_key(&bridge, &player, "198.51.100.53", "Casuals", &key).await;
    assert_eq!(
        (status, reason(&refused)),
        (StatusCode::FORBIDDEN, "conduct_required")
    );
    assert_eq!(key_digest(&bridge, player.id().as_str()).await, None);
    let (status, refused) =
        ticket_with_key(&bridge, &player, "198.51.100.53", &room_id, &key).await;
    assert_eq!(
        (status, reason(&refused)),
        (StatusCode::FORBIDDEN, "conduct_required")
    );
    assert_eq!(key_digest(&bridge, player.id().as_str()).await, None);
}

#[tokio::test]
async fn a_prior_ids_timed_ban_holds_a_fresh_ember_id_until_it_expires() {
    let (bridge, _supervisor, desk) = sfxt_moderated().await;
    let prior = member(&bridge, 2, "175928847299117061").await;
    let fresh = member(&bridge, 3, "175928847299117062").await;
    let key = key('e');
    let digest = record_key(&bridge, &prior, "198.51.100.61", &key).await;
    bridge.clock.freeze();
    open_case(&bridge, &desk, "ban", &prior, Some(60)).await;

    let redacted = [prior.id().as_str()];
    assert_key_barred(
        &bridge,
        create_with_key(&bridge, &fresh, "198.51.100.62", "Attempt", &key).await,
        &fresh,
        &digest,
        &redacted,
    )
    .await;
    bridge.clock.advance(59);
    assert_key_barred(
        &bridge,
        create_with_key(&bridge, &fresh, "198.51.100.62", "Attempt", &key).await,
        &fresh,
        &digest,
        &redacted,
    )
    .await;
    bridge.clock.advance(1);
    let (status, made) = create_with_key(&bridge, &fresh, "198.51.100.62", "Attempt", &key).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
    assert_digest(&bridge, &fresh, &digest).await;
}

#[tokio::test]
async fn a_fresh_ember_id_sharing_a_banned_ids_key_is_refused_until_lifted() {
    let (bridge, supervisor, desk) = sfxt_moderated().await;
    let first_key = key('a');
    let second_key = key('b');
    let prior = member(&bridge, 2, "175928847299117071").await;
    let fresh = member(&bridge, 3, "175928847299117072").await;
    let third = member(&bridge, 4, "175928847299117073").await;
    let host = member(&bridge, 5, "175928847299117074").await;
    let room_id = public_rooms::opened_room(&bridge, &supervisor, &host, "198.51.100.74").await;

    let (status, made) =
        create_with_key(&bridge, &prior, "198.51.100.71", "Before ban", &first_key).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
    let first_digest = key_digest(&bridge, prior.id().as_str())
        .await
        .expect("the successful create stored the key");
    assert_eq!(first_digest.len(), 64);
    assert_ne!(first_digest, first_key);
    assert!(!made.to_string().contains(&first_key));
    let created: Vec<String> = supervisor
        .lock()
        .unwrap()
        .created
        .iter()
        .map(Json::to_string)
        .collect();
    assert!(
        created
            .iter()
            .all(|body| !body.contains(&first_key) && !body.contains("steam_room_key")),
        "{created:?}"
    );

    let case_number = open_case(&bridge, &desk, "ban", &prior, None).await;

    // The banned ID keeps its existing sanction and cannot record a new key.
    for (status, refused) in [
        create_with_key(&bridge, &prior, "198.51.100.71", "Blocked", &second_key).await,
        ticket_with_key(&bridge, &prior, "198.51.100.71", &room_id, &second_key).await,
    ] {
        assert_eq!(
            (status, reason(&refused)),
            (StatusCode::FORBIDDEN, "sanctioned"),
            "{refused}"
        );
    }
    // The digest column holds the keyed hash, never the raw key: the refused
    // attempts left exactly the one stored row, still the prior ID's digest.
    assert_digest(&bridge, &prior, &first_digest).await;
    assert_eq!(key_rows(&bridge).await, 1);

    // A fresh ID sharing the banned ID's key is refused generically, at
    // both doors, and nothing is stored for it.
    let rooms_before = supervisor.lock().unwrap().created.len();
    assert_key_barred(
        &bridge,
        create_with_key(&bridge, &fresh, "198.51.100.72", "Fresh room", &first_key).await,
        &fresh,
        &first_digest,
        &[prior.id().as_str()],
    )
    .await;
    assert_eq!(supervisor.lock().unwrap().created.len(), rooms_before);
    assert_key_barred(
        &bridge,
        ticket_with_key(&bridge, &fresh, "198.51.100.72", &room_id, &first_key).await,
        &fresh,
        &first_digest,
        &[prior.id().as_str()],
    )
    .await;

    // No case was copied or held through the key.
    assert_eq!(sanction_count(&bridge, &fresh).await, 0);
    assert_eq!(ember_subject_count(&bridge, &fresh).await, 0);

    // A banned player's failed attempt with an unused key does not poison it:
    // another fresh ID can use that key while the banned ID is still banned.
    let (status, made) =
        create_with_key(&bridge, &third, "198.51.100.73", "Third room", &second_key).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
    assert!(key_digest(&bridge, third.id().as_str()).await.is_some());

    // Discord still opens the door with no key, whatever another player's
    // key or sanction is.
    let discord = member(&bridge, 6, "175928847299117075").await;
    let (status, made) =
        public_rooms::create_room(&bridge, &discord, "198.51.100.75", "Discord entry", 4).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
    let (status, admitted) =
        public_rooms::ticket(&bridge, &discord, "198.51.100.75", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{admitted}");

    lift(&bridge, &desk, case_number).await;

    let (status, admitted) =
        ticket_with_key(&bridge, &fresh, "198.51.100.72", &room_id, &first_key).await;
    assert_eq!(status, StatusCode::CREATED, "{admitted}");
    let admission: RoomAdmission = serde_json::from_value(admitted).unwrap();
    admission.check().unwrap();
    assert_digest(&bridge, &fresh, &first_digest).await;
    let (status, made) =
        create_with_key(&bridge, &fresh, "198.51.100.72", "After lift", &first_key).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
    assert_digest(&bridge, &fresh, &first_digest).await;
}

#[tokio::test]
async fn a_connections_room_ignores_a_visitors_key() {
    let (bridge, supervisor, desk) = sfxt_moderated().await;
    let prior = member(&bridge, 2, "175928847299117081").await;
    let fresh = member(&bridge, 3, "175928847299117082").await;
    let host = member(&bridge, 4, "175928847299117083").await;
    let key = key('f');
    let (status, made) =
        create_with_key(&bridge, &prior, "198.51.100.81", "Keyed room", &key).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
    let room_id = public_rooms::opened_room(&bridge, &supervisor, &host, "198.51.100.83").await;
    let (status, opened) = desk
        .open_case(&bridge, case("ban", prior.id().as_str(), None))
        .await;
    assert_eq!(status, StatusCode::CREATED, "{opened}");

    let id = room_id.clone();
    bridge
        .state()
        .db
        .write(move |tx| {
            tx.execute(
                "UPDATE rooms SET connection_id = 'mock-a' WHERE room_id = ?1",
                [id],
            )?;
            Ok(())
        })
        .await
        .unwrap();
    let (status, admitted) =
        ticket_with_key(&bridge, &fresh, "198.51.100.82", &room_id, &key).await;
    assert_eq!(status, StatusCode::CREATED, "{admitted}");
    assert_eq!(key_digest(&bridge, fresh.id().as_str()).await, None);
}

#[tokio::test]
async fn a_non_offering_bridge_refuses_ticket_keys_eagerly_including_connection_rooms() {
    let (fake, url) = fake_supervisor().await;
    let open = mini_bridge(Game::Sfxt, None, url).await;
    let host = public_rooms::player(&open, 2).await;
    let visitor = public_rooms::player(&open, 3).await;
    let room_id = public_rooms::opened_room(&open, &fake, &host, "198.51.100.91").await;
    let id = room_id.clone();
    open.state()
        .db
        .write(move |tx| {
            tx.execute(
                "UPDATE rooms SET connection_id = 'mock-a' WHERE room_id = ?1",
                [id],
            )?;
            Ok(())
        })
        .await
        .unwrap();

    let key = key('1');
    for target in [room_id.as_str(), "0123456789abcdef0123456789abcdef"] {
        let (status, refused) =
            ticket_with_key(&open, &visitor, "198.51.100.92", target, &key).await;
        assert_eq!(status, StatusCode::BAD_REQUEST, "{target}: {refused}");
        assert!(
            refused["error"]["message"]
                .as_str()
                .unwrap_or("")
                .contains("steam_room_key"),
            "{target}: {refused}"
        );
    }
    assert_eq!(key_digest(&open, visitor.id().as_str()).await, None);

    // Without a key, the connection room still admits the visitor.
    let (status, admitted) =
        public_rooms::ticket(&open, &visitor, "198.51.100.92", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{admitted}");
    assert_eq!(key_digest(&open, visitor.id().as_str()).await, None);
}

#[tokio::test]
async fn a_prior_ids_active_timeout_holds_a_fresh_ember_id_until_expiry_or_lift() {
    let (bridge, supervisor, desk) = sfxt_moderated().await;
    let prior_exp = member(&bridge, 2, "175928847299117101").await;
    let fresh_exp = member(&bridge, 3, "175928847299117102").await;
    let prior_lift = member(&bridge, 4, "175928847299117103").await;
    let fresh_lift = member(&bridge, 5, "175928847299117104").await;
    let host = member(&bridge, 6, "175928847299117105").await;
    let room_id = public_rooms::opened_room(&bridge, &supervisor, &host, "198.51.100.105").await;

    let (key_exp, key_lift) = (key('2'), key('3'));
    let digest_exp = record_key(&bridge, &prior_exp, "198.51.100.101", &key_exp).await;
    let digest_lift = record_key(&bridge, &prior_lift, "198.51.100.103", &key_lift).await;

    bridge.clock.freeze();
    open_case(&bridge, &desk, "timeout", &prior_exp, Some(60)).await;
    let lift_case = open_case(&bridge, &desk, "timeout", &prior_lift, Some(300)).await;

    let exp_redacted = [prior_exp.id().as_str()];
    assert_both_doors_barred(
        &bridge,
        &fresh_exp,
        "198.51.100.102",
        &room_id,
        &key_exp,
        &digest_exp,
        &exp_redacted,
    )
    .await;
    bridge.clock.advance(59);
    let reply = create_with_key(&bridge, &fresh_exp, "198.51.100.102", "Held", &key_exp).await;
    assert_key_barred(&bridge, reply, &fresh_exp, &digest_exp, &exp_redacted).await;
    bridge.clock.advance(1);
    let (status, made) =
        create_with_key(&bridge, &fresh_exp, "198.51.100.102", "Open", &key_exp).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
    assert_digest(&bridge, &fresh_exp, &digest_exp).await;

    let reply = ticket_with_key(&bridge, &fresh_lift, "198.51.100.104", &room_id, &key_lift).await;
    let lift_redacted = [prior_lift.id().as_str()];
    assert_key_barred(&bridge, reply, &fresh_lift, &digest_lift, &lift_redacted).await;
    lift(&bridge, &desk, lift_case).await;
    let (status, admitted) =
        ticket_with_key(&bridge, &fresh_lift, "198.51.100.104", &room_id, &key_lift).await;
    assert_eq!(status, StatusCode::CREATED, "{admitted}");
    assert_digest(&bridge, &fresh_lift, &digest_lift).await;
}

#[tokio::test]
async fn a_prior_ids_carried_sanction_holds_a_fresh_ember_id_without_transfer() {
    let (bridge, supervisor, desk) = sfxt_moderated().await;
    let host = member(&bridge, 2, "175928847299117111").await;
    let room_id = public_rooms::opened_room(&bridge, &supervisor, &host, "198.51.100.111").await;

    // 1. Shared Steam subject (`sanction_subjects.kind = 'steam'`), opened on
    // another Ember ID, checked after conduct and cleared on lift.
    let prior_steam = public_rooms::player(&bridge, 3).await;
    let other_steam = public_rooms::player(&bridge, 4).await;
    let fresh_steam = public_rooms::player(&bridge, 5).await;
    proved(&bridge, &prior_steam, common::steam::SFXT_PLAYER).await;
    proved(&bridge, &other_steam, common::steam::SFXT_PLAYER).await;
    let key_steam = key('4');
    let digest_steam = record_key(&bridge, &prior_steam, "198.51.100.112", &key_steam).await;
    let steam_case = open_case(&bridge, &desk, "ban", &other_steam, None).await;
    assert_eq!(sanction_count(&bridge, &prior_steam).await, 0);
    let redacted = [prior_steam.id().as_str(), other_steam.id().as_str()];
    assert_both_doors_barred(
        &bridge,
        &fresh_steam,
        "198.51.100.113",
        &room_id,
        &key_steam,
        &digest_steam,
        &redacted,
    )
    .await;

    let mut unaccepted = bridge.player(6);
    bridge.open_session(&mut unaccepted).await;
    let (status, refused) =
        create_with_key(&bridge, &unaccepted, "198.51.100.114", "No coc", &key_steam).await;
    assert_eq!(
        (status, reason(&refused)),
        (StatusCode::FORBIDDEN, "conduct_required")
    );
    assert_eq!(key_digest(&bridge, unaccepted.id().as_str()).await, None);

    lift(&bridge, &desk, steam_case).await;
    let (status, admitted) = ticket_with_key(
        &bridge,
        &fresh_steam,
        "198.51.100.113",
        &room_id,
        &key_steam,
    )
    .await;
    assert_eq!(status, StatusCode::CREATED, "{admitted}");
    assert_digest(&bridge, &fresh_steam, &digest_steam).await;

    // 2. Carried via Discord subject (`sanction_subjects.kind = 'discord'`).
    let discord_id = "175928847299117119";
    let other_discord = member(&bridge, 10, discord_id).await;
    let prior_discord = public_rooms::player(&bridge, 11).await;
    let fresh_discord = public_rooms::player(&bridge, 12).await;
    let key_discord = key('6');
    let digest_discord = record_key(&bridge, &prior_discord, "198.51.100.117", &key_discord).await;
    open_case(&bridge, &desk, "ban", &other_discord, None).await;
    common::seed::move_discord(bridge.state(), discord_id, prior_discord.id().as_str()).await;
    let reply = ticket_with_key(
        &bridge,
        &fresh_discord,
        "198.51.100.118",
        &room_id,
        &key_discord,
    )
    .await;
    let redacted = [
        discord_id,
        prior_discord.id().as_str(),
        other_discord.id().as_str(),
    ];
    assert_key_barred(&bridge, reply, &fresh_discord, &digest_discord, &redacted).await;

    // 3. Carried onto the prior holder's `'ember'` subject via `moderation::carry`
    // (retained after switching Steam accounts), with a timeout cleared at expiry.
    let prior_c = public_rooms::player(&bridge, 7).await;
    let other_c = public_rooms::player(&bridge, 8).await;
    let fresh_c = public_rooms::player(&bridge, 9).await;
    let key_c = key('5');
    let digest_c = record_key(&bridge, &prior_c, "198.51.100.115", &key_c).await;
    proved(&bridge, &other_c, common::steam::PLAYER1).await;
    bridge.clock.freeze();
    open_case(&bridge, &desk, "timeout", &other_c, Some(60)).await;
    proved(&bridge, &prior_c, common::steam::PLAYER1).await;
    proved(&bridge, &prior_c, common::steam::PLAYER2).await;
    assert_eq!(sanction_count(&bridge, &prior_c).await, 0);
    assert_eq!(ember_subject_count(&bridge, &prior_c).await, 1);
    let redacted = [
        prior_c.id().as_str(),
        other_c.id().as_str(),
        common::steam::PLAYER1_STEAM,
    ];
    assert_both_doors_barred(
        &bridge,
        &fresh_c,
        "198.51.100.116",
        &room_id,
        &key_c,
        &digest_c,
        &redacted,
    )
    .await;

    bridge.clock.advance(60);
    let (status, made) =
        create_with_key(&bridge, &fresh_c, "198.51.100.116", "After expiry", &key_c).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
    assert_digest(&bridge, &fresh_c, &digest_c).await;
}

#[tokio::test]
async fn a_prior_ids_warning_or_mute_does_not_bar_a_fresh_ember_id() {
    let (bridge, supervisor, desk) = sfxt_moderated().await;
    let host = member(&bridge, 2, "175928847299117121").await;
    let prior = member(&bridge, 3, "175928847299117122").await;
    let fresh = public_rooms::player(&bridge, 4).await;
    let room_id = public_rooms::opened_room(&bridge, &supervisor, &host, "198.51.100.121").await;

    let key = key('7');
    record_key(&bridge, &prior, "198.51.100.122", &key).await;
    open_case(&bridge, &desk, "warning", &prior, None).await;
    open_case(&bridge, &desk, "mute", &prior, Some(300)).await;

    let (status, admitted) =
        ticket_with_key(&bridge, &fresh, "198.51.100.123", &room_id, &key).await;
    assert_eq!(status, StatusCode::CREATED, "{admitted}");
    let (status, made) =
        create_with_key(&bridge, &fresh, "198.51.100.123", "Fresh room", &key).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
    assert!(key_digest(&bridge, fresh.id().as_str()).await.is_some());
}
