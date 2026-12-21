#pragma once
// The ad hoc Next game / set export selection, its command builders, and the
// one operation-id issuer shared with the saved playlist. A game is a file on
// this PC, or an archive game downloaded first by the command that starts it.
// The saved playlist lives apart in ReplayPlaylist so set, single and archive
// watches never overwrite it. Ids are committed only when a submit accepts.
#include "ShellAction.hxx"
#include "ShellView.hxx"
#include "../common/ReplayRequest.hxx"
#include "../common/SkillBadge.hxx"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace sf4e { namespace ui {

struct QueuedGame {
    // A game's file on this PC, or else the archive game to download:
    // its service, address and digest.
    std::string path, bridge, url, digest;
    // What Watch draws over it (replay::WatchCaption).
    replay::Caption caption;
    // Playlist display snapshot: row label, date (export caption line),
    // player names, fighters and classes.
    std::string label, date;
    std::string names[2];
    int fighters[2] = {-1, -1};
    int partners[2] = {-1, -1};
    SkillBadge classes[2];
    bool Archived() const { return !digest.empty(); }
    // The entry's identity across listings: its local path or archive digest.
    std::string Key() const { return Archived() ? "archive:" + digest : "local:" + path; }
};

inline bool QueuedKeyMatches(const QueuedGame& game, const std::string& key) {
    if (game.Archived()) return key.size() == 8 + game.digest.size() && key.compare(0, 8, "archive:") == 0 && key.compare(8, std::string::npos, game.digest) == 0;
    return key.size() == 6 + game.path.size() && key.compare(0, 6, "local:") == 0 && key.compare(6, std::string::npos, game.path) == 0;
}
inline ShellAction ReplayCommandFor(const ShellView& v, const QueuedGame& game, replay::Request request) {
    if (!game.Archived()) {
        commands::Replay command;
        command.generation = v.session.generation;
        request.path = game.path;
        command.replay = std::move(request);
        return command;
    }
    commands::ArchiveWatch command;
    command.bridge = game.bridge; command.url = game.url; command.digest = game.digest;
    command.watch = std::move(request);
    return command;
}

class WatchQueue {
public:
    // The set's games, in the order they are played, starting from the one at `from`: the games before it
    // still count, so Next game names each game by its place in the set.
    void Fill(std::vector<QueuedGame> games, bool exporting = false, std::size_t from = 0) {
        total_ = games.size();
        games.erase(games.begin(), games.begin() + static_cast<std::ptrdiff_t>((std::min)(from, games.size())));
        games_ = std::move(games);
        exporting_ = exporting;
    }
    void Clear() { games_.clear(); total_ = 0; exporting_ = false; }
    bool Empty() const { return games_.empty(); }
    // Whether the games are to be exported (and still some are).
    bool Exporting() const { return exporting_ && !games_.empty(); }
    std::size_t Position() const { return total_ - games_.size() + 1; }
    std::size_t Total() const { return total_; }
    const QueuedGame& Front() const { return games_.front(); }
    void PopFront() { games_.erase(games_.begin()); }
    // Whether the front game can start now: the game takes a replay, and an
    // archive game is not still being downloaded behind another.
    bool Ready(const ShellView& v) const { return !games_.empty() && v.replays.ready && (!Front().Archived() || v.archiveFetch.fetching.empty()); }
    // The next operation id. CommitId only after a submit accepts the command.
    std::uint64_t PeekId() const { return nextId_ + 1; }
    void CommitId(std::uint64_t id) { if (id > nextId_) nextId_ = id; }
    // Only a successful handoff consumes a game and its operation id.
    bool StartNext(const ShellView& v, const std::function<bool(ShellAction)>& submit) {
        if (!Ready(v)) return true;
        replay::Request watch;
        watch.mode = replay::Mode::Watch;
        watch.caption = Front().caption;
        const auto id = PeekId();
        watch.id = id;
        if (!submit(ReplayCommandFor(v, Front(), std::move(watch)))) return false;
        CommitId(id);
        PopFront();
        return true;
    }

private:
    std::vector<QueuedGame> games_;
    std::size_t total_ = 0;
    bool exporting_ = false;
    std::uint64_t nextId_ = 0;
};

} }
