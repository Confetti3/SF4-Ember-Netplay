// The desk's people lists, without a browser: `node --test server/ember/bridge/desk/test`.
"use strict";
const test = require("node:test");
const assert = require("node:assert/strict");
const people = require("../moderation-people.js");

test("a player is called by their card name, then their Discord name, then their Ember ID", () => {
  assert.equal(people.personName({ ember_id: "emb1q", name: "Player 1", discord_name: "player1" }), "Player 1");
  assert.equal(people.personName({ ember_id: "emb1q", discord_name: "player1" }), "player1");
  assert.equal(people.personName({ ember_id: "emb1q" }), "emb1q");
});

test("the lines under a name say the Ember ID once and the Discord account", () => {
  assert.deepEqual(people.personLines({ ember_id: "emb1q", name: "Player 1", discord: "17", discord_name: "player1" }),
    ["emb1q", "Discord player1 (17)"]);
  assert.deepEqual(people.personLines({ ember_id: "emb1q" }), ["No Discord account connected"]);
});

test("reasons are listed with how often each was given", () => {
  assert.equal(people.reasonsText([{ reason_code: "hate", count: 2 }, { reason_code: "spam", count: 1 }]), "hate ×2, spam");
  assert.equal(people.reasonsText([{ reason_code: "later", count: 1 }]), "later");
  assert.equal(people.reasonsText(undefined), "");
});

test("reporters are counted apart from their reports", () => {
  assert.equal(people.reportersText({ reporters: 1, reports: 1 }), "1 player reported them");
  assert.equal(people.reportersText({ reporters: 3, reports: 3 }), "3 players reported them");
  assert.equal(people.reportersText({ reporters: 1, reports: 2 }), "1 player reported them, 2 times");
});

test("a search is two to 64 bytes once trimmed", () => {
  assert.equal(people.searchable(" p "), false);
  assert.equal(people.searchable("pl"), true);
  assert.equal(people.searchable("あ"), true);
  assert.equal(people.searchable("p".repeat(65)), false);
  assert.equal(people.searchable(undefined), false);
});
