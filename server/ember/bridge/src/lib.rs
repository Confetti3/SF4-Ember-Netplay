//! The Ember tournament bridge (EMBER-TB-001 sections 9 to 23).
//!
//! A provider-neutral HTTP service that links persistent Ember identities to
//! external accounts, holds logical matches and their accepted results, and
//! publishes signed events. It is not a gameplay relay. Every request body
//! goes through `ember_protocol::json`'s strict profile; there is no lenient
//! JSON extractor anywhere in this crate.
mod archive;
mod audit;
mod auth;
mod cards;
pub mod config;
mod ctx;
mod db;
mod delivery;
mod error;
mod events;
#[cfg(test)]
mod fixtures;
mod friends;
mod game;
mod guild;
mod http;
pub mod integrations;
mod linking;
mod mock;
mod moderation;
mod online;
mod rate;
mod routes;
mod s3;
mod sealed;
mod secrets;
mod skill;
mod steam;
mod supporters;
#[cfg(feature = "test-support")]
pub mod testing;
mod tournament;
mod util;

use std::{net::SocketAddr, sync::Arc};

use tokio::{net::TcpListener, task::JoinHandle};

pub use config::Config;
pub use db::{Db, OpenError};
pub use routes::blumint::{
    Callbacks as BluMintCallbacks, liveness::LEASE_SECS as PRESENCE_LEASE_SECS,
};
/// Tournament Mode's invitations, for the operator's commands.
pub use routes::organizer::invites::{
    add as add_organizer, list as list_organizers, make as make_invites, remove as remove_organizer,
};
pub use secrets::Keys;
pub use util::{Clock, create_private};

/// Shared state of one running bridge.
#[derive(Clone)]
pub struct AppState {
    pub config: Arc<Config>,
    pub keys: Arc<Keys>,
    pub integrations: Arc<integrations::Secrets>,
    pub db: Db,
    pub clock: Clock,
    rate: Arc<rate::Limiter>,
    rooms: Arc<routes::rooms::Shared>,
    ranking_board: Arc<routes::ranking::PublicCache>,
    /// The points boards as last read (`routes::boards`).
    points_boards: Arc<routes::boards::Cache>,
    /// Friends' presence and invites, kept in memory only (`friends`).
    friends: Arc<friends::presence::Live>,
    /// Authenticated game activity, independent of Discord and room admission.
    online: Option<Arc<online::Publisher>>,
    /// When maintenance last refreshed the archive's classes.
    archive_classes: Arc<archive::classes::Refreshed>,
    /// The supporter role's holders, kept in memory only (`supporters`).
    supporters: Arc<supporters::Supporters>,
    /// Discord's recent answers on who moderates (`moderation::roles`).
    moderators: Arc<moderation::roles::Recent>,
    /// The client shared by the calls to the bridge's configured services.
    http: util::Outbound,
    /// The key a Steam ticket's signature is checked against: Steam's own,
    /// which nothing configures (`steam::SteamKey`).
    steam_key: steam::SteamKey,
}

impl AppState {
    pub fn new(
        config: Config,
        keys: Keys,
        integrations: integrations::Secrets,
        db: Db,
        clock: Clock,
    ) -> Self {
        Self {
            config: Arc::new(config),
            keys: Arc::new(keys),
            integrations: Arc::new(integrations),
            db,
            clock,
            rate: Arc::new(rate::Limiter::default()),
            rooms: Arc::new(routes::rooms::Shared::default()),
            ranking_board: Arc::new(routes::ranking::PublicCache::default()),
            points_boards: Arc::new(routes::boards::Cache::default()),
            friends: Arc::new(friends::presence::Live::default()),
            online: None,
            archive_classes: Arc::new(archive::classes::Refreshed::default()),
            supporters: Arc::new(supporters::Supporters::default()),
            moderators: Arc::new(moderation::roles::Recent::default()),
            http: util::Outbound::default(),
            steam_key: steam::SteamKey::STEAM,
        }
    }

    /// This bridge, checking Steam tickets against the fixtures' key in place
    /// of Steam's, so tests can sign their own (`testing`).
    #[cfg(feature = "test-support")]
    pub(crate) fn with_fixtures_steam_key(self) -> Self {
        Self {
            steam_key: steam::SteamKey::FIXTURES,
            ..self
        }
    }

    pub fn now(&self) -> u64 {
        self.clock.now()
    }

    /// Enable the local website's count feed only on the configured server.
    pub fn with_online_directory(mut self, directory: std::path::PathBuf, key: &[u8; 32]) -> Self {
        self.online = Some(Arc::new(online::Publisher::new(directory, key, self.now())));
        self
    }

    fn playing(&self, id: &ember_protocol::EmberId, game: online::ActivityGame) {
        if let Some(online) = &self.online {
            online.active.observe(id, game, self.now());
        }
    }
}

/// A bridge serving on a bound listener, with its background workers.
pub struct Running {
    pub address: SocketAddr,
    pub state: AppState,
    server: JoinHandle<()>,
    workers: Vec<JoinHandle<()>>,
}

impl Running {
    pub fn abort(self) {
        self.server.abort();
        for worker in self.workers {
            worker.abort();
        }
    }
}

/// Serves `state` on `listener` and starts maintenance and delivery.
pub fn start(state: AppState, listener: TcpListener) -> std::io::Result<Running> {
    install_crypto_provider();
    let address = listener.local_addr()?;
    let app = routes::router(state.clone());
    let (resumed, serving) = tokio::sync::oneshot::channel();
    let server = tokio::spawn(async move {
        // No claim is read before the restart is recorded, or the time the
        // bridge was down would count against it.
        let _ = serving.await;
        let _ = axum::serve(
            listener,
            app.into_make_service_with_connect_info::<SocketAddr>(),
        )
        .await;
    });
    let mut workers = vec![
        tokio::spawn(delivery::run(state.clone(), delivery::webhooks::Webhooks)),
        tokio::spawn(routes::maintenance(state.clone(), resumed)),
        tokio::spawn(delivery::run(
            state.clone(),
            delivery::results::Results::new(&state),
        )),
        tokio::spawn(delivery::run(
            state.clone(),
            delivery::progress::Progress::new(&state),
        )),
        tokio::spawn(delivery::run(
            state.clone(),
            delivery::status::Status::new(&state),
        )),
        tokio::spawn(delivery::run(state.clone(), delivery::calls::Calls)),
        tokio::spawn(delivery::run(state.clone(), delivery::dms::Dms)),
    ];
    // The configuration's validation read the endpoint the same way.
    if let Some(Ok(bucket)) = state.config.archive.as_ref().map(s3::Bucket::new) {
        let bucket = Arc::new(bucket);
        workers.push(tokio::spawn(delivery::run(
            state.clone(),
            delivery::archive::Archive(bucket.clone()),
        )));
        workers.push(tokio::spawn(delivery::run(
            state.clone(),
            delivery::packs::Packs(bucket.clone()),
        )));
        workers.push(tokio::spawn(delivery::rounds::run(
            state.clone(),
            bucket.clone(),
        )));
        workers.push(tokio::spawn(delivery::run(
            state.clone(),
            delivery::duplicates::Duplicates(bucket),
        )));
    }
    if routes::rooms::enabled(&state) {
        workers.push(tokio::spawn(routes::rooms::poll_forever(state.clone())));
    }
    moderation::roles::say_when_off(&state);
    if supporters::on(&state) {
        workers.push(tokio::spawn(supporters::sync_forever(state.clone())));
    }
    routes::website::report(&state);
    Ok(Running {
        address,
        state,
        server,
        workers,
    })
}

/// One pass of the bridge's periodic work: expiring link intents, holding
/// games whose reports did not arrive, and pruning stale records. `start`
/// runs it every few seconds; tests call it after moving the clock.
pub async fn maintain(state: &AppState) {
    routes::maintenance_once(state).await;
}

/// One sweep of reading the round scores of the archive's games kept before
/// them back from its bucket (`delivery::rounds`), when the bridge has an
/// archive: passes from the newest unread game until one finds fewer than
/// `ARCHIVE_ROUNDS_PER_PASS`. `start` runs a pass every few seconds; tests
/// call it.
pub async fn read_archive_rounds(state: &AppState) {
    if let Some(Ok(bucket)) = state.config.archive.as_ref().map(s3::Bucket::new) {
        delivery::rounds::sweep(state, &bucket).await;
    }
}

/// The most games one pass of `read_archive_rounds` reads back.
pub const ARCHIVE_ROUNDS_PER_PASS: i64 = delivery::rounds::GAMES_PER_PASS;

/// Marks the public rankings board as moved, as the bridge does itself when
/// it writes a rating, the band shown, a ranking choice or a Discord account,
/// so the next maintenance pass refreshes the archive's classes. Tests that
/// write those rows straight into the database call it.
pub fn board_moved() {
    skill::board_moved();
}

/// One poll of the room supervisor: member counts, invitations and kicks
/// come in, and rooms it no longer reports are closed. `start` polls every
/// few seconds; tests call it after changing what their supervisor reports.
pub async fn poll_rooms(state: &AppState) {
    routes::rooms::poll(state).await;
}

/// One pass of sending finished matches' results to their platforms, and
/// the reports on sets in play and on matches' status to the platforms that
/// hear them, and desk events' Discord calls; tests call it.
pub async fn deliver_results(state: &AppState) {
    delivery::pass(state, &Arc::new(delivery::results::Results::new(state))).await;
    delivery::pass(state, &Arc::new(delivery::progress::Progress::new(state))).await;
    delivery::pass(state, &Arc::new(delivery::status::Status::new(state))).await;
    delivery::pass(state, &Arc::new(delivery::calls::Calls)).await;
    delivery::pass(state, &Arc::new(delivery::dms::Dms)).await;
}

/// Tells BluMint where the connection's endpoints are (`routes::blumint`).
/// The command line runs it without `start`, so it sets up TLS itself.
pub async fn register_blumint(
    state: &AppState,
    connection_id: &str,
    callbacks: &BluMintCallbacks,
) -> Result<Vec<String>, String> {
    install_crypto_provider();
    routes::blumint::register(state, connection_id, callbacks).await
}

/// Records configured tenants and connections. Connections removed from the
/// configuration are disabled, never deleted, so their history stays.
pub async fn sync_config(state: &AppState) -> Result<(), error::ApiFailure> {
    let config = state.config.clone();
    state
        .db
        .write(move |tx| {
            tx.execute("UPDATE provider_connections SET enabled = 0", [])?;
            for tenant in &config.tenants {
                tx.execute(
                    "INSERT INTO tenants (id, name) VALUES (?1, ?2) ON CONFLICT (id) DO UPDATE SET name = excluded.name",
                    rusqlite::params![tenant.id, tenant.name],
                )?;
                for connection in &tenant.connections {
                    let disputes = connection.disputes().as_str();
                    tx.execute(
                        "INSERT INTO provider_connections (id, tenant_id, kind, environment, display_name, enabled, disputes)
                         VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7)
                         ON CONFLICT (id) DO UPDATE SET display_name = excluded.display_name, enabled = excluded.enabled",
                        rusqlite::params![
                            connection.id,
                            tenant.id,
                            connection.kind,
                            connection.environment,
                            connection.display_name,
                            connection.enabled,
                            disputes
                        ],
                    )?;
                    let stored: (String, String, String, String) = tx.query_row(
                        "SELECT kind, environment, tenant_id, disputes FROM provider_connections WHERE id = ?1",
                        [&connection.id],
                        |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?, row.get(3)?)),
                    )?;
                    // A connection ID never changes provider, environment,
                    // tenant (spec 22, PROVIDER-05) or what its disputes do,
                    // since its matches keep that policy; configure a new one.
                    if stored != (connection.kind.clone(), connection.environment.clone(), tenant.id.clone(), disputes.to_owned()) {
                        return Err(error::ApiFailure::invalid(
                            "a connection id changed kind, environment, tenant or disputes",
                        ));
                    }
                }
            }
            Ok(())
        })
        .await
}

/// Issues a provider credential for `connection`, or an organizer
/// credential for `tenant`. The token is returned once.
pub async fn issue_credential(
    state: &AppState,
    connection: Option<&str>,
    tenant: Option<&str>,
    label: &str,
) -> Result<String, error::ApiFailure> {
    Ok(
        issue_identified_credential(state, connection, tenant, label)
            .await?
            .1,
    )
}

/// `issue_credential`, returning the credential's id with its token.
pub(crate) async fn issue_identified_credential(
    state: &AppState,
    connection: Option<&str>,
    tenant: Option<&str>,
    label: &str,
) -> Result<(String, String), error::ApiFailure> {
    let (tenant_id, connection_id, role) = match (connection, tenant) {
        (Some(connection), None) => {
            let (tenant, _) = state
                .config
                .connection(connection)
                .ok_or_else(|| error::ApiFailure::invalid("unknown connection"))?;
            (
                tenant.id.clone(),
                Some(connection.to_owned()),
                auth::Role::Provider,
            )
        }
        (None, Some(tenant)) => {
            if !state.config.tenants.iter().any(|t| t.id == tenant) {
                return Err(error::ApiFailure::invalid("unknown tenant"));
            }
            (tenant.to_owned(), None, auth::Role::Organizer)
        }
        _ => return Err(error::ApiFailure::invalid("name a connection or a tenant")),
    };
    let keys = state.keys.clone();
    let label = label.to_owned();
    let now = state.now();
    state
        .db
        .write(move |tx| {
            auth::issue_credential(
                tx,
                &keys,
                &tenant_id,
                connection_id.as_deref(),
                role,
                &label,
                now,
            )
        })
        .await
}

/// One issued service credential, without its token.
#[derive(Debug)]
pub struct CredentialInfo {
    pub id: String,
    pub tenant_id: String,
    pub connection_id: Option<String>,
    pub role: String,
    pub label: String,
    pub created_at: u64,
    pub revoked_at: Option<u64>,
}

/// Every service credential ever issued, oldest first.
pub async fn list_credentials(state: &AppState) -> Result<Vec<CredentialInfo>, error::ApiFailure> {
    state
        .db
        .read(|tx| {
            let mut statement = tx.prepare(
                "SELECT id, tenant_id, connection_id, role, label, created_at, revoked_at
                   FROM service_credentials ORDER BY created_at, id",
            )?;
            let rows = statement.query_map([], |row| {
                Ok(CredentialInfo {
                    id: row.get(0)?,
                    tenant_id: row.get(1)?,
                    connection_id: row.get(2)?,
                    role: row.get(3)?,
                    label: row.get(4)?,
                    created_at: row.get(5)?,
                    revoked_at: row.get(6)?,
                })
            })?;
            Ok(rows.collect::<Result<Vec<_>, _>>()?)
        })
        .await
}

/// Revokes the credential `id`. Requests with it fail from the next one on,
/// event streams it opened end at their next check, and the webhook
/// subscriptions it created are disabled with their secrets wiped and their
/// pending deliveries cancelled, as a delete would. `Ok(false)` when it was
/// already revoked.
pub async fn revoke_credential(state: &AppState, id: &str) -> Result<bool, error::ApiFailure> {
    use rusqlite::OptionalExtension;
    let id = id.to_owned();
    let now = state.now();
    state
        .db
        .write(move |tx| {
            let revoked: Option<Option<u64>> = tx
                .query_row(
                    "SELECT revoked_at FROM service_credentials WHERE id = ?1",
                    [&id],
                    |row| row.get(0),
                )
                .optional()?;
            match revoked {
                None => Err(error::ApiFailure::invalid("unknown credential")),
                Some(Some(_)) => Ok(false),
                Some(None) => {
                    revoke_in(tx, &id, now)?;
                    Ok(true)
                }
            }
        })
        .await
}

/// Revokes the unrevoked credential `id` inside `tx`, as `revoke_credential`
/// describes.
pub(crate) fn revoke_in(
    tx: &rusqlite::Transaction<'_>,
    id: &str,
    now: u64,
) -> Result<(), error::ApiFailure> {
    tx.execute(
        "UPDATE service_credentials SET revoked_at = ?1 WHERE id = ?2",
        rusqlite::params![now, id],
    )?;
    tx.execute(
        "UPDATE delivery_outbox SET state = 'cancelled' WHERE state = 'pending'
           AND subscription_id IN (SELECT id FROM webhook_subscriptions WHERE owner_credential = ?1)",
        [id],
    )?;
    tx.execute(
        "UPDATE webhook_subscriptions SET enabled = 0, disabled_at = COALESCE(disabled_at, ?1),
            secret_sealed = x'', previous_secret_sealed = NULL, previous_expires_at = NULL
         WHERE owner_credential = ?2",
        rusqlite::params![now, id],
    )?;
    Ok(())
}

/// rustls uses ring, the provider iroh already ships, rather than aws-lc.
pub fn install_crypto_provider() {
    let _ = rustls::crypto::ring::default_provider().install_default();
}
