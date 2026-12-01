//! What the shared library's own migrations carry forward on a database from
//! before them: the games every row of an older database belongs to (057 to
//! 059, USF4's), and the friend code a card gains (073). The older ones are in
//! `migrations_tests`, the records in `migrations_ledger_tests`.
use rusqlite::Connection;

use super::*;

#[test]
fn rooms_from_before_games_existed_are_sf4_rooms() {
    let mut connection = Connection::open_in_memory().unwrap();
    connection
        .pragma_update(None, "foreign_keys", "ON")
        .unwrap();
    let before = MIGRATIONS
        .iter()
        .position(|migration| migration.version == 57)
        .unwrap();
    migrate(&mut connection, &MIGRATIONS[..before]).unwrap();
    connection
        .execute_batch(
            "INSERT INTO rooms (room_id, name, capacity, build_id, creator_ember_id, created_at)
               VALUES ('old', 'Old room', 8, 'build', 'emb_old', 1000);",
        )
        .unwrap();
    migrate(&mut connection, MIGRATIONS).unwrap();
    let game: String = connection
        .query_row("SELECT game FROM rooms WHERE room_id = 'old'", [], |row| {
            row.get(0)
        })
        .unwrap();
    assert_eq!(game, ember_protocol::game::Game::default().as_str());
}

#[test]
fn ratings_sittings_and_choices_from_before_games_existed_are_sf4s() {
    let mut connection = Connection::open_in_memory().unwrap();
    connection
        .pragma_update(None, "foreign_keys", "ON")
        .unwrap();
    let before = MIGRATIONS
        .iter()
        .position(|migration| migration.version == 58)
        .unwrap();
    migrate(&mut connection, &MIGRATIONS[..before]).unwrap();
    connection
        .execute_batch(
            "INSERT INTO skill_ratings (discord_user_id, rating, deviation, volatility, band, played_at)
               VALUES ('100', 1612.5, 81.25, 0.06, 6, 1000);
             INSERT INTO rated_pairs (first, second, games, played_at) VALUES ('100', '200', 9, 1000);
             INSERT INTO ranking_choices (discord_user_id, ranked, changed_at, name, country)
               VALUES ('100', 1, 900, 'Player 1', 'GB'), ('200', 0, NULL, NULL, NULL);",
        )
        .unwrap();
    migrate(&mut connection, MIGRATIONS).unwrap();
    type Rating = (String, String, f64, f64, f64, u8, i64);
    let rating: Rating = connection
        .query_row("SELECT * FROM skill_ratings", [], |row| {
            Ok((
                row.get(0)?,
                row.get(1)?,
                row.get(2)?,
                row.get(3)?,
                row.get(4)?,
                row.get(5)?,
                row.get(6)?,
            ))
        })
        .unwrap();
    assert_eq!(
        rating,
        ("usf4".into(), "100".into(), 1612.5, 81.25, 0.06, 6, 1000)
    );
    let pair: (String, String, String, i64, i64) = connection
        .query_row("SELECT * FROM rated_pairs", [], |row| {
            Ok((
                row.get(0)?,
                row.get(1)?,
                row.get(2)?,
                row.get(3)?,
                row.get(4)?,
            ))
        })
        .unwrap();
    assert_eq!(pair, ("usf4".into(), "100".into(), "200".into(), 9, 1000));
    type Choice = (
        String,
        String,
        bool,
        Option<i64>,
        Option<String>,
        Option<String>,
    );
    let choices: Vec<Choice> = connection
        .prepare("SELECT * FROM ranking_choices ORDER BY discord_user_id")
        .unwrap()
        .query_map([], |row| {
            Ok((
                row.get(0)?,
                row.get(1)?,
                row.get(2)?,
                row.get(3)?,
                row.get(4)?,
                row.get(5)?,
            ))
        })
        .unwrap()
        .collect::<rusqlite::Result<_>>()
        .unwrap();
    assert_eq!(
        choices,
        vec![
            (
                "usf4".into(),
                "100".into(),
                true,
                Some(900),
                Some("Player 1".into()),
                Some("GB".into())
            ),
            ("usf4".into(), "200".into(), false, None, None, None),
        ]
    );
    // A row written without a game, as before, is SF4's; each game keeps
    // its own row for the same account.
    connection
        .execute_batch(
            "INSERT INTO skill_ratings (discord_user_id, rating, deviation, volatility, band, played_at)
               VALUES ('300', 1500, 350, 0.06, 0, 2000);
             INSERT INTO skill_ratings (game, discord_user_id, rating, deviation, volatility, band, played_at)
               VALUES ('sfv', '100', 1500, 350, 0.06, 0, 2000);",
        )
        .unwrap();
    let games: Vec<(String, String)> = connection
        .prepare("SELECT game, discord_user_id FROM skill_ratings ORDER BY game, discord_user_id")
        .unwrap()
        .query_map([], |row| Ok((row.get(0)?, row.get(1)?)))
        .unwrap()
        .collect::<rusqlite::Result<_>>()
        .unwrap();
    assert_eq!(
        games,
        vec![
            ("sfv".into(), "100".into()),
            ("usf4".into(), "100".into()),
            ("usf4".into(), "300".into()),
        ]
    );
}

#[test]
fn matches_lobbies_and_tournaments_from_before_games_existed_are_usf4s() {
    let mut connection = Connection::open_in_memory().unwrap();
    connection
        .pragma_update(None, "foreign_keys", "ON")
        .unwrap();
    let before = MIGRATIONS
        .iter()
        .position(|migration| migration.version == 59)
        .unwrap();
    migrate(&mut connection, &MIGRATIONS[..before]).unwrap();
    let old_rows = |suffix: &str| {
        format!(
            "INSERT INTO lobbies (id, tenant_id, connection_id, external_lobby_id, create_digest, revision, state,
                                  games_to_win, rotation, required_build_id, metadata, sets_started, sets_completed,
                                  next_position, streak, created_at, updated_at)
               VALUES ('lob_{suffix}', 't', 'c', 'l{suffix}', '', 1, 'open', 2, 'winner_stays', '', '{{}}', 1, 0, 1, 0, 0, 0);
             INSERT INTO tournaments (id, tenant_id, connection_id, external_tournament_id, create_digest, revision,
                                      state, format, games_to_win, finals_games_to_win, grand_final_reset,
                                      required_build_id, metadata, created_at, updated_at)
               VALUES ('etn_{suffix}', 't', 'c', 't{suffix}', '', 1, 'registration', 'round_robin', 2, 2, 0, '', '{{}}', 0, 0);
             INSERT INTO matches (id, tenant_id, connection_id, external_match_id, create_digest, revision,
               assignment_generation, state, games_to_win, rules, required_build_id, metadata,
               delivery_state, created_at, updated_at, lobby_id, tournament_id)
               VALUES ('emt_{suffix}', 't', 'c', 'm{suffix}', '', 1, 1, 'completed', 2, '{{}}', '', '{{}}',
                       'not_required', 1000, 1000, 'lob_{suffix}', 'etn_{suffix}');"
        )
    };
    connection
        .execute_batch(&format!(
            "INSERT INTO tenants (id, name) VALUES ('t', 'Tenant');
             INSERT INTO provider_connections (id, tenant_id, kind, environment, display_name, enabled)
               VALUES ('c', 't', 'direct', 'staging', 'Site', 1);
             {}",
            old_rows("old")
        ))
        .unwrap();
    migrate(&mut connection, MIGRATIONS).unwrap();
    // The binary from before 059 writes these rows as it always did, with
    // no game, on the migrated database.
    connection.execute_batch(&old_rows("written")).unwrap();
    let game = |table: &str, id: &str| -> String {
        connection
            .query_row(
                &format!("SELECT game FROM {table} WHERE id = ?1"),
                [id],
                |row| row.get(0),
            )
            .unwrap()
    };
    for suffix in ["old", "written"] {
        assert_eq!(game("matches", &format!("emt_{suffix}")), "usf4");
        assert_eq!(game("lobbies", &format!("lob_{suffix}")), "usf4");
        assert_eq!(game("tournaments", &format!("etn_{suffix}")), "usf4");
    }
}

#[test]
fn cards_from_before_friend_codes_show_none() {
    let mut connection = Connection::open_in_memory().unwrap();
    let before = MIGRATIONS
        .iter()
        .position(|migration| migration.version == 73)
        .unwrap();
    migrate(&mut connection, &MIGRATIONS[..before]).unwrap();
    connection
        .execute_batch(
            "INSERT INTO player_cards (discord_user_id, name, since, updated_at)
               VALUES ('100', 'Player 1', 1000, 1000);",
        )
        .unwrap();
    migrate(&mut connection, MIGRATIONS).unwrap();
    // A bridge from before 073, put back, writes a card as it always did.
    connection
        .execute_batch(
            "INSERT INTO player_cards (discord_user_id, name, since, updated_at)
               VALUES ('200', 'Player 2', 2000, 2000);",
        )
        .unwrap();
    let codes: Vec<(String, Option<String>)> = connection
        .prepare("SELECT discord_user_id, friend_code FROM player_cards ORDER BY discord_user_id")
        .unwrap()
        .query_map([], |row| Ok((row.get(0)?, row.get(1)?)))
        .unwrap()
        .collect::<rusqlite::Result<_>>()
        .unwrap();
    assert_eq!(
        codes,
        vec![("100".to_owned(), None), ("200".to_owned(), None)]
    );
}
