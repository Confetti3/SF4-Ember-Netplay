//! Reading the supporter role's holders from Discord: `GET
//! /guilds/{guild}/members`, a page of up to `PAGE` members at a time in
//! ascending user ID, each page after the highest ID of the one before, with
//! the bot's token (`Authorization: Bot`). The listing needs the app's Server
//! Members intent; without it, or without the bot in the server, Discord
//! refuses it. Ember's server is about 2,200 members, three pages.
//!
//! Discord's rate limits are honoured: when a page says none of its bucket is
//! left (`X-RateLimit-Remaining: 0`), the next waits `X-RateLimit-Reset-After`;
//! a 429 waits its `retry_after` and asks again, a few times. A wait longer
//! than `MAX_WAIT` ends the sync instead, and the next one tries again.
use std::{collections::HashSet, fmt, time::Duration};

use reqwest::{Response, header::HeaderMap};
use serde::Deserialize;

use crate::{config::SupporterRole, util::read_bounded};

/// Members a page asks for: Discord's most.
const PAGE: usize = 1000;
/// Pages a sync reads at most: a server of 100,000 members.
const MAX_PAGES: usize = 100;
/// The largest page read. A member with every field Discord sends is well
/// under a kilobyte.
const MAX_PAGE_BYTES: usize = 4 * 1024 * 1024;
/// The longest wait for a rate limit within one sync.
const MAX_WAIT: Duration = Duration::from_secs(60);
/// Times one page is asked for when Discord answers 429.
const TRIES: usize = 3;

/// A sync's result: the holders' user IDs and how many members were read.
pub struct Scan {
    pub holders: HashSet<String>,
    pub members: usize,
}

/// Why a sync read nothing. Says nothing of any member.
#[derive(Debug, PartialEq, Eq)]
pub enum Failure {
    Unreachable,
    /// 401, 403 or 404: the token, the bot's place in the server or the
    /// Server Members intent.
    Refused(u16),
    Status(u16),
    /// Still limited after `TRIES`, or asked to wait past `MAX_WAIT`.
    RateLimited,
    /// Not a member list, larger than `MAX_PAGE_BYTES`, or not in ascending
    /// user IDs.
    Unreadable,
    /// More than `MAX_PAGES` pages.
    TooMany,
}

impl fmt::Display for Failure {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Unreachable => f.write_str("Discord could not be reached"),
            Self::Refused(status) => write!(
                f,
                "Discord refused the member list ({status}): check the bot token, that the bot \
                 is in the server and that the app's Server Members intent is on"
            ),
            Self::Status(status) => write!(f, "Discord answered {status}"),
            Self::RateLimited => f.write_str("Discord's rate limit outlasted the sync"),
            Self::Unreadable => f.write_str("Discord's member list could not be read"),
            Self::TooMany => write!(f, "the server has more than {} members", PAGE * MAX_PAGES),
        }
    }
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

/// The holders of `role` among its server's members.
pub async fn holders(
    client: &reqwest::Client,
    api_base: &str,
    token: &str,
    role: &SupporterRole,
) -> Result<Scan, Failure> {
    let mut scan = Scan {
        holders: HashSet::new(),
        members: 0,
    };
    let mut after = 0u64;
    for _ in 0..MAX_PAGES {
        let url = format!(
            "{api_base}/v10/guilds/{}/members?limit={PAGE}&after={after}",
            role.guild_id
        );
        let (page, wait) = page(client, &url, token).await?;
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

/// One page, asked again after each 429 up to `TRIES` times, and how long
/// the next must wait when the bucket is spent.
async fn page(
    client: &reqwest::Client,
    url: &str,
    token: &str,
) -> Result<(Vec<Member>, Option<Duration>), Failure> {
    for _ in 0..TRIES {
        let response = client
            .get(url)
            .header("authorization", format!("Bot {token}"))
            .send()
            .await
            .map_err(|_| Failure::Unreachable)?;
        let status = response.status().as_u16();
        match status {
            200 => {
                let wait = spent(response.headers()).map(capped).transpose()?;
                let body = read_bounded(response, MAX_PAGE_BYTES)
                    .await
                    .ok_or(Failure::Unreadable)?;
                let page = serde_json::from_slice(&body).map_err(|_| Failure::Unreadable)?;
                return Ok((page, wait));
            }
            429 => tokio::time::sleep(capped(retry_after(response).await)?).await,
            401 | 403 | 404 => return Err(Failure::Refused(status)),
            _ => return Err(Failure::Status(status)),
        }
    }
    Err(Failure::RateLimited)
}

/// `wait`, or a failure when it is longer than a sync waits.
fn capped(wait: Duration) -> Result<Duration, Failure> {
    if wait <= MAX_WAIT {
        Ok(wait)
    } else {
        Err(Failure::RateLimited)
    }
}

fn seconds(text: &str) -> Option<Duration> {
    text.trim()
        .parse::<f64>()
        .ok()
        .and_then(|seconds| Duration::try_from_secs_f64(seconds).ok())
}

fn header<'a>(headers: &'a HeaderMap, name: &str) -> Option<&'a str> {
    headers.get(name)?.to_str().ok()
}

/// How long until the bucket refills, when a page says none of it is left.
fn spent(headers: &HeaderMap) -> Option<Duration> {
    if header(headers, "x-ratelimit-remaining")?.trim() != "0" {
        return None;
    }
    Some(
        header(headers, "x-ratelimit-reset-after")
            .and_then(seconds)
            .unwrap_or(Duration::from_secs(1)),
    )
}

/// A 429's wait: its body's `retry_after` (seconds, fractional), else the
/// `Retry-After` header, else a second.
async fn retry_after(response: Response) -> Duration {
    #[derive(Deserialize)]
    struct Limited {
        retry_after: f64,
    }
    let headed = header(response.headers(), "retry-after").and_then(seconds);
    let bodied = read_bounded(response, 64 * 1024)
        .await
        .and_then(|body| serde_json::from_slice::<Limited>(&body).ok())
        .and_then(|limited| Duration::try_from_secs_f64(limited.retry_after).ok());
    bodied.or(headed).unwrap_or(Duration::from_secs(1))
}
