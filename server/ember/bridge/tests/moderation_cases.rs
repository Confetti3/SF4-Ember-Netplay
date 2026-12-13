//! Moderation's cases and the trail they leave (docs/design/MODERATION.md):
//! lifting, closing and the moderation log moderators read back.
mod common;

use std::sync::Arc;

use common::{
    Bridge,
    moderation::{
        Audited, Desk, MODERATOR, OTHER_MODERATOR, OTHER_PLAYER, PLAYER, audited, case, member,
        start, start_with,
    },
    public_rooms::{create_room, open_room, ticket},
    supervisor::{BUILD, ENDPOINT, Gate, report},
};
use ember_protocol::moderation::{
    ALREADY_LIFTED, Kind, LOG_PAGE, LOG_PATH, Logged, MAX_DURATION_SECS, MIN_DURATION_SECS,
    ModerationLog, PlayerFile, ROOMS_PATH, STANDING_PATH, close_path, lift_path, player_path,
};
use reqwest::StatusCode;
use serde_json::json;

/// The room's closing, as the bridge recorded it: its reason and note.
async fn closed(bridge: &Bridge, room_id: &str) -> (Option<String>, Option<String>) {
    let room_id = room_id.to_owned();
    bridge
        .state()
        .db
        .read(move |tx| {
            Ok(tx.query_row(
                "SELECT closed_reason, closed_note FROM rooms WHERE room_id = ?1",
                [room_id],
                |row| Ok((row.get(0)?, row.get(1)?)),
            )?)
        })
        .await
        .unwrap()
}

/// The moderation log's page before entry `before`, read by `desk`.
async fn log_page(bridge: &Bridge, desk: &Desk, before: Option<u64>) -> ModerationLog {
    let path = match before {
        Some(before) => format!("{LOG_PATH}?before={before}"),
        None => LOG_PATH.to_owned(),
    };
    let (status, page) = desk.get(bridge, &path).await;
    assert_eq!(status, StatusCode::OK, "{page}");
    serde_json::from_value(page).unwrap()
}

// Opening, lifting and closing each leave one audit row naming the moderator
// by their Discord account, what they acted on and why: a case by its number.
#[tokio::test]
async fn every_moderator_change_is_audited_with_who_and_why() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let room_id = open_room(&bridge, &host, "198.51.100.3", 4).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (_, opened) = desk
        .open_case(&bridge, case("ban", host.id().as_str(), None))
        .await;
    let number = opened["case"].as_u64().unwrap();
    let lifting = json!({ "reason": "Opened on the wrong player" });
    let (status, _) = desk.post(&bridge, &lift_path(number), lifting).await;
    assert_eq!(status, StatusCode::NO_CONTENT);
    let closing = json!({ "reason": "Hateful room name" });
    let (status, _) = desk.post(&bridge, &close_path(&room_id), closing).await;
    assert_eq!(status, StatusCode::NO_CONTENT);

    let row = |action: &str, target: &str, reason: &str| Audited {
        actor_class: "moderator".into(),
        actor_id: MODERATOR.into(),
        action: action.into(),
        target: target.into(),
        reason: Some(reason.into()),
    };
    let target = format!("case:{number}");
    assert_eq!(
        audited(&bridge).await,
        [
            row("moderation.ban", &target, "ban for a hateful room name"),
            row("moderation.lift", &target, "Opened on the wrong player"),
            row("moderation.close_room", &room_id, "Hateful room name"),
        ]
    );
}

// A second lift does not replace the first: it is refused with who lifted
// the case and when, and only the first is recorded.
#[tokio::test]
async fn lifting_a_lifted_case_keeps_the_first_lift() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    member(&bridge, 2, OTHER_MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let other = Desk::on_mod(&bridge, OTHER_MODERATOR).await;
    let (_, opened) = desk
        .open_case(&bridge, case("timeout", host.id().as_str(), Some(3600)))
        .await;
    let number = opened["case"].as_u64().unwrap();
    let first = json!({ "reason": "Apologised" });
    let (status, _) = desk.post(&bridge, &lift_path(number), first).await;
    assert_eq!(status, StatusCode::NO_CONTENT);
    let lifted_at = bridge.clock.now();

    for (lifter, reason) in [(&desk, "Again"), (&other, "Also apologised")] {
        let second = json!({ "reason": reason });
        let (status, refused) = lifter.post(&bridge, &lift_path(number), second).await;
        assert_eq!(status, StatusCode::CONFLICT, "{refused}");
        let details = &refused["error"]["details"];
        assert_eq!(details["reason"], ALREADY_LIFTED);
        assert_eq!(details["by"], MODERATOR);
        assert!(details["at"].as_u64().unwrap() <= lifted_at, "{refused}");
    }
    let (_, file) = desk.get(&bridge, &player_path(host.id().as_str())).await;
    assert_eq!(file["cases"][0]["lifted"]["reason"], "Apologised");
    assert_eq!(file["cases"][0]["lifted"]["by"], MODERATOR);
    let lifts = audited(&bridge).await;
    let lifts: Vec<_> = lifts
        .iter()
        .filter(|row| row.action == "moderation.lift")
        .collect();
    assert_eq!(lifts.len(), 1);
}

// Two moderators lifting one case at the same moment record one lift: the
// one that came second is told the first lifted it.
#[tokio::test]
async fn two_lifts_at_once_record_one() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    member(&bridge, 2, OTHER_MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let other = Desk::on_mod(&bridge, OTHER_MODERATOR).await;
    let (_, opened) = desk
        .open_case(&bridge, case("ban", host.id().as_str(), None))
        .await;
    let path = lift_path(opened["case"].as_u64().unwrap());
    let ((first, first_body), (second, second_body)) = tokio::join!(
        desk.post(&bridge, &path, json!({ "reason": "First" })),
        other.post(&bridge, &path, json!({ "reason": "Second" })),
    );
    let mut statuses = [first, second];
    statuses.sort();
    assert_eq!(statuses, [StatusCode::NO_CONTENT, StatusCode::CONFLICT]);
    let (winner, loser) = if first == StatusCode::NO_CONTENT {
        (MODERATOR, second_body)
    } else {
        (OTHER_MODERATOR, first_body)
    };
    assert_eq!(loser["error"]["details"]["by"], winner);
    let (_, file) = desk.get(&bridge, &player_path(host.id().as_str())).await;
    assert_eq!(file["cases"][0]["lifted"]["by"], winner);
    let lifts = audited(&bridge).await;
    let lifts: Vec<_> = lifts
        .iter()
        .filter(|row| row.action == "moderation.lift")
        .collect();
    assert_eq!(lifts.len(), 1);
    assert_eq!(lifts[0].actor_id, winner);
}

// A room closed twice is closed once: the first close's reason is its note
// and the only audit row.
#[tokio::test]
async fn closing_a_closed_room_writes_one_audit_row() {
    let (bridge, supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let room_id = open_room(&bridge, &host, "198.51.100.3", 4).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    for reason in ["Hateful room name", "Closed again"] {
        let (status, body) = desk
            .post(&bridge, &close_path(&room_id), json!({ "reason": reason }))
            .await;
        assert_eq!(status, StatusCode::NO_CONTENT, "{body}");
    }
    assert_eq!(
        closed(&bridge, &room_id).await,
        (
            Some("closed_by_moderator".into()),
            Some("Hateful room name".into())
        )
    );
    let closes = audited(&bridge).await;
    assert_eq!(closes.len(), 1);
    assert_eq!(closes[0].action, "moderation.close_room");
    assert_eq!(supervisor.lock().unwrap().deleted, [room_id]);
}

// The log is for moderators, read with the desk or the game; anyone else
// reads nothing.
#[tokio::test]
async fn the_moderation_log_is_for_moderators() {
    let (bridge, _supervisor, _guild) = start().await;
    let moderator = member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let signed_out = bridge
        .client
        .get(bridge.url(LOG_PATH))
        .send()
        .await
        .unwrap();
    assert_eq!(signed_out.status(), StatusCode::UNAUTHORIZED);
    let (status, _) = bridge.get(host.token(), LOG_PATH).await;
    assert_eq!(status, StatusCode::FORBIDDEN);
    let (status, _) = Desk::open(&bridge, &host)
        .await
        .get(&bridge, LOG_PATH)
        .await;
    assert_eq!(status, StatusCode::FORBIDDEN);
    let (status, page) = bridge.get(moderator.token(), LOG_PATH).await;
    assert_eq!(status, StatusCode::OK, "{page}");
    assert_eq!(page, json!({ "entries": [] }));
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    for bad in [
        "?before=x",
        "?before=-1",
        "?before=9223372036854775808",
        "?after=1",
    ] {
        let (status, _) = desk.get(&bridge, &format!("{LOG_PATH}{bad}")).await;
        assert_eq!(status, StatusCode::BAD_REQUEST, "{bad}");
    }
}

// The log says who did what to whom, when and why, newest first: a case with
// its kind, player and length, and a room with its name and creator.
#[tokio::test]
async fn the_moderation_log_says_who_did_what_to_whom() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    member(&bridge, 2, OTHER_MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let host_id = host.id().as_str().to_owned();
    let room_id = open_room(&bridge, &host, "198.51.100.3", 4).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let other = Desk::on_mod(&bridge, OTHER_MODERATOR).await;
    let (_, ban) = desk
        .open_case(&bridge, case("ban", &host_id, Some(7 * 86_400)))
        .await;
    let ban = ban["case"].as_u64().unwrap();
    let (_, warning) = desk
        .open_case(&bridge, case("warning", &host_id, None))
        .await;
    let warning = warning["case"].as_u64().unwrap();
    let lifting = json!({ "reason": "Too harsh" });
    let (status, _) = other.post(&bridge, &lift_path(ban), lifting).await;
    assert_eq!(status, StatusCode::NO_CONTENT);
    let closing = json!({ "reason": "Hateful room name" });
    let (status, _) = other.post(&bridge, &close_path(&room_id), closing).await;
    assert_eq!(status, StatusCode::NO_CONTENT);

    let page = log_page(&bridge, &desk, None).await;
    assert_eq!(page.next, None);
    let read: Vec<_> = page
        .entries
        .iter()
        .map(|entry| (entry.by.as_str(), entry.reason.as_str(), entry.what.clone()))
        .collect();
    assert_eq!(
        read,
        [
            (
                OTHER_MODERATOR,
                "Hateful room name",
                Logged::ClosedRoom {
                    room_id: room_id.clone(),
                    name: Some("Friendly matches".into()),
                    creator: Some(host_id.clone()),
                }
            ),
            (
                OTHER_MODERATOR,
                "Too harsh",
                Logged::Lifted {
                    case: ban,
                    kind: Kind::Ban,
                    ember_id: host_id.clone(),
                }
            ),
            (
                MODERATOR,
                "warning for a hateful room name",
                Logged::Opened {
                    case: warning,
                    kind: Kind::Warning,
                    ember_id: host_id.clone(),
                    duration_secs: None,
                }
            ),
            (
                MODERATOR,
                "ban for a hateful room name",
                Logged::Opened {
                    case: ban,
                    kind: Kind::Ban,
                    ember_id: host_id.clone(),
                    duration_secs: Some(7 * 86_400),
                }
            ),
        ]
    );
    let now = bridge.clock.now();
    assert!(
        page.entries
            .iter()
            .all(|entry| entry.at <= now && entry.at + 60 > now)
    );
    assert!(
        page.entries
            .windows(2)
            .all(|pair| pair[0].entry > pair[1].entry)
    );
}

// A log longer than a page is read a page at a time, from the newest, each
// page going on from the one before with nothing left out or repeated.
#[tokio::test]
async fn the_moderation_log_is_read_a_page_at_a_time() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    member(&bridge, 2, OTHER_MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let other = Desk::on_mod(&bridge, OTHER_MODERATOR).await;
    // Each moderator makes up to 30 changes in ten minutes.
    let mut cases = Vec::new();
    for at in 0..LOG_PAGE + 2 {
        let by = if at % 2 == 0 { &desk } else { &other };
        let (status, opened) = by
            .open_case(&bridge, case("warning", host.id().as_str(), None))
            .await;
        assert_eq!(status, StatusCode::CREATED, "{opened}");
        cases.push(opened["case"].as_u64().unwrap());
    }
    let first = log_page(&bridge, &desk, None).await;
    assert_eq!(first.entries.len(), LOG_PAGE);
    assert_eq!(first.next, Some(first.entries[LOG_PAGE - 1].entry));
    let second = log_page(&bridge, &desk, first.next).await;
    assert_eq!(second.entries.len(), 2);
    assert_eq!(second.next, None);
    let read: Vec<u64> = first
        .entries
        .iter()
        .chain(&second.entries)
        .map(|entry| match entry.what {
            Logged::Opened { case, .. } => case,
            ref other => panic!("{other:?}"),
        })
        .collect();
    cases.reverse();
    assert_eq!(read, cases);
}

// A player's file shows the public room they created that is open now, for
// a moderator to close; a case alone leaves it open.
#[tokio::test]
async fn a_players_file_shows_the_public_room_they_have_open() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let host_id = host.id().as_str().to_owned();
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (_, file) = desk.get(&bridge, &player_path(&host_id)).await;
    assert_eq!(file.get("room"), None, "{file}");

    let room_id = open_room(&bridge, &host, "198.51.100.3", 4).await;
    let (status, _) = desk.open_case(&bridge, case("ban", &host_id, None)).await;
    assert_eq!(status, StatusCode::CREATED);
    let (_, file) = desk.get(&bridge, &player_path(&host_id)).await;
    let file: PlayerFile = serde_json::from_value(file).unwrap();
    let room = file.room.unwrap();
    assert_eq!(
        (room.room_id.as_str(), room.name.as_str()),
        (room_id.as_str(), "Friendly matches")
    );
    assert_eq!(room.creator, host_id);

    let closing = json!({ "reason": "Hateful room name" });
    let (status, _) = desk.post(&bridge, &close_path(&room_id), closing).await;
    assert_eq!(status, StatusCode::NO_CONTENT);
    let (_, file) = desk.get(&bridge, &player_path(&host_id)).await;
    assert_eq!(file.get("room"), None, "{file}");
}

#[tokio::test]
async fn lifting_an_unknown_case_is_not_found() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (status, _) = desk
        .post(&bridge, &lift_path(999), json!({ "reason": "x" }))
        .await;
    assert_eq!(status, StatusCode::NOT_FOUND);
}

// Moderators close public rooms once hosted: neither a connection's room nor
// a public one the supervisor has not answered for yet.
#[tokio::test]
async fn moderators_close_only_hosted_public_rooms() {
    let (bridge, supervisor, _guild) = start_with(|config| {
        for tenant in &mut config.tenants {
            for connection in &mut tenant.connections {
                if connection.id == "mock-a" {
                    connection.rooms = Some(ember_bridge::config::ConnectionRooms { max_open: 3 });
                }
            }
        }
    })
    .await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let closing = json!({ "reason": "Hateful room name" });

    let provider = bridge.provider("mock-a").await;
    let mut linked = bridge.player(4);
    bridge.open_session(&mut linked).await;
    let link = bridge.link(&provider, &linked, "mock-a", "subject-4").await;
    let creator = json!({ "participant_id": link["participant_id"], "ember_id": linked.id() });
    let (status, room) = bridge
        .post(
            &provider,
            "/v1/rooms",
            json!({ "name": "Fight Night", "capacity": 4, "build_id": BUILD, "creator": creator }),
        )
        .await;
    assert_eq!(status, StatusCode::CREATED, "{room}");
    let theirs = room["room"]["room_id"].as_str().unwrap();
    let (status, refused) = desk
        .post(&bridge, &close_path(theirs), closing.clone())
        .await;
    assert_eq!(status, StatusCode::NOT_FOUND, "{refused}");
    assert_eq!(refused["error"]["details"]["reason"], "room_not_found");

    let gate = Arc::new(Gate::default());
    supervisor.lock().unwrap().hold = Some(gate.clone());
    let creating = create_room(&bridge, &host, "198.51.100.3", "Casuals", 4);
    let closing_early = async {
        gate.arrived.notified().await;
        let pending = bridge
            .state()
            .db
            .read(|tx| {
                Ok(tx.query_row(
                    "SELECT room_id FROM rooms WHERE region IS NULL AND connection_id IS NULL",
                    [],
                    |row| row.get::<_, String>(0),
                )?)
            })
            .await
            .unwrap();
        let answer = desk
            .post(&bridge, &close_path(&pending), closing.clone())
            .await;
        gate.release.notify_one();
        answer
    };
    let ((created, _), (status, refused)) = tokio::join!(creating, closing_early);
    assert_eq!(created, StatusCode::CREATED);
    assert_eq!(status, StatusCode::NOT_FOUND, "{refused}");
    assert_eq!(refused["error"]["details"]["reason"], "room_not_found");
    assert!(supervisor.lock().unwrap().deleted.is_empty());
}

/// The identifiers case `case` holds, as (kind, value), in order.
async fn subjects(bridge: &Bridge, case: u64) -> Vec<(String, String)> {
    bridge
        .state()
        .db
        .read(move |tx| {
            let mut statement = tx.prepare(
                "SELECT kind, value FROM sanction_subjects WHERE sanction_id = ?1 ORDER BY kind",
            )?;
            let rows = statement.query_map([case], |row| Ok((row.get(0)?, row.get(1)?)))?;
            Ok(rows.collect::<rusqlite::Result<Vec<_>>>()?)
        })
        .await
        .unwrap()
}

// A case opens on a player the bridge knows, and holds every identifier they
// have: the Ember ID alone for a player without Discord.
#[tokio::test]
async fn a_case_lands_on_the_identifiers_its_player_has() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let linked = member(&bridge, 3, PLAYER).await;
    let alone = common::public_rooms::player(&bridge, 4).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let (status, _) = desk
        .open_case(&bridge, case("ban", "emb1qnobody", None))
        .await;
    assert_eq!(status, StatusCode::NOT_FOUND);

    let (_, opened) = desk
        .open_case(&bridge, case("ban", alone.id().as_str(), None))
        .await;
    let ember = |player: &common::Player| ("ember".to_owned(), player.id().as_str().to_owned());
    assert_eq!(
        subjects(&bridge, opened["case"].as_u64().unwrap()).await,
        [ember(&alone)]
    );
    let (_, opened) = desk
        .open_case(&bridge, case("ban", linked.id().as_str(), None))
        .await;
    assert_eq!(
        subjects(&bridge, opened["case"].as_u64().unwrap()).await,
        [("discord".to_owned(), PLAYER.to_owned()), ember(&linked)]
    );
}

// A length is one minute to a year; a ban with one ends, one without does not.
#[tokio::test]
async fn durations_at_their_bounds() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let player = member(&bridge, 3, PLAYER).await;
    let id = player.id().as_str();
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    for (secs, expected) in [
        (MIN_DURATION_SECS, StatusCode::CREATED),
        (MAX_DURATION_SECS, StatusCode::CREATED),
        (MIN_DURATION_SECS - 1, StatusCode::BAD_REQUEST),
        (MAX_DURATION_SECS + 1, StatusCode::BAD_REQUEST),
    ] {
        let (status, body) = desk
            .open_case(&bridge, case("timeout", id, Some(secs)))
            .await;
        assert_eq!(status, expected, "{secs}: {body}");
    }
    let (_, ending) = desk.open_case(&bridge, case("ban", id, Some(86_400))).await;
    let (_, permanent) = desk.open_case(&bridge, case("ban", id, None)).await;
    let (_, file) = desk.get(&bridge, &player_path(id)).await;
    let file: PlayerFile = serde_json::from_value(file).unwrap();
    let of = |number: &serde_json::Value| {
        file.cases
            .iter()
            .find(|record| record.case == number["case"].as_u64().unwrap())
            .unwrap()
    };
    let ending = of(&ending);
    assert_eq!(ending.until, Some(ending.issued_at + 86_400));
    assert_eq!(of(&permanent).until, None);
}

// A reason and a note are each 1 to 512 bytes of text, line breaks allowed.
#[tokio::test]
async fn reasons_and_notes_are_held_to_the_reason_rule() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let player = member(&bridge, 3, PLAYER).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let warning = case("warning", player.id().as_str(), None);
    let too_long = "\u{3042}".repeat(171);
    let long = "a".repeat(513);
    for field in ["reason", "note"] {
        for bad in [
            "",
            "   ",
            long.as_str(),
            too_long.as_str(),
            "Spam\u{7}",
            "Spam\tthere",
        ] {
            let mut refused = warning.clone();
            refused[field] = json!(bad);
            let (status, body) = desk.open_case(&bridge, refused).await;
            assert_eq!(status, StatusCode::BAD_REQUEST, "{field} {bad:?}: {body}");
        }
        let mut kept = warning.clone();
        kept[field] = json!(format!("{}\n{}", "a".repeat(255), "b".repeat(256)));
        let (status, body) = desk.open_case(&bridge, kept).await;
        assert_eq!(status, StatusCode::CREATED, "{field}: {body}");
    }
}

#[tokio::test]
async fn an_open_case_refuses_unknown_fields() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let player = member(&bridge, 3, PLAYER).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let mut extra = case("warning", player.id().as_str(), None);
    extra["by"] = json!("x");
    let (status, _) = desk.open_case(&bridge, extra).await;
    assert_eq!(status, StatusCode::BAD_REQUEST);
    let (_, file) = desk.get(&bridge, &player_path(player.id().as_str())).await;
    assert_eq!(file["cases"], json!([]));
}

// The player is told their case, what it does and when it ends: never who
// opened it, the moderators' note, the room or an account.
#[tokio::test]
async fn a_sanctioned_player_sees_only_their_case() {
    let (bridge, _supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let player = member(&bridge, 3, PLAYER).await;
    let room_id = open_room(&bridge, &player, "198.51.100.3", 4).await;
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let mut timeout = case("timeout", player.id().as_str(), Some(3600));
    timeout["note"] = json!("Moderators only: second time this week");
    timeout["room_id"] = json!(room_id);
    let (status, _) = desk.open_case(&bridge, timeout).await;
    assert_eq!(status, StatusCode::CREATED);
    let (_, refused) = create_room(&bridge, &player, "198.51.100.3", "Again", 4).await;
    let keys = |value: &serde_json::Value| -> Vec<String> {
        let mut keys: Vec<_> = value.as_object().unwrap().keys().cloned().collect();
        keys.sort();
        keys
    };
    assert_eq!(
        keys(&refused["error"]["details"]),
        ["case", "kind", "message", "reason", "until"]
    );

    let (_, standing) = bridge.get(player.token(), STANDING_PATH).await;
    assert_eq!(
        keys(&standing["barred"]),
        ["case", "kind", "reason", "until"]
    );
    let said = format!("{refused}{standing}");
    for hidden in [
        MODERATOR,
        PLAYER,
        "issued_by",
        "note",
        "second time",
        room_id.as_str(),
    ] {
        assert!(!said.contains(hidden), "{hidden} in {said}");
    }
    let (_, opened) = desk
        .open_case(&bridge, case("ban", player.id().as_str(), None))
        .await;
    let (_, refused) = create_room(&bridge, &player, "198.51.100.3", "Again", 4).await;
    assert_eq!(refused["error"]["details"]["case"], opened["case"]);
    assert_eq!(
        keys(&refused["error"]["details"]),
        ["case", "kind", "message", "reason"]
    );
}

// What moderators read of players and rooms carries no network address or
// endpoint the bridge saw.
#[tokio::test]
async fn a_moderators_file_carries_no_address() {
    let (bridge, supervisor, _guild) = start().await;
    member(&bridge, 1, MODERATOR).await;
    let host = member(&bridge, 3, PLAYER).await;
    let player = member(&bridge, 4, OTHER_PLAYER).await;
    let room_id = open_room(&bridge, &host, "198.51.100.3", 4).await;
    report(&supervisor, &room_id, 1, 0, &[]);
    ember_bridge::poll_rooms(bridge.state()).await;
    let (status, _) = ticket(&bridge, &player, "198.51.100.4", &room_id, BUILD).await;
    assert_eq!(status, StatusCode::CREATED);
    let desk = Desk::on_mod(&bridge, MODERATOR).await;
    let mut ban = case("ban", host.id().as_str(), None);
    ban["room_id"] = json!(room_id);
    let (status, _) = desk.open_case(&bridge, ban).await;
    assert_eq!(status, StatusCode::CREATED);
    let mut read = String::new();
    for path in [
        ROOMS_PATH.to_owned(),
        player_path(host.id().as_str()),
        player_path(player.id().as_str()),
        LOG_PATH.to_owned(),
    ] {
        let (status, body) = desk.get(&bridge, &path).await;
        assert_eq!(status, StatusCode::OK, "{path}");
        read.push_str(&body.to_string());
    }
    assert!(read.contains(&room_id), "{read}");
    for seen in ["198.51.100.", ENDPOINT] {
        assert!(!read.contains(seen), "{seen} in {read}");
    }
}
