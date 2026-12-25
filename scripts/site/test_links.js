#!/usr/bin/env node
// Focused checks for the site's game-aware link and rooms scripts:
//   node scripts/site/test_links.js
// Runs the real assets/open.js and assets/rooms.js against a small DOM,
// fetch, location and storage harness, with no network or browser.
'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const assets = path.join(__dirname, '..', '..', 'server', 'ember-short', 'deploy', 'site', 'assets');
const openSource = fs.readFileSync(path.join(assets, 'open.js'), 'utf8');
const roomsSource = fs.readFileSync(path.join(assets, 'rooms.js'), 'utf8');

const SF4 = 'brg_0dbc0598-2312-4ce3-9df8-e160330565e6';
const STAGING = 'brg_1195478b-ac7e-4bc9-90af-c74eac5c747b';
const SFV = 'brg_11111111-1111-4111-8111-111111111111';
const SFXT = 'brg_22222222-2222-4222-8222-222222222222';
const UNKNOWN = 'brg_33333333-3333-4333-8333-333333333333';
const MATCH = 'emt_44444444-4444-4444-8444-444444444444';
const ROOM = '0123456789abcdef0123456789abcdef';
const CODE = 'AAAA-BBBB-CCCC';
const SFXT_DOWNLOAD = 'https://github.com/Ember-Netplay-Org/SFXT-Ember-Netplay/releases/latest';
const SF4_DOWNLOAD = 'https://github.com/Confetti3/SF4-Ember-Netplay/releases/latest';

function plain(value) {
  return JSON.parse(JSON.stringify(value));
}

function makeTimers() {
  let now = 0;
  let next = 1;
  const timers = [];
  return {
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

function flush() {
  return new Promise((resolve) => setImmediate(resolve));
}

async function settle() {
  for (let i = 0; i < 8; i++) await flush();
}

// A DOM just large enough for open.js: every id open.html has, classList,
// attributes and event listeners. innerHTML is stored, not parsed.
class Element {
  constructor(id, tag = 'div', className = '') {
    this.id = id;
    this.tagName = tag.toUpperCase();
    this.className = className;
    this.textContent = '';
    this.innerHTML = '';
    this.hidden = false;
    this.href = '';
    this.title = '';
    this.attrs = {};
    this.listeners = {};
    this.children = [];
    this.style = {};
    const classes = new Set(className.split(/\s+/).filter(Boolean));
    this.classList = {
      add: (name) => classes.add(name),
      remove: (name) => classes.delete(name),
      contains: (name) => classes.has(name)
    };
    this.classList[Symbol.iterator] = classes[Symbol.iterator].bind(classes);
  }
  get firstChild() { return this.children[0] || null; }
  get lastChild() { return this.children[this.children.length - 1] || null; }
  appendChild(child) { this.children.push(child); return child; }
  removeChild(child) {
    const at = this.children.indexOf(child);
    if (at >= 0) this.children.splice(at, 1);
    return child;
  }
  setAttribute(name, value) { this.attrs[name] = String(value); }
  getAttribute(name) { return Object.prototype.hasOwnProperty.call(this.attrs, name) ? this.attrs[name] : null; }
  hasAttribute(name) { return Object.prototype.hasOwnProperty.call(this.attrs, name); }
  addEventListener(type, fn) { (this.listeners[type] || (this.listeners[type] = [])).push(fn); }
  contains(node) { return node === this || this.children.some((child) => child.contains && child.contains(node)); }
  querySelectorAll(selector) {
    const match = (node) => {
      if (selector.startsWith('.')) return node.className.split(/\s+/).includes(selector.slice(1));
      const equal = /^\[([\w-]+)(?:="([^"]*)")?\]$/.exec(selector);
      if (equal) return equal[2] === undefined ? node.hasAttribute(equal[1]) : node.getAttribute(equal[1]) === equal[2];
      return node.tagName.toLowerCase() === selector;
    };
    const out = [];
    const walk = (node) => {
      for (const child of node.children || []) {
        if (child.className !== undefined && match(child)) out.push(child);
        walk(child);
      }
    };
    walk(this);
    return out;
  }
}

const template = fs.readFileSync(path.join(assets, '..', 'pages', 'open.html'), 'utf8');
const shared = ['game', 'site', 'marks'].map(name => fs.readFileSync(path.join(assets, name + '.js'), 'utf8'));

function loadShared(sandbox, sets, copies) {
  const doc = sandbox.document;
  doc.documentElement = new Element('', 'html');
  doc.querySelectorAll = () => [];
  doc.createElement = tag => new Element('', tag);
  Object.assign(sandbox, { URLSearchParams, Event, dispatchEvent() {}, window: sandbox });
  for (const source of shared) vm.runInNewContext(source, sandbox);
  sandbox.EmberSite.copy = (...args) => copies.push(args);
  const set = sandbox.EmberGame.set;
  sandbox.EmberGame.set = key => { sets.push(key); set(key); };
  return sandbox.EmberGame.key();
}

async function bootOpen({ path: pathname, hash = '', search = '', routes = {}, mobile = false }) {
  const elements = {};
  for (const [,tag,id,text] of template.matchAll(/<(\w+)\b[^>]*\bid="([\w-]+)"[^>]*>([^<]*)/g)) {
    elements[id] = new Element(id, tag);
    elements[id].textContent = text;
  }
  elements.page.hidden = true;
  elements.get.hidden = false;
  const timers = makeTimers();
  const calls = [];
  const sets = [];
  const copy = [];
  const location = { pathname, hash, search, href: '' };
  const history = {
    replaceState(_state, _title, url) {
      const i = String(url).indexOf('#');
      const before = i < 0 ? String(url) : String(url).slice(0, i);
      location.hash = i < 0 ? '' : String(url).slice(i);
      const q = before.indexOf('?');
      location.search = q < 0 ? '' : before.slice(q);
      location.pathname = q < 0 ? before : before.slice(0, q);
    }
  };
  const document = {
    readyState: 'complete', hidden: false, title: '',
    getElementById(id) {
      if (!elements[id]) throw new Error('open.js asked for an element open.html lacks: ' + id);
      return elements[id];
    },
    addEventListener() {}, hasFocus() { return true; }
  };
  const storage = {};
  const sandbox = {
    document, location, history, console,
    navigator: { userAgent: 'Mozilla/5.0 (Windows NT 10.0; Win64; x64)', maxTouchPoints: 0 },
    localStorage: {
      getItem: (key) => (Object.prototype.hasOwnProperty.call(storage, key) ? storage[key] : null),
      setItem: (key, value) => { storage[key] = String(value); },
      removeItem: (key) => { delete storage[key]; }
    },
    setTimeout: timers.setTimeout, clearTimeout: timers.clearTimeout, timers,
    fetch: (url) => {
      calls.push(url);
      const value = routes[url];
      if (value === undefined) return Promise.resolve({ ok: false, status: 404, json: async () => null });
      if (value instanceof Error) return Promise.reject(value);
      if (value && typeof value.then === 'function') return value;
      return Promise.resolve({ ok: true, status: 200, json: async () => plain(value) });
    },
    addEventListener() {}
  };
  if (mobile) sandbox.navigator.userAgent = 'iPhone';
  const firstGame = loadShared(sandbox, sets, copy);
  vm.runInNewContext(openSource, sandbox);
  await settle();
  return { elements, calls, sets, copy, location, timers, sandbox, firstGame };
}

function visibleProductText(elements) {
  return ['title', 'lead', 'phone', 'after', 'lasts', 'steps', 'open', 'get-title', 'requires', 'install-step', 'come-back', 'not-opened-lead',
    'not-opened-how', 'not-opened-download', 'fallback-title', 'fallback-lead']
    .map((id) => elements[id].textContent + ' ' + elements[id].innerHTML).join('\n');
}

function noSf4Leak(elements, where) {
  const text = visibleProductText(elements);
  assert(!/Ultra Street Fighter IV|SF4 Ember|Launcher\.exe/.test(text), where + ' leaks SF4 words:\n' + text);
  assert(!/1\.7\.4|Ember 1\.1\.0/.test(text), where + ' leaks SF4 version:\n' + text);
  assert(elements.version.hidden, where + ': SF4 version note is showing');
}

async function openTests() {
  let page = await bootOpen({ path: '/x', hash: '#' + CODE });
  assert.deepStrictEqual(page.sets, ['sfxt']);
  assert.strictEqual(page.elements['open'].href, 'ember-sfxt://join/' + CODE);
  assert.strictEqual(page.elements.code.textContent, CODE);
  assert.strictEqual(page.elements.link.hidden, false);
  assert.strictEqual(page.elements['get'].hidden, false);
  assert.strictEqual(page.elements['get-title'].textContent, "Don't have SFxT Ember yet?");
  assert.strictEqual(page.elements.download.href, SFXT_DOWNLOAD);
  assert.strictEqual(page.elements['not-opened-download'].href, SFXT_DOWNLOAD);
  assert(/sfxt-ember-launcher\.exe/.test(page.elements['install-step'].textContent));
  assert.strictEqual(page.elements.open.textContent, 'Open in SFxT Ember');
  assert.strictEqual(page.calls.length, 0, '/x should need no request');
  noSf4Leak(page.elements, 'SFxT invite');

  page = await bootOpen({ path: '/x', hash: '#' + CODE, mobile: true });
  assert(page.elements.link.hidden && page.elements.get.hidden);
  assert(page.elements['fallback-lead'].textContent.includes('paste it into SFxT Ember'));

  page = await bootOpen({ path: '/x', hash: '#' + CODE, search: '?game=sfv' });
  assert.deepStrictEqual(page.sets, ['sfxt'], '/x must follow the path, not ?game=sfv');
  assert.strictEqual(page.firstGame, 'sfxt');
  assert.strictEqual(page.elements['open'].href, 'ember-sfxt://join/' + CODE);

  page = await bootOpen({ path: '/x/' + CODE });
  assert.strictEqual(page.sets[0], 'sfxt');
  assert.strictEqual(page.location.hash, '#' + CODE, 'typed /x code moves into the fragment');
  assert.strictEqual(page.location.pathname, '/x');

  page = await bootOpen({ path: '/j', hash: '#' + CODE });
  assert.deepStrictEqual(page.sets, ['usf4']);
  assert.strictEqual(page.elements['open'].href, 'ember://join/' + CODE);
  assert.strictEqual(page.elements.title.textContent, 'Join an Ember room');
  assert.strictEqual(page.elements.download.href, SF4_DOWNLOAD);
  assert.strictEqual(page.elements['get'].hidden, false);

  page = await bootOpen({ path: '/v', hash: '#' + CODE });
  assert.deepStrictEqual(page.sets, ['sfv']);
  assert.strictEqual(page.elements['open'].href, 'ember-sfv://join/' + CODE);
  assert.strictEqual(page.elements.title.textContent, 'Join an SFV Ember room');
  assert.strictEqual(page.elements['get'].hidden, true, 'SFV keeps its page without the SF4 install panel');
  assert.strictEqual(page.elements['not-opened-download'].hidden, true);
  assert(page.elements.version.hidden);

  page = await bootOpen({
    path: '/r', hash: '#' + SFXT + '/' + ROOM,
    routes: {
      '/rooms-sfv.json': { bridge_id: SFV, rooms: [] },
      '/rooms-sfxt.json': { bridge_id: SFXT, rooms: [] }
    }
  });
  assert(page.calls.includes('/rooms-sfv.json') && page.calls.includes('/rooms-sfxt.json'));
  assert.strictEqual(page.calls.filter((url) => url.startsWith('/link')).length, 0);
  assert.deepStrictEqual(page.sets, ['sfxt']);
  assert.strictEqual(page.elements['open'].href, 'ember-sfxt://room/open?bridge=' + SFXT + '&room=' + ROOM);
  assert.strictEqual(page.elements.open.textContent, 'Open in SFxT Ember');
  assert(/Public rooms/.test(page.elements.after.textContent));
  noSf4Leak(page.elements, 'SFxT public room');

  page = await bootOpen({
    path: '/r', hash: '#' + SFV + '/' + ROOM,
    routes: {
      '/rooms-sfv.json': { bridge_id: SFV, rooms: [] },
      '/rooms-sfxt.json': { bridge_id: SFXT, rooms: [] }
    }
  });
  assert.deepStrictEqual(page.sets, ['sfv']);
  assert.strictEqual(page.elements['open'].href, 'ember-sfv://room/open?bridge=' + SFV + '&room=' + ROOM);
  assert.strictEqual(page.elements['get'].hidden, true);

  page = await bootOpen({
    path: '/r', hash: '#' + UNKNOWN + '/' + ROOM,
    routes: {
      '/rooms-sfv.json': { bridge_id: SFV, rooms: [] },
      '/rooms-sfxt.json': { bridge_id: SFXT, rooms: [] }
    }
  });
  assert.deepStrictEqual(page.sets, [], 'an unknown bridge must not default to SF4');
  assert.strictEqual(page.elements['open'].href, '#');
  assert.strictEqual(page.elements.link.hidden, true);
  assert.strictEqual(page.elements['page'].hidden, false);
  assert(/could not check/i.test(page.elements.title.textContent));

  page = await bootOpen({
    path: '/r', hash: '#' + SFXT + '/' + ROOM,
    routes: { '/rooms-sfv.json': new Error('offline'), '/rooms-sfxt.json': new Error('offline') }
  });
  page.timers.advance(3000);
  await settle();
  assert.deepStrictEqual(page.sets, [], 'failed room lookup must not launch SF4');
  assert.strictEqual(page.elements.link.hidden, true);
  assert(/could not check/i.test(page.elements.title.textContent));

  page = await bootOpen({
    path: '/r', hash: '#' + SFXT + '/' + ROOM,
    routes: { '/rooms-sfv.json': { bridge_id: SFV, rooms: [] }, '/rooms-sfxt.json': new Error('offline') }
  });
  page.timers.advance(3000);
  await settle();
  assert.deepStrictEqual(page.sets, [], 'SFxT list failure while SFV answers must not launch SF4');
  assert.strictEqual(page.elements.link.hidden, true);

  const matchRoutes = {
    '/rooms-sfv.json': { bridge_id: SFV, rooms: [] },
    '/rooms-sfxt.json': { bridge_id: SFXT, rooms: [] },
    ['/link-sfxt/' + MATCH]: { over: false, game: 'sfxt' }
  };
  page = await bootOpen({ path: '/m', hash: '#' + SFXT + '/' + MATCH, routes: matchRoutes });
  assert(page.calls.includes('/link-sfxt/' + MATCH));
  assert.strictEqual(page.calls.filter((url) => url.startsWith('/link/')).length, 0);
  assert.deepStrictEqual(page.sets, ['sfxt']);
  assert.strictEqual(page.elements['open'].href, 'ember-sfxt://tournament/open?bridge=' + SFXT + '&match=' + MATCH);
  assert.strictEqual(page.elements.need.hidden, true);
  noSf4Leak(page.elements, 'SFxT match');

  page = await bootOpen({
    path: '/m', hash: '#' + SFXT + '/' + MATCH,
    routes: { ...matchRoutes, ['/link-sfxt/' + MATCH]: { over: true, game: 'sfxt' } }
  });
  assert.strictEqual(page.elements.title.textContent, 'This match is over');
  assert.strictEqual(page.elements.link.hidden, true);
  assert.strictEqual(page.elements['get'].hidden, true);

  let answerLate;
  page = await bootOpen({
    path: '/m', hash: '#' + SFXT + '/' + MATCH,
    routes: { ...matchRoutes, ['/link-sfxt/' + MATCH]: new Promise((resolve) => { answerLate = resolve; }) }
  });
  await settle();
  page.timers.advance(3000);
  await settle();
  assert.deepStrictEqual(page.sets, ['sfxt']);
  assert.strictEqual(page.elements['open'].href, 'ember-sfxt://tournament/open?bridge=' + SFXT + '&match=' + MATCH);
  answerLate({ ok: true, status: 200, json: async () => ({ over: true, game: 'sfxt' }) });
  await settle();
  assert.strictEqual(page.elements.title.textContent, 'This match is over', 'a late "over" answer still replaces the page');
  assert.strictEqual(page.elements.link.hidden, true);

  page = await bootOpen({
    path: '/m', hash: '#' + SFXT + '/' + MATCH,
    routes: { ...matchRoutes, ['/link-sfxt/' + MATCH]: new Error('link failed') }
  });
  page.timers.advance(3000);
  await settle();
  assert.deepStrictEqual(page.sets, ['sfxt'], 'a link lookup failure must not change the known SFxT game');
  assert.strictEqual(page.elements['open'].href, 'ember-sfxt://tournament/open?bridge=' + SFXT + '&match=' + MATCH);
  noSf4Leak(page.elements, 'SFxT match after link failure');

  page = await bootOpen({
    path: '/m', hash: '#' + SFV + '/' + MATCH,
    routes: { ...matchRoutes, ['/link-sfv/' + MATCH]: { over: false, game: 'sfv' } }
  });
  assert(page.calls.includes('/link-sfv/' + MATCH));
  assert.deepStrictEqual(page.sets, ['sfv']);
  assert.strictEqual(page.elements['open'].href, 'ember-sfv://tournament/open?bridge=' + SFV + '&match=' + MATCH);
  assert.strictEqual(page.elements.need.hidden, true);

  page = await bootOpen({
    path: '/m', hash: '#' + SF4 + '/' + MATCH,
    routes: { ['/link/' + SF4 + '/' + MATCH]: { over: false, game: 'usf4' } }
  });
  assert.deepStrictEqual(page.calls, ['/link/' + SF4 + '/' + MATCH], 'SF4 match asks its own bridge only');
  assert.deepStrictEqual(page.sets, ['usf4']);
  assert.strictEqual(page.elements['open'].href, 'ember://tournament/open?bridge=' + SF4 + '&match=' + MATCH);
  assert.strictEqual(page.elements.link.hidden, false);
  assert.strictEqual(page.elements.need.hidden, false, 'SF4 match still shows its version help');
  assert.strictEqual(page.elements.version.hidden, false);

  page = await bootOpen({
    path: '/m', hash: '#' + STAGING + '/' + MATCH,
    routes: { ['/link/' + STAGING + '/' + MATCH]: { over: false, game: 'usf4' } }
  });
  assert.deepStrictEqual(page.sets, ['usf4']);
  assert.strictEqual(page.elements['update'].href, 'https://github.com/Confetti3/SF4-Ember-Netplay-Nightly/releases');
  assert(/Nightly/.test(page.elements.need.textContent));

  page = await bootOpen({
    path: '/m', hash: '#' + UNKNOWN + '/' + MATCH,
    routes: { '/rooms-sfv.json': { bridge_id: SFV, rooms: [] }, '/rooms-sfxt.json': { bridge_id: SFXT, rooms: [] } }
  });
  assert.deepStrictEqual(page.sets, [], 'an unknown match bridge must not default to SF4');
  assert.strictEqual(page.calls.filter((url) => url.startsWith('/link')).length, 0, 'no bridge link route is asked for an unknown bridge');
  assert(/could not check/i.test(page.elements.title.textContent));

  page = await bootOpen({
    path: '/m', hash: '#' + SFXT + '/' + MATCH,
    routes: { '/rooms-sfv.json': new Error('offline'), '/rooms-sfxt.json': new Error('offline') }
  });
  page.timers.advance(3000);
  await settle();
  assert.deepStrictEqual(page.sets, []);
  assert.strictEqual(page.elements.link.hidden, true);

  page = await bootOpen({ path: '/start', hash: '#' + SF4 });
  assert.deepStrictEqual(page.sets, ['usf4']);
  assert.strictEqual(page.elements['open'].href, 'ember://discord/connect?bridge=' + SF4);
  assert.strictEqual(page.elements.link.hidden, false);

  page = await bootOpen({ path: '/x', hash: '#NOT-A-CODE' });
  assert.strictEqual(page.elements.missing.hidden, false);
  assert.strictEqual(page.elements['page'].hidden, true);
}

// rooms.js needs a few more elements and a small document.
function roomsEnvironment({ initialKey = 'usf4', bodies = {}, games = null }) {
  const elements = {
    rooms: new Element('rooms'), summary: new Element('summary'), status: new Element('status'), areas: new Element('areas'),
    types: new Element('types'), games: new Element('games'), 'open-only': new Element('open-only'), refresh: new Element('refresh', 'button')
  };
  const allAreas = new Element('a', 'button', 'All areas');
  allAreas.setAttribute('data-area', '');
  elements.areas.appendChild(allAreas);
  const allTypes = new Element('t', 'button', 'All types');
  allTypes.setAttribute('data-type', '');
  elements.types.appendChild(allTypes);
  if (games) for (const game of games) elements.games.appendChild(game);
  const timers = makeTimers();
  const calls = [];
  const sets = [];
  const copies = [];
  const location = { pathname: '/rooms', search: initialKey === 'usf4' ? '' : '?game=' + initialKey, hash: '' };
  const history = {
    replaceState(_state, _title, url) {
      const text = String(url);
      const i = text.indexOf('?');
      location.search = i < 0 ? '' : text.slice(i);
      location.pathname = i < 0 ? text : text.slice(0, i);
    }
  };
  const document = {
    readyState: 'complete', hidden: false,
    getElementById(id) {
      if (!elements[id]) throw new Error('rooms.js asked for an element rooms.html lacks: ' + id);
      return elements[id];
    },
    addEventListener() {}
  };
  const sandbox = {
    document, location, history, console,
    navigator: { userAgent: 'Mozilla/5.0 (Windows NT 10.0; Win64; x64)', maxTouchPoints: 0 },
    setTimeout: timers.setTimeout, clearTimeout: timers.clearTimeout, timers,
    fetch: (url) => {
      calls.push(url);
      const body = bodies[url];
      if (body === undefined) return Promise.resolve({ ok: false, status: 404, json: async () => null });
      return Promise.resolve({ ok: true, status: 200, json: async () => plain(body) });
    },
    addEventListener() {}
  };
  loadShared(sandbox, sets, copies);
  vm.runInNewContext(roomsSource, sandbox);
  return { elements, calls, sets, copies, location, timers, sandbox, getKey: sandbox.EmberGame.key };
}

function descendants(node) {
  const out = [];
  const walk = (item) => {
    for (const child of item.children || []) { out.push(child); walk(child); }
  };
  walk(node);
  return out;
}

function roomBody(bridge, game, roomId, build, extras = {}) {
  return {
    bridge_id: bridge,
    listed_at: 1700000000,
    rooms: [Object.assign({
      room_id: roomId, name: 'Test room', build_id: build, members: 1, capacity: 4, host_name: 'Player 1',
      area: 'nae', region: 'use1', created_at: 1699999000, fighters: [0, 1], game
    }, extras)]
  };
}

async function roomsTests() {
  let env = roomsEnvironment({
    initialKey: 'sfxt',
    bodies: { '/rooms-sfxt.json': roomBody(SFXT, 'sfxt', ROOM, 'sfxt/1.0.0/0123456789abcdef') }
  });
  await settle();
  assert.deepStrictEqual(env.calls, ['/rooms-sfxt.json']);
  assert.deepStrictEqual(env.sets, ['sfxt']);
  assert.strictEqual(env.elements.summary.textContent, '1 room, 1 player');
  const sfxtCard = env.elements.rooms.children.find((node) => /room-card/.test(node.className) && !/room-message/.test(node.className));
  assert(sfxtCard, 'no SFxT room card drawn');
  const nodes = descendants(sfxtCard);
  const sfxtJoin = nodes.find((node) => /^Join in /.test(node.textContent));
  assert(sfxtJoin, 'no Join link on the SFxT card');
  assert.strictEqual(sfxtJoin.textContent, 'Join in SFxT Ember');
  assert.strictEqual(sfxtJoin.href, 'ember-sfxt://room/open?bridge=' + SFXT + '&room=' + ROOM);
  const share = nodes.find((node) => node.textContent === 'Copy link');
  assert(share, 'no Copy link button');
  share.listeners.click[0]();
  assert.strictEqual(env.copies[0][1], 'https://embernetplay.link/r#' + SFXT + '/' + ROOM);
  assert.strictEqual(env.copies[0][2], 'Room link copied. Paste it in SFxT Ember under Public rooms.');
  assert(!nodes.some((node) => /\bface\b/.test(node.className)), 'SFxT card draws SF4 faces');
  assert(!nodes.some((node) => /\bversion\b/.test(node.className)), 'SFxT card draws an SF4 version chip');
  assert(!/Other version|Ember 1\.7\.4/.test(nodes.map((node) => node.textContent).join(' ')), 'SFxT card shows an SF4 version');

  env = roomsEnvironment({
    initialKey: 'usf4',
    bodies: { '/rooms.json': roomBody(SF4, undefined, ROOM, '1.7.3') }
  });
  await settle();
  assert.deepStrictEqual(env.calls, ['/rooms.json']);
  assert.deepStrictEqual(env.sets, ['usf4']);
  let card = env.elements.rooms.children.find((node) => /room-card/.test(node.className) && !/room-message/.test(node.className));
  let parts = descendants(card);
  let join = parts.find((node) => /^Join in /.test(node.textContent));
  assert.strictEqual(join.textContent, 'Join in Ember');
  assert.strictEqual(join.href, 'ember://room/open?bridge=' + SF4 + '&room=' + ROOM);
  assert(parts.some((node) => /\bface\b/.test(node.className)), 'SF4 card lost its faces');
  assert(parts.some((node) => /\bversion\b/.test(node.className)), 'SF4 card lost its version chip');

  env = roomsEnvironment({
    initialKey: 'sfv',
    bodies: { '/rooms-sfv.json': roomBody(SFV, 'sfv', ROOM, 'sfv-ember/1/2/3') }
  });
  await settle();
  assert.deepStrictEqual(env.calls, ['/rooms-sfv.json']);
  assert.deepStrictEqual(env.sets, ['sfv']);
  card = env.elements.rooms.children.find((node) => /room-card/.test(node.className) && !/room-message/.test(node.className));
  parts = descendants(card);
  join = parts.find((node) => /^Join in /.test(node.textContent));
  assert.strictEqual(join.textContent, 'Join in SFV Ember');
  assert.strictEqual(join.href, 'ember-sfv://room/open?bridge=' + SFV + '&room=' + ROOM);
  assert(!parts.some((node) => /\bface\b/.test(node.className)), 'SFV card draws SF4 faces');

  // Switching the page from SF4 to SFxT: the URL, the theme API and the list all move together.
  const sfxtButton = new Element('sfxt-button', 'button');
  sfxtButton.setAttribute('data-game', 'sfxt');
  sfxtButton.closest = () => sfxtButton;
  env = roomsEnvironment({
    initialKey: 'usf4', games: [sfxtButton],
    bodies: {
      '/rooms.json': roomBody(SF4, undefined, ROOM, '1.7.3'),
      '/rooms-sfxt.json': roomBody(SFXT, 'sfxt', ROOM, 'sfxt/1.0.0/0123456789abcdef')
    }
  });
  await settle();
  assert.strictEqual(env.getKey(), 'usf4');
  env.elements.games.listeners.click[0]({ target: sfxtButton });
  await settle();
  assert.strictEqual(env.getKey(), 'sfxt');
  assert(env.sets.includes('sfxt'));
  assert.deepStrictEqual(env.calls, ['/rooms.json', '/rooms-sfxt.json']);
  assert.strictEqual(env.location.pathname, '/rooms');
  assert.strictEqual(env.location.search, '?game=sfxt');
  card = env.elements.rooms.children.find((node) => /room-card/.test(node.className) && !/room-message/.test(node.className));
  parts = descendants(card);
  join = parts.find((node) => /^Join in /.test(node.textContent));
  assert.strictEqual(join.href, 'ember-sfxt://room/open?bridge=' + SFXT + '&room=' + ROOM);
  assert(!parts.some((node) => /\bface\b/.test(node.className)), 'switched SFxT card draws SF4 faces');

  // SF4 names must come from the current game's roster after an in-page switch
  // from either other game; a captured marks.FIGHTERS array is stale there.
  for (const from of ['sfxt', 'sfv']) {
    const usf4Button = new Element('usf4-button', 'button');
    usf4Button.setAttribute('data-game', 'usf4');
    usf4Button.closest = () => usf4Button;
    const bodies = {
      '/rooms.json': roomBody(SF4, undefined, ROOM, '1.7.3', { fighters: [3] })
    };
    if (from === 'sfxt') bodies['/rooms-sfxt.json'] = roomBody(SFXT, 'sfxt', ROOM, 'sfxt/1.0.0/0123456789abcdef', { fighters: [3] });
    else bodies['/rooms-sfv.json'] = roomBody(SFV, 'sfv', ROOM, 'sfv-ember/1/2/3', { fighters: [3] });
    env = roomsEnvironment({ initialKey: from, games: [usf4Button], bodies });
    await settle();
    env.elements.games.listeners.click[0]({ target: usf4Button });
    await settle();
    assert.strictEqual(env.getKey(), 'usf4');
    card = env.elements.rooms.children.find((node) => /room-card/.test(node.className) && !/room-message/.test(node.className));
    parts = descendants(card);
    const face = parts.find((node) => /\bface\b/.test(node.className) && /\bf3\b/.test(node.className));
    assert(face, from + ' to SF4: the room card lost fighter 3');
    assert.strictEqual(face.title, 'E. Honda', from + ' to SF4: the room card kept the old roster title');
    assert.strictEqual(face.getAttribute('aria-label'), 'E. Honda', from + ' to SF4: the room card kept the old roster label');
  }
}

(async () => {
  await openTests();
  await roomsTests();
  console.log('site link/rooms checks passed');
})().catch((error) => {
  console.error(error && error.stack ? error.stack : error);
  process.exitCode = 1;
});
