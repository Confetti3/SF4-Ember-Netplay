use ember_protocol::{
    api::ErrorCode,
    moderation::{Kind, ReasonCode},
    moderation_people::NOT_TOGETHER,
    rooms::MAX_SILENCED,
};
use rusqlite::{Transaction, params};

use super::{
    admissions::{self, KEPT_SECS},
    lift, open,
    people::{ember_of, person, search},
    reports::{self, OPEN_SECS, OWN_REPORTS, TOGETHER_SECS},
    tests::{STEAM, moderator, opened, prove_steam},
};
use crate::fixtures::{NOW, OLD_DISCORD, case, player, with_db};

const ROOM: &str = "0123456789abcdef0123456789abcdef";
const OTHER_ROOM: &str = "fedcba9876543210fedcba9876543210";
const SECOND_DISCORD: &str = "175928847299117064";

/// The card `user_id` shows, under `name`.
fn card(tx: &Transaction<'_>, user_id: &str, name: &str) {
    tx.execute(
        "INSERT INTO player_cards (discord_user_id, name, since, updated_at) VALUES (?1, ?2, 0, 0)",
        params![user_id, name],
    )
    .unwrap();
}

fn found(tx: &Transaction<'_>, query: &str) -> Vec<String> {
    search(tx, query, NOW)
        .unwrap()
        .into_iter()
        .map(|person| person.ember_id)
        .collect()
}

/// A moderator finds a player by Ember ID, by Discord user ID and by the
/// start of their card name or Discord username, in any case; the signs a
/// search pattern would read are letters here.
#[tokio::test]
async fn a_player_is_found_by_id_or_the_start_of_a_name() {
    with_db(|tx| {
        player(tx, "first", Some(OLD_DISCORD));
        player(tx, "second", Some(SECOND_DISCORD));
        player(tx, "third", None);
        card(tx, OLD_DISCORD, "Player 100%");
        card(tx, SECOND_DISCORD, "player_two");
        assert_eq!(found(tx, "first"), ["first"]);
        assert_eq!(found(tx, "third"), ["third"]);
        assert_eq!(found(tx, OLD_DISCORD), ["first"]);
        assert_eq!(found(tx, "PLAYER"), ["first", "second"]);
        assert_eq!(found(tx, " player_ "), ["second"]);
        assert_eq!(found(tx, "Player 100%"), ["first"]);
        assert_eq!(found(tx, "100"), Vec::<String>::new());
        // Every test account's Discord username is `player`.
        assert_eq!(found(tx, "pl"), ["first", "second"]);
        for refused in ["", " p ", &"p".repeat(65)] {
            assert_eq!(
                search(tx, refused, NOW).unwrap_err().code,
                ErrorCode::InvalidRequest
            );
        }

        let first = person(tx, "first", NOW)?;
        assert_eq!(first.name.as_deref(), Some("Player 100%"));
        assert_eq!(first.discord.as_deref(), Some(OLD_DISCORD));
        assert_eq!(first.discord_name.as_deref(), Some("player"));
        assert!(!first.in_force);
        opened(tx, Kind::Mute, "first", Some(60));
        assert!(person(tx, "first", NOW)?.in_force);
        assert!(!person(tx, "first", NOW + 60)?.in_force);
        let third = person(tx, "third", NOW)?;
        assert_eq!(
            (third.name, third.discord, third.discord_name),
            (None, None, None)
        );
        assert_eq!(ember_of(tx, SECOND_DISCORD)?.as_deref(), Some("second"));
        assert_eq!(ember_of(tx, "1")?, None);
        Ok(())
    })
    .await;
}

/// A room's admissions list each player once, the latest first, for seven
/// days; two players were together when the room admitted both since then.
#[tokio::test]
async fn a_room_lists_who_it_admitted_for_a_week() {
    with_db(|tx| {
        for ember_id in ["first", "second", "third"] {
            player(tx, ember_id, None);
        }
        admissions::record(tx, ROOM, "first", NOW)?;
        admissions::record(tx, ROOM, "second", NOW + 10)?;
        admissions::record(tx, OTHER_ROOM, "third", NOW + 20)?;
        admissions::record(tx, ROOM, "first", NOW + 30)?;
        let listed: Vec<(String, u64)> = admissions::admitted(tx, ROOM, NOW + 30)?
            .into_iter()
            .map(|admitted| (admitted.player.ember_id, admitted.admitted_at))
            .collect();
        assert_eq!(
            listed,
            [
                ("first".to_owned(), NOW + 30),
                ("second".to_owned(), NOW + 10)
            ]
        );

        assert!(admissions::together(tx, ROOM, ("first", "second"), NOW)?);
        assert!(!admissions::together(
            tx,
            ROOM,
            ("first", "second"),
            NOW + 10
        )?);
        assert!(!admissions::together(tx, ROOM, ("first", "third"), 0)?);
        assert!(!admissions::together(
            tx,
            OTHER_ROOM,
            ("first", "second"),
            0
        )?);
        assert!(!admissions::together(tx, ROOM, ("first", "first"), 0)?);

        // The next admission after a week takes the old ones away.
        assert_eq!(
            admissions::admitted(tx, ROOM, NOW + 10 + KEPT_SECS)?.len(),
            1
        );
        admissions::record(tx, OTHER_ROOM, "third", NOW + 30 + KEPT_SECS)?;
        let kept: u32 =
            tx.query_row("SELECT COUNT(*) FROM room_admissions", [], |row| row.get(0))?;
        assert_eq!(kept, 1);
        Ok(())
    })
    .await;
}

/// A report names another player the room admitted with the reporter in the
/// last two hours, once per room; the queue counts reporters and reasons.
#[tokio::test]
async fn a_report_names_a_player_the_room_admitted_with_the_reporter() {
    with_db(|tx| {
        for ember_id in ["first", "second", "third", "fourth"] {
            player(tx, ember_id, None);
            admissions::record(tx, ROOM, ember_id, NOW)?;
        }
        admissions::record(tx, OTHER_ROOM, "first", NOW)?;
        admissions::record(tx, OTHER_ROOM, "second", NOW)?;
        let at = NOW + 60;
        let refused = reports::file(tx, "first", "first", ROOM, ReasonCode::Spam, at).unwrap_err();
        assert_eq!(refused.code, ErrorCode::InvalidRequest);
        // The fourth player was never in the other room, and the room's last admissions lapse.
        for (room, when) in [(OTHER_ROOM, at), (ROOM, NOW + TOGETHER_SECS)] {
            let refused =
                reports::file(tx, "first", "fourth", room, ReasonCode::Spam, when).unwrap_err();
            assert_eq!(refused.code, ErrorCode::Forbidden);
            assert_eq!(refused.details["reason"], NOT_TOGETHER);
        }
        assert!(reports::queue(tx, at)?.is_empty());

        reports::file(tx, "first", "second", ROOM, ReasonCode::Hate, at)?;
        reports::file(tx, "first", "second", ROOM, ReasonCode::Spam, at + 1)?;
        reports::file(tx, "first", "second", OTHER_ROOM, ReasonCode::Hate, at + 2)?;
        reports::file(tx, "third", "second", ROOM, ReasonCode::Harassment, at + 3)?;
        reports::file(tx, "second", "fourth", ROOM, ReasonCode::Cheating, at + 4)?;
        let queue = reports::queue(tx, at + 4)?;
        assert_eq!(queue.len(), 2);
        let most = &queue[0];
        assert_eq!(most.player.ember_id, "second");
        assert_eq!(
            (most.reporters, most.reports, most.latest_at),
            (2, 3, at + 3)
        );
        assert_eq!(most.room_id, ROOM);
        let reasons: Vec<(ReasonCode, u32)> = most
            .reasons
            .iter()
            .map(|reason| (reason.reason_code, reason.count))
            .collect();
        assert_eq!(
            reasons,
            [(ReasonCode::Hate, 2), (ReasonCode::Harassment, 1)]
        );
        assert_eq!(queue[1].player.ember_id, "fourth");
        Ok(())
    })
    .await;
}

/// A report is open until a moderator sets it aside or opens a case on its
/// player after it, or two weeks pass; a case from before the report, even
/// lifted, leaves it open.
#[tokio::test]
async fn a_report_is_open_until_answered() {
    with_db(|tx| {
        for ember_id in ["first", "second", "third"] {
            player(tx, ember_id, None);
            admissions::record(tx, ROOM, ember_id, NOW)?;
        }
        let earlier = opened(tx, Kind::Warning, "second", None);
        lift(tx, earlier, &moderator(), "Opened on the wrong player.", NOW)?;
        let at = NOW + 60;
        reports::file(tx, "first", "second", ROOM, ReasonCode::Hate, at)?;
        reports::file(tx, "first", "third", ROOM, ReasonCode::Spam, at)?;
        let queued = |tx: &Transaction<'_>, when: u64| -> Vec<String> {
            reports::queue(tx, when)
                .unwrap()
                .into_iter()
                .map(|reported| reported.player.ember_id)
                .collect()
        };
        assert_eq!(queued(tx, at), ["second", "third"]);
        assert_eq!(queued(tx, at + OPEN_SECS - 1), ["second", "third"]);
        assert!(queued(tx, at + OPEN_SECS).is_empty());

        // Setting aside needs a reason and an open report; it is audited.
        let unknown = reports::dismiss(tx, "first", &moderator(), "Nothing in it.", at).unwrap_err();
        assert_eq!(unknown.code, ErrorCode::NotFound);
        assert!(reports::dismiss(tx, "third", &moderator(), " ", at).is_err());
        reports::dismiss(tx, "third", &moderator(), "A misclick, they said.", at + 1)?;
        assert_eq!(queued(tx, at + 1), ["second"]);
        let again = reports::dismiss(tx, "third", &moderator(), "A misclick, they said.", at + 2);
        assert_eq!(again.unwrap_err().code, ErrorCode::NotFound);
        let audited: (String, String, String) = tx.query_row(
            "SELECT actor_id, target, reason FROM audit_entries WHERE action = 'moderation.dismiss_reports'",
            [],
            |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?)),
        )?;
        assert_eq!(
            audited,
            (moderator().discord, "third".into(), "A misclick, they said.".into())
        );
        // The same reporter can report them again in another room, not in this one.
        reports::file(tx, "first", "third", ROOM, ReasonCode::Spam, at + 3)?;
        assert_eq!(queued(tx, at + 3), ["second"]);

        // A case opened after the report answers it.
        open(tx, &case(Kind::Mute, "second", Some(60)), "moderator1", at + 4)?;
        assert!(queued(tx, at + 4).is_empty());

        // No moderator sets aside reports of themselves: of their own Ember
        // ID, or of the Ember ID their Discord account is on.
        let own = moderator();
        player(tx, &own.ember_id, None);
        player(tx, "another", Some(own.discord.as_str()));
        for reported in [own.ember_id.as_str(), "another"] {
            admissions::record(tx, ROOM, reported, at)?;
            reports::file(tx, "first", reported, ROOM, ReasonCode::Spam, at + 5)?;
            let refused = reports::dismiss(tx, reported, &own, "Nothing in it.", at + 6).unwrap_err();
            assert_eq!(refused.code, ErrorCode::Forbidden);
            assert_eq!(refused.details["reason"], OWN_REPORTS);
        }
        assert_eq!(queued(tx, at + 6).len(), 2);
        Ok(())
    })
    .await;
}

/// The room `room_id` as the bridge keeps one, open or closed at `closed_at`.
fn room(tx: &Transaction<'_>, room_id: &str, closed_at: Option<u64>) {
    tx.execute(
        "INSERT INTO rooms (room_id, name, capacity, build_id, creator_ember_id, created_at, closed_at)
         VALUES (?1, 'Friendly matches', 4, 'build', 'first', 0, ?2)",
        params![room_id, closed_at],
    )
    .unwrap();
}

/// A room's silenced are the players it admitted with a mute, timeout or ban
/// in force: not a warning, not a case run out or lifted, and nobody of a
/// closed room. A case holds a player through an account as well as the
/// Ember ID it was opened on.
#[tokio::test]
async fn the_silenced_of_a_room_are_its_admitted_players_a_case_silences() {
    with_db(|tx| {
        for ember_id in ["first", "second", "third", "fourth", "fifth", "sixth"] {
            player(tx, ember_id, None);
        }
        const CLOSED_ROOM: &str = "00000000000000000000000000000001";
        room(tx, ROOM, None);
        room(tx, OTHER_ROOM, None);
        room(tx, CLOSED_ROOM, Some(NOW));
        for (room_id, ember_id) in [
            (ROOM, "first"),
            (ROOM, "second"),
            (ROOM, "third"),
            (ROOM, "fourth"),
            (ROOM, "sixth"),
            (OTHER_ROOM, "second"),
            (OTHER_ROOM, "fifth"),
            (CLOSED_ROOM, "first"),
        ] {
            admissions::record(tx, room_id, ember_id, NOW)?;
        }
        assert!(admissions::silenced(tx, NOW)?.is_empty());

        let mute = opened(tx, Kind::Mute, "first", Some(60));
        opened(tx, Kind::Timeout, "second", Some(60));
        opened(tx, Kind::Ban, "third", None);
        opened(tx, Kind::Warning, "fourth", None);
        let silenced = admissions::silenced(tx, NOW)?;
        assert_eq!(silenced.len(), 2, "{silenced:?}");
        assert_eq!(silenced[ROOM], ["first", "second", "third"]);
        assert_eq!(silenced[OTHER_ROOM], ["second"]);

        lift(tx, mute, &moderator(), "Wrong player.", NOW + 1)?;
        assert_eq!(
            admissions::silenced(tx, NOW + 2)?[ROOM],
            ["second", "third"]
        );
        // The timeout ends exactly at its end, in both rooms; the ban has none.
        assert_eq!(admissions::silenced(tx, NOW + 59)?.len(), 2);
        let after = admissions::silenced(tx, NOW + 60)?;
        assert_eq!(after.len(), 1, "{after:?}");
        assert_eq!(after[ROOM], ["third"]);

        // A mute opened on one Ember ID silences another that proved the
        // same Steam account.
        prove_steam(tx, "fifth", STEAM, NOW + 3600);
        opened(tx, Kind::Mute, "fifth", Some(600));
        prove_steam(tx, "sixth", STEAM, NOW + 3600);
        let through = admissions::silenced(tx, NOW + 60)?;
        assert_eq!(through[ROOM], ["sixth", "third"]);
        assert_eq!(through[OTHER_ROOM], ["fifth"]);
        Ok(())
    })
    .await;
}

/// A room names at most `MAX_SILENCED`, its latest admitted, sorted.
#[tokio::test]
async fn a_rooms_silenced_stop_at_the_most_its_host_takes() {
    with_db(|tx| {
        room(tx, ROOM, None);
        let names: Vec<String> = (0..=MAX_SILENCED).map(|n| format!("p{n:03}")).collect();
        for (n, ember_id) in names.iter().enumerate() {
            player(tx, ember_id, None);
            admissions::record(tx, ROOM, ember_id, NOW + n as u64)?;
            opened(tx, Kind::Mute, ember_id, Some(3600));
        }
        let silenced = admissions::silenced(tx, NOW + MAX_SILENCED as u64)?;
        // The first admitted is the one left out.
        assert_eq!(silenced[ROOM], names[1..]);
        Ok(())
    })
    .await;
}

/// Players seated for hours are together while their room is open and for
/// two hours after it closed, and its admissions stay while it is open. A
/// case names a room the bridge keeps, or one whose players or reports
/// moderation still holds.
#[tokio::test]
async fn players_of_an_open_room_are_together_however_long_ago_they_went_in() {
    with_db(|tx| {
        for ember_id in ["first", "second"] {
            player(tx, ember_id, None);
        }
        room(tx, ROOM, None);
        admissions::record(tx, ROOM, "first", NOW)?;
        let later = NOW + KEPT_SECS + 3600;
        admissions::record(tx, ROOM, "second", later)?;
        let listed = admissions::admitted(tx, ROOM, later)?;
        assert_eq!(listed.len(), 2);
        reports::file(
            tx,
            "second",
            "first",
            ROOM,
            ReasonCode::Harassment,
            later + 60,
        )?;

        tx.execute(
            "UPDATE rooms SET closed_at = ?1 WHERE room_id = ?2",
            params![later, ROOM],
        )?;
        assert!(admissions::together(
            tx,
            ROOM,
            ("first", "second"),
            later - 1
        )?);
        assert!(!admissions::together(tx, ROOM, ("first", "second"), later)?);
        // Closed, its old admissions go with the next one recorded.
        admissions::record(tx, OTHER_ROOM, "second", later + 1)?;
        assert_eq!(admissions::admitted(tx, ROOM, later + 1)?.len(), 1);

        // The room gone from the bridge, a case still names it: by its
        // admissions, then by the report alone. Not a room nobody knows.
        tx.execute("DELETE FROM rooms", [])?;
        let named = |room_id: &str| {
            let mut case = case(Kind::Mute, "first", Some(60));
            case.room_id = Some(room_id.to_owned());
            case
        };
        open(tx, &named(ROOM), "moderator1", later + 2)?;
        tx.execute("DELETE FROM room_admissions", [])?;
        open(tx, &named(ROOM), "moderator1", later + 3)?;
        let unknown = open(tx, &named(&"a".repeat(32)), "moderator1", later + 4).unwrap_err();
        assert_eq!(unknown.code, ErrorCode::InvalidRequest);
        Ok(())
    })
    .await;
}
