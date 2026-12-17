//! Recent authenticated game activity. Only game names and opaque, comparable
//! ID digests reach the private, local snapshots; the website publishes counts.
mod publisher;
pub(crate) use publisher::Publisher;

use std::{collections::HashMap, sync::Mutex};

use ember_protocol::{EmberId, game::Game};
use hmac::{Hmac, Mac};
use sha2::Sha256;

use crate::util::hex;

/// Every product whose activity can reach the bridge: Ember's own are the
/// protocol's `Game`, and SFxT is the one other product an assignments or
/// friends-sync game name can be.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub(crate) enum ActivityGame {
    Ember(Game),
    Sfxt,
}

impl ActivityGame {
    /// The one product name outside Ember's protocol games.
    const SFXT: &'static str = "sfxt";

    /// The product a game name is. Ember's names are the protocol's parser's,
    /// and `sfxt` is the one extra name.
    pub(crate) fn parse(name: &str) -> Option<Self> {
        Game::parse(name)
            .map(Self::Ember)
            .or_else(|| (name == Self::SFXT).then_some(Self::Sfxt))
    }

    /// The name an activity snapshot writes: the protocol's name for an
    /// Ember game, and the one extra.
    pub(crate) fn as_str(self) -> &'static str {
        match self {
            Self::Ember(game) => game.as_str(),
            Self::Sfxt => Self::SFXT,
        }
    }
}

impl From<Game> for ActivityGame {
    fn from(game: Game) -> Self {
        Self::Ember(game)
    }
}

// Allow a missed 60-second assignment poll plus a little scheduling slack.
const ACTIVE_SECS: u64 = 135;
const MAX_PAIRS: usize = 20_000;

#[derive(Default)]
struct Window {
    seen: HashMap<(ActivityGame, [u8; 16]), u64>,
    // If an observation was lost, the count is incomplete until that
    // observation would have expired, even if other entries expire first.
    incomplete_until: u64,
}

pub(crate) struct Active {
    window: Mutex<Window>,
    tag: Hmac<Sha256>,
}

impl Active {
    fn new(key: &[u8; 32], now: u64) -> Self {
        let mut tag = Hmac::<Sha256>::new_from_slice(key).expect("fixed length key");
        tag.update(b"ember-online-v1\0");
        Self {
            window: Mutex::new(Window {
                incomplete_until: now.saturating_add(ACTIVE_SECS),
                ..Window::default()
            }),
            tag,
        }
    }

    pub(crate) fn observe(&self, id: &EmberId, game: ActivityGame, now: u64) {
        let mut tag = self.tag.clone();
        tag.update(id.as_str().as_bytes());
        let hash = tag.finalize().into_bytes();
        let key = (game, hash[..16].try_into().unwrap());
        let mut window = self.window.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(last) = window.seen.get_mut(&key) {
            *last = (*last).max(now);
        } else if window.seen.len() < MAX_PAIRS {
            window.seen.insert(key, now);
        } else {
            window.incomplete_until = window.incomplete_until.max(now.saturating_add(ACTIVE_SECS));
        }
    }

    pub(crate) fn snapshot(&self, now: u64) -> Option<String> {
        let pairs = {
            let mut window = self.window.lock().unwrap_or_else(|e| e.into_inner());
            window
                .seen
                .retain(|_, last| now.saturating_sub(*last) < ACTIVE_SECS);
            if now < window.incomplete_until {
                return None;
            }
            window.seen.keys().copied().collect::<Vec<_>>()
        };
        // Freshness is the publication time, not the last player's poll.
        let mut text = format!("ember-online-v1 {now}\n");
        for (game, digest) in pairs {
            text.push_str(game.as_str());
            text.push(' ');
            text.push_str(&hex(&digest));
            text.push('\n');
        }
        Some(text)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn id() -> EmberId {
        EmberId::parse(&format!("emb1_{}", "a".repeat(52))).unwrap()
    }

    #[test]
    fn a_new_publisher_warms_up_and_only_matches_the_same_key() {
        let snapshot = |key| {
            let active = Active::new(&[key; 32], 100);
            active.observe(&id(), Game::Usf4.into(), 201);
            assert!(active.snapshot(234).is_none());
            active.snapshot(235).unwrap()
        };
        assert_eq!(snapshot(1), snapshot(1));
        assert_ne!(snapshot(1), snapshot(2));
    }

    #[test]
    fn duplicate_and_late_updates_do_not_skew_expiry() {
        let active = Active::new(&[1; 32], 0);
        active.observe(&id(), Game::Usf4.into(), 100);
        active.observe(&id(), Game::Usf4.into(), 160);
        active.observe(&id(), Game::Usf4.into(), 120);
        active.observe(&id(), Game::Sfv.into(), 100);
        let text = active.snapshot(234).unwrap();
        assert_eq!(text.lines().count(), 3);
        assert!(!text.contains(id().as_str()));
        let text = active.snapshot(235).unwrap();
        assert!(text.starts_with("ember-online-v1 235\nusf4 "));
        assert_eq!(text.lines().count(), 2);
        assert_eq!(active.snapshot(295).unwrap(), "ember-online-v1 295\n");
    }

    #[test]
    fn overflow_withholds_totals_until_the_missed_pair_would_expire() {
        let active = Active::new(&[1; 32], 0);
        active.window.lock().unwrap().seen.extend(
            (0..MAX_PAIRS as u128).map(|n| ((ActivityGame::from(Game::Sfv), n.to_le_bytes()), 100)),
        );
        active.observe(&id(), Game::Usf4.into(), 130);
        assert!(active.snapshot(235).is_none());
        assert_eq!(active.snapshot(265).unwrap(), "ember-online-v1 265\n");
    }
}
