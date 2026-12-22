#!/usr/bin/env python3
"""Release pictures: guide pictures captured on the build PC for a release and published straight into the wiki.

The wiki keeps them at their usual place in images/ and lists them in images/pictures.tsv: per picture the
blob id of the docs picture it stands in for, the release and the source commit it shows. A publish from the
docs keeps such a picture while the build still brings that same docs picture; once the docs picture changes,
or no page uses it, the docs win and its row goes. A newer release's picture replaces an older one by name.

A captured release comes as a folder laid out like the wiki: images/<picture> and images/pictures.tsv, whose
docs column is the docs picture at the capture's source commit, plus meta.json, as the build PC's capture job
leaves it after its picture check. Only a folder whose state is "ready" is published, and a capture whose docs
picture has changed since its source is left out like any other.
"""
import hashlib
import json
import re
from dataclasses import astuple, dataclass
from pathlib import Path, PurePosixPath

RECORD = "images/pictures.tsv"
COLUMNS = ("picture", "docs", "release", "source")
SHA = re.compile(r"[0-9a-f]{40}")


@dataclass(frozen=True)
class Row:
    picture: str
    docs: str
    release: str
    source: str


def blob(data):
    """The id git gives a file's bytes, so a picture can be compared with the docs without their history."""
    return hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()


def safe(name):
    """Whether a picture name stays inside images/: the record lives in a wiki anyone with access can edit."""
    path = PurePosixPath(name)
    return bool(name) and not path.is_absolute() and ".." not in path.parts and "\\" not in name


def read(wiki):
    """The rows of a wiki's record and the lines refused, with why."""
    record = wiki / RECORD
    if not record.is_file():
        return [], []
    rows, refused = [], []
    for line in record.read_text(encoding="utf-8").splitlines()[1:]:
        fields = line.split("\t")
        if len(fields) != len(COLUMNS) or not safe(fields[0]) or not all(map(SHA.fullmatch, fields[1:4:2])):
            refused.append(f"{line!r}: not a picture inside images/, a docs blob, a release and a source commit")
        else:
            rows.append(Row(*fields))
    return rows, refused


def saved(wiki):
    """Before a publish replaces the wiki's files: its recorded pictures, with their bytes."""
    rows, refused = read(wiki)
    for line in refused:
        print(f"warning: release picture record line refused: {line}")
    return {row.picture: (row, (wiki / "images" / row.picture).read_bytes())
            for row in rows if (wiki / "images" / row.picture).is_file()}


def release(folder):
    """A captured release's pictures, as saved() gives a wiki's, or SystemExit when it is not ready to publish."""
    meta = json.loads((folder / "meta.json").read_text(encoding="utf-8-sig"))
    if meta.get("state") != "ready":
        raise SystemExit(f"{folder}: state {meta.get('state')} ({meta.get('reason', '')}); nothing to publish")
    # The capture job writes this record, so a bad line or a missing file means the job broke: refuse it all.
    rows, refused = read(folder)
    missing = [row.picture for row in rows if not (folder / "images" / row.picture).is_file()]
    if refused or missing or not rows:
        raise SystemExit(f"{folder}: a broken capture ({len(rows)} rows, refused {refused}, files missing {missing})")
    return {row.picture: (row, (folder / "images" / row.picture).read_bytes()) for row in rows}


def carry(wiki, before, new=None):
    """After a build replaced the wiki's files: puts back each picture of `before` (saved() of the old wiki),
    then of `new` (release()) by name, whose docs picture the build still brings, and writes the record.

    Returns the pictures now in the wiki from a release, and the new ones left out."""
    kept, left = {}, []
    # Earlier pictures first: a new one replaces one only when it passes, so a refused capture changes nothing.
    for source in (before, new or {}):
        for name, (row, data) in source.items():
            built = wiki / "images" / name
            if built.is_file() and blob(built.read_bytes()) == row.docs:
                kept[name] = (row, data)
            elif source is new:
                left.append(name)
    for name, (_, data) in kept.items():
        (wiki / "images" / name).write_bytes(data)
    record = wiki / RECORD
    if kept:
        lines = ["\t".join(COLUMNS)] + ["\t".join(astuple(row)) for row, _ in kept.values()]
        record.write_text("\n".join(lines) + "\n", encoding="utf-8")
    elif record.exists():
        record.unlink()
    return kept, left
