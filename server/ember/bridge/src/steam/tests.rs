//! The ticket reader and the acceptance rule against the fixtures
//! (tests/fixtures/steam, made by make-steam-tickets.py), and once against a
//! real ticket on a machine that has one.
use ember_protocol::{
    game::Game,
    steam::{Proof, TICKET_REFUSED},
};

use ember_protocol::moderation::Kind;

use super::{
    SteamKey, account_of, prove, proved,
    ticket::{Ownership, Refused, accept, read},
};
use crate::{
    fixtures::{NOW, case, player, with_db},
    moderation::{open, standing},
    testing::steam::{
        EXPIRES_AT, MADE_AT, NOT_A_PLAYER, OTHER_APP, PLAYER1, PLAYER2, SFV_PLAYER, bytes,
    },
};

/// The session part before an ownership ticket: two lengths and what they
/// count, then the length of the rest.
const SESSION_BYTES: usize = 4 + 20 + 4 + 24 + 4;

/// A player's own account with account number `number`.
fn player_account(number: u64) -> u64 {
    (1 << 56) | (1 << 52) | (1 << 32) | number
}

fn statement(steam_id: u64, app: u32) -> Ownership {
    Ownership {
        steam_id,
        app,
        made_at: MADE_AT,
        expires_at: EXPIRES_AT,
    }
}

#[test]
fn a_signed_ticket_states_its_account_with_or_without_the_session_part() {
    for (ticket, number) in [(PLAYER1, 1), (PLAYER2, 2)] {
        assert_eq!(
            accept(&bytes(ticket), SteamKey::FIXTURES, MADE_AT),
            Ok(statement(
                player_account(number),
                Game::Usf4.info().steam_app
            )),
        );
    }
}

/// A ticket names its own game's app and is taken for any game's; the door
/// then opens only that game's rooms (`proved`).
#[tokio::test]
async fn a_ticket_is_taken_for_any_games_app_and_opens_only_that_games_rooms() {
    let sfv = bytes(SFV_PLAYER);
    assert_eq!(
        accept(&sfv, SteamKey::FIXTURES, MADE_AT),
        Ok(statement(player_account(5), Game::Sfv.info().steam_app)),
    );
    with_db(move |tx| {
        player(tx, "first", None);
        player(tx, "second", None);
        prove(tx, SteamKey::FIXTURES, "first", &Proof::of(&sfv), MADE_AT)?;
        prove(
            tx,
            SteamKey::FIXTURES,
            "second",
            &Proof::of(&bytes(PLAYER1)),
            MADE_AT,
        )?;
        // An SFV proof opens SFV's rooms and not USF4's, and the reverse.
        assert!(proved(tx, "first", Game::Sfv, MADE_AT)?);
        assert!(!proved(tx, "first", Game::Usf4, MADE_AT)?);
        assert!(proved(tx, "second", Game::Usf4, MADE_AT)?);
        assert!(!proved(tx, "second", Game::Sfv, MADE_AT)?);
        // A game outside the table never reaches the door: it fails as it is parsed.
        assert!(Game::of("sf6").is_err());
        Ok(())
    })
    .await;
}

#[test]
fn each_check_refuses_its_own_ticket() {
    let at = |ticket: &str, key, now| accept(&bytes(ticket), key, now);
    assert_eq!(
        at(PLAYER1, SteamKey::STEAM, MADE_AT),
        Err(Refused::Unsigned)
    );
    assert_eq!(
        at(OTHER_APP, SteamKey::FIXTURES, MADE_AT),
        Err(Refused::OtherApp)
    );
    assert_eq!(
        at(NOT_A_PLAYER, SteamKey::FIXTURES, MADE_AT),
        Err(Refused::NotAPlayer)
    );
    // The statement holds until the second it lapses.
    assert!(at(PLAYER1, SteamKey::FIXTURES, EXPIRES_AT - 1).is_ok());
    assert_eq!(
        at(PLAYER1, SteamKey::FIXTURES, EXPIRES_AT),
        Err(Refused::Lapsed)
    );
    // The fixtures' other tickets are signed: only the check named fails.
    for ticket in [OTHER_APP, NOT_A_PLAYER] {
        let ticket = bytes(ticket);
        let read = read(&ticket).unwrap();
        assert!(SteamKey::FIXTURES.signed(read.signed, read.signature));
    }
}

/// Every length must add up: each shorter ticket, a longer one, and nothing
/// at all are refused as malformed, without reading past the bytes.
#[test]
fn a_ticket_cut_short_or_run_long_is_malformed() {
    for fixture in [PLAYER1, PLAYER2, OTHER_APP, NOT_A_PLAYER] {
        let ticket = bytes(fixture);
        for end in 0..ticket.len() {
            assert_eq!(
                accept(&ticket[..end], SteamKey::FIXTURES, MADE_AT),
                Err(Refused::Malformed),
                "{end} of {} bytes",
                ticket.len()
            );
        }
        let mut longer = ticket.clone();
        longer.push(0);
        assert_eq!(
            accept(&longer, SteamKey::FIXTURES, MADE_AT),
            Err(Refused::Malformed)
        );
    }
}

/// Any bit changed in the ownership ticket or its signature is refused. The
/// session part is Steam's servers' to check, not the bridge's: a bit changed
/// there is refused where it breaks a length, and otherwise changes nothing
/// the bridge takes.
#[test]
fn a_bit_flipped_anywhere_signed_is_refused() {
    let ticket = bytes(PLAYER1);
    let lengths = [0..4, 24..28, 52..56];
    for at in 0..ticket.len() {
        for bit in 0..8 {
            let mut flipped = ticket.clone();
            flipped[at] ^= 1 << bit;
            let taken = accept(&flipped, SteamKey::FIXTURES, MADE_AT);
            if at >= SESSION_BYTES || lengths.iter().any(|length| length.contains(&at)) {
                assert!(taken.is_err(), "byte {at}, bit {bit}");
            } else {
                assert_eq!(
                    taken,
                    Ok(statement(player_account(1), Game::Usf4.info().steam_app)),
                    "byte {at}, bit {bit}"
                );
            }
        }
    }
}

/// Lengths that claim more than there is, or wrap around, stop the reader
/// where the bytes end.
#[test]
fn lengths_claiming_too_much_are_malformed() {
    let ticket = bytes(PLAYER2);
    let at = |offset: usize, value: &[u8]| {
        let mut changed = ticket.clone();
        changed[offset..offset + value.len()].copy_from_slice(value);
        read(&changed).map(|_| ())
    };
    // The ownership ticket's length, its licence count and its DLC count.
    for (offset, value) in [
        (0, &u32::MAX.to_le_bytes()[..]),
        (0, &[0, 0, 0, 0][..]),
        (40, &u16::MAX.to_le_bytes()[..]),
        (46, &u16::MAX.to_le_bytes()[..]),
    ] {
        assert_eq!(at(offset, value), Err(Refused::Malformed), "{offset}");
    }
    let session = bytes(PLAYER1);
    let mut changed = session.clone();
    changed[52..56].copy_from_slice(&u32::MAX.to_le_bytes());
    assert_eq!(read(&changed).map(|_| ()), Err(Refused::Malformed));
}

/// `AppState::new` sets Steam's key and `with_fixtures_steam_key` the
/// fixtures'. That a deployed bridge cannot reach the second is the
/// `test-support` feature's doing: the method and the key are compiled only
/// with it, and no configuration names a key.
#[test]
fn the_state_checks_against_steams_key_unless_the_harness_sets_the_fixtures() {
    let dir = crate::testing::TempDir::new("ember-steam-key");
    let config = crate::testing::loopback_config(&dir, "http://127.0.0.1:1");
    let db = crate::Db::open(std::path::Path::new(":memory:")).unwrap();
    let state = crate::AppState::new(
        config,
        crate::Keys::generate(),
        Default::default(),
        db,
        crate::Clock::default(),
    );
    assert_eq!(state.steam_key, SteamKey::STEAM);
    assert_eq!(
        state.with_fixtures_steam_key().steam_key,
        SteamKey::FIXTURES
    );
    assert_ne!(SteamKey::FIXTURES, SteamKey::STEAM);
}

/// A Steam account proved while a case is in force on the Ember ID takes the
/// case on, and holds a second Ember ID that proves it; a case already on the
/// account holds an Ember ID that proves it later.
#[tokio::test]
async fn a_proof_carries_cases_in_force_both_ways() {
    with_db(|tx| {
        let ticket = Proof::of(&bytes(PLAYER1));
        player(tx, "first", None);
        let ban = open(tx, &case(Kind::Ban, "first", None), "moderator1", MADE_AT)?;
        let ended = open(
            tx,
            &case(Kind::Timeout, "first", Some(60)),
            "moderator1",
            MADE_AT,
        )?;
        let later = MADE_AT + 61;
        prove(tx, SteamKey::FIXTURES, "first", &ticket, later)?;
        // The account now holds the ban, not the timeout that had ended.
        let held: Vec<(u64, String)> = tx
            .prepare("SELECT sanction_id, kind FROM sanction_subjects WHERE kind = 'steam'")?
            .query_map([], |row| Ok((row.get(0)?, row.get(1)?)))?
            .collect::<rusqlite::Result<_>>()?;
        assert_eq!(held, [(ban, "steam".to_owned())]);
        assert_ne!(ban, ended);
        // The first Ember ID moves to another account; the ban stays on the first
        // account, and a second Ember ID that proves it is held.
        prove(
            tx,
            SteamKey::FIXTURES,
            "first",
            &Proof::of(&bytes(PLAYER2)),
            later,
        )?;
        player(tx, "second", None);
        prove(tx, SteamKey::FIXTURES, "second", &ticket, later)?;
        assert_eq!(standing(tx, "second", later)?.barred.unwrap().case, ban);
        // The Ember ID took the case on itself: it holds once the account goes.
        tx.execute("DELETE FROM steam_accounts WHERE ember_id = 'second'", [])?;
        assert_eq!(standing(tx, "second", later)?.barred.unwrap().case, ban);
        Ok(())
    })
    .await;
}

/// Two Ember IDs proved one account, and a ban on the first holds the second
/// only through that account. The second moving to another account keeps the
/// ban: it lands on the Ember ID before the old account goes.
#[tokio::test]
async fn moving_to_another_account_keeps_a_case_held_through_the_old_one() {
    with_db(|tx| {
        let one = Proof::of(&bytes(PLAYER1));
        for ember_id in ["first", "second"] {
            player(tx, ember_id, None);
            prove(tx, SteamKey::FIXTURES, ember_id, &one, MADE_AT)?;
        }
        let ban = open(tx, &case(Kind::Ban, "first", None), "moderator1", MADE_AT)?;
        let barred = |ember_id| {
            standing(tx, ember_id, MADE_AT).map(|held| held.barred.map(|case| case.case))
        };
        assert_eq!(barred("second")?, Some(ban));
        let two = Proof::of(&bytes(PLAYER2));
        prove(tx, SteamKey::FIXTURES, "second", &two, MADE_AT)?;
        assert_eq!(barred("second")?, Some(ban));
        Ok(())
    })
    .await;
}

/// A proof keeps the account it names, the latest for each Ember ID; a Steam
/// account may be several Ember IDs'. The door reads it until it lapses, the
/// cases after that too.
#[tokio::test]
async fn a_proof_keeps_the_latest_account_and_lapses_at_its_expiry() {
    with_db(|tx| {
        player(tx, "first", None);
        player(tx, "second", None);
        let one = Proof::of(&bytes(PLAYER1));
        let two = Proof::of(&bytes(PLAYER2));
        let account = prove(tx, SteamKey::FIXTURES, "first", &one, MADE_AT)?;
        assert_eq!(account.steam_id, player_account(1).to_string());
        assert_eq!(account.expires_at, EXPIRES_AT);
        prove(tx, SteamKey::FIXTURES, "second", &one, MADE_AT)?;
        prove(tx, SteamKey::FIXTURES, "first", &two, MADE_AT + 1)?;
        assert_eq!(
            account_of(tx, "first")?,
            Some(player_account(2).to_string())
        );
        assert_eq!(
            account_of(tx, "second")?,
            Some(player_account(1).to_string())
        );
        assert!(proved(tx, "first", Game::Usf4, EXPIRES_AT - 1)?);
        assert!(!proved(tx, "first", Game::Usf4, EXPIRES_AT)?);
        assert_eq!(
            account_of(tx, "first")?,
            Some(player_account(2).to_string())
        );
        assert_eq!(account_of(tx, "third")?, None);
        Ok(())
    })
    .await;
}

/// A refused ticket says only that, and keeps nothing.
#[tokio::test]
async fn a_refused_proof_keeps_nothing_and_says_only_that() {
    with_db(|tx| {
        player(tx, "first", None);
        for proof in [
            Proof::of(&bytes(OTHER_APP)),
            Proof::of(&bytes(PLAYER1)[..10]),
            Proof {
                ticket: "not base64".into(),
            },
        ] {
            let refused = prove(tx, SteamKey::FIXTURES, "first", &proof, MADE_AT).unwrap_err();
            assert_eq!(refused.details["reason"], TICKET_REFUSED);
            assert_eq!(refused.details.len(), 1);
        }
        let lapsed = Proof::of(&bytes(PLAYER1));
        assert!(prove(tx, SteamKey::FIXTURES, "first", &lapsed, NOW).is_err());
        assert_eq!(account_of(tx, "first")?, None);
        Ok(())
    })
    .await;
}

/// A real ticket from the game, checked with Steam's key. Run where one is
/// kept, never in the repository:
/// `EMBER_STEAM_TICKET_FILE=<hex file> cargo test -p ember-bridge real_ticket -- --ignored`.
/// It is checked as of when Steam made it, since it lapses after 21 days;
/// nothing of it is printed.
#[test]
#[ignore = "needs a real ticket in EMBER_STEAM_TICKET_FILE"]
fn a_real_ticket_verifies_with_steams_key() {
    let path = std::env::var("EMBER_STEAM_TICKET_FILE").expect("EMBER_STEAM_TICKET_FILE");
    let ticket = bytes(&std::fs::read_to_string(path).expect("a hex file"));
    let made_at = read(&ticket)
        .map(|read| read.ownership.made_at)
        .map_err(|refused| format!("{refused:?}"));
    let made_at = made_at.expect("the layout of STEAM_PROOF.md");
    let accepted = accept(&ticket, SteamKey::STEAM, made_at).map(|ownership| ownership.app);
    assert_eq!(accepted, Ok(Game::Usf4.info().steam_app));
    let mut flipped = ticket.clone();
    let last = flipped.len() - 1;
    flipped[last] ^= 1;
    assert_eq!(
        accept(&flipped, SteamKey::STEAM, made_at),
        Err(Refused::Unsigned)
    );
}
