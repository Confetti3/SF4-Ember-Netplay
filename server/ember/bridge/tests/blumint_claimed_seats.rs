//! A BluMint connection that seats by claim (`config::Seating::ByClaim`):
//! BluMint found its players on another bridge, so it names Ember IDs nothing
//! here links. The match seats them anyway, and each player's first claim on
//! it links them on the connection. tests/blumint.rs covers a connection that
//! seats only linked players.
mod common;

use common::{
    Player,
    blumint::*,
    play::{BUILD, claim, endpoint},
};
use ember_bridge::config;
use reqwest::StatusCode;
use serde_json::json;

/// The fixture with its BluMint connection seating by claim, and nothing
/// looked up: Player 1 and Player 2 have sessions and Discord, but no link on
/// the connection.
async fn by_claim() -> Fixture {
    fixture_adjusted(keyed(), config::DEFAULT_MATCH_EXPIRY_HOURS, |config| {
        let connection = config
            .tenants
            .iter_mut()
            .flat_map(|tenant| tenant.connections.iter_mut())
            .find(|connection| connection.id == CONNECTION)
            .unwrap();
        connection.seating = config::Seating::ByClaim;
    })
    .await
}

/// The links of `player` on the connection: how each was approved, and
/// whether it is still current.
async fn links(f: &Fixture, player: &Player) -> Vec<(String, bool)> {
    let ember_id = player.id().as_str().to_owned();
    f.bridge
        .state()
        .db
        .read(move |tx| {
            let mut statement = tx.prepare(
                "SELECT approved_via, revoked_at IS NULL FROM links
                 WHERE ember_id = ?1 AND connection_id = ?2 ORDER BY approved_at",
            )?;
            let rows = statement
                .query_map(rusqlite::params![ember_id, CONNECTION], |row| {
                    Ok((row.get(0)?, row.get(1)?))
                })?
                .collect::<rusqlite::Result<_>>()?;
            Ok(rows)
        })
        .await
        .unwrap()
}

#[tokio::test]
async fn an_unlinked_player_is_seated_and_their_first_claim_links_them() {
    let f = by_claim().await;
    let (status_code, created) = create(&f, "set-1", 2).await;
    assert_eq!(status_code, StatusCode::OK, "{created}");
    let id = created["matchId"].as_str().unwrap().to_owned();
    assert!(links(&f, &f.player1).await.is_empty());

    let (status_code, answer) = claim(&f, &f.player1, &id, &endpoint(&f.player1), BUILD).await;
    assert_eq!(status_code, StatusCode::OK, "{answer}");
    assert_eq!(
        links(&f, &f.player1).await,
        vec![("claim".to_owned(), true)]
    );
    // Player 2 has not claimed, so nothing links them.
    assert!(links(&f, &f.player2).await.is_empty());

    // Claiming again keeps the one link.
    claim(&f, &f.player1, &id, &endpoint(&f.player1), BUILD).await;
    assert_eq!(
        links(&f, &f.player1).await,
        vec![("claim".to_owned(), true)]
    );
}

#[tokio::test]
async fn a_player_this_bridge_has_never_seen_is_seated_by_their_ember_id() {
    let f = by_claim().await;
    let mut newcomer = f.bridge.player(3);
    let body = json!({
        "teams": [team("player1", f.player1.id()), team("player3", newcomer.id())],
        "spectators": [],
        "matchSettings": {},
        "series": { "gamesToWin": 2 },
    });
    let (status_code, created) = create_with(&f, "set-1", body).await;
    assert_eq!(status_code, StatusCode::OK, "{created}");
    let id = created["matchId"].as_str().unwrap().to_owned();

    // The player signs in for the first time only to play.
    f.bridge.open_session(&mut newcomer).await;
    let (status_code, answer) = claim(&f, &newcomer, &id, &endpoint(&newcomer), BUILD).await;
    assert_eq!(status_code, StatusCode::OK, "{answer}");
    assert_eq!(links(&f, &newcomer).await, vec![("claim".to_owned(), true)]);
}

#[tokio::test]
async fn a_linked_player_keeps_the_link_they_have() {
    let f = by_claim().await;
    lookup(&f, json!({ "discord": [PLAYER1] })).await;
    let (_, created) = create(&f, "set-1", 2).await;
    let id = created["matchId"].as_str().unwrap().to_owned();
    claim(&f, &f.player1, &id, &endpoint(&f.player1), BUILD).await;
    assert_eq!(
        links(&f, &f.player1).await,
        vec![("discord".to_owned(), true)]
    );
}

#[tokio::test]
async fn a_player_linked_between_the_seat_and_their_claim_keeps_that_link() {
    let f = by_claim().await;
    let (_, created) = create(&f, "set-1", 2).await;
    let id = created["matchId"].as_str().unwrap().to_owned();
    lookup(&f, json!({ "discord": [PLAYER1] })).await;
    let (status_code, answer) = claim(&f, &f.player1, &id, &endpoint(&f.player1), BUILD).await;
    assert_eq!(status_code, StatusCode::OK, "{answer}");
    assert_eq!(
        links(&f, &f.player1).await,
        vec![("discord".to_owned(), true)]
    );
}

#[tokio::test]
async fn a_connection_that_seats_only_linked_players_still_refuses_others() {
    let f = fixture().await;
    let (status_code, refused) = create(&f, "set-1", 2).await;
    assert_eq!(
        (status_code, refusal(&refused)),
        (StatusCode::BAD_REQUEST, "player_unlinked"),
        "{refused}"
    );
}
