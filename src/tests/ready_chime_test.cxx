// The opponent-ready call-out: when it rings, and when it stays quiet.
#include "../session/ReadyChime.hxx"

#include <cstdio>
#include "test_support.hxx"

using namespace sf4e::room;

static Snapshot Seated(MemberId local, MemberId p1, MemberId p2) {
	Snapshot room;
	room.localMember = local;
	for (std::size_t i = 0; i < room.tables.size(); ++i) room.tables[i].id = static_cast<std::uint8_t>(i);
	room.tables[1].p1 = p1;
	room.tables[1].p2 = p2;
	return room;
}

// members[0] is the local player and members[1] the one in the other seat
// of table 1 (seat 1's member when the local player is not seated).
static Snapshot WithFighters(Snapshot room, int localFighter, int opponentFighter) {
	Member local, other;
	room.tables[1].phase = TablePhase::Waiting;
	local.id = room.localMember; local.fighter = localFighter;
	other.id = room.tables[1].p1 == room.localMember ? room.tables[1].p2 : room.tables[1].p1; other.fighter = opponentFighter;
	room.members = {local, other};
	return room;
}

int main() {
	{
		// The opponent readies first: one call-out, not one per tick.
		ReadyChime chime;
		auto room = Seated(2, 1, 2);
		EXPECT(!chime.Update(room, 1000));
		room.tables[1].ready[0] = true;
		EXPECT(chime.Update(room, 1100));
		EXPECT(!chime.Update(room, 1200));
		EXPECT(!chime.Update(room, 9000));
		// Taken back and given again: again, but only after the quiet time.
		room.tables[1].ready[0] = false;
		EXPECT(!chime.Update(room, 1300));
		room.tables[1].ready[0] = true;
		EXPECT(!chime.Update(room, 1400));
		room.tables[1].ready[0] = false;
		EXPECT(!chime.Update(room, 6000));
		room.tables[1].ready[0] = true;
		EXPECT(chime.Update(room, 6100));
	}
	{
		// The local player readied first, or is the one readying: nothing to say.
		ReadyChime chime;
		auto room = Seated(1, 1, 2);
		room.tables[1].ready[0] = true;
		EXPECT(!chime.Update(room, 1000));
		room.tables[1].ready[1] = true;
		EXPECT(!chime.Update(room, 1100));
	}
	{
		// Not seated (queued, watching, or between tables) and empty seats stay quiet.
		ReadyChime chime;
		auto room = Seated(3, 1, 2);
		room.tables[1].ready[0] = room.tables[1].ready[1] = true;
		EXPECT(!chime.Update(room, 1000));
		auto alone = Seated(1, 1, 0);
		EXPECT(!chime.Update(alone, 1100));
		Snapshot none;
		EXPECT(!chime.Update(none, 1200));
	}
	{
		// Sitting down across from someone already waiting rings once.
		ReadyChime chime;
		auto room = Seated(2, 1, 0);
		EXPECT(!chime.Update(room, 1000));
		room.tables[1].p2 = 2;
		room.tables[1].ready[0] = true;
		EXPECT(chime.Update(room, 1100));
		// A different opponent who is already ready (a rotation) rings again
		// once the quiet time has passed.
		room.tables[1].p1 = 5;
		EXPECT(chime.Update(room, 5200));
	}
	{
		// DuoVsSolo: the local partner in seat 2 is waited on by seats 0 and 1
		// both Ready; hidden seat 3 is not a seat of the layout.
		ReadyChime chime;
		auto room = Seated(3, 1, 2);
		auto& table = room.tables[1];
		table.teams = Teams::Pairs; table.rules.pairPlay = PairPlay::DuoVsSolo;
		table.phase = TablePhase::Waiting;
		table.partners.member[0] = 3;
		table.ready[0] = true; table.ready[1] = true;
		EXPECT(chime.Update(room, 1000));
		EXPECT(!chime.Update(room, 1100));
		table.partners.ready[0] = true;
		EXPECT(!chime.Update(room, 1200));
		table.partners.ready[0] = false;
		EXPECT(!chime.Update(room, 1300));
		table.ready[0] = false;
		EXPECT(!chime.Update(room, 1400));
		table.ready[0] = true;
		EXPECT(chime.Update(room, 5000));
		EXPECT(!chime.Update(room, 5100));
	}
	{
		// Co-op Training has no opponent seat, but both humans wait on each
		// other: either seat rings when the other one is ready.
		for (const int localSeat : {0, 1}) {
			ReadyChime chime;
			auto room = Seated(localSeat == 0 ? 1 : 2, 1, 2);
			auto& table = room.tables[1];
			table.teams = Teams::Pairs; table.rules.pairPlay = PairPlay::CoopTraining;
			table.phase = TablePhase::Waiting;
			table.ready[1 - localSeat] = true;
			EXPECT(chime.Update(room, 1000));
			EXPECT(!chime.Update(room, 1100));
			table.ready[1 - localSeat] = false;
			EXPECT(!chime.Update(room, 5000));
		}
	}
	{
		// The opponent shows a new fighter between games: said once, held
		// until the local player readies.
		OpponentFighterWatch watch;
		auto room = WithFighters(Seated(2, 1, 2), 0, 31);
		EXPECT(!watch.Update(room) && watch.Pending() == -1);
		room.members[0].fighter = 31;
		EXPECT(!watch.Update(room) && watch.Pending() == -1); // the local fighter is not the opponent's
		room.members[1].fighter = 3;
		EXPECT(watch.Update(room) && watch.Pending() == 3);
		EXPECT(!watch.Update(room) && watch.Pending() == 3);
		room.tables[1].ready[1] = true;
		EXPECT(!watch.Update(room) && watch.Pending() == -1);
	}
	{
		// A first fighter, a new opponent, a game in progress and no seat say nothing.
		OpponentFighterWatch watch;
		auto room = WithFighters(Seated(2, 1, 2), 0, -1);
		EXPECT(!watch.Update(room));
		room.members[1].fighter = 4;
		EXPECT(!watch.Update(room) && watch.Pending() == -1);
		room.tables[1].p1 = 3; room.members[1].id = 3; room.members[1].fighter = 5;
		EXPECT(!watch.Update(room) && watch.Pending() == -1);
		room.tables[1].phase = TablePhase::Playing;
		room.members[1].fighter = 6;
		EXPECT(!watch.Update(room) && watch.Pending() == -1);
		auto apart = WithFighters(Seated(9, 1, 2), 0, 1);
		EXPECT(!watch.Update(apart));
		apart.members[1].fighter = 2;
		EXPECT(!watch.Update(apart) && watch.Pending() == -1);
	}
	{
		// The opponent leaving the seat clears what was pending.
		OpponentFighterWatch watch;
		auto room = WithFighters(Seated(2, 1, 2), 0, 1);
		watch.Update(room);
		room.members[1].fighter = 7;
		EXPECT(watch.Update(room) && watch.Pending() == 7);
		room.tables[1].p1 = 0;
		EXPECT(!watch.Update(room) && watch.Pending() == -1);
	}
	{
		// Until they pick, the board shows the opponent's profile main: a
		// first pick of another fighter is a change, one of the main is not.
		OpponentFighterWatch watch;
		auto room = WithFighters(Seated(2, 1, 2), 0, -1);
		room.members[1].mainFighter = 0;
		EXPECT(!watch.Update(room) && watch.Pending() == -1);
		room.members[1].fighter = 12;
		EXPECT(watch.Update(room) && watch.Pending() == 12);
		OpponentFighterWatch same;
		auto main = WithFighters(Seated(2, 1, 2), 0, -1);
		main.members[1].mainFighter = 4;
		EXPECT(!same.Update(main));
		main.members[1].fighter = 4;
		EXPECT(!same.Update(main) && same.Pending() == -1);
		// The local player already readied: nothing is held for them.
		OpponentFighterWatch readied;
		auto early = WithFighters(Seated(2, 1, 2), 0, -1);
		early.members[1].mainFighter = 0; early.tables[1].ready[1] = true;
		EXPECT(!readied.Update(early));
		early.members[1].fighter = 9;
		EXPECT(readied.Update(early) && readied.Pending() == -1);
	}
	{
		// DuoVsSolo: the local partner in seat 2 watches the solo in seat 1
		// (not hidden seat 3) and clears the notice when their own seat readies.
		OpponentFighterWatch watch;
		auto room = Seated(3, 1, 2);
		auto& table = room.tables[1];
		table.teams = Teams::Pairs; table.rules.pairPlay = PairPlay::DuoVsSolo;
		table.phase = TablePhase::Waiting;
		table.partners.member[0] = 3;
		Member local; local.id = 3; local.fighter = 0;
		Member solo; solo.id = 2; solo.fighter = 1;
		room.members = {local, solo};
		EXPECT(!watch.Update(room) && watch.Pending() == -1);
		room.members[1].fighter = 4;
		EXPECT(watch.Update(room) && watch.Pending() == 4);
		EXPECT(!watch.Update(room) && watch.Pending() == 4);
		table.partners.ready[0] = true;
		EXPECT(!watch.Update(room) && watch.Pending() == -1);
	}
	{
		// 2v2: a partner in seat 2 or 3 watches the partner across (seat 3 or
		// 2), and their own partner Ready clears the notice.
		for (const int localSeat : {2, 3}) {
			OpponentFighterWatch watch;
			auto room = Seated(static_cast<MemberId>(1 + localSeat), 1, 2);
			auto& table = room.tables[1];
			table.teams = Teams::Pairs; table.rules.pairPlay = PairPlay::Tag;
			table.phase = TablePhase::Waiting;
			table.partners.member[0] = 3; table.partners.member[1] = 4;
			Member local; local.id = room.localMember; local.fighter = 0;
			Member across; across.id = localSeat == 2 ? 4 : 3; across.fighter = 1;
			room.members = {local, across};
			EXPECT(!watch.Update(room) && watch.Pending() == -1);
			room.members[1].fighter = 7;
			EXPECT(watch.Update(room) && watch.Pending() == 7);
			EXPECT(!watch.Update(room) && watch.Pending() == 7);
			table.partners.ready[localSeat - 2] = true;
			EXPECT(!watch.Update(room) && watch.Pending() == -1);
		}
	}
	{
		// Co-op Training has no opponent across: a teammate changing fighter is
		// not a fighter-change notice, for either seat.
		for (const int localSeat : {0, 1}) {
			OpponentFighterWatch watch;
			auto room = Seated(localSeat == 0 ? 1 : 2, 1, 2);
			auto& table = room.tables[1];
			table.teams = Teams::Pairs; table.rules.pairPlay = PairPlay::CoopTraining;
			table.phase = TablePhase::Waiting;
			Member local; local.id = room.localMember; local.fighter = 0;
			Member mate; mate.id = localSeat == 0 ? 2 : 1; mate.fighter = 1;
			room.members = {local, mate};
			EXPECT(!watch.Update(room) && watch.Pending() == -1);
			room.members[1].fighter = 5;
			EXPECT(!watch.Update(room) && watch.Pending() == -1);
		}
	}
	if (TEST_FAILURES() == 0) std::printf("ready chime: all checks passed\n");
	return TEST_FAILURES() == 0 ? 0 : 1;
}
