-- Private rooms' games (docs/design/FIGHTER_LEVELS.md, "Private rooms"):
-- each player's report of a game they played, kept until the other player's
-- arrives. A game is named by what both players' rooms share: the room's
-- random identity, its epoch, the table, the set (generation) and the game of
-- that set (number); a row per reporting Ember ID. `closed` is set on both rows when
-- the second report settles the game, counted or not, so a report sent again
-- or a third one cannot open it again while the rows are kept
-- (`skill::private_games`). `fighter_p1` and `fighter_p2` are both NULL when
-- the reporter's room did not know both fighters. Numbered 075: 074 is SF4
-- Ember's own line's (074_claimed_seats.sql).
CREATE TABLE private_game_reports (
    room TEXT NOT NULL,
    epoch INTEGER NOT NULL,
    table_id INTEGER NOT NULL,
    generation INTEGER NOT NULL,
    number INTEGER NOT NULL,
    ember_id TEXT NOT NULL,
    account TEXT NOT NULL,
    seat INTEGER NOT NULL,
    winner INTEGER NOT NULL,
    fighter_p1 INTEGER,
    fighter_p2 INTEGER,
    reported_at INTEGER NOT NULL,
    closed INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY (room, epoch, table_id, generation, number, ember_id)
);
CREATE INDEX private_game_reports_by_time ON private_game_reports (closed, reported_at);
