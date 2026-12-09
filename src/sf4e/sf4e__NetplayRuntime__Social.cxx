// Friends (docs/design/FRIENDS.md, "Client"): the player's friend list on the
// bridge. The helper's friends_sync and friends_act go on the tournament
// channel and are answered by request id, like levels; netplay::friends::
// Requests decides what each answer does and when the next sync is due, and
// the interface reads the result from the published view (FriendsStatus).
//
// This file builds what friends are told of the player (the presence each
// sync carries), carries out the interface's commands, and goes to a friend:
// a public room by the ticket the Public rooms list's Join asks for, with a
// Watch of the friend's table once in; a private room's invitation through
// the Discord join's own path (discord::PendingInvite), which asks first when
// the player is busy. A friend's private room that friends may join goes the
// same way once the bridge has handed out its invitation, which it does only
// for the one Join press that asked (the `join` action, TakeJoining): the
// invitation is used for that press and kept nowhere else. netplay::friends::
// Visit holds the waiting.
#include "sf4e__NetplayRuntime.hxx"
#include "../common/HexText.hxx"
#include "../common/ProductIdentity.hxx"
#include "../netplay/AccountFacts.hxx"
#include "../netplay/FriendWire.hxx"
#include "../session/SocialAnswers.hxx"
#include "../platform/UiPreferencesStore.hxx"
#include "../ui/PublicRoomsPanel.hxx"

#include <algorithm>
#include <ctime>
#include <functional>
#include <optional>
#include <type_traits>
#include <variant>

namespace sf4e { namespace NetplayFacade {
namespace {
namespace friends = netplay::friends;
using nlohmann::json;

std::string CurrentId() { return runtime->room ? runtime->room->Identity().emberId : std::string(); }

const room::Snapshot& CurrentRoom() {
	static const room::Snapshot none;
	return runtime->attached && RuntimeSession::netplay ? RuntimeSession::netplay->client.GetRoomSnapshot() : none;
}

// What the player is doing now as friends are told, and the room that can be
// offered them. The description is discord::Describe's, made from the inputs
// Discord's presence has (internal::PresenceInputOf), with friends' own
// `shown`: whatever the Discord settings say, and with the room's invitation.
// A public room's invitation would admit nobody, and a match's room is never
// offered.
struct Presented {
	friends::Report report;
	friends::Offer offer;
	// When the invitation offered runs out (unix seconds), 0 when none is.
	std::uint64_t expires = 0;
};

constexpr PresenceShown FriendsShown{true, true};

Presented Present(const netplay::Snapshot& control, bool atMainMenu) {
	const auto& current = CurrentRoom();
	const auto input = internal::PresenceInputOf(control, current, atMainMenu, FriendsShown);
	friends::RoomIdentity identity;
	identity.isPublic = runtime->room && current.serverOwned;
	if (identity.isPublic) identity.publicId = HexLower(runtime->room->RoomId());
	const auto described = discord::Describe(input);
	Presented presented{friends::ReportOf(described, current, identity), friends::OfferOf(described, identity), 0};
	if (presented.offer.kind == friends::Offer::Kind::PrivateRoom) presented.expires = input.expires;
	return presented;
}

Presented Present() { return Present(runtime->controller.GetSnapshot(), AtMainMenu()); }

// Friends' presence for this tick: described again only when what it is made from moved (the key Discord's presence
// keeps), so an idle tick costs the key and nothing else. Its revision moves only when what friends are told does.
void ReadPresence(std::uint64_t nowSeconds) {
	const auto control = runtime->controller.GetSnapshot();
	const bool atMainMenu = AtMainMenu();
	auto& cached = runtime->friendsPresence;
	const auto key = internal::PresenceKeyOf(control, CurrentRoom(), atMainMenu, FriendsShown);
	if (cached.valid && key == cached.key && !(cached.refreshAt && nowSeconds >= cached.refreshAt)) return;
	const auto presented = Present(control, atMainMenu);
	if (!cached.valid || presented.report != cached.report) ++cached.revision;
	cached.valid = true;
	cached.key = key;
	cached.report = presented.report;
	cached.offer = presented.offer;
	cached.refreshAt = presented.expires;
}

// The game's own bridge, for a friends command that named `named`: that bridge itself where friends live on the game's
// bridge, else the one levels are read from (the friends command names the account bridge).
std::string GameBridgeFor(const std::string& named) { return ember::SeparateAccount() ? runtime->levels.Bridge() : named; }

// The friends' bridge lists this game's public rooms: it is the game's own.
bool PublicRoomsListed() { return !ember::SeparateAccount(); }

// What friends see of the player: the name and flag the board lists, and the main fighter where friends live on the
// game's own bridge (friends::ListingFor).
friends::Listing OwnListing() {
	const auto& preferences = runtime->preferences;
	friends::Listing listing;
	listing.name = netplay::rankings::ListingName(preferences.displayName);
	listing.country = ShownCountry(preferences.country, runtime->automaticCountry).ToString();
	listing.main = preferences.mainFighter;
	return friends::ListingFor(listing, internal::RuntimeBridges(runtime->levels.Bridge()).Together(netplay::Ask::FriendsSync, netplay::Ask::OwnCard));
}

// The words for a code the helper or the bridge refused with, in the player's language. Also the codes this runtime
// refuses an action with itself (nothing_to_offer); the bridge's own are those of its `refuse`.
const char* RefusalKey(const std::string& code) {
	static const std::pair<const char*, const char*> table[] = {
		{"unknown_code", "friends.unknown_code"}, {"friends_full", "friends.full"}, {"blocks_full", "friends.blocks_full"},
		{"request_limit", "friends.request_limit"}, {"card_expired", "friends.card_expired"}, {"own_card", "friends.own_card"},
		{"code_too_soon", "friends.code_too_soon"}, {"invite_unavailable", "friends.invite_unavailable"},
		{"no_discord_account", "friends.no_account"}, {"friends_unavailable", "friends.unavailable"},
		// A state, not an error (Requests::Off), but a refusal that reaches the words says so.
		{"friends_off", "friends.off"}, {"nothing_to_offer", "friends.nothing_to_offer"},
		// A private room that can no longer be joined: hidden, full, locked, gone, or the friend no longer shows it.
		{"join_unavailable", "friends.join_unavailable"},
	};
	for (const auto& entry : table) if (code == entry.first) return entry.second;
	// This runtime's own: another action already waits, or the one asked was dropped (friends::Requests).
	if (code == friends::Requests::BusyCode) return "friends.busy";
	return "friends.failed";
}

// An action as the log names it: what kind it is, never whom or which row (the log goes with reports).
const char* ActionName(const commands::FriendAction& action) {
	return std::visit([](const auto& command) { return std::decay_t<decltype(command)>::LogName; }, action);
}

// What an action that went through made of the room member it named, by the card token their ticket carried: Add
// friend is a request sent, or a friendship when they had asked first (the interface saw Accept request), and Block
// a block. Empty for an action that names no member.
struct MemberChange {
	std::string card;
	netplay::levels::Relation relation = netplay::levels::Relation::None;
};
MemberChange ChangeOf(const commands::FriendAction& action) {
	using netplay::levels::Relation;
	if (const auto* request = std::get_if<commands::FriendRequest>(&action)) return {request->card, request->mutual ? Relation::Friend : Relation::Sent};
	if (const auto* block = std::get_if<commands::FriendBlock>(&action)) return {block->card, Relation::Blocked};
	return {};
}

// Requests and invites a state holds that the one before it did not, said once each in the log, by count: as
// arrived, or as waiting when the state before it was no list (the first read).
void NoteArrivals(const friends::State& before, const friends::State& after) {
	if (after.kind != friends::State::Kind::Listed) return;
	const bool listed = before.kind == friends::State::Kind::Listed;
	const auto fresh = [&](const auto& was, const auto& now) {
		std::size_t count = 0;
		for (const auto& item : now)
			if (!listed || std::none_of(was.begin(), was.end(), [&](const auto& old) { return old.id == item.id; })) ++count;
		return count;
	};
	const char* how = listed ? "arrived" : "waiting";
	if (const auto requests = fresh(before.incoming, after.incoming)) spdlog::info("Friends: {} friend request(s) {}", requests, how);
	if (const auto invites = fresh(before.invites, after.invites)) spdlog::info("Friends: {} invite(s) {}", invites, how);
}

// Why a Join, a Watch or an invite leads nowhere.
const char* DestinationKey(friends::Destination::Refusal refusal, bool invite) {
	using Refusal = friends::Destination::Refusal;
	switch (refusal) {
	case Refusal::Gone: return invite ? "friends.invite_gone" : "friends.cannot_join";
	case Refusal::PrivateRoom: return "friends.private_invite_only";
	case Refusal::NotFighting: return "friends.cannot_watch";
	// The friend is in another game: no room of theirs is joined from this one. Or in a public room of this game that
	// the friends' bridge does not list: an invite from them still leads there.
	case Refusal::OtherGame: case Refusal::RoomElsewhere: return "friends.join_unavailable";
	default: return "friends.cannot_join";
	}
}

// What a flight is, for its answer: a sync, or an action of the kind named, with what it made of a room member. A join
// also remembers whose room it asked for and the room generation the press was made in, which its answer must still match.
struct Flight {
	const char* action = nullptr;
	MemberChange change;
	std::string joinFriend;
	std::uint64_t joinGeneration = 0;
};

// An answer read: the state it brought, or why there is none (the helper's or the bridge's code, or
// "bridge_invalid_response" for a state that does not read). A state from an account bridge apart from the game's keeps
// who each friend is, not another game's levels (netplay/AccountFacts.hxx).
struct AnswerRead {
	std::string failure;
	std::optional<friends::State> state;
};
AnswerRead ReadAnswer(const session::TournamentAnswer& answer) {
	if (!answer.ok) return {netplay::BridgeFlights::Reason(answer), std::nullopt};
	friends::State state;
	if (!session::DecodeFriendsState(answer.data, state)) return {"bridge_invalid_response", std::nullopt};
	if (!internal::RuntimeBridges(runtime->levels.Bridge()).OfGame(netplay::Ask::FriendsSync)) return {{}, netplay::AccountState(std::move(state))};
	return {{}, std::move(state)};
}

// The log's line for how a flight ended.
void LogFlight(const Flight& flight, const session::TournamentAnswer& answer, const std::string& failure) {
	if (!flight.action) { if (!failure.empty()) spdlog::info("Friends: sync refused code={}", failure); return; }
	// A refusal of the runtime's own, with no request id: never handed to the helper, or no answer in time.
	const bool local = !answer.requestId;
	if (failure.empty()) spdlog::info("Friends: {} answered ok", flight.action);
	else if (local && failure == netplay::BridgeFlights::HelperUnavailable) spdlog::info("Friends: {} not sent: the helper could not take it", flight.action);
	else if (local && failure == netplay::BridgeFlights::Unavailable) spdlog::info("Friends: {} given up: no answer in {} s", flight.action, netplay::BridgeFlights::GiveUpMs / 1000);
	else spdlog::info("Friends: {} refused code={}", flight.action, failure);
}

// An action that went through (or found friends off) changes how room members' cards stand with the player: every
// card is looked up again, and the member it named shows what it made of them at once.
void RelateCards(const Flight& flight, const std::string& failure) {
	if (!flight.action || (!failure.empty() && failure != friends::Requests::Off)) return;
	runtime->cards.Refresh();
	runtime->friendCards.Refresh();
	if (failure.empty() && !flight.change.card.empty()) runtime->cards.Relate(flight.change.card, flight.change.relation);
	// The profile open, if any, stands with the player the same way.
	internal::NoteProfileAction(failure.empty() ? flight.change.card : std::string(), flight.change.relation);
}

void GoToFriend(const std::string& bridge, const friends::Destination& where, bool watch, std::uint64_t generation, discord::InviteOrigin origin);

// A private room's invitation arrived, for the press that asked for it: taken through the same path as an invite
// received (GoToFriend), and only while it is for the friend asked about and the room the press was made in is still the
// room the player is in. The invitation is never copied into the state, a log line or the interface.
void TakeJoining(const Flight& flight, const session::TournamentAnswer& answer) {
	friends::Joining joining;
	if (!session::DecodeJoining(answer.data, joining) || joining.friendId != flight.joinFriend) {
		spdlog::info("Friends: join private answered without an invitation for that friend");
		runtime->error = loc::T("friends.join_unavailable");
		return;
	}
	if (runtime->controller.GetSnapshot().generation.room != flight.joinGeneration) {
		spdlog::info("Friends: join private dropped: the room changed since the press");
		return;
	}
	friends::Destination where;
	where.kind = friends::Destination::Kind::PrivateInvite;
	where.secret = std::move(joining.secret);
	if (const auto* entry = runtime->friends.Published().value->FindFriend(flight.joinFriend)) where.name = entry->name;
	GoToFriend(runtime->friends.Bridge(), where, false, flight.joinGeneration, discord::InviteOrigin::OwnJoin);
}

// A sync's or an action's answer, for the flight it began (netplay::friends::Requests::Finish): logged, its effect on
// the cards, then the state, and the requests and invites it brought.
void TakeAnswer(std::uint64_t token, const Flight& flight, const session::TournamentAnswer& answer) {
	auto& requests = runtime->friends;
	// Only the flight in flight is answered: one a change of service or Ember ID retired was refused as it was dropped.
	if (!requests.Awaiting(token)) return;
	auto answered = ReadAnswer(answer);
	LogFlight(flight, answer, answered.failure);
	RelateCards(flight, answered.failure);
	const auto before = requests.Published().value;
	requests.Finish(token, answered.failure, answered.state, GetTickCount64());
	if (answered.state && before) NoteArrivals(*before, *answered.state);
	// The answer to a join also carries the room's invitation, which is no part of the state.
	if (!flight.joinFriend.empty() && answered.failure.empty()) TakeJoining(flight, answer);
}

// Hands `request` to the helper as the sync (`flight.action` null) or the action in flight.
void Send(const json& request, Flight flight, bool helperReady, std::uint64_t nowMs) {
	auto& requests = runtime->friends;
	const auto token = flight.action ? requests.BeginAction() : requests.BeginSync(nowMs);
	internal::SendFlight(request, helperReady, [token, flight = std::move(flight)](const session::TournamentAnswer& answer) { TakeAnswer(token, flight, answer); });
}

void SendAction(const commands::FriendAction& action, bool helperReady) {
	// The room offered is judged as the invite goes, not as the press was made.
	const bool invite = std::holds_alternative<commands::FriendInvite>(action);
	const auto request = friends::ActionRequest(action, invite ? Present().offer : friends::Offer());
	// Refused like an answer would be, so it is counted and the panel never reports it done.
	if (request.is_null()) {
		spdlog::info("Friends: {} refused before sending code=nothing_to_offer", ActionName(action));
		runtime->friends.Refuse("nothing_to_offer");
		return;
	}
	if (std::holds_alternative<commands::FriendTurnOn>(action)) runtime->friends.TurningOn();
	spdlog::info("Friends: {} sent{}", ActionName(action), helperReady ? "" : " while the helper is not ready");
	Flight flight{ActionName(action), ChangeOf(action)};
	if (const auto* join = std::get_if<commands::FriendAskJoin>(&action)) {
		flight.joinFriend = join->friendId;
		flight.joinGeneration = join->generation.room;
	}
	Send(request, std::move(flight), helperReady, GetTickCount64());
}

// The service and Ember ID friends are for (Requests::Scope); a change that dropped the action in flight or held
// (refused as Requests::Dropped) says so in the log.
void ScopeFriends(const std::string& bridge, const std::string& emberId) {
	if (runtime->friends.Scope(bridge, emberId)) spdlog::info("Friends: an action dropped: scope changed");
}

// A Join, a Watch or an invite: a private room's invitation goes the way a Discord one does (kept with where it came from, `origin`), a public room's by a visit.
void GoToFriend(const std::string& bridge, const friends::Destination& where, bool watch, std::uint64_t generation, discord::InviteOrigin origin) {
	const bool busy = BusyForInvitation(runtime->controller.GetSnapshot());
	if (where.kind == friends::Destination::Kind::PrivateInvite) {
		runtime->friendVisit.Cancel();
		std::string party;
		std::uint64_t expires = 0;
		if (!discord::TicketMetadata(where.secret, party, expires)) { runtime->error = loc::T("discord.invitation_invalid"); return; }
		runtime->discordInvite.OfferFromFriend(where.secret, party, expires, generation, busy, origin);
		spdlog::info("Friends: invitation {}", busy ? "waits for an answer" : "pending");
		return;
	}
	runtime->discordInvite.Cancel();
	// The room's ticket is the game bridge's to give, wherever friends live.
	runtime->friendVisit.Start(internal::RuntimeBridges(GameBridgeFor(bridge)).Of(netplay::Ask::RoomTicket), where, generation, busy, GetTickCount64());
	spdlog::info("Friends: {} a public room, {}", watch ? "watching at" : "joining", busy ? "asking first" : "free to go");
}

// Where a Join, a Watch or a taken invite leads, or why nowhere; false when nowhere.
bool Resolve(const friends::Destination& where, bool invite) {
	if (where.Any()) return true;
	runtime->error = loc::T(DestinationKey(where.refusal, invite));
	return false;
}

// The player's answer to the question a visit asks, as the Discord one's is taken.
void AnswerVisit(const commands::FriendAnswerVisit& command) {
	auto& visit = runtime->friendVisit;
	if (!visit.Active() || command.revision != visit.Revision()) return;
	if (!command.switchRoom) { visit.Cancel(); return; }
	if (AtMainMenu() && CurrentGates().discordCanSwitch && !Game().battle.Live() &&
		visit.Confirm(command.generation.room, command.revision, GetTickCount64()))
		runtime->offlineRequested = false;
}

// The room ticket answered, for the visit it was asked for: join with it, or say why not. The ticket is asked
// for, decoded and refused as a public room's Join has it (PublicRooms.cxx), so its words are those.
void TakeTicket(std::uint64_t revision, const std::string& failure, std::optional<netplay::publicrooms::Admission> admission) {
	auto& visit = runtime->friendVisit;
	if (!visit.Ticketing(revision)) return;
	const auto now = GetTickCount64();
	if (admission) {
		commands::JoinRoom join;
		join.generation = runtime->controller.GetSnapshot().generation;
		join.invitation = admission->invitation;
		join.publicTicket = admission->ticket;
		if (SubmitRuntimeCommand(std::move(join))) { visit.Admitted(true, now); return; }
	}
	spdlog::info("Friends: room ticket not taken: {}", failure.empty() ? std::string("queue_failed") : failure);
	runtime->error = failure.empty() ? loc::T("error.queue_failed") : ui::PublicRoomsPanel::FailureText(failure);
	visit.Admitted(false, now);
}

// Whether the room this PC is in takes an action now: joined, healthy, writable.
bool RoomTakesActions(bool helperReady, const netplay::Snapshot& state, const room::Snapshot& current) {
	return helperReady && state.room == netplay::RoomState::Joined && state.control == netplay::Health::Healthy &&
		state.recovery == netplay::Recovery::None && (!state.coordinated || state.authorityWritable) && !current.closed &&
		current.roomEpoch && room::FindMember(current, current.localMember);
}

// The visit to a friend's public room: leave what the player said to leave, ask for the ticket, watch once in.
void TickVisit(bool helperReady, std::uint64_t nowMs) {
	auto& visit = runtime->friendVisit;
	if (!visit.Active()) return;
	// A Discord invitation that came meanwhile is the player's latest.
	if (runtime->discordInvite.Active()) { visit.Cancel(); return; }
	const auto control = runtime->controller.GetSnapshot();
	const auto& current = CurrentRoom();
	const auto gates = CurrentGates();
	friends::Surroundings here;
	here.nowMs = nowMs;
	here.generation = control.generation.room;
	here.safeMenu = AtMainMenu() && gates.discordCanSwitch && !Game().battle.Live();
	here.idle = control.room == netplay::RoomState::Idle;
	here.canJoin = gates.canOpenRoom;
	if (runtime->room && current.serverOwned && control.room == netplay::RoomState::Joined) {
		here.roomId = HexLower(runtime->room->RoomId());
		here.canAct = RoomTakesActions(helperReady, control, current);
	}
	switch (visit.Tick(here)) {
	case friends::Visit::Step::Leave:
		// Another room replaces the one being watched, as Leave does.
		runtime->watch.Stop();
		SubmitRuntimeCommand(commands::LeaveRoom{control.generation, commands::CloseCause::FriendVisit});
		visit.LeaveQueued();
		break;
	case friends::Visit::Step::Ticket:
		internal::RequestTicket(visit.Bridge(), visit.RoomId(), helperReady,
			[revision = visit.Revision()](const std::string& failure, std::optional<netplay::publicrooms::Admission> admission) {
				TakeTicket(revision, failure, std::move(admission));
			});
		break;
	case friends::Visit::Step::Watch: {
		const auto table = static_cast<std::size_t>(visit.WatchTable());
		room::Action action;
		action.kind = room::ActionKind::Watch;
		action.protocolVersion = room::ProtocolVersion;
		action.roomEpoch = current.roomEpoch;
		action.revision = current.revision;
		action.table = static_cast<std::uint8_t>(table);
		action.tableRevision = current.tables[table].revision;
		std::uint64_t actionId = 0;
		const bool sent = RuntimeSession::netplay && RuntimeSession::netplay->client.SendRoomAction(action, &actionId) == session::SendResult::Queued;
		spdlog::info("Friends: watch of table {} {}", table, sent ? "sent" : "not sent");
		if (!sent) runtime->error = loc::T("friends.cannot_watch");
		break;
	}
	case friends::Visit::Step::Ended:
		spdlog::info("Friends: visit ended without arriving");
		runtime->error = loc::T("friends.cannot_join");
		break;
	case friends::Visit::Step::EndedInRoom:
		// In the room already: the words of a room that could not be joined would be untrue.
		spdlog::info("Friends: visit ended in the room without a seat to watch from");
		runtime->error = loc::T("friends.visit_in_room");
		break;
	case friends::Visit::Step::None:
		break;
	}
}
}

namespace internal {
void DispatchFriends(const commands::FriendsVisit& command) {
	if (command.bridge.empty() || CurrentId().empty()) return;
	ScopeFriends(command.bridge, CurrentId());
	runtime->friends.Visit(GetTickCount64());
}

void DispatchFriends(const commands::FriendsLeave& command) {
	if (command.bridge.empty() || CurrentId().empty()) return;
	ScopeFriends(command.bridge, CurrentId());
	runtime->friends.Leave();
}

// One of the bridge's actions: sent now, or held for the sync or action in flight. Every way it ends is counted as
// an answer or a refusal, so the interface that asked always hears of it.
void DispatchFriends(commands::FriendAction action, bool helperReady) {
	const auto& bridge = commands::BridgeOf(action);
	const char* name = ActionName(action);
	auto& requests = runtime->friends;
	if (bridge.empty()) {
		spdlog::info("Friends: {} refused before sending code=no_service", name);
		requests.Refuse(netplay::BridgeFlights::Unavailable);
		return;
	}
	// No Ember ID to act as: refused, as an answer would be, so the panel is told.
	if (CurrentId().empty()) {
		spdlog::info("Friends: {} refused before sending code=no_ember_id", name);
		requests.Refuse(netplay::BridgeFlights::Unavailable);
		return;
	}
	ScopeFriends(bridge, CurrentId());
	if (requests.MayAct()) SendAction(action, helperReady);
	else if (requests.Hold(std::move(action))) spdlog::info("Friends: {} held behind the request in flight", name);
	else {
		// Another action already waits: this one is refused, not lost.
		spdlog::info("Friends: {} refused before sending code={}", name, friends::Requests::BusyCode);
		requests.Refuse(friends::Requests::BusyCode);
	}
}

namespace {
// Made for the room the player saw: not for the one they are in by now.
bool Pressed(const netplay::Generation& pressed) { return runtime->controller.GetSnapshot().generation == pressed; }
}

void DispatchFriends(const commands::FriendJoin& command, bool helperReady) {
	if (command.bridge.empty() || CurrentId().empty() || !Pressed(command.generation)) return;
	ScopeFriends(command.bridge, CurrentId());
	const auto where = friends::ToFriend(*runtime->friends.Published().value, command.friendId, false, PublicRoomsListed());
	if (!Resolve(where, false)) return;
	// A private room that friends may join has no invitation yet: the bridge hands it out for this press, and the
	// answer goes where a taken invite goes (TakeJoining). One action is in flight at a time, so a second press
	// meanwhile is held or refused as any action is.
	if (where.kind == friends::Destination::Kind::PrivateOffer) {
		DispatchFriends(commands::FriendAction(commands::FriendAskJoin{command.generation, command.bridge, command.friendId}), helperReady);
		return;
	}
	GoToFriend(command.bridge, where, false, command.generation.room, discord::InviteOrigin::OwnJoin);
}

void DispatchFriends(const commands::FriendWatch& command) {
	if (command.bridge.empty() || CurrentId().empty() || !Pressed(command.generation)) return;
	ScopeFriends(command.bridge, CurrentId());
	const auto where = friends::ToFriend(*runtime->friends.Published().value, command.friendId, true, PublicRoomsListed());
	if (Resolve(where, false)) GoToFriend(command.bridge, where, true, command.generation.room, discord::InviteOrigin::OwnJoin);
}

void DispatchFriends(const commands::FriendTakeInvite& command) {
	if (command.bridge.empty() || CurrentId().empty() || !Pressed(command.generation)) return;
	ScopeFriends(command.bridge, CurrentId());
	const auto where = friends::ToInvite(*runtime->friends.Published().value, command.invite, static_cast<std::uint64_t>(std::time(nullptr)));
	if (Resolve(where, true)) GoToFriend(command.bridge, where, false, command.generation.room, discord::InviteOrigin::Friend);
}

void DispatchFriends(const commands::FriendAnswerVisit& command) {
	if (command.bridge.empty() || CurrentId().empty() || !Pressed(command.generation)) return;
	ScopeFriends(command.bridge, CurrentId());
	AnswerVisit(command);
}


// A game this PC fought in a public room ended: the player it fought is remembered for a week (Find a player's
// Recent opponents), kept on this PC and never sent. One entry per name and visit to the room; a private room's
// players have no card token and are not kept.
void NoteOpponent(const room::Snapshot& snapshot, int table, int seat) {
	if (!runtime->room || !runtime->room->ServerOwned() || table < 0 || table >= static_cast<int>(room::TableCount) || (seat != 0 && seat != 1)) return;
	const auto& at = snapshot.tables[static_cast<std::size_t>(table)];
	const auto* opponent = room::FindMember(snapshot, room::Seat(at, seat ^ 1).member);
	if (!opponent || !opponent->card.Present()) return;
	netplay::profiles::Recent entry;
	entry.card = opponent->card.ToString();
	entry.name = opponent->name;
	entry.country = opponent->country;
	entry.fighter = opponent->fighter >= 0 ? opponent->fighter : opponent->mainFighter;
	if (!ember::ValidFighter(entry.fighter)) entry.fighter = -1;
	entry.room = snapshot.name;
	entry.at = static_cast<std::uint64_t>(std::time(nullptr));
	entry.visit = snapshot.roomEpoch;
	if (!runtime->recentOpponents.Note(entry, entry.at)) return;
	std::string error;
	if (!platform::SaveRecentOpponents(runtime->recentOpponents.Entries(), error)) spdlog::warn("Recent opponents could not be saved: {}", error);
}

void LoadRecentOpponents() {
	runtime->recentOpponents.Load(platform::LoadRecentOpponents(), static_cast<std::uint64_t>(std::time(nullptr)));
}

void TickSocial(bool helperReady, std::uint64_t nowMs) {
	auto& requests = runtime->friends;
	const auto id = CurrentId();
	// Another Ember ID's friends are not shown.
	if (!requests.Bridge().empty() && requests.EmberId() != id) ScopeFriends({}, {});
	// The service is the one the interface names with its first command; until then the one friends go to by their kind:
	// the one levels are read from, or the product's account bridge as the interface named it.
	const auto bridges = RuntimeBridges(runtime->levels.Bridge());
	const auto& fallback = bridges.Of(netplay::Ask::FriendsSync);
	if (requests.Bridge().empty() && !id.empty() && !fallback.empty()) ScopeFriends(fallback, id);
	// An account bridge the player no longer trusts (or another one) holds none of their friends from here.
	if (ember::SeparateAccount() && !requests.Bridge().empty() && requests.Bridge() != fallback) ScopeFriends(fallback, fallback.empty() ? std::string() : id);
	requests.LapseVisit(nowMs);
	ReadPresence(static_cast<std::uint64_t>(std::time(nullptr)));
	const auto& presented = runtime->friendsPresence;
	requests.NotePresence(presented.revision);
	if (auto held = requests.TakeHeld()) SendAction(*held, helperReady);
	else if (helperReady && requests.SyncDue(nowMs)) {
		// A player who appears offline offers no room: friends are told nothing of it, and no invitation leaves the PC.
		// Whether they do is the bridge's to say, so until a state has come (the first sync after a start, or after
		// the service or Ember ID changed) the sync goes without the offer as well; the next one carries it.
		const auto& published = requests.Published();
		const auto report = !published.loaded || published.value->appearOffline ? presented.report.WithoutOffer() : presented.report;
		Send(friends::SyncRequest(requests.Bridge(), Game().state.BuildId(), OwnListing(), report), Flight{}, helperReady, nowMs);
	}
	TickVisit(helperReady, nowMs);
}

void SayFriendsGoodbye() {
	auto& requests = runtime->friends;
	if (!requests.Syncing() || requests.Published().value->kind != friends::State::Kind::Listed) return;
	friends::Report leaving;
	leaving.kind = friends::Report::Kind::Offline;
	internal::SendBridgeRequest(friends::SyncRequest(requests.Bridge(), Game().state.BuildId(), OwnListing(), leaving));
}

friends::View FriendsStatus() {
	const auto& requests = runtime->friends;
	friends::View view;
	view.bridge = requests.Bridge();
	view.state = requests.Published();
	view.busy = requests.Busy();
	view.refusal = requests.Refusal();
	if (!view.refusal.empty()) view.refusalText = loc::T(RefusalKey(view.refusal));
	view.refusals = requests.Refusals();
	view.offer = runtime->friendsPresence.offer.why;
	// Only the host can open a Locked room again; the words differ for anyone else.
	if (view.offer == friends::OfferBlock::Locked) {
		const auto& current = CurrentRoom();
		if (!current.localMember || current.localMember != room::ActingHost(current)) view.offer = friends::OfferBlock::LockedForMember;
	}
	view.visiting = requests.Visiting();
	const auto& visit = runtime->friendVisit;
	view.visit.active = visit.Active();
	view.visit.confirm = visit.Confirming();
	view.visit.watch = visit.WatchTable() >= 0;
	view.visit.name = visit.Name();
	view.visit.revision = visit.Revision();
	return view;
}
} // namespace internal
} } // namespace sf4e::NetplayFacade
