#pragma once
#include <algorithm>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

// Music from another app (docs/design/MUSIC_PLAYER.md, System media): the
// media session Windows shows for whatever app plays music on this PC, with
// its title, artist, album, cover and the buttons it takes. Plain code: the
// screens read a Snapshot, their buttons go through Media::Ask, and a Session
// is the one part that talks to Windows (platform/SystemMedia.cxx), on a
// thread of its own, so the tests use a fake one. Ember never has the app's
// sound, and nothing here is sent to anyone.
namespace sf4e { namespace media {

// Whether this PC shows another app's music: not yet known, yes, or not.
// Ready and Unavailable are final: a service that started stays Ready.
enum class Service : unsigned char { Starting, Ready, Unavailable };
// Why not: Wine or Proton (the Steam Deck), or a Windows without the media
// controls (before Windows 10 1809) or whose media controls did not answer.
enum class Why : unsigned char { None, Wine, NoMediaControls };
enum class Playback : unsigned char { Stopped, Playing, Paused, Changing };
// The buttons the session may take.
enum class Order : unsigned char { Play, Pause, Next, Previous };
struct Controls {
    bool play = false, pause = false, next = false, previous = false;
    bool operator==(const Controls& o) const { return play == o.play && pause == o.pause && next == o.next && previous == o.previous; }
};
// The cover: 32-bit BGRA rows, at most ArtSide pixels on its longest side.
constexpr int ArtSide = 256;
struct Art { int width = 0, height = 0; std::vector<std::uint8_t> bgra; };

struct Track {
    // The app as plain text (AppName), empty when its id says nothing readable.
    std::string app, title, artist, album;
    bool operator==(const Track& o) const { return app == o.app && title == o.title && artist == o.artist && album == o.album; }
};
// What the current session reads; no session is nothing playing.
struct Reading {
    bool session = false;
    Track track;
    Playback playback = Playback::Stopped;
    Controls controls;
};

struct Snapshot {
    Service service = Service::Starting;
    Why why = Why::None;
    Reading now;
    // None when the track has no cover or it could not be read.
    std::shared_ptr<const Art> art;
    // Counts each new cover (or its going), for a screen that copies it once.
    std::uint32_t artSerial = 0;
};

inline bool Playing(const Snapshot& s) { return s.service == Service::Ready && s.now.session && s.now.playback == Playback::Playing; }
// System media can be chosen as the source: its service shows it. Every screen asks this.
inline bool SystemChoosable(const Snapshot& s) { return s.service == Service::Ready; }
// A button works only while the session says it takes it.
inline bool Allowed(const Snapshot& s, Order order) {
    if (s.service != Service::Ready || !s.now.session) return false;
    const auto& c = s.now.controls;
    switch (order) {
    case Order::Play: return c.play;
    case Order::Pause: return c.pause;
    case Order::Next: return c.next;
    case Order::Previous: return c.previous;
    }
    return false;
}
// What the Play/Pause button does now.
inline Order Toggle(const Snapshot& s) { return Playing(s) ? Order::Pause : Order::Play; }

// An app's name from the id its session gives (its AppUserModelId):
// "Spotify.exe" reads "Spotify", "Microsoft.ZuneMusic_8wekyb3d8bbwe!Microsoft.ZuneMusic"
// reads "ZuneMusic", and an id that is only a hash (some browsers) reads empty.
inline std::string AppName(std::string id) {
    const auto bang = id.rfind('!');
    if (bang != std::string::npos) id.erase(0, bang + 1);
    std::string lower = id;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower.size() > 4 && lower.compare(lower.size() - 4, 4, ".exe") == 0) id.resize(id.size() - 4);
    const auto dot = id.rfind('.');
    if (dot != std::string::npos && dot + 1 < id.size()) id.erase(0, dot + 1);
    const bool hash = id.size() >= 12 && std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
    return hash ? std::string() : id;
}

// The part that talks to the system, on the media thread only.
class Session {
public:
    virtual ~Session() = default;
    // What the current session reads; false when the system did not answer.
    virtual bool Read(Reading& now) = 0;
    // The current session's cover, at most ArtSide on its longest side; false when it has none.
    virtual bool Cover(Art& art) = 0;
    virtual void Send(Order order) = 0;
};

// The service's state between the media thread and the screens. Any thread
// reads and asks; only the media thread calls Unavailable, Round and Wait.
// The lock is held only to swap a pointer or a queue, never across a Session call.
class Media {
public:
    // Buttons waiting for the media thread: more is a pad held down.
    static constexpr std::size_t MostOrders = 4;
    // A cover that could not be read is tried again this many times for one track.
    static constexpr int CoverTries = 3;

    std::shared_ptr<const Snapshot> Read() const {
        std::lock_guard<std::mutex> hold(lock_);
        return snapshot_;
    }
    // A button, for the media thread; false when the session does not take it now.
    bool Ask(Order order) {
        {
            std::lock_guard<std::mutex> hold(lock_);
            if (!Allowed(*snapshot_, order) || orders_.size() >= MostOrders) return false;
            orders_.push_back(order);
        }
        wake_.notify_one();
        return true;
    }
    void Unavailable(Why why) {
        auto next = std::make_shared<Snapshot>();
        next->service = Service::Unavailable;
        next->why = why;
        std::lock_guard<std::mutex> hold(lock_);
        orders_.clear();
        snapshot_ = std::move(next);
    }
    // One round of the media thread: the buttons asked since the last, then
    // what plays now, and its cover when the track changed.
    void Round(Session& session) {
        std::deque<Order> orders;
        std::shared_ptr<const Snapshot> before;
        {
            std::lock_guard<std::mutex> hold(lock_);
            orders.swap(orders_);
            before = snapshot_;
        }
        for (const auto order : orders) session.Send(order);
        Reading now;
        if (!session.Read(now)) now = Reading{};
        auto next = std::make_shared<Snapshot>(*before);
        next->service = Service::Ready;
        next->why = Why::None;
        const bool changed = before->service != Service::Ready || now.session != before->now.session || !(now.track == before->now.track);
        if (changed) coverTries_ = 0;
        if (changed || (now.session && !before->art && coverTries_ < CoverTries)) {
            std::shared_ptr<const Art> art;
            if (now.session) {
                ++coverTries_;
                auto cover = std::make_shared<Art>();
                if (session.Cover(*cover) && cover->width > 0 && cover->height > 0 &&
                    cover->bgra.size() == static_cast<std::size_t>(cover->width) * cover->height * 4)
                    art = std::move(cover);
            }
            if (art || before->art) ++next->artSerial;
            next->art = std::move(art);
        }
        next->now = now;
        std::lock_guard<std::mutex> hold(lock_);
        snapshot_ = std::move(next);
    }
    // A screen reads again after a while: the media thread goes on now.
    void Wake() {
        {
            std::lock_guard<std::mutex> hold(lock_);
            woken_ = true;
        }
        wake_.notify_one();
    }
    // Until a button is asked or Wake, or `most` has passed.
    void Wait(std::chrono::milliseconds most) {
        std::unique_lock<std::mutex> hold(lock_);
        wake_.wait_for(hold, most, [this] { return !orders_.empty() || woken_; });
        woken_ = false;
    }
    // Until a button is asked or Wake, however long that is.
    void Wait() {
        std::unique_lock<std::mutex> hold(lock_);
        wake_.wait(hold, [this] { return !orders_.empty() || woken_; });
        woken_ = false;
    }

private:
    mutable std::mutex lock_;
    std::condition_variable wake_;
    std::deque<Order> orders_;
    bool woken_ = false;
    std::shared_ptr<const Snapshot> snapshot_ = std::make_shared<Snapshot>();
    // Only the media thread.
    int coverTries_ = 0;
};

} }
