#pragma once
#include "TrainingRows.hxx"
#include "TrainingLab.hxx"
#include "MenuRows.hxx"
#include "../common/Localization.hxx"
#include <deque>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

// What the pages' row tables (TrainingPage*.cxx) are made of.
namespace sf4e { namespace ui { namespace training_rows {
// The lab a row reads and writes: the context's, else the overlay's own.
inline training_lab::Lab& LabOf(const RowContext& c) { return c.lab ? *c.lab : training_lab::State(); }
using Option = std::pair<int, std::string>;
using Options = std::function<std::vector<Option>(const RowContext&)>;
using Read = std::function<int(const RowContext&)>;
using Write = std::function<void(const RowContext&, int value)>;
// An id built at run time (a part of the HUD, a slot) kept for the table's life.
inline const char* Intern(const std::string& text) {
    static std::deque<std::string> kept;
    kept.push_back(text);
    return kept.back().c_str();
}
// Whole numbers with a unit after each.
inline std::vector<Option> Numbered(std::initializer_list<int> values, const char* unit = "") {
    std::vector<Option> options;
    for (const int value : values) options.push_back({value, std::to_string(value) + unit});
    return options;
}
// A value row over options: the row reads the number a value stands for and writes it.
inline TrainingRow Pick(const char* id, const char* page, const char* label, const char* detail, Options options, Read read, Write write) {
    TrainingRow row;
    row.id = id; row.page = page; row.kind = RowKind::Value; row.label = label; row.detail = detail;
    row.choices = [options](const RowContext& c) {
        std::vector<std::string> words;
        for (const auto& option : options(c)) words.push_back(option.second);
        return words;
    };
    row.get = [options, read](const RowContext& c) {
        const auto list = options(c); const int value = read(c);
        for (std::size_t i = 0; i < list.size(); ++i) if (list[i].first == value) return static_cast<int>(i);
        return -1;
    };
    row.set = [options, write](const RowContext& c, int index) {
        const auto list = options(c);
        if (index >= 0 && index < static_cast<int>(list.size())) write(c, list[static_cast<std::size_t>(index)].first);
    };
    return row;
}
inline TrainingRow Switch(const char* id, const char* page, const char* label, const char* detail, std::function<bool(const RowContext&)> read, std::function<void(const RowContext&, bool)> write) {
    TrainingRow row;
    row.id = id; row.page = page; row.kind = RowKind::Toggle; row.label = label; row.detail = detail;
    row.get = [read](const RowContext& c) { return read(c) ? 1 : 0; };
    row.set = [write](const RowContext& c, int index) { write(c, index != 0); };
    return row;
}
inline TrainingRow Do(const char* id, const char* page, const char* label, const char* detail, std::function<void(const RowContext&)> act) {
    TrainingRow row;
    row.id = id; row.page = page; row.kind = RowKind::Action; row.label = label; row.detail = detail; row.act = std::move(act);
    return row;
}
inline TrainingRow Open(const char* id, const char* page, const char* label, const char* detail, const char* opens, std::function<std::string(const RowContext&)> text) {
    TrainingRow row;
    row.id = id; row.page = page; row.kind = RowKind::Link; row.label = label; row.detail = detail; row.opens = opens; row.text = std::move(text);
    return row;
}
inline TrainingRow Info(const char* id, const char* page, const char* label, const char* detail, std::function<std::string(const RowContext&)> text) {
    TrainingRow row;
    row.id = id; row.page = page; row.kind = RowKind::Info; row.label = label; row.detail = detail; row.text = std::move(text);
    return row;
}
inline bool Always(const RowContext&) { return true; }
inline TrainingRow Reader(const char* id, const char* page, const char* label, const char* detail) {
    TrainingRow row;
    row.id = id; row.page = page; row.kind = RowKind::Reader; row.label = label; row.detail = detail;
    return row;
}
inline const char* NotInFight(const RowContext& c) { return c.view.ready ? nullptr : "training.menu.why.not_in_fight"; }
// The page's rows, built by each page's file.
std::vector<TrainingRow> BasicRows();
std::vector<TrainingRow> DummyRows();
std::vector<TrainingRow> RecordingRows();
std::vector<TrainingRow> ReversalRows();
std::vector<TrainingRow> DisplayRows();
std::vector<TrainingRow> CheckRows();
std::vector<TrainingRow> ShortcutRows();
std::vector<TrainingRow> SlotRows();
// A change to the three reversals: kept in training.json and sent to the game.
inline void CommitPlans(const RowContext& c) { training_lab::Save(); training_lab::SendPlan(c.view, c.submit); }
} } }
