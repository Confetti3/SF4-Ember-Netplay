-- The two partner picks must also agree before a private SFxT game counts.
-- Earlier reports keep NULLs: they never carried a second fighter per side.
ALTER TABLE private_game_reports ADD COLUMN partner_p1 INTEGER;
ALTER TABLE private_game_reports ADD COLUMN partner_p2 INTEGER;
