"""Read the site's nginx routes for offline page and proxy checks."""
import re

import preview

CONF = preview.SITE_NGINX.read_text(encoding="utf-8")
BLOCKS = dict(re.findall(r"location (?:= |\^~ )(\S+) \{(.*?)\n\}", CONF, re.S))
PATTERNS = [(re.compile(regex.replace('(?<ember_match>', '(?P<ember_match>')), body)
            for regex, body in re.findall(r'location ~ "([^"]+)" \{(.*?)\n\}', CONF, re.S)]
ACCOUNT_METHODS = {"sign-in": "GET", "discord/callback": "GET", "sign-out": "POST", "me.json": "GET", "card.json": "POST"}


def location(key):
    if key in BLOCKS:
        return BLOCKS[key]
    return next((body for pattern, body in PATTERNS if pattern.fullmatch(key)), None)


def block(key):
    result = location(key)
    assert result is not None, f"nginx has no location {key}"
    return result


def regex_block(pattern):
    match = re.search(r'location ~ "' + pattern + r'" \{(.*?)\n\}', CONF, re.S)
    assert match, f"nginx has no regex location {pattern}"
    return match.group(1)


def account_block(route):
    # The same location must accept both account prefixes, with an exact path.
    location = r"^/account(?:-sfxt)?/" + route.replace(".", r"\.") + "$"
    return regex_block(re.escape(location))
