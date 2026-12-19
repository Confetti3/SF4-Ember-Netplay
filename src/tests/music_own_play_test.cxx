#include "../common/Mp3.hxx"
#include "../common/MusicRequest.hxx"
#include "../common/OwnPlay.hxx"
#include <algorithm>
#include <cstdlib>
#include <optional>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "test_support.hxx"

using namespace sf4e;
using namespace sf4e::music;
using Bytes = std::vector<std::uint8_t>;
using Pcm = std::vector<std::int16_t>;
using Handles = std::vector<std::uint32_t>;

namespace {
bool Load(const std::filesystem::path& path, Bytes& bytes) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}
const std::filesystem::path Source(SF4E_SOURCE_DIR);

// How often channel `channel` of interleaved stereo crosses zero upwards between two frames.
int Crossings(const Pcm& pcm, int channel, std::size_t from, std::size_t to) {
    int count = 0;
    for (std::size_t i = from + 1; i < to && 2 * i + 1 < pcm.size(); ++i)
        if (pcm[2 * (i - 1) + channel] < 0 && pcm[2 * i + channel] >= 0) ++count;
    return count;
}
// A short synthetic MP3 (1.5 s at 48 kHz stereo, 1 kHz left and 500 Hz right) decodes in pieces as it
// does whole, and again the same after Rewind.
void Mp3() {
    Bytes file;
    CHECK(Load(Source / "src/tests/fixtures/tone-48k-stereo.bin", file));
    Mp3Reader reader(file);
    CHECK(reader.Rate() == 48000 && reader.Channels() == 2);
    Pcm whole;
    CHECK(reader.Read(whole, 1u << 20) > 0 && reader.Read(whole, 1) == 0);
    const std::size_t frames = whole.size() / 2;
    CHECK(frames > 72000 - 1000 && frames < 72000 + 3000);
    CHECK(std::abs(Crossings(whole, 0, 4800, 4800 + 48000) - 1000) <= 5 && std::abs(Crossings(whole, 1, 4800, 4800 + 48000) - 500) <= 5);
    reader.Rewind();
    Pcm pieces;
    std::size_t reads = 0;
    while (reader.Read(pieces, 12000)) ++reads;
    CHECK(pieces == whole && reads >= 5 && reads <= 7);
    // No frame in it: nothing to play.
    Mp3Reader none(Bytes(4000, 0));
    Pcm nothing;
    CHECK(none.Rate() == 0 && none.Channels() == 0 && none.Read(nothing, 100) == 0 && nothing.empty());
    CHECK(Mp3Reader(Bytes()).Rate() == 0);
}

// The game's music players are paused while Ember's voice plays, and every way it stops lets them go on.
void Own() {
    const std::optional<Players> menu = Players{Where::Menu, {11, 12}}, battle = Players{Where::Battle, {21}}, unknown;
    const auto at = [](Where where, Handles handles) { return std::optional<Players>(Players{where, handles}); };
    const TrackId file = TrackId::Own("a.mp3");
    OwnPlay own;
    // Nothing asked: no call.
    auto calls = own.Tick(menu);
    CHECK(!calls.start && !calls.stop && calls.pause.empty() && calls.resume.empty());
    // Asked where no player is known, it waits.
    own.Start(file);
    CHECK(own.Asked() && !own.Playing());
    calls = own.Tick(unknown);
    CHECK(!calls.start && calls.pause.empty());
    calls = own.Tick(menu);
    CHECK(calls.start && calls.pause == Handles({11, 12}) && own.Playing());
    // Paused again every tick.
    calls = own.Tick(menu);
    CHECK(!calls.start && !calls.stop && calls.pause == Handles({11, 12}));
    // Between scenes what is held stays held.
    calls = own.Tick(unknown);
    CHECK(!calls.stop && calls.pause.empty() && own.Playing());
    // Ended where it plays: the voice stops and the held players go on, once.
    OwnPlay one;
    one.Start(file);
    one.Tick(menu);
    one.End();
    calls = one.Tick(menu);
    CHECK(calls.stop && calls.resume == Handles({11, 12}) && calls.pause.empty() && !one.Playing());
    calls = one.Tick(menu);
    CHECK(!calls.stop && calls.resume.empty());
    // A battle that starts or ends, the menus' reload or a voice that failed (End): the same, with only the
    // players still the game's resumed.
    OwnPlay scene;
    scene.Start(file);
    scene.Tick(menu);
    scene.End();
    calls = scene.Tick(battle);
    CHECK(calls.stop && calls.resume.empty() && !calls.start);
    // The menu's players it held are not the battle's: they go on once the menu is back, once.
    calls = scene.Tick(menu);
    CHECK(calls.resume == Handles({11, 12}) && !calls.stop && scene.Tick(menu).resume.empty());
    // Stopped where no player is known: the same, once the menu is back.
    OwnPlay away;
    away.Start(file);
    away.Tick(menu);
    away.End();
    calls = away.Tick(unknown);
    CHECK(calls.stop && calls.resume.empty());
    CHECK(away.Tick(menu).resume == Handles({11, 12}));
    // A battle's players are gone with it: nothing is owed to them.
    OwnPlay fought;
    fought.Start(file);
    fought.Tick(battle);
    fought.End();
    fought.Gone(Where::Battle);
    calls = fought.Tick(menu);
    CHECK(calls.stop && calls.resume.empty() && fought.Tick(battle).resume.empty());
    OwnPlay reload;
    reload.Start(file);
    reload.Tick(menu);
    reload.End();
    calls = reload.Tick(at(Where::Menu, {12}));
    CHECK(calls.stop && calls.resume == Handles({12}));
    // The game released its music (no player left): it stops, with nothing to resume.
    OwnPlay released;
    released.Start(file);
    released.Tick(battle);
    calls = released.Tick(at(Where::Battle, {}));
    CHECK(calls.stop && calls.resume.empty() && !released.Playing());
    // A new cue player the game starts (the Ultra or the low-time music) is held too.
    OwnPlay crossfade;
    crossfade.Start(file);
    crossfade.Tick(battle);
    calls = crossfade.Tick(at(Where::Battle, {21, 22}));
    CHECK(calls.pause == Handles({21, 22}));
    crossfade.End();
    calls = crossfade.Tick(at(Where::Battle, {21, 22}));
    CHECK(calls.resume == Handles({21, 22}));
    // Asked again while it plays, it plays on.
    OwnPlay again;
    again.Start(file);
    again.Tick(menu);
    again.Start(file);
    calls = again.Tick(menu);
    CHECK(!calls.start && !calls.stop && again.Playing());
    // Ended before it started: nothing to do at all.
    OwnPlay early;
    early.Start(file);
    early.End();
    calls = early.Tick(menu);
    CHECK(!calls.start && !calls.stop && calls.pause.empty());
}
// The voice's failure ends only what plays on the voice: one it still reports from a file that
// would not play ends no live track or theme played since.
void StaleFailure() {
    const std::optional<Players> battle = Players{Where::Battle, {21}};
    const TrackId bad = TrackId::Own("bad.mp3"), changed = Tracks()[0].id;
    OwnPlay own;
    own.Start(bad);
    auto calls = own.Tick(battle);
    CHECK(calls.start && calls.started == Output::Voice);
    CHECK(own.VoiceFailed() == bad);
    calls = own.Tick(battle);
    CHECK(calls.stop && calls.stopped == Output::Voice);
    own.Start(changed);
    calls = own.Tick(battle);
    CHECK(calls.start && calls.started == Output::Live);
    CHECK(own.VoiceFailed() == TrackId() && own.Track() == changed && !own.Tick(battle).stop);
    own.Start(MoveTrack);
    calls = own.Tick(battle);
    CHECK(calls.stop && calls.stopped == Output::Live && calls.start && calls.started == Output::Theme);
    CHECK(own.VoiceFailed() == TrackId() && own.Track() == MoveTrack);
}
void Pauses() {
    const std::optional<Players> menu = Players{Where::Menu, {11, 12}}, battle = Players{Where::Battle, {21}}, elsewhere;
    PauseTell tell;
    CHECK(tell.Tick(menu, false).pause.empty() && tell.Tick(menu, false).resume.empty());
    tell.Pause(true);
    CHECK(tell.Paused() && tell.Tick(menu, false).pause == Handles({11, 12}) && tell.Tick(menu, false).pause == Handles({11, 12}));
    // Paused at the main menu, Resume on another screen: nothing is called there, and the menu's
    // players go on as the menu is back, once.
    CHECK(tell.Tick(elsewhere, false).pause.empty());
    tell.Pause(false);
    auto calls = tell.Tick(elsewhere, false);
    CHECK(calls.resume.empty() && calls.pause.empty() && !tell.Paused());
    calls = tell.Tick(menu, false);
    CHECK(calls.resume == Handles({11, 12}) && calls.pause.empty() && tell.Tick(menu, false).resume.empty());
    // The same when a battle comes between: the battle's players are not the menu's.
    tell.Pause(true);
    tell.Tick(menu, false);
    tell.Pause(false);
    CHECK(tell.Tick(battle, false).resume.empty() && tell.Tick(menu, false).resume == Handles({11, 12}));
    // Held by Ember's voice or a load of the menu's music: not told, and what is owed waits.
    tell.Pause(true);
    tell.Tick(menu, false);
    tell.Pause(false);
    CHECK(tell.Tick(menu, true).resume.empty() && tell.Tick(menu, false).resume == Handles({11, 12}));
    tell.Pause(true);
    CHECK(tell.Tick(menu, true).pause.empty());
    // A handle the game no longer holds there is not called; a battle's are forgotten with it.
    tell.Tick(menu, false);
    tell.Tick(battle, false);
    tell.Pause(false);
    tell.Forget(Where::Battle);
    CHECK(tell.Tick(Players{Where::Menu, {12, 13}}, false).resume == Handles({12}) && tell.Tick(battle, false).resume.empty());
    // Another app's music (System media) holds them through a Resume and a battle's end, and
    // they go on once it ends, as after a Pause.
    tell.Hold(true);
    tell.Pause(false);
    CHECK(!tell.Paused() && tell.Holding() && tell.Tick(battle, false).pause == Handles({21}));
    tell.Forget(Where::Battle);
    CHECK(tell.Tick(menu, false).pause == Handles({11, 12}) && tell.Tick(menu, true).pause.empty());
    tell.Hold(false);
    CHECK(!tell.Holding() && tell.Tick(menu, false).resume == Handles({11, 12}) && tell.Tick(battle, false).resume.empty());
}
// System media chosen before its service is known, or where it is not there, is refused; the game is always taken.
void SourceFollowsService() {
    media::Media service;
    CHECK(ChosenSource(music::Source::Game, music::Source::System, service.Read()->service) == music::Source::Game);
    service.Unavailable(media::Why::NoMediaControls);
    CHECK(ChosenSource(music::Source::Game, music::Source::System, service.Read()->service) == music::Source::Game);
    CHECK(ChosenSource(music::Source::Game, music::Source::System, media::Service::Ready) == music::Source::System);
    CHECK(ChosenSource(music::Source::System, music::Source::Game, service.Read()->service) == music::Source::Game);
    CHECK(ChosenSource(music::Source::System, music::Source::System, media::Service::Ready) == music::Source::System);
}
}

int main() {
    Mp3();
    Pauses();
    SourceFollowsService();
    StaleFailure();
    Own();
    return TEST_EXIT_CODE();
}
