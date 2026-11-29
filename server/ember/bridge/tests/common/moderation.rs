//! A bridge that moderates its public rooms, its moderators and players, and
//! the web desk they act from, shared by the moderation tests.
use std::sync::{Arc, Mutex};

use ember_bridge::{
    config::{self, ModeratorRoles},
    integrations::Secrets,
    testing::{
        discord_guild::{self, GUILD, ROLE, TOKEN},
        random16,
    },
};
use ember_protocol::{
    challenge::{Action, Method},
    encoding::b64u,
    moderation::CASES_PATH,
};
use reqwest::StatusCode;
use serde_json::{Value as Json, json};
use zeroize::Zeroizing;

use super::{
    Bridge, Player, public_rooms, read, seed, sign_in,
    supervisor::{self, Supervisor},
};

/// Discord accounts from 2016: two moderators and a player in Ember's server.
pub const MODERATOR: &str = "175928847299117001";
pub const OTHER_MODERATOR: &str = "175928847299117002";
pub const PLAYER: &str = "175928847299117003";
/// Another player's account, from 2016, in Ember's server.
pub const OTHER_PLAYER: &str = "175928847299117004";

/// The stand-in Discord server the bridge reads its moderators from.
pub type Guild = Arc<Mutex<discord_guild::Fake>>;

/// A bridge that connects Discord, whose moderators hold `ROLE` in the
/// stand-in's server, and the stand-ins it talks to.
pub async fn start() -> (Bridge, Supervisor, Guild) {
    start_with(|_| {}).await
}

/// `start`, with the configuration `adjust` changes last.
pub async fn start_with(
    adjust: impl FnOnce(&mut ember_bridge::Config),
) -> (Bridge, Supervisor, Guild) {
    let (fake, url) = supervisor::fake_supervisor().await;
    let (guild, api_base) = discord_guild::serve().await;
    {
        let mut guild = guild.lock().unwrap();
        for moderator in [MODERATOR, OTHER_MODERATOR] {
            guild
                .members
                .insert(moderator.parse().unwrap(), vec![ROLE.to_owned()]);
        }
        for player in [PLAYER, OTHER_PLAYER] {
            guild.members.insert(player.parse().unwrap(), Vec::new());
        }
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
            adjust(config);
        },
        secrets(),
    )
    .await;
    (bridge, fake, guild)
}

/// The integration secrets `start` gives its bridge.
pub fn secrets() -> Secrets {
    Secrets {
        discord_client_secret: Some(Zeroizing::new("test-secret".into())),
        discord_bot_token: Some(Zeroizing::new(TOKEN.into())),
        ..supervisor::secrets()
    }
}

/// A player who accepted the code of conduct, with Discord account `discord`.
pub async fn member(bridge: &Bridge, byte: u8, discord: &str) -> Player {
    let player = public_rooms::player(bridge, byte).await;
    seed::link_discord(bridge.state(), discord, player.id().as_str(), "player").await;
    player
}

/// The value of cookie `name` a response sets.
pub fn set_cookie(response: &reqwest::Response, name: &str) -> Option<String> {
    let prefix = format!("{name}=");
    response
        .headers()
        .get_all("set-cookie")
        .iter()
        .filter_map(|value| value.to_str().ok())
        .find_map(|value| value.strip_prefix(prefix.as_str()))
        .map(|rest| rest.split(';').next().unwrap_or_default().to_owned())
}

/// A started sign-in on the moderators' page: its state and the browser's
/// cookie that ties it to the browser.
pub struct ModSignIn {
    pub state: String,
    pub kept: String,
}

impl ModSignIn {
    /// Starts one from network address `ip`; the answer when it did not
    /// start.
    pub async fn start(bridge: &Bridge, ip: &str) -> Result<Self, StatusCode> {
        let started = bridge
            .client
            .get(bridge.url("/web/sign-in/discord"))
            .header("x-real-ip", ip)
            .send()
            .await
            .unwrap();
        if started.status() != StatusCode::SEE_OTHER {
            return Err(started.status());
        }
        let location = url::Url::parse(started.headers()["location"].to_str().unwrap()).unwrap();
        let (_, state) = location
            .query_pairs()
            .find(|(key, _)| key == "state")
            .unwrap();
        Ok(Self {
            state: state.into_owned(),
            kept: set_cookie(&started, "ember_desk_state").unwrap(),
        })
    }

    /// Discord's callback signing in account `discord`, from the browser
    /// that started it when `cookie` is the one it kept.
    pub async fn back(
        &self,
        bridge: &Bridge,
        discord: &str,
        cookie: Option<&str>,
    ) -> reqwest::Response {
        let mut request = bridge.client.get(bridge.url(&format!(
            "/v1/discord/callback?code={discord}&state={}",
            self.state
        )));
        if let Some(cookie) = cookie {
            request = request.header("cookie", format!("ember_desk_state={cookie}"));
        }
        request.send().await.unwrap()
    }
}

/// Signs in on the moderators' page with Discord account `discord` (the
/// stand-in signs in the user ID the code names): the desk session, or
/// `None` when the bridge turned the account away.
pub async fn sign_in_on_mod(bridge: &Bridge, discord: &str) -> Option<String> {
    let started = ModSignIn::start(bridge, "198.51.100.200").await.unwrap();
    let back = started.back(bridge, discord, Some(&started.kept)).await;
    let session = set_cookie(&back, "ember_desk")?;
    assert_eq!(back.headers()["location"], "/mod");
    Some(session)
}

/// A browser on the web desk.
pub struct Desk {
    pub cookie: String,
    pub csrf: String,
}

impl Desk {
    /// Opened from Ember.
    pub async fn open(bridge: &Bridge, player: &Player) -> Self {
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

    /// Signed in on the moderators' page with Discord account `discord`.
    pub async fn on_mod(bridge: &Bridge, discord: &str) -> Self {
        let session = sign_in_on_mod(bridge, discord).await.unwrap();
        Self::of(bridge, session).await.0
    }

    /// Signed in with sign-in site `site` alone, as `ember_id`.
    pub async fn with_site(bridge: &Bridge, ember_id: &str, site: &str) -> (Self, Json) {
        let session = ember_bridge::testing::desk_session(bridge.state(), ember_id, site).await;
        Self::of(bridge, session).await
    }

    /// Session `session`, and what `/web/session` says of it.
    pub async fn of(bridge: &Bridge, session: String) -> (Self, Json) {
        let cookie = format!("ember_desk={session}");
        let request = bridge.client.get(bridge.url("/web/session"));
        let (_, me) = read(request.header("cookie", &cookie).send().await.unwrap()).await;
        let csrf = me["csrf"].as_str().unwrap().to_owned();
        (Self { cookie, csrf }, me)
    }

    /// What `/web/session` says of this session now.
    pub async fn me(&self, bridge: &Bridge) -> (StatusCode, Json) {
        self.get(bridge, "/web/session").await
    }

    pub async fn get(&self, bridge: &Bridge, path: &str) -> (StatusCode, Json) {
        let request = bridge.client.get(bridge.url(path));
        read(request.header("cookie", &self.cookie).send().await.unwrap()).await
    }

    pub async fn post(&self, bridge: &Bridge, path: &str, body: Json) -> (StatusCode, Json) {
        self.post_with(bridge, path, body, &[]).await
    }

    /// Opens a case as a desk dialog does: under an `Idempotency-Key` of
    /// its own.
    pub async fn open_case(&self, bridge: &Bridge, case: Json) -> (StatusCode, Json) {
        let key = b64u(&random16());
        self.open_case_keyed(bridge, case, &key).await
    }

    /// Opens a case under `key`.
    pub async fn open_case_keyed(
        &self,
        bridge: &Bridge,
        case: Json,
        key: &str,
    ) -> (StatusCode, Json) {
        self.post_with(bridge, CASES_PATH, case, &[("idempotency-key", key)])
            .await
    }

    /// `post` without the session's CSRF header.
    pub async fn post_without_csrf(
        &self,
        bridge: &Bridge,
        path: &str,
        body: Json,
    ) -> (StatusCode, Json) {
        let request = bridge
            .client
            .post(bridge.url(path))
            .header("cookie", &self.cookie)
            .header("content-type", "application/json")
            .body(body.to_string());
        read(request.send().await.unwrap()).await
    }

    /// `post`, with more headers.
    pub async fn post_with(
        &self,
        bridge: &Bridge,
        path: &str,
        body: Json,
        headers: &[(&str, &str)],
    ) -> (StatusCode, Json) {
        let mut request = bridge
            .client
            .post(bridge.url(path))
            .header("cookie", &self.cookie)
            .header("x-ember-csrf", &self.csrf)
            .header("content-type", "application/json")
            .body(body.to_string());
        for (name, value) in headers {
            request = request.header(*name, *value);
        }
        read(request.send().await.unwrap()).await
    }
}

/// A case of `kind` on `ember_id` as a desk dialog sends it, lasting
/// `duration_secs` when given.
pub fn case(kind: &str, ember_id: &str, duration_secs: Option<u64>) -> Json {
    let mut case = json!({ "kind": kind, "ember_id": ember_id, "reason_code": "hate",
                           "reason": format!("{kind} for a hateful room name") });
    if let Some(secs) = duration_secs {
        case["duration_secs"] = json!(secs);
    }
    case
}

/// One row of the bridge's audit log.
#[derive(Debug, PartialEq, Eq)]
pub struct Audited {
    pub actor_class: String,
    pub actor_id: String,
    pub action: String,
    pub target: String,
    pub reason: Option<String>,
}

/// The audit rows of moderation's actions, oldest first.
pub async fn audited(bridge: &Bridge) -> Vec<Audited> {
    bridge
        .state()
        .db
        .read(|tx| {
            let mut statement = tx.prepare(
                "SELECT actor_class, actor_id, action, target, reason FROM audit_entries
                 WHERE action LIKE 'moderation.%' ORDER BY id",
            )?;
            let rows = statement.query_map([], |row| {
                Ok(Audited {
                    actor_class: row.get(0)?,
                    actor_id: row.get(1)?,
                    action: row.get(2)?,
                    target: row.get(3)?,
                    reason: row.get(4)?,
                })
            })?;
            Ok(rows.collect::<rusqlite::Result<Vec<_>>>()?)
        })
        .await
        .unwrap()
}
