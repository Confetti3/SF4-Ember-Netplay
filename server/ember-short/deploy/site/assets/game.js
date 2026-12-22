// needs: nothing
// Set the theme before first paint. On a game change, switch the links made
// by shell.navigation and mark the selected button. SF4 owns the bare paths.
(function () {
  'use strict';
  var root = document.documentElement;
  // The account points words: SFxT's own BP is the game's Battle Points, so
  // its Ember account points are AP (account points) there. The other games
  // call them BP (Battle points).
  var games = {
    usf4: { key: 'usf4', app: 'Ember', name: 'SF4 Ember Netplay', scheme: 'ember', invitePage: '/j',
      download: 'https://github.com/Confetti3/SF4-Ember-Netplay/releases/latest', faces: true, versions: true,
      list: '/rooms.json', board: '/rankings.json', points: '/points.json', account: '/account', roster: 44,
      accountPoints: { unit: 'BP', board: 'Battle points' } },
    sfxt: { key: 'sfxt', app: 'SFxT Ember', name: 'SFxT Ember', scheme: 'ember-sfxt', invitePage: '/x',
      download: 'https://github.com/Ember-Netplay-Org/SFXT-Ember-Netplay/releases/latest', faces: false, versions: false,
      list: '/rooms-sfxt.json', board: '/rankings-sfxt.json', points: '/points-sfxt.json', account: '/account-sfxt', roster: 55,
      accountPoints: { unit: 'AP', board: 'Account points' } },
    sfv: { key: 'sfv', app: 'SFV Ember', name: 'SFV Ember', scheme: 'ember-sfv', invitePage: '/v',
      download: 'https://github.com/Confetti3/SFV-Ember/releases/latest', faces: false, versions: false,
      list: '/rooms-sfv.json', board: '/rankings-sfv.json', points: '/points-sfv.json', roster: 45,
      accountPoints: { unit: 'BP', board: 'Battle points' } }
  };
  var products = Object.values(games);
  function invitation(path) { return products.find(function (game) { return game.invitePage === path; }); }
  function initial() {
    var path = location.pathname;
    var invite = invitation('/' + path.split('/')[1]);
    if (invite) return invite;
    if (path === '/sfxt') return games.sfxt;
    if (path === '/sfv') return games.sfv;
    var asked = new URLSearchParams(location.search).get('game');
    var available = products.find(function (game) { return game.key === asked; });
    if (available && (path === '/rooms' || path === '/rankings' || path === '/points' ||
        (available.account && ['/me', '/players'].includes(path)))) return available;
    return games.usf4;
  }
  var key = initial().key;

  function apply() {
    root.setAttribute('data-game', key);
    if (document.readyState === 'loading') return;
    var i;
    var links = document.querySelectorAll(products.map(function (game) { return 'a[data-' + game.key + '-href]'; }).join(','));
    for (i = 0; i < links.length; i++) {
      var link = links[i];
      if (!link.hasAttribute('data-usf4-href')) link.setAttribute('data-usf4-href', link.getAttribute('href'));
      link.setAttribute('href', link.getAttribute('data-' + key + '-href') || link.getAttribute('data-usf4-href'));
    }
    var buttons = document.querySelectorAll('[data-game-switch] [data-game]');
    for (i = 0; i < buttons.length; i++) {
      var selected = buttons[i].getAttribute('data-game') === key;
      if (buttons[i].tagName === 'A') {
        if (selected) buttons[i].setAttribute('aria-current', 'page');
        else buttons[i].removeAttribute('aria-current');
      } else buttons[i].setAttribute('aria-pressed', String(selected));
    }
    window.dispatchEvent(new Event('ember-game'));
  }

  apply();
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', apply);
  window.EmberGame = {
    games: games,
    invitation: invitation,
    current: function () { return games[key]; },
    // A card URL for a game with no account service must not query the
    // default game's account, even if the surrounding page uses its theme.
    cardAvailable: function () {
      var requested = new URLSearchParams(location.search).get('game');
      return Boolean(games[key].account) && (!requested || requested === key);
    },
    account: function (path) {
      if (!games[key].account) throw new Error('No player cards for ' + key);
      return games[key].account + path;
    },
    key: function () { return key; },
    // The address's query for the shown game: none for USF4's, as before games.
    query: function () { return key === 'usf4' ? '' : '?game=' + key; },
    set: function (next) {
      if (!Object.hasOwn(games, next)) throw new Error('Unknown Ember game');
      key = next;
      apply();
    }
  };
}());
