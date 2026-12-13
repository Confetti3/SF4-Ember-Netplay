//! Discord sign-in against a stand-in Discord: starting needs a proof, the
//! callback takes each sign-in once and in time, the latest sign-in wins, an
//! account moves from another Ember ID only once the player confirms it, a
//! disconnect, cancel or newer sign-in ends sign-ins in flight, a platform's
//! links follow the account, and a bridge without Discord offers none of it.
mod common;

use common::{Bridge, discord::*, seed};
use ember_bridge::integrations::Secrets;
use ember_protocol::{
    challenge::{Action, Method},
    moderation::STANDING_PATH,
};
use reqwest::StatusCode;
use serde_json::{Value as Json, json};

#[tokio::test]
async fn a_player_connects_discord_once_per_sign_in() {
    let bridge = bridge_with_discord().await;
    let (status, capabilities) = bridge.get("", "/v1/capabilities").await;
    assert_eq!(status, StatusCode::OK);
    assert!(
        capabilities["features"]
            .as_array()
            .unwrap()
            .contains(&json!("discord"))
    );
    let player1 = player(&bridge, 1).await;
    assert_eq!(account(&bridge, &player1).await, Json::Null);

    let state = start(&bridge, &player1).await;
    // A state Discord never issued, or a refused code, connects nothing.
    assert!(
        back(&bridge, "code=good-player1&state=made-up")
            .await
            .contains("Sign-in expired")
    );
    // A first connection asks, naming the Ember ID, and connects nothing
    // until the player answers.
    let page = back(&bridge, &format!("code=good-player1&state={state}")).await;
    assert!(
        page.contains("Connect this Discord account?")
            && page.contains("player1")
            && page.contains(&player1.id().fingerprint()),
        "{page}"
    );
    assert_eq!(account(&bridge, &player1).await, Json::Null);
    let page = decide(&bridge, &confirmation(&page), "connect").await;
    assert!(
        page.contains("Discord connected") && page.contains("player1"),
        "{page}"
    );
    assert!(page.contains(&player1.id().fingerprint()));
    let connected = account(&bridge, &player1).await;
    assert_eq!(
        (
            connected["user_id"].as_str(),
            connected["username"].as_str()
        ),
        (Some(PLAYER1), Some("player1"))
    );
    // Once only.
    assert!(
        back(&bridge, &format!("code=good-player1&state={state}"))
            .await
            .contains("Sign-in expired")
    );

    // Cancelled on Discord, or a code Discord refuses: nothing changes.
    let state = start(&bridge, &player1).await;
    assert!(
        back(&bridge, &format!("error=access_denied&state={state}"))
            .await
            .contains("Not connected")
    );
    let state = start(&bridge, &player1).await;
    assert!(
        back(&bridge, &format!("code=bad&state={state}"))
            .await
            .contains("Discord did not answer")
    );
    assert_eq!(account(&bridge, &player1).await["user_id"], PLAYER1);

    // A sign-in lapses after ten minutes.
    let state = start(&bridge, &player1).await;
    bridge.clock.advance(10 * 60 + 1);
    assert!(
        back(&bridge, &format!("code=good-player2&state={state}"))
            .await
            .contains("Sign-in expired")
    );
}

#[tokio::test]
async fn the_latest_sign_in_wins_and_a_player_can_disconnect() {
    let bridge = bridge_with_discord().await;
    let (one, two) = (player(&bridge, 1).await, player(&bridge, 2).await);
    let state = start(&bridge, &one).await;
    connect_with(&bridge, &state, "player1").await;
    // The same Discord account signed in from another Ember ID moves there
    // once the player says so.
    move_here(&bridge, &two, "player1").await;
    assert_eq!(account(&bridge, &one).await, Json::Null);
    assert_eq!(account(&bridge, &two).await["user_id"], PLAYER1);
    // Another account replaces this Ember ID's.
    let state = start(&bridge, &two).await;
    connect_with(&bridge, &state, "player2").await;
    assert_eq!(account(&bridge, &two).await["user_id"], PLAYER2);

    // Disconnecting needs a proof made for it: no other action is issued for that route.
    let refused = bridge
        .client
        .post(bridge.url("/v1/auth/challenges"))
        .bearer_auth(two.token())
        .header("content-type", "application/json")
        .body(
            json!({
                "public_key": two.identity.public_key(),
                "action": Action::DiscordConnect,
                "method": Method::Delete,
                "path": "/v1/discord",
                "request_digest": "0".repeat(43),
            })
            .to_string(),
        )
        .send()
        .await
        .unwrap();
    assert_eq!(refused.status(), StatusCode::BAD_REQUEST);
    let (status, removed) = disconnect(&bridge, &two).await;
    assert_eq!(
        (status, removed["account"].clone()),
        (StatusCode::OK, Json::Null)
    );
    assert_eq!(account(&bridge, &two).await, Json::Null);
}

// A ban opened on an Ember ID before it had a Discord account lands on the
// account it then connects, and follows the account to another Ember ID.
#[tokio::test]
async fn a_case_in_force_lands_on_the_account_a_player_connects() {
    let bridge = bridge_with_discord().await;
    let (one, two) = (player(&bridge, 1).await, player(&bridge, 2).await);
    seed::ban(bridge.state(), one.id().as_str()).await;
    let (_, standing) = bridge.get(two.token(), STANDING_PATH).await;
    assert_eq!(standing, json!({}));
    connect(&bridge, &one, "player1").await;
    move_here(&bridge, &two, "player1").await;
    let (status, standing) = bridge.get(two.token(), STANDING_PATH).await;
    assert_eq!(status, StatusCode::OK, "{standing}");
    assert_eq!(standing["barred"]["kind"], "ban");
    assert_eq!(standing["barred"]["reason"], "Hateful room name");
}

#[tokio::test]
async fn a_second_answer_for_a_sign_in_is_turned_away() {
    let bridge = bridge_with_discord().await;
    let player1 = player(&bridge, 1).await;
    let state = start(&bridge, &player1).await;
    let url = bridge.url(&format!(
        "/v1/discord/callback?code=held-player1&state={state}"
    ));
    let client = bridge.client.clone();
    let first =
        tokio::spawn(async move { client.get(url).send().await.unwrap().text().await.unwrap() });
    HELD.arrived.notified().await;
    // The same answer again, say from a reload, while Discord still checks the first.
    assert!(
        back(&bridge, &format!("code=held-player1&state={state}"))
            .await
            .contains("Sign-in expired")
    );
    HELD.release.notify_one();
    let page = answered(&bridge, first.await.unwrap()).await;
    assert!(page.contains("Discord connected"), "{page}");
    assert_eq!(account(&bridge, &player1).await["user_id"], PLAYER1);
}

#[tokio::test]
async fn a_disconnect_ends_sign_ins_in_flight() {
    let bridge = bridge_with_discord().await;
    let player1 = player(&bridge, 1).await;
    connect(&bridge, &player1, "player2").await;
    // A sign-in the player never finished.
    let state = start(&bridge, &player1).await;
    assert_eq!(disconnect(&bridge, &player1).await.0, StatusCode::OK);
    assert!(
        back(&bridge, &format!("code=good-player1&state={state}"))
            .await
            .contains("Sign-in expired")
    );

    // A sign-in Discord is still confirming when the player disconnects.
    connect(&bridge, &player1, "player2").await;
    let state = start(&bridge, &player1).await;
    let url = bridge.url(&format!(
        "/v1/discord/callback?code=slow-player1&state={state}"
    ));
    let client = bridge.client.clone();
    let answer =
        tokio::spawn(async move { client.get(url).send().await.unwrap().text().await.unwrap() });
    SLOW.arrived.notified().await;
    assert_eq!(disconnect(&bridge, &player1).await.0, StatusCode::OK);
    SLOW.release.notify_one();
    assert!(answer.await.unwrap().contains("Sign-in expired"));
    assert_eq!(account(&bridge, &player1).await, Json::Null);
}

#[tokio::test]
async fn a_platforms_links_follow_the_discord_account() {
    let bridge = bridge_with_discord().await;
    let provider = bridge.provider(BLUMINT).await;
    let (one, two) = (player(&bridge, 1).await, player(&bridge, 2).await);
    let (one_id, two_id) = (one.id().to_string(), two.id().to_string());
    let claim = |user: &str| format!("discord:{user}");
    let mut both = vec![
        (one_id.clone(), claim(PLAYER1)),
        (two_id.clone(), claim(PLAYER2)),
    ];
    both.sort();
    connect(&bridge, &one, "player1").await;
    connect(&bridge, &two, "player2").await;
    assert_eq!(
        lookup(&bridge, &provider, &[PLAYER1, PLAYER2]).await,
        json!({ "discord": [one_id, two_id] })
    );
    assert_eq!(platform_links(&bridge).await, both);

    // Player 1's account moves to the second Ember ID, replacing Player 2's there: the
    // page names Player 2's account as the one it disconnects, and the links both
    // sign-ins approved end at once.
    let state = start(&bridge, &two).await;
    let page = back(&bridge, &format!("code=good-player1&state={state}")).await;
    let replacing = |name: &str| {
        format!(
            "connected to Discord account <strong>{name}</strong> now. Connecting this one disconnects it"
        )
    };
    assert!(
        page.contains("Move this Discord account?") && page.contains(&replacing("player2")),
        "{page}"
    );
    let page = decide(&bridge, &confirmation(&page), "move").await;
    assert!(page.contains("Discord connected"), "{page}");
    assert_eq!(platform_links(&bridge).await, vec![]);
    assert_eq!(
        lookup(&bridge, &provider, &[PLAYER1, PLAYER2]).await,
        json!({ "discord": [two_id] })
    );
    assert_eq!(
        platform_links(&bridge).await,
        vec![(two_id.clone(), claim(PLAYER1))]
    );
    // The first Ember ID can no longer be put in a match there.
    let (status, refused) = blumint_match(&bridge, &provider, &one_id, &two_id).await;
    assert_eq!(status, StatusCode::BAD_REQUEST, "{refused}");
    assert_eq!(
        refused,
        json!({ "code": "player_unlinked", "players": [one_id] })
    );

    // Connecting an account no Ember ID has names the one it would replace.
    let state = start(&bridge, &two).await;
    let page = back(&bridge, &format!("code=good-player2&state={state}")).await;
    assert!(
        page.contains("Connect this Discord account?") && page.contains(&replacing("player1")),
        "{page}"
    );
    decide(&bridge, &confirmation(&page), "refuse").await;
    assert_eq!(account(&bridge, &two).await["user_id"], PLAYER1);

    // Signing in again with the same account keeps its link.
    connect(&bridge, &two, "player1").await;
    assert_eq!(
        platform_links(&bridge).await,
        vec![(two_id.clone(), claim(PLAYER1))]
    );
    // Disconnecting ends it.
    assert_eq!(disconnect(&bridge, &two).await.0, StatusCode::OK);
    assert_eq!(platform_links(&bridge).await, vec![]);
    assert_eq!(
        lookup(&bridge, &provider, &[PLAYER1]).await,
        json!({ "discord": [] })
    );
}

#[tokio::test]
async fn a_link_the_player_removed_stays_removed_until_they_sign_in_again() {
    let bridge = bridge_with_discord().await;
    let provider = bridge.provider(BLUMINT).await;
    let player1 = player(&bridge, 1).await;
    let player1_id = player1.id().to_string();
    connect(&bridge, &player1, "player1").await;
    lookup(&bridge, &provider, &[PLAYER1]).await;
    let (_, links) = bridge.get(player1.token(), "/v1/links").await;
    let link = links["links"][0]["link_id"].as_str().unwrap().to_owned();
    let path = format!("/v1/links/{link}");
    let body = bridge
        .prove(
            &player1,
            Action::LinkRemove,
            Method::Delete,
            &path,
            json!({ "link_id": link }),
        )
        .await;
    let (status, removed) = bridge
        .send_proof(&player1, Method::Delete, &path, body)
        .await;
    assert_eq!(status, StatusCode::OK, "{removed}");

    // BluMint's next lookups find nobody, and no match can be made.
    for _ in 0..2 {
        assert_eq!(
            lookup(&bridge, &provider, &[PLAYER1]).await,
            json!({ "discord": [] })
        );
    }
    assert_eq!(platform_links(&bridge).await, vec![]);
    let other = player(&bridge, 2).await;
    let other_id = other.id().to_string();
    let (status, refused) = blumint_match(&bridge, &provider, &player1_id, &other_id).await;
    assert_eq!(status, StatusCode::BAD_REQUEST, "{refused}");
    assert_eq!(
        refused,
        json!({ "code": "player_unlinked", "players": [player1_id, other_id] })
    );

    // Signing in with Discord again gives the consent again.
    connect(&bridge, &player1, "player1").await;
    assert_eq!(
        lookup(&bridge, &provider, &[PLAYER1]).await,
        json!({ "discord": [player1_id] })
    );
}

#[tokio::test]
async fn a_sign_in_started_before_an_unlink_does_not_undo_it() {
    let bridge = bridge_with_discord().await;
    let provider = bridge.provider(BLUMINT).await;
    let player1 = player(&bridge, 1).await;
    let player1_id = player1.id().to_string();
    connect(&bridge, &player1, "player1").await;
    lookup(&bridge, &provider, &[PLAYER1]).await;
    // A sign-in is started, and Discord is still answering it when the
    // player removes BluMint's link.
    let state = start(&bridge, &player1).await;
    let url = bridge.url(&format!(
        "/v1/discord/callback?code=late-player1&state={state}"
    ));
    let client = bridge.client.clone();
    let late =
        tokio::spawn(async move { client.get(url).send().await.unwrap().text().await.unwrap() });
    LATE.arrived.notified().await;
    let (_, links) = bridge.get(player1.token(), "/v1/links").await;
    let link = links["links"][0]["link_id"].as_str().unwrap().to_owned();
    let path = format!("/v1/links/{link}");
    let body = bridge
        .prove(
            &player1,
            Action::LinkRemove,
            Method::Delete,
            &path,
            json!({ "link_id": link }),
        )
        .await;
    assert_eq!(
        bridge
            .send_proof(&player1, Method::Delete, &path, body)
            .await
            .0,
        StatusCode::OK
    );
    for _ in 0..2 {
        assert_eq!(
            lookup(&bridge, &provider, &[PLAYER1]).await,
            json!({ "discord": [] })
        );
    }
    // A sign-in started after the unlink, in the same second, gives the
    // consent again; the older one then finishing changes nothing.
    connect(&bridge, &player1, "player1").await;
    LATE.release.notify_one();
    assert!(late.await.unwrap().contains("Sign-in expired"));
    assert_eq!(
        lookup(&bridge, &provider, &[PLAYER1]).await,
        json!({ "discord": [player1_id] })
    );
}

#[tokio::test]
async fn a_code_link_on_a_discord_named_account_is_kept() {
    let bridge = bridge_with_discord().await;
    let provider = bridge.provider(BLUMINT).await;
    let (one, two) = (player(&bridge, 1).await, player(&bridge, 2).await);
    let one_id = one.id().to_string();
    // The platform named its account after Player 1's Discord ID and linked it to
    // the first Ember ID with a code; Player 1's Discord account is the second's.
    bridge
        .link(&provider, &one, BLUMINT, &format!("discord:{PLAYER1}"))
        .await;
    connect(&bridge, &two, "player1").await;
    connect(&bridge, &one, "player2").await;
    // Player 1 is not found, the rest of the lookup is, and the code link stays.
    assert_eq!(
        lookup(&bridge, &provider, &[PLAYER1, PLAYER2]).await,
        json!({ "discord": [one_id] })
    );
    let linked: Vec<String> = platform_links(&bridge)
        .await
        .into_iter()
        .map(|(ember_id, _)| ember_id)
        .collect();
    assert_eq!(linked, vec![one_id]);
}

#[tokio::test]
async fn an_account_can_be_disconnected_after_sign_in_is_turned_off() {
    // Configured for Discord, but its client secret is gone.
    let bridge = bridge_with_discord_secret(Secrets::default()).await;
    let (_, capabilities) = bridge.get("", "/v1/capabilities").await;
    let features = capabilities["features"].as_array().unwrap();
    assert!(!features.contains(&json!("discord")));
    assert!(features.contains(&json!("discord.accounts")));
    let player1 = player(&bridge, 1).await;
    let body = bridge
        .prove(
            &player1,
            Action::DiscordConnect,
            Method::Post,
            "/v1/discord/start",
            json!({}),
        )
        .await;
    let (status, _) = bridge
        .send_proof(&player1, Method::Post, "/v1/discord/start", body)
        .await;
    assert_eq!(status, StatusCode::NOT_FOUND);
    // Ending sign-ins in flight needs no offer either.
    assert_eq!(cancel(&bridge, &player1).await.0, StatusCode::OK);

    // An account connected while sign-in was on is still found by BluMint.
    seed::link_discord_at(bridge.state(), PLAYER1, player1.id().as_str(), "player1", 0).await;
    let provider = bridge.provider(BLUMINT).await;
    assert_eq!(
        lookup(&bridge, &provider, &[PLAYER1]).await,
        json!({ "discord": [player1.id()] })
    );
    // The player sees it and disconnects it; BluMint finds nobody after.
    assert_eq!(account(&bridge, &player1).await["user_id"], PLAYER1);
    assert_eq!(disconnect(&bridge, &player1).await.0, StatusCode::OK);
    assert_eq!(account(&bridge, &player1).await, Json::Null);
    assert_eq!(
        lookup(&bridge, &provider, &[PLAYER1]).await,
        json!({ "discord": [] })
    );
    assert_eq!(platform_links(&bridge).await, vec![]);
}

#[tokio::test]
async fn moving_an_account_from_another_ember_id_asks_first() {
    let bridge = bridge_with_discord().await;
    let provider = bridge.provider(BLUMINT).await;
    let (one, two) = (player(&bridge, 1).await, player(&bridge, 2).await);
    let one_id = one.id().to_string();
    connect(&bridge, &one, "player1").await;
    lookup(&bridge, &provider, &[PLAYER1]).await;
    let kept = vec![(one_id.clone(), format!("discord:{PLAYER1}"))];

    // Signing in from the second Ember ID moves nothing yet: the page names
    // both Ember IDs and what moving ends, and names the site that finds
    // players by Discord account as the tenant names itself.
    let state = start(&bridge, &two).await;
    let page = back(&bridge, &format!("code=good-player1&state={state}")).await;
    assert!(
        page.contains("Move this Discord account?")
            && page.contains(&one.id().fingerprint())
            && page.contains(&two.id().fingerprint())
            && page.contains("BluMint will then find")
            && page.contains("your tournament links on")
            && page.contains("BluMint will start the match again from the games already won."),
        "{page}"
    );
    assert_eq!(account(&bridge, &one).await["user_id"], PLAYER1);
    assert_eq!(account(&bridge, &two).await, Json::Null);
    assert_eq!(platform_links(&bridge).await, kept);
    // The same answer from Discord again is turned away while the page waits.
    assert!(
        back(&bridge, &format!("code=good-player1&state={state}"))
            .await
            .contains("Sign-in expired")
    );
    // Only the page's own secret answers: the state, which the Ember that
    // started the sign-in also has, moves nothing.
    let asked = confirmation(&page);
    assert_ne!(asked, state);
    assert!(
        decide(&bridge, &state, "move")
            .await
            .contains("Sign-in expired")
    );
    assert_eq!(account(&bridge, &one).await["user_id"], PLAYER1);
    assert_eq!(account(&bridge, &two).await, Json::Null);
    // Keeping it changes nothing and ends the sign-in.
    assert!(
        decide(&bridge, &asked, "keep")
            .await
            .contains("Nothing moved")
    );
    assert!(
        decide(&bridge, &asked, "move")
            .await
            .contains("Sign-in expired")
    );
    assert_eq!(account(&bridge, &one).await["user_id"], PLAYER1);
    assert_eq!(account(&bridge, &two).await, Json::Null);
    assert_eq!(platform_links(&bridge).await, kept);

    // A secret the page never showed, or no choice, moves nothing.
    let state = start(&bridge, &two).await;
    let asked = confirmation(&back(&bridge, &format!("code=good-player1&state={state}")).await);
    assert!(
        decide(&bridge, "made-up", "move")
            .await
            .contains("Sign-in expired")
    );
    assert!(
        decide(&bridge, &asked, "maybe")
            .await
            .contains("Sign-in expired")
    );
    assert_eq!(account(&bridge, &one).await["user_id"], PLAYER1);
    // Moving it does what the page said, once.
    let page = decide(&bridge, &asked, "move").await;
    assert!(
        page.contains("Discord connected")
            && page.contains(&two.id().fingerprint())
            && page.contains("go back to BluMint."),
        "{page}"
    );
    assert!(
        decide(&bridge, &asked, "move")
            .await
            .contains("Sign-in expired")
    );
    assert_eq!(account(&bridge, &one).await, Json::Null);
    assert_eq!(account(&bridge, &two).await["user_id"], PLAYER1);
    assert_eq!(platform_links(&bridge).await, vec![]);
    assert_eq!(
        lookup(&bridge, &provider, &[PLAYER1]).await,
        json!({ "discord": [two.id()] })
    );
}

// A site that hands a disputed match to its organizer may keep the match
// and count its game in progress, so the move page tells its players only
// BluMint's match ends without that game.
#[tokio::test]
async fn the_move_page_says_what_each_site_does_with_a_stopped_match() {
    let bridge = bridge_with_discord_sites(
        Secrets {
            discord_client_secret: Some(zeroize::Zeroizing::new("test-secret".into())),
            ..Default::default()
        },
        vec![reviewing_site("Ember Cup")],
    )
    .await;
    let (one, two) = (player(&bridge, 1).await, player(&bridge, 2).await);
    connect(&bridge, &one, "player1").await;
    let state = start(&bridge, &two).await;
    let page = back(&bridge, &format!("code=good-player1&state={state}")).await;
    assert!(
        page.contains("BluMint and Ember Cup will then find")
            && page.contains("That stops any tournament match you are playing on")
            && page.contains("At BluMint, the match ends and a game in progress does not count.")
            && page.contains(
                "At Ember Cup, the match may wait for an organizer, who decides how it goes on, \
                 a game in progress included."
            )
            && page.matches("does not count").count() == 1,
        "{page}"
    );
}

#[tokio::test]
async fn a_move_waiting_for_its_answer_can_end() {
    let bridge = bridge_with_discord().await;
    let (one, two) = (player(&bridge, 1).await, player(&bridge, 2).await);
    connect(&bridge, &one, "player1").await;
    // A newer sign-in, Cancel in Ember, a disconnect, or ten minutes.
    for ending in 0..4 {
        let state = start(&bridge, &two).await;
        let page = back(&bridge, &format!("code=good-player1&state={state}")).await;
        assert!(page.contains("Move this Discord account?"), "{page}");
        let asked = confirmation(&page);
        match ending {
            0 => {
                start(&bridge, &two).await;
            }
            1 => assert_eq!(cancel(&bridge, &two).await.0, StatusCode::OK),
            2 => assert_eq!(disconnect(&bridge, &two).await.0, StatusCode::OK),
            _ => bridge.clock.advance(10 * 60 + 1),
        }
        assert!(
            decide(&bridge, &asked, "move")
                .await
                .contains("Sign-in expired"),
            "ending {ending}"
        );
        // Read as stored: ten minutes on, the players' sessions have lapsed too.
        let owners: Vec<(String, String)> = bridge
            .state()
            .db
            .read(|tx| {
                Ok(tx
                    .prepare("SELECT user_id, ember_id FROM discord_accounts")?
                    .query_map([], |row| Ok((row.get(0)?, row.get(1)?)))?
                    .collect::<rusqlite::Result<_>>()?)
            })
            .await
            .unwrap();
        assert_eq!(owners, vec![(PLAYER1.to_string(), one.id().to_string())]);
    }
}

#[tokio::test]
async fn only_the_latest_sign_in_connects_and_ember_can_end_it() {
    let bridge = bridge_with_discord().await;
    let player1 = player(&bridge, 1).await;
    // A newer sign-in ends the older one: a page left open connects nothing.
    let old = start(&bridge, &player1).await;
    let new = start(&bridge, &player1).await;
    assert!(
        back(&bridge, &format!("code=good-player2&state={old}"))
            .await
            .contains("Sign-in expired")
    );
    connect_with(&bridge, &new, "player1").await;
    // Cancelled from Ember: the page then connects nothing, and the account
    // stays as it was.
    let state = start(&bridge, &player1).await;
    assert_eq!(cancel(&bridge, &player1).await.0, StatusCode::OK);
    assert!(
        back(&bridge, &format!("code=good-player2&state={state}"))
            .await
            .contains("Sign-in expired")
    );
    assert_eq!(account(&bridge, &player1).await["user_id"], PLAYER1);
    // Cancelling needs a proof made for it.
    let refused = bridge
        .client
        .post(bridge.url("/v1/auth/challenges"))
        .bearer_auth(player1.token())
        .header("content-type", "application/json")
        .body(
            json!({
                "public_key": player1.identity.public_key(),
                "action": Action::DiscordConnect,
                "method": Method::Delete,
                "path": "/v1/discord/start",
                "request_digest": "0".repeat(43),
            })
            .to_string(),
        )
        .send()
        .await
        .unwrap();
    assert_eq!(refused.status(), StatusCode::BAD_REQUEST);
}

/// Two pages ask to connect the same free account; once one is answered, the
/// other no longer describes what it would do and changes nothing.
#[tokio::test]
async fn a_page_left_open_does_not_move_an_account_connected_since() {
    let bridge = bridge_with_discord().await;
    let provider = bridge.provider(BLUMINT).await;
    let (one, two) = (player(&bridge, 1).await, player(&bridge, 2).await);
    let first = start(&bridge, &one).await;
    let second = start(&bridge, &two).await;
    let stale = back(&bridge, &format!("code=good-player1&state={first}")).await;
    let current = back(&bridge, &format!("code=good-player1&state={second}")).await;
    assert!(stale.contains("Connect this Discord account?"), "{stale}");
    assert!(
        current.contains("Connect this Discord account?"),
        "{current}"
    );
    let page = decide(&bridge, &confirmation(&current), "connect").await;
    assert!(page.contains("Discord connected"), "{page}");
    lookup(&bridge, &provider, &[PLAYER1]).await;
    let links = platform_links(&bridge).await;
    assert_eq!(
        links,
        vec![(two.id().to_string(), format!("discord:{PLAYER1}"))]
    );

    let page = decide(&bridge, &confirmation(&stale), "connect").await;
    assert!(page.contains("after this page asked"), "{page}");
    assert_eq!(account(&bridge, &one).await, Json::Null);
    assert_eq!(account(&bridge, &two).await["user_id"], PLAYER1);
    assert_eq!(platform_links(&bridge).await, links);
    // The same holds for a move question whose account moved on meanwhile.
    let third = player(&bridge, 3).await;
    let state = start(&bridge, &one).await;
    let asked = back(&bridge, &format!("code=good-player1&state={state}")).await;
    assert!(asked.contains("Move this Discord account?"), "{asked}");
    move_here(&bridge, &third, "player1").await;
    let page = decide(&bridge, &confirmation(&asked), "move").await;
    assert!(page.contains("after this page asked"), "{page}");
    assert_eq!(account(&bridge, &third).await["user_id"], PLAYER1);
    assert_eq!(account(&bridge, &one).await, Json::Null);
}

#[tokio::test]
async fn an_authorize_link_someone_else_started_connects_nothing_unless_confirmed() {
    let bridge = bridge_with_discord().await;
    let (attacker, player1) = (player(&bridge, 1).await, player(&bridge, 2).await);
    // Someone starts Connect Discord and sends the authorize link on; the
    // person who opens it signs in to Discord as themselves.
    let state = start(&bridge, &attacker).await;
    let page = back(&bridge, &format!("code=good-player1&state={state}")).await;
    assert!(
        page.contains("Connect this Discord account?")
            && page.contains(&attacker.id().fingerprint())
            && page.contains("This wasn't me"),
        "{page}"
    );
    assert_eq!(account(&bridge, &attacker).await, Json::Null);
    // The state, which the starter has, does not answer the question.
    assert!(
        decide(&bridge, &state, "connect")
            .await
            .contains("Sign-in expired")
    );
    assert_eq!(account(&bridge, &attacker).await, Json::Null);
    // This wasn't me: nothing is connected, and the question is gone.
    let asked = confirmation(&page);
    assert!(
        decide(&bridge, &asked, "refuse")
            .await
            .contains("was not connected")
    );
    assert!(
        decide(&bridge, &asked, "connect")
            .await
            .contains("Sign-in expired")
    );
    assert_eq!(account(&bridge, &attacker).await, Json::Null);
    // The account is still free for its owner's own Ember ID.
    connect(&bridge, &player1, "player1").await;
    assert_eq!(account(&bridge, &player1).await["user_id"], PLAYER1);
    // Signing in again to the Ember ID the account is already on asks nothing.
    let state = start(&bridge, &player1).await;
    let page = back(&bridge, &format!("code=good-player1&state={state}")).await;
    assert!(page.contains("Discord connected"), "{page}");
}

#[tokio::test]
async fn a_bridge_without_discord_offers_no_sign_in() {
    let bridge = Bridge::start().await;
    let (_, capabilities) = bridge.get("", "/v1/capabilities").await;
    let features = capabilities["features"].as_array().unwrap();
    assert!(!features.contains(&json!("discord")));
    assert!(features.contains(&json!("discord.accounts")));
    let player1 = player(&bridge, 1).await;
    assert_eq!(account(&bridge, &player1).await, Json::Null);
    let response = bridge
        .client
        .get(bridge.url("/v1/discord/callback?code=x&state=y"))
        .send()
        .await
        .unwrap();
    assert!(
        response
            .text()
            .await
            .unwrap()
            .contains("Discord sign-in is off")
    );
}
