//! Whom a case silences is told to the hosts of the public rooms that
//! admitted them (docs/design/MODERATION.md, "In the room"): after a poll,
//! and at once for a ticket that brings a silenced player. The stand-in
//! supervisor keeps what it was told.
mod common;

use common::{
    moderation::{Desk, MODERATOR, OTHER_PLAYER, PLAYER, case, member, start},
    public_rooms::{opened_room, ticket},
    supervisor::{BUILD, Supervisor},
};
use ember_bridge::poll_rooms;
use ember_protocol::moderation::lift_path;
use reqwest::StatusCode;
use serde_json::json;

/// What the supervisor was told for `room_id`, each set in the order told.
fn told(supervisor: &Supervisor, room_id: &str) -> Vec<Vec<String>> {
    let fake = supervisor.lock().unwrap();
    fake.silenced
        .iter()
        .filter(|(room, _)| room == room_id)
        .map(|(_, accounts)| accounts.clone())
        .collect()
}

const NOBODY: Vec<String> = Vec::new();

// A room's host is told once that nobody is silenced, then each time the set
// changes and not otherwise: a mute opened on a player the room admitted, and
// its lifting.
#[tokio::test]
async fn a_mute_reaches_the_room_its_player_sits_in_and_goes_when_lifted() {
    let (bridge, supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let player = member(&bridge, 4, OTHER_PLAYER).await;
    let room_id = opened_room(&bridge, &supervisor, &host, "198.51.100.3").await;
    let (status, admitted) = ticket(&bridge, &player, "198.51.100.4", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{admitted}");
    assert_eq!(told(&supervisor, &room_id), [NOBODY]);

    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (status, opened) = desk
        .open_case(&bridge, case("mute", player.id().as_str(), Some(600)))
        .await;
    assert_eq!(status, StatusCode::CREATED, "{opened}");
    poll_rooms(bridge.state()).await;
    let muted = vec![player.id().as_str().to_owned()];
    assert_eq!(told(&supervisor, &room_id), [NOBODY, muted.clone()]);
    // A poll that finds the same set says nothing.
    poll_rooms(bridge.state()).await;
    assert_eq!(told(&supervisor, &room_id).len(), 2);

    let lifting = json!({ "reason": "Wrong player" });
    let (status, lifted) = desk
        .post(
            &bridge,
            &lift_path(opened["case"].as_u64().unwrap()),
            lifting,
        )
        .await;
    assert_eq!(status, StatusCode::NO_CONTENT, "{lifted}");
    poll_rooms(bridge.state()).await;
    assert_eq!(told(&supervisor, &room_id), [NOBODY, muted, NOBODY]);
}

// A timeout or ban opened on a seated player silences them where they sit,
// since the door keeps them out only of their next room; a warning silences
// nobody; and a case that runs out stops silencing at its end.
#[tokio::test]
async fn a_timeout_silences_until_its_end_and_a_warning_never() {
    let (bridge, supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let player = member(&bridge, 4, OTHER_PLAYER).await;
    let room_id = opened_room(&bridge, &supervisor, &host, "198.51.100.3").await;
    for seated in [&host, &player] {
        let (status, admitted) = ticket(&bridge, seated, "198.51.100.4", &room_id, BUILD).await;
        assert_eq!(status, StatusCode::CREATED, "{admitted}");
    }
    bridge.clock.freeze();
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (status, warned) = desk
        .open_case(&bridge, case("warning", host.id().as_str(), None))
        .await;
    assert_eq!(status, StatusCode::CREATED, "{warned}");
    poll_rooms(bridge.state()).await;
    assert_eq!(told(&supervisor, &room_id), [NOBODY]);

    let (status, timed_out) = desk
        .open_case(&bridge, case("timeout", player.id().as_str(), Some(60)))
        .await;
    assert_eq!(status, StatusCode::CREATED, "{timed_out}");
    poll_rooms(bridge.state()).await;
    let silenced = vec![player.id().as_str().to_owned()];
    assert_eq!(told(&supervisor, &room_id).last(), Some(&silenced));
    bridge.clock.advance(59);
    poll_rooms(bridge.state()).await;
    assert_eq!(told(&supervisor, &room_id).last(), Some(&silenced));
    bridge.clock.advance(1);
    poll_rooms(bridge.state()).await;
    assert_eq!(told(&supervisor, &room_id), [NOBODY, silenced, NOBODY]);
}

// A muted player may join: their ticket tells the room's host before it is
// answered, with no poll in between, and only the rooms that admitted them
// hear of them.
#[tokio::test]
async fn a_muted_players_ticket_tells_the_host_first() {
    let (bridge, supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let player = member(&bridge, 4, OTHER_PLAYER).await;
    let room_id = opened_room(&bridge, &supervisor, &host, "198.51.100.3").await;
    let elsewhere = opened_room(&bridge, &supervisor, &player, "198.51.100.4").await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (status, opened) = desk
        .open_case(&bridge, case("mute", player.id().as_str(), Some(600)))
        .await;
    assert_eq!(status, StatusCode::CREATED, "{opened}");
    poll_rooms(bridge.state()).await;
    assert_eq!(told(&supervisor, &room_id), [NOBODY]);

    let (status, admitted) = ticket(&bridge, &player, "198.51.100.4", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{admitted}");
    let muted = vec![player.id().as_str().to_owned()];
    assert_eq!(told(&supervisor, &room_id), [NOBODY, muted]);
    // Their own room never gave them a ticket, so it has nobody to silence.
    assert_eq!(told(&supervisor, &elsewhere), [NOBODY]);
    // Anyone else's ticket tells nobody anything.
    let (status, admitted) = ticket(&bridge, &host, "198.51.100.3", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{admitted}");
    assert_eq!(told(&supervisor, &room_id).len(), 2);
}

// A supervisor that does not take the set is told again at the next poll,
// and a room that has closed is forgotten.
#[tokio::test]
async fn a_set_the_supervisor_did_not_take_is_told_again() {
    let (bridge, supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let player = member(&bridge, 4, OTHER_PLAYER).await;
    let room_id = opened_room(&bridge, &supervisor, &host, "198.51.100.3").await;
    let (status, admitted) = ticket(&bridge, &player, "198.51.100.4", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED, "{admitted}");
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (status, opened) = desk
        .open_case(&bridge, case("ban", player.id().as_str(), None))
        .await;
    assert_eq!(status, StatusCode::CREATED, "{opened}");

    supervisor.lock().unwrap().fail_silence = true;
    poll_rooms(bridge.state()).await;
    poll_rooms(bridge.state()).await;
    assert_eq!(told(&supervisor, &room_id), [NOBODY]);
    supervisor.lock().unwrap().fail_silence = false;
    poll_rooms(bridge.state()).await;
    let banned = vec![player.id().as_str().to_owned()];
    assert_eq!(told(&supervisor, &room_id), [NOBODY, banned]);

    // The supervisor stops listing the room: the bridge closes it and has
    // nothing more to tell it.
    supervisor.lock().unwrap().rooms.clear();
    poll_rooms(bridge.state()).await;
    poll_rooms(bridge.state()).await;
    assert_eq!(told(&supervisor, &room_id).len(), 2);
}
