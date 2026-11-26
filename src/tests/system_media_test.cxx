#include "../common/SystemMediaModel.hxx"

#include "test_support.hxx"

#include <thread>

using namespace sf4e::media;

namespace {
// A media session as a test sets it: what it reads, its cover, and the buttons it was sent.
class FakeSession : public Session {
public:
    bool answers = true, hasCover = true;
    Reading now;
    int covers = 0;
    std::vector<Order> sent;
    bool Read(Reading& out) override { out = now; return answers; }
    bool Cover(Art& art) override {
        ++covers;
        if (!hasCover) return false;
        art.width = 2; art.height = 1; art.bgra = {1, 2, 3, 255, 4, 5, 6, 255};
        return true;
    }
    void Send(Order order) override { sent.push_back(order); }
};
Reading Song(const char* title, Playback playback, Controls controls) {
    Reading r;
    r.session = true;
    r.track = {"Player", title, "An artist", "An album"};
    r.playback = playback;
    r.controls = controls;
    return r;
}
Controls All() { Controls c; c.play = c.pause = c.next = c.previous = true; return c; }

// Before the media thread has answered, nothing is playing and no button is taken.
void Starting() {
    Media media;
    const auto s = media.Read();
    CHECK(s->service == Service::Starting && !s->now.session && !Playing(*s));
    for (const auto order : {Order::Play, Order::Pause, Order::Next, Order::Previous}) CHECK(!media.Ask(order));
}
// A system without media controls reads as unavailable, with why, and takes no button.
void Unavailable() {
    Media media;
    media.Unavailable(Why::Wine);
    const auto s = media.Read();
    CHECK(s->service == Service::Unavailable && s->why == Why::Wine && !Allowed(*s, Order::Play) && !media.Ask(Order::Play));
}
// No app with a session reads as nothing playing; a system that stops answering too.
void NothingPlaying() {
    Media media;
    FakeSession session;
    media.Round(session);
    auto s = media.Read();
    CHECK(s->service == Service::Ready && !s->now.session && !s->art && session.covers == 0);
    CHECK(!media.Ask(Order::Play) && !media.Ask(Order::Next));
    session.now = Song("One", Playback::Playing, All());
    media.Round(session);
    CHECK(media.Read()->now.session);
    session.answers = false;
    media.Round(session);
    s = media.Read();
    CHECK(s->service == Service::Ready && !s->now.session && !s->art && !Allowed(*s, Order::Pause));
}
// Only the buttons the session enables are taken, and each reaches it once, in order.
void ControlsGateButtons() {
    Media media;
    FakeSession session;
    Controls some; some.pause = some.next = true;
    session.now = Song("One", Playback::Playing, some);
    media.Round(session);
    const auto s = media.Read();
    CHECK(Playing(*s) && Toggle(*s) == Order::Pause);
    CHECK(media.Ask(Order::Pause) && media.Ask(Order::Next));
    CHECK(!media.Ask(Order::Play) && !media.Ask(Order::Previous));
    media.Round(session);
    CHECK(session.sent == std::vector<Order>({Order::Pause, Order::Next}));
    // A pad held down fills the queue; what is past it is not taken.
    for (std::size_t i = 0; i < Media::MostOrders; ++i) CHECK(media.Ask(Order::Next));
    CHECK(!media.Ask(Order::Next));
    session.now.playback = Playback::Paused;
    media.Round(session);
    CHECK(!Playing(*media.Read()) && Toggle(*media.Read()) == Order::Play);
}
// The cover is read once a track, tried again a few times when it is missing, and goes with its track.
void Covers() {
    Media media;
    FakeSession session;
    session.now = Song("One", Playback::Playing, All());
    media.Round(session);
    auto s = media.Read();
    CHECK(s->art && s->art->width == 2 && s->art->bgra.size() == 8 && session.covers == 1);
    const auto serial = s->artSerial;
    media.Round(session);
    CHECK(session.covers == 1 && media.Read()->artSerial == serial && media.Read()->art == s->art);
    session.now.track.title = "Two";
    session.hasCover = false;
    for (int i = 0; i < Media::CoverTries + 2; ++i) media.Round(session);
    s = media.Read();
    CHECK(!s->art && s->artSerial == serial + 1 && session.covers == 1 + Media::CoverTries);
    session.hasCover = true;
    session.now.track.title = "Three";
    media.Round(session);
    CHECK(media.Read()->art && media.Read()->artSerial == serial + 2);
    session.now = Reading{};
    media.Round(session);
    CHECK(!media.Read()->art && media.Read()->artSerial == serial + 3);
}
// With no screen reading, the media thread waits for one: a Wake or a button, with no time limit.
void Waits() {
    Media media;
    media.Wake();
    media.Wait();
    std::thread screen([&] { std::this_thread::sleep_for(std::chrono::milliseconds(20)); media.Wake(); });
    media.Wait();
    screen.join();
    FakeSession session;
    session.now = Song("One", Playback::Playing, All());
    media.Round(session);
    std::thread button([&] { std::this_thread::sleep_for(std::chrono::milliseconds(20)); media.Ask(Order::Next); });
    media.Wait();
    button.join();
    media.Round(session);
    CHECK(session.sent == std::vector<Order>({Order::Next}));
}
// An app reads by its plain name.
void AppNames() {
    CHECK(AppName("Spotify.exe") == "Spotify");
    CHECK(AppName("SPOTIFY.EXE") == "SPOTIFY");
    CHECK(AppName("Microsoft.ZuneMusic_8wekyb3d8bbwe!Microsoft.ZuneMusic") == "ZuneMusic");
    CHECK(AppName("Chrome") == "Chrome");
    CHECK(AppName("308046B0AF4A39CB").empty());
    CHECK(AppName("").empty());
}
}

int main() {
    Starting();
    Unavailable();
    NothingPlaying();
    ControlsGateButtons();
    Covers();
    Waits();
    AppNames();
    return 0;
}
