-- A partner belongs to a replay side, not to the player's current profile.
-- Only pre-existing SFxT recordings need a second read; new submissions are
-- parsed before admission, including those without a partner on one side.
ALTER TABLE archive_games ADD COLUMN partner_a INTEGER;
ALTER TABLE archive_games ADD COLUMN partner_b INTEGER;
ALTER TABLE archive_games ADD COLUMN partners_read_at INTEGER;
-- A rolling upgrade must still support the old bridge's INDEXED BY query.
DROP INDEX archive_games_rounds_unread;
CREATE INDEX archive_games_rounds_unread ON archive_games (saved_at, digest)
    WHERE state = 'stored' AND (rounds_read_at IS NULL OR (product = 'sfxt' AND partners_read_at IS NULL));

-- Keep migration 055's key view authoritative. A fighter gets one key even
-- in a mirror match or when leading one team and partnering on the other.
DROP VIEW archive_game_keys;
CREATE VIEW archive_game_keys AS
SELECT digest, saved_at, '*' AS key FROM archive_games WHERE state = 'stored'
UNION ALL SELECT digest, saved_at, 'f:' || fighter_a FROM archive_games WHERE state = 'stored'
UNION ALL SELECT digest, saved_at, 'f:' || fighter_b FROM archive_games
    WHERE state = 'stored' AND fighter_b IS NOT fighter_a
UNION ALL SELECT digest, saved_at, 'f:' || partner_a FROM archive_games
    WHERE state = 'stored' AND partner_a IS NOT NULL AND partner_a NOT IN (fighter_a, fighter_b)
UNION ALL SELECT digest, saved_at, 'f:' || partner_b FROM archive_games
    WHERE state = 'stored' AND partner_b IS NOT NULL AND partner_b NOT IN (fighter_a, fighter_b) AND partner_b IS NOT partner_a
UNION ALL SELECT digest, saved_at, 'c:' || country_a FROM archive_games
    WHERE state = 'stored' AND country_a IS NOT NULL
UNION ALL SELECT digest, saved_at, 'c:' || country_b FROM archive_games
    WHERE state = 'stored' AND country_b IS NOT NULL AND country_b IS NOT country_a
UNION ALL SELECT digest, saved_at, 'n:' || name_a FROM archive_games
    WHERE state = 'stored' AND name_a IS NOT NULL
UNION ALL SELECT digest, saved_at, 'n:' || name_b FROM archive_games
    WHERE state = 'stored' AND name_b IS NOT NULL AND name_b IS NOT name_a
UNION ALL SELECT digest, saved_at, 'o' FROM archive_games WHERE state = 'stored' AND match_id IS NULL
UNION ALL SELECT digest, saved_at, 'e:' || event_title FROM archive_games
    WHERE state = 'stored' AND event_title IS NOT NULL
UNION ALL SELECT digest, saved_at, 'r:top8' FROM archive_games WHERE state = 'stored' AND phase LIKE 'Top%'
UNION ALL SELECT digest, saved_at, 'r:pools' FROM archive_games
    WHERE state = 'stored' AND match_id IS NOT NULL AND COALESCE(phase, '') NOT LIKE 'Top%'
UNION ALL SELECT digest, saved_at, 'r:winners' FROM archive_games
    WHERE state = 'stored' AND round_label LIKE 'Winners%'
UNION ALL SELECT digest, saved_at, 'r:losers' FROM archive_games
    WHERE state = 'stored' AND round_label LIKE 'Losers%'
UNION ALL SELECT digest, saved_at, 'r:grand' FROM archive_games
    WHERE state = 'stored' AND round_label LIKE 'Grand%'
UNION ALL SELECT digest, saved_at, 'k:' || class_a FROM archive_games
    WHERE state = 'stored' AND class_a IS NOT NULL
UNION ALL SELECT digest, saved_at, 'k:' || class_b FROM archive_games
    WHERE state = 'stored' AND class_b IS NOT NULL AND class_b IS NOT class_a
UNION ALL SELECT digest, saved_at, 't:' || MAX(COALESCE(class_a, 0), COALESCE(class_b, 0)) FROM archive_games
    WHERE state = 'stored';

-- Reuse 055's before/after pair, now including a change to either partner.
DROP TRIGGER archive_keys_before_update;
DROP TRIGGER archive_keys_after_update;
CREATE TRIGGER archive_keys_before_update
BEFORE UPDATE OF state, fighter_a, fighter_b, partner_a, partner_b, name_a, name_b, country_a, country_b,
    match_id, event_title, round_label, phase, class_a, class_b ON archive_games
WHEN OLD.state = 'stored' AND (OLD.state IS NOT NEW.state
    OR OLD.fighter_a IS NOT NEW.fighter_a OR OLD.fighter_b IS NOT NEW.fighter_b
    OR OLD.partner_a IS NOT NEW.partner_a OR OLD.partner_b IS NOT NEW.partner_b
    OR OLD.name_a IS NOT NEW.name_a OR OLD.name_b IS NOT NEW.name_b
    OR OLD.country_a IS NOT NEW.country_a OR OLD.country_b IS NOT NEW.country_b
    OR OLD.match_id IS NOT NEW.match_id OR OLD.event_title IS NOT NEW.event_title
    OR OLD.round_label IS NOT NEW.round_label OR OLD.phase IS NOT NEW.phase
    OR OLD.class_a IS NOT NEW.class_a OR OLD.class_b IS NOT NEW.class_b)
BEGIN
    DELETE FROM archive_keys WHERE (key, saved_at, digest) IN
        (SELECT key, saved_at, unhex(digest) FROM archive_game_keys WHERE digest = OLD.digest);
END;
CREATE TRIGGER archive_keys_after_update
AFTER UPDATE OF state, fighter_a, fighter_b, partner_a, partner_b, name_a, name_b, country_a, country_b,
    match_id, event_title, round_label, phase, class_a, class_b ON archive_games
WHEN NEW.state = 'stored' AND (OLD.state IS NOT NEW.state
    OR OLD.fighter_a IS NOT NEW.fighter_a OR OLD.fighter_b IS NOT NEW.fighter_b
    OR OLD.partner_a IS NOT NEW.partner_a OR OLD.partner_b IS NOT NEW.partner_b
    OR OLD.name_a IS NOT NEW.name_a OR OLD.name_b IS NOT NEW.name_b
    OR OLD.country_a IS NOT NEW.country_a OR OLD.country_b IS NOT NEW.country_b
    OR OLD.match_id IS NOT NEW.match_id OR OLD.event_title IS NOT NEW.event_title
    OR OLD.round_label IS NOT NEW.round_label OR OLD.phase IS NOT NEW.phase
    OR OLD.class_a IS NOT NEW.class_a OR OLD.class_b IS NOT NEW.class_b)
BEGIN
    INSERT OR IGNORE INTO archive_keys (key, saved_at, digest)
        SELECT key, saved_at, unhex(digest) FROM archive_game_keys WHERE digest = NEW.digest;
END;
