//! The bridge's copy of src/ui/ChatFilter.cxx. Both read assets/chat-filter
//! and are held to assets/chat-filter/cases.txt; a change to one is made to the
//! other.

use std::collections::{BTreeMap, BTreeSet};
use std::sync::LazyLock;

use ember_protocol::rooms::check_room_name;

const ALLOW: &str = include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../../../assets/chat-filter/allow.txt"
));
const STEMS: &str = include_str!(concat!(
    env!("CARGO_MANIFEST_DIR"),
    "/../../../assets/chat-filter/stems.txt"
));
const LANGUAGE_LISTS: [&str; 13] = [
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../../../assets/chat-filter/cs.txt"
    )),
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../../../assets/chat-filter/de.txt"
    )),
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../../../assets/chat-filter/en.txt"
    )),
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../../../assets/chat-filter/es.txt"
    )),
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../../../assets/chat-filter/fr.txt"
    )),
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../../../assets/chat-filter/it.txt"
    )),
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../../../assets/chat-filter/ja.txt"
    )),
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../../../assets/chat-filter/ko.txt"
    )),
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../../../assets/chat-filter/nl.txt"
    )),
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../../../assets/chat-filter/pl.txt"
    )),
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../../../assets/chat-filter/pt.txt"
    )),
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../../../assets/chat-filter/ru.txt"
    )),
    include_str!(concat!(
        env!("CARGO_MANIFEST_DIR"),
        "/../../../assets/chat-filter/zh.txt"
    )),
];

// Full-width ASCII forms as ASCII, before anything else reads a character, so
// "４５５" is a number as "455" is and "＠ss" a word as "@ss" is.
fn narrow(c: u32) -> u32 {
    if (0xFF01..=0xFF5E).contains(&c) {
        c - 0xFEE0
    } else {
        c
    }
}

fn digit(c: u32) -> bool {
    c >= '0' as u32 && c <= '9' as u32
}

// A character of a word, narrowed: ASCII letters and digits, the symbols that
// stand in for letters, Latin letters with accents, Cyrillic and Hangul. Kana
// and Han characters are not: Japanese and Chinese have no spaces to find
// words by, so their entries are matched as text.
fn word_character(c: u32) -> bool {
    (c >= 'a' as u32 && c <= 'z' as u32)
        || (c >= 'A' as u32 && c <= 'Z' as u32)
        || digit(c)
        || c == '@' as u32
        || c == '$' as u32
        || (c >= 0xC0 && c <= 0x24F && c != 0xD7 && c != 0xF7)
        || c == 0x1E9E
        || (c >= 0x400 && c <= 0x4FF)
        || (c >= 0xAC00 && c <= 0xD7A3)
}

// A narrowed character in lower case, with a look-alike digit or symbol as its
// letter (5h1t, @ss).
fn fold(c: u32) -> u32 {
    match c {
        c if c == '0' as u32 => return 'o' as u32,
        c if c == '1' as u32 => return 'i' as u32,
        c if c == '3' as u32 => return 'e' as u32,
        c if c == '4' as u32 => return 'a' as u32,
        c if c == '5' as u32 => return 's' as u32,
        c if c == '7' as u32 => return 't' as u32,
        c if c == '@' as u32 => return 'a' as u32,
        c if c == '$' as u32 => return 's' as u32,
        _ => {}
    }
    if ('A' as u32..='Z' as u32).contains(&c) {
        return c + 32;
    }
    if (0xC0..=0xDE).contains(&c) && c != 0xD7 {
        return c + 32;
    }
    // Latin Extended-A pairs its capitals and small letters, in two phases.
    if ((0x100..=0x137).contains(&c) || (0x14A..=0x177).contains(&c)) && c % 2 == 0 {
        return c + 1;
    }
    if ((0x139..=0x148).contains(&c) || (0x179..=0x17E).contains(&c)) && c % 2 == 1 {
        return c + 1;
    }
    if c == 0x178 {
        return 0xFF;
    }
    if c == 0x1E9E {
        return 0xDF;
    } // capital sharp s, as in SCHEIẞE
    if (0x410..=0x42F).contains(&c) {
        return c + 32;
    }
    if (0x400..=0x40F).contains(&c) {
        return c + 80;
    }
    c
}

fn unspaced(c: u32) -> bool {
    (c >= 0x3040 && c <= 0x30FF)
        || (c >= 0x3400 && c <= 0x9FFF)
        || (c >= 0xF900 && c <= 0xFAFF)
        || c >= 0x20000
}

// Text as characters: as written, narrowed, folded, and where its bytes start
// (which only the tests' masking reads). The last entry marks the end.
struct Character {
    c: u32,
    narrow: u32,
    folded: u32,
    #[cfg_attr(not(test), expect(dead_code))]
    at: usize,
}

fn decode(text: &str) -> Vec<Character> {
    let mut out: Vec<Character> = text
        .char_indices()
        .map(|(at, ch)| {
            let c = ch as u32;
            let narrow = narrow(c);
            Character {
                c,
                narrow,
                folded: fold(narrow),
                at,
            }
        })
        .collect();
    out.push(Character {
        c: 0,
        narrow: 0,
        folded: 0,
        at: text.len(),
    });
    out
}

// Each run of one letter as a single letter.
fn squeeze(word: &[u32]) -> Vec<u32> {
    let mut out = Vec::new();
    for &c in word {
        if out.last() != Some(&c) {
            out.push(c);
        }
    }
    out
}

fn stretched(word: &[u32]) -> bool {
    for i in 2..word.len() {
        if word[i] == word[i - 1] && word[i] == word[i - 2] {
            return true;
        }
    }
    false
}

// One word of decoded text: its characters [first, last), folded, squeezed
// when a letter is stretched to three or more (else empty), and whether it is
// digits alone, a number such as a ping of 455.
struct Word {
    first: usize,
    last: usize,
    text: Vec<u32>,
    squeezed: Vec<u32>,
    number: bool,
}

fn words(characters: &[Character]) -> Vec<Word> {
    let mut out = Vec::new();
    let n = characters.len().saturating_sub(1);
    let mut i = 0;
    while i < n {
        if !word_character(characters[i].narrow) {
            i += 1;
            continue;
        }
        let first = i;
        let mut text = Vec::new();
        let mut number = true;
        while i < n && word_character(characters[i].narrow) {
            text.push(characters[i].folded);
            number = number && digit(characters[i].narrow);
            i += 1;
        }
        let last = i;
        let mut word = Word {
            first,
            last,
            text,
            squeezed: Vec::new(),
            number,
        };
        if stretched(&word.text) {
            word.squeezed = squeeze(&word.text);
        }
        out.push(word);
    }
    out
}

fn folded_text(text: &[Character]) -> Vec<u32> {
    text.iter()
        .take(text.len().saturating_sub(1))
        .map(|ch| ch.folded)
        .collect()
}

// The lists, compiled once. An entry is matched by what it is written in: in
// kana or Han characters, or with no word in it (an emoji), it is folded text
// found anywhere; otherwise it is a phrase of folded words, found by its first
// word.
struct Phrase {
    words: Vec<Vec<u32>>,
}

#[derive(Default)]
struct Lists {
    phrases: Vec<Phrase>,
    // Phrases by first word, as written and squeezed (the key a stretched
    // message word looks itself up by).
    by_first: BTreeMap<Vec<u32>, Vec<usize>>,
    by_squeezed_first: BTreeMap<Vec<u32>, Vec<usize>>,
    anywhere: Vec<Vec<u32>>,
    // Ember's stems (stems.txt), found as written inside a word, and squeezed
    // inside a stretched word's squeezed form (fuuuucked).
    stems: Vec<Vec<u32>>,
    squeezed_stems: Vec<Vec<u32>>,
}

fn lines(bytes: &str) -> Vec<String> {
    let mut out = Vec::new();
    for raw in bytes.split('\n') {
        let mut line = raw.to_string();
        while line.ends_with('\r') || line.ends_with(' ') {
            line.pop();
        }
        if !line.is_empty() && !line.starts_with('#') {
            out.push(line);
        }
    }
    out
}

fn add_phrase(lists: &mut Lists, ws: &[Word]) {
    let phrase_words: Vec<Vec<u32>> = ws.iter().map(|w| w.text.clone()).collect();
    let first = phrase_words[0].clone();
    let squeezed_first = squeeze(&first);
    let index = lists.phrases.len();
    lists.by_first.entry(first).or_default().push(index);
    lists
        .by_squeezed_first
        .entry(squeezed_first)
        .or_default()
        .push(index);
    lists.phrases.push(Phrase {
        words: phrase_words,
    });
}

static LISTS: LazyLock<Lists> = LazyLock::new(|| {
    let mut out = Lists::default();
    let mut allowed: BTreeSet<Vec<u32>> = BTreeSet::new();
    for line in lines(ALLOW) {
        allowed.insert(folded_text(&decode(&line)));
    }
    for list in LANGUAGE_LISTS {
        for line in lines(list) {
            let text = decode(&line);
            let folded = folded_text(&text);
            if folded.is_empty() || allowed.contains(&folded) {
                continue;
            }
            let unspaced = text.iter().any(|ch| unspaced(ch.c));
            let ws = words(&text);
            let long_word = ws.iter().any(|w| {
                w.last - w.first > 1 || (text[w.first].c >= 0xAC00 && text[w.first].c <= 0xD7A3)
            });
            if unspaced {
                // One character alone (糞, 性) is inside too many ordinary words.
                if folded.len() > 1 {
                    out.anywhere.push(folded);
                }
            } else if ws.is_empty() {
                out.anywhere.push(folded);
            } else if long_word {
                // Words of single letters ("s&m") would match ordinary text.
                add_phrase(&mut out, &ws);
            }
        }
    }
    for line in lines(STEMS) {
        let folded = folded_text(&decode(&line));
        out.stems.push(folded.clone());
        out.squeezed_stems.push(squeeze(&folded));
    }
    out
});

// A stretched message word against an entry word, letter run by letter run: a
// run of three or more matches a run of the same letter no longer than it, any
// other run only one of its own length, so "fuuuck" is "fuck" while "connnn" is not "coon" and "as"
// is never "ass".
fn same_runs(word: &[u32], entry: &[u32]) -> bool {
    let (mut i, mut j) = (0, 0);
    while i < word.len() && j < entry.len() {
        if word[i] != entry[j] {
            return false;
        }
        let (mut a, mut b) = (i, j);
        while a < word.len() && word[a] == word[i] {
            a += 1;
        }
        while b < entry.len() && entry[b] == entry[j] {
            b += 1;
        }
        if b - j > a - i || (a - i < 3 && a - i != b - j) {
            return false;
        }
        i = a;
        j = b;
    }
    i == word.len() && j == entry.len()
}

// A message word against an entry's word: the same as written, or run by run
// when the word is stretched (an entry written with three of a letter, xxx,
// matches as written), or, for the entry's last word, the entry with -s, or -es after
// the letters English adds it to ("spic" is not "spices").
fn same_word(word: &Word, entry: &[u32], last: bool) -> bool {
    let same = |cut: usize| -> bool {
        let stem: Vec<u32> = word.text[..word.text.len() - cut].to_vec();
        stem == entry || (!word.squeezed.is_empty() && same_runs(&stem, entry))
    };
    if same(0) {
        return true;
    }
    if !last || word.text.len() <= entry.len() {
        return false;
    }
    let end = entry[entry.len() - 1];
    if word.text.last() == Some(&('s' as u32)) && same(1) {
        return true;
    }
    let size = word.text.len();
    let es_end = size > 2 && word.text[size - 2..] == ['e' as u32, 's' as u32];
    es_end && (end == 's' as u32 || end == 'h' as u32 || end == 'x' as u32) && same(2)
}

// The message's words from `at` against a phrase. A number alone is never a
// one-word entry; a phrase may start with one.
fn phrase_at(words: &[Word], at: usize, phrase: &Phrase) -> bool {
    let n = phrase.words.len();
    if at + n > words.len() || (n == 1 && words[at].number) {
        return false;
    }
    for k in 0..n {
        if !same_word(&words[at + k], &phrase.words[k], k + 1 == n) {
            return false;
        }
    }
    true
}

// The phrases a word may start: those whose first word is it, or it less an
// ending a last word may take.
fn candidates(index: &BTreeMap<Vec<u32>, Vec<usize>>, word: &[u32], out: &mut BTreeSet<usize>) {
    let mut cut = 0;
    while cut <= 2 && cut < word.len() {
        if let Some(found) = index.get(&word[..word.len() - cut]) {
            out.extend(found.iter().copied());
        }
        cut += 1;
    }
}

fn contains(haystack: &[u32], needle: &[u32], from: usize) -> Option<usize> {
    if needle.is_empty() {
        return Some(from);
    }
    if needle.len() > haystack.len() {
        return None;
    }
    (from..=haystack.len() - needle.len()).find(|&i| haystack[i..i + needle.len()] == *needle)
}

fn has_stem(lists: &Lists, word: &Word) -> bool {
    if word.number {
        return false;
    }
    for (k, stem) in lists.stems.iter().enumerate() {
        if contains(&word.text, stem, 0).is_some() {
            return true;
        }
        if !word.squeezed.is_empty()
            && contains(&word.squeezed, &lists.squeezed_stems[k], 0).is_some()
        {
            return true;
        }
    }
    false
}

fn hidden(characters: &[Character]) -> Vec<bool> {
    let n = characters.len().saturating_sub(1);
    let mut hidden = vec![false; n];
    let lists = &*LISTS;
    let ws = words(characters);
    let mut candidates_set = BTreeSet::new();
    for (at, word) in ws.iter().enumerate() {
        if has_stem(lists, word) {
            for i in word.first..word.last {
                hidden[i] = true;
            }
        }
        candidates_set.clear();
        candidates(&lists.by_first, &word.text, &mut candidates_set);
        if !word.squeezed.is_empty() {
            candidates(
                &lists.by_squeezed_first,
                &word.squeezed,
                &mut candidates_set,
            );
        }
        for &index in &candidates_set {
            let phrase = &lists.phrases[index];
            if !phrase_at(&ws, at, phrase) {
                continue;
            }
            // The words are hidden; what is between them stays.
            for k in 0..phrase.words.len() {
                let w = &ws[at + k];
                for i in w.first..w.last {
                    hidden[i] = true;
                }
            }
        }
    }
    let folded = folded_text(characters);
    for entry in &lists.anywhere {
        let mut found = 0;
        while let Some(pos) = contains(&folded, entry, found) {
            for i in pos..pos + entry.len() {
                hidden[i] = true;
            }
            found = pos + 1;
        }
    }
    hidden
}

/// The text as the chat filter shows it: each character of a listed word
/// or phrase as `*`, spaces kept (FilterChat in src/ui/ChatFilter.cxx). The
/// bridge only refuses; this is how the shared cases are checked.
#[cfg(test)]
fn filter(text: &str) -> String {
    let characters = decode(text);
    let n = characters.len().saturating_sub(1);
    if n == 0 {
        return text.to_string();
    }
    let hidden = hidden(&characters);
    let mut out = String::new();
    out.reserve(text.len());
    for i in 0..n {
        if hidden[i] && characters[i].narrow != ' ' as u32 {
            out.push('*');
        } else {
            out.push_str(&text[characters[i].at..characters[i + 1].at]);
        }
    }
    out
}

/// Whether the filter hides any part of `text`.
fn refused(text: &str) -> bool {
    let characters = decode(text);
    hidden(&characters).iter().any(|h| *h)
}

/// Whether `name` may name a public room: one line of at most the protocol's
/// length that the chat filter would not star out. The one rule, whether a
/// player names the room at create or its host reports a rename later.
pub fn room_name_ok(name: &str) -> bool {
    check_room_name(name).is_ok() && !refused(name)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_shared_case_reads_as_the_client_reads_it() {
        const CASES: &str = include_str!(concat!(
            env!("CARGO_MANIFEST_DIR"),
            "/../../../assets/chat-filter/cases.txt"
        ));
        for line in CASES.lines() {
            if line.is_empty() || line.starts_with('#') {
                continue;
            }
            let (input, expected) = line.split_once('\t').expect("case line has a tab");
            assert_eq!(filter(input), expected, "{input}");
        }
    }

    #[test]
    fn a_listed_word_ends_the_longest_name() {
        let longest = format!("{} ass", "a".repeat(252));
        assert_eq!(filter(&longest), format!("{} ***", "a".repeat(252)));
    }

    #[test]
    fn a_name_the_filter_stars_is_refused() {
        assert!(refused("shithead"));
        assert!(!refused("gg wp, rematch?"));
        assert!(!refused(""));
    }

    #[test]
    fn a_room_name_is_one_clean_line() {
        assert!(room_name_ok("Casuals"));
        assert!(!room_name_ok("shithead"));
        assert!(!room_name_ok("Casuals\nshithead"));
        assert!(!room_name_ok(""));
        assert!(!room_name_ok(&"a".repeat(65)));
    }
}
