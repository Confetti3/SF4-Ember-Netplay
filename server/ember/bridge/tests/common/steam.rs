//! Steam proofs as the game sends them, with the fixtures' tickets
//! (`ember_bridge::testing::steam`).
use ember_bridge::{Config, config};
use ember_protocol::steam::{PROOF_PATH, Proof};
use reqwest::StatusCode;
use serde_json::Value as Json;

use super::{Bridge, Player};

pub use ember_bridge::testing::steam::*;

/// Sets what the door of public rooms takes.
pub fn door(config: &mut Config, discord_min_age_days: Option<u64>, steam: bool) {
    config.rooms.as_mut().unwrap().door = Some(config::PublicDoor {
        discord_min_age_days,
        steam,
    });
}

/// `player` sends `ticket` as the game does.
pub async fn prove(bridge: &Bridge, player: &Player, ticket: &[u8]) -> (StatusCode, Json) {
    let proof = serde_json::to_value(Proof::of(ticket)).unwrap();
    bridge.post(player.token(), PROOF_PATH, proof).await
}

/// `prove`, which the bridge takes.
pub async fn proved(bridge: &Bridge, player: &Player, hex: &str) {
    let (status, account) = prove(bridge, player, &bytes(hex)).await;
    assert_eq!(status, StatusCode::OK, "{account}");
}
