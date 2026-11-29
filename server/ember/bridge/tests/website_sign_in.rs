//! The website's limits (docs/design/SITE_PLAYER_CARDS.md): what a session may
//! read a minute, how often one address may start a sign-in, and how many
//! sign-ins the bridge asks Discord for.
mod common;

use common::{http::BROWSER, website::*};
use reqwest::{Method, StatusCode};
use serde_json::json;

// A player's own page is read 30 times in ten minutes, cards are opened 120
// times, and sign-ins start 10 times an hour from one address.
#[tokio::test]
async fn the_website_routes_are_limited() {
    let world = start(true).await;
    world.member(1, 1, "Player 1").await;
    let session = signed_in(&world, "good-1").await;
    let nobody = json!({ "name": "Player 9" });
    for _ in 0..120 {
        card(&world, &session, nobody.clone()).await;
    }
    let (status, _) = browse(&world, Method::POST, CARD, Some(&session), Some(nobody)).await;
    assert_eq!(status, StatusCode::TOO_MANY_REQUESTS);
    for _ in 0..30 {
        own(&world, &session).await;
    }
    let (status, _) = browse(&world, Method::GET, ME, Some(&session), None).await;
    assert_eq!(status, StatusCode::TOO_MANY_REQUESTS);
    // Someone signed out costs nobody's budget.
    let (status, _) = browse(&world, Method::GET, ME, None, None).await;
    assert_eq!(status, StatusCode::OK);
    for _ in 1..10 {
        start_sign_in(&world, BROWSER).await;
    }
    assert_eq!(
        start_request(&world, BROWSER).await.status(),
        StatusCode::TOO_MANY_REQUESTS
    );
}

// Sign-ins started from many addresses, none finished, hold back no one: a
// start asks Discord nothing, so only the address that made them is limited.
#[tokio::test]
async fn sign_ins_started_from_many_addresses_hold_back_no_one() {
    let world = start(true).await;
    for host in 1..=30 {
        let from = format!("198.51.100.{host}");
        for _ in 0..10 {
            start_sign_in(&world, &from).await;
        }
    }
    assert_eq!(
        start_request(&world, "198.51.100.1").await.status(),
        StatusCode::TOO_MANY_REQUESTS
    );
    signed_in(&world, "good-1").await;
}

// The bridge asks Discord for at most 20 sign-ins a minute from the website,
// whoever started them; one held back fails like any other, and the next
// minute has room again.
#[tokio::test]
async fn the_website_asks_discord_for_20_sign_ins_a_minute() {
    let world = start(true).await;
    let finish = |code: &'static str, from: String| {
        let world = &world;
        async move {
            let (state, kept) = start_sign_in(world, &from).await;
            let back = back(world, &format!("code={code}&state={state}"), Some(&kept)).await;
            back.headers()["location"].to_str().unwrap().to_owned()
        }
    };
    for host in 1..=20 {
        let failed = finish("refused", format!("198.51.100.{host}")).await;
        assert_eq!(failed, format!("{SITE}/me#sign-in-failed"));
    }
    let held = finish("good-1", "198.51.100.21".into()).await;
    assert_eq!(held, format!("{SITE}/me#sign-in-failed"));
    world.bridge.clock.advance(60);
    let signed = finish("good-1", "198.51.100.22".into()).await;
    assert_eq!(signed, format!("{SITE}/me"));
}
