#!/usr/bin/env python3
"""Checks the site's three-game routes without a network: python3 scripts/site/test_product_proxies.py

The nginx locations and their upstreams and cache keys, the open-link route,
the SFxT landing route, the preview's paths and the setup script's checks.
"""
import re

import preview
import preview_accounts
import shell
from shell import ROOT
from site_routes import ACCOUNT_METHODS, CONF, account_block, block, location, regex_block

SETUP = (ROOT / "server/ember-short/deploy/setup.sh").read_text(encoding="utf-8")


ZONE = (preview.SITE_NGINX.parent / "ember-short-zone.conf").read_text(encoding="utf-8")


def mapping(source, name):
    matched = re.search(r'map \$' + source + r' \$' + name + r' \{(.*?)\n\}', ZONE, re.S)
    assert matched, name
    return dict(re.findall(r'\s*"?([^"\s]+)"?\s+"?([^";]*)"?;', matched.group(1)))


products = mapping('uri', 'ember_product')
upstreams = mapping('ember_product', 'ember_upstream')
hosts = mapping('ember_product', 'ember_host')
lists = mapping('ember_product', 'ember_list_query')
boards = mapping('ember_product', 'ember_board_query')
assert products['default'] == upstreams['default'] == hosts['default'] == ''
assert lists == {'default': '', 'sfv': '?game=sfv', 'sfxt': '?game=sfxt'}
assert boards == {'default': 'bad', 'usf4': '$ember_points_query', 'sfxt': '$ember_points_sfxt_query', 'sfv': '$ember_points_sfv_query'}


def product_at(path, game):
    matches = [v for k, v in products.items() if k.startswith('~') and re.search(k[1:], path)]
    assert matches == [game], (path, matches)
    text = block(path)
    assert 'proxy_set_header Host $ember_host;' in text and 'proxy_pass http://$ember_upstream/' in text
    assert 'proxy_set_header Authorization "";' in text
    return text


for game, suffix, port in [('usf4', '', 47820), ('sfv', '-sfv', 47822), ('sfxt', '-sfxt', 47823)]:
    assert upstreams[game] == f'127.0.0.1:{port}'
    assert hosts[game] == (game + '-' if suffix else '') + 'bridge.embernetplay.link'
    for kind, endpoint in [('rooms', 'rooms/public'), ('rankings', 'ranking/board/public'), ('points', 'points/board/public')]:
        body = product_at(f'/{kind}{suffix}.json', game)
        query = '$ember_board_query' if kind == 'points' else '$ember_list_query'
        assert f'proxy_pass http://$ember_upstream/v1/{endpoint}{query};' in body
        key = '$uri' + (query if kind == 'points' else '')
        assert f'proxy_cache_key "{key}";' in body and f'proxy_cache ember_{kind}_cache;' in body
        assert f'limit_req zone=ember_{kind} ' in body and 'limit_except GET ' in body
        assert 'proxy_set_header Cookie "";' in body and 'proxy_pass_request_body off;' in body
        assert 'add_header Cache-Control "no-cache" always;' in body
        if kind != 'rooms':
            assert 'add_header X-Robots-Tag "noindex" always;' in body
    if game != 'sfv':
        for route in ACCOUNT_METHODS:
            product_at(f'/account{suffix}/{route}', game)
    if suffix:
        link = product_at(f'/link{suffix}/emt_' + '1' * 36, game)
        assert 'proxy_pass http://$ember_upstream/v1/matches/$ember_match/link;' in link
        assert 'add_header Cache-Control "no-store" always;' in link
        assert 'proxy_set_header Cookie "";' in link and 'limit_req zone=ember_match_links' in link

for path in ('/rooms-other.json', '/points-sfvXjson', '/link-sfxt/invalid', '/rankings-sfxt.json/more',
             '/account-sfv/sign-in', '/account-sfxt/other', '/account/me.json.bak', '/account-sfxt/cardXjson'):
    assert not location(path), path

# Existing SF4 match links retain their two pinned bridge IDs.
sf4_link = regex_block(r"\^/link/brg_0dbc0598-2312-4ce3-9df8-e160330565e6/\(emt_\[0-9a-f-\]\{36\}\)\$")
assert "proxy_pass http://127.0.0.1:47820/v1/matches/$1/link;" in sf4_link
assert "proxy_set_header Host bridge.embernetplay.link;" in sf4_link
staging_link = regex_block(r"\^/link/brg_1195478b-ac7e-4bc9-90af-c74eac5c747b/\(emt_\[0-9a-f-\]\{36\}\)\$")
assert "proxy_pass http://127.0.0.1:47821/v1/matches/$1/link;" in staging_link

# The share pages: /x joins the existing open-page route; /sfxt is its own static page.
assert "location ~ ^/([jmrvx](/|$)|start/?$) {" in CONF
assert "try_files /open.html =404;" in CONF
for path in ('/sfxt', '/sfv'):
    page = block(path)
    assert 'try_files $uri.html =404;' in page
    assert "script-src 'self'" in page and "style-src 'self'" in page and "frame-ancestors 'none'" in page
    assert 'internal;' in block(path + '.html')
# The other company pages keep their own routes.
for path, file in (("/rooms", "/rooms.html"), ("/rankings", "/rankings.html"), ("/", "/index.html")):
    assert f"try_files {file} =404;" in block(path), path

# Preview serves the same pages and proxies the three games' public lists.
for path in ("/rooms.json", "/rooms-sfv.json", "/rooms-sfxt.json", "/rankings.json", "/rankings-sfv.json",
             "/rankings-sfxt.json"):
    assert path in preview.LISTS, path
assert preview.PAGES["/sfxt"] == "sfxt.html" and preview.PAGES["/sfv"] == "sfv.html"
for path in ("/j", "/j/CODE", "/v", "/v/CODE", "/x", "/x/CODE", "/r", "/m", "/start"):
    assert preview.OPENS.match(path), path
for path in ("/assets/open.js", "/assets/rooms.js", "/assets/game.js", "/assets/sfv-wide.png", "/assets/sfv-battle.webp",
             "/assets/sfxt-ember-mark.png", "/assets/sfxt-wide.jpg", "/assets/sfxt-battle.webp"):
    assert preview.FILE.match(path), path

# SFV's preview has its public points board and no account routes.
sfv = preview_accounts.Accounts("signed_out", game="sfv")
assert sfv.prefix is None and sfv.points == "/points-sfv.json"
assert sfv.get("/points-sfv.json", "fighter=44")[0] == 200
assert sfv.get("/points-sfv.json", "fighter=45")[0] == 400
for path in ("/account/me.json", "/account-sfv/me.json", "/account-sfv/sign-in"):
    assert sfv.get(path, "") is None, path
for path in ("/account/card.json", "/account-sfv/card.json", "/account-sfv/sign-out"):
    assert sfv.post(path, b'{"name": "Player 2"}', {}) is None, path

# The points, own-card and player-card pages share one exact location; their
# .html aliases stay internal, as before.
for name, page in (("points", "points.html"), ("me", "me.html"), ("players", "players.html")):
    body = block("/" + name)
    assert "access_log off;" in body and f"try_files $uri.html =404;" in body, name
    assert 'add_header Cache-Control "no-cache" always;' in body and 'add_header X-Robots-Tag "noindex" always;' in body, name
    assert "frame-ancestors 'none'" in body and "script-src 'self'" in body and "connect-src 'self'" in body, name
    assert "proxy_pass" not in body and "auth_request" not in body, name
    alias = block("/" + page)
    assert alias.strip() == "internal;", name
for path in ("/points/", "/me/", "/players/", "/Points", "/me.json"):
    assert location(path) is None, path

# setup.sh refuses a site without the SFV or SFxT page, and smokes the new pages, lists and assets.
required = re.search(r"for file in open\.html[^;]*; do", SETUP).group(0)
assert "sfxt.html" in required and "sfv.html" in required
probes = SETUP.split('for page in ')[-1].split('; do')[0].split()
for probe in ("rooms-sfv.json", "rankings-sfv.json", "points-sfv.json", "'points-sfv.json?fighter=44'",
              "'points-sfv.json?fighter=45'", "points-sfxt.json", "'points-sfxt.json?fighter=54'",
              "'points-sfxt.json?fighter=55'", "account-sfxt/me.json"):
    assert probe in probes, probe
assert "account-sfv" not in SETUP, "setup.sh smokes account routes SFV does not have"
for item in ("sfxt", "sfxt.html", "sfv", "sfv.html", "rooms-sfv.json", "rankings-sfv.json", "rooms-sfxt.json",
             "rankings-sfxt.json", "x", "x/K7QM-4XRT-9PZD", "assets/open.js", "assets/rooms.js", "assets/game.js",
             "assets/sfv-ember-mark.png", "assets/sfv-wide.png", "assets/sfv-battle.webp", "assets/sfxt-ember-mark.png",
             "assets/sfxt-wide.jpg", "assets/sfxt-battle.webp"):
    assert f" {item} " in SETUP or f" {item}\n" in SETUP, item
for asset in ("sfv-ember-mark.png", "sfv-wide.png", "sfv-battle.webp", "sfxt-ember-mark.png", "sfxt-wide.jpg", "sfxt-battle.webp"):
    path = shell.SOURCE / "assets" / asset
    assert path.is_file() and path.stat().st_size > 0, path

# Account routes: five shared anchored regex locations serve both games, ten paths.
# The zone maps choose each bridge and Host from the exact URI; queries and the
# session cookie are passed through and nothing is cached.
for route, method in ACCOUNT_METHODS.items():
    text = account_block(route)
    target = {"me.json": "me", "card.json": "card"}.get(route, route)
    assert f"limit_except {method} " in text, route
    assert f"proxy_pass http://$ember_upstream/v1/website/{target}$is_args$args;" in text, route
    assert "proxy_set_header Host $ember_host;" in text, route
    assert 'proxy_set_header X-Real-IP $remote_addr;' in text, route
    if route == "card.json":
        assert "proxy_pass_request_body off;" not in text and "client_max_body_size 1k;" in text, route
    else:
        assert "proxy_pass_request_body off;" in text, route
    assert 'add_header Cache-Control "no-store" always;' in text and 'proxy_set_header Cookie ""' not in text, route
    assert "proxy_set_header Authorization \"\";" in text, route
    assert "limit_req zone=ember_account " in text, route
assert "client_max_body_size 1k;" in account_block("card.json")
assert "proxy_read_timeout 15s;" in account_block("discord/callback")
assert "proxy_set_header Content-Length \"\";" in account_block("sign-out")

# Bounds are enforced before either product's points request reaches a bridge.
assert 'if ($ember_board_query = "bad")' in block('/points.json')
for game, count in [('usf4', 44), ('sfv', 45), ('sfxt', 55)]:
    rules = mapping('arg_fighter', boards[game].removeprefix('$'))
    valid = next(rule[1:] for rule in rules if rule.startswith('~'))
    assert [n for n in range(100) if re.fullmatch(valid, str(n))] == list(range(count))
    assert rules['default'] == 'bad' and rules['~' + valid] == '?fighter=$arg_fighter'
    for value in ('00', '01', '055', '100', '-1', ' 5', '5 ', '44x'):
        assert not re.fullmatch(valid, value), (game, value)

print("product proxy checks passed")
