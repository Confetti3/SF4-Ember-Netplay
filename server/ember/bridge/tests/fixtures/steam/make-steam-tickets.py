#!/usr/bin/env python3
"""Makes the Steam ticket fixtures of the bridge's tests.

The tickets have the layout of docs/design/STEAM_PROOF.md and are signed as
Steam signs one (RSA PKCS#1 v1.5, SHA-1, over the ownership ticket's own
`length` bytes), with test-key.pem in this folder in place of Steam's key. The
key is a made-up RSA-1024 key with exponent 17, like Steam's; its modulus is
written to test-key-modulus.hex, which the bridge's test harness verifies with
(`steam::SteamKey::FIXTURES`). Every account is made up (account numbers 1 to
9) and every address is 0. Never put a real ticket here.

Run it again after changing it: python3 make-steam-tickets.py (needs the
openssl command). The same key gives the same tickets, byte for byte; the key
is made only when test-key.pem is missing.
"""
import pathlib
import struct
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
KEY = HERE / "test-key.pem"

USF4_APP = 45760
SFV_APP = 310950
SFXT_APP = 209120
OTHER_APP = 440
# When every ticket was made, and when it lapses: 21 days later, as Steam's.
MADE_AT = 1_900_000_000
EXPIRES_AT = MADE_AT + 21 * 24 * 3600
VERSION = 4
SIGNATURE_BYTES = 128


def player(number):
    """A player's own account: universe 1, individual, desktop instance."""
    return (1 << 56) | (1 << 52) | (1 << 32) | number


def game_server(number):
    """A game server's account, which names no player."""
    return (1 << 56) | (3 << 52) | number


def ownership(steam_id, app, licences=(), dlc=()):
    """The ownership ticket, from its length field to its reserved bytes."""
    body = struct.pack("<IQI", VERSION, steam_id, app)
    # External address, internal address, flags, made at, expires at.
    body += struct.pack("<IIIII", 0, 0, 0, MADE_AT, EXPIRES_AT)
    body += struct.pack("<H", len(licences))
    body += b"".join(struct.pack("<I", licence) for licence in licences)
    body += struct.pack("<H", len(dlc))
    for dlc_app, dlc_licences in dlc:
        body += struct.pack("<IH", dlc_app, len(dlc_licences))
        body += b"".join(struct.pack("<I", licence) for licence in dlc_licences)
    body += struct.pack("<H", 0)
    return struct.pack("<I", 4 + len(body)) + body


def session(steam_id, rest):
    """The session part before an ownership ticket and signature of `rest` bytes."""
    token = struct.pack("<IQQI", 20, 0x0102030405060708, steam_id, MADE_AT)
    # Header length, two unknown, external address, filler, connection time and count.
    header = struct.pack("<IIIIIII", 24, 1, 2, 0, 0, 1000, 1)
    return token + header + struct.pack("<I", rest)


def openssl(*args, data=None):
    return subprocess.run(["openssl", *args], input=data, capture_output=True, check=True).stdout


def sign(message):
    with tempfile.TemporaryDirectory() as folder:
        signed = pathlib.Path(folder) / "signed"
        signed.write_bytes(message)
        signature = openssl("dgst", "-sha1", "-sign", str(KEY), str(signed))
    if len(signature) != SIGNATURE_BYTES:
        sys.exit(f"a signature of {len(signature)} bytes: test-key.pem is not RSA-1024")
    return signature


def ticket(steam_id, app, licences=(), dlc=(), with_session=True):
    signed = ownership(steam_id, app, licences, dlc)
    owned = signed + sign(signed)
    return (session(steam_id, len(owned)) if with_session else b"") + owned


def main():
    if not KEY.exists():
        openssl("genpkey", "-algorithm", "RSA", "-pkeyopt", "rsa_keygen_bits:1024",
                "-pkeyopt", "rsa_keygen_pubexp:17", "-out", str(KEY))
    shown = openssl("rsa", "-in", str(KEY), "-noout", "-text").decode()
    if "publicExponent: 17 " not in shown:
        sys.exit("test-key.pem's exponent is not 17")
    modulus = openssl("rsa", "-in", str(KEY), "-noout", "-modulus").decode().strip()
    modulus = modulus.removeprefix("Modulus=").lower()
    if len(modulus) != 2 * SIGNATURE_BYTES:
        sys.exit("test-key.pem is not RSA-1024")
    (HERE / "test-key-modulus.hex").write_text(modulus + "\n", newline="\n")

    tickets = {
        # The session part, two licences, and two DLC, one with a licence of its own.
        "player1-session.hex": ticket(player(1), USF4_APP, licences=(11, 12),
                                      dlc=((45761, (13,)), (45762, ()))),
        # The ownership ticket alone, with one licence and no DLC.
        "player2-bare.hex": ticket(player(2), USF4_APP, licences=(21,), with_session=False),
        # A Street Fighter V player's ticket, for the app of the sfv game.
        "sfv-player.hex": ticket(player(5), SFV_APP, licences=(51,)),
        "sfxt-player.hex": ticket(player(6), SFXT_APP, licences=(61,)),
        "other-app.hex": ticket(player(3), OTHER_APP, licences=(31,)),
        "not-a-player.hex": ticket(game_server(4), USF4_APP, licences=(41,)),
    }
    for name, data in tickets.items():
        (HERE / name).write_text(data.hex() + "\n", newline="\n")
        print(name, len(data), "bytes")


main()
