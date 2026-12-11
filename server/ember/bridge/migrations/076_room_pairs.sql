-- Whether the room is one of pairs (1): two players a side at each table, as
-- its room host last reported (`details.pairs`; a report without it is a room
-- of singles, or a host that predates it). The creator sets it just after the
-- room opens and its host can switch it. Rooms from before the column are
-- rooms of singles.
ALTER TABLE rooms ADD COLUMN pairs INTEGER NOT NULL DEFAULT 0;
