use ember_protocol::{
    api::ErrorCode,
    moderation::{ALREADY_LIFTED, CONDUCT_VERSION, Kind, OpenCase, ReasonCode},
};
use rusqlite::{Transaction, params};

use super::{
    Door, Moderator, accept_conduct, acknowledge, admit, carry, file, lift, open, standing,
};
use crate::{Db, config::PublicDoor, error::ApiFailure};

/// Account number 1's Steam ID, and number 2's.
const STEAM: &str = "76561197960265729";
const OTHER_STEAM: &str = "76561197960265730";

/// 2033, well after every Discord account below was made.
pub(crate) const NOW: u64 = 2_000_000_000;
const DAY: u64 = 24 * 3600;
/// A Discord account made in 2016.
pub(super) const OLD_DISCORD: &str = "175928847299117063";

pub(crate) async fn with_db(
    work: impl FnOnce(&Transaction<'_>) -> crate::error::Result<()> + Send + 'static,
) {
    let db = Db::open(std::path::Path::new(":memory:")).unwrap();
    db.write(work).await.unwrap();
}

pub(crate) fn player(tx: &Transaction<'_>, ember_id: &str, discord: Option<&str>) {
    tx.execute(
        "INSERT INTO identities (ember_id, public_key, created_at) VALUES (?1, ?1, 0)",
        [ember_id],
    )
    .unwrap();
    if let Some(user_id) = discord {
        link(tx, ember_id, user_id);
    }
}

/// `ember_id` proved Steam account `steam_id`, until `expires_at`, as
/// `steam::prove` keeps it once the ticket is checked.
fn prove_steam(tx: &Transaction<'_>, ember_id: &str, steam_id: &str, expires_at: u64) {
    tx.execute(
        "INSERT INTO steam_accounts (ember_id, steam_id, app, proven_at, expires_at)
         VALUES (?1, ?2, 45760, ?3, ?4)
         ON CONFLICT (ember_id) DO UPDATE SET steam_id = excluded.steam_id,
             expires_at = excluded.expires_at",
        params![ember_id, steam_id, NOW, expires_at],
    )
    .unwrap();
}

fn link(tx: &Transaction<'_>, ember_id: &str, user_id: &str) {
    tx.execute(
        "INSERT INTO discord_accounts (user_id, ember_id, username, connected_at)
         VALUES (?1, ?2, 'player', 0)",
        params![user_id, ember_id],
    )
    .unwrap();
}

pub(crate) fn case(kind: Kind, ember_id: &str, duration_secs: Option<u64>) -> OpenCase {
    OpenCase {
        kind,
        ember_id: ember_id.to_owned(),
        reason_code: ReasonCode::Hate,
        reason: format!("{} for a hateful room name", kind.as_str()),
        note: None,
        room_id: None,
        duration_secs,
    }
}

pub(super) fn opened(
    tx: &Transaction<'_>,
    kind: Kind,
    ember_id: &str,
    duration_secs: Option<u64>,
) -> u64 {
    open(tx, &case(kind, ember_id, duration_secs), "moderator1", NOW).unwrap()
}

/// A moderator with no case of their own.
pub(super) fn moderator() -> Moderator {
    Moderator {
        ember_id: "moderator2".into(),
        discord: "175928847299117002".into(),
    }
}

fn reason(failure: ApiFailure) -> String {
    failure.details["reason"].as_str().unwrap().to_owned()
}

/// A case opened on a player follows their Discord account to a new Ember
/// ID, which can read a warning that came with it as often as the first.
#[tokio::test]
async fn a_case_follows_the_discord_account_to_a_new_ember_id() {
    with_db(|tx| {
        player(tx, "first", Some(OLD_DISCORD));
        let number = opened(tx, Kind::Ban, "first", None);
        let warning = opened(tx, Kind::Warning, "first", None);
        tx.execute("DELETE FROM discord_accounts", [])?;
        player(tx, "second", Some(OLD_DISCORD));
        let barred = standing(tx, "second", NOW)?.barred.unwrap();
        assert_eq!(
            (barred.case, barred.kind, barred.until),
            (number, Kind::Ban, None)
        );
        // The first Ember ID keeps it too, without the Discord account.
        assert_eq!(standing(tx, "first", NOW)?.barred.unwrap().case, number);
        acknowledge(tx, "second", warning, NOW)?;
        acknowledge(tx, "second", warning, NOW + 1)?;
        assert!(standing(tx, "first", NOW)?.warning.is_none());
        Ok(())
    })
    .await;
}

/// A case in force when its player connects a Discord account lands on the
/// account too, and follows it to another Ember ID; one that had ended does
/// not. An Ember ID that takes on a sanctioned account keeps the case after
/// the account leaves it.
#[tokio::test]
async fn a_case_in_force_lands_on_a_discord_account_connected_later() {
    with_db(|tx| {
        player(tx, "first", None);
        let ban = opened(tx, Kind::Ban, "first", None);
        let ended = opened(tx, Kind::Timeout, "first", Some(60));
        let later = NOW + 61;
        link(tx, "first", OLD_DISCORD);
        carry(tx, "first", later)?;
        carry(tx, "first", later)?;
        tx.execute("DELETE FROM discord_accounts", [])?;
        player(tx, "second", Some(OLD_DISCORD));
        assert_eq!(standing(tx, "second", later)?.barred.unwrap().case, ban);
        let cases: Vec<u64> = file(tx, "second", None, later)?
            .cases
            .iter()
            .map(|case| case.case)
            .collect();
        assert_eq!(cases, [ban]);
        assert!(!cases.contains(&ended));

        carry(tx, "second", later)?;
        tx.execute("DELETE FROM discord_accounts", [])?;
        assert_eq!(standing(tx, "second", later)?.barred.unwrap().case, ban);
        // Someone the case never touched stays clear.
        player(tx, "third", Some("175928847299117064"));
        carry(tx, "third", later)?;
        assert_eq!(standing(tx, "third", later)?, Default::default());
        Ok(())
    })
    .await;
}

/// A ban keeps a player out before a timeout that ends later; between
/// mutes, the one that ends last holds.
#[tokio::test]
async fn a_ban_outranks_a_longer_timeout() {
    with_db(|tx| {
        player(tx, "first", None);
        opened(tx, Kind::Timeout, "first", Some(365 * DAY));
        let ban = opened(tx, Kind::Ban, "first", Some(DAY));
        opened(tx, Kind::Mute, "first", Some(DAY));
        let longer = opened(tx, Kind::Mute, "first", Some(2 * DAY));
        let held = standing(tx, "first", NOW)?;
        assert_eq!(held.barred.unwrap().case, ban);
        assert_eq!(held.muted.unwrap().case, longer);
        Ok(())
    })
    .await;
}

/// A case that ran out or was lifted is no longer in force; lifting it
/// again says who lifted it first, and when.
#[tokio::test]
async fn expired_and_lifted_cases_are_out_of_force() {
    with_db(|tx| {
        player(tx, "first", None);
        opened(tx, Kind::Timeout, "first", Some(60));
        let mute = opened(tx, Kind::Mute, "first", Some(DAY));
        assert!(standing(tx, "first", NOW + 59)?.barred.is_some());
        assert!(standing(tx, "first", NOW + 60)?.barred.is_none());
        lift(
            tx,
            mute,
            &moderator(),
            "Opened on the wrong player.",
            NOW + 1,
        )?;
        let again = lift(tx, mute, &moderator(), "Again.", NOW + 2).unwrap_err();
        assert_eq!(again.code, ErrorCode::StaleRevision);
        assert_eq!(again.details["reason"], ALREADY_LIFTED);
        assert_eq!(again.details["by"], moderator().discord);
        assert_eq!(again.details["at"], NOW + 1);
        // The lifted mute is gone, and the timeout ran out at NOW + 60.
        assert_eq!(standing(tx, "first", NOW + 60)?, Default::default());
        assert_eq!(
            lift(tx, mute + 1, &moderator(), "No such case.", NOW)
                .unwrap_err()
                .code,
            ErrorCode::NotFound
        );
        Ok(())
    })
    .await;
}

/// A warning holds until its player reads it; reading it twice answers the
/// same, and only a warning of theirs can be read.
#[tokio::test]
async fn a_warning_holds_until_acknowledged() {
    with_db(|tx| {
        player(tx, "first", None);
        player(tx, "second", None);
        let warning = opened(tx, Kind::Warning, "first", None);
        let mute = opened(tx, Kind::Mute, "first", Some(DAY));
        assert_eq!(standing(tx, "first", NOW)?.warning.unwrap().case, warning);
        let not_found = |failure: ApiFailure| failure.code == ErrorCode::NotFound;
        assert!(not_found(
            acknowledge(tx, "second", warning, NOW).unwrap_err()
        ));
        assert!(not_found(acknowledge(tx, "first", mute, NOW).unwrap_err()));
        acknowledge(tx, "first", warning, NOW)?;
        acknowledge(tx, "first", warning, NOW + 1)?;
        let held = standing(tx, "first", NOW)?;
        assert!(held.warning.is_none());
        assert_eq!(held.muted.unwrap().case, mute);
        Ok(())
    })
    .await;
}

/// Only the current code of conduct can be accepted.
#[tokio::test]
async fn only_the_current_code_of_conduct_is_accepted() {
    with_db(|tx| {
        player(tx, "first", None);
        let refused = accept_conduct(tx, "first", CONDUCT_VERSION + 1, NOW).unwrap_err();
        assert_eq!(refused.code, ErrorCode::InvalidRequest);
        assert_eq!(refused.details["version"], CONDUCT_VERSION);
        assert_eq!(standing(tx, "first", NOW)?.conduct, None);
        accept_conduct(tx, "first", CONDUCT_VERSION, NOW)?;
        accept_conduct(tx, "first", CONDUCT_VERSION, NOW + 1)?;
        assert!(standing(tx, "first", NOW)?.conduct_accepted());
        Ok(())
    })
    .await;
}

/// The door asks for the code of conduct, then a Discord account old
/// enough where the bridge connects Discord, then reads the cases: a mute
/// keeps a player from opening a room but not from joining one. A door that
/// checks nothing lets everyone in.
#[tokio::test]
async fn the_door_asks_in_order() {
    with_db(|tx| {
        player(tx, "first", None);
        admit(tx, "first", Door::Create, None, NOW)?;
        let week = Some(PublicDoor {
            discord_min_age_days: Some(7),
            steam: false,
        });
        let refused = |door| reason(admit(tx, "first", door, week, NOW).unwrap_err());
        assert_eq!(refused(Door::Join), "conduct_required");
        accept_conduct(tx, "first", CONDUCT_VERSION, NOW)?;
        assert_eq!(refused(Door::Join), "discord_required");
        // A bridge that connects no Discord account asks for none.
        let no_discord = Some(PublicDoor {
            discord_min_age_days: None,
            steam: false,
        });
        admit(tx, "first", Door::Create, no_discord, NOW)?;
        // Made a day ago: a snowflake's time is its top bits, in ms since 2015.
        let new_discord = (((NOW - DAY) * 1000 - 1_420_070_400_000) << 22).to_string();
        link(tx, "first", &new_discord);
        let too_new = admit(tx, "first", Door::Join, week, NOW).unwrap_err();
        assert_eq!(too_new.details["allowed_at"], NOW + 6 * DAY);
        assert_eq!(reason(too_new), "discord_too_new");
        tx.execute("DELETE FROM discord_accounts", [])?;
        link(tx, "first", OLD_DISCORD);
        admit(tx, "first", Door::Create, week, NOW)?;
        let mute = opened(tx, Kind::Mute, "first", Some(DAY));
        admit(tx, "first", Door::Join, week, NOW)?;
        let muted = admit(tx, "first", Door::Create, week, NOW).unwrap_err();
        assert_eq!(muted.details["case"], mute);
        assert_eq!(muted.details["until"], NOW + DAY);
        assert_eq!(reason(muted), "sanctioned");
        opened(tx, Kind::Warning, "first", None);
        assert_eq!(refused(Door::Join), "warning_pending");
        Ok(())
    })
    .await;
}

/// A case keeps to its kind's duration rules, on a player the bridge knows.
#[tokio::test]
async fn a_case_keeps_to_its_kind() {
    with_db(|tx| {
        player(tx, "first", None);
        let refused = |case: OpenCase| open(tx, &case, "moderator1", NOW).unwrap_err().code;
        assert_eq!(
            refused(case(Kind::Warning, "first", Some(DAY))),
            ErrorCode::InvalidRequest
        );
        assert_eq!(
            refused(case(Kind::Mute, "first", None)),
            ErrorCode::InvalidRequest
        );
        assert_eq!(
            refused(case(Kind::Timeout, "first", Some(59))),
            ErrorCode::InvalidRequest
        );
        assert_eq!(
            refused(case(Kind::Ban, "nobody", None)),
            ErrorCode::NotFound
        );
        Ok(())
    })
    .await;
}

/// A moderator lifts no case held by their Ember ID or by the Discord
/// account connected to it, whichever Ember ID the case was opened on.
#[tokio::test]
async fn a_moderator_lifts_no_case_of_their_own() {
    with_db(|tx| {
        player(tx, "first", Some(OLD_DISCORD));
        let ban = opened(tx, Kind::Ban, "first", None);
        tx.execute("DELETE FROM discord_accounts", [])?;
        player(tx, "second", Some(OLD_DISCORD));
        for ember_id in ["first", "second"] {
            let own = Moderator {
                ember_id: ember_id.into(),
                discord: OLD_DISCORD.into(),
            };
            let refused = lift(tx, ban, &own, "My own ban.", NOW).unwrap_err();
            assert_eq!(refused.code, ErrorCode::Forbidden, "{ember_id}");
        }
        assert_eq!(standing(tx, "first", NOW)?.barred.unwrap().case, ban);
        lift(tx, ban, &moderator(), "Opened on the wrong player.", NOW)?;
        assert!(standing(tx, "first", NOW)?.barred.is_none());
        Ok(())
    })
    .await;
}

/// The four doors of STEAM_PROOF.md's table, each with a player holding no
/// account, a Steam proof in force, one that lapsed, a Discord account old
/// enough and one too new.
#[tokio::test]
async fn each_door_takes_its_own_accounts() {
    with_db(|tx| {
        // Made a day before NOW, and long before.
        let new_discord = (((NOW - DAY) * 1000 - 1_420_070_400_000) << 22).to_string();
        let players = [
            ("none", None, None),
            ("steam", None, Some(NOW + 1)),
            ("lapsed", None, Some(NOW)),
            ("discord", Some(OLD_DISCORD), None),
            ("new", Some(new_discord.as_str()), None),
        ];
        for (number, (ember_id, discord, steam)) in players.into_iter().enumerate() {
            player(tx, ember_id, discord);
            accept_conduct(tx, ember_id, CONDUCT_VERSION, NOW)?;
            if let Some(expires_at) = steam {
                prove_steam(
                    tx,
                    ember_id,
                    &(76_561_197_960_265_729_u64 + number as u64).to_string(),
                    expires_at,
                );
            }
        }
        // What each door answers each player, in the order above: "" lets in.
        let doors = [
            (
                Some(7),
                true,
                [
                    "account_required",
                    "",
                    "account_required",
                    "",
                    "discord_too_new",
                ],
            ),
            (
                Some(7),
                false,
                [
                    "discord_required",
                    "discord_required",
                    "discord_required",
                    "",
                    "discord_too_new",
                ],
            ),
            (
                None,
                true,
                [
                    "steam_required",
                    "",
                    "steam_required",
                    "steam_required",
                    "steam_required",
                ],
            ),
            (None, false, ["", "", "", "", ""]),
        ];
        for (discord_min_age_days, steam, answers) in doors {
            let door = Some(PublicDoor {
                discord_min_age_days,
                steam,
            });
            for ((ember_id, _, _), answer) in players.iter().zip(answers) {
                let answered = match admit(tx, ember_id, Door::Join, door, NOW) {
                    Ok(()) => String::new(),
                    Err(refused) => reason(refused),
                };
                assert_eq!(answered, answer, "{ember_id} at {door:?}");
            }
        }
        Ok(())
    })
    .await;
}

/// A case on one Ember ID holds another that proves the same Steam account,
/// through the account alone, and still after that proof lapses.
#[tokio::test]
async fn a_case_follows_the_steam_account_to_a_new_ember_id() {
    with_db(|tx| {
        player(tx, "first", None);
        prove_steam(tx, "first", STEAM, NOW + DAY);
        let ban = opened(tx, Kind::Ban, "first", None);
        player(tx, "second", None);
        assert_eq!(standing(tx, "second", NOW)?, Default::default());
        prove_steam(tx, "second", STEAM, NOW + DAY);
        assert_eq!(standing(tx, "second", NOW)?.barred.unwrap().case, ban);
        assert_eq!(
            standing(tx, "second", NOW + 2 * DAY)?.barred.unwrap().case,
            ban
        );
        let week = Some(PublicDoor {
            discord_min_age_days: Some(7),
            steam: true,
        });
        let refused = admit(tx, "second", Door::Join, week, NOW).unwrap_err();
        assert_eq!(refused.details["reason"], "conduct_required");
        accept_conduct(tx, "second", CONDUCT_VERSION, NOW)?;
        let refused = admit(tx, "second", Door::Join, week, NOW).unwrap_err();
        assert_eq!(refused.details["case"], ban);
        assert_eq!(reason(refused), "sanctioned");
        // Another Steam account is clear of it.
        player(tx, "third", None);
        prove_steam(tx, "third", OTHER_STEAM, NOW + DAY);
        assert_eq!(standing(tx, "third", NOW)?, Default::default());
        Ok(())
    })
    .await;
}

/// No moderator lifts a case held by the Steam account they proved, opened
/// on another Ember ID.
#[tokio::test]
async fn a_moderator_lifts_no_case_on_their_steam_account() {
    with_db(|tx| {
        player(tx, "first", None);
        prove_steam(tx, "first", STEAM, NOW + DAY);
        let ban = opened(tx, Kind::Ban, "first", None);
        player(tx, "moderator", Some("175928847299117002"));
        prove_steam(tx, "moderator", STEAM, NOW);
        let own = Moderator {
            ember_id: "moderator".into(),
            discord: "175928847299117002".into(),
        };
        let refused = lift(tx, ban, &own, "My own ban.", NOW).unwrap_err();
        assert_eq!(refused.code, ErrorCode::Forbidden);
        assert_eq!(refused.details["reason"], "own_case");
        lift(tx, ban, &moderator(), "Opened on the wrong player.", NOW)?;
        Ok(())
    })
    .await;
}
