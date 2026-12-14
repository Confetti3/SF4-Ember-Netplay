-- The replay's game (`archive::admit`): `usf4` for an SF4 `.emberreplay`,
-- `sfxt` for an SFxT `.sfxtreplay`. It picks the bucket key's extension and
-- the public file's extension on the listing; the games kept before this
-- are SF4's. A bridge's archive takes one product (`archive.product`, else
-- the bridge's own game).
ALTER TABLE archive_games ADD COLUMN product TEXT NOT NULL DEFAULT 'usf4'
    CHECK (product IN ('usf4', 'sfxt'));
CREATE INDEX archive_games_product ON archive_games(product);
