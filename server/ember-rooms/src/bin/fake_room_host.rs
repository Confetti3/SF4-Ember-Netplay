//! A stand-in for `sf4e-room-host`, used only by the supervisor's tests.
//!
//! It speaks the child protocol (see `ember_rooms::protocol`) and behaves
//! according to the room name in its configuration line:
//!
//! - `exit-early`: exits with status 3 at once.
//! - `no-hosted`: reads stdin and never reports `hosted`.
//! - `garbage`: prints a line that is not JSON instead of `hosted`.
//! - `garbage-late`: reports `hosted`, then prints a line that is not JSON.
//! - `oversize`: reports `hosted`, then prints a line over 128 KiB.
//! - `status-first`: prints a `status` before `hosted`.
//! - `ignore-stdin`: reports `hosted`, then ignores the close request.
//! - `unknown-types`: prints messages of unknown type around `hosted`.
//! - `members:<n>`: reports `hosted` and `n` members, `n / 2` playing tables
//!   and one banned id, `banned-<n>`.
//! - `repeat-status`: reports `hosted`, then the same status of two members
//!   three times, and two seconds later one of three members.
//! - `occupied-then-empty`: reports `hosted`, one member, then none.
//! - `last-member-left`: like `occupied-then-empty`, then says `closed` on its
//!   own and exits 0 half a second later, whatever its stdin does.
//! - `details`: reports `hosted`, then one member with listing details, an
//!   unknown key among them.
//! - `bad-details`: reports `hosted`, then one member with details that are
//!   not an object, then a larger one than allowed, then none.
//! - `deep-details`: reports `hosted`, then one member whose details nest 200
//!   arrays deep, past the JSON parser's own recursion limit.
//! - `games`: reports `hosted`, then one member and two won games.
//! - `echo-silenced`: reports `hosted` and one member, then answers each
//!   `silenced` line it reads with a status whose details say `{ "silenced":
//!   [accounts] }`, so a test can see what the supervisor wrote.
//! - `max-status`: reports `hosted`, then the largest valid status: 512 banned
//!   Ember IDs and an invitation of 4096 bytes.
//! - `too-many-bans`: like `max-status` with 513 banned IDs, which is a
//!   protocol error.
//! - anything else: reports `hosted` and zero members.
//!
//! When `FAKE_ROOM_HOST_PIDFILE` is set it writes its process id to that file
//! at start (tests that run the real supervisor binary use it).
//!
//! The ones that report `hosted` print `closed` and exit 0 when stdin closes.
//! The invitation echoes the configuration it was given (ports included), so tests can check
//! what the supervisor sent.
use std::{
    io::{BufRead, Write},
    process::ExitCode,
    time::Duration,
};

use serde_json::{Value, json};

fn send(message: &Value) {
    let mut out = std::io::stdout().lock();
    let _ = writeln!(out, "{message}");
    let _ = out.flush();
}

fn text<'a>(config: &'a Value, field: &str) -> &'a str {
    config[field].as_str().unwrap_or("")
}

/// A well-formed Ember ID (57 bytes) that differs for each `index` below 1024.
fn ember_id(index: usize) -> String {
    const SYMBOLS: &[u8] = b"abcdefghijklmnopqrstuvwxyz234567";
    let mut body = [b'a'; 51];
    body[0] = SYMBOLS[(index / 32) % 32];
    body[1] = SYMBOLS[index % 32];
    format!("emb1_{}a", String::from_utf8_lossy(&body))
}

fn wait_for_stdin_close() {
    let mut sink = String::new();
    let mut stdin = std::io::stdin().lock();
    while stdin.read_line(&mut sink).is_ok_and(|read| read > 0) {
        sink.clear();
    }
}

fn main() -> ExitCode {
    // A stray fake must not outlive a failed test run.
    std::thread::spawn(|| {
        std::thread::sleep(Duration::from_secs(120));
        std::process::exit(99);
    });
    let mut line = String::new();
    if std::io::stdin().lock().read_line(&mut line).is_err() {
        return ExitCode::FAILURE;
    }
    let Ok(config) = serde_json::from_str::<Value>(&line) else {
        return ExitCode::FAILURE;
    };
    // Lets a test find this process: it writes its id where it is told.
    if let Some(path) = std::env::var_os("FAKE_ROOM_HOST_PIDFILE") {
        let _ = std::fs::write(path, std::process::id().to_string());
    }
    let name = text(&config, "name").to_owned();
    let invitation = format!(
        "inv:{}:{}:{}:{}:{}:{}:{}:{}:{}:{}",
        text(&config, "room_id"),
        config["port"],
        config["coordination_port"],
        text(&config, "build_id"),
        text(&config, "creator"),
        text(&config, "bridge_id"),
        text(&config, "ticket_key"),
        text(&config, "ticket_kid"),
        text(&config, "helper"),
        config["capacity"],
    );
    // A room with its own delay says so in its invitation, so a test can see
    // what the supervisor passed on; any other room's invitation is unchanged.
    let invitation = if config["own_delay"] == true {
        format!("{invitation}:own-delay")
    } else {
        invitation
    };
    // So does a room of another game than SF4 Ember's.
    let invitation = match config.get("game") {
        Some(game) => format!("{invitation}:game-{}", game.as_str().unwrap_or("?")),
        None => invitation,
    };
    let hosted = json!({ "type": "hosted", "invitation": invitation, "region": "test" });
    let status = |members: u64, tables: u64, banned: Vec<String>| {
        json!({ "type": "status", "members": members, "tables_playing": tables,
                "invitation": invitation, "banned": banned })
    };
    match name.as_str() {
        "exit-early" => return ExitCode::from(3),
        "no-hosted" => {
            wait_for_stdin_close();
            return ExitCode::SUCCESS;
        }
        "garbage" => {
            println!("this is not json");
            wait_for_stdin_close();
            return ExitCode::SUCCESS;
        }
        "status-first" => {
            send(&status(0, 0, Vec::new()));
            wait_for_stdin_close();
            return ExitCode::SUCCESS;
        }
        _ => {}
    }
    if name == "unknown-types" {
        send(&json!({ "type": "future-thing", "payload": [1, 2, 3] }));
    }
    send(&hosted);
    match name.as_str() {
        "garbage-late" => println!("{{ nope"),
        "oversize" => {
            let long = "x".repeat(140_000);
            send(&json!({ "type": "status", "members": 0, "invitation": long }));
        }
        "ignore-stdin" => {
            send(&status(0, 0, Vec::new()));
            // Sleep until the self-destruct thread ends the process.
            loop {
                std::thread::sleep(Duration::from_secs(1));
            }
        }
        "unknown-types" => {
            send(&json!({ "type": "future-thing" }));
            send(&status(0, 0, Vec::new()));
        }
        "repeat-status" => {
            for _ in 0..3 {
                send(&status(2, 1, vec!["banned-2".to_owned()]));
            }
            std::thread::sleep(Duration::from_secs(2));
            send(&status(3, 1, vec!["banned-2".to_owned()]));
        }
        "occupied-then-empty" => {
            send(&status(1, 0, Vec::new()));
            send(&status(0, 0, Vec::new()));
        }
        "last-member-left" => {
            send(&status(1, 0, Vec::new()));
            send(&status(0, 0, Vec::new()));
            send(&json!({ "type": "closed", "reason": "last_member_left" }));
            // The real host takes a moment to close the room before it exits.
            std::thread::sleep(Duration::from_millis(500));
            return ExitCode::SUCCESS;
        }
        "details" => send(&json!({
            "type": "status", "members": 1, "tables_playing": 0, "invitation": invitation,
            "details": { "name": "Renamed", "capacity": 6, "locked": true,
                "host_name": "Kate", "fighters": [3, 255], "set_format": 3, "rotation": 1,
                "future": { "x": 1 } },
        })),
        "bad-details" => {
            for details in [json!("nope"), json!({ "name": "n".repeat(3000) })] {
                send(
                    &json!({ "type": "status", "members": 1, "invitation": invitation,
                    "details": details }),
                );
            }
            send(&status(1, 0, Vec::new()));
        }
        "deep-details" => {
            let (open, close) = ("[".repeat(200), "]".repeat(200));
            let line = format!(
                r#"{{"type":"status","members":1,"invitation":{invitation:?},"details":{{"fighters":{open}{close}}}}}"#
            );
            let mut out = std::io::stdout().lock();
            let _ = writeln!(out, "{line}");
            let _ = out.flush();
        }
        "games" => {
            let (one, two) = (ember_id(1), ember_id(2));
            send(&json!({
                "type": "status", "members": 1, "tables_playing": 0, "invitation": invitation,
                "games": [
                    { "table": 2, "generation": 5, "winner": one, "loser": two },
                    { "table": 0, "generation": 6, "winner": two, "loser": one },
                ],
            }));
        }
        "echo-silenced" => {
            send(&status(1, 0, Vec::new()));
            for line in std::io::stdin().lock().lines().map_while(Result::ok) {
                let Ok(order) = serde_json::from_str::<Value>(&line) else {
                    continue;
                };
                if order["type"] == "silenced" {
                    send(&json!({
                        "type": "status", "members": 1, "invitation": invitation,
                        "details": { "silenced": order["accounts"] },
                    }));
                }
            }
        }
        "max-status" | "too-many-bans" => {
            let count = if name == "max-status" { 512 } else { 513 };
            let banned: Vec<String> = (0..count).map(ember_id).collect();
            let full = format!("sf4e3:{}", "x".repeat(4090));
            send(
                &json!({ "type": "status", "members": 1, "tables_playing": 0,
                          "invitation": full, "banned": banned }),
            );
        }
        other => {
            let members = other
                .strip_prefix("members:")
                .and_then(|count| count.parse::<u64>().ok());
            match members {
                Some(count) => send(&status(count, count / 2, vec![format!("banned-{count}")])),
                None => send(&status(0, 0, Vec::new())),
            }
        }
    }
    wait_for_stdin_close();
    send(&json!({ "type": "closed", "reason": "stdin closed" }));
    ExitCode::SUCCESS
}
