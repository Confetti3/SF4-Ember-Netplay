//! Supervisor configuration, loaded from the JSON file named on the command
//! line, and the timings derived from it.
use std::{collections::BTreeMap, net::SocketAddr, path::Path, time::Duration};

use serde::Deserialize;
use sha2::{Digest, Sha256};
use subtle::ConstantTimeEq;

pub const MIN_SECRET_BYTES: usize = 32;
pub const MAX_ROOMS_LIMIT: usize = 1024;
/// Ports below this are never handed to a room host.
pub const MIN_PORT: u16 = 1024;

/// The games a room host build can be for: `usf4` (SF4 Ember), `sfv` (SFV
/// Ember) and `sfxt` (SFxT Ember). The same keys are `ember_protocol::game::Game::NAMES` (this crate does
/// not depend on ember-protocol); a test in `protocol.rs` checks them against
/// it.
pub const GAMES: [&str; 3] = [DEFAULT_GAME, "sfv", "sfxt"];
/// The game of a build or a request that names none.
pub const DEFAULT_GAME: &str = "usf4";

/// `DEFAULT_GAME`, for a `game` that is absent.
pub fn default_game() -> String {
    DEFAULT_GAME.to_owned()
}

/// Whether a `game` is the default, and so left out of what is written.
pub fn is_default_game(game: &str) -> bool {
    game == DEFAULT_GAME
}

/// The room host builds the supervisor runs, by the build ids they serve.
///
/// A build serves one id (SF4 Ember's sidecar build hash, SFV Ember's
/// `sfv-ember/...` id). A family's build serves every id `<family>/<fingerprint>`
/// whose fingerprint holds no `/`: a release whose build ids vary with each
/// player's installed game (SFxT Ember's `sfxt/<version>/<hash>`, family
/// `sfxt/<version>`: the hash covers the game's data and the player's settings,
/// docs/design/PUBLIC_ROOMS.md in SFxT Ember). A room is still made for its
/// creator's exact id, and players join only rooms of their own.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Builds {
    pub exact: BTreeMap<String, Build>,
    pub families: BTreeMap<String, Build>,
}

impl Builds {
    /// The build that runs rooms of build `id`: the one for `id` itself, else
    /// its family's.
    pub fn for_id(&self, id: &str) -> Option<&Build> {
        self.exact.get(id).or_else(|| {
            let (family, fingerprint) = id.rsplit_once('/')?;
            if fingerprint.is_empty() {
                return None;
            }
            self.families.get(family)
        })
    }

    /// Every build by the name an operator reads, sorted: an id as itself, a
    /// family as the id prefix it serves (`<family>/`, the form `GET /limits`
    /// lists and the SFxT kit's setup.sh looks for).
    pub fn listed(&self) -> BTreeMap<String, &Build> {
        let ids = self.exact.iter().map(|(id, build)| (id.clone(), build));
        let families = self
            .families
            .iter()
            .map(|(family, build)| (format!("{family}/"), build));
        ids.chain(families).collect()
    }

    fn validate(&self) -> Result<(), String> {
        for (id, build) in &self.exact {
            if id.is_empty() || id.len() > 128 || !id.bytes().all(|byte| byte.is_ascii_graphic()) {
                return Err("every build id must be 1 to 128 printable characters".to_owned());
            }
            build.validate(id)?;
        }
        for (family, build) in &self.families {
            if family.is_empty()
                || family.len() > 127
                || family.ends_with('/')
                || !family.bytes().all(|byte| byte.is_ascii_graphic())
            {
                return Err(
                    "every build family must be 1 to 127 printable characters, named without a trailing /"
                        .to_owned(),
                );
            }
            build.validate(family)?;
        }
        Ok(())
    }

    /// The `builds` and `families` of a configuration file. A `builds` key
    /// ending in `/` is a family written the way configurations were before
    /// `families` existed (`sfxt/<version>/`, as the SFxT kit's setup.sh
    /// writes it): it is read as the family without its slash, here alone.
    fn read(
        builds: BTreeMap<String, Build>,
        families: BTreeMap<String, Build>,
    ) -> Result<Self, String> {
        let mut read = Self {
            exact: BTreeMap::new(),
            families,
        };
        for (key, build) in builds {
            match key.strip_suffix('/') {
                Some(family) => {
                    if read.families.insert(family.to_owned(), build).is_some() {
                        return Err(format!("build family {family} is written twice"));
                    }
                }
                None => {
                    read.exact.insert(key, build);
                }
            }
        }
        Ok(read)
    }
}

/// A room host build the supervisor can run. Each client release needs room
/// hosts built from the same commit, for its sidecar build hash or for its
/// family of build ids (`Builds`).
#[derive(Clone, Debug, PartialEq, Eq, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Build {
    /// Path to the `sf4e-room-host` binary.
    pub room_host: String,
    /// Path to the `sf4-net` helper the room host starts.
    pub helper: String,
    /// The game the build is for (`GAMES`); `DEFAULT_GAME` when absent. A
    /// room is created on the build only for the same game.
    #[serde(default = "default_game")]
    pub game: String,
}

impl Build {
    fn validate(&self, name: &str) -> Result<(), String> {
        if self.room_host.is_empty() || self.helper.is_empty() {
            return Err(format!("build {name} needs room_host and helper paths"));
        }
        if !GAMES.contains(&self.game.as_str()) {
            return Err(format!(
                "build {name} has game {:?}; a game is one of {}",
                self.game,
                GAMES.join(", ")
            ));
        }
        Ok(())
    }
}

#[derive(Clone, Debug, Deserialize)]
#[serde(try_from = "ConfigFile")]
pub struct Config {
    pub bind: String,
    /// File holding the bearer secret shared with the bridge.
    pub secret_file: String,
    pub max_rooms: usize,
    /// Inclusive UDP port range handed out to room hosts, lowest first.
    pub port_range: [u16; 2],
    /// Seconds a room may sit at zero members before it is closed.
    pub empty_close_secs: u64,
    /// Seconds a draining supervisor waits for rooms to end on their own.
    pub drain_secs: u64,
    pub builds: Builds,
}

/// The configuration file as written: `builds` by id, `families` by family
/// name (`Builds`).
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct ConfigFile {
    #[serde(default = "default_bind")]
    bind: String,
    secret_file: String,
    #[serde(default = "default_max_rooms")]
    max_rooms: usize,
    #[serde(default = "default_port_range")]
    port_range: [u16; 2],
    #[serde(default = "default_empty_close_secs")]
    empty_close_secs: u64,
    #[serde(default = "default_drain_secs")]
    drain_secs: u64,
    #[serde(default)]
    builds: BTreeMap<String, Build>,
    #[serde(default)]
    families: BTreeMap<String, Build>,
}

impl TryFrom<ConfigFile> for Config {
    type Error = String;

    fn try_from(file: ConfigFile) -> Result<Self, String> {
        Ok(Self {
            bind: file.bind,
            secret_file: file.secret_file,
            max_rooms: file.max_rooms,
            port_range: file.port_range,
            empty_close_secs: file.empty_close_secs,
            drain_secs: file.drain_secs,
            builds: Builds::read(file.builds, file.families)?,
        })
    }
}

fn default_bind() -> String {
    "127.0.0.1:47830".to_owned()
}

fn default_max_rooms() -> usize {
    8
}

fn default_port_range() -> [u16; 2] {
    [45800, 45899]
}

fn default_empty_close_secs() -> u64 {
    120
}

fn default_drain_secs() -> u64 {
    600
}

impl Config {
    /// Reads and checks the configuration file alone, as a reload does.
    pub fn load(path: &Path) -> Result<Self, String> {
        let text = std::fs::read_to_string(path)
            .map_err(|error| format!("cannot read {}: {error}", path.display()))?;
        let config: Config = serde_json::from_str(&text)
            .map_err(|error| format!("invalid configuration {}: {error}", path.display()))?;
        config.validate()?;
        Ok(config)
    }

    pub fn bind_address(&self) -> Result<SocketAddr, String> {
        let address: SocketAddr = self
            .bind
            .parse()
            .map_err(|_| "bind needs an address and port, such as 127.0.0.1:47830".to_owned())?;
        // The bridge reaches the supervisor over loopback with a shared
        // secret; a public bind would expose room control to the network.
        if !address.ip().is_loopback() {
            return Err("bind must be a loopback address".to_owned());
        }
        Ok(address)
    }

    pub fn validate(&self) -> Result<(), String> {
        self.bind_address()?;
        let [low, high] = self.port_range;
        // Each room holds two ports, so the range must have at least two.
        if low < MIN_PORT || low >= high {
            return Err(format!(
                "port_range must be two different ports from {MIN_PORT} up, lowest first"
            ));
        }
        if !(1..=MAX_ROOMS_LIMIT).contains(&self.max_rooms) {
            return Err(format!("max_rooms must be 1 to {MAX_ROOMS_LIMIT}"));
        }
        if self.empty_close_secs == 0 {
            return Err("empty_close_secs must be at least 1".to_owned());
        }
        self.builds.validate()
    }
}

/// A validated configuration plus the digest of the shared secret. The
/// secret itself is not kept after start-up.
pub struct Settings {
    pub config: Config,
    secret_digest: [u8; 32],
}

impl std::fmt::Debug for Settings {
    fn fmt(&self, formatter: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        formatter
            .debug_struct("Settings")
            .field("config", &self.config)
            .finish_non_exhaustive()
    }
}

impl Settings {
    pub fn new(config: Config, secret: &[u8]) -> Result<Self, String> {
        config.validate()?;
        let secret = secret.trim_ascii();
        if secret.len() < MIN_SECRET_BYTES {
            return Err(format!(
                "the secret must be at least {MIN_SECRET_BYTES} bytes"
            ));
        }
        Ok(Self {
            config,
            secret_digest: Sha256::digest(secret).into(),
        })
    }

    /// Reads the configuration and the secret file it names.
    pub fn load(path: &Path) -> Result<Self, String> {
        let config = Config::load(path)?;
        let secret = std::fs::read(&config.secret_file)
            .map_err(|error| format!("cannot read the secret file: {error}"))?;
        Self::new(config, &secret)
    }

    /// Whether an `Authorization` header value carries the shared secret.
    /// Both sides are hashed first so the comparison takes the same time
    /// whatever the length or content of what was presented.
    pub fn authorized(&self, header: Option<&str>) -> bool {
        let presented = header
            .and_then(|value| value.strip_prefix("Bearer "))
            .unwrap_or("");
        let digest: [u8; 32] = Sha256::digest(presented.as_bytes()).into();
        let matches = bool::from(digest.ct_eq(&self.secret_digest));
        matches && !presented.is_empty()
    }
}

/// Every time the supervisor waits on. Tests shrink these.
#[derive(Clone, Debug)]
pub struct Tuning {
    /// How long a new host has to report `hosted`.
    pub hosted_timeout: Duration,
    /// How long a host has to exit after it is asked to close.
    pub kill_grace: Duration,
    /// How long a room may sit at zero members.
    pub empty_close: Duration,
    /// How long a drain waits for rooms to end before closing them.
    pub drain: Duration,
    /// Skip ports another process already holds on this machine.
    pub probe_ports: bool,
}

impl Tuning {
    pub fn from_config(config: &Config) -> Self {
        Self {
            hosted_timeout: Duration::from_secs(30),
            kill_grace: Duration::from_secs(10),
            empty_close: Duration::from_secs(config.empty_close_secs),
            drain: Duration::from_secs(config.drain_secs),
            probe_ports: true,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn config(json: &str) -> Config {
        serde_json::from_str(json).unwrap()
    }

    const SECRET: &[u8] = b"0123456789abcdef0123456789abcdef";

    #[test]
    fn defaults_fill_every_optional_field() {
        let parsed = config(r#"{ "secret_file": "secret" }"#);
        assert_eq!(parsed.bind, "127.0.0.1:47830");
        assert_eq!(parsed.max_rooms, 8);
        assert_eq!(parsed.port_range, [45800, 45899]);
        assert_eq!(parsed.empty_close_secs, 120);
        assert_eq!(parsed.drain_secs, 600);
        assert_eq!(parsed.builds, Builds::default());
        assert!(Settings::new(parsed, SECRET).is_ok());
    }

    #[test]
    fn a_public_bind_is_refused() {
        for bind in ["0.0.0.0:47830", "203.0.113.5:47830", "[::]:47830", "nope"] {
            let parsed = config(&format!(r#"{{ "secret_file": "s", "bind": "{bind}" }}"#));
            assert!(Settings::new(parsed, SECRET).is_err(), "{bind}");
        }
        for bind in ["127.0.0.1:1", "[::1]:47830"] {
            let parsed = config(&format!(r#"{{ "secret_file": "s", "bind": "{bind}" }}"#));
            assert!(Settings::new(parsed, SECRET).is_ok(), "{bind}");
        }
    }

    #[test]
    fn a_short_secret_is_refused() {
        let parsed = config(r#"{ "secret_file": "s" }"#);
        assert!(Settings::new(parsed.clone(), b"").is_err());
        assert!(Settings::new(parsed.clone(), b"too short\n").is_err());
        // A trailing newline from `echo` does not count toward the length.
        assert!(Settings::new(parsed.clone(), b"0123456789abcdef0123456789abcde\n").is_err());
        assert!(Settings::new(parsed, b"0123456789abcdef0123456789abcdef\n").is_ok());
    }

    #[test]
    fn the_port_range_and_limits_must_be_sane() {
        for fragment in [
            r#""port_range": [45900, 45800]"#,
            r#""port_range": [80, 90]"#,
            r#""max_rooms": 0"#,
            r#""max_rooms": 5000"#,
            r#""empty_close_secs": 0"#,
            r#""builds": { "": { "room_host": "a", "helper": "b" } }"#,
            r#""builds": { "x": { "room_host": "", "helper": "b" } }"#,
            r#""builds": { "/": { "room_host": "a", "helper": "b" } }"#,
            r#""families": { "": { "room_host": "a", "helper": "b" } }"#,
            r#""families": { "sfxt/1/": { "room_host": "a", "helper": "b", "game": "sfxt" } }"#,
            r#""families": { "sfxt/1": { "room_host": "a", "helper": "", "game": "sfxt" } }"#,
            r#""families": { "sfxt/1": { "room_host": "a", "helper": "b", "game": "sf6" } }"#,
        ] {
            let parsed = config(&format!(r#"{{ "secret_file": "s", {fragment} }}"#));
            assert!(Settings::new(parsed, SECRET).is_err(), "{fragment}");
        }
        // A build's game is one the supervisor knows.
        for game in [r#""""#, r#""sf6""#, r#""USF4""#] {
            let parsed = config(&format!(
                r#"{{ "secret_file": "s", "builds": {{ "x": {{ "room_host": "a", "helper": "b", "game": {game} }} }} }}"#
            ));
            assert!(Settings::new(parsed, SECRET).is_err(), "{game}");
        }
        assert!(
            serde_json::from_str::<Config>(
                r#"{ "secret_file": "s", "builds": { "x": { "room_host": "a", "helper": "b", "game": 1 } } }"#
            )
            .is_err()
        );
        // One room needs two ports.
        let one = config(r#"{ "secret_file": "s", "port_range": [45800, 45800] }"#);
        assert!(Settings::new(one, SECRET).is_err());
        let pair = config(r#"{ "secret_file": "s", "port_range": [45800, 45801] }"#);
        assert!(Settings::new(pair, SECRET).is_ok());
    }

    #[test]
    fn a_build_is_for_sf4_unless_it_names_another_game() {
        let parsed = config(
            r#"{ "secret_file": "s", "builds": {
                "build-1": { "room_host": "a", "helper": "b" },
                "sfv-ember/13173604/0.2/8dafe602f7615d90": { "room_host": "c", "helper": "d", "game": "sfv" },
                "explicit": { "room_host": "e", "helper": "f", "game": "usf4" } } }"#,
        );
        assert!(Settings::new(parsed.clone(), SECRET).is_ok());
        assert_eq!(parsed.builds.exact["build-1"].game, "usf4");
        assert_eq!(parsed.builds.exact["explicit"].game, "usf4");
        // An SFV Ember build id holds slashes, which a build id may.
        assert_eq!(
            parsed.builds.exact["sfv-ember/13173604/0.2/8dafe602f7615d90"].game,
            "sfv"
        );
    }

    #[test]
    fn a_family_serves_the_ids_one_fingerprint_under_it() {
        let parsed = config(
            r#"{ "secret_file": "s", "builds": {
                "sfxt/1.0.0-beta.17/00000000000000aa": { "room_host": "exact", "helper": "h", "game": "sfxt" },
                "build-1": { "room_host": "sf4", "helper": "h" } },
              "families": {
                "sfxt/1.0.0-beta.17": { "room_host": "release", "helper": "h", "game": "sfxt" },
                "sfxt": { "room_host": "bare", "helper": "h", "game": "sfxt" } } }"#,
        );
        assert!(Settings::new(parsed.clone(), SECRET).is_ok());
        let host = |id: &str| {
            parsed
                .builds
                .for_id(id)
                .map(|build| build.room_host.as_str())
        };
        assert_eq!(host("sfxt/1.0.0-beta.17/0123456789abcdef"), Some("release"));
        // An id's own build first, then its family's.
        assert_eq!(host("sfxt/1.0.0-beta.17/00000000000000aa"), Some("exact"));
        // A family is the id up to its last slash: no shorter prefix, no empty fingerprint.
        assert_eq!(host("sfxt/1.0.0-beta.16/0123456789abcdef"), None);
        assert_eq!(host("sfxt/1.0.0-beta.17/"), None);
        assert_eq!(host("sfxt/0123456789abcdef"), Some("bare"));
        assert_eq!(host("build-12"), None);
        assert_eq!(host("build-1"), Some("sf4"));
        assert_eq!(
            parsed
                .builds
                .listed()
                .keys()
                .map(String::as_str)
                .collect::<Vec<_>>(),
            [
                "build-1",
                "sfxt/",
                "sfxt/1.0.0-beta.17/",
                "sfxt/1.0.0-beta.17/00000000000000aa"
            ]
        );
    }

    #[test]
    fn a_builds_key_ending_in_a_slash_is_still_read_as_a_family() {
        // As the SFxT kit's setup.sh writes it.
        let parsed = config(
            r#"{ "secret_file": "s", "builds": {
                "sfxt/1.0.0-beta.17/": { "room_host": "release", "helper": "h", "game": "sfxt" } } }"#,
        );
        assert!(Settings::new(parsed.clone(), SECRET).is_ok());
        assert!(parsed.builds.exact.is_empty());
        assert_eq!(
            parsed.builds.families["sfxt/1.0.0-beta.17"].room_host,
            "release"
        );
        assert_eq!(
            parsed
                .builds
                .listed()
                .keys()
                .map(String::as_str)
                .collect::<Vec<_>>(),
            ["sfxt/1.0.0-beta.17/"]
        );
        // Written both ways, the family is refused.
        assert!(
            serde_json::from_str::<Config>(
                r#"{ "secret_file": "s",
                  "builds": { "sfxt/1/": { "room_host": "a", "helper": "b", "game": "sfxt" } },
                  "families": { "sfxt/1": { "room_host": "a", "helper": "b", "game": "sfxt" } } }"#
            )
            .is_err()
        );
    }

    #[test]
    fn unknown_fields_are_rejected() {
        assert!(serde_json::from_str::<Config>(r#"{ "secret_file": "s", "typo": 1 }"#).is_err());
        assert!(serde_json::from_str::<Config>(r#"{ "bind": "127.0.0.1:1" }"#).is_err());
    }

    #[test]
    fn only_the_exact_bearer_secret_is_authorized() {
        let settings = Settings::new(config(r#"{ "secret_file": "s" }"#), SECRET).unwrap();
        let good = format!("Bearer {}", std::str::from_utf8(SECRET).unwrap());
        assert!(settings.authorized(Some(&good)));
        assert!(!settings.authorized(None));
        assert!(!settings.authorized(Some("Bearer ")));
        assert!(!settings.authorized(Some("Bearer short")));
        assert!(!settings.authorized(Some(&good[7..])));
        assert!(!settings.authorized(Some(&format!("{good}x"))));
    }

    #[test]
    fn debug_output_never_shows_the_secret() {
        let settings = Settings::new(config(r#"{ "secret_file": "s" }"#), SECRET).unwrap();
        let text = format!("{settings:?}");
        assert!(!text.contains("0123456789abcdef"));
    }
}
