//! A site's allowance of requests, for a site whose definition limits them
//! (`provider::Limits`): per calendar month and per day in UTC,
//! counted by day in the database so a restart does not reset them. A
//! sign-in's exchange takes its two requests (the token and `/me`) before it
//! calls the site, so neither limit is ever passed; one the site refuses
//! still counts both. Each refusal by a limit, the hourly start limit
//! included, is logged once per hour or day (`refused`), so an operator sees
//! a drain without the drain filling the log.
//!
//! Each caller takes at most half of the day (`share`): an Ember ID,
//! for its own sign-ins, sign-ups and desk actions, or the web desk's
//! sign-ins together. One player or one busy event cannot spend the day
//! for everyone.
use rusqlite::{Transaction, params};

use super::provider::Limits;
use crate::{AppState, error::Result};

/// Requests a sign-in's exchange makes.
pub const PER_SIGN_IN: u64 = 2;

/// A limit that refused a sign-in.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Cap {
    StartsPerHour,
    Share,
    Day,
    Month,
}

impl Cap {
    /// The setting that sets it.
    fn setting(self) -> &'static str {
        match self {
            Self::StartsPerHour => "starts_per_hour",
            Self::Share => "share of daily_request_budget",
            Self::Day => "daily_request_budget",
            Self::Month => "monthly_request_budget",
        }
    }

    /// Seconds from `now` until a refusal by a budget may pass: the next
    /// UTC day for the day's. The month's is not worked out, and the hour's
    /// is the limiter's to say.
    pub fn retry_after(self, now: u64) -> Option<u64> {
        match self {
            Self::Share | Self::Day => Some(24 * 3600 - now % (24 * 3600)),
            Self::StartsPerHour | Self::Month => None,
        }
    }

    /// How often a refusal by it is logged at most.
    fn logged_every(self) -> u64 {
        match self {
            Self::StartsPerHour => 3600,
            Self::Share | Self::Day | Self::Month => 24 * 3600,
        }
    }
}

/// Logs that `cap` refused a sign-in on site `site`, unless it was logged within
/// the last hour (the start limit) or day (the budgets).
pub fn refused(state: &AppState, site: &str, cap: Cap) {
    let key = format!("site-refused:{site}:{}", cap.setting());
    if state
        .rate
        .check(&key, 1, cap.logged_every(), state.now())
        .is_ok()
    {
        eprintln!(
            "ember-bridge: sign-in on {site} refused: its {} is reached",
            cap.setting()
        );
    }
}

/// Whether a sign-in finished on `surface` (the website, the web desk) may
/// exchange its code with `site` now: at most `per_minute` across the bridge,
/// whoever started them. Counted where the site is asked, not at the start,
/// which asks nothing and is limited per address: a start nobody finishes
/// then costs no one a sign-in, and a burst is over within the minute. A
/// refusal is logged once an hour.
pub fn exchange(state: &AppState, surface: &str, site: &str, per_minute: usize) -> bool {
    let now = state.now();
    let key = format!("exchanges:{surface}:{site}");
    if state.rate.check(&key, per_minute, 60, now).is_ok() {
        return true;
    }
    if state
        .rate
        .check(&format!("held:{key}"), 1, 3600, now)
        .is_ok()
    {
        eprintln!(
            "ember-bridge: {surface} sign-ins on {site} held back: more than {per_minute} a minute"
        );
    }
    false
}

/// Today's key, what was spent today and this month, and what `caller`
/// spent today.
fn spent(
    tx: &Transaction<'_>,
    site: &str,
    caller: &str,
    now: u64,
) -> Result<(String, u64, u64, u64)> {
    let day: String = tx.query_row(
        "SELECT strftime('%Y-%m-%d', ?1, 'unixepoch')",
        [now],
        |row| row.get(0),
    )?;
    let (today, month): (u64, u64) = tx.query_row(
        "SELECT COALESCE(SUM(CASE WHEN day = ?2 THEN spent END), 0), COALESCE(SUM(spent), 0)
         FROM site_requests WHERE site = ?1 AND day LIKE substr(?2, 1, 7) || '-%'",
        params![site, day],
        |row| Ok((row.get(0)?, row.get(1)?)),
    )?;
    let mine: u64 = tx.query_row(
        "SELECT COALESCE(SUM(spent), 0) FROM site_request_shares
         WHERE site = ?1 AND day = ?2 AND caller = ?3",
        params![site, day, caller],
        |row| row.get(0),
    )?;
    Ok((day, today, month, mine))
}

/// Whether spending from `before` to `after` passes 80% of the month's
/// budget. Counts only grow within a month, so it happens once.
fn passes_warning(before: u64, after: u64, monthly: u64) -> bool {
    before * 5 < monthly * 4 && after * 5 >= monthly * 4
}

/// The budget, today's or this month's, without room for a sign-in's
/// exchange at `now`, if any, read in the caller's write.
pub fn full(
    tx: &Transaction<'_>,
    site: &str,
    caller: &str,
    now: u64,
    limits: Limits,
) -> Result<Option<Cap>> {
    let (_, today, month, mine) = spent(tx, site, caller, now)?;
    Ok(cap(today, month, mine, PER_SIGN_IN, limits))
}

/// The most one caller spends of a day: half, and at least one exchange.
fn share(limits: Limits) -> u64 {
    (limits.daily_request_budget / 2).max(PER_SIGN_IN)
}

/// The budget without room for `need` requests, if any.
fn cap(today: u64, month: u64, mine: u64, need: u64, limits: Limits) -> Option<Cap> {
    if month + need > limits.monthly_request_budget {
        Some(Cap::Month)
    } else if today + need > limits.daily_request_budget {
        Some(Cap::Day)
    } else if mine + need > share(limits) {
        Some(Cap::Share)
    } else {
        None
    }
}

/// Takes `need` requests (`PER_SIGN_IN` for a sign-in's exchange, one for
/// most desk actions) from today's and this month's budgets and from
/// `caller`'s share, or says there is none left, logging the refusal. Logs
/// a warning when the month passes 80% of its budget.
pub async fn spend(
    state: &AppState,
    site: &str,
    caller: &str,
    need: u64,
    limits: Limits,
) -> Result<bool> {
    let (now, id, caller) = (state.now(), site.to_owned(), caller.to_owned());
    let spent = state
        .db
        .write(move |tx| {
            let (day, today, month, mine) = spent(tx, &id, &caller, now)?;
            if let Some(cap) = cap(today, month, mine, need, limits) {
                return Ok(Err(cap));
            }
            tx.execute(
                "INSERT INTO site_requests (site, day, spent) VALUES (?1, ?2, ?3)
                 ON CONFLICT (site, day) DO UPDATE SET spent = spent + excluded.spent",
                params![id, day, need],
            )?;
            tx.execute(
                "INSERT INTO site_request_shares (site, day, caller, spent) VALUES (?1, ?2, ?3, ?4)
                 ON CONFLICT (site, day, caller) DO UPDATE SET spent = spent + excluded.spent",
                params![id, day, caller, need],
            )?;
            Ok(Ok((month, month + need)))
        })
        .await?;
    // Logged once the count is stored, so a rolled-back write does not warn.
    match spent {
        Ok((before, after)) => {
            if passes_warning(before, after, limits.monthly_request_budget) {
                eprintln!(
                    "ember-bridge: {after} of this month's {} requests to {site} are spent; \
                     sign-in stops at the budget",
                    limits.monthly_request_budget
                );
            }
            Ok(true)
        }
        Err(cap) => {
            refused(state, site, cap);
            Ok(false)
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_warning_comes_once_a_month_at_eighty_percent() {
        let passes: Vec<u64> = (0..400)
            .step_by(PER_SIGN_IN as usize)
            .filter(|&before| passes_warning(before, before + PER_SIGN_IN, 400))
            .collect();
        assert_eq!(passes, [318]);
        let limits = Limits {
            monthly_request_budget: 400,
            daily_request_budget: 40,
            starts_per_hour: 30,
        };
        assert_eq!(cap(38, 100, 0, PER_SIGN_IN, limits), None);
        assert_eq!(cap(39, 100, 0, PER_SIGN_IN, limits), Some(Cap::Day));
        assert_eq!(cap(0, 399, 0, PER_SIGN_IN, limits), Some(Cap::Month));
        assert_eq!(cap(39, 399, 0, PER_SIGN_IN, limits), Some(Cap::Month));
        // One caller takes at most half of the day: 20 of 40.
        assert_eq!(cap(30, 100, 18, PER_SIGN_IN, limits), None);
        assert_eq!(cap(30, 100, 19, PER_SIGN_IN, limits), Some(Cap::Share));
        let tiny = Limits {
            daily_request_budget: 4,
            ..limits
        };
        assert_eq!(cap(0, 0, 0, PER_SIGN_IN, tiny), None);
    }
}
