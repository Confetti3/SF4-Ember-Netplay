//! Private rooms' games (docs/design/FIGHTER_LEVELS.md, "Private rooms"): a
//! game earns points only when both of its players report it alike, within
//! the pair's sitting that public games share, and only on a bridge that
//! counts them (`rooms.private_room_points`).
mod common;

use common::{
    Bridge, Player,
    points::*,
    public_rooms::player,
    sites::connect_discord,
    supervisor::{Supervisor, enable, fake_supervisor, secrets},
};
use ember_protocol::game::Game;
use ember_protocol::levels::{PARTNER_POINTS_FEATURE, PRIVATE_GAMES_FEATURE, PRIVATE_GAMES_PATH};
use ember_protocol::skill::NO_ACCOUNT;
use reqwest::StatusCode;
use serde_json::{Value as Json_, json};

const ROOM: &str = "0123456789abcdef0123456789abcdef";

/// A bridge with public rooms, and with private rooms' games counted or not.
async fn start(counted: bool) -> (Bridge, Supervisor) {
    start_for(Game::Usf4, counted).await
}

async fn start_for(game: Game, counted: bool) -> (Bridge, Supervisor) {
    let (fake, url) = fake_supervisor().await;
    let bridge = Bridge::start_with(
        |config| {
            enable(config, url);
            let rooms = config.rooms.as_mut().unwrap();
            rooms.game = game;
            rooms.private_room_points = counted;
        },
        secrets(),
    )
    .await;
    (bridge, fake)
}

/// Two players with Discord accounts 100 and 200 on a bridge that counts
/// private games.
async fn two_players() -> (Bridge, Supervisor, Player, Player) {
    let (bridge, fake) = start(true).await;
    let (first, second) = (player(&bridge, 1).await, player(&bridge, 2).await);
    connect_discord(&bridge, "100", &first).await;
    connect_discord(&bridge, "200", &second).await;
    (bridge, fake, first, second)
}

/// One player's report of game `generation` of table 0: their seat, the
/// winning seat and player 1's and player 2's fighters.
fn report(generation: u64, seat: u8, winner: u8, fighters: Option<[u8; 2]>) -> Json_ {
    let mut report = json!({ "room": ROOM, "epoch": 1, "table": 0, "generation": generation,
        "seat": seat, "winner": winner });
    if let Some(fighters) = fighters {
        report["fighters"] = json!(fighters);
    }
    report
}

/// How many pairs have a record of games between them.
async fn pair_records(bridge: &Bridge) -> u64 {
    bridge
        .state()
        .db
        .read(|tx| Ok(tx.query_row("SELECT COUNT(*) FROM pair_records", [], |row| row.get(0))?))
        .await
        .unwrap()
}

async fn send(bridge: &Bridge, player: &Player, report: Json_) -> (StatusCode, Json_) {
    bridge
        .post(player.token(), PRIVATE_GAMES_PATH, report)
        .await
}

/// Sends `report` as `player` and answers the outcome it was given.
async fn outcome(bridge: &Bridge, player: &Player, report: Json_) -> String {
    let (status, body) = send(bridge, player, report).await;
    assert_eq!(status, StatusCode::OK, "{body}");
    body["outcome"].as_str().unwrap().to_owned()
}

#[tokio::test]
async fn two_agreeing_reports_count_the_game_for_both() {
    let (bridge, _fake, first, second) = two_players().await;
    // Player 1 (account 100) won, with fighter 3 against fighter 7.
    assert_eq!(
        outcome(&bridge, &first, report(1, 0, 0, Some([3, 7]))).await,
        "waiting"
    );
    assert_eq!(account_points(&bridge, "100").await, None);
    assert_eq!(
        outcome(&bridge, &second, report(1, 1, 0, Some([3, 7]))).await,
        "counted"
    );
    assert_eq!(account_points(&bridge, "100").await, Some((1, 1)));
    assert_eq!(account_points(&bridge, "200").await, Some((1, 0)));
    assert_eq!(fighters(&bridge, "100").await, vec![(3, 1, 1)]);
    assert_eq!(fighters(&bridge, "200").await, vec![(7, 1, 0)]);
    // Points only: no rating moved, no pair record kept.
    assert!(ratings(&bridge).await.is_empty());
    assert_eq!(pair_records(&bridge).await, 0);
    // The game is closed: neither report counts it again.
    assert_eq!(
        outcome(&bridge, &first, report(1, 0, 0, Some([3, 7]))).await,
        "closed"
    );
    assert_eq!(
        outcome(&bridge, &second, report(1, 1, 0, Some([3, 7]))).await,
        "closed"
    );
    assert_eq!(account_points(&bridge, "100").await, Some((1, 1)));

    // Player 2 wins the next game, without fighters: the accounts' points alone.
    assert_eq!(
        outcome(&bridge, &second, report(2, 1, 1, None)).await,
        "waiting"
    );
    assert_eq!(
        outcome(&bridge, &first, report(2, 0, 1, None)).await,
        "counted"
    );
    assert_eq!(account_points(&bridge, "100").await, Some((2, 1)));
    assert_eq!(account_points(&bridge, "200").await, Some((2, 1)));
    assert_eq!(fighters(&bridge, "200").await, vec![(7, 1, 0)]);
}

#[tokio::test]
async fn sfxt_private_reports_must_agree_on_both_teams() {
    let (bridge, _fake) = start_for(Game::Sfxt, true).await;
    let (p1, p2) = (player(&bridge, 1).await, player(&bridge, 2).await);
    connect_discord(&bridge, "100", &p1).await;
    connect_discord(&bridge, "200", &p2).await;
    let picks = |generation, seat, partner| {
        let mut row = report(generation, seat, 1, Some([3, 7]));
        row["game"] = json!("sfxt");
        row["partners"] = json!([partner, 54]);
        row
    };
    assert_eq!(outcome(&bridge, &p2, picks(1, 1, 28)).await, "waiting");
    assert_eq!(outcome(&bridge, &p1, picks(1, 0, 27)).await, "disagreed");
    assert_eq!(account_points(&bridge, "100").await, None);
    assert_eq!(outcome(&bridge, &p1, picks(2, 0, 28)).await, "waiting");
    assert_eq!(outcome(&bridge, &p2, picks(2, 1, 28)).await, "counted");
    assert_eq!(outcome(&bridge, &p2, picks(2, 1, 28)).await, "closed");
    assert_eq!(account_points(&bridge, "100").await, Some((1, 0)));
    assert_eq!(account_points(&bridge, "200").await, Some((1, 1)));
    assert_eq!(fighters(&bridge, "100").await, vec![(3, 1, 0), (28, 1, 0)]);
    assert_eq!(fighters(&bridge, "200").await, vec![(7, 1, 1), (54, 1, 1)]);
    // Only P1 can report partner picks. Neither order may turn that single
    // report into partner points, or discard the agreed result and leads.
    for generation in [3, 4] {
        let full = picks(generation, 0, 28);
        let mut old = picks(generation, 1, 28);
        old.as_object_mut().unwrap().remove("partners");
        let mut reports = [(&p1, full), (&p2, old)];
        if generation == 4 {
            reports.reverse();
        }
        let [(first, a), (second, b)] = reports;
        assert_eq!(outcome(&bridge, first, a).await, "waiting");
        assert_eq!(outcome(&bridge, second, b).await, "counted");
        assert_eq!(
            outcome(&bridge, &p2, picks(generation, 1, 28)).await,
            "closed"
        );
    }
    assert_eq!(account_points(&bridge, "100").await, Some((3, 0)));
    assert_eq!(account_points(&bridge, "200").await, Some((3, 3)));
    assert_eq!(fighters(&bridge, "100").await, vec![(3, 3, 0), (28, 1, 0)]);
    assert_eq!(fighters(&bridge, "200").await, vec![(7, 3, 3), (54, 1, 1)]);
    assert!(ratings(&bridge).await.is_empty());
}

#[tokio::test]
async fn reports_that_disagree_count_nothing() {
    let (bridge, _fake, first, second) = two_players().await;
    // Each says they won; then the fighters differ; then both claim seat 0.
    for (generation, mine, theirs) in [
        (
            1,
            report(1, 0, 0, Some([3, 7])),
            report(1, 1, 1, Some([3, 7])),
        ),
        (
            2,
            report(2, 0, 0, Some([3, 7])),
            report(2, 1, 0, Some([3, 8])),
        ),
        (3, report(3, 0, 0, None), report(3, 0, 0, None)),
    ] {
        assert_eq!(
            outcome(&bridge, &first, mine).await,
            "waiting",
            "{generation}"
        );
        assert_eq!(
            outcome(&bridge, &second, theirs).await,
            "disagreed",
            "{generation}"
        );
        // A third report finds the game closed.
        assert_eq!(
            outcome(&bridge, &first, report(generation, 1, 0, None)).await,
            "closed"
        );
    }
    assert_eq!(account_points(&bridge, "100").await, None);
    assert_eq!(account_points(&bridge, "200").await, None);
}

#[tokio::test]
async fn one_report_alone_counts_nothing() {
    let (bridge, _fake, first, _second) = two_players().await;
    assert_eq!(
        outcome(&bridge, &first, report(1, 0, 0, None)).await,
        "waiting"
    );
    // Sent again, it still waits for the other player's.
    assert_eq!(
        outcome(&bridge, &first, report(1, 0, 0, None)).await,
        "waiting"
    );
    assert_eq!(account_points(&bridge, "100").await, None);
}

#[tokio::test]
async fn two_ember_ids_of_one_account_count_nothing() {
    let (bridge, _fake, first, _second) = two_players().await;
    let third = player(&bridge, 3).await;
    assert_eq!(
        outcome(&bridge, &first, report(1, 0, 0, None)).await,
        "waiting"
    );
    // Account 100 signs in again from a third Ember ID, which takes it over.
    common::seed::move_discord(bridge.state(), "100", third.id().as_str()).await;
    assert_eq!(
        outcome(&bridge, &third, report(1, 1, 0, None)).await,
        "disagreed"
    );
    assert_eq!(account_points(&bridge, "100").await, None);
}

#[tokio::test]
async fn the_sitting_cap_is_shared_with_public_games() {
    let (bridge, fake, first, second) = two_players().await;
    let room_id = common::public_rooms::open_room(&bridge, &first, "198.51.100.1", 8).await;
    common::supervisor::report(&fake, &room_id, 2, 1, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    // Seven public games, then two private ones: the eighth game of the
    // sitting counts, the ninth earns nothing.
    play(
        &bridge,
        &fake,
        &room_id,
        (1..=7)
            .map(|generation| game(generation, 0, &first, &second, None))
            .collect(),
    )
    .await;
    assert_eq!(account_points(&bridge, "100").await, Some((7, 7)));
    // The game that earned points is counted; the one past the cap is
    // answered as capped, not as counted.
    for (generation, answer) in [(1, "counted"), (2, "capped")] {
        assert_eq!(
            outcome(&bridge, &first, report(generation, 0, 0, None)).await,
            "waiting"
        );
        assert_eq!(
            outcome(&bridge, &second, report(generation, 1, 0, None)).await,
            answer
        );
    }
    assert_eq!(account_points(&bridge, "100").await, Some((8, 8)));
    assert_eq!(account_points(&bridge, "200").await, Some((8, 0)));
}

#[tokio::test]
async fn a_bridge_that_does_not_count_them_has_no_route() {
    let (bridge, _fake) = start(false).await;
    let first = player(&bridge, 1).await;
    connect_discord(&bridge, "100", &first).await;
    let (status, _) = send(&bridge, &first, report(1, 0, 0, None)).await;
    assert_eq!(status, StatusCode::NOT_FOUND);
}

#[tokio::test]
async fn partner_points_are_offered_only_for_counted_sfxt_games() {
    for game in [Game::Usf4, Game::Sfv, Game::Sfxt] {
        for counted in [false, true] {
            let (bridge, _fake) = start_for(game, counted).await;
            let first = player(&bridge, 1).await;
            let (status, capabilities) = bridge.get(first.token(), "/v1/capabilities").await;
            assert_eq!(status, StatusCode::OK);
            let features = capabilities["features"].as_array().unwrap();
            assert_eq!(features.contains(&json!(PRIVATE_GAMES_FEATURE)), counted);
            assert_eq!(
                features.contains(&json!(PARTNER_POINTS_FEATURE)),
                counted && game == Game::Sfxt
            );
        }
    }
}

#[tokio::test]
async fn a_report_needs_an_account_and_the_bridges_game_and_fighters() {
    let (bridge, _fake, first, _second) = two_players().await;
    let (status, body) = send(&bridge, &first, report(1, 0, 0, Some([3, 200]))).await;
    assert_eq!(status, StatusCode::BAD_REQUEST, "{body}");
    // USF4's roster is 44 fighters: 44 is not one of them.
    let (status, body) = send(&bridge, &first, report(1, 0, 0, Some([3, 44]))).await;
    assert_eq!(status, StatusCode::BAD_REQUEST, "{body}");
    // This bridge counts USF4's games: another game's report is refused, not
    // counted as USF4's.
    let mut sfxt = report(1, 0, 0, None);
    sfxt["game"] = json!("sfxt");
    let (status, body) = send(&bridge, &first, sfxt).await;
    assert_eq!(status, StatusCode::BAD_REQUEST, "{body}");
    let stranger = player(&bridge, 4).await;
    let (status, body) = send(&bridge, &stranger, report(1, 0, 0, None)).await;
    assert_eq!(status, StatusCode::FORBIDDEN, "{body}");
    // The refusal names its reason.
    assert_eq!(body["error"]["details"]["reason"], NO_ACCOUNT, "{body}");
}
