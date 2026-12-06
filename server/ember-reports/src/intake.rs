use crate::refusal::Refusal;
use axum::{extract::Multipart, http::StatusCode};
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;

pub const BODY_BYTES: usize = 5 * 1024 * 1024;
pub const LOG_BYTES: usize = 192 * 1024;
pub const DUMP_BYTES: usize = 4 * 1024 * 1024;
pub const META_BYTES: usize = 16 * 1024;
// The logs one product's reports carry, as its launcher names them (the
// library's ProductIdentity: gameLog, launcherLog, crashLog), beside the
// helper's `HELPER_LOG`. The crash log is the product's crash record, which
// names a dumpless crash's module.
pub struct ProductLogs {
    // The `product` tag its events carry.
    pub product: &'static str,
    pub game: &'static str,
    pub launcher: &'static str,
    pub crash: &'static str,
}
impl ProductLogs {
    pub const fn names(&self) -> [&'static str; 4] {
        [self.game, self.launcher, self.crash, HELPER_LOG]
    }
}
pub const HELPER_LOG: &str = "sf4-net.log";
pub const SF4_LOGS: ProductLogs = ProductLogs {
    product: "sf4",
    game: "sf4e.log",
    launcher: "launcher.log",
    crash: "sf4e-crash.log",
};
pub const SFV_LOGS: ProductLogs = ProductLogs {
    product: "sfv",
    game: "sfv_ember.log",
    launcher: "launcher.log",
    crash: "sfv_ember-crash.log",
};
pub const SFXT_LOGS: ProductLogs = ProductLogs {
    product: "sfxt",
    game: "sfxt.log",
    launcher: "sfxt-launcher.log",
    crash: "sfxt-crash.log",
};
// Every product's, in this order. A report carries at most four logs, any of
// these, each once.
pub const PRODUCTS: [ProductLogs; 3] = [SF4_LOGS, SFV_LOGS, SFXT_LOGS];
pub fn allowed_log(name: &str) -> bool {
    PRODUCTS
        .iter()
        .any(|product| product.names().contains(&name))
}

#[derive(Clone, Copy, Deserialize, Serialize, PartialEq, Eq)]
#[serde(rename_all = "lowercase")]
pub enum Kind {
    Crash,
    Problem,
}
#[derive(Clone, Copy, Deserialize, Serialize)]
#[serde(rename_all = "lowercase")]
pub enum Channel {
    Stable,
    Beta,
    Nightly,
}

#[derive(Clone, Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
pub struct Meta {
    pub schema: u32,
    pub kind: Kind,
    pub app_version: String,
    pub channel: Channel,
    pub build_id: String,
    pub source_revision: String,
    pub windows_version: String,
    pub exit_code: Option<i64>,
    pub exception_code: Option<String>,
    pub crash_address: Option<String>,
    pub comment: Option<String>,
}
impl Meta {
    pub fn validate(&self) -> Result<(), Refusal> {
        fn text(s: &str, cap: usize) -> bool {
            !s.is_empty() && s.len() <= cap && !s.chars().any(char::is_control)
        }
        if self.schema != 1 {
            return Err(Refusal::UnsupportedSchema);
        }
        if !text(&self.app_version, 128)
            || !text(&self.source_revision, 128)
            || !text(&self.windows_version, 256)
        {
            return Err(Refusal::InvalidMetadata);
        }
        if self.build_id.len() != 64 || !self.build_id.bytes().all(|b| b.is_ascii_hexdigit()) {
            return Err(Refusal::InvalidBuildId);
        }
        if self
            .comment
            .as_ref()
            .is_some_and(|s| s.chars().count() > 2000)
        {
            return Err(Refusal::CommentTooLong);
        }
        if self
            .exception_code
            .as_ref()
            .is_some_and(|s| hex(s, 8).is_none())
            || self
                .crash_address
                .as_ref()
                .is_some_and(|s| hex(s, 16).is_none())
            || self
                .exit_code
                .is_some_and(|n| n < i32::MIN as i64 || n > u32::MAX as i64)
        {
            return Err(Refusal::InvalidCrashFacts);
        }
        Ok(())
    }
}
pub fn hex(s: &str, digits: usize) -> Option<u64> {
    let s = s
        .strip_prefix("0x")
        .or_else(|| s.strip_prefix("0X"))
        .unwrap_or(s);
    if s.is_empty() || s.len() > digits || !s.bytes().all(|b| b.is_ascii_hexdigit()) {
        return None;
    }
    u64::from_str_radix(s, 16).ok()
}

pub struct Report {
    pub meta: Meta,
    pub logs: BTreeMap<String, String>,
    pub minidump: Option<Vec<u8>>,
}
impl Report {
    // The product whose logs the report carries. A game or crash log names it;
    // a launcher log alone does only when one product writes that name (SF4 and
    // SFV both write `launcher.log`), and the helper's log never does.
    pub fn product(&self) -> Option<&'static ProductLogs> {
        let carries = |name: &str| self.logs.contains_key(name);
        PRODUCTS
            .iter()
            .find(|p| carries(p.game) || carries(p.crash))
            .or_else(|| {
                let mut named = PRODUCTS.iter().filter(|p| carries(p.launcher));
                let only = named.next()?;
                named.next().is_none().then_some(only)
            })
    }
}

pub type Error = (StatusCode, Refusal);
pub async fn read(mut multipart: Multipart) -> Result<Report, Error> {
    let bad = |s| (StatusCode::BAD_REQUEST, s);
    let mut meta = None;
    let mut logs = BTreeMap::new();
    let mut minidump = None;
    while let Some(mut part) = multipart
        .next_field()
        .await
        .map_err(|e| (e.status(), Refusal::InvalidMultipart))?
    {
        let name = part
            .name()
            .ok_or_else(|| bad(Refusal::MissingPartName))?
            .to_owned();
        let filename = part.file_name().map(str::to_owned);
        let cap = match name.as_str() {
            "meta" if meta.is_none() && filename.is_none() => META_BYTES,
            "minidump" if minidump.is_none() => DUMP_BYTES,
            "log" => {
                let file = filename
                    .as_deref()
                    .ok_or_else(|| bad(Refusal::MissingLogFilename))?;
                if !allowed_log(file) {
                    return Err(bad(Refusal::UnknownLogFilename));
                }
                if logs.contains_key(file) || logs.len() >= 4 {
                    return Err(bad(Refusal::DuplicateLog));
                }
                LOG_BYTES
            }
            "meta" | "minidump" => return Err(bad(Refusal::DuplicateOrInvalidPart)),
            _ => return Err(bad(Refusal::UnknownPart)),
        };
        let mut bytes = Vec::new();
        while let Some(chunk) = part
            .chunk()
            .await
            .map_err(|e| (e.status(), Refusal::InvalidMultipart))?
        {
            if bytes.len() + chunk.len() > cap {
                return Err((StatusCode::PAYLOAD_TOO_LARGE, Refusal::PartTooLarge));
            }
            bytes.extend_from_slice(&chunk);
        }
        match name.as_str() {
            "meta" => {
                let parsed: Meta =
                    serde_json::from_slice(&bytes).map_err(|_| bad(Refusal::InvalidMetaJson))?;
                parsed.validate().map_err(bad)?;
                meta = Some(parsed);
            }
            "log" => {
                let log = String::from_utf8(bytes).map_err(|_| bad(Refusal::LogNotUtf8))?;
                logs.insert(filename.unwrap(), log);
            }
            "minidump" => {
                if !bytes.starts_with(b"MDMP") {
                    return Err(bad(Refusal::InvalidMinidumpSignature));
                }
                minidump = Some(bytes);
            }
            _ => unreachable!(),
        }
    }
    Ok(Report {
        meta: meta.ok_or_else(|| bad(Refusal::MissingMeta))?,
        logs,
        minidump,
    })
}
