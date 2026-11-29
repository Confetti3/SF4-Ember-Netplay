// The moderator panel's people: who a room admitted, players found by name,
// and the reports players filed. Loaded after moderation.js, whose lookUp,
// askReason, ago and errorText it uses. See docs/design/MODERATION.md.
"use strict";

const REASON_NAMES = { hate: "hate", harassment: "harassment", name: "name", spam: "spam", cheating: "cheating", other: "other" };

/** What a list calls a player: their card name, else their Discord name, else their Ember ID. */
function personName(person) {
  return person.name || person.discord_name || person.ember_id;
}

/** The lines under a player's name: who they are to the bridge. */
function personLines(person) {
  const lines = [];
  if (personName(person) !== person.ember_id) lines.push(person.ember_id);
  if (person.discord) lines.push("Discord " + (person.discord_name ? person.discord_name + " (" + person.discord + ")" : person.discord));
  else lines.push("No Discord account connected");
  return lines;
}

/** "hate ×2, spam": each reason reported and how often. */
function reasonsText(reasons) {
  return (reasons || []).map((reason) => {
    const name = REASON_NAMES[reason.reason_code] || reason.reason_code;
    return reason.count > 1 ? name + " ×" + reason.count : name;
  }).join(", ");
}

/** "3 players reported them" or "1 player reported them, 2 times". */
function reportersText(reported) {
  const players = reported.reporters === 1 ? "1 player" : reported.reporters + " players";
  return reported.reports > reported.reporters
    ? players + " reported them, " + reported.reports + " times"
    : players + " reported them";
}

/** Whether a search is long enough for the bridge to take it. */
function searchable(query) {
  const length = new TextEncoder().encode((query || "").trim()).length;
  return length >= 2 && length <= 64;
}

/** One player in a list, with what the list adds and its buttons. */
function personRow(person, extra, roomId, buttons) {
  return el("div", { class: "card-row mod-room" },
    el("div", {},
      el("div", { class: "name" }, personName(person), person.in_force ? [" ", el("span", { class: "status bad" }, "case in force")] : null),
      personLines(person).map((line) => el("div", { class: "small mod-id" }, line)),
      extra ? el("div", { class: "small" }, extra) : null),
    el("div", { class: "mod-room-actions" },
      el("button", { type: "button", class: "wd-btn", onclick: () => lookUp(person.ember_id, roomId) }, "Look up"),
      buttons || null));
}

async function loadReports() {
  let reported = [];
  try {
    reported = (await api("GET", "/v1/moderation/reports")).reported || [];
  } catch (error) {
    toast(errorText(error));
  }
  const now = Math.floor(Date.now() / 1000);
  fill($("mod-reports"), reported.length ? reported.map((entry) =>
    personRow(entry.player,
      reportersText(entry) + " · " + reasonsText(entry.reasons) + " · latest " + ago(entry.latest_at, now),
      entry.room_id,
      [
        el("button", { type: "button", class: "wd-btn", onclick: () => showRoomPlayers(entry.room_id, "the room of the latest report") }, "Room players"),
        el("button", { type: "button", class: "wd-btn", disabled: !canChange(),
          onclick: () => askReason("Set aside the reports of " + personName(entry.player), "Why nothing follows from them", (reason) =>
            api("POST", "/v1/moderation/reports/dismiss", { ember_id: entry.player.ember_id, reason }).then(() => { toast("Reports set aside.", true); loadReports(); })) }, "Set aside"),
      ])) : [el("p", { class: "note" }, "No open reports.")]);
}

/** The players a room admitted, under the rooms list. */
async function showRoomPlayers(roomId, roomName) {
  const box = $("mod-room-players");
  let players = [];
  try {
    players = (await api("GET", "/v1/moderation/rooms/" + encodeURIComponent(roomId) + "/players")).players || [];
  } catch (error) {
    toast(errorText(error));
    return;
  }
  const now = Math.floor(Date.now() / 1000);
  fill(box, [
    el("h3", { class: "wd-h" }, "Players admitted to " + roomName),
    el("p", { class: "note" }, "Everyone the bridge let into this room in the last seven days, latest first. Some may have left."),
    ...(players.length
      ? players.map((admitted) => personRow(admitted.player, "admitted " + ago(admitted.admitted_at, now), roomId))
      : [el("p", { class: "note" }, "Nobody was admitted to it in the last seven days.")]),
  ]);
  box.scrollIntoView({ block: "nearest" });
}

async function findPlayers(query) {
  const box = $("mod-found");
  if (!searchable(query)) {
    fill(box, [el("p", { class: "note" }, "Type at least two letters of a name, or a whole Discord or Ember ID.")]);
    return;
  }
  try {
    const players = (await api("GET", "/v1/moderation/players?q=" + encodeURIComponent(query.trim()))).players || [];
    fill(box, players.length
      ? players.map((person) => personRow(person))
      : [el("p", { class: "note" }, "No player's name or ID starts with that.")]);
  } catch (error) {
    toast(errorText(error));
  }
}

function wireModerationPeople() {
  $("mod-find-form").addEventListener("submit", (e) => { e.preventDefault(); findPlayers($("mod-find").value); });
  $("mod-refresh").addEventListener("click", loadReports);
}

// Node's test runner loads this file too (desk/test); a browser has no module.
if (typeof module !== "undefined") {
  module.exports = { personName, personLines, reasonsText, reportersText, searchable };
}
