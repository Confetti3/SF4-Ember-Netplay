//! Live room-recovery coordination owned by the helper actor.
//!
//! The native process owns the room checkpoint and effect journal.  This
//! module owns the authenticated Raft admission route, incarnation fencing,
//! bounded checkpoint transfer, and the pre-match route probe.  Gameplay
//! sockets are deliberately outside this state machine and are never closed
//! when coordination is unavailable.

use std::{collections::BTreeSet, io, time::Duration};

use iroh::{EndpointAddr, EndpointId};
use openraft::BasicNode;
use serde::{Deserialize, Serialize};
use tokio::task::JoinHandle;

use crate::{
    coordination::{
        AdminEntry, Coordinator, Ownership, ProbeReservation, Proposal, ReadOutcome, Standing,
    },
    coordination_iroh::IrohRpc,
};

mod deadline;
mod departure;
mod quorum;
mod transfer;
pub use crate::probe::{ProbeResult, recommended_delay, summarize_datagram_probe, summarize_probe};
pub use deadline::{AUTHORITY_READ_CAP, AUTHORITY_READ_FLOOR, ReadDeadline};
pub use transfer::{CheckpointTransfer, IncomingTransfer, hex_digest, parse_digest, sha256};

pub const MAX_CHECKPOINT_BYTES: usize = crate::coordination::MAX_CHECKPOINT;
pub const CHECKPOINT_CHUNK_BYTES: usize = 16 * 1024;
pub const CHECKPOINT_WINDOW: usize = 4;
pub const MAX_VOTERS: usize = 5;
pub const PROBE_DURATION: Duration = Duration::from_secs(5);
pub const PROBE_INTERVAL: Duration = Duration::from_millis(50);
pub const PROBE_MIN_SAMPLES: u32 = 80;
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum RecoveryPhase {
    Starting,
    Learner,
    Voter,
    Writable,
    QuorumLost,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct AuthorityState {
    pub term: u64,
    pub revision: u64,
    pub incarnation: u64,
    pub leader: String,
    pub writable: bool,
    pub leader_local: bool,
    pub phase: String,
    pub applied_digest: String,
    pub voter_count: usize,
    pub learner_count: usize,
    /// The deadline this read was given, and the round trip it followed
    /// (zero when none was known): see `ReadDeadline`.
    pub read_deadline_ms: u64,
    pub read_rtt_ms: u64,
}

/// One quorum read's coherent result. `state.term` and `state.leader_local`
/// and `leader` come from the same `Standing`, and `state.revision` is the
/// revision of `committed`. The periodic refresh acts on `committed` and the
/// reported state together; departure reads `state` and `leader` together.
#[derive(Clone)]
pub struct AuthoritySnapshot {
    pub state: AuthorityState,
    /// The Raft leader node id of the `Standing` that produced `state`.
    pub leader: Option<u64>,
    /// The committed checkpoint at `state.revision`.
    pub committed: std::sync::Arc<crate::coordination::Committed>,
}

#[derive(Clone)]
pub struct RecoverySession {
    pub room: [u8; 16],
    pub incarnation: u64,
    pub rpc: std::sync::Arc<IrohRpc>,
    pub coordinator: std::sync::Arc<Coordinator>,
    pub coordination_endpoint: EndpointId,
    /// The route when the endpoint was bound, which may not have its relay
    /// yet; peers are given `advertise`'s instead.
    pub coordination_address: EndpointAddr,
    pub primary_endpoint: EndpointId,
    pub phase: RecoveryPhase,
    pub authority_digest: [u8; 32],
    serve_task: std::sync::Arc<tokio::sync::Mutex<Option<JoinHandle<()>>>>,
    /// The last refresh read that answered. Only `refresh_snapshot` reads or
    /// consumes it; strict probes and departure never touch it.
    slow_read_grace: std::sync::Arc<quorum::SlowReadGrace>,
}

impl RecoverySession {
    /// Tests only: `host_in` for a private room on the default port.
    #[cfg(test)]
    pub async fn host(
        room: [u8; 16],
        primary_endpoint: EndpointId,
        relay_only: bool,
    ) -> io::Result<Self> {
        Self::host_in(room, primary_endpoint, relay_only, None, false).await
    }

    /// A new helper process always receives a random Raft node identity.  A
    /// stopped process is therefore admitted as a learner instead of being
    /// allowed to reuse a stale vote.
    ///
    /// The coordination endpoint is on exactly `port`, or on the default
    /// policy for `None`; a port that cannot be bound fails the host. When
    /// `server_owned`, this is the host of a server-owned room: its only voter
    /// for the room's whole life. A flag rather than an `Ownership`, since a
    /// host is never a `Member`.
    pub async fn host_in(
        room: [u8; 16],
        primary_endpoint: EndpointId,
        relay_only: bool,
        port: Option<u16>,
        server_owned: bool,
    ) -> io::Result<Self> {
        let ownership = if server_owned {
            Ownership::Host
        } else {
            Ownership::Private
        };
        let incarnation = fresh_incarnation();
        let rpc = IrohRpc::bind_owned(room, incarnation, relay_only, port, ownership).await?;
        let coordinator = std::sync::Arc::new(
            Coordinator::new_owned(room, incarnation, rpc.clone(), ownership).await?,
        );
        coordinator
            .raft()
            .initialize(std::collections::BTreeMap::from([(
                incarnation,
                BasicNode::new(rpc.identity().to_string()),
            )]))
            .await
            .map_err(|_| io::Error::other("coordination bootstrap failed"))?;
        let task_rpc = rpc.clone();
        let task_coordinator = coordinator.clone();
        let serve_task = tokio::spawn(async move {
            let _ = task_rpc.serve(task_coordinator).await;
        });
        let session = Self {
            room,
            incarnation,
            coordination_endpoint: rpc.identity(),
            coordination_address: rpc.address(),
            rpc,
            coordinator,
            primary_endpoint,
            phase: RecoveryPhase::Starting,
            authority_digest: [0; 32],
            serve_task: std::sync::Arc::new(tokio::sync::Mutex::new(Some(serve_task))),
            slow_read_grace: Default::default(),
        };
        session.wait_for_local_leader().await?;
        Ok(session)
    }

    /// Tests only: `join_in` a private room.
    #[cfg(test)]
    pub async fn join(
        room: [u8; 16],
        primary_endpoint: EndpointId,
        host_incarnation: u64,
        host_coordination: EndpointAddr,
        relay_only: bool,
    ) -> io::Result<Self> {
        Self::join_in(
            room,
            primary_endpoint,
            host_incarnation,
            host_coordination,
            relay_only,
            false,
        )
        .await
    }

    /// A join starts with a fresh learner and only the committed host route.
    /// The host later receives this process's coordination admission over the
    /// authenticated control stream and adds the learner through Raft.
    ///
    /// When `server_owned`, the room is server-owned: the learner takes the
    /// log from `host_incarnation` only, and never votes or campaigns. A flag
    /// rather than an `Ownership`, whose `Member` would name the host a second
    /// time.
    pub async fn join_in(
        room: [u8; 16],
        primary_endpoint: EndpointId,
        host_incarnation: u64,
        host_coordination: EndpointAddr,
        relay_only: bool,
        server_owned: bool,
    ) -> io::Result<Self> {
        if host_incarnation == 0 || room == [0; 16] {
            return Err(io::Error::other("invalid coordination admission"));
        }
        let ownership = if server_owned {
            Ownership::Member {
                host: host_incarnation,
            }
        } else {
            Ownership::Private
        };
        let incarnation = fresh_incarnation();
        let rpc = IrohRpc::bind_owned(room, incarnation, relay_only, None, ownership).await?;
        rpc.admit(host_incarnation, host_coordination).await?;
        let coordinator = std::sync::Arc::new(
            Coordinator::new_owned(room, incarnation, rpc.clone(), ownership).await?,
        );
        let task_rpc = rpc.clone();
        let task_coordinator = coordinator.clone();
        let serve_task = tokio::spawn(async move {
            let _ = task_rpc.serve(task_coordinator).await;
        });
        Ok(Self {
            room,
            incarnation,
            coordination_endpoint: rpc.identity(),
            coordination_address: rpc.address(),
            rpc,
            coordinator,
            primary_endpoint,
            phase: RecoveryPhase::Learner,
            authority_digest: [0; 32],
            serve_task: std::sync::Arc::new(tokio::sync::Mutex::new(Some(serve_task))),
            slow_read_grace: Default::default(),
        })
    }

    async fn wait_for_local_leader(&self) -> io::Result<()> {
        self.coordinator
            .raft()
            .wait(Some(Duration::from_secs(5)))
            .current_leader(self.incarnation, "coordination bootstrap")
            .await
            .map_err(|_| io::Error::other("coordination leader unavailable"))?;
        Ok(())
    }

    pub async fn stop(&self) {
        self.rpc.close().await;
        if let Some(task) = self.serve_task.lock().await.take() {
            task.abort();
        }
        let _ = self.coordinator.raft().shutdown().await;
    }

    pub async fn advertise(&self) -> Admission {
        let authority_term = self
            .coordinator
            .raft()
            .metrics()
            .borrow()
            .current_term
            .max(1);
        Admission {
            room: self.room,
            incarnation: self.incarnation,
            authority_term,
            coordination_endpoint: self.coordination_endpoint,
            // Taken now, not at bind: the route a peer dials must include
            // the relay, which registers after the endpoint binds.
            coordination_address: self.rpc.advertised_address().await,
            primary_endpoint: self.primary_endpoint,
        }
    }

    pub async fn admit(&self, admission: &Admission) -> io::Result<()> {
        let _membership = self.coordinator.membership_operations.lock().await;
        self.validate_admission_history(admission).await?;
        self.admit_unlocked(admission).await
    }

    async fn admit_unlocked(&self, admission: &Admission) -> io::Result<()> {
        if admission.room != self.room
            || !admission.identity_consistent()
            || admission.incarnation == self.incarnation
            || admission.coordination_endpoint == self.coordination_endpoint
            || admission.primary_endpoint == self.primary_endpoint
        {
            return Err(io::Error::other("invalid room member binding"));
        }
        self.rpc
            .admit_bound(
                admission.incarnation,
                admission.coordination_address.clone(),
                admission.primary_endpoint,
            )
            .await
    }

    async fn validate_admission_history(&self, admission: &Admission) -> io::Result<()> {
        let (members, history) = self
            .coordinator
            .store()
            .applied_membership_provenance()
            .await;
        if history.contains(&admission.incarnation) && !members.contains(&admission.incarnation) {
            self.rpc.retire(admission.incarnation).await;
            return Err(io::Error::other("retired coordination incarnation"));
        }
        Ok(())
    }

    pub async fn add_learner(&self, admission: &Admission) -> io::Result<()> {
        let _membership = self.coordinator.membership_operations.lock().await;
        self.validate_admission_history(admission).await?;
        let (members, history) = self
            .coordinator
            .store()
            .applied_membership_provenance()
            .await;
        let retired = history.difference(&members).count();
        if !history.contains(&admission.incarnation)
            && (history.len() >= crate::coordination::MAX_MEMBER_HISTORY
                || retired >= crate::coordination::MAX_RETIRED_MEMBER_HISTORY)
        {
            return Err(io::Error::other("coordination membership history full"));
        }
        self.admit_unlocked(admission).await?;
        let node = BasicNode::new(admission.coordination_endpoint.to_string());
        let result = self
            .coordinator
            .raft()
            .add_learner(admission.incarnation, node, true)
            .await
            .map_err(|_| io::Error::other("coordination learner admission failed"));
        result?;
        Ok(())
    }

    /// A server-owned room has one voter, its host: no other voter set is
    /// ever committed, whoever asks.
    fn require_voters_allowed(&self, voters: &BTreeSet<u64>) -> io::Result<()> {
        if self
            .coordinator
            .ownership()
            .permits_voters(self.incarnation, voters)
        {
            Ok(())
        } else {
            Err(io::Error::other("a server-owned room has one voter"))
        }
    }

    pub async fn promote_voters(&self, voters: BTreeSet<u64>) -> io::Result<()> {
        if voters.is_empty() || voters.len() > MAX_VOTERS {
            return Err(io::Error::other("invalid stable voter set"));
        }
        self.require_voters_allowed(&voters)?;
        let _membership = self.coordinator.membership_operations.lock().await;
        let applied = self.coordinator.store().applied_members().await;
        if !voters.is_subset(&applied) {
            return Err(io::Error::other("stable voter is not an applied member"));
        }
        self.coordinator
            .raft()
            .change_membership(voters, true)
            .await
            .map_err(|_| io::Error::other("coordination membership change failed"))?;
        Ok(())
    }

    /// Promote only while the committed checkpoint is still `revision`, whose
    /// roster the caller chose `voters` from. The linearizable read applies
    /// every entry committed so far, including a previous leader's, and the
    /// proposal lock keeps this leader from committing a new roster before
    /// the membership change. Returns false when the roster moved on; the
    /// caller retries from the newer one.
    pub async fn promote_voters_at_revision(
        &self,
        revision: u64,
        voters: BTreeSet<u64>,
    ) -> io::Result<bool> {
        let _proposals = self.coordinator.proposals.lock().await;
        self.coordinator
            .raft()
            .ensure_linearizable()
            .await
            .map_err(|_| io::Error::other("room quorum unavailable"))?;
        if self.coordinator.store().committed().await.revision() != revision {
            return Ok(false);
        }
        self.promote_voters(voters).await?;
        Ok(true)
    }

    /// Remove departed process incarnations only after the native authority
    /// has committed a checkpoint whose authenticated member set excludes
    /// them. `retain=false` removes departed voters from the active quorum;
    /// learner-only tombstones are removed by `remove_nodes` after that
    /// quorum transition has committed.
    pub async fn remove_members(&self, voters: BTreeSet<u64>) -> io::Result<()> {
        if voters.is_empty() || voters.len() > MAX_VOTERS {
            return Err(io::Error::other("invalid replacement voter set"));
        }
        self.require_voters_allowed(&voters)?;
        let _membership = self.coordinator.membership_operations.lock().await;
        self.coordinator
            .raft()
            .change_membership(voters, false)
            .await
            .map_err(|_| io::Error::other("coordination membership removal failed"))?;
        Ok(())
    }

    /// Remove learner-only incarnations after the old quorum has already
    /// committed the voter transition. OpenRaft's retain=false voter change
    /// deliberately leaves removed voters as learners, so a departed native
    /// learner needs this explicit second membership entry.
    pub async fn remove_nodes(&self, nodes: BTreeSet<u64>) -> io::Result<()> {
        if nodes.is_empty() {
            return Ok(());
        }
        let _membership = self.coordinator.membership_operations.lock().await;
        self.coordinator.remove_nodes_locked(nodes).await
    }

    pub async fn request_self_removal(&self) -> io::Result<()> {
        let leader = self
            .coordinator
            .current_leader()
            .filter(|id| *id != self.incarnation)
            .ok_or_else(|| io::Error::other("coordination successor unavailable"))?;
        self.rpc.request_self_removal(leader).await
    }

    /// A strict quorum read: never excused by the periodic refresh's
    /// slow-read grace and never consuming it. Probes and departure must use
    /// this (or `snapshot`) rather than `refresh_snapshot`.
    pub async fn state(&self) -> AuthorityState {
        self.snapshot().await.state
    }

    /// One strict quorum read. The state and the leader come from the same
    /// `Standing`, and the committed checkpoint has the state's revision.
    pub async fn snapshot(&self) -> AuthoritySnapshot {
        self.read_snapshot(None).await
    }

    /// The periodic refresh's read. Only the actor's single serialized
    /// refresh worker calls this: one slow read may be excused by
    /// `slow_read_grace`. Never use it for probes or departure.
    pub(crate) async fn refresh_snapshot(&self) -> AuthoritySnapshot {
        self.read_snapshot(Some(&self.slow_read_grace)).await
    }

    async fn read_snapshot(&self, grace: Option<&quorum::SlowReadGrace>) -> AuthoritySnapshot {
        // `writable` means the committed authority is healthy and this helper
        // has a current quorum proof. Native code still gates proposals and
        // control effects on `leader_local`; followers must be able to report
        // ready/recovering state after applying the same committed claim.
        // Route the leader's periodic health check through the same bounded,
        // exact-state authority claim served to followers. This coalesces one
        // linearizable barrier for the room instead of racing a second leader
        // barrier against every follower's authenticated claim after an
        // election. Followers still verify the claim over their own admitted
        // coordination route and compare it with their locally applied state.
        //
        // A quorum read only authorizes native writes while it is fresh, so a
        // timeout is a safe negative result: it never says that a Raft write
        // did or did not commit. How long the read may take follows the
        // room's measured round trips, since a slow route is not a lost
        // quorum.
        let deadline = self.read_deadline().await;
        // Take the committed checkpoint before the bounded read: waiting for
        // the store lock here delays the start of the read, not its deadline.
        let (before, committed) = self.coherent_standing().await;
        let started = tokio::time::Instant::now();
        let read = async {
            if self.coordinator.current_leader() == Some(self.incarnation) {
                self.coordinator.authority_claim().await.map(drop)
            } else {
                self.coordinator.read_barrier().await
            }
        };
        let outcome = match tokio::time::timeout(deadline.deadline, read).await {
            Ok(Ok(())) => ReadOutcome::Answered,
            Ok(Err(_)) => ReadOutcome::Failed,
            Err(_) => ReadOutcome::TimedOut,
        };
        crate::coordination::cost::quorum_read(started.elapsed(), outcome);
        // The term, leader and `writable` reported are the room as it stands
        // when the read ends, the moment the read is judged in (`quorum`).
        // One slow refresh read after an answer may be excused there, within
        // the grace's four seconds; the adaptive deadline still bounds every
        // read. The committed checkpoint is read with that standing so the
        // revision and digest reported match the judged term and leader.
        let after = self.coordinator.standing();
        let (standing, committed) = if after.revision == committed.revision() {
            (after, committed)
        } else {
            // A commit landed during the read: take the checkpoint at the
            // room's new revision so the reported state and digest agree.
            self.coherent_standing().await
        };
        let writable = match grace {
            Some(grace) => grace.judge(
                outcome,
                before,
                standing,
                started,
                tokio::time::Instant::now(),
            ),
            None => quorum::strict(outcome, before, standing),
        };
        // Nothing from here on awaits, so the report leaves at that moment.
        let metrics = self.coordinator.raft().metrics().borrow().clone();
        let leader = metrics
            .membership_config
            .membership()
            .get_node(&standing.leader.unwrap_or_default())
            .map(|node| node.addr.clone())
            .unwrap_or_default();
        AuthoritySnapshot {
            state: AuthorityState {
                term: standing.term,
                revision: committed.revision(),
                incarnation: self.incarnation,
                leader,
                writable,
                leader_local: standing.leader == Some(self.incarnation),
                phase: if writable { "writable" } else { "quorum_lost" }.into(),
                applied_digest: hex_digest(&committed.digest()),
                voter_count: metrics.membership_config.membership().voter_ids().count(),
                learner_count: metrics.membership_config.membership().learner_ids().count(),
                read_deadline_ms: deadline.deadline_ms(),
                read_rtt_ms: deadline.rtt_ms(),
            },
            leader: standing.leader,
            committed,
        }
    }

    /// A `Standing` and the committed checkpoint at its revision, read until
    /// they agree: a commit that lands between them moves the revision on.
    async fn coherent_standing(
        &self,
    ) -> (Standing, std::sync::Arc<crate::coordination::Committed>) {
        loop {
            let committed = self.coordinator.store().committed().await;
            let standing = self.coordinator.standing();
            if standing.revision == committed.revision() {
                return (standing, committed);
            }
        }
    }

    /// The deadline for the next quorum read, from the worst round trip on
    /// the routes to the voters and the leader.
    pub async fn read_deadline(&self) -> ReadDeadline {
        let mut peers = self.coordinator.voter_ids();
        peers.extend(self.coordinator.current_leader());
        peers.remove(&self.incarnation);
        ReadDeadline::from_rtt(self.rpc.worst_rtt(&peers).await)
    }

    pub fn propose(&self, transfer: &CheckpointTransfer) -> io::Result<Proposal> {
        if transfer.room != self.room
            || transfer.bytes.len() > MAX_CHECKPOINT_BYTES
            || transfer.term == 0
            || transfer.revision != transfer.base_revision.saturating_add(1)
        {
            return Err(io::Error::other("invalid checkpoint proposal"));
        }
        let checkpoint = transfer
            .text
            .clone()
            .ok_or_else(|| io::Error::other("checkpoint must be UTF-8 JSON"))?;
        Ok(Proposal {
            // Preserve the native SessionProposal request as the Raft request
            // identity. Followers use this exact value when replaying the
            // committed checkpoint back to their C++ owner.
            request: transfer.transfer.to_string(),
            dedup_id: format!(
                "native:{}:{}:{}",
                self.incarnation, transfer.term, transfer.transfer
            ),
            term: transfer.term,
            base: transfer.base_revision,
            checkpoint,
            admin: None,
        })
    }

    pub async fn reserve_probe(
        &self,
        source_incarnation: u64,
        target_incarnation: u64,
        request: u64,
        pair_revision: u64,
        term: u64,
        expires: u64,
    ) -> io::Result<()> {
        if source_incarnation == 0
            || target_incarnation == 0
            || request == 0
            || term == 0
            || expires == 0
        {
            return Err(io::Error::other("invalid probe reservation"));
        }
        let receipt = self
            .coordinator
            .propose(Proposal {
                request: format!("probe:{source_incarnation}:{target_incarnation}:{request}"),
                dedup_id: format!(
                    "probe:{}:{}:{}:{}",
                    source_incarnation, target_incarnation, term, request
                ),
                term,
                base: self.coordinator.store().committed().await.revision(),
                checkpoint: "".into(),
                admin: Some(AdminEntry::ProbeReservation(ProbeReservation {
                    room: self.room,
                    source_incarnation,
                    target_incarnation,
                    request,
                    pair_revision,
                    term,
                    expires,
                })),
            })
            .await?;
        if !receipt.accepted {
            return Err(io::Error::other("probe reservation not committed"));
        }
        Ok(())
    }

    pub async fn probe_pair_bound(
        &self,
        source_incarnation: u64,
        target_incarnation: u64,
        source_endpoint: EndpointId,
        target_endpoint: EndpointId,
        pair_revision: u64,
    ) -> bool {
        self.coordinator
            .store()
            .probe_pair_bound(
                source_incarnation,
                target_incarnation,
                &source_endpoint.to_string(),
                &target_endpoint.to_string(),
                pair_revision,
            )
            .await
    }
}

impl Drop for RecoverySession {
    fn drop(&mut self) {
        if std::sync::Arc::strong_count(&self.serve_task) == 1
            && let Ok(mut guard) = self.serve_task.try_lock()
            && let Some(task) = guard.take()
        {
            task.abort();
        }
    }
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Admission {
    pub room: [u8; 16],
    pub incarnation: u64,
    #[serde(default)]
    pub authority_term: u64,
    pub coordination_endpoint: EndpointId,
    pub coordination_address: EndpointAddr,
    pub primary_endpoint: EndpointId,
}

impl Admission {
    /// The coordination identity is carried twice: `coordination_endpoint`
    /// names the Raft node and resolves the leader, while the address routes
    /// its RPCs. A valid admission names the same endpoint in both.
    pub fn identity_consistent(&self) -> bool {
        self.incarnation != 0 && self.coordination_endpoint == self.coordination_address.id
    }
}

/// How many voters a room of `member_count` keeps. Two voters tolerate no
/// loss at all: when either one's game or connection dies the other can never
/// commit again, so the room freezes for good. A room of two therefore keeps
/// only its leader as a voter; the other member losing its game then costs
/// nothing, and a departing leader hands its vote over first.
pub fn stable_voter_count(member_count: usize) -> usize {
    match member_count {
        0..=2 => 1,
        3 | 4 => 3,
        _ => MAX_VOTERS,
    }
}

fn fresh_incarnation() -> u64 {
    loop {
        let value = rand::random::<u64>();
        if value != 0 {
            return value;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stable_voters_skip_two_and_four_and_cap_at_five() {
        assert_eq!(stable_voter_count(0), 1);
        assert_eq!(stable_voter_count(1), 1);
        assert_eq!(stable_voter_count(2), 1);
        assert_eq!(stable_voter_count(3), 3);
        assert_eq!(stable_voter_count(4), 3);
        assert_eq!(stable_voter_count(16), 5);
    }
}
