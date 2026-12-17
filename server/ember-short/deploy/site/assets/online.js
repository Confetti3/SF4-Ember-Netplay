// needs: nothing
// Cross-game and per-game Ember ID online totals from GET /s/online.
// Reports active Ember IDs without changing public room occupancy. Polls only
// while the page is visible and shows an honest unavailable state on any
// failure or malformed answer.
(function () {
  'use strict';
  var ENDPOINT = '/s/online';
  var REFRESH_MS = 30000;
  var MAX_COUNT = 1000000;
  var GAMES = ['usf4', 'sfxt', 'sfv'];

  var box = document.getElementById('online');
  if (!box) return;
  var totalNode = document.getElementById('online-total');
  var gamesNode = document.getElementById('online-games');
  // Each game's count shows twice: leading the line when it is the page's game
  // (the CSS picks it from <html data-game>), and in the list of the others.
  var gameNodes = {};
  GAMES.forEach(function (key) {
    gameNodes[key] = [document.getElementById('online-' + key), document.getElementById('online-here-' + key)];
  });
  if (!totalNode || !gamesNode || GAMES.some(function (key) { return !gameNodes[key][0] || !gameNodes[key][1]; })) return;

  function fill(key, text) {
    gameNodes[key].forEach(function (node) { node.textContent = text; });
  }

  function own(obj, key) {
    return Object.prototype.hasOwnProperty.call(obj, key);
  }

  function isCount(value) {
    return typeof value === 'number' && Number.isSafeInteger(value) && value >= 0 && value <= MAX_COUNT && !Object.is(value, -0);
  }

  // Exact bounded non-negative integers; unique overall total may be below the
  // sum when one player runs more than one game, and must be >= each game.
  function parse(body) {
    if (!body || typeof body !== 'object' || Array.isArray(body)) return null;
    if (!own(body, 'total') || !isCount(body.total)) return null;
    var out = { total: body.total };
    for (var i = 0; i < GAMES.length; i++) {
      var key = GAMES[i];
      if (!own(body, key) || !isCount(body[key]) || body.total < body[key]) return null;
      out[key] = body[key];
    }
    return out.total <= out.usf4 + out.sfxt + out.sfv ? out : null;
  }

  var shownKey = '';
  function showUnavailable() {
    box.setAttribute('aria-busy', 'false');
    box.classList.add('is-unavailable');
    gamesNode.hidden = true;
    if (shownKey !== 'unavailable') {
      shownKey = 'unavailable';
      totalNode.textContent = '';
      GAMES.forEach(function (g) { fill(g, ''); });
    }
  }

  function showCounts(counts) {
    box.setAttribute('aria-busy', 'false');
    box.classList.remove('is-unavailable');
    gamesNode.hidden = false;
    var key = counts.total + ':' + GAMES.map(function (g) { return counts[g]; }).join(':');
    if (shownKey !== key) {
      shownKey = key;
      totalNode.textContent = String(counts.total);
      GAMES.forEach(function (g) { fill(g, String(counts[g])); });
    }
  }

  var timer = null;
  var loading = false;
  var loadedAt = 0;

  function clearTimer() {
    clearTimeout(timer);
    timer = null;
  }

  function schedule(delay) {
    clearTimer();
    if (!document.hidden) timer = setTimeout(load, delay);
  }

  function load() {
    if (loading || document.hidden) return;
    if (typeof window.fetch !== 'function' || typeof AbortController !== 'function') {
      showUnavailable();
      return;
    }
    loading = true;
    clearTimer();
    var request = new AbortController();
    var deadline = setTimeout(function () { request.abort(); }, 8000);
    window.fetch(ENDPOINT, { cache: 'no-store', credentials: 'omit', signal: request.signal })
      .then(function (response) { return response && response.ok ? response.json() : null; })
      .then(function (body) {
        var counts = parse(body);
        if (counts) showCounts(counts);
        else showUnavailable();
      })
      .catch(function () {
        showUnavailable();
      })
      .then(function () {
        clearTimeout(deadline);
        loading = false;
        loadedAt = Date.now();
        schedule(REFRESH_MS);
      });
  }

  document.addEventListener('visibilitychange', function () {
    if (document.hidden) {
      clearTimer();
    } else if (!loading) {
      var remaining = loadedAt ? Math.max(0, REFRESH_MS - (Date.now() - loadedAt)) : 0;
      if (remaining === 0) load();
      else schedule(remaining);
    }
  });
  window.addEventListener('pagehide', clearTimer);
  window.addEventListener('pageshow', function (event) {
    if (event.persisted) load();
  });

  window.EmberOnline = { parse: parse, MAX_COUNT: MAX_COUNT, REFRESH_MS: REFRESH_MS };
  if (!document.hidden) load();
}());
