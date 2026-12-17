// needs: site game
// Opens an Ember link: a room invitation (/j#CODE for SF4 Ember, /v#CODE for
// SFV Ember, /x#CODE for SFxT Ember), a tournament match (/m#BRIDGE/MATCH), a
// public room of a service (/r#BRIDGE/ROOM), or, at /start, tells a player new
// to Ember how to get it
// and connect Discord for tournament sites. A site that names its service
// (/start#BRIDGE) gets a button that opens Ember's Connect Discord screen for
// it, and one that also gives its own name (/start#BRIDGE/NAME) is named to
// the player: a name of 1 to 40 letters, digits, spaces and . ' & -, starting
// with a letter or digit (SITE), is shown as text, and any other is dropped.
// It reads the link from the URL
// fragment, which is never sent to the server. Its one request asks whether
// a match is over (/link/BRIDGE/MATCH, which nginx hands to that bridge), and
// a match that is over shows that instead of opening Ember, so a link left
// from an earlier match sends nobody back to it. The answer also names the
// match's game: an SFV match opens SFV Ember (ember-sfv:) and an SFxT match
// opens SFxT Ember (ember-sfxt:), never by itself. A public room's or match's
// game comes from the bridge that serves it: SF4 Ember's two bridges are
// known here, and SFV Ember's and SFxT Ember's own bridges name themselves
// in /rooms-sfv.json and /rooms-sfxt.json. A bridge this page cannot identify
// is not guessed to be SF4's: the page offers nothing to open instead.
// It offers the ember: link on the player's click, and opens it by itself only
// for a match (/m) in a browser where Ember has opened from a match page that
// named the same required version: a browser without Ember's handler would
// otherwise replace this page with an error, and an older Ember would open a
// match it cannot play. Until then a match page leads with Update Ember.
// That memory is one flag in this browser's storage, never a link.
// On a phone or tablet it offers neither Ember nor its download, only the link
// to take to the PC.
// A link naming the staging bridge offers Nightly, the only Ember that trusts it.
(function () {
  'use strict';
  var site = window.EmberSite;
  var ALPHABET = '0123456789ABCDEFGHJKMNPQRSTVWXYZ';
  // brg_ or emt_ and a lowercase version 4 UUID, as the bridge writes them.
  var ID = /^[a-z]{3}_[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/;
  // A public room's ID: 16 bytes in lowercase hex, as the bridge writes it.
  var ROOM = /^[0-9a-f]{32}$/;
  // A site's name on its connect link: letters, digits, spaces and . ' & -.
  var SITE = /^[\p{L}\p{N}][\p{L}\p{N} .'&-]{0,39}$/u;
  var STAGING_BRIDGE = 'brg_1195478b-ac7e-4bc9-90af-c74eac5c747b';
  var PRODUCTION_BRIDGE = 'brg_0dbc0598-2312-4ce3-9df8-e160330565e6';
  // How long a match page waits to learn whether the match is over before it
  // opens Ember anyway. A later answer that it is over still shows.
  var OVER_WAIT_MS = 3000;
  var OVER_TITLE = 'This match is over';
  var OVER_LEAD = 'This match has ended, so its link no longer opens it. If you have another match to play, ' +
    'open the newest match link from your tournament site.';
  var games = window.EmberGame;
  // Nightly builds are pre-releases, so the repository has no latest release.
  var NIGHTLY_DOWNLOAD = 'https://github.com/Confetti3/SF4-Ember-Netplay-Nightly/releases';
  var VERSION_NOTE = 'Public rooms and tournaments need Ember 1.1.0 or newer.';
  var NIGHTLY_NOTE = 'This link is for Ember\'s staging bridge, which only Ember Nightly 1.4.0 or newer opens. ' +
    'Download the newest Nightly at the top of the list.';
  var STABLE_VERSION = site.STABLE_VERSION;
  // How long the page waits after Open in Ember before it guesses Ember did not open.
  var OPEN_WAIT_MS = 2000;
  // How long after that click Ember taking focus still counts as Ember opening:
  // a first launch waits for the browser's prompt and the launcher to start.
  var RECORD_WAIT_MS = 15000;
  // Set once Ember took focus right after Open in Ember on this page: the
  // version a match page asked for, or 1 from any other page.
  var OPENED_KEY = 'ember.opened';
  var PHONE_FALLBACK_TITLE = 'Open it on your PC';
  var AUTO_AFTER = 'Ember opened from this browser before, so this page opens it for you. If nothing happens, choose Open in Ember. ' +
    'If Ember says your version differs from your opponent\'s, choose Update.';

  // One entry per game. Everything this page says, offers and opens is chosen
  // by the game its link belongs to, never by a query argument or a default.
  // `app` is the name in a sentence ("Ember joins the room"), `name` the full
  // product name; `offersDownload` is an Ember installer this page knows how
  // to describe; `auto` is SF4 Ember's remembered browser handler.
  var setup = {
    usf4: { auto: true, offersDownload: true, platform: 'Windows or Linux',
      requires: 'Ultra Street Fighter IV on Steam, on Windows or through Proton on Linux or Steam Deck',
      install: 'Unzip it anywhere and start Launcher.exe once.',
      matchLookup: function (found) { return '/link/' + found.bridge + '/' + found.match; } },
    sfv: { auto: false, offersDownload: false, platform: 'Windows', install: 'Start the SFV Ember launcher once.',
      matchLookup: function (found) { return '/link-sfv/' + found.match; } },
    sfxt: { auto: false, offersDownload: true, platform: 'Windows',
      requires: 'Street Fighter X Tekken with Complete PC Fix v1.2 on Windows',
      install: 'Unzip it into its own folder and start sfxt-ember-launcher.exe once.',
      matchLookup: function (found) { return '/link-sfxt/' + found.match; } }
  };
  // The rooms lists other than SF4 Ember's own: each names its bridge
  // (`bridge_id`) and its game. A bridge listed there is never guessed to be
  // SF4's when its game's page asks for a link.
  var CATALOGUES = Object.values(games.games).filter(function (product) { return product.key !== 'usf4'; });

  // The canonical 12-symbol room code, or null. Same rules as the game:
  // dashes and spaces ignored, any case, O read as 0 and I or L as 1.
  function parseCode(text) {
    var raw;
    try { raw = decodeURIComponent(String(text || '')); } catch (error) { return null; }
    if (raw.length > 64) return null;
    var code = '';
    for (var i = 0; i < raw.length; i++) {
      var symbol = raw.charAt(i).toUpperCase();
      if (symbol === '-' || symbol === ' ') continue;
      if (symbol === 'O') symbol = '0';
      else if (symbol === 'I' || symbol === 'L') symbol = '1';
      if (ALPHABET.indexOf(symbol) < 0 || code.length === 12) return null;
      code += symbol;
    }
    return code.length === 12 ? code.slice(0, 4) + '-' + code.slice(4, 8) + '-' + code.slice(8) : null;
  }

  // A room invitation: the same code on three pages, one per Ember game.
  // /j is SF4 Ember's, /v SFV Ember's and /x SFxT Ember's.
  function room(path, fragment) {
    var page = '/' + path.split('/')[1];
    var product = games.invitation(page);
    if (!product) return null;
    var typed = path.slice(page.length).replace(/^\//, '');
    var code = parseCode(fragment) || parseCode(typed);
    if (!code) return null;
    // A code typed into the path moves into the fragment, out of later requests.
    if (typed && history.replaceState) history.replaceState(null, '', page + '#' + code);
    return shape({ kind: 'invite', code: code }, product.key);
  }

  // A tournament match: the bridge and match the site's link names. Its game
  // is the bridge's, found by resolveBridge().
  function match(path, fragment) {
    var parts = fragment.replace(/\/$/, '').split('/');
    if (path.replace(/\/$/, '') !== '/m' || parts.length !== 2 || !ID.test(parts[0]) || !ID.test(parts[1]) ||
      parts[0].slice(0, 4) !== 'brg_' || parts[1].slice(0, 4) !== 'emt_') return null;
    return { kind: 'match', bridge: parts[0], match: parts[1] };
  }

  // A public room: the service and room a bot or site's link names. Its game
  // is the bridge's, found by resolveBridge().
  function publicRoom(path, fragment) {
    var parts = fragment.replace(/\/$/, '').split('/');
    if (path.replace(/\/$/, '') !== '/r' || parts.length !== 2 || !ID.test(parts[0]) || parts[0].slice(0, 4) !== 'brg_' ||
      !ROOM.test(parts[1])) return null;
    return { kind: 'room', bridge: parts[0], room: parts[1].toLowerCase() };
  }

  // What the page says and opens for a link of `game`: its own Ember link
  // scheme, its own words and steps, its own download. Called again when a
  // bridge's answer names another game, so only the product's fields remain.
  function shape(found, game) {
    var p = games.games[game];
    found.game = p.key;
    found.need = null;
    found.needText = null;
    found.update = null;
    found.updateHow = null;
    if (found.kind === 'invite') {
      found.title = 'Join an ' + p.app + ' room';
      found.lead = 'Someone invited you to an ' + p.name + ' room.';
      found.ember = p.scheme + '://join/' + found.code;
      found.link = 'https://embernetplay.link' + p.invitePage + '#' + found.code;
      found.after = p.app + ' joins the room. Your browser may ask first whether to open ' + p.app + '.';
      found.steps = ['Start ' + p.name + '.', 'Choose <strong>Online play</strong>, then <strong>Join room</strong>.',
        'Choose <strong>Paste invitation</strong>, then <strong>Join room</strong>.'];
      found.lasts = 'The link works while the room is open. If it stops working, ask the host for a new one.';
    } else if (found.kind === 'room') {
      found.title = 'Join a public room';
      found.lead = 'Someone invited you to a public room in ' + p.name + '.';
      found.code = null;
      found.ember = p.scheme + '://room/open?bridge=' + found.bridge + '&room=' + found.room;
      found.link = 'https://embernetplay.link/r#' + found.bridge + '/' + found.room;
      found.after = p.app + ' opens Public rooms and asks to join this room. Your browser may ask first whether to open ' + p.app + '.';
      found.steps = ['Start ' + p.name + '.', 'Choose <strong>Online play</strong>, then <strong>Public rooms</strong>.',
        'Choose <strong>Paste room link</strong>.'];
      found.lasts = 'You need an Ember ID, and the room must still be open. Anyone with an Ember ID can join a public room, so it is safe to share this link.';
    } else if (found.kind === 'match') {
      found.title = 'Play your tournament match';
      found.lead = 'Your tournament match is ready to play in ' + p.name + '.';
      found.code = null;
      found.ember = p.scheme + '://tournament/open?bridge=' + found.bridge + '&match=' + found.match;
      found.link = 'https://embernetplay.link/m#' + found.bridge + '/' + found.match;
      found.after = p.app + ' opens the match on its Tournament matches screen; press Play there. Your browser may ask first whether to open ' + p.app + '.';
      found.steps = ['Start ' + p.name + '.',
        'Choose <strong>Online play</strong>, then <strong>Ember ID</strong>, then <strong>Tournament matches</strong>.',
        'Choose <strong>Paste match link</strong>, then <strong>Play</strong>.'];
      found.lasts = 'Only the two players in this match can play it, so it is safe to share this link with them.';
      // Ember's own version help is SF4 Ember's: staging is Nightly, the
      // stable bridge wants the newest stable, and no other game is asked.
      if (p.key === 'usf4') {
        var staging = found.bridge === STAGING_BRIDGE;
        found.need = staging ? 'nightly' : STABLE_VERSION;
        found.needText = staging ? 'Both players need the same Ember Nightly. If Ember says yours differs from your opponent\'s, update it.' :
          'Both players need the same Ember version. If Ember says yours differs from your opponent\'s, update it. Ember shows its version in the corner of Home.';
        found.update = staging ? 'Get the newest Nightly' : 'Get the newest Ember';
        found.updateHow = staging ? 'In Ember Nightly: Help & about, then Check for updates.' :
          'Or update inside Ember: Help & about, then Check for updates, then Exit and open updater, then Download and install. Then come back and choose Open in Ember.';
      }
    }
    return found;
  }

  function copy(text, done) {
    site.copy(document.getElementById('status'), text, done, 'Select the address in the address bar and copy it.', true);
  }
  function appOf(found) {
    return games.games[found.game].app;
  }

  // Where a tournament site sends a player it could not find.
  var GETTING_STARTED = {
    kind: 'start', game: 'usf4',
    title: 'Play tournaments with Ember',
    lead: 'SF4 Ember Netplay plays Ultra Street Fighter IV tournament matches online. Get it, then connect the Discord account you signed up for the tournament with.'
  };

  // The site's name from its connect link, or null.
  function siteName(text) {
    var name;
    try { name = decodeURIComponent(text); } catch (error) { return null; }
    return SITE.test(name) ? name : null;
  }

  // The same, from a site that names its service: Ember opens Connect Discord
  // for it and walks the player through each step.
  function connect(fragment) {
    var parts = fragment.replace(/\/$/, '').split('/');
    var bridge = parts[0];
    if (!ID.test(bridge) || bridge.slice(0, 4) !== 'brg_' || parts.length > 2) return null;
    var site = parts.length === 2 ? siteName(parts[1]) : null;
    // An older Ember's Paste link takes a connect link only without the
    // name, so the address bar keeps the link a player may copy from it.
    if (parts.length === 2 && history.replaceState) history.replaceState(null, '', '/start#' + bridge);
    var finder = site || 'The tournament you signed up for';
    return {
      kind: 'connect',
      game: 'usf4',
      bridge: bridge,
      title: 'Connect Discord to Ember',
      lead: finder + ' finds you by your Discord account. Connect it to Ember in a few steps.',
      code: null,
      ember: 'ember://discord/connect?bridge=' + bridge,
      link: 'https://embernetplay.link/start#' + bridge,
      after: 'Ember sets itself up and opens Discord in your browser. Approve there with the Discord account you use on ' +
        (site || 'the tournament site') + ', then go back to ' + (site || 'it') + '. Your browser may ask first whether to open Ember.',
      fallback: 'That happens when Ember has not been started on this PC yet, on Linux or Steam Deck, or when your browser blocks it. Copy the link and paste it into Ember instead, so it connects Discord for ' +
        (site || 'your tournament') + ':',
      steps: ['Start SF4 Ember Netplay.',
        'Choose <strong>Online play</strong>, then <strong>Ember ID</strong>, then <strong>Discord</strong>.',
        'Choose <strong>Paste link</strong>, then approve in Discord.'],
      lasts: 'Discord is optional in Ember. ' + (site ? site + ' needs it to find you.' :
        'Tournament sites that find players by Discord account, such as BluMint, need it.')
    };
  }

  // Puts a product's words, download and install steps on the page's own
  // elements. Called for every link, so a link changed in an open tab never
  // keeps another game's words.
  function paint(p) {
    var byId = function (id) { return document.getElementById(id); };
    var info = setup[p.key];
    var open = 'Open in ' + p.app;
    byId('open').textContent = open;
    byId('phone').hidden = !PHONE;
    byId('phone').textContent = 'Open this link on the ' + info.platform + ' PC where you play ' + p.name + '.';
    byId('get').hidden = !info.offersDownload || PHONE;
    if (info.offersDownload) {
      byId('get-title').textContent = "Don't have " + p.app + ' yet?';
      byId('requires').textContent = 'You need ' + info.requires + '.';
      byId('download').href = p.download;
      byId('download').textContent = 'Download ' + p.name;
      byId('install-step').textContent = info.install;
      byId('come-back').hidden = false;
      byId('come-back').textContent = 'Come back to this page and choose ' + open + '.';
    }
    byId('not-opened-lead').textContent = "Didn't " + p.app + ' open? It may not be set up on this PC yet.';
    byId('not-opened-how').textContent = info.install + ' Then choose ' + open + ' again.';
    byId('not-opened-download').textContent = 'Download ' + p.name;
    byId('not-opened-download').href = p.download;
    byId('not-opened-download').hidden = !info.offersDownload;
    byId('fallback-title').textContent = 'If ' + p.app + ' does not open';
    byId('fallback-lead').textContent = (p.key === 'usf4' ? 'On Linux or Steam Deck, use a copy of the link. ' : '') +
      'If your browser blocks the game, copy the link and paste it into ' + p.app + ' instead:';
    byId('version').textContent = VERSION_NOTE;
    byId('version').hidden = true;
  }

  // Every element a variant may change, put back as the HTML has it, so a
  // link changed in an open tab draws from a clean page.
  var current = null;
  function reset() {
    var byId = function (id) { return document.getElementById(id); };
    ['page', 'missing', 'link', 'fallback', 'tournaments', 'code', 'copy-code', 'version', 'not-opened', 'need', 'update',
      'update-how'].forEach(function (id) {
      byId(id).hidden = true;
    });
    byId('open').classList.add('primary');
    byId('update').classList.remove('primary');
    byId('tournaments-title').textContent = TOURNAMENTS_TITLE;
    clearTimeout(openTimer);
    clearTimeout(recordTimer);
    recording = false;
    byId('title').textContent = 'Open in Ember';
    byId('status').textContent = '';
    byId('open').href = '#';
    ['lead', 'after', 'lasts', 'code', 'steps', 'need', 'update', 'update-how'].forEach(function (id) { byId(id).textContent = ''; });
    document.title = 'Open in Ember';
    current = null;
  }

  function render() {
    reset();
    var fragment = location.hash.replace(/^#/, '');
    var path = location.pathname.replace(/\/$/, '');
    var found = path === '/start' ? connect(fragment) || GETTING_STARTED :
      path.indexOf('/m') === 0 ? match(path, fragment) :
      path.indexOf('/r') === 0 ? publicRoom(path, fragment) : room(path, fragment);
    if (!found) {
      if (games.key() !== 'usf4') games.set('usf4');
      document.getElementById('missing').hidden = false;
      return;
    }
    current = found;
    // Invitations and /start name their game in the path, or are SF4 Ember's.
    // A room or match gets its game from its bridge before anything is
    // offered; until then, or when the bridge cannot be identified, the page
    // offers nothing to open rather than guessing another game.
    if (found.kind === 'room' || found.kind === 'match') resolveBridge(found);
    else draw(found)();
  }

  // Shows what found offers, and returns what to do once it shows: open a
  // match by itself, or nothing.
  function draw(found) {
    var product = games.games[found.game];
    var sf4 = product.key === 'usf4';
    paint(product);
    games.set(product.key);
    document.title = found.title;
    document.getElementById('title').textContent = found.title;
    document.getElementById('lead').textContent = found.lead;
    document.getElementById('page').hidden = false;
    // SF4 Ember's version note belongs to SF4 Ember's rooms, matches and
    // Connect Discord only; its download buttons are SF4 Ember's too. SFV
    // Ember keeps its own page without them; SFxT Ember has its own download.
    document.getElementById('version').hidden = !sf4 || found.kind === 'invite';
    if (found.bridge === STAGING_BRIDGE) {
      document.getElementById('version').textContent = NIGHTLY_NOTE;
      document.getElementById('download').href = NIGHTLY_DOWNLOAD;
      document.getElementById('not-opened-download').href = NIGHTLY_DOWNLOAD;
    }
    if (!found.ember) {
      document.getElementById('get-title').textContent = 'Get Ember';
      document.getElementById('come-back').hidden = true;
      document.getElementById('tournaments').hidden = false;
      if (PHONE) document.getElementById('tournaments-title').textContent = 'Connect Discord on your PC';
      return function () {};
    }
    document.getElementById('after').textContent = found.after;
    document.getElementById('lasts').textContent = found.lasts;
    document.getElementById('open').href = found.ember;
    // The steps are this page's own fixed text.
    document.getElementById('steps').innerHTML = found.steps.map(function (step) { return '<li>' + step + '</li>'; }).join('');
    if (found.fallback) document.getElementById('fallback-lead').textContent = found.fallback;
    if (found.code) {
      var code = document.getElementById('code');
      code.textContent = found.code;
      code.hidden = false;
      document.getElementById('copy-code').hidden = false;
    }
    document.getElementById('fallback').hidden = false;
    if (PHONE) {
      document.getElementById('fallback-title').textContent = PHONE_FALLBACK_TITLE;
      document.getElementById('fallback-lead').textContent = (found.needText ? found.needText + ' ' : '') +
        'Send the link to yourself, then open it on your PC or paste it into ' + product.app + ' there:';
      return function () {};
    }
    document.getElementById('link').hidden = false;
    if (found.need) showNeed(found);
    // A match opens by itself once per link while this page is open, and only
    // where SF4 Ember opened before from a match page asking for the same
    // version. No other product's link uses SF4 Ember's handler memory.
    if (found.kind !== 'match' || !setup[product.key].auto || !found.need || found.link === autoOpened || rememberedOpen() !== found.need) return function () {};
    return function () {
      if (current !== found) return;
      autoOpened = found.link;
      document.getElementById('after').textContent = AUTO_AFTER;
      location.href = found.ember;
    };
  }

  // A room or match whose bridge is not one of the site's three bridges: no
  // game is assumed, so nothing is offered to open. The next link drawn
  // replaces this page.
  function drawUnknown() {
    if (games.key() !== 'usf4') games.set('usf4');
    current = null;
    document.title = 'We could not check this link';
    document.getElementById('title').textContent = 'We could not check this link';
    document.getElementById('lead').textContent = 'We could not tell which Ember game this link is for. It may be a link for ' +
      'another game, or its room list is not available right now. Check the link, or try again in a moment.';
    document.getElementById('page').hidden = false;
    ['phone', 'link', 'fallback', 'get', 'tournaments'].forEach(function (id) { document.getElementById(id).hidden = true; });
  }

  // Which game is the bridge `bridge`: done(game) once, with sfv or sfxt when
  // one of the other games' room lists names that bridge, else null. The
  // lists are the site's own cached proxies, on this server.
  function catalogueGame(bridge, done) {
    var left = CATALOGUES.length;
    var settled = false;
    var timer = setTimeout(function () { finish(null); }, OVER_WAIT_MS);
    function finish(game) {
      if (settled) return;
      settled = true;
      clearTimeout(timer);
      done(game);
    }
    CATALOGUES.forEach(function (entry) {
      fetch(entry.list, { cache: 'no-store', credentials: 'omit' })
        .then(function (response) { return response.ok ? response.json() : null; })
        .then(function (body) {
          if (body && body.bridge_id === bridge) finish(entry.key);
          else if (--left === 0) finish(null);
        }, function () { if (--left === 0) finish(null); });
    });
  }

  // A match asks its bridge's own link route once the bridge names its game;
  // a public room is drawn at once for that game.
  function openResolved(found) {
    if (found.kind === 'match') lookUp(found, setup[found.game].matchLookup(found));
    else draw(found)();
  }

  // A room or match's game is its bridge's. SF4 Ember's two bridges are known
  // here; every other bridge must name itself in one of the site's room
  // lists. An unknown bridge (or a failed lookup) is never assumed to be
  // SF4's: the page offers nothing to open.
  function resolveBridge(found) {
    if (found.bridge === PRODUCTION_BRIDGE || found.bridge === STAGING_BRIDGE) {
      shape(found, 'usf4');
      openResolved(found);
      return;
    }
    if (!window.fetch) { drawUnknown(); return; }
    catalogueGame(found.bridge, function (game) {
      if (current !== found) return;
      if (!game) { drawUnknown(); return; }
      shape(found, game);
      openResolved(found);
    });
  }

  // Asks the match's bridge whether the match is over and which game it is.
  // The game is already known from the bridge's identity; an answer that names
  // another game re-shapes the page for it, and an answer after the wait that
  // says the match is over still shows. No answer within OVER_WAIT_MS draws
  // the page for the game its bridge already named.
  function lookUp(found, url) {
    var drawn = false;
    function settle(body) {
      if (drawn || current !== found) return;
      drawn = true;
      clearTimeout(timer);
      if (body && Object.hasOwn(setup, body.game) && body.game !== found.game) shape(found, body.game);
      var proceed = draw(found);
      if (body && body.over === true) showOver();
      else proceed();
    }
    var timer = setTimeout(function () { settle(null); }, OVER_WAIT_MS);
    fetch(url, { cache: 'no-store', credentials: 'omit' })
      .then(function (response) { return response.ok ? response.json() : null; })
      .then(function (body) {
        if (current !== found) return;
        if (!drawn) {
          settle(body);
        } else if (body && body.over === true) {
          showOver();
        } else if (body && Object.hasOwn(setup, body.game) && body.game !== found.game) {
          reset();
          current = found;
          shape(found, body.game);
          draw(found);
        }
      }, function () { settle(null); });
  }

  // The match a link names has ended: nothing to open, get or copy.
  function showOver() {
    ['link', 'fallback', 'get', 'phone'].forEach(function (id) { document.getElementById(id).hidden = true; });
    document.getElementById('title').textContent = OVER_TITLE;
    document.getElementById('lead').textContent = OVER_LEAD;
    document.title = OVER_TITLE;
  }

  // A match plays only when both fighters run the same build. This page cannot
  // see which Ember a PC has, so it offers update help and never claims the
  // player needs it: Open in Ember always leads. A real mismatch still fails
  // in Ember, which names it.
  function showNeed(found) {
    var byId = function (id) { return document.getElementById(id); };
    byId('need').textContent = found.needText;
    byId('update').textContent = found.update;
    byId('update').href = found.need === 'nightly' ? NIGHTLY_DOWNLOAD : games.games.usf4.download;
    byId('update-how').textContent = found.updateHow;
    byId('not-opened-download').textContent = found.update;
    if (found.need !== 'nightly') byId('version').textContent = 'The newest Ember is ' + STABLE_VERSION + '.';
    ['need', 'update', 'update-how'].forEach(function (id) { byId(id).hidden = false; });
  }

  // After Open in Ember, a page that still has focus a moment later most
  // likely had no Ember to hand the link to. Browsers cannot tell for sure,
  // so this only reveals help and never hides any.
  var openTimer = 0;
  var recordTimer = 0;
  var leftPage = false;
  var recording = false;
  function opened() {
    // Only SF4 Ember's link remembers its ember: handler; SFV Ember's and
    // SFxT Ember's say nothing of it.
    var flagged = current && setup[current.game] && setup[current.game].auto;
    leftPage = false;
    recording = flagged;
    clearTimeout(openTimer);
    clearTimeout(recordTimer);
    openTimer = setTimeout(function () {
      if (!leftPage && !document.hidden && document.hasFocus()) document.getElementById('not-opened').hidden = false;
    }, OPEN_WAIT_MS);
    recordTimer = setTimeout(function () {
      recording = false;
      if (flagged && !leftPage) forgetOpen();
    }, RECORD_WAIT_MS);
  }
  function left() { leftPage = true; }
  // Ember taking focus right after the click is the sign it opened. Leaving
  // the page does not count: a browser with no handler for ember: may replace
  // the page with an error.
  function lostFocus() {
    if (recording && !leftPage) rememberOpen();
    left();
  }

  // The flag that lets a match open by itself. Storage may be off or full;
  // then the page simply waits for a click, as it did before.
  var autoOpened = null;
  function rememberedOpen() {
    try { return localStorage.getItem(OPENED_KEY); } catch (error) { return null; }
  }
  // A match page records the version it asked for. Any other page records 1,
  // and never over a version a match page recorded.
  function rememberOpen() {
    var value = current && current.need ? current.need : rememberedOpen() || '1';
    try { localStorage.setItem(OPENED_KEY, value); } catch (error) { /* stays manual */ }
  }
  // Only after a click that Ember did not answer. An automatic open that does
  // nothing proves less (Chrome opens an app without a click only once the
  // player chose to always allow it), so it keeps the flag.
  function forgetOpen() {
    try { localStorage.removeItem(OPENED_KEY); } catch (error) { /* nothing stored */ }
  }

  // Ember runs on the PC the player plays on, not a phone or tablet.
  function onPhone() {
    var agent = navigator.userAgent || '';
    if (navigator.userAgentData && navigator.userAgentData.mobile) return true;
    // iPadOS asks for desktop pages as a Mac with touch.
    return /Android|iPhone|iPad|iPod|Mobile/i.test(agent) || (/Macintosh/.test(agent) && navigator.maxTouchPoints > 1);
  }

  var TOURNAMENTS_TITLE, PHONE;
  function start() {
    TOURNAMENTS_TITLE = document.getElementById('tournaments-title').textContent;
    PHONE = onPhone();
    document.getElementById('open').addEventListener('click', function () {
      if (current && current.ember) opened();
    });
    window.addEventListener('blur', lostFocus);
    window.addEventListener('pagehide', left);
    document.addEventListener('visibilitychange', function () { if (document.hidden) lostFocus(); });
    // Bound once; each copies whatever link the page shows now.
    document.getElementById('copy-link').addEventListener('click', function () {
      if (current && current.link) copy(current.link, 'Link copied. Paste it into ' + appOf(current) + '.');
    });
    document.getElementById('copy-code').addEventListener('click', function () {
      if (current && current.code) copy(current.code, 'Code copied. Paste it into ' + appOf(current) + '.');
    });
    // Someone may paste another link into this tab: only the fragment changes,
    // so the browser does not load the page again.
    window.addEventListener('hashchange', render);
    render();
  }

  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', start);
  else start();
})();
