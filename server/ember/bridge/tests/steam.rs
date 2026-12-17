//! Steam proof (docs/design/STEAM_PROOF.md) through the routes: the game's
//! proof taken or refused, the door it opens and for how long, the feature
//! listed only where a door takes it, and the account as moderators see it.
mod common;

use common::{
    Bridge,
    moderation::{self, MODERATOR, member},
    public_rooms::{self, create_room, create_room_with, reason},
    steam::{
        EXPIRES_AT, NOT_A_PLAYER, OTHER_APP, PLAYER1, PLAYER1_STEAM, PLAYER2, PLAYER2_STEAM,
        SFV_PLAYER, SFXT_PLAYER, bytes, door, prove, proved,
    },
    supervisor::{BUILD, enable, fake_supervisor, secrets},
};
use ember_bridge::config::Accounts;
use ember_protocol::{
    moderation::player_path,
    moderation_people::PLAYERS_PATH,
    steam::{FEATURE, PROOF_PATH, Proof, TICKET_REFUSED},
};
use reqwest::StatusCode;
use rusqlite::OptionalExtension;
use serde_json::json;

/// A bridge with public rooms whose door asks for the code of conduct, then
/// takes a Steam account alone when `steam`, else no account; it connects no
/// Discord.
async fn start(steam: bool) -> Bridge {
    let (_supervisor, url) = fake_supervisor().await;
    Bridge::start_with(
        |config| {
            enable(config, url);
            door(config, steam.then_some(Accounts::Steam));
        },
        secrets(),
    )
    .await
}

async fn features(bridge: &Bridge) -> Vec<String> {
    let (_, capabilities) = bridge.get("", "/v1/capabilities").await;
    serde_json::from_value(capabilities["features"].clone()).unwrap()
}

async fn stored(bridge: &Bridge, ember_id: &str) -> Option<(String, u32, u64)> {
    let ember_id = ember_id.to_owned();
    bridge
        .state()
        .db
        .read(move |tx| {
            Ok(tx
                .query_row(
                    "SELECT steam_id, app, expires_at FROM steam_accounts WHERE ember_id = ?1",
                    [ember_id],
                    |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?)),
                )
                .optional()?)
        })
        .await
        .unwrap()
}

// A ticket for the game opens a door that takes Steam alone; the bridge keeps
// the account it names, its app and its expiry, and a later proof replaces it.
#[tokio::test]
async fn a_proof_is_taken_and_opens_the_door() {
    let bridge = start(true).await;
    let player = public_rooms::player(&bridge, 4).await;
    let (status, refused) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(
        (status, reason(&refused)),
        (StatusCode::FORBIDDEN, "steam_required")
    );
    let (status, account) = prove(&bridge, &player, &bytes(PLAYER1)).await;
    assert_eq!(status, StatusCode::OK, "{account}");
    assert_eq!(
        account,
        json!({ "steam_id": PLAYER1_STEAM, "expires_at": EXPIRES_AT })
    );
    let ember_id = player.id().as_str().to_owned();
    assert_eq!(
        stored(&bridge, &ember_id).await,
        Some((PLAYER1_STEAM.to_owned(), 45760, EXPIRES_AT))
    );
    let (status, made) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");

    proved(&bridge, &player, PLAYER2).await;
    assert_eq!(stored(&bridge, &ember_id).await.unwrap().0, PLAYER2_STEAM);
}

// A ticket names its own game's app and opens only that game's rooms: an SFV
// proof is no way into a USF4 room, and USF4's none into an SFV one.
#[tokio::test]
async fn a_proof_opens_the_rooms_of_its_own_game_only() {
    let bridge = start(true).await;
    let sfv_player = public_rooms::player(&bridge, 5).await;
    let usf4_player = public_rooms::player(&bridge, 6).await;
    proved(&bridge, &sfv_player, SFV_PLAYER).await;
    proved(&bridge, &usf4_player, PLAYER1).await;
    let ember_id = sfv_player.id().as_str().to_owned();
    assert_eq!(stored(&bridge, &ember_id).await.unwrap().1, 310_950);
    let room =
        |game: &str| json!({ "name": "Casuals", "capacity": 4, "build_id": BUILD, "game": game });
    for (player, game, ip) in [
        (&sfv_player, "usf4", "198.51.100.5"),
        (&usf4_player, "sfv", "198.51.100.6"),
    ] {
        let (status, refused) = create_room_with(&bridge, player, ip, room(game)).await;
        assert_eq!(
            (status, reason(&refused)),
            (StatusCode::FORBIDDEN, "steam_required"),
            "{game}"
        );
    }
    // Their own game's door is open: whatever else stops the create, it is not the door.
    for (player, game, ip) in [
        (&sfv_player, "sfv", "198.51.100.5"),
        (&usf4_player, "usf4", "198.51.100.6"),
    ] {
        let (_, answer) = create_room_with(&bridge, player, ip, room(game)).await;
        assert_ne!(
            answer["error"]["details"]["reason"], "steam_required",
            "{game}"
        );
    }
}

#[tokio::test]
async fn sfxt_public_rooms_take_steam_proof_without_connecting_discord() {
    let (bridge, _supervisor, _guild) = moderation::start_with(|config| {
        config.rooms.as_mut().unwrap().game = ember_protocol::game::Game::Sfxt;
        door(config, Some(Accounts::SteamOrDiscord { min_age_days: 7 }));
    })
    .await;
    assert!(features(&bridge).await.contains(&FEATURE.to_owned()));
    let player = public_rooms::player(&bridge, 6).await;
    let room = json!({ "name": "Casuals", "capacity": 4, "build_id": BUILD, "game": "sfxt" });
    let ip = "198.51.100.6";
    proved(&bridge, &player, SFV_PLAYER).await;
    let (status, refused) = create_room_with(&bridge, &player, ip, room.clone()).await;
    assert_eq!(
        (status, reason(&refused)),
        (StatusCode::FORBIDDEN, "account_required")
    );
    proved(&bridge, &player, SFXT_PLAYER).await;
    assert_eq!(
        stored(&bridge, player.id().as_str()).await.unwrap().1,
        209_120
    );
    let (status, made) = create_room_with(&bridge, &player, ip, room).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
}

// Each ticket the bridge does not take is refused alike, saying only that,
// and keeps nothing; a body that is no proof, and no session, are refused
// before the ticket is read.
#[tokio::test]
async fn every_refused_ticket_says_only_that() {
    let bridge = start(true).await;
    let player = public_rooms::player(&bridge, 4).await;
    let mut unsigned = bytes(PLAYER1);
    let last = unsigned.len() - 1;
    unsigned[last] ^= 1;
    for ticket in [
        bytes(OTHER_APP),
        bytes(NOT_A_PLAYER),
        unsigned,
        bytes(PLAYER1)[..60].to_vec(),
        vec![7; 8193],
    ] {
        let (status, refused) = prove(&bridge, &player, &ticket).await;
        assert_eq!(status, StatusCode::BAD_REQUEST, "{refused}");
        assert_eq!(reason(&refused), TICKET_REFUSED);
        assert_eq!(
            refused["error"]["details"],
            json!({ "reason": TICKET_REFUSED })
        );
    }
    // Not base64url, and a ticket the bridge takes written with padding.
    let padded = format!("{}==", Proof::of(&bytes(PLAYER1)).ticket);
    for text in ["not base64!", padded.as_str()] {
        let (status, refused) = bridge
            .post(player.token(), PROOF_PATH, json!({ "ticket": text }))
            .await;
        assert_eq!(
            (status, reason(&refused)),
            (StatusCode::BAD_REQUEST, TICKET_REFUSED),
            "{text}"
        );
    }
    let (status, _) = bridge
        .post(
            player.token(),
            PROOF_PATH,
            json!({ "ticket": "AA", "game": "usf4" }),
        )
        .await;
    assert_eq!(status, StatusCode::BAD_REQUEST);
    let (status, _) = bridge.post("", PROOF_PATH, json!({ "ticket": "AA" })).await;
    assert_eq!(status, StatusCode::UNAUTHORIZED);
    assert_eq!(stored(&bridge, player.id().as_str()).await, None);
}

// A proof opens the door until the second its ticket lapses; the lapsed
// ticket is then refused, and the account stays the player's for moderators.
#[tokio::test]
async fn a_lapsed_proof_opens_nothing() {
    let bridge = start(true).await;
    let mut player = public_rooms::player(&bridge, 4).await;
    proved(&bridge, &player, PLAYER1).await;
    bridge.clock.freeze();
    bridge
        .clock
        .advance(EXPIRES_AT as i64 - 1 - bridge.clock.now() as i64);
    // The session has long ended by then.
    bridge.open_session(&mut player).await;
    let (status, made) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
    bridge.clock.advance(1);
    let (status, refused) = create_room(&bridge, &player, "198.51.100.4", "Later", 4).await;
    assert_eq!(
        (status, reason(&refused)),
        (StatusCode::FORBIDDEN, "steam_required")
    );
    let (status, refused) = prove(&bridge, &player, &bytes(PLAYER1)).await;
    assert_eq!(
        (status, reason(&refused)),
        (StatusCode::BAD_REQUEST, TICKET_REFUSED)
    );
    assert_eq!(
        stored(&bridge, player.id().as_str()).await.unwrap().0,
        PLAYER1_STEAM
    );
}

// A player sends ten proofs an hour, refused ones included.
#[tokio::test]
async fn a_player_sends_ten_proofs_an_hour() {
    let bridge = start(true).await;
    let player = public_rooms::player(&bridge, 4).await;
    let other = public_rooms::player(&bridge, 5).await;
    for at in 0..10 {
        let ticket = if at % 2 == 0 { PLAYER1 } else { OTHER_APP };
        let (status, _) = prove(&bridge, &player, &bytes(ticket)).await;
        assert_ne!(status, StatusCode::TOO_MANY_REQUESTS, "{at}");
    }
    let (status, _) = prove(&bridge, &player, &bytes(PLAYER1)).await;
    assert_eq!(status, StatusCode::TOO_MANY_REQUESTS);
    proved(&bridge, &other, PLAYER1).await;
}

// `steam.proof` is listed, and proofs taken, only where the door takes a
// Steam account: not with the door off, nor with `steam: false`.
#[tokio::test]
async fn the_feature_is_listed_only_where_the_door_takes_steam() {
    let (_supervisor, url) = fake_supervisor().await;
    let open = Bridge::start_with(
        |config| {
            enable(config, url);
            config.rooms.as_mut().unwrap().door = None;
        },
        secrets(),
    )
    .await;
    for (bridge, listed) in [
        (&open, false),
        (&start(false).await, false),
        (&start(true).await, true),
    ] {
        assert_eq!(features(bridge).await.contains(&FEATURE.to_owned()), listed);
        let player = public_rooms::player(bridge, 4).await;
        let (status, answer) = prove(bridge, &player, &bytes(PLAYER1)).await;
        let expected = if listed {
            StatusCode::OK
        } else {
            StatusCode::NOT_FOUND
        };
        assert_eq!(status, expected, "{answer}");
    }
    // The default door, `{}`, takes a Steam account or a Discord account.
    let (bridge, _supervisor, _guild) = moderation::start_with(|config| {
        door(config, Some(Accounts::SteamOrDiscord { min_age_days: 7 }))
    })
    .await;
    assert!(features(&bridge).await.contains(&FEATURE.to_owned()));
    let player = public_rooms::player(&bridge, 4).await;
    let (status, refused) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(
        (status, reason(&refused)),
        (StatusCode::FORBIDDEN, "account_required")
    );
    proved(&bridge, &player, PLAYER2).await;
    let (status, made) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
}

// Moderators find every Ember ID that proved a Steam account by its whole
// Steam ID, and see the account in the lists and on the file; a ban on one
// holds the other at the door.
#[tokio::test]
async fn moderators_find_a_player_by_steam_id() {
    let (bridge, _supervisor, _guild) = moderation::start_with(|config| {
        door(config, Some(Accounts::SteamOrDiscord { min_age_days: 7 }))
    })
    .await;
    let moderator = member(&bridge, 1, MODERATOR).await;
    let first = public_rooms::player(&bridge, 4).await;
    let second = public_rooms::player(&bridge, 5).await;
    for player in [&first, &second] {
        proved(&bridge, player, PLAYER1).await;
    }
    let (status, found) = bridge
        .get(
            moderator.token(),
            &format!("{PLAYERS_PATH}?q={PLAYER1_STEAM}"),
        )
        .await;
    assert_eq!(status, StatusCode::OK, "{found}");
    let mut ember_ids: Vec<&str> = found["players"]
        .as_array()
        .unwrap()
        .iter()
        .map(|person| {
            assert_eq!(person["steam"], PLAYER1_STEAM, "{person}");
            person["ember_id"].as_str().unwrap()
        })
        .collect();
    ember_ids.sort_unstable();
    let mut expected = [first.id().as_str(), second.id().as_str()];
    expected.sort_unstable();
    assert_eq!(ember_ids, expected);
    // Only the whole ID finds them.
    let (_, found) = bridge
        .get(
            moderator.token(),
            &format!("{PLAYERS_PATH}?q={}", &PLAYER1_STEAM[..16]),
        )
        .await;
    assert_eq!(found["players"], json!([]));

    let (_, file) = bridge
        .get(moderator.token(), &player_path(first.id().as_str()))
        .await;
    assert_eq!(file["steam"], PLAYER1_STEAM, "{file}");
    assert_eq!(file.get("discord"), None, "{file}");

    let desk = moderation::Desk::on_mod(&bridge, MODERATOR).await;
    let (status, _) = desk
        .open_case(&bridge, moderation::case("ban", first.id().as_str(), None))
        .await;
    assert_eq!(status, StatusCode::CREATED);
    let (status, refused) = create_room(&bridge, &second, "198.51.100.5", "Casuals", 4).await;
    assert_eq!(
        (status, reason(&refused)),
        (StatusCode::FORBIDDEN, "sanctioned")
    );
}
