-- When a watcher may be sent to the room. The room learns its watchers only
-- from the binding its leader fighter holds, which comes with that fighter's
-- claim; a watcher sent sooner is turned away as not admitted.

-- The binding_revision of the binding each fighter was last answered with (a
-- claim's or a room publish's Room with its binding, or Unchanged).
ALTER TABLE match_claims ADD COLUMN held_revision INTEGER NOT NULL DEFAULT 0;

-- The binding_revision that first named each watcher, until it leaves the set.
ALTER TABLE match_watchers ADD COLUMN named_revision INTEGER NOT NULL DEFAULT 0;
