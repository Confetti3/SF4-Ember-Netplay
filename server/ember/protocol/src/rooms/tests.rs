//! The room contract's shapes and checks.
use zeroize::Zeroizing;

use crate::{json, matches::MAX_GAMES_TO_WIN};

use crate::{EmberId, SigningIdentity, play::VERSION};

use super::*;

pub(super) const BRIDGE: &str = "brg_6f1c0d2a-6a9c-4f30-9c5e-0d8f4f0b9a11";
pub(super) const ROOM: &str = "0123456789abcdef0123456789abcdef";

pub(super) fn key(byte: u8) -> SigningIdentity {
    SigningIdentity::from_seed(&Zeroizing::new([byte; 32])).unwrap()
}

pub(super) fn ticket(ember_id: &EmberId) -> RoomTicket {
    RoomTicket {
        version: VERSION,
        bridge_id: BRIDGE.into(),
        room_id: ROOM.into(),
        ember_id: ember_id.clone(),
        endpoint_id: "a".repeat(64),
        issued_at: 1000,
        expires_at: 1000 + TICKET_SECS,
        badge: None,
        card: None,
    }
}

fn summary() -> RoomSummary {
    RoomSummary {
        room_id: ROOM.into(),
        name: "Friendly matches".into(),
        build_id: "build".into(),
        members: 3,
        capacity: 8,
        tables_playing: 1,
        region: "use1".into(),
        area: None,
        created_at: 900,
        own_delay: false,
        host_name: None,
        fighters: None,
        locked: None,
        set_format: None,
        rotation: None,
        room_type: None,
        wired_only: false,
        pairs: false,
        game: Game::Usf4,
        classes: None,
        waiting: None,
    }
}

fn detailed() -> RoomSummary {
    RoomSummary {
        host_name: Some("Player 1".into()),
        fighters: Some(vec![3, NO_FIGHTER, 0]),
        locked: Some(false),
        set_format: Some(3),
        rotation: Some(1),
        room_type: Some(ARCADE_ROOM),
        ..summary()
    }
}

#[test]
fn room_names_are_single_line_text_of_at_most_64_bytes() {
    assert!(check_room_name("Friendly matches").is_ok());
    assert!(check_room_name("a").is_ok());
    assert!(check_room_name("two  spaces inside").is_ok());
    assert!(check_room_name(&"a".repeat(64)).is_ok());
    // 16 four-byte characters are 64 bytes.
    assert!(check_room_name(&"\u{1F525}".repeat(16)).is_ok());
    assert!(check_room_name(&"\u{1F525}".repeat(17)).is_err());
    assert!(check_room_name("").is_err());
    assert!(check_room_name(&"a".repeat(65)).is_err());
    assert!(check_room_name("two\nlines").is_err());
    assert!(check_room_name("a\r").is_err());
    assert!(check_room_name("tab\there").is_err());
    assert!(check_room_name("nul\0").is_err());
    assert!(check_room_name(" leading").is_err());
    assert!(check_room_name("trailing ").is_err());
    assert!(check_room_name("   ").is_err());
    assert!(check_room_name("\u{3000}ideographic").is_err());
}

#[test]
fn requests_and_summaries_are_bounded() {
    let create = CreateRoom {
        name: "Room".into(),
        capacity: 8,
        build_id: "build".into(),
        region: None,
        area: None,
        own_delay: false,
        game: None,
        steam_room_key: None,
    };
    assert!(create.check().is_ok());
    for capacity in [0, 1, 17, 255] {
        let bad = CreateRoom {
            capacity,
            ..create.clone()
        };
        assert_eq!(bad.check(), Err(Error::InvalidField("capacity")));
    }
    for capacity in [2, 16] {
        let ok = CreateRoom {
            capacity,
            ..create.clone()
        };
        assert!(ok.check().is_ok());
    }
    let bad = CreateRoom {
        name: "".into(),
        ..create.clone()
    };
    assert_eq!(bad.check(), Err(Error::InvalidField("name")));
    let bad = CreateRoom {
        build_id: "".into(),
        ..create.clone()
    };
    assert_eq!(bad.check(), Err(Error::InvalidField("build_id")));
    // A creator's region is one of the known codes or left out.
    for region in relay::REGIONS {
        let ok = CreateRoom {
            region: Some(region.into()),
            ..create.clone()
        };
        assert!(ok.check().is_ok(), "{region}");
    }
    for region in ["", "other", "USE1", "test", "us-east"] {
        let bad = CreateRoom {
            region: Some(region.into()),
            ..create.clone()
        };
        assert_eq!(bad.check(), Err(Error::InvalidField("region")), "{region}");
    }

    let request = TicketRequest {
        endpoint_id: "c".repeat(64),
        build_id: "build".into(),
        skill_badge: false,
        developer_badge: false,
        game: None,
        card: false,
        steam_room_key: None,
    };
    assert!(request.check().is_ok());
    let bad = TicketRequest {
        endpoint_id: "c".repeat(63),
        ..request.clone()
    };
    assert!(bad.check().is_err());
    let bad = TicketRequest {
        build_id: "b\u{e9}".into(),
        ..request
    };
    assert!(bad.check().is_err());

    assert!(summary().check().is_ok());
    let full = RoomSummary {
        members: 8,
        ..summary()
    };
    assert!(full.check().is_ok());
    let over = RoomSummary {
        members: 9,
        ..summary()
    };
    assert_eq!(over.check(), Err(Error::InvalidField("members")));
    for region in ["", "USE1", "us-east", "use1use1x", "us e"] {
        let bad = RoomSummary {
            region: region.into(),
            ..summary()
        };
        assert_eq!(bad.check(), Err(Error::InvalidField("region")), "{region}");
        let bad = RoomSummary {
            area: Some(region.into()),
            ..summary()
        };
        assert_eq!(bad.check(), Err(Error::InvalidField("area")), "{region}");
    }
    // An area this build does not know yet is still a listed room.
    for area in ["naw", "oce", "xyz9"] {
        let ok = RoomSummary {
            area: Some(area.into()),
            ..summary()
        };
        assert!(ok.check().is_ok(), "{area}");
    }
    let bad = RoomSummary {
        room_id: "0".repeat(31),
        ..summary()
    };
    assert!(bad.check().is_err());
    let bad = RoomSummary {
        capacity: 1,
        members: 0,
        ..summary()
    };
    assert!(bad.check().is_err());
}

#[test]
fn the_old_summary_shape_still_parses_and_serializes_unchanged() {
    let old = r#"{"room_id":"0123456789abcdef0123456789abcdef","name":"Friendly matches","build_id":"build","members":3,"capacity":8,"tables_playing":1,"region":"use1","created_at":900}"#;
    let parsed: RoomSummary = serde_json::from_str(old).unwrap();
    assert_eq!(parsed, summary());
    parsed.check().unwrap();
    assert_eq!(serde_json::to_string(&parsed).unwrap(), old);
    let old_list = format!(r#"{{"rooms":[{old}]}}"#);
    let list: RoomList = serde_json::from_str(&old_list).unwrap();
    assert_eq!((list.rooms.len(), list.listed_at), (1, None));
    assert_eq!(serde_json::to_string(&list).unwrap(), old_list);
}

#[test]
fn the_detailed_shape_round_trips() {
    let room = detailed();
    room.check().unwrap();
    assert!(room.details_valid());
    let text = serde_json::to_string(&room).unwrap();
    assert!(text.contains(r#""fighters":[3,255,0]"#), "{text}");
    assert!(text.contains(r#""locked":false"#), "{text}");
    assert_eq!(serde_json::from_str::<RoomSummary>(&text).unwrap(), room);
    let list = RoomList {
        rooms: vec![room],
        listed_at: Some(1234),
        other_builds: false,
    };
    let text = serde_json::to_string(&list).unwrap();
    assert!(text.ends_with(r#""listed_at":1234}"#), "{text}");
    assert_eq!(serde_json::from_str::<RoomList>(&text).unwrap(), list);
    // An answer read by clients ignores a field it does not know.
    let extra = text.replacen('{', r#"{"total":1,"#, 1);
    assert_eq!(serde_json::from_str::<RoomList>(&extra).unwrap(), list);
}

#[test]
fn other_builds_is_sent_only_when_true_and_absent_means_none() {
    let quiet = RoomList {
        rooms: vec![],
        listed_at: None,
        other_builds: false,
    };
    let text = serde_json::to_string(&quiet).unwrap();
    assert_eq!(text, r#"{"rooms":[]}"#);
    let back: RoomList = serde_json::from_str(&text).unwrap();
    assert!(!back.other_builds);
    let other = RoomList {
        rooms: vec![],
        listed_at: Some(1234),
        other_builds: true,
    };
    let text = serde_json::to_string(&other).unwrap();
    assert_eq!(serde_json::to_value(&other).unwrap()["other_builds"], true);
    let back: RoomList = serde_json::from_str(&text).unwrap();
    assert_eq!(back, other);
}

#[test]
fn each_invalid_detail_fails_the_summary() {
    let bad = [
        (
            "host_name",
            RoomSummary {
                host_name: Some("".into()),
                ..detailed()
            },
        ),
        (
            "host_name",
            RoomSummary {
                host_name: Some(" Player 1".into()),
                ..detailed()
            },
        ),
        (
            "host_name",
            RoomSummary {
                host_name: Some(
                    "Ka
te"
                    .into(),
                ),
                ..detailed()
            },
        ),
        (
            "host_name",
            RoomSummary {
                host_name: Some("k".repeat(33)),
                ..detailed()
            },
        ),
        (
            "fighters",
            RoomSummary {
                fighters: Some(vec![64]),
                ..detailed()
            },
        ),
        (
            "fighters",
            RoomSummary {
                fighters: Some(vec![254]),
                ..detailed()
            },
        ),
        (
            "fighters",
            RoomSummary {
                fighters: Some(vec![1; 4]),
                ..detailed()
            },
        ),
        (
            "set_format",
            RoomSummary {
                set_format: Some(11),
                ..detailed()
            },
        ),
        (
            "set_format",
            RoomSummary {
                set_format: Some(255),
                ..detailed()
            },
        ),
        (
            "rotation",
            RoomSummary {
                rotation: Some(3),
                ..detailed()
            },
        ),
        (
            "room_type",
            RoomSummary {
                room_type: Some(MAX_ROOM_TYPE + 1),
                ..detailed()
            },
        ),
    ];
    for (field, room) in bad {
        assert_eq!(room.check(), Err(Error::InvalidField(field)), "{room:?}");
        assert!(!room.details_valid(), "{room:?}");
    }
    for format in 0..=MAX_GAMES_TO_WIN {
        let room = RoomSummary {
            set_format: Some(format),
            ..detailed()
        };
        assert!(room.check().is_ok(), "{format}");
    }
    let edge = RoomSummary {
        host_name: Some("k".repeat(32)),
        fighters: Some(vec![63, 0, 255]),
        rotation: Some(2),
        room_type: Some(MAX_ROOM_TYPE),
        ..detailed()
    };
    assert!(edge.check().is_ok());
    let empty = RoomSummary {
        fighters: Some(Vec::new()),
        ..detailed()
    };
    assert!(empty.check().is_ok());
}

#[test]
fn wired_only_is_sent_only_when_true_and_absent_means_false() {
    let open = summary();
    assert!(!serde_json::to_string(&open).unwrap().contains("wired_only"));
    let wired = RoomSummary {
        wired_only: true,
        ..detailed()
    };
    assert!(wired.check().is_ok());
    let text = serde_json::to_string(&wired).unwrap();
    assert!(text.contains("\"wired_only\":true"));
    let back: RoomSummary = serde_json::from_str(&text).unwrap();
    assert_eq!(back, wired);
    let without: RoomSummary =
        serde_json::from_str(&serde_json::to_string(&open).unwrap()).unwrap();
    assert!(!without.wired_only);
}

#[test]
fn pairs_is_sent_only_for_a_room_of_pairs_and_absent_means_singles() {
    let singles = summary();
    assert!(!serde_json::to_string(&singles).unwrap().contains("pairs"));
    let pairs = RoomSummary {
        pairs: true,
        ..detailed()
    };
    assert!(pairs.check().is_ok());
    let text = serde_json::to_string(&pairs).unwrap();
    assert!(text.contains("\"pairs\":true"));
    let back: RoomSummary = serde_json::from_str(&text).unwrap();
    assert_eq!(back, pairs);
    let without: RoomSummary =
        serde_json::from_str(&serde_json::to_string(&singles).unwrap()).unwrap();
    assert!(!without.pairs);
}

#[test]
fn an_admission_names_one_room() {
    let bridge = key(9);
    let signed = ticket(key(1).ember_id()).sign(&bridge, "k1").unwrap();
    let admission = RoomAdmission {
        room: summary(),
        invitation: "sf4e3:abc".into(),
        ticket: signed,
    };
    assert!(admission.check().is_ok());
    let mut other = admission.clone();
    other.room.room_id = "f".repeat(32);
    assert_eq!(other.check(), Err(Error::Mismatch("room_id")));
    let mut empty = admission;
    empty.invitation.clear();
    assert!(empty.check().is_err());
}

/// The serialization of a request and a ticket as they were before the
/// card token: the literals below are what the base commit wrote.
#[test]
fn a_request_and_a_ticket_without_a_card_are_what_they_were() {
    let endpoint = "c".repeat(64);
    let request = TicketRequest {
        endpoint_id: endpoint.clone(),
        build_id: "build".into(),
        skill_badge: false,
        developer_badge: false,
        game: None,
        card: false,
        steam_room_key: None,
    };
    assert_eq!(
        serde_json::to_string(&request).unwrap(),
        format!(r#"{{"endpoint_id":"{endpoint}","build_id":"build"}}"#)
    );
    let asked = TicketRequest {
        skill_badge: true,
        developer_badge: true,
        ..request.clone()
    };
    let asked_text = format!(
        r#"{{"endpoint_id":"{endpoint}","build_id":"build","skill_badge":true,"developer_badge":true}}"#
    );
    assert_eq!(serde_json::to_string(&asked).unwrap(), asked_text);
    // The card is the last member, and only when asked for.
    let with_card = TicketRequest {
        card: true,
        ..asked
    };
    assert_eq!(
        serde_json::to_string(&with_card).unwrap(),
        asked_text.replace("}", r#","card":true}"#)
    );
    let read: TicketRequest = json::parse_as(asked_text.as_bytes(), 1024).unwrap();
    assert!(!read.card);

    let id = key(1).ember_id().clone();
    let ticket_text = format!(
        r#"{{"version":1,"bridge_id":"{BRIDGE}","room_id":"{ROOM}","ember_id":"{id}","endpoint_id":"{}","issued_at":1000,"expires_at":1060}}"#,
        "a".repeat(64)
    );
    assert_eq!(serde_json::to_string(&ticket(&id)).unwrap(), ticket_text);
    let read: RoomTicket = json::parse_as(ticket_text.as_bytes(), 1024).unwrap();
    assert_eq!(read, ticket(&id));
    // The card follows the badge, and a ticket that carries one reads back.
    let carded = RoomTicket {
        badge: Some(crate::skill::SkillBadge::class(4, true)),
        card: Some("c1.abc_-123".into()),
        ..ticket(&id)
    };
    let carded_text = ticket_text.replace(
        "}",
        r#","badge":{"band":4,"settled":true},"card":"c1.abc_-123"}"#,
    );
    assert_eq!(serde_json::to_string(&carded).unwrap(), carded_text);
    assert_eq!(
        json::parse_as::<RoomTicket>(carded_text.as_bytes(), 1024).unwrap(),
        carded
    );
    assert!(carded.check().is_ok());
}

#[test]
fn unknown_json_fields_are_rejected() {
    let good = br#"{"name":"Room","capacity":8,"build_id":"build"}"#;
    let parsed: CreateRoom = json::parse_as(good, 1024).unwrap();
    assert_eq!((parsed.capacity, parsed.region.as_deref()), (8, None));
    // A request without a region is sent as it always was.
    assert_eq!(serde_json::to_vec(&parsed).unwrap(), good);
    let regional = br#"{"name":"Room","capacity":8,"build_id":"build","region":"euc1"}"#;
    let parsed: CreateRoom = json::parse_as(regional, 1024).unwrap();
    assert_eq!(parsed.region.as_deref(), Some("euc1"));
    assert_eq!(serde_json::to_vec(&parsed).unwrap(), regional);
    let extra = br#"{"name":"Room","capacity":8,"build_id":"build","owner":"x"}"#;
    assert!(json::parse_as::<CreateRoom>(extra, 1024).is_err());
    let extra = format!(
        r#"{{"endpoint_id":"{}","build_id":"build","moderator":true}}"#,
        "a".repeat(64)
    );
    assert!(json::parse_as::<TicketRequest>(extra.as_bytes(), 1024).is_err());
    // A listing is an answer: an unknown field is ignored, not refused.
    let extra = br#"{"rooms":[],"total":0}"#;
    assert!(
        json::parse_as::<RoomList>(extra, 1024)
            .unwrap()
            .rooms
            .is_empty()
    );
    // A ticket no longer carries a moderator flag.
    let id = key(1).ember_id().clone();
    let mut value = json::to_value(&ticket(&id)).unwrap();
    let text = String::from_utf8(value.canonical()).unwrap();
    let widened = text.replacen('{', r#"{"moderator":true,"#, 1);
    assert!(json::parse_as::<RoomTicket>(widened.as_bytes(), 4096).is_err());
    value = json::parse(text.as_bytes(), 4096).unwrap();
    assert_eq!(json::from_value::<RoomTicket>(&value).unwrap(), ticket(&id));
}

/// An SFV Ember build ID: its sidecar names the game, the Steam build,
/// the version and a hash.
const SFV_BUILD: &str = "sfv-ember/13173604/0.2/8dafe602f7615d90";

#[test]
fn an_sf4_room_says_nothing_of_its_game_on_the_wire() {
    let create: CreateRoom =
        json::parse_as(br#"{"name":"Room","capacity":8,"build_id":"build"}"#, 1024).unwrap();
    assert_eq!(create.game, None);
    // An explicit game is read and written back: only a request that names
    // none is the bridge's own.
    let explicit: CreateRoom = json::parse_as(
        br#"{"name":"Room","capacity":8,"build_id":"build","game":"usf4"}"#,
        1024,
    )
    .unwrap();
    assert_eq!(explicit.game, Some(Game::Usf4));
    assert_eq!(
        serde_json::to_vec(&explicit).unwrap(),
        br#"{"name":"Room","capacity":8,"build_id":"build","game":"usf4"}"#
    );
    assert_eq!(
        serde_json::to_vec(&create).unwrap(),
        br#"{"name":"Room","capacity":8,"build_id":"build"}"#
    );
    let request = format!(
        r#"{{"endpoint_id":"{}","build_id":"build"}}"#,
        "a".repeat(64)
    );
    let parsed: TicketRequest = json::parse_as(request.as_bytes(), 1024).unwrap();
    assert_eq!(parsed.game, None);
    assert_eq!(serde_json::to_string(&parsed).unwrap(), request);
    let text = serde_json::to_string(&summary()).unwrap();
    assert!(!text.contains("game"), "{text}");
    assert!(!serde_json::to_string(&detailed()).unwrap().contains("game"));
}

#[test]
fn an_sfv_room_names_its_game_and_round_trips() {
    let create = CreateRoom {
        name: "Room".into(),
        capacity: 8,
        build_id: SFV_BUILD.into(),
        region: None,
        area: None,
        own_delay: false,
        game: Some(Game::Sfv),
        steam_room_key: None,
    };
    create.check().unwrap();
    let text = serde_json::to_string(&create).unwrap();
    assert_eq!(
        text,
        r#"{"name":"Room","capacity":8,"build_id":"sfv-ember/13173604/0.2/8dafe602f7615d90","game":"sfv"}"#
    );
    assert_eq!(
        json::parse_as::<CreateRoom>(text.as_bytes(), 1024).unwrap(),
        create
    );
    let request = TicketRequest {
        endpoint_id: "c".repeat(64),
        build_id: SFV_BUILD.into(),
        skill_badge: false,
        developer_badge: false,
        game: Some(Game::Sfv),
        card: false,
        steam_room_key: None,
    };
    request.check().unwrap();
    let text = serde_json::to_string(&request).unwrap();
    assert!(text.ends_with(r#","game":"sfv"}"#), "{text}");
    assert_eq!(
        json::parse_as::<TicketRequest>(text.as_bytes(), 1024).unwrap(),
        request
    );
    let room = RoomSummary {
        build_id: SFV_BUILD.into(),
        game: Game::Sfv,
        ..detailed()
    };
    room.check().unwrap();
    let text = serde_json::to_string(&room).unwrap();
    assert!(text.ends_with(r#","game":"sfv"}"#), "{text}");
    assert_eq!(serde_json::from_str::<RoomSummary>(&text).unwrap(), room);
}

/// A game Ember does not know fails where the message is read, in a create,
/// a ticket request and a listing alike.
#[test]
fn an_unknown_game_is_refused_where_it_is_read() {
    for game in ["", "sf6", "USF4", "sfv/1"] {
        let create =
            format!(r#"{{"name":"Room","capacity":8,"build_id":"build","game":"{game}"}}"#);
        assert!(
            json::parse_as::<CreateRoom>(create.as_bytes(), 1024).is_err(),
            "{game}"
        );
        let request = format!(
            r#"{{"endpoint_id":"{}","build_id":"build","game":"{game}"}}"#,
            "a".repeat(64)
        );
        assert!(
            json::parse_as::<TicketRequest>(request.as_bytes(), 1024).is_err(),
            "{game}"
        );
        let mut room = serde_json::to_value(summary()).unwrap();
        room["game"] = game.into();
        assert!(
            serde_json::from_value::<RoomSummary>(room).is_err(),
            "{game}"
        );
    }
    // Only a string is a game.
    for bad in [r#""game":1"#, r#""game":["sfv"]"#] {
        let text = format!(r#"{{"name":"Room","capacity":8,"build_id":"build",{bad}}}"#);
        assert!(
            json::parse_as::<CreateRoom>(text.as_bytes(), 1024).is_err(),
            "{bad}"
        );
    }
}

#[test]
fn a_steam_room_key_is_sixty_four_lowercase_hex_digits_and_not_zero() {
    assert_eq!(STEAM_ROOM_FEATURE, "rooms.sfxt_steam");
    let text = "ab".repeat(32);
    let key = SteamRoomKey::parse(&text).unwrap();
    assert_eq!(key.as_str(), text);
    let quoted = format!("\"{text}\"");
    assert_eq!(serde_json::to_string(&key).unwrap(), quoted);
    assert_eq!(serde_json::from_str::<SteamRoomKey>(&quoted).unwrap(), key);
    // Leading zeroes are fine; a key of all zeroes is not.
    assert!(SteamRoomKey::parse(&format!("{}1", "0".repeat(63))).is_ok());
    for bad in [
        String::new(),
        "ab".repeat(31),
        format!("{}1", "ab".repeat(32)),
        "AB".repeat(32),
        format!("g{}", "ab".repeat(31)),
        "0".repeat(64),
        format!(" {}", "a".repeat(63)),
        "\u{e9}".repeat(32),
    ] {
        assert!(SteamRoomKey::parse(&bad).is_err(), "{bad}");
        assert!(
            serde_json::from_str::<SteamRoomKey>(&serde_json::to_string(&bad).unwrap()).is_err(),
            "{bad}"
        );
    }
    assert!(serde_json::from_str::<SteamRoomKey>("1").is_err());
    let shown = format!("{key:?}");
    assert!(!shown.contains(&text), "{shown}");
    assert!(shown.contains("redacted"), "{shown}");
}

#[test]
fn a_steam_room_key_belongs_only_to_an_explicit_sfxt_create_and_ticket() {
    let key_text = "0123456789abcdef".repeat(4);
    let key = SteamRoomKey::parse(&key_text).unwrap();
    let create_text = format!(
        r#"{{"name":"Room","capacity":8,"build_id":"build","game":"sfxt","steam_room_key":"{key_text}"}}"#
    );
    let create: CreateRoom = json::parse_as(create_text.as_bytes(), 1024).unwrap();
    assert_eq!(create.steam_room_key.as_ref(), Some(&key));
    assert!(create.check().is_ok());
    assert_eq!(serde_json::to_string(&create).unwrap(), create_text);
    // An SFxT request without a key is unchanged and accepted.
    let without_text = r#"{"name":"Room","capacity":8,"build_id":"build","game":"sfxt"}"#;
    let without: CreateRoom = json::parse_as(without_text.as_bytes(), 1024).unwrap();
    assert_eq!(without.steam_room_key, None);
    assert!(without.check().is_ok());
    assert_eq!(serde_json::to_string(&without).unwrap(), without_text);
    let request_text = format!(
        r#"{{"endpoint_id":"{}","build_id":"build","game":"sfxt","steam_room_key":"{key_text}"}}"#,
        "a".repeat(64)
    );
    let request: TicketRequest = json::parse_as(request_text.as_bytes(), 1024).unwrap();
    assert_eq!(request.steam_room_key.as_ref(), Some(&key));
    assert!(request.check().is_ok());
    assert_eq!(serde_json::to_string(&request).unwrap(), request_text);
    let plain_text = format!(
        r#"{{"endpoint_id":"{}","build_id":"build","game":"sfxt"}}"#,
        "a".repeat(64)
    );
    let plain: TicketRequest = json::parse_as(plain_text.as_bytes(), 1024).unwrap();
    assert_eq!(plain.steam_room_key, None);
    assert!(plain.check().is_ok());
    assert_eq!(serde_json::to_string(&plain).unwrap(), plain_text);
    // Any game other than an explicit SFxT, including a request that leaves
    // the game to the bridge, refuses the key.
    for game in [None, Some(Game::Usf4), Some(Game::Sfv)] {
        let bad = CreateRoom {
            game,
            ..create.clone()
        };
        assert_eq!(bad.check(), Err(Error::InvalidField("steam_room_key")));
        let bad = TicketRequest {
            game,
            ..request.clone()
        };
        assert_eq!(bad.check(), Err(Error::InvalidField("steam_room_key")));
    }
    // The shape is read as a request; the cross-field rule is in `check`.
    let cross_game = format!(
        r#"{{"name":"Room","capacity":8,"build_id":"build","game":"usf4","steam_room_key":"{key_text}"}}"#
    );
    let parsed: CreateRoom = json::parse_as(cross_game.as_bytes(), 1024).unwrap();
    assert_eq!(parsed.check(), Err(Error::InvalidField("steam_room_key")));
    // Malformed key text is refused where it is read.
    for bad in ["AB".repeat(32), "0".repeat(64), "ab".repeat(31)] {
        let create_bad = format!(
            r#"{{"name":"Room","capacity":8,"build_id":"build","game":"sfxt","steam_room_key":"{bad}"}}"#
        );
        assert!(
            json::parse_as::<CreateRoom>(create_bad.as_bytes(), 1024).is_err(),
            "{bad}"
        );
        let ticket_bad = format!(
            r#"{{"endpoint_id":"{}","build_id":"build","game":"sfxt","steam_room_key":"{bad}"}}"#,
            "a".repeat(64)
        );
        assert!(
            json::parse_as::<TicketRequest>(ticket_bad.as_bytes(), 1024).is_err(),
            "{bad}"
        );
    }
    // Printing a request does not print the key.
    let shown = format!("{create:?}");
    assert!(!shown.contains(&key_text), "{shown}");
    assert!(shown.contains("redacted"), "{shown}");
}

#[test]
fn a_connection_room_never_carries_a_steam_room_key() {
    let connection = ConnectionCreateRoom {
        name: "Room".into(),
        capacity: 8,
        build_id: "build".into(),
        creator: RoomCreator {
            participant_id: "p1".into(),
            ember_id: key(1).ember_id().clone(),
        },
    };
    connection.check().unwrap();
    let room = connection.room();
    assert_eq!(room.steam_room_key, None);
    assert!(
        !serde_json::to_string(&room)
            .unwrap()
            .contains("steam_room_key")
    );
    let mut value = serde_json::to_value(&connection).unwrap();
    value["steam_room_key"] = serde_json::json!("ab".repeat(32));
    assert!(serde_json::from_value::<ConnectionCreateRoom>(value).is_err());
}
