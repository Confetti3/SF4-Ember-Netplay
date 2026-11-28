//! Reading the supporter role's holders from Discord: `GET
//! /guilds/{guild}/members`, a page of up to `PAGE` members at a time in
//! ascending user ID, each page after the highest ID of the one before, with
//! the bot's token (`Authorization: Bot`). The listing needs the app's Server
//! Members intent; without it, or without the bot in the server, Discord
//! refuses it. Ember's server is about 2,200 members, three pages.
//!
//! Each page is read through `guild::get`, which honours Discord's rate
//! limits; a wait too long ends the sync, and the next one tries again.
use std::collections::HashSet;

use serde::Deserialize;

use crate::{
    config::SupporterRole,
    guild::{self, Failure},
};

/// Members a page asks for: Discord's most.
const PAGE: usize = 1000;
/// Pages a sync reads at most: a server of 100,000 members.
const MAX_PAGES: usize = 100;
/// The largest page read. A member with every field Discord sends is well
/// under a kilobyte.
const MAX_PAGE_BYTES: usize = 4 * 1024 * 1024;

/// A sync's result: the holders' user IDs and how many members were read.
pub struct Scan {
    pub holders: HashSet<String>,
    pub members: usize,
}

#[derive(Deserialize)]
struct Member {
    user: User,
    #[serde(default)]
    roles: Vec<String>,
}

#[derive(Deserialize)]
struct User {
    id: String,
}

/// The holders of `role` among server `guild_id`'s members.
pub async fn holders(
    client: &reqwest::Client,
    api_base: &str,
    token: &str,
    guild_id: &str,
    role: &SupporterRole,
) -> Result<Scan, Failure> {
    let mut scan = Scan {
        holders: HashSet::new(),
        members: 0,
    };
    let mut after = 0u64;
    for _ in 0..MAX_PAGES {
        let url = format!("{api_base}/v10/guilds/{guild_id}/members?limit={PAGE}&after={after}");
        let (page, wait) = guild::get::<Vec<Member>>(client, &url, token, MAX_PAGE_BYTES).await?;
        let mut last = after;
        for member in &page {
            let id = member
                .user
                .id
                .parse::<u64>()
                .ok()
                .filter(|id| *id > last)
                .ok_or(Failure::Unreadable)?;
            last = id;
            if member.roles.contains(&role.role_id) {
                scan.holders.insert(member.user.id.clone());
            }
        }
        scan.members += page.len();
        if page.len() < PAGE {
            return Ok(scan);
        }
        after = last;
        if let Some(wait) = wait {
            tokio::time::sleep(wait).await;
        }
    }
    Err(Failure::TooMany)
}
