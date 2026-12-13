//! `discord.moderation`: the Discord roles whose holders moderate public
//! rooms (`crate::moderation::roles`). No moderator when absent.
use ember_protocol::discord::is_user_id;
use serde::{Deserialize, Serialize};

/// Roles a configuration may name at most.
const MAX_ROLES: usize = 16;

#[derive(Clone, Debug, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ModeratorRoles {
    /// Holding any one of these roles makes a moderator.
    pub role_ids: Vec<String>,
}

impl ModeratorRoles {
    pub fn validate(&self) -> Result<(), String> {
        if self.role_ids.is_empty()
            || self.role_ids.len() > MAX_ROLES
            || !self.role_ids.iter().all(|role| is_user_id(role))
        {
            return Err(format!(
                "discord.moderation needs 1 to {MAX_ROLES} numeric role_ids"
            ));
        }
        Ok(())
    }

    /// Whether a member holding `roles` moderates.
    pub fn grants(&self, roles: &[String]) -> bool {
        roles.iter().any(|role| self.role_ids.contains(role))
    }
}

#[cfg(test)]
mod tests {
    use serde_json::json;

    use super::*;

    fn parse(value: serde_json::Value) -> Result<ModeratorRoles, String> {
        let roles: ModeratorRoles =
            serde_json::from_value(value).map_err(|error| error.to_string())?;
        roles.validate()?;
        Ok(roles)
    }

    #[test]
    fn any_listed_role_makes_a_moderator() {
        let roles = parse(json!({ "role_ids": ["11", "12"] })).unwrap();
        assert!(roles.grants(&["9".into(), "12".into()]));
        assert!(!roles.grants(&["9".into()]));
        assert!(!roles.grants(&[]));
    }

    #[test]
    fn roles_are_discord_ids() {
        for bad in [
            json!({ "role_ids": [] }),
            json!({ "role_ids": ["Moderator"] }),
            json!({ "role_ids": ["2"], "guild_id": "1" }),
            json!({ "role_ids": ["2"], "token": "x" }),
        ] {
            assert!(parse(bad.clone()).is_err(), "{bad}");
        }
    }
}
