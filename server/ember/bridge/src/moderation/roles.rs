//! Who moderates: the holders of a `discord.moderation` role in Ember's
//! Discord server. Discord is asked when someone acts as a moderator (`GET
//! /guilds/{guild}/members/{user}` with the app's bot) and its answer kept
//! for `KEPT_SECS`, so a role taken away in Discord stops working within a
//! minute. When Discord cannot answer, nobody moderates until it can; when
//! it says its bucket is spent, nobody is looked up until the bucket refills.
use std::{collections::HashMap, sync::Mutex, time::Duration};

use serde::Deserialize;

use crate::{
    AppState,
    config::Discord,
    error::{ApiFailure, Result},
    guild,
};

/// How long Discord's answer about one account stands.
const KEPT_SECS: u64 = 60;
/// Accounts remembered at most; a full memory forgets the one asked about
/// longest ago.
const MAX_KEPT: usize = 256;
/// The largest member answer read.
const MAX_MEMBER_BYTES: usize = 64 * 1024;

/// Discord's recent answers, and when it may next be asked.
#[derive(Default)]
pub struct Recent(Mutex<Kept>);

#[derive(Default)]
struct Kept {
    /// User ID to (moderates, when asked).
    answers: HashMap<String, (bool, u64)>,
    /// Discord's member bucket is spent until then (`guild::get`'s wait): a
    /// look before it answers unavailable rather than wait in the request.
    not_before: u64,
}

impl Recent {
    fn kept(&self) -> std::sync::MutexGuard<'_, Kept> {
        self.0
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner())
    }

    fn get(&self, user: &str, now: u64) -> Option<bool> {
        self.kept()
            .answers
            .get(user)
            .filter(|(_, at)| now.saturating_sub(*at) < KEPT_SECS && *at <= now)
            .map(|(moderates, _)| *moderates)
    }

    fn keep(&self, user: &str, moderates: bool, now: u64) {
        let mut kept = self.kept();
        let answers = &mut kept.answers;
        if answers.len() >= MAX_KEPT && !answers.contains_key(user) {
            let oldest = answers
                .iter()
                .min_by_key(|(_, (_, at))| *at)
                .map(|(oldest, _)| oldest.clone());
            if let Some(oldest) = oldest {
                answers.remove(&oldest);
            }
        }
        answers.insert(user.to_owned(), (moderates, now));
    }

    /// Whether Discord may be asked at `now`.
    fn may_ask(&self, now: u64) -> bool {
        now >= self.kept().not_before
    }

    /// Discord said its bucket refills after `wait` from `now`.
    fn spent(&self, now: u64, wait: Duration) {
        let until = now.saturating_add(wait.as_secs_f64().ceil() as u64);
        let mut kept = self.kept();
        kept.not_before = kept.not_before.max(until);
    }
}

/// Whether moderators are configured (`discord.moderation`) with no bot
/// token to read their roles with: every moderator is then refused.
fn unreadable(discord: Option<&Discord>, bot_token: bool) -> bool {
    discord.is_some_and(|discord| discord.moderation.is_some()) && !bot_token
}

/// Says once, as the bridge starts, that moderation is configured but off
/// for want of the bot token, as `supporters::on` says of the supporter role.
pub fn say_when_off(state: &AppState) {
    let bot_token = state.integrations.discord_bot_token.is_some();
    if unreadable(state.config.discord.as_ref(), bot_token) {
        eprintln!(
            "moderation: off, no discord_bot_token in the integration secrets; every moderator is refused"
        );
    }
}

#[derive(Deserialize)]
struct Member {
    #[serde(default)]
    roles: Vec<String>,
}

/// Whether Discord account `user` moderates now: nobody does where
/// moderation is not configured. Unavailable when Discord cannot say.
pub async fn moderates(state: &AppState, user: &str) -> Result<bool> {
    let Some((discord, guild_id, roles)) = state.config.discord.as_ref().and_then(|discord| {
        Some((
            discord,
            discord.guild_id.as_deref()?,
            discord.moderation.as_ref()?,
        ))
    }) else {
        return Ok(false);
    };
    let now = state.now();
    if let Some(moderates) = state.moderators.get(user, now) {
        return Ok(moderates);
    }
    let token = state
        .integrations
        .discord_bot_token
        .as_deref()
        .ok_or_else(ApiFailure::unavailable)?;
    if !state.moderators.may_ask(now) {
        return Err(ApiFailure::unavailable());
    }
    let url = format!("{}/v10/guilds/{guild_id}/members/{user}", discord.api_base);
    let client = state.http.client().map_err(|_| ApiFailure::unavailable())?;
    let moderates = match guild::get::<Member>(client, &url, token, MAX_MEMBER_BYTES).await {
        Ok((member, wait)) => {
            if let Some(wait) = wait {
                state.moderators.spent(now, wait);
            }
            roles.grants(&member.roles)
        }
        // Not in Ember's server. A misconfigured server answers the same,
        // and nobody moderates there either.
        Err(guild::Failure::Refused(404)) => false,
        Err(failure) => {
            eprintln!("moderation: WARNING a member's roles were not read: {failure}");
            return Err(ApiFailure::unavailable());
        }
    };
    state.moderators.keep(user, moderates, now);
    Ok(moderates)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn moderators_without_a_bot_token_are_said_to_be_off() {
        let discord = |moderation: Option<crate::config::ModeratorRoles>| Discord {
            client_id: "1546980049692135514".into(),
            api_base: "https://discord.com/api".into(),
            guild_id: Some("1552161433435897877".into()),
            supporters: None,
            moderation,
        };
        let roles = crate::config::ModeratorRoles {
            role_ids: vec!["1553295869262958653".into()],
        };
        assert!(unreadable(Some(&discord(Some(roles.clone()))), false));
        assert!(!unreadable(Some(&discord(Some(roles))), true));
        assert!(!unreadable(Some(&discord(None)), false));
        assert!(!unreadable(None, false));
    }

    #[test]
    fn a_full_memory_forgets_the_oldest_answer_only() {
        let recent = Recent::default();
        for user in 0..MAX_KEPT as u64 {
            recent.keep(&user.to_string(), user == 1, 1_000 + user);
        }
        // Asked again, a known account takes no other's place.
        recent.keep("1", true, 1_001);
        assert_eq!(recent.get("0", 1_010), Some(false));
        recent.keep("new", true, 1_010);
        assert_eq!(recent.get("0", 1_010), None);
        assert_eq!(recent.get("1", 1_010), Some(true));
        assert_eq!(recent.get("new", 1_010), Some(true));
        assert_eq!(recent.kept().answers.len(), MAX_KEPT);
    }

    #[test]
    fn a_spent_bucket_is_waited_out_without_asking() {
        let recent = Recent::default();
        assert!(recent.may_ask(1_000));
        recent.spent(1_000, Duration::from_millis(1_500));
        assert!(!recent.may_ask(1_000));
        assert!(!recent.may_ask(1_001));
        assert!(recent.may_ask(1_002));
        // A shorter wait said later does not cut a longer one short.
        recent.spent(1_000, Duration::from_secs(30));
        recent.spent(1_001, Duration::from_secs(1));
        assert!(!recent.may_ask(1_029));
        assert!(recent.may_ask(1_030));
    }

    #[test]
    fn an_answer_stands_for_a_minute() {
        let recent = Recent::default();
        recent.keep("11", true, 1_000);
        assert_eq!(recent.get("11", 1_000), Some(true));
        assert_eq!(recent.get("11", 1_059), Some(true));
        assert_eq!(recent.get("11", 1_060), None);
        assert_eq!(recent.get("12", 1_000), None);
        // A clock that stepped back asks again.
        assert_eq!(recent.get("11", 999), None);
    }
}
