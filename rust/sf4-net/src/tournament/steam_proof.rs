//! The player's Steam account for a bridge (docs/design/STEAM_PROOF.md, "The
//! game"): the game hands over the ticket its Steam client gave, and it goes
//! to the bridge only when the bridge lists `steam::FEATURE`. The ticket names
//! the account and its addresses, so it is never logged or printed, and the
//! game's answer never carries it.
use std::sync::Arc;

use ember_protocol::steam::{PROOF_PATH, Proof, SteamAccount, TICKET_REFUSED, is_steam_id};
use serde::Serialize;
use zeroize::{Zeroize, Zeroizing};

use super::{
    Code, Failure, Outcome, Shared,
    client::{self, Body, BridgeCall, Refusals, Verb},
    play::{self, Need},
    rooms::game_path,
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

/// The proof, whose ticket text is wiped when it is dropped, however the
/// request ends.
struct Wiped(Proof);

impl Drop for Wiped {
    fn drop(&mut self) {
        self.0.ticket.zeroize();
    }
}

/// Hands the bridge the session player's Steam ticket, the game's text as the
/// proof carries it, when the bridge lists the feature, and answers what it
/// now holds. A ticket that is not one (`Proof::bytes`) never reaches a bridge.
/// The bridge is told the ticket's game when it is not SF4 Ember's
/// (`?game=`), and checks it against that game's Steam app.
pub async fn prove(
    shared: &Arc<Shared>,
    bridge_id: &str,
    mut ticket: Zeroizing<String>,
    game: &str,
) -> Outcome {
    let proof = Wiped(Proof {
        ticket: std::mem::take(&mut *ticket),
    });
    // Only checked: the decoded bytes are wiped at once.
    proof
        .0
        .bytes()
        .map(Zeroizing::new)
        .map_err(|_| Failure::new(Code::InvalidRequest))?;
    let path = game_path(PROOF_PATH, game)?;
    let bridge = client::approved(shared, bridge_id)?;
    // A capabilities read that fails fails the proof, which the game sends again later.
    let proved = if play::features(shared, &bridge, Need::Nothing)
        .await?
        .steam_proof
    {
        let body =
            Zeroizing::new(serde_json::to_vec(&proof.0).map_err(|_| Failure::new(Code::Internal))?);
        let call = BridgeCall::new(Verb::Post, &path, &[200])
            .body(Body::Json(&body))
            .refusals(REFUSALS);
        let account: SteamAccount = client::request_as(shared, bridge_id, &call).await?;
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
    use std::sync::atomic::{AtomicU8, Ordering};

    use ember_protocol::{encoding::b64u, steam::MAX_TICKET_BYTES};
    use serde_json::{Value, json};

    use super::*;
    use crate::{
        identity::Protection,
        tournament::{
            Builtin, Lane, Request,
            test_support::{ProofRoute, bridge_server, shared_pinning},
        },
    };

    /// A ticket's text, as the game sends it and the bridge is sent it.
    const SENT: &str = "FAAAAKvN7w";
    const ACCOUNT: &str = "76561197960265729";

    fn ticket(text: &str) -> Zeroizing<String> {
        Zeroizing::new(text.to_owned())
    }

    /// The bridge's refusal body, as its error envelope words one.
    fn refusal(code: &str, reason: Option<&str>) -> Vec<u8> {
        let details = reason.map_or(json!({}), |reason| json!({ "reason": reason }));
        serde_json::to_vec(&json!({ "error": {
            "code": code, "message": "m", "retryable": false, "request_id": "req_1", "details": details,
        }}))
        .unwrap()
    }

    #[test]
    fn a_proof_has_the_shape_the_game_sends() {
        let value = json!({ "op": "steam_proof", "bridge_id": "brg_x", "ticket": SENT });
        let parsed: Request = serde_json::from_value(value.clone()).expect("a request");
        assert_eq!(parsed.op(), "steam_proof");
        assert_eq!(parsed.lane(), Lane::Bridge);
        assert_eq!(serde_json::to_value(&parsed).unwrap(), value);
        // Another game's is named, and SF4's never is.
        let sfv = json!({ "op": "steam_proof", "bridge_id": "brg_x", "ticket": SENT, "game": "sfv" });
        let parsed: Request = serde_json::from_value(sfv.clone()).expect("a request");
        assert_eq!(serde_json::to_value(&parsed).unwrap(), sfv);
        let named = json!({ "op": "steam_proof", "bridge_id": "brg_x", "ticket": SENT, "game": "usf4" });
        let parsed: Request = serde_json::from_value(named).expect("a request");
        assert_eq!(serde_json::to_value(&parsed).unwrap(), value);
        for bad in [
            json!({ "op": "steam_proof", "bridge_id": "brg_x", "ticket": SENT, "game": 1 }),
            json!({ "op": "steam_proof", "bridge_id": "brg_x" }),
            json!({ "op": "steam_proof", "ticket": SENT }),
            json!({ "op": "steam_proof", "bridge_id": "brg_x", "ticket": 7 }),
            json!({ "op": "steam_proof", "bridge_id": "brg_x", "ticket": SENT, "extra": 1 }),
            json!({ "op": "steam_proof", "bridge_id": "brg_x", "proof": { "ticket": SENT } }),
        ] {
            assert!(
                serde_json::from_value::<Request>(bad.clone()).is_err(),
                "{bad}"
            );
        }
    }

    // What is not a ticket's text never reaches a bridge, and a ticket's
    // text goes on to the bridge, which this run never approved. The ticket
    // is printed by neither the proof nor the failure.
    #[tokio::test]
    async fn only_a_tickets_text_goes_on() {
        let dir = std::env::temp_dir().join(ember_protocol::encoding::prefixed_id(
            "sf4-net-steam-text",
            [9; 16],
        ));
        let shared = shared_pinning(&dir, &[]);
        let longest = b64u(&[7; MAX_TICKET_BYTES]);
        let too_long = b64u(&[7; MAX_TICKET_BYTES + 1]);
        for bad in ["", "not base64!", "FAAAAKvN7w==", "FAAAAKvN7x", &too_long] {
            let failure = prove(&shared, "brg_x", ticket(bad), "usf4").await.unwrap_err();
            assert_eq!(failure.as_str(), "invalid_request", "{bad}");
        }
        for good in [SENT, &longest] {
            let failure = prove(&shared, "brg_x", ticket(good), "usf4").await.unwrap_err();
            assert_eq!(failure.as_str(), "bridge_not_approved");
            assert!(!format!("{failure:?}").contains(SENT));
        }
        let shown = format!(
            "{:?}",
            Proof {
                ticket: SENT.into()
            }
        );
        assert!(!shown.contains(SENT), "{shown}");
        let _ = std::fs::remove_dir_all(dir);
    }

    // `prove` against a bridge on loopback, which answers as the bridge's
    // proof route does: nothing is posted to a bridge that does not list the
    // feature, nor when its capabilities cannot be read; one that lists it is
    // posted the game's text and answered for its account, a refused ticket,
    // a route it does not serve, or the hourly limit. What the game is
    // answered names the account and never the ticket.
    #[tokio::test]
    async fn the_proof_goes_only_to_a_bridge_that_lists_the_feature() {
        let mut seed = [0; 16];
        getrandom::fill(&mut seed).unwrap();
        let dir =
            std::env::temp_dir().join(ember_protocol::encoding::prefixed_id("sf4-net-steam", seed));
        let mode = Arc::new(AtomicU8::new(1));
        let route = Arc::new(ProofRoute::default());
        let (origin, _) = bridge_server(mode.clone(), route.clone()).await;
        // A pin is taken only with a signing key, which nothing here uses.
        let key = ember_protocol::SigningIdentity::from_seed(&Zeroizing::new([8; 32]))
            .unwrap()
            .public_key()
            .to_b64u();
        let pin = Builtin {
            bridge_id: ember_protocol::encoding::prefixed_id("brg", [8; 16]),
            origin,
            display_name: "Bridge".into(),
            keys: vec![("k8".into(), key)],
        };
        let shared = shared_pinning(&dir, std::slice::from_ref(&pin));
        shared
            .identity
            .lock()
            .unwrap()
            .enable(Protection::Passphrase("a test passphrase"))
            .unwrap();
        let bridge = client::approved(&shared, &pin.bridge_id).unwrap();
        let ember_id = client::current_id(&shared).unwrap();
        shared.client.keep_session(&bridge, ember_id, "token");
        let set = |value| {
            mode.store(value, Ordering::SeqCst);
            play::forget_features(&shared, &bridge).unwrap();
        };
        let answer = |status: u16, body: Vec<u8>| *route.answer.lock().unwrap() = (status, body);
        let proved = || prove(&shared, &pin.bridge_id, ticket(SENT), "usf4");
        let posted = || route.posted.lock().unwrap().len();

        assert_eq!(
            proved().await.unwrap(),
            Some(json!({ "proof": "not_taken" }))
        );
        set(0);
        assert!(proved().await.is_err());
        assert_eq!(posted(), 0);

        set(4);
        let account = json!({ "steam_id": ACCOUNT, "expires_at": 1_900_000_000u64 });
        answer(200, serde_json::to_vec(&account).unwrap());
        let held = proved().await.unwrap().unwrap();
        assert_eq!(held, json!({ "proof": "held", "account": account }));
        assert!(!held.to_string().contains(SENT));
        let body: Value = serde_json::from_slice(&route.posted.lock().unwrap()[0]).unwrap();
        assert_eq!(body, json!({ "ticket": SENT }));

        for (status, body, word) in [
            (
                400,
                refusal("invalid_request", Some(TICKET_REFUSED)),
                "steam_ticket_refused",
            ),
            (400, refusal("invalid_request", None), "invalid_request"),
            (404, refusal("not_found", None), "not_found"),
            (429, refusal("rate_limited", None), "rate_limited"),
            (204, Vec::new(), "http_204"),
            (200, b"{}".to_vec(), "bridge_invalid_response"),
        ] {
            answer(status, body);
            assert_eq!(proved().await.unwrap_err().as_str(), word, "{status}");
        }
        // An account that is not a player's own is not one the game is told of.
        answer(
            200,
            serde_json::to_vec(&json!({ "steam_id": "7", "expires_at": 1 })).unwrap(),
        );
        assert_eq!(
            proved().await.unwrap_err().as_str(),
            "bridge_invalid_response"
        );
        assert_eq!(posted(), 8);
        let _ = std::fs::remove_dir_all(dir);
    }
}
