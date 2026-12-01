//! The ranking routes: a player's own standing, their choice to take part
//! and the board of classes. Choices belong to the Discord account; a player
//! who does not take part has no class anywhere and their games count for
//! neither fighter.
mod common;

use common::{
    Bridge, Player,
    public_rooms::{open_room, player, send},
    sites::connect_discord,
    supervisor::{BUILD, ENDPOINT, Supervisor, enable, fake_supervisor, report, secrets},
};
use reqwest::{Method, StatusCode};
use serde_json::{Value as Json_, json};

const ME: &str = "/v1/ranking/me";
const BOARD: &str = "/v1/ranking/board";
const PUBLIC_BOARD: &str = "/v1/ranking/board/public";
const DAY: i64 = 24 * 60 * 60;

async fn start(show: bool) -> (Bridge, Supervisor) {
    let (fake, url) = fake_supervisor().await;
    let bridge = Bridge::start_with(
        |config| {
            enable(config, url);
            config.rooms.as_mut().unwrap().skill_badges = show;
        },
        secrets(),
    )
    .await;
    (bridge, fake)
}

async fn call(
    bridge: &Bridge,
    player: &Player,
    method: Method,
    path: &str,
    body: Option<Json_>,
) -> (StatusCode, Json_) {
    send(bridge, method, player.token(), "198.51.100.7", path, body).await
}

async fn standing(bridge: &Bridge, player: &Player) -> Json_ {
    let (status, standing) = call(bridge, player, Method::GET, ME, None).await;
    assert_eq!(status, StatusCode::OK, "{standing}");
    standing
}

async fn choose(bridge: &Bridge, player: &Player, choice: Json_) -> (StatusCode, Json_) {
    call(bridge, player, Method::PUT, ME, Some(choice)).await
}

async fn board(bridge: &Bridge, player: &Player) -> Json_ {
    let (status, board) = call(bridge, player, Method::GET, BOARD, None).await;
    assert_eq!(status, StatusCode::OK, "{board}");
    board["players"].clone()
}

/// The board as the embernetplay.link rankings page reads it, with no credential.
async fn public_board(bridge: &Bridge) -> (StatusCode, Json_) {
    let request = bridge.client.get(bridge.url(PUBLIC_BOARD)).send();
    common::read(request.await.unwrap()).await
}

fn listed(name: &str, country: &str) -> Json_ {
    json!({ "ranked": true, "listing": { "name": name, "country": country } })
}

/// Gives Discord account `account` a rating in the middle of `band`, shown
/// last, settled (or not) and last played `days_ago`.
async fn rate(bridge: &Bridge, account: &str, deviation: f64, band: u8, days_ago: i64) {
    let played_at = bridge.state().now() as i64 - days_ago * DAY;
    let rating = 837.5 + 125.0 * f64::from(band);
    let account = account.to_owned();
    bridge
        .state()
        .db
        .write(move |tx| {
            tx.execute(
                "INSERT INTO skill_ratings
                     (discord_user_id, rating, deviation, volatility, band, played_at)
                 VALUES (?1, ?2, ?3, 0.06, ?4, ?5)",
                rusqlite::params![account, rating, deviation, band, played_at],
            )?;
            Ok(())
        })
        .await
        .unwrap();
}

/// `rate` in `game`'s rating.
async fn rate_game(
    bridge: &Bridge,
    game: &str,
    account: &str,
    deviation: f64,
    band: u8,
    days_ago: i64,
) {
    let played_at = bridge.state().now() as i64 - days_ago * DAY;
    let rating = 1050.0 + 100.0 * f64::from(band);
    let (game, account) = (game.to_owned(), account.to_owned());
    bridge
        .state()
        .db
        .write(move |tx| {
            tx.execute(
                "INSERT INTO skill_ratings
                     (game, discord_user_id, rating, deviation, volatility, band, played_at)
                 VALUES (?1, ?2, ?3, ?4, 0.06, ?5, ?6)",
                rusqlite::params![game, account, rating, deviation, band, played_at],
            )?;
            Ok(())
        })
        .await
        .unwrap();
}

/// Forgets the class last shown for `account`, as if every ticket so far
/// came while it was placing.
async fn shown_placing(bridge: &Bridge, account: &str) {
    let account = account.to_owned();
    bridge
        .state()
        .db
        .write(move |tx| {
            tx.execute(
                "UPDATE skill_ratings SET band = 0 WHERE discord_user_id = ?1",
                [account],
            )?;
            Ok(())
        })
        .await
        .unwrap();
}

/// Every stored rating, by Discord account.
async fn ratings(bridge: &Bridge) -> Vec<(String, f64)> {
    bridge
        .state()
        .db
        .read(|tx| {
            let mut statement = tx.prepare(
                "SELECT discord_user_id, rating FROM skill_ratings ORDER BY discord_user_id",
            )?;
            let rows = statement
                .query_map([], |row| Ok((row.get(0)?, row.get(1)?)))?
                .collect::<rusqlite::Result<Vec<_>>>()?;
            Ok(rows)
        })
        .await
        .unwrap()
}

/// The badge in `player`'s ticket for `room_id`.
async fn ticket_badge(bridge: &Bridge, player: &Player, room_id: &str) -> Json_ {
    let body = json!({ "endpoint_id": ENDPOINT, "build_id": BUILD, "skill_badge": true });
    let path = format!("/v1/rooms/{room_id}/tickets");
    let (status, admission) = call(bridge, player, Method::POST, &path, Some(body)).await;
    assert_eq!(status, StatusCode::CREATED, "{admission}");
    admission["ticket"]["ticket"]
        .get("badge")
        .cloned()
        .unwrap_or(Json_::Null)
}

fn report_game(fake: &Supervisor, room_id: &str, generation: u64, winner: &Player, loser: &Player) {
    let mut fake = fake.lock().unwrap();
    let room = fake
        .rooms
        .iter_mut()
        .find(|room| room["room_id"] == room_id)
        .expect("the supervisor hosts the room");
    room["games"] = json!([{ "table": 0, "generation": generation,
        "winner": winner.id().as_str(), "loser": loser.id().as_str() }]);
}

#[tokio::test]
async fn a_standing_says_where_the_player_is() {
    let (bridge, _fake) = start(true).await;
    let (none, placing, settled, faint) = (
        player(&bridge, 1).await,
        player(&bridge, 2).await,
        player(&bridge, 3).await,
        player(&bridge, 4).await,
    );
    assert_eq!(
        standing(&bridge, &none).await,
        json!({ "ranking": "no_account" })
    );

    connect_discord(&bridge, "200", &placing).await;
    assert_eq!(
        standing(&bridge, &placing).await,
        json!({ "ranking": "ranked", "badge": { "band": 0, "settled": false } })
    );

    connect_discord(&bridge, "300", &settled).await;
    rate(&bridge, "300", 60.0, 5, 0).await;
    let (status, chosen) = choose(&bridge, &settled, listed("Player 3", "GB")).await;
    assert_eq!(status, StatusCode::OK, "{chosen}");
    assert_eq!(
        chosen,
        json!({ "ranking": "ranked", "badge": { "band": 5, "settled": true },
            "listing": { "name": "Player 3", "country": "GB" } })
    );

    // Over a year without a game: the class shows faint.
    connect_discord(&bridge, "400", &faint).await;
    rate(&bridge, "400", 60.0, 7, 600).await;
    assert_eq!(
        standing(&bridge, &faint).await["badge"],
        json!({ "band": 7, "settled": false })
    );
}

#[tokio::test]
async fn opting_out_hides_the_class_stops_rating_and_keeps_the_rating() {
    let (bridge, fake) = start(true).await;
    let (mut first, second) = (player(&bridge, 1).await, player(&bridge, 2).await);
    connect_discord(&bridge, "100", &first).await;
    connect_discord(&bridge, "200", &second).await;
    let room_id = open_room(&bridge, &first, "198.51.100.1", 8).await;
    report(&fake, &room_id, 2, 1, &[]);
    report_game(&fake, &room_id, 1, &first, &second);
    ember_bridge::poll_rooms(bridge.state()).await;
    let rated = ratings(&bridge).await;
    assert_eq!(rated.len(), 2);

    let (status, out) = choose(&bridge, &first, json!({ "ranked": false })).await;
    assert_eq!(status, StatusCode::OK, "{out}");
    assert_eq!(out, json!({ "ranking": "opted_out", "change_in": DAY }));
    // No class on a ticket, and a game with them counts for neither fighter.
    assert_eq!(ticket_badge(&bridge, &first, &room_id).await, Json_::Null);
    report_game(&fake, &room_id, 2, &second, &first);
    ember_bridge::poll_rooms(bridge.state()).await;
    assert_eq!(ratings(&bridge).await, rated);

    // Coming back at once is refused; a day later the same rating resumes.
    let (status, refused) = choose(&bridge, &first, listed("Player 1", "FR")).await;
    assert_eq!(status, StatusCode::CONFLICT, "{refused}");
    assert_eq!(refused["error"]["details"]["reason"], "choice_too_soon");
    bridge.clock.advance(DAY);
    bridge.open_session(&mut first).await;
    let (status, back) = choose(&bridge, &first, listed("Player 1", "FR")).await;
    assert_eq!(status, StatusCode::OK, "{back}");
    assert_eq!(back["ranking"], "ranked");
    assert_eq!(ratings(&bridge).await, rated);
    report_game(&fake, &room_id, 3, &first, &second);
    ember_bridge::poll_rooms(bridge.state()).await;
    assert!(ratings(&bridge).await[0].1 > rated[0].1);
}

#[tokio::test]
async fn the_listing_changes_freely_and_needs_a_discord_account() {
    let (bridge, _fake) = start(true).await;
    let (linked, unlinked) = (player(&bridge, 1).await, player(&bridge, 2).await);
    connect_discord(&bridge, "100", &linked).await;
    for name in ["Player 1", "Player 1 again"] {
        let (status, chosen) = choose(&bridge, &linked, listed(name, "JP")).await;
        assert_eq!(status, StatusCode::OK, "{chosen}");
        assert_eq!(chosen["listing"]["name"], name);
        assert!(chosen.get("change_in").is_none(), "{chosen}");
    }
    let (status, refused) = choose(&bridge, &unlinked, listed("Player 2", "JP")).await;
    assert_eq!(status, StatusCode::FORBIDDEN, "{refused}");
    assert_eq!(refused["error"]["details"]["reason"], "no_discord_account");
    // A listing is a player name and a two-letter country, only while taking part.
    for invalid in [
        listed(" Player 1", "JP"),
        listed("Player 1", "jp"),
        json!({ "ranked": false, "listing": { "name": "Player 1" } }),
        json!({ "ranked": true, "rating": 1500 }),
    ] {
        let (status, refused) = choose(&bridge, &linked, invalid.clone()).await;
        assert_eq!(status, StatusCode::BAD_REQUEST, "{invalid} {refused}");
    }
}

#[tokio::test]
async fn the_board_lists_settled_classes_of_listed_players_highest_first() {
    let (bridge, _fake) = start(true).await;
    let mut players = Vec::new();
    for byte in 1..=8u8 {
        let player = player(&bridge, byte).await;
        connect_discord(&bridge, &byte.to_string(), &player).await;
        players.push(player);
    }
    // 1 and 2 share a class; 2 played more recently. 3 is higher.
    rate(&bridge, "1", 60.0, 5, 3).await;
    rate(&bridge, "2", 60.0, 5, 1).await;
    rate(&bridge, "3", 60.0, 8, 2).await;
    // Still placing, faint, unlisted, and opted out: none are on it.
    rate(&bridge, "4", 300.0, 0, 0).await;
    rate(&bridge, "5", 60.0, 9, 600).await;
    rate(&bridge, "6", 60.0, 9, 0).await;
    rate(&bridge, "7", 60.0, 9, 0).await;
    // 8 settled after its last ticket, which still showed it placing: it is
    // on the board with the class its next ticket would show.
    rate(&bridge, "8", 60.0, 6, 4).await;
    shown_placing(&bridge, "8").await;
    for (index, player) in players.iter().enumerate() {
        if index == 5 {
            continue;
        }
        let name = format!("Player {}", index + 1);
        let (status, chosen) = choose(&bridge, player, listed(&name, "US")).await;
        assert_eq!(status, StatusCode::OK, "{chosen}");
    }
    let (status, out) = choose(&bridge, &players[6], json!({ "ranked": false })).await;
    assert_eq!(status, StatusCode::OK, "{out}");

    let entry = |name: &str, band: u8, own: bool| {
        let mut entry = json!({ "listing": { "name": name, "country": "US" }, "band": band });
        if own {
            entry["own"] = json!(true);
        }
        entry
    };
    assert_eq!(
        board(&bridge, &players[0]).await,
        json!([
            entry("Player 3", 8, false),
            entry("Player 8", 6, false),
            entry("Player 2", 5, false),
            entry("Player 1", 5, true)
        ])
    );

    // The web page sees the same board with nobody's entry as its own.
    let (status, public) = public_board(&bridge).await;
    assert_eq!(status, StatusCode::OK, "{public}");
    assert_eq!(public["shown"], json!(true));
    assert!(public["listed_at"].as_u64().is_some(), "{public}");
    assert_eq!(
        public["players"],
        json!([
            entry("Player 3", 8, false),
            entry("Player 8", 6, false),
            entry("Player 2", 5, false),
            entry("Player 1", 5, false)
        ])
    );

    // It is read again only after 15 s, however often it is asked for.
    let (status, renamed) = choose(&bridge, &players[2], listed("Player 3b", "US")).await;
    assert_eq!(status, StatusCode::OK, "{renamed}");
    let (_, again) = public_board(&bridge).await;
    assert_eq!(again, public);
    bridge.clock.advance(14);
    let (_, held) = public_board(&bridge).await;
    assert_eq!(held, public);
    bridge.clock.advance(1);
    let (_, later) = public_board(&bridge).await;
    assert_eq!(later["players"][0], entry("Player 3b", 8, false));
}

#[tokio::test]
async fn a_full_board_keeps_the_lowest_classes_on_the_web_page() {
    let (bridge, _fake) = start(true).await;
    // A D player who last played a while ago: last on any board.
    let low = player(&bridge, 1).await;
    connect_discord(&bridge, "1", &low).await;
    rate(&bridge, "1", 60.0, 1, 30).await;
    let (status, chosen) = choose(&bridge, &low, listed("Low", "US")).await;
    assert_eq!(status, StatusCode::OK, "{chosen}");
    // As many Masters as Ember's own board can hold, all listed.
    let now = bridge.state().now() as i64;
    bridge
        .state()
        .db
        .write(move |tx| {
            for index in 0..ember_protocol::skill::MAX_BOARD {
                let account = format!("m{index}");
                let ember_id = format!("ember-board-{index}");
                tx.execute(
                    "INSERT INTO identities (ember_id, public_key, created_at) VALUES (?1, ?2, ?3)",
                    rusqlite::params![ember_id, format!("key-{index}"), now],
                )?;
                tx.execute(
                    "INSERT INTO discord_accounts (user_id, ember_id, username, connected_at)
                     VALUES (?1, ?2, ?1, ?3)",
                    rusqlite::params![account, ember_id, now],
                )?;
                tx.execute(
                    "INSERT INTO skill_ratings
                         (discord_user_id, rating, deviation, volatility, band, played_at)
                     VALUES (?1, 1950.0, 60.0, 0.06, 9, ?2)",
                    rusqlite::params![account, now - DAY],
                )?;
                tx.execute(
                    "INSERT INTO ranking_choices (discord_user_id, ranked, name, country)
                     VALUES (?1, 1, ?2, 'US')",
                    rusqlite::params![account, format!("Master {index}")],
                )?;
            }
            Ok(())
        })
        .await
        .unwrap();
    let max = ember_protocol::skill::MAX_BOARD;

    // The web page lists everyone, the D player last.
    let (status, public) = public_board(&bridge).await;
    assert_eq!(status, StatusCode::OK, "{public}");
    let players = public["players"].as_array().unwrap();
    assert_eq!(players.len(), max + 1);
    assert_eq!(
        players[max],
        json!({ "listing": { "name": "Low", "country": "US" }, "band": 1 })
    );

    // Ember's own board stays within what games accept, and the D player
    // still finds themselves on it, in place of the last Master.
    let own = board(&bridge, &low).await;
    let own = own.as_array().unwrap();
    assert_eq!(own.len(), max);
    assert_eq!(
        own[max - 1],
        json!({ "listing": { "name": "Low", "country": "US" }, "band": 1, "own": true })
    );
    assert!(own[..max - 1].iter().all(|entry| entry["band"] == json!(9)));
}

#[tokio::test]
async fn while_classes_are_hidden_nothing_shows_but_the_choice_holds() {
    let (bridge, _fake) = start(false).await;
    let first = player(&bridge, 1).await;
    connect_discord(&bridge, "100", &first).await;
    rate(&bridge, "100", 60.0, 5, 0).await;
    let (status, chosen) = choose(&bridge, &first, listed("Player 1", "DE")).await;
    assert_eq!(status, StatusCode::OK, "{chosen}");
    assert_eq!(
        chosen,
        json!({ "ranking": "ranked", "listing": { "name": "Player 1", "country": "DE" } })
    );
    assert_eq!(board(&bridge, &first).await, json!([]));
    // The web page can tell hidden classes from an empty board.
    let (status, public) = public_board(&bridge).await;
    assert_eq!(status, StatusCode::OK, "{public}");
    assert_eq!(public["shown"], json!(false));
    assert_eq!(public["players"], json!([]));
}

/// The public board of `query` (`""` or `"?game=..."`).
async fn public_board_of(bridge: &Bridge, query: &str) -> (StatusCode, Json_) {
    let request = bridge
        .client
        .get(bridge.url(&format!("{PUBLIC_BOARD}{query}")))
        .send();
    common::read(request.await.unwrap()).await
}

#[tokio::test]
async fn each_game_has_its_own_standing_choice_and_board() {
    let (bridge, _fake) = start(true).await;
    let (first, second) = (player(&bridge, 1).await, player(&bridge, 2).await);
    connect_discord(&bridge, "100", &first).await;
    connect_discord(&bridge, "200", &second).await;
    // The first player is B+ in SF4 (band 6) and band 8 in SFV; the second
    // has an SFV rating alone.
    rate(&bridge, "100", 60.0, 6, 0).await;
    rate_game(&bridge, "sfv", "100", 60.0, 8, 1).await;
    rate_game(&bridge, "sfv", "200", 60.0, 3, 0).await;
    let sfv_me = format!("{ME}?game=sfv");

    // Each game's listing is its own; SF4's routes name no game, as before.
    let (status, sf4) = choose(&bridge, &first, listed("Player 1", "GB")).await;
    assert_eq!(status, StatusCode::OK, "{sf4}");
    let (status, sfv) = call(
        &bridge,
        &first,
        Method::PUT,
        &sfv_me,
        Some(listed("Player 1 SFV", "JP")),
    )
    .await;
    assert_eq!(status, StatusCode::OK, "{sfv}");
    assert_eq!(
        sfv,
        json!({ "ranking": "ranked", "badge": { "band": 8, "settled": true },
            "listing": { "name": "Player 1 SFV", "country": "JP" } })
    );
    assert_eq!(
        standing(&bridge, &first).await,
        json!({ "ranking": "ranked", "badge": { "band": 6, "settled": true },
            "listing": { "name": "Player 1", "country": "GB" } })
    );
    let (status, again) = call(&bridge, &first, Method::GET, &sfv_me, None).await;
    assert_eq!(status, StatusCode::OK, "{again}");
    assert_eq!(again, sfv);
    // `game=usf4` is SF4's said out loud.
    let (_, said) = call(
        &bridge,
        &first,
        Method::GET,
        &format!("{ME}?game=usf4"),
        None,
    )
    .await;
    assert_eq!(said, standing(&bridge, &first).await);

    // The second player stops taking part in SFV only: SF4 is as it was, and
    // its choice may still change today.
    let (status, out) = call(
        &bridge,
        &second,
        Method::PUT,
        &sfv_me,
        Some(json!({ "ranked": false })),
    )
    .await;
    assert_eq!(status, StatusCode::OK, "{out}");
    assert_eq!(out, json!({ "ranking": "opted_out", "change_in": DAY }));
    assert_eq!(
        standing(&bridge, &second).await,
        json!({ "ranking": "ranked", "badge": { "band": 0, "settled": false } })
    );
    let (status, sf4_out) = choose(&bridge, &second, json!({ "ranked": false })).await;
    assert_eq!(status, StatusCode::OK, "{sf4_out}");
    let (status, refused) = call(
        &bridge,
        &second,
        Method::PUT,
        &sfv_me,
        Some(listed("Player 2", "US")),
    )
    .await;
    assert_eq!(status, StatusCode::CONFLICT, "{refused}");

    // Each board lists its game's classes under its game's listing.
    let entry = |name: &str, country: &str, band: u8, own: bool| {
        let mut entry = json!({ "listing": { "name": name, "country": country }, "band": band });
        if own {
            entry["own"] = json!(true);
        }
        entry
    };
    assert_eq!(
        board(&bridge, &first).await,
        json!([entry("Player 1", "GB", 6, true)])
    );
    let (status, sfv_board) = call(
        &bridge,
        &second,
        Method::GET,
        &format!("{BOARD}?game=sfv"),
        None,
    )
    .await;
    assert_eq!(status, StatusCode::OK, "{sfv_board}");
    assert_eq!(
        sfv_board["players"],
        json!([entry("Player 1 SFV", "JP", 8, false)])
    );

    // The public boards too, each cached apart: asking for one never
    // answers with the other's.
    let (status, public_sf4) = public_board_of(&bridge, "").await;
    assert_eq!(status, StatusCode::OK, "{public_sf4}");
    assert_eq!(
        public_sf4["players"],
        json!([entry("Player 1", "GB", 6, false)])
    );
    let (status, public_sfv) = public_board_of(&bridge, "?game=sfv").await;
    assert_eq!(status, StatusCode::OK, "{public_sfv}");
    assert_eq!(public_sfv["shown"], json!(true));
    assert_eq!(
        public_sfv["players"],
        json!([entry("Player 1 SFV", "JP", 8, false)])
    );
    assert_eq!(public_board_of(&bridge, "?game=usf4").await.1, public_sf4);
    assert_eq!(public_board_of(&bridge, "").await.1, public_sf4);

    // A game the bridge does not know is not a request, on any route.
    for path in [
        format!("{ME}?game=sf6"),
        format!("{BOARD}?game=sf6"),
        format!("{ME}?game="),
    ] {
        let (status, body) = call(&bridge, &first, Method::GET, &path, None).await;
        assert_eq!(status, StatusCode::BAD_REQUEST, "{path}: {body}");
    }
    let (status, _) = call(
        &bridge,
        &first,
        Method::PUT,
        &format!("{ME}?game=SFV"),
        Some(json!({ "ranked": true })),
    )
    .await;
    assert_eq!(status, StatusCode::BAD_REQUEST);
    assert_eq!(
        public_board_of(&bridge, "?game=sf6").await.0,
        StatusCode::BAD_REQUEST
    );
}

/// An SFV Ember build ID, which holds slashes.
const SFV_BUILD: &str = "sfv-ember/13173604/0.2/8dafe602f7615d90";

/// SFV's rated accounts.
async fn sfv_rated(bridge: &Bridge) -> Vec<String> {
    bridge
        .state()
        .db
        .read(|tx| {
            let mut statement = tx.prepare(
                "SELECT discord_user_id FROM skill_ratings WHERE game = 'sfv' ORDER BY discord_user_id",
            )?;
            let rows = statement
                .query_map([], |row| row.get(0))?
                .collect::<rusqlite::Result<Vec<_>>>()?;
            Ok(rows)
        })
        .await
        .unwrap()
}

#[tokio::test]
async fn a_player_out_of_usf4s_ranking_is_out_of_another_games_until_they_choose_there() {
    let (bridge, fake) = start(true).await;
    let (first, second) = (player(&bridge, 1).await, player(&bridge, 2).await);
    connect_discord(&bridge, "100", &first).await;
    connect_discord(&bridge, "200", &second).await;
    rate_game(&bridge, "sfv", "100", 60.0, 7, 0).await;
    let sfv_me = format!("{ME}?game=sfv");
    // The first player stops taking part in USF4.
    let (status, out) = choose(&bridge, &first, json!({ "ranked": false })).await;
    assert_eq!(status, StatusCode::OK, "{out}");

    // With no choice of their own in SFV, they are out of it too: no class,
    // and nothing to wait for before choosing there.
    let (status, sfv) = call(&bridge, &first, Method::GET, &sfv_me, None).await;
    assert_eq!(status, StatusCode::OK, "{sfv}");
    assert_eq!(sfv, json!({ "ranking": "opted_out" }));
    let (status, room) = common::public_rooms::create_room_with(
        &bridge,
        &first,
        "198.51.100.1",
        json!({ "name": "SFV room", "capacity": 8, "build_id": SFV_BUILD, "game": "sfv" }),
    )
    .await;
    assert_eq!(status, StatusCode::CREATED, "{room}");
    let room_id = room["room_id"].as_str().unwrap().to_owned();
    report(&fake, &room_id, 2, 1, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    let ticket = json!({ "endpoint_id": ENDPOINT, "build_id": SFV_BUILD, "skill_badge": true,
        "game": "sfv" });
    let path = format!("/v1/rooms/{room_id}/tickets");
    let (status, admission) =
        call(&bridge, &first, Method::POST, &path, Some(ticket.clone())).await;
    assert_eq!(status, StatusCode::CREATED, "{admission}");
    assert!(
        admission["ticket"]["ticket"].get("badge").is_none(),
        "{admission}"
    );
    // A game with them in SFV counts for neither fighter.
    report_game(&fake, &room_id, 1, &first, &second);
    ember_bridge::poll_rooms(bridge.state()).await;
    assert_eq!(sfv_rated(&bridge).await, vec!["100".to_owned()]);
    let untouched = ratings(&bridge).await;

    // Their own choice in SFV wins, at once: they take part there, and SFV's
    // games count again, while USF4 stays out for the day.
    let (status, back) = call(
        &bridge,
        &first,
        Method::PUT,
        &sfv_me,
        Some(listed("Player 1", "FR")),
    )
    .await;
    assert_eq!(status, StatusCode::OK, "{back}");
    assert_eq!(back["ranking"], "ranked");
    assert_eq!(back["badge"], json!({ "band": 7, "settled": true }));
    // Read on the clock after the USF4 choice, so a second may have passed.
    let usf4 = standing(&bridge, &first).await;
    assert_eq!(usf4["ranking"], "opted_out", "{usf4}");
    let change_in = usf4["change_in"].as_i64().unwrap_or_default();
    assert!((DAY - 1..=DAY).contains(&change_in), "{usf4}");
    assert_eq!(
        usf4.as_object().map(|standing| standing.len()),
        Some(2),
        "{usf4}"
    );
    let (_, admission) = call(&bridge, &first, Method::POST, &path, Some(ticket)).await;
    assert_eq!(
        admission["ticket"]["ticket"]["badge"],
        json!({ "band": 7, "settled": true })
    );
    report_game(&fake, &room_id, 2, &first, &second);
    ember_bridge::poll_rooms(bridge.state()).await;
    assert_eq!(
        sfv_rated(&bridge).await,
        vec!["100".to_owned(), "200".to_owned()]
    );
    assert_eq!(ratings(&bridge).await.len(), untouched.len() + 1);

    // And a player who stops in SFV alone stays in USF4: the second player's
    // USF4 standing still takes part.
    let (status, _) = call(
        &bridge,
        &second,
        Method::PUT,
        &sfv_me,
        Some(json!({ "ranked": false })),
    )
    .await;
    assert_eq!(status, StatusCode::OK);
    assert_eq!(standing(&bridge, &second).await["ranking"], "ranked");
}

#[tokio::test]
async fn a_bridge_without_public_rooms_has_no_ranking() {
    let bridge = Bridge::start().await;
    let first = player(&bridge, 1).await;
    for (method, path) in [(Method::GET, ME), (Method::PUT, ME), (Method::GET, BOARD)] {
        let body = (method == Method::PUT).then(|| json!({ "ranked": false }));
        let (status, _) = call(&bridge, &first, method, path, body).await;
        assert_eq!(status, StatusCode::NOT_FOUND, "{path}");
    }
    assert_eq!(public_board(&bridge).await.0, StatusCode::NOT_FOUND);
    let (_, capabilities) = bridge.get(first.token(), "/v1/capabilities").await;
    let features = capabilities["features"].as_array().unwrap();
    assert!(
        !features.contains(&json!("ranking")) && !features.contains(&json!("ranking_games")),
        "{capabilities}"
    );
}

#[tokio::test]
async fn a_bridge_with_public_rooms_offers_ranking() {
    let (bridge, _fake) = start(true).await;
    let first = player(&bridge, 1).await;
    let (_, capabilities) = bridge.get(first.token(), "/v1/capabilities").await;
    // `ranking_games`: its ranking routes read `?game=`, so SFV Ember asks them.
    let features = capabilities["features"].as_array().unwrap();
    assert!(
        features.contains(&json!("ranking")) && features.contains(&json!("ranking_games")),
        "{capabilities}"
    );
}

#[tokio::test]
async fn a_developer_shows_the_mark_for_builds_that_ask_and_is_not_on_the_board() {
    let (fake, url) = fake_supervisor().await;
    let bridge = Bridge::start_with(
        |config| {
            enable(config, url);
            let rooms = config.rooms.as_mut().unwrap();
            rooms.skill_badges = true;
            rooms.developers = vec!["200".to_owned()];
        },
        secrets(),
    )
    .await;
    let (first, developer) = (player(&bridge, 1).await, player(&bridge, 2).await);
    connect_discord(&bridge, "100", &first).await;
    connect_discord(&bridge, "200", &developer).await;
    rate(&bridge, "100", 60.0, 5, 0).await;
    rate(&bridge, "200", 60.0, 8, 0).await;
    for player in [&first, &developer] {
        let (status, chosen) = choose(&bridge, player, listed("Player", "US")).await;
        assert_eq!(status, StatusCode::OK, "{chosen}");
    }
    let room_id = open_room(&bridge, &first, "198.51.100.1", 8).await;
    report(&fake, &room_id, 2, 1, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;

    // A build that shows the mark gets it in place of the class; one that
    // does not gets the class, so its helper never meets the new field.
    let ticket = |ask: bool| {
        let mut body = json!({ "endpoint_id": ENDPOINT, "build_id": BUILD, "skill_badge": true });
        if ask {
            body["developer_badge"] = json!(true);
        }
        body
    };
    let path = format!("/v1/rooms/{room_id}/tickets");
    for (ask, expected) in [
        (
            true,
            json!({ "band": 0, "settled": false, "developer": true }),
        ),
        (false, json!({ "band": 8, "settled": true })),
    ] {
        let (status, admission) =
            call(&bridge, &developer, Method::POST, &path, Some(ticket(ask))).await;
        assert_eq!(status, StatusCode::CREATED, "{admission}");
        assert_eq!(admission["ticket"]["ticket"]["badge"], expected);
    }
    // Anyone else is shown their class either way.
    let (_, admission) = call(&bridge, &first, Method::POST, &path, Some(ticket(true))).await;
    assert_eq!(
        admission["ticket"]["ticket"]["badge"],
        json!({ "band": 5, "settled": true })
    );

    assert_eq!(
        standing(&bridge, &developer).await["badge"],
        json!({ "band": 0, "settled": false, "developer": true })
    );
    let bands: Vec<Json_> = board(&bridge, &first)
        .await
        .as_array()
        .unwrap()
        .iter()
        .map(|entry| entry["band"].clone())
        .collect();
    assert_eq!(bands, vec![json!(5)]);
}

#[tokio::test]
async fn rating_details_show_the_rules_before_a_rated_game() {
    let (bridge, _fake) = start(true).await;
    let one = player(&bridge, 1).await;
    connect_discord(&bridge, "100", &one).await;
    let (status, details) = call(&bridge, &one, Method::GET, "/v1/ranking/rating", None).await;
    assert_eq!(status, StatusCode::OK, "{details}");
    assert!(details.get("rating").is_none(), "{details}");
    assert!(details["rules"].is_object(), "{details}");
}
