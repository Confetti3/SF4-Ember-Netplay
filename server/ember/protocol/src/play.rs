//! Bridge-run tournament play (spec 14 to 16): a fighter claiming a match, the
//! room binding a bridge signs once both fighters have claimed, and the permit
//! that makes one native game an official attempt.
//!
//! The bridge signs bindings and permits with its own key under their own
//! domains, using the same canonical JSON and Ed25519 rules as player proofs,
//! instead of JWS (a recorded deviation from spec 9.4). Only a fighter's own
//! helper verifies them, against the key of a bridge the player approved; the
//! game receives the checked fields, never a token to judge.
use serde::{Deserialize, Serialize};

mod watch;
pub use watch::{BoundWatcher, MAX_WATCHERS, WATCH_FEATURE, WaitReason, WatchAnswer, WatchRequest};

use crate::{
    EmberId, Error, PublicKey, Result, SigningIdentity,
    encoding::{Counter, decode_b64u, is_prefixed_id},
    json,
    matches::{Rules, games_to_win_valid, starts_at_zero},
    report::{AttemptKey, GameReport, Outcome},
    sign::{BridgeSigned, Domain, bridge_sign, bridge_verify},
};

/// The rules profile of matches whose games the fighters report: the room's
/// own game settings, results by two-player agreement or organizer review.
pub const PROFILE: &str = "ember-room-v1";
pub const VERSION: u8 = 1;
/// How long a permit may wait for its game to start (spec 15.3).
pub const PERMIT_START_SECS: u64 = 120;
/// A provisioning lease, renewed by claiming again (spec 14.1).
pub const LEASE_SECS: u64 = 30;
/// The room table a bound match plays on (spec 13.4).
pub const TABLE: u8 = 0;
pub const MAX_INVITATION: usize = 4096;
const MAX_BUILD: usize = 128;

/// `len` lowercase hex digits: room IDs (32) and Iroh endpoint IDs (64).
pub fn is_hex(text: &str, len: usize) -> bool {
    text.len() == len
        && text
            .bytes()
            .all(|b| b.is_ascii_digit() || (b'a'..=b'f').contains(&b))
}

/// The three fields every helper command about an endpoint carries.
pub(crate) fn check_helper(
    endpoint_id: &str,
    helper_instance_id: &str,
    build_id: &str,
) -> Result<()> {
    if !is_hex(endpoint_id, 64) {
        return Err(Error::InvalidField("endpoint_id"));
    }
    if !is_prefixed_id(helper_instance_id, "ins") {
        return Err(Error::InvalidField("helper_instance_id"));
    }
    check_build(build_id)
}

pub(crate) fn check_build(build_id: &str) -> Result<()> {
    if build_id.is_empty()
        || build_id.len() > MAX_BUILD
        || !build_id.bytes().all(|byte| byte.is_ascii_graphic())
    {
        return Err(Error::InvalidField("build_id"));
    }
    Ok(())
}

/// The rules every binding, permit and report of a match carries.
pub fn rules_digest(rules: &Rules) -> Result<String> {
    json::digest(rules)
}

/// The fighters by slot, P1 first.
pub fn roster_digest(p1: &EmberId, p2: &EmberId) -> Result<String> {
    json::digest(&[p1, p2])
}

/// The capabilities feature of a bridge that reads a claim's `ready`.
pub const CLAIM_READY_FEATURE: &str = "matches.claim_ready";
/// The capabilities feature of a bridge that reads a claim's `held_binding`
/// and answers `ClaimAnswer::Unchanged` to it.
pub const CLAIM_UNCHANGED_FEATURE: &str = "matches.claim_unchanged";

/// `match.claim`: an assigned fighter offers this helper run's endpoint.
/// Claiming again renews the claim and any provisioning lease it holds.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Claim {
    pub endpoint_id: String,
    pub helper_instance_id: String,
    pub build_id: String,
    /// Whether the fighter has pressed Ready at the match's table. Sent only
    /// to a bridge that lists `CLAIM_READY_FEATURE`, since an older one
    /// refuses a field it does not know; a claim without it is not ready.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub ready: Option<bool>,
    /// Whether this fighter's helper reads a binding that names watchers.
    /// Sent as `true` only to a bridge that lists `WATCH_FEATURE`, since an
    /// older one refuses a field it does not know, and only by a helper that
    /// parses `Binding::watchers`. The bridge names watchers only when both
    /// fighters' latest claims say so; a claim without it, or `false`, takes
    /// them out of the binding at once.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub watch: Option<bool>,
    /// The digest (`Binding::digest`) of the binding this helper holds for
    /// the match, verified. Sent only to a bridge that lists
    /// `CLAIM_UNCHANGED_FEATURE`, since an older one refuses a field it does
    /// not know. Only a claim carrying it may be answered
    /// `ClaimAnswer::Unchanged`, so a helper that never sends it never sees
    /// that answer.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub held_binding: Option<String>,
}

impl Claim {
    pub fn check(&self) -> Result<()> {
        check_helper(&self.endpoint_id, &self.helper_instance_id, &self.build_id)?;
        if let Some(held) = &self.held_binding {
            decode_b64u::<32>(held, "held_binding")?;
        }
        Ok(())
    }
}

/// What a claim returns.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "role", rename_all = "snake_case")]
pub enum ClaimAnswer {
    /// No room yet and this fighter holds the provisioning lease: host one
    /// and publish it with this lease before it expires.
    Host {
        lease_id: String,
        fence: Counter,
        expires_at: u64,
    },
    /// The other fighter is setting up the room.
    Wait { retry_after: u64 },
    /// The match's room. The binding is present once both fighters have
    /// claimed with the endpoints it names.
    Room {
        room_id: String,
        invitation: String,
        binding: Option<Box<SignedBinding>>,
    },
    /// The match's room, whose binding is still exactly the one the claim
    /// said it holds (`Claim::held_binding`), so it is left out. Answered
    /// only to a claim that carried `held_binding`: every other claim gets
    /// `Room` as before, and a helper that never sends the field never sees
    /// this answer, which it would refuse.
    Unchanged { room_id: String, invitation: String },
}

/// `room.publish`: the room a fighter hosts for the match. A first room needs
/// the provisioning lease; replacing a room names the one it replaces, so two
/// fighters cannot both replace it; neither refreshes the current room's
/// invitation, which the room renews as it ages.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct PublishRoom {
    pub room_id: String,
    pub invitation: String,
    pub lease_id: Option<String>,
    pub fence: Option<Counter>,
    pub replaces: Option<String>,
}

impl PublishRoom {
    pub fn check(&self) -> Result<()> {
        if !is_hex(&self.room_id, 32) {
            return Err(Error::InvalidField("room_id"));
        }
        if self.invitation.is_empty()
            || self.invitation.len() > MAX_INVITATION
            || !self.invitation.is_ascii()
        {
            return Err(Error::InvalidField("invitation"));
        }
        let leased = self.lease_id.is_some();
        let lease_valid = leased == self.fence.is_some()
            && self
                .lease_id
                .as_deref()
                .is_none_or(|id| is_prefixed_id(id, "lse"));
        if !lease_valid || (leased && self.replaces.is_some()) {
            return Err(Error::InvalidField("lease_id"));
        }
        if self.replaces.as_deref().is_some_and(|id| !is_hex(id, 32)) {
            return Err(Error::InvalidField("replaces"));
        }
        Ok(())
    }
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct BoundFighter {
    pub ember_id: EmberId,
    pub endpoint_id: String,
}

/// Which two endpoints may sit at the match's table in which room, signed by
/// the bridge. `binding_revision` moves when a fighter's endpoint changes;
/// `assignment_generation` when the roster, rules or room are replaced.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Binding {
    pub version: u8,
    pub bridge_id: String,
    pub match_id: String,
    pub assignment_generation: Counter,
    pub binding_revision: Counter,
    pub room_id: String,
    pub build_id: String,
    pub games_to_win: u8,
    pub rules_digest: String,
    pub roster_digest: String,
    /// By slot: P1, then P2.
    pub fighters: [BoundFighter; 2],
    pub issued_at: u64,
    /// Games each slot has already won when the set starts, P1 first: a set
    /// its platform asked for again after it was cut short carries on from
    /// its score. Left out at 0-0, so such a binding is the bytes a helper
    /// that predates the field accepts; that helper refuses one carrying it
    /// as an unknown field rather than seat the set at 0-0.
    #[serde(default, skip_serializing_if = "starts_at_zero")]
    pub starting_wins: [u8; 2],
    /// Endpoints admitted to watch, oldest first. Left out when empty, so a
    /// binding without watchers is the bytes every released helper accepts.
    /// A helper that predates the field refuses one that names a watcher, so
    /// the bridge names watchers only when both fighters' claims say their
    /// helpers read it (`Claim::watch`).
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub watchers: Vec<BoundWatcher>,
}

impl Binding {
    pub fn check(&self) -> Result<()> {
        let fields = [
            (self.version == VERSION, "version"),
            (
                self.starting_wins
                    .iter()
                    .all(|&wins| wins < self.games_to_win),
                "starting_wins",
            ),
            (is_prefixed_id(&self.bridge_id, "brg"), "bridge_id"),
            (is_prefixed_id(&self.match_id, "emt"), "match_id"),
            (
                self.assignment_generation.is_positive(),
                "assignment_generation",
            ),
            (self.binding_revision.is_positive(), "binding_revision"),
            (is_hex(&self.room_id, 32), "room_id"),
            (games_to_win_valid(self.games_to_win), "games_to_win"),
            (
                self.fighters.iter().all(|f| is_hex(&f.endpoint_id, 64)),
                "fighters",
            ),
        ];
        if let Some((_, field)) = fields.iter().find(|(valid, _)| !valid) {
            return Err(Error::InvalidField(field));
        }
        check_build(&self.build_id)?;
        decode_b64u::<32>(&self.rules_digest, "rules_digest")?;
        decode_b64u::<32>(&self.roster_digest, "roster_digest")?;
        let [p1, p2] = &self.fighters;
        if p1.ember_id == p2.ember_id || p1.endpoint_id == p2.endpoint_id {
            return Err(Error::Mismatch("duplicate fighter"));
        }
        if roster_digest(&p1.ember_id, &p2.ember_id)? != self.roster_digest {
            return Err(Error::Mismatch("roster_digest"));
        }
        watch::check_watchers(&self.fighters, &self.watchers)
    }

    pub fn sign(&self, key: &SigningIdentity, kid: &str) -> Result<SignedBinding> {
        let (binding, kid, signature) = bridge_sign(self, key, kid)?;
        Ok(SignedBinding {
            binding,
            kid,
            signature,
        })
    }

    /// The slot `endpoint_id` holds, if it is one of the two fighters.
    pub fn slot_of(&self, endpoint_id: &str) -> Option<u8> {
        (0..2u8).find(|&slot| self.fighters[slot as usize].endpoint_id == endpoint_id)
    }

    /// Unpadded base64url SHA-256 of the binding's canonical bytes, the ones
    /// its signature covers: what a claim's `held_binding` names.
    pub fn digest(&self) -> Result<String> {
        json::digest(self)
    }
}

impl BridgeSigned for Binding {
    const DOMAIN: Domain = Domain::Binding;

    fn check(&self) -> Result<()> {
        Binding::check(self)
    }
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct SignedBinding {
    pub binding: Binding,
    pub kid: String,
    pub signature: String,
}

impl SignedBinding {
    /// Checks the signature against the trusted bridge key and the binding's
    /// own consistency. Whether it is the expected bridge and match is the
    /// caller's check.
    pub fn verify(&self, key: &PublicKey, kid: &str) -> Result<&Binding> {
        bridge_verify(&self.binding, &self.kid, &self.signature, key, kid)
    }
}

/// `attempt.prepare`: one fighter's description of the game it is about to
/// start. The bridge issues a permit once both fighters describe the same one.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Prepare {
    pub assignment_generation: Counter,
    pub binding_revision: Counter,
    pub room_id: String,
    pub table_id: u8,
    pub match_generation: Counter,
    pub rules_digest: String,
    pub roster_digest: String,
    pub build_id: String,
    pub endpoint_id: String,
}

impl Prepare {
    pub fn check(&self) -> Result<()> {
        let fields = [
            (
                self.assignment_generation.is_positive(),
                "assignment_generation",
            ),
            (self.binding_revision.is_positive(), "binding_revision"),
            (is_hex(&self.room_id, 32), "room_id"),
            (self.table_id == TABLE, "table_id"),
            (self.match_generation.is_positive(), "match_generation"),
            (is_hex(&self.endpoint_id, 64), "endpoint_id"),
        ];
        if let Some((_, field)) = fields.iter().find(|(valid, _)| !valid) {
            return Err(Error::InvalidField(field));
        }
        check_build(&self.build_id)?;
        decode_b64u::<32>(&self.rules_digest, "rules_digest")?;
        decode_b64u::<32>(&self.roster_digest, "roster_digest")?;
        Ok(())
    }

    /// The fields both fighters must agree on (the endpoint is each one's own).
    pub fn same_game(&self, other: &Prepare) -> bool {
        self.game_key() == other.game_key()
    }

    fn game_key(&self) -> GameKey<'_> {
        GameKey {
            assignment_generation: self.assignment_generation,
            binding_revision: self.binding_revision,
            room_id: &self.room_id,
            table_id: self.table_id,
            match_generation: self.match_generation,
            rules_digest: &self.rules_digest,
            roster_digest: &self.roster_digest,
            build_id: &self.build_id,
        }
    }
}

/// What both fighters' descriptions of a game must share.
#[derive(PartialEq, Eq)]
struct GameKey<'a> {
    assignment_generation: Counter,
    binding_revision: Counter,
    room_id: &'a str,
    table_id: u8,
    match_generation: Counter,
    rules_digest: &'a str,
    roster_digest: &'a str,
    build_id: &'a str,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum PrepareAnswer {
    /// Waiting for the other fighter's matching description.
    Pending {
        retry_after: u64,
    },
    Permitted {
        permit: Box<SignedPermit>,
    },
}

/// One official attempt: which native game in which room counts for the
/// match. It may start until `start_by`; a game that started in time is
/// reported against it however long it runs.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Permit {
    pub version: u8,
    pub bridge_id: String,
    pub match_id: String,
    pub assignment_generation: Counter,
    pub attempt_id: String,
    pub permit_id: String,
    pub room_id: String,
    pub table_id: u8,
    pub match_generation: Counter,
    pub p1_id: EmberId,
    pub p2_id: EmberId,
    pub rules_digest: String,
    pub roster_digest: String,
    pub build_id: String,
    pub issued_at: u64,
    pub start_by: u64,
}

impl Permit {
    pub fn check(&self) -> Result<()> {
        let fields = [
            (self.version == VERSION, "version"),
            (is_prefixed_id(&self.bridge_id, "brg"), "bridge_id"),
            (is_prefixed_id(&self.match_id, "emt"), "match_id"),
            (is_prefixed_id(&self.attempt_id, "ega"), "attempt_id"),
            (is_prefixed_id(&self.permit_id, "per"), "permit_id"),
            (
                self.assignment_generation.is_positive(),
                "assignment_generation",
            ),
            (is_hex(&self.room_id, 32), "room_id"),
            (self.table_id == TABLE, "table_id"),
            (self.match_generation.is_positive(), "match_generation"),
            (self.start_by > self.issued_at, "start_by"),
        ];
        if let Some((_, field)) = fields.iter().find(|(valid, _)| !valid) {
            return Err(Error::InvalidField(field));
        }
        check_build(&self.build_id)?;
        decode_b64u::<32>(&self.rules_digest, "rules_digest")?;
        if self.p1_id == self.p2_id {
            return Err(Error::Mismatch("duplicate fighter"));
        }
        if roster_digest(&self.p1_id, &self.p2_id)? != self.roster_digest {
            return Err(Error::Mismatch("roster_digest"));
        }
        Ok(())
    }

    pub fn sign(&self, key: &SigningIdentity, kid: &str) -> Result<SignedPermit> {
        let (permit, kid, signature) = bridge_sign(self, key, kid)?;
        Ok(SignedPermit {
            permit,
            kid,
            signature,
        })
    }

    /// The report `reporter` makes of this attempt. Frames are required for
    /// a native win or draw and absent otherwise.
    pub fn report(&self, reporter: &EmberId, observation: Observation) -> Result<GameReport> {
        let opponent = if *reporter == self.p1_id {
            self.p2_id.clone()
        } else if *reporter == self.p2_id {
            self.p1_id.clone()
        } else {
            return Err(Error::Mismatch("reporter is not a fighter"));
        };
        let report = self.key().report(reporter.clone(), opponent, observation);
        report.check()?;
        Ok(report)
    }

    /// The attempt this permit authorizes.
    pub fn key(&self) -> AttemptKey<'_> {
        AttemptKey {
            bridge_id: &self.bridge_id,
            match_id: &self.match_id,
            assignment_generation: self.assignment_generation,
            attempt_id: &self.attempt_id,
            permit_id: &self.permit_id,
            room_id: &self.room_id,
            table_id: self.table_id,
            match_generation: self.match_generation,
            p1_id: &self.p1_id,
            p2_id: &self.p2_id,
            rules_digest: &self.rules_digest,
            roster_digest: &self.roster_digest,
            build_id: &self.build_id,
        }
    }

    /// True when `report` is about this attempt, field for field.
    pub fn covers(&self, report: &GameReport) -> bool {
        self.key() == report.key()
    }
}

/// What one fighter's game saw of an attempt.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Observation {
    pub observation_id: String,
    pub result: Outcome,
    pub capture_frame: Option<Counter>,
    pub confirmed_input_frame: Option<Counter>,
    pub observed_at: u64,
    pub helper_instance_id: String,
}

impl BridgeSigned for Permit {
    const DOMAIN: Domain = Domain::Permit;

    fn check(&self) -> Result<()> {
        Permit::check(self)
    }
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct SignedPermit {
    pub permit: Permit,
    pub kid: String,
    pub signature: String,
}

impl SignedPermit {
    pub fn verify(&self, key: &PublicKey, kid: &str) -> Result<&Permit> {
        bridge_verify(&self.permit, &self.kid, &self.signature, key, kid)
    }
}

/// The page a tournament site links each match to. It opens the match in
/// Ember, or offers to install Ember first. The match rides in the fragment,
/// which browsers never send to the server.
pub const PLAY_PAGE: &str = "https://embernetplay.link/m#";

/// A match's play link, the same for both players and safe to share: only the
/// match's assigned Ember IDs can claim it, and anyone else's Ember finds no
/// such match in their list.
pub fn play_url(bridge_id: &str, match_id: &str) -> String {
    format!("{PLAY_PAGE}{bridge_id}/{match_id}")
}

#[cfg(test)]
mod tests {
    use zeroize::Zeroizing;

    use super::*;
    use crate::matches::Game;

    fn key(byte: u8) -> SigningIdentity {
        SigningIdentity::from_seed(&Zeroizing::new([byte; 32])).unwrap()
    }

    fn rules() -> Rules {
        Rules::standard(Game::Usf4, 2, PROFILE)
    }

    #[test]
    fn a_build_id_is_printable_ascii_without_spaces() {
        // The room supervisor refuses anything else, so the bridge must too.
        assert!(check_build("0123456789abcdef").is_ok());
        assert!(check_build(&"a".repeat(MAX_BUILD)).is_ok());
        for bad in ["", "a b", "a\tb", "a\nb", "a\u{7f}", "b\u{e9}"] {
            assert!(check_build(bad).is_err(), "{bad:?}");
        }
        assert!(check_build(&"a".repeat(MAX_BUILD + 1)).is_err());
    }

    fn permit(p1: &EmberId, p2: &EmberId) -> Permit {
        Permit {
            version: VERSION,
            bridge_id: "brg_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a11".into(),
            match_id: "emt_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a12".into(),
            assignment_generation: Counter(1),
            attempt_id: "ega_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a13".into(),
            permit_id: "per_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a14".into(),
            room_id: "0123456789abcdef0123456789abcdef".into(),
            table_id: TABLE,
            match_generation: Counter(7),
            p1_id: p1.clone(),
            p2_id: p2.clone(),
            rules_digest: rules_digest(&rules()).unwrap(),
            roster_digest: roster_digest(p1, p2).unwrap(),
            build_id: "build".into(),
            issued_at: 100,
            start_by: 100 + PERMIT_START_SECS,
        }
    }

    #[test]
    fn permits_verify_only_under_their_domain_and_key() {
        let bridge = key(9);
        let (a, b) = (key(1), key(2));
        let signed = permit(a.ember_id(), b.ember_id())
            .sign(&bridge, "k1")
            .unwrap();
        assert!(signed.verify(&bridge.public_key(), "k1").is_ok());
        assert!(signed.verify(&bridge.public_key(), "k2").is_err());
        assert!(signed.verify(&a.public_key(), "k1").is_err());
        let mut tampered = signed.clone();
        tampered.permit.match_generation = Counter(8);
        assert!(tampered.verify(&bridge.public_key(), "k1").is_err());
        // A permit signature is not a binding signature.
        let as_binding = Domain::Binding.signing_bytes(&json::to_value(&signed.permit).unwrap());
        let as_permit = Domain::Permit.signing_bytes(&json::to_value(&signed.permit).unwrap());
        assert_ne!(as_binding, as_permit);
    }

    #[test]
    fn reports_built_from_a_permit_agree_and_are_covered() {
        let (a, b) = (key(1), key(2));
        let permit = permit(a.ember_id(), b.ember_id());
        let observe = |id: &str| Observation {
            observation_id: id.into(),
            result: Outcome::P1Win,
            capture_frame: Some(Counter(900)),
            confirmed_input_frame: Some(Counter(899)),
            observed_at: 200,
            helper_instance_id: "ins_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a15".into(),
        };
        let mine = permit
            .report(
                a.ember_id(),
                observe("obs_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a16"),
            )
            .unwrap();
        let theirs = permit
            .report(
                b.ember_id(),
                observe("obs_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a17"),
            )
            .unwrap();
        assert!(mine.agrees_with(&theirs) && permit.covers(&mine) && permit.covers(&theirs));
        assert_eq!(mine.opponent_id, *b.ember_id());
        assert!(mine.sign(&a).unwrap().verify().is_ok());
        assert!(
            permit
                .report(
                    key(3).ember_id(),
                    observe("obs_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a18")
                )
                .is_err()
        );
    }

    #[test]
    fn a_report_with_facts_is_version_2_and_signs_them() {
        let (a, b) = (key(1), key(2));
        let permit = permit(a.ember_id(), b.ember_id());
        let observe = Observation {
            observation_id: "obs_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a16".into(),
            result: Outcome::P1Win,
            capture_frame: Some(Counter(900)),
            confirmed_input_frame: Some(Counter(899)),
            observed_at: 200,
            helper_instance_id: "ins_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a15".into(),
        };
        let plain = permit.report(a.ember_id(), observe).unwrap();
        let facts: crate::facts::GameFacts = serde_json::from_value(serde_json::json!({
            "fighters": [{ "character": "RYU", "costume": 0, "color": 0 }, { "character": "KEN", "costume": 0, "color": 1 }],
            "rounds": [{ "winner": 0, "finish": "ultra", "perfect": false, "from_frame": "10", "to_frame": "800" }],
        }))
        .unwrap();
        // Version 1 signs what it always did: no facts key at all.
        assert!(json::to_value(&plain).unwrap().get("facts").is_none());
        let rich = plain.clone().with_facts(facts.clone()).unwrap();
        assert_eq!(rich.version, crate::report::FACTS_VERSION);
        let signed = rich.sign(&a).unwrap();
        assert!(signed.verify().is_ok());
        assert!(rich.agrees_with(&plain), "facts are not the result");
        let mut tampered = signed.clone();
        tampered.report.facts.as_mut().unwrap().rounds[0].perfect = true;
        assert!(tampered.verify().is_err());
        // Facts only in version 2, and version 2 only with facts.
        let mut wrong = plain.clone();
        wrong.facts = Some(facts);
        assert!(wrong.check().is_err());
        let mut empty = plain;
        empty.version = crate::report::FACTS_VERSION;
        assert!(empty.check().is_err());
    }

    #[test]
    fn bindings_name_two_distinct_fighters() {
        let (a, b) = (key(1), key(2));
        let mut binding = Binding {
            version: VERSION,
            bridge_id: "brg_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a11".into(),
            match_id: "emt_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a12".into(),
            assignment_generation: Counter(1),
            binding_revision: Counter(1),
            room_id: "0123456789abcdef0123456789abcdef".into(),
            build_id: "build".into(),
            games_to_win: 2,
            rules_digest: rules_digest(&rules()).unwrap(),
            roster_digest: roster_digest(a.ember_id(), b.ember_id()).unwrap(),
            fighters: [
                BoundFighter {
                    ember_id: a.ember_id().clone(),
                    endpoint_id: "a".repeat(64),
                },
                BoundFighter {
                    ember_id: b.ember_id().clone(),
                    endpoint_id: "b".repeat(64),
                },
            ],
            issued_at: 100,
            starting_wins: [0, 0],
            watchers: vec![],
        };
        assert!(binding.check().is_ok());
        assert_eq!(binding.slot_of(&"b".repeat(64)), Some(1));
        assert_eq!(binding.slot_of(&"c".repeat(64)), None);
        binding.fighters[1].endpoint_id = "a".repeat(64);
        assert!(binding.check().is_err());
        binding.fighters[1].endpoint_id = "b".repeat(64);
        binding.fighters.swap(0, 1);
        assert_eq!(binding.check(), Err(Error::Mismatch("roster_digest")));
    }

    // A set that starts at 0-0, a set asked for again after a reset among
    // them, keeps the binding every released helper accepts, byte for byte.
    // One that carries on from a score names it, under the same version.
    #[test]
    fn a_binding_names_its_starting_wins_only_when_the_set_does_not_start_at_zero() {
        let (a, b) = (key(1), key(2));
        let mut binding = Binding {
            version: VERSION,
            bridge_id: "brg_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a11".into(),
            match_id: "emt_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a12".into(),
            assignment_generation: Counter(1),
            binding_revision: Counter(1),
            room_id: "0123456789abcdef0123456789abcdef".into(),
            build_id: "build".into(),
            games_to_win: 2,
            rules_digest: rules_digest(&rules()).unwrap(),
            roster_digest: roster_digest(a.ember_id(), b.ember_id()).unwrap(),
            fighters: [
                BoundFighter {
                    ember_id: a.ember_id().clone(),
                    endpoint_id: "a".repeat(64),
                },
                BoundFighter {
                    ember_id: b.ember_id().clone(),
                    endpoint_id: "b".repeat(64),
                },
            ],
            issued_at: 100,
            starting_wins: [0, 0],
            watchers: vec![],
        };
        let at_zero = json::to_value(&binding).unwrap();
        let mut released = serde_json::to_value(&binding).unwrap();
        assert!(released.get("starting_wins").is_none(), "{released}");
        assert_eq!(released["version"], 1);
        // What a released bridge signs reads back as a set from 0-0, and
        // signs the same bytes again.
        released.as_object_mut().unwrap().remove("starting_wins");
        let read: Binding = serde_json::from_value(released).unwrap();
        assert_eq!(read.starting_wins, [0, 0]);
        assert_eq!(json::to_value(&read).unwrap(), at_zero);
        assert!(binding.check().is_ok());

        binding.starting_wins = [1, 0];
        assert!(binding.check().is_ok());
        let carried = serde_json::to_value(&binding).unwrap();
        assert_eq!(carried["starting_wins"], serde_json::json!([1, 0]));
        assert_eq!(carried["version"], 1);
        let signed = binding.sign(&key(9), "k1").unwrap();
        assert_eq!(signed.verify(&key(9).public_key(), "k1").unwrap(), &binding);

        binding.starting_wins = [0, 2];
        assert_eq!(binding.check(), Err(Error::InvalidField("starting_wins")));
    }

    #[test]
    fn publishing_takes_a_lease_a_replaced_room_or_neither() {
        let room = PublishRoom {
            room_id: "0123456789abcdef0123456789abcdef".into(),
            invitation: "sf4e3:abc".into(),
            lease_id: Some("lse_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a19".into()),
            fence: Some(Counter(1)),
            replaces: None,
        };
        assert!(room.check().is_ok());
        let refresh = PublishRoom {
            lease_id: None,
            fence: None,
            ..room.clone()
        };
        assert!(refresh.check().is_ok());
        let half = PublishRoom {
            fence: None,
            ..room.clone()
        };
        assert!(half.check().is_err());
        let both = PublishRoom {
            replaces: Some("f".repeat(32)),
            ..room.clone()
        };
        assert!(both.check().is_err());
        let replacing = PublishRoom {
            replaces: Some("f".repeat(32)),
            ..refresh
        };
        assert!(replacing.check().is_ok());
    }

    #[test]
    fn a_claim_carries_ready_and_watch_only_when_its_helper_sets_them() {
        let older = serde_json::json!({
            "endpoint_id": "a".repeat(64),
            "helper_instance_id": "ins_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a01",
            "build_id": "build",
        });
        let claim: Claim = serde_json::from_value(older.clone()).unwrap();
        assert_eq!(claim.ready, None);
        // Unset, the claim is byte for byte what an older bridge reads.
        assert_eq!(serde_json::to_value(&claim).unwrap(), older);
        assert_eq!(claim.watch, None);
        let ready = Claim {
            ready: Some(true),
            ..claim.clone()
        };
        let sent = serde_json::to_value(&ready).unwrap();
        assert_eq!(sent["ready"], true);
        assert!(sent.get("watch").is_none());
        assert_eq!(serde_json::from_value::<Claim>(sent).unwrap(), ready);
        // A claim that attests its helper reads watchers carries `watch`, and
        // only then.
        let watching = Claim {
            watch: Some(true),
            ..claim
        };
        let sent = serde_json::to_value(&watching).unwrap();
        assert_eq!(sent["watch"], true);
        assert!(sent.get("ready").is_none());
        assert_eq!(serde_json::from_value::<Claim>(sent).unwrap(), watching);
        let mut unknown = older;
        unknown["seat"] = 0.into();
        assert!(serde_json::from_value::<Claim>(unknown).is_err());
    }

    // A claim names the binding it holds only when its helper sets it, and
    // only as a digest; unset, the claim is the bytes an older bridge reads.
    #[test]
    fn a_claim_names_the_binding_it_holds_only_when_asked() {
        let older = serde_json::json!({
            "endpoint_id": "a".repeat(64),
            "helper_instance_id": "ins_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a01",
            "build_id": "build",
        });
        let claim: Claim = serde_json::from_value(older.clone()).unwrap();
        assert_eq!(claim.held_binding, None);
        assert_eq!(serde_json::to_value(&claim).unwrap(), older);
        let digest = crate::encoding::b64u(&[7; 32]);
        let holding = Claim {
            held_binding: Some(digest.clone()),
            ..claim.clone()
        };
        assert!(holding.check().is_ok());
        let sent = serde_json::to_value(&holding).unwrap();
        assert_eq!(sent["held_binding"], digest.as_str());
        assert_eq!(serde_json::from_value::<Claim>(sent).unwrap(), holding);
        for wrong in [String::new(), "x".repeat(43), format!("{digest}A")] {
            let claim = Claim {
                held_binding: Some(wrong),
                ..claim.clone()
            };
            assert_eq!(claim.check(), Err(Error::InvalidEncoding("held_binding")));
        }
    }

    // The answers a claim without `held_binding` gets keep their bytes; the
    // unchanged answer is one more role, carrying the room and its
    // invitation and no binding.
    #[test]
    fn the_unchanged_answer_is_its_own_role() {
        let room = serde_json::json!({
            "role": "room", "room_id": "0".repeat(32), "invitation": "sf4e3:x", "binding": null,
        });
        let parsed: ClaimAnswer = serde_json::from_value(room.clone()).unwrap();
        assert_eq!(serde_json::to_value(&parsed).unwrap(), room);
        let unchanged = ClaimAnswer::Unchanged {
            room_id: "0".repeat(32),
            invitation: "sf4e3:x".into(),
        };
        let sent = serde_json::to_value(&unchanged).unwrap();
        assert_eq!(
            sent,
            serde_json::json!({ "role": "unchanged", "room_id": "0".repeat(32), "invitation": "sf4e3:x" })
        );
        assert_eq!(
            serde_json::from_value::<ClaimAnswer>(sent).unwrap(),
            unchanged
        );
    }

    // The digest is of the canonical bytes, so it moves with any field,
    // `issued_at` included, and not with how the JSON was written.
    #[test]
    fn a_binding_digest_names_its_bytes() {
        let (a, b) = (key(1), key(2));
        let binding = Binding {
            version: VERSION,
            bridge_id: "brg_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a11".into(),
            match_id: "emt_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a12".into(),
            assignment_generation: Counter(1),
            binding_revision: Counter(1),
            room_id: "0123456789abcdef0123456789abcdef".into(),
            build_id: "build".into(),
            games_to_win: 2,
            rules_digest: rules_digest(&rules()).unwrap(),
            roster_digest: roster_digest(a.ember_id(), b.ember_id()).unwrap(),
            fighters: [
                BoundFighter {
                    ember_id: a.ember_id().clone(),
                    endpoint_id: "a".repeat(64),
                },
                BoundFighter {
                    ember_id: b.ember_id().clone(),
                    endpoint_id: "b".repeat(64),
                },
            ],
            issued_at: 100,
            starting_wins: [0, 0],
            watchers: vec![],
        };
        let digest = binding.digest().unwrap();
        assert_eq!(digest, json::digest(&binding).unwrap());
        assert_eq!(digest.len(), 43);
        let reread: Binding =
            serde_json::from_str(&serde_json::to_string_pretty(&binding).unwrap()).unwrap();
        assert_eq!(reread.digest().unwrap(), digest);
        let later = Binding {
            issued_at: 101,
            ..binding.clone()
        };
        assert_ne!(later.digest().unwrap(), digest);
        let moved = Binding {
            binding_revision: Counter(2),
            ..binding
        };
        assert_ne!(moved.digest().unwrap(), digest);
    }

    /// Seeded mutation fuzzing of what a helper or the bridge reads from the
    /// other side. Fixed seeds, so a failure reproduces.
    mod fuzz {
        use super::*;
        use crate::{
            challenge::ProvenRequest,
            encoding::{b64u, decode_b64u},
            report::SignedReport,
        };

        struct Random(u64);

        impl Random {
            fn next(&mut self) -> u64 {
                self.0 = self.0.wrapping_add(0x9E37_79B9_7F4A_7C15);
                let mut z = self.0;
                z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
                z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
                z ^ (z >> 31)
            }
            fn below(&mut self, bound: usize) -> usize {
                (self.next() % bound.max(1) as u64) as usize
            }
        }

        const SYMBOLS: &[u8] = b"\"{}[],:0123456789aefnrtu -";

        /// Flips, inserts, deletes or duplicates a few bytes.
        fn mutate(random: &mut Random, bytes: &mut Vec<u8>) {
            for _ in 0..=random.below(3) {
                let at = random.below(bytes.len() + 1);
                match random.below(4) {
                    0 if at < bytes.len() => bytes[at] ^= 1 << random.below(8),
                    1 => bytes.insert(at, SYMBOLS[random.below(SYMBOLS.len())]),
                    2 if at < bytes.len() => {
                        bytes.remove(at);
                    }
                    _ if at < bytes.len() => {
                        let byte = bytes[at];
                        bytes.insert(at, byte);
                    }
                    _ => {}
                }
            }
        }

        fn binding(a: &SigningIdentity, b: &SigningIdentity) -> Binding {
            Binding {
                version: VERSION,
                bridge_id: "brg_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a11".into(),
                match_id: "emt_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a12".into(),
                assignment_generation: Counter(1),
                binding_revision: Counter(1),
                room_id: "0123456789abcdef0123456789abcdef".into(),
                build_id: "build".into(),
                games_to_win: 2,
                rules_digest: rules_digest(&rules()).unwrap(),
                roster_digest: roster_digest(a.ember_id(), b.ember_id()).unwrap(),
                fighters: [
                    BoundFighter {
                        ember_id: a.ember_id().clone(),
                        endpoint_id: "a".repeat(64),
                    },
                    BoundFighter {
                        ember_id: b.ember_id().clone(),
                        endpoint_id: "b".repeat(64),
                    },
                ],
                issued_at: 100,
                starting_wins: [0, 0],
                watchers: vec![BoundWatcher {
                    ember_id: key(3).ember_id().clone(),
                    endpoint_id: "c".repeat(64),
                }],
            }
        }

        /// A changed signed value either fails to parse, fails to verify, or
        /// says exactly what was signed.
        #[test]
        fn signed_values_change_only_by_failing() {
            let mut random = Random(0x5EED_0001);
            let bridge = key(9);
            let (a, b) = (key(1), key(2));
            let binding = binding(&a, &b).sign(&bridge, "k1").unwrap();
            let permit = permit(a.ember_id(), b.ember_id())
                .sign(&bridge, "k1")
                .unwrap();
            let observation = Observation {
                observation_id: "obs_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a16".into(),
                result: Outcome::P1Win,
                capture_frame: Some(Counter(900)),
                confirmed_input_frame: Some(Counter(899)),
                observed_at: 200,
                helper_instance_id: "ins_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a15".into(),
            };
            let report = permit
                .permit
                .report(a.ember_id(), observation)
                .unwrap()
                .sign(&a)
                .unwrap();
            let originals = [
                serde_json::to_vec(&binding).unwrap(),
                serde_json::to_vec(&permit).unwrap(),
                serde_json::to_vec(&report).unwrap(),
            ];
            let mut verified = 0;
            for round in 0..6000 {
                let which = round % 3;
                let mut bytes = originals[which].clone();
                mutate(&mut random, &mut bytes);
                match which {
                    0 => {
                        if let Ok(parsed) = json::parse_as::<SignedBinding>(&bytes, 8192)
                            && let Ok(inner) = parsed.verify(&bridge.public_key(), "k1")
                        {
                            assert_eq!(*inner, binding.binding);
                            verified += 1;
                        }
                    }
                    1 => {
                        if let Ok(parsed) = json::parse_as::<SignedPermit>(&bytes, 8192)
                            && let Ok(inner) = parsed.verify(&bridge.public_key(), "k1")
                        {
                            assert_eq!(*inner, permit.permit);
                            verified += 1;
                        }
                    }
                    _ => {
                        if let Ok(parsed) = json::parse_as::<SignedReport>(&bytes, 8192)
                            && let Ok(inner) = parsed.verify()
                        {
                            assert_eq!(*inner, report.report);
                            verified += 1;
                        }
                    }
                }
            }
            // Whitespace-only changes still verify, so the check above ran.
            assert!(verified > 0);
        }

        /// Any body, however broken, is refused with an error, never a panic.
        #[test]
        fn proof_bodies_never_panic() {
            let mut random = Random(0x5EED_0002);
            let valid = br#"{"command":{"match_id":"emt_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a12"},"proof":{"challenge_id":"chl_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a12","signature":"x"}}"#;
            for _ in 0..20000 {
                let mut bytes = valid.to_vec();
                mutate(&mut random, &mut bytes);
                let _ = ProvenRequest::parse(&bytes);
                let _ = json::parse_as::<Claim>(&bytes, 8192).map(|claim| claim.check());
                let _ = json::parse_as::<PublishRoom>(&bytes, 8192).map(|room| room.check());
                let _ = json::parse_as::<WatchRequest>(&bytes, 8192).map(|watch| watch.check());
                let _ = json::parse_as::<WatchAnswer>(&bytes, 8192);
            }
        }

        /// Text decoders accept only canonical text: what they accept writes
        /// back as the same text.
        #[test]
        fn decoders_accept_only_canonical_text() {
            let mut random = Random(0x5EED_0003);
            let alphabet = b"0123456789abcdefABCDEF-_=+/ \x00z";
            for _ in 0..50000 {
                let length = random.below(48);
                let text: String = (0..length)
                    .map(|_| alphabet[random.below(alphabet.len())] as char)
                    .collect();
                if let Ok(bytes) = decode_b64u::<32>(&text, "x") {
                    assert_eq!(b64u(&bytes), text);
                }
                if let Ok(counter) = Counter::parse(&text) {
                    assert_eq!(counter.0.to_string(), text);
                }
                if is_hex(&text, 32) {
                    assert!(
                        text.bytes()
                            .all(|b| b.is_ascii_digit() || (b'a'..=b'f').contains(&b))
                    );
                }
            }
        }
    }
}
