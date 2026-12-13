// The desk's moderator logic, without a browser: `node --test server/ember/bridge/desk/test`.
"use strict";
const test = require("node:test");
const assert = require("node:assert/strict");
const mod = require("../moderation.js");
const sets = require("../sets.js");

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
  // A refusal that says why is shown in the bridge's words.
  assert.equal(mod.errorText({ status: 403, reason: "own_case", message: "Moderators do not lift their own cases." }), "Moderators do not lift their own cases.");
});

/** A stand-in for the browser's elements, enough for the desk's real `el`
 * and `fill` (desk/sets.js): like a real element, `append` takes nodes and
 * turns anything else into text, so a list passed one level too deep shows
 * up as a string. */
class FakeNode {
  constructor(tag) {
    Object.assign(this, { tag, attributes: {}, children: [], clicks: [], value: "", textContent: "", hidden: false, open: false, disabled: false });
  }
  setAttribute(name, value) {
    this.attributes[name] = value;
    if (name === "disabled") this.disabled = true;
  }
  addEventListener(type, handler) { if (type === "click") this.clicks.push(handler); }
  append(...nodes) { for (const node of nodes) this.children.push(node instanceof FakeNode ? node : String(node)); }
  replaceChildren(...nodes) { this.children = []; this.append(...nodes); }
  click() { return Promise.all(this.clicks.map((handler) => handler())); }
  showModal() { this.open = true; }
  close() { this.open = false; }
  scrollIntoView() { this.revealed = (this.revealed || 0) + 1; }
  focus() {}
}

/** The desk's page over `FakeNode`s, with the real `el` and `fill`: `$`
 * finds a node by id, and every call to `api` is kept and answered by
 * `answer`. */
function page(answer, session = { moderator: true, moderation_changes: true, cases: true }) {
  const ids = {};
  const calls = [];
  Object.assign(globalThis, {
    document: { createElement: (tag) => new FakeNode(tag) },
    el: sets.el,
    fill: sets.fill,
    $: (id) => (ids[id] ||= new FakeNode("div")),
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

/** A file of two cases, the newer in force, as the bridge answers it. */
const FILE = {
  ember_id: "emb1qxyz", discord: "175928847299117003", standing: { conduct: 1 },
  cases: [
    { case: 2, kind: "ban", reason_code: "hate", reason: "Hateful room name", issued_by: "175928847299117001", issued_at: 1764300000, in_force: true },
    { case: 1, kind: "warning", reason_code: "spam", reason: "Spam", issued_by: "175928847299117001", issued_at: 1764200000, in_force: false,
      lifted: { by: "175928847299117002", at: 1764250000, reason: "Opened on the wrong player" } },
  ],
};

const caseButtons = ["Warn", "Mute", "Timeout", "Ban"];

test("renderFile shows one row per case and offers Lift only for one in force", () => {
  const { $ } = page(() => new Promise(() => {}));
  mod.renderFile(FILE, null);
  const view = $("mod-player");
  assert.ok(view.children.every((child) => child instanceof FakeNode), JSON.stringify(view.children.filter((c) => typeof c === "string")));
  const rows = view.children.filter((child) => child.attributes.class === "mod-row");
  assert.equal(rows.length, 2);
  assert.deepEqual(rows.map((row) => button(row, "Lift").length), [1, 0]);
  assert.match(text(rows[1]), /lifted by 175928847299117002/);
  // A ban without an end says so.
  assert.match(text(rows[0]), /permanent/);
  for (const label of caseButtons) assert.equal(button(view, label)[0].disabled, false, label);

  mod.renderFile({ ...FILE, cases: [] }, null);
  assert.deepEqual(view.children.filter((child) => child.tag === "p").map(text), ["No cases."]);
});

test("renderFile offers no case buttons where cases are off, and disables changes a session may not make", () => {
  const { $ } = page(() => new Promise(() => {}), { moderator: true, moderation_changes: true, cases: false });
  mod.renderFile(FILE, null);
  const view = $("mod-player");
  for (const label of caseButtons) assert.equal(button(view, label).length, 0, label);
  assert.match(text(view), /Cases are off on this bridge/);

  const readOnly = page(() => new Promise(() => {}), { moderator: true, moderation_changes: false, cases: true });
  mod.renderFile(FILE, null);
  const changes = [...caseButtons, "Lift"].flatMap((label) => button(readOnly.$("mod-player"), label));
  assert.equal(changes.length, 5);
  assert.ok(changes.every((change) => change.disabled));
});

test("the file shows the Steam account a player proved, linked to its profile in a new tab", () => {
  const { $ } = page(() => new Promise(() => {}));
  mod.renderFile({ ...FILE, steam: "76561197960265729" }, null);
  const view = $("mod-player");
  const [link] = findAll(view, (node) => node.tag === "a");
  assert.equal(text(link), "Steam 76561197960265729");
  assert.deepEqual(link.attributes, {
    href: "https://steamcommunity.com/profiles/76561197960265729", target: "_blank", rel: "noopener noreferrer",
  });
  assert.match(text(view), /Discord 175928847299117003/);

  mod.renderFile({ ...FILE, discord: undefined }, null);
  assert.equal(findAll(view, (node) => node.tag === "a").length, 0);
  assert.match(text(view), /No Discord account connected/);
  assert.match(text(view), /No Steam account proved/);
  assert.doesNotMatch(text(view), /Discord No/);
});

test("the file offers Close room for the player's open room, and says what a mute does", () => {
  const { calls, $ } = page(() => new Promise(() => {}));
  const room = { room_id: "0123456789abcdef0123456789abcdef", name: "Casuals", creator: "emb1qxyz", members: 3, created_at: 1764300000 };
  mod.renderFile({ ...FILE, room }, null);
  const view = $("mod-player");
  assert.ok(view.children.every((child) => child instanceof FakeNode));
  assert.match(text(view), /Open room: Casuals/);
  assert.match(text(view), new RegExp(mod.MUTE_NOTE));
  const [close] = button(view, "Close room");
  assert.equal(close.disabled, false);
  close.click();
  const dialog = $("mod-dialog");
  assert.equal(dialog.open, true);
  findAll(dialog, (node) => node.tag === "textarea")[0].value = "Hateful room name";
  button(dialog, "Confirm")[0].click();
  assert.deepEqual(calls[0].slice(0, 3), ["POST", "/v1/moderation/rooms/" + room.room_id + "/close", { reason: "Hateful room name" }]);

  mod.renderFile(FILE, null);
  assert.equal(button($("mod-player"), "Close room").length, 0);
});

test("a file a moderator asks for is brought to them; one shown again after a change, or not shown, is not", async () => {
  let answer = () => Promise.resolve(FILE);
  const { $ } = page(() => answer());
  const file = $("mod-player");
  await mod.openFile("emb1qxyz", null);
  assert.equal(file.revealed, 1);
  assert.match(text(file), /Player file/);
  // A change made from the file shows it again where it is.
  assert.equal(await mod.lookUp("emb1qxyz", null), true);
  assert.equal(file.revealed, 1);
  // No such player is an answer to bring; a failure is a message, and the file shown stays.
  answer = () => Promise.reject(Object.assign(new Error("none"), { status: 404 }));
  await mod.openFile("emb1qnone", null);
  assert.equal(file.revealed, 2);
  assert.match(text(file), /No player has that Ember ID/);
  answer = () => Promise.reject(Object.assign(new Error("offline"), { status: 503 }));
  await mod.openFile("emb1qxyz", null);
  assert.equal(file.revealed, 2);
  assert.match(text(file), /No player has that Ember ID/);
  await mod.openFile("  ", null);
  assert.equal(file.revealed, 2);
});

test("good news and a failure each go to their own live region, and one clears the other", () => {
  const { $ } = page(() => new Promise(() => {}));
  globalThis.document.getElementById = $;
  sets.toast("Room closed.", true);
  assert.deepEqual([$("toast-good").textContent, $("toast-bad").textContent, $("toast").className], ["Room closed.", "", "toast good"]);
  sets.toast("Too many changes; wait a few minutes.");
  assert.deepEqual([$("toast-good").textContent, $("toast-bad").textContent, $("toast").className], ["", "Too many changes; wait a few minutes.", "toast"]);
  sets.toast("");
  assert.deepEqual([$("toast-good").textContent, $("toast-bad").textContent], ["", ""]);
});

test("the reason limit is bytes, checked before anything is sent", async () => {
  assert.equal(mod.reasonError("あ".repeat(170), "The reason"), "");
  assert.match(mod.reasonError("あ".repeat(171), "The reason"), /^The reason is too long/);
  assert.equal(mod.reasonError("a".repeat(512) + "  ", "The reason"), "");

  const { calls, $ } = page(() => Promise.resolve({ case: 1 }));
  mod.openCase("emb1qxyz", "warning", null);
  const dialog = $("mod-dialog");
  const [shown, note] = findAll(dialog, (node) => node.tag === "textarea");
  shown.value = "あ".repeat(171);
  await button(dialog, "Warn")[0].click();
  assert.equal(calls.length, 0);
  const alert = findAll(dialog, (node) => node.attributes.role === "alert")[0];
  assert.match(alert.textContent, /too long/);
  assert.equal(alert.hidden, false);
  shown.value = "Spam";
  note.value = "あ".repeat(171);
  await button(dialog, "Warn")[0].click();
  assert.equal(calls.length, 0);
  assert.match(alert.textContent, /^The note is too long/);

  mod.renderFile(FILE, null);
  await button($("mod-player"), "Lift")[0].click();
  findAll(dialog, (node) => node.tag === "textarea")[0].value = "é".repeat(257);
  await button(dialog, "Confirm")[0].click();
  assert.equal(calls.length, 0);
});

test("a log line says what was done and to whom", () => {
  const opened = (kind, duration_secs) => ({ what: { act: "opened", case: 7, kind, ember_id: "emb1qxyz", duration_secs } });
  assert.equal(mod.logLine(opened("ban", 604800)), "opened ban #7 on emb1qxyz for 7 days");
  assert.equal(mod.logLine(opened("ban")), "opened ban #7 on emb1qxyz, permanent");
  assert.equal(mod.logLine(opened("warning")), "opened warning #7 on emb1qxyz");
  assert.equal(mod.logLine(opened("mute", 3600)), "opened mute #7 on emb1qxyz for 1 hour");
  assert.equal(mod.logLine({ what: { act: "lifted", case: 7, kind: "ban", ember_id: "emb1qxyz" } }), "lifted ban #7 on emb1qxyz");
  assert.equal(mod.logLine({ what: { act: "set_aside_reports", ember_id: "emb1qxyz" } }), "set aside the reports of emb1qxyz");
  assert.equal(mod.logLine({ what: { act: "closed_room", room_id: "ab", name: "Casuals", creator: "emb1qxyz" } }), "closed room Casuals (owner emb1qxyz)");
  assert.equal(mod.logLine({ what: { act: "closed_room", room_id: "ab" } }), "closed room ab");
  assert.equal(mod.span(90), "90 seconds");
  assert.equal(mod.span(120), "2 minutes");
});

test("the log shows who, what, when and why, and Older adds the page before", async () => {
  const entry = (n) => ({ entry: n, at: 1764300000, by: "175928847299117001", reason: "Reason " + n,
    what: { act: "lifted", case: n, kind: "ban", ember_id: "emb1qxyz" } });
  const { calls, $ } = page(([, path]) => Promise.resolve(path.includes("before=")
    ? { entries: [entry(1)] }
    : { entries: [entry(3), entry(2)], next: 2 }));
  await mod.loadLog();
  const log = $("mod-log");
  let rows = log.children.filter((child) => child.attributes.class === "mod-row");
  assert.equal(rows.length, 2);
  assert.match(text(rows[0]), /^175928847299117001 lifted ban #3 on emb1qxyzReason 3/);
  await button(log, "Older")[0].click();
  assert.equal(calls.at(-1)[1], "/v1/moderation/log?before=2");
  rows = log.children.filter((child) => child.attributes.class === "mod-row");
  assert.deepEqual(rows.map((row) => text(row.children[0].children[1])), ["Reason 3", "Reason 2", "Reason 1"]);
  assert.equal(button(log, "Older").length, 0);
});
