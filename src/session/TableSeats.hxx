#pragma once
// The seats a table plays (docs/design/PAIR_TABLES.md), numbered 0 to SeatCount - 1. Singles and CoopTraining play
// seats 0 and 1; CoopTraining puts both humans on side 0. DuoVsSolo adds seat 2, the left point's partner, while
// seat 1 is the solo right side. Scramble and Tag play seat 2 with side 0 and seat 3 with side 1 (Table::partners).
// Every rule that reads a table's seats as a list reads them here.
#include "RoomTypes.hxx"

#include <vector>

namespace sf4e { namespace room {

inline TableLayout LayoutOf(const Table& table) { return LayoutOf(table.teams, table.rules.pairPlay); }
inline int SeatCount(const Table& table) { return LayoutOf(table).Seats(); }
// The side `seat` plays in this table's layout: both CoopTraining seats are side 0.
inline int SideOfSeat(const Table& table, int seat) { return LayoutOf(table).Side(seat); }
// The other human on `seat`'s side in this table's layout, or -1 when it has none (a solo seat or singles).
inline int TeammateSeat(const Table& table, int seat) { return LayoutOf(table).Teammate(seat); }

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
// Whether `seat` has a seat across from it in the table's layout, and somebody
// sits there: the layout has no opponent for Co-op Training.
inline bool HasOpponent(const Table& table, int seat) {
	const int other = LayoutOf(table).Opponent(seat);
	return other >= 0 && Seat(table, other).member != 0;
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
// Check the current or proposed layout before hiding any seats.
inline bool HiddenSeatsClear(const Table& table, int seats) {
	for (int seat = seats; seat < static_cast<int>(MaxFighterSeats); ++seat) {
		const SeatView hidden = Seat(table, seat);
		if (hidden.member || hidden.ready) return false;
	}
	return true;
}
inline bool HiddenSeatsClear(const Table& table) { return HiddenSeatsClear(table, SeatCount(table)); }
inline void ClearHiddenSeats(Table& table) {
	for (int seat = SeatCount(table); seat < static_cast<int>(MaxFighterSeats); ++seat) {
		const SeatRef hidden = SeatAt(table, seat);
		hidden.member = 0;
		hidden.ready = false;
		hidden.inputDelay = 2;
		hidden.lowerLag = false;
	}
}
inline bool PartnerSeatsEmpty(const Table& table) {
	return !table.partners.member[0] && !table.partners.member[1] && !table.partners.ready[0] && !table.partners.ready[1];
}
// Whether anyone may watch the table's games. GGPO's spectator stream carries every player's input in one record sized
// for two (docs/design/EMBER_2V2.md 2.5), so a table of pairs has no spectators: Watch is refused there and its queue
// waits for a seat instead of watching.
inline bool Watchable(const Table& table) { return table.teams == Teams::Singles; }
// Whether a game won at the table counts at a bridge: a public room's rating, points and fighter levels
// (RoomAuthority::RecordWonGame) and a private room's points (netplay::levels::PrivateGameOf). Each names one winner
// and one loser, so a table of pairs' game, four players', counts for nobody rather than for its two leads alone.
inline bool GameCounted(const Table& table) { return table.teams == Teams::Singles; }
// Co-op practice against the dummy is not a competition: it keeps the result
// event, but awards no side score, set record or streak.
inline bool TrainingTable(const Table& table) {
	return !LayoutOf(table).Scored();
}

} }
