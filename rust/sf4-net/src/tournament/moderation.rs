//! Moderation for the native side (docs/design/MODERATION.md): the player's
//! standing in public rooms, the code of conduct they accept, and the warnings
//! they acknowledge. Like the room routes these use the player session alone.
//! A bridge without the routes is told apart as `moderation_unavailable`.
use std::sync::Arc;

use ember_protocol::moderation::{
    CONDUCT_PATH, ConductAccepted, STANDING_PATH, Standing, acknowledge_path,
};

use super::{
    Code, Failure, Outcome, Shared,
    client::{self, Body, BridgeCall, Refusals, Verb},
};

/// A 404 naming no reason is a bridge without the routes.
const REFUSALS: Refusals<'static> = Refusals {
    reasons: &[],
    missing: Some(Code::ModerationUnavailable),
};

/// The player's cases in force and the code of conduct they accepted.
pub async fn standing(shared: &Arc<Shared>, bridge_id: &str) -> Outcome {
    let call = BridgeCall::new(Verb::Get, STANDING_PATH, &[200]).refusals(REFUSALS);
    let standing: Standing = client::request_as(shared, bridge_id, &call).await?;
    standing.check().map_err(|_| Failure::new(Code::BridgeInvalidResponse))?;
    serde_json::to_value(&standing)
        .map(Some)
        .map_err(|_| Failure::new(Code::Internal))
}

/// Accepts code of conduct `version`, the one the game showed.
pub async fn accept_conduct(shared: &Arc<Shared>, bridge_id: &str, version: u32) -> Outcome {
    let body = serde_json::to_vec(&ConductAccepted { version })
        .map_err(|_| Failure::new(Code::Internal))?;
    let call = BridgeCall::new(Verb::Post, CONDUCT_PATH, &[204])
        .body(Body::Json(&body))
        .refusals(REFUSALS);
    done(shared, bridge_id, &call).await
}

/// Acknowledges warning `case`, which the game showed.
pub async fn acknowledge(shared: &Arc<Shared>, bridge_id: &str, case: u64) -> Outcome {
    let path = acknowledge_path(case);
    let call = BridgeCall::new(Verb::Post, &path, &[204]).refusals(REFUSALS);
    done(shared, bridge_id, &call).await
}

/// Sends `call`, which the bridge answers with no body; the game is answered `{}`.
async fn done(shared: &Arc<Shared>, bridge_id: &str, call: &BridgeCall<'_>) -> Outcome {
    client::request_empty(shared, bridge_id, call).await?;
    Ok(Some(serde_json::json!({})))
}
