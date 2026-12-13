-- A player's Steam account, proved with the game's Steam ticket
-- (docs/design/STEAM_PROOF.md). The bridge keeps the account the ticket
-- names, never the ticket.

-- The Steam account each Ember ID proved last: its 64-bit Steam ID in
-- decimal, the app the ticket was for, when it was proved and when Steam's
-- statement lapses (Unix seconds). One Steam account may be several Ember
-- IDs' (a reinstall makes a new Ember ID).
CREATE TABLE steam_accounts (
    ember_id TEXT PRIMARY KEY,
    steam_id TEXT NOT NULL,
    app INTEGER NOT NULL,
    proven_at INTEGER NOT NULL,
    expires_at INTEGER NOT NULL
) WITHOUT ROWID;
CREATE INDEX steam_accounts_by_steam_id ON steam_accounts (steam_id);

-- A case lands on the Steam account too. SQLite cannot change a CHECK, so
-- the table is made again with `steam` among its kinds and every row copied.
CREATE TABLE sanction_subjects_steam (
    sanction_id INTEGER NOT NULL REFERENCES sanctions(id),
    kind TEXT NOT NULL CHECK (kind IN ('ember', 'discord', 'steam')),
    value TEXT NOT NULL,
    PRIMARY KEY (sanction_id, kind, value)
) WITHOUT ROWID;
INSERT INTO sanction_subjects_steam (sanction_id, kind, value)
    SELECT sanction_id, kind, value FROM sanction_subjects;
DROP TABLE sanction_subjects;
ALTER TABLE sanction_subjects_steam RENAME TO sanction_subjects;
CREATE INDEX sanction_subjects_lookup ON sanction_subjects (kind, value);
