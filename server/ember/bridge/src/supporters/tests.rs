use super::*;

const NOW: u64 = 1_800_000_000;

fn holders(accounts: &[&str]) -> HashSet<String> {
    accounts
        .iter()
        .map(|account| (*account).to_owned())
        .collect()
}

#[test]
fn nobody_is_marked_before_a_first_sync() {
    let supporters = Supporters::default();
    assert!(!supporters.marked(NOW).holds("1"));
    assert!(!Marked::default().holds("1"));
}

#[test]
fn the_last_good_set_marks_its_holders_for_a_day() {
    let supporters = Supporters::default();
    supporters.keep(holders(&["1", "2"]), NOW);
    let marked = supporters.marked(NOW);
    assert!(marked.holds("1") && marked.holds("2"));
    assert!(!marked.holds("3"));
    // Kept while syncs fail, up to a day, then nobody until one succeeds.
    assert!(supporters.marked(NOW + STALE_SECS).holds("1"));
    assert!(!supporters.marked(NOW + STALE_SECS + 1).holds("1"));
    // A clock that stepped back keeps it.
    assert!(supporters.marked(NOW - 60).holds("1"));
    // The next good sync replaces it: a lapsed supporter is no longer marked.
    supporters.keep(holders(&["2"]), NOW + STALE_SECS + 5);
    let marked = supporters.marked(NOW + STALE_SECS + 5);
    assert!(!marked.holds("1") && marked.holds("2"));
}

#[test]
fn an_answer_keeps_the_set_it_read_while_a_sync_replaces_it() {
    let supporters = Supporters::default();
    supporters.keep(holders(&["1"]), NOW);
    let read = supporters.marked(NOW);
    supporters.keep(holders(&[]), NOW + 1);
    assert!(read.holds("1"));
    assert!(!supporters.marked(NOW + 1).holds("1"));
}
