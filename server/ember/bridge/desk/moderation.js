// The moderator panel: rooms and players, shown only to moderators.
// The bridge checks every call; the desk just asks politely.
// See docs/design/MODERATION.md.
"use strict";

const KINDS = [["warning", "Warn"], ["mute", "Mute"], ["timeout", "Timeout"], ["ban", "Ban"]];
const REASON_CODES = [["hate", "Hate"], ["harassment", "Harassment"], ["name", "Name"], ["spam", "Spam"], ["cheating", "Cheating"], ["other", "Other"]];

function durationChoices(kind) {
  if (kind === "warning") return [];
  if (kind === "mute" || kind === "timeout") {
    return [[3600, "1 hour"], [86400, "1 day"], [259200, "3 days"], [604800, "7 days"], [2592000, "30 days"]];
  }
  if (kind === "ban") {
    return [[604800, "7 days"], [2592000, "30 days"], [31536000, "1 year"], [0, "Permanent"]];
  }
  return [];
}

function caseBody(kind, emberId, reasonCode, reason, note, roomId, seconds) {
  const body = { kind, ember_id: emberId, reason_code: reasonCode, reason: reason.trim() };
  if (note && note.trim()) body.note = note.trim();
  if (roomId && roomId.trim()) body.room_id = roomId.trim();
  if (kind !== "warning" && seconds) body.duration_secs = seconds;
  return body;
}

/** The bridge's limit on a reason or a note, in UTF-8 bytes. */
const MAX_REASON_BYTES = 512;

/** Why `text` cannot be sent as the reason or note `what`, or "" when it
 * can. A textarea's maxlength counts characters, the bridge bytes. */
function reasonError(text, what) {
  if (new TextEncoder().encode(text.trim()).length <= MAX_REASON_BYTES) return "";
  return what + " is too long: at most " + MAX_REASON_BYTES + " bytes, fewer characters for accented or non-Latin text.";
}

/** A case's state as the bridge reports it. */
function caseStatus(record) {
  if (record.in_force) return "in force";
  if (record.lifted) return "lifted";
  return record.acknowledged_at ? "read" : "ended";
}

function when(seconds) {
  return new Date(seconds * 1000).toLocaleString();
}

function ago(seconds, now) {
  const diff = Math.max(0, now - seconds);
  if (diff < 60) return "just now";
  if (diff < 3600) return Math.floor(diff / 60) + " min ago";
  if (diff < 86400) return Math.floor(diff / 3600) + " h ago";
  return Math.floor(diff / 86400) + " d ago";
}

function standingLines(standing) {
  const lines = [];
  if (!standing.barred && !standing.warning && !standing.muted) lines.push("No case in force");
  if (standing.barred) {
    lines.push(standing.barred.until
      ? "Barred: " + standing.barred.kind + " #" + standing.barred.case + " until " + when(standing.barred.until)
      : "Barred: " + standing.barred.kind + " #" + standing.barred.case + " permanently");
  }
  if (standing.warning) lines.push("Unread warning #" + standing.warning.case);
  if (standing.muted) {
    lines.push(standing.muted.until
      ? "Muted #" + standing.muted.case + " until " + when(standing.muted.until)
      : "Muted #" + standing.muted.case);
  }
  lines.push(standing.conduct ? "Accepted code of conduct v" + standing.conduct : "Has not accepted the code of conduct");
  return lines;
}

/** A length of time as moderators pick them: "1 hour", "3 days". */
function span(seconds) {
  const units = [[86400, "day"], [3600, "hour"], [60, "minute"]];
  const [size, unit] = units.find(([size]) => seconds >= size && seconds % size === 0) || [1, "second"];
  const count = seconds / size;
  return count + " " + unit + (count === 1 ? "" : "s");
}

/** What one log entry did, and to whom, in a line: who did it is shown beside it. */
function logLine(entry) {
  const what = entry.what;
  if (what.act === "closed_room") {
    if (!what.name) return "closed room " + what.room_id;
    return "closed room " + what.name + (what.creator ? " (owner " + what.creator + ")" : "");
  }
  if (what.act === "set_aside_reports") return "set aside the reports of " + what.ember_id;
  const target = what.kind + " #" + what.case + " on " + what.ember_id;
  if (what.act === "lifted") return "lifted " + target;
  if (what.duration_secs) return "opened " + target + " for " + span(what.duration_secs);
  return "opened " + target + (what.kind === "ban" ? ", permanent" : "");
}

/** The toast for a case another moderator lifted first. */
function alreadyLifted(number, details) {
  return "Case #" + number + " was lifted already, by " + details.by + " on " + when(details.at) + ".";
}

function errorText(error) {
  if (error && error.status === 429) return "Too many changes; wait a few minutes.";
  // A refusal with a reason of its own says why; a bare one is a session the bridge takes no changes from.
  if (error && error.status === 403 && !error.reason) return "Only a moderator signed in with Discord on /mod, or on a desk opened from Ember, can do that.";
  return error && error.message ? error.message : String(error);
}

/** The moderation tools, for a desk the bridge says is a moderator's. */
function offerModeration() {
  $("moderation-open").hidden = !(desk.session && desk.session.moderator);
}

/** Whether the bridge takes a moderator's changes from this session. */
function canChange() {
  return !!(desk.session && desk.session.moderation_changes);
}

/** The moderators' own page (/mod), signed in with Discord. */
const onModerationPage = typeof location !== "undefined" && location.pathname === "/mod";

/** The moderators' page: their Discord sign-in, then straight to the panel. */
async function startModeration() {
  try {
    desk.session = await api("GET", "/web/session");
  } catch (error) {
    desk.session = null;
    if (error.status !== 401) toast(error.message);
  }
  if (!(desk.session && desk.session.moderator)) {
    show("mod-signed-out");
    $("mod-not-moderator").hidden = !desk.session;
    return;
  }
  await openModeration();
}

/** Whether a case would take effect: the bridge's public rooms check players. */
function casesTakeEffect() {
  return !!(desk.session && desk.session.cases);
}

async function openModeration() {
  show("moderation");
  $("moderation-site-only").hidden = canChange();
  $("moderation-ember-only").hidden = !(casesTakeEffect() && desk.session.cases_follow === "ember_id");
  await Promise.all([loadRooms(), loadLog(), loadReports()]);
}

/** The log's rows shown, newest first. */
let logRows = [];

/** The moderation log, newest first: a fresh first page, or the page
 * before entry `before` added below the entries shown. */
async function loadLog(before) {
  let page = { entries: [] };
  try {
    page = await api("GET", "/v1/moderation/log" + (before ? "?before=" + before : ""));
  } catch (error) {
    toast(errorText(error));
    return;
  }
  const rows = page.entries.map((entry) =>
    el("div", { class: "mod-row" },
      el("div", {},
        el("div", {}, el("b", {}, entry.by), " " + logLine(entry)),
        el("div", {}, entry.reason),
        el("div", { class: "small" }, when(entry.at)))));
  logRows = (before ? logRows : []).concat(rows);
  const more = page.next
    ? el("button", { type: "button", class: "wd-btn", onclick: () => loadLog(page.next) }, "Older")
    : null;
  fill($("mod-log"), logRows.length ? logRows : el("p", { class: "note" }, "Moderators have done nothing yet."), more);
}

async function loadRooms() {
  let rooms = [];
  try {
    rooms = (await api("GET", "/v1/moderation/rooms")).rooms || [];
  } catch (error) {
    toast(errorText(error));
  }
  const now = Math.floor(Date.now() / 1000);
  const box = $("mod-rooms");
  fill(box, rooms.length ? rooms.map((room) => {
    return el("div", { class: "mod-row" },
      el("div", {},
        el("div", { class: "name" }, room.name),
        el("div", {}, "Owner: ", el("b", {}, room.host_name || room.creator)),
        room.host_name ? el("div", { class: "small mod-id" }, room.creator) : null,
        el("div", { class: "small" }, room.members + " in room · opened " + ago(room.created_at, now))),
      el("div", { class: "mod-row-actions" },
        el("button", { type: "button", class: "wd-btn", onclick: () => openFile(room.creator, room.room_id) }, "Look up owner"),
        el("button", { type: "button", class: "wd-btn", onclick: () => showRoomPlayers(room.room_id, room.name) }, "Players"),
        closeButton(room)));
  }) : [el("p", { class: "note" }, "No public rooms are open.")]);
}

/** The Close room button for `room` (a `ModeratedRoom`): it asks why, closes
 * the room, and shows the rooms and its owner's file again. */
function closeButton(room) {
  const owner = room.host_name ? room.host_name + " (" + room.creator + ")" : room.creator;
  const close = (reason) => api("POST", "/v1/moderation/rooms/" + encodeURIComponent(room.room_id) + "/close", { reason })
    .then(() => { toast("Room closed.", true); loadRooms(); lookUp(room.creator, room.room_id); });
  return el("button", { type: "button", class: "wd-btn danger", disabled: !canChange(),
    onclick: () => askReason("Close room " + room.name + " (owner " + owner + ")", "Why it is closed (moderators only)", close) }, "Close room");
}

/** What a mute does today, said wherever one is offered. */
const MUTE_NOTE = "A mute blocks creating rooms and, in rooms of Ember 1.7.0 or newer, the player's chat.";

/** Brings what a list's button just filled into view and moves the keyboard
 * there: the answer may sit a screen or more below the button. */
function reveal(box) {
  box.scrollIntoView({ block: "start" });
  box.focus({ preventScroll: true });
}

/** Shows the file of `emberId`, or that there is none, where the player's
 * file goes; `roomId` is the room a case opened from it would name. Says
 * whether it showed either: a failure is a message and changes nothing. */
async function lookUp(emberId, roomId) {
  emberId = (emberId || "").trim();
  if (!emberId) return false;
  $("mod-player-id").value = emberId;
  try {
    renderFile(await api("GET", "/v1/moderation/players/" + encodeURIComponent(emberId)), roomId);
  } catch (error) {
    if (!error || error.status !== 404) {
      toast(errorText(error));
      return false;
    }
    fill($("mod-player"), [el("p", { class: "note" }, "No player has that Ember ID.")]);
  }
  return true;
}

/** A moderator asked for a player's file: it is shown and brought to them.
 * A file shown again after a change made from it stays where it is. */
async function openFile(emberId, roomId) {
  if (await lookUp(emberId, roomId)) reveal($("mod-player"));
}

/** A player's Steam profile, from the Steam ID they proved. */
function steamProfile(steamId) {
  return "https://steamcommunity.com/profiles/" + encodeURIComponent(steamId);
}

/** The Steam account a player proved, linked to its profile in a new tab. */
function steamLine(steamId) {
  if (!steamId) return "No Steam account proved";
  return el("a", { href: steamProfile(steamId), target: "_blank", rel: "noopener noreferrer" }, "Steam " + steamId);
}

function renderFile(file, roomId) {
  const statusChip = (record) =>
    el("span", { class: "status " + (record.in_force ? "bad" : "ok") }, caseStatus(record));
  const caseRow = (record) => {
    const force = record.in_force;
    return el("div", { class: "mod-row" },
      el("div", {},
        el("div", {}, el("b", {}, "#" + record.case), " ", statusChip(record), " " + record.kind + " · " + record.reason_code),
        el("div", {}, record.reason),
        record.note ? el("div", { class: "small" }, "Note: " + record.note) : null,
        el("div", { class: "small" }, "by " + record.issued_by + " · " + when(record.issued_at)),
        record.until ? el("div", { class: "small" }, "until " + when(record.until))
          : record.kind === "ban" ? el("div", { class: "small" }, "permanent") : null,
        record.acknowledged_at ? el("div", { class: "small" }, "read " + when(record.acknowledged_at)) : null,
        record.lifted ? el("div", { class: "small" }, "lifted by " + record.lifted.by + " · " + when(record.lifted.at) + ": " + record.lifted.reason) : null),
      force ? el("div", { class: "mod-row-actions" }, el("button", { type: "button", class: "wd-btn", disabled: !canChange(),
        onclick: () => askReason("Lift case #" + record.case, "Why it is lifted", (reason) => liftCase(record.case, reason).then(() => lookUp(file.ember_id, roomId))) }, "Lift")) : null);
  };
  fill($("mod-player"), [
    el("div", { class: "wd-card" },
      el("h3", { class: "wd-h" }, "Player file"),
      el("div", { class: "name mod-id" }, file.ember_id),
      el("div", { class: "small" }, file.discord ? "Discord " + file.discord : "No Discord account connected"),
      el("div", { class: "small" }, steamLine(file.steam)),
      el("ul", { class: "standing" }, standingLines(file.standing || {}).map((line) => el("li", {}, line))),
      file.room
        ? el("div", { class: "mod-row" },
          el("div", {},
            el("div", {}, "Open room: ", el("b", {}, file.room.name)),
            el("div", { class: "small" }, file.room.members + " in room · a case does not close it")),
          el("div", { class: "mod-row-actions" }, closeButton(file.room)))
        : null,
      ...(casesTakeEffect()
        ? [el("div", { class: "wd-row kinds" }, KINDS.map(([kind, label]) =>
          el("button", { type: "button", class: "wd-btn" + (kind === "ban" ? " danger" : ""), disabled: !canChange(),
            onclick: () => openCase(file.ember_id, kind, roomId) }, label))),
        el("p", { class: "small" }, MUTE_NOTE)]
        : [el("p", { class: "note" }, "Cases are off on this bridge: its public rooms let every player in. You can still close rooms.")])),
    el("h4", { class: "wd-h" }, "Cases"),
    // `fill` flattens one level: the rows go in as children, not as a list.
    ...((file.cases && file.cases.length)
      ? file.cases.map(caseRow)
      : [el("p", { class: "note" }, "No cases.")]),
  ]);
}

/** Runs `work` for a click on `button`, which stays disabled until it ends,
 * so a second click while a change is sent sends nothing. */
async function sending(button, work) {
  if (button.disabled) return;
  button.disabled = true;
  try {
    await work();
  } finally {
    button.disabled = false;
  }
}

/** Lifts case `number`. One another moderator lifted first is not an error
 * to fix in the dialog: the toast says who lifted it and when. */
async function liftCase(number, reason) {
  try {
    await api("POST", "/v1/moderation/cases/" + number + "/lift", { reason });
    toast("Case lifted.", true);
  } catch (error) {
    if (error.reason !== "already_lifted") throw error;
    toast(alreadyLifted(number, error.details));
  }
}

/** The dialog moderators act in, and its error line. */
function actDialog() {
  return { box: $("mod-dialog"), error: el("p", { class: "code-error", role: "alert", hidden: true }) };
}

function showError(error, text) {
  error.textContent = text;
  error.hidden = false;
}

function openCase(emberId, kind, roomId) {
  const { box, error } = actDialog();
  const kindLabel = (KINDS.find(([k]) => k === kind) || [kind, kind])[1];
  const code = el("select", { class: "wd-input" }, REASON_CODES.map(([value, label]) => el("option", { value }, label)));
  const text = el("textarea", { class: "wd-input", maxlength: "512", rows: "3", required: "" });
  const note = el("textarea", { class: "wd-input", maxlength: "512", rows: "3" });
  const fields = [
    el("h2", { class: "wd-h mod-id", id: "mod-dialog-title" }, kindLabel + " " + emberId),
    el("label", { class: "wd-field" }, "Reason", code),
    el("label", { class: "wd-field" }, "Shown to the player", text),
    el("label", { class: "wd-field" }, "Note for moderators (optional)", note),
  ];
  const choices = durationChoices(kind);
  let duration = null;
  if (choices.length) {
    duration = el("select", { class: "wd-input" }, choices.map(([seconds, label]) => el("option", { value: String(seconds) }, label)));
    fields.push(el("label", { class: "wd-field" }, "How long", duration));
  }
  if (kind === "mute") fields.push(el("p", { class: "note" }, MUTE_NOTE));
  if (roomId) fields.push(el("div", { class: "small" }, "In room " + roomId));
  fields.push(error);
  // One key for everything this dialog sends: the bridge answers a repeat
  // with the case the first opened.
  const key = crypto.randomUUID();
  const confirm = el("button", { type: "button", class: "wd-btn primary" }, kindLabel);
  confirm.addEventListener("click", () => {
    if (!text.value.trim()) {
      showError(error, "Write what the player is told.");
      return;
    }
    const tooLong = reasonError(text.value, "What the player is told") || reasonError(note.value, "The note");
    if (tooLong) {
      showError(error, tooLong);
      return;
    }
    const seconds = duration ? Number(duration.value) : 0;
    return sending(confirm, async () => {
      try {
        const body = caseBody(kind, emberId, code.value, text.value, note.value, roomId, seconds);
        const answer = await api("POST", "/v1/moderation/cases", body, { "Idempotency-Key": key });
        box.close();
        toast("Case #" + answer.case + " opened.", true);
        lookUp(emberId, roomId);
      } catch (error2) {
        showError(error, errorText(error2));
      }
    });
  });
  fill(box, [...fields, el("div", { class: "wd-row" }, el("button", { type: "button", class: "wd-btn", onclick: () => box.close() }, "Cancel"), confirm)]);
  box.showModal();
}

async function askReason(title, label, act) {
  const { box, error } = actDialog();
  const text = el("textarea", { class: "wd-input", maxlength: "512", rows: "3", required: "" });
  const confirm = el("button", { type: "button", class: "wd-btn primary" }, "Confirm");
  confirm.addEventListener("click", () => {
    if (!text.value.trim()) {
      showError(error, "Write a reason.");
      return;
    }
    const tooLong = reasonError(text.value, "The reason");
    if (tooLong) {
      showError(error, tooLong);
      return;
    }
    return sending(confirm, async () => {
      try {
        await act(text.value.trim());
        box.close();
      } catch (error2) {
        showError(error, errorText(error2));
      }
    });
  });
  fill(box, [
    el("h2", { class: "wd-h mod-id", id: "mod-dialog-title" }, title),
    el("label", { class: "wd-field" }, label, text),
    error,
    el("div", { class: "wd-row" }, el("button", { type: "button", class: "wd-btn", onclick: () => box.close() }, "Cancel"), confirm),
  ]);
  box.showModal();
}

function wireModeration() {
  $("moderation-open").addEventListener("click", openModeration);
  $("mod-refresh").addEventListener("click", () => Promise.all([loadRooms(), loadLog()]));
  $("mod-player-form").addEventListener("submit", (e) => { e.preventDefault(); openFile($("mod-player-id").value); });
}

// Node's test runner loads this file too (desk/test); a browser has no module.
if (typeof module !== "undefined") {
  module.exports = { KINDS, REASON_CODES, durationChoices, caseBody, caseStatus, ago, standingLines, errorText, openCase, renderFile, lookUp, openFile, steamProfile, steamLine, span, logLine, alreadyLifted, liftCase, loadLog, MUTE_NOTE, reasonError };
}
