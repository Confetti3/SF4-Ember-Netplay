//! Recent authenticated game activity. Only game names and opaque, comparable
//! ID digests reach the private, local snapshots; the website publishes counts.
mod publisher;
pub(crate) use publisher::Publisher;

use std::{collections::HashMap, sync::Mutex};

use ember_protocol::EmberId;
use hmac::{Hmac, Mac};
use sha2::Sha256;

use crate::util::hex;

// The count covers every product whose activity can reach the bridge, not
// only the protocol's games: an assignments request can name SFxT, which has
// no `ember_protocol::game::Game` variant here.
#[derive(Clone, Copy, PartialEq, Eq, Hash)]
pub(crate) enum Game {
    Usf4,
    Sfv,
    Sfxt,
}

impl Game {
    pub(crate) fn named(game: &str) -> Option<Self> {
        [Self::Usf4, Self::Sfv, Self::Sfxt]
            .into_iter()
            .find(|value| value.as_str() == game)
    }

    fn as_str(self) -> &'static str {
        match self {
            Self::Usf4 => ember_protocol::friends::DEFAULT_GAME,
            Self::Sfv => "sfv",
            Self::Sfxt => "sfxt",
        }
    }
}

// Allow a missed 60-second assignment poll plus a little scheduling slack.
const ACTIVE_SECS: u64 = 135;
const MAX_PAIRS: usize = 20_000;

#[derive(Default)]
struct Window {
    seen: HashMap<(Game, [u8; 16]), u64>,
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

    pub(crate) fn observe(&self, id: &EmberId, game: Game, now: u64) {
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
            active.observe(&id(), Game::Usf4, 201);
            assert!(active.snapshot(234).is_none());
            active.snapshot(235).unwrap()
        };
        assert_eq!(snapshot(1), snapshot(1));
        assert_ne!(snapshot(1), snapshot(2));
    }

    #[test]
    fn duplicate_and_late_updates_do_not_skew_expiry() {
        let active = Active::new(&[1; 32], 0);
        active.observe(&id(), Game::Usf4, 100);
        active.observe(&id(), Game::Usf4, 160);
        active.observe(&id(), Game::Usf4, 120);
        active.observe(&id(), Game::Sfv, 100);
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
        active
            .window
            .lock()
            .unwrap()
            .seen
            .extend((0..MAX_PAIRS as u128).map(|n| ((Game::Sfv, n.to_le_bytes()), 100)));
        active.observe(&id(), Game::Usf4, 130);
        assert!(active.snapshot(235).is_none());
        assert_eq!(active.snapshot(265).unwrap(), "ember-online-v1 265\n");
    }
}
