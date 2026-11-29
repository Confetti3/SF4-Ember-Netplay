-- Moderation, the people side (docs/design/MODERATION.md): who a public room
-- let in, and the reports players file on each other.

-- Each player a public room admitted and when last, written when the bridge
-- issues their ticket and kept while the room is open and seven days at
-- least. Moderators read it to see who was in a room, and a report must name
-- two players the room admitted.
CREATE TABLE room_admissions (
    room_id TEXT NOT NULL,
    ember_id TEXT NOT NULL,
    admitted_at INTEGER NOT NULL,
    PRIMARY KEY (room_id, ember_id)
) WITHOUT ROWID;
CREATE INDEX room_admissions_age ON room_admissions (admitted_at);

-- One player's report of another in a public room: once per reporter,
-- reported player and room. It is open until a moderator sets it aside
-- (`dismissed_*`, the moderator's Discord user ID) or opens a case on the
-- reported player after it. Kept thirty days.
CREATE TABLE player_reports (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    reporter TEXT NOT NULL,
    reported TEXT NOT NULL,
    room_id TEXT NOT NULL,
    reason_code TEXT NOT NULL CHECK (reason_code IN ('hate', 'harassment', 'name', 'spam', 'cheating', 'other')),
    created_at INTEGER NOT NULL,
    dismissed_by TEXT,
    dismissed_at INTEGER,
    dismiss_reason TEXT,
    UNIQUE (reporter, reported, room_id)
);
CREATE INDEX player_reports_by_reported ON player_reports (reported, created_at);
