#pragma once
#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>
#include <string>
#include <nlohmann/json.hpp>

#include "../common/JsonField.hxx"
#include "../common/MusicPlan.hxx"
#include "../common/MusicRequest.hxx"
#include "../common/MusicVolume.hxx"
#include "../netplay/MusicChoicesJson.hxx"

// The phone's Music tab (docs/design/MUSIC_PLAYER.md): GET /api/music reads
// what plays, the choices and the tracks this PC has; POST /api/music sends
// one of the music player's requests, as the F12 panel does. Pure: the server
// (RemoteServer.cxx) hands the request to the runtime.
namespace sf4e { namespace training { namespace remote {
inline nlohmann::json MusicJson(const music::Status& status, const music::Choices& choices) {
    nlohmann::json out = {{"menuWorks", status.menuWorks}, {"battleWorks", status.battleWorks}, {"pauseWorks", status.pauseWorks}, {"paused", status.paused},
        {"place", status.place == music::Place::Battle ? "battle" : status.place == music::Place::Menu ? "menu" : "elsewhere"},
        {"playing", status.playing.value}, {"volume", status.volume}, {"live", status.live}, {"queued", status.queued.IsOwn() ? nlohmann::json(status.queued.own) : nlohmann::json(status.queued.value)}};
    // An own file of the music folder by its title.
    if (const auto* file = music::FindOwn(status.own, status.playing)) out["title"] = file->title;
    netplay::WriteMusicChoices(choices, out["choices"]);
    auto& tracks = out["tracks"] = nlohmann::json::array();
    for (const auto id : status.installed) {
        const auto* track = music::Find(id);
        if (track) tracks.push_back({{"id", id.value}, {"name", track->name}, {"fighter", track->kind == music::TrackKind::Fighter}});
        // An own file by its path in the folder, as My mix saves it.
        else if (const auto* file = music::FindOwn(status.own, id)) tracks.push_back({{"id", id.own}, {"name", file->title}, {"fighter", false}});
    }
    return out;
}
// {"ask": "pause" | "play" | "next" | "previous"}, {"ask": "playNext", "track": id or an own file's path},
// {"ask": "volume", "level": 0..9} (the game's Options music level), or one
// change of the choices: {"change": "menuMusic" | "matchMusic" | "rematchMusic"
// | "stageModMusic", "value": n} or {"change": "musicMix", "track": id or path},
// which adds the track to My mix or takes it out. The music folder is not
// one: only the PC's folder picker sets it. False with the reason otherwise.
inline bool ReadMusicOrder(const nlohmann::json& body, music::Request& request, std::string& error) {
    request = music::Request{};
    if (!body.is_object()) { error = "not an order"; return false; }
    const auto track = [&body] {
        const auto number = JsonField<int>(body, "track");
        const auto own = JsonField<std::string>(body, "track");
        return number ? music::TrackFrom(*number) : own ? music::OwnTrack(*own) : music::TrackId();
    };
    if (const auto change = JsonField<std::string>(body, "change")) {
        music::Choices check;
        if (*change == music::MixKey) {
            const music::ToggleMix mix{track()};
            if (!music::Apply(mix, check)) { error = "no such value"; return false; }
            request = mix;
            return true;
        }
        const auto* found = std::find_if(std::begin(music::Settings), std::end(music::Settings), [&](const music::SettingInfo& one) { return *change == one.key; });
        if (found == std::end(music::Settings)) { error = "no such choice"; return false; }
        const music::Change set{found->setting, JsonField<int>(body, "value").value_or(-1)};
        if (!music::Apply(set, check)) { error = "no such value"; return false; }
        request = set;
        return true;
    }
    const std::string what = JsonField<std::string>(body, "ask").value_or(std::string());
    const std::pair<const char*, music::Button> buttons[] = {{"pause", music::Button::Pause}, {"play", music::Button::Play},
        {"next", music::Button::Next}, {"previous", music::Button::Previous}};
    const auto* button = std::find_if(std::begin(buttons), std::end(buttons), [&](const auto& one) { return what == one.first; });
    if (button != std::end(buttons)) request = button->second;
    else if (what == "playNext") {
        const music::PlayNext next{track()};
        if (next.track == music::TrackId()) { error = "no such track"; return false; }
        request = next;
    } else if (what == "volume") {
        const auto level = JsonField<int>(body, "level");
        if (!level || *level < 0 || *level > music::TopVolumeLevel) { error = "no such level"; return false; }
        request = music::Volume{*level};
    } else { error = "unknown ask"; return false; }
    return true;
}
} } }
