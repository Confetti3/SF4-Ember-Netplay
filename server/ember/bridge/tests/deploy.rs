//! The deployed configurations in `deploy/`: each tenants file makes a valid
//! bridge configuration as `deploy/setup.sh` writes it (`ember-bridge
//! apply-tenants`, `Config::deployed`), and applies over the database of the
//! deployment before it.
mod common;

use common::Bridge;
use ember_bridge::{config::Config, config::Tenant, testing::reconfigured};
use serde_json::{Value, json};

const PRODUCTION: &str = include_str!("../deploy/tenants.json");
const STAGING: &str = include_str!("../deploy/tenants.staging.json");

fn tenants(json: &str) -> Vec<Tenant> {
    let value: Value = serde_json::from_str(json).unwrap();
    serde_json::from_value(value["tenants"].clone()).unwrap()
}

/// The tenants the production bridge was first deployed with.
const DEPLOYED: &str = r#"{ "tenants": [
    { "id": "blumint", "name": "BluMint", "connections": [
        { "id": "blumint-staging", "kind": "direct", "environment": "staging", "display_name": "BluMint (staging)" } ] },
    { "id": "ember", "name": "Ember", "connections": [
        { "id": "ember-test", "kind": "direct", "environment": "staging", "display_name": "Ember test" } ] }
] }"#;

/// Syncs `tenants` into the bridge's database, as a restart with them would.
async fn sync(bridge: &Bridge, tenants: Vec<Tenant>) -> bool {
    let state = reconfigured(
        bridge.state(),
        |config| {
            config.tenants = tenants;
            config.validate().unwrap();
        },
        Default::default(),
    );
    ember_bridge::sync_config(&state).await.is_ok()
}

/// A bridge.json as `ember-bridge init` writes it.
fn initial() -> Value {
    let config = Config::initial("brg_0dbc0598-2312-4ce3-9df8-e160330565e6".into());
    serde_json::to_value(config).unwrap()
}

fn deploy(installed: &Value, file: &str) -> Result<(Value, Config), String> {
    let (text, config) =
        Config::deployed(&serde_json::to_vec(installed).unwrap(), file.as_bytes())?;
    Ok((serde_json::from_slice(&text).unwrap(), config))
}

/// What setup.sh writes on a first install.
fn deployed_config(file: &str) -> Config {
    deploy(&initial(), file).unwrap().1
}

#[tokio::test]
async fn the_deployed_tenants_apply_over_the_first_deployment() {
    let bridge = Bridge::start_with(
        |config| config.tenants = tenants(DEPLOYED),
        Default::default(),
    )
    .await;
    assert!(sync(&bridge, tenants(PRODUCTION)).await);

    // A connection keeps its kind; BluMint's partner API is its own connection.
    let mut changed = tenants(DEPLOYED);
    changed[0].connections[0].kind = "blumint".into();
    assert!(!sync(&bridge, changed).await);
}

#[tokio::test]
async fn the_staging_tenants_apply_to_a_new_bridge() {
    // The staging file also names the sign-in sites its connections look up,
    // which setup.sh writes into the same configuration.
    let sites = deployed_config(STAGING).sign_in_sites;
    let bridge = Bridge::start_with(
        |config| {
            config.sign_in_sites = sites;
            config.integration_secrets = Some("unused-in-tests.json".into());
        },
        Default::default(),
    )
    .await;
    assert!(sync(&bridge, tenants(STAGING)).await);
}

#[test]
fn production_and_staging_are_separate_bridges() {
    let production = deployed_config(PRODUCTION);
    let staging = deployed_config(STAGING);

    // Production keeps its address and port; staging has its own.
    assert_eq!(production.origin, "https://bridge.embernetplay.link");
    assert_eq!(production.listen, "127.0.0.1:47820");
    assert_eq!(production.display_name, "Ember bridge");
    assert_eq!(staging.origin, "https://bridge-staging.embernetplay.link");
    assert_eq!(staging.listen, "127.0.0.1:47821");
    assert_eq!(staging.display_name, "Ember bridge (staging)");

    // One Discord application, each bridge with its own redirect; public
    // rooms only on production, where the room supervisor connects.
    let client_id = |config: &Config| config.discord.as_ref().unwrap().client_id.clone();
    assert_eq!(client_id(&production), client_id(&staging));
    assert!(staging.rooms.is_none());

    // Staging serves only staging connections, BluMint's through its partner API.
    let connections: Vec<_> = staging
        .tenants
        .iter()
        .flat_map(|tenant| &tenant.connections)
        .collect();
    assert!(connections.iter().all(|c| c.environment == "staging"));
    let (tenant, partner) = staging.connection("blumint-partner-staging").unwrap();
    assert_eq!(tenant.id, "blumint");
    assert_eq!(partner.kind, "blumint");
}

#[test]
fn a_deployment_keeps_the_bridge_and_turns_development_off() {
    let (first, _) = deploy(&initial(), STAGING).unwrap();
    assert_eq!(first["bridge_id"], initial()["bridge_id"]);
    for switch in [
        "allow_loopback_http",
        "allow_private_webhooks",
        "mock_browser",
    ] {
        assert_eq!(first[switch], json!(false), "{switch}");
    }
    // Applying the same file again changes nothing.
    let (again, _) = deploy(&first, STAGING).unwrap();
    assert_eq!(again, first);
}

/// A production bridge.json as the operator keeps it: the last deployment,
/// plus the keys set on the server under the blocks the tenants file names.
fn operated() -> Value {
    let (mut config, _) = deploy(&initial(), PRODUCTION).unwrap();
    config["rooms"] = json!({ "supervisor_url": "http://127.0.0.1:47830", "door": null });
    config["discord"]["guild_id"] = json!("1100000000000000001");
    config["discord"]["moderation"] = json!({ "role_ids": ["1100000000000000002"] });
    config["discord"]["supporters"] = json!({ "role_id": "1100000000000000003", "enabled": false });
    config["website"]["sessions_from"] = json!(1_800_000_000u64);
    config["trusted_proxies"] = json!(["192.0.2.1", "192.0.2.2"]);
    config
}

#[test]
fn a_deployment_keeps_operator_keys_under_shared_blocks() {
    let installed = operated();
    let (deployed, config) = deploy(&installed, PRODUCTION).unwrap();
    assert_eq!(deployed, installed);
    let discord = config.discord.unwrap();
    assert_eq!(discord.guild_id.as_deref(), Some("1100000000000000001"));
    assert_eq!(
        discord.moderation.unwrap().role_ids,
        ["1100000000000000002"]
    );
    assert!(!discord.supporters.unwrap().enabled);
    assert_eq!(config.website.unwrap().sessions_from, 1_800_000_000);
}

#[test]
fn the_tenants_file_decides_only_the_keys_it_names() {
    let laid = |tenants: Value| {
        let mut file: Value = serde_json::from_str(PRODUCTION).unwrap();
        file.as_object_mut()
            .unwrap()
            .extend(tenants.as_object().unwrap().clone());
        deploy(&operated(), &file.to_string()).unwrap().0
    };

    // A key it names wins, at any depth; the rest of the block stays.
    let changed = laid(json!({ "discord": {
        "client_id": "1546980049692135514",
        "supporters": { "role_id": "1100000000000000004" },
    } }));
    assert_eq!(
        changed["discord"]["supporters"],
        json!({ "role_id": "1100000000000000004", "enabled": false })
    );
    assert_eq!(changed["discord"]["guild_id"], "1100000000000000001");

    // Any other value replaces the installed one whole: null turns an
    // optional setting off, and an array is not merged.
    let off = laid(json!({
        "discord": { "client_id": "1546980049692135514", "moderation": null },
        "trusted_proxies": ["198.51.100.7"],
    }));
    assert_eq!(off["discord"]["moderation"], Value::Null);
    assert_eq!(off["discord"]["guild_id"], "1100000000000000001");
    assert_eq!(off["trusted_proxies"], json!(["198.51.100.7"]));
    let (_, config) = deploy(&off, PRODUCTION).unwrap();
    assert!(config.discord.unwrap().moderation.is_none());

    // A block the tenants file does not name stays as the operator left it.
    assert_eq!(off["rooms"], operated()["rooms"]);
}

#[test]
fn a_tenants_file_the_bridge_would_not_load_is_refused() {
    // A change only the database refuses, a connection changing kind, shows
    // at the restart instead (`the_deployed_tenants_apply_over_the_first_deployment`).
    let refused = |change: Value| {
        let mut file: Value = serde_json::from_str(STAGING).unwrap();
        file.as_object_mut()
            .unwrap()
            .extend(change.as_object().unwrap().clone());
        deploy(&initial(), &file.to_string()).unwrap_err()
    };
    assert_eq!(
        refused(json!({ "database": "elsewhere.sqlite3" })),
        r#"bridge.json has database "elsewhere.sqlite3"; this deployment expects "bridge.sqlite3""#
    );
    assert_eq!(
        refused(json!({ "origin": "http://bridge-staging.embernetplay.link" })),
        "origin must be a bare https origin"
    );
    assert!(refused(json!({ "unknown_setting": 1 })).starts_with("invalid configuration"));
    assert!(deploy(&initial(), "[]").is_err());
}
