//! SFxT's `.sfxtreplay` archive: the helper strips the Session record (the
//! players' names) before upload, and the bridge publishes only sanitized,
//! finished recordings under the digest of those bytes and with the
//! `.sfxtreplay` key/URL, one file per recording whose two players' copies
//! share one game identity; malformed, early-ended, Session/private-record
//! and wrong-product uploads are refused.
use ember_protocol::game::Game;
use ember_protocol::replays::sfxt as sfxt_io;

use super::*;

const SAVED_AT: i64 = 1_800_000_000;

async fn sfxt_fixture() -> Fixture {
    fixture_with(|config| {
        config.archive.as_mut().unwrap().product = Some(Game::Sfxt);
    })
    .await
}

fn published(file: &[u8]) -> sfxt_io::Replay {
    sfxt_io::Replay::parse(file).expect("a whole finished SFxT replay")
}

fn record(kind: u8, payload: &[u8]) -> Vec<u8> {
    let mut out = vec![kind];
    out.extend_from_slice(&(payload.len() as u32).to_le_bytes());
    out.extend_from_slice(payload);
    let crc = replays::crc32(&out);
    out.extend_from_slice(&crc.to_le_bytes());
    out
}

/// PUT `file` to `/v1/replays/{name}` with the sides query.
async fn put_sfxt(
    f: &Fixture,
    sender: Option<&Player>,
    name: &str,
    file: &[u8],
    sides: &str,
) -> (StatusCode, Json) {
    let url = if sides.is_empty() {
        f.bridge.url(&format!("/v1/replays/{name}"))
    } else {
        f.bridge.url(&format!("/v1/replays/{name}?{sides}"))
    };
    let mut request = f.bridge.client.put(url).body(file.to_vec());
    if let Some(sender) = sender {
        request = request.bearer_auth(sender.token());
    }
    let response = request.send().await.unwrap();
    let status = response.status();
    let body = response.bytes().await.unwrap();
    (status, serde_json::from_slice(&body).unwrap_or(Json::Null))
}

/// A valid SFxT recording's sanitized bytes and digest, as the helper sends
/// them.
fn sanitized(file: &[u8]) -> (Vec<u8>, String) {
    let parsed = published(file);
    let digest = parsed.digest_hex();
    (parsed.published, digest)
}

/// PUT a valid SFxT recording as the helper does: sanitized, under its
/// published digest.
async fn send_sfxt(f: &Fixture, sender: &Player, file: &[u8], sides: &str) -> (StatusCode, Json) {
    let (bytes, digest) = sanitized(file);
    put_sfxt(f, Some(sender), &digest, &bytes, sides).await
}

async fn sfxt_listed(f: &Fixture, count_wanted: usize) -> Json {
    listed_when(f, "", |list| games(list).len() == count_wanted).await
}

#[tokio::test]
async fn a_finished_sfxt_recording_is_sanitized_and_published_under_its_digest() {
    let f = sfxt_fixture().await;
    let file = sfxt_io::made_up_with(
        &[(0, [2, 1])],
        SAVED_AT,
        [1, 25],
        Some((0, ["Player 1", "Player 2"])),
    );
    let parsed = published(&file);
    let digest = parsed.digest_hex();
    assert_eq!(
        send_sfxt(&f, &f.a, &file, "a=Player1&b=&side=0&country=BE")
            .await
            .0,
        StatusCode::CREATED
    );
    let list = sfxt_listed(&f, 1).await;
    let game = games(&list)
        .iter()
        .find(|game| game["digest"] == digest.as_str())
        .unwrap_or_else(|| panic!("{digest} is not in {list}"));
    assert_eq!(list["product"], "sfxt");
    assert_eq!(
        game["url"],
        format!("https://s3.example/replays/games/{digest}.sfxtreplay")
    );
    assert_eq!(game["fighters"], json!([1, 25]));
    assert_eq!(game["partners"], json!([7, 0]));
    assert_eq!(game["names"], json!(["Player1", null]));
    assert_eq!(game["countries"], json!(["BE", null]));
    assert_eq!(game["rounds"], json!([2, 1]));
    assert_eq!(game["crc"], "");
    // The stored bytes are the sanitized file: no Session record and neither
    // player's name from it.
    assert_eq!(
        games_held(&f),
        vec![format!("/replays/games/{digest}.sfxtreplay")]
    );
    let stored = f.stored.lock().unwrap().clone();
    assert_eq!(stored.len(), 1);
    assert_eq!(stored[0].1, parsed.published);
    for name in [b"Player 1".as_slice(), b"Player 2".as_slice()] {
        assert!(
            !stored[0].1.windows(name.len()).any(|window| window == name),
            "{name:?} is in the published file"
        );
    }
    let product: String = f
        .bridge
        .state()
        .db
        .read(move |tx| {
            Ok(tx.query_row(
                "SELECT product FROM archive_games WHERE digest = ?1",
                [&digest],
                |row| row.get(0),
            )?)
        })
        .await
        .unwrap();
    assert_eq!(product, "sfxt");
}

#[tokio::test]
async fn old_teams_are_recovered_and_searchable_without_changing_the_score() {
    let f = sfxt_fixture().await;
    let file = sfxt_io::made_up(&[(0, [2, 1])], SAVED_AT, [1, 25]);
    let (bytes, digest) = sanitized(&file);
    let size = bytes.len();
    let path = format!("/replays/games/{digest}.sfxtreplay");
    f.stored.lock().unwrap().push((path, bytes));
    f.bridge.state().db.write(move |tx| {
        tx.execute(
            "INSERT INTO archive_games (digest, crc, saved_at, size, fighter_a, fighter_b, sent_by, priority,
                state, next_attempt_at, received_at, stored_at, game, product, rounds_read_at)
             VALUES (?1, '', ?2, ?3, 1, 25, 'emb_player1', 1, 'stored', 0, ?2, ?2, ?1, 'sfxt', ?2)",
            rusqlite::params![digest, SAVED_AT, size],
        )?;
        Ok(())
    }).await.unwrap();
    ember_bridge::read_archive_rounds(f.bridge.state()).await;
    let list = listed(&f, "fighter=0").await;
    assert_eq!(games(&list).len(), 1);
    assert_eq!(games(&list)[0]["partners"], json!([7, 0]));
    // A previously disputed score stays unknown, even if the file has a score.
    assert_eq!(games(&list)[0]["rounds"], Json::Null);
    assert_eq!(games(&listed(&f, "fighter=7").await).len(), 1);
    assert!(games(&listed(&f, "fighter=6").await).is_empty());
}

#[tokio::test]
async fn both_copies_of_one_sfxt_recording_are_one_game_and_one_series_score() {
    let f = sfxt_fixture().await;
    let mine = sfxt_io::made_up_with(
        &[(0, [2, 1]), (1, [1, 2]), (0, [2, 0])],
        SAVED_AT,
        [1, 25],
        Some((0, ["Player 1", ""])),
    );
    let theirs = sfxt_io::made_up_with(
        &[(0, [2, 1]), (1, [1, 2]), (0, [2, 0])],
        SAVED_AT + 1,
        [1, 25],
        Some((1, ["", "Player 2"])),
    );
    let (mine_parsed, theirs_parsed) = (published(&mine), published(&theirs));
    assert_ne!(mine_parsed.digest_hex(), theirs_parsed.digest_hex());
    assert_eq!(mine_parsed.game_hex(), theirs_parsed.game_hex());
    assert_eq!(
        send_sfxt(&f, &f.a, &mine, "a=Player1&b=&side=0&country=BE")
            .await
            .0,
        StatusCode::CREATED
    );
    sfxt_listed(&f, 1).await;
    assert_eq!(
        send_sfxt(&f, &f.b, &theirs, "a=&b=Player2&side=1&country=NL")
            .await
            .0,
        StatusCode::OK
    );
    let list = listed_when(&f, "", |list| {
        games(list)
            .first()
            .is_some_and(|game| game["names"] == json!(["Player1", "Player2"]))
    })
    .await;
    assert_eq!(games(&list).len(), 1);
    let game = &games(&list)[0];
    let digest = mine_parsed.digest_hex();
    assert_eq!(game["digest"], digest.as_str());
    assert_eq!(game["rounds"], json!([2, 1]));
    assert_eq!(game["countries"], json!(["BE", "NL"]));
    // Only the first copy's published file is stored.
    assert_eq!(
        games_held(&f),
        vec![format!("/replays/games/{digest}.sfxtreplay")]
    );
}

#[tokio::test]
async fn malformed_private_early_ended_and_wrong_product_replays_are_refused() {
    let f = sfxt_fixture().await;
    let file = sfxt_io::made_up_with(
        &[(0, [2, 1])],
        SAVED_AT,
        [1, 25],
        Some((0, ["Player 1", "Player 2"])),
    );
    let (sanitized_file, digest) = sanitized(&file);
    let zeros = "0".repeat(64);

    // Anonymous upload and a wrong name.
    assert_eq!(
        put_sfxt(&f, None, &digest, &sanitized_file, "side=0")
            .await
            .0,
        StatusCode::UNAUTHORIZED
    );
    assert_eq!(
        put_sfxt(&f, Some(&f.a), &zeros, &sanitized_file, "side=0")
            .await
            .0,
        StatusCode::BAD_REQUEST
    );
    // The raw recording carries a Session record: the bridge refuses it even
    // though the helper would sanitize it before uploading.
    assert_eq!(
        put_sfxt(&f, Some(&f.a), &zeros, &file, "side=0").await.0,
        StatusCode::BAD_REQUEST
    );
    // A private spectator metadata record (kind 7) is refused, not stripped.
    let mut private = sanitized_file[..sanitized_file.len() - 12].to_vec();
    private.extend_from_slice(&record(7, b"Player 1"));
    private.extend_from_slice(&record(6, &[1, 0, 0]));
    assert_eq!(
        put_sfxt(&f, Some(&f.a), &zeros, &private, "side=0").await.0,
        StatusCode::BAD_REQUEST
    );
    // Truncated and ended early (no End record).
    let mut torn = sanitized_file.clone();
    torn.pop();
    assert_eq!(
        put_sfxt(&f, Some(&f.a), &zeros, &torn, "side=0").await.0,
        StatusCode::BAD_REQUEST
    );
    let early = sanitized_file[..sanitized_file.len() - 12].to_vec();
    assert_eq!(
        put_sfxt(&f, Some(&f.a), &zeros, &early, "side=0").await.0,
        StatusCode::BAD_REQUEST
    );
    // Oversized before parsing.
    let huge = vec![b'X'; sfxt_io::MAX_FILE + 1];
    assert_eq!(
        put_sfxt(&f, Some(&f.a), &zeros, &huge, "side=0").await.0,
        StatusCode::BAD_REQUEST
    );
    assert!(games_held(&f).is_empty());
    let count: i64 = f
        .bridge
        .state()
        .db
        .read(|tx| Ok(tx.query_row("SELECT COUNT(*) FROM archive_games", [], |row| row.get(0))?))
        .await
        .unwrap();
    assert_eq!(count, 0);

    // Product isolation: SFxT on an SF4 archive and SF4 on an SFxT archive.
    let usf4 = fixture().await;
    let sf4_file = game(1, [1, 2]);
    let sf4_name = replays::crc_name(&sf4_file).unwrap();
    assert_eq!(
        put_sfxt(&usf4, Some(&usf4.a), &digest, &sanitized_file, "side=0")
            .await
            .0,
        StatusCode::BAD_REQUEST
    );
    assert_eq!(
        put_sfxt(&f, Some(&f.a), &sf4_name, &sf4_file, "side=0")
            .await
            .0,
        StatusCode::BAD_REQUEST
    );
    assert!(games_held(&usf4).is_empty());
    assert!(games_held(&f).is_empty());
}

#[tokio::test]
async fn a_page_holding_another_products_games_fails_instead_of_listing_them() {
    let f = sfxt_fixture().await;
    let file = sfxt_io::made_up_with(
        &[(0, [2, 1])],
        SAVED_AT,
        [1, 25],
        Some((0, ["Player 1", "Player 2"])),
    );
    let (_, digest) = sanitized(&file);
    assert_eq!(
        send_sfxt(&f, &f.a, &file, "a=Player1&b=&side=0&country=BE")
            .await
            .0,
        StatusCode::CREATED
    );
    sfxt_listed(&f, 1).await;
    // A row stored as another product fails the whole page before it is sent;
    // the row stays in the archive rather than being purged.
    sql(
        &f,
        "UPDATE archive_games SET product = 'usf4' WHERE digest = ?1",
        vec![digest.clone()],
    )
    .await;
    for path in ["/v1/archive", "/v1/archive?name=nobody"] {
        let response = f
            .bridge
            .client
            .get(f.bridge.url(path))
            .send()
            .await
            .unwrap();
        assert_eq!(response.status(), StatusCode::SERVICE_UNAVAILABLE);
    }
    let product: String = f
        .bridge
        .state()
        .db
        .read(move |tx| {
            Ok(tx.query_row(
                "SELECT product FROM archive_games WHERE digest = ?1",
                [&digest],
                |row| row.get(0),
            )?)
        })
        .await
        .unwrap();
    assert_eq!(product, "usf4");
}
