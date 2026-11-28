//! Moderation (docs/design/MODERATION.md): moderators, known by a Discord
//! role, close public rooms and open cases from the web desk opened from
//! Ember, and a case keeps its player out of public rooms. The door of public
//! rooms asks for the code of conduct and, where the bridge connects
//! Discord, a Discord account.
mod common;

use common::{
    Bridge, Player,
    public_rooms::{self, create_room, open_room, reason},
    read, seed, sign_in,
    supervisor::{self, Supervisor},
};
use ember_bridge::{
    config::{self, ModeratorRoles},
    integrations::Secrets,
    testing::discord_guild::{self, GUILD, ROLE, TOKEN},
};
use ember_protocol::{
    challenge::{Action, Method},
    moderation::{
        CASES_PATH, CONDUCT_PATH, CONDUCT_VERSION, ROOMS_PATH, STANDING_PATH, close_path,
        lift_path, player_path,
    },
};
use reqwest::StatusCode;
use serde_json::{Value as Json, json};
use zeroize::Zeroizing;

/// Discord accounts from 2016: two moderators and a player in Ember's server.
const MODERATOR: &str = "175928847299117001";
const OTHER_MODERATOR: &str = "175928847299117002";
const PLAYER: &str = "175928847299117003";

/// A bridge that connects Discord, whose moderators hold `ROLE` in the
/// stand-in's server, and the stand-ins it talks to.
async fn start() -> (Bridge, Supervisor, impl Sized) {
    let (fake, url) = supervisor::fake_supervisor().await;
    let (guild, api_base) = discord_guild::serve().await;
    {
        let mut guild = guild.lock().unwrap();
        for moderator in [MODERATOR, OTHER_MODERATOR] {
            guild
                .members
                .insert(moderator.parse().unwrap(), vec![ROLE.to_owned()]);
        }
        guild.members.insert(PLAYER.parse().unwrap(), Vec::new());
    }
    let bridge = Bridge::start_with(
        |config| {
            supervisor::enable(config, url);
            config.discord = Some(config::Discord {
                client_id: "1546980049692135514".into(),
                api_base,
                guild_id: Some(GUILD.into()),
                supporters: None,
                moderation: Some(ModeratorRoles {
                    role_ids: vec![ROLE.into()],
                }),
            });
            config.rooms.as_mut().unwrap().door = Some(config::PublicDoor {
                discord_min_age_days: Some(7),
            });
        },
        Secrets {
            discord_client_secret: Some(Zeroizing::new("test-secret".into())),
            discord_bot_token: Some(Zeroizing::new(TOKEN.into())),
            ..supervisor::secrets()
        },
    )
    .await;
    (bridge, fake, guild)
}

/// A player who accepted the code of conduct, with Discord account `discord`.
async fn member(bridge: &Bridge, byte: u8, discord: &str) -> Player {
    let player = public_rooms::player(bridge, byte).await;
    seed::link_discord(bridge.state(), discord, player.id().as_str(), "player").await;
    player
}

/// The value of cookie `name` a response sets.
fn set_cookie(response: &reqwest::Response, name: &str) -> Option<String> {
    let prefix = format!("{name}=");
    response
        .headers()
        .get_all("set-cookie")
        .iter()
        .filter_map(|value| value.to_str().ok())
        .find_map(|value| value.strip_prefix(prefix.as_str()))
        .map(|rest| rest.split(';').next().unwrap_or_default().to_owned())
}

/// Signs in on the moderators' page with Discord account `discord` (the
/// stand-in signs in the user ID the code names): the desk session, or
/// `None` when the bridge turned the account away.
async fn sign_in_on_mod(bridge: &Bridge, discord: &str) -> Option<String> {
    let started = bridge
        .client
        .get(bridge.url("/web/sign-in/discord"))
        .send()
        .await
        .unwrap();
    assert_eq!(started.status(), StatusCode::SEE_OTHER);
    let location = url::Url::parse(started.headers()["location"].to_str().unwrap()).unwrap();
    let (_, state) = location
        .query_pairs()
        .find(|(key, _)| key == "state")
        .unwrap();
    let kept = set_cookie(&started, "ember_desk_state").unwrap();
    let back = bridge
        .client
        .get(bridge.url(&format!(
            "/v1/discord/callback?code={discord}&state={state}"
        )))
        .header("cookie", format!("ember_desk_state={kept}"))
        .send()
        .await
        .unwrap();
    let session = set_cookie(&back, "ember_desk")?;
    assert_eq!(back.headers()["location"], "/mod");
    Some(session)
}

/// A browser on the web desk.
struct Desk {
    cookie: String,
    csrf: String,
}

impl Desk {
    /// Opened from Ember.
    async fn open(bridge: &Bridge, player: &Player) -> Self {
        let (status, made) = sign_in::send(
            bridge,
            player,
            Action::SiteConnect,
            Method::Post,
            "/v1/web-sessions/handoff",
            json!({}),
        )
        .await;
        assert_eq!(status, StatusCode::CREATED, "{made}");
        let link = format!("/desk/h/{}", made["token"].as_str().unwrap());
        let opened = bridge.client.get(bridge.url(&link)).send().await.unwrap();
        let (desk, me) = Self::of(bridge, set_cookie(&opened, "ember_desk").unwrap()).await;
        assert_eq!(me["from_game"], true);
        desk
    }

    /// Session `session`, and what `/web/session` says of it.
    async fn of(bridge: &Bridge, session: String) -> (Self, Json) {
        let cookie = format!("ember_desk={session}");
        let request = bridge.client.get(bridge.url("/web/session"));
        let (_, me) = read(request.header("cookie", &cookie).send().await.unwrap()).await;
        let csrf = me["csrf"].as_str().unwrap().to_owned();
        (Self { cookie, csrf }, me)
    }

    async fn get(&self, bridge: &Bridge, path: &str) -> (StatusCode, Json) {
        let request = bridge.client.get(bridge.url(path));
        read(request.header("cookie", &self.cookie).send().await.unwrap()).await
    }

    async fn post(&self, bridge: &Bridge, path: &str, body: Json) -> (StatusCode, Json) {
        let request = bridge
            .client
            .post(bridge.url(path))
            .header("cookie", &self.cookie)
            .header("x-ember-csrf", &self.csrf)
            .header("content-type", "application/json")
            .body(body.to_string());
        read(request.send().await.unwrap()).await
    }
}

// A moderator signs in with Discord on the moderators' page and closes a
// room from there; anyone else's Discord sign-in is turned away, and a
// change without the session's CSRF token is refused.
#[tokio::test]
async fn a_moderator_signs_in_with_discord_on_the_moderators_page() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let room_id = open_room(&bridge, &host, "198.51.100.3", 4).await;
    assert_eq!(sign_in_on_mod(&bridge, PLAYER).await, None);

    let session = sign_in_on_mod(&bridge, MODERATOR).await.unwrap();
    let (desk, me) = Desk::of(&bridge, session).await;
    assert_eq!(me["moderator"], true);
    assert_eq!(me["moderation_changes"], true);
    assert_eq!(me["from_game"], false);
    let closing = json!({ "reason": "Hateful room name" });
    let forged = Desk {
        cookie: desk.cookie.clone(),
        csrf: "forged".into(),
    };
    let (status, _) = forged
        .post(&bridge, &close_path(&room_id), closing.clone())
        .await;
    assert_eq!(status, StatusCode::FORBIDDEN);
    let (status, closed) = desk.post(&bridge, &close_path(&room_id), closing).await;
    assert_eq!(status, StatusCode::NO_CONTENT, "{closed}");
}

#[tokio::test]
async fn a_moderator_closes_a_room_and_keeps_its_host_out_until_the_case_is_lifted() {
    let (bridge, _supervisor, _guild) = start().await;
    let moderator = member(&bridge, 1, MODERATOR).await;
    let other_moderator = member(&bridge, 2, OTHER_MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let room_id = open_room(&bridge, &host, "198.51.100.3", 4).await;
    let host_id = host.id().as_str().to_owned();

    // Someone without the role sees nothing, with the game or the desk.
    let (status, _) = bridge.get(host.token(), ROOMS_PATH).await;
    assert_eq!(status, StatusCode::FORBIDDEN);
    let (status, _) = Desk::open(&bridge, &host)
        .await
        .get(&bridge, ROOMS_PATH)
        .await;
    assert_eq!(status, StatusCode::FORBIDDEN);

    // A moderator reads with the game, and changes only from the desk.
    let (status, rooms) = bridge.get(moderator.token(), ROOMS_PATH).await;
    assert_eq!(status, StatusCode::OK, "{rooms}");
    assert_eq!(rooms["rooms"][0]["room_id"], room_id.as_str());
    assert_eq!(rooms["rooms"][0]["creator"], host_id.as_str());
    let closing = json!({ "reason": "Hateful room name" });
    let (status, _) = bridge
        .post(moderator.token(), &close_path(&room_id), closing.clone())
        .await;
    assert_eq!(status, StatusCode::FORBIDDEN);
    let desk = Desk::open(&bridge, &moderator).await;
    let (status, closed) = desk.post(&bridge, &close_path(&room_id), closing).await;
    assert_eq!(status, StatusCode::NO_CONTENT, "{closed}");
    let (_, rooms) = desk.get(&bridge, ROOMS_PATH).await;
    assert_eq!(rooms["rooms"], json!([]));

    // A timeout keeps the host out, on their own standing too.
    let timeout = json!({ "kind": "timeout", "ember_id": host_id, "reason_code": "name",
                          "reason": "Hateful room name", "room_id": room_id,
                          "duration_secs": 86_400 });
    let (status, opened) = desk.post(&bridge, CASES_PATH, timeout).await;
    assert_eq!(status, StatusCode::CREATED, "{opened}");
    let case = opened["case"].as_u64().unwrap();
    let (status, refused) = create_room(&bridge, &host, "198.51.100.3", "Again", 4).await;
    assert_eq!(status, StatusCode::FORBIDDEN, "{refused}");
    assert_eq!(reason(&refused), "sanctioned");
    assert_eq!(refused["error"]["details"]["case"], case);
    assert_eq!(refused["error"]["details"]["message"], "Hateful room name");
    let (_, standing) = bridge.get(host.token(), STANDING_PATH).await;
    assert_eq!(standing["barred"]["case"], case);

    // Moderators open no case on each other.
    let on_moderator = json!({ "kind": "warning", "ember_id": other_moderator.id().as_str(),
                               "reason_code": "other", "reason": "Test" });
    let (status, _) = desk.post(&bridge, CASES_PATH, on_moderator).await;
    assert_eq!(status, StatusCode::FORBIDDEN);

    // The file shows who opened the case; lifting it lets the host back in.
    let (_, file) = desk.get(&bridge, &player_path(&host_id)).await;
    assert_eq!(file["discord"], PLAYER);
    assert_eq!(file["cases"][0]["issued_by"], MODERATOR);
    let lifting = json!({ "reason": "Renamed and apologised" });
    let (status, _) = desk.post(&bridge, &lift_path(case), lifting).await;
    assert_eq!(status, StatusCode::NO_CONTENT);
    let (status, _) = create_room(&bridge, &host, "198.51.100.3", "Again", 4).await;
    assert_eq!(status, StatusCode::CREATED);
}

#[tokio::test]
async fn the_door_asks_for_the_code_of_conduct_then_a_discord_account() {
    let (bridge, _supervisor, _guild) = start().await;
    let mut player = bridge.player(4);
    bridge.open_session(&mut player).await;
    let (status, refused) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(status, StatusCode::FORBIDDEN, "{refused}");
    assert_eq!(reason(&refused), "conduct_required");
    assert_eq!(refused["error"]["details"]["version"], CONDUCT_VERSION);

    let outdated = json!({ "version": CONDUCT_VERSION + 1 });
    let (status, _) = bridge.post(player.token(), CONDUCT_PATH, outdated).await;
    assert_eq!(status, StatusCode::BAD_REQUEST);
    public_rooms::accept_conduct(&bridge, &player).await;
    let (_, standing) = bridge.get(player.token(), STANDING_PATH).await;
    assert_eq!(standing, json!({ "conduct": CONDUCT_VERSION }));
    let (_, refused) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(reason(&refused), "discord_required");

    seed::link_discord(bridge.state(), PLAYER, player.id().as_str(), "player").await;
    let (status, made) = create_room(&bridge, &player, "198.51.100.4", "Casuals", 4).await;
    assert_eq!(status, StatusCode::CREATED, "{made}");
}
