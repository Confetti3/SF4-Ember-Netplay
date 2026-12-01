//! A Steam ticket read and checked (docs/design/STEAM_PROOF.md, "What is
//! proved"): the optional session part, which only Steam's own servers can
//! check and the bridge reads past, then the ownership ticket Steam signed and
//! its signature. Every length must add up exactly, and nothing is read past
//! the bytes given.
use ember_protocol::{game::of_steam_app, steam::is_player_account};

use super::SteamKey;

/// Steam's signed statement that an account owned an app.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Ownership {
    /// The account's 64-bit Steam ID.
    pub steam_id: u64,
    pub app: u32,
    /// When Steam made the ticket, and when its statement lapses (Unix
    /// seconds).
    pub made_at: u64,
    pub expires_at: u64,
}

/// Why a ticket is not taken. The player is told only that it was not
/// (`steam::TICKET_REFUSED`); the tests tell the reasons apart.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Refused {
    /// The bytes are not a ticket of Steam's layout.
    Malformed,
    /// The key did not sign it.
    Unsigned,
    /// It is for the app of none of the games (`game::TABLE`).
    OtherApp,
    /// It names an account that is not a player's own.
    NotAPlayer,
    /// Its statement lapsed.
    Lapsed,
}

/// The session part's first length: the game connect token, the Steam ID and
/// the token's time after it.
const SESSION_TOKEN_BYTES: u32 = 20;
/// The session header's length: what follows it in the header.
const SESSION_HEADER_BYTES: u32 = 24;
/// The signature after the ownership ticket.
const SIGNATURE_BYTES: usize = 128;

/// Takes `ticket` when `key` signed its ownership ticket for an account of a
/// player that owns the Steam app of one of the games, and the statement
/// holds at `now`. Which game's room it opens is the door's to say
/// (`proved`).
pub fn accept(ticket: &[u8], key: SteamKey, now: u64) -> Result<Ownership, Refused> {
    let read = read(ticket)?;
    if !key.signed(read.signed, read.signature) {
        return Err(Refused::Unsigned);
    }
    let ownership = read.ownership;
    if of_steam_app(ownership.app).is_none() {
        return Err(Refused::OtherApp);
    }
    if !is_player_account(ownership.steam_id) {
        return Err(Refused::NotAPlayer);
    }
    if now >= ownership.expires_at {
        return Err(Refused::Lapsed);
    }
    Ok(ownership)
}

/// A ticket whose lengths add up: the ownership ticket as signed, its
/// signature and what it states.
pub(super) struct Read<'a> {
    pub signed: &'a [u8],
    pub signature: &'a [u8],
    pub ownership: Ownership,
}

pub(super) fn read(ticket: &[u8]) -> Result<Read<'_>, Refused> {
    let mut rest = Bytes(ticket);
    if Bytes(ticket).u32()? == SESSION_TOKEN_BYTES {
        rest.u32()?;
        rest.take(SESSION_TOKEN_BYTES as usize)?;
        if rest.u32()? != SESSION_HEADER_BYTES {
            return Err(Refused::Malformed);
        }
        rest.take(SESSION_HEADER_BYTES as usize)?;
        let owned = rest.u32()?;
        if owned as usize != rest.0.len() {
            return Err(Refused::Malformed);
        }
    }
    let length = Bytes(rest.0).u32()?;
    let signed = rest.take(length as usize)?;
    let signature = rest.0;
    if signature.len() != SIGNATURE_BYTES {
        return Err(Refused::Malformed);
    }
    Ok(Read {
        signed,
        signature,
        ownership: statement(signed)?,
    })
}

/// What the ownership ticket `signed` states. Its own length field counts all
/// of it, so every field must end exactly at its end.
fn statement(signed: &[u8]) -> Result<Ownership, Refused> {
    let mut fields = Bytes(signed);
    let _length = fields.u32()?;
    let _version = fields.u32()?;
    let steam_id = fields.u64()?;
    let app = fields.u32()?;
    let _addresses_and_flags = fields.take(12)?;
    let made_at = fields.u32()?;
    let expires_at = fields.u32()?;
    let licences = fields.u16()?;
    fields.take(4 * usize::from(licences))?;
    let dlc = fields.u16()?;
    for _ in 0..dlc {
        let _dlc_app = fields.u32()?;
        let licences = fields.u16()?;
        fields.take(4 * usize::from(licences))?;
    }
    let _reserved = fields.take(2)?;
    if !fields.0.is_empty() {
        return Err(Refused::Malformed);
    }
    Ok(Ownership {
        steam_id,
        app,
        made_at: made_at.into(),
        expires_at: expires_at.into(),
    })
}

/// The bytes not read yet; reading past their end is `Malformed`.
struct Bytes<'a>(&'a [u8]);

impl<'a> Bytes<'a> {
    fn take(&mut self, count: usize) -> Result<&'a [u8], Refused> {
        let (taken, rest) = self.0.split_at_checked(count).ok_or(Refused::Malformed)?;
        self.0 = rest;
        Ok(taken)
    }

    fn array<const N: usize>(&mut self) -> Result<[u8; N], Refused> {
        let (taken, rest) = self.0.split_first_chunk::<N>().ok_or(Refused::Malformed)?;
        self.0 = rest;
        Ok(*taken)
    }

    fn u16(&mut self) -> Result<u16, Refused> {
        Ok(u16::from_le_bytes(self.array()?))
    }

    fn u32(&mut self) -> Result<u32, Refused> {
        Ok(u32::from_le_bytes(self.array()?))
    }

    fn u64(&mut self) -> Result<u64, Refused> {
        Ok(u64::from_le_bytes(self.array()?))
    }
}
