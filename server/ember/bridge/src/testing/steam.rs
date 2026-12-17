//! The Steam tickets tests send (tests/fixtures/steam, made by
//! make-steam-tickets.py), signed with the key every bridge this module builds
//! checks against. Every account in them is made up and every address 0.

/// Account number 1's ticket, with the session part, two licences and two DLC.
pub const PLAYER1: &str = include_str!("../../tests/fixtures/steam/player1-session.hex");
/// Account number 2's, the ownership ticket alone.
pub const PLAYER2: &str = include_str!("../../tests/fixtures/steam/player2-bare.hex");
/// Account number 5's, the ownership ticket of a Street Fighter V player.
pub const SFV_PLAYER: &str = include_str!("../../tests/fixtures/steam/sfv-player.hex");
/// Account number 6's, for Street Fighter X Tekken.
pub const SFXT_PLAYER: &str = include_str!("../../tests/fixtures/steam/sfxt-player.hex");
/// Account number 3's, for another app than the game.
pub const OTHER_APP: &str = include_str!("../../tests/fixtures/steam/other-app.hex");
/// A game server's, which names no player.
pub const NOT_A_PLAYER: &str = include_str!("../../tests/fixtures/steam/not-a-player.hex");

/// The Steam IDs of account numbers 1 and 2.
pub const PLAYER1_STEAM: &str = "76561197960265729";
pub const PLAYER2_STEAM: &str = "76561197960265730";

/// When Steam made every one of them, and when they lapse: 21 days later.
pub const MADE_AT: u64 = 1_900_000_000;
pub const EXPIRES_AT: u64 = MADE_AT + 21 * 24 * 3600;

/// A ticket's bytes from its hex, whitespace left out.
pub fn bytes(hex: &str) -> Vec<u8> {
    let digits: Vec<u8> = hex
        .bytes()
        .filter(|byte| !byte.is_ascii_whitespace())
        .collect();
    assert_eq!(digits.len() % 2, 0, "hex comes in pairs");
    digits
        .chunks(2)
        .map(|pair| u8::from_str_radix(std::str::from_utf8(pair).unwrap(), 16).unwrap())
        .collect()
}
