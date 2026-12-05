//! `rooms`: public rooms, listed by this bridge and hosted by a supervisor on
//! this machine.
use ember_protocol::game::Game;
use serde::{Deserialize, Serialize};

use super::{Accounts, PublicDoor};

fn friends_on() -> bool {
    true
}

#[derive(Clone, Debug, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Rooms {
    /// The room supervisor's loopback API, such as `http://127.0.0.1:8790`.
    /// Its bearer secret is `rooms_supervisor_secret` in the integration
    /// secrets.
    pub supervisor_url: String,
    /// Room tickets carry the joiner's skill badge. Games are rated either
    /// way, so the bands can be calibrated before anyone sees one.
    #[serde(default)]
    pub skill_badges: bool,
    /// Friends are on: the friends routes, the `friends` capability, the card
    /// look-up's `friend` selector and a card's `relation`. On by default; an
    /// operator turns them off with `false`. They also need Discord sign-in,
    /// since a friend list belongs to a Discord account. Off on a bridge
    /// whose `game` is not `usf4`, its players keep their friends on another
    /// bridge, and a card here shows the friend code its player saved for
    /// that one (`cards::codes_shown`).
    #[serde(default = "friends_on")]
    pub friends: bool,
    /// Discord user IDs of Ember's developers: their badge is the developer
    /// mark in place of a class, and they are not on the ranking board. Their
    /// games are rated as anyone's, so their opponents' ratings stay fair.
    #[serde(default)]
    pub developers: Vec<String>,
    /// The game this bridge's players play (`ember_protocol::rooms::GAMES`):
    /// the game of an answer that is one game's (the classes on cards, friends
    /// and points) for a caller whose Ember has not said which, and the roster
    /// a saved main is checked against (`game::of_bridge`). `usf4` when
    /// absent; SFV Ember's own bridge sets `sfv` (server/sfv-bridge/upgrade.sh).
    /// Rooms of every game are listed and rated whatever it says.
    #[serde(default)]
    pub game: Game,
    /// Games of private rooms earn points (FP and BP, never a rating) when
    /// both players report the same game (`skill::private_games`;
    /// docs/design/FIGHTER_LEVELS.md, "Private rooms"). Off when absent.
    #[serde(default, skip_serializing_if = "std::ops::Not::not")]
    pub private_room_points: bool,
    /// What the door of a public room nobody's connection opened checks
    /// (`moderation::admit`). `null` lets every player in, for a bridge whose
    /// players' Ember builds cannot yet show the code of conduct or a
    /// moderator's case; moderators can then close rooms but open no cases.
    /// Required either way (`super::door::stated`).
    #[serde(deserialize_with = "super::door::stated")]
    pub door: Option<PublicDoor>,
}

impl Rooms {
    /// What the `rooms` block needs of the rest of the configuration: a
    /// loopback supervisor, its secret, a game public rooms are for, and
    /// Discord where the door asks for a Discord account.
    pub(super) fn validate(&self, has_secrets: bool, has_discord: bool) -> Result<(), String> {
        if !is_loopback_origin(&self.supervisor_url) {
            return Err("rooms.supervisor_url must be a loopback http origin".into());
        }
        if !has_secrets {
            return Err("rooms needs integration_secrets for the supervisor secret".into());
        }
        let takes_discord = matches!(
            self.door.and_then(PublicDoor::accounts),
            Some(Accounts::Discord { .. } | Accounts::SteamOrDiscord { .. })
        );
        if takes_discord && !has_discord {
            return Err(
                "rooms.door.discord_min_age_days needs discord; set it to null to \
                 open public rooms without a Discord account (a Steam account \
                 alone, or none with \"steam\": false)"
                    .into(),
            );
        }
        Ok(())
    }
}

/// `http://` plus a loopback host and an optional port, nothing else.
fn is_loopback_origin(text: &str) -> bool {
    let Ok(url) = url::Url::parse(text) else {
        return false;
    };
    let host_is_loopback = match url.host() {
        Some(url::Host::Domain(name)) => name == "localhost",
        Some(url::Host::Ipv4(address)) => address.is_loopback(),
        Some(url::Host::Ipv6(address)) => address.is_loopback(),
        None => false,
    };
    url.scheme() == "http"
        && host_is_loopback
        && url.username().is_empty()
        && url.password().is_none()
        && matches!(url.path(), "" | "/")
        && url.query().is_none()
        && url.fragment().is_none()
}
