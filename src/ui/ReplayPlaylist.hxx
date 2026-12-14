#pragma once
// The saved ordered playlist and its unattended run's pure state
// transitions: selection editing, one outstanding completion, one next step,
// and cancellation ids for cleanup. Commands, captions and rows stay in
// ReplaysPanel; operation ids come from the shell's one issuer (WatchQueue).
#include "WatchQueue.hxx"
#include "../common/ReplayRequest.hxx"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace sf4e { namespace ui {

class ReplayPlaylist {
public:
    enum class Run : std::uint8_t { None, Watch, SeparateExport, CombinedExport };
    enum class End : std::uint8_t { None, Done, Stopped, Refused, Unavailable, Failed };
    struct Cancel {
        std::uint64_t id = 0, batchId = 0;
        bool Needed() const { return id != 0 || batchId != 0; }
    };

    bool Empty() const { return entries_.empty(); }
    std::size_t Size() const { return entries_.size(); }
    const QueuedGame& At(std::size_t index) const { return entries_.at(index); }
    bool Contains(const std::string& key) const {
        for (const auto& game : entries_) if (QueuedKeyMatches(game, key)) return true;
        return false;
    }
    std::size_t Add(const std::vector<QueuedGame>& games) {
        if (Running()) return 0;
        Dismiss();
        std::size_t added = 0;
        std::string key;
        for (const auto& game : games) {
            key = game.Key();
            if (key.empty() || Contains(key)) continue;
            entries_.push_back(game);
            ++added;
        }
        return added;
    }
    bool Remove(const std::string& key) {
        if (Running()) return false;
        const auto at = std::find_if(entries_.begin(), entries_.end(), [&](const QueuedGame& game) { return QueuedKeyMatches(game, key); });
        if (at == entries_.end()) return false;
        entries_.erase(at);
        Dismiss();
        return true;
    }
    bool Move(const std::string& key, int delta) {
        if (Running()) return false;
        const auto at = std::find_if(entries_.begin(), entries_.end(), [&](const QueuedGame& game) { return QueuedKeyMatches(game, key); });
        if (at == entries_.end() || !delta) return false;
        const auto from = static_cast<std::ptrdiff_t>(at - entries_.begin());
        const auto to = (std::max)(std::ptrdiff_t(0), (std::min)(static_cast<std::ptrdiff_t>(entries_.size()) - 1, from + delta));
        if (to == from) return false;
        std::swap(entries_[static_cast<std::size_t>(from)], entries_[static_cast<std::size_t>(to)]);
        Dismiss();
        return true;
    }
    void Clear() {
        if (Running()) return;
        entries_.clear();
        Dismiss();
    }

    Run Kind() const { return run_; }
    End Result() const { return result_; }
    bool Running() const { return cancel_.Needed() || (run_ != Run::None && result_ == End::None); }
    std::size_t Total() const { return total_; }
    std::size_t Played() const { return played_; }
    std::size_t Skipped() const { return skipped_; }
    std::size_t Remaining() const { return entries_.size(); }
    std::size_t Cursor() const { return run_ == Run::CombinedExport ? played_ : 0; }
    const std::string& CurrentLabel() const { return currentLabel_; }
    std::uint64_t BatchId() const { return batchId_; }
    // Cancellation is either the current command's id (abort while fetching or
    // exporting) or, between entries, the active combined batch id.
    Cancel PendingCancel() const { return cancel_; }
    void CancelSent() { cancel_ = {}; }

    void Start(Run run) {
        Dismiss();
        run_ = run;
        total_ = entries_.size();
    }

    void Consume(const ShellView& view) {
        if (!Running() || !outstanding_) return;
        const auto& status = view.replays;
        const bool watch = run_ == Run::Watch;
        const bool rejected = status.rejected == outstanding_;
        if (!rejected && outstanding_ != (watch ? status.watchEnded : status.exportEnded)) return;
        outstanding_ = 0;
        if (watch) {
            if (!rejected && status.watchOutcome == replay::WatchOutcome::Stopped) {
                result_ = End::Stopped;
                return;
            }
            if (rejected || status.watchOutcome == replay::WatchOutcome::Failed) ++skipped_;
            else ++played_;
        } else {
            if (rejected || !status.exportSaved) {
                CancelBatch();
                result_ = End::Failed;
                return;
            }
            ++played_;
        }
        // A stopped watch is still unwatched. Combined renders keep every
        // source until the final MP4 is published, so a retry starts at one.
        if (run_ != Run::CombinedExport) entries_.erase(entries_.begin());
        else if (played_ == entries_.size()) entries_.clear();
        if (entries_.empty()) result_ = End::Done;
    }

    // An unavailable watch can be skipped. Never silently shorten a requested export.
    template <class Available>
    const QueuedGame* Next(Available&& available) {
        if (!Running() || outstanding_ || cancel_.Needed()) return nullptr;
        while (!entries_.empty()) {
            const auto& next = entries_[Cursor()];
            if (available(next)) return &next;
            if (run_ != Run::Watch) {
                CancelBatch();
                result_ = End::Unavailable;
                return nullptr;
            }
            ++skipped_;
            entries_.erase(entries_.begin());
        }
        result_ = End::Done;
        return nullptr;
    }

    void Accept(std::uint64_t id, std::uint64_t batchId) {
        currentLabel_ = entries_[Cursor()].label;
        outstanding_ = id;
        batchId_ = batchId;
    }
    void Refuse() {
        CancelBatch();
        result_ = End::Refused;
    }
    void Stop(bool fetching) {
        if (!Running() || cancel_.Needed()) return;
        if (outstanding_ && (run_ != Run::Watch || fetching)) cancel_ = {outstanding_, 0};
        else CancelBatch();
        outstanding_ = 0;
        result_ = End::Stopped;
    }

private:
    void Dismiss() {
        if (Running()) return;
        run_ = Run::None;
        result_ = End::None;
        total_ = played_ = skipped_ = 0;
        outstanding_ = batchId_ = 0;
        currentLabel_.clear();
        cancel_ = {};
    }
    void CancelBatch() { if (batchId_) cancel_ = {0, batchId_}; }

    std::vector<QueuedGame> entries_;
    Run run_ = Run::None;
    End result_ = End::None;
    std::size_t total_ = 0, played_ = 0, skipped_ = 0;
    std::uint64_t outstanding_ = 0, batchId_ = 0;
    Cancel cancel_;
    std::string currentLabel_;
};

} }
