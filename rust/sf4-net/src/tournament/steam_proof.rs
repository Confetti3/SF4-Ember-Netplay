//! The player's Steam account for a bridge (docs/design/STEAM_PROOF.md, "The
//! game"): the game hands over the ticket its Steam client gave, and it goes
//! to the bridge only when the bridge lists `steam::FEATURE`. The ticket names
//! the account and its addresses, so it is never logged or printed, and the
//! game's answer never carries it.
use std::{future::Future, sync::Arc};

use base64::{Engine as _, engine::general_purpose::URL_SAFE_NO_PAD};
use ember_protocol::steam::{
    MAX_TICKET_BYTES, PROOF_PATH, Proof, SteamAccount, TICKET_REFUSED, is_steam_id,
};
use serde::Serialize;
use zeroize::Zeroizing;

use super::{
    Code, Failure, Outcome, Shared,
    bridges::Approved,
    client::{self, Body, BridgeCall, Refusals, Verb},
    play::{self, Need},
};

/// A ticket the bridge would not take is refused apart; anything else is the
/// bridge's code or status.
const REFUSALS: Refusals<'static> = Refusals {
    reasons: &[TICKET_REFUSED],
    missing: None,
};

/// What the game is answered, beside a refusal: the account the bridge now
/// holds, or that it takes none.
#[derive(Serialize)]
#[serde(tag = "proof", rename_all = "snake_case")]
enum Proved {
    Held { account: SteamAccount },
    NotTaken,
}

/// The proof of the ticket the game sent as unpadded base64url (the IPC's
/// encoding of bytes), or `invalid_request` for one that is not 1 to
/// `MAX_TICKET_BYTES` bytes.
fn proof_of(ticket: &str) -> Result<Proof, Failure> {
    let invalid = || Failure::new(Code::InvalidRequest);
    // Four characters carry three bytes, so a longer text cannot be a ticket.
    if ticket.len() > MAX_TICKET_BYTES.div_ceil(3) * 4 {
        return Err(invalid());
    }
    let bytes = Zeroizing::new(URL_SAFE_NO_PAD.decode(ticket).map_err(|_| invalid())?);
    if bytes.is_empty() || bytes.len() > MAX_TICKET_BYTES {
        return Err(invalid());
    }
    Ok(Proof::of(&bytes))
}

/// Hands the bridge the session player's Steam ticket, when it lists the
/// feature, and answers what it now holds. A ticket that is not well formed
/// never reaches the bridge.
pub async fn prove(shared: &Arc<Shared>, bridge_id: &str, ticket: &str) -> Outcome {
    let proof = proof_of(ticket)?;
    let bridge = client::approved(shared, bridge_id)?;
    prove_with(shared, &bridge, &proof, |body| async move {
        let call = BridgeCall::new(Verb::Post, PROOF_PATH, &[200])
            .body(Body::Json(&body))
            .refusals(REFUSALS);
        client::request_as(shared, bridge_id, &call).await
    })
    .await
}

/// `prove` with the post to the bridge in `post`, which takes the proof's
/// JSON. A capabilities read that fails fails the proof, which the game sends
/// again later.
async fn prove_with<F, Fut>(
    shared: &Arc<Shared>,
    bridge: &Approved,
    proof: &Proof,
    post: F,
) -> Outcome
where
    F: FnOnce(Zeroizing<Vec<u8>>) -> Fut,
    Fut: Future<Output = Result<SteamAccount, Failure>>,
{
    let offered = play::features(shared, bridge, Need::Nothing).await?;
    let proved = if offered.steam_proof {
        let body =
            Zeroizing::new(serde_json::to_vec(proof).map_err(|_| Failure::new(Code::Internal))?);
        let account = post(body).await?;
        if !is_steam_id(&account.steam_id) {
            return Err(Failure::new(Code::BridgeInvalidResponse));
        }
        Proved::Held { account }
    } else {
        Proved::NotTaken
    };
    serde_json::to_value(&proved)
        .map(Some)
        .map_err(|_| Failure::new(Code::Internal))
}

#[cfg(test)]
mod tests {
    use std::sync::{
        Mutex,
        atomic::{AtomicU8, Ordering},
    };

    use serde_json::{Value, json};

    use super::*;
    use crate::tournament::{
        Lane, Refusal, Request,
        test_support::{capabilities_server, shared_pinning},
    };

    /// A ticket's bytes as the game sends them, and as the bridge is sent them.
    const TICKET: [u8; 7] = [0x14, 0, 0, 0, 0xAB, 0xCD, 0xEF];
    const SENT: &str = "FAAAAKvN7w";
    const POSTED: &str = "FAAAAKvN7w==";
    const ACCOUNT: &str = "76561197960265729";

    fn refusal(code: &str, reason: Option<&str>) -> Vec<u8> {
        let details = reason.map_or(json!({}), |reason| json!({ "reason": reason }));
        serde_json::to_vec(&json!({ "error": {
            "code": code, "message": "m", "retryable": false, "request_id": "req_1", "details": details,
        }}))
        .unwrap()
    }

    fn answered(status: u16, body: &[u8]) -> Result<SteamAccount, Failure> {
        client::read(status, body, &[200], &REFUSALS)
    }

    #[test]
    fn a_proof_has_the_shape_the_game_sends() {
        let value = json!({ "op": "steam_proof", "bridge_id": "brg_x", "ticket": SENT });
        let parsed: Request = serde_json::from_value(value.clone()).expect("a request");
        assert_eq!(parsed.op(), "steam_proof");
        assert_eq!(parsed.lane(), Lane::Bridge);
        assert_eq!(serde_json::to_value(&parsed).unwrap(), value);
        for bad in [
            json!({ "op": "steam_proof", "bridge_id": "brg_x" }),
            json!({ "op": "steam_proof", "ticket": SENT }),
            json!({ "op": "steam_proof", "bridge_id": "brg_x", "ticket": 7 }),
            json!({ "op": "steam_proof", "bridge_id": "brg_x", "ticket": SENT, "extra": 1 }),
            json!({ "op": "steam_proof", "bridge_id": "brg_x", "proof": { "ticket": POSTED } }),
        ] {
            assert!(
                serde_json::from_value::<Request>(bad.clone()).is_err(),
                "{bad}"
            );
        }
    }

    // The game's encoding becomes the bridge's: the same bytes, in standard
    // base64. Nothing that is not a ticket of 1 to MAX_TICKET_BYTES bytes is.
    #[test]
    fn a_ticket_is_the_bytes_the_game_sent() {
        assert_eq!(proof_of(SENT).unwrap(), Proof::of(&TICKET));
        assert_eq!(proof_of(SENT).unwrap().ticket, POSTED);
        let longest = URL_SAFE_NO_PAD.encode([7; MAX_TICKET_BYTES]);
        assert_eq!(
            proof_of(&longest).unwrap().bytes().unwrap().len(),
            MAX_TICKET_BYTES
        );
        let too_long = URL_SAFE_NO_PAD.encode([7; MAX_TICKET_BYTES + 1]);
        for bad in ["", "not base64!", "FAAAAKvN7w==", "FAAAAKvN7x", &too_long] {
            assert_eq!(
                proof_of(bad).unwrap_err().as_str(),
                "invalid_request",
                "{bad}"
            );
        }
    }

    // What the game tells apart: the account held, the ticket refused, and
    // anything else, which it sends again later.
    #[test]
    fn a_proofs_answers_are_the_words_the_game_reads() {
        let held =
            serde_json::to_vec(&json!({ "steam_id": ACCOUNT, "expires_at": 1_900_000_000u64 }))
                .unwrap();
        assert_eq!(
            answered(200, &held).unwrap(),
            SteamAccount {
                steam_id: ACCOUNT.into(),
                expires_at: 1_900_000_000
            }
        );
        let refused = refusal("forbidden", Some(TICKET_REFUSED));
        assert_eq!(
            answered(403, &refused).unwrap_err().as_str(),
            "steam_ticket_refused"
        );
        // Another route's reason is not one a proof words apart.
        let other = refusal("forbidden", Some("discord_required"));
        assert_eq!(answered(403, &other).unwrap_err().as_str(), "forbidden");
        let limited = refusal("rate_limited", None);
        assert_eq!(
            answered(429, &limited).unwrap_err().as_str(),
            "rate_limited"
        );
        assert_eq!(answered(404, b"").unwrap_err().as_str(), "http_404");
        assert_eq!(answered(502, b"").unwrap_err().as_str(), "http_502");
        // Only the route's own success is one, and only with an account.
        assert_eq!(answered(204, b"").unwrap_err().as_str(), "http_204");
        assert_eq!(
            answered(200, b"{}").unwrap_err().as_str(),
            "bridge_invalid_response"
        );
    }

    // The proof goes only to a bridge that lists the feature: one that does
    // not is answered `not_taken` with nothing posted, and one whose
    // capabilities cannot be read fails, with nothing posted either. What the
    // game is answered names the account and never the ticket.
    #[tokio::test]
    async fn the_proof_goes_only_to_a_bridge_that_lists_the_feature() {
        let dir = std::env::temp_dir().join(ember_protocol::encoding::prefixed_id(
            "sf4-net-steam",
            [8; 16],
        ));
        let shared = shared_pinning(&dir, &[]);
        let mode = Arc::new(AtomicU8::new(1));
        let (origin, _) = capabilities_server(mode.clone()).await;
        let bridge = Approved {
            bridge_id: "brg_x".into(),
            origin,
            display_name: "Bridge".into(),
            approved_at: 0,
            keys: Vec::new(),
        };
        let proof = proof_of(SENT).unwrap();
        let posted = Mutex::new(Vec::new());
        let reply = |account: Result<SteamAccount, Failure>| {
            let posted = &posted;
            move |body: Zeroizing<Vec<u8>>| {
                posted
                    .lock()
                    .unwrap()
                    .push(serde_json::from_slice::<Value>(&body[..]).unwrap());
                async move { account }
            }
        };
        let held = || {
            Ok(SteamAccount {
                steam_id: ACCOUNT.into(),
                expires_at: 1_900_000_000,
            })
        };
        let set = |value| {
            mode.store(value, Ordering::SeqCst);
            play::forget_features(&shared, &bridge).unwrap();
        };

        let not_taken = prove_with(&shared, &bridge, &proof, reply(held()))
            .await
            .unwrap();
        assert_eq!(not_taken, Some(json!({ "proof": "not_taken" })));
        assert!(posted.lock().unwrap().is_empty());

        set(0);
        let unread = prove_with(&shared, &bridge, &proof, reply(held())).await;
        assert!(unread.is_err());
        assert!(posted.lock().unwrap().is_empty());

        set(4);
        let taken = prove_with(&shared, &bridge, &proof, reply(held()))
            .await
            .unwrap()
            .unwrap();
        assert_eq!(
            taken,
            json!({ "proof": "held", "account": { "steam_id": ACCOUNT, "expires_at": 1_900_000_000u64 } })
        );
        assert_eq!(*posted.lock().unwrap(), [json!({ "ticket": POSTED })]);
        let shown = taken.to_string();
        assert!(!shown.contains(POSTED) && !shown.contains(SENT));

        let refused = Err(Failure::Bridge(Refusal::Reason(TICKET_REFUSED.into())));
        let failure = prove_with(&shared, &bridge, &proof, reply(refused))
            .await
            .unwrap_err();
        assert_eq!(failure.as_str(), "steam_ticket_refused");
        // An account that is not a player's own is not one the game is told of.
        let odd = Ok(SteamAccount {
            steam_id: "7".into(),
            expires_at: 1,
        });
        let failure = prove_with(&shared, &bridge, &proof, reply(odd))
            .await
            .unwrap_err();
        assert_eq!(failure.as_str(), "bridge_invalid_response");
        assert_eq!(posted.lock().unwrap().len(), 3);
        let _ = std::fs::remove_dir_all(dir);
    }

    // The ticket is printed nowhere: not by the proof, and not by a failure.
    #[tokio::test]
    async fn the_ticket_is_never_printed() {
        let proof = proof_of(SENT).unwrap();
        let shown = format!("{proof:?}");
        assert!(!shown.contains(POSTED) && !shown.contains(SENT), "{shown}");
        let dir = std::env::temp_dir().join(ember_protocol::encoding::prefixed_id(
            "sf4-net-steam-print",
            [9; 16],
        ));
        let shared = shared_pinning(&dir, &[]);
        // A well formed ticket goes on to the bridge, which this run never approved.
        let failure = prove(&shared, "brg_x", SENT).await.unwrap_err();
        assert_eq!(failure.as_str(), "bridge_not_approved");
        let shown = format!("{failure:?}");
        assert!(!shown.contains(POSTED) && !shown.contains(SENT), "{shown}");
        let _ = std::fs::remove_dir_all(dir);
    }
}
