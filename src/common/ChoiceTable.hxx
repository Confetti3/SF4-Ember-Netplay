#pragma once
// A setting's choices as a table: one row for each value of its enum, in the
// enum's order, so a value is its own index. A row has `value` and the `word`
// it is saved as, and whatever else its readers show of it. The saved file,
// the Settings row and the validity check then all read the one table.
#include <cstddef>
#include <string>

namespace sf4e { namespace choices {
// For a static_assert beside the table: its rows are in the enum's order.
template <class Row, std::size_t N> constexpr bool InOrder(const Row (&rows)[N]) {
    for (std::size_t i = 0; i < N; ++i) if (static_cast<std::size_t>(rows[i].value) != i) return false;
    return true;
}
// Whether `value` is one of the table's: the only reader that takes an unchecked value.
template <class Row, std::size_t N, class Value> constexpr bool Holds(const Row (&)[N], Value value) {
    return static_cast<long long>(value) >= 0 && static_cast<long long>(value) < static_cast<long long>(N);
}
template <class Row, std::size_t N, class Value> constexpr const Row& RowOf(const Row (&rows)[N], Value value) {
    return rows[static_cast<std::size_t>(value)];
}
// The value `delta` steps from `value` reach, round the table: Right is 1, Left -1, and a pick in the row's value
// panel the steps to it (GameMenu::Finish), which may be more than one.
template <class Row, std::size_t N, class Value> constexpr Value Stepped(const Row (&rows)[N], Value value, int delta) {
    const long long n = static_cast<long long>(N);
    return rows[static_cast<std::size_t>(((static_cast<long long>(value) + delta) % n + n) % n)].value;
}
// The value saved as `word`, or `otherwise` for a word the table does not have.
template <class Row, std::size_t N, class Value> Value FromWord(const Row (&rows)[N], const std::string& word, Value otherwise) {
    for (const Row& row : rows) if (word == row.word) return row.value;
    return otherwise;
}
} }
