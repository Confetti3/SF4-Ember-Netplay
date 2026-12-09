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
			// Each side's pair (lead, slot side; partner, slot side + 2) is one the game fields.
			if (match.Fighters() == 4)
				for (std::size_t side = 0; side < 2; ++side)
					if (!room::PairAllowed(selection::FromNative(match.CharaOf(side)), selection::FromNative(match.CharaOf(side + 2))))
						return MatchProblem::Fighter;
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
