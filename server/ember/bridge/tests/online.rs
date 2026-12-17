//! Only authenticated activity in a game counts; signing in, keeping a
//! session token, or opening a web page is not a heartbeat.
mod common;

use common::Bridge;
use reqwest::StatusCode;
use tokio::net::TcpListener;

#[tokio::test]
async fn game_activity_counts_ids_not_sessions_and_expires_before_the_token() {
    let bridge = Bridge::start().await;
    let mut p1 = bridge.player(1);
    let mut other_session = bridge.player(1);
    let mut p2 = bridge.player(2);
    for player in [&mut p1, &mut other_session, &mut p2] {
        bridge.open_session(player).await;
    }
    let directory = ember_bridge::testing::TempDir::new("ember-bridge-test-online");
    let state = bridge
        .state()
        .clone()
        .with_online_directory(directory.to_path_buf(), &[1; 32]);
    let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let server = ember_bridge::start(state, listener).unwrap();
    let url = format!("http://{}/v1/assignments", server.address);
    let list = |session: &str, game: &str| {
        bridge
            .client
            .get(format!("{url}{game}"))
            .bearer_auth(session)
            .send()
    };
    // A read-only session can read assignments without indicating play.
    use ember_protocol::challenge::{Action, Method};
    let reader = bridge.player(3);
    let proof = bridge
        .prove(
            &reader,
            Action::SessionCreate,
            Method::Post,
            "/v1/sessions",
            serde_json::json!({ "requested_scopes": ["self:read"] }),
        )
        .await;
    let (status, reader) = bridge
        .send_proof(&reader, Method::Post, "/v1/sessions", proof)
        .await;
    assert_eq!(status, StatusCode::CREATED);
    let path = directory.join("players");
    std::fs::write(&path, "previous process").unwrap();
    ember_bridge::maintain(&server.state).await;
    assert!(!path.exists(), "warming up must retire a previous count");
    bridge.clock.advance(135);
    let snapshot = || std::fs::read_to_string(&path).unwrap();
    assert_eq!(
        list(reader["session_token"].as_str().unwrap(), "")
            .await
            .unwrap()
            .status(),
        StatusCode::OK
    );
    assert_eq!(
        list("ems_invalid", "").await.unwrap().status(),
        StatusCode::UNAUTHORIZED
    );
    assert_eq!(
        list(p1.token(), "?game=xyz").await.unwrap().status(),
        StatusCode::OK
    );
    ember_bridge::maintain(&server.state).await;
    assert_eq!(snapshot().lines().count(), 1);
    for (player, game) in [
        (&p1, ""),
        (&other_session, ""),
        (&p1, "?game=sfxt"),
        (&p2, "?game=sfv"),
    ] {
        assert_eq!(
            list(player.token(), game).await.unwrap().status(),
            StatusCode::OK
        );
    }
    ember_bridge::maintain(&server.state).await;
    let text = snapshot();
    assert!(!text.contains(p1.id().as_str()) && !text.contains(p1.token()));
    assert_eq!(text.lines().count(), 4);
    let digest = |game: &str| {
        text.lines()
            .find_map(|line| line.strip_prefix(game))
            .unwrap()
    };
    assert_eq!(digest("usf4 "), digest("sfxt "));
    assert_ne!(digest("usf4 "), digest("sfv "));
    bridge.clock.advance(136);
    ember_bridge::maintain(&server.state).await;
    assert_eq!(snapshot().lines().count(), 1);
    assert_eq!(
        list(p2.token(), "?game=sfv").await.unwrap().status(),
        StatusCode::OK
    );
    server.abort();
}

#[tokio::test]
async fn only_new_public_results_between_recent_polls_refresh_both_players() {
    use common::{
        points::{game, sql},
        public_rooms::{open_room, player},
        supervisor,
    };
    use serde_json::json;

    let (bridge, host) = common::public_rooms::start().await;
    let p1 = player(&bridge, 1).await;
    let p2 = player(&bridge, 2).await;
    let id = open_room(&bridge, &p1, "198.51.100.1", 8).await;
    common::supervisor::report(&host, &id, 2, 1, &[]);
    let directory = ember_bridge::testing::TempDir::new("ember-bridge-test-game-activity");
    let state = bridge
        .state()
        .clone()
        .with_online_directory(directory.to_path_buf(), &[1; 32]);
    let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let server = ember_bridge::start(state, listener).unwrap();
    let state = &server.state;
    // Neither player has a linked account. The same host repeats all earlier results.
    for (rev, elapsed, games, expected) in [
        (0, 135, 0, 0), // a legacy supervisor has no revision baseline
        (1, 5, 1, 0),   // initial history and occupied seats
        (2, 5, 2, 2),   // a new result
        (3, 130, 2, 0), // the first poll is now 135 seconds old, no new result
        (4, 140, 3, 0), // backlog after a gap
        (5, 5, 4, 2),   // live again
        (6, 136, 4, 0), // expired
        (7, 5, 4, 0),   // self-play
        (8, 5, 5, 0),   // failed savepoint
        (9, 5, 5, 0),   // retry establishes a baseline, not activity
        (10, 5, 6, 0),  // entire transaction fails after recording fighters
        (11, 5, 6, 2),  // transaction commits on retry
    ] {
        bridge.clock.advance(elapsed);
        match rev {
            8 => sql(&bridge, "CREATE TRIGGER skip_games BEFORE INSERT ON rated_games BEGIN SELECT RAISE(ABORT, 'try later'); END").await,
            9 => sql(&bridge, "DROP TRIGGER skip_games").await,
            10 => sql(&bridge, "CREATE TRIGGER skip_poll BEFORE INSERT ON room_bans BEGIN SELECT RAISE(ABORT, 'try later'); END").await,
            11 => sql(&bridge, "DROP TRIGGER skip_poll").await,
            _ => {}
        }
        {
            let mut host = host.lock().unwrap();
            host.revs = rev != 0;
            let room = &mut host.rooms[0];
            let mut results: Vec<_> = (1..=games).map(|n| game(n, 0, &p1, &p2, None)).collect();
            if rev == 7 {
                results.push(game(7, 0, &p1, &p1, None));
            }
            if rev == 10 {
                room["banned"] = json!([p2.id().as_str()]);
            }
            room["games"] = json!(results);
        }
        common::supervisor::touch(&host, &id);
        ember_bridge::poll_rooms(state).await;
        ember_bridge::maintain(state).await;
        let text = std::fs::read_to_string(directory.join("players")).unwrap();
        let rows: std::collections::HashSet<_> = text.lines().skip(1).collect();
        assert_eq!(rows.len(), expected, "revision {rev}");
        assert_eq!(text.lines().count(), expected + 1);
        assert!(rows.iter().all(|line| line.starts_with("usf4 ")));
    }
    bridge.clock.advance(136);
    // This fixture has now advanced beyond the original session lifetime.
    let mut creator = bridge.player(1);
    bridge.open_session(&mut creator).await;
    let admit = |build: &str| {
        bridge
            .client
            .post(format!("http://{}/v1/rooms/{id}/tickets", server.address))
            .bearer_auth(creator.token())
            .header("x-real-ip", "198.51.100.1")
            .header("content-type", "application/json")
            .body(
                serde_json::to_vec(
                    &json!({"endpoint_id": supervisor::ENDPOINT, "build_id": build}),
                )
                .unwrap(),
            )
            .send()
    };
    assert!(!admit("different").await.unwrap().status().is_success());
    ember_bridge::maintain(state).await;
    let snapshot = || std::fs::read_to_string(directory.join("players")).unwrap();
    assert_eq!(snapshot().lines().count(), 1);
    assert_eq!(
        admit(supervisor::BUILD).await.unwrap().status(),
        StatusCode::CREATED
    );
    ember_bridge::maintain(state).await;
    assert_eq!(snapshot().lines().count(), 2);
    assert!(snapshot().lines().nth(1).unwrap().starts_with("usf4 "));
    server.abort();
}

#[tokio::test]
async fn shared_accounts_count_only_the_game_in_a_live_friends_sync() {
    use common::{friends::World, points::FRIEND, supervisor::BUILD};
    use serde_json::json;
    let world = World::start().await;
    let member = world.member(1, "100", "player1").await;
    let bridge = &world.bridge;
    let directory = ember_bridge::testing::TempDir::new("ember-bridge-test-online-friends");
    let state = bridge
        .state()
        .clone()
        .with_online_directory(directory.to_path_buf(), &[1; 32]);
    let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let server = ember_bridge::start(state, listener).unwrap();
    bridge.clock.advance(135);
    let post = |path: &str, body| {
        bridge
            .client
            .post(format!("http://{}{path}", server.address))
            .bearer_auth(member.player.token())
            .header("x-real-ip", "198.51.100.1")
            .header("content-type", "application/json")
            .body(serde_json::to_vec(&body).unwrap())
            .send()
    };
    let snapshot = || std::fs::read_to_string(directory.join("players")).unwrap();
    let cards = post("/v1/cards/lookup", json!({"cards": [{"friend": FRIEND}]}))
        .await
        .unwrap();
    assert_eq!(cards.status(), StatusCode::OK);
    for activity in ["offline", "menus"] {
        let answer = post("/v1/friends/sync", json!({
            "game":"sfv", "build_id": BUILD, "main":3, "listing":{"name":"player1", "country":"GB"},
            "presence":{"activity":activity}
        })).await.unwrap();
        assert_eq!(answer.status(), StatusCode::OK);
        ember_bridge::maintain(&server.state).await;
        let text = snapshot();
        if activity == "offline" {
            assert_eq!(text.lines().count(), 1);
        } else {
            assert_eq!(text.lines().count(), 2);
            assert!(text.lines().nth(1).unwrap().starts_with("sfv "));
        }
    }
    server.abort();
}

#[tokio::test]
async fn sfv_bridge_counts_activity_in_the_named_game() {
    // A bridge serves one game through its rooms configuration.
    let (_host, url) = common::supervisor::fake_supervisor().await;
    let bridge = Bridge::start_with(
        |config| {
            common::supervisor::enable(config, url);
            config.rooms.as_mut().unwrap().game = ember_protocol::game::Game::Sfv;
        },
        common::supervisor::secrets(),
    )
    .await;
    let mut p1 = bridge.player(1);
    let mut other_session = bridge.player(1);
    let mut p2 = bridge.player(2);
    for player in [&mut p1, &mut other_session, &mut p2] {
        bridge.open_session(player).await;
    }
    let directory = ember_bridge::testing::TempDir::new("ember-bridge-test-online-sfv");
    let state = bridge
        .state()
        .clone()
        .with_online_directory(directory.to_path_buf(), &[1; 32]);
    let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let server = ember_bridge::start(state, listener).unwrap();
    let url = format!("http://{}/v1/assignments", server.address);
    let list = |session: &str, game: &str| {
        bridge
            .client
            .get(format!("{url}{game}"))
            .bearer_auth(session)
            .send()
    };
    // A read-only session can read assignments without indicating play.
    use ember_protocol::challenge::{Action, Method};
    let reader = bridge.player(3);
    let proof = bridge
        .prove(
            &reader,
            Action::SessionCreate,
            Method::Post,
            "/v1/sessions",
            serde_json::json!({ "requested_scopes": ["self:read"] }),
        )
        .await;
    let (status, reader) = bridge
        .send_proof(&reader, Method::Post, "/v1/sessions", proof)
        .await;
    assert_eq!(status, StatusCode::CREATED);
    let path = directory.join("players");
    std::fs::write(&path, "previous process").unwrap();
    ember_bridge::maintain(&server.state).await;
    assert!(!path.exists(), "warming up must retire a previous count");
    bridge.clock.advance(135);
    let snapshot = || std::fs::read_to_string(&path).unwrap();
    assert_eq!(
        list(reader["session_token"].as_str().unwrap(), "")
            .await
            .unwrap()
            .status(),
        StatusCode::OK
    );
    // A game outside Ember's table is still a valid request here, but names
    // no game the count knows, so it is not a heartbeat.
    assert_eq!(
        list(p1.token(), "?game=xyz").await.unwrap().status(),
        StatusCode::OK
    );
    ember_bridge::maintain(&server.state).await;
    assert_eq!(snapshot().lines().count(), 1);
    for (player, game) in [
        (&p1, ""),
        (&other_session, ""),
        (&p1, "?game=usf4"),
        (&p1, "?game=sfxt"),
        (&p2, "?game=sfv"),
    ] {
        assert_eq!(
            list(player.token(), game).await.unwrap().status(),
            StatusCode::OK
        );
    }
    ember_bridge::maintain(&server.state).await;
    let text = snapshot();
    assert!(!text.contains(p1.id().as_str()) && !text.contains(p1.token()));
    let digest = |game: &str| {
        text.lines()
            .find_map(|line| line.strip_prefix(game))
            .unwrap()
    };
    // Default polls are SFV's on the SFV bridge and do not touch the SF4 or
    // SFxT entries. The same ID in different games shares only its digest.
    let usf4 = digest("usf4 ");
    assert_eq!(usf4, digest("sfxt "));
    let sfv: Vec<_> = text
        .lines()
        .filter_map(|line| line.strip_prefix("sfv "))
        .collect();
    assert_eq!(sfv.len(), 2);
    assert!(sfv.contains(&usf4));
    assert!(sfv.iter().any(|digest| *digest != usf4));
    assert_eq!(text.lines().count(), 5);
    bridge.clock.advance(136);
    ember_bridge::maintain(&server.state).await;
    assert_eq!(snapshot().lines().count(), 1);
    assert_eq!(
        list(p2.token(), "?game=sfv").await.unwrap().status(),
        StatusCode::OK
    );
    server.abort();
}

#[tokio::test]
async fn sfv_public_results_refresh_only_sfv_players() {
    use common::{
        points::{game, sql},
        public_rooms::{open_room, player},
        supervisor,
    };
    use serde_json::json;

    let (host, url) = supervisor::fake_supervisor().await;
    let bridge = Bridge::start_with(
        |config| {
            supervisor::enable(config, url);
            config.rooms.as_mut().unwrap().game = ember_protocol::game::Game::Sfv;
        },
        supervisor::secrets(),
    )
    .await;
    let p1 = player(&bridge, 1).await;
    let p2 = player(&bridge, 2).await;
    let id = open_room(&bridge, &p1, "198.51.100.1", 8).await;
    common::supervisor::report(&host, &id, 2, 1, &[]);
    let directory = ember_bridge::testing::TempDir::new("ember-bridge-test-game-activity-sfv");
    let state = bridge
        .state()
        .clone()
        .with_online_directory(directory.to_path_buf(), &[1; 32]);
    let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let server = ember_bridge::start(state, listener).unwrap();
    let state = &server.state;
    // Neither player has a linked account. The same host repeats all earlier results.
    for (rev, elapsed, games, expected) in [
        (0, 135, 0, 0), // a legacy supervisor has no revision baseline
        (1, 5, 1, 0),   // initial history and occupied seats
        (2, 5, 2, 2),   // a new result
        (3, 130, 2, 0), // the first poll is now 135 seconds old, no new result
        (4, 140, 3, 0), // backlog after a gap
        (5, 5, 4, 2),   // live again
        (6, 136, 4, 0), // expired
        (7, 5, 4, 0),   // self-play
        (8, 5, 5, 0),   // failed savepoint
        (9, 5, 5, 0),   // retry establishes a baseline, not activity
        (10, 5, 6, 0),  // entire transaction fails after recording fighters
        (11, 5, 6, 2),  // transaction commits on retry
    ] {
        bridge.clock.advance(elapsed);
        match rev {
            8 => sql(&bridge, "CREATE TRIGGER skip_games BEFORE INSERT ON rated_games BEGIN SELECT RAISE(ABORT, 'try later'); END").await,
            9 => sql(&bridge, "DROP TRIGGER skip_games").await,
            10 => sql(&bridge, "CREATE TRIGGER skip_poll BEFORE INSERT ON room_bans BEGIN SELECT RAISE(ABORT, 'try later'); END").await,
            11 => sql(&bridge, "DROP TRIGGER skip_poll").await,
            _ => {}
        }
        {
            let mut host = host.lock().unwrap();
            host.revs = rev != 0;
            let room = &mut host.rooms[0];
            let mut results: Vec<_> = (1..=games).map(|n| game(n, 0, &p1, &p2, None)).collect();
            if rev == 7 {
                results.push(game(7, 0, &p1, &p1, None));
            }
            if rev == 10 {
                room["banned"] = json!([p2.id().as_str()]);
            }
            room["games"] = json!(results);
        }
        common::supervisor::touch(&host, &id);
        ember_bridge::poll_rooms(state).await;
        ember_bridge::maintain(state).await;
        let text = std::fs::read_to_string(directory.join("players")).unwrap();
        let rows: std::collections::HashSet<_> = text.lines().skip(1).collect();
        assert_eq!(rows.len(), expected, "revision {rev}");
        assert_eq!(text.lines().count(), expected + 1);
        assert!(rows.iter().all(|line| line.starts_with("sfv ")));
    }
    bridge.clock.advance(136);
    // This fixture has now advanced beyond the original session lifetime.
    let mut creator = bridge.player(1);
    bridge.open_session(&mut creator).await;
    let admit = |build: &str| {
        bridge
            .client
            .post(format!("http://{}/v1/rooms/{id}/tickets", server.address))
            .bearer_auth(creator.token())
            .header("x-real-ip", "198.51.100.1")
            .header("content-type", "application/json")
            .body(
                serde_json::to_vec(
                    &json!({"endpoint_id": supervisor::ENDPOINT, "build_id": build}),
                )
                .unwrap(),
            )
            .send()
    };
    assert!(!admit("different").await.unwrap().status().is_success());
    ember_bridge::maintain(state).await;
    let snapshot = || std::fs::read_to_string(directory.join("players")).unwrap();
    assert_eq!(snapshot().lines().count(), 1);
    assert_eq!(
        admit(supervisor::BUILD).await.unwrap().status(),
        StatusCode::CREATED
    );
    ember_bridge::maintain(state).await;
    assert_eq!(snapshot().lines().count(), 2);
    assert!(snapshot().lines().nth(1).unwrap().starts_with("sfv "));
    server.abort();
}
