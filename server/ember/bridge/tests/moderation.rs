//! Moderation (docs/design/MODERATION.md): moderators, known by a Discord
//! role, close public rooms and open cases from the web desk opened from
//! Ember, and a case keeps its player out of public rooms. The door of public
//! rooms asks for the code of conduct and, where the bridge connects
//! Discord, a Discord account.
mod common;

use common::{
    moderation::{
        Desk, MODERATOR, OTHER_MODERATOR, PLAYER, member, sign_in_on_mod, start, start_with,
    },
    public_rooms::{self, create_room, open_room, reason},
    read, seed,
    supervisor::{report, report_details},
};
use ember_protocol::moderation::{
    CASES_PATH, CONDUCT_PATH, CONDUCT_VERSION, ROOMS_PATH, STANDING_PATH, close_path, lift_path,
    player_path,
};
use reqwest::StatusCode;
use serde_json::json;

// A moderator signs in with Discord on the moderators' page and closes a
// room from there; anyone else's Discord sign-in is turned away, and a
// change without the session's CSRF token is refused.
#[tokio::test]
async fn a_moderator_signs_in_with_discord_on_the_moderators_page() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let room_id = open_room(&bridge, &host, "198.51.100.3", 4).await;
    assert_eq!(sign_in_on_mod(&bridge, PLAYER).await, None);

    let session = sign_in_on_mod(&bridge, MODERATOR).await.unwrap();
    let (desk, me) = Desk::of(&bridge, session).await;
    assert_eq!(me["moderator"], true);
    assert_eq!(me["moderation_changes"], true);
    assert_eq!(me["from_game"], false);
    let closing = json!({ "reason": "Hateful room name" });
    let forged = Desk {
        cookie: desk.cookie.clone(),
        csrf: "forged".into(),
    };
    let (status, _) = forged
        .post(&bridge, &close_path(&room_id), closing.clone())
        .await;
    assert_eq!(status, StatusCode::FORBIDDEN);
    let (status, closed) = desk.post(&bridge, &close_path(&room_id), closing).await;
    assert_eq!(status, StatusCode::NO_CONTENT, "{closed}");
}

#[tokio::test]
async fn a_moderator_closes_a_room_and_keeps_its_host_out_until_the_case_is_lifted() {
    let (bridge, _supervisor, _guild) = start().await;
    let moderator = member(&bridge, 1, MODERATOR).await;
    let other_moderator = member(&bridge, 2, OTHER_MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let room_id = open_room(&bridge, &host, "198.51.100.3", 4).await;
    let host_id = host.id().as_str().to_owned();

    // Someone without the role sees nothing, with the game or the desk.
    let (status, _) = bridge.get(host.token(), ROOMS_PATH).await;
    assert_eq!(status, StatusCode::FORBIDDEN);
    let (status, _) = Desk::open(&bridge, &host)
        .await
        .get(&bridge, ROOMS_PATH)
        .await;
    assert_eq!(status, StatusCode::FORBIDDEN);

    // A moderator reads with the game, and changes only from the desk.
    let (status, rooms) = bridge.get(moderator.token(), ROOMS_PATH).await;
    assert_eq!(status, StatusCode::OK, "{rooms}");
    assert_eq!(rooms["rooms"][0]["room_id"], room_id.as_str());
    assert_eq!(rooms["rooms"][0]["creator"], host_id.as_str());
    let closing = json!({ "reason": "Hateful room name" });
    let (status, _) = bridge
        .post(moderator.token(), &close_path(&room_id), closing.clone())
        .await;
    assert_eq!(status, StatusCode::FORBIDDEN);
    let desk = Desk::open(&bridge, &moderator).await;
    let (status, closed) = desk.post(&bridge, &close_path(&room_id), closing).await;
    assert_eq!(status, StatusCode::NO_CONTENT, "{closed}");
    let (_, rooms) = desk.get(&bridge, ROOMS_PATH).await;
    assert_eq!(rooms["rooms"], json!([]));

    // A timeout keeps the host out, on their own standing too.
    let timeout = json!({ "kind": "timeout", "ember_id": host_id, "reason_code": "name",
                          "reason": "Hateful room name", "room_id": room_id,
                          "duration_secs": 86_400 });
    let (status, opened) = desk.open_case(&bridge, timeout).await;
    assert_eq!(status, StatusCode::CREATED, "{opened}");
    let case = opened["case"].as_u64().unwrap();
    let (status, refused) = create_room(&bridge, &host, "198.51.100.3", "Again", 4).await;
    assert_eq!(status, StatusCode::FORBIDDEN, "{refused}");
    assert_eq!(reason(&refused), "sanctioned");
    assert_eq!(refused["error"]["details"]["case"], case);
    assert_eq!(refused["error"]["details"]["message"], "Hateful room name");
    let (_, standing) = bridge.get(host.token(), STANDING_PATH).await;
    assert_eq!(standing["barred"]["case"], case);

    // Moderators open no case on each other.
    let on_moderator = json!({ "kind": "warning", "ember_id": other_moderator.id().as_str(),
                               "reason_code": "other", "reason": "Test" });
    let (status, _) = desk.open_case(&bridge, on_moderator).await;
    assert_eq!(status, StatusCode::FORBIDDEN);

    // The file shows who opened the case; lifting it lets the host back in.
    let (_, file) = desk.get(&bridge, &player_path(&host_id)).await;
    assert_eq!(file["discord"], PLAYER);
    assert_eq!(file["cases"][0]["issued_by"], MODERATOR);
    let lifting = json!({ "reason": "Renamed and apologised" });
    let (status, _) = desk.post(&bridge, &lift_path(case), lifting).await;
    assert_eq!(status, StatusCode::NO_CONTENT);
    let (status, _) = create_room(&bridge, &host, "198.51.100.3", "Again", 4).await;
    assert_eq!(status, StatusCode::CREATED);
}

#[tokio::test]
async fn the_door_asks_for_the_code_of_conduct_then_a_discord_account() {
    let (bridge, _supervisor, _guild) = start().await;
    let mut player = bridge.player(4);
    bridge.open_session(&mut player).await;
    let (status, refused) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(status, StatusCode::FORBIDDEN, "{refused}");
    assert_eq!(reason(&refused), "conduct_required");
    assert_eq!(refused["error"]["details"]["version"], CONDUCT_VERSION);

    let outdated = json!({ "version": CONDUCT_VERSION + 1 });
    let (status, _) = bridge.post(player.token(), CONDUCT_PATH, outdated).await;
    assert_eq!(status, StatusCode::BAD_REQUEST);
    public_rooms::accept_conduct(&bridge, &player).await;
    let (_, standing) = bridge.get(player.token(), STANDING_PATH).await;
    assert_eq!(standing, json!({ "conduct": CONDUCT_VERSION }));
    let (_, refused) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(reason(&refused), "discord_required");

    seed::link_discord(bridge.state(), PLAYER, player.id().as_str(), "player").await;
    let (status, made) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
}

#[tokio::test]
async fn a_room_named_with_a_refused_word_is_refused() {
    let (bridge, supervisor, _guild) = start().await;
    let host = member(&bridge, 3, PLAYER).await;
    let (status, refused) = create_room(&bridge, &host, "198.51.100.3", "shithead", 4).await;
    assert_eq!(status, StatusCode::BAD_REQUEST, "{refused}");
    assert_eq!(reason(&refused), "name_refused");
    assert!(supervisor.lock().unwrap().created.is_empty());
}

// A rename the room host reports is held to the rule the name met at create:
// a refused one keeps the name the room had, a clean one is taken.
#[tokio::test]
async fn a_room_renamed_to_a_refused_word_keeps_its_name() {
    let (bridge, supervisor, _guild) = start().await;
    let moderator = member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let (status, made) = create_room(&bridge, &host, "198.51.100.3", "Casuals", 4).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
    let room_id = made["room_id"].as_str().unwrap().to_owned();
    report(&supervisor, &room_id, 1, 0, &[]);
    let names = || async {
        let public = bridge.client.get(bridge.url("/v1/rooms/public")).send();
        let (_, public) = read(public.await.unwrap()).await;
        let (_, moderated) = bridge.get(moderator.token(), ROOMS_PATH).await;
        (
            public["rooms"][0]["name"].clone(),
            moderated["rooms"][0]["name"].clone(),
        )
    };
    for refused in ["shithead", "Casuals sh1thead"] {
        report_details(&supervisor, &room_id, json!({ "name": refused }));
        ember_bridge::poll_rooms(bridge.state()).await;
        assert_eq!(
            names().await,
            (json!("Casuals"), json!("Casuals")),
            "{refused}"
        );
    }
    report_details(&supervisor, &room_id, json!({ "name": "Late casuals" }));
    ember_bridge::poll_rooms(bridge.state()).await;
    assert_eq!(
        names().await,
        (json!("Late casuals"), json!("Late casuals"))
    );
}

// A player banned before they held the role keeps the ban when they sign in
// as a moderator: only another moderator lifts it.
#[tokio::test]
async fn a_moderator_cannot_lift_their_own_case() {
    let (bridge, _supervisor, _guild) = start().await;
    let moderator = member(&bridge, 1, MODERATOR).await;
    member(&bridge, 2, OTHER_MODERATOR).await;
    let own_id = moderator.id().as_str().to_owned();
    seed::ban(bridge.state(), &own_id).await;
    let lifting = json!({ "reason": "Not me" });

    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (_, file) = desk.get(&bridge, &player_path(&own_id)).await;
    let case = file["cases"][0]["case"].as_u64().unwrap();
    let (status, refused) = desk.post(&bridge, &lift_path(case), lifting.clone()).await;
    assert_eq!(status, StatusCode::FORBIDDEN, "{refused}");
    let (_, file) = desk.get(&bridge, &player_path(&own_id)).await;
    assert_eq!(file["cases"][0]["in_force"], true);
    assert_eq!(file["standing"]["barred"]["case"], case);

    let other = Desk::on_mod(&bridge, OTHER_MODERATOR).await;
    let (status, lifted) = other.post(&bridge, &lift_path(case), lifting).await;
    assert_eq!(status, StatusCode::NO_CONTENT, "{lifted}");
}

// A second click sends the dialog's key again and is answered the case the
// first opened; the key is the moderator's, and names that case only.
#[tokio::test]
async fn a_double_click_opens_one_case() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let host_id = host.id().as_str();
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let warning = json!({ "kind": "warning", "ember_id": host_id, "reason_code": "spam",
                          "reason": "Spam in the room name" });
    let (status, first) = desk
        .open_case_keyed(&bridge, warning.clone(), "dialog-1")
        .await;
    assert_eq!(status, StatusCode::CREATED, "{first}");
    let (status, again) = desk
        .open_case_keyed(&bridge, warning.clone(), "dialog-1")
        .await;
    assert_eq!((status, &again), (StatusCode::CREATED, &first));
    let (_, file) = desk.get(&bridge, &player_path(host_id)).await;
    assert_eq!(file["cases"].as_array().unwrap().len(), 1, "{file}");

    // Another case under that key is refused; a case needs its key.
    let mut other = warning.clone();
    other["reason"] = json!("Another warning");
    let (status, refused) = desk.open_case_keyed(&bridge, other, "dialog-1").await;
    assert_eq!(status, StatusCode::CONFLICT, "{refused}");
    assert_eq!(refused["error"]["code"], "idempotency_conflict");
    let (status, _) = desk.post(&bridge, CASES_PATH, warning.clone()).await;
    assert_eq!(status, StatusCode::BAD_REQUEST);
    let (status, second) = desk.open_case_keyed(&bridge, warning, "dialog-2").await;
    assert_eq!(status, StatusCode::CREATED);
    assert_ne!(second["case"], first["case"]);
}

// A case names a room by its 32 hex characters, and only one the bridge has:
// a room closed since still counts.
#[tokio::test]
async fn a_case_names_only_a_real_room() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let room_id = open_room(&bridge, &host, "198.51.100.3", 4).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let warning = |room_id: &str| {
        json!({ "kind": "warning", "ember_id": host.id().as_str(), "reason_code": "name",
                "reason": "Hateful room name", "room_id": room_id })
    };
    for unknown in [
        "nope",
        "0123456789abcdef0123456789ABCDEF",
        "0123456789abcdef0123456789abcdef",
    ] {
        let (status, refused) = desk.open_case(&bridge, warning(unknown)).await;
        assert_eq!(status, StatusCode::BAD_REQUEST, "{unknown}: {refused}");
    }
    let closing = json!({ "reason": "Hateful room name" });
    let (status, _) = desk.post(&bridge, &close_path(&room_id), closing).await;
    assert_eq!(status, StatusCode::NO_CONTENT);
    let (status, opened) = desk.open_case(&bridge, warning(&room_id)).await;
    assert_eq!(status, StatusCode::CREATED, "{opened}");
    let (_, file) = desk.get(&bridge, &player_path(host.id().as_str())).await;
    assert_eq!(file["cases"][0]["room_id"], room_id.as_str());
}

// Where public rooms ask for no account, a case holds the Ember ID alone,
// and the desk is told so; where they ask for a Discord or a Steam account,
// every account.
#[tokio::test]
async fn the_desk_is_told_when_cases_follow_only_the_ember_id() {
    for (discord_min_age_days, steam, follows) in [
        (Some(7), false, "accounts"),
        (None, true, "accounts"),
        (None, false, "ember_id"),
    ] {
        let (bridge, _supervisor, _guild) = start_with(|config| {
            config.rooms.as_mut().unwrap().door = Some(ember_bridge::config::PublicDoor {
                discord_min_age_days,
                steam,
            });
        })
        .await;
        member(&bridge, 1, MODERATOR).await;
        let (_, me) = Desk::on_mod(&bridge, MODERATOR).await.me(&bridge).await;
        assert_eq!(me["cases"], true);
        assert_eq!(me["cases_follow"], follows, "{me}");
    }
    let (bridge, _supervisor, _guild) = start_with(|config| {
        config.rooms.as_mut().unwrap().door = None;
    })
    .await;
    member(&bridge, 1, MODERATOR).await;
    let (_, me) = Desk::on_mod(&bridge, MODERATOR).await.me(&bridge).await;
    assert_eq!(
        (&me["cases"], &me["cases_follow"]),
        (&json!(false), &json!(null))
    );
}
