use serde_json::json;

use super::*;

/// The capabilities name the archive's listing: beside the bucket on the
/// host that serves it, whatever that host is.
#[test]
fn the_archive_names_where_it_lists_its_games() {
    let archive = |bucket: &str, public_base: &str| Archive {
        endpoint: "http://127.0.0.1:9400".into(),
        bucket: bucket.into(),
        region: default_region(),
        access_key: "key".into(),
        public_base: public_base.into(),
    };
    let staging = archive("replays", "https://bridge-staging.example/archive/replays");
    assert_eq!(
        staging.listing_url().as_deref(),
        Some("https://bridge-staging.example/archive/v1/archive")
    );
    let own_site = archive("replays-live", "https://archive.example/replays-live");
    assert_eq!(
        own_site.listing_url().as_deref(),
        Some("https://archive.example/v1/archive")
    );
    assert_eq!(
        archive("other", "https://s3.example/replays").listing_url(),
        None
    );
}

/// Whether a configuration with one connection of `kind` and these extra
/// settings is accepted.
fn validated(
    kind: &str,
    extra: serde_json::Value,
    loopback: bool,
    allow_private_webhooks: bool,
) -> Result<(), String> {
    let mut connection = json!({
        "id": "bm-partner", "kind": kind, "environment": "staging", "display_name": "BluMint",
    });
    connection
        .as_object_mut()
        .unwrap()
        .extend(extra.as_object().unwrap().clone());
    let config: Config = serde_json::from_value(json!({
        "bridge_id": ember_protocol::encoding::prefixed_id("brg", [7; 16]),
        "display_name": "Test bridge",
        "origin": "https://bridge.example",
        "listen": "127.0.0.1:0",
        "database": "bridge.sqlite3",
        "secrets": "secrets.json",
        "allow_loopback_http": loopback,
        "allow_private_webhooks": allow_private_webhooks,
        "tenants": [{ "id": "bm", "name": "BluMint", "connections": [connection] }],
    }))
    .unwrap();
    config.validate()
}

fn with_api_base(kind: &str, api_base: &str, loopback: bool) -> Result<(), String> {
    validated(kind, json!({ "api_base": api_base }), loopback, false)
}

fn with_settings(kind: &str, settings: serde_json::Value) -> Result<(), String> {
    validated(kind, settings, false, false)
}

/// A direct connection with this `results_url`.
fn with_results_url(url: &str, allow_private_webhooks: bool) -> Result<(), String> {
    validated(
        "direct",
        json!({ "results_url": url }),
        false,
        allow_private_webhooks,
    )
}

#[test]
fn a_connections_api_is_an_https_origin_and_api() {
    assert!(with_api_base(BLUMINT, "https://staging.blumint.io/api", false).is_ok());
    for refused in [
        "http://staging.blumint.io/api",
        "http://127.0.0.1:9000/api",
        "https://staging.blumint.io/api/",
        "https://staging.blumint.io/v2/api",
        "https://user:pass@staging.blumint.io/api",
        "https://staging.blumint.io/api?key=1",
        "https://staging.blumint.io",
    ] {
        assert!(with_api_base(BLUMINT, refused, false).is_err(), "{refused}");
    }
    // Local tests may use loopback http, and nothing else.
    assert!(with_api_base(BLUMINT, "http://127.0.0.1:9000/api", true).is_ok());
    assert!(with_api_base(BLUMINT, "http://staging.blumint.io/api", true).is_err());
    // A kind that calls no API takes none.
    assert!(with_api_base("direct", "https://staging.blumint.io/api", false).is_err());
}

#[test]
fn blumints_lookup_disputes_and_results_are_fixed_by_its_kind() {
    assert!(with_settings(BLUMINT, json!({})).is_ok());
    for chosen in [
        json!({ "discord_lookup": true }),
        json!({ "lookup_sites": ["challonge"] }),
        json!({ "disputes": "restart" }),
        json!({ "disputes": "review" }),
        json!({ "results_url": "https://bot.example/results" }),
    ] {
        assert!(with_settings(BLUMINT, chosen.clone()).is_err(), "{chosen}");
    }
    // A mock connection, for local testing, may set all of them.
    let all = json!({
        "discord_lookup": true, "disputes": "restart",
        "results_url": "https://bot.example/results",
        "rooms": { "max_open": 8 },
    });
    for kind in ["direct", "mock"] {
        assert!(with_settings(kind, all.clone()).is_ok(), "{kind}");
    }
}

#[test]
fn only_a_blumint_connection_seats_by_claim() {
    assert!(with_settings(BLUMINT, json!({ "seating": "by_claim" })).is_ok());
    assert!(with_settings(BLUMINT, json!({ "seating": "linked" })).is_ok());
    for kind in ["direct", "mock"] {
        assert!(
            with_settings(kind, json!({ "seating": "by_claim" })).is_err(),
            "{kind}"
        );
        assert!(
            with_settings(kind, json!({ "seating": "linked" })).is_ok(),
            "{kind}"
        );
    }
}

#[test]
fn a_results_url_follows_the_rules_of_a_webhook_url() {
    assert!(with_results_url("https://bot.example/ember/results", false).is_ok());
    let too_long = format!("https://bot.example/{}", "a".repeat(2100));
    for refused in [
        "http://bot.example/results",
        "https://user:secret@bot.example/results",
        "https://bot.example:8443/results",
        "https://bot.example/results#fragment",
        "https://127.0.0.1/results",
        "https://169.254.169.254/results",
        "not a url",
        too_long.as_str(),
    ] {
        assert!(with_results_url(refused, false).is_err(), "{refused}");
    }
    // Local receivers are for tests only; metadata addresses and
    // credentials stay refused.
    assert!(with_results_url("http://127.0.0.1:9000/results", true).is_ok());
    assert!(with_results_url("https://bot.example:8443/results", true).is_ok());
    assert!(with_results_url("http://169.254.169.254/results", true).is_err());
    assert!(with_results_url("http://user:secret@127.0.0.1:9000/results", true).is_err());
}

#[test]
fn a_connection_looks_up_only_sites_the_bridge_has() {
    let config = |lookup_sites: serde_json::Value| -> Result<(), String> {
        let site: serde_json::Value = serde_json::from_slice(
            &std::fs::read(concat!(
                env!("CARGO_MANIFEST_DIR"),
                "/deploy/sites/challonge.json"
            ))
            .unwrap(),
        )
        .unwrap();
        let config: Config = serde_json::from_value(json!({
            "bridge_id": ember_protocol::encoding::prefixed_id("brg", [7; 16]),
            "display_name": "Test bridge", "origin": "https://bridge.example", "listen": "127.0.0.1:0",
            "database": "bridge.sqlite3", "secrets": "secrets.json",
            "integration_secrets": "integrations.json",
            "sign_in_sites": [site],
            "tenants": [{ "id": "t", "name": "T", "connections": [{
                "id": "bot", "kind": "direct", "environment": "staging", "display_name": "Bot",
                "lookup_sites": lookup_sites,
            }] }],
        }))
        .unwrap();
        config.validate()
    };
    assert!(config(json!(["challonge"])).is_ok());
    assert!(config(json!(["startgg"])).is_err());
}

#[test]
fn replays_are_kept_at_least_thirty_days() {
    let retention = |days: u64| {
        let mut config: Config = serde_json::from_value(json!({
            "bridge_id": ember_protocol::encoding::prefixed_id("brg", [7; 16]),
            "display_name": "Test bridge", "origin": "https://bridge.example", "listen": "127.0.0.1:0",
            "database": "bridge.sqlite3", "secrets": "secrets.json", "tenants": [],
        }))
        .unwrap();
        assert!(config.replay_retention.is_none(), "kept forever by default");
        config.replay_retention = Some(ReplayRetention { days, backup: None });
        config.validate()
    };
    for accepted in [30, 365] {
        assert!(retention(accepted).is_ok(), "{accepted}");
    }
    for refused in [0, 29] {
        assert!(retention(refused).is_err(), "{refused}");
    }
}

#[test]
fn a_connections_open_rooms_are_one_to_sixty_four() {
    let rooms =
        |max_open: u32| with_settings("direct", json!({ "rooms": { "max_open": max_open } }));
    for accepted in [1, 8, 64] {
        assert!(rooms(accepted).is_ok(), "{accepted}");
    }
    for refused in [0, 65] {
        assert!(rooms(refused).is_err(), "{refused}");
    }
}
