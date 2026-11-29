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

/** A stand-in for the desk's page and its helpers in desk.js and sets.js:
 * `el` makes plain nodes that keep their attributes, children and click
 * handlers; `$` finds a node by id; every call to `api` is kept and
 * answered by `answer`. */
function page(answer, session = { moderator: true, moderation_changes: true, cases: true }) {
  const ids = {};
  const node = (tag, attrs = {}, children = []) => {
    const made = {
      tag, attrs, value: "", textContent: "", hidden: false, open: false,
      disabled: !!attrs.disabled,
      children: children.flat().filter((child) => child != null && child !== false),
      clicks: attrs.onclick ? [attrs.onclick] : [],
      addEventListener(type, handler) { if (type === "click") this.clicks.push(handler); },
      click() { return Promise.all(this.clicks.map((handler) => handler())); },
      showModal() { this.open = true; },
      close() { this.open = false; },
    };
    return made;
  };
  const calls = [];
  Object.assign(globalThis, {
    el: (tag, attrs, ...children) => node(tag, attrs, children),
    fill: (box, ...children) => { box.children = children.flat().filter((child) => child != null && child !== false); },
    $: (id) => (ids[id] ||= node("div", { id })),
    toast: () => {},
    desk: { session },
    api: (...call) => { calls.push(call); return answer(call); },
  });
  return { calls, $: globalThis.$ };
}

/** Every node under `root` that `match` picks, depth first. */
function findAll(root, match) {
  const found = [];
  const walk = (node) => {
    if (!node || typeof node !== "object") return;
    if (match(node)) found.push(node);
    (node.children || []).forEach(walk);
  };
  walk(root);
  return found;
}

const text = (node) => (node.children || []).map((child) => (typeof child === "string" ? child : text(child))).join("");
const button = (root, label) => findAll(root, (node) => node.tag === "button" && text(node) === label);

test("the confirm button is disabled while a case is sent, and the dialog keeps one key", async () => {
  const never = new Promise(() => {});
  const { calls, $ } = page(() => never);
  mod.openCase("emb1qxyz", "warning", null);
  const dialog = $("mod-dialog");
  findAll(dialog, (node) => node.tag === "textarea")[0].value = "Spam in the room name";
  const [confirm] = button(dialog, "Warn");
  confirm.click();
  confirm.click();
  assert.equal(calls.length, 1);
  assert.equal(confirm.disabled, true);
  const [method, path, body, headers] = calls[0];
  assert.deepEqual([method, path, body.kind], ["POST", "/v1/moderation/cases", "warning"]);
  assert.match(headers["Idempotency-Key"], /^[0-9a-f-]{36}$/);
});

test("a case sent again after a failure keeps its dialog's key; a new dialog has its own", async () => {
  let fail = true;
  const { calls, $ } = page(() => (fail ? Promise.reject(new Error("offline")) : Promise.resolve({ case: 4 })));
  mod.openCase("emb1qxyz", "warning", null);
  const dialog = $("mod-dialog");
  findAll(dialog, (node) => node.tag === "textarea")[0].value = "Spam";
  const [confirm] = button(dialog, "Warn");
  await confirm.click();
  assert.equal(confirm.disabled, false);
  assert.equal(dialog.open, true);
  fail = false;
  await confirm.click();
  assert.equal(dialog.open, false);
  mod.openCase("emb1qxyz", "warning", null);
  findAll(dialog, (node) => node.tag === "textarea")[0].value = "Spam";
  await button(dialog, "Warn")[0].click();
  const keys = calls.filter(([method]) => method === "POST").map((call) => call[3]["Idempotency-Key"]);
  assert.equal(keys.length, 3);
  assert.equal(keys[0], keys[1]);
  assert.notEqual(keys[2], keys[0]);
});
