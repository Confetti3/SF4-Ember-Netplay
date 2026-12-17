//! Points: the games a public room host reports earn each player's account
//! points and fighter points beside the rating, every game of a battle
//! counts, the repeat cap holds for every pair, and a room member's card token
//! opens another player's card, public whether or not they take part in
//! ranking, for seven days. Its migrations' tests are in `levels_migrations.rs`.
mod common;

use common::{
    Bridge,
    points::*,
    public_rooms::{open_room, player, send, start},
    sites::connect_discord,
    supervisor::report,
};
use ember_protocol::levels::{CARD_VALID_SECS, POINTS_PATH, is_card_token};
use reqwest::{Method, StatusCode};
use serde_json::{Value as Json_, json};

#[tokio::test]
async fn each_players_fighter_earns_points_from_a_game() {
    let (bridge, fake, room_id, first, second) = two_players().await;
    let unlinked = player(&bridge, 3).await;
    assert_eq!(
        own(&bridge, &first).await,
        json!({ "points": "counted", "fighters": [],
            "account": { "points": 0, "games": 0, "wins": 0, "tier": 0, "floor": 0, "next": 100 } })
    );
    assert_eq!(
        own(&bridge, &unlinked).await,
        json!({ "points": "no_account" })
    );

    play(
        &bridge,
        &fake,
        &room_id,
        vec![game(1, 0, &first, &second, Some([3, 7]))],
    )
    .await;
    assert_eq!(
        own(&bridge, &first).await,
        json!({ "points": "counted",
            "account": { "points": 2, "games": 1, "wins": 1, "tier": 0, "floor": 0, "next": 100 },
            "fighters": [
            { "fighter": 3, "points": 2, "games": 1, "wins": 1, "tier": 0, "floor": 0, "next": 50 }] })
    );
    assert_eq!(
        own(&bridge, &second).await,
        json!({ "points": "counted",
            "account": { "points": 1, "games": 1, "wins": 0, "tier": 0, "floor": 0, "next": 100 },
            "fighters": [
            { "fighter": 7, "points": 1, "games": 1, "wins": 0, "tier": 0, "floor": 0, "next": 50 }] })
    );
    // The poll after reports the same game: it counted once.
    ember_bridge::poll_rooms(bridge.state()).await;
    assert_eq!(fighters(&bridge, "100").await, vec![(3, 1, 1)]);
    assert_eq!(account_points(&bridge, "100").await, Some((1, 1)));

    // A second win on another fighter, then more games on the first: a win is 2 points.
    play(
        &bridge,
        &fake,
        &room_id,
        vec![
            game(2, 0, &first, &second, Some([0, 7])),
            game(3, 0, &first, &second, Some([3, 7])),
            game(4, 0, &first, &second, Some([3, 7])),
        ],
    )
    .await;
    assert_eq!(
        own(&bridge, &first).await["fighters"],
        json!([
            { "fighter": 0, "points": 2, "games": 1, "wins": 1, "tier": 0, "floor": 0, "next": 50 },
            { "fighter": 3, "points": 6, "games": 3, "wins": 3, "tier": 0, "floor": 0, "next": 50 }])
    );
    // The account counts every game, the fighters each their own.
    assert_eq!(
        own(&bridge, &first).await["account"],
        json!({ "points": 8, "games": 4, "wins": 4, "tier": 0, "floor": 0, "next": 100 })
    );
    // A game with a fighter who has no Discord account counts for nobody.
    play(
        &bridge,
        &fake,
        &room_id,
        vec![game(5, 0, &first, &unlinked, Some([3, 1]))],
    )
    .await;
    assert_eq!(fighters(&bridge, "100").await, vec![(0, 1, 1), (3, 3, 3)]);
}

#[tokio::test]
async fn every_game_of_a_battle_played_on_in_place_counts() {
    let (bridge, fake, room_id, first, second) = two_players().await;
    // Three games of one battle: the same table and generation. A host lists
    // its recent games on every poll, so each poll sees one more.
    let battle: Vec<Json_> = (0..3)
        .map(|index| game(1, index, &first, &second, Some([3, 7])))
        .collect();
    let mut before = 1500.0;
    for seen in 1..=battle.len() {
        play(&bridge, &fake, &room_id, battle[..seen].to_vec()).await;
        let rating = ratings(&bridge).await[0].1;
        assert!(rating > before, "game {seen}: {rating} after {before}");
        before = rating;
        assert_eq!(
            fighters(&bridge, "100").await,
            vec![(3, seen as u64, seen as u64)]
        );
    }

    // A host from before 1.6.0 says nothing of the game in its battle: a
    // second game of a battle reads as its first, as it always did.
    let old = game(2, 0, &first, &second, None);
    play(&bridge, &fake, &room_id, vec![old.clone()]).await;
    let rated = ratings(&bridge).await;
    play(&bridge, &fake, &room_id, vec![old.clone(), old]).await;
    assert_eq!(ratings(&bridge).await, rated);
}

#[tokio::test]
async fn past_eight_games_in_a_sitting_a_game_earns_no_points_of_either_kind() {
    let (bridge, fake, room_id, first, second) = two_players().await;
    let sitting: Vec<Json_> = (1..=9)
        .map(|generation| game(generation, 0, &first, &second, Some([3, 7])))
        .collect();
    play(&bridge, &fake, &room_id, sitting).await;
    assert_eq!(fighters(&bridge, "100").await, vec![(3, 8, 8)]);
    assert_eq!(fighters(&bridge, "200").await, vec![(7, 8, 0)]);
    // The account's points stop at the same game.
    assert_eq!(account_points(&bridge, "100").await, Some((8, 8)));
    assert_eq!(account_points(&bridge, "200").await, Some((8, 0)));
    // The pair's record counts every game.
    let record: (String, String, u64, u64) = bridge
        .state()
        .db
        .read(|tx| {
            Ok(tx.query_row(
                "SELECT first, second, first_wins, second_wins FROM pair_records",
                [],
                |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?, row.get(3)?)),
            )?)
        })
        .await
        .unwrap();
    assert_eq!(record, ("100".into(), "200".into(), 9, 0));

    // Three hours without a game end the sitting.
    bridge.clock.advance(3 * 60 * 60 + 1);
    play(
        &bridge,
        &fake,
        &room_id,
        vec![game(10, 0, &second, &first, Some([7, 3]))],
    )
    .await;
    assert_eq!(fighters(&bridge, "100").await, vec![(3, 9, 8)]);
    assert_eq!(fighters(&bridge, "200").await, vec![(7, 9, 1)]);
    assert_eq!(account_points(&bridge, "100").await, Some((9, 8)));
    assert_eq!(account_points(&bridge, "200").await, Some((9, 1)));
}

/// One room's games are counted in a savepoint of their own: a room whose
/// game the database refuses loses that poll's games alone, and the poll goes
/// on to count every other room's. The refused games are counted once the
/// database takes them, as the host reports them again.
#[tokio::test]
async fn a_room_whose_game_fails_leaves_the_other_rooms_counted() {
    let (bridge, fake, refused_room, first, second) = two_players().await;
    let (third, fourth) = (player(&bridge, 3).await, player(&bridge, 4).await);
    connect_discord(&bridge, "300", &third).await;
    connect_discord(&bridge, "400", &fourth).await;
    let healthy_room = open_room(&bridge, &third, "198.51.100.3", 8).await;
    report(&fake, &healthy_room, 2, 1, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    // The first room's pair record is refused, as a row the schema refuses.
    sql(
        &bridge,
        "CREATE TEMP TRIGGER refuse_pair BEFORE INSERT ON pair_records
         WHEN NEW.first = '100' BEGIN SELECT RAISE(ABORT, 'refused by the test'); END;",
    )
    .await;
    {
        let mut fake = fake.lock().unwrap();
        for (room_id, games) in [
            (
                &refused_room,
                vec![game(1, 0, &first, &second, Some([3, 7]))],
            ),
            (
                &healthy_room,
                vec![game(1, 0, &third, &fourth, Some([5, 9]))],
            ),
        ] {
            let room = fake
                .rooms
                .iter_mut()
                .find(|room| room["room_id"] == room_id.as_str())
                .expect("the supervisor hosts the room");
            room["games"] = Json_::Array(games);
        }
    }
    ember_bridge::poll_rooms(bridge.state()).await;
    // Nothing of the refused room's game stayed, not even its key.
    assert!(fighters(&bridge, "100").await.is_empty());
    assert_eq!(account_points(&bridge, "100").await, None);
    // The other room, polled after it, counted.
    assert_eq!(fighters(&bridge, "300").await, vec![(5, 1, 1)]);
    assert_eq!(fighters(&bridge, "400").await, vec![(9, 1, 0)]);

    sql(&bridge, "DROP TRIGGER refuse_pair").await;
    ember_bridge::poll_rooms(bridge.state()).await;
    assert_eq!(fighters(&bridge, "100").await, vec![(3, 1, 1)]);
    assert_eq!(fighters(&bridge, "200").await, vec![(7, 1, 0)]);
    // And the other room's game counted once.
    assert_eq!(fighters(&bridge, "300").await, vec![(5, 1, 1)]);
}

#[tokio::test]
async fn a_game_without_fighters_is_rated_and_earns_account_points_only() {
    let (bridge, fake, room_id, first, second) = two_players().await;
    play(
        &bridge,
        &fake,
        &room_id,
        vec![game(1, 0, &first, &second, None)],
    )
    .await;
    let rated = ratings(&bridge).await;
    assert_eq!(rated.len(), 2);
    assert!(fighters(&bridge, "100").await.is_empty());
    let levels = own(&bridge, &first).await;
    assert_eq!(levels["fighters"], json!([]));
    assert_eq!(
        levels["account"],
        json!({ "points": 2, "games": 1, "wins": 1, "tier": 0, "floor": 0, "next": 100 })
    );
    assert_eq!(account_points(&bridge, "200").await, Some((1, 0)));

    // Fighters outside the roster, or not two of them: the game does not
    // read, so it is skipped alone.
    play(
        &bridge,
        &fake,
        &room_id,
        vec![
            game(2, 0, &first, &second, Some([44, 3])),
            json!({ "table": 0, "generation": 3, "winner": first.id().as_str(),
            "loser": second.id().as_str(), "fighters": [3] }),
        ],
    )
    .await;
    assert_eq!(ratings(&bridge).await, rated);
    assert!(fighters(&bridge, "100").await.is_empty());
    assert_eq!(account_points(&bridge, "100").await, Some((1, 1)));
}

#[tokio::test]
async fn only_valid_sfxt_teams_refresh_the_two_playing_ids() {
    let (bridge, host, id, first, second) = two_players().await;
    sql(&bridge, "UPDATE rooms SET game = 'sfxt'").await;
    let directory = ember_bridge::testing::TempDir::new("ember-bridge-test-team-activity");
    let state = bridge
        .state()
        .clone()
        .with_online_directory(directory.to_path_buf(), &[1; 32]);
    bridge.clock.advance(135);
    host.lock().unwrap().revs = true;
    common::supervisor::touch(&host, &id);
    ember_bridge::poll_rooms(&state).await;
    for (partner, expected) in [(55, 0), (54, 2)] {
        bridge.clock.advance(5);
        let mut result = game(1, 0, &first, &second, Some([3, 7]));
        result["partners"] = json!([28, partner]);
        host.lock().unwrap().rooms[0]["games"] = json!([result]);
        common::supervisor::touch(&host, &id);
        ember_bridge::poll_rooms(&state).await;
        ember_bridge::maintain(&state).await;
        let text = std::fs::read_to_string(directory.join("players")).unwrap();
        assert_eq!(text.lines().count(), expected + 1);
        assert!(text.lines().skip(1).all(|line| line.starts_with("sfxt ")));
    }
}

#[tokio::test]
async fn sfxt_counts_a_team_once_and_each_distinct_fighter_once() {
    let (bridge, fake, room_id, first, second) = two_players().await;
    let mut won = game(1, 0, &first, &second, Some([3, 7]));
    won["partners"] = json!([28, 54]);
    // No other game's room accepts team credit, even for in-range fighters.
    let mut other = won.clone();
    other["partners"] = json!([28, 4]);
    play(&bridge, &fake, &room_id, vec![other]).await;
    assert_eq!(account_points(&bridge, "100").await, None);
    sql(&bridge, "UPDATE rooms SET game = 'sfxt'").await;
    let mut reverse = game(1, 1, &second, &first, Some([7, 3]));
    reverse["partners"] = json!([54, 28]);
    let mut invalid = game(2, 0, &first, &second, Some([3, 7]));
    invalid["partners"] = json!([28, 55]);
    play(
        &bridge,
        &fake,
        &room_id,
        vec![won.clone(), reverse, won, invalid],
    )
    .await;
    assert_eq!(account_points(&bridge, "100").await, Some((2, 1)));
    assert_eq!(account_points(&bridge, "200").await, Some((2, 1)));
    assert_eq!(fighters(&bridge, "100").await, vec![(3, 2, 1), (28, 2, 1)]);
    assert_eq!(fighters(&bridge, "200").await, vec![(7, 2, 1), (54, 2, 1)]);
    let mut repeated = game(3, 0, &first, &second, Some([3, 7]));
    repeated["partners"] = json!([28, 7]);
    play(&bridge, &fake, &room_id, vec![repeated]).await;
    assert_eq!(fighters(&bridge, "100").await, vec![(3, 2, 1), (28, 2, 1)]);
    assert_eq!(account_points(&bridge, "100").await, Some((2, 1)));
    assert_eq!(account_points(&bridge, "200").await, Some((2, 1)));
}

/// SFV's roster has 45 fighters (`rooms::roster`): in an SFV room the 45th,
/// index 44, is counted like any other fighter.
#[tokio::test]
async fn an_sfv_rooms_45th_fighter_is_counted() {
    let (bridge, fake, room_id, first, second) = two_players().await;
    sql(&bridge, "UPDATE rooms SET game = 'sfv'").await;
    play(
        &bridge,
        &fake,
        &room_id,
        vec![game(1, 0, &first, &second, Some([44, 3]))],
    )
    .await;
    assert_eq!(account_points(&bridge, "100").await, Some((1, 1)));
    assert_eq!(fighters(&bridge, "100").await.len(), 1);
}

/// Production and staging since 2026-11-09 hold the shared library's 057 to
/// 059, which put `game` at the head of the rating tables' keys, and SFV rows
/// beside USF4's. This bridge rates and reads USF4's alone and never touches
/// SFV's: a second game updates the same rows (the conflict targets name the
/// game), and the SFV rows keep what they held.
#[tokio::test]
async fn usf4_games_are_rated_beside_sfv_rows_and_leave_them_alone() {
    let (bridge, fake, room_id, first, second) = two_players().await;
    sql(
        &bridge,
        "INSERT INTO skill_ratings (game, discord_user_id, rating, deviation, volatility, band, played_at)
           VALUES ('sfv', '100', 1900.0, 60.0, 0.06, 8, 5000), ('sfv', '200', 1100.0, 60.0, 0.06, 2, 5000);
         INSERT INTO ranking_choices (game, discord_user_id, ranked, changed_at, name, country)
           VALUES ('sfv', '100', 0, 5000, 'Player 1', NULL);
         INSERT INTO rated_pairs (game, first, second, games, played_at)
           VALUES ('sfv', '100', '200', 4, 5000);",
    )
    .await;
    let sfv = |bridge: &Bridge| {
        let state = bridge.state().clone();
        async move {
            state
                .db
                .read(|tx| {
                    let mut statement = tx.prepare(
                        "SELECT discord_user_id || ':' || rating || ':' || band FROM skill_ratings
                         WHERE game = 'sfv'
                         UNION ALL SELECT first || ':' || second || ':' || games FROM rated_pairs
                         WHERE game = 'sfv'
                         UNION ALL SELECT discord_user_id || ':' || ranked FROM ranking_choices
                         WHERE game = 'sfv' ORDER BY 1",
                    )?;
                    let rows = statement
                        .query_map([], |row| row.get::<_, String>(0))?
                        .collect::<rusqlite::Result<Vec<_>>>()?;
                    Ok(rows)
                })
                .await
                .unwrap()
        }
    };
    let before = sfv(&bridge).await;
    assert_eq!(before.len(), 4);

    play(
        &bridge,
        &fake,
        &room_id,
        vec![game(1, 0, &first, &second, Some([3, 7]))],
    )
    .await;
    play(
        &bridge,
        &fake,
        &room_id,
        vec![
            game(1, 0, &first, &second, Some([3, 7])),
            game(2, 0, &second, &first, Some([7, 3])),
        ],
    )
    .await;
    // Two games: each USF4 rating written once and updated once, the sitting counted twice.
    let usf4: (i64, i64) = {
        let state = bridge.state().clone();
        state
            .db
            .read(|tx| {
                Ok(tx.query_row(
                    "SELECT (SELECT COUNT(*) FROM skill_ratings WHERE game = 'usf4'),
                            (SELECT games FROM rated_pairs WHERE game = 'usf4' AND first = '100' AND second = '200')",
                    [],
                    |row| Ok((row.get(0)?, row.get(1)?)),
                )?)
            })
            .await
            .unwrap()
    };
    assert_eq!(usf4, (2, 2));
    assert_eq!(account_points(&bridge, "100").await, Some((2, 1)));
    // A USF4 player's own points and class read USF4's rating, not SFV's.
    assert_eq!(own(&bridge, &first).await["points"], json!("counted"));
    assert_eq!(sfv(&bridge).await, before);
}

#[tokio::test]
async fn a_player_who_does_not_take_part_earns_points_and_shows_them() {
    let (bridge, fake, room_id, first, second) = two_players().await;
    sql(
        &bridge,
        "INSERT INTO ranking_choices (discord_user_id, ranked) VALUES ('200', 0)",
    )
    .await;
    play(
        &bridge,
        &fake,
        &room_id,
        vec![game(1, 0, &first, &second, Some([3, 7]))],
    )
    .await;
    // No rating moved; both accounts and both fighters counted.
    assert!(ratings(&bridge).await.is_empty());
    assert_eq!(
        own(&bridge, &second).await,
        json!({ "points": "counted",
            "account": { "points": 1, "games": 1, "wins": 0, "tier": 0, "floor": 0, "next": 100 },
            "fighters": [
            { "fighter": 7, "points": 1, "games": 1, "wins": 0, "tier": 0, "floor": 0, "next": 50 }] })
    );

    // A card is public: others see the points of a player who does not take
    // part as of one who does, and the games and wins behind them.
    let (first_card, second_card) = (
        token(&bridge, &first, &room_id).await,
        token(&bridge, &second, &room_id).await,
    );
    let mut seen = cards(
        &bridge,
        &second,
        json!([{ "card": first_card }, { "card": second_card }]),
    )
    .await;
    // The caller's record against the other player, and none against themselves.
    assert_eq!(take_versus(&mut seen), vec![Some((0, 1)), None]);
    assert_eq!(
        seen,
        json!([
            { "account": { "points": 2, "tier": 0 },
              "fighters": [{ "fighter": 3, "points": 2, "tier": 0 }], "relation": "none",
              "awards": { "games": 1, "wins": 1, "best_streak": 1 } },
            { "account": { "points": 1, "tier": 0 },
              "fighters": [{ "fighter": 7, "points": 1, "tier": 0 }], "relation": "none",
              "awards": { "games": 1, "wins": 0 } }])
    );
}

/// Takes the caller's record against each player out of `seen` (the cards of
/// a look-up) and returns them as (won, lost), None for a card without one:
/// when they last played is the bridge's clock, so it is only checked to be set.
fn take_versus(seen: &mut Json_) -> Vec<Option<(u64, u64)>> {
    seen.as_array_mut()
        .unwrap()
        .iter_mut()
        .map(|card| {
            let record = card.as_object_mut()?.remove("versus")?;
            assert!(record["last_at"].as_u64().unwrap() > 0, "{record}");
            Some((
                record["won"].as_u64().unwrap(),
                record["lost"].as_u64().unwrap(),
            ))
        })
        .collect()
}

/// Sets Discord account `account`'s account points directly.
async fn set_account_points(bridge: &Bridge, account: &'static str, games: u64, wins: u64) {
    bridge
        .state()
        .db
        .write(move |tx| {
            tx.execute(
                "INSERT OR REPLACE INTO account_points
                   (discord_user_id, games, wins, first_at, played_at)
                 VALUES (?1, ?2, ?3, 1729468800, 1729468800)",
                rusqlite::params![account, games, wins],
            )?;
            Ok(())
        })
        .await
        .unwrap();
}

#[tokio::test]
async fn account_points_use_their_own_tier_thresholds() {
    let (bridge, _fake, room_id, first, second) = two_players().await;
    // (games, wins) -> (points, tier, floor, next), at and just under each
    // threshold: 100, 400, 1200 and 3000.
    for (games, wins, tier, floor, next) in [
        (60, 39, 0, 0, Some(100)),
        (60, 40, 1, 100, Some(400)),
        (200, 199, 1, 100, Some(400)),
        (200, 200, 2, 400, Some(1200)),
        (600, 599, 2, 400, Some(1200)),
        (600, 600, 3, 1200, Some(3000)),
        (1500, 1499, 3, 1200, Some(3000)),
        (1500, 1500, 4, 3000, None),
        (9000, 3000, 4, 3000, None),
    ] {
        set_account_points(&bridge, "100", games, wins).await;
        let points = games + wins;
        let mut want = json!({ "points": points, "games": games, "wins": wins,
            "tier": tier, "floor": floor });
        if let Some(next) = next {
            want["next"] = json!(next);
        }
        assert_eq!(own(&bridge, &first).await["account"], want);
        // The card carries the points and the same tier.
        let card = token(&bridge, &first, &room_id).await;
        assert_eq!(
            cards(&bridge, &second, json!([{ "card": card }])).await[0]["account"],
            json!({ "points": points, "tier": tier })
        );
    }
}

#[tokio::test]
async fn a_card_token_rides_in_a_ticket_that_asks_and_opens_for_seven_days() {
    let (bridge, fake, room_id, first, second) = two_players().await;
    play(
        &bridge,
        &fake,
        &room_id,
        vec![game(1, 0, &first, &second, Some([3, 7]))],
    )
    .await;

    // A build that does not ask gets the ticket it always got.
    assert!(
        ticket(&bridge, &second, &room_id, false)
            .await
            .get("card")
            .is_none()
    );
    let joined = token(&bridge, &second, &room_id).await;
    assert!(is_card_token(&joined), "{joined}");
    // A fresh token each join, naming the same player.
    let rejoined = token(&bridge, &second, &room_id).await;
    assert_ne!(joined, rejoined);
    let card = json!({ "account": { "points": 1, "tier": 0 },
        "fighters": [{ "fighter": 7, "points": 1, "tier": 0 }], "relation": "none",
        "awards": { "games": 1, "wins": 0 } });
    let mut seen = cards(
        &bridge,
        &first,
        json!([{ "card": joined }, { "card": rejoined }, { "friend": FRIEND }]),
    )
    .await;
    assert_eq!(
        take_versus(&mut seen),
        vec![Some((1, 0)), Some((1, 0)), None]
    );
    assert_eq!(seen, json!([card, card, null]));
    // A joiner without a Discord account gets no token.
    let unlinked = player(&bridge, 3).await;
    report(&fake, &room_id, 3, 1, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    assert!(
        ticket(&bridge, &unlinked, &room_id, true)
            .await
            .get("card")
            .is_none()
    );

    // Seven days from issue, and not a second more. The clock stands still,
    // so the token issued exactly a week ago is still a week old when read.
    bridge.clock.freeze();
    let now = bridge.state().now();
    let (week_old, older) = (
        sealed(&bridge, 0x01, 200, now - CARD_VALID_SECS),
        sealed(&bridge, 0x01, 200, now - CARD_VALID_SECS - 60),
    );
    // Sealed by this bridge for another purpose, or by another bridge.
    let other_purpose = sealed(&bridge, 0x02, 200, now);
    let other_bridge = start().await.0;
    let foreign = sealed(&other_bridge, 0x01, 200, now);
    let mut seen = cards(
        &bridge,
        &first,
        json!([
            { "card": week_old }, { "card": older }, { "card": other_purpose }, { "card": foreign }
        ]),
    )
    .await;
    assert_eq!(take_versus(&mut seen), vec![Some((1, 0)), None, None, None]);
    assert_eq!(seen, json!([card, null, null, null]));

    // The account no longer connected: its token names nobody.
    sql(
        &bridge,
        "DELETE FROM discord_accounts WHERE user_id = '200'",
    )
    .await;
    assert_eq!(
        cards(&bridge, &first, json!([{ "card": joined }])).await,
        json!([null])
    );
}

#[tokio::test]
async fn a_look_up_takes_one_to_sixteen_well_formed_selectors() {
    let (bridge, _fake, _room_id, first, _second) = two_players().await;
    let token = sealed(&bridge, 0x01, 200, bridge.state().now());
    assert_eq!(
        cards(&bridge, &first, json!(vec![json!({ "card": token }); 16])).await,
        json!(vec![
            json!({ "account": { "points": 0, "tier": 0 }, "fighters": [], "relation": "none" });
            16
        ])
    );
    for bad in [
        json!([]),
        json!(vec![json!({ "card": token }); 17]),
        json!([{ "card": "c1.not a token" }]),
        json!([{ "card": token, "friend": FRIEND }]),
        json!([{ "level": 3 }]),
    ] {
        let (status, body) = lookup(&bridge, &first, bad.clone()).await;
        assert_eq!(status, StatusCode::BAD_REQUEST, "{bad}: {body}");
    }
}

/// Own points and card look-ups are limited apart, and by Discord account: a
/// busy room's look-ups never cost a player their own points, and the same
/// account on a new Ember ID does not start a fresh budget.
#[tokio::test]
async fn own_points_and_look_ups_are_limited_apart_by_discord_account() {
    let (bridge, _fake, _room_id, first, _second) = two_players().await;
    let token = sealed(&bridge, 0x01, 200, bridge.state().now());
    for _ in 0..120 {
        cards(&bridge, &first, json!([{ "card": token }])).await;
    }
    let (status, _) = lookup(&bridge, &first, json!([{ "card": token }])).await;
    assert_eq!(status, StatusCode::TOO_MANY_REQUESTS);
    // Their own points are still answered, 30 times in ten minutes.
    for _ in 0..30 {
        own(&bridge, &first).await;
    }
    let (status, _) = send(
        &bridge,
        Method::GET,
        first.token(),
        "198.51.100.7",
        POINTS_PATH,
        None,
    )
    .await;
    assert_eq!(status, StatusCode::TOO_MANY_REQUESTS);

    // The same Discord account on another Ember ID has spent the same budget.
    let moved = player(&bridge, 3).await;
    sql(
        &bridge,
        "DELETE FROM discord_accounts WHERE user_id = '100'",
    )
    .await;
    connect_discord(&bridge, "100", &moved).await;
    let (status, _) = lookup(&bridge, &moved, json!([{ "card": token }])).await;
    assert_eq!(status, StatusCode::TOO_MANY_REQUESTS);
    // A player without one is limited by their Ember ID.
    let unlinked = player(&bridge, 4).await;
    assert_eq!(
        cards(&bridge, &unlinked, json!([{ "card": token }])).await,
        json!([null])
    );
}

/// Whether `bridge` lists `points` among its capabilities.
async fn offers_levels(bridge: &Bridge) -> bool {
    let response = bridge
        .client
        .get(bridge.url("/v1/capabilities"))
        .send()
        .await
        .unwrap();
    let (status, body) = common::read(response).await;
    assert_eq!(status, StatusCode::OK, "{body}");
    body["features"]
        .as_array()
        .unwrap()
        .contains(&json!("points"))
}

#[tokio::test]
async fn levels_are_offered_with_public_rooms_and_answer_404_without() {
    let (rooms, _fake) = start().await;
    assert!(offers_levels(&rooms).await);

    let bridge = Bridge::start().await;
    assert!(!offers_levels(&bridge).await);
    let caller = player(&bridge, 1).await;
    let (status, _) = send(
        &bridge,
        Method::GET,
        caller.token(),
        "198.51.100.7",
        POINTS_PATH,
        None,
    )
    .await;
    assert_eq!(status, StatusCode::NOT_FOUND);
    let (status, _) = lookup(&bridge, &caller, json!([{ "friend": FRIEND }])).await;
    assert_eq!(status, StatusCode::NOT_FOUND);
}
