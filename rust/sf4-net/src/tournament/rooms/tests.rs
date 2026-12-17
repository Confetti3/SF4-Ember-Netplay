use ember_protocol::rooms::{LIMIT_NETWORK, LIMIT_OWN_ROOM};
use serde_json::json;

use super::*;
use crate::tournament::{
    Refusal, Request,
    builtin::Builtin,
    test_support::{capabilities_server, shared_pinning},
};

fn request(value: Value) -> Request {
    serde_json::from_value(value).expect("a request")
}

fn reply(status: u16, body: &[u8], success: u16) -> Result<Value, Failure> {
    client::answer(status, body, &[success], &REFUSALS)
}

#[test]
fn requests_have_the_shapes_the_game_sends() {
    let list = json!({ "op": "room_list", "bridge_id": "brg_x", "build": "b1" });
    let create = json!({ "op": "room_create", "bridge_id": "brg_x", "name": "Friendly matches", "capacity": 8, "build": "b1" });
    let own = json!({ "op": "room_create", "bridge_id": "brg_x", "name": "Friendly matches", "capacity": 8, "build": "b1", "own_delay": true });
    let placed = json!({ "op": "room_create", "bridge_id": "brg_x", "name": "Friendly matches", "capacity": 8, "build": "b1", "area": "oce" });
    let ticket = json!({ "op": "room_ticket", "bridge_id": "brg_x", "room_id": "0123456789abcdef0123456789abcdef", "build": "b1" });
    let key = "ab".repeat(32);
    let continuous = json!({ "op": "room_create", "bridge_id": "brg_x", "name": "Friendly matches", "capacity": 8, "build": "b1", "game": "sfxt", "steam_room_key": key.clone() });
    let continuous_ticket = json!({ "op": "room_ticket", "bridge_id": "brg_x", "room_id": "0123456789abcdef0123456789abcdef", "build": "b1", "game": "sfxt", "steam_room_key": key.clone() });
    for (value, op) in [
        (list, "room_list"),
        (create, "room_create"),
        (own, "room_create"),
        (placed, "room_create"),
        (ticket, "room_ticket"),
        (continuous, "room_create"),
        (continuous_ticket, "room_ticket"),
    ] {
        let parsed = request(value.clone());
        assert_eq!(parsed.op(), op);
        assert_eq!(parsed.lane(), crate::tournament::Lane::Bridge);
        assert_eq!(serde_json::to_value(&parsed).unwrap(), value);
    }
    let with_key = json!({ "op": "room_create", "bridge_id": "brg_x", "name": "Friendly matches", "capacity": 8, "build": "b1", "game": "sfxt", "steam_room_key": key.clone() });
    let Request::RoomCreate {
        game,
        steam_room_key,
        ..
    } = request(with_key)
    else {
        panic!("a room create");
    };
    assert_eq!(game, Game::Sfxt);
    assert_eq!(steam_room_key, SteamRoomKey::parse(&key).ok());
}

#[test]
fn requests_refuse_missing_extra_and_mistyped_fields() {
    let uppercase = "AB".repeat(32);
    let zero = "0".repeat(64);
    let short = "a".repeat(63);
    let bad = [
        json!({ "op": "room_list", "bridge_id": "brg_x" }),
        json!({ "op": "room_list", "bridge_id": "brg_x", "build": "b", "extra": 1 }),
        json!({ "op": "room_create", "bridge_id": "brg_x", "name": "n", "capacity": 300, "build": "b" }),
        json!({ "op": "room_create", "bridge_id": "brg_x", "name": "n", "capacity": "8", "build": "b" }),
        json!({ "op": "room_create", "bridge_id": "brg_x", "name": "n", "build": "b" }),
        json!({ "op": "room_create", "bridge_id": "brg_x", "name": "n", "capacity": 8, "build": "b", "own_delay": 1 }),
        json!({ "op": "room_create", "bridge_id": "brg_x", "name": "n", "capacity": 8, "build": "b", "own_delay": "yes" }),
        json!({ "op": "room_create", "bridge_id": "brg_x", "name": "n", "capacity": 8, "build": "b", "area": "use1" }),
        json!({ "op": "room_create", "bridge_id": "brg_x", "name": "n", "capacity": 8, "build": "b", "area": "OCE" }),
        json!({ "op": "room_ticket", "bridge_id": "brg_x", "build": "b" }),
        json!({ "op": "room_list", "bridge_id": "brg_x", "build": "b", "game": null }),
        json!({ "op": "room_ticket", "bridge_id": "brg_x", "room_id": "0123456789abcdef0123456789abcdef", "build": "b", "game": true }),
        json!({ "op": "room_create", "bridge_id": "brg_x", "name": "n", "capacity": 8, "build": "b", "game": "sfxt", "steam_room_key": uppercase }),
        json!({ "op": "room_create", "bridge_id": "brg_x", "name": "n", "capacity": 8, "build": "b", "game": "sfxt", "steam_room_key": zero }),
        json!({ "op": "room_ticket", "bridge_id": "brg_x", "room_id": "0123456789abcdef0123456789abcdef", "build": "b", "game": "sfxt", "steam_room_key": short }),
    ];
    for value in bad {
        assert!(
            serde_json::from_value::<Request>(value.clone()).is_err(),
            "{value}"
        );
    }
}

/// What an older bridge answers to a create with a field it does not know:
/// its own refusal of the body, as an invalid request.
fn old_bridge_refusal() -> Vec<u8> {
    serde_json::to_vec(&json!({ "error": {
        "code": "invalid_request", "message": "The request body is not valid.",
        "retryable": false, "request_id": "req_1", "details": {},
    }}))
    .unwrap()
}

#[test]
fn a_create_for_each_players_own_delay_fails_visibly_on_a_bridge_that_does_not_know_it() {
    let refused = reply(400, &old_bridge_refusal(), 201).unwrap_err();
    assert_eq!(refused.as_str(), "invalid_request");
    // Asked for the option, it is the option that is missing; it is never
    // retried without it, so the player is told.
    assert_eq!(
        create_failure(refused, true).as_str(),
        "own_delay_unsupported"
    );
    // The shared delay asked for nothing, so the refusal stays what it was.
    let refused = reply(400, &old_bridge_refusal(), 201).unwrap_err();
    assert_eq!(create_failure(refused, false).as_str(), "invalid_request");
    // Every other failure keeps its own word, with or without the option.
    for code in [
        "room_limit",
        "unsupported_build",
        "invalid_name",
        "unavailable",
        "http_502",
    ] {
        assert_eq!(
            create_failure(Failure::Bridge(Refusal::Reason(code.into())), true).as_str(),
            code
        );
    }
}

#[tokio::test]
async fn own_delay_requires_fresh_confirmation_of_every_optional_field_sent() {
    use std::sync::atomic::{AtomicU8, Ordering};
    let dir = std::env::temp_dir().join(format!("sf4-net-rooms-gated-{}", std::process::id()));
    let mode = Arc::new(AtomicU8::new(1));
    let (origin, reads) = capabilities_server(mode.clone()).await;
    let public = ember_protocol::SigningIdentity::from_seed(&zeroize::Zeroizing::new([9; 32]))
        .unwrap()
        .public_key()
        .to_b64u();
    let pin = Builtin {
        bridge_id: ember_protocol::encoding::prefixed_id("brg", [9; 16]),
        origin,
        display_name: "Bridge".into(),
        keys: vec![("k9".into(), public)],
    };
    let shared = shared_pinning(&dir, std::slice::from_ref(&pin));
    let command = |steam_room_key| CreateRoom {
        name: "Friendly matches".to_owned(),
        capacity: 8,
        build_id: "b1".to_owned(),
        region: None,
        area: None,
        own_delay: true,
        game: Some(Game::Sfxt),
        steam_room_key,
    };
    let key = SteamRoomKey::parse(&"ab".repeat(32)).unwrap();
    let refused = || {
        Failure::Bridge(Refusal::Error(
            ember_protocol::api::ErrorCode::InvalidRequest,
        ))
    };
    // The bridge lists no `rooms.sfxt_steam`, so the key it refused cannot be
    // confirmed still read: the create keeps its refusal.
    assert_eq!(
        refuse_create(
            &shared,
            &pin.bridge_id,
            refused(),
            &command(Some(key.clone()))
        )
        .await
        .as_str(),
        "invalid_request"
    );
    assert_eq!(reads.load(Ordering::SeqCst), 1);
    // A fresh positive answer can also advertise an unused field (area).
    mode.store(5, Ordering::SeqCst);
    assert_eq!(
        refuse_create(
            &shared,
            &pin.bridge_id,
            refused(),
            &command(Some(key.clone()))
        )
        .await
        .as_str(),
        "own_delay_unsupported"
    );
    // A create that attached no new field is worded as ever.
    assert_eq!(
        refuse_create(&shared, &pin.bridge_id, refused(), &command(None))
            .await
            .as_str(),
        "own_delay_unsupported"
    );
    // A refusal that is not malformed keeps its word whatever was attached.
    let full = Failure::Bridge(Refusal::Reason("room_full".into()));
    assert_eq!(
        refuse_create(&shared, &pin.bridge_id, full, &command(Some(key)))
            .await
            .as_str(),
        "room_full"
    );
    assert_eq!(reads.load(Ordering::SeqCst), 2);
    let _ = std::fs::remove_dir_all(dir);
}

#[test]
fn a_refusal_keeps_the_bridges_reason() {
    let refusal = |code: &str, reason: Option<&str>| {
        let details = reason.map_or(json!({}), |reason| json!({ "reason": reason }));
        serde_json::to_vec(&json!({ "error": {
            "code": code, "message": "m", "retryable": false, "request_id": "req_1", "details": details,
        }}))
        .unwrap()
    };
    assert_eq!(REASONS.len(), 19);
    assert!(REASONS.contains(&DOOR_REFUSED));
    assert!(REASONS.contains(&"room_locked"));
    assert!(REASONS.contains(&"steam_required") && REASONS.contains(&"account_required"));
    for reason in REASONS {
        let body = refusal("stale_revision", Some(reason));
        assert_eq!(reply(409, &body, 201).unwrap_err().as_str(), reason);
    }
    // A room limit that names whose limit it is: the player's own room or
    // their network's. A cause the game does not know leaves `room_limit`.
    let caused = |cause: &str| {
        serde_json::to_vec(&json!({ "error": {
            "code": "stale_revision", "message": "m", "retryable": false, "request_id": "req_1",
            "details": { "reason": ROOM_LIMIT, "cause": cause },
        }}))
        .unwrap()
    };
    for (cause, code) in [
        (LIMIT_OWN_ROOM, "room_limit_own_room"),
        (LIMIT_NETWORK, "room_limit_network"),
        ("something_new", "room_limit"),
    ] {
        assert_eq!(reply(409, &caused(cause), 201).unwrap_err().as_str(), code);
    }
    // A cause on another reason is not read.
    let body = serde_json::to_vec(&json!({ "error": {
        "code": "stale_revision", "message": "m", "retryable": false, "request_id": "req_1",
        "details": { "reason": ROOM_FULL, "cause": LIMIT_OWN_ROOM },
    }}))
    .unwrap();
    assert_eq!(reply(409, &body, 201).unwrap_err().as_str(), "room_full");
    // A reason the game does not know takes no cause, even when the two
    // spell a known one: `room` and `full` are not `room_full`.
    for (reason, cause) in [("room", "full"), ("room", "limit_network")] {
        let body = serde_json::to_vec(&json!({ "error": {
            "code": "stale_revision", "message": "m", "retryable": false, "request_id": "req_1",
            "details": { "reason": reason, "cause": cause },
        }}))
        .unwrap();
        assert_eq!(
            reply(409, &body, 201).unwrap_err().as_str(),
            "stale_revision"
        );
    }
    // The reason wins over the status, so a missing room is not "no rooms".
    let body = refusal("not_found", Some(ROOM_NOT_FOUND));
    assert_eq!(
        reply(404, &body, 201).unwrap_err().as_str(),
        "room_not_found"
    );
    // A reason the game does not know falls back to the error code.
    let body = refusal("forbidden", Some("something_new"));
    assert_eq!(reply(403, &body, 201).unwrap_err().as_str(), "forbidden");
    let body = refusal("rate_limited", None);
    assert_eq!(reply(429, &body, 201).unwrap_err().as_str(), "rate_limited");
    let body = refusal("unauthenticated", None);
    assert_eq!(
        reply(401, &body, 201).unwrap_err().as_str(),
        "unauthenticated"
    );
    // A bridge without the feature answers 404 with no room reason, or
    // with no JSON at all.
    let body = refusal("not_found", None);
    assert_eq!(
        reply(404, &body, 200).unwrap_err().as_str(),
        "rooms_unavailable"
    );
    assert_eq!(
        reply(404, b"", 200).unwrap_err().as_str(),
        "rooms_unavailable"
    );
    assert_eq!(reply(502, b"", 200).unwrap_err().as_str(), "http_502");
    assert_eq!(
        reply(200, b"{\"rooms\":[]}", 200).unwrap(),
        json!({ "rooms": [] })
    );
    // Only the success status counts as success.
    assert_eq!(reply(200, b"{}", 201).unwrap_err().as_str(), "http_200");
}

#[test]
fn a_create_carries_the_area_only_to_a_bridge_that_reads_it() {
    let room = Room {
        name: "Friendly matches",
        capacity: 8,
        build: "b1",
        own_delay: false,
        area: Some(Area::SouthAmerica),
        game: Game::Usf4,
        steam_room_key: None,
    };
    let sent = |offered: play::Features, region| {
        serde_json::to_value(create_command(&room, region, &offered).unwrap()).unwrap()
    };
    let older = sent(play::Features::default(), Some("use1"));
    assert_eq!(
        older,
        json!({ "name": "Friendly matches", "capacity": 8, "build_id": "b1", "region": "use1" })
    );
    let reads = play::Features {
        room_area: true,
        ..play::Features::default()
    };
    let placed = sent(reads.clone(), Some("use1"));
    assert_eq!(
        (&placed["area"], &placed["region"]),
        (&json!("sam"), &json!("use1"))
    );
    // A hidden area, or no known relay, leaves its field out.
    let hidden = Room { area: None, ..room };
    let command = create_command(&hidden, None, &reads).unwrap();
    assert_eq!((command.area, command.region), (None, None));
    // The name is checked whatever the bridge offers.
    let unnamed = Room { name: "", ..hidden };
    assert_eq!(
        create_command(&unnamed, None, &reads).unwrap_err().as_str(),
        "invalid_name"
    );
}

#[test]
fn a_ticket_asks_for_badges_only_from_a_bridge_that_offers_ranking() {
    let endpoint = "ab".repeat(32);
    let ask = |offered| {
        serde_json::to_value(ticket_request(&endpoint, "b1", Game::Usf4, offered, None).unwrap())
            .unwrap()
    };
    let older = ask(play::Features::default());
    assert_eq!(older, json!({ "endpoint_id": endpoint, "build_id": "b1" }));
    let ranking = ask(play::Features {
        ranking: true,
        ..play::Features::default()
    });
    assert_eq!(ranking["skill_badge"], json!(true));
    assert_eq!(ranking["developer_badge"], json!(true));
    assert!(ranking.get("card").is_none());
}

#[test]
fn a_ticket_asks_for_a_card_token_only_from_a_bridge_that_lists_levels() {
    let endpoint = "ab".repeat(32);
    let ask = |offered| {
        serde_json::to_value(ticket_request(&endpoint, "b1", Game::Usf4, offered, None).unwrap())
            .unwrap()
    };
    let levels = ask(play::Features {
        levels: true,
        ..play::Features::default()
    });
    assert_eq!(levels["card"], json!(true));
    // The class and the mark are a different feature's fields.
    assert!(levels.get("skill_badge").is_none() && levels.get("developer_badge").is_none());
    let friends_only = ask(play::Features {
        friends: true,
        ..play::Features::default()
    });
    assert!(friends_only.get("card").is_none());
    let both = ask(play::Features {
        ranking: true,
        levels: true,
        ..play::Features::default()
    });
    assert_eq!(both["card"], json!(true));
    assert_eq!(both["skill_badge"], json!(true));
}

// The game is told a room's bridge takes reports beside the admission,
// which is otherwise answered as the bridge sent it.
#[test]
fn an_admission_says_whether_its_bridge_takes_reports() {
    let room_id = "0123456789abcdef0123456789abcdef";
    let ember_id = ember_protocol::SigningIdentity::from_seed(&zeroize::Zeroizing::new([4; 32]))
        .unwrap()
        .ember_id()
        .to_string();
    let admission: RoomAdmission = serde_json::from_value(json!({
        "room": { "room_id": room_id, "name": "Friendly matches", "build_id": "b1", "members": 1,
            "capacity": 4, "tables_playing": 0, "region": "use1", "created_at": 1 },
        "invitation": "sf4e3:x",
        "ticket": { "kid": "k1", "signature": "s", "ticket": { "version": 1, "bridge_id": "brg_x",
            "room_id": room_id, "ember_id": ember_id, "endpoint_id": "ab".repeat(32),
            "issued_at": 1, "expires_at": 2 } },
    }))
    .unwrap();
    let answer = |reports| {
        to_json(&Admitted {
            admission: &admission,
            reports,
        })
        .unwrap()
    };
    let plain = answer(false);
    assert_eq!(plain, to_json(&admission).unwrap());
    let taken = answer(true);
    assert_eq!(taken["reports"], json!(true));
    let mut without = taken.clone();
    without.as_object_mut().unwrap().remove("reports");
    assert_eq!(without, plain);
}

#[test]
fn the_listing_asks_for_details() {
    assert_eq!(
        list_path("build-1", Game::Usf4).unwrap(),
        "/v1/rooms?build_id=build-1&detail=1"
    );
    assert_eq!(
        list_path("a b", Game::Usf4).unwrap(),
        "/v1/rooms?build_id=a%20b&detail=1"
    );
    assert!(list_path("", Game::Usf4).is_err());
    assert_eq!(
        list_path("sfxt/1/abc", Game::Sfxt).unwrap(),
        "/v1/rooms?build_id=sfxt%2F1%2Fabc&detail=1&game=sfxt&mismatch=1"
    );
}

#[test]
fn a_listing_names_its_game_and_only_sfxt_asks_for_other_builds() {
    assert_eq!(
        list_path("build-1", Game::Usf4).unwrap(),
        "/v1/rooms?build_id=build-1&detail=1"
    );
    assert_eq!(
        list_path("build-1", Game::Sfv).unwrap(),
        "/v1/rooms?build_id=build-1&detail=1&game=sfv"
    );
    assert_eq!(
        list_path("build-1", Game::Sfxt).unwrap(),
        "/v1/rooms?build_id=build-1&detail=1&game=sfxt&mismatch=1"
    );
}

/// An SFV Ember build ID, which holds slashes.
const SFV_BUILD: &str = "sfv-ember/13173604/0.2/8dafe602f7615d90";

#[test]
fn an_sfv_listing_names_its_game_and_an_sf4_one_does_not() {
    // SF4 Ember's own build ID, a SHA-256, asks exactly what it did.
    let sf4 = "0f".repeat(32);
    assert_eq!(
        list_path(&sf4, Game::Usf4).unwrap(),
        format!("/v1/rooms?build_id={sf4}&detail=1")
    );
    assert_eq!(
        list_path(SFV_BUILD, Game::Sfv).unwrap(),
        "/v1/rooms?build_id=sfv-ember%2F13173604%2F0.2%2F8dafe602f7615d90&detail=1&game=sfv"
    );
}

#[test]
fn requests_name_their_game_only_when_it_is_not_sf4() {
    let sf4 = request(json!({ "op": "room_list", "bridge_id": "brg_x", "build": "b1" }));
    let Request::RoomList { game, .. } = &sf4 else {
        panic!("a listing");
    };
    assert_eq!(*game, Game::Usf4);
    // An explicit default is read and not written back.
    let explicit =
        request(json!({ "op": "room_list", "bridge_id": "brg_x", "build": "b1", "game": "usf4" }));
    assert_eq!(
        serde_json::to_value(&explicit).unwrap(),
        json!({ "op": "room_list", "bridge_id": "brg_x", "build": "b1" })
    );
    for value in [
        json!({ "op": "room_list", "bridge_id": "brg_x", "build": SFV_BUILD, "game": "sfv" }),
        json!({ "op": "room_create", "bridge_id": "brg_x", "name": "Friendly matches", "capacity": 8, "build": SFV_BUILD, "game": "sfv" }),
        json!({ "op": "room_ticket", "bridge_id": "brg_x", "room_id": "0123456789abcdef0123456789abcdef", "build": SFV_BUILD, "game": "sfv" }),
    ] {
        assert_eq!(serde_json::to_value(request(value.clone())).unwrap(), value);
    }
    // Only a string is a game, and only one of the protocol's: a request
    // that names another is refused as it is read.
    let bad = json!({ "op": "room_list", "bridge_id": "brg_x", "build": "b1", "game": 1 });
    assert!(serde_json::from_value::<Request>(bad).is_err());
    let unknown = json!({ "op": "room_list", "bridge_id": "brg_x", "build": "b1", "game": "sf6" });
    assert!(serde_json::from_value::<Request>(unknown).is_err());
}

#[test]
fn an_sfv_ticket_and_create_carry_the_game_and_sf4_ones_do_not() {
    let endpoint = "ab".repeat(32);
    let ask = |offered| {
        serde_json::to_value(
            ticket_request(&endpoint, SFV_BUILD, Game::Sfv, offered, None).unwrap(),
        )
        .unwrap()
    };
    assert_eq!(
        ask(play::Features::default()),
        json!({ "endpoint_id": endpoint, "build_id": SFV_BUILD, "game": "sfv" })
    );
    let ranking = ask(play::Features {
        ranking: true,
        ..play::Features::default()
    });
    assert_eq!(ranking["game"], "sfv");
    let room = |game| Room {
        name: "Friendly matches",
        capacity: 8,
        build: SFV_BUILD,
        own_delay: false,
        area: None,
        game,
        steam_room_key: None,
    };
    let sent = |game| {
        let offered = play::Features::default();
        serde_json::to_string(&create_command(&room(game), Some("euc1"), &offered).unwrap())
            .unwrap()
    };
    assert_eq!(
        sent(Game::Usf4),
        r#"{"name":"Friendly matches","capacity":8,"build_id":"sfv-ember/13173604/0.2/8dafe602f7615d90","region":"euc1"}"#
    );
    assert_eq!(
        sent(Game::Sfv),
        r#"{"name":"Friendly matches","capacity":8,"build_id":"sfv-ember/13173604/0.2/8dafe602f7615d90","region":"euc1","game":"sfv"}"#
    );
}

#[test]
fn builds_and_room_ids_are_checked_before_any_request() {
    assert_eq!(build_query("build-1.2_x~").unwrap(), "build-1.2_x~");
    assert_eq!(build_query("a b&c=d/e").unwrap(), "a%20b%26c%3Dd%2Fe");
    for bad in ["", "caf\u{e9}", &"b".repeat(MAX_BUILD + 1)] {
        assert_eq!(build_query(bad).unwrap_err().as_str(), "invalid_request");
    }
    assert!(build_query(&"b".repeat(MAX_BUILD)).is_ok());
    assert!(check_room_id("0123456789abcdef0123456789abcdef").is_ok());
    for bad in ["", "../v1/links", "0123456789ABCDEF0123456789ABCDEF", "abc"] {
        assert!(check_room_id(bad).is_err(), "{bad}");
    }
}

#[test]
fn a_create_carries_a_steam_room_key_only_to_an_offering_bridge_for_sfxt() {
    let key = SteamRoomKey::parse(&"ab".repeat(32)).unwrap();
    let key_text = key.as_str();
    let room = |game, steam_room_key| Room {
        name: "Friendly matches",
        capacity: 8,
        build: "b1",
        own_delay: false,
        area: None,
        game,
        steam_room_key,
    };
    let features = |steam_room| play::Features {
        steam_room,
        ..play::Features::default()
    };
    // An older bridge gets the SFxT create it always did, without the key.
    let stripped = create_command(&room(Game::Sfxt, Some(&key)), None, &features(false)).unwrap();
    assert_eq!(
        serde_json::to_value(&stripped).unwrap(),
        json!({ "name": "Friendly matches", "capacity": 8, "build_id": "b1", "game": "sfxt" })
    );
    // A bridge that lists the feature gets the key, and only for SFxT.
    let carried = create_command(&room(Game::Sfxt, Some(&key)), None, &features(true)).unwrap();
    assert_eq!(
        serde_json::to_value(&carried).unwrap(),
        json!({
            "name": "Friendly matches", "capacity": 8, "build_id": "b1", "game": "sfxt",
            "steam_room_key": key_text,
        })
    );
    assert!(carried.check().is_ok());
    for game in [Game::Usf4, Game::Sfv] {
        for offered in [features(false), features(true)] {
            assert_eq!(
                create_command(&room(game, Some(&key)), None, &offered)
                    .unwrap_err()
                    .as_str(),
                "invalid_request"
            );
        }
    }
    // A room without a key asks for nothing new.
    let plain = create_command(&room(Game::Sfxt, None), None, &features(true)).unwrap();
    assert!(
        serde_json::to_value(&plain)
            .unwrap()
            .get("steam_room_key")
            .is_none()
    );
}

#[test]
fn a_ticket_carries_a_steam_room_key_only_to_an_offering_bridge_for_sfxt() {
    let endpoint = "ab".repeat(32);
    let key = SteamRoomKey::parse(&"cd".repeat(32)).unwrap();
    let key_text = key.as_str();
    let features = |steam_room| play::Features {
        steam_room,
        ..play::Features::default()
    };
    let ask = |game, steam_room_key, offered: play::Features| {
        ticket_request(&endpoint, "b1", game, offered, steam_room_key)
    };
    let stripped =
        serde_json::to_value(ask(Game::Sfxt, Some(&key), features(false)).unwrap()).unwrap();
    assert_eq!(
        stripped,
        json!({ "endpoint_id": endpoint, "build_id": "b1", "game": "sfxt" })
    );
    let carried = ask(Game::Sfxt, Some(&key), features(true)).unwrap();
    assert_eq!(
        serde_json::to_value(&carried).unwrap(),
        json!({
            "endpoint_id": endpoint, "build_id": "b1", "game": "sfxt",
            "steam_room_key": key_text,
        })
    );
    for game in [Game::Usf4, Game::Sfv] {
        for offered in [features(false), features(true)] {
            assert_eq!(
                ask(game, Some(&key), offered).unwrap_err().as_str(),
                "invalid_request"
            );
        }
    }
    let plain = ask(Game::Sfxt, None, features(true)).unwrap();
    assert!(
        serde_json::to_value(&plain)
            .unwrap()
            .get("steam_room_key")
            .is_none()
    );
}
