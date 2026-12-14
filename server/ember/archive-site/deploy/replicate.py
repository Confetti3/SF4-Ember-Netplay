#!/usr/bin/env python3
"""Copy older published SFxT recordings to an offline volume. No listener or deletes.

Run on the replica in a tunnel-only namespace. Point LISTING at the VPS HTTPS
archive (including /v1/archive) and MOUNT at the dedicated data disk. Missing
mount, redirects and other origins fail closed. The public archive stays the
only download service; this is a verified second copy, not a retention job.
"""
import argparse
import hashlib
import http.client
import json
import os
from pathlib import Path
import re
import tempfile
import time
from urllib.parse import urlsplit

MAX_FILE = 4 << 20
MAX_PAGE = 4 << 20


class Archive:
    def __init__(self, listing):
        url = urlsplit(listing)
        if (url.scheme != 'https' or not url.hostname or url.username is not None
                or url.query or url.fragment or not url.path.endswith('/v1/archive')):
            raise ValueError('expected the HTTPS archive listing URL')
        self.origin = url.netloc
        self.listing = url.path

    def get(self, path, limit):
        # Use the configured VPS host exclusively. Never follow an upstream redirect.
        conn = http.client.HTTPSConnection(self.origin, timeout=30)
        try:
            conn.request('GET', path)
            response = conn.getresponse()
            if response.status != 200:
                raise OSError(f'archive HTTP {response.status}')
            data = response.read(limit + 1)
            if len(data) > limit:
                raise ValueError('archive response exceeded its bound')
            return data
        finally:
            conn.close()

    def older(self, cutoff):
        cursor = ''
        seen = set()
        while True:
            query = '?cursor=' + cursor if cursor else ''
            page = json.loads(self.get(self.listing + query, MAX_PAGE))
            for game in page['games']:
                if 0 < game['saved_at'] <= cutoff:
                    yield game
            cursor = page.get('next')
            if not cursor:
                return
            if not re.fullmatch(r'[0-9a-f.]{1,200}', cursor) or cursor in seen:
                raise ValueError('invalid archive cursor')
            seen.add(cursor)
            time.sleep(0.55)  # The listing allows two requests per second.

    def copy(self, game, folder):
        digest = game['digest']
        if not re.fullmatch('[0-9a-f]{64}', digest) or not 0 < game['size'] <= MAX_FILE:
            raise ValueError('invalid game metadata')
        name = digest + '.sfxtreplay'
        url = urlsplit(game['url'])
        if (url.scheme != 'https' or url.netloc != self.origin or url.query or url.fragment
                or not url.path.endswith('/games/' + name)):
            raise ValueError('unexpected recording address')
        dest = folder / name
        if dest.exists():
            if dest.stat().st_size != game['size'] or hashlib.sha256(dest.read_bytes()).hexdigest() != digest:
                raise ValueError(f'damaged local recording: {name}')
            return False
        data = self.get(url.path, game['size'])
        if len(data) != game['size'] or not data.startswith(b'SFXTREPL') or hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f'invalid download: {name}')
        with tempfile.NamedTemporaryFile(dir=folder, delete=False) as tmp:
            try:
                tmp.write(data)
                tmp.flush()
                os.fsync(tmp.fileno())
                tmp.close()
                os.link(tmp.name, dest)  # Never overwrite an existing object.
            finally:
                Path(tmp.name).unlink(missing_ok=True)
        return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('listing')
    parser.add_argument('mount', type=Path)
    parser.add_argument('--days', type=int, default=30)
    args = parser.parse_args()
    mount = args.mount.resolve(strict=True)
    if not mount.is_mount() or mount == mount.parent or args.days < 1:
        parser.error('a dedicated mounted volume and positive age are required')
    folder = mount / 'sfxt-replays'
    folder.mkdir(mode=0o700, exist_ok=True)
    if folder.is_symlink() or folder.stat().st_dev != mount.stat().st_dev:
        parser.error('replica must be on the specified volume')
    archive = Archive(args.listing)
    copied = 0
    for game in archive.older(int(time.time()) - args.days * 86400):
        if archive.copy(game, folder):
            copied += 1
            time.sleep(0.25)
    print(f'{copied} recordings copied')


if __name__ == '__main__':
    main()
