#pragma once
// The seats a table plays (docs/design/PAIR_TABLES.md), numbered 0 to SeatCount - 1: 0 and 1 are the sides' leads
// (Table::p1, Table::p2), 2 and 3 a table of pairs' partners (Table::partners). Seat s plays side s % 2 and is player s
// of its match, so a match's fighters in seat order are lead 0, lead 1, partner 0, partner 1. Every rule that reads a
// table's seats as a list reads them here: a singles table has seats 0 and 1 alone and runs exactly the code it ran
// before there were pairs.
#include "RoomTypes.hxx"

#include <vector>

namespace sf4e { namespace room {

inline int SeatCount(const Table& table) { return table.teams == Teams::Pairs ? 4 : 2; }
// The side seat `seat` plays: 0 starts on the left.
inline int SideOfSeat(int seat) { return seat % 2; }
// The other seat of `seat`'s side at a table of pairs: a lead's partner, a partner's lead.
inline int PairSeatOf(int seat) { return seat < 2 ? seat + 2 : seat - 2; }

// One seat's fields where the table keeps them: what a Ready captures, and who sits there.
struct SeatRef {
	MemberId& member;
	bool& ready;
	std::uint8_t& inputDelay;
	bool& lowerLag;
};
inline SeatRef SeatAt(Table& table, int seat) {
	if (seat < 2) return {seat == 0 ? table.p1 : table.p2, table.ready[seat], table.inputDelay[seat], table.lowerLag[seat]};
	const auto side = static_cast<std::size_t>(seat - 2);
	auto& partners = table.partners;
	return {partners.member[side], partners.ready[side], partners.inputDelay[side], partners.lowerLag[side]};
}
struct SeatView {
	MemberId member;
	bool ready;
	std::uint8_t inputDelay;
	bool lowerLag;
};
inline SeatView Seat(const Table& table, int seat) {
	if (seat < 2) return {seat == 0 ? table.p1 : table.p2, table.ready[seat], table.inputDelay[seat], table.lowerLag[seat]};
	const auto side = static_cast<std::size_t>(seat - 2);
	const auto& partners = table.partners;
	return {partners.member[side], partners.ready[side], partners.inputDelay[side], partners.lowerLag[side]};
}

// The seat `member` holds at `table`, or -1.
inline int SeatOfMember(const Table& table, MemberId member) {
	if (!member) return -1;
	for (int seat = 0; seat < SeatCount(table); ++seat) if (Seat(table, seat).member == member) return seat;
	return -1;
}
inline bool SeatedAt(const Table& table, MemberId member) { return SeatOfMember(table, member) >= 0; }
// Every seat the table plays is taken, or ready.
inline bool SeatsFilled(const Table& table) {
	for (int seat = 0; seat < SeatCount(table); ++seat) if (!Seat(table, seat).member) return false;
	return true;
}
inline bool AllSeatsReady(const Table& table) {
	for (int seat = 0; seat < SeatCount(table); ++seat) if (!Seat(table, seat).ready) return false;
	return true;
}
// Every seat but `seat` is ready: `seat`'s Ready would complete the table's.
inline bool OthersReady(const Table& table, int seat) {
	for (int other = 0; other < SeatCount(table); ++other) if (other != seat && !Seat(table, other).ready) return false;
	return true;
}
// The members in the seats, in seat order: a match's fighters once SeatsFilled.
inline std::vector<MemberId> SeatedMembers(const Table& table) {
	std::vector<MemberId> members;
	for (int seat = 0; seat < SeatCount(table); ++seat) members.push_back(Seat(table, seat).member);
	return members;
}
inline bool PartnerSeatsEmpty(const Table& table) { return !table.partners.member[0] && !table.partners.member[1]; }
// Whether anyone may watch the table's games. GGPO's spectator stream carries every player's input in one record sized
// for two (docs/design/EMBER_2V2.md 2.5), so a table of pairs has no spectators: Watch is refused there and its queue
// waits for a seat instead of watching.
inline bool Watchable(const Table& table) { return SeatCount(table) == 2; }
// Whether a game won at the table counts at a bridge: a public room's rating, points and fighter levels
// (RoomAuthority::RecordWonGame) and a private room's points (netplay::levels::PrivateGameOf). Each names one winner
// and one loser, so a table of pairs' game, four players', counts for nobody rather than for its two leads alone.
inline bool GameCounted(const Table& table) { return SeatCount(table) == 2; }

} }
