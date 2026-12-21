//! SFxT Ember's `.sfxtreplay` archive format (`src/battle/ReplayFile.hxx`
//! in SFxT Ember): `SFXTREPL`, format 3, CRC-framed records. The archive
//! takes only a finished recording, publishes it with the Session record
//! (the room's names for both sides, the recorder's side and delay) removed,
//! and refuses any record kind it does not know (including the private
//! spectator metadata, kind 7). Its digest is the SHA-256 of those published
//! bytes; its `game` is the same for both players' copies of one recording,
//! which differ in the time it started and in the Session record.
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};

use super::crc32;

/// The file's first eight bytes.
pub const MAGIC: &[u8; 8] = b"SFXTREPL";
/// The only format the archive reads: format 3 (decisions, not prompt words).
pub const FORMAT: u32 = 3;
/// The published file's extension.
pub const EXTENSION: &str = "sfxtreplay";
/// The largest recording the archive takes or publishes.
pub const MAX_FILE: usize = 4 << 20;
/// A record's largest payload (`ReplayFile.hxx`'s `kMostRecordBytes`).
pub const MAX_RECORD: usize = 1 << 20;
/// The most frames a recording may hold (`ReplayFile.hxx`'s `kMostFrames`).
pub const MAX_FRAMES: usize = 2_000_000;
/// The most games a recording may hold: a series, scored by games won.
pub const MAX_GAMES: usize = 255;

const HEADER_BYTES: usize = 12;
const RUN_BYTES: usize = 2 + 2 * 2 * 2 + 1;
const CHECKPOINT_BYTES: usize = 4 + 8;
const RESULT_BYTES: usize = 4 * 5;
const MAX_ROUNDS_WON: i32 = 50;
const MAX_TEXT: usize = 4096;
const MAX_NAME: usize = 256;
const MAX_WHY: usize = 512;
const INTRO_SKIP_BIT: u8 = 1;
const REMATCH_SHIFT: u32 = 1;
const REMATCH_MASK: u8 = 0x3;
const REMATCH_END: u8 = 2;

/// What the archive needs of a finished `.sfxtreplay`, and the bytes it
/// publishes.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Replay {
    /// The SHA-256 of `published`, which names the file in the bucket and
    /// in its public URL.
    pub digest: [u8; 32],
    /// What was played: the same for both players' copies of one recording.
    pub game: [u8; 32],
    /// When the launch was armed (UTC seconds): the header's `startedAt`.
    pub saved_at: i64,
    /// Each side's point fighter, in Ember's SFxT roster numbering.
    pub fighters: [u8; 2],
    /// Each side's partner fighter, in Ember's SFxT roster numbering;
    /// `None` where the side had no partner (the header's `-1`).
    pub partners: [Option<u8>; 2],
    /// One game's rounds won (P1 first), or a series' games won (P1 first)
    /// when the recording holds more than one game; none when it holds none.
    pub rounds: Option<[u8; 2]>,
    /// The published file: the header rebuilt from its known fields and
    /// every non-private record kept in order, with Session removed.
    pub published: Vec<u8>,
}

impl Replay {
    /// A whole recording as a player's PC wrote it: its Session record, if
    /// present, is stripped from the published bytes.
    pub fn parse(file: &[u8]) -> Option<Self> {
        Self::parse_inner(file, true)
    }

    /// A published recording, as the archive stores and serves it: no
    /// Session record (kind 2), private metadata (kind 7) or unknown record.
    pub fn parse_published(file: &[u8]) -> Option<Self> {
        // Compare the actual bytes, not only the digest of a cleaned copy.
        Self::parse_inner(file, false).filter(|replay| replay.published == file)
    }

    fn parse_inner(file: &[u8], allow_session: bool) -> Option<Self> {
        if file.len() < HEADER_BYTES + 9 || file.len() > MAX_FILE {
            return None;
        }
        if &file[..8] != MAGIC || u32::from_le_bytes(file[8..12].try_into().ok()?) != FORMAT {
            return None;
        }
        let mut at = HEADER_BYTES;
        let (kind, _, payload) = read_record(file, &mut at)?;
        if kind != Kind::Header as u8 {
            return None;
        }
        let header: Header = serde_json::from_slice(payload).ok()?;
        header.validate()?;
        let launch = serde_json::to_vec(&header.launch).ok()?;
        let header_record = record_of(Kind::Header as u8, &serde_json::to_vec(&header).ok()?);
        let mut published = Vec::with_capacity(file.len().min(MAX_FILE));
        published.extend_from_slice(MAGIC);
        published.extend_from_slice(&FORMAT.to_le_bytes());
        published.extend_from_slice(&header_record);
        let mut game = Sha256::new();
        game.update(b"sfxtreplay-game-v1");
        game.update((launch.len() as u64).to_le_bytes());
        game.update(&launch);

        let (mut session, mut frames, mut last_checkpoint) = (false, 0u64, None);
        let (mut games, mut last_result, mut winners, mut rounds_won) =
            (0usize, -1i32, [0u32; 2], [0u32; 2]);
        let mut end_seen = false;
        while at < file.len() {
            let (kind, record, payload) = read_record(file, &mut at)?;
            match kind {
                k if k == Kind::Header as u8 => return None,
                k if k == Kind::Session as u8 => {
                    if !allow_session
                        || session
                        || frames != 0
                        || games != 0
                        || last_checkpoint.is_some()
                    {
                        return None;
                    }
                    check_session(payload)?;
                    session = true;
                    continue;
                }
                k if k == Kind::Frames as u8 => {
                    frames = check_frames(payload, frames, &mut game)?;
                }
                k if k == Kind::Checkpoints as u8 => {
                    if let Some(checked) = check_checkpoints(payload, frames, last_checkpoint)? {
                        last_checkpoint = Some(checked);
                    }
                }
                k if k == Kind::Result as u8 => {
                    let (state, winner, rounds) = check_result(payload, last_result)?;
                    last_result = state;
                    games += 1;
                    if games > MAX_GAMES {
                        return None;
                    }
                    if winner >= 0 {
                        winners[winner as usize] += 1;
                    }
                    rounds_won[0] = rounds_won[0].checked_add(rounds[0])?;
                    rounds_won[1] = rounds_won[1].checked_add(rounds[1])?;
                }
                k if k == Kind::End as u8 => {
                    check_end(payload)?;
                    end_seen = true;
                }
                // Unknown records, including the private spectator metadata
                // (kind 7), are refused rather than copied or skipped.
                _ => return None,
            }
            if published.len() + record.len() > MAX_FILE {
                return None;
            }
            published.extend_from_slice(record);
            if end_seen && at != file.len() {
                return None;
            }
        }
        if !end_seen || games == 0 || frames == 0 {
            return None;
        }
        let rounds = if games == 1 {
            Some([
                u8::try_from(rounds_won[0]).ok()?,
                u8::try_from(rounds_won[1]).ok()?,
            ])
        } else {
            Some([
                u8::try_from(winners[0]).ok()?,
                u8::try_from(winners[1]).ok()?,
            ])
        };
        Some(Self {
            digest: Sha256::digest(&published).into(),
            game: game.finalize().into(),
            saved_at: i64::try_from(header.started_at).ok()?,
            fighters: header.fighters()?,
            partners: header
                .teams
                .each_ref()
                .map(|team| u8::try_from(team.partner).ok()),
            rounds,
            published,
        })
    }

    pub fn digest_hex(&self) -> String {
        hex(&self.digest)
    }

    pub fn game_hex(&self) -> String {
        hex(&self.game)
    }
}

/// The SHA-256 of a file's raw bytes, before the archive's sanitizing.
pub fn raw_digest_hex(file: &[u8]) -> String {
    hex(&Sha256::digest(file))
}

/// Whether `text` is a lower-case SHA-256 hex digest.
pub fn is_digest_hex(text: &str) -> bool {
    text.len() == 64
        && text
            .bytes()
            .all(|byte| byte.is_ascii_digit() || (b'a'..=b'f').contains(&byte))
}

pub fn hex(bytes: &[u8]) -> String {
    bytes.iter().map(|byte| format!("{byte:02x}")).collect()
}

#[repr(u8)]
#[derive(Clone, Copy, PartialEq, Eq)]
enum Kind {
    Header = 1,
    Session = 2,
    Frames = 3,
    Checkpoints = 4,
    Result = 5,
    End = 6,
}

/// The record at `*at`, advancing `*at`: its kind, its whole framed bytes
/// (kind, length, payload, CRC) and its payload.
fn read_record<'a>(file: &'a [u8], at: &mut usize) -> Option<(u8, &'a [u8], &'a [u8])> {
    let start = *at;
    if start.checked_add(5)? > file.len() {
        return None;
    }
    let kind = file[start];
    let length = u32::from_le_bytes(file[start + 1..start + 5].try_into().ok()?) as usize;
    if length > MAX_RECORD {
        return None;
    }
    let end = start.checked_add(5)?.checked_add(length)?.checked_add(4)?;
    if end > file.len() {
        return None;
    }
    let stored = u32::from_le_bytes(file[end - 4..end].try_into().ok()?);
    if stored != crc32(&file[start..end - 4]) {
        return None;
    }
    *at = end;
    Some((kind, &file[start..end], &file[start + 5..end - 4]))
}

fn record_of(kind: u8, payload: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(5 + payload.len() + 4);
    out.push(kind);
    out.extend_from_slice(&(payload.len() as u32).to_le_bytes());
    out.extend_from_slice(payload);
    let crc = crc32(&out);
    out.extend_from_slice(&crc.to_le_bytes());
    out
}

fn check_session(payload: &[u8]) -> Option<()> {
    if payload.len() < 4 || payload[0] > 1 {
        return None;
    }
    let mut at = 2;
    for _ in 0..2 {
        let length = u16::from_le_bytes(payload.get(at..at + 2)?.try_into().ok()?) as usize;
        if length > MAX_NAME {
            return None;
        }
        at += 2 + length;
    }
    (at == payload.len()).then_some(())
}

/// The frame count after `payload`, which must go on from `frames`, hashing
/// each frame's pads and normalized decisions independently of record and run
/// boundaries. The decisions are `FrameDecisions`: bit 0 is intro skip, bits
/// 1-2 are the game's `sf4e::rematch::Win` value (Run 0, Hold 1, End 2).
fn check_frames(payload: &[u8], frames: u64, game: &mut Sha256) -> Option<u64> {
    if payload.len() < 8 {
        return None;
    }
    let first = u32::from_le_bytes(payload[0..4].try_into().ok()?);
    let runs = u32::from_le_bytes(payload[4..8].try_into().ok()?) as usize;
    if runs > MAX_RECORD / RUN_BYTES || payload.len() != 8 + runs.checked_mul(RUN_BYTES)? {
        return None;
    }
    if u64::from(first) != frames {
        return None;
    }
    let mut count = frames;
    for run in payload[8..].chunks_exact(RUN_BYTES) {
        let length = u16::from_le_bytes(run[0..2].try_into().ok()?) as u64;
        let rematch = (run[10] >> REMATCH_SHIFT) & REMATCH_MASK;
        if length == 0 || rematch > REMATCH_END {
            return None;
        }
        let next = count.checked_add(length)?;
        if next > MAX_FRAMES as u64 {
            return None;
        }
        let decision = (run[10] & INTRO_SKIP_BIT) | (rematch << REMATCH_SHIFT);
        let pads = &run[2..10];
        for _ in 0..length {
            game.update(pads);
            game.update(&[decision]);
        }
        count = next;
    }
    Some(count)
}

/// The last checkpoint frame after `payload`, none when the record is empty
/// or before the first checkpoint.
fn check_checkpoints(payload: &[u8], frames: u64, last: Option<i32>) -> Option<Option<i32>> {
    if payload.len() < 4 {
        return None;
    }
    let count = u32::from_le_bytes(payload[0..4].try_into().ok()?) as usize;
    if count > MAX_RECORD / CHECKPOINT_BYTES
        || payload.len() != 4 + count.checked_mul(CHECKPOINT_BYTES)?
    {
        return None;
    }
    let mut after = last.unwrap_or(0);
    for checkpoint in payload[4..].chunks_exact(CHECKPOINT_BYTES) {
        let frame = i32::from_le_bytes(checkpoint[0..4].try_into().ok()?);
        if frame <= after || usize::try_from(frame).ok()? > frames as usize {
            return None;
        }
        after = frame;
    }
    Some((count > 0).then_some(after))
}

/// (state frame, winner side, rounds won) of a Result record, after
/// `last_state`.
fn check_result(payload: &[u8], last_state: i32) -> Option<(i32, i32, [u32; 2])> {
    if payload.len() != RESULT_BYTES {
        return None;
    }
    let int = |at: usize| i32::from_le_bytes(payload[at..at + 4].try_into().unwrap());
    let state = int(0);
    let winner = int(8);
    let rounds = [int(12), int(16)];
    if state <= last_state
        || !(-1..=1).contains(&winner)
        || rounds.iter().any(|won| !(0..=MAX_ROUNDS_WON).contains(won))
    {
        return None;
    }
    Some((state, winner, [rounds[0] as u32, rounds[1] as u32]))
}

fn check_end(payload: &[u8]) -> Option<()> {
    if payload.len() < 3 {
        return None;
    }
    let kind = payload[0];
    let length = u16::from_le_bytes(payload[1..3].try_into().ok()?) as usize;
    if !(1..=4).contains(&kind) || length > MAX_WHY || payload.len() != 3 + length {
        return None;
    }
    (kind == 1 && length == 0).then_some(())
}

#[derive(Clone, Debug, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
struct Header {
    product: String,
    version: String,
    build: String,
    exe: String,
    data: String,
    battle: String,
    started_at: u64,
    teams: [TeamPicks; 2],
    stage_choice: i64,
    game_rule: i32,
    launch: Launch,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
struct TeamPicks {
    point: i32,
    partner: i32,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
struct Launch {
    teams: [LaunchTeam; 2],
    stage: String,
    floors: Floors,
    rounds: i32,
    round_seconds: i32,
    seed: u32,
    bgm: String,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
struct LaunchTeam {
    point: Fighter,
    partner: Fighter,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
struct Fighter {
    code: String,
    costume: i32,
    colour: i32,
    palette: [u8; 10],
    gems: [u16; 5],
    #[serde(default)]
    voice: u8,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(untagged)]
enum Floors {
    All(String),
    Fixed(i64),
}

impl Header {
    fn validate(&self) -> Option<()> {
        if self.product != "SFxT Ember" {
            return None;
        }
        for text in [
            &self.version,
            &self.build,
            &self.exe,
            &self.data,
            &self.battle,
        ] {
            if text.len() > MAX_TEXT {
                return None;
            }
        }
        let roster = i32::from(crate::game::Game::Sfxt.info().roster);
        for team in &self.teams {
            if !(0..roster).contains(&team.point) || !(-1..roster).contains(&team.partner) {
                return None;
            }
        }
        self.launch.validate()
    }

    fn fighters(&self) -> Option<[u8; 2]> {
        Some([
            u8::try_from(self.teams[0].point).ok()?,
            u8::try_from(self.teams[1].point).ok()?,
        ])
    }
}

impl Launch {
    fn validate(&self) -> Option<()> {
        for team in &self.teams {
            team.point.validate()?;
            team.partner.validate()?;
        }
        check_code(&self.stage)?;
        match &self.floors {
            Floors::All(all) if all.as_str() == "all" => {}
            Floors::Fixed(floor) if (0..=i64::from(i32::MAX)).contains(floor) => {}
            _ => return None,
        }
        if !matches!(self.rounds, 1 | 3 | 5 | 7) || !matches!(self.round_seconds, 30 | 60 | 99) {
            return None;
        }
        (self.bgm == "stage").then_some(())
    }
}

impl Fighter {
    fn validate(&self) -> Option<()> {
        check_code(&self.code)?;
        if self.costume < 0 || self.colour < 0 || self.voice > 2 {
            return None;
        }
        self.palette.iter().all(|id| *id <= 63).then_some(())
    }
}

fn check_code(text: &str) -> Option<()> {
    (text.len() == 3 && text.bytes().all(|byte| byte.is_ascii_graphic())).then_some(())
}

/// A finished made-up `.sfxtreplay` for tests: `games` are each (winner side
/// or -1, rounds won), with `fighters`' roster ids and no Session record.
pub fn made_up(games: &[(i8, [u8; 2])], started_at: i64, fighters: [u8; 2]) -> Vec<u8> {
    made_up_with(games, started_at, fighters, None)
}

/// `made_up` with an optional Session record (the copy's side and the room's
/// names for both sides).
pub fn made_up_with(
    games: &[(i8, [u8; 2])],
    started_at: i64,
    fighters: [u8; 2],
    session: Option<(u8, [&str; 2])>,
) -> Vec<u8> {
    let fighter = |code: &str| Fighter {
        code: code.to_owned(),
        costume: 0,
        colour: 0,
        palette: [0; 10],
        gems: [u16::MAX; 5],
        voice: 0,
    };
    let header = Header {
        product: "SFxT Ember".into(),
        version: "test".into(),
        build: "sfxt/test".into(),
        exe: "test".into(),
        data: "patch=test".into(),
        battle: "battle/test".into(),
        started_at: u64::try_from(started_at).unwrap(),
        teams: [
            TeamPicks {
                point: i32::from(fighters[0]),
                partner: 7,
            },
            TeamPicks {
                point: i32::from(fighters[1]),
                partner: 0,
            },
        ],
        stage_choice: 12,
        game_rule: 0,
        launch: Launch {
            teams: [
                LaunchTeam {
                    point: fighter("RYU"),
                    partner: fighter("KAZ"),
                },
                LaunchTeam {
                    point: fighter("KEN"),
                    partner: fighter("NIN"),
                },
            ],
            stage: "UWZ".into(),
            floors: Floors::All("all".into()),
            rounds: 3,
            round_seconds: 99,
            seed: 1234,
            bgm: "stage".into(),
        },
    };
    let mut out = MAGIC.to_vec();
    out.extend_from_slice(&FORMAT.to_le_bytes());
    out.extend_from_slice(&record_of(
        Kind::Header as u8,
        &serde_json::to_vec(&header).unwrap(),
    ));
    if let Some((side, names)) = session {
        let mut payload = vec![side, 0];
        for name in names {
            payload.extend_from_slice(&(name.len() as u16).to_le_bytes());
            payload.extend_from_slice(name.as_bytes());
        }
        out.extend_from_slice(&record_of(Kind::Session as u8, &payload));
    }
    let mut frames = Vec::new();
    frames.extend_from_slice(&0u32.to_le_bytes());
    frames.extend_from_slice(&1u32.to_le_bytes());
    frames.extend_from_slice(&600u16.to_le_bytes());
    frames.extend_from_slice(&[0u8; 8]);
    frames.push(0);
    out.extend_from_slice(&record_of(Kind::Frames as u8, &frames));
    for (n, (winner, rounds)) in games.iter().enumerate() {
        let mut result = Vec::new();
        for value in [
            n as i32 + 1,
            0,
            i32::from(*winner),
            i32::from(rounds[0]),
            i32::from(rounds[1]),
        ] {
            result.extend_from_slice(&value.to_le_bytes());
        }
        out.extend_from_slice(&record_of(Kind::Result as u8, &result));
    }
    out.extend_from_slice(&record_of(Kind::End as u8, &[1, 0, 0]));
    out
}

#[cfg(test)]
mod tests {
    use serde_json::Value;

    use super::*;

    const SAVED_AT: i64 = 1_700_000_000;

    fn record_parts(file: &[u8]) -> Vec<Vec<u8>> {
        let mut at = 12usize;
        let mut out = Vec::new();
        while at < file.len() {
            let (_, record, _) = read_record(file, &mut at).unwrap();
            out.push(record.to_vec());
        }
        out
    }

    fn with_records(records: &[Vec<u8>]) -> Vec<u8> {
        let mut out = MAGIC.to_vec();
        out.extend_from_slice(&FORMAT.to_le_bytes());
        for record in records {
            out.extend_from_slice(record);
        }
        out
    }

    fn frames_record(first: u32, runs: &[(u16, [u8; 8], u8)]) -> Vec<u8> {
        let mut payload = Vec::new();
        payload.extend_from_slice(&first.to_le_bytes());
        payload.extend_from_slice(&(runs.len() as u32).to_le_bytes());
        for (count, pads, decision) in runs {
            payload.extend_from_slice(&count.to_le_bytes());
            payload.extend_from_slice(pads);
            payload.push(*decision);
        }
        record_of(Kind::Frames as u8, &payload)
    }

    fn parsed(file: &[u8]) -> Replay {
        Replay::parse(file).expect("a whole finished SFxT replay")
    }

    #[test]
    fn a_finished_recording_parses_and_strips_private_records() {
        let file = made_up_with(
            &[(0, [2, 1])],
            SAVED_AT,
            [1, 25],
            Some((1, ["Player 1", "Player 2"])),
        );
        let replay = parsed(&file);
        assert!(Replay::parse_published(&file).is_none());
        assert_eq!(replay.saved_at, SAVED_AT);
        assert_eq!(replay.fighters, [1, 25]);
        assert_eq!(replay.partners, [Some(7), Some(0)]);
        assert_eq!(replay.rounds, Some([2, 1]));
        assert_eq!(replay.digest_hex(), raw_digest_hex(&replay.published));
        assert_ne!(replay.digest_hex(), raw_digest_hex(&file));
        let published = &replay.published;
        for name in [b"Player 1".as_slice(), b"Player 2".as_slice()] {
            assert!(!published.windows(name.len()).any(|part| part == name));
        }
        // The private spectator metadata (kind 7) and any unknown record are
        // refused, never copied into the published file.
        for kind in [7u8, 99u8] {
            let mut with_private = file.clone();
            with_private.truncate(with_private.len() - 12);
            with_private.extend_from_slice(&record_of(kind, b"Player 1"));
            with_private.extend_from_slice(&record_of(Kind::End as u8, &[1, 0, 0]));
            assert!(Replay::parse(&with_private).is_none(), "kind {kind}");
        }
        // Publishing again is stable.
        let again = parsed(published);
        assert_eq!(again.digest, replay.digest);
        assert_eq!(
            Replay::parse_published(published).unwrap().published,
            replay.published
        );
        assert!(Replay::parse_published(&file).is_none());
        assert_eq!(again.game, replay.game);
        assert_eq!(again.rounds, replay.rounds);
        assert_eq!(again.published, replay.published);
    }

    /// A side whose header partner is `-1` had no partner: `None`. A
    /// present partner id is kept.
    #[test]
    fn an_absent_partner_is_none_and_a_present_one_is_kept() {
        let file = made_up(&[(0, [2, 1])], SAVED_AT, [1, 25]);
        let mut parts = record_parts(&file);
        let (kind, _, payload) = read_record(&parts[0], &mut 0).unwrap();
        let mut header: Header = serde_json::from_slice(payload).unwrap();
        header.teams[0].partner = -1;
        parts[0] = record_of(kind, &serde_json::to_vec(&header).unwrap());
        let replay = parsed(&with_records(&parts));
        assert_eq!(replay.fighters, [1, 25]);
        assert_eq!(replay.partners, [None, Some(0)]);
    }

    #[test]
    fn both_players_copies_share_a_game_identity_but_keep_their_own_digest() {
        let mine = made_up_with(&[(0, [2, 1])], SAVED_AT, [1, 25], Some((0, ["Ann", ""])));
        let theirs = made_up_with(
            &[(0, [2, 1])],
            SAVED_AT + 1,
            [1, 25],
            Some((1, ["", "Bob"])),
        );
        let same_start = made_up_with(&[(0, [2, 1])], SAVED_AT, [1, 25], Some((1, ["", "Bob"])));
        let same_start = parsed(&same_start);
        let (mine, theirs) = (parsed(&mine), parsed(&theirs));
        assert_eq!(same_start.digest, mine.digest);
        assert_ne!(mine.digest, theirs.digest);
        assert_eq!(mine.game, theirs.game);
    }

    #[test]
    fn a_series_scores_games_won_and_one_game_scores_rounds() {
        let single = parsed(&made_up(&[(1, [1, 2])], SAVED_AT, [1, 2]));
        assert_eq!(single.rounds, Some([1, 2]));
        let series = parsed(&made_up(
            &[(0, [2, 1]), (1, [1, 2]), (-1, [1, 1]), (0, [2, 0])],
            SAVED_AT,
            [1, 2],
        ));
        assert_eq!(series.rounds, Some([2, 1]));
    }

    #[test]
    fn truncated_malformed_and_ended_early_recordings_are_refused() {
        let file = made_up(&[(0, [2, 1])], SAVED_AT, [1, 2]);
        let mut torn = file.clone();
        torn.pop();
        assert!(Replay::parse(&torn).is_none());
        let mut damaged = file.clone();
        damaged[20] ^= 1;
        assert!(Replay::parse(&damaged).is_none());
        let mut other_format = file.clone();
        other_format[8..12].copy_from_slice(&2u32.to_le_bytes());
        assert!(Replay::parse(&other_format).is_none());
        let mut wrong_magic = file.clone();
        wrong_magic[0] = b'X';
        assert!(Replay::parse(&wrong_magic).is_none());
        // No End record (a crash stopped the recording): ended early.
        assert!(Replay::parse(&file[..file.len() - 12]).is_none());
        // An End that is not Finished (Left = 3): ended early.
        let mut left = file[..file.len() - 12].to_vec();
        left.extend_from_slice(&record_of(Kind::End as u8, &[3, 0, 0]));
        assert!(Replay::parse(&left).is_none());
        // A Finished End carrying a reason, or trailing bytes after it.
        let mut why = file[..file.len() - 12].to_vec();
        let mut payload = vec![1u8];
        payload.extend_from_slice(&3u16.to_le_bytes());
        payload.extend_from_slice(b"why");
        why.extend_from_slice(&record_of(Kind::End as u8, &payload));
        assert!(Replay::parse(&why).is_none());
        let mut trailing = file.clone();
        trailing.extend_from_slice(&record_of(Kind::Result as u8, &[0; 20]));
        assert!(Replay::parse(&trailing).is_none());
        // No Result (a finished match always names its games).
        let empty = made_up(&[], SAVED_AT, [1, 2]);
        assert!(Replay::parse(&empty).is_none());
        // Too long.
        let mut huge = vec![0u8; MAX_FILE + 1];
        huge[..8].copy_from_slice(MAGIC);
        assert!(Replay::parse(&huge).is_none());
    }

    #[test]
    fn a_header_or_frame_stream_that_is_not_the_format_is_refused() {
        let file = made_up(&[(0, [2, 1])], SAVED_AT, [1, 2]);
        // Replace the header with one missing a required field.
        let mut records = Vec::new();
        let mut at = 12usize;
        while at < file.len() {
            let (_, record, _) = read_record(&file, &mut at).unwrap();
            records.push(record);
        }
        let mut bad_header = MAGIC.to_vec();
        bad_header.extend_from_slice(&FORMAT.to_le_bytes());
        let header_len = u32::from_le_bytes(file[13..17].try_into().unwrap()) as usize;
        let mut header: Value = serde_json::from_slice(&file[17..17 + header_len]).unwrap();
        header.as_object_mut().unwrap().remove("launch");
        bad_header.extend_from_slice(&record_of(
            Kind::Header as u8,
            &serde_json::to_vec(&header).unwrap(),
        ));
        for &record in &records[1..] {
            bad_header.extend_from_slice(record);
        }
        assert!(Replay::parse(&bad_header).is_none());

        // A run stream claiming more than MAX_FRAMES frames before it is
        // ever expanded.
        let mut over = MAGIC.to_vec();
        over.extend_from_slice(&FORMAT.to_le_bytes());
        over.extend_from_slice(records[0]);
        let runs = (MAX_FRAMES / 65_535 + 1) as u32;
        let mut frames = Vec::new();
        frames.extend_from_slice(&0u32.to_le_bytes());
        frames.extend_from_slice(&runs.to_le_bytes());
        for _ in 0..runs {
            frames.extend_from_slice(&65_535u16.to_le_bytes());
            frames.extend_from_slice(&[0u8; 8]);
            frames.push(0);
        }
        over.extend_from_slice(&record_of(Kind::Frames as u8, &frames));
        over.extend_from_slice(records[2]);
        over.extend_from_slice(records[3]);
        assert!(Replay::parse(&over).is_none());

        // An unknown decision value (rematch > 2) is refused.
        let mut decision = records[1].to_vec();
        let last = decision.len() - 4 - 1;
        decision[last] = 3 << 1;
        let decision = record_of(Kind::Frames as u8, &decision[5..decision.len() - 4]);
        let mut bad_decision = MAGIC.to_vec();
        bad_decision.extend_from_slice(&FORMAT.to_le_bytes());
        bad_decision.extend_from_slice(records[0]);
        bad_decision.extend_from_slice(&decision);
        bad_decision.extend_from_slice(records[2]);
        bad_decision.extend_from_slice(records[3]);
        assert!(Replay::parse(&bad_decision).is_none());
    }

    /// The game identity hashes only gameplay — the launch and the logical
    /// input stream — independent of frame record/run packetization and of
    /// checkpoints, confirmed inputs, times and names.
    #[test]
    fn game_identity_is_gameplay_independent_of_packetization() {
        let original = made_up(&[(0, [2, 1])], SAVED_AT, [1, 25]);
        let base = parsed(&original);
        let parts = record_parts(&original);
        assert_eq!(parts.len(), 4);

        let split = with_records(&[
            parts[0].clone(),
            frames_record(0, &[(300, [0; 8], 0)]),
            frames_record(300, &[(300, [0; 8], 0)]),
            parts[2].clone(),
            parts[3].clone(),
        ]);
        let split = parsed(&split);
        assert_ne!(split.digest, base.digest);
        assert_eq!(split.game, base.game);

        let repacked = with_records(&[
            parts[0].clone(),
            frames_record(0, &[(300, [0; 8], 0), (300, [0; 8], 0)]),
            parts[2].clone(),
            parts[3].clone(),
        ]);
        assert_eq!(parsed(&repacked).game, base.game);

        let mut checkpoint = Vec::new();
        checkpoint.extend_from_slice(&1u32.to_le_bytes());
        checkpoint.extend_from_slice(&30i32.to_le_bytes());
        checkpoint.extend_from_slice(&42u64.to_le_bytes());
        let checkpoint = record_of(Kind::Checkpoints as u8, &checkpoint);
        let mut result = parts[2][5..parts[2].len() - 4].to_vec();
        result[4..8].copy_from_slice(&99i32.to_le_bytes());
        let result = record_of(Kind::Result as u8, &result);
        let ignored = with_records(&[
            parts[0].clone(),
            parts[1].clone(),
            checkpoint,
            result,
            parts[3].clone(),
        ]);
        assert_eq!(parsed(&ignored).game, base.game);

        // Distinct pad or decision bytes are distinct games.
        let distinct = with_records(&[
            parts[0].clone(),
            frames_record(0, &[(600, [1, 0, 0, 0, 0, 0, 0, 0], 0)]),
            parts[2].clone(),
            parts[3].clone(),
        ]);
        assert_ne!(parsed(&distinct).game, base.game);
        let distinct = with_records(&[
            parts[0].clone(),
            frames_record(0, &[(600, [0; 8], 1)]),
            parts[2].clone(),
            parts[3].clone(),
        ]);
        assert_ne!(parsed(&distinct).game, base.game);
    }

    /// The packed decisions byte holds bit 0 (intro skip) and bits 1-2 as
    /// `sf4e::rematch::Win` (Run 0, Hold 1, End 2); anything above End is
    /// refused.
    #[test]
    fn rematch_decisions_match_the_games_enum() {
        let original = made_up(&[(0, [2, 1])], SAVED_AT, [1, 2]);
        let base = parsed(&original);
        let parts = record_parts(&original);
        for decision in [0u8, 1, 2, 3, 4, 5] {
            let file = with_records(&[
                parts[0].clone(),
                frames_record(0, &[(600, [0; 8], decision)]),
                parts[2].clone(),
                parts[3].clone(),
            ]);
            assert!(Replay::parse(&file).is_some(), "decision {decision}");
        }
        for decision in [6u8, 7] {
            let file = with_records(&[
                parts[0].clone(),
                frames_record(0, &[(600, [0; 8], decision)]),
                parts[2].clone(),
                parts[3].clone(),
            ]);
            assert!(Replay::parse(&file).is_none(), "decision {decision}");
        }
        // Unused high bits are ignored as the game ignores them.
        let high = with_records(&[
            parts[0].clone(),
            frames_record(0, &[(600, [0; 8], 0x80)]),
            parts[2].clone(),
            parts[3].clone(),
        ]);
        assert_eq!(parsed(&high).game, base.game);
    }
}
