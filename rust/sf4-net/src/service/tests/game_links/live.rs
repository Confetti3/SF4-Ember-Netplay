//! Game links over live sockets: their paths and timers, the helper log's
//! linked-game endings, stale probe connections and failed-link reports.
use super::*;
/// sf4-net.log names every linked game's end, not only a bridge's: a guest's
/// helper ends its game on the match's end, the peer's end or the room's close,
/// and its bridge never reports. The line names the connection's close, which
/// the helper makes before it writes the line.
#[tokio::test]
async fn the_helper_log_names_how_a_linked_game_ended() {
    phase(
        "the_helper_log_names_how_a_linked_game_ended",
        Duration::from_secs(30),
        async {
            let log = crate::helper_log::Capture::start();
            let (listener_endpoint, dialer_endpoint) = (endpoint().await, endpoint().await);
            let room = [82; 16];
            let mut listener = GameSide::start(&listener_endpoint, room, &dialer_endpoint).await;
            let mut dialer = GameSide::start(&dialer_endpoint, room, &listener_endpoint).await;
            let ended = |peer: EndpointId, generation: u64| {
                let tag = crate::helper_log::game_tag(peer, generation);
                log.lines()
                    .into_iter()
                    .filter(|line| line.starts_with(&format!("{tag}: ended")))
                    .collect::<Vec<_>>()
            };

            form_game_link(
                &mut listener,
                &mut dialer,
                room,
                &listener_endpoint,
                &dialer_endpoint,
            )
            .await;
            listener.end_match().await;
            let _ = next(&mut listener.events, "game_closed").await;
            let lines = ended(dialer_endpoint.id(), 1);
            assert_eq!(lines.len(), 1, "{lines:?}");
            assert!(
                lines[0].contains("ended by the match's end route="),
                "{lines:?}"
            );
            assert!(lines[0].contains(" sent="), "{lines:?}");
            // The line names the close the link ended with, and the path it
            // had until then.
            assert!(!lines[0].contains("close=none"), "{lines:?}");
            assert!(lines[0].contains("route=direct "), "{lines:?}");
            // The peer's bridge observes that close and logs the bridge-ended
            // path with the same route it reports on Statistics and GameFailed.
            let mut stats_route = None;
            let mut failed = None;
            loop {
                match dialer.events.recv().await.unwrap() {
                    Event::Statistics {
                        generation: 1,
                        route,
                        ..
                    } => stats_route = Some(route),
                    Event::GameFailed {
                        generation: 1,
                        reason,
                        route,
                        ..
                    } => failed = Some((reason, route)),
                    Event::GameClosed { generation: 1, .. } => break,
                    Event::Error { code, .. } => panic!("dialer reported {code}"),
                    _ => (),
                }
            }
            let (reason, failed_route) = failed.expect("dialer game_failed");
            assert_eq!(reason, crate::bridge::Failure::PeerClosed);
            assert_eq!(stats_route.as_deref(), Some(failed_route.as_str()));
            let lines = ended(listener_endpoint.id(), 1);
            assert_eq!(lines.len(), 1, "{lines:?}");
            assert!(
                lines[0].contains(&format!(
                    "ended failure=Some(PeerClosed) route={failed_route} "
                )),
                "{lines:?}"
            );
            assert!(lines[0].contains(" sent="), "{lines:?}");
            assert!(!lines[0].contains("close=none"), "{lines:?}");
            dialer.end_match().await;

            form_game_link(
                &mut listener,
                &mut dialer,
                room,
                &listener_endpoint,
                &dialer_endpoint,
            )
            .await;
            listener
                .commands
                .send(Request {
                    id: 3,
                    command: Command::EndPeer {
                        epoch: 1,
                        peer: dialer_endpoint.id(),
                        generation: 2,
                    },
                })
                .await
                .unwrap();
            let _ = next(&mut listener.events, "game_closed").await;
            let lines = ended(dialer_endpoint.id(), 2);
            assert_eq!(lines.len(), 1, "{lines:?}");
            assert!(
                lines[0].contains("ended by the peer's end route="),
                "{lines:?}"
            );
            assert!(!lines[0].contains("close=none"), "{lines:?}");
            listener.generation += 1;
            dialer.end_match().await;

            form_game_link(
                &mut listener,
                &mut dialer,
                room,
                &listener_endpoint,
                &dialer_endpoint,
            )
            .await;
            listener
                .commands
                .send(Request {
                    id: 4,
                    command: Command::Leave {
                        epoch: 1,
                        abandon: false,
                    },
                })
                .await
                .unwrap();
            let _ = next(&mut listener.events, "room_closed").await;
            let lines = ended(dialer_endpoint.id(), 3);
            assert_eq!(lines.len(), 1, "{lines:?}");
            assert!(
                lines[0].contains("ended by the room's close route="),
                "{lines:?}"
            );
            assert!(!lines[0].contains("close=none"), "{lines:?}");
            listener_endpoint.close().await;
            dialer_endpoint.close().await;
        },
    )
    .await;
}

/// Both helpers prepare the current generation, the listener first so the dial
/// finds it, and datagrams must cross the link that forms.
async fn form_game_link(
    listener: &mut GameSide,
    dialer: &mut GameSide,
    room: [u8; 16],
    listener_endpoint: &Endpoint,
    dialer_endpoint: &Endpoint,
) {
    let started = tokio::time::Instant::now();
    listener.prepare(room, dialer_endpoint, 5, false).await;
    dialer.prepare(room, listener_endpoint, 5, true).await;
    let listener_port = listener.ready().await;
    dialer.ready().await;
    assert!(started.elapsed() < Duration::from_secs(5));
    // The bridge relays what the local game socket sends to its virtual port.
    let message = format!("link {}", listener.generation);
    listener
        .socket
        .send_to(message.as_bytes(), (Ipv4Addr::LOCALHOST, listener_port))
        .await
        .unwrap();
    let mut buffer = [0; 64];
    let count = dialer.socket.recv(&mut buffer).await.unwrap();
    assert_eq!(&buffer[..count], message.as_bytes());
}

/// The field bug: rematches failed after a connection check. A connection left
/// over from a check stays open beside the games, and neither the first game
/// nor the rematch depends on it.
#[tokio::test]
async fn a_stale_probe_connection_never_blocks_the_next_game() {
    phase(
        "a_stale_probe_connection_never_blocks_the_next_game",
        Duration::from_secs(30),
        async {
            let (listener_endpoint, dialer_endpoint) = (endpoint().await, endpoint().await);
            let room = [81; 16];
            let (_dialer_end, _listener_end) =
                game_connection_pair(&dialer_endpoint, &listener_endpoint).await;
            let mut listener = GameSide::start(&listener_endpoint, room, &dialer_endpoint).await;
            let mut dialer = GameSide::start(&dialer_endpoint, room, &listener_endpoint).await;
            for _ in 0..2 {
                form_game_link(
                    &mut listener,
                    &mut dialer,
                    room,
                    &listener_endpoint,
                    &dialer_endpoint,
                )
                .await;
                listener.end_match().await;
                dialer.end_match().await;
            }
            listener_endpoint.close().await;
            dialer_endpoint.close().await;
        },
    )
    .await;
}

#[tokio::test]
async fn failed_gameplay_link_reports_its_cause_and_what_the_listener_saw() {
    phase(
        "failed_gameplay_link_reports_its_cause_and_what_the_listener_saw",
        Duration::from_secs(20),
        async {
            let (listener_endpoint, dialer_endpoint) = (endpoint().await, endpoint().await);
            let room = [85; 16];
            let mut listener = GameSide::start(&listener_endpoint, room, &dialer_endpoint).await;
            let mut dialer = GameSide::start(&dialer_endpoint, room, &listener_endpoint).await;
            // The two sides disagree on the capability, so no link can form.
            listener.prepare(room, &dialer_endpoint, 5, false).await;
            dialer.prepare(room, &listener_endpoint, 6, true).await;
            let (peer, reason, closed) = dialer.failure().await;
            assert_eq!(peer, Some(listener_endpoint.id()));
            assert!(reason.contains("link failed"), "{reason}");
            assert_eq!(closed.as_deref(), Some(reason.as_str()));
            // The listener's rejected candidate does not end its slot, which keeps
            // waiting for a valid dial until its window or the match ends.
            listener
                .commands
                .send(Request {
                    id: 2,
                    command: Command::EndMatch {
                        epoch: 1,
                        generation: 1,
                    },
                })
                .await
                .unwrap();
            let reason = loop {
                match listener.events.recv().await.unwrap() {
                    Event::GameClosed { peer, reason, .. } => {
                        assert_eq!(peer, dialer_endpoint.id());
                        break reason.unwrap_or_default();
                    }
                    Event::Error { code, .. } => panic!("listener reported {code}"),
                    _ => (),
                }
            };
            assert!(reason.contains("ended before gameplay link"), "{reason}");
            assert!(reason.contains("waiting=true"), "{reason}");
            assert!(reason.contains("refused_incoming="), "{reason}");
            assert!(reason.contains("rejected_candidates=1"), "{reason}");
            listener_endpoint.close().await;
            dialer_endpoint.close().await;
        },
    )
    .await;
}

/// A listener candidate that dies between its handshake and being published
/// is rejected without ending the slot; a fresh candidate can still link it.
#[tokio::test]
async fn a_dead_listener_candidate_leaves_the_slot_waiting_for_a_valid_one() {
    phase(
        "a_dead_listener_candidate_leaves_the_slot_waiting_for_a_valid_one",
        Duration::from_secs(20),
        async {
            let (listener_endpoint, dialer_endpoint) = (endpoint().await, endpoint().await);
            let room = [86; 16];
            let (events_tx, mut events) = mpsc::channel(IPC_QUEUE_CAPACITY);
            let mut actor = test_actor(listener_endpoint.clone(), events_tx);
            actor.epoch = 1;
            actor.room = Some(room);
            let socket = UdpSocket::bind((Ipv4Addr::LOCALHOST, 0)).await.unwrap();
            actor
                .prepare_game(
                    1,
                    1,
                    dialer_endpoint.id(),
                    room,
                    1,
                    [5; 32],
                    socket.local_addr().unwrap().port(),
                    1024,
                    false,
                    crate::transport::LinkRole::Fighter,
                )
                .unwrap();
            let _ = next(&mut events, "game_waiting").await;
            let auth = GameAuthorization {
                peer: dialer_endpoint.id(),
                key: MatchKey {
                    room,
                    generation: 1,
                },
                capability: [5; 32],
                max_packet: 1024,
            };

            let (_dialed, accepted) =
                game_connection_pair(&dialer_endpoint, &listener_endpoint).await;
            let dead = transport::settle(
                GameConnection {
                    connection: accepted,
                    authorization: auth.clone(),
                },
                transport::PathWait::Skip,
            )
            .await
            .unwrap();
            let candidate = dead.game.connection.stable_id();
            dead.game
                .connection
                .close(0u32.into(), b"closed before ready");
            actor
                .games
                .get_mut(&dialer_endpoint.id())
                .unwrap()
                .candidate = Some(candidate);
            actor
                .completed_game_candidate(1, dialer_endpoint.id(), 1, candidate, Ok(dead))
                .await
                .unwrap();
            {
                let slot = actor.games.get(&dialer_endpoint.id()).expect("slot kept");
                assert!(slot.waiting, "the slot stopped waiting");
                assert!(slot.stats.is_none());
                assert!(slot.candidate.is_none());
                assert_eq!(slot.diagnostics.rejected_candidates, 1);
            }
            while let Ok(event) = events.try_recv() {
                assert!(
                    !matches!(
                        event,
                        Event::GameReady { .. } | Event::GameClosed { .. } | Event::Error { .. }
                    ),
                    "dead candidate ended the slot: {}",
                    serde_json::to_string(&event).unwrap()
                );
            }

            let (_dialed, accepted) =
                game_connection_pair(&dialer_endpoint, &listener_endpoint).await;
            let live = transport::settle(
                GameConnection {
                    connection: accepted,
                    authorization: auth,
                },
                transport::PathWait::Skip,
            )
            .await
            .unwrap();
            let candidate = live.game.connection.stable_id();
            actor
                .games
                .get_mut(&dialer_endpoint.id())
                .unwrap()
                .candidate = Some(candidate);
            actor
                .completed_game_candidate(1, dialer_endpoint.id(), 1, candidate, Ok(live))
                .await
                .unwrap();
            let _ = next(&mut events, "game_ready").await;
            assert!(!actor.games[&dialer_endpoint.id()].waiting);
            actor.end_match(2, 1, 1).unwrap();
            actor.tasks.shutdown().await;
            listener_endpoint.close().await;
            dialer_endpoint.close().await;
        },
    )
    .await;
}
