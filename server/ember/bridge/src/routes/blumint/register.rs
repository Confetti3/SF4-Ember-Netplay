//! `ember-bridge blumint-register`: tells BluMint where this bridge's
//! callbacks are. A platform that runs its own bridge for its matches
//! registers close and create there, and leaves lookup on the bridge its
//! players link Discord on.
use std::fmt;

use rusqlite::{Connection as Sqlite, params};
use serde_json::json;

use super::{CLOSE_PATH, LOOKUP_PATH, MATCHES_PATH, api_base};
use crate::{AppState, config::BLUMINT, routes::policy};

/// The label of the credential BluMint calls the bridge with.
const CALLBACK_LABEL: &str = "BluMint callbacks";

/// One of the three endpoints BluMint calls a bridge on.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Callback {
    Lookup,
    Close,
    Create,
}

impl Callback {
    /// Every callback, in the order they are registered: create last.
    const ALL: [Self; 3] = [Self::Lookup, Self::Close, Self::Create];

    fn name(self) -> &'static str {
        match self {
            Self::Lookup => "lookup",
            Self::Close => "close",
            Self::Create => "create",
        }
    }

    /// BluMint's route that registers it, the field naming the URL, and this
    /// bridge's path.
    fn route(self) -> (&'static str, &'static str, &'static str) {
        match self {
            Self::Lookup => (
                "/tournaments/setLookupPlayer",
                "lookupPlayerUrl",
                LOOKUP_PATH,
            ),
            Self::Close => ("/tournaments/match/setClose", "closeMatchUrl", CLOSE_PATH),
            Self::Create => (
                "/tournaments/match/setCreate",
                "createMatchUrl",
                MATCHES_PATH,
            ),
        }
    }
}

/// The callbacks one registration names: at least one, each once, in the
/// order they are registered.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Callbacks(Vec<Callback>);

impl Callbacks {
    pub fn all() -> Self {
        Self(Callback::ALL.to_vec())
    }

    /// The callbacks `names` names (`lookup`, `close`, `create`), or every
    /// one when it names none. A name that is no callback, or one named
    /// twice, is refused as a mistake.
    pub fn parse(names: &[&str]) -> Result<Self, String> {
        if names.is_empty() {
            return Ok(Self::all());
        }
        let mut named = Vec::new();
        for name in names {
            let callback = Callback::ALL
                .into_iter()
                .find(|callback| callback.name() == *name)
                .ok_or_else(|| format!("{name} is no callback: lookup, close or create"))?;
            if named.contains(&callback) {
                return Err(format!("{name} is named twice"));
            }
            named.push(callback);
        }
        Ok(Self(
            Callback::ALL
                .into_iter()
                .filter(|callback| named.contains(callback))
                .collect(),
        ))
    }

    fn is_all(&self) -> bool {
        self.0.len() == Callback::ALL.len()
    }
}

impl fmt::Display for Callbacks {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let names: Vec<_> = self.0.iter().map(|callback| callback.name()).collect();
        f.write_str(&names.join(", "))
    }
}

/// Tells BluMint where this bridge's `callbacks` are, with a new provider
/// credential for BluMint to call them with. The credential goes straight to
/// BluMint and is never shown. BluMint keeps one credential per route, so
/// once every route has the new one, the ones earlier registrations handed
/// over are revoked. A registration of only some callbacks revokes nothing,
/// since BluMint may still call the others with an earlier credential: it
/// returns those credentials' IDs, for `ember-bridge revoke` once BluMint
/// calls the others elsewhere. A registration that fails partway revokes
/// nothing, since BluMint may hold either credential on each route.
///
/// The create URL goes last: registering it turns on automatic lobbies for
/// every tournament of the game (BluMint's "Register your callbacks"), so the
/// lookup and close it depends on are registered first (on this bridge or
/// another), and a failure before it leaves lobbies off.
pub async fn register(
    state: &AppState,
    connection_id: &str,
    callbacks: &Callbacks,
) -> Result<Vec<String>, String> {
    let Some((_, connection)) = state
        .config
        .connection(connection_id)
        .filter(|(_, c)| c.kind == BLUMINT && c.enabled)
    else {
        return Err(format!(
            "{connection_id} is not an enabled blumint connection"
        ));
    };
    let key = state
        .integrations
        .api_keys
        .get(connection_id)
        .ok_or_else(|| {
            format!("no BluMint API key for {connection_id} in the integration secrets")
        })?;
    // The connection's record decides, as it does for result posts, checked
    // again before each call so a connection disabled meanwhile stops them.
    let disabled = || format!("{connection_id} is disabled");
    if !policy::stored_enabled(state, connection_id).await {
        return Err(disabled());
    }
    let (credential, token) =
        crate::issue_identified_credential(state, Some(connection_id), None, CALLBACK_LABEL)
            .await
            .map_err(|_| "could not issue the callback credential".to_owned())?;
    let authentication = json!({
        "config": { "location": "header", "key": "Authorization", "valuePrefix": "Bearer " },
        "secret": token,
    });
    let origin = &state.config.origin;
    let client = state.http.client().map_err(|error| error.to_string())?;
    let partway = |error: String| {
        format!(
            "{error}; the earlier callback credentials and the new one, {credential}, stay valid until a registration of every callback succeeds or you revoke them"
        )
    };
    for (path, field, ours) in callbacks.0.iter().map(|callback| callback.route()) {
        if !policy::stored_enabled(state, connection_id).await {
            return Err(partway(disabled()));
        }
        let body = json!({ field: format!("{origin}{ours}"), "authentication": authentication });
        let response = client
            .post(format!("{}{path}", api_base(connection)))
            .header("x-api-key", key.as_str())
            .header("content-type", "application/json")
            .body(body.to_string())
            .send()
            .await
            .map_err(|error| partway(format!("{path}: {error}")))?;
        if !response.status().is_success() {
            return Err(partway(format!(
                "{path}: BluMint answered {}",
                response.status()
            )));
        }
    }
    let (connection_id, now) = (connection_id.to_owned(), state.now());
    if !callbacks.is_all() {
        return state
            .db
            .read(move |tx| Ok(earlier(tx, &connection_id, &credential)?))
            .await
            .map_err(|_| {
                "registered, but could not list the earlier callback credentials".to_owned()
            });
    }
    state
        .db
        .write(move |tx| {
            for id in earlier(tx, &connection_id, &credential)? {
                crate::revoke_in(tx, &id, now)?;
            }
            Ok(Vec::new())
        })
        .await
        .map_err(|_| "registered, but could not revoke the earlier callback credentials".to_owned())
}

/// The callback credentials of `connection_id` not revoked, other than
/// `credential`, oldest first.
fn earlier(tx: &Sqlite, connection_id: &str, credential: &str) -> rusqlite::Result<Vec<String>> {
    tx.prepare(
        "SELECT id FROM service_credentials
         WHERE connection_id = ?1 AND role = 'provider' AND label = ?2 AND id != ?3 AND revoked_at IS NULL
         ORDER BY created_at, id",
    )?
    .query_map(params![connection_id, CALLBACK_LABEL, credential], |row| {
        row.get(0)
    })?
    .collect()
}
