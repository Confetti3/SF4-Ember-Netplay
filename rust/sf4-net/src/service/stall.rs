//! Names what the helper actor is doing when it stops turning over. Every
//! game command waits behind the actor, so a field log that only shows a
//! missing reply cannot tell a stalled actor from a lost event (F-008).
use super::*;
use std::sync::{Mutex, atomic::AtomicU64};

/// How long one actor step may run before it is reported.
pub(super) const STALL_REPORT: Duration = Duration::from_secs(1);
/// While a step stays stuck, it is reported again this often.
const STALL_REPEAT: Duration = Duration::from_secs(5);

/// The actor step in progress, shared with the watchdog task.
pub(super) struct Busy {
    origin: Instant,
    // Milliseconds after `origin` at which the current step began, plus one;
    // zero while the actor waits in `select!`.
    since: AtomicU64,
    stage: Mutex<&'static str>,
    events: mpsc::Sender<Event>,
}

/// Ends the step when dropped, on every exit path of a `select!` arm.
pub(super) struct Step<'a>(&'a Busy);

impl Busy {
    pub(super) fn new(events: mpsc::Sender<Event>) -> Arc<Self> {
        Arc::new(Self {
            origin: Instant::now(),
            since: AtomicU64::new(0),
            stage: Mutex::new(""),
            events,
        })
    }

    pub(super) fn enter(&self, stage: &'static str) -> Step<'_> {
        self.stage(stage);
        self.since.store(self.now_ms() + 1, Ordering::Relaxed);
        Step(self)
    }

    /// Renames the running step without restarting its clock.
    pub(super) fn stage(&self, stage: &'static str) {
        *self
            .stage
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner()) = stage;
    }

    /// Reports a step stuck past `STALL_REPORT`, while it is still stuck.
    pub(super) fn watch(self: &Arc<Self>) -> AbortHandle {
        let busy = self.clone();
        tokio::spawn(async move {
            let mut check = interval(Duration::from_millis(250));
            let (mut episode, mut next) = (0, STALL_REPORT);
            loop {
                check.tick().await;
                let since = busy.since.load(Ordering::Relaxed);
                if since == 0 {
                    continue;
                }
                if since != episode {
                    (episode, next) = (since, STALL_REPORT);
                }
                let stalled = busy.elapsed(since);
                if stalled >= next {
                    busy.report(stalled, false);
                    next = stalled + STALL_REPEAT;
                }
            }
        })
        .abort_handle()
    }

    fn now_ms(&self) -> u64 {
        u64::try_from(self.origin.elapsed().as_millis()).unwrap_or(u64::MAX - 1)
    }

    fn elapsed(&self, since: u64) -> Duration {
        Duration::from_millis(self.now_ms().saturating_sub(since - 1))
    }

    // Diagnostics never take the slots reserved for lifecycle events, and a
    // full queue drops the report rather than failing the helper.
    fn report(&self, stalled: Duration, ended: bool) {
        if self.events.capacity() <= LIFECYCLE_EVENT_RESERVE {
            return;
        }
        let stage = *self
            .stage
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner());
        let _ = self.events.try_send(Event::HelperStall {
            stage: stage.into(),
            stalled_ms: u64::try_from(stalled.as_millis()).unwrap_or(u64::MAX),
            ended,
        });
    }
}

impl Drop for Step<'_> {
    fn drop(&mut self) {
        let since = self.0.since.swap(0, Ordering::Relaxed);
        if since == 0 {
            return;
        }
        let stalled = self.0.elapsed(since);
        if stalled >= STALL_REPORT {
            self.0.report(stalled, true);
        }
    }
}

pub(super) fn command_stage(command: &Command) -> &'static str {
    match command {
        Command::Status => "command:status",
        Command::Host { .. } => "command:host",
        Command::Join { .. } => "command:join",
        Command::HostPublic { .. } => "command:host_public",
        Command::JoinPublic { .. } => "command:join_public",
        Command::BanAccount { .. } => "command:ban_account",
        Command::Leave { .. } => "command:leave",
        Command::Send { .. } => "command:send",
        Command::CloseControl { .. } => "command:close_control",
        Command::PrepareGame { .. } => "command:prepare_game",
        Command::EndMatch { .. } => "command:end_match",
        Command::EndPeer { .. } => "command:end_peer",
        Command::CheckpointBegin { .. } => "command:checkpoint_begin",
        Command::CheckpointChunk { .. } => "command:checkpoint_chunk",
        Command::CheckpointEnd { .. } => "command:checkpoint_end",
        Command::CheckpointAck { .. } => "command:checkpoint_ack",
        Command::ProbeRequest { .. } => "command:probe_request",
        Command::ShortInvite { .. } => "command:short_invite",
        Command::LatencyWatch { .. } => "command:latency_watch",
        Command::Tournament { .. } => "command:tournament",
        Command::Shutdown => "command:shutdown",
    }
}

pub(super) fn completion_stage(completion: &Completion) -> &'static str {
    match completion {
        Completion::GuestControl(..) => "task:guest_control",
        Completion::Incoming(..) => "task:incoming",
        Completion::ClassifiedGame(..) => "task:classified_game",
        Completion::Hosted(..) => "task:hosted",
        Completion::Control(..) => "task:control",
        Completion::MemberControl(..) => "task:member_control",
        Completion::Reconnect(..) => "task:reconnect",
        Completion::Game(..) => "task:game",
        Completion::GameCandidate(..) => "task:game_candidate",
        Completion::BridgeEnded(..) => "task:bridge_ended",
        Completion::CheckpointProposal(..) => "task:checkpoint_proposal",
        Completion::CoordinationRefresh(..) => "task:coordination_refresh",
        Completion::MembershipReconciliation(..) => "task:membership_reconciliation",
        Completion::Admission(..) => "task:admission",
        Completion::ProbeAuthorization(..) => "task:probe_authorization",
        Completion::Probe(..) => "task:probe",
        Completion::ProbeReservation(..) => "task:probe_reservation",
        Completion::ShortPublished(..) => "task:short_published",
        Completion::ShortResolved(..) => "task:short_resolved",
        Completion::ShortAdopted(..) => "task:short_adopted",
    }
}

/// The actor's load since the last `HelperLoad` sent: the worst tick lag and
/// tick body, the fewest free event slots a tick saw, and the fullest a room
/// control's send queue got. A window that was not reported carries on, so a
/// spike in a second without a report is in the next one.
#[derive(Default)]
pub(super) struct LoadWindow {
    lag_max: Duration,
    body_max: Duration,
    free_min: Option<usize>,
    control_queue_peak: usize,
}

impl LoadWindow {
    /// A tick began `lag` after it was due, with `free` event slots.
    pub(super) fn tick(&mut self, lag: Duration, free: usize) {
        self.lag_max = self.lag_max.max(lag);
        self.free_min = Some(self.free_min.map_or(free, |seen| seen.min(free)));
    }

    /// A tick's work took `body`.
    pub(super) fn body(&mut self, body: Duration) {
        self.body_max = self.body_max.max(body);
    }

    /// A room control's send queue held `queued` frames at its fullest.
    pub(super) fn control_queue(&mut self, queued: usize) {
        self.control_queue_peak = self.control_queue_peak.max(queued);
    }

    /// The report for this window, which then starts over. `free_now` stands
    /// in for a window no tick has seen.
    pub(super) fn report(&mut self, epoch: u64, free_now: usize) -> Event {
        let micros = |value: Duration| u64::try_from(value.as_micros()).unwrap_or(u64::MAX);
        let window = std::mem::take(self);
        Event::HelperLoad {
            epoch,
            actor_tick_lag_max_us: micros(window.lag_max),
            actor_tick_body_max_us: micros(window.body_max),
            event_queue_free_min: window.free_min.unwrap_or(free_now) as u64,
            control_queue_peak: window.control_queue_peak as u64,
        }
    }

    /// Starts over without a report, while nothing would send one.
    pub(super) fn clear(&mut self) {
        *self = Self::default();
    }
}

impl Actor {
    /// The once-a-second work of the actor's loop: coordination state, the
    /// latency board, the invitation and short link, the network summary,
    /// the load report and each live link's statistics. `ticks` counts the
    /// seconds; `load` and `reported_network` are the loop's.
    pub(super) async fn second(
        &mut self,
        ticks: u64,
        busy: &Busy,
        load: &mut LoadWindow,
        reported_network: &mut Option<network::NetworkSummary>,
    ) -> io::Result<()> {
        self.emit_coordination_state().await?;
        busy.stage("statistics:latency");
        self.latency_second().await;
        busy.stage("statistics");
        if let Ok(time) = now() {
            self.renew_invitation(time);
            self.pump_short_link(time);
        }
        // Room or not: the settings screen shows it. A report that
        // found the queue busy is not counted as sent.
        let summary = network::network_summary(&self.endpoint);
        if reported_network.as_ref() != Some(&summary) && self.emit_bulk(summary.clone().into()) {
            *reported_network = Some(summary);
        }
        // While a room is open, not only during a match: a report that
        // stops at match end must mean the actor stopped (F-008). With
        // no game it comes every few seconds rather than every second,
        // and covers every second since the last one sent.
        let due =
            !self.games.is_empty() || (self.room.is_some() && ticks % IDLE_LOAD_REPORT_SECS == 0);
        if due && self.events.has_headroom() {
            self.emit(load.report(self.epoch, self.events.capacity()))?;
        } else if self.room.is_none() && self.games.is_empty() {
            load.clear();
        }
        for (peer, slot) in &self.games {
            if !self.events.has_headroom() {
                break;
            }
            if let Some(stats) = &slot.stats {
                let route = slot
                    .route_connection
                    .as_ref()
                    .map(selected_probe_route)
                    .unwrap_or_else(|| "unavailable".into());
                let generation = slot.auth.key.generation;
                self.emit(statistics_event(
                    self.epoch, *peer, generation, stats, route,
                ))?;
            }
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_load_spike_between_reports_is_in_the_next_one() {
        let mut load = LoadWindow::default();
        // A second with a spike that sends no report...
        load.tick(Duration::from_millis(40), 90);
        load.body(Duration::from_millis(7));
        // ...then a quiet one that does.
        load.control_queue(47);
        load.tick(Duration::from_millis(1), 120);
        load.body(Duration::from_micros(300));
        load.control_queue(3);
        let Event::HelperLoad {
            actor_tick_lag_max_us,
            actor_tick_body_max_us,
            event_queue_free_min,
            control_queue_peak,
            ..
        } = load.report(3, 128)
        else {
            unreachable!()
        };
        assert_eq!(
            (
                actor_tick_lag_max_us,
                actor_tick_body_max_us,
                event_queue_free_min
            ),
            (40_000, 7_000, 90)
        );
        assert_eq!(control_queue_peak, 47);
        // The next window starts over; with no tick it reports the queue as it is.
        let Event::HelperLoad {
            actor_tick_lag_max_us,
            event_queue_free_min,
            control_queue_peak,
            ..
        } = load.report(3, 128)
        else {
            unreachable!()
        };
        assert_eq!(
            (
                actor_tick_lag_max_us,
                event_queue_free_min,
                control_queue_peak
            ),
            (0, 128, 0)
        );
    }

    #[tokio::test(flavor = "multi_thread", worker_threads = 2)]
    async fn stuck_step_is_reported_while_stuck_and_when_it_ends() {
        let (events, mut receiver) = mpsc::channel(IPC_QUEUE_CAPACITY);
        let busy = Busy::new(events);
        let _watchdog = TaskScope(vec![busy.watch()]);
        {
            let _step = busy.enter("tick");
            busy.stage("tick:poll_controls");
            tokio::time::sleep(STALL_REPORT + Duration::from_millis(400)).await;
        }
        let mut seen = Vec::new();
        while let Ok(event) = receiver.try_recv() {
            if let Event::HelperStall {
                stage,
                stalled_ms,
                ended,
            } = event
            {
                seen.push((stage, stalled_ms, ended));
            }
        }
        assert!(
            seen.iter()
                .any(|(stage, ms, ended)| stage == "tick:poll_controls" && !ended && *ms >= 1000)
        );
        assert!(
            matches!(seen.last(), Some((stage, ms, true)) if stage == "tick:poll_controls" && *ms >= 1000)
        );
        // A quick step says nothing.
        drop(busy.enter("statistics"));
        tokio::time::sleep(Duration::from_millis(600)).await;
        assert!(receiver.try_recv().is_err());
    }
}
