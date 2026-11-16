//! The Ember Supporter mark (SUPPORTER_MARK_DESIGN, option (d)): the bridge
//! pages Ember's Discord member list with the app's bot and marks the holders
//! of the supporter role on their card and their own points, as a yes or no
//! only; Discord IDs and names never leave it (`World` scans every answer).

mod common;

use std::{
    sync::{Arc, Mutex},
    time::{Duration, Instant},
};

use common::{profiles::*, public_rooms::player};
use ember_bridge::testing::{
    self,
    discord_guild::{self, Fake, GUILD, ROLE, Seen, TOKEN},
};
use ember_protocol::levels::POINTS_PATH;
use reqwest::{Method, StatusCode};
use serde_json::{Value as Json_, json};

/// Members of Ember's server who are no Ember player: enough for three pages.
fn others() -> impl Iterator<Item = u64> {
    (0..2_400).map(|n| 300_000_000_000_000_000 + n)
}

fn id(n: u64) -> u64 {
    account(n).parse().unwrap()
}

/// A server of `others` (40 of them supporters) and Ember players 1 and 3,
/// of whom 1 holds the role; player 2 is not in it.
fn server() -> Fake {
    let mut fake = Fake {
        retry_after: 0.05,
        ..Fake::default()
    };
    fake.with(others(), 40);
    fake.with([id(1)], 1);
    fake.with([id(3)], 0);
    fake
}

/// A bridge syncing `role` from a stand-in serving `fake`, once its first
/// sync, at start, is over and forgotten by the stand-in.
async fn world_of(
    fake: Fake,
    role: ember_bridge::config::SupporterRole,
) -> (World, Arc<Mutex<Fake>>) {
    let (served, api_base) = discord_guild::serve().await;
    *served.lock().unwrap() = fake;
    let syncs = role.enabled;
    let world = World::with_supporters(api_base, role).await;
    if syncs {
        testing::until("the first sync", Duration::from_secs(10), || {
            discord_guild::syncs(world.bridge.state()) >= 1
        })
        .await;
    }
    served.lock().unwrap().seen.clear();
    (world, served)
}

async fn own(world: &World, member: &Member) -> Json_ {
    let (status, answer) = world.call(Method::GET, member, POINTS_PATH, None).await;
    assert_eq!(status, StatusCode::OK, "{answer}");
    answer
}

/// Whether `viewer` sees `member` marked, on the card and, for themselves,
/// beside their own points: the two must agree, and `false` is never written.
async fn marked(world: &World, viewer: &Member, member: &Member) -> bool {
    let card = world.card_of(viewer, member).await;
    assert_ne!(card, Json_::Null);
    let points = own(world, member).await;
    assert_eq!(points["points"], "counted", "{points}");
    for answer in [&card, &points] {
        assert_ne!(answer.get("supporter"), Some(&json!(false)), "{answer}");
    }
    let on_card = card.get("supporter") == Some(&json!(true));
    assert_eq!(points.get("supporter") == Some(&json!(true)), on_card);
    on_card
}

#[tokio::test]
async fn a_holder_of_the_role_is_marked_on_their_card_and_own_points() {
    let (world, fake) = world_of(server(), discord_guild::role()).await;
    let supporter = world.joined(1, 1, "Player 1").await;
    let outside = world.joined(2, 2, "Player 2").await;
    let member = world.joined(3, 3, "Player 3").await;

    assert!(marked(&world, &outside, &supporter).await);
    assert!(marked(&world, &supporter, &supporter).await);
    assert!(!marked(&world, &supporter, &outside).await);
    assert!(!marked(&world, &supporter, &member).await);
    // A card is answered from what the bridge holds: no look-up asked Discord.
    assert!(fake.lock().unwrap().seen.is_empty());

    // A sync reads the whole server, a page of a thousand after the last ID
    // of the one before, with the bot's token.
    discord_guild::sync(world.bridge.state()).await;
    let seen = std::mem::take(&mut fake.lock().unwrap().seen);
    let all: Vec<u64> = fake.lock().unwrap().members.keys().copied().collect();
    let page = |after| Seen {
        guild: GUILD.into(),
        after,
        limit: 1000,
        authorization: format!("Bot {TOKEN}"),
    };
    assert_eq!(seen, vec![page(0), page(all[999]), page(all[1999])]);
}

#[tokio::test]
async fn a_lapsed_supporter_loses_the_mark_and_a_new_one_gains_it_at_the_next_sync() {
    let (world, fake) = world_of(server(), discord_guild::role()).await;
    let lapsed = world.joined(1, 1, "Player 1").await;
    let joined = world.joined(3, 3, "Player 3").await;
    assert!(marked(&world, &joined, &lapsed).await);
    {
        let mut fake = fake.lock().unwrap();
        fake.members
            .get_mut(&id(1))
            .unwrap()
            .retain(|role| role != ROLE);
        fake.members.get_mut(&id(3)).unwrap().push(ROLE.into());
    }
    // Until the sync, the set stands.
    assert!(marked(&world, &joined, &lapsed).await);
    discord_guild::sync(world.bridge.state()).await;
    assert!(!marked(&world, &joined, &lapsed).await);
    assert!(marked(&world, &lapsed, &joined).await);
}

#[tokio::test]
async fn while_discord_fails_the_last_good_set_marks_for_a_day() {
    let (world, fake) = world_of(server(), discord_guild::role()).await;
    let mut supporter = world.joined(1, 1, "Player 1").await;
    let mut viewer = world.joined(2, 2, "Player 2").await;
    for status in [500, 403, 401, 404, 502] {
        fake.lock().unwrap().first.push_back(status);
        discord_guild::sync(world.bridge.state()).await;
        assert!(marked(&world, &viewer, &supporter).await, "{status}");
    }
    fake.lock().unwrap().first.extend([500; 2]);
    world.bridge.clock.advance(24 * 3600);
    discord_guild::sync(world.bridge.state()).await;
    for member in [&mut supporter, &mut viewer] {
        world.bridge.open_session(&mut member.player).await;
    }
    assert!(marked(&world, &viewer, &supporter).await);
    world.bridge.clock.advance(1);
    discord_guild::sync(world.bridge.state()).await;
    assert!(!marked(&world, &viewer, &supporter).await);
    // The next good sync marks again.
    discord_guild::sync(world.bridge.state()).await;
    assert!(marked(&world, &viewer, &supporter).await);
}

#[tokio::test]
async fn a_refused_first_sync_marks_nobody() {
    let mut fake = server();
    fake.first.push_back(403);
    let (world, served) = world_of(fake, discord_guild::role()).await;
    let supporter = world.joined(1, 1, "Player 1").await;
    let viewer = world.joined(2, 2, "Player 2").await;
    assert!(!marked(&world, &viewer, &supporter).await);
    // The refusal was the one request: nothing is asked again until the next sync.
    assert!(served.lock().unwrap().seen.is_empty());
    discord_guild::sync(world.bridge.state()).await;
    assert!(marked(&world, &viewer, &supporter).await);
}

#[tokio::test]
async fn discords_rate_limits_are_waited_out() {
    let (world, fake) = world_of(server(), discord_guild::role()).await;
    let supporter = world.joined(1, 1, "Player 1").await;
    let viewer = world.joined(2, 2, "Player 2").await;
    fake.lock()
        .unwrap()
        .members
        .get_mut(&id(1))
        .unwrap()
        .clear();
    discord_guild::sync(world.bridge.state()).await;
    assert!(!marked(&world, &viewer, &supporter).await);
    fake.lock()
        .unwrap()
        .members
        .get_mut(&id(1))
        .unwrap()
        .push(ROLE.into());

    assert_eq!(take(&fake).len(), 3);

    // A 429 is asked again after its retry_after, twice; a third ends the sync.
    fake.lock().unwrap().first.extend([429, 429]);
    discord_guild::sync(world.bridge.state()).await;
    assert!(marked(&world, &viewer, &supporter).await);
    let afters: Vec<u64> = take(&fake).iter().map(|seen| seen.after).collect();
    assert_eq!(&afters[..3], [0, 0, 0]);
    assert_eq!(afters.len(), 5);

    fake.lock()
        .unwrap()
        .members
        .get_mut(&id(1))
        .unwrap()
        .clear();
    fake.lock().unwrap().first.extend([429, 429, 429]);
    discord_guild::sync(world.bridge.state()).await;
    assert_eq!(take(&fake).len(), 3);
    assert!(
        marked(&world, &viewer, &supporter).await,
        "the last good set"
    );

    // A wait past a minute ends the sync at once.
    {
        let mut fake = fake.lock().unwrap();
        fake.first.push_back(429);
        fake.retry_after = 120.0;
    }
    let started = Instant::now();
    discord_guild::sync(world.bridge.state()).await;
    assert!(started.elapsed() < Duration::from_secs(10));
    assert_eq!(take(&fake).len(), 1);
    assert!(marked(&world, &viewer, &supporter).await);

    // A spent bucket waits for its reset before the next page.
    fake.lock().unwrap().reset_after = Some(0.3);
    let started = Instant::now();
    discord_guild::sync(world.bridge.state()).await;
    assert!(started.elapsed() >= Duration::from_millis(600));
    assert_eq!(take(&fake).len(), 3);
    assert!(!marked(&world, &viewer, &supporter).await);
}

fn take(fake: &Mutex<Fake>) -> Vec<Seen> {
    std::mem::take(&mut fake.lock().unwrap().seen)
}

#[tokio::test]
async fn switched_off_the_bridge_marks_nobody_and_asks_discord_nothing() {
    let role = ember_bridge::config::SupporterRole {
        enabled: false,
        ..discord_guild::role()
    };
    let (world, fake) = world_of(server(), role).await;
    let supporter = world.joined(1, 1, "Player 1").await;
    let viewer = world.joined(2, 2, "Player 2").await;
    discord_guild::sync(world.bridge.state()).await;
    assert!(!marked(&world, &viewer, &supporter).await);
    assert_eq!(discord_guild::syncs(world.bridge.state()), 0);
    assert!(fake.lock().unwrap().seen.is_empty());
}

#[tokio::test]
async fn a_player_without_discord_has_no_points_and_no_mark() {
    let (world, _fake) = world_of(server(), discord_guild::role()).await;
    let unlinked = player(&world.bridge, 9).await;
    let (status, answer) = common::public_rooms::send(
        &world.bridge,
        Method::GET,
        unlinked.token(),
        IP,
        POINTS_PATH,
        None,
    )
    .await;
    assert_eq!(status, StatusCode::OK, "{answer}");
    assert_eq!(answer, json!({ "points": "no_account" }));
}
