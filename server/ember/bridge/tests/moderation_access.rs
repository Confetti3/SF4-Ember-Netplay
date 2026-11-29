//! Who may moderate (docs/design/MODERATION.md, "Moderators" and "Moderator
//! desk"): signed-out callers, players, sessions that did not prove the
//! moderator, the Discord role read live, the /mod sign-in, the change limit,
//! and the configuration moderation needs.
mod common;

use std::time::Duration;

use common::{
    http::set_cookie,
    moderation::{Desk, MODERATOR, ModSignIn, OTHER_MODERATOR, PLAYER, member, start, start_with},
    public_rooms::open_room,
    seed, sign_in,
};
use ember_bridge::{
    config,
    testing::{TempDir, discord_guild::ROLE, loopback_config},
};
use ember_protocol::{
    challenge::{Action, Method},
    moderation::{
        CASES_PATH, CONDUCT_PATH, ROOMS_PATH, STANDING_PATH, acknowledge_path, close_path,
        lift_path, player_path,
    },
};
use reqwest::StatusCode;
use serde_json::json;

#[tokio::test]
async fn signed_out_callers_get_401_on_every_moderation_route() {
    let (bridge, _supervisor, _guild) = start().await;
    let host = member(&bridge, 3, PLAYER).await;
    let room_id = open_room(&bridge, &host, "198.51.100.3", 4).await;
    for path in [ROOMS_PATH, &player_path(host.id().as_str()), STANDING_PATH] {
        let answer = bridge.client.get(bridge.url(path)).send().await.unwrap();
        assert_eq!(answer.status(), StatusCode::UNAUTHORIZED, "GET {path}");
    }
    let body = json!({ "reason": "x" });
    for path in [
        CASES_PATH.to_owned(),
        lift_path(1),
        close_path(&room_id),
        CONDUCT_PATH.to_owned(),
        acknowledge_path(1),
    ] {
        let answer = bridge
            .client
            .post(bridge.url(&path))
            .header("content-type", "application/json")
            .body(body.to_string())
            .send()
            .await
            .unwrap();
        assert_eq!(answer.status(), StatusCode::UNAUTHORIZED, "POST {path}");
    }
}

// A player's own desk, opened from the game, is no moderator's.
#[tokio::test]
async fn a_players_desk_cannot_open_or_lift() {
    let (bridge, _supervisor, _guild) = start().await;
    let host = member(&bridge, 3, PLAYER).await;
    let desk = Desk::open(&bridge, &host).await;
    let warning = json!({ "kind": "warning", "ember_id": host.id().as_str(),
                          "reason_code": "other", "reason": "Test" });
    let (status, _) = desk.open_case(&bridge, warning).await;
    assert_eq!(status, StatusCode::FORBIDDEN);
    let (status, _) = desk
        .post(&bridge, &lift_path(1), json!({ "reason": "x" }))
        .await;
    assert_eq!(status, StatusCode::FORBIDDEN);
    let (status, _) = desk.get(&bridge, &player_path(host.id().as_str())).await;
    assert_eq!(status, StatusCode::FORBIDDEN);
}

// The game's session reads for a moderator, and changes nothing.
#[tokio::test]
async fn a_game_session_cannot_open_or_lift() {
    let (bridge, _supervisor, _guild) = start().await;
    let moderator = member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let warning = json!({ "kind": "warning", "ember_id": host.id().as_str(),
                          "reason_code": "other", "reason": "Test" });
    let (status, _) = bridge
        .post_keyed(moderator.token(), CASES_PATH, warning, Some("game-1"))
        .await;
    assert_eq!(status, StatusCode::FORBIDDEN);
    let (status, _) = bridge
        .post(moderator.token(), &lift_path(1), json!({ "reason": "x" }))
        .await;
    assert_eq!(status, StatusCode::FORBIDDEN);
    let (status, _) = bridge
        .get(moderator.token(), &player_path(host.id().as_str()))
        .await;
    assert_eq!(status, StatusCode::OK);
}

// A desk signed in with a site account alone shows the moderator what there
// is, and takes none of their changes.
#[tokio::test]
async fn a_site_only_desk_session_reads_but_changes_nothing() {
    let (bridge, _supervisor, _guild) = start().await;
    let moderator = member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let room_id = open_room(&bridge, &host, "198.51.100.3", 4).await;
    let (desk, me) = Desk::with_site(&bridge, moderator.id().as_str(), "challonge").await;
    assert_eq!(me["moderator"], true, "{me}");
    assert_eq!(me["moderation_changes"], false);
    let (status, _) = desk.get(&bridge, &player_path(host.id().as_str())).await;
    assert_eq!(status, StatusCode::OK);
    let warning = json!({ "kind": "warning", "ember_id": host.id().as_str(),
                          "reason_code": "other", "reason": "Test" });
    let (status, _) = desk.open_case(&bridge, warning).await;
    assert_eq!(status, StatusCode::FORBIDDEN);
    let closing = json!({ "reason": "Hateful room name" });
    let (status, _) = desk.post(&bridge, &close_path(&room_id), closing).await;
    assert_eq!(status, StatusCode::FORBIDDEN);
}

#[tokio::test]
async fn changes_without_or_with_a_wrong_csrf_header_are_refused() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let warning = json!({ "kind": "warning", "ember_id": host.id().as_str(),
                          "reason_code": "other", "reason": "Test" });
    let forged = Desk {
        cookie: desk.cookie.clone(),
        csrf: "forged".into(),
    };
    let lifting = json!({ "reason": "x" });
    for (path, body) in [
        (CASES_PATH.to_owned(), warning.clone()),
        (lift_path(1), lifting),
    ] {
        let (status, _) = desk.post_without_csrf(&bridge, &path, body.clone()).await;
        assert_eq!(status, StatusCode::FORBIDDEN, "{path} without");
        let (status, _) = forged
            .post_with(&bridge, &path, body, &[("idempotency-key", "k1")])
            .await;
        assert_eq!(status, StatusCode::FORBIDDEN, "{path} forged");
    }
    let (_, file) = desk.get(&bridge, &player_path(host.id().as_str())).await;
    assert_eq!(file["cases"], json!([]));
}

// The role is read again once Discord's answer is a minute old.
#[tokio::test]
async fn a_role_taken_away_stops_a_signed_in_moderator_within_a_minute() {
    let (bridge, _supervisor, guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    bridge.clock.freeze();
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    guild
        .lock()
        .unwrap()
        .members
        .insert(MODERATOR.parse().unwrap(), Vec::new());
    // An unknown case: the moderator got past the role to be told so.
    bridge.clock.advance(59);
    let lifting = json!({ "reason": "x" });
    let (status, _) = desk.post(&bridge, &lift_path(999), lifting.clone()).await;
    assert_eq!(status, StatusCode::NOT_FOUND);
    bridge.clock.advance(1);
    let (status, _) = desk.post(&bridge, &lift_path(999), lifting).await;
    assert_eq!(status, StatusCode::FORBIDDEN);
    let (_, me) = desk.me(&bridge).await;
    assert_eq!(me["moderator"], false);
}

// When Discord cannot say who moderates, nobody does, and the bridge says it
// is unavailable rather than that the moderator is not one.
#[tokio::test]
async fn discord_not_answering_refuses_changes_and_hides_the_tools() {
    let (bridge, _supervisor, guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    bridge.clock.freeze();
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    bridge.clock.advance(60);
    guild.lock().unwrap().member_status = Some(500);
    let warning = json!({ "kind": "warning", "ember_id": host.id().as_str(),
                          "reason_code": "other", "reason": "Test" });
    let (status, _) = desk.open_case(&bridge, warning).await;
    assert_eq!(status, StatusCode::SERVICE_UNAVAILABLE);
    let (_, me) = desk.me(&bridge).await;
    assert_eq!(me["moderator"], false);
    let started = ModSignIn::start(&bridge, "198.51.100.10").await.unwrap();
    let back = started.back(&bridge, MODERATOR, Some(&started.kept)).await;
    assert_eq!(set_cookie(&back, "ember_desk"), None);
    assert!(back.text().await.unwrap().contains("Moderators only"));
}

// Someone Discord says is not in Ember's server moderates nothing, and that
// answer is kept like any other.
#[tokio::test]
async fn a_member_not_in_the_server_is_no_moderator() {
    let (bridge, _supervisor, guild) = start().await;
    let stranger = common::public_rooms::player(&bridge, 5).await;
    seed::link_discord(
        bridge.state(),
        "175928847299117099",
        stranger.id().as_str(),
        "x",
    )
    .await;
    for _ in 0..2 {
        let (status, _) = bridge.get(stranger.token(), ROOMS_PATH).await;
        assert_eq!(status, StatusCode::FORBIDDEN);
    }
    assert_eq!(guild.lock().unwrap().member_reads, 1);
}

// A Discord account with the role and no Ember ID signs no one in.
#[tokio::test]
async fn a_moderator_role_without_an_ember_id_signs_no_one_in() {
    let (bridge, _supervisor, guild) = start().await;
    let unlinked = "175928847299117098";
    guild
        .lock()
        .unwrap()
        .members
        .insert(unlinked.parse().unwrap(), vec![ROLE.to_owned()]);
    let started = ModSignIn::start(&bridge, "198.51.100.10").await.unwrap();
    let back = started.back(&bridge, unlinked, Some(&started.kept)).await;
    assert_eq!(set_cookie(&back, "ember_desk"), None);
    assert!(
        back.text()
            .await
            .unwrap()
            .contains("Link your account in Ember first")
    );
}

// The /mod sign-in finishes once, in the browser that started it, within
// ten minutes.
#[tokio::test]
async fn the_mod_sign_in_is_single_use_and_bound_to_its_browser() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    bridge.clock.freeze();
    let elsewhere = ModSignIn::start(&bridge, "198.51.100.10").await.unwrap();
    let back = elsewhere.back(&bridge, MODERATOR, None).await;
    assert_eq!(set_cookie(&back, "ember_desk"), None);
    // The state that failed elsewhere was spent there too.
    let back = elsewhere
        .back(&bridge, MODERATOR, Some(&elsewhere.kept))
        .await;
    assert_eq!(set_cookie(&back, "ember_desk"), None);

    let once = ModSignIn::start(&bridge, "198.51.100.10").await.unwrap();
    let back = once.back(&bridge, MODERATOR, Some(&once.kept)).await;
    assert!(set_cookie(&back, "ember_desk").is_some());
    let again = once.back(&bridge, MODERATOR, Some(&once.kept)).await;
    assert_eq!(set_cookie(&again, "ember_desk"), None);

    let late = ModSignIn::start(&bridge, "198.51.100.10").await.unwrap();
    bridge.clock.advance(10 * 60);
    let back = late.back(&bridge, MODERATOR, Some(&late.kept)).await;
    assert_eq!(set_cookie(&back, "ember_desk"), None);
    assert!(back.text().await.unwrap().contains("Sign-in expired"));
}

// Where Tournament Mode is by invitation, a moderator still opens the desk
// from the game; a player who is neither is told how to be invited, and one
// Discord cannot be asked about is told to try again.
#[tokio::test]
async fn a_moderator_who_organizes_nothing_opens_the_desk_from_the_game() {
    let (bridge, _supervisor, guild) = start_with(|config| {
        config.desk = Some(config::Desk {
            connection: "cups-desk".into(),
            invite_only: true,
        });
        config.tenants.push(config::Tenant {
            id: "cups".into(),
            name: "Cups".into(),
            connections: vec![common::sites::direct("cups-desk", false, &[])],
        });
    })
    .await;
    let moderator = member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let handoff = |player| {
        sign_in::send(
            &bridge,
            player,
            Action::SiteConnect,
            Method::Post,
            "/v1/web-sessions/handoff",
            json!({}),
        )
    };
    let (status, made) = handoff(&moderator).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
    let (status, refused) = handoff(&host).await;
    assert_eq!(status, StatusCode::FORBIDDEN, "{refused}");
    assert_eq!(refused["error"]["details"]["reason"], "invite_required");
    bridge.clock.freeze();
    bridge.clock.advance(60);
    guild.lock().unwrap().member_status = Some(500);
    let (status, refused) = handoff(&host).await;
    assert_eq!(status, StatusCode::SERVICE_UNAVAILABLE, "{refused}");
}

#[tokio::test]
async fn the_moderators_page_is_never_indexed() {
    let (bridge, _supervisor, _guild) = start().await;
    let page = bridge.client.get(bridge.url("/mod")).send().await.unwrap();
    assert_eq!(page.status(), StatusCode::OK);
    assert_eq!(page.headers()["x-robots-tag"], "noindex, nofollow");
}

// One address starts ten /mod sign-ins an hour; another address is not
// held to its count.
#[tokio::test]
async fn the_mod_sign_in_start_is_limited_per_address() {
    let (bridge, _supervisor, _guild) = start().await;
    for _ in 0..10 {
        assert!(ModSignIn::start(&bridge, "198.51.100.20").await.is_ok());
    }
    let limited = ModSignIn::start(&bridge, "198.51.100.20").await;
    assert_eq!(limited.err(), Some(StatusCode::TOO_MANY_REQUESTS));
    assert!(ModSignIn::start(&bridge, "198.51.100.21").await.is_ok());
}

// Each moderator makes 30 changes in ten minutes, whatever each answers; the
// count is theirs alone.
#[tokio::test]
async fn changes_are_limited_per_moderator() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    member(&bridge, 2, OTHER_MODERATOR).await;
    bridge.clock.freeze();
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let other = Desk::on_mod(&bridge, OTHER_MODERATOR).await;
    let lifting = json!({ "reason": "x" });
    for _ in 0..30 {
        let (status, _) = desk.post(&bridge, &lift_path(999), lifting.clone()).await;
        assert_eq!(status, StatusCode::NOT_FOUND);
    }
    let (status, _) = desk.post(&bridge, &lift_path(999), lifting.clone()).await;
    assert_eq!(status, StatusCode::TOO_MANY_REQUESTS);
    let (status, _) = other.post(&bridge, &lift_path(999), lifting.clone()).await;
    assert_eq!(status, StatusCode::NOT_FOUND);
    bridge.clock.advance(10 * 60);
    let (status, _) = desk.post(&bridge, &lift_path(999), lifting).await;
    assert_eq!(status, StatusCode::NOT_FOUND);
}

// The game lists a /mod session among its web sessions, and ends it there.
#[tokio::test]
async fn a_mod_session_is_listed_in_the_games_web_sessions_and_ends_there() {
    let (bridge, _supervisor, _guild) = start().await;
    let mut moderator = member(&bridge, 1, MODERATOR).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (status, listed) = bridge.get(moderator.token(), "/v1/web-sessions").await;
    assert_eq!(status, StatusCode::OK);
    assert_eq!(listed["sessions"].as_array().unwrap().len(), 1, "{listed}");
    assert_eq!(listed["sessions"][0]["site"], "discord");
    bridge.open_session(&mut moderator).await;
    let (status, ended) = sign_in::send(
        &bridge,
        &moderator,
        Action::SiteRemove,
        Method::Delete,
        "/v1/web-sessions",
        json!({}),
    )
    .await;
    assert_eq!(status, StatusCode::OK, "{ended}");
    assert_eq!(ended["ended"], 1);
    let (status, _) = desk.me(&bridge).await;
    assert_eq!(status, StatusCode::UNAUTHORIZED);
}

// A spent member bucket is waited out without asking Discord: a look in the
// wait answers unavailable at once, and one after it asks again.
#[tokio::test]
async fn a_spent_discord_bucket_answers_unavailable_until_it_refills() {
    let (bridge, _supervisor, guild) = start().await;
    let moderator = member(&bridge, 1, MODERATOR).await;
    let other = member(&bridge, 2, OTHER_MODERATOR).await;
    bridge.clock.freeze();
    guild.lock().unwrap().member_reset_after = Some(30.0);
    let (status, _) = bridge.get(moderator.token(), ROOMS_PATH).await;
    assert_eq!(status, StatusCode::OK);
    let asked = std::time::Instant::now();
    let (status, _) = bridge.get(other.token(), ROOMS_PATH).await;
    assert_eq!(status, StatusCode::SERVICE_UNAVAILABLE);
    assert!(asked.elapsed() < Duration::from_secs(5));
    assert_eq!(guild.lock().unwrap().member_reads, 1);
    // The answer Discord gave is still kept meanwhile.
    let (status, _) = bridge.get(moderator.token(), ROOMS_PATH).await;
    assert_eq!(status, StatusCode::OK);
    bridge.clock.advance(30);
    let (status, _) = bridge.get(other.token(), ROOMS_PATH).await;
    assert_eq!(status, StatusCode::OK);
    assert_eq!(guild.lock().unwrap().member_reads, 2);
}

/// A configuration with Discord and moderators, which `edit` changes.
fn moderated(edit: impl FnOnce(&mut config::Discord)) -> Result<(), String> {
    let dir = TempDir::new("ember-moderation-config");
    let mut config = loopback_config(&dir, "http://127.0.0.1:1");
    config.integration_secrets = Some("unused-in-tests.json".into());
    let mut discord = config::Discord {
        client_id: "1546980049692135514".into(),
        api_base: "https://discord.com/api".into(),
        guild_id: Some("1552161433435897877".into()),
        supporters: None,
        moderation: Some(config::ModeratorRoles {
            role_ids: vec![ROLE.into()],
        }),
    };
    edit(&mut discord);
    config.discord = Some(discord);
    config.validate()
}

#[test]
fn moderation_needs_a_server() {
    assert_eq!(moderated(|_| {}), Ok(()));
    let missing = moderated(|discord| discord.guild_id = None).unwrap_err();
    assert!(missing.contains("need discord.guild_id"), "{missing}");
    let wrong = moderated(|discord| discord.guild_id = Some("Ember".into())).unwrap_err();
    assert!(wrong.contains("numeric"), "{wrong}");
}

#[test]
fn the_discord_age_needs_discord() {
    let dir = TempDir::new("ember-moderation-config");
    let mut config = loopback_config(&dir, "http://127.0.0.1:1");
    config.integration_secrets = Some("unused-in-tests.json".into());
    common::supervisor::enable(&mut config, "http://127.0.0.1:2".into());
    config.rooms.as_mut().unwrap().door = Some(config::PublicDoor {
        discord_min_age_days: Some(7),
        steam: true,
    });
    let refused = config.validate().unwrap_err();
    assert!(
        refused.contains("discord_min_age_days needs discord"),
        "{refused}"
    );
    config.rooms.as_mut().unwrap().door = Some(config::PublicDoor {
        discord_min_age_days: None,
        steam: true,
    });
    assert_eq!(config.validate(), Ok(()));
}
