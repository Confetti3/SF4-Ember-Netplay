// The desk's moderator logic, without a browser: `node --test server/ember/bridge/desk/test`.
"use strict";
const test = require("node:test");
const assert = require("node:assert/strict");
const mod = require("../moderation.js");

test("durations: warning has none; mute offers 1 hour first; ban ends with Permanent", () => {
  assert.deepEqual(mod.durationChoices("warning"), []);
  assert.deepEqual(mod.durationChoices("mute")[0], [3600, "1 hour"]);
  assert.deepEqual(mod.durationChoices("ban").at(-1), [0, "Permanent"]);
});

test("caseBody never carries duration_secs for a warning", () => {
  const body = mod.caseBody("warning", "emb1qxyz", "hate", "  hate talk  ", "", "", 3600);
  assert.equal(body.duration_secs, undefined);
  assert.equal(body.reason, "hate talk");
});

test("caseBody leaves out note and room_id when empty", () => {
  const body = mod.caseBody("mute", "emb1qxyz", "spam", "spam", "  ", " ", 3600);
  assert.equal(body.note, undefined);
  assert.equal(body.room_id, undefined);
  assert.equal(body.duration_secs, 3600);
});

test("caseBody leaves out duration for a permanent ban", () => {
  const body = mod.caseBody("ban", "emb1qxyz", "other", "bad", "", "", 0);
  assert.equal(body.duration_secs, undefined);
});

test("caseStatus follows the bridge's in_force", () => {
  assert.equal(mod.caseStatus({ in_force: true, until: 1 }), "in force");
  assert.equal(mod.caseStatus({ in_force: false, lifted: { by: "x" } }), "lifted");
  assert.equal(mod.caseStatus({ in_force: false, kind: "warning", acknowledged_at: 5 }), "read");
  assert.equal(mod.caseStatus({ in_force: false, until: 5 }), "ended");
});

test("ago", () => {
  const now = 1764300000;
  assert.equal(mod.ago(now - 30, now), "just now");
  assert.equal(mod.ago(now - 120, now), "2 min ago");
  assert.equal(mod.ago(now - 7200, now), "2 h ago");
  assert.equal(mod.ago(now - 2 * 86400, now), "2 d ago");
});

test("standingLines", () => {
  assert.deepEqual(mod.standingLines({}), ["No case in force", "Has not accepted the code of conduct"]);
  const lines = mod.standingLines({ conduct: 1, warning: { case: 3, kind: "warning", reason: "x" } });
  assert.ok(lines.includes("Unread warning #3"));
  assert.ok(lines.includes("Accepted code of conduct v1"));
  assert.ok(!lines.includes("No case in force"));
});

test("errorText", () => {
  assert.equal(mod.errorText({ status: 429, message: "x" }), "Too many changes; wait a few minutes.");
  assert.equal(mod.errorText({ status: 403, message: "x" }), "Only a moderator signed in with Discord on /mod, or on a desk opened from Ember, can do that.");
  assert.equal(mod.errorText({ status: 500, message: "boom" }), "boom");
});
