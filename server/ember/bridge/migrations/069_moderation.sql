-- Moderation of public rooms (notes: docs/design/MODERATION.md). A sanction is
-- a moderator's decision about one player, numbered as the case the player is
-- shown. It lands on every identifier the player had when it was issued, so a
-- new Ember ID with the same Discord account carries it on.

-- `expires_at` NULL is permanent. A warning ends when the player acknowledges
-- it; a lifted sanction ends at `lifted_at`. `issued_by` and `lifted_by` are
-- the moderators' Discord user IDs.
CREATE TABLE sanctions (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    kind TEXT NOT NULL CHECK (kind IN ('warning', 'mute', 'timeout', 'ban')),
    ember_id TEXT NOT NULL,
    reason_code TEXT NOT NULL,
    reason TEXT NOT NULL,
    note TEXT,
    room_id TEXT,
    issued_by TEXT NOT NULL,
    issued_at INTEGER NOT NULL,
    expires_at INTEGER,
    acknowledged_at INTEGER,
    lifted_by TEXT,
    lifted_at INTEGER,
    lift_reason TEXT
);
CREATE INDEX sanctions_by_player ON sanctions (ember_id, issued_at);

-- The identifiers a sanction holds: the Ember ID it was issued on and the
-- Discord account linked to it then.
CREATE TABLE sanction_subjects (
    sanction_id INTEGER NOT NULL REFERENCES sanctions(id),
    kind TEXT NOT NULL CHECK (kind IN ('ember', 'discord')),
    value TEXT NOT NULL,
    PRIMARY KEY (sanction_id, kind, value)
) WITHOUT ROWID;
CREATE INDEX sanction_subjects_lookup ON sanction_subjects (kind, value);

-- Why a moderator closed a room, shown to whoever asks about it.
ALTER TABLE rooms ADD COLUMN closed_note TEXT;

-- The code of conduct version each player accepted last, and when. A new
-- version asks everyone again; a new Ember ID accepts it afresh.
CREATE TABLE conduct_acceptances (
    ember_id TEXT PRIMARY KEY,
    version INTEGER NOT NULL,
    accepted_at INTEGER NOT NULL
) WITHOUT ROWID;
