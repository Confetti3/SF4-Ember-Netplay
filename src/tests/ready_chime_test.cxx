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
		EXPECT(!chime.Update(room, 1000, false));
		room.tables[1].ready[0] = true;
		EXPECT(chime.Update(room, 1100, false));
		EXPECT(!chime.Update(room, 1200, false));
		EXPECT(!chime.Update(room, 9000, false));
		// Taken back and given again: again, but only after the quiet time.
		room.tables[1].ready[0] = false;
		EXPECT(!chime.Update(room, 1300, false));
		room.tables[1].ready[0] = true;
		EXPECT(!chime.Update(room, 1400, false));
		room.tables[1].ready[0] = false;
		EXPECT(!chime.Update(room, 6000, false));
		room.tables[1].ready[0] = true;
		EXPECT(chime.Update(room, 6100, false));
	}
	{
		// The local player readied first, or is the one readying: nothing to say.
		ReadyChime chime;
		auto room = Seated(1, 1, 2);
		room.tables[1].ready[0] = true;
		EXPECT(!chime.Update(room, 1000, false));
		room.tables[1].ready[1] = true;
		EXPECT(!chime.Update(room, 1100, false));
	}
	{
		// The pair's Rematch after a set: the local player's own Ready is on
		// its way when the opponent's shows, so nobody is waited on (B141).
		ReadyChime chime;
		auto room = Seated(2, 1, 2);
		EXPECT(!chime.Update(room, 1000, true));
		room.tables[1].ready[0] = true;
		EXPECT(!chime.Update(room, 1100, true));
		// That Ready failed (taken back, timed out): the opponent still waits, so the call comes.
		EXPECT(chime.Update(room, 1200, false));
	}
	{
		// The Ready committed by the match starting (the table moved on before
		// the seat flag showed): no call at the match's start.
		ReadyChime chime;
		auto room = Seated(2, 1, 2);
		room.tables[1].ready[0] = true;
		EXPECT(!chime.Update(room, 1000, true));
		room.tables[1].phase = TablePhase::Playing;
		EXPECT(!chime.Update(room, 1100, false));
	}
	{
		// The Ready committed as the seat flag: nothing to say.
		ReadyChime chime;
		auto room = Seated(2, 1, 2);
		room.tables[1].ready[0] = true;
		EXPECT(!chime.Update(room, 1000, true));
		room.tables[1].ready[1] = true;
		EXPECT(!chime.Update(room, 1100, false));
	}
	{
		// Not seated (queued, watching, or between tables) and empty seats stay quiet.
		ReadyChime chime;
		auto room = Seated(3, 1, 2);
		room.tables[1].ready[0] = room.tables[1].ready[1] = true;
		EXPECT(!chime.Update(room, 1000, false));
		auto alone = Seated(1, 1, 0);
		EXPECT(!chime.Update(alone, 1100, false));
		Snapshot none;
		EXPECT(!chime.Update(none, 1200, false));
	}
	{
		// Sitting down across from someone already waiting rings once.
		ReadyChime chime;
		auto room = Seated(2, 1, 0);
		EXPECT(!chime.Update(room, 1000, false));
		room.tables[1].p2 = 2;
		room.tables[1].ready[0] = true;
		EXPECT(chime.Update(room, 1100, false));
		// A different opponent who is already ready (a rotation) rings again
		// once the quiet time has passed.
		room.tables[1].p1 = 5;
		EXPECT(chime.Update(room, 5200, false));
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
	if (TEST_FAILURES() == 0) std::printf("ready chime: all checks passed\n");
	return TEST_FAILURES() == 0 ? 0 : 1;
}
