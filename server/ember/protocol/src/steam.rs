//! A player's Steam account, proved with the game's own Steam ticket
//! (docs/design/STEAM_PROOF.md). The game asks its Steam client for the
//! account's ticket for the game and hands it to the bridge. The ticket
//! carries Steam's signed statement that the account owns the app, so the
//! bridge checks it without asking Steam, and the player types, opens and
//! approves nothing.
use serde::{Deserialize, Serialize};

use crate::encoding::{b64u, decode_b64u_vec};

/// The `steam.proof` capabilities feature: the bridge takes `PROOF_PATH`,
/// and a proved Steam account opens the door of its public rooms
/// (`rooms.door.steam`). A bridge that asks no account of anyone does not
/// list it, so a game sends no ticket there.
pub const FEATURE: &str = "steam.proof";

/// `POST` with `Proof`, from the game: the session player's Steam account,
/// answered with `SteamAccount`. A later proof replaces the earlier one.
pub const PROOF_PATH: &str = "/v1/steam/proof";

/// `details.reason` of a proof the bridge refuses because the ticket is not
/// one Steam signed for an account that owns the game now: malformed, signed
/// by another key, for another app, lapsed, or not a player's own account.
pub const TICKET_REFUSED: &str = "steam_ticket_refused";

/// Ultra Street Fighter IV on Steam: the app a `usf4` player's ticket is for.
/// Each game's app is `rooms::steam_app`.
pub const USF4_APP: u32 = crate::rooms::USF4_STEAM_APP;
/// Street Fighter V on Steam: the app an `sfv` player's ticket is for.
pub const SFV_APP: u32 = crate::rooms::SFV_STEAM_APP;

/// The longest ticket taken, in bytes. The session part is 52 bytes, the
/// ownership part about 100 and six or more for each DLC the account owns,
/// and its signature 128.
pub const MAX_TICKET_BYTES: usize = 8192;

/// A player's own Steam account as its 64-bit ID: universe 1 (public), type 1
/// (individual), instance 1 (desktop) and a nonzero account number, in
/// Valve's packing (account number in bits 0-31, instance in 32-51, type in
/// 52-55, universe in 56-63). No other ID names a player.
pub fn is_player_account(id: u64) -> bool {
    id >> 56 == 1 && (id >> 52) & 0xF == 1 && (id >> 32) & 0xF_FFFF == 1 && id & 0xFFFF_FFFF != 0
}

/// A player's Steam account as text: `is_player_account` in canonical
/// decimal, which is also the last part of its profile address.
pub fn is_steam_id(text: &str) -> bool {
    !text.starts_with('0')
        && text.len() <= 20
        && text.bytes().all(|byte| byte.is_ascii_digit())
        && text.parse().is_ok_and(is_player_account)
}

/// The ticket the game's Steam client gave for the session player
/// (`ISteamUser::GetAuthSessionTicket`).
#[derive(Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Proof {
    /// The ticket's bytes in unpadded base64url, as every byte string on
    /// this wire (`encoding::b64u`).
    pub ticket: String,
}

impl Proof {
    pub fn of(ticket: &[u8]) -> Self {
        Self {
            ticket: b64u(ticket),
        }
    }

    /// The ticket's bytes: 1 to `MAX_TICKET_BYTES` of them.
    pub fn bytes(&self) -> crate::Result<Vec<u8>> {
        let bytes = decode_b64u_vec(&self.ticket, MAX_TICKET_BYTES, "ticket")?;
        if bytes.is_empty() {
            return Err(crate::Error::InvalidEncoding("ticket"));
        }
        Ok(bytes)
    }
}

// A ticket names the account and its addresses: it is not printed.
impl std::fmt::Debug for Proof {
    fn fmt(&self, formatter: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(formatter, "Proof({} characters)", self.ticket.len())
    }
}

/// The Steam account the bridge holds for a player.
#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct SteamAccount {
    /// `is_steam_id`.
    pub steam_id: String,
    /// When the proof lapses, in Unix seconds: the ticket's own expiry. The
    /// door then asks for a new one; the account stays the player's.
    pub expires_at: u64,
}

#[cfg(test)]
mod tests {
    use super::*;

    /// A player's account with account number `number`.
    fn player(number: u32) -> u64 {
        (1 << 56) | (1 << 52) | (1 << 32) | u64::from(number)
    }

    #[test]
    fn only_a_players_own_account_is_a_steam_id() {
        assert_eq!(player(1), 76_561_197_960_265_729);
        assert!(is_player_account(player(1)));
        assert!(is_player_account(player(u32::MAX)));
        // No account number, another universe, a game server, a second instance.
        assert!(!is_player_account(player(0)));
        assert!(!is_player_account(player(7) + (1 << 56)));
        assert!(!is_player_account(player(7) + (2 << 52)));
        assert!(!is_player_account(player(7) + (1 << 32)));
        assert!(!is_player_account(0));
        assert!(!is_player_account(u64::MAX));

        assert!(is_steam_id("76561197960265729"));
        for bad in [
            "",
            "0",
            "076561197960265729",
            "76561197960265728",
            "7656119796026572x",
            " 76561197960265729",
            "+76561197960265729",
            "99999999999999999999",
            "765611979602657290000",
        ] {
            assert!(!is_steam_id(bad), "{bad}");
        }
    }

    #[test]
    fn a_proof_carries_one_ticket_of_bounded_size() {
        let ticket = [0x14, 0, 0, 0, 0xAB, 0xCD, 0xEF];
        let proof = Proof::of(&ticket);
        assert_eq!(proof.bytes().unwrap(), ticket);
        assert_eq!(
            serde_json::to_value(&proof).unwrap(),
            serde_json::json!({ "ticket": "FAAAAKvN7w" })
        );
        assert_eq!(
            Proof::of(&[7; MAX_TICKET_BYTES]).bytes().unwrap().len(),
            MAX_TICKET_BYTES
        );
        for bad in [
            Proof::of(&[]),
            Proof::of(&[7; MAX_TICKET_BYTES + 1]),
            Proof {
                ticket: "not base64!".into(),
            },
            // Padding, the other alphabet, and bits past the last byte.
            Proof {
                ticket: "FAAAAKvN7w==".into(),
            },
            Proof {
                ticket: "+/8".into(),
            },
            Proof {
                ticket: "FAAAAKvN7x".into(),
            },
        ] {
            assert!(bad.bytes().is_err(), "{bad:?}");
        }
        assert!(
            serde_json::from_value::<Proof>(serde_json::json!({ "ticket": "AA", "game": "usf4" }))
                .is_err()
        );
    }

    #[test]
    fn a_proof_is_not_printed() {
        let shown = format!("{:?}", Proof::of(b"the account and its addresses"));
        assert_eq!(shown, "Proof(39 characters)");
    }
}
