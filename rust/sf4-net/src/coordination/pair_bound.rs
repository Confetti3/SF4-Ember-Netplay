//! Whether a committed checkpoint seats a probe's pair.

use super::*;

pub(super) fn probe_pair_identities_valid(
    source_incarnation: u64,
    target_incarnation: u64,
    source_endpoint: &str,
    target_endpoint: &str,
    pair_revision: u64,
) -> bool {
    !(source_incarnation == 0
        || target_incarnation == 0
        || source_incarnation == target_incarnation
        || source_endpoint.is_empty()
        || target_endpoint.is_empty()
        || source_endpoint == target_endpoint
        || pair_revision == 0)
}

/// Validate the native room projection which a committed probe is allowed to
/// use.  This is deliberately a small JSON boundary rather than a native
/// model dependency: the helper must reject malformed or stale projections
/// before opening a GAME_ALPN stream.
pub fn committed_probe_pair_bound(
    checkpoint: &str,
    source_incarnation: u64,
    target_incarnation: u64,
    source_endpoint: &str,
    target_endpoint: &str,
    pair_revision: u64,
) -> bool {
    if checkpoint.is_empty()
        || !probe_pair_identities_valid(
            source_incarnation,
            target_incarnation,
            source_endpoint,
            target_endpoint,
            pair_revision,
        )
    {
        return false;
    }
    let Some(envelope) = envelope_view(checkpoint) else {
        return false;
    };
    probe_pair_bound_in(
        &envelope,
        source_incarnation,
        target_incarnation,
        source_endpoint,
        target_endpoint,
        pair_revision,
    )
}

/// `committed_probe_pair_bound` on a parsed envelope, or its view.
pub(super) fn probe_pair_bound_in(
    envelope: &Value,
    source_incarnation: u64,
    target_incarnation: u64,
    source_endpoint: &str,
    target_endpoint: &str,
    pair_revision: u64,
) -> bool {
    // Raft stores the complete native SessionProposal JSON.  The portable
    // RecoveryCheckpoint used for pair binding is its nested `checkpoint`
    // member; accepting a flat object here would allow tests or a malformed
    // peer to bypass the proposal identity boundary.
    let Some(root) = envelope.get("checkpoint") else {
        return false;
    };
    let Some(stable_members) = root.get("members").and_then(Value::as_array) else {
        return false;
    };
    let member_for = |incarnation: u64, endpoint: &str| {
        stable_members.iter().find_map(|row| {
            let row_incarnation = row
                .get("incarnation")
                .and_then(Value::as_u64)
                .or_else(|| row.get("data")?.get("incarnation")?.as_u64())?;
            let row_endpoint = row
                .get("data")
                .and_then(|data| {
                    data.get("authenticatedEndpoint")
                        .or_else(|| data.get("authenticated_endpoint"))
                })
                .and_then(Value::as_str)?;
            if row_incarnation == incarnation && row_endpoint == endpoint {
                row.get("member").and_then(Value::as_u64)
            } else {
                None
            }
        })
    };
    let Some(source_member) = member_for(source_incarnation, source_endpoint) else {
        return false;
    };
    let Some(target_member) = member_for(target_incarnation, target_endpoint) else {
        return false;
    };
    if source_member == 0 || target_member == 0 || source_member == target_member {
        return false;
    }
    let Some(room_checkpoint) = root.get("room") else {
        return false;
    };
    let Some(room) = room_checkpoint.get("snapshot") else {
        return false;
    };
    let Some(room_members) = room.get("members").and_then(Value::as_array) else {
        return false;
    };
    let member_present = |member: u64| {
        room_members
            .iter()
            .any(|row| row.get("id").and_then(Value::as_u64) == Some(member))
    };
    // Probing measures the authorized seated pair before Ready publishes
    // native fighter selections. Selection is not a network permission.
    if !member_present(source_member) || !member_present(target_member) {
        return false;
    }
    room.get("tables")
        .and_then(Value::as_array)
        .is_some_and(|tables| {
            tables.iter().any(|table| {
                table.get("revision").and_then(Value::as_u64) == Some(pair_revision)
                    && ProbeTableLayout::parse(table)
                        .is_some_and(|layout| layout.binds(source_member, target_member))
            })
        })
}

/// The opposing seats a committed table's native layout defines. The room
/// model stays the authority; the helper only needs who can face whom.
enum ProbeTableLayout {
    Singles {
        p1: u64,
        p2: u64,
    },
    Pairs {
        p1: u64,
        p2: u64,
        partners: [u64; 2],
    },
    DuoVsSolo {
        p1: u64,
        p2: u64,
        partner: u64,
    },
    CoopTraining,
}

impl ProbeTableLayout {
    /// Read the layout from the native room JSON. `teams` and `pair_play` are
    /// omitted for Singles and Scramble; unknown values and a member holding
    /// two occupied seats are malformed.
    fn parse(table: &Value) -> Option<Self> {
        let teams = optional_u64(table, "teams", 0)?;
        let pair_play = match table.get("rules") {
            None => 0,
            Some(rules) if rules.is_object() => optional_u64(rules, "pair_play", 0)?,
            Some(_) => return None,
        };
        let p1 = table.get("p1")?.as_u64()?;
        let p2 = table.get("p2")?.as_u64()?;
        let layout = match (teams, pair_play) {
            (0, 0) => Self::Singles { p1, p2 },
            (1, 0..=3) => {
                let partners = table.get("partners")?.get("members")?.as_array()?;
                if partners.len() != 2 {
                    return None;
                }
                let partners = [partners[0].as_u64()?, partners[1].as_u64()?];
                match pair_play {
                    0 | 1 => Self::Pairs { p1, p2, partners },
                    2 if partners[1] == 0 => Self::DuoVsSolo {
                        p1,
                        p2,
                        partner: partners[0],
                    },
                    3 => Self::CoopTraining,
                    _ => return None,
                }
            }
            _ => return None,
        };
        (!layout.has_duplicate_seats()).then_some(layout)
    }

    fn has_duplicate_seats(&self) -> bool {
        fn duplicated(seats: &[u64]) -> bool {
            seats
                .iter()
                .enumerate()
                .any(|(at, member)| *member != 0 && seats[..at].contains(member))
        }
        match self {
            Self::Singles { p1, p2 } => duplicated(&[*p1, *p2]),
            Self::Pairs { p1, p2, partners } => duplicated(&[*p1, *p2, partners[0], partners[1]]),
            Self::DuoVsSolo { p1, p2, partner } => duplicated(&[*p1, *p2, *partner]),
            Self::CoopTraining => false,
        }
    }

    fn binds(&self, source: u64, target: u64) -> bool {
        if source == 0 || target == 0 || source == target {
            return false;
        }
        let opposite =
            |a: u64, b: u64| (a == source && b == target) || (a == target && b == source);
        match self {
            Self::Singles { p1, p2 } => opposite(*p1, *p2),
            Self::Pairs { p1, p2, partners } => {
                opposite(*p1, *p2) || opposite(partners[0], partners[1])
            }
            Self::DuoVsSolo { p1, p2, partner } => opposite(*p1, *p2) || opposite(*partner, *p2),
            Self::CoopTraining => false,
        }
    }
}

fn optional_u64(object: &Value, key: &str, absent: u64) -> Option<u64> {
    match object.get(key) {
        None => Some(absent),
        Some(value) => value.as_u64(),
    }
}
