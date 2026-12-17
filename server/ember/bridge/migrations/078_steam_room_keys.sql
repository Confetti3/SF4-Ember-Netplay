-- SFxT's local Steam room key (`rooms::SteamRoomKey`): the bridge keeps only
-- this keyed digest, never the key the client sent. Each Ember ID has its
-- latest row; the index finds earlier Ember IDs that used a key.
CREATE TABLE steam_room_keys (
    ember_id TEXT PRIMARY KEY,
    key_digest TEXT NOT NULL
) WITHOUT ROWID;
CREATE INDEX steam_room_keys_by_digest ON steam_room_keys (key_digest);
