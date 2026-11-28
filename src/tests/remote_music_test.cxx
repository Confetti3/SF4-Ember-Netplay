#include "../training/RemoteMusic.hxx"

#include "test_support.hxx"

using namespace sf4e;
using namespace sf4e::training::remote;
using nlohmann::json;

namespace {
// The phone reads what plays, the choices and the tracks this PC has.
void Reads() {
    music::Status status;
    status.battleWorks = true;
    status.place = music::Place::Battle;
    status.installed = {music::StageTrack(9), music::FighterTrack(1)};
    status.playing = music::FighterTrack(1);
    music::Choices choices;
    choices.match = music::MatchMusic::Yours;
    choices.mix = {music::StageTrack(9)};
    const auto read = MusicJson(status, choices);
    CHECK(read["place"] == "battle" && read["battleWorks"] == true && read["menuWorks"] == false && read["pauseWorks"] == false && read["playing"] == 101 && read["queued"] == -1);
    CHECK(read["choices"]["matchMusic"] == 1 && read["choices"]["musicMix"] == json::array({9}));
    CHECK(read["volume"] == -1 && read["live"] == false);
    status.live = true;
    CHECK(MusicJson(status, choices)["live"] == true);
    status.live = false;
    CHECK(read["tracks"].size() == 2 && read["tracks"][0]["id"] == 9 && read["tracks"][0]["fighter"] == false && read["tracks"][1]["fighter"] == true);
    // The own folder's files are listed too, by their path and title, so the phone can add them to My mix.
    status.own = {{music::TrackId::Own("Band/Song.mp3"), "Song · Band", "C:/Music/Band/Song.mp3"}};
    status.installed.push_back(status.own[0].id);
    choices.mix.push_back(status.own[0].id);
    const auto own = MusicJson(status, choices);
    CHECK(own["tracks"].size() == 3 && own["tracks"][2]["id"] == "Band/Song.mp3" && own["tracks"][2]["name"] == "Song · Band");
    CHECK(own["choices"]["musicMix"] == json::array({9, "Band/Song.mp3"}));
}
// Each of its orders, and nothing else.
void Orders() {
    music::Request request;
    std::string error;
    const auto button = [&request] { const auto* b = std::get_if<music::Button>(&request); return b ? *b : static_cast<music::Button>(255); };
    CHECK(ReadMusicOrder({{"ask", "next"}}, request, error) && button() == music::Button::Next);
    CHECK(ReadMusicOrder({{"ask", "previous"}}, request, error) && button() == music::Button::Previous);
    CHECK(ReadMusicOrder({{"ask", "pause"}}, request, error) && button() == music::Button::Pause);
    CHECK(ReadMusicOrder({{"ask", "play"}}, request, error) && button() == music::Button::Play);
    CHECK(ReadMusicOrder({{"ask", "playNext"}, {"track", 101}}, request, error) && std::get<music::PlayNext>(request).track == music::FighterTrack(1));
    CHECK(!ReadMusicOrder({{"ask", "playNext"}, {"track", 999}}, request, error) && !ReadMusicOrder({{"ask", "playNext"}}, request, error));
    // An own file by its path; one that could leave the folder is no track.
    CHECK(ReadMusicOrder({{"ask", "playNext"}, {"track", "Band/Song.mp3"}}, request, error) && std::get<music::PlayNext>(request).track == music::TrackId::Own("Band/Song.mp3"));
    CHECK(!ReadMusicOrder({{"ask", "playNext"}, {"track", "../Song.mp3"}}, request, error) && !ReadMusicOrder({{"ask", "playNext"}, {"track", "C:/a.mp3"}}, request, error));
    // A number too big for an int is no track, not one it wraps to.
    CHECK(!ReadMusicOrder({{"ask", "playNext"}, {"track", 4294967397LL}}, request, error) && !ReadMusicOrder({{"ask", "playNext"}, {"track", 101.0}}, request, error));
    // The game's music level, 0..9 and nothing else.
    CHECK(ReadMusicOrder({{"ask", "volume"}, {"level", 9}}, request, error) && std::get<music::Volume>(request).level == 9);
    CHECK(ReadMusicOrder({{"ask", "volume"}, {"level", 0}}, request, error) && std::get<music::Volume>(request).level == 0);
    CHECK(!ReadMusicOrder({{"ask", "volume"}, {"level", 10}}, request, error) && !ReadMusicOrder({{"ask", "volume"}, {"level", -1}}, request, error) &&
        !ReadMusicOrder({{"ask", "volume"}}, request, error) && !ReadMusicOrder({{"ask", "volume"}, {"level", "5"}}, request, error));
    CHECK(!ReadMusicOrder({{"ask", 3}}, request, error));
    CHECK(!ReadMusicOrder({{"ask", "louder"}}, request, error) && !ReadMusicOrder(json::array(), request, error));
    // One change of the choices, never the whole of them: a page loaded earlier cannot write over the PC's.
    CHECK(ReadMusicOrder({{"change", "menuMusic"}, {"value", 2}}, request, error) && std::get<music::Change>(request).setting == music::Setting::Menu &&
        std::get<music::Change>(request).value == 2);
    music::Choices choices;
    choices.mix = {music::StageTrack(9)};
    choices.folder = "D:/Music";
    CHECK(music::Apply(std::get<music::Change>(request), choices) && choices.menu == music::MenuMusic::Mix && choices.mix == std::vector<music::TrackId>({music::StageTrack(9)}));
    CHECK(ReadMusicOrder({{"change", "musicMix"}, {"track", 101}}, request, error) && music::Apply(std::get<music::ToggleMix>(request), choices));
    CHECK(choices.mix == std::vector<music::TrackId>({music::StageTrack(9), music::FighterTrack(1)}) && choices.folder == "D:/Music");
    CHECK(music::Apply(std::get<music::ToggleMix>(request), choices) && choices.mix == std::vector<music::TrackId>({music::StageTrack(9)}));
    CHECK(ReadMusicOrder({{"change", "musicMix"}, {"track", "Songs/a.mp3"}}, request, error) && std::get<music::ToggleMix>(request).track == music::TrackId::Own("Songs/a.mp3"));
    // Out of range, of another type, an unknown choice, a path that leaves the folder: refused.
    CHECK(!ReadMusicOrder({{"change", "matchMusic"}, {"value", 9}}, request, error) && !ReadMusicOrder({{"change", "matchMusic"}, {"value", "2"}}, request, error) &&
        !ReadMusicOrder({{"change", "matchMusic"}}, request, error) && !ReadMusicOrder({{"change", "rematchMusic"}, {"value", -1}}, request, error));
    CHECK(!ReadMusicOrder({{"change", "musicMix"}, {"track", "../a.mp3"}}, request, error) && !ReadMusicOrder({{"change", "musicMix"}}, request, error));
    // The folder is the PC's folder picker's alone, and the old whole save is gone.
    CHECK(!ReadMusicOrder({{"change", "musicFolder"}, {"value", 0}}, request, error) && !ReadMusicOrder({{"change", 3}}, request, error));
    CHECK(!ReadMusicOrder({{"save", {{"menuMusic", 2}, {"musicFolder", "\\\\host\\share"}}}}, request, error));
}
// System media: the source, what the other app plays with the buttons it takes, and why it is not there.
void SystemMedia() {
    music::Status status;
    status.source = music::Source::System;
    media::Snapshot m;
    CHECK(MusicJson(status, {}, m)["source"] == "system" && MusicJson(status, {}, m)["media"] == json({{"service", "starting"}, {"why", ""}, {"session", false}, {"choosable", false}}));
    m.service = media::Service::Unavailable;
    m.why = media::Why::Wine;
    CHECK(MusicJson(status, {}, m)["media"] == json({{"service", "unavailable"}, {"why", "wine"}, {"session", false}, {"choosable", false}}));
    m.service = media::Service::Ready;
    m.why = media::Why::None;
    m.now.session = true;
    m.now.track = {"Player", "A title", "An artist", "An album"};
    m.now.playback = media::Playback::Playing;
    m.now.controls.pause = m.now.controls.next = true;
    const auto read = MusicJson(status, {}, m)["media"];
    CHECK(read["choosable"] == true && read["session"] == true && read["title"] == "A title" && read["app"] == "Player" && read["playing"] == true && read["art"].is_null());
    CHECK(read["buttons"] == json({{"play", false}, {"pause", true}, {"next", true}, {"previous", false}}));
    // The Pause button sends what the game says it is: the other app's state, or the game's own Pause.
    CHECK(MusicJson(status, {}, m)["pauseAsks"] == "pause");
    m.now.playback = media::Playback::Paused;
    CHECK(MusicJson(status, {}, m)["pauseAsks"] == "play");
    m.now.playback = media::Playback::Playing;
    music::Status paused;
    paused.paused = true;
    CHECK(MusicJson(paused, {}, m)["pauseAsks"] == "play" && MusicJson(music::Status{}, {}, m)["pauseAsks"] == "pause");
    auto art = std::make_shared<media::Art>();
    art->width = 1; art->height = 1; art->bgra = {10, 20, 30, 255};
    m.art = art;
    m.artSerial = 7;
    CHECK(MusicJson(status, {}, m)["media"]["art"] == 7);
    CHECK(MediaArtImage(*art).rgba == std::vector<std::uint8_t>({30, 20, 10, 255}) && MediaArtImage(*art).width == 1);
    CHECK(MusicJson(music::Status{}, {})["source"] == "game");
    music::Request request;
    std::string error;
    CHECK(ReadMusicOrder({{"source", "system"}}, request, error) && std::get_if<music::ChooseSource>(&request) && std::get_if<music::ChooseSource>(&request)->source == music::Source::System);
    CHECK(ReadMusicOrder({{"source", "game"}}, request, error) && std::get_if<music::ChooseSource>(&request) && std::get_if<music::ChooseSource>(&request)->source == music::Source::Game);
    CHECK(!ReadMusicOrder({{"source", "radio"}}, request, error) && !ReadMusicOrder({{"source", 1}}, request, error));
}
}

int main() {
    Reads();
    Orders();
    SystemMedia();
    return 0;
}
