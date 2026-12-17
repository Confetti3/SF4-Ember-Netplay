#pragma once

#include <stdexcept>
#include <string>
#include <utility>
#include <array>


#include <cstdint>
#include <vector>
#include <nlohmann/json.hpp>

#include "../common/MatchWireTypes.hxx"
#include "../common/InputDelay.hxx"
#include "../common/StageValue.hxx"
#include "../common/LatencyRoute.hxx"
#include "RoomModel.hxx"

constexpr int MAX_SF4E_PROTOCOL_USERS = 4;

namespace sf4e {
	namespace SessionProtocol {
		typedef sf4e::wire::FixedPoint FixedPoint; 

		// Connection IDs are ephemeral and reusable- they can be used to
		// distinguish clients from each other, but should not be used as
		// any kind of stable identifier. "user" in this context is _not_
		// a typical user account- it only correspond to the `username`
		// portion of a URL. Care should be taken that any references to
		// connection IDs (including those inside client code) are released
		// or deleted when the connection is terminated, to prevent
		// referring to duplicate IDs.
		struct ConnectionID {
			std::string host;
			std::string user;

			bool operator==(const ConnectionID& rhs) const;
		};

		// Similar to connection IDs, lobby IDs are ephemeral and reusable.
		// All lobby IDs containing an empty string as the host or key are
		// equivalent and unreachable, and the canonical null lobby, which
		// contains no members, is represented as {"", ""}.
		struct LobbyID {
			std::string host;
			std::string key;

			bool operator==(const LobbyID& rhs);
			static const LobbyID NULL_LOBBY_ID;
		};

		enum MemberFlags {
			MF_BATTLE_LOADED = 1,
		};

		struct MemberData {
			ConnectionID connId;

			// A user-provided display name.
			std::string name;

			// The IP the client has connected from. While not guaranteed to
			// be reachable, other P2P libraries (ex. GGPO) can try to leverage
			// this to connect directly.
			std::string ip;
			uint16_t port = 0;
			uint64_t flags = 0;
			// Stable room identity survives helper/server process restart. The
			// numeric connId remains a local projection only.
			room::MemberId roomMember = 0;
			std::string authenticatedEndpoint;
			std::uint64_t incarnation = 0;
			// The member's latency endpoint as admitted; none from an older client.
			LatencyRoute latency;
		};

		struct LobbyData {
			LobbyID id;
			// Default the battle settings so that WITH_DEFAULT
			// deserialization (below) fills sane values when talking to a
			// peer that predates a given field.
			bool editionSelect = true;
			int roundCount = 3;
			FixedPoint roundTime = { 0, 99 };
			// A room table's games are Practice matches (room::Snapshot::practice).
			bool trainingMode = false;
			std::vector<MemberData> members;
			// The table's game rule (room::Rules::gameRule).
			std::uint8_t gameRule = 0;
			// How the table's pairs play (room::Rules::pairPlay); read only at a table of pairs.
			room::PairPlay pairPlay = room::PairPlay::Scramble;

			static const LobbyData NULL_LOBBY;
		};

		// A table of pairs' partner seat in its match (docs/design/PAIR_TABLES.md): the pick its member sent, the
		// payload beside it, and the delay it plays at, as chara, seatPayload and inputDelay hold them for the leads.
		struct PartnerSeat {
			sf4e::wire::ConfirmedCharaConditions chara = {};
			selection::SeatPayload seatPayload;
			std::uint8_t inputDelay = 2;
		};

		struct MatchData {
			// The stageID of a match P1 has sent no stage for.
			static constexpr int64_t NoStage = -1;

			MatchData();
			void Clear();
			void ClearReady();
			bool IsAllReady();

			std::array<int64_t, 2> readyMessageNum = {{ -1, -1 }};
			std::array<sf4e::wire::ConfirmedCharaConditions, 2> chara;
			// Each seat's payload, as its member sent it beside chara (the
			// game's own bytes, GameCatalog::seatPayloadBytes; empty in SF4 and
			// SFV). A game's battle reads its fighters' looks from both.
			std::array<selection::SeatPayload, 2> seatPayload;
			int64_t stageID;
			std::uint32_t rngSeed;
			std::array<std::uint8_t, 2> inputDelay = {{ 2, 2 }};
			// A room's match plays with Lower input lag (room::MatchLowerLag).
			bool lowerInputLag = false;
			// A table of pairs' match: each side's partner, side 0 first (fighters 3 and 4 of the match, after P1
			// and P2): two entries, or none in a match of two (every SF4 and SFV match), whose wire form has no key
			// for them.
			std::vector<PartnerSeat> partners;
			// Each additional human brings a partner record, left side first.
			std::size_t Fighters() const { return 2 + partners.size(); }
			// Fighter `slot`'s pick, payload and delay (0 and 1: the leads, 2 and 3: the partners).
			const sf4e::wire::ConfirmedCharaConditions& CharaOf(std::size_t slot) const { return slot < 2 ? chara[slot] : partners[slot - 2].chara; }
			const selection::SeatPayload& PayloadOf(std::size_t slot) const { return slot < 2 ? seatPayload[slot] : partners[slot - 2].seatPayload; }
			std::uint8_t DelayOf(std::size_t slot) const { return slot < 2 ? inputDelay[slot] : partners[slot - 2].inputDelay; }
		};

		// What the game could not take in a room's match: its round count or
		// time, its stage, either fighter, or a seat's input delay past
		// InputDelayWireCeiling. Every value is one the game's own menus offer
		// (a delay, one a room can record), or it is refused before any of it
		// is written.
		enum class MatchProblem { None, Settings, Stage, Fighter, Delay };
		MatchProblem FindMatchProblem(const LobbyData& lobby, const MatchData& match);

		enum MessageType {
			MT_SESSION_HELLO,
			MT_SESSION_HELLO_RESP,

			MT_SESSION_DATAUPDATE,
			MT_SESSION_JOINREQ,
			MT_SESSION_JOINREJ,

			// The two-player lobby's messages, which nothing sends or handles any
			// more. Their names stay known so that one from an older build is
			// refused as unrecognized: a name not listed below reads as the first
			// one listed, the hello.
			MT_LOBBY_READY,
			MT_LOBBY_ALLREADY,
			MT_LOBBY_REPORTRESULTS,
			MT_LOBBY_RESET,
			MT_LOBBY_SETSETTINGS,

			MT_PREBATTLE_SETENV,
			MT_PREBATTLE_SETCHARA,
			MT_PREBATTLE_SETSTAGE,

			MT_BATTLE_LOADED,
			MT_BATTLE_SYNCED,
			MT_BATTLE_SNAPSHOT,
			MT_BATTLE_HASH,
			MT_BATTLE_GGPO_FRAME,

			MT_PUNCH_READY,
			MT_PUNCH_GO,

		MT_FORWARD,
		MT_GAME_PREPARE, MT_GAME_PREPARED, MT_GAME_CONNECT, MT_GAME_READY, MT_GAME_START, MT_GAME_END, MT_GAME_PEER_END,
		MT_ROOM_SNAPSHOT, MT_ROOM_ACTION, MT_ROOM_RESULT, MT_ROOM_EVENT,
		};

		NLOHMANN_JSON_SERIALIZE_ENUM(MessageType, {
			{MT_SESSION_HELLO, "hello"},
			{MT_SESSION_HELLO_RESP, "hello_resp"},
			{MT_SESSION_DATAUPDATE, "data_update"},
			{MT_SESSION_JOINREJ, "join_rej"},
			{MT_SESSION_JOINREQ, "join_req"},

			{MT_LOBBY_READY, "lobby_ready"},
			{MT_LOBBY_ALLREADY, "lobby_allready"},
			{MT_LOBBY_REPORTRESULTS, "lobby_reportresults"},
			{MT_LOBBY_RESET, "lobby_reset"},
			{MT_LOBBY_SETSETTINGS, "lobby_setsettings"},

			{MT_PREBATTLE_SETENV, "prebattle_setenv"},
			{MT_PREBATTLE_SETCHARA, "prebattle_setchara"},
			{MT_PREBATTLE_SETSTAGE, "prebattle_setstage"},

			{MT_BATTLE_LOADED, "battle_loaded"},
			{MT_BATTLE_SYNCED, "battle_synced"},
			{MT_BATTLE_SNAPSHOT, "battle_snapshot"},
			{MT_BATTLE_HASH, "battle_hash"},
			{MT_BATTLE_GGPO_FRAME, "battle_ggpo_frame"},

			{MT_PUNCH_READY, "punch_ready"},
			{MT_PUNCH_GO, "punch_go"},

			{MT_FORWARD, "forward"},
			{MT_GAME_PREPARE, "game_prepare"}, {MT_GAME_PREPARED, "game_prepared"},
			{MT_GAME_CONNECT, "game_connect"}, {MT_GAME_READY, "game_ready"},
			{MT_GAME_START, "game_start"}, {MT_GAME_END, "game_end"}, {MT_GAME_PEER_END, "game_peer_end"},
			{MT_ROOM_SNAPSHOT, "room_snapshot"}, {MT_ROOM_ACTION, "room_action"},
			{MT_ROOM_RESULT, "room_result"}, {MT_ROOM_EVENT, "room_event"},
		})

		enum JoinResult {
			JOIN_OK = 0,
			JR_REQUEST_INVALID = 1,
			JR_LOBBY_FULL = 2,
			JR_NAME_TAKEN = 3,
			JR_HASH_INVALID = 4,
		};

		NLOHMANN_JSON_SERIALIZE_ENUM(JoinResult, {
			{JOIN_OK, "ok"},
			{JR_REQUEST_INVALID, "request_invalid"},
			{JR_LOBBY_FULL, "lobby_full"},
			{JR_NAME_TAKEN, "name_taken"},
			{JR_HASH_INVALID, "hash_invalid"}
		})

		struct SessionHelloMsg {
			MessageType type = MT_SESSION_HELLO;
			ConnectionID cid;
			std::string authenticatedEndpoint;
			std::uint64_t incarnation = 0;
			// New recovery bootstrap clients carry the complete admission request
			// in the first authenticated hello. Older clients leave this object
			// empty and continue with the legacy join_req round trip.
			nlohmann::json admission = nlohmann::json::object();
		};

		struct SessionHelloResp {
			MessageType type = MT_SESSION_HELLO_RESP;
			ConnectionID cid;
			room::MemberId roomMember = 0;
			std::string authenticatedEndpoint;
			std::uint64_t incarnation = 0;
		};

		struct SessionDataUpdate {
			MessageType type = MT_SESSION_DATAUPDATE;
			LobbyData lobbyData;
			MatchData matchData;
			// Custom-room projections carry the room-wide generation that produced
			// this native roster/settings payload. Legacy sessions leave it zero.
			std::uint64_t matchGeneration = 0;
			std::uint64_t authorityTerm = 0;
			std::uint64_t authorityRevision = 0;
		};

		struct SessionJoinReject {
			MessageType type = MT_SESSION_JOINREJ;
			JoinResult result;
		};

		// What RegisterToWait admits: one join request and the address it came from.
		struct AdmissionRequest {
			std::string sidecarHash;
			std::string username;
			std::string peerAddress;
			uint16_t port = 0;
			room::MemberProfile profile;
			LatencyRoute latency;
		};

		struct SessionJoinRequest {
			MessageType type = MT_SESSION_JOINREQ;
			std::string sidecarHash;
			std::string username;
			uint16_t port;
			bool customRooms = false;
			std::uint32_t roomProtocol = 0;
			int mainFighter = -1;
			// A NetworkLink value; older clients omit it.
			int link = 0;
			// A NatClass value; older clients omit it.
			int nat = 0;
			// The player's Steam profile as exact decimal text; absent when they
			// do not show it, and read as none when it is not a SteamId.
			std::string steamId;
			// The country the player shows, as its code; absent when none, and read
			// as none when the table lacks it.
			std::string country;
			// The area the player shows, as its code (AreaCode); absent when none,
			// and read as none when this build does not know it.
			std::string area;
			// The joiner watches a tournament match: its room admits only the
			// watchers it names. Sent only when true, and read as false otherwise.
			bool observer = false;
			// The stages the joiner's copy cannot load (room::MemberProfile::
			// missingStages). Sent only when not empty, and read through
			// room::MissingStagesFrom: a malformed list is none.
			std::vector<std::int64_t> missingStages;
			// The client keeps its room chat when a snapshot says chat_unchanged.
			bool roomChatDelta = false;
			// The member's latency endpoint; absent from older clients and read as
			// none when malformed.
			LatencyRoute latency;
			room::MemberProfile Profile() const {
				room::MemberProfile profile{mainFighter, NetworkLinkFromWire(link), NatClassFromWire(nat)};
				profile.steamId = SteamId::Parsed(steamId);
				profile.country = CountryCode::Parsed(country);
				profile.area = AreaFromCode(area);
				profile.observer = observer;
				profile.missingStages = missingStages;
				return profile;
			}
			void SetProfile(const room::MemberProfile& profile) {
				mainFighter = profile.mainFighter; link = static_cast<int>(profile.link); nat = static_cast<int>(profile.nat);
				steamId = profile.steamId.Present() ? profile.steamId.ToString() : std::string();
				country = profile.country.ToString();
				area = AreaCode(profile.area);
				observer = profile.observer;
				missingStages = profile.missingStages;
			}
			AdmissionRequest Admission(const std::string& peerAddress) const {
				return {sidecarHash, username, peerAddress, port, Profile(), latency};
			}
		};

		struct PreBattleSetEnv {
			MessageType type = MT_PREBATTLE_SETENV;
			uint32_t rngSeed;
		};

		struct PreBattleSetChara {
			MessageType type = MT_PREBATTLE_SETCHARA;
			sf4e::wire::ConfirmedCharaConditions chara;
			// The sender's payload beside the pick (MatchData::seatPayload).
			selection::SeatPayload seatPayload;
		};

		struct PreBattleSetStage {
			MessageType type = MT_PREBATTLE_SETSTAGE;
			int32_t stageID;
		};

		struct BattleLoaded {
			MessageType type = MT_BATTLE_LOADED;
		};

		struct BattleSynced {
			MessageType type = MT_BATTLE_SYNCED;
		};

		struct StateSnapshot {
			struct CharaStateSnapshot {
				int status;
				float rootPos[4];
				int side;
				FixedPoint vit;
				FixedPoint vitmax;
				FixedPoint revenge;
				FixedPoint revengemax;
				FixedPoint recoverable;
				FixedPoint recoverablemax;
				FixedPoint super;
				FixedPoint supermax;
				FixedPoint sctimeamt;
				FixedPoint sctimemax;
				FixedPoint uctime;
				FixedPoint uctimemax;
				FixedPoint damage;
				FixedPoint combodamage;
			};

			int frameIdx;
			CharaStateSnapshot chara[2];
		};

		struct BattleSnapshot {
			MessageType type = MT_BATTLE_SNAPSHOT;
			StateSnapshot snapshot;
		};

		// Desync detection v2 (Phase 6): a canonical semantic hash of one
		// aged (non-speculative) frame checkpoint. "Aged" means the frame
		// is older than the maximum rollback/prediction window on the
		// sender; it is NOT a formal GGPO confirmed frame. Subsystem hashes
		// (battle flow / per-character) classify mismatches. Compatibility:
		// the existing sidecarHash join gate guarantees both clients run
		// the same build, and therefore the same encoder; servers that
		// predate this message simply do not forward it, leaving legacy
		// snapshot verification (which stays active) as the only channel.
		struct BattleHashV2 {
			MessageType type = MT_BATTLE_HASH;
			int32_t frameIdx = -1;
			uint64_t overall = 0;
			uint64_t flow = 0;
			uint64_t chara0 = 0;
			uint64_t chara1 = 0;
			// True when the sender is one of the two players. Spectator
			// hashes are diagnostics only and must never affect the fight.
			bool fromPlayer = false;
			// The sender's sum of each part its game's hash folds into
			// `overall`, in that game's own fixed part order (SFxT:
			// GameplayHash's parts), so a mismatch names the parts that
			// differ from either side alone. Only a game that has them
			// sends them: a message without any is byte for byte what it
			// was before. Diagnostics only: `overall` alone decides.
			static constexpr std::size_t MaxParts = 64;
			std::vector<std::uint32_t> parts;
		};

		struct PunchReady {
			MessageType type = MT_PUNCH_READY;
		};

		struct PunchGo {
			MessageType type = MT_PUNCH_GO;
		};

		struct RoomSnapshotMessage {
			MessageType type = MT_ROOM_SNAPSHOT;
			room::Snapshot snapshot;
			// Wire: "chat_unchanged" replaces "chat" inside the snapshot object.
			// snapshot.chat is then empty and the recipient keeps the chat it holds.
			bool chatUnchanged = false;
		};

		struct RoomActionMessage {
			MessageType type = MT_ROOM_ACTION;
			room::Action action;
		};

		struct RoomResultMessage {
			MessageType type = MT_ROOM_RESULT;
			room::Result result;
			// Echoes the client action so a retry can retire its pending command.
			// Zero preserves the legacy fixture shape.
			std::uint64_t actionId = 0;
		};

		struct RoomEventMessage {
			MessageType type = MT_ROOM_EVENT;
			room::Event event;
		};

		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(ConnectionID, host, user);
		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(LobbyID, host, key);

		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(MemberData, connId, name, ip, port, flags, roomMember, authenticatedEndpoint, incarnation, latency);
		// Read with defaults so a LobbyData from a peer built before a field
		// was added (e.g. trainingMode) deserializes with that field's default
		// instead of throwing on the missing key.
		inline void to_json(nlohmann::json& j, const LobbyData& value) {
			j = nlohmann::json{{"id", value.id}, {"editionSelect", value.editionSelect}, {"roundCount", value.roundCount},
				{"roundTime", value.roundTime}, {"trainingMode", value.trainingMode}, {"members", value.members}};
			// Only for a rule other than the default, so a game that defines none (SF4, SFV) sends what it always sent.
			if (value.gameRule != 0) j["gameRule"] = value.gameRule;
			// Only Tag, likewise: a game that plays no pairs sends what it always sent.
			if (value.pairPlay != room::PairPlay::Scramble) j["pairPlay"] = static_cast<int>(value.pairPlay);
		}
		inline void from_json(const nlohmann::json& j, LobbyData& value) {
			const LobbyData defaults;
			value.id = j.value("id", defaults.id);
			value.editionSelect = j.value("editionSelect", defaults.editionSelect);
			value.roundCount = j.value("roundCount", defaults.roundCount);
			value.roundTime = j.value("roundTime", defaults.roundTime);
			value.trainingMode = j.value("trainingMode", defaults.trainingMode);
			value.members = j.value("members", defaults.members);
			value.gameRule = j.value("gameRule", defaults.gameRule);
			const long long pairPlay = j.value("pairPlay", static_cast<long long>(defaults.pairPlay));
			if (!room::ValidPairPlay(pairPlay)) throw std::invalid_argument("lobby pair play");
			value.pairPlay = static_cast<room::PairPlay>(pairPlay);
		}
		// A match input delay as the sender wrote it: the generic reader narrows a number to eight bits first,
		// which would turn 257 into 1.
		inline std::uint8_t ReadMatchDelay(const nlohmann::json& item) {
			if (!item.is_number_integer()) throw std::invalid_argument("match input delay");
			const bool inRange = item.is_number_unsigned()
				? item.get<std::uint64_t>() <= static_cast<std::uint64_t>(InputDelayWireCeiling)
				: item.get<std::int64_t>() >= 0 && item.get<std::int64_t>() <= InputDelayWireCeiling;
			if (!inRange) throw std::out_of_range("match input delay");
			return static_cast<std::uint8_t>(item.get<std::int64_t>());
		}
		inline void to_json(nlohmann::json& j, const PartnerSeat& value) {
			j = nlohmann::json{{"chara", value.chara}, {"inputDelay", value.inputDelay}};
			if (!value.seatPayload.empty()) j["seatPayload"] = value.seatPayload;
		}
		inline void from_json(const nlohmann::json& j, PartnerSeat& value) {
			PartnerSeat parsed;
			j.at("chara").get_to(parsed.chara);
			parsed.inputDelay = ReadMatchDelay(j.at("inputDelay"));
			const auto payload = j.find("seatPayload");
			if (payload != j.end()) payload->get_to(parsed.seatPayload);
			value = parsed;
		}
		inline void to_json(nlohmann::json& j, const MatchData& value) {
			j = nlohmann::json{{"readyMessageNum", value.readyMessageNum}, {"chara", value.chara}, {"stageID", value.stageID},
				{"rngSeed", value.rngSeed}, {"inputDelay", value.inputDelay}, {"lowerInputLag", value.lowerInputLag}};
			// Only where a seat carries one, so a game whose seats carry none sends what it always sent.
			if (!value.seatPayload[0].empty() || !value.seatPayload[1].empty()) j["seatPayload"] = value.seatPayload;
			// Only a table of pairs' match has partners.
			if (!value.partners.empty()) j["partners"] = value.partners;
		}
		// Written by hand so the delays are checked as the sender wrote them: the
		// generic reader narrows a number to eight bits first, which would turn
		// [257, 2] into [1, 2]. A missing field keeps its default, as for the others.
		inline void from_json(const nlohmann::json& j, MatchData& value) {
			const MatchData defaults;
			value.readyMessageNum = j.value("readyMessageNum", defaults.readyMessageNum);
			value.chara = j.value("chara", defaults.chara);
			value.stageID = j.value("stageID", defaults.stageID);
			value.rngSeed = j.value("rngSeed", defaults.rngSeed);
			value.lowerInputLag = j.value("lowerInputLag", defaults.lowerInputLag);
			value.seatPayload = defaults.seatPayload;
			const auto payload = j.find("seatPayload");
			if (payload != j.end()) {
				if (!payload->is_array() || payload->size() != 2)
					throw nlohmann::json::out_of_range::create(406, "A match carries one seat payload a seat", &*payload);
				for (std::size_t seat = 0; seat < 2; ++seat) payload->at(seat).get_to(value.seatPayload[seat]);
			}
			value.partners.clear();
			const auto partners = j.find("partners");
			if (partners != j.end()) {
				if (!partners->is_array() || partners->empty() || partners->size() > 2)
					throw nlohmann::json::out_of_range::create(406, "A team match carries one or two partners", &*partners);
				value.partners.resize(partners->size());
				for (std::size_t side = 0; side < value.partners.size(); ++side) partners->at(side).get_to(value.partners[side]);
			}
			value.inputDelay = defaults.inputDelay;
			const auto delay = j.find("inputDelay");
			if (delay == j.end()) return;
			if (!delay->is_array() || delay->size() != 2) throw std::invalid_argument("match input delay");
			for (std::size_t seat = 0; seat < 2; ++seat) value.inputDelay[seat] = ReadMatchDelay(delay->at(seat));
		}

		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(SessionHelloMsg, type, cid, authenticatedEndpoint, incarnation, admission);
		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(SessionHelloResp, type, cid, roomMember, authenticatedEndpoint, incarnation);
		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(SessionDataUpdate, type, lobbyData, matchData, matchGeneration, authorityTerm, authorityRevision);
		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(SessionJoinReject, type, result);
		// Written by hand so that a player who shows no profile or country sends no key for it.
		inline void to_json(nlohmann::json& j, const SessionJoinRequest& value) {
			j = nlohmann::json{{"type", value.type}, {"sidecarHash", value.sidecarHash}, {"username", value.username}, {"port", value.port},
				{"customRooms", value.customRooms}, {"roomProtocol", value.roomProtocol}, {"mainFighter", value.mainFighter},
				{"link", value.link}, {"nat", value.nat}, {"roomChatDelta", value.roomChatDelta}};
			if (!value.steamId.empty()) j["steamId"] = value.steamId;
			if (!value.country.empty()) j["country"] = value.country;
			if (!value.area.empty()) j["area"] = value.area;
			if (value.observer) j["observer"] = true;
			if (!value.missingStages.empty()) j["missingStages"] = value.missingStages;
			if (value.latency.Valid()) j["latency"] = value.latency;
		}
		inline void from_json(const nlohmann::json& j, SessionJoinRequest& value) {
			const SessionJoinRequest defaults{};
			value.type = j.value("type", defaults.type);
			value.sidecarHash = j.value("sidecarHash", defaults.sidecarHash);
			value.username = j.value("username", defaults.username);
			value.port = j.value("port", defaults.port);
			value.customRooms = j.value("customRooms", defaults.customRooms);
			value.roomProtocol = j.value("roomProtocol", defaults.roomProtocol);
			value.mainFighter = j.value("mainFighter", defaults.mainFighter);
			value.link = j.value("link", defaults.link);
			value.nat = j.value("nat", defaults.nat);
			value.roomChatDelta = j.value("roomChatDelta", defaults.roomChatDelta);
			// Not a string, or not a SteamId: no profile, the join itself is unaffected.
			const auto steam = j.find("steamId");
			value.steamId.clear();
			if (steam != j.end() && steam->is_string() && SteamId::Parsed(steam->get<std::string>()).Present()) value.steamId = steam->get<std::string>();
			// Likewise a country the table lacks.
			const auto country = j.find("country");
			value.country.clear();
			if (country != j.end() && country->is_string() && CountryCode::Parsed(country->get<std::string>()).Present()) value.country = country->get<std::string>();
			// And an area it does not know.
			const auto area = j.find("area");
			value.area.clear();
			if (area != j.end() && area->is_string() && AreaFromCode(area->get<std::string>()) != Area::None) value.area = area->get<std::string>();
			// Anything but a true is a plain join.
			const auto observer = j.find("observer");
			value.observer = observer != j.end() && observer->is_boolean() && observer->get<bool>();
			// Not a list of this build's stages: none missing, the join itself is unaffected.
			const auto missing = j.find("missingStages");
			value.missingStages = missing != j.end() ? room::MissingStagesFrom(*missing) : std::vector<std::int64_t>();
			// A malformed route is no route; the join itself is unaffected.
			const auto latency = j.find("latency");
			value.latency = {};
			if (latency != j.end()) latency->get_to(value.latency);
		}

		// Written by hand so that a sender whose seat carries no payload sends no key for it.
		inline void to_json(nlohmann::json& j, const PreBattleSetChara& value) {
			j = nlohmann::json{{"type", value.type}, {"chara", value.chara}};
			if (!value.seatPayload.empty()) j["seatPayload"] = value.seatPayload;
		}
		inline void from_json(const nlohmann::json& j, PreBattleSetChara& value) {
			PreBattleSetChara parsed;
			j.at("type").get_to(parsed.type);
			j.at("chara").get_to(parsed.chara);
			const auto payload = j.find("seatPayload");
			if (payload != j.end()) payload->get_to(parsed.seatPayload);
			value = parsed;
		}
		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(PreBattleSetEnv, type, rngSeed);
		inline void to_json(nlohmann::json& j, const PreBattleSetStage& value) {
			j = nlohmann::json{{"type", value.type}, {"stageID", value.stageID}};
		}
		inline void from_json(const nlohmann::json& j, PreBattleSetStage& value) {
			PreBattleSetStage parsed;
			j.at("type").get_to(parsed.type);
			parsed.stageID = selection::ReadStage(j.at("stageID"));
			value = parsed;
		}
		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(PunchReady, type);
		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(PunchGo, type);
		inline void to_json(nlohmann::json& value, const RoomSnapshotMessage& message) {
			value = {{"type", message.type}, {"snapshot", message.snapshot}};
			if (message.chatUnchanged) { value["snapshot"].erase("chat"); value["snapshot"]["chat_unchanged"] = true; }
		}
		inline void from_json(const nlohmann::json& value, RoomSnapshotMessage& message) {
			value.at("type").get_to(message.type);
			const auto& snapshot = value.at("snapshot");
			message.chatUnchanged = snapshot.is_object() && snapshot.value("chat_unchanged", false);
			if (!message.chatUnchanged) { snapshot.get_to(message.snapshot); return; }
			auto withoutChat = snapshot;
			withoutChat["chat"] = nlohmann::json::array();
			withoutChat.get_to(message.snapshot);
		}
		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(RoomActionMessage, type, action);
		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(RoomResultMessage, type, result, actionId);
		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(RoomEventMessage, type, event);

		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(StateSnapshot::CharaStateSnapshot, status, rootPos, side, vit, vitmax, revenge, revengemax, recoverable, recoverablemax, super, supermax, sctimeamt, sctimemax, uctime, uctimemax, damage, combodamage);
		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(StateSnapshot, frameIdx, chara);
		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(BattleSnapshot, type, snapshot);
		// WITH_DEFAULT so fields added later deserialize with defaults
		// instead of throwing when talking to an older same-hash dev build.
		// Written by hand so `parts` goes out only when there are some, and
		// comes in checked: at most MaxParts 32-bit sums, else
		// std::out_of_range. A missing field keeps its default (an older
		// same-hash dev build), as WITH_DEFAULT reads it.
		inline void to_json(nlohmann::json& j, const BattleHashV2& value) {
			j = nlohmann::json{{"type", value.type}, {"frameIdx", value.frameIdx}, {"overall", value.overall}, {"flow", value.flow},
				{"chara0", value.chara0}, {"chara1", value.chara1}, {"fromPlayer", value.fromPlayer}};
			if (!value.parts.empty()) j["parts"] = value.parts;
		}
		inline void from_json(const nlohmann::json& j, BattleHashV2& value) {
			const BattleHashV2 defaults;
			BattleHashV2 parsed;
			parsed.type = j.value("type", defaults.type);
			parsed.frameIdx = j.value("frameIdx", defaults.frameIdx);
			parsed.overall = j.value("overall", defaults.overall);
			parsed.flow = j.value("flow", defaults.flow);
			parsed.chara0 = j.value("chara0", defaults.chara0);
			parsed.chara1 = j.value("chara1", defaults.chara1);
			parsed.fromPlayer = j.value("fromPlayer", defaults.fromPlayer);
			if (const auto parts = j.find("parts"); parts != j.end()) {
				if (!parts->is_array() || parts->size() > BattleHashV2::MaxParts) throw std::out_of_range("battle hash parts");
				for (const nlohmann::json& part : *parts) {
					if (!part.is_number_unsigned() || part.get<std::uint64_t>() > UINT32_MAX) throw std::out_of_range("battle hash part");
					parsed.parts.push_back(part.get<std::uint32_t>());
				}
			}
			value = std::move(parsed);
		}
		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(BattleLoaded, type);
		NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(BattleSynced, type);
	}
}
