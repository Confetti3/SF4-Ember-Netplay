#include "../common/MatchWireTypes.hxx"
#include "sf4e__SessionProtocol.hxx"
#include "../common/SelectionPick.hxx"
#include "../common/GameCatalog.hxx"
#include "../netplay/PlayerPreferences.hxx"
#include "RoomQueries.hxx"

namespace sf4e {
	namespace SessionProtocol {
		bool ConnectionID::operator==(const ConnectionID& rhs) const {
			return this->host == rhs.host && this->user == rhs.user;
		}

		bool LobbyID::operator==(const LobbyID& rhs) {
			if (this->host == "" || this->key == "") {
				return rhs.host == "" || rhs.key == "";
			}

			return this->host == rhs.host && this->key == rhs.key;
		}

		const LobbyID LobbyID::NULL_LOBBY_ID = { "", "" };
		const LobbyData LobbyData::NULL_LOBBY = {
			LobbyID::NULL_LOBBY_ID,
			false,
			0,
			{0, 0},
			false,
			{}
		};

		MatchProblem FindMatchProblem(const LobbyData& lobby, const MatchData& match) {
			netplay::LobbySettings settings;
			settings.editionSelect = lobby.editionSelect;
			settings.roundCount = lobby.roundCount;
			settings.roundTime = lobby.roundTime.integral;
			if (!settings.Valid() || lobby.roundTime.fractional != 0) return MatchProblem::Settings;
			const auto& catalog = ember::Catalog();
			if (!catalog.validStage(match.stageID)) return MatchProblem::Stage;
			for (std::size_t slot = 0; slot < match.Fighters(); ++slot)
				if (!ember::ValidSeatPick(selection::FromNative(match.CharaOf(slot)), match.PayloadOf(slot), lobby.editionSelect, lobby.gameRule))
					return MatchProblem::Fighter;
			// Scramble's wire value also means singles when there are no partners.
			const bool singles = match.Fighters() == 2 && lobby.pairPlay == room::PairPlay::Scramble;
			const auto teams = singles ? room::Teams::Singles : room::Teams::Pairs;
			const auto layout = room::LayoutOf(teams, lobby.pairPlay);
			if ((!singles && !catalog.validPair) || match.Fighters() != static_cast<std::size_t>(layout.Seats()))
				return MatchProblem::Settings;
			for (int seat = 0; seat < layout.Seats(); ++seat) {
				const int mate = layout.Teammate(seat);
				if (mate <= seat) continue;
				const auto pick = [&](int slot) { return selection::FromNative(match.CharaOf(static_cast<std::size_t>(slot))); };
				if (!room::PairAllowed(pick(seat), pick(mate))) return MatchProblem::Fighter;
			}
			for (std::size_t slot = 0; slot < match.Fighters(); ++slot)
				if (match.DelayOf(slot) > InputDelayWireCeiling) return MatchProblem::Delay;
			return MatchProblem::None;
		}

		MatchData::MatchData()
		{
			Clear();
		}

		void MatchData::Clear() {
			readyMessageNum[0] = -1;
			readyMessageNum[1] = -1;
			stageID = NoStage;
			rngSeed = 0xffffffff;
			memset(chara.data(), 0, sizeof(sf4e::wire::ConfirmedCharaConditions) * 2);
			chara[0].unc_edition = chara[1].unc_edition = 14; // USFIV default; edition 0 is not selectable.
			seatPayload = {};
			inputDelay[0] = inputDelay[1] = 2;
			lowerInputLag = false;
			partners.clear();
		}

		void MatchData::ClearReady() {
			readyMessageNum[0] = -1;
			readyMessageNum[1] = -1;
		}

		bool MatchData::IsAllReady() {
			return (
				readyMessageNum[0] != -1 &&
				readyMessageNum[1] != -1
			);
		}
	}
}
