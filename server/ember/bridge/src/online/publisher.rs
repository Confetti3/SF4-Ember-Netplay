//! Optional, local exchange with the website. No public ingestion endpoint,
//! database access across bridges or network operation on a player request.
use std::{
    fs,
    io::{self, Write},
    path::{Path, PathBuf},
};

use super::Active;
use crate::util::{create_private, new_id};

pub(crate) struct Publisher {
    pub(crate) active: Active,
    directory: PathBuf,
}

impl Publisher {
    pub(crate) fn new(directory: PathBuf, key: &[u8; 32], now: u64) -> Self {
        Self {
            directory,
            active: Active::new(key, now),
        }
    }

    // Only the single maintenance task publishes. On a missed update the
    // reader's freshness check retires the last snapshot, not a false zero.
    pub(crate) async fn publish(&self, now: u64) {
        let snapshot = self.active.snapshot(now);
        let directory = self.directory.clone();
        let result = tokio::task::spawn_blocking(move || match snapshot {
            Some(text) => replace(&directory, text.as_bytes()),
            None => match fs::remove_file(directory.join("players")) {
                Err(e) if e.kind() == io::ErrorKind::NotFound => Ok(()),
                result => result,
            },
        })
        .await;
        if !matches!(result, Ok(Ok(()))) {
            eprintln!("maintenance: online snapshot unavailable");
        }
    }
}

fn replace(directory: &Path, bytes: &[u8]) -> io::Result<()> {
    let temp = directory.join(new_id("snapshot"));
    let mut file = create_private(&temp)?;
    let write = || {
        file.write_all(bytes)?;
        // The setgid runtime directory supplies the dedicated reader group.
        #[cfg(unix)]
        file.set_permissions(std::os::unix::fs::PermissionsExt::from_mode(0o640))?;
        drop(file);
        fs::rename(&temp, directory.join("players"))
    };
    let result = write();
    if result.is_err() {
        let _ = fs::remove_file(temp);
    }
    result
}
