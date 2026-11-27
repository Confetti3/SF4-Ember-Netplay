#pragma once
#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>
#include <string>
#include <nlohmann/json.hpp>

#include "../common/JsonField.hxx"
#include "../common/MusicPlan.hxx"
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
        const std::pair<const char*, music::Setting> settings[] = {{"menuMusic", music::Setting::Menu}, {"matchMusic", music::Setting::Match},
            {"rematchMusic", music::Setting::Rematch}, {"stageModMusic", music::Setting::Mods}, {"musicMix", music::Setting::Mix}};
        const auto* found = std::find_if(std::begin(settings), std::end(settings), [&](const auto& one) { return *change == one.first; });
        if (found == std::end(settings)) { error = "no such choice"; return false; }
        request.setting = found->second;
        if (request.setting == music::Setting::Mix) request.track = track();
        else request.value = JsonField<int>(body, "value").value_or(-1);
        music::Choices check;
        if (!music::Apply(request, check)) { error = "no such value"; return false; }
        return true;
    }
    const std::string what = JsonField<std::string>(body, "ask").value_or(std::string());
    if (what == "pause") request.ask = music::Ask::Pause;
    else if (what == "play") request.ask = music::Ask::Play;
    else if (what == "next") request.ask = music::Ask::Next;
    else if (what == "previous") request.ask = music::Ask::Previous;
    else if (what == "playNext") {
        request.ask = music::Ask::PlayNext;
        request.track = track();
        if (request.track == music::TrackId()) { error = "no such track"; return false; }
    } else if (what == "volume") {
        const auto level = JsonField<int>(body, "level");
        if (!level || *level < 0 || *level > music::TopVolumeLevel) { error = "no such level"; return false; }
        request.ask = music::Ask::Volume;
        request.level = *level;
    } else { error = "unknown ask"; return false; }
    return true;
}
} } }
