#include "sf4e__NetplayFacade.hxx"

#include <cstdio>
#include <cstdlib>
#include <deque>
#include <string>

#include <spdlog/spdlog.h>

#include "../common/Localization.hxx"
#include "../common/sf4e__RollbackDiagnostics.hxx"
#include "../session/sf4e__SessionClient.hxx"
#include "sf4e__GameAdapter.hxx"
#include "sf4e__RuntimeSession.hxx"

using ember::RuntimeSession;

namespace sf4e {

	static ember::game::Battle& GameBattle() { return ember::game::Game().battle; }

	static NetplayConfig s_config = { 0 };
	static GgpoTransportStatus s_ggpoTransportStatus = { 0 };
	static GgpoSyncPhase s_ggpoSyncPhase = GgpoSyncPhase::None;
	// Nonzero while P1 holds a finished battle's GGPO session open so its
	// spectators can finish: the tick after which it closes regardless.
	static ULONGLONG s_spectatorDrainUntil = 0;
	// The deadline and the battle's drain flag (Battle::DrainingSpectators) end together.
	static void EndSpectatorDrain() {
		s_spectatorDrainUntil = 0;
		GameBattle().SetDrainingSpectators(false);
	}

	void NetplayFacade::NotifyGameReady() { NotifyRuntimeGameReady(); }

	void NetplayFacade::InitFromPayload(const NetplayConfig& cfg) {
        s_config = cfg;
        s_config.mode = static_cast<int>(NetplayMode::Idle);
        s_config.useRelay = 0;
    }

	const NetplayConfig& NetplayFacade::GetConfig() {
		return s_config;
	}

	void NetplayFacade::ReportGgpoTransport(
		const char* remoteHost,
		uint16_t remotePort
	) {
		s_ggpoTransportStatus.remotePort = remotePort;
		if (remoteHost && remoteHost[0]) {
			strncpy_s(s_ggpoTransportStatus.remoteHost, remoteHost, _TRUNCATE);
		}
		else {
			s_ggpoTransportStatus.remoteHost[0] = '\0';
		}
	}

	GgpoTransportStatus NetplayFacade::GetGgpoTransportStatus() {
		return s_ggpoTransportStatus;
	}

	GgpoSyncPhase NetplayFacade::GetGgpoSyncPhase() {
		return s_ggpoSyncPhase;
	}

	void NetplayFacade::NotifyGgpoSyncPhase(GgpoSyncPhase phase) {
		if (s_ggpoSyncPhase != phase) {
			spdlog::info("NetplayFacade GGPO phase {} -> {}", (int)s_ggpoSyncPhase, (int)phase);
		}
		s_ggpoSyncPhase = phase;
	}

	void NetplayFacade::ResetGgpoBattleWatch() {
		s_ggpoSyncPhase = GgpoSyncPhase::Starting;
	}

	bool NetplayFacade::IsDevOverlayEnabled() {
#ifdef SF4E_DEVELOPER_UI
        return true;
#else
        return false;
#endif
    }

	// Last health reported by each cause. The control plane is lost while
	// either is false.
	static bool s_coordinationHealthy = true;
	static bool s_sessionClientHealthy = true;
	static int s_verificationLostAtFrame = -1;

	bool NetplayFacade::IsControlPlaneLost() {
		return !(s_coordinationHealthy && s_sessionClientHealthy);
	}

	int NetplayFacade::GetVerificationLostFrame() {
		return s_verificationLostAtFrame;
	}

	void NetplayFacade::ObserveControlPlane(ControlPlaneCause cause, bool healthy, const char* reason) {
		const bool wasLost = IsControlPlaneLost();
		(cause == ControlPlaneCause::Coordination ? s_coordinationHealthy : s_sessionClientHealthy) = healthy;
		// Only the edge into loss is handled. Recovery just clears the state,
		// because it cannot retroactively verify frames from the lost interval.
		// Every room runs committed coordination, which recovers the control
		// plane itself, so the loss only tells the player.
		if (wasLost || !IsControlPlaneLost()) return;
		s_verificationLostAtFrame = GameBattle().VerificationHeldAt();
		spdlog::warn("NetplayFacade: the room's control plane was lost at frame {}: {}", s_verificationLostAtFrame, reason ? reason : "");
		// Only a live match has a connection to keep.
		PushAlert(loc::T(IsRuntimeMatchLive() ? "runtime.room_recovering" : "runtime.room_control_recovering"),
			NoticeSeverity::Warning);
	}


	void NetplayFacade::TickFrame() {
        GameBattle().PollTelemetry();
        // The hold ends once every spectator has left. Until the session is
        // retired the room's terminal receipt stays open, which also locks
        // the fighter's selection.
        if (DrainingSpectators() && (GetTickCount64() >= s_spectatorDrainUntil || !GameBattle().SpectatorStreams())) {
            spdlog::info("NetplayFacade: closing deferred GGPO session spectators={}", GameBattle().SpectatorStreams());
            GameBattle().Retire("deferred_close");
            EndSpectatorDrain();
        }
    }

	void NetplayFacade::ShutdownNetplay(bool closeGgpo) {
		if (closeGgpo && GameBattle().Live()) {
			GameBattle().Retire("shutdown");
		}
		GameBattle().ResetPacing();
		// A match entered but not yet prepared has no session left to play
		// it for: no later battle takes its seed or Training rules.
		GameBattle().DropNextBattle();
		s_ggpoTransportStatus = { 0 };
		s_ggpoSyncPhase = GgpoSyncPhase::None;
		if (RuntimeSession::netplay) {
			RuntimeSession::netplay->client.Disconnect();
			RuntimeSession::netplay.reset();
		}
		if (RuntimeSession::server) {
			RuntimeSession::server->Close();
			RuntimeSession::server.reset();
		}
		EndSpectatorDrain();
		s_coordinationHealthy = s_sessionClientHealthy = true;
		s_verificationLostAtFrame = -1;
		// Keep an Error visible across the shutdown (it explains why the
		// player is back in the menu); drop transient notices.
		ClearTransientMatchNotice();
	}

	void NetplayFacade::ClearBattleState() {
		GameBattle().ClearVerification();
		if (RuntimeSession::netplay) RuntimeSession::netplay->client.ClearBattleVerification();
	}

	void NetplayFacade::CancelDeferredGgpoClose() {
		EndSpectatorDrain();
	}

	bool NetplayFacade::DrainingSpectators() {
		return GameBattle().DrainingSpectators();
	}

	void NetplayFacade::NotifyMatchEnded() {
		NotifyRuntimeMatchEnded();
		ClearBattleState();
		// The hold exists so P1 can drain the spectator streams it owns. Lobby
		// membership is not that set: a receiving spectator counts the other
		// members and would hold its own session open for nothing, and without
		// a room there is nothing to coordinate spectators through at all.
		const std::size_t spectators = IsControlPlaneLost() || !RuntimeSession::netplay ?
			0 : GameBattle().SpectatorStreams();
		if (!spectators) {
			EndSpectatorDrain();
			return;
		}
		// The hold only has to deliver P1's last frames: a spectator plays out its
		// backlog after P1's link closes (PollSpectatorExit). SpectatorPolicy drops
		// a spectator that stays behind for BehindToleranceMs without
		// gaining, so one still attached is receiving. It has GGPO's ring of
		// frames pending at most, 1,023. With no new frames GGPO resends a
		// packet of them every 200 ms, 31 frames at the least: under 7 s.
		s_spectatorDrainUntil = GetTickCount64() + 10000;
		GameBattle().SetDrainingSpectators(true);
		spdlog::info("NetplayFacade: deferring GGPO close for {} spectator streams", spectators);
	}

} // namespace sf4e
