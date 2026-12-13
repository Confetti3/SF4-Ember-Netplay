-- Indexes for statements the bridge runs on every maintenance pass (10 s) or
-- on every set replay upload, which walked whole tables while every route
-- waited on the one database connection. The archive duplicates queue
-- (2026-12-04) held it about 1.2 s of every 2 the same way.

-- A set's replay upload (routes/replays.rs, free_game): the reports of the
-- set's games, where every report ever stored was read.
CREATE INDEX game_reports_match ON game_reports (match_id, attempt_id, received_at);

-- expire_stale (routes/expiry.rs): matches still open past their expiry.
-- matches_expiry (015) held every match that ever expired, ended ones too, and
-- an expiry is never cleared when a match ends. Nothing else reads it.
-- expire_stale names this index (INDEXED BY), so its state list must stay the
-- same as the one here: expiry.rs's plan test fails when they differ.
CREATE INDEX matches_expiring ON matches (expires_at)
    WHERE expires_at IS NOT NULL AND state NOT IN ('completed', 'cancelled', 'failed', 'expired', 'needs_review');
DROP INDEX matches_expiry;

-- reports::expire: permitted games whose reports are late. attempts_open
-- (state IN ('permitted', 'review')) is not one SQLite takes for state = ?.
CREATE INDEX attempts_permitted ON attempts (match_id) WHERE state = 'permitted';

-- The maintenance deletes of lapsed rows.
CREATE INDEX auth_challenges_expiry ON auth_challenges (expires_at);
CREATE INDEX sessions_expiry ON sessions (expires_at);
CREATE INDEX browser_sessions_expiry ON browser_sessions (expires_at);
CREATE INDEX idempotency_records_age ON idempotency_records (created_at);