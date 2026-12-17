//! `ember-bridge init <dir>`, `serve <config>`,
//! `credential <config> provider <connection> <label>` or
//! `credential <config> organizer <tenant> <label>`, `credentials <config>`
//! `revoke <config> <credential-id>`,
//! `blumint-register <config> <connection> [lookup|close|create ...]`
//! and `apply-tenants <config> <out>`.
use std::{
    io::{Read, Write},
    path::{Path, PathBuf},
    process::ExitCode,
};

use ember_bridge::{AppState, Clock, Config, Db, Keys, config, create_private};

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let runtime = match tokio::runtime::Builder::new_multi_thread()
        .enable_all()
        .build()
    {
        Ok(runtime) => runtime,
        Err(error) => return fail(&error.to_string()),
    };
    let result = match args
        .iter()
        .map(String::as_str)
        .collect::<Vec<_>>()
        .as_slice()
    {
        ["init", dir] => init(PathBuf::from(dir)),
        ["rehearse", backup, copy] => rehearse(Path::new(backup), Path::new(copy)),
        ["apply-tenants", path, out] => apply_tenants(Path::new(path), Path::new(out)),
        ["serve", path] => runtime.block_on(serve(PathBuf::from(path))),
        ["credential", path, "provider", connection, label] => runtime.block_on(credential(
            PathBuf::from(path),
            Some(connection.to_string()),
            None,
            label,
        )),
        ["credential", path, "organizer", tenant, label] => runtime.block_on(credential(
            PathBuf::from(path),
            None,
            Some(tenant.to_string()),
            label,
        )),
        ["credentials", path] => runtime.block_on(credentials(PathBuf::from(path))),
        ["revoke", path, id] => runtime.block_on(revoke(PathBuf::from(path), id)),
        ["blumint-register", path, connection, names @ ..] => runtime.block_on(async {
            // ember-bridge blumint-register <bridge.json> <connection> [lookup|close|create ...]
            let callbacks = ember_bridge::BluMintCallbacks::parse(names)?;
            let state = open(Path::new(path))?;
            ember_bridge::sync_config(&state)
                .await
                .map_err(|error| error.message.to_string())?;
            let kept = ember_bridge::register_blumint(&state, connection, &callbacks).await?;
            println!("BluMint now calls this bridge for {connection}: {callbacks}.");
            for id in kept {
                println!(
                    "Earlier callback credential {id} stays valid for the callbacks not registered here; revoke it once BluMint calls them elsewhere."
                );
            }
            Ok(())
        }),
        ["invite", path, rest @ ..] if rest.len() <= 2 => runtime.block_on(async {
            // ember-bridge invite <bridge.json> [count] [note]
            let count = match rest.first() {
                Some(count) => count.parse::<usize>().ok().filter(|n| (1..=50).contains(n)),
                None => Some(1),
            }
            .ok_or("count is 1 to 50")?;
            let state = open(Path::new(path))?;
            let note = rest.get(1).map(|note| note.to_string());
            for code in ember_bridge::make_invites(&state, count, note)
                .await
                .map_err(|error| error.message.to_string())?
            {
                println!("{code}");
            }
            eprintln!("Each invite works once: an organizer redeems it in Ember under Ember ID › Tournament organizer.");
            Ok(())
        }),
        ["organizers", path] => runtime.block_on(async {
            let state = open(Path::new(path))?;
            for (ember_id, since, note) in ember_bridge::list_organizers(&state)
                .await
                .map_err(|error| error.message.to_string())?
            {
                println!(
                    "{ember_id}  {}  {}",
                    ember_protocol::event::rfc3339(since),
                    note.unwrap_or_default()
                );
            }
            Ok(())
        }),
        ["organizer-add", path, ember_id, rest @ ..] if rest.len() <= 1 => runtime.block_on(async {
            let state = open(Path::new(path))?;
            let note = rest.first().map(|note| note.to_string());
            let added = ember_bridge::add_organizer(&state, ember_id, note)
                .await
                .map_err(|error| error.message.to_string())?;
            println!("{}", if added { "Added." } else { "Already an organizer." });
            Ok(())
        }),
        ["organizer-remove", path, ember_id] => runtime.block_on(async {
            let state = open(Path::new(path))?;
            let removed = ember_bridge::remove_organizer(&state, ember_id)
                .await
                .map_err(|error| error.message.to_string())?;
            println!("{}", if removed { "Removed." } else { "Not an organizer." });
            Ok(())
        }),
        ["result-secret"] => {
            // A platform verifies the results sent to its results_url with
            // this; the operator stores it with set-integration-secret.sh.
            let secret = ember_protocol::webhook::Secret::from_bytes(random32());
            println!("{}", secret.reveal().as_str());
            eprintln!(
                "Give this to the platform and store it with set-integration-secret.sh result <connection-id>."
            );
            Ok(())
        }
        _ => Err(USAGE.into()),
    };
    match result {
        Ok(()) => ExitCode::SUCCESS,
        Err(error) => fail(&error),
    }
}

const USAGE: &str = "usage:
  ember-bridge init <directory>
  ember-bridge rehearse <backup.sqlite3> <new-copy.sqlite3>
  ember-bridge apply-tenants <bridge.json> <out> < tenants.json
  ember-bridge serve <bridge.json>
  ember-bridge credential <bridge.json> provider <connection-id> <label>
  ember-bridge credential <bridge.json> organizer <tenant-id> <label>
  ember-bridge credentials <bridge.json>
  ember-bridge revoke <bridge.json> <credential-id>
  ember-bridge blumint-register <bridge.json> <connection-id> [lookup|close|create ...]
  ember-bridge invite <bridge.json> [count] [note]
  ember-bridge organizers <bridge.json>
  ember-bridge organizer-add <bridge.json> <ember-id> [note]
  ember-bridge organizer-remove <bridge.json> <ember-id>
  ember-bridge result-secret";

// Exercise the deployed binary's migration engine, never a second SQL interpreter
// or the live database. Only accept a new output in the operator's scratch directory.
fn rehearse(backup: &Path, copy: &Path) -> Result<(), String> {
    let mut source = std::fs::File::open(backup).map_err(|e| e.to_string())?;
    let mut target = std::fs::File::create_new(copy).map_err(|e| e.to_string())?;
    std::io::copy(&mut source, &mut target).map_err(|e| e.to_string())?;
    drop(target);
    Db::open(copy).map_err(|e| e.to_string())?;
    Ok(())
}

fn fail(message: &str) -> ExitCode {
    eprintln!("ember-bridge: {message}");
    ExitCode::FAILURE
}

/// Writes a local development configuration with a mock provider, a fresh
/// secrets file and an empty database location.
fn init(dir: PathBuf) -> Result<(), String> {
    std::fs::create_dir_all(&dir).map_err(|error| error.to_string())?;
    let config_path = dir.join("bridge.json");
    if config_path.exists() {
        return Err(format!("{} already exists", config_path.display()));
    }
    let config = Config::initial(ember_protocol::encoding::prefixed_id("brg", random()));
    Keys::generate().save_new(&dir.join("bridge-secrets.json"))?;
    std::fs::write(
        &config_path,
        serde_json::to_vec_pretty(&config).map_err(|e| e.to_string())?,
    )
    .map_err(|error| error.to_string())?;
    println!(
        "Wrote {}. Keep bridge-secrets.json private; it is not needed by players.",
        config_path.display()
    );
    Ok(())
}

/// Writes to `out` the configuration deploy/setup.sh installs: `path` with
/// the tenants file on stdin over it, checked as the bridge would load it.
/// The tenants file comes on stdin because only root can open it; this runs as
/// the service account, inside its own folder.
fn apply_tenants(path: &Path, out: &Path) -> Result<(), String> {
    let installed =
        std::fs::read(path).map_err(|error| format!("cannot read {}: {error}", path.display()))?;
    let mut tenants = Vec::new();
    std::io::stdin()
        .take(config::MAX_CONFIG_LEN as u64 + 1)
        .read_to_end(&mut tenants)
        .map_err(|error| format!("cannot read the tenants file: {error}"))?;
    if tenants.len() > config::MAX_CONFIG_LEN {
        return Err("the tenants file is too large".into());
    }
    let (text, _) = Config::deployed(&installed, &tenants)?;
    write_atomically(out, &text)
}

/// Replaces `path` with `text` in one rename, owner-only like the secrets.
fn write_atomically(path: &Path, text: &[u8]) -> Result<(), String> {
    let name = path
        .file_name()
        .ok_or_else(|| format!("{} is not a file path", path.display()))?;
    let temporary = path.with_file_name(format!(
        ".{}.{}",
        name.to_string_lossy(),
        ember_protocol::encoding::b64u(&random())
    ));
    let written = create_private(&temporary).and_then(|mut file| {
        file.write_all(text)?;
        file.sync_all()
    });
    written
        .and_then(|()| std::fs::rename(&temporary, path))
        .map_err(|error| {
            let _ = std::fs::remove_file(&temporary);
            format!("cannot write {}: {error}", path.display())
        })
}

fn random32() -> [u8; 32] {
    let mut bytes = [0; 32];
    getrandom::fill(&mut bytes).expect("operating system RNG");
    bytes
}

fn random() -> [u8; 16] {
    let mut bytes = [0; 16];
    getrandom::fill(&mut bytes).expect("operating system RNG");
    bytes
}

fn open(path: &Path) -> Result<AppState, String> {
    let config = Config::load(path)?;
    let keys = Keys::load(&config.secrets)?;
    let integrations = ember_bridge::integrations::Secrets::load(&config)?;
    if config.archive.is_some() && integrations.archive_secret_key.is_none() {
        return Err("archive needs archive_secret_key in the integration secrets".into());
    }
    if config.discord.is_some() && integrations.discord_client_secret.is_none() {
        eprintln!("ember-bridge: Discord sign-in is off until its client secret is stored");
    }
    for site in &config.sign_in_sites {
        if !integrations.site_client_secrets.contains_key(&site.id) {
            eprintln!(
                "ember-bridge: sign-in on {} is off until its client secret is stored",
                site.id
            );
        }
    }
    let db =
        Db::open(&config.database).map_err(|error| format!("cannot open database: {error}"))?;
    let state = AppState::new(config, keys, integrations, db, Clock::default());
    Ok(state)
}

async fn serve(path: PathBuf) -> Result<(), String> {
    let mut state = open(&path)?;
    if let Some(directory) = std::env::var_os("EMBER_ONLINE_DIR") {
        let directory = PathBuf::from(directory);
        if !directory.is_absolute() || !directory.is_dir() {
            return Err("EMBER_ONLINE_DIR must name an existing absolute directory".into());
        }
        let key: [u8; 32] = std::env::var_os("CREDENTIALS_DIRECTORY")
            .and_then(|dir| std::fs::read(PathBuf::from(dir).join("ember-online.key")).ok())
            .and_then(|bytes| bytes.try_into().ok())
            .ok_or("online counts require a 32-byte ember-online.key credential")?;
        state = state.with_online_directory(directory, &key);
    }
    sync_tenants(&state).await?;
    let listener = tokio::net::TcpListener::bind(&state.config.listen)
        .await
        .map_err(|error| format!("cannot listen on {}: {error}", state.config.listen))?;
    let running = ember_bridge::start(state, listener).map_err(|error| error.to_string())?;
    println!("Ember bridge listening on http://{}", running.address);
    shutdown_signal().await?;
    // Every write is one transaction, so stopping between requests loses
    // nothing; a webhook cut off mid-send is retried on the next start.
    running.abort();
    Ok(())
}

/// Ctrl+C, or SIGTERM from a service manager.
async fn shutdown_signal() -> Result<(), String> {
    #[cfg(unix)]
    {
        let mut terminate =
            tokio::signal::unix::signal(tokio::signal::unix::SignalKind::terminate())
                .map_err(|error| error.to_string())?;
        tokio::select! {
            result = tokio::signal::ctrl_c() => result.map_err(|error| error.to_string()),
            _ = terminate.recv() => Ok(()),
        }
    }
    #[cfg(not(unix))]
    tokio::signal::ctrl_c()
        .await
        .map_err(|error| error.to_string())
}

async fn sync_tenants(state: &AppState) -> Result<(), String> {
    ember_bridge::sync_config(state)
        .await
        .map_err(|_| "cannot record tenants".to_owned())
}

async fn credential(
    path: PathBuf,
    connection: Option<String>,
    tenant: Option<String>,
    label: &str,
) -> Result<(), String> {
    let state = open(&path)?;
    sync_tenants(&state).await?;
    let token =
        ember_bridge::issue_credential(&state, connection.as_deref(), tenant.as_deref(), label)
            .await
            .map_err(|error| format!("cannot issue credential: {}", error.message))?;
    println!("{token}");
    eprintln!("Store this credential now. The bridge keeps only a hash of it.");
    Ok(())
}

/// Lists issued credentials (never their tokens) so one can be revoked.
async fn credentials(path: PathBuf) -> Result<(), String> {
    let state = open(&path)?;
    let list = ember_bridge::list_credentials(&state)
        .await
        .map_err(|error| format!("cannot list credentials: {}", error.message))?;
    for credential in list {
        let scope = credential
            .connection_id
            .as_deref()
            .unwrap_or(&credential.tenant_id);
        let revoked = credential
            .revoked_at
            .map(|at| format!("  revoked {}", ember_protocol::event::rfc3339(at)))
            .unwrap_or_default();
        println!(
            "{}  {:<9}  {}  {}  {:?}{revoked}",
            credential.id,
            credential.role,
            scope,
            ember_protocol::event::rfc3339(credential.created_at),
            credential.label,
        );
    }
    Ok(())
}

async fn revoke(path: PathBuf, id: &str) -> Result<(), String> {
    let state = open(&path)?;
    let changed = ember_bridge::revoke_credential(&state, id)
        .await
        .map_err(|error| format!("cannot revoke {id}: {}", error.message))?;
    println!(
        "{id} {}",
        if changed {
            "revoked"
        } else {
            "was already revoked"
        }
    );
    Ok(())
}
