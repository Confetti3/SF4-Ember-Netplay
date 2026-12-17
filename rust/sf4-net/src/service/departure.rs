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

impl Actor {
    pub(super) async fn graceful_leave(
        &mut self,
        epoch: u64,
        abandon: bool,
    ) -> io::Result<Departure> {
        if !self.matches(epoch) {
            self.error(0, "stale_epoch")?;
            return Ok(Departure::Rejected);
        }
        // Leave can be retried while the native adapter drains its closing
        // event. Preserve the original authority proof window instead of
        // clearing the coordination route on the duplicate command.
        if self.retirement_started.is_some() {
            self.emit(Event::RoomClosed { epoch })?;
            return Ok(Departure::Completed);
        }
        if abandon {
            self.announce_abandoned_departure().await;
            self.abandon_room();
            self.emit(Event::RoomClosed { epoch })?;
            return Ok(Departure::Completed);
        }
        let mut notice_offered = false;
        let mut retain_departure_authority = self.recovery.as_ref().is_some_and(|recovery| {
            recovery.coordinator.current_leader() == Some(recovery.incarnation)
        });
        if let Some(recovery) = self.recovery.clone() {
            let mut role = self.leave_role(&recovery).await;
            // The member that handed this helper the room's vote during this
            // Leave; it is leaving too.
            let mut handed_by = None;
            if role.coordination_only_departure {
                let learner = !role.voters.contains(&recovery.incarnation);
                match leave_coordination_only(&recovery, learner, role.state.term).await {
                    CoordinationOnlyLeave::Removed => {
                        self.clear_room();
                        self.emit(Event::RoomClosed { epoch })?;
                        return Ok(Departure::Completed);
                    }
                    CoordinationOnlyLeave::Continue => {}
                    CoordinationOnlyLeave::Promoted => {
                        // The role read above is stale: this helper now leads.
                        // It leaves as any leaving leader does, from the room
                        // as it now stands, except that the vote never goes
                        // back to the leader that handed it over.
                        handed_by = role.leader;
                        role = self.leave_role(&recovery).await;
                        if !role.state.leader_local {
                            // Leadership moved on again before the read; the
                            // native client retries the Leave from there.
                            self.error(0, "leave_membership_unconfirmed")?;
                            return Ok(Departure::Unconfirmed);
                        }
                        retain_departure_authority = true;
                    }
                    CoordinationOnlyLeave::Failed(code) => {
                        self.error(0, code)?;
                        return Ok(Departure::Unconfirmed);
                    }
                }
            }
            let LeaveRole {
                state,
                voters,
                applied_members,
                coordination_only_departure,
                ..
            } = role;
            // A follower's departure is committed by the native room authority.
            // Announce it on the open controls so the leader retires this seat
            // now even when no native Leave was committed first; the vote below
            // stays live until the leader has excluded it. A full control queue
            // drains on its own task, so keep offering the notice briefly.
            if !state.leader_local && !coordination_only_departure {
                let mut pending = self.controls.keys().copied().collect::<BTreeSet<_>>();
                let offered = Instant::now();
                while !self.send_departure_control(&mut pending)
                    && offered.elapsed() < DEPARTURE_NOTICE_BOUND
                {
                    tokio::time::sleep(LEAVE_POLL_INTERVAL).await;
                }
                notice_offered = true;
            }
            // A room of two keeps only its leader as a voter. A departing
            // leader then hands its vote to the other member, which does not
            // vote yet; only one that still has a control link can take it.
            // A server-owned room has no successor to hand authority to: its
            // host is the only voter, and the room ends with it.
            let learner_handoff = state.leader_local
                && voters.len() == 1
                && voters.contains(&recovery.incarnation);
            // In a match room only a fighter may take the vote; with none
            // left the room ends for its watchers. Only the successors other
            // than this member are read below.
            let may_vote = self.voters();
            let successors = if learner_handoff {
                applied_members
                    .iter()
                    .copied()
                    .filter(|id| {
                        *id != recovery.incarnation
                            && !self.pending_retired_incarnations.contains(id)
                            && !self.retired_incarnations.contains(id)
                            && self.admissions.get(id).is_some_and(|admission| {
                                self.controls.contains_key(&admission.primary_endpoint)
                            })
                    })
                    .filter(|id| may_vote.may_vote_member(&self.admissions, *id))
                    .collect::<BTreeSet<_>>()
            } else {
                voters
                    .iter()
                    .copied()
                    .filter(|id| may_vote.may_vote_member(&self.admissions, *id))
                    .collect()
            };
            let successor = handoff_successor(&successors, recovery.incarnation, handed_by, |id| {
                self.admissions.get(&id).is_some_and(|admission| {
                    self.controls.contains_key(&admission.primary_endpoint)
                })
            });
            if may_vote.changes_voters()
                && voters.contains(&recovery.incarnation)
                && successor.is_some()
            {
                if state.leader_local {
                    // Hand authority to one successor. OpenRaft 0.9 voters
                    // refuse votes for the leader lease (election_timeout_max,
                    // 12 s) after the last append, so a multi-voter successor
                    // set leaves the room without control that long. A lone
                    // voter elects itself at once; the new leader restores
                    // the stable voter count (spawn_membership_operation).
                    // OpenRaft commits joint old/new membership through the
                    // old quorum before the helper retires its route.
                    let successor_voters = successor.into_iter().collect::<BTreeSet<_>>();
                    let promoted = match timeout(
                        LEAVE_STEP_TIMEOUT,
                        recovery.promote_voters(successor_voters),
                    )
                    .await
                    {
                        Ok(Ok(())) => true,
                        Ok(Err(_)) | Err(_) if learner_handoff => {
                            // This helper was already the only voter, so the
                            // singleton check below proves nothing. The vote
                            // has passed once this helper no longer holds it;
                            // a successor still linked is retried by the next
                            // Leave, and one that has gone leaves nobody to
                            // hand the room to.
                            if !recovery
                                .coordinator.store().applied_voters()
                                .await
                                .contains(&recovery.incarnation)
                            {
                                true
                            } else if successor
                                .and_then(|id| self.admissions.get(&id))
                                .is_some_and(|admission| {
                                    self.controls.contains_key(&admission.primary_endpoint)
                                })
                            {
                                self.error(0, "leave_membership_failed")?;
                                false
                            } else {
                                self.enter_departure_grace();
                                self.emit(Event::RoomClosed { epoch })?;
                                return Ok(Departure::Completed);
                            }
                        }
                        Ok(Err(_)) | Err(_) => {
                            // A simultaneous non-native learner Leave may
                            // have committed the complementary singleton
                            // transition first. Treat that durable applied
                            // membership as the handoff proof instead of
                            // tearing down the actor with a race-specific
                            // failure.
                            let singleton = timeout(Duration::from_secs(2), async {
                                loop {
                                    let applied =
                                        recovery.coordinator.store().applied_voters().await;
                                    if applied.len() == 1 && applied.contains(&recovery.incarnation)
                                    {
                                        break true;
                                    }
                                    tokio::time::sleep(LEAVE_POLL_INTERVAL).await;
                                }
                            })
                            .await
                            .unwrap_or(false);
                            if singleton {
                                true
                            } else {
                                self.error(0, "leave_membership_failed")?;
                                false
                            }
                        }
                    };
                    if !promoted {
                        return Ok(Departure::Unconfirmed);
                    }
                    if let Some(successor) = successor {
                        // OpenRaft may retain the old leader as a learner
                        // after the joint transition. Trigger the election
                        // on the committed successor so the retiring leader
                        // can obtain a real successor authority claim before
                        // it tears down its control route.
                        let _ = recovery.rpc.request_election(successor).await;
                    }
                }
                // A non-leader departure is committed by the native room
                // authority first. In both cases wait until this incarnation
                // is absent from the committed voter set instead of tearing
                // down a still-authoritative helper. A retain=false change
                // can stop replicating to the departing follower before its
                // local metrics learn that fact, so followers also query the
                // current leader's authenticated voter claim.
                let minimum_revision = recovery.coordinator.store().committed().await.revision();
                let mut leader_confirmed_departure = false;
                let removed = timeout(LEAVE_STEP_TIMEOUT, async {
                    loop {
                        if !recovery
                            .coordinator.store().applied_voters()
                            .await
                            .contains(&recovery.incarnation)
                        {
                            break true;
                        }
                        // A simultaneous two-helper Leave can reach the
                        // successor after the old leader has committed the
                        // singleton membership but before the successor's
                        // command is handled.  There is then no remote
                        // successor left to query: the local committed
                        // membership and leader proof are the handoff.
                        if recovery.coordinator.store().applied_voters().await.len() == 1
                            && recovery.coordinator.current_leader() == Some(recovery.incarnation)
                        {
                            leader_confirmed_departure = true;
                            break true;
                        }
                        if recovery
                            .confirm_singleton_departure(state.term, minimum_revision)
                            .await
                            .is_ok()
                        {
                            leader_confirmed_departure = true;
                            break true;
                        }
                        if !state.leader_local
                            && recovery
                                .confirm_departure(state.term, minimum_revision)
                                .await
                                .is_ok()
                        {
                            leader_confirmed_departure = true;
                            break true;
                        }
                        tokio::time::sleep(LEAVE_POLL_INTERVAL).await;
                    }
                })
                .await
                .unwrap_or(false);
                if !removed {
                    self.error(0, "leave_successor_unconfirmed")?;
                    return Ok(Departure::Unconfirmed);
                }
                let minimum_term = state.term;
                let confirmed = if leader_confirmed_departure {
                    true
                } else {
                    timeout(LEAVE_STEP_TIMEOUT, async {
                        loop {
                            if recovery
                                .confirm_available_successor(minimum_term, minimum_revision)
                                .await
                                .is_ok()
                            {
                                break true;
                            }
                            tokio::time::sleep(Duration::from_millis(50)).await;
                        }
                    })
                    .await
                    .unwrap_or(false)
                };
                if !confirmed {
                    // Keep the endpoint and gameplay links alive if no
                    // successor has a committed authority claim yet.
                    self.error(0, "leave_successor_unconfirmed")?;
                    return Ok(Departure::Unconfirmed);
                }
                let _ = self.republish_coordination_state().await;
            }
            // A native RoomAction Leave may have committed the membership
            // removal before this helper receives the explicit Leave.  The
            // coordination-only learner path above has its own applied-member
            // exclusion proof; a native departure is confirmed by the
            // successor proof (or the already-established retirement grace).
        }
        // A learner has no removal to wait for, so nothing above kept its
        // controls open long enough for the notice to leave the queue.
        if notice_offered {
            self.flush_controls().await;
        }
        // A simultaneous follower Leave can become the committed singleton
        // successor while this future is running. Keep that newly acquired
        // authority route alive for the same proof window as the old leader,
        // so the retiring peer can authenticate the handoff before shutdown.
        let became_successor = self.recovery.as_ref().is_some_and(|recovery| {
            recovery.coordinator.current_leader() == Some(recovery.incarnation)
        });
        // No peer waits for a public host's authority proof, so its room
        // closes at once.
        if (retain_departure_authority || became_successor) && !self.is_public_host() {
            self.enter_departure_grace();
        } else {
            self.clear_room();
        }
        self.emit(Event::RoomClosed { epoch })?;
        Ok(Departure::Completed)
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
        let events = self.events.sender();
        let endpoint = self.endpoint.clone();
        let status_epoch = self.epoch;
        let status_peers = self.controls.len();
        let status_games = self.games.len();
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
                    return match changed {
                        Ok(()) => Err(failed("IPC disconnected")),
                        Err(_) => Err(failed("IPC failure watcher closed")),
                    };
                }
                request = commands.recv() => {
                    let Some(request) = request else {
                        drop(leave);
                        return Err(failed("IPC disconnected"));
                    };
                    match request.command {
                        Command::Status => {
                            let _ = events.try_send(status(
                                request.id,
                                &endpoint,
                                status_epoch,
                                status_peers,
                                status_games,
                            ));
                        }
                        Command::Shutdown => {
                            drop(leave);
                            return Ok(false);
                        }
                        Command::Leave { epoch: requested_epoch, abandon: true } => {
                            if requested_epoch != epoch || requested_epoch == 0 {
                                let _ = events.try_send(error_event(
                                    request.id,
                                    status_epoch,
                                    "stale_epoch",
                                ));
                                continue;
                            }
                            drop(leave);
                            self.announce_abandoned_departure().await;
                            self.abandon_room();
                            self.emit(Event::RoomClosed { epoch })?;
                            return Ok(true);
                        }
                        Command::Leave { epoch: requested_epoch, abandon: false } => {
                            let event = if requested_epoch == epoch && requested_epoch != 0 {
                                // The original leave future still owns the
                                // membership handoff.  A duplicate must not
                                // manufacture RoomClosed before the old
                                // quorum has committed our exclusion and a
                                // successor has proved its authority.
                                error_event(request.id, status_epoch, "leave_in_progress")
                            } else {
                                error_event(request.id, status_epoch, "stale_epoch")
                            };
                            let _ = events.try_send(event);
                        }
                        // A refused room opening names the epoch it asked for:
                        // the native client filters events by its own epoch.
                        Command::Host { epoch: requested, .. }
                        | Command::HostPublic { epoch: requested, .. }
                        | Command::Join { epoch: requested, .. }
                        | Command::JoinPublic { epoch: requested, .. } => {
                            let _ = events.try_send(error_event(
                                request.id,
                                requested,
                                "leave_in_progress",
                            ));
                        }
                        _ => {
                            let _ = events.try_send(error_event(
                                request.id,
                                status_epoch,
                                "leave_in_progress",
                            ));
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
        let state = recovery.state().await;
        let leader = recovery.coordinator.current_leader();
        let voters = recovery.coordinator.store().applied_voters().await;
        let applied_members = recovery.coordinator.store().applied_members().await;
        // The primary/native Join may be refused after the helper was
        // admitted to Raft; there is then no native checkpoint roster to
        // reconcile its departure through.
        let coordination_only_departure = self.hosted.is_none()
            && self.committed_native_members.is_none()
            && applied_members.contains(&recovery.incarnation)
            && !state.leader_local;
        LeaveRole {
            state,
            leader,
            voters,
            applied_members,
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
    let asked = timeout(LEAVE_STEP_TIMEOUT, async {
        loop {
            match recovery.coordinator.current_leader() {
                None => break CoordinationOnlyLeave::Continue,
                Some(leader) if leader == own => break CoordinationOnlyLeave::Promoted,
                Some(_) => {}
            }
            if recovery.request_self_removal().await.is_ok() {
                // The leader's authenticated remove RPC does not reply until
                // both the voter transition and exact RemoveNodes entry are
                // committed. A removed follower may never receive that final
                // entry, so this response is its durable exclusion proof.
                break CoordinationOnlyLeave::Removed;
            }
            tokio::time::sleep(LEAVE_POLL_INTERVAL).await;
        }
    })
    .await
    .unwrap_or(CoordinationOnlyLeave::Failed("leave_membership_failed"));
    if asked != CoordinationOnlyLeave::Continue || !learner {
        return asked;
    }
    timeout(LEAVE_STEP_TIMEOUT, async {
        loop {
            if !recovery.coordinator.store().applied_members().await.contains(&own) {
                break CoordinationOnlyLeave::Continue;
            }
            if recovery.coordinator.current_leader() == Some(own) {
                break CoordinationOnlyLeave::Promoted;
            }
            // OpenRaft may commit RemoveNodes on the leader and stop
            // replicating to the learner before the departing process
            // applies that final entry. The authenticated leader claim
            // includes its complete applied membership, so it is the
            // equivalent committed exclusion proof for this one-way
            // departure route.
            let revision = recovery.coordinator.store().committed().await.revision();
            if recovery.confirm_departure(term, revision).await.is_ok() {
                break CoordinationOnlyLeave::Continue;
            }
            tokio::time::sleep(LEAVE_POLL_INTERVAL).await;
        }
    })
    .await
    .unwrap_or(CoordinationOnlyLeave::Failed("leave_membership_unconfirmed"))
}

/// The member a leaving leader hands authority to, from the `candidates`
/// that may vote; None keeps the vote for the departure grace. A candidate
/// whose game is gone can never acknowledge the singleton membership, so the
/// handoff would never commit and the survivors would be left without a
/// quorum: prefer one with a live control link, then fall back to member
/// order.
///
/// `handed_by` is the leader that handed this helper the vote during its own
/// Leave. It is leaving too, and its link still looks live for the whole
/// Leave (the Leave holds the actor, so no link close is handled), so it is
/// never a candidate: handing the vote back would leave the room on a helper
/// in its grace, which commits nothing and stops when the grace ends.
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
