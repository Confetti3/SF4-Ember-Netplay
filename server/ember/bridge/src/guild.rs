//! Ember's Discord server as the app's bot reads it (`Authorization: Bot`):
//! the supporter role's holders (`supporters::members`) and a moderator's
//! roles (`moderation::roles`).
//!
//! Discord's rate limits are honoured: when an answer says none of its
//! bucket is left (`X-RateLimit-Remaining: 0`), the caller is told to wait
//! `X-RateLimit-Reset-After` before the next; a 429 waits its `retry_after`
//! and asks again, a few times. A wait longer than `MAX_WAIT` fails instead.
use std::{fmt, time::Duration};

use reqwest::{Response, header::HeaderMap};
use serde::{Deserialize, de::DeserializeOwned};

use crate::util::read_bounded;

/// The longest wait for a rate limit within one read.
const MAX_WAIT: Duration = Duration::from_secs(60);
/// Times one request is made when Discord answers 429.
const TRIES: usize = 3;

/// Why Discord's answer could not be read. Says nothing of any member.
#[derive(Debug, PartialEq, Eq)]
pub enum Failure {
    Unreachable,
    /// 401, 403 or 404: the token, the bot's place in the server, the
    /// Server Members intent, or for one member, that they are not in it.
    Refused(u16),
    Status(u16),
    /// Still limited after `TRIES`, or asked to wait past `MAX_WAIT`.
    RateLimited,
    /// Not the answer asked for, larger than its limit, or (for the member
    /// list) not in ascending user IDs.
    Unreadable,
    /// A member list longer than its reader reads.
    TooMany,
}

impl fmt::Display for Failure {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Unreachable => f.write_str("Discord could not be reached"),
            Self::Refused(status) => write!(
                f,
                "Discord refused the bot ({status}): check the bot token, that the bot is in \
                 the server and that the app's Server Members intent is on"
            ),
            Self::Status(status) => write!(f, "Discord answered {status}"),
            Self::RateLimited => f.write_str("Discord's rate limit outlasted the read"),
            Self::Unreadable => f.write_str("Discord's answer could not be read"),
            Self::TooMany => f.write_str("the server has more members than are read"),
        }
    }
}

/// `GET url` as the bot, asked again after each 429 up to `TRIES` times: the
/// answer read as `T` from at most `max_bytes`, and how long the next request
/// must wait when the bucket is spent.
pub async fn get<T: DeserializeOwned>(
    client: &reqwest::Client,
    url: &str,
    token: &str,
    max_bytes: usize,
) -> Result<(T, Option<Duration>), Failure> {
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
                let body = read_bounded(response, max_bytes)
                    .await
                    .ok_or(Failure::Unreadable)?;
                let answer = serde_json::from_slice(&body).map_err(|_| Failure::Unreadable)?;
                return Ok((answer, wait));
            }
            429 => tokio::time::sleep(capped(retry_after(response).await)?).await,
            401 | 403 | 404 => return Err(Failure::Refused(status)),
            _ => return Err(Failure::Status(status)),
        }
    }
    Err(Failure::RateLimited)
}

/// `wait`, or a failure when it is longer than a read waits.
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

/// How long until the bucket refills, when an answer says none of it is left.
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
