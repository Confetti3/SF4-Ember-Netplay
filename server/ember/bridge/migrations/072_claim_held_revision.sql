-- The binding_revision of the binding each fighter was last answered with
-- (a claim's or a room publish's Room with its binding, or Unchanged). The
-- room learns its watchers only from the binding a fighter holds, so a
-- watcher is sent to the room once both fighters hold one that names it;
-- before that the room turns its join away as not admitted.
ALTER TABLE match_claims ADD COLUMN held_revision INTEGER NOT NULL DEFAULT 0;