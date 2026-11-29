//! The RSA key a Steam ticket's signature is checked against.
use ring::signature::{RSA_PKCS1_1024_8192_SHA1_FOR_LEGACY_USE_ONLY, RsaPublicKeyComponents};

/// A modulus's length in bytes: RSA-1024, as Steam's.
const MODULUS_BYTES: usize = 128;

/// The public half of the key Steam signs ownership tickets with. A bridge
/// always checks against Steam's own (`STEAM`, which `AppState::new` sets and
/// nothing configures); only the test harness builds a bridge that checks
/// against the fixtures' key (`FIXTURES`), so its tests can sign tickets.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct SteamKey {
    modulus: &'static [u8; MODULUS_BYTES],
    exponent: &'static [u8],
}

impl SteamKey {
    /// Steam's "system" key: 1024 bits, exponent 17. It is public and fixed;
    /// every Steam client encrypts its session key to it.
    pub const STEAM: Self = Self {
        modulus: &STEAM_MODULUS,
        exponent: &[17],
    };

    /// The made-up key of the tests' tickets (tests/fixtures/steam).
    #[cfg(any(test, feature = "test-support"))]
    pub const FIXTURES: Self = Self {
        modulus: &FIXTURES_MODULUS,
        exponent: &[17],
    };

    /// Whether `signature` is this key's RSA PKCS#1 v1.5 SHA-1 signature of
    /// `message`.
    pub(super) fn signed(self, message: &[u8], signature: &[u8]) -> bool {
        RsaPublicKeyComponents {
            n: self.modulus.as_slice(),
            e: self.exponent,
        }
        .verify(
            &RSA_PKCS1_1024_8192_SHA1_FOR_LEGACY_USE_ONLY,
            message,
            signature,
        )
        .is_ok()
    }
}

const STEAM_MODULUS: [u8; MODULUS_BYTES] = modulus(
    "DFEC1AD62C10662C17353A14B07C59117F9DD3D82B7AE3E015CD191E46E87B8774A2184631A9031479828EE945A24912\
     A923687389CF69A1B16146BDC1BEBFD6011BD881D4DC90FBFE4F527366CB9570D7C58EBA1C7A3375A1623446BB60B780\
     68FA13A77A8A374B9EC6F45D5F3A99F99EC43AE963A2BB881928E0E714C04289",
);

#[cfg(any(test, feature = "test-support"))]
const FIXTURES_MODULUS: [u8; MODULUS_BYTES] = modulus(include_str!(
    "../../tests/fixtures/steam/test-key-modulus.hex"
));

/// A modulus written as hex, either case, then nothing but whitespace. Read
/// when the bridge is compiled: anything else fails the build.
const fn modulus(text: &str) -> [u8; MODULUS_BYTES] {
    let text = text.as_bytes();
    assert!(text.len() >= 2 * MODULUS_BYTES, "a modulus is 128 bytes");
    let mut bytes = [0; MODULUS_BYTES];
    let mut at = 0;
    while at < MODULUS_BYTES {
        bytes[at] = (nibble(text[2 * at]) << 4) | nibble(text[2 * at + 1]);
        at += 1;
    }
    let mut rest = 2 * MODULUS_BYTES;
    while rest < text.len() {
        assert!(
            text[rest].is_ascii_whitespace(),
            "a modulus is 128 bytes of hex"
        );
        rest += 1;
    }
    bytes
}

const fn nibble(digit: u8) -> u8 {
    match digit {
        b'0'..=b'9' => digit - b'0',
        b'a'..=b'f' => digit - b'a' + 10,
        b'A'..=b'F' => digit - b'A' + 10,
        _ => panic!("a modulus is written in hex"),
    }
}
