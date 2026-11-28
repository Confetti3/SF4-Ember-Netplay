//! The Ember Supporter mark (SUPPORTER_MARK_DESIGN, option (d)): a player
//! whose Discord account holds the supporter role in Ember's Discord server
//! gets a heart on their card. Every `refresh_minutes` the bridge pages the
//! server's member list with the Discord app's bot (`members`) and keeps the
//! user IDs holding the role here, in memory only: nothing is stored, so a
//! lapsed supporter loses the mark at the next sync. When Discord fails, the
//! last good set is kept for `STALE_SECS`, then nobody is marked until a sync
//! succeeds again.
//!
//! Only the bridge sets the mark, as a yes or no inside the answers to
//! authenticated look-ups (`cards::Reader::card`, `routes::levels::own`),
//! which read the set and never wait for Discord. Off until
//! `discord.supporters` names the role and the bot token is set.
use std::{
    collections::HashSet,
    sync::{
        Arc, RwLock,
        atomic::{AtomicU64, Ordering},
    },
    time::Instant,
};

use crate::{AppState, config::SupporterRole};

mod members;

/// How long the last good set marks its holders while syncs fail.
pub const STALE_SECS: u64 = 24 * 3600;

/// The holders of the role as the last good sync read them.
#[derive(Default)]
pub struct Supporters {
    synced: RwLock<Option<Synced>>,
    /// Syncs run one at a time.
    running: tokio::sync::Mutex<()>,
    /// Syncs finished, good or not; the tests wait on it.
    passes: AtomicU64,
}

struct Synced {
    holders: Arc<HashSet<String>>,
    at: u64,
}

/// Whom a card answer marks: the holders of the last good sync while it is at
/// most `STALE_SECS` old, otherwise nobody. Cheap to clone; read without
/// waiting for any sync.
#[derive(Clone, Default)]
pub struct Marked(Option<Arc<HashSet<String>>>);

impl Marked {
    /// Whether Discord account `account` is marked.
    pub fn holds(&self, account: &str) -> bool {
        self.0
            .as_ref()
            .is_some_and(|holders| holders.contains(account))
    }

    #[cfg(test)]
    pub fn of(accounts: &[&str]) -> Self {
        Self(Some(Arc::new(
            accounts
                .iter()
                .map(|account| (*account).to_owned())
                .collect(),
        )))
    }
}

impl Supporters {
    /// Whom answers mark at `now`. A clock that stepped back keeps the set.
    pub fn marked(&self, now: u64) -> Marked {
        let synced = self
            .synced
            .read()
            .unwrap_or_else(|poisoned| poisoned.into_inner());
        Marked(
            synced
                .as_ref()
                .filter(|synced| now.saturating_sub(synced.at) <= STALE_SECS)
                .map(|synced| synced.holders.clone()),
        )
    }

    fn keep(&self, holders: HashSet<String>, now: u64) {
        *self
            .synced
            .write()
            .unwrap_or_else(|poisoned| poisoned.into_inner()) = Some(Synced {
            holders: Arc::new(holders),
            at: now,
        });
    }

    pub fn passes(&self) -> u64 {
        self.passes.load(Ordering::Acquire)
    }
}

/// Whom `state`'s answers mark now.
pub fn marked(state: &AppState) -> Marked {
    state.supporters.marked(state.now())
}

/// What a sync needs, when the sync is on: the server and its role,
/// Discord's API and the app's bot token.
struct Reading<'a> {
    guild_id: &'a str,
    role: &'a SupporterRole,
    api_base: &'a str,
    token: &'a str,
}

impl<'a> Reading<'a> {
    fn of(state: &'a AppState) -> Option<Self> {
        let discord = state.config.discord.as_ref()?;
        let role = discord.supporters.as_ref().filter(|role| role.enabled)?;
        let token = state.integrations.discord_bot_token.as_deref()?;
        Some(Self {
            guild_id: discord.guild_id.as_deref()?,
            role,
            api_base: &discord.api_base,
            token,
        })
    }
}

/// Whether the bridge syncs the role: configured, switched on and with the
/// bot token. Says why not when the role is configured but cannot be read.
pub fn on(state: &AppState) -> bool {
    let configured = state
        .config
        .discord
        .as_ref()
        .and_then(|discord| discord.supporters.as_ref())
        .is_some_and(|role| role.enabled);
    let on = Reading::of(state).is_some();
    if configured && !on {
        eprintln!("supporters: off, no discord_bot_token in the integration secrets");
    }
    on
}

/// Syncs now and then every `refresh_minutes`, while the bridge runs.
pub async fn sync_forever(state: AppState) {
    let Some(refresh) = Reading::of(&state).map(|reading| reading.role.refresh()) else {
        return;
    };
    loop {
        sync(&state).await;
        tokio::time::sleep(refresh).await;
    }
}

/// One sync: the role's holders replace the set when Discord answers in
/// full; otherwise the set stays as it was. One line in the log either way,
/// with counts only.
pub async fn sync(state: &AppState) {
    let Some(reading) = Reading::of(state) else {
        return;
    };
    let one_at_a_time = state.supporters.running.lock().await;
    let started = Instant::now();
    let scanned = match state.http.client() {
        Ok(client) => {
            members::holders(
                client,
                reading.api_base,
                reading.token,
                reading.guild_id,
                reading.role,
            )
            .await
        }
        Err(_) => Err(crate::guild::Failure::Unreachable),
    };
    let took = started.elapsed().as_millis();
    match scanned {
        Ok(scan) => {
            eprintln!(
                "supporters: synced, {} supporters of {} members in {took} ms",
                scan.holders.len(),
                scan.members
            );
            state.supporters.keep(scan.holders, state.now());
        }
        Err(failure) => {
            let kept = if state.supporters.marked(state.now()).0.is_some() {
                "the last good set is kept"
            } else {
                "nobody is marked"
            };
            eprintln!("supporters: WARNING sync failed after {took} ms: {failure}; {kept}");
        }
    }
    state.supporters.passes.fetch_add(1, Ordering::AcqRel);
    drop(one_at_a_time);
}

#[cfg(test)]
mod tests;
