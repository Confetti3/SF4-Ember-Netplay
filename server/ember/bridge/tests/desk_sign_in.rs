//! The limits on the web desk's sign-in (`routes::sign_in::desk`), on the
//! Challonge sign-in the desk tests use; the moderators' Discord sign-in on
//! /mod takes the same route. A start asks the site nothing and is limited
//! per address; what the bridge asks the site is limited where it asks.
mod common;

use common::{challonge::*, http::*};
use reqwest::StatusCode;
use serde_json::json;

// One address starts ten web sign-ins an hour; another address still starts.
#[tokio::test]
async fn the_web_sign_in_start_is_limited_per_address() {
    let fake = fake_challonge();
    let bridge = desk_bridge(&fake).await;
    bridge.clock.freeze();
    for _ in 0..10 {
        let started = start_web_sign_in(&bridge, "198.51.100.1").await;
        assert_eq!(started.status(), StatusCode::SEE_OTHER);
    }
    let refused = start_web_sign_in(&bridge, "198.51.100.1").await;
    assert_eq!(refused.status(), StatusCode::TOO_MANY_REQUESTS);
    let other = start_web_sign_in(&bridge, "198.51.100.2").await;
    assert_eq!(other.status(), StatusCode::SEE_OTHER);
}

// Sign-ins started from many addresses, none finished, hold back no one.
#[tokio::test]
async fn web_sign_ins_started_from_many_addresses_hold_back_no_one() {
    let fake = fake_challonge();
    fake.lists("/v2.1/tournaments.json", |_| json!({ "data": [] }));
    let bridge = desk_bridge(&fake).await;
    bridge.clock.freeze();
    let player1 = player(&bridge, 1).await;
    CHALLONGE.connect(&bridge, &player1, "good-player1").await;
    for host in 1..=10 {
        for _ in 0..10 {
            let started = start_web_sign_in(&bridge, &format!("198.51.100.{host}")).await;
            assert_eq!(started.status(), StatusCode::SEE_OTHER);
        }
    }
    let back = web_sign_in(&bridge, BROWSER, "good-player1", true).await;
    assert!(set_cookie(&back, "ember_desk").is_some());
}

// The bridge finishes at most five web sign-ins a minute on one site,
// whoever started them; one held back asks the site nothing and spends none
// of its budget, and the next minute has room again.
#[tokio::test]
async fn the_web_desk_asks_a_site_for_five_sign_ins_a_minute() {
    let fake = fake_challonge();
    fake.lists("/v2.1/tournaments.json", |_| json!({ "data": [] }));
    let bridge = desk_bridge(&fake).await;
    bridge.clock.freeze();
    let player1 = player(&bridge, 1).await;
    CHALLONGE.connect(&bridge, &player1, "good-player1").await;
    for host in 1..=5 {
        let from = format!("198.51.100.{host}");
        let back = web_sign_in(&bridge, &from, "refused", true).await;
        assert!(set_cookie(&back, "ember_desk").is_none());
    }
    let asked = fake.seen("/oauth/token").len();
    let held = web_sign_in(&bridge, "198.51.100.6", "good-player1", true).await;
    assert!(set_cookie(&held, "ember_desk").is_none());
    assert!(held.text().await.unwrap().contains("Try again later"));
    assert_eq!(fake.seen("/oauth/token").len(), asked);
    bridge.clock.advance(60);
    let back = web_sign_in(&bridge, "198.51.100.7", "good-player1", true).await;
    assert!(set_cookie(&back, "ember_desk").is_some());
}
