-- A link a player's first claim on a match made (`linking::seat`): a
-- platform that seats by claim named their Ember ID, and the signed claim is
-- their consent. approved_via 'claim', with 'ember:<Ember ID>' as the
-- evidence in claim_id. Rebuilt as in version 27, since SQLite cannot change
-- a CHECK; nothing references the table.
CREATE TABLE links_v74 (
    id TEXT PRIMARY KEY,
    account_id TEXT NOT NULL REFERENCES external_accounts(id),
    connection_id TEXT NOT NULL REFERENCES provider_connections(id),
    ember_id TEXT NOT NULL REFERENCES identities(ember_id),
    approved_via TEXT NOT NULL CHECK (approved_via IN ('browser', 'provider_proxy', 'discord', 'site', 'claim')),
    claim_id TEXT NOT NULL,
    consented_at INTEGER NOT NULL,
    approved_at INTEGER NOT NULL,
    revoked_at INTEGER,
    revoked_by TEXT
);
INSERT INTO links_v74 SELECT id, account_id, connection_id, ember_id, approved_via, claim_id,
    consented_at, approved_at, revoked_at, revoked_by FROM links;
DROP TABLE links;
ALTER TABLE links_v74 RENAME TO links;
CREATE UNIQUE INDEX links_active_account ON links (account_id) WHERE revoked_at IS NULL;
CREATE UNIQUE INDEX links_active_identity ON links (ember_id, connection_id) WHERE revoked_at IS NULL;
