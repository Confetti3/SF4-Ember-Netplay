//! The Windows helper's command line, as the launcher writes it
//! (HelperProcess.cxx): `--pipe NAME [--relay-only] [--log-dir DIR] [--check-clock]`.
use std::{ffi::OsString, path::PathBuf};

#[derive(Debug, PartialEq, Eq)]
pub struct Launch {
    pub pipe: String,
    pub relay_only: bool,
    /// Check this PC's clock against Ember's server (`service/clock.rs`). Only
    /// the launcher sets it.
    pub check_clock: bool,
    /// The folder the launcher and the game log to; the helper writes
    /// `helper_log::FILE` there.
    pub log_dir: Option<PathBuf>,
}

/// None for anything else: a missing pipe name, an unknown or repeated
/// option, or an empty folder.
pub fn parse(args: impl IntoIterator<Item = OsString>) -> Option<Launch> {
    let mut args = args.into_iter();
    if args.next()? != "--pipe" {
        return None;
    }
    let mut launch = Launch {
        pipe: args.next()?.into_string().ok()?,
        relay_only: false,
        check_clock: false,
        log_dir: None,
    };
    while let Some(option) = args.next() {
        if option == "--relay-only" && !launch.relay_only {
            launch.relay_only = true;
        } else if option == "--check-clock" && !launch.check_clock {
            launch.check_clock = true;
        } else if option == "--log-dir" && launch.log_dir.is_none() {
            let folder = args.next().filter(|folder| !folder.is_empty())?;
            launch.log_dir = Some(folder.into());
        } else {
            return None;
        }
    }
    Some(launch)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn parsed(args: &[&str]) -> Option<Launch> {
        parse(args.iter().map(OsString::from))
    }

    #[test]
    fn the_log_folder_is_optional_and_comes_in_any_order() {
        let pipe = r"\\.\pipe\sf4-net-00";
        assert_eq!(
            parsed(&["--pipe", pipe]),
            Some(Launch {
                pipe: pipe.into(),
                relay_only: false,
                check_clock: false,
                log_dir: None
            })
        );
        let both = Some(Launch {
            pipe: pipe.into(),
            relay_only: true,
            check_clock: false,
            log_dir: Some(r"C:\Users\p\AppData\Roaming\sf4e\logs".into()),
        });
        let folder = r"C:\Users\p\AppData\Roaming\sf4e\logs";
        assert_eq!(
            parsed(&["--pipe", pipe, "--relay-only", "--log-dir", folder]),
            both
        );
        assert_eq!(
            parsed(&["--pipe", pipe, "--log-dir", folder, "--relay-only"]),
            both
        );
    }

    #[test]
    fn the_clock_check_is_asked_for_by_name() {
        let pipe = r"\\.\pipe\sf4-net-00";
        let asked = parsed(&["--pipe", pipe, "--check-clock", "--relay-only"]).unwrap();
        assert!(asked.check_clock && asked.relay_only);
        assert!(!parsed(&["--pipe", pipe]).unwrap().check_clock);
    }

    #[test]
    fn anything_else_is_refused() {
        let pipe = r"\\.\pipe\sf4-net-00";
        assert_eq!(parsed(&[]), None);
        assert_eq!(parsed(&["--pipe"]), None);
        assert_eq!(parsed(&["--relay-only", "--pipe", pipe]), None);
        assert_eq!(parsed(&["--pipe", pipe, "--log-dir"]), None);
        assert_eq!(parsed(&["--pipe", pipe, "--log-dir", ""]), None);
        assert_eq!(
            parsed(&["--pipe", pipe, "--log-dir", "a", "--log-dir", "b"]),
            None
        );
        assert_eq!(
            parsed(&["--pipe", pipe, "--relay-only", "--relay-only"]),
            None
        );
        assert_eq!(
            parsed(&["--pipe", pipe, "--check-clock", "--check-clock"]),
            None
        );
        assert_eq!(parsed(&["--pipe", pipe, "--verbose"]), None);
    }
}
