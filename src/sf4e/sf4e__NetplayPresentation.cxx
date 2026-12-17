// What the player is shown about netplay: the current notice and the status
// sample the overlay draws. Both are owned by the game thread; the drawing
// thread reads only the PresentationSnapshot published at the end of each
// outer tick (sf4e__RuntimeBridge).
#include "sf4e__NetplayFacade.hxx"

#include <cstring>

#include <spdlog/spdlog.h>

#include "../common/Localization.hxx"
#include "../common/MatchNotice.hxx"
#include "../session/TableSeats.hxx"
#include "sf4e__GameAdapter.hxx"
#include "sf4e__RuntimeBridge.hxx"
#include "sf4e__RuntimeSession.hxx"

using ember::RuntimeSession;

namespace sf4e {

	static MatchNoticeState s_notice;

	void NetplayFacade::PushAlert(const char* msg, NoticeSeverity severity) {
		if (!msg || !msg[0]) return;
		s_notice.Push(msg, severity, GetTickCount64());
		spdlog::info("Netplay notice ({}): {}", (int)severity, s_notice.Text());
	}

	void NetplayFacade::PushDesyncNotice(bool spectatorOnly) {
		PushAlert(loc::T(spectatorOnly ? "runtime.desync_spectator" : "runtime.desync_match_ended"),
			spectatorOnly ? NoticeSeverity::Warning : NoticeSeverity::Error);
	}

	void NetplayFacade::PushAlert(const char* msg) { PushAlert(msg, NoticeSeverity::Error); }

	void NetplayFacade::ClearMatchNotice() { s_notice.Clear(); }

	void NetplayFacade::ClearTransientMatchNotice() { s_notice.ClearTransient(); }

	// The status with the battle's `live` and its `link` sample, taken once by the caller.
	static NetplayStatus StatusOf(const ember::game::Battle& battle, bool live, const ember::game::LinkSample& link) {
		NetplayStatus st;
		if (!s_notice.Empty()) {
			strncpy_s(st.lastError, s_notice.Text(), _TRUNCATE);
			st.lastErrorSeverity = s_notice.Severity();
		}
		st.connectionWarning = link.connectionWarning;
		st.predictionStalled = link.predictionStalled;
		st.disconnectCountdownMs = link.disconnectCountdownMs;
		st.active = RuntimeSession::netplay != nullptr || RuntimeSession::server != nullptr;
		if (RuntimeSession::netplay) {
			st.connected = RuntimeSession::netplay->client.IsConnected();
			st.inLobby = st.connected && !live;
			st.inMatch = live;
			st.inputDelay = RuntimeSession::netplay->delay;
			for (std::size_t seat = 0; seat < MaxMatchSeats; ++seat) {
				st.matchSeats[seat] = RuntimeSession::netplay->matchSeats[seat];
				st.seatLinks[seat] = link.seats[seat];
			}
			// Spectators carry their table too, so everyone watching sees the same count.
			const auto& room = RuntimeSession::netplay->client.GetRoomSnapshot();
			std::uint32_t liveScore[2] = { 0, 0 };
			bool liveScoreKnown = false;
			bool scored = true;
			const room::Table* localTable = nullptr;
			const room::Member* localMember = nullptr;
			for (const auto& m : room.members)
				if (m.id == room.localMember && m.table >= 0 && m.table < static_cast<int>(room.tables.size())) {
					const auto& table = room.tables[m.table];
					localTable = &table;
					localMember = &m;
					st.spectators = static_cast<int>(table.spectators.size());
					scored = room::LayoutOf(table).Scored();
					// Co-op is practice against the dummy, not a scored set: no live score or set terms.
					if (scored) {
						liveScoreKnown = true;
						// The game that ended a set leaves the table at 0-0 for the next
						// one; its final score stays on screen until the next game begins.
						const bool decided = table.lastSet.generation != 0 && table.lastSet.generation == table.matchGeneration;
						for (int side = 0; side < 2; ++side) liveScore[side] = decided ? table.lastSet.score[side] : table.score[side];
						st.terms = NetplayStatus::Terms{decided ? 0u : table.score[0] + table.score[1] + 1, table.rules.format, table.rules.roundCount,
							room::MatchRoundTime(room, table), table.rules.gameRule};
					}
				}
			// A co-op table's two humans share the left side. The HUD reads side 0 from indices 0 and 2, so move seat
			// 1's human there and leave the right side empty: no teammate over the dummy, and both links stay theirs.
			if (localTable && room::LayoutOf(*localTable).SameSide()) {
				st.matchSeats[2] = st.matchSeats[1]; st.seatLinks[2] = st.seatLinks[1];
				st.matchSeats[1] = MatchSide(); st.seatLinks[1] = SeatLink();
				st.matchSeats[3] = MatchSide(); st.seatLinks[3] = SeatLink();
			}
			const auto place = room::PlaceOf(room, room.localMember);
			if (place.kind == room::Place::Kind::Queue) {
				st.queuePosition = place.position;
				st.queueLength = static_cast<int>(room.tables[place.table].queue.size());
			} else if (place.kind == room::Place::Kind::Line) {
				st.queuePosition = place.position;
				st.queueLength = static_cast<int>(room.line.size());
			}
			st.hasMatchScore = scored && HudScore(live && RuntimeSession::netplay->spectating, RuntimeSession::netplay->watchedScoreKnown,
				RuntimeSession::netplay->watchedScore, liveScoreKnown, liveScore, st.matchScore);
			st.rollbackFrames = battle.RecentRollbackFrames();

			// A seated room player's opponent is the layout's opposite seat; co-op has none, so its teammate is
			// not named as one. A waiting spectator keeps the lobby's first other name.
			bool opponentKnown = false;
			if (localMember && localTable && localMember->seat >= 0) {
				opponentKnown = true;
				const int opponentSeat = room::LayoutOf(*localTable).Opponent(localMember->seat);
				if (opponentSeat >= 0) {
					const auto opponentId = room::Seat(*localTable, opponentSeat).member;
					if (const auto* opponent = room::FindMember(room, opponentId))
						strncpy_s(st.opponentName, opponent->name.c_str(), _TRUNCATE);
				}
			}
			if (!opponentKnown) {
				for (const auto& m : RuntimeSession::netplay->client._lobbyData.members) {
					if (m.name != RuntimeSession::netplay->client._name) {
						strncpy_s(st.opponentName, m.name.c_str(), _TRUNCATE);
						break;
					}
				}
			}

			st.pingMs = link.pingMs;
			st.appliedDelay = link.appliedDelay;
			st.ownDelays = link.ownDelays;
			st.spectator = link.spectator;
			st.spectatorBacklog = link.spectatorBacklog;
		}
		return st;
	}

	NetplayStatus NetplayFacade::GetStatus() {
		const auto& battle = ember::game::Game().battle;
		const bool live = battle.Live();
		return StatusOf(battle, live, live ? battle.Sample() : ember::game::LinkSample{});
	}

	void NetplayFacade::PublishPresentationFrame() {
		static std::uint64_t sequence = 0;
		s_notice.Expire(GetTickCount64());
		auto next = std::make_shared<PresentationSnapshot>();
		next->runtime = bridge::LatestRuntime();
		const auto& battle = ember::game::Game().battle;
		const bool live = battle.Live();
		const auto link = live ? battle.Sample() : ember::game::LinkSample{};
		next->netplay = StatusOf(battle, live, link);
		next->ggpoSessionActive = live;
		next->localFighter = live && link.localFighter;
		next->sequence = ++sequence;
		bridge::PublishPresentation(std::move(next));
	}

	std::shared_ptr<const NetplayFacade::PresentationSnapshot> NetplayFacade::GetPresentationSnapshotShared() {
		return bridge::LatestPresentation();
	}

} // namespace sf4e
