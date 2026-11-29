//! The door of public rooms and the cases it reads (docs/design/
//! MODERATION.md, "Sanctions" and "The door"), through the room routes: when
//! each kind of case holds and ends, what it leaves alone, and which rooms
//! have the door at all.
mod common;

use common::{
    Bridge, Player,
    moderation::{Desk, MODERATOR, OTHER_PLAYER, PLAYER, case, member, start, start_with},
    public_rooms::{self, create_room, open_room, reason, ticket},
    seed,
    supervisor::{BUILD, Supervisor, report},
};
use ember_bridge::config;
use ember_protocol::moderation::{
    CASES_PATH, ROOMS_PATH, STANDING_PATH, acknowledge_path, close_path, lift_path, player_path,
};
use reqwest::StatusCode;
use serde_json::{Value as Json, json};

/// A room `host` opened that has had a member, so anyone may ask for a
/// ticket to it.
async fn opened_room(bridge: &Bridge, supervisor: &Supervisor, host: &Player, ip: &str) -> String {
    let room_id = open_room(bridge, host, ip, 4).await;
    report(supervisor, &room_id, 1, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    room_id
}

/// The case number of a desk's answer to opening one.
fn number(opened: &Json) -> u64 {
    opened["case"].as_u64().unwrap()
}

// A timeout holds through its last second and ends exactly at its end, at
// both doors.
#[tokio::test]
async fn a_timeout_ends_exactly_at_its_end() {
    let (bridge, supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let player = member(&bridge, 4, OTHER_PLAYER).await;
    let room_id = opened_room(&bridge, &supervisor, &host, "198.51.100.3").await;
    bridge.clock.freeze();
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (status, opened) = desk
        .open_case(&bridge, case("timeout", player.id().as_str(), Some(60)))
        .await;
    assert_eq!(status, StatusCode::CREATED, "{opened}");

    bridge.clock.advance(59);
    let (status, refused) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(
        (status, reason(&refused)),
        (StatusCode::FORBIDDEN, "sanctioned")
    );
    let (status, refused) = ticket(&bridge, &player, "198.51.100.4", &room_id, BUILD).await;
    assert_eq!(
        (status, reason(&refused)),
        (StatusCode::FORBIDDEN, "sanctioned")
    );
    bridge.clock.advance(1);
    let (status, admitted) = ticket(&bridge, &player, "198.51.100.4", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{admitted}");
    let (status, made) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
}

// A ban without a length never ends by itself: neither the refusal nor the
// standing nor the file give it an end.
#[tokio::test]
async fn a_permanent_ban_says_no_end() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let player = member(&bridge, 4, PLAYER).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (_, opened) = desk
        .open_case(&bridge, case("ban", player.id().as_str(), None))
        .await;
    let (_, refused) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(refused["error"]["details"]["case"], number(&opened));
    assert_eq!(refused["error"]["details"].get("until"), None, "{refused}");
    let (_, standing) = bridge.get(player.token(), STANDING_PATH).await;
    assert_eq!(standing["barred"]["kind"], "ban");
    assert_eq!(standing["barred"].get("until"), None, "{standing}");
    let (_, file) = desk.get(&bridge, &player_path(player.id().as_str())).await;
    assert_eq!(file["cases"][0].get("until"), None, "{file}");
    assert_eq!(file["cases"][0]["in_force"], true);
}

// A warning holds the player at the ticket until they read it; reading it
// again answers the same, and only a warning of theirs in force can be read.
#[tokio::test]
async fn a_warning_holds_the_join_until_acknowledged() {
    let (bridge, supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let player = member(&bridge, 4, OTHER_PLAYER).await;
    let room_id = opened_room(&bridge, &supervisor, &host, "198.51.100.3").await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (_, warning) = desk
        .open_case(&bridge, case("warning", player.id().as_str(), None))
        .await;
    let warning = number(&warning);

    let (status, refused) = ticket(&bridge, &player, "198.51.100.4", &room_id, BUILD).await;
    assert_eq!(
        (status, reason(&refused)),
        (StatusCode::FORBIDDEN, "warning_pending")
    );
    assert_eq!(refused["error"]["details"]["case"], warning);
    let (status, _) = bridge
        .post(host.token(), &acknowledge_path(warning), json!({}))
        .await;
    assert_eq!(status, StatusCode::NOT_FOUND);
    for _ in 0..2 {
        let (status, _) = bridge
            .post(player.token(), &acknowledge_path(warning), json!({}))
            .await;
        assert_eq!(status, StatusCode::NO_CONTENT);
    }
    let (status, admitted) = ticket(&bridge, &player, "198.51.100.4", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{admitted}");

    let (_, lifted) = desk
        .open_case(&bridge, case("warning", player.id().as_str(), None))
        .await;
    let lifted = number(&lifted);
    let lifting = json!({ "reason": "Wrong player" });
    let (status, _) = desk.post(&bridge, &lift_path(lifted), lifting).await;
    assert_eq!(status, StatusCode::NO_CONTENT);
    let (status, _) = bridge
        .post(player.token(), &acknowledge_path(lifted), json!({}))
        .await;
    assert_eq!(status, StatusCode::NOT_FOUND);
}

// A warning that came to a new Ember ID with its Discord account is read
// there, and is read for the first Ember ID too.
#[tokio::test]
async fn a_warning_reached_through_discord_is_acknowledged_from_the_new_ember_id() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let first = member(&bridge, 3, PLAYER).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (_, warning) = desk
        .open_case(&bridge, case("warning", first.id().as_str(), None))
        .await;
    let warning = number(&warning);
    bridge
        .state()
        .db
        .write(|tx| {
            tx.execute("DELETE FROM discord_accounts WHERE user_id = ?1", [PLAYER])?;
            Ok(())
        })
        .await
        .unwrap();
    let second = member(&bridge, 4, PLAYER).await;
    let (_, standing) = bridge.get(second.token(), STANDING_PATH).await;
    assert_eq!(standing["warning"]["case"], warning, "{standing}");
    for _ in 0..2 {
        let (status, _) = bridge
            .post(second.token(), &acknowledge_path(warning), json!({}))
            .await;
        assert_eq!(status, StatusCode::NO_CONTENT);
    }
    let (_, standing) = bridge.get(first.token(), STANDING_PATH).await;
    assert_eq!(standing.get("warning"), None, "{standing}");
}

// A muted player joins rooms and names none.
#[tokio::test]
async fn a_mute_lets_a_player_join_but_not_create() {
    let (bridge, supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let player = member(&bridge, 4, OTHER_PLAYER).await;
    let room_id = opened_room(&bridge, &supervisor, &host, "198.51.100.3").await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (_, mute) = desk
        .open_case(&bridge, case("mute", player.id().as_str(), Some(3600)))
        .await;
    let (status, admitted) = ticket(&bridge, &player, "198.51.100.4", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{admitted}");
    let (status, refused) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(
        (status, reason(&refused)),
        (StatusCode::FORBIDDEN, "sanctioned")
    );
    let details = &refused["error"]["details"];
    assert_eq!(
        (&details["case"], &details["kind"]),
        (&mute["case"], &json!("mute"))
    );
    let until = details["until"].as_u64().unwrap();
    let now = bridge.clock.now();
    assert!((now + 3540..=now + 3600).contains(&until), "{refused}");
}

// A case reaches the door and nothing past it (phase 2): a banned player
// already seated keeps the seat, and nobody is told to remove them, but no
// room gives them a new ticket.
#[tokio::test]
async fn a_banned_player_gets_no_new_ticket_but_keeps_their_seat() {
    let (bridge, supervisor, _guild) = start().await;
    let moderator = member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let player = member(&bridge, 4, OTHER_PLAYER).await;
    let room_id = opened_room(&bridge, &supervisor, &host, "198.51.100.3").await;
    let other_room = opened_room(&bridge, &supervisor, &moderator, "198.51.100.1").await;
    let (status, _) = ticket(&bridge, &player, "198.51.100.4", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED);
    report(&supervisor, &room_id, 2, 1, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;

    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (status, _) = desk
        .open_case(&bridge, case("ban", player.id().as_str(), None))
        .await;
    assert_eq!(status, StatusCode::CREATED);
    for room in [&room_id, &other_room] {
        let (status, refused) = ticket(&bridge, &player, "198.51.100.4", room, BUILD).await;
        assert_eq!(
            (status, reason(&refused)),
            (StatusCode::FORBIDDEN, "sanctioned")
        );
    }
    ember_bridge::poll_rooms(bridge.state()).await;
    assert!(supervisor.lock().unwrap().deleted.is_empty());
    let (_, rooms) = desk.get(&bridge, ROOMS_PATH).await;
    let seated = rooms["rooms"]
        .as_array()
        .unwrap()
        .iter()
        .find(|room| room["room_id"] == room_id.as_str())
        .unwrap();
    assert_eq!(seated["members"], 2);
}

// A banned player's own room stays open, listed for everyone, until a
// moderator closes it.
#[tokio::test]
async fn a_banned_owners_room_stays_open() {
    let (bridge, supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let room_id = opened_room(&bridge, &supervisor, &host, "198.51.100.3").await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (status, _) = desk
        .open_case(&bridge, case("ban", host.id().as_str(), None))
        .await;
    assert_eq!(status, StatusCode::CREATED);
    ember_bridge::poll_rooms(bridge.state()).await;
    let public = bridge.client.get(bridge.url("/v1/rooms/public")).send();
    let (_, public) = common::read(public.await.unwrap()).await;
    assert_eq!(public["rooms"][0]["room_id"], room_id.as_str(), "{public}");
    let (_, rooms) = desk.get(&bridge, ROOMS_PATH).await;
    assert_eq!(rooms["rooms"][0]["room_id"], room_id.as_str());
    assert!(supervisor.lock().unwrap().deleted.is_empty());
    let (status, _) = desk
        .post(
            &bridge,
            &close_path(&room_id),
            json!({ "reason": "Banned owner" }),
        )
        .await;
    assert_eq!(status, StatusCode::NO_CONTENT);
}

// With the door off no case would take effect, so none opens and the desk is
// told; rooms still close.
#[tokio::test]
async fn with_the_door_off_no_case_opens_and_the_desk_hides_cases() {
    let (bridge, _supervisor, _guild) = start_with(|config| {
        config.rooms.as_mut().unwrap().door = None;
    })
    .await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let room_id = open_room(&bridge, &host, "198.51.100.3", 4).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (_, me) = desk.me(&bridge).await;
    assert_eq!(me["cases"], false);
    let (status, refused) = desk
        .open_case(&bridge, case("ban", host.id().as_str(), None))
        .await;
    assert_eq!(status, StatusCode::BAD_REQUEST, "{refused}");
    let (_, file) = desk.get(&bridge, &player_path(host.id().as_str())).await;
    assert_eq!(file["cases"], json!([]));
    let (status, _) = desk
        .post(
            &bridge,
            &close_path(&room_id),
            json!({ "reason": "Hateful room name" }),
        )
        .await;
    assert_eq!(status, StatusCode::NO_CONTENT);
    // Unkeyed, it is refused the same: the door comes first.
    let (status, _) = desk.post(&bridge, CASES_PATH, json!({})).await;
    assert_eq!(status, StatusCode::BAD_REQUEST);
}

/// A Discord account made at Unix second `at`: a snowflake's time is its top
/// bits, in milliseconds since 2015.
fn discord_made_at(at: u64) -> String {
    ((at * 1000 - 1_420_070_400_000) << 22).to_string()
}

// A Discord account is old enough from the second it turns the door's age,
// not one second before.
#[tokio::test]
async fn the_discord_age_ends_exactly_at_allowed_at() {
    let (bridge, _supervisor, _guild) = start().await;
    bridge.clock.freeze();
    let now = bridge.clock.now();
    let player = public_rooms::player(&bridge, 4).await;
    let allowed_at = now + 5;
    let made = discord_made_at(allowed_at - 7 * 86_400);
    seed::link_discord(bridge.state(), &made, player.id().as_str(), "player").await;
    bridge.clock.advance(4);
    let (status, refused) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(
        (status, reason(&refused)),
        (StatusCode::FORBIDDEN, "discord_too_new")
    );
    assert_eq!(refused["error"]["details"]["allowed_at"], allowed_at);
    bridge.clock.advance(1);
    let (status, made) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
}

// A connection's room is the connection's own: its linked player goes in
// without the code of conduct, a Discord account or a clear standing.
#[tokio::test]
async fn the_door_runs_only_for_public_rooms() {
    let (bridge, _supervisor, _guild) = start_with(|config| {
        for tenant in &mut config.tenants {
            for connection in &mut tenant.connections {
                if connection.id == "mock-a" {
                    connection.rooms = Some(config::ConnectionRooms { max_open: 3 });
                }
            }
        }
    })
    .await;
    let provider = bridge.provider("mock-a").await;
    let mut player = bridge.player(4);
    bridge.open_session(&mut player).await;
    let link = bridge.link(&provider, &player, "mock-a", "subject-4").await;
    seed::ban(bridge.state(), player.id().as_str()).await;
    let creator = json!({ "participant_id": link["participant_id"], "ember_id": player.id() });
    let (status, room) = bridge
        .post(
            &provider,
            "/v1/rooms",
            json!({ "name": "Fight Night", "capacity": 4, "build_id": BUILD, "creator": creator }),
        )
        .await;
    assert_eq!(status, StatusCode::CREATED, "{room}");
    let room_id = room["room"]["room_id"].as_str().unwrap();
    let (status, admitted) = ticket(&bridge, &player, "198.51.100.4", room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{admitted}");
    // The same player is held at a public room's door.
    let (status, refused) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(
        (status, reason(&refused)),
        (StatusCode::FORBIDDEN, "conduct_required")
    );
}
