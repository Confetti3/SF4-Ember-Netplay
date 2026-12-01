//! Moderation for the native side (docs/design/MODERATION.md): the player's
//! standing in public rooms, the code of conduct they accept, the warnings
//! they acknowledge, and the reports they file on other players of a public
//! room. Like the room routes these use the player session alone. A bridge
//! without the routes is told apart as `moderation_unavailable`.
use std::sync::Arc;

use ember_protocol::{
    moderation::{CONDUCT_PATH, ConductAccepted, STANDING_PATH, Standing, acknowledge_path},
    moderation_people::{NOT_TOGETHER, REPORTS_PATH, Report},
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

/// A report is refused apart when the room did not admit both players
/// lately; a 404 naming no reason is a bridge without the route, or a card
/// it cannot name a player by, which the game says alike.
const REPORT_REFUSALS: Refusals<'static> = Refusals {
    reasons: &[NOT_TOGETHER],
    missing: Some(Code::ModerationUnavailable),
};

/// The player's cases in force and the code of conduct they accepted.
pub async fn standing(shared: &Arc<Shared>, bridge_id: &str) -> Outcome {
    let call = BridgeCall::new(Verb::Get, STANDING_PATH, &[200]).refusals(REFUSALS);
    let standing: Standing = client::request_as(shared, bridge_id, &call).await?;
    standing
        .check()
        .map_err(|_| Failure::new(Code::BridgeInvalidResponse))?;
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

/// Reports the player `report` names by their card token, a member of the
/// public room it names, to the bridge's moderators. A report that is not
/// well formed never reaches the bridge.
pub async fn report(shared: &Arc<Shared>, bridge_id: &str, report: Report) -> Outcome {
    report
        .check()
        .map_err(|_| Failure::new(Code::InvalidRequest))?;
    let body = serde_json::to_vec(&report).map_err(|_| Failure::new(Code::Internal))?;
    let call = BridgeCall::new(Verb::Post, REPORTS_PATH, &[204])
        .body(Body::Json(&body))
        .refusals(REPORT_REFUSALS);
    done(shared, bridge_id, &call).await
}

/// Sends `call`, which the bridge answers with no body; the game is answered `{}`.
async fn done(shared: &Arc<Shared>, bridge_id: &str, call: &BridgeCall<'_>) -> Outcome {
    client::request_empty(shared, bridge_id, call).await?;
    Ok(Some(serde_json::json!({})))
}

#[cfg(test)]
mod tests {
    use serde_json::json;

    use super::*;
    use crate::tournament::{Lane, Request};

    const ROOM: &str = "0123456789abcdef0123456789abcdef";

    fn refusal(code: &str, reason: Option<&str>) -> Vec<u8> {
        let details = reason.map_or(json!({}), |reason| json!({ "reason": reason }));
        serde_json::to_vec(&json!({ "error": {
            "code": code, "message": "m", "retryable": false, "request_id": "req_1", "details": details,
        }}))
        .unwrap()
    }

    fn reported(status: u16, body: &[u8]) -> Result<(), Failure> {
        client::empty(status, body, &[204], &REPORT_REFUSALS)
    }

    #[test]
    fn a_report_has_the_shape_the_game_sends() {
        let value = json!({ "op": "player_report", "bridge_id": "brg_x",
            "report": { "room_id": ROOM, "card": "c1.player_2", "reason_code": "harassment" } });
        let parsed: Request = serde_json::from_value(value.clone()).expect("a request");
        assert_eq!(parsed.op(), "player_report");
        assert_eq!(parsed.lane(), Lane::Bridge);
        assert_eq!(serde_json::to_value(&parsed).unwrap(), value);
        for reason in ["hate", "harassment", "name", "spam", "cheating", "other"] {
            let value = json!({ "op": "player_report", "bridge_id": "brg_x",
                "report": { "room_id": ROOM, "card": "c1.player_2", "reason_code": reason } });
            assert!(serde_json::from_value::<Request>(value).is_ok(), "{reason}");
        }
        for bad in [
            json!({ "op": "player_report", "bridge_id": "brg_x" }),
            json!({ "op": "player_report", "report": { "room_id": ROOM, "card": "c1.x", "reason_code": "spam" } }),
            json!({ "op": "player_report", "bridge_id": "brg_x",
                "report": { "room_id": ROOM, "card": "c1.x", "reason_code": "rude" } }),
            json!({ "op": "player_report", "bridge_id": "brg_x",
                "report": { "room_id": ROOM, "card": "c1.x", "reason_code": "spam", "text": "t" } }),
            json!({ "op": "player_report", "bridge_id": "brg_x", "extra": 1,
                "report": { "room_id": ROOM, "card": "c1.x", "reason_code": "spam" } }),
        ] {
            assert!(
                serde_json::from_value::<Request>(bad.clone()).is_err(),
                "{bad}"
            );
        }
    }

    // What the game tells apart: taken, the room did not admit both players
    // lately, too many today, and anything else, a bridge without the route
    // among them.
    #[test]
    fn a_reports_refusals_are_the_words_the_game_reads() {
        assert!(reported(204, b"").is_ok());
        let apart = refusal("forbidden", Some(NOT_TOGETHER));
        assert_eq!(reported(403, &apart).unwrap_err().as_str(), "not_together");
        let limited = refusal("rate_limited", None);
        assert_eq!(
            reported(429, &limited).unwrap_err().as_str(),
            "rate_limited"
        );
        let stale = refusal("invalid_request", None);
        assert_eq!(
            reported(400, &stale).unwrap_err().as_str(),
            "invalid_request"
        );
        let unknown = refusal("not_found", None);
        assert_eq!(
            reported(404, &unknown).unwrap_err().as_str(),
            "moderation_unavailable"
        );
        assert_eq!(
            reported(404, b"").unwrap_err().as_str(),
            "moderation_unavailable"
        );
        // Another route's reason is not one a report words apart.
        let other = refusal("forbidden", Some("conduct_required"));
        assert_eq!(reported(403, &other).unwrap_err().as_str(), "forbidden");
        assert_eq!(reported(502, b"").unwrap_err().as_str(), "http_502");
        // Only the route's own success is one.
        assert_eq!(reported(200, b"{}").unwrap_err().as_str(), "http_200");
    }

    // A report that names no room or no card token is refused here, before a
    // bridge is looked up.
    #[tokio::test]
    async fn a_report_that_is_not_well_formed_never_reaches_a_bridge() {
        let dir = std::env::temp_dir().join(ember_protocol::encoding::prefixed_id(
            "sf4-net-report",
            [6; 16],
        ));
        let shared = crate::tournament::test_support::shared_pinning(&dir, &[]);
        let report_of = |room_id: &str, card: &str| -> Report {
            serde_json::from_value(
                json!({ "room_id": room_id, "card": card, "reason_code": "spam" }),
            )
            .unwrap()
        };
        for bad in [
            report_of("room", "c1.player_2"),
            report_of(ROOM, "player_2"),
        ] {
            let refused = report(&shared, "brg_x", bad).await.unwrap_err();
            assert_eq!(refused.as_str(), "invalid_request");
        }
        // A well formed one goes on to the bridge, which this run never approved.
        let refused = report(&shared, "brg_x", report_of(ROOM, "c1.player_2"))
            .await
            .unwrap_err();
        assert_eq!(refused.as_str(), "bridge_not_approved");
        let _ = std::fs::remove_dir_all(dir);
    }
}
