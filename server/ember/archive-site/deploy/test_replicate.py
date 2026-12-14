import hashlib
import json
from pathlib import Path
import tempfile
import unittest

from replicate import Archive


class ReplicationTest(unittest.TestCase):
    def setUp(self):
        root = tempfile.TemporaryDirectory()
        self.addCleanup(root.cleanup)
        self.folder = Path(root.name)
        self.archive = Archive('https://archive.example/v1/archive')
        self.recording = b'SFXTREPL' + bytes(range(256))
        digest = hashlib.sha256(self.recording).hexdigest()
        self.name = digest + '.sfxtreplay'
        self.game = dict(digest=digest, size=len(self.recording), saved_at=80,
                         url='https://archive.example/games/' + self.name)

    def test_age_boundary_and_pagination(self):
        pages = {'/v1/archive': dict(games=[dict(self.game, saved_at=81)], next='1.a'),
                 '/v1/archive?cursor=1.a': dict(games=[self.game])}
        self.archive.get = lambda path, limit: json.dumps(pages[path])
        self.assertEqual(list(self.archive.older(80)), [self.game])

    def test_never_contacts_an_address_in_a_listing(self):
        for address in ('http://archive.example', 'https://other.example', 'https://archive.example@other.example'):
            with self.subTest(address=address), self.assertRaises(ValueError):
                self.archive.copy(dict(self.game, url=address + '/games/' + self.name), self.folder)
        self.assertFalse(list(self.folder.iterdir()))

    def test_corruption_never_publishes_or_overwrites(self):
        self.archive.get = lambda path, limit: self.recording[:-1] + b'x'
        with self.assertRaises(ValueError):
            self.archive.copy(self.game, self.folder)
        self.assertFalse(list(self.folder.iterdir()))
        self.archive.get = lambda path, limit: self.recording
        self.assertTrue(self.archive.copy(self.game, self.folder))
        self.assertFalse(self.archive.copy(self.game, self.folder))
        dest = self.folder / self.name
        self.assertEqual(dest.read_bytes(), self.recording)
        dest.write_bytes(b'previous copy')
        with self.assertRaises(ValueError):
            self.archive.copy(self.game, self.folder)
        self.assertEqual(dest.read_bytes(), b'previous copy')


if __name__ == '__main__':
    unittest.main()
