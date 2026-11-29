//! Who moderates: the holders of a `discord.moderation` role in Ember's
//! Discord server. Discord is asked when someone acts as a moderator (`GET
//! /guilds/{guild}/members/{user}` with the app's bot) and its answer kept
//! for `KEPT_SECS`, so a role taken away in Discord stops working within a
//! minute. When Discord cannot answer, nobody moderates until it can.
use std::{collections::HashMap, sync::Mutex};

use serde::Deserialize;

use crate::{
    AppState,
    config::Discord,
    error::{ApiFailure, Result},
    guild,
};

/// How long Discord's answer about one account stands.
const KEPT_SECS: u64 = 60;
/// Accounts remembered at most; a full memory starts again empty.
const MAX_KEPT: usize = 256;
/// The largest member answer read.
const MAX_MEMBER_BYTES: usize = 64 * 1024;

/// Discord's recent answers: user ID to (moderates, when asked).
#[derive(Default)]
pub struct Recent(Mutex<HashMap<String, (bool, u64)>>);

impl Recent {
    fn get(&self, user: &str, now: u64) -> Option<bool> {
        let kept = self
            .0
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner());
        kept.get(user)
            .filter(|(_, at)| now.saturating_sub(*at) < KEPT_SECS && *at <= now)
            .map(|(moderates, _)| *moderates)
    }

    fn keep(&self, user: &str, moderates: bool, now: u64) {
        let mut kept = self
            .0
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner());
        if kept.len() >= MAX_KEPT {
            kept.clear();
        }
        kept.insert(user.to_owned(), (moderates, now));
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
    let url = format!("{}/v10/guilds/{guild_id}/members/{user}", discord.api_base);
    let client = state.http.client().map_err(|_| ApiFailure::unavailable())?;
    let moderates = match guild::get::<Member>(client, &url, token, MAX_MEMBER_BYTES).await {
        Ok((member, _)) => roles.grants(&member.roles),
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
