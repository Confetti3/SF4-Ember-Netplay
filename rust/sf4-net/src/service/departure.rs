//! Leaving a room: graceful Leave, the departure grace that keeps the
//! coordination route alive for the handoff, and abandon.
use super::*;
use crate::recovery::RecoverySession;

/// Each proof a departing helper waits for (removal, promotion, successor
/// confirmation) gets this long before Leave reports the step as failed.
const LEAVE_STEP_TIMEOUT: Duration = Duration::from_secs(5);
const LEAVE_POLL_INTERVAL: Duration = Duration::from_millis(25);
/// How long a departing follower keeps offering its departure notice to a
/// control whose queue is full before it falls back to the bounded wait.
const DEPARTURE_NOTICE_BOUND: Duration = Duration::from_secs(1);
/// How long a departing helper lets its queued departure notice reach the
/// peer before it drops the controls. This has to fit, with the earlier steps
/// of a Leave, in the window the native side allows the helper at game close.
const DEPARTURE_NOTICE_FLUSH: Duration = Duration::from_millis(500);
/// How long a departed room's coordination route stays alive: long enough
/// for the leader to commit this member's removal with its vote, or for a
/// follower to obtain a departing leader's successor proof.
pub(super) const DEPARTURE_GRACE: Duration = Duration::from_secs(30);

/// What one graceful Leave achieved.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) enum Departure {
    /// The command did not name the current room; nothing changed.
    Rejected,
    /// The room was released, or entered its bounded departure grace.
    Completed,
    /// No successor or membership proof arrived within the bounded steps.
    /// The room is still held so a retry can continue the handoff; a newer
    /// epoch or an abandon releases it.
    Unconfirmed,
}

/// How a completed graceful Leave tears down local room state before emitting
/// `RoomClosed`.
pub(super) enum CloseAction {
    /// Leave room state as-is (already in departure grace or abandoned).
    Keep,
    /// Close the room immediately.
    Clear,
    /// Keep only the coordination route for `DEPARTURE_GRACE`.
    Grace,
}

/// What a Leave answers requests from while it settles: the helper's status
/// when the Leave began and its event queue. The settling future owns the
/// actor borrow, so these cannot be read from the actor until it is dropped.
struct LeaveStatus {
    events: mpsc::Sender<Event>,
    endpoint: Endpoint,
    epoch: u64,
    peers: usize,
    games: usize,
}

/// What a request answered during a Leave asks the command loop to do.
enum LeaveExit {
    /// Stop the helper: the IPC asked for shutdown.
    Shutdown,
    /// Stop waiting for the departure proof and abandon the room.
    Abandon,
}

impl LeaveStatus {
    fn of(actor: &Actor) -> Self {
        Self {
            events: actor.events.sender(),
            endpoint: actor.endpoint.clone(),
            epoch: actor.epoch,
            peers: actor.controls.len(),
            games: actor.games.len(),
        }
    }

    /// Answer one request while the Leave settles: `None` keeps settling,
    /// otherwise the command loop stops the Leave and returns.
    fn answer(&self, leave_epoch: u64, request: Request) -> Option<LeaveExit> {
        match request.command {
            Command::Status => {
                let _ = self.events.try_send(status(
                    request.id,
                    &self.endpoint,
                    self.epoch,
                    self.peers,
                    self.games,
                ));
                None
            }
            Command::Shutdown => Some(LeaveExit::Shutdown),
            Command::Leave { epoch, abandon: true } => {
                if epoch != leave_epoch || epoch == 0 {
                    let _ = self
                        .events
                        .try_send(error_event(request.id, self.epoch, "stale_epoch"));
                    return None;
                }
                Some(LeaveExit::Abandon)
            }
            Command::Leave { epoch, abandon: false } => {
                let code = if epoch == leave_epoch && epoch != 0 {
                    // The original leave future still owns the membership
                    // handoff. A duplicate must not manufacture RoomClosed
                    // before the old quorum has committed our exclusion and a
                    // successor has proved its authority.
                    "leave_in_progress"
                } else {
                    "stale_epoch"
                };
                let _ = self
                    .events
                    .try_send(error_event(request.id, self.epoch, code));
                None
            }
            // A refused room opening names the epoch it asked for: the native
            // client filters events by its own epoch.
            Command::Host { epoch, .. }
            | Command::HostPublic { epoch, .. }
            | Command::Join { epoch, .. }
            | Command::JoinPublic { epoch, .. } => {
                let _ = self
                    .events
                    .try_send(error_event(request.id, epoch, "leave_in_progress"));
                None
            }
            _ => {
                let _ = self
                    .events
                    .try_send(error_event(request.id, self.epoch, "leave_in_progress"));
                None
            }
        }
    }
}

impl Actor {
    /// Whether this helper holds an open control from `incarnation`'s
    /// admitted primary endpoint.
    fn has_control(&self, incarnation: u64) -> bool {
        self.admissions
            .get(&incarnation)
            .is_some_and(|admission| self.controls.contains_key(&admission.primary_endpoint))
    }

    pub(super) async fn graceful_leave(
        &mut self,
        epoch: u64,
        abandon: bool,
    ) -> io::Result<Departure> {
        if !self.matches(epoch) {
            self.error(0, "stale_epoch")?;
            return Ok(Departure::Rejected);
        }
        match self.execute_leave(abandon).await {
            Ok(close) => {
                match close {
                    CloseAction::Keep => {}
                    CloseAction::Clear => self.clear_room(),
                    CloseAction::Grace => self.enter_departure_grace(),
                }
                self.emit(Event::RoomClosed { epoch })?;
                Ok(Departure::Completed)
            }
            Err(code) => {
                self.error(0, code)?;
                Ok(Departure::Unconfirmed)
            }
        }
    }

    /// Run the bounded departure protocol once the epoch has been validated.
    /// Returns the local teardown action on completion or the error code to
    /// report when a step went unconfirmed.
    pub(super) async fn execute_leave(
        &mut self,
        abandon: bool,
    ) -> Result<CloseAction, &'static str> {
        // Leave can be retried while the native adapter drains its closing
        // event. Preserve the original authority proof window instead of
        // clearing the coordination route on the duplicate command.
        if self.retirement_started.is_some() {
            return Ok(CloseAction::Keep);
        }
        if abandon {
            self.announce_abandoned_departure().await;
            self.abandon_room();
            return Ok(CloseAction::Keep);
        }
        let Some(recovery) = self.recovery.clone() else {
            return Ok(CloseAction::Clear);
        };
        self.settle_departure(&recovery).await
    }

    /// Confirm a departing follower's voter removal (or its promotion while
    /// leaving), choose and hand off a leader's vote, then choose the local
    /// teardown.
    async fn settle_departure(
        &mut self,
        recovery: &RecoverySession,
    ) -> Result<CloseAction, &'static str> {
        let led_at_start = recovery.coordinator.current_leader() == Some(recovery.incarnation);
        let mut role = self.leave_role(recovery).await;
        let mut handed_by = None;
        if !role.state.leader_local {
            match self.leave_follower(recovery, &role).await? {
                Confirmation::Confirmed => return Ok(self.retirement(led_at_start)),
                Confirmation::Unconfirmed => return Err("leave_successor_unconfirmed"),
                Confirmation::Promoted => {
                    // At most one transition per command. If leadership moved
                    // on again, leave the new proof to the native retry.
                    handed_by = role.leader;
                    role = self.leave_role(recovery).await;
                    if !role.state.leader_local {
                        return Err("leave_membership_unconfirmed");
                    }
                }
            }
        }
        self.hand_off_leadership(recovery, &role, handed_by).await?;
        Ok(self.retirement(true))
    }

    /// Choose the successor for a departing leader's vote, hand the vote on,
    /// and confirm the successor's authority before the helper retires.
    async fn hand_off_leadership(
        &mut self,
        recovery: &RecoverySession,
        role: &LeaveRole,
        handed_by: Option<u64>,
    ) -> Result<(), &'static str> {
        let Some((successor, learner)) = self.handoff_target(recovery, role, handed_by).await?
        else {
            return Ok(());
        };
        self.handoff_leader_vote(recovery, successor, learner)
            .await?;
        if confirm_voter_departure(recovery, &role.state).await != Confirmation::Confirmed {
            return Err("leave_successor_unconfirmed");
        }
        let _ = self.republish_coordination_state().await;
        Ok(())
    }

    /// The local teardown after a settled departure: a helper that led (or was
    /// promoted while leaving) keeps its coordination route for the grace
    /// window, unless it is a public host, which owes no member an authority
    /// proof; every other helper closes at once.
    fn retirement(&self, led: bool) -> CloseAction {
        if led && !self.is_public_host() {
            CloseAction::Grace
        } else {
            CloseAction::Clear
        }
    }

    /// Both removal protocols can discover that this follower is now the
    /// only voter. That is a handoff obligation, not a departure proof.
    async fn leave_follower(
        &mut self,
        recovery: &RecoverySession,
        role: &LeaveRole,
    ) -> Result<Confirmation, &'static str> {
        let own = recovery.incarnation;
        let promoted = || recovery.coordinator.current_leader() == Some(own);
        if role.coordination_only_departure {
            let learner = !role.voters.contains(&own);
            match leave_coordination_only(recovery, learner, role.state.term).await {
                CoordinationOnlyLeave::Removed => return Ok(Confirmation::Confirmed),
                CoordinationOnlyLeave::Continue => {}
                CoordinationOnlyLeave::Promoted => return Ok(Confirmation::Promoted),
                CoordinationOnlyLeave::Failed(code) => return Err(code),
            }
        }
        let announced = !promoted() && self.offer_departure_notice(role).await;
        if !promoted() && self.handoff_target(recovery, role, None).await?.is_some() {
            let proof = confirm_voter_departure(recovery, &role.state).await;
            if proof != Confirmation::Confirmed {
                return Ok(proof);
            }
            let _ = self.republish_coordination_state().await;
        }
        if announced {
            self.flush_controls().await;
        }
        Ok(if promoted() {
            Confirmation::Promoted
        } else {
            Confirmation::Confirmed
        })
    }

    /// Announce a follower's departure on its open controls so the leader
    /// retires the seat now; a full control queue drains on its own task.
    async fn offer_departure_notice(&mut self, role: &LeaveRole) -> bool {
        if role.state.leader_local || role.coordination_only_departure {
            return false;
        }
        let mut pending = self.controls.keys().copied().collect::<BTreeSet<_>>();
        let offered = Instant::now();
        while !self.send_departure_control(&mut pending)
            && offered.elapsed() < DEPARTURE_NOTICE_BOUND
        {
            tokio::time::sleep(LEAVE_POLL_INTERVAL).await;
        }
        true
    }

    /// The successor to hand this helper's vote to, and whether that handoff
    /// promotes a learner because this leader holds the room's only vote.
    /// `Ok(None)` leaves the voter set as it is; `Err` reports eligible
    /// successors whose coordination route has not been bound yet, so the
    /// next Leave retries instead of entering grace without a successor.
    async fn handoff_target(
        &self,
        recovery: &RecoverySession,
        role: &LeaveRole,
        handed_by: Option<u64>,
    ) -> Result<Option<(u64, bool)>, &'static str> {
        let own = recovery.incarnation;
        // A server-owned room has no successor to hand authority to: its
        // host is the only voter, and the room ends with it.
        let may_vote = self.voters();
        if !may_vote.changes_voters() || !role.voters.contains(&own) {
            return Ok(None);
        }
        // A room of two keeps only its leader as a voter. A departing
        // leader then hands its vote to an applied member, which does not
        // vote yet. The handoff is proved over coordination, so a surviving
        // sibling without a control link is just as eligible. In a match room
        // only a fighter may take the vote; with none left the room ends for
        // its watchers. Only the successors other than this member are read.
        let learner_handoff = role.state.leader_local && role.voters.len() == 1;
        let handed_by = match handed_by {
            Some(id) => Some(id),
            // A helper promoted before its Leave began has no pre-promotion
            // role to name the leader that handed it the only vote. The
            // applied membership entry names that writer; it is leaving too,
            // and must not receive the vote back while it is in its grace.
            None if learner_handoff => role.membership_writer.filter(|id| *id != own),
            None => None,
        };
        let eligible = if learner_handoff {
            role.applied_members
                .iter()
                .copied()
                .filter(|id| {
                    *id != own
                        && !self.pending_retired_incarnations.contains(id)
                        && !self.retired_incarnations.contains(id)
                })
                .filter(|id| may_vote.may_vote_member(&self.admissions, *id))
                .collect::<BTreeSet<_>>()
        } else {
            role.voters
                .iter()
                .copied()
                .filter(|id| {
                    *id != own
                        && !self.pending_retired_incarnations.contains(id)
                        && !self.retired_incarnations.contains(id)
                })
                .filter(|id| may_vote.may_vote_member(&self.admissions, *id))
                .collect()
        };
        let eligible = eligible
            .into_iter()
            .filter(|id| Some(*id) != handed_by)
            .collect::<BTreeSet<_>>();
        if eligible.is_empty() {
            return Ok(None);
        }
        let mut bound = BTreeSet::new();
        for id in eligible {
            if recovery.rpc.has_binding(id).await {
                bound.insert(id);
            }
        }
        if bound.is_empty() {
            return Err("leave_membership_unconfirmed");
        }
        // Ordinary leaders still prefer a successor with a live control link.
        let successor = handoff_successor(&bound, own, None, |id| self.has_control(id))
            .ok_or("leave_membership_unconfirmed")?;
        Ok(Some((successor, learner_handoff)))
    }

    /// Hand a departing leader's sole vote to `successor`, and trigger its
    /// election. `Ok(())` once handed; `Err(code)` when the handoff could not
    /// be proved and the next Leave must retry.
    async fn handoff_leader_vote(
        &self,
        recovery: &RecoverySession,
        successor: u64,
        learner_handoff: bool,
    ) -> Result<(), &'static str> {
        // An applied sibling may be awaiting its authenticated route. Never
        // start a joint transition we cannot deliver to that new voter.
        if learner_handoff && !recovery.rpc.has_binding(successor).await {
            return Err("leave_membership_unconfirmed");
        }
        // OpenRaft 0.9 voters refuse votes for the leader lease
        // (election_timeout_max, 12 s) after the last append, so a
        // multi-voter successor set leaves the room without control that
        // long. A lone voter elects itself at once; the new leader restores
        // the stable voter count (spawn_membership_operation).
        // OpenRaft commits joint old/new membership through the old quorum
        // before the helper retires its route.
        match timeout(
            LEAVE_STEP_TIMEOUT,
            recovery.promote_voters(BTreeSet::from([successor])),
        )
        .await
        {
            Ok(Ok(())) => {}
            Ok(Err(_)) | Err(_) if learner_handoff => {
                // This helper was already the only voter, so the singleton
                // check below proves nothing. The vote has passed once this
                // helper no longer holds it. Only the applied membership is
                // evidence of that. The transport also closes its cached
                // connection on a failed or cancelled call, so that is not
                // proof the successor left either; an unconfirmed handoff
                // stays an error for a retry.
                let still_voter = recovery
                    .coordinator
                    .store()
                    .applied_voters()
                    .await
                    .contains(&recovery.incarnation);
                if still_voter {
                    return Err("leave_membership_failed");
                }
            }
            Ok(Err(_)) | Err(_) => {
                // A simultaneous non-native learner Leave may have committed
                // the complementary singleton transition first. Treat that
                // durable applied membership as the handoff proof instead of
                // tearing down the actor with a race-specific failure.
                let singleton =
                    poll_until(Duration::from_secs(2), LEAVE_POLL_INTERVAL, || async move {
                        let applied = recovery.coordinator.store().applied_voters().await;
                        (applied.len() == 1 && applied.contains(&recovery.incarnation))
                            .then_some(())
                    })
                    .await
                    .is_some();
                if !singleton {
                    return Err("leave_membership_failed");
                }
            }
        }
        // OpenRaft may retain the old leader as a learner after the joint
        // transition. Trigger the election on the committed successor so the
        // retiring leader can obtain a real successor authority claim before
        // it tears down its control route.
        let _ = recovery.rpc.request_election(successor).await;
        Ok(())
    }

    /// Let the frames queued on every control reach their peers, for at most
    /// `DEPARTURE_NOTICE_FLUSH`, then drop the controls. Each writer finishes
    /// its stream on its own task once its queue is empty.
    async fn flush_controls(&mut self) {
        let deadline = Instant::now() + DEPARTURE_NOTICE_FLUSH;
        self.clear_parked_controls();
        let mut workers = std::mem::take(&mut self.controls)
            .into_values()
            .collect::<Vec<_>>();
        for worker in &mut workers {
            worker.finish();
        }
        for worker in &mut workers {
            worker.finished(deadline).await;
        }
    }

    /// An abandoned departure has nothing to wait for, but a notice still lets
    /// the leader retire the seat at once instead of after its grace. Offer it
    /// once, without the retry of a graceful Leave, and give it a short
    /// bounded chance to leave before the controls are dropped. The committed
    /// leader announces nothing, and a room without a native roster has no
    /// seat to retire.
    async fn announce_abandoned_departure(&mut self) {
        let Some(recovery) = self.recovery.as_ref() else {
            return;
        };
        if self.retirement_started.is_some()
            || self.committed_native_members.is_none()
            || recovery.coordinator.current_leader() == Some(recovery.incarnation)
        {
            return;
        }
        let mut pending = self.controls.keys().copied().collect::<BTreeSet<_>>();
        self.send_departure_control(&mut pending);
        self.flush_controls().await;
    }

    /// Run the potentially slow membership handoff without starving the IPC
    /// command loop.  A partition can keep OpenRaft's membership commit
    /// pending until the five-second bounded operation timeout; status,
    /// shutdown, and an explicit abandon must still be serviceable during
    /// that interval.  The leave future owns the actor borrow, so these
    /// lifecycle responses use the captured event sender and immutable
    /// endpoint snapshot until the operation is cancelled.
    pub(super) async fn leave_command(
        &mut self,
        epoch: u64,
        abandon: bool,
        commands: &mut mpsc::Receiver<Request>,
        failed_ipc: &mut watch::Receiver<bool>,
    ) -> io::Result<bool> {
        let status = LeaveStatus::of(self);
        // A departing member measures nothing more.
        if self.matches(epoch) {
            self.latency_clear();
        }
        let mut leave = Box::pin(self.graceful_leave(epoch, abandon));
        loop {
            tokio::select! {
                result = &mut leave => {
                    drop(leave);
                    // The native client retries an unconfirmed departure, then
                    // abandons it; a newer epoch may also release the room.
                    if result? == Departure::Unconfirmed {
                        self.departure_failed = true;
                    }
                    return Ok(true);
                }
                changed = failed_ipc.changed() => {
                    drop(leave);
                    return Err(match changed {
                        Ok(()) => failed("IPC disconnected"),
                        Err(_) => failed("IPC failure watcher closed"),
                    });
                }
                request = commands.recv() => {
                    let Some(request) = request else {
                        drop(leave);
                        return Err(failed("IPC disconnected"));
                    };
                    match status.answer(epoch, request) {
                        None => {}
                        Some(LeaveExit::Shutdown) => {
                            drop(leave);
                            return Ok(false);
                        }
                        Some(LeaveExit::Abandon) => {
                            drop(leave);
                            self.announce_abandoned_departure().await;
                            self.abandon_room();
                            self.emit(Event::RoomClosed { epoch })?;
                            return Ok(true);
                        }
                    }
                }
            }
        }
    }

    /// Close native/control state while retaining only the coordination
    /// authority read route for a bounded handoff window. This is needed when
    /// two helpers issue healthy Leave commands together: the new follower
    /// can still query the departing leader after the leader has reported its
    /// own room_closed event, then both processes may shut down normally.
    pub(super) fn enter_departure_grace(&mut self) {
        self.hosted = None;
        self.room_invite = None;
        self.host_address = None;
        self.opening = false;
        self.controls.clear();
        self.clear_parked_controls();
        self.end_games("by leaving the room");
        self.tasks.abort_all();
        self.admissions.clear();
        self.admission_order.clear();
        self.pending_admissions.clear();
        self.applied_admission_members.clear();
        self.incoming_transfer = None;
        self.pending_checkpoint_proposal = None;
        self.pending_checkpoint_retry = None;
        self.outgoing_transfer = None;
        self.committed_native_members = None;
        self.pending_retired_incarnations.clear();
        self.retired_incarnations.clear();
        self.pending_checkpoint_ack = None;
        self.pending_checkpoint_committed = None;
        self.pending_coordination_refresh = None;
        self.coordination_refresh_task = None;
        self.coordination_deferred = false;
        self.pending_membership_operation = None;
        self.pending_admission_operation = None;
        self.pending_admission_bindings.clear();
        self.deferred_admissions.clear();
        self.pending_membership_publications.clear();
        self.last_coordination_state = None;
        self.coordination_sent = None;
        self.coordination_writable = false;
        self.unwritable_leader_since = None;
        self.reconnect_target = None;
        self.pending_game_admissions.clear();
        self.pending_probe_invalidations.clear();
        self.probe_peers.clear();
        self.probe_permissions.clear();
        self.own_probes.clear();
        self.pending_probe_authorizations.clear();
        self.pending_probe_reservations.clear();
        self.public = None;
        self.retirement_started = Some(Instant::now());
    }

    pub(super) fn expire_departure_grace(&mut self) {
        if self
            .retirement_started
            .is_some_and(|started| started.elapsed() >= DEPARTURE_GRACE)
        {
            self.clear_room();
        }
    }

    /// The native client gave up on a departure the room never confirmed.
    /// Its control and native state go now, but a coordinated room keeps
    /// answering the old room's authority RPCs for the departure grace: the
    /// leader still needs this vote to commit the removal, and in a two-voter
    /// room losing it unannounced would leave the leader unwritable.
    pub(super) fn abandon_room(&mut self) {
        if self.recovery.is_some() && !self.is_public_host() {
            self.enter_departure_grace();
        } else {
            self.clear_room();
        }
    }

    /// A new room is beginning while the old one is in departure grace. Keep
    /// the old coordination route alive on its own for the rest of the grace
    /// instead of cutting the leader's quorum short; it binds its own socket,
    /// so the new session does not contend with it.
    pub(super) fn detach_departure_grace(&mut self) {
        if let (Some(started), Some(recovery)) = (self.retirement_started, self.recovery.take()) {
            let remaining = DEPARTURE_GRACE.saturating_sub(started.elapsed());
            tokio::spawn(async move {
                tokio::time::sleep(remaining).await;
                recovery.stop().await;
            });
        }
    }

    /// Read what this helper is in its room, at the start of a Leave and
    /// again once it finds it leads.
    pub(super) async fn leave_role(&self, recovery: &RecoverySession) -> LeaveRole {
        let no_native_roster = self.hosted.is_none() && self.committed_native_members.is_none();
        // The snapshot's state, leader and revision are one standing, and the
        // applied membership read is one state-machine view: the leader and
        // writer of the membership that made this helper its only voter are
        // never a separately sampled value.
        let snapshot = recovery.snapshot().await;
        let (voters, applied_members, membership_writer) =
            recovery.coordinator.store().applied_membership().await;
        let state = snapshot.state;
        // The primary/native Join may be refused after the helper was
        // admitted to Raft; there is then no native checkpoint roster to
        // reconcile its departure through.
        let coordination_only_departure = no_native_roster
            && applied_members.contains(&recovery.incarnation)
            && !state.leader_local;
        LeaveRole {
            state,
            leader: snapshot.leader,
            voters,
            applied_members,
            membership_writer,
            coordination_only_departure,
        }
    }
}

/// What a leaving helper is in its room, read from its own replica.
pub(super) struct LeaveRole {
    pub(super) state: AuthorityState,
    /// The leader this replica follows when the role is read.
    pub(super) leader: Option<u64>,
    pub(super) voters: BTreeSet<u64>,
    pub(super) applied_members: BTreeSet<u64>,
    /// The node whose log entry wrote the applied membership. When this
    /// helper is the leader with one vote, it was handed that vote by this
    /// writer (when the writer is not this helper).
    pub(super) membership_writer: Option<u64>,
    /// Admitted to coordination, but no native roster names it and it does
    /// not lead: it asks the leader to remove it
    /// (`leave_coordination_only`).
    pub(super) coordination_only_departure: bool,
}

/// How the coordination-only part of a Leave ended.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) enum CoordinationOnlyLeave {
    /// The leader committed this helper's removal: the room can close.
    Removed,
    /// The rest of the Leave runs: a learner's removal has applied, or a
    /// voter found no leader to ask and proves its exclusion there.
    Continue,
    /// This helper now leads the room, so the removal it asked for will
    /// never come. Most often the leader left at the same moment and handed
    /// it the vote (a room of two keeps only the leader as a voter), before
    /// its removal request arrived.
    Promoted,
    /// No proof within the step; the code is reported, and the native
    /// client retries the Leave.
    Failed(&'static str),
}

/// Poll an async check at `interval` until it yields `Some(value)` or `limit`
/// elapses.
async fn poll_until<T, Fut>(
    limit: Duration,
    interval: Duration,
    mut check: impl FnMut() -> Fut,
) -> Option<T>
where
    Fut: Future<Output = Option<T>>,
{
    timeout(limit, async {
        loop {
            if let Some(value) = check().await {
                break value;
            }
            tokio::time::sleep(interval).await;
        }
    })
    .await
    .ok()
}

/// How the wait for a departure proof ended.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) enum Confirmation {
    /// This incarnation left the committed voter set and a successor proved
    /// its authority, or the leader confirmed the handoff.
    Confirmed,
    /// A follower became the room's only leader while waiting. It must hand
    /// the vote on as a leaving leader, not treat its own leadership as the
    /// proof of its departure.
    Promoted,
    /// No proof arrived within the bounded steps.
    Unconfirmed,
}

/// Wait until this incarnation is excluded from the committed voter set (and,
/// unless already confirmed by the leader, a successor proves its authority at
/// or after the starting revision).
async fn confirm_voter_departure(
    recovery: &RecoverySession,
    state: &AuthorityState,
) -> Confirmation {
    enum Step {
        LeaderConfirmed,
        Excluded,
        Promoted,
    }
    // A non-leader departure is committed by the native room authority first.
    // In both cases wait until this incarnation is absent from the committed
    // voter set instead of tearing down a still-authoritative helper. A
    // retain=false change can stop replicating to the departing follower before
    // its local metrics learn that fact, so followers also query the current
    // leader's authenticated voter claim.
    let minimum_revision = recovery.coordinator.store().committed().await.revision();
    let Some(step) = poll_until(LEAVE_STEP_TIMEOUT, LEAVE_POLL_INTERVAL, || async move {
        let applied = recovery.coordinator.store().applied_voters().await;
        if !applied.contains(&recovery.incarnation) {
            return Some(Step::Excluded);
        }
        // A simultaneous two-helper Leave can reach the successor after the
        // old leader has committed the singleton membership but before the
        // successor's command is handled. There is then no remote successor
        // left to query: the local committed membership and leader proof
        // are the handoff. A follower that finds itself that successor
        // must still hand the vote to a surviving member before closing.
        if applied.len() == 1 && recovery.coordinator.current_leader() == Some(recovery.incarnation)
        {
            return Some(if state.leader_local {
                Step::LeaderConfirmed
            } else {
                Step::Promoted
            });
        }
        // A former leader reporting this follower as sole voter is not
        // removal proof. Wait for local promotion and hand off any survivor.
        if state.leader_local
            && recovery
                .confirm_singleton_departure(state.term, minimum_revision)
                .await
                .is_ok()
        {
            return Some(Step::LeaderConfirmed);
        }
        if !state.leader_local
            && recovery
                .confirm_departure(state.term, minimum_revision)
                .await
                .is_ok()
        {
            return Some(Step::LeaderConfirmed);
        }
        None
    })
    .await
    else {
        return Confirmation::Unconfirmed;
    };
    match step {
        Step::LeaderConfirmed => Confirmation::Confirmed,
        Step::Promoted => Confirmation::Promoted,
        Step::Excluded => {
            // Keep the endpoint and gameplay links alive if no successor has a
            // committed authority claim yet.
            if poll_until(
                LEAVE_STEP_TIMEOUT,
                Duration::from_millis(50),
                || async move {
                    recovery
                        .confirm_available_successor(state.term, minimum_revision)
                        .await
                        .is_ok()
                        .then_some(())
                },
            )
            .await
            .is_some()
            {
                Confirmation::Confirmed
            } else {
                Confirmation::Unconfirmed
            }
        }
    }
}

/// Leave a room whose native roster never named this helper: ask the
/// committed leader to remove it. A learner then stays live until the
/// removal has applied locally, since closing earlier leaves its old
/// authenticated route active on lagging replicas.
pub(super) async fn leave_coordination_only(
    recovery: &RecoverySession,
    learner: bool,
    term: u64,
) -> CoordinationOnlyLeave {
    let own = recovery.incarnation;
    let asked = poll_until(LEAVE_STEP_TIMEOUT, LEAVE_POLL_INTERVAL, || async move {
        match recovery.coordinator.current_leader() {
            None => return Some(CoordinationOnlyLeave::Continue),
            Some(leader) if leader == own => return Some(CoordinationOnlyLeave::Promoted),
            Some(_) => {}
        }
        // The leader's authenticated remove RPC does not reply until
        // both the voter transition and exact RemoveNodes entry are
        // committed. A removed follower may never receive that final
        // entry, so this response is its durable exclusion proof.
        recovery
            .request_self_removal()
            .await
            .is_ok()
            .then_some(CoordinationOnlyLeave::Removed)
    })
    .await
    .unwrap_or(CoordinationOnlyLeave::Failed("leave_membership_failed"));
    if asked != CoordinationOnlyLeave::Continue || !learner {
        return asked;
    }
    poll_until(LEAVE_STEP_TIMEOUT, LEAVE_POLL_INTERVAL, || async move {
        if !recovery
            .coordinator
            .store()
            .applied_members()
            .await
            .contains(&own)
        {
            return Some(CoordinationOnlyLeave::Continue);
        }
        if recovery.coordinator.current_leader() == Some(own) {
            return Some(CoordinationOnlyLeave::Promoted);
        }
        // OpenRaft may commit RemoveNodes on the leader and stop
        // replicating to the learner before the departing process
        // applies that final entry. The authenticated leader claim
        // includes its complete applied membership, so it is the
        // equivalent committed exclusion proof for this one-way
        // departure route.
        let revision = recovery.coordinator.store().committed().await.revision();
        recovery
            .confirm_departure(term, revision)
            .await
            .is_ok()
            .then_some(CoordinationOnlyLeave::Continue)
    })
    .await
    .unwrap_or(CoordinationOnlyLeave::Failed(
        "leave_membership_unconfirmed",
    ))
}

/// The member a leaving leader hands authority to, from the `candidates`
/// that may vote; None keeps the vote for the departure grace. A candidate
/// whose game is gone can never acknowledge the singleton membership, so the
/// handoff would never commit and the survivors would be left without a
/// quorum: prefer one with a live control link, then fall back to member
/// order. A missing link does not remove a candidate: the handoff is proved
/// over coordination.
///
/// `handed_by` is the leader that handed this helper the vote during its own
/// Leave, or the writer of the applied membership that made it the only
/// voter. It is leaving too, and its link can still look live while it sits
/// in its grace, so it is never a candidate: handing the vote back would
/// leave the room on a helper in its grace, which commits nothing and stops
/// when the grace ends.
pub(super) fn handoff_successor(
    candidates: &BTreeSet<u64>,
    own: u64,
    handed_by: Option<u64>,
    reachable: impl Fn(u64) -> bool,
) -> Option<u64> {
    let others = || {
        candidates
            .iter()
            .copied()
            .filter(|id| *id != own && Some(*id) != handed_by)
    };
    others()
        .find(|id| reachable(*id))
        .or_else(|| others().next())
}
