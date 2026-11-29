//! Moderation's people side (docs/design/MODERATION.md, "Who was in a room,
//! finding a player, reports"), through the routes: a player reports another
//! the room admitted with them, by the card the room shows; moderators list a
//! room's admitted players, find a player and read the report queue, and one
//! on the desk sets a player's reports aside.
mod common;

use common::{
    Bridge, Player,
    moderation::{Desk, MODERATOR, OTHER_PLAYER, PLAYER, member, start},
    public_rooms::{open_room, reason, send},
    supervisor::{BUILD, ENDPOINT, Supervisor, report},
};
use ember_protocol::{
    moderation::LOG_PATH,
    moderation_people::{DISMISS_PATH, NOT_TOGETHER, PLAYERS_PATH, REPORTS_PATH, admitted_path},
};
use reqwest::{Method, StatusCode};
use serde_json::{Value as Json, json};

/// Admits `player` to `room_id` and answers the card token its ticket carries.
async fn admit(bridge: &Bridge, player: &Player, ip: &str, room_id: &str) -> String {
    let body = json!({ "endpoint_id": ENDPOINT, "build_id": BUILD, "card": true });
    let path = format!("/v1/rooms/{room_id}/tickets");
    let (status, admission) =
        send(bridge, Method::POST, player.token(), ip, &path, Some(body)).await;
    assert_eq!(status, StatusCode::CREATED, "{admission}");
    admission["ticket"]["ticket"]["card"]
        .as_str()
        .unwrap()
        .to_owned()
}

/// A room `host` opened and went into, that anyone may now ask a ticket to,
/// and the card the room shows of its host.
async fn hosted_room(bridge: &Bridge, supervisor: &Supervisor, host: &Player) -> (String, String) {
    let room_id = open_room(bridge, host, "198.51.100.3", 4).await;
    let card = admit(bridge, host, "198.51.100.3", &room_id).await;
    report(supervisor, &room_id, 1, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    (room_id, card)
}

async fn file(bridge: &Bridge, reporter: &Player, room_id: &str, card: &str) -> (StatusCode, Json) {
    let body = json!({ "room_id": room_id, "card": card, "reason_code": "hate" });
    bridge.post(reporter.token(), REPORTS_PATH, body).await
}

#[tokio::test]
async fn a_player_reports_another_the_room_admitted_and_a_moderator_sets_it_aside() {
    let (bridge, supervisor, _guild) = start().await;
    let moderator = member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let other = member(&bridge, 4, OTHER_PLAYER).await;
    let (room_id, host_card) = hosted_room(&bridge, &supervisor, &host).await;
    let host_id = host.id().as_str().to_owned();
    let other_id = other.id().as_str().to_owned();

    // Before the room admitted the reporter, and of oneself, nothing is filed.
    let (status, refused) = file(&bridge, &other, &room_id, &host_card).await;
    assert_eq!(status, StatusCode::FORBIDDEN, "{refused}");
    assert_eq!(reason(&refused), NOT_TOGETHER);
    admit(&bridge, &other, "198.51.100.4", &room_id).await;
    let (status, refused) = file(&bridge, &host, &room_id, &host_card).await;
    assert_eq!(status, StatusCode::BAD_REQUEST, "{refused}");
    // A card the bridge never issued, a room that is no room, and no session.
    let (status, _) = file(&bridge, &other, &room_id, "c1.never-issued").await;
    assert_eq!(status, StatusCode::BAD_REQUEST);
    let (status, _) = file(&bridge, &other, "room", &host_card).await;
    assert_eq!(status, StatusCode::BAD_REQUEST);
    let unsigned = bridge
        .client
        .post(bridge.url(REPORTS_PATH))
        .send()
        .await
        .unwrap();
    assert_eq!(unsigned.status(), StatusCode::UNAUTHORIZED);

    // Filed once, however often it is sent.
    for _ in 0..2 {
        let (status, filed) = file(&bridge, &other, &room_id, &host_card).await;
        assert_eq!(status, StatusCode::NO_CONTENT, "{filed}");
    }

    // Only moderators read the queue, the room's players and the search.
    let players = admitted_path(&room_id);
    let search = format!("{PLAYERS_PATH}?q={PLAYER}");
    for path in [REPORTS_PATH, players.as_str(), search.as_str()] {
        let (status, _) = bridge.get(other.token(), path).await;
        assert_eq!(status, StatusCode::FORBIDDEN, "{path}");
        let unsigned = bridge.client.get(bridge.url(path)).send().await.unwrap();
        assert_eq!(unsigned.status(), StatusCode::UNAUTHORIZED, "{path}");
    }
    let (status, queue) = bridge.get(moderator.token(), REPORTS_PATH).await;
    assert_eq!(status, StatusCode::OK, "{queue}");
    let reported = &queue["reported"];
    assert_eq!(reported.as_array().unwrap().len(), 1);
    assert_eq!(reported[0]["player"]["ember_id"], host_id.as_str());
    assert_eq!(reported[0]["player"]["discord"], PLAYER);
    assert_eq!(reported[0]["player"]["in_force"], false);
    assert_eq!(
        (&reported[0]["reporters"], &reported[0]["reports"]),
        (&json!(1), &json!(1))
    );
    assert_eq!(reported[0]["room_id"], room_id.as_str());
    assert_eq!(
        reported[0]["reasons"],
        json!([{ "reason_code": "hate", "count": 1 }])
    );
    // The queue says how many reported, never who.
    assert!(!queue.to_string().contains(&other_id), "{queue}");

    let (_, admitted) = bridge.get(moderator.token(), &players).await;
    let listed: Vec<&str> = admitted["players"]
        .as_array()
        .unwrap()
        .iter()
        .map(|admitted| admitted["player"]["ember_id"].as_str().unwrap())
        .collect();
    assert_eq!(listed.len(), 2, "{admitted}");
    assert!(listed.contains(&host_id.as_str()) && listed.contains(&other_id.as_str()));
    let (_, found) = bridge.get(moderator.token(), &search).await;
    assert_eq!(found["players"][0]["ember_id"], host_id.as_str(), "{found}");
    let (status, _) = bridge
        .get(moderator.token(), &format!("{PLAYERS_PATH}?q=p"))
        .await;
    assert_eq!(status, StatusCode::BAD_REQUEST);
    let (status, _) = bridge.get(moderator.token(), &admitted_path("room")).await;
    assert_eq!(status, StatusCode::NOT_FOUND);

    // Setting reports aside is a change: from the desk, with a reason, once.
    let dismissal = json!({ "ember_id": host_id, "reason": "Looked into it: nothing there." });
    let (status, _) = bridge
        .post(moderator.token(), DISMISS_PATH, dismissal.clone())
        .await;
    assert_eq!(status, StatusCode::FORBIDDEN);
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (status, done) = desk.post(&bridge, DISMISS_PATH, dismissal.clone()).await;
    assert_eq!(status, StatusCode::NO_CONTENT, "{done}");
    let (_, queue) = desk.get(&bridge, REPORTS_PATH).await;
    assert_eq!(queue["reported"], json!([]));
    let (_, log) = desk.get(&bridge, LOG_PATH).await;
    assert_eq!(
        log["entries"][0]["what"],
        json!({ "act": "set_aside_reports", "ember_id": host_id })
    );
    assert_eq!(
        log["entries"][0]["reason"],
        "Looked into it: nothing there."
    );
    let (status, _) = desk.post(&bridge, DISMISS_PATH, dismissal).await;
    assert_eq!(status, StatusCode::NOT_FOUND);
}

#[tokio::test]
async fn a_player_files_ten_reports_a_day() {
    let (bridge, supervisor, _guild) = start().await;
    let host = member(&bridge, 3, PLAYER).await;
    let other = member(&bridge, 4, OTHER_PLAYER).await;
    let (room_id, host_card) = hosted_room(&bridge, &supervisor, &host).await;
    admit(&bridge, &other, "198.51.100.4", &room_id).await;
    for _ in 0..10 {
        let (status, filed) = file(&bridge, &other, &room_id, &host_card).await;
        assert_eq!(status, StatusCode::NO_CONTENT, "{filed}");
    }
    let (status, _) = file(&bridge, &other, &room_id, &host_card).await;
    assert_eq!(status, StatusCode::TOO_MANY_REQUESTS);
    // The host has sent none: theirs is refused for what it says, not for the count.
    let (status, _) = file(&bridge, &host, &room_id, &host_card).await;
    assert_eq!(status, StatusCode::BAD_REQUEST);
}
