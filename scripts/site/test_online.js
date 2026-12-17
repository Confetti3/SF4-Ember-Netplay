#!/usr/bin/env node
// Focused checks for the cross-game and per-game Ember online strip:
//   node scripts/site/test_online.js
// Runs the real assets/online.js against the real parts/online.html IDs in a
// node:vm sandbox with deterministic timers and fetch fixtures (no network).
'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const siteRoot = path.join(__dirname, '..', '..', 'server', 'ember-short', 'deploy', 'site');
const onlineSource = fs.readFileSync(path.join(siteRoot, 'assets', 'online.js'), 'utf8');
const partHtml = fs.readFileSync(path.join(siteRoot, 'parts', 'online.html'), 'utf8');

function makeClock() {
  let now = 1000000;
  let next = 1;
  const timers = [];
  return {
    now: () => now,
    setTimeout(fn, ms) {
      const timer = { id: next++, at: now + (ms || 0), fn, done: false, cancelled: false };
      timers.push(timer);
      return timer.id;
    },
    clearTimeout(id) {
      const timer = timers.find((item) => item.id === id);
      if (timer) timer.cancelled = true;
    },
    advance(ms) {
      now += ms;
      let ran = true;
      while (ran) {
        ran = false;
        for (const timer of timers) {
          if (!timer.done && !timer.cancelled && timer.at <= now) {
            timer.done = true;
            timer.fn();
            ran = true;
          }
        }
      }
    },
    pending() {
      return timers.filter((timer) => !timer.done && !timer.cancelled).length;
    }
  };
}

async function settle() {
  for (let i = 0; i < 8; i++) await new Promise((resolve) => setImmediate(resolve));
}

function makeElement(id, hidden) {
  const classes = new Set();
  const attrs = {};
  return {
    id,
    textContent: '',
    hidden: !!hidden,
    classList: {
      add: (name) => classes.add(name),
      remove: (name) => classes.delete(name),
      contains: (name) => classes.has(name)
    },
    setAttribute: (name, value) => { attrs[name] = String(value); },
    getAttribute: (name) => (Object.prototype.hasOwnProperty.call(attrs, name) ? attrs[name] : null)
  };
}

function boot({ hidden = false, responses = [], noFetch = false, noAbort = false, missingRoot = false } = {}) {
  const clock = makeClock();
  const elements = {};
  if (!missingRoot) {
    for (const match of partHtml.matchAll(/<(\w+)\b([^>]*)\bid="([\w-]+)"([^>]*)>/g)) {
      const attrs = match[2] + ' ' + match[4];
      elements[match[3]] = makeElement(match[3], /\bhidden\b/.test(attrs));
    }
  }
  const calls = [];
  const docListeners = {};
  const winListeners = {};
  let index = 0;

  const document = {
    hidden,
    getElementById: (id) => elements[id] || null,
    addEventListener(type, fn) { (docListeners[type] || (docListeners[type] = [])).push(fn); }
  };
  const window = {
    addEventListener(type, fn) { (winListeners[type] || (winListeners[type] = [])).push(fn); }
  };
  if (!noFetch) {
    window.fetch = (url, init) => {
      calls.push({ url, init });
      const next = responses[Math.min(index++, responses.length - 1)];
      if (typeof next === 'function') return next(init);
      if (next instanceof Error) return Promise.reject(next);
      if (next && typeof next.then === 'function') return next;
      return Promise.resolve(next);
    };
  }

  const sandbox = {
    window,
    document,
    AbortController: noAbort ? undefined : AbortController,
    Date: { now: clock.now },
    setTimeout: clock.setTimeout,
    clearTimeout: clock.clearTimeout,
    console
  };
  vm.runInNewContext(onlineSource, sandbox, { filename: 'online.js' });

  return {
    elements,
    calls,
    clock,
    api: window.EmberOnline,
    setHidden(nextHidden) {
      document.hidden = nextHidden;
      (docListeners.visibilitychange || []).forEach((fn) => fn({ type: 'visibilitychange' }));
    },
    pagehide() {
      (winListeners.pagehide || []).forEach((fn) => fn({ type: 'pagehide' }));
    }
  };
}

function okJson(body) {
  return { ok: true, status: 200, json: () => Promise.resolve(body) };
}

async function main() {
  // 1. Template contract: required IDs, honest copy, no inline styles/scripts.
  for (const id of ['online', 'online-label', 'online-total', 'online-games', 'online-usf4', 'online-sfxt', 'online-sfv', 'online-here-usf4', 'online-here-sfxt', 'online-here-sfv', 'online-note']) {
    assert.ok(partHtml.includes(`id="${id}"`), 'parts/online.html lacks id=' + id);
  }
  assert.ok(partHtml.includes('>Ember IDs online<'), 'missing Ember IDs online label');
  assert.ok(/class="online-checking"/.test(partHtml) && /class="online-off"/.test(partHtml), 'missing the checking and unavailable words');
  for (const key of ['usf4', 'sfxt', 'sfv']) {
    assert.ok(partHtml.includes(`id="online-here-${key}" data-game-text="${key}"`), 'the leading count must follow the page game: ' + key);
  }
  assert.ok(!/supported builds|reporting/i.test(partHtml), 'wording must omit build-version qualifiers');
  assert.ok(/not website visitors/.test(partHtml), 'missing visitor clarification in title');
  assert.ok(!/\sstyle=|<script|\son\w+=/i.test(partHtml), 'parts/online.html must respect site CSP');

  // 2. Valid payload where unique overall total is below the sum (9 < 4+4+2)
  //    and >= each individual game; same-origin GET with no-store & omit.
  let env = boot({ responses: [okJson({ total: 9, usf4: 4, sfxt: 4, sfv: 2 })] });
  await settle();
  assert.strictEqual(env.calls.length, 1);
  assert.strictEqual(env.calls[0].url, '/s/online');
  assert.strictEqual(env.calls[0].init.cache, 'no-store');
  assert.strictEqual(env.calls[0].init.credentials, 'omit');
  assert.strictEqual(env.elements['online-total'].textContent, '9');
  assert.strictEqual(env.elements['online-usf4'].textContent, '4');
  assert.strictEqual(env.elements['online-sfxt'].textContent, '4');
  assert.strictEqual(env.elements['online-sfv'].textContent, '2');
  for (const [key, value] of [['usf4', '4'], ['sfxt', '4'], ['sfv', '2']]) {
    assert.strictEqual(env.elements['online-here-' + key].textContent, value, 'leading copy of ' + key);
  }
  assert.strictEqual(env.elements['online-games'].hidden, false);
  assert.strictEqual(env.elements.online.getAttribute('aria-busy'), 'false');
  assert.strictEqual(env.elements.online.classList.contains('is-unavailable'), false);

  // 3. Exact valid boundary cases: all zeros, total == sum, and MAX_COUNT.
  const max = env.api.MAX_COUNT;
  assert.deepStrictEqual(Object.assign({}, env.api.parse({ total: 0, usf4: 0, sfxt: 0, sfv: 0 })), { total: 0, usf4: 0, sfxt: 0, sfv: 0 });
  assert.deepStrictEqual(Object.assign({}, env.api.parse({ total: 10, usf4: 4, sfxt: 4, sfv: 2 })), { total: 10, usf4: 4, sfxt: 4, sfv: 2 });
  assert.deepStrictEqual(Object.assign({}, env.api.parse({ total: max, usf4: max, sfxt: 0, sfv: 0 })), { total: max, usf4: max, sfxt: 0, sfv: 0 });

  // 4. Safe validation: every malformed, unbounded, non-integer, or
  //    invariant-violating payload must be rejected (returns null -> Unavailable).
  const inherited = Object.create({ total: 1, usf4: 1, sfxt: 0, sfv: 0 });
  const badPayloads = [
    null,
    undefined,
    [],
    9,
    'ok',
    {},
    inherited,
    { total: 3, usf4: 4, sfxt: 0, sfv: 0 },
    { total: 4, usf4: 1, sfxt: 1, sfv: 1 },
    { total: 3, usf4: 0, sfxt: 4, sfv: 0 },
    { total: 1, usf4: 0, sfxt: 0, sfv: 2 },
    { total: -1, usf4: 0, sfxt: 0, sfv: 0 },
    { total: 1, usf4: -1, sfxt: 0, sfv: 0 },
    { total: -0, usf4: 0, sfxt: 0, sfv: 0 },
    { total: 9.5, usf4: 4, sfxt: 4, sfv: 2 },
    { total: 9, usf4: 4.1, sfxt: 4, sfv: 2 },
    { total: '9', usf4: 4, sfxt: 4, sfv: 2 },
    { total: 9, usf4: '4', sfxt: 4, sfv: 2 },
    { total: true, usf4: 0, sfxt: 0, sfv: 0 },
    { total: null, usf4: 0, sfxt: 0, sfv: 0 },
    { total: 4, usf4: 4, sfxt: 0 },
    { total: max + 1, usf4: 4, sfxt: 4, sfv: 2 },
    { total: Number.MAX_SAFE_INTEGER, usf4: 1, sfxt: 1, sfv: 1 },
    { total: NaN, usf4: 0, sfxt: 0, sfv: 0 },
    { total: Infinity, usf4: 0, sfxt: 0, sfv: 0 }
  ];
  for (const payload of badPayloads) {
    assert.strictEqual(env.api.parse(payload), null, 'accepted invalid payload: ' + String(payload));
  }

  // 5. Honest unavailable states on HTTP error, bad JSON, network failure, and invalid payload.
  for (const failure of [
    { ok: false, status: 500, json: () => Promise.resolve({ total: 9, usf4: 4, sfxt: 4, sfv: 2 }) },
    { ok: false, status: 404, json: () => Promise.resolve(null) },
    { ok: true, status: 200, json: () => Promise.reject(new SyntaxError('bad json')) },
    new Error('offline'),
    okJson({ total: 2, usf4: 4, sfxt: 0, sfv: 0 })
  ]) {
    env = boot({ responses: [failure] });
    await settle();
    assert.strictEqual(env.elements['online-total'].textContent, '');
    assert.strictEqual(env.elements['online-games'].hidden, true);
    assert.strictEqual(env.elements.online.classList.contains('is-unavailable'), true);
    assert.strictEqual(env.elements.online.getAttribute('aria-busy'), 'false');
    for (const key of ['usf4', 'sfxt', 'sfv']) {
      assert.strictEqual(env.elements['online-' + key].textContent, '');
    }
  }

  // 6. Valid -> failed refresh clears stale counts honestly -> recovers cleanly.
  env = boot({
    responses: [
      okJson({ total: 9, usf4: 4, sfxt: 4, sfv: 2 }),
      { ok: false, status: 503, json: () => Promise.resolve(null) },
      okJson({ total: 6, usf4: 2, sfxt: 3, sfv: 1 })
    ]
  });
  await settle();
  assert.strictEqual(env.elements['online-total'].textContent, '9');
  env.clock.advance(env.api.REFRESH_MS);
  await settle();
  assert.strictEqual(env.elements['online-total'].textContent, '');
  assert.strictEqual(env.elements['online-games'].hidden, true);
  assert.strictEqual(env.elements['online-usf4'].textContent, '');
  env.clock.advance(env.api.REFRESH_MS);
  await settle();
  assert.strictEqual(env.elements['online-total'].textContent, '6');
  assert.strictEqual(env.elements['online-sfxt'].textContent, '3');
  assert.strictEqual(env.elements['online-games'].hidden, false);

  // 7. No polling while hidden: starting hidden fetches nothing; hiding stops
  //    timers; returning visible refreshes respectfully without burst polling.
  env = boot({
    hidden: true,
    responses: [
      okJson({ total: 5, usf4: 2, sfxt: 2, sfv: 1 }),
      okJson({ total: 7, usf4: 3, sfxt: 3, sfv: 1 }),
      okJson({ total: 8, usf4: 3, sfxt: 4, sfv: 1 }),
      okJson({ total: 8, usf4: 3, sfxt: 4, sfv: 1 })
    ]
  });
  await settle();
  assert.strictEqual(env.calls.length, 0, 'hidden page must not fetch on load');
  assert.strictEqual(env.clock.pending(), 0, 'hidden page must not schedule timers');
  env.clock.advance(env.api.REFRESH_MS * 4);
  await settle();
  assert.strictEqual(env.calls.length, 0, 'hidden page must not poll over time');

  env.setHidden(false);
  await settle();
  assert.strictEqual(env.calls.length, 1, 'becoming visible fetches immediately');
  assert.strictEqual(env.elements['online-total'].textContent, '5');
  assert.strictEqual(env.clock.pending(), 1);

  env.clock.advance(env.api.REFRESH_MS);
  await settle();
  assert.strictEqual(env.calls.length, 2, 'visible page polls on schedule');
  assert.strictEqual(env.elements['online-total'].textContent, '7');

  env.setHidden(true);
  assert.strictEqual(env.clock.pending(), 0, 'hiding cancels pending poll timer');
  env.clock.advance(env.api.REFRESH_MS * 4);
  await settle();
  assert.strictEqual(env.calls.length, 2, 'hidden page does not poll after hiding');

  env.setHidden(false);
  await settle();
  assert.strictEqual(env.calls.length, 3, 'returning after refresh interval fetches immediately');
  assert.strictEqual(env.elements['online-total'].textContent, '8');

  // Quick hide + show within REFRESH_MS waits the remaining window instead of bursting.
  env.clock.advance(5000);
  env.setHidden(true);
  env.clock.advance(5000);
  env.setHidden(false);
  await settle();
  assert.strictEqual(env.calls.length, 3, 'quick return does not burst-fetch');
  env.clock.advance(env.api.REFRESH_MS - 10000 - 1);
  await settle();
  assert.strictEqual(env.calls.length, 3);
  env.clock.advance(1);
  await settle();
  assert.strictEqual(env.calls.length, 4);

  // In-flight fetch settling while hidden does not schedule a timer.
  let finishInFlight;
  env = boot({ responses: [new Promise((resolve) => { finishInFlight = resolve; })] });
  assert.strictEqual(env.calls.length, 1);
  env.setHidden(true);
  finishInFlight(okJson({ total: 4, usf4: 2, sfxt: 1, sfv: 1 }));
  await settle();
  assert.strictEqual(env.clock.pending(), 0, 'settling while hidden must not arm a timer');

  // A stalled response cannot leave stale counts on screen indefinitely.
  env = boot({ responses: [({ signal }) => new Promise((_, reject) => {
    signal.addEventListener('abort', () => reject(new Error('timeout')));
  }), okJson({ total: 2, usf4: 1, sfxt: 0, sfv: 1 })] });
  env.clock.advance(8000);
  await settle();
  assert.strictEqual(env.elements['online-total'].textContent, '');
  env.clock.advance(env.api.REFRESH_MS);
  await settle();
  assert.strictEqual(env.elements['online-total'].textContent, '2');

  // pagehide clears any pending poll timer.
  env = boot({ responses: [okJson({ total: 1, usf4: 1, sfxt: 0, sfv: 0 })] });
  await settle();
  assert.strictEqual(env.clock.pending(), 1);
  env.pagehide();
  assert.strictEqual(env.clock.pending(), 0);

  // 8. Missing fetch API or missing container degrade cleanly without throwing.
  env = boot({ noFetch: true });
  await settle();
  assert.strictEqual(env.elements['online-total'].textContent, '');
  assert.strictEqual(env.elements['online-games'].hidden, true);

  env = boot({ noAbort: true });
  assert.strictEqual(env.elements['online-total'].textContent, '');
  assert.strictEqual(env.calls.length, 0);

  env = boot({ missingRoot: true, responses: [okJson({ total: 1, usf4: 1, sfxt: 0, sfv: 0 })] });
  await settle();
  assert.strictEqual(env.calls.length, 0);
  assert.strictEqual(env.clock.pending(), 0);

  console.log('test_online: all checks passed');
}

main().then(() => process.exit(0), (error) => { console.error(error); process.exit(1); });
