#!/usr/bin/env node
// Focused checks for the game-aware account cache, sign-in path and roster:
//   node scripts/site/test_card_games.js
// Runs the real site.js, game.js, marks.js, account.js, answers.js and
// session.js in a node:vm context against a minimal DOM, storage and fetch
// fixture harness. No network: every fetch must hit a fixture path.
'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

const assets = path.join(__dirname, '..', '..', 'server', 'ember-short', 'deploy', 'site', 'assets');
const siteRoot = path.join(__dirname, '..', '..', 'server', 'ember-short', 'deploy', 'site');
const sources = ['site.js', 'game.js', 'marks.js', 'account.js', 'answers.js', 'session.js']
  .map((name) => fs.readFileSync(path.join(assets, name), 'utf8'));
const playersSource = fs.readFileSync(path.join(assets, 'players.js'), 'utf8');
const rankingsSource = fs.readFileSync(path.join(assets, 'rankings.js'), 'utf8');
const blocksSource = fs.readFileSync(path.join(assets, 'blocks.js'), 'utf8');
const cardSource = fs.readFileSync(path.join(assets, 'card.js'), 'utf8');
const templates = {
  points: fs.readFileSync(path.join(siteRoot, 'pages', 'points.html'), 'utf8'),
  rankings: fs.readFileSync(path.join(siteRoot, 'pages', 'rankings.html'), 'utf8'),
  earning: fs.readFileSync(path.join(siteRoot, 'parts', 'earning.html'), 'utf8'),
  session: fs.readFileSync(path.join(siteRoot, 'parts', 'session.html'), 'utf8')
};
const CARD = 'c1.abc123XYZ_-';
const CARD_URL = '/players?game=sfxt#card=' + CARD;

// A signed-in /account-sfxt/me.json body the real answers.js reads.
const ME_SIGNED_IN = {
  state: 'signed_in', link: CARD, places: { fighters: [] },
  card: { name: 'Player One', main: 3, account: { points: 10, tier: 2 }, fighters: [] },
  points: { points: 'counted', account: { points: 10, tier: 0, floor: 0, next: 500, games: 1, wins: 1 }, fighters: [] }
};

function element(tag) {
  const node = {
    tagName: (tag || 'div').toUpperCase(), className: '', textContent: '', title: '', hidden: false, href: '', value: '',
    attrs: {}, children: [], options: [], style: {}, listeners: {},
    get firstChild() { return this.children[0] || null; },
    appendChild(child) { this.children.push(child); return child; },
    removeChild(child) { const at = this.children.indexOf(child); if (at >= 0) this.children.splice(at, 1); return child; },
    add(option) { this.options.push(option); this.children.push(option); },
    remove(at) { this.options.splice(at, 1); },
    contains(child) {
      return this === child || this.children.some((node) => node === child || (node.contains && node.contains(child)));
    },
    setAttribute(name, value) { this.attrs[name] = String(value); },
    getAttribute(name) { return Object.prototype.hasOwnProperty.call(this.attrs, name) ? this.attrs[name] : null; },
    hasAttribute(name) { return Object.prototype.hasOwnProperty.call(this.attrs, name); },
    removeAttribute(name) { delete this.attrs[name]; },
    addEventListener(type, fn) { (this.listeners[type] || (this.listeners[type] = [])).push(fn); },
    fire(type) { (this.listeners[type] || []).forEach((fn) => fn({ type })); }
  };
  return node;
}

// All the words a harness node holds: its own text and its children's.
function textOf(node) {
  if (!node) return '';
  return [node.textContent || ''].concat((node.children || []).map(textOf)).join(' ');
}

// The words a source template shows for one game: data-game-text picks the
// game, as site.css does in the browser.
function templateText(source, game) {
  const marked = /<([a-z0-9]+)\b[^>]*\bdata-game-text="([^"]*)"[^>]*>([\s\S]*?)<\/\1>/gi;
  const body = source.replace(/<!--[\s\S]*?-->/g, '').replace(marked, (all, tag, games, inner) =>
    games.split(/\s+/).includes(game) ? inner : '');
  return body.replace(/<[^>]+>/g, ' ').replace(/\s+/g, ' ');
}

// One page load: a fresh vm context with the real assets run in order.
function loadPage(where, meBody, elements, extraSources, boardBody) {
  const fetched = [];
  const inits = [];
  const store = new Map();
  const created = [];
  const byId = Object.assign({}, elements);
  const root = element('html');
  if (where.game) root.setAttribute('data-game', where.game);
  const listeners = {};
  const window = {
    addEventListener(type, fn) { (listeners[type] || (listeners[type] = [])).push(fn); },
    dispatchEvent(event) { (listeners[event.type] || []).forEach((fn) => fn(event)); return true; }
  };
  const document = {
    readyState: 'complete', documentElement: root,
    getElementById: (id) => byId[id] || null,
    querySelector: (sel) => byId[sel] || null,
    querySelectorAll: () => [],
    createElement: (tag) => { const node = element(tag); created.push(node); return node; },
    createElementNS: (namespace, tag) => { const node = element(tag); created.push(node); return node; },
    addEventListener() {},
    createTextNode: (text) => { const node = element('text'); node.textContent = text; return node; }
  };
  const location = { pathname: where.pathname, search: where.search || '', hash: where.hash || '', origin: 'https://embernetplay.link' };
  const sessionStorage = {
    getItem: (key) => (store.has(key) ? store.get(key) : null),
    setItem: (key, value) => store.set(key, String(value)),
    removeItem: (key) => store.delete(key)
  };
  function respond(url) {
    if (url === '/account-sfxt/me.json' && !meBody) return { ok: false, status: 401 };
    if (url === '/account-sfxt/me.json' && meBody) return { ok: true, status: 200, json: () => Promise.resolve(meBody) };
    if (/^\/points(?:-(?:sfv|sfxt))?\.json(?:\?|$)/.test(url) && boardBody) {
      const fighter = new URLSearchParams(url.split('?')[1] || '').get('fighter');
      const body = fighter === null ? boardBody : Object.assign({}, boardBody, { fighter: Number(fighter) });
      return { ok: true, status: 200, json: () => Promise.resolve(body) };
    }
    return { ok: false, status: 404, json: () => Promise.resolve(null) };
  }
  window.fetch = (url, init) => { fetched.push(url); inits.push(init); return Promise.resolve(respond(url)); };
  const context = {
    window, document, location, sessionStorage, fetch: window.fetch, Intl, URLSearchParams, console,
    Event: class Event { constructor(type) { this.type = type; } },
    Option: function Option(text, value) { const node = element('option'); node.textContent = text; node.value = value; return node; },
    setTimeout, clearTimeout
  };
  const sandbox = vm.createContext(context);
  sources.forEach((source) => vm.runInContext(source, sandbox));
  (extraSources || []).forEach((source) => vm.runInContext(source, sandbox));
  return { win: window, root, byId, store, fetched, inits, created, session: window.EmberSession };
}

async function main() {
  // 1. /players?game=sfxt#card=<token> selects SFxT: the sign-in path and
  //    me.json come from the game's account, /account-sfxt.
  const card = loadPage({ pathname: '/players', search: '?game=sfxt', hash: '#card=' + CARD }, null, { 'sign-in': element('a') });
  assert.strictEqual(card.win.EmberGame.key(), 'sfxt');
  assert.strictEqual(card.win.EmberGame.account('/me.json'), '/account-sfxt/me.json');
  assert.strictEqual(card.session.SIGN_IN, '/account-sfxt/sign-in');
  assert.strictEqual(card.byId['sign-in'].href, '/account-sfxt/sign-in');
  assert.strictEqual(card.win.EmberMarks.cardLink('card=' + CARD), 'https://embernetplay.link/players?game=sfxt#card=' + CARD);

  // 2. The session answers from the fixture and the signed-in player is
  //    remembered under this game's cache key only.
  const signed = loadPage({ pathname: '/me', search: '?game=sfxt' }, ME_SIGNED_IN, { '.site-account': element('a') });
  const model = await signed.session.session();
  assert.strictEqual(model.state, 'signed_in');
  assert.deepStrictEqual(signed.fetched, ['/account-sfxt/me.json']);
  assert.strictEqual(signed.store.get('ember-account-sfxt'), JSON.stringify({ name: 'Player One', main: 3 }));
  assert.strictEqual(signed.store.has('ember-account'), false);

  // 3. The card address is kept for the sign-in return, once, and only for
  //    this game: a USF4 session does not pick it up.
  const keeper = loadPage({ pathname: '/players', search: '?game=sfxt', hash: '#card=' + CARD }, null, { 'sign-in': element('a') });
  assert.strictEqual(keeper.byId['sign-in'].href, '/account-sfxt/sign-in');
  keeper.byId['sign-in'].fire('click');
  assert.strictEqual(keeper.store.get('ember-return?game=sfxt'), CARD_URL);
  assert.strictEqual(keeper.session.returnTo(), CARD_URL);
  assert.strictEqual(keeper.session.returnTo(), null);
  const usf4 = loadPage({ pathname: '/players', hash: '#card=' + CARD }, null, { 'sign-in': element('a') });
  assert.strictEqual(usf4.session.SIGN_IN, '/account/sign-in');
  assert.strictEqual(usf4.win.EmberGame.query(), '');
  usf4.store.set('ember-return?game=sfxt', CARD_URL);
  assert.strictEqual(usf4.session.returnTo(), null);

  // 4. A dynamic game switch on /rankings: the ember-game event redraws the
  //    header and the USF4 saved main never draws on SFxT.
  const rankings = loadPage({ pathname: '/rankings' }, null, { '.site-account': element('a') });
  const link = rankings.byId['.site-account'];
  assert.strictEqual(rankings.win.EmberGame.key(), 'usf4');
  rankings.store.set('ember-account', JSON.stringify({ name: 'Player One', main: 3 }));
  let switched = 0;
  rankings.win.addEventListener('ember-game', () => switched++);
  rankings.win.EmberGame.set('sfxt');
  assert.strictEqual(rankings.root.getAttribute('data-game'), 'sfxt');
  assert.ok(switched >= 1, 'ember-game fired on the switch');
  assert.ok(link.children.every((child) => !String(child.className).includes('face')),
    'the USF4 main does not draw on SFxT');
  assert.strictEqual(link.children[link.children.length - 1].textContent, 'Your card');
  rankings.win.EmberGame.set('usf4');
  assert.ok(link.children[0] && String(link.children[0].className).includes('face f3'),
    'the saved main returns on switching back');

  // 5. Rosters: SF4 has 44 fighters, SFxT 55 with Kuro at index 54, and
  //    fighter id 3 is E. Honda on USF4 but Cammy on SFxT.
  const usf4Marks = rankings.win.EmberMarks;
  const sfxtPage = loadPage({ pathname: '/rankings', search: '?game=sfxt' });
  assert.strictEqual(usf4Marks.FIGHTERS.length, 44);
  assert.strictEqual(usf4Marks.FIGHTERS[3], 'E. Honda');
  assert.strictEqual(sfxtPage.win.EmberMarks.FIGHTERS.length, 55);
  assert.strictEqual(sfxtPage.win.EmberMarks.FIGHTERS[54], 'Kuro');
  assert.strictEqual(sfxtPage.win.EmberMarks.FIGHTERS[3], 'Cammy');
  assert.notStrictEqual(usf4Marks.FIGHTERS[3], sfxtPage.win.EmberMarks.FIGHTERS[3]);
  const labels = sfxtPage.win.EmberMarks.FIGHTERS.map((_, i) => sfxtPage.win.EmberMarks.face(i, 'tiny').textContent);
  assert.ok(labels.every(label => /^[A-Z]{3}$/.test(label)));
  assert.strictEqual(new Set(labels).size, 55);
  assert.strictEqual(labels[14], 'BIS');

  rankings.win.EmberGame.set('sfxt');
  rankings.store.set('ember-account-sfxt', JSON.stringify({ name: 'Player Two', main: 54 }));
  const pending = rankings.win.EmberAccount.ask('/account-sfxt/me.json');
  rankings.win.EmberGame.set('usf4');
  assert.strictEqual((await pending).kind, 'signed_out');
  assert.strictEqual(rankings.store.has('ember-account-sfxt'), false);
  assert.ok(rankings.store.has('ember-account'));
  rankings.win.EmberGame.set('sfv');
  assert.throws(() => rankings.win.EmberGame.account('/me.json'), /No player cards/);

  // 6. SFV has its own public points boards, its home path, and its exact
  //    45-fighter identity roster (0..44), but no account, session or cards.
  const sfvHome = loadPage({ pathname: '/sfv' });
  assert.strictEqual(sfvHome.win.EmberGame.key(), 'sfv');
  const sfvPoints = loadPage({ pathname: '/points', search: '?game=sfv' }, null, { '.site-account': element('a'), 'games': element('div') });
  assert.strictEqual(sfvPoints.win.EmberGame.key(), 'sfv');
  assert.strictEqual(sfvPoints.win.EmberGame.query(), '?game=sfv');
  assert.strictEqual(sfvPoints.win.EmberGame.current().points, '/points-sfv.json');
  assert.strictEqual(sfvPoints.win.EmberGame.games.usf4.points, '/points.json');
  assert.strictEqual(sfvPoints.win.EmberGame.games.sfxt.points, '/points-sfxt.json');
  for (const pathname of ['/me', '/players']) {
    for (const search of ['?game=sfv', '?game=unknown']) {
      const unsupported = loadPage({ pathname, search });
      assert.strictEqual(unsupported.win.EmberGame.cardAvailable(), false);
      assert.strictEqual(unsupported.session.SIGN_IN, '');
      assert.strictEqual((await unsupported.session.session()).state, 'off');
      assert.deepStrictEqual(unsupported.fetched, []);
    }
  }
  const sfvMarks = sfvPoints.win.EmberMarks;
  assert.strictEqual(sfvMarks.FIGHTERS.length, 45);
  assert.strictEqual(sfvMarks.FIGHTERS[0], 'Ryu');
  assert.strictEqual(sfvMarks.FIGHTERS[1], 'M. Bison');
  assert.strictEqual(sfvMarks.FIGHTERS[8], 'Vega');
  assert.strictEqual(sfvMarks.FIGHTERS[19], 'Balrog');
  assert.strictEqual(sfvMarks.FIGHTERS[22], 'Akuma');
  assert.strictEqual(sfvMarks.FIGHTERS[23], 'Kolin');
  assert.strictEqual(sfvMarks.FIGHTERS[44], 'Luke');
  assert.strictEqual(new Set(sfvMarks.FIGHTERS).size, 45);
  assert.deepStrictEqual(Array.from(sfvMarks.ROSTER), Array.from({ length: 45 }, (_, i) => i));
  const sfvShort = sfvMarks.FIGHTERS.map((_, i) => sfvMarks.face(i, 'tiny').textContent);
  assert.strictEqual(sfvShort.length, 45);
  assert.ok(sfvShort.every((label) => /^[A-Z]+$/.test(label)));
  assert.strictEqual(new Set(sfvShort).size, 45);
  assert.strictEqual(sfvMarks.face(44, 'tiny').textContent, 'LUK');
  assert.strictEqual(sfvMarks.cardLink('card=' + CARD), null);
  const league = sfvMarks.classPill(1, true);
  assert.strictEqual(league.textContent, 'Rookie');
  assert.strictEqual(league.title, 'League Rookie');
  assert.ok(league.className.includes('tier-rookie'));
  assert.strictEqual(sfvMarks.classPill(10, true).textContent, 'Warlord');
  assert.strictEqual(loadPage({ pathname: '/rankings' }).win.EmberMarks.classPill(1, true).textContent, 'D');

  assert.strictEqual((await sfvPoints.session.session()).state, 'off');
  assert.deepStrictEqual(sfvPoints.fetched, []);
  assert.strictEqual(sfvPoints.session.SIGN_IN, '');
  assert.strictEqual(sfvPoints.session.returnTo(), null);
  assert.strictEqual(await sfvPoints.session.signOut(), false);
  assert.deepStrictEqual(sfvPoints.fetched, []);
  assert.strictEqual(sfvPoints.byId['.site-account'].hidden, true);
  assert.strictEqual(sfvPoints.store.has('ember-account-sfv'), false);

  // 7. SFV's public points page: BP/FP come from /points-sfv.json, no account
  //    session is asked for, and rows have no card links. Game links keep the
  //    board and drop a fighter ID the target roster does not have.
  const pointsSources = ['filters.js', 'blocks.js', 'points.js']
    .map((name) => fs.readFileSync(path.join(assets, name), 'utf8'));
  const BOARD = {
    listed_at: 1, total: 1,
    players: [{ place: 1, name: 'Player One', country: 'US', band: 1, points: 5, tier: 0, card: CARD }]
  };
  function pointsDom() {
    const map = {};
    ['view-bp', 'view-fp', 'picker-panel', 'picker', 'board-face', 'board-title', 'board-count', 'share',
      'toolbar', 'search', 'you', 'summary', 'board', 'more-box', 'more', 'status', 'country', 'region']
      .forEach((id) => { map[id] = element(id === 'search' ? 'input' : ['country', 'region'].includes(id) ? 'select' : 'div'); });
    map.games = element('nav');
    ['usf4', 'sfxt', 'sfv'].forEach((key) => {
      const link = element('a');
      link.setAttribute('data-game', key);
      map.games.appendChild(link);
    });
    return map;
  }
  const settle = async () => { for (let i = 0; i < 8; i++) await new Promise((resolve) => setImmediate(resolve)); };
  const publicPoints = loadPage({ pathname: '/points', search: '?game=sfv' }, null, pointsDom(), pointsSources, BOARD);
  await settle();
  assert.ok(publicPoints.fetched.includes('/points-sfv.json'), publicPoints.fetched.join(', '));
  assert.ok(!publicPoints.fetched.some((url) => url.startsWith('/account')), publicPoints.fetched.join(', '));
  assert.strictEqual(publicPoints.byId.you.hidden, true);
  assert.ok(publicPoints.byId.board.children.length > 0, 'SFV board did not render');
  assert.strictEqual(publicPoints.created.filter((node) => node.tagName === 'A').length, 0, 'SFV public points made a card link');
  let links = publicPoints.byId.games.children.map((link) => link.href);
  assert.deepStrictEqual(links, ['/points#bp', '/points?game=sfxt#bp', '/points?game=sfv#bp']);

  const sfvFighter = loadPage({ pathname: '/points', search: '?game=sfv', hash: '#fp=44' }, null, pointsDom(), pointsSources, BOARD);
  await settle();
  assert.ok(sfvFighter.fetched.includes('/points-sfv.json?fighter=44'), sfvFighter.fetched.join(', '));
  assert.strictEqual(sfvFighter.created.filter((node) => node.tagName === 'A').length, 0, 'SFV fighter points made a card link');
  links = sfvFighter.byId.games.children.map((link) => link.href);
  assert.deepStrictEqual(links, ['/points#fp', '/points?game=sfxt#fp', '/points?game=sfv#fp=44']);

  // Switching games clears another roster's numeric FP id (<roster is not a
  // safe test), keeps the board and filters, and never carries a card token.
  const sfvFiltered = loadPage({
    pathname: '/points', search: '?game=sfv', hash: '#fp=44&q=Player&country=US&region=na&card=' + CARD
  }, null, pointsDom(), pointsSources, BOARD);
  await settle();
  links = sfvFiltered.byId.games.children.map((link) => link.href);
  assert.deepStrictEqual(links, [
    '/points#fp&q=Player&country=US&region=na',
    '/points?game=sfxt#fp&q=Player&country=US&region=na',
    '/points?game=sfv#fp=44&q=Player&country=US&region=na'
  ]);
  assert.ok(!links.some((href) => href.includes(CARD)), 'a game switch kept a card token');

  // /players sends its card lookup with a same-origin referrer so the account
  // route's Origin fallback accepts it.
  function playerDom() {
    const map = {};
    ['crumb', 'status', 'card-view', 'player-card', 'choose', 'choose-title', 'choices', 'not-found', 'not-found-note',
      'check-again', 'use-another', 'sign-in', 'loading', 'connect', 'signed-out', 'unknown-account', 'connect-title',
      'unavailable', 'unavailable-title', 'unavailable-note'].forEach((id) => { map[id] = element(id === 'choice' ? 'ul' : 'div'); });
    return map;
  }
  const players = loadPage({ pathname: '/players', search: '?game=sfxt', hash: '#card=' + CARD }, null, playerDom(), [playersSource]);
  await settle();
  const lookupAt = players.fetched.indexOf('/account-sfxt/card.json');
  assert.ok(lookupAt >= 0, players.fetched.join(', '));
  const lookupInit = players.inits[lookupAt];
  assert.strictEqual(lookupInit.method, 'POST');
  assert.strictEqual(lookupInit.referrerPolicy, 'same-origin');
  assert.strictEqual(lookupInit.credentials, 'same-origin');
  assert.deepStrictEqual(JSON.parse(lookupInit.body), { card: CARD });

  // rankings.js must draw class pills through marks.classPill, the one owner
  // of both USF4 classes and SFV leagues.
  assert.ok(!/function pill\s*\(/.test(rankingsSource), 'rankings.js still defines its own class pill');
  assert.ok(rankingsSource.includes('marks.classPill('), 'rankings.js does not use marks.classPill');
  assert.ok(!/look in Ember under Profile/.test(pointsSources.join('\n')), 'points.js hard-codes Ember in its failure note');
  assert.ok(!/'Ember has not seen/.test(pointsSources.join('\n')), 'points.js hard-codes Ember in its account note');

  // 8. SFxT calls its account points AP (account points) on the card and the
  //    points boards; USF4 and SFV keep BP (battle points). The board's URL
  //    fragment and API fields stay bp either way.
  const games = loadPage({ pathname: '/rankings' }).win.EmberGame.games;
  assert.strictEqual(games.usf4.accountPoints.unit, 'BP');
  assert.strictEqual(games.usf4.accountPoints.board, 'Battle points');
  assert.strictEqual(games.sfxt.accountPoints.unit, 'AP');
  assert.strictEqual(games.sfxt.accountPoints.board, 'Account points');
  assert.strictEqual(games.sfv.accountPoints.unit, 'BP');
  assert.strictEqual(games.sfv.accountPoints.board, 'Battle points');

  const sfxtPoints = loadPage({ pathname: '/points', search: '?game=sfxt' }, null, pointsDom(), pointsSources, BOARD);
  await settle();
  assert.ok(sfxtPoints.fetched.includes('/points-sfxt.json'), sfxtPoints.fetched.join(', '));
  assert.strictEqual(sfxtPoints.byId['board-title'].textContent, 'Account points');
  let boardText = textOf(sfxtPoints.byId.board);
  assert.ok(boardText.includes('5 AP'), boardText);
  assert.ok(!/\bBP\b/.test(boardText), 'SFxT points board still shows BP: ' + boardText);

  const usf4Points = loadPage({ pathname: '/points' }, null, pointsDom(), pointsSources, BOARD);
  await settle();
  assert.ok(usf4Points.fetched.includes('/points.json'), usf4Points.fetched.join(', '));
  assert.strictEqual(usf4Points.byId['board-title'].textContent, 'Battle points');
  boardText = textOf(usf4Points.byId.board);
  assert.ok(boardText.includes('5 BP'), boardText);
  assert.ok(!/\bAP\b/.test(boardText), 'USF4 points board shows AP: ' + boardText);

  const CARD_MODEL = {
    name: 'Player One', main: 3, since: null,
    account: { points: 12, tier: 0 },
    fighters: { 3: { points: 7, tier: 0 } },
    places: { account: 5, fighters: { 3: 9 } },
    awards: { games: 12, wins: 6, streak: 2, peak: 0 }
  };
  function drawCard(search) {
    const page = loadPage({ pathname: '/players', search }, null, {}, [blocksSource, cardSource]);
    const target = element('div');
    page.win.EmberCard.draw(target, CARD_MODEL, { share: { url: 'https://embernetplay.link/players#card=' + CARD, done: 'Copied' } });
    return { page, target };
  }
  const sfxtCard = drawCard('?game=sfxt');
  const sfxtCardText = textOf(sfxtCard.target);
  assert.ok(sfxtCardText.includes('12 AP'), sfxtCardText);
  assert.ok(sfxtCardText.includes('7 FP'), sfxtCardText);
  assert.ok(sfxtCardText.includes('on the AP board'), sfxtCardText);
  assert.ok(!/\bBP\b/.test(sfxtCardText), 'SFxT card still shows BP: ' + sfxtCardText);
  assert.ok(sfxtCard.page.created.some((node) => node.tagName === 'A' && node.href === '/points?game=sfxt#bp'),
    'SFxT card no longer links to #bp on its own points page');
  const usf4Card = drawCard('');
  const usf4CardText = textOf(usf4Card.target);
  assert.ok(usf4CardText.includes('12 BP'), usf4CardText);
  assert.ok(usf4CardText.includes('on the BP board'), usf4CardText);
  assert.ok(!/\bAP\b/.test(usf4CardText), 'USF4 card shows AP: ' + usf4CardText);
  assert.ok(usf4Card.page.created.some((node) => node.tagName === 'A' && node.href === '/points#bp'),
    'USF4 card no longer links to #bp');

  // The static copy: SFxT's visible words never say BP; USF4 and SFV keep it.
  for (const [name, source] of Object.entries(templates)) {
    assert.ok(!/\bBP\b/.test(templateText(source, 'sfxt')), name + ' template shows BP in SFxT');
  }
  assert.ok(templateText(templates.points, 'sfxt').includes('Account points (AP)'));
  assert.ok(templateText(templates.points, 'usf4').includes('Battle points (BP)'));
  assert.ok(templateText(templates.points, 'sfv').includes('Battle points (BP)'));
  assert.ok(!templateText(templates.points, 'usf4').includes('Account points'));
  assert.ok(templateText(templates.rankings, 'sfxt').includes('Account points'));
  assert.ok(templateText(templates.rankings, 'usf4').includes('Battle points'));
  assert.ok(templateText(templates.rankings, 'sfv').includes('Battle points'));
  assert.ok(templateText(templates.earning, 'sfxt').includes('AP and FP'));
  assert.ok(templateText(templates.session, 'sfxt').includes('your AP'));
  assert.ok(templateText(templates.session, 'usf4').includes('your BP'));

  console.log('test_card_games: all checks passed');
}

main().then(() => process.exit(0), (error) => { console.error(error); process.exit(1); });
